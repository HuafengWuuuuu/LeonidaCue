#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace caption::lyrics {

static_assert(sizeof(wchar_t) == 2, "Lyric offsets use Windows UTF-16 code units");

struct TextRange {
    std::size_t start;
    std::size_t end;

    std::size_t size() const { return end - start; }
    friend bool operator==(const TextRange&, const TextRange&) = default;
};

enum class IcuMode { Auto, Disabled };

inline bool coversText(std::span<const TextRange> ranges, std::size_t size) {
    std::size_t cursor = 0;
    for (auto range : ranges) {
        if (range.start != cursor || range.end <= cursor || range.end > size) return false;
        cursor = range.end;
    }
    return cursor == size;
}

namespace segment_detail {

constexpr bool between(char32_t value, char32_t first, char32_t last) {
    return first <= value && value <= last;
}

constexpr bool isHighSurrogate(char32_t ch) { return between(ch, 0xD800, 0xDBFF); }
constexpr bool isLowSurrogate(char32_t ch) { return between(ch, 0xDC00, 0xDFFF); }

struct Scalar {
    char32_t value;
    std::size_t end;
};

inline Scalar read(std::wstring_view text, std::size_t start) {
    const char32_t first = text[start++];
    if (isHighSurrogate(first) && start < text.size() && isLowSurrogate(text[start])) {
        return {0x10000 + ((first - 0xD800) << 10) + (text[start] - 0xDC00), start + 1};
    }
    return {first, start};
}

constexpr bool isSpace(char32_t ch) {
    return between(ch, 0x09, 0x0D) || ch == 0x20 || ch == 0x85 || ch == 0xA0 ||
           ch == 0x1680 || between(ch, 0x2000, 0x200A) || ch == 0x2028 ||
           ch == 0x2029 || ch == 0x202F || ch == 0x205F || ch == 0x3000;
}

constexpr bool isControl(char32_t ch) {
    return ch < 0x20 || between(ch, 0x7F, 0x9F) || ch == 0x2028 || ch == 0x2029 ||
           isHighSurrogate(ch) || isLowSurrogate(ch);
}

inline WORD characterType(char32_t ch, DWORD type) {
    if (ch > 0xFFFF) return 0;
    const wchar_t unit = static_cast<wchar_t>(ch);
    WORD flags = 0;
    GetStringTypeW(type, &unit, 1, &flags);
    return flags;
}

inline bool isExtend(char32_t ch) {
    // NLS marks standalone Thai/Lao vowels as C3_VOWELMARK too.
    if (between(ch, 0x0E00, 0x0E7F)) {
        return ch == 0x0E31 || between(ch, 0x0E33, 0x0E3A) || between(ch, 0x0E47, 0x0E4E);
    }
    if (between(ch, 0x0E80, 0x0EFF)) {
        return ch == 0x0EB1 || between(ch, 0x0EB3, 0x0EBC) || between(ch, 0x0EC8, 0x0ECE);
    }
    return between(ch, 0xFE00, 0xFE0F) || between(ch, 0xE0100, 0xE01EF) ||
           between(ch, 0x1F3FB, 0x1F3FF) || between(ch, 0xE0020, 0xE007F) ||
           ch == 0x200C || ch == 0x20E3 ||
           (characterType(ch, CT_CTYPE3) & (C3_NONSPACING | C3_VOWELMARK)) != 0;
}

enum class HangulPart { Other, L, V, T, LV, LVT };

constexpr HangulPart hangulPart(char32_t ch) {
    if (between(ch, 0x1100, 0x115F) || between(ch, 0xA960, 0xA97C)) return HangulPart::L;
    if (between(ch, 0x1160, 0x11A7) || between(ch, 0xD7B0, 0xD7C6)) return HangulPart::V;
    if (between(ch, 0x11A8, 0x11FF) || between(ch, 0xD7CB, 0xD7FB)) return HangulPart::T;
    if (between(ch, 0xAC00, 0xD7A3)) return (ch - 0xAC00) % 28 ? HangulPart::LVT : HangulPart::LV;
    return HangulPart::Other;
}

constexpr bool joinsHangul(char32_t left, char32_t right) {
    using enum HangulPart;
    const auto a = hangulPart(left);
    const auto b = hangulPart(right);
    return (a == L && (b == L || b == V || b == LV || b == LVT)) ||
           ((a == V || a == LV) && (b == V || b == T)) ||
           ((a == T || a == LVT) && b == T);
}

inline std::vector<TextRange> fallbackGraphemes(std::wstring_view text) {
    std::vector<TextRange> ranges;
    for (std::size_t start = 0; start < text.size();) {
        auto previous = read(text, start);
        const bool regional = between(previous.value, 0x1F1E6, 0x1F1FF);
        while (previous.end < text.size()) {
            const auto next = read(text, previous.end);
            const bool crlf = previous.value == L'\r' && next.value == L'\n';
            const bool flag = regional && previous.end == start + 2 &&
                              between(next.value, 0x1F1E6, 0x1F1FF);
            if (!crlf && (isControl(previous.value) || isControl(next.value) ||
                !(isExtend(next.value) || next.value == 0x200D ||
                  (previous.value == 0x200D && !isSpace(next.value)) ||
                  flag || joinsHangul(previous.value, next.value)))) break;
            previous = next;
        }
        ranges.push_back({start, previous.end});
        start = previous.end;
    }
    return ranges;
}

// The Windows ICU C ABI. Resolve only on demand in a segmentation call.
// Callers must run segmentation outside DllMain and other loader-lock callbacks.
// The module and each iterator have call-local lifetimes for safe plugin reload.
class IcuBreaks {
    struct Iterator;
    enum class Error : std::int32_t {};

public:
    enum class Kind : std::int32_t { Character = 0, Word = 1 };

