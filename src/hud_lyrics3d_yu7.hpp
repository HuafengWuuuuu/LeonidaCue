#pragma once

#include "hud_layer.hpp"
#include "lyrics3d_state.hpp"
#include "lyrics3d_telemetry.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <memory>
#include <limits>
#include <new>
#include <type_traits>
#include <numbers>
#include <span>
#include <string>
#include <vector>

namespace caption {

struct Lyrics3DItem;
struct Lyrics3DMetrics;

namespace yu7 {

struct Palette {
    uint32_t centerLit{};      // 已唱主词高光核心色
    uint32_t centerUnlit{};    // 未唱主词底色
    uint32_t centerGlow{};     // 主词外发光光晕色
    uint32_t subline{};        // 下一句预览色
    uint32_t wingCore{};       // 侧翼清晰层字芯色
    uint32_t wingHalo{};       // 侧翼清晰层霓虹外晕色
    uint32_t wingMid{};        // 侧翼中景层色
    uint32_t wingBokeh{};      // 侧翼近景放大模糊遮罩层色
    uint32_t sparkle{};        // 逐字上升星光微粒色
    uint32_t ambientBar{};     // 底部天际氛围光带色
};

inline constexpr std::array<Palette, 4> kPalettes{{
    // 0: 落日玫瑰红 (Rose Crimson)
    {0xFFFFFF, 0xFFB0C8, 0xFF3370, 0xF59AB5, 0xFFF2F6, 0xFF4D88, 0xFF6B96, 0xE61E5C, 0xFFE8F2, 0xFF2B6B},
    // 1: 霓虹电光紫 (Electric Violet)
    {0xF6EEFF, 0x7CE8FF, 0xA855F7, 0x75DDF5, 0xF4EBFF, 0xB86BFF, 0xC084FC, 0x8E3DFF, 0xD2F7FF, 0x8B3DFF},
    // 2: 罪城冰川蓝 (Vice Cyan)
    {0xF5FEFF, 0x9CB8FF, 0x22D3EE, 0x85D4F0, 0xE8FEFF, 0x38E4F5, 0x5EEAD4, 0x0EA5C6, 0xE0FBFF, 0x06B6D4},
    // 3: 莱奥尼达琥珀金 (Leonida Amber)
    {0xFFFDF2, 0xFFBA8A, 0xF59E0B, 0xF2B97E, 0xFFF8E6, 0xFF9F38, 0xFBBF24, 0xD96B08, 0xFFF7D6, 0xF97316},
}};

inline void rgbFloats(uint32_t rgb, float& r, float& g, float& b) {
    r = float((rgb >> 16) & 255) / 255.f;
    g = float((rgb >> 8) & 255) / 255.f;
    b = float(rgb & 255) / 255.f;
}

inline uint32_t lerpRgb(uint32_t a, uint32_t b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    const auto ch = [&](int shift) -> uint32_t {
        const float va = float((a >> shift) & 255);
        const float vb = float((b >> shift) & 255);
        return uint32_t(std::clamp(int(std::lround(std::lerp(va, vb, t))), 0, 255)) << shift;
    };
    return ch(16) | ch(8) | ch(0);
}

inline uint64_t splitMix64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

inline float hash01(uint64_t seed) {
    return float(splitMix64(seed) >> 40) * (1.f / 16777216.f);
}

inline float easeOutCubic(float t) {
    t = std::clamp(t, 0.f, 1.f);
    const float u = 1.f - t;
    return 1.f - u * u * u;
}

inline bool isCjk(wchar_t c) {
    return (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) ||
           (c >= 0x3040 && c <= 0x30FF) || (c >= 0xAC00 && c <= 0xD7AF);
}

inline bool hasAnyCjk(std::wstring_view s) {
    for (wchar_t c : s) if (isCjk(c)) return true;
    return false;
}

inline bool hasAnyLatin(std::wstring_view s) {
    for (wchar_t c : s) if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z')) return true;
    return false;
}

inline std::wstring stripNotes(std::wstring_view s) {
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\t' || s.front() == L'\u266A' || s.front() == L'\r' || s.front() == L'\n'))
        s.remove_prefix(1);
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t' || s.back() == L'\u266A' || s.back() == L'\r' || s.back() == L'\n'))
        s.remove_suffix(1);
    return std::wstring(s);
}

// ============================================================================
// Private DirectWrite Bilingual Art Font Bank (Chinese Editorial Serif + English Calligraphy)
// ============================================================================
class ArtFontBank final : private IDWriteTextRenderer {
    template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
public:
    struct ArtFace {
        ComPtr<IDWriteFontCollection1> collection;
        std::wstring family;
        DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL;
        DWRITE_FONT_STYLE style = DWRITE_FONT_STYLE_NORMAL;
        float opticalScale = 1.f;
        float scaleX = 1.f;
        const wchar_t* locale = L"en-US";
        bool attempted{};
        bool loaded{};
    };

    void ensureLoaded(const std::shared_ptr<const TypefaceResources>& resources) {
        if (initialized_ && resources_ == resources) return;
        reset();
        factory_ = DWriteFonts::createFactory();
        if (!factory_) return;

        // Build fallback chain so mixed punctuation / musical notes / rare glyphs render cleanly!
        const auto* baseFonts = resources ? resources->privateFonts() : nullptr;
        fallback_ = baseFonts && baseFonts->fallback
            ? baseFonts->fallback
            : DWriteFonts::createSystemFallback(*factory_);

        fontRoots_ = locateFontRoots();
        resources_ = resources;
        initialized_ = true;
    }

    bool availableEn(int slot) {
        if (slot <= 0 || slot >= int(enFaces_.size())) return false;
        auto& face = enFaces_[size_t(slot)];
        if (!face.attempted) loadEnSlot(slot);
        return face.loaded;
    }
    bool availableZh(int slot) {
        if (slot <= 0 || slot >= int(zhFaces_.size())) return false;
        auto& face = zhFaces_[size_t(slot)];
        if (!face.attempted) loadZhSlot(slot);
        return face.loaded;
    }
    bool available(int slot) { return availableEn(slot); }

    bool renderEn(int slot, const std::wstring& text, float basePx, int maxWidth,
                  int& outW, int& outH, std::vector<uint8_t>& outRgba) {
        if (!availableEn(slot)) return false;
        return renderFace(enFaces_[size_t(slot)], text, basePx, maxWidth, outW, outH, outRgba);
    }
    bool renderZh(int slot, const std::wstring& text, float basePx, int maxWidth,
                  int& outW, int& outH, std::vector<uint8_t>& outRgba) {
        if (!availableZh(slot)) return false;
        return renderFace(zhFaces_[size_t(slot)], text, basePx, maxWidth, outW, outH, outRgba);
    }
    bool render(int slot, const std::wstring& text, float basePx, int maxWidth,
                int& outW, int& outH, std::vector<uint8_t>& outRgba) {
        return renderEn(slot, text, basePx, maxWidth, outW, outH, outRgba);
    }

    void reset() {
        for (auto& f : enFaces_) f = {};
        for (auto& f : zhFaces_) f = {};
        fallback_.Reset();
        factory_.reset();
        fontRoots_.clear();
        resources_.reset();
        initialized_ = false;
    }

private:
    void loadEnSlot(int slot) {
        auto& face = enFaces_[size_t(slot)];
        face.attempted = true;
        if (!factory_) return;
        struct Spec {
            int slot;
            const wchar_t* filename;
            DWRITE_FONT_WEIGHT weight;
            DWRITE_FONT_STYLE style;
            float opticalScale;
            float scaleX;
        };
        static constexpr std::array<Spec, 4> kEnSpecs{{
            {lyrics3d::Yu7FontPlayfair,   L"PlayfairDisplay-Italic.ttf", DWRITE_FONT_WEIGHT_BOLD,   DWRITE_FONT_STYLE_ITALIC, 1.12f, 1.00f},
            {lyrics3d::Yu7FontDancing,    L"DancingScript.ttf",          DWRITE_FONT_WEIGHT_BOLD,   DWRITE_FONT_STYLE_NORMAL, 1.24f, 1.00f},
            {lyrics3d::Yu7FontGreatVibes, L"GreatVibes-Regular.ttf",     DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, 1.38f, 1.00f},
            {lyrics3d::Yu7FontParisienne, L"Parisienne-Regular.ttf",     DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, 1.28f, 1.00f},
        }};
        for (const auto& sp : kEnSpecs) {
            if (sp.slot != slot) continue;
            loadOptional(face, sp.filename, sp.weight, sp.style, sp.opticalScale, sp.scaleX, L"en-US");
            return;
        }
    }

    void loadZhSlot(int slot) {
        auto& face = zhFaces_[size_t(slot)];
        face.attempted = true;
        if (!factory_) return;
        if (slot == lyrics3d::Yu7ZhSkySerif || slot == lyrics3d::Yu7ZhCinemaSerif) {
            const int peerIdx = (slot == lyrics3d::Yu7ZhSkySerif) ? int(lyrics3d::Yu7ZhCinemaSerif) : int(lyrics3d::Yu7ZhSkySerif);
            if (zhFaces_[size_t(peerIdx)].loaded) {
                face = zhFaces_[size_t(peerIdx)];
                face.attempted = true;
                if (slot == lyrics3d::Yu7ZhSkySerif) {
                    face.weight = DWRITE_FONT_WEIGHT_BLACK;
                    face.opticalScale = 1.12f;
                    face.scaleX = 0.86f;
                } else {
                    face.weight = DWRITE_FONT_WEIGHT_BOLD;
                    face.opticalScale = 1.06f;
                    face.scaleX = 0.96f;
                }
                return;
            }
            const bool sky = slot == lyrics3d::Yu7ZhSkySerif;
            loadOptional(face, L"NotoSerifSC-VF.ttf", sky ? DWRITE_FONT_WEIGHT_BLACK : DWRITE_FONT_WEIGHT_BOLD,
                         DWRITE_FONT_STYLE_NORMAL, sky ? 1.12f : 1.06f, sky ? 0.86f : 0.96f, L"zh-CN");
        } else if (slot == lyrics3d::Yu7ZhXiaoWei) {
            loadOptional(face, L"ZCOOLXiaoWei-Regular.ttf", DWRITE_FONT_WEIGHT_NORMAL,
                         DWRITE_FONT_STYLE_NORMAL, 1.14f, 0.94f, L"zh-CN");
        } else if (slot == lyrics3d::Yu7ZhWenKai) {
            loadOptional(face, L"LXGWWenKai-Medium.ttf", DWRITE_FONT_WEIGHT_MEDIUM,
                         DWRITE_FONT_STYLE_NORMAL, 1.08f, 1.00f, L"zh-CN");
        }
    }
    bool renderFace(const ArtFace& face, const std::wstring& text, float basePx, int maxWidth,
                    int& outW, int& outH, std::vector<uint8_t>& outRgba) {
        if (!factory_ || !face.loaded || text.empty() || maxWidth <= 0 ||
            text.size() > std::numeric_limits<UINT32>::max()) return false;
        const float px = basePx * face.opticalScale;
        if (!std::isfinite(px) || px <= 0.f || !std::isfinite(face.scaleX)) return false;
        const float sx = std::clamp(face.scaleX, 0.65f, 1.25f);
        const float layoutMaxW = float(maxWidth) / sx;

        ComPtr<IDWriteTextFormat> fmt;
        if (FAILED(factory_->CreateTextFormat(face.family.c_str(), face.collection.Get(),
                                              face.weight, face.style, DWRITE_FONT_STRETCH_NORMAL,
                                              px, face.locale, &fmt))) {
            return false;
        }
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);

        ComPtr<IDWriteTextLayout> layout;
        if (FAILED(factory_->CreateTextLayout(text.data(), UINT32(text.size()), fmt.Get(),
                                              layoutMaxW, 0.f, &layout))) {
            return false;
        }
        ComPtr<IDWriteTextLayout2> layout2;
        if (SUCCEEDED(layout.As(&layout2)) && fallback_) {
            layout2->SetFontFallback(fallback_.Get());
        }

        DWRITE_TEXT_METRICS tm{};
        DWRITE_OVERHANG_METRICS om{};
        if (FAILED(layout->GetMetrics(&tm))) return false;
        layout->GetOverhangMetrics(&om);

        if (!std::isfinite(tm.left) || !std::isfinite(tm.widthIncludingTrailingWhitespace) ||
            !std::isfinite(tm.height) || !std::isfinite(om.left) || !std::isfinite(om.right) ||
            !std::isfinite(om.top) || !std::isfinite(om.bottom)) return false;

        const int padX = 16 + int(std::ceil(std::clamp(std::max(om.left, om.right) * sx, 0.f, 40.f)));
        const int padY = 10 + int(std::ceil(std::clamp(std::max(om.top, om.bottom), 0.f, 32.f)));
        const int contentW = int(std::ceil(std::clamp(tm.widthIncludingTrailingWhitespace * sx, 8.f, 1400.f)));
        const int contentH = int(std::ceil(std::clamp(tm.height, 8.f, 420.f)));
        outW = std::min(1400, contentW + 2 * padX);
        outH = std::min(420, contentH + 2 * padY);

        bufW_ = outW;
        bufH_ = outH;
        curScaleX_ = sx;
        alphaBuf_.assign(size_t(bufW_) * bufH_, 0);

        const float originX = float(padX) / sx - tm.left;
        const float originY = float(padY);
        if (FAILED(layout->Draw(factory_.get(), this, originX, originY))) return false;

        // Trim fully-transparent margins down to a crisp 3px breathing border so calligraphy swashes never clip
        // while keeping Dual-mode vertical stacking tight & full-sized!
        int minX = bufW_, maxX = -1, minY = bufH_, maxY = -1;
        for (int y = 0; y < bufH_; ++y) {
            const uint8_t* row = alphaBuf_.data() + size_t(y) * bufW_;
            for (int x = 0; x < bufW_; ++x) {
                if (row[x] > 2) {
                    if (x < minX) minX = x;
                    if (x > maxX) maxX = x;
                    if (y < minY) minY = y;
                    if (y > maxY) maxY = y;
                }
            }
        }
        if (maxX < minX || maxY < minY) return false;
        const int cropX0 = std::max(0, minX - 4);
        const int cropY0 = std::max(0, minY - 3);
        const int cropX1 = std::min(bufW_, maxX + 5);
        const int cropY1 = std::min(bufH_, maxY + 4);
        outW = cropX1 - cropX0;
        outH = cropY1 - cropY0;
        outRgba.resize(size_t(outW) * outH * 4);
        for (int y = 0; y < outH; ++y) {
            const uint8_t* srcRow = alphaBuf_.data() + size_t(cropY0 + y) * bufW_ + cropX0;
            uint8_t* dstRow = outRgba.data() + size_t(y) * outW * 4;
            for (int x = 0; x < outW; ++x) {
                dstRow[x * 4 + 0] = 255;
                dstRow[x * 4 + 1] = 255;
                dstRow[x * 4 + 2] = 255;
                dstRow[x * 4 + 3] = srcRow[x];
            }
        }
        return true;
    }

