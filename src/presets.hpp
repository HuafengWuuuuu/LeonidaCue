#pragma once

#include "display_config.hpp"
#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cwchar>
#include <filesystem>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace caption::presets {

struct CategoryPreset {
    std::wstring name;
    bool builtin{};
    Anchor anchor{};
    bool speaker = true;
    int showTitle = 1, showNotes = 1;
    bool operator==(const CategoryPreset&) const = default;
};

inline bool sameSettings(int kind, const CategoryPreset& a, const CategoryPreset& b) {
    if (a.anchor != b.anchor) return false;
    if (kind < 3) return a.speaker == b.speaker;
    if (kind == 3) return a.showTitle == b.showTitle && a.showNotes == b.showNotes;
    return true;
}

namespace detail {
inline constexpr std::array sections{L"Police", L"NPC", L"Radio", L"Music"};
inline constexpr std::array autoPrefixes{
    L"我的警频预设 ", L"我的路人预设 ", L"我的电台预设 ", L"我的音乐预设 "
};
inline constexpr std::array modes{L"NativeSubtitle", L"NativeNotification", L"Custom"};

inline bool validKind(int kind) {
    return kind >= 0 && kind < int(sections.size());
}

inline int mode(const Anchor& anchor) {
    return anchor.custom ? 2 : anchor.notification ? 1 : 0;
}
}

inline std::vector<CategoryPreset> builtins(int kind) {
    if (!detail::validKind(kind)) return {};
    const auto make = [kind](const wchar_t* name, int mode, int language) {
        CategoryPreset preset{name, true, defaults[kind]};
        preset.anchor.mode(mode);
        preset.anchor.language = language;
        preset.anchor.backdrop = 0;
        preset.anchor.lyrics3dStyle.backdrop = 0;
        return preset;
    };
    if (kind == 0) {
        auto banner = make(L"警频顶栏双语", 2, Dual);
        banner.anchor.x = 50;
        banner.anchor.y = 8;
        banner.anchor.align = VISE_TEXT_ALIGN_CENTER;
        return {banner, make(L"清晰原声通知", 1, Dual)};
    }
    if (kind == 1) {
        auto overhead = make(L"沉浸头顶字幕", 2, Dual);
        overhead.anchor.x = 6;
        overhead.anchor.y = 50;
        overhead.anchor.align = VISE_TEXT_ALIGN_LEFT;
        overhead.anchor.overhead = 1;
        overhead.anchor.overheadDistance = 15;
        auto classic = make(L"经典底部对话", 0, Chinese);
        classic.anchor.overhead = 0;
        return {overhead, classic};
    }
    if (kind == 2) {
        auto radio = make(L"电台双语字幕", 2, Dual);
        radio.anchor.x = 50;
        radio.anchor.y = 86;
        radio.anchor.align = VISE_TEXT_ALIGN_CENTER;
        return {radio, make(L"极简原生电台", 0, Chinese)};
    }
    auto rolling = make(L"右侧滚动歌词", 2, Dual);
    rolling.anchor.x = 94;
    rolling.anchor.y = 50;
    rolling.anchor.align = VISE_TEXT_ALIGN_RIGHT;
    rolling.anchor.rolling = true;
    rolling.showNotes = 3;
    rolling.anchor.lyrics3d.enabled = false;
    auto driving = rolling;
    driving.name = L"兜风 3D 沉浸";
    driving.anchor.lyrics3d = lyrics3d::Config{};
    driving.anchor.lyrics3d.enabled = true;
    driving.anchor.lyrics3dStyle = Anchor::Lyrics3DStyle{};
    driving.anchor.lyrics3dStyle.backdrop = 0;
    auto yu7 = driving;
    yu7.name = L"天际全景屏";
    yu7.anchor.lyrics3d.visualStyle = lyrics3d::StyleYU7Skyscreen;
    yu7.anchor.lyrics3d.vehicleOnly = true;
    yu7.anchor.lyrics3d.carRadioOnly = false;
    yu7.anchor.lyrics3d.yu7Theme = lyrics3d::Yu7ThemeAuto;
    yu7.anchor.lyrics3d.yu7Sparkles = true;
    yu7.anchor.lyrics3d.yu7AmbientBar = true;
    yu7.anchor.lyrics3d.yu7Karaoke = true;
    yu7.anchor.lyrics3d.yu7WingDensity = 8;
    yu7.anchor.lyrics3d.yu7WingSpread = 100;
    yu7.anchor.lyrics3d.yu7BlurStrength = 100;
    yu7.anchor.lyrics3d.yu7PosX = 50;
    yu7.anchor.lyrics3d.yu7PosY = 16;
    yu7.anchor.lyrics3d.yu7CenterScale = 100;
    yu7.anchor.lyrics3d.yu7ZhFont = lyrics3d::Yu7ZhSkySerif;
    yu7.anchor.lyrics3d.yu7EnFont = lyrics3d::Yu7FontPlayfair;
    yu7.anchor.lyrics3d.followPosition = true;
    yu7.anchor.lyrics3d.followView = true;
    yu7.anchor.lyrics3d.facingMode = lyrics3d::FacingCamera;
    yu7.anchor.lyrics3d.baseDistanceM = 14.0f;
    yu7.anchor.lyrics3d.speedExtraDistanceM = 2.0f;
    yu7.anchor.lyrics3d.spreadDeg = 0.0f;
    yu7.anchor.lyrics3d.heightRandomM = 0.0f;
    yu7.anchor.lyrics3d.distanceRandomPct = 0;
    yu7.anchor.lyrics3d.aboveGround = false;
    yu7.anchor.lyrics3d.baseHeightOffsetM = -2.6f;
    yu7.anchor.lyrics3d.fadeInSec = 0.40f;
    yu7.anchor.lyrics3d.fadeOutSec = 0.45f;
    yu7.anchor.lyrics3dStyle.opacity = 92;
    yu7.anchor.lyrics3dStyle.scale = 100;
    yu7.anchor.lyrics3dStyle.type.outline = 0.0f;
    yu7.anchor.lyrics3dStyle.originalStyle.outline = 0.0f;
    auto native = make(L"极简原生歌词", 0, Chinese);
    native.showNotes = 3;
    native.anchor.lyrics3d.enabled = false;
    return {driving, rolling, native, yu7};
}

