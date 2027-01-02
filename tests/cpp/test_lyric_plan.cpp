#include "lyric_plan.hpp"
#include "test_lyric_effects.cpp"

#include <cassert>
#include <initializer_list>

namespace lyric_plan_tests {

using namespace caption::lyrics;
constexpr auto fallback = IcuMode::Disabled;

static void expectPieces(std::wstring_view text, std::span<const TextRange> ranges,
                         std::initializer_list<std::wstring_view> pieces) {
    assert(coversText(ranges, text.size()) && ranges.size() == pieces.size());
    std::wstring joined;
    auto piece = pieces.begin();
    for (auto range : ranges) {
        const auto part = text.substr(range.start, range.size());
        assert(part == *piece++);
        joined += part;
    }
    assert(text == joined);
}

static void testGraphemes() {
    constexpr std::wstring_view text = L"A\U0001F600e\u0301\U0001F469\u200D\U0001F4BB\u2615\uFE0F\r\n";
    for (const auto mode : {IcuMode::Auto, fallback}) {
        const auto glyphs = segmentGraphemes(text, mode);
        expectPieces(text, glyphs, {L"A", L"\U0001F600", L"e\u0301", L"\U0001F469\u200D\U0001F4BB",
                                   L"\u2615\uFE0F", L"\r\n"});
        assert((glyphs[3] == TextRange{5, 10}));
        assert(segmentGraphemes(L"", mode).empty());
    }
    constexpr std::wstring_view flags = L"\U0001F1E8\U0001F1F3\U0001F1EF\U0001F1F5";
    expectPieces(flags, segmentGraphemes(flags, fallback),
                 {L"\U0001F1E8\U0001F1F3", L"\U0001F1EF\U0001F1F5"});
    constexpr std::wstring_view jamo = L"\u1100\u1161\u11A8\u1102\u1161";
    expectPieces(jamo, segmentGraphemes(jamo, fallback), {L"\u1100\u1161\u11A8", L"\u1102\u1161"});
    const wchar_t malformed[] = {0xD800, L' ', 0xDC00};
    const std::wstring_view invalid(malformed, 3);
    assert(segmentGraphemes(invalid, fallback).size() == 3);
}

static void testWords() {
    constexpr std::wstring_view mixed = L"  don't,\t故事的！君の夢に 한글-노래 Привет l'amour rock-and-roll. ";
    expectPieces(mixed, segmentWords(mixed, {}, fallback),
                 {L"  ", L"don't,", L"\t", L"故事的！", L"君の", L"夢に", L" ", L"한글", L"-", L"노래",
                  L" ", L"Привет", L" ", L"l'amour", L" ", L"rock-and-roll.", L" "});
    assert(coversText(segmentWords(mixed), mixed.size()));
    for (const auto mode : {IcuMode::Auto, fallback}) {
        expectPieces(L"君の夢に", segmentWords(L"君の夢に", {}, mode), {L"君の", L"夢に"});
        expectPieces(L"天和地", segmentWords(L"天和地", {}, mode), {L"天", L"和", L"地"});
        expectPieces(L"天與地", segmentWords(L"天與地", {}, mode), {L"天", L"與", L"地"});
        expectPieces(L"我哋嘅故事咗喇", segmentWords(L"我哋嘅故事咗喇", {}, mode), {L"我哋嘅", L"故事咗喇"});
        expectPieces(L"海風吹過遠方", segmentWords(L"海風吹過遠方", {}, mode), {L"海風", L"吹過", L"遠方"});
        expectPieces(L"It's! don’t? rock-and-roll.", segmentWords(L"It's! don’t? rock-and-roll.", {}, mode),
                     {L"It's!", L" ", L"don’t?", L" ", L"rock-and-roll."});
    }
    constexpr std::wstring_view thai = L"ภาษาไทย";
    expectPieces(thai, segmentWords(thai, {}, fallback), {L"ภ", L"า", L"ษ", L"า", L"ไ", L"ท", L"ย"});
    // When present, exercise the actual Windows dictionary backend as well.
    segment_detail::IcuBreaks icu(IcuMode::Auto);
    if (icu.segment(thai, segment_detail::IcuBreaks::Kind::Word)) {
        expectPieces(thai, segmentWords(thai), {L"ภาษา", L"ไทย"});
    }
}

static void testOverridesAndStickyLayout() {
    constexpr std::wstring_view text = L" \t海風   遠方\n";
    const std::wstring_view overridePieces[] = {L" \t海", L"風   ", L" 遠方\n"};
    // Joined text differs by one space, even though the nonblank text matches.
    const auto rejected = segmentWords(text, overridePieces, fallback);
    expectPieces(text, rejected, {L" \t", L"海風", L"   ", L"遠方", L"\n"});
    const std::wstring_view valid[] = {L" \t海", L"風 ", L"  遠方\n"};
    const auto overridden = segmentWords(text, valid, fallback);
    expectPieces(text, overridden, {L" \t", L"海", L"風", L" ", L"  ", L"遠方", L"\n"});
    assert(wordSegmentationKey(overridden) == "2,1,1,1,2,2,1");
    assert(wordSegmentationKey(rejected) == "2,2,3,2,1");

    const std::wstring_view cutGlyph[] = {L"e", L"\u0301", L"x"};
    expectPieces(L"e\u0301x", segmentWords(L"e\u0301x", cutGlyph, fallback), {L"e\u0301x"});

    const TextRange fragmented[] = {{0, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6},
                                    {6, 7}, {7, 8}, {8, 13}, {13, 14}};
    constexpr std::wstring_view contractions = L"It’s! l'amour.";
    expectPieces(contractions, buildStickyLayoutUnits(contractions, fragmented),
                 {L"It’s!", L" ", L"l'amour."});
    const TextRange invalid[] = {{1, 2}};
    expectPieces(L"ab", buildStickyLayoutUnits(L"ab", invalid), {L"a", L"b"});
}

static void testRenderHints() {
    const auto micro = computeRenderHints(99);
    assert(micro.length == LineLength::Micro && micro.lineTransition == LineTransition::None &&
           micro.wordReveal == WordReveal::Instant && micro.minRenderMs == 67 && micro.wordLookaheadMs == 0);
    for (const auto duration : {100, 179}) {
        const auto hint = computeRenderHints(duration);
        assert(hint.length == LineLength::Short && hint.lineTransition == LineTransition::Fast &&
               hint.wordReveal == WordReveal::Timed && hint.wordLookaheadMs == 80);
    }
    const auto normal = computeRenderHints(180);
    assert(normal.length == LineLength::Normal && normal.lineTransition == LineTransition::Normal &&
           normal.wordReveal == WordReveal::Timed && normal.wordLookaheadMs == 150);
}

static void testEstimatedTiming() {
    const auto estimated = buildEstimatedTiming(L"海 go!\t", 100, 1100, {}, {}, fallback);
    const auto& slices = estimated.slices;
    assert(estimated.estimatedWordTiming && !estimated.instant && slices.size() == 6);
    assert(slices.front().startMs == 100 && slices.back().endMs == 1000);
    // 1.0 for 海, 1.30 for go, zero for whitespace and punctuation.
    assert(slices[0].endMs == 491 && slices[1].startMs == 491 && slices[1].endMs == 491);
    assert(slices[2].endMs == 745 && slices[3].endMs == 1000);
    assert(slices[4].startMs == 1000 && slices[4].endMs == 1000);
    for (std::size_t i = 1; i < slices.size(); ++i) {
        assert(slices[i].startMs == slices[i - 1].endMs);
        assert(slices[i].startMs <= slices[i].endMs && slices[i].endMs <= 1100);
    }
    const auto longLine = buildEstimatedTiming(L"遠方", 100, 60100, {}, {}, fallback);
    assert(!longLine.instant && longLine.slices.back().endMs == 8100);
    const EstimatedTimingOptions custom{0.5, 1250, 30};
    const auto truncated = buildEstimatedTiming(L"遠方", -50, 3950, custom, {}, fallback);
    assert(truncated.slices.back().endMs == 1200);
    const auto shortLine = buildEstimatedTiming(L"遠方", 20, 86, {}, {}, fallback);
    assert(shortLine.instant && shortLine.slices.back().endMs == 20);
    assert(buildEstimatedTiming(L"very dense", 20, 120, custom, {}, fallback).instant);
    assert(buildEstimatedTiming(L" … ", 20, 220, {}, {}, fallback).instant);
    const auto minimum = buildEstimatedTiming(L"abcdefghijklmno 海", 0, 500, {}, {}, fallback);
    assert(!minimum.instant && minimum.slices[0].endMs >= 16 && minimum.slices.back().endMs == 450);
    const auto floorOnly = buildEstimatedTiming(L"english 海", 0, 150, {1.0, 150, 18}, {}, fallback);
    assert(!floorOnly.instant && floorOnly.slices.back().endMs == 150);
    assert(floorOnly.slices[0].endMs == 18 && floorOnly.slices[6].endMs == 126);
    const auto inverted = buildEstimatedTiming(L"遠方", 50, 40, {}, {}, fallback);
    assert(inverted.instant && inverted.slices.back().endMs == 50);
}

static void testPreciseAlignment() {
    constexpr std::wstring_view text = L" 海風\t吹過 遠方 ";
    const auto words = segmentWords(text, {}, fallback);
    expectPieces(text, words, {L" ", L"海風", L"\t", L"吹過", L" ", L"遠方", L" "});
    const TimedWord precise[]{{L"海 風吹", 100, 200}, {L"過", 225, 280},
                              {L"\t", 280, 300}, {L"遠", 320, 360}, {L"方", 370, 420}};
    const auto aligned = alignTimedWordsToSegments(text, words, precise);
    assert(aligned && aligned->size() == 5);
    const auto& units = *aligned;
    assert((units[0].range == TextRange{0, 1}) && units[0].slices.empty());
    assert((units[1].range == TextRange{1, 6}) && units[1].startMs == 100 && units[1].endMs == 280);
    assert(units[1].slices.size() == 2 && (units[1].slices[0].range == TextRange{1, 5}));
    assert(units[1].slices[0].endMs == 200 && units[1].slices[1].startMs == 225);
    assert(units[2].slices.empty() && (units[2].range == TextRange{6, 7}));
    assert((units[3].range == TextRange{7, 9}) && units[3].slices.size() == 2);
    assert(units[3].slices[0].startMs == 320 && units[3].slices[1].endMs == 420);
    assert(units[4].slices.empty() && (units[4].range == TextRange{9, 10}));

    const TimedWord mismatch[]{{L"海吹風過遠方", 100, 500}};
    const TimedWord incomplete[]{{L"海風", 100, 200}};
    const TimedWord backwards[]{{L"海風", 200, 300}, {L"吹過遠方", 100, 400}};
    assert(!alignTimedWordsToSegments(text, words, mismatch));
    assert(!alignTimedWordsToSegments(text, words, incomplete));
    assert(!alignTimedWordsToSegments(text, words, backwards));

    constexpr std::wstring_view emoji = L"\U00020000\u3000\U0001F469\u200D\U0001F4BB";
    const auto emojiWords = segmentGraphemes(emoji, fallback);
    const TimedWord emojiExact[]{{L"\U00020000 \U0001F469", 20, 30},
                                 {L"\u200D\U0001F4BB", 31, 50}};
    const auto emojiUnits = alignTimedWordsToSegments(emoji, emojiWords, emojiExact);
    assert(emojiUnits && emojiUnits->size() == 1 && emojiUnits->front().range.end == emoji.size());
    assert((emojiUnits->front().slices[0].range == TextRange{0, 5}));
    assert((emojiUnits->front().slices[1].range == TextRange{5, 8}));
}

static void testPlanAndProgress() {
    LyricPlanOptions options;
    options.icuMode = fallback;
    auto line = LyricPlan::build(L"遠方", 100, 600, options);
    assert(line.revealMode() == LyricRevealMode::Line && !line.estimatedWordTiming() && line.units().size() == 1);
    assert(line.text() == L"遠方");
    assert(evaluateLyricProgress(line, 99)[0].state == LyricProgressState::Waiting);
    const auto start = evaluateLyricProgress(line, 100)[0];
    assert(start.state == LyricProgressState::Active && start.progress == 0);
    const auto during = evaluateLyricProgress(line, 350)[0];
    assert(during.state == LyricProgressState::Active && during.progress == 0.5);
    const auto end = evaluateLyricProgress(line, 600)[0];
    assert(end.state == LyricProgressState::Passed && end.progress == 1);

    options.revealMode = LyricRevealMode::Word;
    auto words = LyricPlan::build(L"遠方！", 100, 600, options);
    assert(words.revealMode() == LyricRevealMode::Word && words.estimatedWordTiming());
    assert(words.units().size() == 1 && words.units()[0].slices.size() == 3);
    assert(words.units()[0].endMs == 550);
    options.revealMode = LyricRevealMode::Char;
    auto chars = LyricPlan::build(L"遠方！", 100, 600, options);
    assert(chars.revealMode() == LyricRevealMode::Char && chars.estimatedWordTiming());
    assert(chars.units().size() == 2 && (chars.units()[1].range == TextRange{1, 3}));
    auto progress = evaluateLyricProgress(chars, 325);
    assert(progress[0].state == LyricProgressState::Passed && progress[1].state == LyricProgressState::Active);
    progress = evaluateLyricProgress(chars, 200);
    assert(progress[0].state == LyricProgressState::Active && progress[1].state == LyricProgressState::Waiting);

    const auto instant = LyricPlan::build(L"遠方", 100, 155, options);
    assert(instant.estimatedWordTiming() && instant.renderHints().wordReveal == WordReveal::Instant);
    assert(evaluateLyricProgress(instant, 99)[0].state == LyricProgressState::Waiting);
    assert(evaluateLyricProgress(instant, 100)[0].state == LyricProgressState::Passed);

    options.allowEstimatedFallback = false;
    for (const auto mode : {LyricRevealMode::Word, LyricRevealMode::Char}) {
        options.revealMode = mode;
        const TimedWord bad[]{{L"別處", 120, 210}};
        const auto absent = LyricPlan::build(L"遠方", 100, 600, options);
        const auto invalid = LyricPlan::build(L"遠方", 100, 600, options, bad);
        assert(absent.revealMode() == LyricRevealMode::Line && !absent.estimatedWordTiming());
        assert(invalid.revealMode() == LyricRevealMode::Line && !invalid.estimatedWordTiming());
    }

    const TimedWord exact[]{{L"遠方", 150, 350}, {L"！", 370, 400}};
    auto charExact = LyricPlan::build(L"遠方！", 100, 600, options, exact);
    assert(charExact.revealMode() == LyricRevealMode::Char && !charExact.estimatedWordTiming());
    assert(charExact.units().size() == 2 && charExact.units()[0].endMs == 250);
    assert(charExact.units()[1].startMs == 250 && charExact.units()[1].slices[0].endMs == 350 &&
           charExact.units()[1].slices[1].startMs == 370);
    const TimedWord overlap[]{{L"xe", 110, 390}, {L"\u0301y", 140, 420}};
    const auto overlapPlan = LyricPlan::build(L"xe\u0301y", 100, 600, options, overlap);
    assert(overlapPlan.units().size() == 3 && overlapPlan.units()[1].slices.size() == 1);
    assert(overlapPlan.units()[1].startMs == 140 && overlapPlan.units()[1].endMs == 390);
    options.revealMode = LyricRevealMode::Word;
    const auto wordExact = LyricPlan::build(L"遠方！", 100, 600, options, exact);
    assert(wordExact.revealMode() == LyricRevealMode::Word && !wordExact.estimatedWordTiming());
    assert(wordExact.units().size() == 1 && wordExact.units()[0].slices[0].endMs == 350);
    assert(wordExact.units()[0].slices[1].startMs == 370);
    assert(LyricPlan::build(L"遠方！", 175, 600, options, exact).revealMode() == LyricRevealMode::Line);
}

inline void run() {
    testGraphemes();
    testWords();
    testOverridesAndStickyLayout();
    testRenderHints();
    testEstimatedTiming();
    testPreciseAlignment();
    testPlanAndProgress();
    lyric_effects_tests::run();
}

} // namespace lyric_plan_tests