    static std::vector<std::filesystem::path> locateFontRoots() {
        std::vector<std::filesystem::path> candidates;
        wchar_t modPath[MAX_PATH]{};
        // 1. Resolve exact directory of the current module (supports both flat plugins/ and VISE packages/leonidacue/plugins/)
        HMODULE selfMod = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(&locateFontRoots), &selfMod) &&
            selfMod && GetModuleFileNameW(selfMod, modPath, MAX_PATH)) {
            auto p = std::filesystem::path(modPath).parent_path();
            candidates.push_back(p / L"LeonidaCue" / L"fonts");
            candidates.push_back(p / L"fonts");
            candidates.push_back(p.parent_path() / L"fonts");
            candidates.push_back(p.parent_path() / L"third_party" / L"fonts");
        }
        // 2. Relative to host executable
        if (GetModuleFileNameW(nullptr, modPath, MAX_PATH)) {
            auto p = std::filesystem::path(modPath).parent_path();
            candidates.push_back(p / L"plugins" / L"LeonidaCue" / L"fonts");
            candidates.push_back(p / L"packages" / L"leonidacue" / L"plugins" / L"LeonidaCue" / L"fonts");
            candidates.push_back(p / L"fonts");
            candidates.push_back(p.parent_path() / L"third_party" / L"fonts");
        }

        return candidates;
    }

    void loadOptional(ArtFace& out, const wchar_t* filename,
                      DWRITE_FONT_WEIGHT weight, DWRITE_FONT_STYLE style,
                      float opticalScale, float scaleX, const wchar_t* locale) {
        for (const auto* folder : {L"panorama", L"yu7"}) {
            for (const auto& root : fontRoots_) {
                const auto path = root / folder / filename;
                std::error_code ec;
                if (!std::filesystem::is_regular_file(path, ec)) continue;
                loadOne(out, path, weight, style, opticalScale, scaleX, locale);
                if (out.loaded) return;
                out.collection.Reset();
            }
        }
    }

    void loadOne(ArtFace& out, const std::filesystem::path& filePath,
                 DWRITE_FONT_WEIGHT weight, DWRITE_FONT_STYLE style,
                 float opticalScale, float scaleX, const wchar_t* locale) {
        std::error_code ec;
        const auto abs = std::filesystem::absolute(filePath, ec);
        if (ec) return;
        ComPtr<IDWriteFontFile> file;
        ComPtr<IDWriteFontSetBuilder> builder;
        ComPtr<IDWriteFontSetBuilder1> builder1;
        ComPtr<IDWriteFontSet> set;
        if (FAILED(factory_->CreateFontFileReference(abs.c_str(), nullptr, &file)) ||
            FAILED(factory_->CreateFontSetBuilder(&builder)) ||
            FAILED(builder.As(&builder1)) ||
            FAILED(builder1->AddFontFile(file.Get())) ||
            FAILED(builder1->CreateFontSet(&set)) ||
            FAILED(factory_->CreateFontCollectionFromFontSet(set.Get(), &out.collection))) {
            return;
        }
        ComPtr<IDWriteFontFamily> family;
        ComPtr<IDWriteLocalizedStrings> names;
        if (FAILED(out.collection->GetFontFamily(0, &family)) || FAILED(family->GetFamilyNames(&names))) return;
        UINT32 idx = 0, len = 0;
        BOOL found = FALSE;
        if (FAILED(names->FindLocaleName(L"en-us", &idx, &found))) return;
        if (!found) idx = 0;
        if (FAILED(names->GetStringLength(idx, &len)) || !len) return;
        out.family.resize(size_t(len) + 1);
        if (FAILED(names->GetString(idx, out.family.data(), len + 1))) return;
        out.family.resize(len);
        out.weight = weight;
        out.style = style;
        out.opticalScale = opticalScale;
        out.scaleX = scaleX;
        out.locale = locale;
        out.loaded = true;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IDWritePixelSnapping) || iid == __uuidof(IDWriteTextRenderer)) {
            *result = static_cast<IDWriteTextRenderer*>(this);
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* d) override { *d = TRUE; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* m) override { *m = {curScaleX_, 0, 0, 1, 0, 0}; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* dpi) override { *dpi = 1.f; return S_OK; }
    HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*, IUnknown*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*, IUnknown*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL, IUnknown*) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE DrawGlyphRun(void* ctx, FLOAT x, FLOAT y, DWRITE_MEASURING_MODE measuring,
                                           const DWRITE_GLYPH_RUN* run, const DWRITE_GLYPH_RUN_DESCRIPTION*, IUnknown*) noexcept override try {
        if (!ctx || !run || !std::isfinite(x) || !std::isfinite(y) ||
            !std::isfinite(curScaleX_) || bufW_ <= 0 || bufH_ <= 0 ||
            alphaBuf_.size() != uint64_t(bufW_) * bufH_) return E_INVALIDARG;
        if (!run->glyphCount) return S_OK;
        if (!run->fontFace || !run->glyphIndices || !std::isfinite(run->fontEmSize) ||
            run->fontEmSize <= 0.f) return E_INVALIDARG;
        for (UINT32 i = 0; i < run->glyphCount; ++i) {
            if (!run->glyphIndices[i] ||
                (run->glyphAdvances && !std::isfinite(run->glyphAdvances[i])) ||
                (run->glyphOffsets && (!std::isfinite(run->glyphOffsets[i].advanceOffset) ||
                                       !std::isfinite(run->glyphOffsets[i].ascenderOffset)))) return E_FAIL;
        }

        const DWRITE_MATRIX mat{curScaleX_, 0, 0, 1, 0, 0};
        ComPtr<IDWriteGlyphRunAnalysis> analysis;
        auto hr = static_cast<IDWriteFactory3*>(ctx)->CreateGlyphRunAnalysis(
            run, &mat, DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, measuring,
            DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, x, y, &analysis);
        if (FAILED(hr)) return hr;
        RECT bounds{};
        hr = analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &bounds);
        if (FAILED(hr)) return hr;
        const RECT target{0, 0, bufW_, bufH_};
        RECT clipped{};
        if (!IntersectRect(&clipped, &bounds, &target)) return S_OK;
        const auto rw = uint64_t(int64_t(clipped.right) - clipped.left);
        const auto rh = uint64_t(int64_t(clipped.bottom) - clipped.top);
        const uint64_t bytes = rw * rh;
        if (bytes > rasterByteLimit || bytes > std::numeric_limits<UINT32>::max()) return E_OUTOFMEMORY;
        if (cov_.size() < bytes) cov_.resize(size_t(bytes));
        hr = analysis->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &clipped, cov_.data(), UINT32(bytes));
        if (FAILED(hr)) return hr;
        for (LONG py = clipped.top; py < clipped.bottom; ++py) {
            const uint8_t* srcRow = cov_.data() + size_t(py - clipped.top) * size_t(rw);
            uint8_t* dstRow = alphaBuf_.data() + size_t(py) * bufW_;
            for (LONG px = clipped.left; px < clipped.right; ++px) {
                const uint32_t a = srcRow[px - clipped.left];
                const uint32_t prior = dstRow[px];
                dstRow[px] = uint8_t(a + ((prior * (255u - a) + 127u) / 255u));
            }
        }
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (...) {
        return E_FAIL;
    }

    DWriteFonts::Factory factory_;
    ComPtr<IDWriteFontFallback> fallback_;
    std::vector<std::filesystem::path> fontRoots_;
    std::shared_ptr<const TypefaceResources> resources_;
    std::array<ArtFace, 5> enFaces_{};
    std::array<ArtFace, 5> zhFaces_{};
    std::vector<uint8_t> alphaBuf_;
    std::vector<uint8_t> cov_;
    int bufW_{}, bufH_{};
    float curScaleX_{1.f};
    bool initialized_{};
};

inline void collectTokens(std::wstring_view text, std::vector<std::wstring>& latin, std::vector<std::wstring>& cjk) {
    const auto ranges=lyrics::segmentWords(text);
    for(const auto range:lyrics::buildStickyLayoutUnits(text,ranges)){
        auto word=stripNotes(text.substr(range.start,range.size()));
        if(!word.empty())(hasAnyLatin(word)?latin:cjk).push_back(std::move(word));
    }
}

inline const LyricDisplayCue* panoramaNextCue(const Line& line){
    if(!line.lyricPresentation)return nullptr;
    const auto& snapshot=*line.lyricPresentation;
    for(size_t i=snapshot.current+1;i<snapshot.lines.size();++i)
        if(!snapshot.lines[i].first.empty())return &snapshot.lines[i];
    return nullptr;
}

inline float panoramaProgress(const lyrics::LyricPlan& plan,const LyricClock& clock,uint64_t now){
    if(clock.lineEndMs<=clock.lineStartMs)return 1.f;
    const auto progress=lyrics::evaluateLyricProgress(plan,clock.timelineMs(now));
    double revealed=0,total=0;
    for(size_t i=0;i<progress.size();++i){
        const auto length=plan.units()[i].range.size();
        revealed+=length*progress[i].progress;
        total+=length;
    }
    return total?float(revealed/total):1.f;
}

inline std::vector<std::wstring> extractWingWordsForCue(const Line& line, int desiredCount, uint64_t seedBase) {
    if (desiredCount <= 0) return {};
    std::vector<std::wstring> latin, cjk;
    auto pushLine = [&](const std::wstring& full, size_t originalAt) {
        if (full.empty()) return;
        if (originalAt && originalAt < full.size()) {
            collectTokens(stripNotes(std::wstring_view(full).substr(originalAt)), latin, cjk);
            if (originalAt > 1)
                collectTokens(stripNotes(std::wstring_view(full).substr(0, originalAt - 1)), latin, cjk);
        } else {
            collectTokens(stripNotes(full), latin, cjk);
        }
    };
    collectTokens(stripNotes(lyricBody(line)),latin,cjk);
    if(line.originalAt&&line.originalAt<line.text.size())
        collectTokens(stripNotes(std::wstring_view(line.text).substr(line.originalAt)),latin,cjk);
    if (latin.size() + cjk.size() < size_t(std::max(2, desiredCount / 2))) {
        if(const auto* next=panoramaNextCue(line)){
            collectTokens(stripNotes(next->first),latin,cjk);
            collectTokens(stripNotes(next->second),latin,cjk);
        }else pushLine(line.next, line.nextOriginalAt);
    }

    std::vector<std::wstring> pool;
    pool.reserve(latin.size() + cjk.size());
    if (!latin.empty() && !cjk.empty()) {
        size_t li = 0, ci = 0;
        while (li < latin.size() || ci < cjk.size()) {
            if (li < latin.size()) pool.push_back(latin[li++]);
            if (li < latin.size()) pool.push_back(latin[li++]);
            if (ci < cjk.size()) pool.push_back(cjk[ci++]);
        }
    } else if (!latin.empty()) {
        pool = std::move(latin);
    } else {
        pool = std::move(cjk);
    }
    if (pool.empty()) return {};

    std::vector<std::wstring> unique;
    unique.reserve(pool.size());
    for (const auto& w : pool) {
        if (std::ranges::find(unique, w) == unique.end()) unique.push_back(w);
    }
    if (unique.empty()) return {};
    for (size_t i = unique.size() - 1; i > 0; --i) {
        const size_t j = size_t(splitMix64(seedBase + uint64_t(i) * 31) % (i + 1));
        std::swap(unique[i], unique[j]);
    }
    std::vector<std::wstring> result;
    const int takeCount = std::min(desiredCount, int(unique.size()) * 2);
    result.reserve(size_t(takeCount));
    for (int i = 0; i < takeCount; ++i) result.push_back(unique[size_t(i) % unique.size()]);
    return result;
}

inline void boxBlurAlpha(const uint8_t* src, uint8_t* dst, std::vector<uint8_t>& tmp, int w, int h, int radius) {
    if (radius <= 0 || w <= 0 || h <= 0) {
        if (src != dst) std::copy_n(src, size_t(w) * h, dst);
        return;
    }
    radius = std::min(radius, std::max(w, h));
    tmp.resize(size_t(w) * h);
    const uint32_t win = uint32_t(2 * radius + 1);
    const uint32_t invWin = (1u << 16) / win + 1u;
    for (int y = 0; y < h; ++y) {
        const uint8_t* row = src + size_t(y) * w;
        uint8_t* out = tmp.data() + size_t(y) * w;
        int sum = int(row[0]) * (radius + 1);
        for (int x = 1; x <= radius; ++x) sum += row[std::min(x, w - 1)];
        for (int x = 0; x < w; ++x) {
            out[x] = uint8_t(std::min(255u, (uint32_t(sum) * invWin) >> 16));
            const int addX = std::min(x + radius + 1, w - 1);
            const int subX = std::max(x - radius, 0);
            sum += int(row[addX]) - int(row[subX]);
        }
    }
    for (int x = 0; x < w; ++x) {
        int sum = int(tmp[x]) * (radius + 1);
        for (int y = 1; y <= radius; ++y) sum += tmp[size_t(std::min(y, h - 1)) * w + x];
        for (int y = 0; y < h; ++y) {
            dst[size_t(y) * w + x] = uint8_t(std::min(255u, (uint32_t(sum) * invWin) >> 16));
            const int addY = std::min(y + radius + 1, h - 1);
            const int subY = std::max(y - radius, 0);
            sum += int(tmp[size_t(addY) * w + x]) - int(tmp[size_t(subY) * w + x]);
        }
    }
}

inline void gaussianBlurAlpha(const uint8_t* src, std::vector<uint8_t>& out, int w, int h, int radius,
                              std::vector<uint8_t>* scratch = nullptr) {
    out.resize(size_t(w) * h);
    if (radius <= 0) {
        std::copy_n(src, size_t(w) * h, out.data());
        return;
    }
    std::vector<uint8_t> localTmp;
    auto& tmp = scratch ? *scratch : localTmp;
    const int r1 = std::max(1, (radius * 2 + 1) / 3);
    const int r2 = std::max(1, radius - r1 / 2);
    boxBlurAlpha(src, out.data(), tmp, w, h, r1);
    boxBlurAlpha(out.data(), out.data(), tmp, w, h, r2);
}

