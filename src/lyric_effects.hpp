#pragma once

#include "lyric_plan.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace caption::lyrics {

struct WordVisualStyle {
    std::uint32_t colorRgb = 0xffffff; // 0xRRGGBB
    float opacity = 1.f;
    float scale = 1.f;
    float weightOffset = 0.f;
    float liftPx = 0.f; // Positive lifts the glyph upward.
    float glowStrength = 0.f;
    float sweepFeather = 0.12f; // Fraction of the unit width.
    float blurPx = 0.f;
    bool operator==(const WordVisualStyle&) const = default;
};

struct TriStateStyle {
    WordVisualStyle waiting{0xd2daeb, 0.56f, 0.97f, 0.f, 0.f, 0.f, 0.12f, 0.6f};
    WordVisualStyle active{0xffffff, 1.f, 1.045f, 60.f, 2.f, 0.65f, 0.12f, 0.f};
    WordVisualStyle passed{0xe4ebf8, 0.81f, 1.f, 0.f, 0.f, 0.f, 0.12f, 0.f};
    bool operator==(const TriStateStyle&) const = default;

    auto& band(int index) const { return index == 0 ? waiting : index == 1 ? active : passed; }
    auto& band(int index) { return index == 0 ? waiting : index == 1 ? active : passed; }
};

struct TriStateVisual {
    WordVisualStyle style;
    float sweepProgress; // 0 = unrevealed, 1 = fully revealed.
};

namespace effects_detail {

inline float unitInterval(float value) {
    return value > 0.f ? (std::min)(value, 1.f) : 0.f;
}

inline float smoothStep(float value) {
    const float t = unitInterval(value);
    return t * t * (3.f - 2.f * t);
}

inline std::uint32_t mixRgb(std::uint32_t from, std::uint32_t to, float t) {
    std::uint32_t rgb = 0;
    for (const int shift : {16, 8, 0}) {
        const float a = float((from >> shift) & 0xff);
        const float b = float((to >> shift) & 0xff);
        rgb |= static_cast<std::uint32_t>(std::lerp(a, b, t) + 0.5f) << shift;
    }
    return rgb;
}

inline WordVisualStyle mixStyle(const WordVisualStyle& from, const WordVisualStyle& to, float t) {
    return {mixRgb(from.colorRgb, to.colorRgb, t),
            std::lerp(from.opacity, to.opacity, t), std::lerp(from.scale, to.scale, t),
            std::lerp(from.weightOffset, to.weightOffset, t), std::lerp(from.liftPx, to.liftPx, t),
            std::lerp(from.glowStrength, to.glowStrength, t), std::lerp(from.sweepFeather, to.sweepFeather, t),
            std::lerp(from.blurPx, to.blurPx, t)};
}

} // namespace effects_detail

inline TriStateVisual evaluateTriStateVisual(LyricUnitProgress unitProgress, const TriStateStyle& triStyle,
                                              const RenderHints& hints, bool estimatedWordTiming) {
    using effects_detail::smoothStep;
    using effects_detail::unitInterval;
    if (unitProgress.state == LyricProgressState::Waiting) return {triStyle.waiting, 0.f};
    if (unitProgress.state == LyricProgressState::Passed) return {triStyle.passed, 1.f};

    constexpr float estimatedAccent = 0.4f;
    auto peak = triStyle.active;
    if (estimatedWordTiming) {
        // Estimated boundaries are less reliable. Keep the reveal visible while softening its accents.
        peak.scale = std::lerp(triStyle.passed.scale, peak.scale, estimatedAccent);
        peak.weightOffset = std::lerp(triStyle.passed.weightOffset, peak.weightOffset, estimatedAccent);
        peak.liftPx = std::lerp(triStyle.passed.liftPx, peak.liftPx, estimatedAccent);
        peak.glowStrength *= estimatedAccent;
        peak.sweepFeather = (std::max)(peak.sweepFeather, 0.24f);
    }
    if (hints.length == LineLength::Micro || hints.wordReveal == WordReveal::Instant) return {peak, 1.f};

    const float progress = unitInterval(static_cast<float>(unitProgress.progress));
    const bool fast = hints.length == LineLength::Short;
    const float edge = estimatedWordTiming ? (fast ? 0.26f : 0.42f) : (fast ? 0.13f : 0.24f);
    const bool entering = progress < edge;
    const float blend = smoothStep((entering ? progress : 1.f - progress) / edge);
    const auto& rest = entering ? triStyle.waiting : triStyle.passed;
    return {effects_detail::mixStyle(rest, peak, blend), estimatedWordTiming ? smoothStep(progress) : progress};
}

enum class RollingEasing { Smooth, Spring };

struct RollingWindowConfig {
    std::size_t previousLines = 2;
    std::size_t nextLines = 2;
    LyricMs transitionMs = 320;
    RollingEasing easing = RollingEasing::Smooth;
    float scaleStep = 0.10f;
    float opacityStep = 0.22f;
    float blurStepPx = 0.55f;
    float minScale = 0.65f;
    float minOpacity = 0.22f;
    float maxBlurPx = 2.f;
};

struct RollingLineRange {
    std::size_t first;
    std::size_t end; // Exclusive.
};

inline RollingLineRange rollingWindowRange(std::size_t activeLine, std::size_t lineCount,
                                           const RollingWindowConfig& config) {
    if (activeLine >= lineCount) return {lineCount, lineCount};
    return {activeLine - (std::min)(activeLine, config.previousLines),
            activeLine + 1 + (std::min)(lineCount - activeLine - 1, config.nextLines)};
}

inline double rollingWindowCenter(double from, double to, LyricMs elapsedMs,
                                  const RollingWindowConfig& config, const RenderHints& hints) {
    const bool fast = hints.lineTransition == LineTransition::Fast;
    const LyricMs duration = fast ? config.transitionMs / 2 : config.transitionMs;
    if (hints.lineTransition == LineTransition::None || elapsedMs >= duration) return to;
    if (elapsedMs <= 0) return from;

    const double t = static_cast<double>(elapsedMs) / duration;
    if (config.easing == RollingEasing::Smooth) return std::lerp(from, to, t * t * (3.0 - 2.0 * t));

    // Underdamped response with zero initial velocity, normalized to settle at the configured deadline.
    const auto spring = [](double time) {
        return 1.0 - std::exp(-8.0 * time) * (std::cos(12.0 * time) + (8.0 / 12.0) * std::sin(12.0 * time));
    };
    return std::lerp(from, to, spring(t) / spring(1.0));
}

struct RollingLineVisual {
    LyricProgressState state;
    double offsetLines; // Multiply by the renderer's line pitch.
    float scale;
    float opacity;
    float blurPx;
};

// Use the sampled center as the next 'from' when a transition is interrupted.
inline RollingLineVisual evaluateRollingLine(std::size_t line, std::size_t activeLine, double center,
                                             const RollingWindowConfig& config) {
    const double offset = static_cast<double>(line) - center;
    const float distance = static_cast<float>(std::abs(offset));
    const auto state = line < activeLine ? LyricProgressState::Passed :
                       line > activeLine ? LyricProgressState::Waiting : LyricProgressState::Active;
    return {state, offset,
            (std::max)(config.minScale, 1.f - distance * config.scaleStep),
            (std::max)(config.minOpacity, 1.f - distance * config.opacityStep),
            (std::min)(config.maxBlurPx, distance * config.blurStepPx)};
}

} // namespace caption::lyrics
