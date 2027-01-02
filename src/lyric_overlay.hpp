#pragma once

#include "display_fields.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>

namespace caption::lyrics {

inline constexpr bool usesBottomTranslationOverlay(Lyrics2DStyle style) {
    return style == Lyrics2DStyle::Monet2D;
}

inline constexpr bool usesBottomTranslationOverlay(Lyrics3DStyleId style) {
    return style == Lyrics3DStyleId::Luminous3D || style == Lyrics3DStyleId::Partita3D;
}

struct BottomTranslationStyle {
    std::uint64_t fadeInMs = 170;
    std::uint64_t fadeOutMs = 220;
    float secondaryScale = 0.86f; // Per additional row.
    float secondaryOpacity = 0.72f;
    bool softBackdrop = true;
};

struct BottomTranslationRowVisual {
    float scale;
    float opacity;
    bool softBackdrop;
};

struct BottomTranslationSnapshot {
    std::uint64_t token{};
    // Borrowed UTF-8 text, valid until the overlay is updated or cleared.
    std::string_view text;
    float opacity{};
    BottomTranslationStyle style;

    bool suppressOrdinaryTranslation() const { return !text.empty(); }
    bool visible() const { return suppressOrdinaryTranslation() && opacity > 0.f; }

    BottomTranslationRowVisual rowVisual(std::size_t row) const {
        if (row == 0) return {1.f, opacity, style.softBackdrop};
        const float level = static_cast<float>(row);
        return {std::pow(style.secondaryScale, level), opacity * std::pow(style.secondaryOpacity, level),
                style.softBackdrop};
    }
};

namespace overlay_detail {

inline std::string_view withoutNoteDecoration(std::string_view text) {
    constexpr std::string_view decorations[] = {" ", "\t", "\r", "\n", "\u2669", "\u266a", "\u266b", "\u266c"};
    while (true) {
        const auto leading = std::ranges::find_if(decorations, [text](auto part) { return text.starts_with(part); });
        if (leading == std::end(decorations)) break;
        text.remove_prefix(leading->size());
    }
    while (true) {
        const auto trailing = std::ranges::find_if(decorations, [text](auto part) { return text.ends_with(part); });
        if (trailing == std::end(decorations)) break;
        text.remove_suffix(trailing->size());
    }
    return text;
}

} // namespace overlay_detail

inline BottomTranslationSnapshot selectBottomTranslation(Lyrics3DStyleId style,std::string_view primary,
                                                         std::string_view translation,std::uint64_t token) {
    primary = overlay_detail::withoutNoteDecoration(primary);
    translation = overlay_detail::withoutNoteDecoration(translation);
    if (!usesBottomTranslationOverlay(style) || !token || primary.empty() ||
        translation.empty() || primary == translation) return {};
    return {token,translation};
}

class BottomTranslationOverlay {
public:
    explicit BottomTranslationOverlay(BottomTranslationStyle style = {}) : style_(style) {}

    // Pass the selected rendering route and its existing cue token. A song change
    // with no new cue should call clear(); an effect route may fade through a playback gap.
    void update(bool enabled, std::string_view primary, std::string_view translation,
                std::uint64_t token, std::uint64_t nowMs) {
        if (!enabled || token == 0) {
            clear();
            return;
        }
        primary = overlay_detail::withoutNoteDecoration(primary);
        translation = overlay_detail::withoutNoteDecoration(translation);
        if (primary.empty() || translation.empty() || primary == translation) {
            clear();
            return;
        }
        updateSelectedTranslation(translation, token, nowMs);
    }

    // The track selector has already verified that the two bands are distinct.
    void updateSelectedTranslation(std::string_view translation, std::uint64_t token, std::uint64_t nowMs) {
        translation = overlay_detail::withoutNoteDecoration(translation);
        if (translation.empty() || !token) {
            clear();
            return;
        }
        if (token == token_ && translation == text_) {
            if (fadingOut_) {
                startOpacity_ = opacityAt(nowMs);
                changedMs_ = nowMs;
                fadingOut_ = false;
            }
            return;
        }

        text_.assign(translation);
        token_ = token;
        changedMs_ = nowMs;
        startOpacity_ = 0.f;
        fadingOut_ = false;
    }

    void fadeOut(std::uint64_t nowMs) {
        if (text_.empty() || fadingOut_) return;
        startOpacity_ = opacityAt(nowMs);
        changedMs_ = nowMs;
        fadingOut_ = true;
    }

    void clear() {
        text_.clear();
        token_ = 0;
    }

    // Read once per frame before choosing either translation renderer, including the float path.
    // A cue owns the overlay from the start of its fade-in through its last visible fade-out frame.
    BottomTranslationSnapshot snapshot(std::uint64_t nowMs) const {
        if (text_.empty()) return {};
        const float opacity = opacityAt(nowMs);
        if (fadingOut_ && opacity <= 0.f) return {};
        return {token_, text_, opacity, style_};
    }

private:
    float opacityAt(std::uint64_t nowMs) const {
        const auto duration = fadingOut_ ? style_.fadeOutMs : style_.fadeInMs;
        const auto elapsed = nowMs > changedMs_ ? nowMs - changedMs_ : 0;
        const float target = fadingOut_ ? 0.f : 1.f;
        if (elapsed >= duration) return target;
        const float t = static_cast<float>(static_cast<double>(elapsed) / duration);
        return std::lerp(startOpacity_, target, t * t * (3.f - 2.f * t));
    }

    BottomTranslationStyle style_;
    std::string text_;
    std::uint64_t token_{};
    std::uint64_t changedMs_{};
    float startOpacity_{};
    bool fadingOut_{};
};

} // namespace caption::lyrics
