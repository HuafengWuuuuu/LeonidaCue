#include "../../src/lyrics3d_words.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <string>
#include <vector>

namespace lyrics3d_words_tests {

using namespace caption::lyrics3d;
using namespace caption::lyrics;

static LyricPlan planWithWords(std::size_t count, bool separateSpaces = false) {
    std::wstring text;
    std::vector<TimedWord> words;
    std::vector<std::wstring_view> pieces;
    for (std::size_t index = 0; index < count; ++index) {
        if (separateSpaces && !text.empty()) text += L" ";
        text += L"word";
        const auto start = static_cast<LyricMs>(index) * 200;
        words.push_back({L"word", start, start + 160});
        if (!separateSpaces) pieces.push_back(L"word");
    }
    LyricPlanOptions options;
    options.revealMode = LyricRevealMode::Word;
    options.icuMode = IcuMode::Disabled;
    options.allowEstimatedFallback = false;
    auto plan = LyricPlan::build(text, 0, static_cast<LyricMs>(count) * 200, options, words, pieces);
    assert(plan.units().size() == (separateSpaces ? 2 * count - 1 : count));
    return plan;
}

static LineInstance parentPose(std::uint64_t token) {
    return {.token = token, .pos = {0, 12, 0}, .planeRight = {1, 0, 0},
            .planeUp = {0, 0, 1}, .planeNormal = {0, -1, 0}, .placementLocked = true};
}

static WordLine newLine(std::size_t count, WordLineId id = {1, 10, 1}) {
    WordLine line(id, planWithWords(count), true);
    assert(line.lockPlacement(parentPose(id.lineToken)));
    return line;
}

static void testInLineAndParent() {
    WordLine line({1, 10, 1}, planWithWords(4), true);
    auto pose = parentPose(10);
    pose.placementLocked = false;
    assert(!line.lockPlacement(pose) && !line.plane());
    WordPool pool;
    assert(!pool.spawn(line, 0, WordLayout::LuminousScatter, {}));

    const CameraBasis camera{};
    const PlacementProjection projection{camera, 1280, 720};
    const Config config{.baseDistanceM = 12, .spreadDeg = 0, .yawTiltDeg = 0,
                        .heightRandomM = 0, .baseHeightOffsetM = 0, .distanceRandomPct = 0,
                        .aboveGround = false};
    caption::lyrics3d::State state;
    const auto nominal = state.spawn(10, 2, camera, {}, config);
    placeFirstLyrics3D(state, 0, projection, config, nominal.pos, false, true, 240, 60, 1, false);
    const auto placed = state.lines().front();
    assert(placed.pos != nominal.pos);
    assert(!line.lockPlacement(parentPose(11)));
    assert(line.lockPlacement(placed));
    assert(line.plane()->anchor == placed.pos && line.plane()->right == placed.planeRight);
    assert(line.plane()->up == placed.planeUp && line.ownsTranslation());
    assert(!line.lockPlacement(parentPose(10)));

    const auto progress = line.progress(280);
    assert(progress.size() == 4 && progress[0].state == LyricProgressState::Passed);
    assert(progress[1].state == LyricProgressState::Active && progress[1].progress == 0.5);
    assert(progress[2].state == LyricProgressState::Waiting && progress[2].progress == 0);
    assert(progress[0].progress == 1);
    const auto boundary = line.progress(360);
    assert(boundary[1].state == LyricProgressState::Passed);
    assert(!pool.spawn(line, 1, WordLayout::InLine, config));
    assert(pool.words().empty() && line.plane()->anchor == placed.pos);

    WordLine spaced({1, 10, 2}, planWithWords(3, true), false);
    assert(spaced.lockPlacement(placed) && !spaced.ownsTranslation());
    const auto spatial = spaced.spatialUnits();
    assert(spatial.size() == 3 && spatial[0] == 0 && spatial[1] == 2 && spatial[2] == 4);
    assert(spaced.progress(280).size() == 5);
    assert(!pool.spawn(spaced, 1, WordLayout::PartitaSteps, config));
    assert(pool.spawn(spaced, 2, WordLayout::PartitaSteps, config)->key.unitIndex == 2);
}

static void testPoolLifetime() {
    assert(WordPool{}.limit() == 12);
    for (const int limit : {4, 12, 32}) {
        WordPool pool(limit);
        auto line = newLine(35);
        auto next = newLine(4, {1, 11, 2});
        const auto* first = pool.spawn(line, 0, WordLayout::LuminousScatter, {});
        assert(first);
        for (int index = 1; index < limit; ++index) {
            assert(pool.spawn(line, index, WordLayout::LuminousScatter, {}));
        }
        assert(pool.spawn(line, 0, WordLayout::LuminousScatter, {}) == first);
        assert(pool.spawn(next, 0, WordLayout::LuminousScatter, {}));
        assert(pool.words().size() == static_cast<std::size_t>(limit));
        assert(pool.words().front().key == (WordKey{10, 1, 1}));
        assert(pool.words().back().key == (WordKey{11, 0, 2}));
        assert(!pool.spawn(line, 0, WordLayout::LuminousScatter, {}));
        assert(!pool.spawn(line, 35, WordLayout::LuminousScatter, {}));

        pool.setLimit(-1);
        assert(pool.limit() == 4 && pool.words().size() == 4);
        assert(pool.words().front().key == (WordKey{10, static_cast<std::size_t>(limit - 3), 1}));
        pool.clearLine(10);
        assert(pool.words().size() == 1 && pool.words().front().key.lineToken == 11);
        pool.setLimit(100);
        assert(pool.limit() == 32);
        pool.clear();
        assert(pool.words().empty() && !pool.spawn(next, 0, WordLayout::LuminousScatter, {}));
        auto newSong = newLine(4, {2, 11, 3});
        assert(pool.spawn(newSong, 0, WordLayout::PartitaSteps, {}));
        auto newStyle = newLine(4, {2, 11, 4});
        assert(pool.spawn(newStyle, 0, WordLayout::LuminousScatter, {}));
        assert(pool.words().size() == 2);
        pool.clearLine(11);
        assert(pool.words().empty());
    }
}

static void testLayouts() {
    auto scatter = newLine(8);
    auto reverse = newLine(8);
    auto noRoll = newLine(8);
    auto steps = newLine(8);
    auto oneWord = newLine(1, {1, 11, 2});
    const Config config{.rollRandomDeg = 18};
    WordPool scattered(12, 405), reversed(12, 405), unrolled(12, 405), stepped;
    for (std::size_t i = 0; i < 8; ++i) {
        assert(scattered.spawn(scatter, i, WordLayout::LuminousScatter, config));
        assert(reversed.spawn(reverse, 7 - i, WordLayout::LuminousScatter, config));
        assert(unrolled.spawn(noRoll, i, WordLayout::LuminousScatter, {}));
        assert(stepped.spawn(steps, i, WordLayout::PartitaSteps, config));
    }
    assert(stepped.spawn(oneWord, 0, WordLayout::PartitaSteps, config)->plane.anchor ==
           oneWord.plane()->anchor);
    const auto scatteredWords = scattered.words();
    const auto steppedWords = stepped.words();
    constexpr float rollLimit = 18.0f * std::numbers::pi_v<float> / 180.0f;
    for (std::size_t i = 0; i < 8; ++i) {
        const auto& word = scatteredWords[i];
        const auto& repeat = reversed.words()[7 - i];
        const auto delta = word.plane.anchor - scatter.plane()->anchor;
        assert(delta.length() <= maxWordScatterRadiusM);
        assert(word.plane.anchor == repeat.plane.anchor && word.rollRad == repeat.rollRad);
        assert(unrolled.words()[i].rollRad == 0 && unrolled.words()[i].plane.anchor == word.plane.anchor);
        assert(std::abs(word.rollRad) <= rollLimit);
        assert(steppedWords[i].rollRad == 0);
        if (i > 0) {
            assert(word.plane.anchor.x > scatteredWords[i - 1].plane.anchor.x);
            assert(steppedWords[i].plane.anchor.x > steppedWords[i - 1].plane.anchor.x);
        }
    }
    assert(scatteredWords[0].rollRad != 0 && scatteredWords[0].rollRad != scatteredWords[1].rollRad);
    assert(scatteredWords[0].plane.anchor.y != scatteredWords[1].plane.anchor.y);
    assert(steppedWords[0].plane.anchor.z == steppedWords[2].plane.anchor.z);
    assert(steppedWords[2].plane.anchor.z < steppedWords[3].plane.anchor.z);
    assert(steppedWords[4].plane.anchor.z == steppedWords[5].plane.anchor.z);
    assert(steppedWords[5].plane.anchor.z < steppedWords[6].plane.anchor.z);
}

static void testFirstPlacement() {
    const CameraBasis camera{};
    const PlacementProjection projection{camera, 1280, 720};
    for (const auto layout : {WordLayout::LuminousScatter, WordLayout::PartitaSteps}) {
        auto baseline = newLine(3);
        auto protectedLine = newLine(3);
        WordPool plain, adjusted;
        for (std::size_t i = 0; i < 3; ++i) assert(plain.spawn(baseline, i, layout, {}));
        const auto& nominal = plain.words()[1];
        const auto point = projection.project(nominal.plane.anchor, projection.focalLength());
        assert(point);
        WordFirstPlacement first{0.28f, 0.08f, &projection,
                                 PlacementRect{point->x - 20, point->y - 6, point->x + 20, point->y + 6}};
        const auto area = [&](const WordBlock& word) {
            return clippedQuadArea(projection.quad(word.quad(first.halfWidthM, first.halfHeightM)),
                                   first.protection);
        };
        const auto* placed = adjusted.spawn(protectedLine, 1, layout, {}, first);
        assert(placed && placed->plane.anchor != nominal.plane.anchor);
        assert(area(*placed) < area(nominal) && placed->plane.anchor.x == nominal.plane.anchor.x);
        assert((placed->plane.anchor - protectedLine.plane()->anchor).length() <= maxWordScatterRadiusM);
        const auto lockedAnchor = placed->plane.anchor;
        const auto moved = projection.project(lockedAnchor, projection.focalLength());
        first.protection = PlacementRect{moved->x - 20, moved->y - 6, moved->x + 20, moved->y + 6};
        assert(adjusted.spawn(protectedLine, 1, layout, {}, first) == placed);
        assert(placed->plane.anchor == lockedAnchor && adjusted.words().size() == 1);
    }
}

static void testBudgetFallback() {
    auto line = newLine(4);
    const auto anchor = line.plane()->anchor;
    for (const auto layout : {WordLayout::LuminousScatter, WordLayout::PartitaSteps}) {
        assert(chooseWordLayout(layout, 4, 4) == layout);
        assert(chooseWordLayout(layout, 4, 3) == WordLayout::InLine);
        WordLayoutTransition transition(layout);
        assert(transition.update(4, 4, 0).inlineOpacity() == 0);
        const auto first = transition.update(4, 0, .05f);
        const auto second = transition.update(4, 0, .05f);
        assert(first.target == WordLayout::InLine && first.inlineOpacity() > 0);
        assert(first.inlineOpacity() < second.inlineOpacity() && second.inlineOpacity() < 1);
        assert(transition.update(4, 0, .06f).inlineOpacity() == 1);
        const auto active = line.progress(480);
        assert(active.size() == 4 && active[2].state == LyricProgressState::Active && active[2].progress == 0.5);
        assert(line.plane()->anchor == anchor && line.ownsTranslation());
        const auto recovered = transition.update(4, 4, .075f);
        assert(recovered.target == layout && std::abs(recovered.spatialOpacity - 0.5f) < 1e-5f);
        assert(transition.update(4, 4, .075f).inlineOpacity() == 0);
        WordLayoutTransition underBudget(layout);
        assert(underBudget.update(4, 0, 0).inlineOpacity() == 1);
    }
    assert(chooseWordLayout(WordLayout::InLine, 1, 0) == WordLayout::InLine);
}

void run() {
    testInLineAndParent();
    testPoolLifetime();
    testLayouts();
    testFirstPlacement();
    testBudgetFallback();
}

} // namespace lyrics3d_words_tests