inline std::wstring summarize(int kind, const CategoryPreset& preset) {
    constexpr std::array modeLabels{L"原生字幕", L"原生通知", L"自定义"};
    constexpr std::array languageLabels{L"仅中文", L"仅原文", L"双语"};
    constexpr std::array facingLabels{L"固定世界", L"面向角色", L"面向镜头"};
    const auto language = [&](int value) {
        return languageLabels[std::clamp(value, int(Chinese), int(Dual))];
    };
    const auto& anchor = preset.anchor;
    const auto* mode = modeLabels[detail::mode(anchor)];
    std::wstring summary;
    const auto append = [&](const std::wstring& part) {
        if (!summary.empty()) summary += L" · ";
        summary += part;
    };
    if (kind == 3 && anchor.lyrics3d.enabled) {
        const auto& cfg = anchor.lyrics3d;
        if (cfg.visualStyle == lyrics3d::StyleYU7Skyscreen) {
            constexpr std::array themeLabels{L"每曲随机色", L"落日玫瑰", L"电光紫", L"冰川蓝", L"琥珀金"};
            append(L"天际全景屏");
            if (cfg.vehicleOnly) append(L"仅载具");
            append(themeLabels[std::clamp(cfg.yu7Theme, int(lyrics3d::Yu7ThemeAuto), int(lyrics3d::Yu7ThemeAmber))]);
        } else {
            append(L"3D 悬浮");
            if (cfg.vehicleOnly) append(L"仅载具");
            append(facingLabels[std::clamp(cfg.facingMode, int(lyrics3d::FacingFixedWorld),
                                          int(lyrics3d::FacingCamera))]);
        }
        append(language(anchor.lyrics3dStyle.language));
        if ((cfg.carRadioOnly || cfg.vehicleOnly) && cfg.fallbackOutsideCar) append(std::wstring(L"其余回退") + mode);
        return summary;
    }
    if (kind == 1 && anchor.overhead > 0)
        append(anchor.overheadOnly() ? L"仅头顶" : L"头顶+原栏");
    append(mode);
    append(language(anchor.language));
    if (kind == 3 && anchor.custom && anchor.rolling) append(L"滚动下一句");
    if (anchor.custom && anchor.backdrop > 0) append(L"背景 " + std::to_wstring(anchor.backdrop) + L"%");
    return summary;
}