inline void downsampleAlpha2x(const std::vector<uint8_t>& src, int w, int h,
                              std::vector<uint8_t>& dst, int& outW, int& outH) {
    outW = std::max(1, (w + 1) / 2);
    outH = std::max(1, (h + 1) / 2);
    dst.resize(size_t(outW) * outH);
    for (int y = 0; y < outH; ++y) {
        const int sy0 = y * 2;
        const int sy1 = std::min(h - 1, sy0 + 1);
        const uint8_t* r0 = src.data() + size_t(sy0) * w;
        const uint8_t* r1 = src.data() + size_t(sy1) * w;
        uint8_t* d = dst.data() + size_t(y) * outW;
        for (int x = 0; x < outW; ++x) {
            const int sx0 = x * 2;
            const int sx1 = std::min(w - 1, sx0 + 1);
            d[x] = uint8_t((uint32_t(r0[sx0]) + r0[sx1] + r1[sx0] + r1[sx1] + 2u) >> 2);
        }
    }
}

inline void boostAlphaMask(std::vector<uint8_t>& alpha, float boost) {
    const uint32_t k = uint32_t(std::clamp(boost, 0.f, 4.f) * 256.f);
    for (uint8_t& v : alpha) v = uint8_t(std::min(255u, (uint32_t(v) * k + 128u) >> 8));
}

inline void thickenAlpha(std::vector<uint8_t>& alpha, int w, int h, float strength = 0.45f) {
    if (w < 3 || h < 3 || strength <= 0.f) return;
    std::vector<uint8_t> src = alpha;
    const uint32_t k = uint32_t(std::clamp(strength, 0.f, 1.f) * 256.f);
    for (int y = 1; y < h - 1; ++y) {
        const size_t row = size_t(y) * w;
        for (int x = 1; x < w - 1; ++x) {
            const size_t idx = row + size_t(x);
            const uint8_t c = src[idx];
            const uint8_t nb = std::max({src[idx - 1], src[idx + 1], src[idx - w], src[idx + w]});
            if (nb > c) alpha[idx] = uint8_t(c + (((uint32_t(nb - c) * k) + 128u) >> 8));
        }
    }
}

inline void extractPaddedAlpha(const std::vector<uint8_t>& rgba, int srcW, int srcH, int pad,
                               std::vector<uint8_t>& alphaOut, int& outW, int& outH) {
    outW = srcW + 2 * pad;
    outH = srcH + 2 * pad;
    alphaOut.assign(size_t(outW) * outH, 0);
    for (int y = 0; y < srcH; ++y) {
        const uint8_t* s = rgba.data() + size_t(y) * srcW * 4;
        uint8_t* d = alphaOut.data() + size_t(y + pad) * outW + pad;
        for (int x = 0; x < srcW; ++x) d[x] = s[x * 4 + 3];
    }
}

// Output premultiplied RGBA8 (zero integer divisions!)
inline void composeLuminousGlowPremul(const std::vector<uint8_t>& sharpAlpha,
                                      const std::vector<uint8_t>& haloAlpha,
                                      uint32_t coreRgb, uint32_t haloRgb,
                                      float haloStrength,
                                      std::vector<uint8_t>& outPremul) {
    outPremul.resize(sharpAlpha.size() * 4);
    const uint32_t cr = (coreRgb >> 16) & 255;
    const uint32_t cg = (coreRgb >> 8) & 255;
    const uint32_t cb = coreRgb & 255;
    const uint32_t hr = (haloRgb >> 16) & 255;
    const uint32_t hg = (haloRgb >> 8) & 255;
    const uint32_t hb = haloRgb & 255;
    const uint32_t hs = uint32_t(std::clamp(haloStrength, 0.f, 1.4f) * 256.f);

    uint8_t* dst = outPremul.data();
    const size_t n = sharpAlpha.size();
    for (size_t i = 0; i < n; ++i, dst += 4) {
        const uint32_t fg = sharpAlpha[i];
        const uint32_t ga = std::min(255u, (uint32_t(haloAlpha[i]) * hs) >> 8);
        if (!(fg | ga)) {
            dst[0] = dst[1] = dst[2] = dst[3] = 0;
            continue;
        }
        const uint32_t invFg = 255u - fg;
        const uint32_t gaEff = (ga * invFg + 127u) >> 8;
        dst[0] = uint8_t(std::min(255u, (cr * fg + hr * gaEff + 127u) >> 8));
        dst[1] = uint8_t(std::min(255u, (cg * fg + hg * gaEff + 127u) >> 8));
        dst[2] = uint8_t(std::min(255u, (cb * fg + hb * gaEff + 127u) >> 8));
        dst[3] = uint8_t(std::min(255u, fg + gaEff));
    }
}

// Output premultiplied RGBA8 for center hero lyric (column-precomputed LUT, ZERO divisions in inner loop!)
inline void composeCenterHeroPremul(const std::vector<uint8_t>& sharpAlpha,
                                    const std::vector<uint8_t>& glowAlpha,
                                    int w, int h,
                                    int inkLeft, int inkRight,
                                    const Palette& pal,
                                    bool karaokeEnabled,
                                    float karaokeProgress,
                                    std::vector<uint8_t>& outPremul) {
    outPremul.resize(size_t(w) * h * 4);
    const uint32_t lr = (pal.centerLit >> 16) & 255;
    const uint32_t lg = (pal.centerLit >> 8) & 255;
    const uint32_t lb = pal.centerLit & 255;
    const uint32_t ur = (pal.centerUnlit >> 16) & 255;
    const uint32_t ug = (pal.centerUnlit >> 8) & 255;
    const uint32_t ub = pal.centerUnlit & 255;
    const uint32_t gr = (pal.centerGlow >> 16) & 255;
    const uint32_t gg = (pal.centerGlow >> 8) & 255;
    const uint32_t gb = pal.centerGlow & 255;

    struct ColLut {
        uint8_t tr, tg, tb, hr, hg, hb;
        uint16_t glowScale;
        int16_t liftInt;
        uint16_t liftFrac; // 0..256
    };
    std::vector<ColLut> cols(static_cast<size_t>(w));
    const float span = float(std::max(1, inkRight - inkLeft));
    const float feather = std::clamp(span * 0.08f, 14.f, 40.f);
    const float sweepX = float(inkLeft) - feather + std::clamp(karaokeProgress, 0.f, 1.f) * (span + 2.f * feather);
    const float liftWidth = std::clamp(span * 0.09f, 20.f, 48.f);

    for (int x = 0; x < w; ++x) {
        uint32_t lit = 256u;
        float lift = 0.f;
        if (karaokeEnabled) {
            const float d = (sweepX - float(x)) / feather;
            const float t = std::clamp(d * 0.5f + 0.5f, 0.f, 1.f);
            const float smooth = t * t * (3.f - 2.f * t);
            lit = uint32_t(std::lround(smooth * 256.f));
            const float dx = (float(x) - sweepX) / liftWidth;
            const float bell = std::exp(-dx * dx * 1.8f);
            lift = smooth * 2.0f + bell * 3.4f;
        }
        const uint32_t ilit = 256u - lit;
        auto& c = cols[size_t(x)];
        c.tr = uint8_t((ur * ilit + lr * lit) >> 8);
        c.tg = uint8_t((ug * ilit + lg * lit) >> 8);
        c.tb = uint8_t((ub * ilit + lb * lit) >> 8);
        c.hr = uint8_t((ur * ilit + gr * lit) >> 8);
        c.hg = uint8_t((ug * ilit + gg * lit) >> 8);
        c.hb = uint8_t((ub * ilit + gb * lit) >> 8);
        c.glowScale = uint16_t(104u + ((lit * 106u) >> 8));
        if (lift > 0.05f) {
            const int li = int(std::floor(lift));
            c.liftInt = int16_t(li);
            c.liftFrac = uint16_t(std::lround((lift - float(li)) * 256.f));
        } else {
            c.liftInt = 0;
            c.liftFrac = 0;
        }
    }

    const uint8_t* sharpPtr = sharpAlpha.data();
    const uint8_t* glowPtr = glowAlpha.data();
    for (int y = 0; y < h; ++y) {
        uint8_t* dst = outPremul.data() + size_t(y) * w * 4;
        for (int x = 0; x < w; ++x, dst += 4) {
            const auto& c = cols[size_t(x)];
            uint32_t fg = 0, rawGlow = 0;
            if (c.liftInt || c.liftFrac) {
                const int sy0 = y + c.liftInt;
                if (sy0 >= 0 && sy0 < h - 1) {
                    const size_t i0 = size_t(sy0) * w + size_t(x);
                    const size_t i1 = i0 + size_t(w);
                    const uint32_t f1 = c.liftFrac, f0 = 256u - f1;
                    fg = (uint32_t(sharpPtr[i0]) * f0 + uint32_t(sharpPtr[i1]) * f1) >> 8;
                    rawGlow = (uint32_t(glowPtr[i0]) * f0 + uint32_t(glowPtr[i1]) * f1) >> 8;
                }
            } else {
                const size_t idx = size_t(y) * w + size_t(x);
                fg = sharpPtr[idx];
                rawGlow = glowPtr[idx];
            }
            const uint32_t ga = std::min(255u, (rawGlow * c.glowScale) >> 8);
            if (!(fg | ga)) {
                dst[0] = dst[1] = dst[2] = dst[3] = 0;
                continue;
            }
            const uint32_t invFg = 255u - fg;
            const uint32_t gaEff = (ga * invFg + 127u) >> 8;
            dst[0] = uint8_t(std::min(255u, (uint32_t(c.tr) * fg + uint32_t(c.hr) * gaEff + 127u) >> 8));
            dst[1] = uint8_t(std::min(255u, (uint32_t(c.tg) * fg + uint32_t(c.hg) * gaEff + 127u) >> 8));
            dst[2] = uint8_t(std::min(255u, (uint32_t(c.tb) * fg + uint32_t(c.hb) * gaEff + 127u) >> 8));
            dst[3] = uint8_t(std::min(255u, fg + gaEff));
        }
    }
}

inline std::vector<uint8_t> buildSparkleAlpha(int dim = 32) {
    std::vector<uint8_t> alpha(size_t(dim) * dim, 0);
    const float c = (dim - 1) * 0.5f;
    const float inv = 1.f / c;
    for (int y = 0; y < dim; ++y) {
        for (int x = 0; x < dim; ++x) {
            const float dx = (float(x) - c) * inv;
            const float dy = (float(y) - c) * inv;
            const float r = std::hypot(dx, dy);
            if (r >= 1.f) continue;
            const float core = std::exp(-r * r * 14.f);
            const float halo = std::pow(1.f - r, 2.6f) * 0.48f;
            const float spikeH = std::exp(-std::abs(dy) * 15.f) * std::pow(std::max(0.f, 1.f - std::abs(dx)), 1.7f) * 0.78f;
            const float spikeV = std::exp(-std::abs(dx) * 15.f) * std::pow(std::max(0.f, 1.f - std::abs(dy)), 1.7f) * 0.78f;
            const float a = std::clamp(core + halo + spikeH + spikeV, 0.f, 1.f);
            alpha[size_t(y) * dim + size_t(x)] = uint8_t(std::lround(a * 255.f));
        }
    }
    return alpha;
}

inline std::vector<uint8_t> buildAmbientBarSprite(int w = 256, int h = 32) {
    std::vector<uint8_t> rgba(size_t(w) * h * 4, 0);
    for (int y = 0; y < h; ++y) {
        const float ny = (float(y) / float(h - 1) - 0.60f) / 0.56f;
        const float vy = std::exp(-ny * ny * 3.6f) * std::sin(std::clamp(float(y) / float(h - 1), 0.f, 1.f) * std::numbers::pi_v<float>);
        for (int x = 0; x < w; ++x) {
            const float nx = (float(x) / float(w - 1)) * 2.f - 1.f;
            const float hx = std::pow(std::max(0.f, 1.f - nx * nx), 1.55f);
            const float a = std::clamp(hx * vy, 0.f, 1.f);
            auto* p = rgba.data() + (size_t(y) * w + size_t(x)) * 4;
            p[0] = p[1] = p[2] = 255;
            p[3] = uint8_t(std::lround(a * 255.f));
        }
    }
    return rgba;
}

// Single-pass division-free unpremultiply (converts premul canvas -> straight-alpha RGBA8 expected by VISE)
inline void unpremultiplyToStraight(std::vector<uint8_t>& buf) {
    static const std::array<uint32_t, 256> kInv = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t a = 1; a < 255; ++a) t[a] = (255u << 16) / a;
        return t;
    }();
    uint8_t* p = buf.data();
    const size_t n = buf.size();
    for (size_t i = 0; i < n; i += 4) {
        const uint32_t a = p[i + 3];
        if (a == 0u || a == 255u) continue;
        const uint32_t inv = kInv[a];
        p[i + 0] = uint8_t(std::min(255u, (uint32_t(p[i + 0]) * inv + 32768u) >> 16));
        p[i + 1] = uint8_t(std::min(255u, (uint32_t(p[i + 1]) * inv + 32768u) >> 16));
        p[i + 2] = uint8_t(std::min(255u, (uint32_t(p[i + 2]) * inv + 32768u) >> 16));
    }
}

inline void zeroBuffer(std::vector<uint8_t>& buf, size_t bytes) {
    if (buf.size() != bytes) buf.resize(bytes);
    std::memset(buf.data(), 0, bytes);
}