    explicit IcuBreaks(IcuMode mode) : mode_(mode) {}
    IcuBreaks(const IcuBreaks&) = delete;
    IcuBreaks& operator=(const IcuBreaks&) = delete;
    ~IcuBreaks() { if (module_) FreeLibrary(module_); }

    std::optional<std::vector<TextRange>> segment(std::wstring_view text, Kind kind,
                                                  const char* locale = "") {
        if (text.size() > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)()) ||
            mode_ == IcuMode::Disabled) return std::nullopt;
        initialize();
        if (!open_ || !close_ || !first_ || !next_) return std::nullopt;

        const auto length = static_cast<std::int32_t>(text.size());
        Error status{};
        std::unique_ptr<Iterator, decltype(close_)> it(
            open_(kind, locale, text.data(), length, &status), close_);
        if (!it || static_cast<std::int32_t>(status) > 0 || first_(it.get()) != 0) return std::nullopt;

        std::vector<TextRange> ranges;
        std::int32_t start = 0;
        for (auto end = next_(it.get()); end != -1; end = next_(it.get())) {
            if (end <= start || end > length ||
                (end < length && isHighSurrogate(text[end - 1]) && isLowSurrogate(text[end]))) {
                return std::nullopt;
            }
            ranges.push_back({static_cast<std::size_t>(start), static_cast<std::size_t>(end)});
            start = end;
        }
        if (!coversText(ranges, text.size())) return std::nullopt;
        return ranges;
    }

private:
    void initialize() {
        if (attempted_) return;
        attempted_ = true;
        module_ = LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module_) return;
        open_ = reinterpret_cast<decltype(open_)>(GetProcAddress(module_, "ubrk_open"));
        close_ = reinterpret_cast<decltype(close_)>(GetProcAddress(module_, "ubrk_close"));
        first_ = reinterpret_cast<decltype(first_)>(GetProcAddress(module_, "ubrk_first"));
        next_ = reinterpret_cast<decltype(next_)>(GetProcAddress(module_, "ubrk_next"));
    }

    IcuMode mode_;
    bool attempted_ = false;
    HMODULE module_ = nullptr;
    Iterator* (__cdecl* open_)(Kind, const char*, const wchar_t*, std::int32_t, Error*) = nullptr;
    void (__cdecl* close_)(Iterator*) = nullptr;
    std::int32_t (__cdecl* first_)(Iterator*) = nullptr;
    std::int32_t (__cdecl* next_)(Iterator*) = nullptr;
};

inline std::vector<TextRange> graphemes(std::wstring_view text, IcuBreaks& icu) {
    if (text.empty()) return {};
    if (auto ranges = icu.segment(text, IcuBreaks::Kind::Character)) return std::move(*ranges);
    return fallbackGraphemes(text);
}

constexpr bool isHan(char32_t ch) {
    return ch == L'々' || ch == L'〇' || between(ch, 0x3400, 0x4DBF) ||
           between(ch, 0x4E00, 0x9FFF) || between(ch, 0xF900, 0xFAFF) ||
           between(ch, 0x20000, 0x2EE5F) || between(ch, 0x2F800, 0x2FA1F) ||
           between(ch, 0x30000, 0x323AF);
}

