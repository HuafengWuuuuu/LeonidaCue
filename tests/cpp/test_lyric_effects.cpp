#include "lyric_effects.hpp"
#include "lyric_overlay.hpp"

#include <cassert>
#include <cmath>

namespace lyric_effects_tests {

using namespace caption;
using namespace caption::lyrics;

static bool nearlyEqual(double actual, double expected) {
    return std::abs(actual - expected) < 0.0001;
}

static void testTriStateBoundaries() {
    TriStateStyle style;
    style.waiting.colorRgb = 0x002040;
    style.active.colorRgb = 0x406080;
    style.passed.colorRgb = 0x80a0c0;
    constexpr auto normal = computeRenderHints(500);
    const auto visual = [&](LyricProgressState state, double progress) {
        return evaluateTriStateVisual({state, progress}, style, normal, false);
    };
    using enum LyricProgressState;
    const auto waiting = visual(Waiting, 0);
    const auto start = visual(Active, 0);
    const auto entering = visual(Active, 0.12);
    const auto active = visual(Active, 0.5);
    const auto leaving = visual(Active, 0.88);
    const auto end = visual(Active, 1);
    const auto passed = visual(Passed, 1);
    assert(waiting.sweepProgress == 0.f && waiting.style.colorRgb == style.waiting.colorRgb);
    assert(start.style.colorRgb == waiting.style.colorRgb && nearlyEqual(start.style.opacity, waiting.style.opacity));
    assert(entering.style.colorRgb == 0x204060 && nearlyEqual(entering.sweepProgress, 0.12));
    assert(nearlyEqual(entering.style.blurPx, 0.3) && nearlyEqual(entering.style.weightOffset, 30.0));
    assert(active.style.colorRgb == style.active.colorRgb && active.style.opacity == 1.f);
    assert(active.style.blurPx == 0.f && active.style.liftPx == style.active.liftPx &&
           active.style.scale == style.active.scale && active.style.glowStrength == style.active.glowStrength);
    assert(nearlyEqual(leaving.style.glowStrength, style.active.glowStrength / 2));
    assert(leaving.style.colorRgb == 0x6080a0);
    assert(end.style.colorRgb == passed.style.colorRgb && nearlyEqual(end.style.scale, passed.style.scale));
    assert(passed.style.colorRgb == style.passed.colorRgb && passed.sweepProgress == 1.f);
    assert(visual(Active, -0.1).sweepProgress == 0.f && visual(Active, 1.1).sweepProgress == 1.f);

    const TriStateStyle independent;
    assert(independent.active.colorRgb == 0xffffff);
}

static void testEstimatedAndShortTiming() {
    const TriStateStyle style;
    constexpr auto normal = computeRenderHints(800);
    constexpr auto shortLine = computeRenderHints(150);
    constexpr auto micro = computeRenderHints(80);
    constexpr LyricUnitProgress onset{LyricProgressState::Active, 0.12};
    const auto exact = evaluateTriStateVisual(onset, style, normal, false);
    const auto estimated = evaluateTriStateVisual(onset, style, normal, true);
    const auto fast = evaluateTriStateVisual(onset, style, shortLine, false);
    const auto instant = evaluateTriStateVisual({LyricProgressState::Active, 0}, style, micro, true);
    assert(estimated.sweepProgress > 0.f && estimated.sweepProgress < exact.sweepProgress);
    assert(estimated.style.sweepFeather > exact.style.sweepFeather);
    assert(estimated.style.opacity < exact.style.opacity && estimated.style.liftPx < exact.style.liftPx);
    assert(exact.style.glowStrength < fast.style.glowStrength && fast.style.opacity > exact.style.opacity);
    assert(instant.sweepProgress == 1.f && instant.style.opacity == 1.f);
    assert(instant.style.scale < style.active.scale && instant.style.glowStrength < style.active.glowStrength);
    assert(evaluateTriStateVisual({LyricProgressState::Waiting, 0}, style, micro, true).sweepProgress == 0.f);
}

static void testRollingWindow() {
    RollingWindowConfig config{.previousLines = 2, .nextLines = 3};
    auto range = rollingWindowRange(5, 10, config);
    assert(range.first == 3 && range.end == 9);
    range = rollingWindowRange(0, 10, config);
    assert(range.first == 0 && range.end == 4);
    range = rollingWindowRange(9, 10, config);
    assert(range.first == 7 && range.end == 10);
    range = rollingWindowRange(0, 0, config);
    assert(range.first == range.end);

    const auto current = evaluateRollingLine(5, 5, 5, config);
    const auto previous = evaluateRollingLine(4, 5, 5, config);
    const auto further = evaluateRollingLine(8, 5, 5, config);
    assert(current.state == LyricProgressState::Active && current.offsetLines == 0 &&
           current.scale == 1.f && current.opacity == 1.f && current.blurPx == 0.f);
    assert(previous.state == LyricProgressState::Passed && previous.offsetLines == -1);
    assert(further.state == LyricProgressState::Waiting && further.offsetLines == 3);
    assert(further.scale < previous.scale && previous.scale < current.scale);
    assert(further.opacity < previous.opacity && previous.opacity < current.opacity);
    assert(further.blurPx > previous.blurPx && previous.blurPx > current.blurPx);

    constexpr auto normal = computeRenderHints(500);
    assert(rollingWindowCenter(4, 5, 0, config, normal) == 4);
    assert(nearlyEqual(rollingWindowCenter(4, 5, 80, config, normal), 4.15625));
    assert(rollingWindowCenter(4, 5, 160, config, normal) == 4.5);
    assert(rollingWindowCenter(4, 5, 160, config, computeRenderHints(150)) == 5);
    assert(rollingWindowCenter(4, 5, 0, config, computeRenderHints(80)) == 5);
    config.easing = RollingEasing::Spring;
    const auto overshoot = rollingWindowCenter(4, 5, 84, config, normal);
    assert(overshoot > 5 && overshoot < 5.2);
    assert(rollingWindowCenter(4, 5, config.transitionMs, config, normal) == 5);
    assert(rollingWindowCenter(overshoot, 6, 0, config, normal) == overshoot);
}

static void testBottomTranslationOverlay() {
    static_assert(usesBottomTranslationOverlay(Lyrics2DStyle::Monet2D));
    static_assert(usesBottomTranslationOverlay(Lyrics3DStyleId::Luminous3D));
    static_assert(usesBottomTranslationOverlay(Lyrics3DStyleId::Partita3D));
    static_assert(!usesBottomTranslationOverlay(Lyrics2DStyle::Classic2D));
    static_assert(!usesBottomTranslationOverlay(Lyrics2DStyle::Rolling2D));
    static_assert(!usesBottomTranslationOverlay(Lyrics2DStyle::Panorama2D));
    static_assert(!usesBottomTranslationOverlay(Lyrics3DStyleId::Classic3D));

    BottomTranslationOverlay overlay({.fadeInMs = 100, .fadeOutMs = 200});
    overlay.update(true, " \u266a Original \u266a ", "\u266b Original \u266a", 4, 1'000);
    assert(!overlay.snapshot(1'000).suppressOrdinaryTranslation());
    overlay.update(true, "Original", "\u266a \u266a", 4, 1'001);
    assert(!overlay.snapshot(1'001).visible());

    overlay.update(true, "Original", "\u266a \u8bd1\u6587 \u266a", 4, 1'010);
    auto frame = overlay.snapshot(1'010);
    assert(frame.token == 4 && frame.text == "\u8bd1\u6587");
    assert(frame.suppressOrdinaryTranslation() && !frame.visible());
    overlay.update(true, "Original", "\u8bd1\u6587", 4, 1'060);
    frame = overlay.snapshot(1'060);
    assert(frame.suppressOrdinaryTranslation() && frame.visible() && nearlyEqual(frame.opacity, 0.5));
    const auto first = frame.rowVisual(0);
    const auto second = frame.rowVisual(1);
    assert(first.softBackdrop && second.softBackdrop && nearlyEqual(first.opacity, 0.5));
    assert(nearlyEqual(second.scale, 0.86) && nearlyEqual(second.opacity, 0.36));
    assert(nearlyEqual(overlay.snapshot(1'110).opacity, 1.0));

    overlay.fadeOut(1'120);
    overlay.fadeOut(1'170);
    frame = overlay.snapshot(1'220);
    assert(frame.visible() && frame.suppressOrdinaryTranslation() && nearlyEqual(frame.opacity, 0.5));
    overlay.update(true, "Original", "\u8bd1\u6587", 4, 1'220);
    assert(nearlyEqual(overlay.snapshot(1'220).opacity, 0.5));
    assert(nearlyEqual(overlay.snapshot(1'270).opacity, 0.75));
    overlay.fadeOut(1'320);
    frame = overlay.snapshot(1'520);
    assert(!frame.visible() && !frame.suppressOrdinaryTranslation());

    overlay.update(true, "Original", "\u8bd1\u6587", 4, 1'530);
    assert(overlay.snapshot(1'630).visible());
    overlay.update(true, "New cue", "New translation", 5, 1'640);
    frame = overlay.snapshot(1'640);
    assert(frame.token == 5 && frame.text == "New translation" && frame.opacity == 0.f);
    overlay.update(true, "New cue", "", 5, 1'740);
    assert(!overlay.snapshot(1'740).suppressOrdinaryTranslation());
    overlay.update(true, "New cue", "New translation", 6, 1'750);
    overlay.clear();
    assert(!overlay.snapshot(1'800).suppressOrdinaryTranslation());
    overlay.update(true, "New cue", "New translation", 6, 1'810);
    overlay.update(false, "New cue", "New translation", 6, 1'910);
    assert(!overlay.snapshot(1'910).suppressOrdinaryTranslation());

    BottomTranslationOverlay instant({.fadeInMs = 0, .fadeOutMs = 0, .softBackdrop = false});
    instant.update(true, "Original", "Translation", 7, 0);
    frame = instant.snapshot(0);
    assert(frame.visible() && !frame.rowVisual(1).softBackdrop);
    instant.fadeOut(0);
    assert(!instant.snapshot(0).suppressOrdinaryTranslation());
}

inline void run() {
    testTriStateBoundaries();
    testEstimatedAndShortTiming();
    testRollingWindow();
    testBottomTranslationOverlay();
}

} // namespace lyric_effects_tests