// Ultra-fast 1-byte alpha mask -> premultiplied RGBA8 blit (fixed-point stepping, ZERO divisions, ZERO floats in inner loop!)
inline bool blitMaskPremul(std::vector<uint8_t>& dst, int dstW, int dstH,
                           const std::vector<uint8_t>& src, int srcW, int srcH,
                           float dx, float dy, float dw, float dh,
                           float tr, float tg, float tb, float ta, const Box* visible=nullptr) {
    if (src.empty() || srcW <= 0 || srcH <= 0 || dw <= 1.f || dh <= 1.f || ta <= 0.004f) return false;
    const int x0 = std::max(0, int(std::floor(dx)));
    const int y0 = std::max(0, int(std::floor(dy)));
    const int x1 = std::min(dstW, int(std::ceil(dx + dw)));
    const int y1 = std::min(dstH, int(std::ceil(dy + dh)));
    if (x0 >= x1 || y0 >= y1) return false;
    bool drew=false;

    const uint32_t cr = uint32_t(std::clamp(int(std::lround(tr * 255.f)), 0, 255));
    const uint32_t cg = uint32_t(std::clamp(int(std::lround(tg * 255.f)), 0, 255));
    const uint32_t cb = uint32_t(std::clamp(int(std::lround(tb * 255.f)), 0, 255));
    const uint32_t ca = uint32_t(std::clamp(int(std::lround(ta * 256.f)), 0, 256));
    const int maxSX = srcW - 1;
    const int maxSY = srcH - 1;
    const int maxSXFp = maxSX << 16;
    const int stepXFp = int(std::lround((double(srcW) / double(dw)) * 65536.0));
    const int startXFp = int(std::lround(((double(x0) + 0.5 - double(dx)) * double(srcW) / double(dw) - 0.5) * 65536.0));
    const float invH = float(srcH) / dh;

    for (int py = y0; py < y1; ++py) {
        const float syF = (float(py) + 0.5f - dy) * invH - 0.5f;
        const int sy0 = std::clamp(int(std::floor(syF)), 0, maxSY);
        const int sy1 = std::min(sy0 + 1, maxSY);
        const uint32_t fy = uint32_t(std::clamp(int(std::lround((syF - float(sy0)) * 256.f)), 0, 256));
        const uint32_t ify = 256u - fy;
        const uint8_t* row0 = src.data() + size_t(sy0) * srcW;
        const uint8_t* row1 = src.data() + size_t(sy1) * srcW;
        uint8_t* d = dst.data() + (size_t(py) * dstW + size_t(x0)) * 4;

        int sxFp = startXFp;
        for (int px = x0; px < x1; ++px, sxFp += stepXFp, d += 4) {
            const int clamped = sxFp < 0 ? 0 : (sxFp > maxSXFp ? maxSXFp : sxFp);
            const int sx0 = clamped >> 16;
            const int sx1 = sx0 < maxSX ? sx0 + 1 : maxSX;
            const uint32_t fx = uint32_t((clamped >> 8) & 255);
            const uint32_t ifx = 256u - fx;

            const uint32_t a0 = (uint32_t(row0[sx0]) * ifx + uint32_t(row0[sx1]) * fx) >> 8;
            const uint32_t a1 = (uint32_t(row1[sx0]) * ifx + uint32_t(row1[sx1]) * fx) >> 8;
            const uint32_t rawA = (a0 * ify + a1 * fy) >> 8;
            if (!rawA) continue;
            const uint32_t sa = (rawA * ca) >> 8;
            if (!sa) continue;
            drew=drew||!visible||(px+1>visible->x&&px<visible->x+visible->w&&
                                  py+1>visible->y&&py<visible->y+visible->h);

            const uint32_t sr = (cr * sa + 128u) >> 8;
            const uint32_t sg = (cg * sa + 128u) >> 8;
            const uint32_t sb = (cb * sa + 128u) >> 8;
            if (!d[3]) {
                d[0] = uint8_t(sr);
                d[1] = uint8_t(sg);
                d[2] = uint8_t(sb);
                d[3] = uint8_t(sa);
            } else {
                const uint32_t inv = 255u - sa;
                d[0] = uint8_t(std::min(255u, sr + ((uint32_t(d[0]) * inv + 127u) >> 8)));
                d[1] = uint8_t(std::min(255u, sg + ((uint32_t(d[1]) * inv + 127u) >> 8)));
                d[2] = uint8_t(std::min(255u, sb + ((uint32_t(d[2]) * inv + 127u) >> 8)));
                d[3] = uint8_t(std::min(255u, sa + ((uint32_t(d[3]) * inv + 127u) >> 8)));
            }
        }
    }
    return drew;
}

// Ultra-fast premultiplied RGBA8 -> premultiplied RGBA8 blit (fixed-point stepping, ZERO divisions, ZERO floats in inner loop!)
inline bool blitPremulRgba(std::vector<uint8_t>& dst, int dstW, int dstH,
                           const std::vector<uint8_t>& src, int srcW, int srcH,
                           float dx, float dy, float dw, float dh,
                           float tr, float tg, float tb, float ta, const Box* visible=nullptr) {
    if (src.empty() || srcW <= 0 || srcH <= 0 || dw <= 1.f || dh <= 1.f || ta <= 0.004f) return false;
    const int x0 = std::max(0, int(std::floor(dx)));
    const int y0 = std::max(0, int(std::floor(dy)));
    const int x1 = std::min(dstW, int(std::ceil(dx + dw)));
    const int y1 = std::min(dstH, int(std::ceil(dy + dh)));
    if (x0 >= x1 || y0 >= y1) return false;
    bool drew=false;

    const uint32_t ca = uint32_t(std::clamp(int(std::lround(ta * 256.f)), 0, 256));
    const uint32_t cr = uint32_t(std::clamp(int(std::lround(tr * ta * 256.f)), 0, 256));
    const uint32_t cg = uint32_t(std::clamp(int(std::lround(tg * ta * 256.f)), 0, 256));
    const uint32_t cb = uint32_t(std::clamp(int(std::lround(tb * ta * 256.f)), 0, 256));
    const int maxSX = srcW - 1;
    const int maxSY = srcH - 1;
    const int maxSXFp = maxSX << 16;
    const int stepXFp = int(std::lround((double(srcW) / double(dw)) * 65536.0));
    const int startXFp = int(std::lround(((double(x0) + 0.5 - double(dx)) * double(srcW) / double(dw) - 0.5) * 65536.0));
    const float invH = float(srcH) / dh;

    for (int py = y0; py < y1; ++py) {
        const float syF = (float(py) + 0.5f - dy) * invH - 0.5f;
        const int sy0 = std::clamp(int(std::floor(syF)), 0, maxSY);
        const int sy1 = std::min(sy0 + 1, maxSY);
        const uint32_t fy = uint32_t(std::clamp(int(std::lround((syF - float(sy0)) * 256.f)), 0, 256));
        const uint32_t ify = 256u - fy;
        const uint8_t* row0 = src.data() + size_t(sy0) * srcW * 4;
        const uint8_t* row1 = src.data() + size_t(sy1) * srcW * 4;
        uint8_t* d = dst.data() + (size_t(py) * dstW + size_t(x0)) * 4;

        int sxFp = startXFp;
        for (int px = x0; px < x1; ++px, sxFp += stepXFp, d += 4) {
            const int clamped = sxFp < 0 ? 0 : (sxFp > maxSXFp ? maxSXFp : sxFp);
            const int sx0 = clamped >> 16;
            const int sx1 = sx0 < maxSX ? sx0 + 1 : maxSX;
            const uint32_t fx = uint32_t((clamped >> 8) & 255);
            const uint32_t ifx = 256u - fx;

            const uint8_t* p00 = row0 + size_t(sx0) * 4;
            const uint8_t* p10 = row0 + size_t(sx1) * 4;
            const uint8_t* p01 = row1 + size_t(sx0) * 4;
            const uint8_t* p11 = row1 + size_t(sx1) * 4;
            if (!(p00[3] | p10[3] | p01[3] | p11[3])) continue;

            const uint32_t w00 = (ifx * ify) >> 8;
            const uint32_t w10 = (fx * ify) >> 8;
            const uint32_t w01 = (ifx * fy) >> 8;
            const uint32_t w11 = 256u - w00 - w10 - w01;

            const uint32_t rawA = (uint32_t(p00[3]) * w00 + uint32_t(p10[3]) * w10 +
                                   uint32_t(p01[3]) * w01 + uint32_t(p11[3]) * w11) >> 8;
            if (!rawA) continue;
            const uint32_t sa = (rawA * ca) >> 8;
            if (!sa) continue;
            drew=drew||!visible||(px+1>visible->x&&px<visible->x+visible->w&&
                                  py+1>visible->y&&py<visible->y+visible->h);

            const uint32_t sr = (((uint32_t(p00[0]) * w00 + uint32_t(p10[0]) * w10 +
                                   uint32_t(p01[0]) * w01 + uint32_t(p11[0]) * w11) >> 8) * cr) >> 8;
            const uint32_t sg = (((uint32_t(p00[1]) * w00 + uint32_t(p10[1]) * w10 +
                                   uint32_t(p01[1]) * w01 + uint32_t(p11[1]) * w11) >> 8) * cg) >> 8;
            const uint32_t sb = (((uint32_t(p00[2]) * w00 + uint32_t(p10[2]) * w10 +
                                   uint32_t(p01[2]) * w01 + uint32_t(p11[2]) * w11) >> 8) * cb) >> 8;

            if (!d[3]) {
                d[0] = uint8_t(sr);
                d[1] = uint8_t(sg);
                d[2] = uint8_t(sb);
                d[3] = uint8_t(sa);
            } else {
                const uint32_t inv = 255u - sa;
                d[0] = uint8_t(std::min(255u, sr + ((uint32_t(d[0]) * inv + 127u) >> 8)));
                d[1] = uint8_t(std::min(255u, sg + ((uint32_t(d[1]) * inv + 127u) >> 8)));
                d[2] = uint8_t(std::min(255u, sb + ((uint32_t(d[2]) * inv + 127u) >> 8)));
                d[3] = uint8_t(std::min(255u, sa + ((uint32_t(d[3]) * inv + 127u) >> 8)));
            }
        }
    }
    return drew;
}

// Straight-alpha helper kept for external test harnesses & Dual-line composition
inline void blitScaledRgba(std::vector<uint8_t>& dst, int dstW, int dstH,
                           const std::vector<uint8_t>& src, int srcW, int srcH,
                           float dx, float dy, float dw, float dh,
                           float tr, float tg, float tb, float ta) {
    if (src.empty() || srcW <= 0 || srcH <= 0 || dw <= 1.f || dh <= 1.f || ta <= 0.004f) return;
    const int x0 = std::max(0, int(std::floor(dx)));
    const int y0 = std::max(0, int(std::floor(dy)));
    const int x1 = std::min(dstW, int(std::ceil(dx + dw)));
    const int y1 = std::min(dstH, int(std::ceil(dy + dh)));
    if (x0 >= x1 || y0 >= y1) return;

    const uint32_t cr = uint32_t(std::clamp(int(std::lround(tr * 256.f)), 0, 256));
    const uint32_t cg = uint32_t(std::clamp(int(std::lround(tg * 256.f)), 0, 256));
    const uint32_t cb = uint32_t(std::clamp(int(std::lround(tb * 256.f)), 0, 256));
    const uint32_t ca = uint32_t(std::clamp(int(std::lround(ta * 256.f)), 0, 256));
    const float invW = float(srcW) / dw;
    const float invH = float(srcH) / dh;
    const int maxSX = srcW - 1;
    const int maxSY = srcH - 1;

    for (int py = y0; py < y1; ++py) {
        const float syF = (float(py) + 0.5f - dy) * invH - 0.5f;
        const int sy0 = std::clamp(int(std::floor(syF)), 0, maxSY);
        const int sy1 = std::min(sy0 + 1, maxSY);
        const uint32_t fy = uint32_t(std::clamp(int(std::lround((syF - float(sy0)) * 256.f)), 0, 256));
        const uint32_t ify = 256u - fy;
        const uint8_t* row0 = src.data() + size_t(sy0) * srcW * 4;
        const uint8_t* row1 = src.data() + size_t(sy1) * srcW * 4;
        uint8_t* outRow = dst.data() + size_t(py) * dstW * 4;

        for (int px = x0; px < x1; ++px) {
            const float sxF = (float(px) + 0.5f - dx) * invW - 0.5f;
            const int sx0 = std::clamp(int(std::floor(sxF)), 0, maxSX);
            const int sx1 = std::min(sx0 + 1, maxSX);
            const uint32_t fx = uint32_t(std::clamp(int(std::lround((sxF - float(sx0)) * 256.f)), 0, 256));
            const uint32_t ifx = 256u - fx;
            const uint8_t* p00 = row0 + size_t(sx0) * 4;
            const uint8_t* p10 = row0 + size_t(sx1) * 4;
            const uint8_t* p01 = row1 + size_t(sx0) * 4;
            const uint8_t* p11 = row1 + size_t(sx1) * 4;
            const uint32_t a0 = (uint32_t(p00[3]) * ifx + uint32_t(p10[3]) * fx) >> 8;
            const uint32_t a1 = (uint32_t(p01[3]) * ifx + uint32_t(p11[3]) * fx) >> 8;
            const uint32_t rawA = (a0 * ify + a1 * fy) >> 8;
            if (!rawA) continue;
            const uint32_t sa = (rawA * ca) >> 8;
            if (!sa) continue;
            const uint32_t sr = (uint32_t(p00[0]) * cr) >> 8;
            const uint32_t sg = (uint32_t(p00[1]) * cg) >> 8;
            const uint32_t sb = (uint32_t(p00[2]) * cb) >> 8;
            uint8_t* d = outRow + size_t(px) * 4;
            const uint32_t da = d[3];
            if (!da) {
                d[0] = uint8_t(sr); d[1] = uint8_t(sg); d[2] = uint8_t(sb); d[3] = uint8_t(sa);
            } else {
                const uint32_t invSa = 255u - sa;
                const uint32_t outA = sa + ((da * invSa + 127u) / 255u);
                const uint32_t sw = sa * 255u;
                const uint32_t dwW = da * invSa;
                const uint32_t den = sw + dwW;
                d[0] = uint8_t((sr * sw + uint32_t(d[0]) * dwW + den / 2) / den);
                d[1] = uint8_t((sg * sw + uint32_t(d[1]) * dwW + den / 2) / den);
                d[2] = uint8_t((sb * sw + uint32_t(d[2]) * dwW + den / 2) / den);
                d[3] = uint8_t(std::min(255u, outA));
            }
        }
    }
}

struct LayoutGeom {
    float cx{}, cy{};
    float baseUnit{};
    float centerX{}, centerY{}, centerW{}, centerH{};
    float leftX{}, leftY{}, leftW{}, leftH{};
    float rightX{}, rightY{}, rightW{}, rightH{};
    float barX{}, barY{}, barW{}, barH{};
    Box bounds{};
};