constexpr bool isHiragana(char32_t ch) {
    return between(ch, 0x3041, 0x3096) || between(ch, 0x309D, 0x309F);
}

constexpr bool isKana(char32_t ch) {
    return isHiragana(ch) || between(ch, 0x30A1, 0x30FA) || between(ch, 0x30FC, 0x30FF) ||
           between(ch, 0x31F0, 0x31FF) || between(ch, 0xFF66, 0xFF9F) ||
           between(ch, 0x1B000, 0x1B16F) || ch == L'〆';
}

constexpr bool isHangul(char32_t ch) {
    return hangulPart(ch) != HangulPart::Other || between(ch, 0x3131, 0x318E) ||
           between(ch, 0xFFA0, 0xFFDC);
}

enum class Script { Space, Han, Kana, Hangul, Dictionary, Alphabetic, Other };

constexpr bool isCJ(Script script) { return script == Script::Han || script == Script::Kana; }
constexpr bool isApostrophe(char32_t ch) { return ch == L'\'' || ch == L'’' || ch == L'ʼ'; }
constexpr bool isHyphen(char32_t ch) { return ch == L'-' || ch == L'‐' || ch == L'‑'; }

inline Script scriptOf(char32_t ch) {
    if (isSpace(ch)) return Script::Space;
    if (isHan(ch)) return Script::Han;
    if (isKana(ch)) return Script::Kana;
    if (isHangul(ch)) return Script::Hangul;
    if (isApostrophe(ch) || isHyphen(ch)) return Script::Other;
    const auto type = characterType(ch, CT_CTYPE1);
    if ((type & (C1_ALPHA | C1_DIGIT)) == 0) return Script::Other;
    if (between(ch, 0x0E00, 0x0EFF) || between(ch, 0x1000, 0x109F) ||
        between(ch, 0x1780, 0x17FF) || between(ch, 0xAA60, 0xAA7F) ||
        between(ch, 0xA9E0, 0xA9FF)) return Script::Dictionary;
    return Script::Alphabetic;
}

inline bool isTailPunctuation(char32_t ch) {
    constexpr std::wstring_view tail = L",.;:!?%)]}'’”»…、。，．；：！？％）］】〕〗〉》」』〟｡､｣～";
    return ch <= 0xFFFF && tail.find(static_cast<wchar_t>(ch)) != tail.npos;
}

inline bool isSilent(char32_t ch) {
    return isSpace(ch) || isControl(ch) || ch == 0x200B || ch == 0x200D || ch == 0xFEFF ||
           isTailPunctuation(ch) || isApostrophe(ch) || isHyphen(ch) ||
           (characterType(ch, CT_CTYPE1) & C1_PUNCT) != 0 ||
           between(ch, 0x10100, 0x10102) || between(ch, 0x1DA87, 0x1DA8B);
}

struct Glyph {
    TextRange range;
    char32_t base;
    Script script;
};

inline std::vector<Glyph> classify(std::wstring_view text, std::span<const TextRange> ranges) {
    std::vector<Glyph> glyphs;
    glyphs.reserve(ranges.size());
    for (auto range : ranges) {
        const auto base = read(text, range.start).value;
        glyphs.push_back({range, base, scriptOf(base)});
    }
    return glyphs;
}

inline TextRange glyphRange(std::span<const Glyph> glyphs) {
    return {glyphs.front().range.start, glyphs.back().range.end};
}

constexpr char32_t simplifyHan(char32_t ch) {
    constexpr std::wstring_view traditional =
        L"與為從對讓將無還這個們嗎過著風愛夢遠說話聽見聲樂動時長後來開關頭間"
        L"裡裏點會飛鳥車雲國門應該體難實現灣廣東麼樣氣經願離輕歡繼續練習鍾"
        L"節憶鄉終牽繞別淚靜處邊燈給於";
    constexpr std::wstring_view simplified =
        L"与为从对让将无还这个们吗过着风爱梦远说话听见声乐动时长后来开关头间"
        L"里里点会飞鸟车云国门应该体难实现湾广东么样气经愿离轻欢继续练习钟"
        L"节忆乡终牵绕别泪静处边灯给于";
    static_assert(traditional.size() == simplified.size());
    if (ch > 0xFFFF) return ch;
    const auto index = traditional.find(static_cast<wchar_t>(ch));
    return index == traditional.npos ? ch : simplified[index];
}

