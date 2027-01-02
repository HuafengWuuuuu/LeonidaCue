#pragma once

#include "lyric_segments.hpp"

#include <algorithm>
#include <cmath>

namespace caption::lyrics {

using LyricMs = std::int64_t;

enum class LineLength { Micro, Short, Normal };
enum class LineTransition { None, Fast, Normal };
enum class WordReveal { Instant, Timed };

struct RenderHints {
    LineLength length;
    LineTransition lineTransition;
    WordReveal wordReveal;
    LyricMs minRenderMs;
    LyricMs wordLookaheadMs;
};

constexpr RenderHints computeRenderHints(LyricMs durationMs) {
    if (durationMs < 100) return {LineLength::Micro, LineTransition::None, WordReveal::Instant, 67, 0};
    if (durationMs < 180) return {LineLength::Short, LineTransition::Fast, WordReveal::Timed, 0, 80};
    return {LineLength::Normal, LineTransition::Normal, WordReveal::Timed, 0, 150};
}

struct TimingSlice {
    TextRange range;
    LyricMs startMs;
    LyricMs endMs;
};

struct TimedWord {
    std::wstring_view text;
    LyricMs startMs;
    LyricMs endMs;
};

struct TimedLayoutUnit {
    TextRange range;
    LyricMs startMs;
    LyricMs endMs;
    std::vector<TimingSlice> slices;
};

struct EstimatedTimingOptions {
    double durationRatio = 0.90;
    LyricMs maxReadingMs = 8000;
    LyricMs minGraphemeMs = 16;
};

struct EstimatedTiming {
    std::vector<TimingSlice> slices;
    bool estimatedWordTiming = true;
    bool instant = false;
};

namespace timing_detail {

constexpr LyricMs duration(LyricMs start, LyricMs end) {
    if (end <= start) return 0;
    const auto distance = static_cast<std::uint64_t>(end) - static_cast<std::uint64_t>(start);
    return static_cast<LyricMs>((std::min)(distance,
        static_cast<std::uint64_t>((std::numeric_limits<LyricMs>::max)())));
}

inline LyricMs scaledDuration(LyricMs durationMs, long double ratio) {
    if (ratio <= 0) return 0;
    if (ratio >= 1) return durationMs;
    const auto scaled = durationMs * ratio;
    // Conversion to double on MSVC can round INT64_MAX up to 2^63.
    return scaled >= static_cast<long double>(durationMs) ? durationMs : static_cast<LyricMs>(scaled);
}

inline std::vector<double> estimateWeights(std::wstring_view text, std::span<const TextRange> words,
                                           std::span<const TextRange> glyphs) {
    using namespace segment_detail;
    std::vector<double> weights(glyphs.size(), 0);
    std::size_t first = 0;
    for (auto word : words) {
        auto end = first;
        std::size_t otherCount = 0;
        while (end < glyphs.size() && glyphs[end].start < word.end) {
            const auto ch = read(text, glyphs[end].start).value;
            if (isHan(ch) || isKana(ch) || isHangul(ch)) weights[end] = 1.0;
            else if (!isSilent(ch)) ++otherCount;
            ++end;
        }
        if (otherCount) {
            const auto weight = 1.0 / static_cast<double>(otherCount) + 0.15;
            for (auto i = first; i < end; ++i) {
                if (!weights[i] && !isSilent(read(text, glyphs[i].start).value)) weights[i] = weight;
            }
        }
        first = end;
    }
    return weights;
}

inline EstimatedTiming estimate(std::wstring_view text, std::span<const TextRange> words,
                                std::span<const TextRange> glyphs, LyricMs lineStartMs,
                                LyricMs lineEndMs, const EstimatedTimingOptions& options) {
    const auto weights = estimateWeights(text, words, glyphs);
    double totalWeight = 0;
    std::size_t weightedCount = 0;
    for (const auto weight : weights) {
        totalWeight += weight;
        if (weight > 0) ++weightedCount;
    }

    const auto ratio = std::isfinite(options.durationRatio) ? options.durationRatio : 0.90;
    const auto lineDuration = duration(lineStartMs, lineEndMs);
    const auto effective = (std::min)(scaledDuration(lineDuration, ratio),
                                      (std::max)(LyricMs{0}, options.maxReadingMs));
    const auto minimum = (std::max)(LyricMs{1}, options.minGraphemeMs);
    EstimatedTiming result;
    result.instant = lineDuration < computeRenderHints(lineDuration).minRenderMs ||
                     !weightedCount || weightedCount > static_cast<std::uint64_t>(effective / minimum);
    result.slices.reserve(glyphs.size());
    LyricMs elapsed = 0;
    double cumulative = 0;
    for (std::size_t i = 0; i < glyphs.size(); ++i) {
        const auto startMs = lineStartMs + elapsed;
        if (!result.instant && weights[i] > 0) {
            cumulative += weights[i];
            --weightedCount;
            const auto target = weightedCount ? scaledDuration(effective, cumulative / totalWeight) : effective;
            const auto latest = effective - static_cast<LyricMs>(weightedCount) * minimum;
            elapsed = std::clamp(target, elapsed + minimum, latest);
        }
        result.slices.push_back({glyphs[i], startMs, lineStartMs + elapsed});
    }
    return result;
}

// Compact code-unit indices are comparable across the two sources even when
// their whitespace differs. Retain the original offsets for display slices.
struct CompactText {
    std::wstring units;
    std::vector<std::size_t> offsets;
};

inline CompactText compactText(std::wstring_view text) {
    using namespace segment_detail;
    CompactText compact;
    for (std::size_t i = 0; i < text.size();) {
        const auto scalar = read(text, i);
        if (!isSpace(scalar.value)) {
            compact.units.append(text.substr(i, scalar.end - i));
            while (i < scalar.end) compact.offsets.push_back(i++);
        }
        i = scalar.end;
    }
    return compact;
}

// Matching external slices to original text preserves both timestamps of
// each nonblank fragment, including overlaps supplied by the source.
inline std::optional<std::vector<TimingSlice>> matchTimedWords(
    const CompactText& compact, std::span<const TimedWord> timedWords) {
    std::vector<TimingSlice> slices;
    std::size_t cursor = 0;
    for (const auto& word : timedWords) {
        auto token = compactText(word.text).units;
        if (token.empty()) continue;
        if (token.size() > compact.units.size() - cursor ||
            compact.units.compare(cursor, token.size(), token) != 0 ||
            word.endMs < word.startMs ||
            (!slices.empty() && (word.startMs < slices.back().startMs || word.endMs < slices.back().endMs))) {
            return std::nullopt;
        }
        const auto start = compact.offsets[cursor];
        cursor += token.size();
        const auto end = compact.offsets[cursor - 1] + 1;
        slices.push_back({{start, end}, word.startMs, word.endMs});
    }
    if (cursor != compact.units.size() || slices.empty()) return std::nullopt;
    return slices;
}

// Condition: every slice is contained in one of the supplied ranges.
inline std::vector<TimedLayoutUnit> layoutFromSlices(std::span<const TextRange> ranges,
                                                     std::span<const TimingSlice> slices,
                                                     LyricMs firstMs) {
    std::vector<TimedLayoutUnit> result;
    result.reserve(ranges.size());
    auto next = slices.begin();
    auto edge = firstMs;
    for (auto range : ranges) {
        const auto start = next;
        while (next != slices.end() && next->range.start < range.end) ++next;
        if (next == start) {
            result.push_back({range, edge, edge, {}});
        } else {
            edge = (next - 1)->endMs;
            result.push_back({range, start->startMs, edge, {start, next}});
        }
    }
    return result;
}

} // namespace timing_detail

inline EstimatedTiming buildEstimatedTiming(std::wstring_view text, LyricMs lineStartMs,
                                             LyricMs lineEndMs, const EstimatedTimingOptions& options = {},
                                             std::span<const std::wstring_view> overridePieces = {},
                                             IcuMode mode = IcuMode::Auto) {
    segment_detail::IcuBreaks icu(mode);
    const auto glyphs = segment_detail::graphemes(text, icu);
    const auto words = segment_detail::wordRanges(text, overridePieces, glyphs, icu);
    return timing_detail::estimate(text, words, glyphs, lineStartMs, lineEndMs, options);
}

inline std::optional<std::vector<TimedLayoutUnit>> alignTimedWordsToSegments(
    std::wstring_view text, std::span<const TextRange> segments, std::span<const TimedWord> timedWords) {
    if (!coversText(segments, text.size())) return std::nullopt;
    const auto compact = timing_detail::compactText(text);
    const auto slices = timing_detail::matchTimedWords(compact, timedWords);
    if (!slices) return std::nullopt;

    std::vector<TextRange> merged;
    merged.reserve(segments.size());
    std::size_t offset = 0;
    std::size_t semantic = 0;
    std::size_t timed = 0;
    for (std::size_t i = 0; i < segments.size();) {
        const auto start = segments[i].start;
        auto end = segments[i++].end;
        const auto advanceSemantic = [&] {
            while (offset < compact.offsets.size() && compact.offsets[offset] < end) ++offset;
        };
        advanceSemantic();
        if (offset != semantic) {
            // Consume the shorter side until both reach the same nonblank
            // boundary. Whitespace after this boundary stays independent.
            auto timedEnd = (*slices)[timed++].range.end;
            for (;;) {
                const auto semanticEnd = compact.offsets[offset - 1] + 1;
                if (semanticEnd == timedEnd) break;
                if (semanticEnd < timedEnd) {
                    end = segments[i++].end;
                    advanceSemantic();
                } else {
                    timedEnd = (*slices)[timed++].range.end;
                }
            }
            semantic = offset;
        }
        merged.push_back({start, end});
    }
    return timing_detail::layoutFromSlices(merged, *slices, slices->front().startMs);
}

} // namespace caption::lyrics