inline LayoutGeom computeLayout(const Anchor& style, int vw, int vh) {
    const auto& cfg = style.lyrics3d;
    if (vw <= 0 || vh <= 0) return {};
    const float fvw = float(vw);
    const float fvh = float(vh);
    const float vhScale = fvh / 1440.f;
    const float overallScale = std::clamp(style.lyrics3d.panoramaScale * 0.01f, 0.40f, 2.20f);
    const float centerMul = std::clamp(cfg.yu7CenterScale * 0.01f, 0.60f, 1.80f);
    const float u = vhScale * overallScale;
    const float spread = std::clamp(cfg.yu7WingSpread * 0.01f, 0.50f, 1.60f);

    LayoutGeom g{};
    g.baseUnit = u;
    g.cx = fvw * (std::clamp(cfg.yu7PosX, 5, 95) * 0.01f);
    g.cy = fvh * (std::clamp(cfg.yu7PosY, 5, 95) * 0.01f);

    // Center hero box scales independently with yu7CenterScale!
    const auto fitWidth = [](float width, float minimum, float available) {
        return std::clamp(width, std::min(minimum, available), available);
    };
    const float baseCenterW = fitWidth(880.f * u, 220.f, fvw * 0.60f);
    const float baseCenterH = baseCenterW * (256.f / 1024.f);
    g.centerW = fitWidth(baseCenterW * centerMul, 180.f, fvw * 0.78f);
    g.centerH = g.centerW * (256.f / 1024.f);
    g.centerX = g.cx - g.centerW * 0.5f;
    g.centerY = g.cy - g.centerH * 0.5f;

    // Left & Right 3-layer wing strips scale with overallScale (independent of yu7CenterScale!)
    const float wingSpan = fitWidth(840.f * u * spread, 160.f, fvw * 0.44f);
    const float wingH = baseCenterH * 1.06f;
    const float wingOverlap = std::min(g.centerW * 0.10f, baseCenterW * 0.14f);
    g.leftW = wingSpan;
    g.leftH = wingH;
    g.leftX = g.centerX + wingOverlap - wingSpan;
    g.leftY = g.cy - wingH * 0.5f;

    g.rightW = wingSpan;
    g.rightH = wingH;
    g.rightX = g.centerX + g.centerW - wingOverlap;
    g.rightY = g.cy - wingH * 0.5f;

    const float totalLeft = g.leftX;
    const float totalRight = g.rightX + g.rightW;
    const float totalW = totalRight - totalLeft;
    const float maxH = std::max(g.centerH, wingH);

    g.barW = fitWidth(totalW * 0.96f, 260.f * vhScale, fvw * 0.96f);
    g.barH = std::clamp(28.f * u, 14.f * vhScale, 48.f * vhScale);
    g.barX = g.cx - g.barW * 0.5f;
    g.barY = g.cy + maxH * 0.46f;

    float left=g.centerX, top=g.centerY, right=g.centerX+g.centerW, bottom=g.centerY+g.centerH;
    if(cfg.yu7WingDensity>0){
        left=totalLeft;
        right=totalRight;
        top=std::min(top,g.leftY);
        bottom=std::max(bottom,g.leftY+g.leftH);
    }
    if(cfg.yu7AmbientBar){
        left=std::min(left,g.barX);
        right=std::max(right,g.barX+g.barW);
        bottom=std::max(bottom,g.barY+g.barH);
    }
    left=std::max(0.f,left);
    top=std::max(0.f,top);
    g.bounds={left,top,std::min(fvw,right)-left,std::min(fvh,bottom)-top};
    return g;
}

inline Anchor screenStyle(Anchor style){
    style.mode(2);
    style.lyrics3dStyle.type=style.type;
    style.lyrics3dStyle.language=style.lyricPolicy(false).language;
    style.lyrics3dStyle.originalStyle=style.originalStyle;
    return style;
}

// ============================================================================
// Fixed-4-Handle VISE Canvas Renderer (High-Perf Premul + Decoupled Refresh + Art Fonts)
// ============================================================================
class Renderer {
public:
    static constexpr int kCenterW = 1024, kCenterH = 256;
    static constexpr int kWingW = 640, kWingH = 160;
    static constexpr uint64_t kWingRefreshMs = 34;   // ~30 Hz staggered left/right for gentle 0.6 Hz hover sway
    static constexpr uint64_t kCenterRefreshMs = 24; // ~42 Hz max for silky karaoke & sparkles, 0 Hz when static!
    static constexpr size_t maxWingsPerGen = 12;
    static constexpr size_t maxGenerations = 4;

    void clear(const CanvasApi& api) {
        if (centerTexId_) { api.destroy(api.ctx, centerTexId_); centerTexId_ = 0; }
        if (leftTexId_) { api.destroy(api.ctx, leftTexId_); leftTexId_ = 0; }
        if (rightTexId_) { api.destroy(api.ctx, rightTexId_); rightTexId_ = 0; }
        if (ambientTexId_) { api.destroy(api.ctx, ambientTexId_); ambientTexId_ = 0; }
        heldSlot_.retire();
        exitingSlot_.retire();
        clearWingStack();
        sparkles_.clear();
        sparkleEmitAccum_ = 0.f;
        lastPaintMs_ = 0;
        lastLeftUploadMs_ = 0;
        lastRightUploadMs_ = 0;
        lastCenterUploadMs_ = 0;
        leftDirty_ = true;
        rightDirty_ = true;
        centerDirty_ = true;
        leftHasContent_ = false;
        rightHasContent_ = false;
        centerHasContent_ = false;
        centerHasHeldPixels_ = false;
        lastActiveToken_ = 0;
        lastTrack_ = 0;
        lastColorTrack_ = 0;
        lastColorStation_ = 0;
        hasColorRoll_ = false;
        holdAgeSec_ = 0.f;
        exitAgeSec_ = 10.f;
        enterAgeSec_ = 10.f;
    }

    int activeRandomPaletteIndex() const { return randomPaletteIdx_; }