inline bool isChineseParticle(char32_t ch) {
    constexpr std::wstring_view particles = L"的地得了着过们吗呢吧啊呀啦嘛么嘅咗喇啫吖喎㗎咩咯";
    return ch <= 0xFFFF && particles.find(static_cast<wchar_t>(ch)) != particles.npos;
}

inline bool cannotHostParticle(char32_t ch) {
    constexpr std::wstring_view prefixes = L"和与或及在于把被给从向对为让将但而且也就都又只不没是很更最还已";
    return ch <= 0xFFFF && prefixes.find(static_cast<wchar_t>(ch)) != prefixes.npos;
}

inline void segmentChinese(std::span<const Glyph> run, std::vector<TextRange>& out) {
    constexpr std::wstring_view words[] = {
        L"我们", L"你们", L"他们", L"她们", L"自己", L"故事", L"世界", L"时间", L"时候",
        L"海风", L"远方", L"故乡", L"梦想", L"天空", L"星空", L"星星", L"月亮",
        L"眼睛", L"声音", L"音乐", L"歌曲", L"节奏", L"快乐", L"微笑", L"微风", L"温柔",
        L"回忆", L"相遇", L"离开", L"等待", L"希望", L"如果", L"因为", L"所以", L"但是",
        L"已经", L"正在", L"一起", L"一直", L"终于", L"更加", L"然后", L"可是",
        L"可以", L"喜欢", L"明天", L"今天", L"昨天", L"朋友", L"永远", L"现在", L"后来",
        L"回来", L"继续", L"开始", L"结束", L"路上", L"心里", L"你好", L"再见", L"怎样",
        L"我哋", L"你哋", L"佢哋", L"冇人", L"唔好", L"唔係", L"唔該", L"喺度", L"而家",
        L"乜嘢", L"點解", L"咁樣", L"鍾意", L"廣東話", L"係咪", L"睇見", L"返屋企"
    };
    constexpr std::wstring_view nonHosts[] = {
        L"如果", L"因为", L"所以", L"但是", L"已经", L"正在", L"一起", L"一直",
        L"终于", L"更加", L"然后", L"可是", L"唔好", L"唔係"
    };
    std::vector<char32_t> normalized;
    normalized.reserve(run.size());
    for (const auto& glyph : run) normalized.push_back(simplifyHan(glyph.base));

    bool previousCanHost = false;
    for (std::size_t i = 0; i < run.size();) {
        std::wstring_view matched;
        if (isChineseParticle(normalized[i]) && previousCanHost) {
            out.back().end = run[i++].range.end;
            continue;
        }
        for (const auto word : words) {
            if (word.size() <= matched.size() || word.size() > run.size() - i) continue;
            std::size_t j = 0;
            while (j < word.size() && simplifyHan(word[j]) == normalized[i + j]) ++j;
            if (j == word.size()) matched = word;
        }
        previousCanHost = !cannotHostParticle(normalized[i]) && !isChineseParticle(normalized[i]);
        std::size_t count = 1;
        if (!matched.empty()) {
            count = matched.size();
            previousCanHost = true;
            for (const auto prefix : nonHosts) {
                if (matched == prefix) previousCanHost = false;
            }
        }
        out.push_back(glyphRange(run.subspan(i, count)));
        i += count;
    }
}

inline std::size_t japaneseSuffix(std::span<const Glyph> run) {
    constexpr std::wstring_view suffixes[] = {
        L"ませんでした", L"なかった", L"ました", L"ません", L"でした", L"でしょう",
        L"から", L"まで", L"より", L"ので", L"のに", L"とか", L"だけ", L"でも",
        L"では", L"には", L"とは", L"です", L"ます", L"ない", L"たい", L"だっ",
        L"は", L"が", L"を", L"に", L"で", L"へ", L"と", L"の", L"も", L"や",
        L"か", L"ね", L"よ", L"な", L"た", L"て", L"だ"
    };
    for (const auto suffix : suffixes) {
        if (suffix.size() > run.size()) continue;
        std::size_t i = 0;
        while (i < suffix.size() && suffix[i] == run[i].base) ++i;
        if (i == suffix.size()) return i;
    }
    return 0;
}

