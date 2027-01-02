#pragma once

#include "lyric_timing.hpp"

namespace caption::lyrics {

enum class LyricRevealMode { Line, Char, Word };
enum class LyricProgressState { Waiting, Active, Passed };

struct LyricUnitProgress {
    LyricProgressState state;
    double progress;
};

struct LyricPlanOptions {
    LyricRevealMode revealMode = LyricRevealMode::Line;
    bool allowEstimatedFallback = true;
    EstimatedTimingOptions estimatedTiming;
    IcuMode icuMode = IcuMode::Auto;
};

namespace plan_detail {

// A source fragment can span multiple visible glyphs. Subdivide its time
// locally for Char mode, keeping the supplied endpoints. A glyph split
// by two source fragments uses the union of those time intervals.
inline std::vector<TimingSlice> projectToGraphemes(std::wstring_view text,
                                                  std::span<const TextRange> glyphs,
                                                  std::span<const TimingSlice> precise) {
    std::vector<std::optional<TimingSlice>> projected(glyphs.size());
    std::size_t i = 0;
    for (const auto& slice : precise) {
        while (i < glyphs.size() && glyphs[i].end <= slice.range.start) ++i;
        auto end = i;
        std::size_t count = 0;
        const auto isBlank = [&](std::size_t index) {
            const auto range = glyphs[index];
            return segment_detail::allSpace(text.substr(range.start, range.size()));
        };
        while (end < glyphs.size() && glyphs[end].start < slice.range.end) {
            if (!isBlank(end)) ++count;
            ++end;
        }
        const auto durationMs = timing_detail::duration(slice.startMs, slice.endMs);
        auto startMs = slice.startMs;
        std::size_t part = 0;
        for (auto j = i; j < end; ++j) {
            if (isBlank(j)) continue;
            ++part;
            const auto endMs = part == count ? slice.endMs : slice.startMs +
                timing_detail::scaledDuration(durationMs, static_cast<long double>(part) / count);
            if (auto& previous = projected[j]) {
                previous->startMs = (std::min)(previous->startMs, startMs);
                previous->endMs = (std::max)(previous->endMs, endMs);
            } else {
                projected[j] = TimingSlice{glyphs[j], startMs, endMs};
            }
            startMs = endMs;
        }
    }
    std::vector<TimingSlice> result;
    result.reserve(glyphs.size());
    for (const auto& slice : projected) {
        if (slice) result.push_back(*slice);
    }
    return result;
}

} // namespace plan_detail

class LyricPlan {
public:
    std::wstring_view text() const { return text_; }
    LyricMs lineStartMs() const { return lineStartMs_; }
    LyricMs lineEndMs() const { return lineEndMs_; }
    LyricRevealMode revealMode() const { return mode_; }
    const RenderHints& renderHints() const { return hints_; }
    bool estimatedWordTiming() const { return estimated_; }
    std::span<const TimedLayoutUnit> units() const { return units_; }

    // Build off the playback path, outside loader-lock callbacks in Auto mode.
    static LyricPlan build(std::wstring_view text, LyricMs lineStartMs, LyricMs lineEndMs,
                           const LyricPlanOptions& options = {}, std::span<const TimedWord> precise = {},
                           std::span<const std::wstring_view> overridePieces = {}) {
        lineEndMs = (std::max)(lineStartMs, lineEndMs);
        LyricPlan plan(text, lineStartMs, lineEndMs);
        if (text.empty()) return plan;
        if (options.revealMode != LyricRevealMode::Line) plan.buildTimed(options, precise, overridePieces);
        if (plan.mode_ == LyricRevealMode::Line) {
            plan.units_.push_back({{0, text.size()}, lineStartMs, lineEndMs, {}});
        }
        return plan;
    }

private:
    LyricPlan(std::wstring_view text, LyricMs start, LyricMs end)
        : text_(text), lineStartMs_(start), lineEndMs_(end),
          hints_(computeRenderHints(timing_detail::duration(start, end))) {}

    void buildTimed(const LyricPlanOptions& options, std::span<const TimedWord> precise,
                    std::span<const std::wstring_view> overridePieces) {
        const auto preciseInBounds = !precise.empty() && std::all_of(precise.begin(), precise.end(),
            [&](const TimedWord& word) {
                return segment_detail::allSpace(word.text) ||
                       (lineStartMs_ <= word.startMs && word.endMs <= lineEndMs_);
            });
        if (!preciseInBounds && !options.allowEstimatedFallback) return;

        const bool chars = options.revealMode == LyricRevealMode::Char;
        segment_detail::IcuBreaks icu(options.icuMode);
        const auto glyphs = segment_detail::graphemes(text_, icu);
        auto words = chars ? std::vector<TextRange>{} :
                            segment_detail::wordRanges(text_, overridePieces, glyphs, icu);
        const auto layout = chars ? segment_detail::stickyUnits(text_, glyphs, false) :
                                   buildStickyLayoutUnits(text_, words);
        if (preciseInBounds) {
            if (chars) {
                const auto compact = timing_detail::compactText(text_);
                if (auto slices = timing_detail::matchTimedWords(compact, precise)) {
                    const auto projected = plan_detail::projectToGraphemes(text_, glyphs, *slices);
                    units_ = timing_detail::layoutFromSlices(layout, projected, lineStartMs_);
                    mode_ = options.revealMode;
                    return;
                }
            } else if (auto aligned = alignTimedWordsToSegments(text_, layout, precise)) {
                units_ = std::move(*aligned);
                mode_ = options.revealMode;
                return;
            }
        }
        if (!options.allowEstimatedFallback) return;

        if (chars) words = segment_detail::wordRanges(text_, overridePieces, glyphs, icu);
        const auto estimated = timing_detail::estimate(text_, words, glyphs, lineStartMs_, lineEndMs_,
                                                        options.estimatedTiming);
        units_ = timing_detail::layoutFromSlices(layout, estimated.slices, lineStartMs_);
        mode_ = options.revealMode;
        estimated_ = estimated.estimatedWordTiming;
        if (estimated.instant) hints_.wordReveal = WordReveal::Instant;
    }

    std::wstring text_;
    LyricMs lineStartMs_;
    LyricMs lineEndMs_;
    RenderHints hints_;
    LyricRevealMode mode_ = LyricRevealMode::Line;
    bool estimated_ = false;
    std::vector<TimedLayoutUnit> units_;
};

inline std::vector<LyricUnitProgress> evaluateLyricProgress(const LyricPlan& plan, LyricMs sourcePositionMs) {
    std::vector<LyricUnitProgress> result;
    result.reserve(plan.units().size());
    for (const auto& unit : plan.units()) {
        if (sourcePositionMs < unit.startMs) {
            result.push_back({LyricProgressState::Waiting, 0});
        } else if (sourcePositionMs >= unit.endMs) {
            result.push_back({LyricProgressState::Passed, 1});
        } else {
            const auto elapsed = static_cast<std::uint64_t>(sourcePositionMs) -
                                 static_cast<std::uint64_t>(unit.startMs);
            const auto duration = static_cast<std::uint64_t>(unit.endMs) -
                                  static_cast<std::uint64_t>(unit.startMs);
            result.push_back({LyricProgressState::Active, static_cast<double>(elapsed) / duration});
        }
    }
    return result;
}

} // namespace caption::lyrics