namespace detail {
inline std::wstring sectionName(int kind, size_t slot) {
    return std::wstring(L"Preset.") + sections[kind] + L"." + std::to_wstring(slot);
}

inline std::wstring cleanName(std::wstring name) {
    for (auto& ch : name)
        if (ch == L'\r' || ch == L'\n' || ch == L'\0') ch = L' ';
    size_t length = 0;
    for (int count = 0; count < 32 && length < name.size(); ++count) {
        const auto first = name[length++];
        if (first >= 0xd800 && first <= 0xdbff && length < name.size() &&
            name[length] >= 0xdc00 && name[length] <= 0xdfff) ++length;
    }
    name.resize(length);
    if (name.find_first_not_of(L" \t") == std::wstring::npos) name.clear();
    return name;
}

struct IniWriter {
    std::wstring& text;

    void put(const std::wstring& key, const std::wstring& value) const {
        text += key + L"=" + value + L"\r\n";
    }
    void number(const std::wstring& key, int value, int low = 0, int high = 1) const {
        put(key, std::to_wstring(std::clamp(value, low, high)));
    }
    void fixed(const std::wstring& key, float value, int factor, int low = INT_MIN, int high = INT_MAX) const {
        if (!std::isnan(value))
            number(key, int(std::lround(std::clamp(double(value) * factor, double(low), double(high)))),
                   low, high);
    }
    void weight(const std::wstring& key, int value) const {
        number(key, weightStep(value), 400, 800);
    }
    template<class T>
    void panorama(const wchar_t* key, const wchar_t*, T value, int low = 0, int high = 1) const {
        number(key, value, low, high);
    }
    void visualStyle(int value) const {
        put(L"L3D_VisualStyle", std::to_wstring(lyrics3d::supportedVisualStyle(value)));
    }
    void displayMode(const Anchor& anchor) const {
        put(L"Mode", modes[mode(anchor)]);
    }
};

struct IniReader {
    const std::filesystem::path& file;
    const std::wstring& section;