inline bool appendIcuWords(std::wstring_view text, std::span<const Glyph> run,
                           IcuBreaks& icu, bool japanese, std::vector<TextRange>& out) {
    const auto whole = glyphRange(run);
    auto pieces = icu.segment(text.substr(whole.start, whole.size()), IcuBreaks::Kind::Word,
                              japanese ? "ja" : "");
    if (!pieces) return false;

    // Validate engine boundaries against the original grapheme boundaries before emitting.
    std::size_t i = 0;
    for (auto piece : *pieces) {
        const auto end = whole.start + piece.end;
        while (i < run.size() && run[i].range.end < end) ++i;
        if (i == run.size() || run[i++].range.end != end) return false;
    }
    i = 0;
    const auto firstOutput = out.size();
    for (auto piece : *pieces) {
        const auto start = i;
        const auto end = whole.start + piece.end;
        while (run[i++].range.end < end) {}
        const auto token = run.subspan(start, i - start);
        if (japanese && out.size() > firstOutput && japaneseSuffix(token) == token.size()) {
            out.back().end = end;
        } else {
            out.push_back(glyphRange(token));
        }
    }
    return true;
}

inline void fallbackJapanese(std::span<const Glyph> run, std::vector<TextRange>& out) {
    for (std::size_t i = 0; i < run.size();) {
        const auto start = i;
        const auto script = run[i].script;
        while (i < run.size() && run[i].script == script) ++i;
        if (script == Script::Han && i < run.size() && isHiragana(run[i].base)) {
            // A leading particle ends the bunsetsu. Otherwise treat following
            // hiragana as okurigana and keep it with the kanji stem.
            auto suffix = japaneseSuffix(run.subspan(i));
            if (suffix) {
                do {
                    i += suffix;
                    suffix = japaneseSuffix(run.subspan(i));
                } while (suffix);
            } else {
                while (i < run.size() && isHiragana(run[i].base)) ++i;
            }
        }
        out.push_back(glyphRange(run.subspan(start, i - start)));
    }
}

inline bool allSpace(std::wstring_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto scalar = read(text, i);
        if (!isSpace(scalar.value)) return false;
        i = scalar.end;
    }
    return true;
}

inline std::optional<std::vector<TextRange>> overrideRanges(
    std::wstring_view text, std::span<const std::wstring_view> overridePieces,
    std::span<const TextRange> graphemeRanges) {
    if (overridePieces.empty()) return std::nullopt;
    std::vector<TextRange> result;
    std::size_t start = 0;
    std::size_t glyph = 0;
    for (auto piece : overridePieces) {
        if (piece.size() > text.size() - start || text.substr(start, piece.size()) != piece) {
            return std::nullopt;
        }
        if (piece.empty()) continue;
        const auto end = start + piece.size();
        const auto first = glyph;
        while (glyph < graphemeRanges.size() && graphemeRanges[glyph].end < end) ++glyph;
        if (glyph == graphemeRanges.size() || graphemeRanges[glyph++].end != end) return std::nullopt;

        auto firstWord = first;
        auto lastWord = glyph;
        const auto isBlank = [&](std::size_t i) { return isSpace(read(text, graphemeRanges[i].start).value); };
        while (firstWord < lastWord && isBlank(firstWord)) ++firstWord;
        while (lastWord > firstWord && isBlank(lastWord - 1)) --lastWord;
        const auto wordStart = firstWord == glyph ? end : graphemeRanges[firstWord].start;
        const auto wordEnd = lastWord == firstWord ? wordStart : graphemeRanges[lastWord - 1].end;
        if (start < wordStart) result.push_back({start, wordStart});
        if (wordStart < wordEnd) result.push_back({wordStart, wordEnd});
        if (wordEnd < end) result.push_back({wordEnd, end});
        start = end;
    }
    if (!coversText(result, text.size())) return std::nullopt;
    return result;
}

inline bool allTailPunctuation(std::wstring_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto glyph = read(text, i);
        if (!isTailPunctuation(glyph.value) && !isExtend(glyph.value)) return false;
        i = glyph.end;
    }
    return true;
}

inline bool alphabeticEdge(std::wstring_view text, bool back) {
    if (back) {
        std::size_t end = text.size();
        while (end) {
            auto i = end - 1;
            if (i && isLowSurrogate(text[i]) && isHighSurrogate(text[i - 1])) --i;
            const auto ch = read(text, i).value;
            if (!isExtend(ch)) return scriptOf(ch) == Script::Alphabetic;
            end = i;
        }
        return false;
    }
    const auto ch = read(text, 0).value;
    return scriptOf(ch) == Script::Alphabetic;
}

