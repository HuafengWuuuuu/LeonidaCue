#pragma once

#include "display_config.hpp"
#include <algorithm>
#include <array>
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
    int showTitle = display_fields::musicModeDefault, showNotes = display_fields::musicModeDefault;
    bool operator==(const CategoryPreset&) const = default;
};

inline bool sameSettings(int kind, const CategoryPreset& a, const CategoryPreset& b) {
    if (a.anchor != b.anchor) return false;
    if (kind < 3) return a.speaker == b.speaker;
    if (kind == 3) return a.showTitle == b.showTitle && a.showNotes == b.showNotes;
    return true;
}

namespace detail {
inline constexpr auto& sections = display_fields::categories;
inline constexpr std::array autoPrefixes{
    L"我的警频预设 ", L"我的路人预设 ", L"我的电台预设 ", L"我的音乐预设 "
};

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
    yu7.anchor.usePanorama(true);
    yu7.anchor.lyrics3d.vehicleOnly = true;
    yu7.anchor.lyrics3d.carRadioOnly = false;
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
        if (anchor.usesPanorama()) {
            constexpr std::array themeLabels{L"每曲随机色", L"落日玫瑰", L"电光紫", L"冰川蓝", L"琥珀金"};
            append(L"天际全景屏");
            if (anchor.musicAudioScope == MusicAudioScope::VehicleOnly) append(L"仅车内");
            append(themeLabels[std::clamp(cfg.yu7Theme, int(lyrics3d::Yu7ThemeAuto), int(lyrics3d::Yu7ThemeAmber))]);
        } else {
            append(L"3D 悬浮");
            if (anchor.lyrics3DAudioScope == MusicAudioScope::VehicleOnly) append(L"仅车内");
            if (anchor.lyrics3DAudioScope == MusicAudioScope::HeadphonesOnly) append(L"仅耳机");
            append(facingLabels[std::clamp(cfg.facingMode, int(lyrics3d::FacingFixedWorld),
                                          int(lyrics3d::FacingCamera))]);
        }
        append(language(anchor.lyrics3dStyle.language));
        if (!anchor.usesPanorama() && anchor.lyrics3DAudioScope != MusicAudioScope::All && cfg.fallbackOutsideCar)
            append(std::wstring(L"其余回退") + mode);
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

template<class IO, class Preset>
void fields(const IO& io, int kind, Preset& preset) {
    auto& anchor = preset.anchor;
    display_fields::category(io, L"Mode", io, kind, anchor);
    if (kind < 3) io(display_fields::speaker, preset.speaker);
    if (kind != 3) return;

    io(display_fields::showTitle, preset.showTitle);
    io(display_fields::showNotes, preset.showNotes);
    display_fields::lyrics(io.prefixed(display_fields::presetLyricsPrefix), io, anchor);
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
        const display_fields::IniWriter writer{text};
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
                detail::fields(display_fields::IniReader{file, section.c_str()}, kind, preset);
                entries.push_back(std::move(preset));
            }
            for (auto& preset : entries)
                if (preset.name.empty()) preset.name = nextAutoName(kind);
        }
    }
};

}