    int integer(const std::wstring& key, int fallback, int low, int high) const {
        wchar_t value[128]{};
        const auto length = GetPrivateProfileStringW(section.c_str(), key.c_str(), L"",
                                                     value, DWORD(std::size(value)), file.c_str());
        wchar_t* end{};
        const auto parsed = std::wcstoll(value, &end, 10);
        return length < std::size(value) - 1 && end != value && !*end
            ? int(std::clamp(parsed, static_cast<long long>(low), static_cast<long long>(high)))
            : fallback;
    }
    template<class T>
    void number(const std::wstring& key, T& value, int low = 0, int high = 1) const {
        value = static_cast<T>(integer(key, int(value), low, high));
    }
    void fixed(const std::wstring& key, float& value, int factor, int low = INT_MIN, int high = INT_MAX) const {
        value = integer(key, int(std::lround(value * factor)), low, high) / float(factor);
    }
    void weight(const std::wstring& key, int& value) const {
        value = weightStep(integer(key, value, 400, 800));
    }
    template<class T>
    void panorama(const wchar_t* key, const wchar_t* legacy, T& value, int low = 0, int high = 1) const {
        const int current = integer(key, -1, low, high);
        value = static_cast<T>(current == -1 ? integer(legacy, int(value), low, high) : current);
    }
    void visualStyle(int& value) const {
        value = lyrics3d::supportedVisualStyle(integer(L"L3D_VisualStyle", value, INT_MIN, INT_MAX));
    }
    void displayMode(Anchor& anchor) const {
        wchar_t value[32]{};
        GetPrivateProfileStringW(section.c_str(), L"Mode", L"", value, DWORD(std::size(value)), file.c_str());
        for (int i = 0; i < int(modes.size()); ++i)
            if (_wcsicmp(value, modes[i]) == 0) anchor.mode(i);
    }
};

template<class IO, class Type>
void typefaceFields(const IO& io, const std::wstring& prefix, Type& type) {
    io.number(prefix + L"Font", type.slot, 0, int(TypefaceResources::Files{}.size()) - 1);
    io.weight(prefix + L"Weight", type.weight);
    io.number(prefix + L"Ink", type.ink, 0, int(palette.size()) - 1);
    io.fixed(prefix + L"OutlineTenths", type.outline, 10, 0, 60);
}

template<class IO, class Style>
void subStyleFields(const IO& io, const std::wstring& prefix, Style& style, int minOpacity = 0) {
    io.number(prefix + L"Scale", style.scale, 50, 200);
    io.number(prefix + L"Opacity", style.opacity, minOpacity, 100);
    io.weight(prefix + L"Weight", style.weight);
    io.number(prefix + L"Ink", style.ink, 0, int(palette.size()) - 1);
    io.fixed(prefix + L"OutlineTenths", style.outline, 10, 0, 60);
}

template<class IO, class Preset>
void fields(const IO& io, int kind, Preset& preset) {
    auto& a = preset.anchor;
    io.displayMode(a);
    io.number(L"X", a.x, 1, 99);
    io.number(L"Y", a.y, 1, 99);
    io.number(L"Scale", a.scale, 50, 200);
    io.number(L"Align", a.align, 0, 2);
    io.number(L"Backdrop", a.backdrop, 0, 100);
    io.number(L"WidthBP", a.widthBP, 0, 10000);
    io.number(L"XFine", a.xFine, -100, 100);
    io.number(L"TextOpacity", a.opacity, 0, 100);
    io.number(L"Language", a.language, Chinese, Dual);
    // The font slot is portable. Families and font resources are resolved by the display.
    typefaceFields(io, L"", a.type);
    subStyleFields(io, L"Orig", a.originalStyle);
    if (kind < 3) io.number(L"Speaker", preset.speaker);
    if (kind == 1) {
        io.number(L"Overhead", a.overhead, 0, 2);
        io.number(L"OverheadDistance", a.overheadDistance, 5, 40);
        io.number(L"OverheadScale", a.overheadScale, 50, 200);
    }
    if (kind != 3) return;
    io.number(L"Rolling", a.rolling);
    io.number(L"NextScale", a.nextScale, 50, 150);
    io.number(L"NextOpacity", a.nextOpacity, 0, 100);
    subStyleFields(io, L"Title", a.titleStyle);
    io.number(L"ShowTitle", preset.showTitle, 0, 3);
    io.number(L"ShowNotes", preset.showNotes, 0, 3);

    auto& cfg = a.lyrics3d;
    io.number(L"L3D_Enabled", cfg.enabled);
    io.number(L"L3D_CarRadioOnly", cfg.carRadioOnly);
    io.number(L"L3D_VehicleOnly", cfg.vehicleOnly);
    io.number(L"L3D_FallbackOutsideCar", cfg.fallbackOutsideCar);
    io.number(L"L3D_InitSpeedPct", cfg.initSpeedPct, 0, 180);
    io.fixed(L"L3D_SpeedDecayTenths", cfg.speedDecay, 10);
    io.fixed(L"L3D_FadeInMs", cfg.fadeInSec, 1000);
    io.fixed(L"L3D_FadeOutMs", cfg.fadeOutSec, 1000);
    io.fixed(L"L3D_BaseDistanceM", cfg.baseDistanceM, 1);
    io.fixed(L"L3D_SpeedExtraDistanceM", cfg.speedExtraDistanceM, 1);
    io.fixed(L"L3D_SpeedMaxRefTenths", cfg.speedMaxRefMps, 10);
    io.fixed(L"L3D_SpreadDeg", cfg.spreadDeg, 1);
    io.fixed(L"L3D_YawTiltDeg", cfg.yawTiltDeg, 1);
    io.fixed(L"L3D_HeightRandomTenths", cfg.heightRandomM, 10);
    io.fixed(L"L3D_BaseHeightOffsetTenths", cfg.baseHeightOffsetM, 10);
    io.number(L"L3D_DistanceRandomPct", cfg.distanceRandomPct, 0, 60);
    io.number(L"L3D_AboveGround", cfg.aboveGround);
    io.number(L"L3D_FollowPosition", cfg.followPosition);
    io.number(L"L3D_FollowView", cfg.followView);
    io.number(L"L3D_FacingMode", cfg.facingMode, lyrics3d::FacingFixedWorld, lyrics3d::FacingCamera);
    io.number(L"L3D_BacksideMode", cfg.backsideMode, lyrics3d::BacksideMirror, lyrics3d::BacksideHide);
    io.visualStyle(cfg.visualStyle);
    io.panorama(L"PanoramaTheme", L"L3D_YU7Theme", cfg.yu7Theme, lyrics3d::Yu7ThemeAuto, lyrics3d::Yu7ThemeAmber);
    io.panorama(L"PanoramaSparkles", L"L3D_YU7Sparkles", cfg.yu7Sparkles);
    io.panorama(L"PanoramaAmbientBar", L"L3D_YU7AmbientBar", cfg.yu7AmbientBar);
    io.panorama(L"PanoramaKaraoke", L"L3D_YU7Karaoke", cfg.yu7Karaoke);
    io.panorama(L"PanoramaWingDensity", L"L3D_YU7WingDensity", cfg.yu7WingDensity, 0, 12);
    io.panorama(L"PanoramaWingSpread", L"L3D_YU7WingSpread", cfg.yu7WingSpread, 50, 160);
    io.panorama(L"PanoramaBlurStrength", L"L3D_YU7BlurStrength", cfg.yu7BlurStrength, 0, 160);
    io.panorama(L"PanoramaPosX", L"L3D_YU7PosX", cfg.yu7PosX, 5, 95);
    io.panorama(L"PanoramaPosY", L"L3D_YU7PosY", cfg.yu7PosY, 5, 95);
    io.panorama(L"PanoramaCenterScale", L"L3D_YU7CenterScale", cfg.yu7CenterScale, 60, 180);
    io.panorama(L"PanoramaZhFont", L"L3D_YU7ZhFont", cfg.yu7ZhFont, lyrics3d::Yu7ZhDefault, lyrics3d::Yu7ZhWenKai);
    io.panorama(L"PanoramaEnFont", L"L3D_YU7EnFont", cfg.yu7EnFont, lyrics3d::Yu7FontDefault, lyrics3d::Yu7FontParisienne);

    auto& style = a.lyrics3dStyle;
    io.number(L"L3D_Language", style.language, Chinese, Dual);
    io.number(L"L3D_Align", style.align, 0, 2);
    io.number(L"L3D_ShowTitle", style.showTitle);
    io.number(L"L3D_ShowNotes", style.showNotes);
    io.number(L"L3D_Scale", style.scale, 50, 400);
    io.number(L"L3D_Opacity", style.opacity, 20, 100);
    io.number(L"L3D_Backdrop", style.backdrop, 0, 100);
    typefaceFields(io, L"L3D_", style.type);
    subStyleFields(io, L"L3D_Orig", style.originalStyle, 20);
}
}