inline std::vector<TextRange> stickyUnits(std::wstring_view text, std::span<const TextRange> ranges,
                                          bool contractions) {
    if (!coversText(ranges, text.size())) return fallbackGraphemes(text);
    std::vector<TextRange> out;
    out.reserve(ranges.size());
    const auto view = [&](TextRange range) { return text.substr(range.start, range.size()); };
    for (std::size_t i = 0; i < ranges.size(); ++i) {
        const auto range = ranges[i];
        const auto piece = view(range);
        if (!out.empty()) {
            const auto previous = view(out.back());
            const auto first = read(piece, 0);
            if (contractions && isApostrophe(first.value) && alphabeticEdge(previous, true)) {
                if (first.end < piece.size() && alphabeticEdge(piece.substr(first.end), false)) {
                    out.back().end = range.end;
                    continue;
                }
                if (first.end == piece.size() && i + 1 < ranges.size() &&
                    alphabeticEdge(view(ranges[i + 1]), false)) {
                    out.back().end = ranges[++i].end;
                    continue;
                }
            }
            if (!allSpace(previous) && allTailPunctuation(piece)) {
                out.back().end = range.end;
                continue;
            }
        }
        out.push_back(range);
    }
    return out;
}

inline std::vector<TextRange> wordRanges(std::wstring_view text,
                                        std::span<const std::wstring_view> overridePieces,
                                        std::span<const TextRange> ranges, IcuBreaks& icu) {
    if (auto overrides = overrideRanges(text, overridePieces, ranges)) return std::move(*overrides);
    const auto glyphs = classify(text, ranges);
    std::vector<TextRange> out;
    for (std::size_t i = 0; i < glyphs.size();) {
        const auto start = i++;
        const auto script = glyphs[start].script;
        if (isCJ(script)) {
            bool japanese = script == Script::Kana;
            while (i < glyphs.size() && isCJ(glyphs[i].script)) {
                japanese = japanese || glyphs[i].script == Script::Kana;
                ++i;
            }
            const auto run = std::span(glyphs).subspan(start, i - start);
            if (!japanese) segmentChinese(run, out);
            else if (!appendIcuWords(text, run, icu, true, out)) fallbackJapanese(run, out);
            continue;
        }
        if (script == Script::Alphabetic) {
            while (i < glyphs.size()) {
                const auto base = glyphs[i].base;
                if (isApostrophe(base) || isHyphen(base)) {
                    if (i + 1 == glyphs.size() || glyphs[i + 1].script != script) break;
                    i += 2;
                } else if (glyphs[i].script == script) {
                    ++i;
                } else {
                    break;
                }
            }
        } else if (script != Script::Other) {
            while (i < glyphs.size() && glyphs[i].script == script) ++i;
        }
        const auto run = std::span(glyphs).subspan(start, i - start);
        if (script != Script::Dictionary || !appendIcuWords(text, run, icu, false, out)) {
            if (script == Script::Dictionary) {
                for (const auto& glyph : run) out.push_back(glyph.range);
            } else {
                out.push_back(glyphRange(run));
            }
        }
    }
    if (!coversText(out, text.size())) return {ranges.begin(), ranges.end()};
    return stickyUnits(text, out, true);
}

} // namespace segment_detail

// Auto mode can load Windows ICU. Use only outside loader-lock callbacks.
inline std::vector<TextRange> segmentGraphemes(std::wstring_view text, IcuMode mode = IcuMode::Auto) {
    segment_detail::IcuBreaks icu(mode);
    return segment_detail::graphemes(text, icu);
}

inline std::vector<TextRange> buildStickyLayoutUnits(std::wstring_view text,
                                                     std::span<const TextRange> ranges) {
    return segment_detail::stickyUnits(text, ranges, true);
}

inline std::string wordSegmentationKey(std::span<const TextRange> ranges) {
    std::string key;
    for (auto range : ranges) {
        if (!key.empty()) key += ',';
        key += std::to_string(range.size());
    }
    return key;
}

// Like segmentGraphemes, Auto mode requires a caller outside the loader lock.
inline std::vector<TextRange> segmentWords(std::wstring_view text,
                                           std::span<const std::wstring_view> overridePieces = {},
                                           IcuMode mode = IcuMode::Auto) {
    segment_detail::IcuBreaks icu(mode);
    const auto ranges = segment_detail::graphemes(text, icu);
    return segment_detail::wordRanges(text, overridePieces, ranges, icu);
}

} // namespace caption::lyrics