    template<class ItemSpan, class Metrics>
    Metrics paint(const CanvasApi& api, ItemSpan items, const Anchor& style,
                  const lyrics3d::CameraBasis& camera, bool hasCamera,
                  int vw, int vh, uint64_t now, HudStats* stats = nullptr) {
        (void)camera;
        (void)hasCamera;
        Metrics metrics{vw, vh};
        if (vw <= 0 || vh <= 0) return metrics;


        const float elapsed = lastPaintMs_ > 0 && now >= lastPaintMs_
            ? float(now - lastPaintMs_) * 0.001f : 0.016f;
        const float dt = elapsed < 0.25f ? elapsed : 0.016f;
        lastPaintMs_ = now;

        const auto& cfg = style.lyrics3d;
        const bool screen2D=style.panorama2D();
        const float baseOpacity=screen2D?std::clamp(style.opacity*0.01f,0.f,1.f):
            std::clamp(style.lyrics3dStyle.opacity*0.01f,0.2f,1.f);
        const LayoutGeom geom = computeLayout(style, vw, vh);

        // Pick newest non-fading item (or newest item if all fading)
        const typename ItemSpan::value_type* activeItem = nullptr;
        for (const auto& item : items) {
            if (!item.token || !item.line) continue;
            if (!activeItem || (!item.fading && activeItem->fading) ||
                (item.fading == activeItem->fading && item.ageSec < activeItem->ageSec)) {
                activeItem = &item;
            }
        }

        advanceWingStack(dt);
        enterAgeSec_ += dt;
        exitAgeSec_ += dt;

        // Per-song random color switch (guaranteed different palette on every track/station change!)
        if (activeItem && activeItem->line) {
            const uint32_t trk = activeItem->line->track;
            const uint32_t stn = activeItem->line->station;
            const bool songChanged = !hasColorRoll_ || trk != lastColorTrack_ || stn != lastColorStation_;
            if (songChanged) {
                const uint64_t entropy = now ^ GetTickCount64() ^ splitMix64(uint64_t(trk) * 2654435761ull ^ uint64_t(stn) ^ (++colorRollSerial_));
                if (!hasColorRoll_) {
                    randomPaletteIdx_ = int(entropy % kPalettes.size());
                } else {
                    const int step = 1 + int(entropy % (kPalettes.size() - 1));
                    randomPaletteIdx_ = (randomPaletteIdx_ + step) % int(kPalettes.size());
                }
                hasColorRoll_ = true;
                lastColorTrack_ = trk;
                lastColorStation_ = stn;
                leftDirty_ = rightDirty_ = true;
                centerDirty_ = true;
            }
        }

        const Palette& pal = (cfg.yu7Theme >= lyrics3d::Yu7ThemeRose && cfg.yu7Theme <= lyrics3d::Yu7ThemeAmber)
            ? kPalettes[size_t(cfg.yu7Theme - 1)]
            : kPalettes[size_t(randomPaletteIdx_ % int(kPalettes.size()))];

        const bool styleSettingsChanged =
            wingCfgDensity_ != cfg.yu7WingDensity ||
            wingCfgBlur_ != cfg.yu7BlurStrength ||
            wingCfgTheme_ != cfg.yu7Theme ||
            wingCfgLang_ != style.lyrics3dStyle.language ||
            wingCfgZhFont_ != cfg.yu7ZhFont ||
            wingCfgEnFont_ != cfg.yu7EnFont ||
            !wingCfgType_.sameRaster(style.lyrics3dStyle.type);

        auto input = activeItem ? activeItem->line : heldSlot_.input;
        const uint64_t token = activeItem ? activeItem->token : lastActiveToken_;
        const bool newCue = token != lastActiveToken_;
        const bool textChanged = input && (!heldSlot_.input ||
            (input != heldSlot_.input && (!input->samePixels(*heldSlot_.input)||
             input->lyricPresentation!=heldSlot_.input->lyricPresentation)));
        if (input && prepareCenterSlot(token, input, style, newCue, textChanged, stats)) {
            if (newCue) {
                const bool newSong = lastTrack_ != 0 && input->track != lastTrack_;
                if (newSong) {
                    for (auto& gen : wingGens_) {
                        if (gen.active && gen.depthGen < 3) {
                            gen.depthGen = 3;
                            gen.promoAge = 0.f;
                        }
                    }
                }
                lastTrack_ = input->track;
            }
            if (newCue || textChanged || styleSettingsChanged) {
                if (cfg.yu7WingDensity <= 0) {
                    clearWingStack();
                } else if (newCue || std::ranges::none_of(wingGens_, &WingGeneration::active)) {
                    pushNewWingGeneration(token, input, style);
                } else {
                    for (auto& gen : wingGens_) {
                        if (!gen.active) continue;
                        if (gen.token == token) gen.sourceLine = input;
                        prepareWingMetadata(gen, style);
                    }
                }
                leftDirty_ = rightDirty_ = true;
                wingCfgDensity_ = cfg.yu7WingDensity;
                wingCfgBlur_ = cfg.yu7BlurStrength;
                wingCfgTheme_ = cfg.yu7Theme;
                wingCfgLang_ = style.lyrics3dStyle.language;
                wingCfgZhFont_ = cfg.yu7ZhFont;
                wingCfgEnFont_ = cfg.yu7EnFont;
                wingCfgType_ = style.lyrics3dStyle.type;
            }
        }

        const bool isLiveSinging = activeItem && token == lastActiveToken_ && !activeItem->fading;
        if (isLiveSinging) {
            holdAgeSec_ = 0.f;
            heldKaraoke_=heldSlot_.plan?panoramaProgress(*heldSlot_.plan,activeItem->line->clock,now):1.f;
        } else {
            heldKaraoke_ = 1.f;
            holdAgeSec_ += elapsed;
            if (holdAgeSec_ >= 8.2f) {
                heldSlot_.retire();
                exitingSlot_.retire();
                lastActiveToken_ = 0;
                clearWingStack();
                sparkles_.clear();
                centerDirty_ = true;
                centerHasContent_ = false;
                return metrics;
            }
        }

        if (!heldSlot_.token && !exitingSlot_.token) return metrics;

        const float holdFade = holdAgeSec_ <= 6.5f ? 1.f
            : 1.f - lyrics3d::smoothstep(6.5f, 8.2f, holdAgeSec_);
        const float holdRest = holdAgeSec_ > 0.4f ? std::lerp(1.f, 0.88f, std::min(1.f, (holdAgeSec_ - 0.4f) / 1.2f)) : 1.f;
        const float masterAlpha = baseOpacity * holdFade;
        if (masterAlpha <= 0.005f) {
            centerDirty_=true;
            return metrics;
        }

        // ------------------------------------------------------------------
        // 1. Progressive Staggered Wing Word Rasterization + Staggered 30 Hz Left/Right Canvases!
        //    Rasterizing <= 2 words/frame hides word building completely inside each word's enterDelay,
        //    eliminating cue-change CPU spikes! Staggering left/right by 17 ms halves peak frame time!
        // ------------------------------------------------------------------
        const bool hasAnyWings = cfg.yu7WingDensity > 0 && std::ranges::any_of(wingGens_, [](const auto& g) {
            return g.active && !g.words.empty();
        });
        if (hasAnyWings) {
            if (rasterizePendingWingWords(style, pal, stats, 2)) {
                leftDirty_ = rightDirty_ = true;
            }
            const bool needLeft = leftDirty_ || !leftTexId_ ||
                now < lastLeftUploadMs_ || (now - lastLeftUploadMs_ >= kWingRefreshMs);
            if (needLeft) {
                zeroBuffer(leftBuf_, size_t(kWingW) * kWingH * 4);
                leftHasContent_ = compositeWingSide(leftBuf_, -1, pal, geom.leftW, geom.leftH, cfg.yu7BlurStrength * 0.01f);
                if (leftHasContent_) {
                    unpremultiplyToStraight(leftBuf_);
                    uploadAndDrawFixed(api, leftTexId_, leftBuf_, kWingW, kWingH,
                                       geom.leftX, geom.leftY, geom.leftW, geom.leftH, masterAlpha, stats);
                }
                lastLeftUploadMs_ = now;
                // Offset right wing timer by half a period when both initialize together so they alternate smoothly!
                if (lastRightUploadMs_ == 0) lastRightUploadMs_ = now >= (kWingRefreshMs / 2) ? now - (kWingRefreshMs / 2) : 0;
                leftDirty_ = false;
            } else if (leftHasContent_ && leftTexId_) {
                drawFixed(api, leftTexId_, geom.leftX, geom.leftY, geom.leftW, geom.leftH, masterAlpha);
            }

            const bool needRight = rightDirty_ || !rightTexId_ ||
                now < lastRightUploadMs_ || (now - lastRightUploadMs_ >= kWingRefreshMs);
            if (needRight) {
                zeroBuffer(rightBuf_, size_t(kWingW) * kWingH * 4);
                rightHasContent_ = compositeWingSide(rightBuf_, +1, pal, geom.rightW, geom.rightH, cfg.yu7BlurStrength * 0.01f);
                if (rightHasContent_) {
                    unpremultiplyToStraight(rightBuf_);
                    uploadAndDrawFixed(api, rightTexId_, rightBuf_, kWingW, kWingH,
                                       geom.rightX, geom.rightY, geom.rightW, geom.rightH, masterAlpha, stats);
                }
                lastRightUploadMs_ = now;
                rightDirty_ = false;
            } else if (rightHasContent_ && rightTexId_) {
                drawFixed(api, rightTexId_, geom.rightX, geom.rightY, geom.rightW, geom.rightH, masterAlpha);
            }
        }

        // ------------------------------------------------------------------
        // 2. Composite & Draw Center Hero Canvas (Smart dirty-skip + 60 Hz cap + 0 Hz static pause!)
        // ------------------------------------------------------------------
        const float exitDur=screen2D?std::max(0,style.motion.fadeOutMs)*0.001f:std::max(0.28f,cfg.fadeOutSec);
        const float enterDur=screen2D?std::max(0,style.motion.fadeInMs)*0.001f:std::max(0.24f,cfg.fadeInSec);
        const float tIn=enterDur>0.f?std::clamp(enterAgeSec_/enterDur,0.f,1.f):1.f;
        if (exitingSlot_.token && exitAgeSec_ >= exitDur) {
            exitingSlot_.retire();
            centerDirty_ = true;
        }

        bool karaokeChanged = false;
        if (heldSlot_.token && !heldSlot_.mainSharpAlpha.empty()) {
            karaokeChanged = updateCenterHeroCpu(heldSlot_, pal, cfg.yu7Karaoke, heldKaraoke_);
        }

        // Advance sparkle physics smoothly on every frame (very cheap: <= 48 structs!)
        const bool hadSparkles = !sparkles_.empty();
        if (cfg.yu7Sparkles && heldSlot_.token && !heldSlot_.mainSharpAlpha.empty() &&
            isLiveSinging && heldKaraoke_ < 0.995f && heldSlot_.mainW > 0) {
            const float easeIn = easeOutCubic(tIn);
            const float promoteOffsetY = std::lerp(36.f, 0.f, easeIn);
            const float promoteScale = std::lerp(0.64f, 1.f, easeIn);
            const float maxDrawW = float(kCenterW - 28);
            const float maxDrawH = 168.f;
            const float fit = std::min({1.f, maxDrawW / std::max(1.f, float(heldSlot_.mainW)),
                                        maxDrawH / std::max(1.f, float(heldSlot_.mainH))});
            const float dw = float(heldSlot_.mainW) * fit * promoteScale;
            const float dh = float(heldSlot_.mainH) * fit * promoteScale;
            const float fx = float(kCenterW) * 0.5f - dw * 0.5f;
            const float fy = 124.f + promoteOffsetY - dh * 0.5f;
            const float inkLFrac = float(heldSlot_.inkLeft) / float(heldSlot_.mainW);
            const float inkRFrac = float(heldSlot_.inkRight) / float(heldSlot_.mainW);
            const float activeFrac = cfg.yu7Karaoke
                ? std::lerp(inkLFrac, inkRFrac, heldKaraoke_)
                : std::lerp(inkLFrac, inkRFrac, std::fmod(enterAgeSec_ * 0.25f, 1.f));
            if (sparkleAlpha_.empty()) sparkleAlpha_ = buildSparkleAlpha(32);
            emitWordSparkles(fx + dw * activeFrac, fy + dh * 0.24f, std::clamp(dw * 0.08f, 18.f, 48.f),
                             pal.sparkle, pal.centerGlow, dt, now);
        }
        if (cfg.yu7Sparkles && !sparkles_.empty()) {
            stepSparkles(dt);
        } else if (!cfg.yu7Sparkles && !sparkles_.empty()) {
            sparkles_.clear();
            centerDirty_ = true;
        }
        if (hadSparkles && sparkles_.empty()) centerDirty_ = true;

        // Note: holdRest dim is applied on the GPU via drawAlpha (0.00 ms CPU!), so paused center lyrics
        // hit 0 Hz CPU re-composition once entry & sparkles finish!
        const bool centerAnimating =
            (exitingSlot_.token != 0) ||
            (enterAgeSec_ < std::max(enterDur+0.14f,0.48f)) ||
            !sparkles_.empty();

        // Convert the visible viewport to center-texture coordinates so clipped ink cannot acknowledge a cue.
        const float textureX=kCenterW/geom.centerW,textureY=kCenterH/geom.centerH;
        const auto left=std::max(0.f,-geom.centerX*textureX);
        const auto top=std::max(0.f,-geom.centerY*textureY);
        const Box visible{
            left,top,
            std::min(float(kCenterW),(vw-geom.centerX)*textureX)-left,
            std::min(float(kCenterH),(vh-geom.centerY)*textureY)-top
        };
        const bool clipChanged=visible.x!=centerClip_.x||visible.y!=centerClip_.y||
            visible.w!=centerClip_.w||visible.h!=centerClip_.h;
        const bool needCenterUpload = centerDirty_ || !centerTexId_ || karaokeChanged || clipChanged ||
            (centerAnimating && (now < lastCenterUploadMs_ || now - lastCenterUploadMs_ >= kCenterRefreshMs));

        const float centerDrawAlpha = masterAlpha * holdRest;
        bool drewHeld = false;
        if (needCenterUpload) {
            zeroBuffer(centerBuf_, size_t(kCenterW) * kCenterH * 4);
            centerHasContent_ = false;
            centerHasHeldPixels_ = false;
            centerClip_=visible;

            if (exitingSlot_.token && exitAgeSec_ < exitDur && !exitingSlot_.mainPremul.empty()) {
                const float tOut = std::clamp(exitAgeSec_ / exitDur, 0.f, 1.f);
                const float easeOut = tOut * tOut;
                const float outAlpha = 1.f - lyrics3d::smoothstep(0.f, 1.f, tOut);
                if (outAlpha > 0.01f) {
                    const float maxDrawW = float(kCenterW - 28);
                    const float maxDrawH = 168.f;
                    const float fit = std::min({1.f, maxDrawW / std::max(1.f, float(exitingSlot_.mainW)),
                                                maxDrawH / std::max(1.f, float(exitingSlot_.mainH))});
                    const float sc = std::lerp(1.f, 1.07f, easeOut);
                    const float dw = float(exitingSlot_.mainW) * fit * sc;
                    const float dh = float(exitingSlot_.mainH) * fit * sc;
                    const float fx = float(kCenterW) * 0.5f - dw * 0.5f;
                    const float fy = 124.f - 40.f * easeOut - dh * 0.5f;
                    blitPremulRgba(centerBuf_, kCenterW, kCenterH, exitingSlot_.mainPremul, exitingSlot_.mainW, exitingSlot_.mainH,
                                   fx, fy, dw, dh, 1.f, 1.f, 1.f, outAlpha * (1.f - easeOut * 0.65f));
                    if (!exitingSlot_.mainSoftAlpha.empty()) {
                        float gr, gg, gb;
                        rgbFloats(lerpRgb(pal.centerLit, pal.centerGlow, 0.55f), gr, gg, gb);
                        blitMaskPremul(centerBuf_, kCenterW, kCenterH, exitingSlot_.mainSoftAlpha, exitingSlot_.mainW, exitingSlot_.mainH,
                                       fx, fy, dw, dh, gr, gg, gb, outAlpha * easeOut * 0.85f);
                    }
                    centerHasContent_ = true;
                }
            }

            if (heldSlot_.token && !heldSlot_.mainPremul.empty()) {
                const float easeIn = easeOutCubic(tIn);
                const float inAlpha = lyrics3d::smoothstep(0.f, screen2D?1.f:0.35f, tIn);

                const float promoteOffsetY = std::lerp(36.f, 0.f, easeIn);
                const float promoteScale = std::lerp(0.64f, 1.f, easeIn);
                const float maxDrawW = float(kCenterW - 28);
                const float maxDrawH = 168.f;
                const float fit = std::min({1.f, maxDrawW / std::max(1.f, float(heldSlot_.mainW)),
                                            maxDrawH / std::max(1.f, float(heldSlot_.mainH))});
                const float dw = float(heldSlot_.mainW) * fit * promoteScale;
                const float dh = float(heldSlot_.mainH) * fit * promoteScale;
                const float cx = float(kCenterW) * 0.5f;
                const float cy = 124.f + promoteOffsetY;
                const float fx = cx - dw * 0.5f;
                const float fy = cy - dh * 0.5f;

                const float transSoft = (1.f - easeIn) * 0.36f;
                centerHasHeldPixels_=blitPremulRgba(centerBuf_, kCenterW, kCenterH,
                    heldSlot_.mainPremul, heldSlot_.mainW, heldSlot_.mainH,
                    fx, fy, dw, dh, 1.f, 1.f, 1.f, inAlpha*(1.f-transSoft*0.55f), &visible);
                if (transSoft > 0.04f && !heldSlot_.mainSoftAlpha.empty()) {
                    float gr, gg, gb;
                    rgbFloats(lerpRgb(pal.centerLit, pal.centerGlow, 0.55f), gr, gg, gb);
                    centerHasHeldPixels_=blitMaskPremul(centerBuf_, kCenterW, kCenterH,
                        heldSlot_.mainSoftAlpha, heldSlot_.mainW, heldSlot_.mainH,
                        fx, fy, dw, dh, gr, gg, gb, inAlpha*transSoft*0.85f, &visible)||centerHasHeldPixels_;
                }
                centerHasContent_=centerHasContent_||centerHasHeldPixels_;

                if (!heldSlot_.nextAlpha.empty() && heldSlot_.nextW > 0 && heldSlot_.nextH > 0) {
                    const float nextIn = std::clamp((enterAgeSec_ - 0.10f) / 0.34f, 0.f, 1.f);
                    const float nextEase = easeOutCubic(nextIn);
                    if (nextEase > 0.01f) {
                        const float nFit = std::min({0.78f, float(kCenterW - 60) / float(heldSlot_.nextW), 68.f / float(heldSlot_.nextH)});
                        const float nw = float(heldSlot_.nextW) * nFit;
                        const float nh = float(heldSlot_.nextH) * nFit;
                        const float nx = cx - nw * 0.5f;
                        const float ny = std::min(float(kCenterH) - nh - 2.f,
                                                  fy + dh * 0.90f + std::lerp(12.f, 2.f, nextEase));
                        float sr, sg, sb;
                        rgbFloats(pal.subline, sr, sg, sb);
                        centerHasContent_=blitMaskPremul(centerBuf_, kCenterW, kCenterH, heldSlot_.nextAlpha,
                            heldSlot_.nextW, heldSlot_.nextH, nx, ny, nw, nh, sr, sg, sb, 0.78f*nextEase)||centerHasContent_;
                    }
                }
            }

            if (cfg.yu7Sparkles && !sparkles_.empty()) {
                if (blitSparklesPremul(centerBuf_)) centerHasContent_ = true;
            }

            if (centerHasContent_) {
                unpremultiplyToStraight(centerBuf_);
                const bool ok = uploadAndDrawFixed(api, centerTexId_, centerBuf_, kCenterW, kCenterH,
                                                   geom.centerX, geom.centerY, geom.centerW, geom.centerH, centerDrawAlpha, stats);
                drewHeld=ok&&centerHasHeldPixels_;
            }
            lastCenterUploadMs_ = now;
            centerDirty_ = false;
        } else if (centerHasContent_ && centerTexId_) {
            drewHeld=drawFixed(api, centerTexId_, geom.centerX, geom.centerY, geom.centerW, geom.centerH, centerDrawAlpha)
                &&centerHasHeldPixels_;
        }

        if (heldSlot_.token) {
            metrics.sources[0] = {heldSlot_.token, std::max(1, heldSlot_.mainW), std::max(1, heldSlot_.mainH), drewHeld};
        }

        // ------------------------------------------------------------------
        // 3. Optional Bottom Ambient Glow Strip (1 tiny 256x32 handle)
        // ------------------------------------------------------------------
        if (cfg.yu7AmbientBar) {
            if (!ambientTexId_) {
                const auto barPixels = buildAmbientBarSprite(256, 32);
                ambientTexId_ = api.create(api.ctx, 256, 32);
                if (ambientTexId_) {
                    if (!api.update(api.ctx, ambientTexId_, barPixels.data(), barPixels.size(), 256 * 4)) {
                        api.destroy(api.ctx, ambientTexId_);
                        ambientTexId_ = 0;
                    }
                }
            }
            if (ambientTexId_) {
                const float steady = 0.95f + 0.05f * std::sin(float(now % 600000) * 0.0014f);
                float br, bg, bb;
                rgbFloats(pal.ambientBar, br, bg, bb);
                drawFixed(api, ambientTexId_, geom.barX, geom.barY, geom.barW, geom.barH,
                          masterAlpha * 0.56f * steady, br, bg, bb);
            }
        } else if (ambientTexId_) {
            api.destroy(api.ctx, ambientTexId_);
            ambientTexId_ = 0;
        }

        return metrics;
    }

private:
    struct WingWord {
        std::wstring text;
        int side{};
        float uFrac{};
        float vFrac{};
        float swayPhaseX{}, swayPhaseY{};
        float swayFreqX{0.62f}, swayFreqY{0.82f};
        float swayAmpX{9.f}, swayAmpY{6.5f};
        float scaleVar{1.f};
        float enterDelay{};
        int w{}, h{};
        int bw{}, bh{};
        bool rasterized{};
        std::vector<uint8_t> sharpPremul;
        std::vector<uint8_t> blurAlpha; // Half-resolution 1-byte alpha mask!
    };

    struct WingGeneration {
        bool active{};
        uint64_t token{};
        std::shared_ptr<const Line> sourceLine;
        int depthGen{};
        float lifeAge{};
        float promoAge{};
        std::vector<WingWord> words;

        void clear() {
            words.clear();
            sourceLine.reset();
            active = false;
            token = 0;
            depthGen = 0;
            lifeAge = promoAge = 0.f;
        }
    };

    struct SparkleParticle {
        float x{}, y{};
        float vx{}, vy{};
        float age{}, life{1.1f};
        float size{14.f};
        float phase{}, freq{6.f};
        uint32_t rgb{0xffffff};
    };

    struct Slot {
        uint64_t token{};
        std::shared_ptr<const Line> input;
        TypefaceBinding type{Typeface{}};
        Anchor::Lyrics3DStyle style{};
        int zhFont{}, enFont{};
        std::optional<lyrics::LyricPlan> plan;
        lyrics::LyricRevealMode reveal{};
        bool allowEstimated{};

        std::vector<uint8_t> mainSharpAlpha;
        std::vector<uint8_t> mainGlowAlpha;
        std::vector<uint8_t> mainSoftAlpha; // 1-byte boosted glow mask
        std::vector<uint8_t> mainPremul;
        int mainW{}, mainH{}, inkLeft{}, inkRight{};
        float lastKaraokeProgress{-1.f};
        bool lastKaraokeEnabled{};
        uint32_t lastThemeRgb{};