struct PresetStore {
    static constexpr size_t maxUserPresets = 8;
    std::array<std::vector<CategoryPreset>, 4> user{};

    std::wstring nextAutoName(int kind) const {
        if (!detail::validKind(kind)) return {};
        const auto& entries = user[kind];
        for (size_t n = 1; ; ++n) {
            auto name = detail::autoPrefixes[kind] + std::to_wstring(n);
            if (std::none_of(entries.begin(), entries.end(), [&](const auto& entry) { return entry.name == name; }))
                return name;
        }
    }

    bool add(int kind, CategoryPreset snapshot, std::wstring name = {}) {
        if (!detail::validKind(kind) || user[kind].size() >= maxUserPresets) return false;
        snapshot.name = detail::cleanName(std::move(name));
        if (snapshot.name.empty()) snapshot.name = nextAutoName(kind);
        snapshot.builtin = false;
        user[kind].push_back(std::move(snapshot));
        return true;
    }

    bool overwrite(int kind, size_t index, const CategoryPreset& snapshot) {
        if (!detail::validKind(kind) || index >= user[kind].size()) return false;
        auto replacement = snapshot;
        auto& entry = user[kind][index];
        replacement.name = entry.name;
        replacement.builtin = false;
        entry = std::move(replacement);
        return true;
    }

    bool remove(int kind, size_t index) {
        if (!detail::validKind(kind) || index >= user[kind].size()) return false;
        auto& entries = user[kind];
        entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(index));
        return true;
    }

    bool save(const std::filesystem::path& path) const {
        if (path.empty()) return false;
        std::wstring text;
        const detail::IniWriter writer{text};
        for (int kind = 0; kind < int(user.size()); ++kind) {
            size_t slot = 0;
            for (const auto& preset : user[kind]) {
                if (preset.builtin) continue;
                if (slot == maxUserPresets) break;
                text += L"[" + detail::sectionName(kind, ++slot) + L"]\r\n";
                writer.put(L"Name", L"\"" + detail::cleanName(preset.name) + L"\"");
                detail::fields(writer, kind, preset);
                text += L"\r\n";
            }
        }
        return DisplayConfig::writeConfig(path, text, true);
    }

    void load(const std::filesystem::path& path) {
        user = {};
        if (path.empty()) return;
        std::error_code error;
        // The profile API searches the Windows directory for relative paths.
        const auto file = std::filesystem::absolute(path, error);
        if (error) return;
        std::vector<wchar_t> sections(1024);
        for (;;) {
            const auto length = GetPrivateProfileStringW(nullptr, nullptr, L"", sections.data(),
                                                         DWORD(sections.size()), file.c_str());
            if (!length) return;
            if (length < sections.size() - 2) break;
            sections.resize(sections.size() * 2);
        }
        const auto hasSection = [&](const std::wstring& section) {
            for (const auto* name = sections.data(); *name; name += std::wcslen(name) + 1)
                if (_wcsicmp(name, section.c_str()) == 0) return true;
            return false;
        };
        for (int kind = 0; kind < int(user.size()); ++kind) {
            auto& entries = user[kind];
            for (size_t slot = 1; slot <= maxUserPresets; ++slot) {
                const auto section = detail::sectionName(kind, slot);
                if (!hasSection(section)) continue;
                wchar_t name[66]{};
                GetPrivateProfileStringW(section.c_str(), L"Name", L"", name, DWORD(std::size(name)), file.c_str());
                CategoryPreset preset{detail::cleanName(name), false, defaults[kind]};
                detail::fields(detail::IniReader{file, section}, kind, preset);
                if (kind == 3) preset.anchor.lyrics3d.clamp();
                entries.push_back(std::move(preset));
            }
            for (auto& preset : entries)
                if (preset.name.empty()) preset.name = nextAutoName(kind);
        }
    }
};

}