        std::vector<uint8_t> nextAlpha; // 1-byte next-line mask
        int nextW{}, nextH{};

        void retire() {
            mainSharpAlpha.clear();
            mainGlowAlpha.clear();
            mainSoftAlpha.clear();
            mainPremul.clear();
            nextAlpha.clear();
            token = 0;
            mainW = mainH = nextW = nextH = 0;
            lastKaraokeProgress = -1.f;
            lastThemeRgb = 0;
            plan.reset();
            input.reset();
            type = TypefaceBinding{Typeface{}};
            style = {};
        }
    };

    bool renderRunRgba(const std::wstring& text, float px, int maxW, const TypefaceBinding& fallbackType,
                       int zhFontSlot, int enFontSlot, int& w, int& h, std::vector<uint8_t>& rgba, HudStats* stats) {
        const auto valid = [&] {
            return w > 0 && h > 0 && rgba.size() == uint64_t(w) * h * 4;
        };
        const bool hasCjk = hasAnyCjk(text);
        const bool useArt = hasCjk ? zhFontSlot > 0 : enFontSlot > 0 && hasAnyLatin(text);
        auto type = fallbackType;
        if (useArt) {
            try {
                artFonts_.ensureLoaded(fallbackType.resources);
                const bool drawn = hasCjk
                    ? artFonts_.renderZh(zhFontSlot, text, px, maxW, w, h, rgba)
                    : artFonts_.renderEn(enFontSlot, text, px, maxW, w, h, rgba);
                if (drawn && valid()) return true;
            } catch (...) {
                artFonts_.reset();
            }
            type.slot = 0;
            wcscpy_s(type.family.data(), type.family.size(), L"Noto Sans SC");
        }
        return bitmap_.render(text, px, maxW, VISE_TEXT_ALIGN_CENTER, w, h, rgba, 0, 0xffffff, type, stats)
            && valid();
    }

    bool drawFixed(const CanvasApi& api, uint32_t& texId,
                   float x, float y, float w, float h, float alpha,
                   float r = 1.f, float g = 1.f, float b = 1.f) {
        if (!texId) return false;
        if (api.draw(api.ctx, texId, x, y, w, h, r, g, b, alpha)) return true;
        api.destroy(api.ctx, texId);
        texId = 0;
        return false;
    }

    bool uploadAndDrawFixed(const CanvasApi& api, uint32_t& texId, const std::vector<uint8_t>& buf,
                            int tw, int th, float x, float y, float w, float h, float alpha, HudStats* stats) {
        if (!texId) texId = api.create(api.ctx, uint32_t(tw), uint32_t(th));
        if (!texId) return false;
        {
            HudStageTimer timer{stats ? &stats->uploadUs : nullptr};
            if (!api.update(api.ctx, texId, buf.data(), buf.size(), uint32_t(tw * 4))) {
                api.destroy(api.ctx, texId);
                texId = 0;
                return false;
            }
        }
        return drawFixed(api, texId, x, y, w, h, alpha);
    }

    void clearWingStack() {
        for (auto& g : wingGens_) g.clear();
        leftHasContent_ = rightHasContent_ = false;
    }

    void advanceWingStack(float dt) {
        for (auto& g : wingGens_) {
            if (!g.active) continue;
            g.lifeAge += dt;
            g.promoAge += dt;
            if (g.depthGen >= 3 && g.promoAge >= 0.85f) {
                g.clear();
                leftDirty_ = rightDirty_ = true;
            }
        }
    }

    // Populate lightweight word layout metadata immediately (0.01 ms); actual glyph+blur rasterization
    // happens progressively (<= 2 words/frame) hidden inside each word's enterDelay!
    void prepareWingMetadata(WingGeneration& gen, const Anchor& anchor) {
        gen.words.clear();
        if (!gen.sourceLine) return;
        const auto& cfg = anchor.lyrics3d;
        const int perGenCount = std::clamp(int(std::lround(cfg.yu7WingDensity * 0.78f)), 2, int(maxWingsPerGen));
        auto words = extractWingWordsForCue(*gen.sourceLine, perGenCount, gen.token * 911ull + uint64_t(gen.depthGen) * 37);
        if (words.empty()) return;

        static constexpr std::array<float, 6> kLaneU{0.10f, 0.38f, 0.66f, 0.90f, 0.24f, 0.78f};
        static constexpr std::array<float, 6> kLaneV{-0.42f, 0.38f, -0.18f, 0.44f, 0.14f, -0.48f};
        const size_t laneShift = size_t(gen.token % kLaneU.size());

        gen.words.reserve(words.size());
        for (size_t i = 0; i < words.size(); ++i) {
            const int side = (i % 2 == 0) ? -1 : 1;
            const size_t lane = (i / 2 + laneShift) % kLaneU.size();
            const uint64_t seed = gen.token * 1315423911ull + uint64_t(i + 1) * 2654435761ull;

            WingWord ww;
            ww.text = std::move(words[i]);
            ww.side = side;
            ww.uFrac = std::clamp(kLaneU[lane] + (hash01(seed + 1) - 0.5f) * 0.14f, 0.10f, 0.90f);
            ww.vFrac = std::clamp(kLaneV[lane] * (side > 0 ? -1.f : 1.f) + (hash01(seed + 2) - 0.5f) * 0.22f, -0.58f, 0.58f);
            ww.swayPhaseX = hash01(seed + 3) * 6.283185f;
            ww.swayPhaseY = hash01(seed + 4) * 6.283185f;
            ww.swayFreqX = 0.52f + 0.38f * hash01(seed + 5);
            ww.swayFreqY = 0.68f + 0.44f * hash01(seed + 6);
            ww.swayAmpX = 7.f + 7.f * hash01(seed + 7);
            ww.swayAmpY = 5.f + 5.5f * hash01(seed + 8);
            ww.scaleVar = 0.92f + 0.20f * hash01(seed + 9);
            ww.enterDelay = 0.045f * float(i);
            ww.rasterized = false;
            gen.words.push_back(std::move(ww));
        }
    }

    bool rasterizePendingWingWords(const Anchor& anchor, const Palette& pal, HudStats* stats, int budget) {
        const auto& cfg = anchor.lyrics3d;
        const auto& style = anchor.lyrics3dStyle;
        const float blurScale = std::clamp(cfg.yu7BlurStrength * 0.01f, 0.f, 1.6f);
        const int bokehRadius = std::max(2, int(std::lround(6.8f * std::max(0.25f, blurScale))));
        const int pad = std::min(18, bokehRadius * 2 + 4);

        TypefaceBinding wingType = style.type;
        wingType.weight = 700;
        wingType.outline = 0.f;
        wingType.ink = 0;
        wingType.supersample = 1;

        int built = 0;
        std::vector<uint8_t> rawRgba, alpha, tightHalo, halfAlpha;
        for (auto& gen : wingGens_) {
            if (!gen.active) continue;
            for (auto& ww : gen.words) {
                if (ww.rasterized) continue;
                ww.rasterized = true;
                int rw = 0, rh = 0;
                if (!renderRunRgba(ww.text, 44.f, 360, wingType, cfg.yu7ZhFont, cfg.yu7EnFont, rw, rh, rawRgba, stats)) {
                    ww.sharpPremul.clear();
                    ww.blurAlpha.clear();
                    continue;
                }
                extractPaddedAlpha(rawRgba, rw, rh, pad, alpha, ww.w, ww.h);
                const bool hasCjkWord = hasAnyCjk(ww.text);
                const bool isArtScript = !hasCjkWord && cfg.yu7EnFont >= lyrics3d::Yu7FontDancing && hasAnyLatin(ww.text);
                const bool isHeavySerif = hasCjkWord && (cfg.yu7ZhFont == lyrics3d::Yu7ZhSkySerif || cfg.yu7ZhFont == lyrics3d::Yu7ZhCinemaSerif);
                thickenAlpha(alpha, ww.w, ww.h, isArtScript ? 0.28f : isHeavySerif ? 0.22f : 0.44f);
                gaussianBlurAlpha(alpha.data(), tightHalo, ww.w, ww.h, 3, &blurScratch_);
                composeLuminousGlowPremul(alpha, tightHalo, pal.wingCore, pal.wingHalo, 0.80f, ww.sharpPremul);

                downsampleAlpha2x(alpha, ww.w, ww.h, halfAlpha, ww.bw, ww.bh);
                gaussianBlurAlpha(halfAlpha.data(), ww.blurAlpha, ww.bw, ww.bh, std::max(1, bokehRadius / 2), &blurScratch_);
                boostAlphaMask(ww.blurAlpha, 1.38f);
                if (++built >= budget) return true;
            }
        }
        return built > 0;
    }

    void pushNewWingGeneration(uint64_t token, const std::shared_ptr<const Line>& line, const Anchor& anchor) {
        for (auto& g : wingGens_) {
            if (!g.active) continue;
            if (g.depthGen >= 3) g.clear();
            else { ++g.depthGen; g.promoAge = 0.f; }
        }
        WingGeneration* freeSlot = nullptr;
        for (auto& g : wingGens_) {
            if (!g.active) { freeSlot = &g; break; }
        }
        if (!freeSlot) {
            freeSlot = &wingGens_[0];
            for (auto& g : wingGens_) {
                if (g.depthGen > freeSlot->depthGen || (g.depthGen == freeSlot->depthGen && g.lifeAge > freeSlot->lifeAge))
                    freeSlot = &g;
            }
            freeSlot->clear();
        }
        freeSlot->active = true;
        freeSlot->token = token;
        freeSlot->sourceLine = line;
        freeSlot->depthGen = 0;
        freeSlot->lifeAge = 0.f;
        freeSlot->promoAge = 0.f;
        prepareWingMetadata(*freeSlot, anchor);
    }

    bool compositeWingSide(std::vector<uint8_t>& buf, int side, const Palette& pal,
                           float screenW, float screenH, float blurStrength) {
        const float blurCap = std::clamp(blurStrength, 0.f, 1.6f);
        const float canvasAspectX = (screenH > 1.f && screenW > 1.f)
            ? (float(kWingW) / float(kWingH)) / (screenW / screenH)
            : 1.f;
        constexpr float wingResScale = float(kWingW) / 1024.f;
        constexpr float wingFontComp = 56.f / 44.f;

        float mr, mg, mb, br, bg, bb;
        rgbFloats(pal.wingMid, mr, mg, mb);
        rgbFloats(pal.wingBokeh, br, bg, bb);

        bool drewAny = false;
        for (int passGen = 0; passGen <= 3; ++passGen) {
            for (const auto& gen : wingGens_) {
                if (!gen.active || gen.depthGen != passGen) continue;
                const float promoT = easeOutCubic(std::clamp(gen.promoAge / 0.70f, 0.f, 1.f));

                float tierScale = 1.f, tierDefocus = 0.f, tierOpacity = 1.f;
                if (passGen == 0) {
                    tierScale = std::lerp(0.68f, 0.86f, promoT);
                    tierDefocus = std::lerp(0.30f, 0.00f, promoT);
                    tierOpacity = std::lerp(0.00f, 0.94f, promoT);
                } else if (passGen == 1) {
                    tierScale = std::lerp(0.86f, 1.24f, promoT);
                    tierDefocus = std::lerp(0.00f, 0.34f, promoT);
                    tierOpacity = std::lerp(0.94f, 0.80f, promoT);
                } else if (passGen == 2) {
                    tierScale = std::lerp(1.24f, 1.82f, promoT);
                    tierDefocus = std::lerp(0.34f, 0.94f, promoT);
                    tierOpacity = std::lerp(0.80f, 0.64f, promoT);
                } else {
                    const float exitT = easeOutCubic(std::clamp(gen.promoAge / 0.80f, 0.f, 1.f));
                    tierScale = std::lerp(1.82f, 2.20f, exitT);
                    tierDefocus = 1.0f;
                    tierOpacity = std::lerp(0.64f, 0.00f, exitT);
                }

                const float effDefocus = std::clamp(tierDefocus * std::min(1.f, blurCap), 0.f, 1.f);
                if (tierOpacity <= 0.006f) continue;

                for (const auto& ww : gen.words) {
                    if (ww.side != side || ww.sharpPremul.empty() || ww.blurAlpha.empty()) continue;

                    float wordEnter = 1.f;
                    if (passGen == 0) {
                        wordEnter = easeOutCubic(std::clamp((gen.lifeAge - ww.enterDelay) / 0.52f, 0.f, 1.f));
                    }
                    const float wordAlpha = tierOpacity * wordEnter;
                    if (wordAlpha <= 0.008f) continue;

                    const float t = gen.lifeAge;
                    const float swayX = std::sin(t * ww.swayFreqX + ww.swayPhaseX) * ww.swayAmpX * wingResScale;
                    const float swayY = std::cos(t * ww.swayFreqY + ww.swayPhaseY) * ww.swayAmpY * wingResScale;

                    const float baseX = side < 0
                        ? float(kWingW) * (0.08f + 0.84f * ww.uFrac)
                        : float(kWingW) * (0.92f - 0.84f * ww.uFrac);
                    const float baseY = float(kWingH) * (0.50f + 0.44f * ww.vFrac);

                    const float enterScale = passGen == 0 ? std::lerp(0.84f, 1.f, wordEnter) : 1.f;
                    const float s = 0.74f * wingResScale * wingFontComp * tierScale * ww.scaleVar * enterScale;
                    const float dw = float(ww.w) * s * canvasAspectX;
                    const float dh = float(ww.h) * s;
                    const float cx = baseX + swayX;
                    const float cy = baseY + swayY;

                    const float sharpAlpha = wordAlpha * (1.f - effDefocus * 0.92f);
                    const float blurAlpha = wordAlpha * effDefocus * (passGen >= 2 ? 0.92f : 0.72f);

                    if (blurAlpha > 0.008f) {
                        const float bGrow = 1.f + (passGen >= 2 ? 0.09f : 0.04f) * std::min(1.2f, blurCap);
                        const float bW = dw * bGrow;
                        const float bH = dh * bGrow;
                        const float cr = passGen >= 2 ? br : std::lerp(mr, br, 0.5f);
                        const float cg = passGen >= 2 ? bg : std::lerp(mg, bg, 0.5f);
                        const float cb = passGen >= 2 ? bb : std::lerp(mb, bb, 0.5f);
                        blitMaskPremul(buf, kWingW, kWingH, ww.blurAlpha, ww.bw, ww.bh,
                                       cx - bW * 0.5f, cy - bH * 0.5f, bW, bH, cr, cg, cb, blurAlpha);
                        drewAny = true;
                    }
                    if (sharpAlpha > 0.008f) {
                        const float mix = passGen == 0 ? 1.f : 0.88f;
                        blitPremulRgba(buf, kWingW, kWingH, ww.sharpPremul, ww.w, ww.h,
                                       cx - dw * 0.5f, cy - dh * 0.5f, dw, dh,
                                       std::lerp(mr, 1.f, mix), std::lerp(mg, 1.f, mix), std::lerp(mb, 1.f, mix),
                                       sharpAlpha);
                        drewAny = true;
                    }
                }
            }
        }
        return drewAny;
    }

    bool prepareCenterSlot(uint64_t token, const std::shared_ptr<const Line>& input,
                           const Anchor& anchor, bool newCue, bool textChanged, HudStats* stats) try {
        const auto& cfg = anchor.lyrics3d;
        const auto& style = anchor.lyrics3dStyle;
        TypefaceBinding type = style.type;
        type.supersample = anchor.type.supersample;
        type.outline = 0.f;
        type.ink = 0;

        if (!newCue && !textChanged && heldSlot_.type.sameRaster(type) &&
            heldSlot_.style == style && heldSlot_.zhFont == cfg.yu7ZhFont &&
            heldSlot_.enFont == cfg.yu7EnFont&&heldSlot_.reveal==anchor.lyrics2DRevealMode&&
            heldSlot_.allowEstimated==anchor.lyrics2DAllowEstimatedFallback&&
            heldSlot_.input->clock.lineStartMs==input->clock.lineStartMs&&
            heldSlot_.input->clock.lineEndMs==input->clock.lineEndMs) return true;

        Slot slot;
        constexpr float heroPx = 68.f;
        constexpr int heroWrap = 940;

        std::vector<uint8_t> combinedRgba;
        int combinedW = 0, combinedH = 0;

        const auto renderBand = [&](const std::wstring& text, bool original, int& width, int& height,
                                    std::vector<uint8_t>& rgba) {
            auto bandType = type;
            if (original) bandType.weight = style.originalStyle.weight;
            const float size = original ? heroPx * std::clamp(style.originalStyle.scale * 0.01f, 0.55f, 0.90f) : heroPx;
            return renderRunRgba(text, size, heroWrap, bandType, cfg.yu7ZhFont, cfg.yu7EnFont, width, height, rgba, stats);
        };
        const bool bilingual = input->originalAt > 1 && input->originalAt < input->text.size();
        if (bilingual) {
            std::vector<uint8_t> firstRgba, secondRgba;
            int firstW = 0, firstH = 0, secondW = 0, secondH = 0;
            const bool firstOk = renderBand(input->text.substr(0,input->originalAt-1), input->firstOriginal,
                                            firstW, firstH, firstRgba);
            const bool secondOk = renderBand(input->text.substr(input->originalAt), !input->firstOriginal,
                                             secondW, secondH, secondRgba);

            if (firstOk && secondOk) {
                combinedW = std::max(firstW, secondW);
                const int gapY = 8;
                combinedH = firstH + gapY + secondH;
                combinedRgba.assign(size_t(combinedW) * combinedH * 4, 0);
                const int firstLeft = (combinedW - firstW) / 2;
                for (int y = 0; y < firstH; ++y)
                    std::copy_n(firstRgba.data() + size_t(y) * firstW * 4, size_t(firstW) * 4,
                                combinedRgba.data() + (size_t(y) * combinedW + firstLeft) * 4);
                const int secondLeft = (combinedW - secondW) / 2;
                const int secondTop = firstH + gapY;
                for (int y = 0; y < secondH; ++y) {
                    const uint8_t* srcRow = secondRgba.data() + size_t(y) * secondW * 4;
                    uint8_t* dstRow = combinedRgba.data() + (size_t(secondTop + y) * combinedW + secondLeft) * 4;
                    for (int x = 0; x < secondW; ++x) {
                        const uint32_t a = (uint32_t(srcRow[x * 4 + 3]) * 235u) >> 8;
                        if (a > dstRow[x * 4 + 3]) {
                            dstRow[x * 4 + 0] = 255;
                            dstRow[x * 4 + 1] = 255;
                            dstRow[x * 4 + 2] = 255;
                            dstRow[x * 4 + 3] = uint8_t(a);
                        }
                    }
                }
            } else if (firstOk) {
                combinedRgba = std::move(firstRgba); combinedW = firstW; combinedH = firstH;
            } else if (secondOk) {
                combinedRgba = std::move(secondRgba); combinedW = secondW; combinedH = secondH;
            }
        } else {
            if (!renderBand(input->text, input->firstOriginal, combinedW, combinedH, combinedRgba)) return false;
        }

        if (combinedRgba.empty() || combinedW <= 0 || combinedH <= 0) return false;

        constexpr int glowPad = 16;
        extractPaddedAlpha(combinedRgba, combinedW, combinedH, glowPad, slot.mainSharpAlpha, slot.mainW, slot.mainH);
        if (slot.mainW <= 0 || slot.mainH <= 0) return false;
        const size_t pixels = size_t(slot.mainW) * slot.mainH;
        if (slot.mainSharpAlpha.size() != pixels) return false;
        gaussianBlurAlpha(slot.mainSharpAlpha.data(), slot.mainGlowAlpha, slot.mainW, slot.mainH, 7, &blurScratch_);
        if (slot.mainGlowAlpha.size() != pixels) return false;
        slot.mainSoftAlpha = slot.mainGlowAlpha;
        boostAlphaMask(slot.mainSoftAlpha, 1.15f);

        int minX = slot.mainW, maxX = 0;
        for (int y = 0; y < slot.mainH; ++y) {
            const uint8_t* row = slot.mainSharpAlpha.data() + size_t(y) * slot.mainW;
            for (int x = 0; x < slot.mainW; ++x) {
                if (row[x] > 24) {
                    minX = std::min(minX, x);
                    maxX = std::max(maxX, x);
                }
            }
        }
        slot.inkLeft = minX < maxX ? minX : glowPad;
        slot.inkRight = minX < maxX ? maxX : std::max(glowPad + 1, slot.mainW - glowPad);
        const auto* next=panoramaNextCue(*input);
        if (next||!input->next.empty()) {
            std::wstring previewText = next?next->first:input->next;
            if (auto nl = previewText.find(L'\n'); nl != std::wstring::npos) previewText.resize(nl);
            previewText = stripNotes(previewText);
            if (!previewText.empty()) {
                TypefaceBinding nextType = type;
                const bool nextOriginal=next?next->firstTrack==LyricTrack::Original:input->nextFirstOriginal;
                nextType.weight = nextOriginal ? style.originalStyle.weight : 600;
                const float nextSize = nextOriginal
                    ? 44.f * std::clamp(style.originalStyle.scale * 0.01f, 0.55f, 0.90f) : 44.f;
                std::vector<uint8_t> rgba;
                int nw = 0, nh = 0;
                if (renderRunRgba(previewText, nextSize, 920, nextType, cfg.yu7ZhFont, cfg.yu7EnFont, nw, nh, rgba, stats)) {
                    constexpr int nPad = 5;
                    std::vector<uint8_t> nAlpha, nHalo;
                    extractPaddedAlpha(rgba, nw, nh, nPad, nAlpha, slot.nextW, slot.nextH);
                    gaussianBlurAlpha(nAlpha.data(), nHalo, slot.nextW, slot.nextH, 3, &blurScratch_);
                    slot.nextAlpha.resize(nAlpha.size());
                    for (size_t i = 0; i < nAlpha.size(); ++i) {
                        const uint32_t fg = nAlpha[i];
                        const uint32_t ga = (uint32_t(nHalo[i]) * 110u) >> 8;
                        slot.nextAlpha[i] = uint8_t(std::min(255u, fg + ((ga * (255u - fg) + 127u) >> 8)));
                    }
                }
            }
        }

        slot.token = token;
        slot.input = input;
        slot.plan=makeLyricPlan(*input,anchor);
        slot.reveal=anchor.lyrics2DRevealMode;
        slot.allowEstimated=anchor.lyrics2DAllowEstimatedFallback;
        slot.type = type;
        slot.style = style;
        slot.zhFont = cfg.yu7ZhFont;
        slot.enFont = cfg.yu7EnFont;

        static_assert(std::is_nothrow_move_assignable_v<Slot>);
        if (newCue) {
            if (heldSlot_.token && !heldSlot_.mainPremul.empty()) {
                exitingSlot_ = std::move(heldSlot_);
                exitAgeSec_ = 0.f;
            }
            enterAgeSec_ = holdAgeSec_ = 0.f;
        }
        heldSlot_ = std::move(slot);
        lastActiveToken_ = token;
        centerDirty_ = true;
        return true;
    } catch (...) {
        // Keep the last complete slot available for pauses and retry the new raster on the next cue frame.
        return false;
    }

    bool updateCenterHeroCpu(Slot& slot, const Palette& pal, bool karaokeEnabled, float progress) {
        const float quantized = karaokeEnabled ? std::floor(progress * 60.f) / 60.f : 1.f;
        if (!slot.mainPremul.empty() && slot.lastKaraokeEnabled == karaokeEnabled &&
            slot.lastThemeRgb == pal.centerGlow &&
            std::abs(quantized - slot.lastKaraokeProgress) < 0.015f) {
            return false;
        }
        composeCenterHeroPremul(slot.mainSharpAlpha, slot.mainGlowAlpha, slot.mainW, slot.mainH,
                                slot.inkLeft, slot.inkRight, pal, karaokeEnabled, quantized, slot.mainPremul);
        slot.lastKaraokeProgress = quantized;
        slot.lastKaraokeEnabled = karaokeEnabled;
        slot.lastThemeRgb = pal.centerGlow;
        return true;
    }

    void emitWordSparkles(float emitX, float emitY, float spreadX,
                          uint32_t primaryRgb, uint32_t accentRgb, float dt, uint64_t now) {
        sparkleEmitAccum_ += dt * 19.f;
        int toEmit = std::min(4, int(sparkleEmitAccum_));
        sparkleEmitAccum_ -= float(toEmit);
        for (int i = 0; i < toEmit; ++i) {
            if (sparkles_.size() >= 48) break;
            const uint64_t s = (++sparkleSerial_) * 2654435761ull ^ now;
            SparkleParticle p;
            p.x = emitX + (hash01(s + 1) - 0.5f) * spreadX;
            p.y = emitY + (hash01(s + 2) - 0.5f) * 10.f;
            p.vx = (hash01(s + 3) - 0.5f) * 18.f;
            p.vy = -(28.f + 36.f * hash01(s + 4));
            p.age = 0.f;
            p.life = 0.85f + 0.75f * hash01(s + 5);
            p.size = 9.f + 13.f * hash01(s + 6);
            p.phase = hash01(s + 7) * 6.283185f;
            p.freq = 5.5f + 4.5f * hash01(s + 8);
            p.rgb = hash01(s + 9) < 0.72f ? primaryRgb : lerpRgb(primaryRgb, accentRgb, 0.55f);
            sparkles_.push_back(p);
        }
    }

    void stepSparkles(float dt) {
        size_t keep = 0;
        for (size_t i = 0; i < sparkles_.size(); ++i) {
            auto& p = sparkles_[i];
            p.age += dt;
            if (p.age >= p.life) continue;
            p.x += p.vx * dt + std::sin(p.age * 3.8f + p.phase) * 8.f * dt;
            p.y += p.vy * dt;
            p.vy *= std::exp(-0.55f * dt);
            sparkles_[keep++] = p;
        }
        sparkles_.resize(keep);
    }

    bool blitSparklesPremul(std::vector<uint8_t>& buf) const {
        bool drew = false;
        for (const auto& p : sparkles_) {
            const float t = p.age / p.life;
            const float env = lyrics3d::smoothstep(0.f, 0.16f, t) * (1.f - lyrics3d::smoothstep(0.55f, 1.f, t));
            const float twinkle = 0.52f + 0.48f * std::pow(0.5f + 0.5f * std::sin(p.age * p.freq + p.phase), 2.f);
            const float a = env * twinkle;
            if (a > 0.02f) {
                float r, g, b;
                rgbFloats(p.rgb, r, g, b);
                const float sz = p.size * std::lerp(0.65f, 1.15f, lyrics3d::smoothstep(0.f, 0.35f, t)) * (0.82f + 0.18f * twinkle);
                blitMaskPremul(buf, kCenterW, kCenterH, sparkleAlpha_, 32, 32,
                               p.x - sz * 0.5f, p.y - sz * 0.5f, sz, sz, r, g, b, a);
                drew = true;
            }
        }
        return drew;
    }

    Bitmap bitmap_;
    ArtFontBank artFonts_;
    uint32_t centerTexId_{};
    uint32_t leftTexId_{};
    uint32_t rightTexId_{};
    uint32_t ambientTexId_{};
    std::vector<uint8_t> centerBuf_, leftBuf_, rightBuf_, blurScratch_;
    std::vector<uint8_t> sparkleAlpha_;

    uint64_t lastPaintMs_{};
    uint64_t lastLeftUploadMs_{};
    uint64_t lastRightUploadMs_{};
    uint64_t lastCenterUploadMs_{};
    bool leftDirty_{true};
    bool rightDirty_{true};
    bool centerDirty_{true};
    bool leftHasContent_{};
    bool rightHasContent_{};
    bool centerHasContent_{};
    bool centerHasHeldPixels_{};
    Box centerClip_{};

    uint64_t lastActiveToken_{};
    uint32_t lastTrack_{};
    uint32_t lastColorTrack_{}, lastColorStation_{};
    bool hasColorRoll_{};
    int randomPaletteIdx_{0};
    uint64_t colorRollSerial_{};

    float holdAgeSec_{};
    float enterAgeSec_{10.f};
    float exitAgeSec_{10.f};
    float heldKaraoke_{};

    std::array<WingGeneration, maxGenerations> wingGens_{};
    int wingCfgDensity_{-1}, wingCfgBlur_{-1}, wingCfgTheme_{-1}, wingCfgLang_{-1}, wingCfgZhFont_{-1}, wingCfgEnFont_{-1};
    TypefaceBinding wingCfgType_{Typeface{}};

    std::vector<SparkleParticle> sparkles_;
    float sparkleEmitAccum_{};
    uint64_t sparkleSerial_{};

    Slot heldSlot_{};
    Slot exitingSlot_{};
};

} // namespace yu7
} // namespace caption
