#pragma once

#include "lyrics3d_placement.hpp"
#include "lyric_plan.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace caption::lyrics3d {

enum class WordLayout { InLine, LuminousScatter, PartitaSteps };

struct WordLineId {
    std::uint64_t sessionId{};
    std::uint64_t lineToken{};
    // Unique for each incarnation of a token, including across sessions.
    std::uint64_t generation{};
};

struct WordKey {
    std::uint64_t lineToken{};
    std::size_t unitIndex{};
    std::uint64_t generation{};

    bool operator==(const WordKey&) const = default;
};

struct WordPlane {
    Vec3 anchor, right, up, depth;
};

class WordLine {
public:
    WordLine(WordLineId id, lyrics::LyricPlan plan, bool ownsTranslation)
        : id_(id), plan_(std::move(plan)), ownsTranslation_(ownsTranslation) {
        const auto units = plan_.units();
        for (std::size_t index = 0; index < units.size(); ++index) {
            const auto range = units[index].range;
            if (!lyrics::segment_detail::allSpace(plan_.text().substr(range.start, range.size()))) {
                spatialUnits_.push_back(index);
            }
        }
        spawned_.resize(spatialUnits_.size());
    }

    WordLine(const WordLine&) = delete;
    WordLine& operator=(const WordLine&) = delete;
    WordLine(WordLine&&) = default;
    WordLine& operator=(WordLine&&) = default;

    WordLineId id() const { return id_; }
    const lyrics::LyricPlan& plan() const { return plan_; }
    bool ownsTranslation() const { return ownsTranslation_; }
    const std::optional<WordPlane>& plane() const { return plane_; }
    std::span<const std::size_t> spatialUnits() const { return spatialUnits_; }

    // Capture the result of placeFirstLyrics3D at first presentation.
    bool lockPlacement(const LineInstance& line) {
        if (plane_ || !line.placementLocked || line.token != id_.lineToken) return false;
        const Vec3 right = line.windingRevision % 2 ? line.planeRight * -1.0f : line.planeRight;
        plane_ = WordPlane{line.pos, right, line.planeUp, line.planeNormal * -1.0f};
        return true;
    }

    // Both spatial styles and the single-plane fallback use this same timeline.
    std::vector<lyrics::LyricUnitProgress> progress(lyrics::LyricMs positionMs) const {
        return lyrics::evaluateLyricProgress(plan_, positionMs);
    }

private:
    friend class WordPool;

    WordLineId id_;
    lyrics::LyricPlan plan_;
    bool ownsTranslation_;
    std::optional<WordPlane> plane_;
    // Layout keeps blank units for InLine. Spatial slots track visible units only.
    std::vector<std::size_t> spatialUnits_;
    std::vector<bool> spawned_;
};

inline WordLayout chooseWordLayout(WordLayout requested, std::size_t requiredWordDraws,
                                   std::size_t availableWordDraws) {
    return requiredWordDraws <= availableWordDraws ? requested : WordLayout::InLine;
}

struct WordLayoutMix {
    WordLayout target = WordLayout::InLine;
    float spatialOpacity{};

    float inlineOpacity() const { return 1.0f - spatialOpacity; }
};

// Crossfade the existing spatial layer against the parent plane. At reduced
// budget the renderer can reuse the outgoing layer while it fades.
class WordLayoutTransition {
public:
    explicit WordLayoutTransition(WordLayout spatialLayout) : spatialLayout_(spatialLayout) {}

    WordLayoutMix update(std::size_t requiredWordDraws, std::size_t availableWordDraws, float elapsedSec) {
        const auto target = chooseWordLayout(spatialLayout_, requiredWordDraws, availableWordDraws);
        const float goal = target == WordLayout::InLine ? 0.0f : 1.0f;
        if (!blend_) {
            blend_ = goal;
        } else if (elapsedSec > 0 && std::isfinite(elapsedSec)) {
            constexpr float durationSec = 0.15f;
            const float step = elapsedSec / durationSec;
            *blend_ = std::clamp(goal, *blend_ - step, *blend_ + step);
        }
        return {target, smoothstep(0.0f, 1.0f, *blend_)};
    }

private:
    WordLayout spatialLayout_;
    std::optional<float> blend_;
};

struct WordBlock {
    WordKey key;
    WordPlane plane;
    float rollRad{};

    std::array<Vec3, 4> quad(float halfWidthM, float halfHeightM) const {
        const float cosine = std::cos(rollRad), sine = std::sin(rollRad);
        const Vec3 horizontal = (plane.right * cosine + plane.up * sine) * halfWidthM;
        const Vec3 vertical = (plane.up * cosine - plane.right * sine) * halfHeightM;
        const Vec3 center = plane.anchor;
        return {center - horizontal + vertical, center + horizontal + vertical,
                center + horizontal - vertical, center - horizontal - vertical};
    }
};

struct WordFirstPlacement {
    float halfWidthM{};
    float halfHeightM{};
    const PlacementProjection* projection{};
    std::optional<PlacementRect> protection;
};

inline constexpr float maxWordScatterRadiusM = 2.0f;

namespace word_detail {

inline std::uint64_t mixSeed(std::uint64_t value) {
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31);
}

inline float signedSample(std::uint64_t seed) {
    return static_cast<float>(mixSeed(seed) >> 40) * (2.0f / 16777216.0f) - 1.0f;
}

inline Vec3 offset(WordLayout layout, std::size_t index, std::size_t count, std::uint64_t seed) {
    if (count == 1) return {};
    const float along = 2.0f * (static_cast<float>(index) / static_cast<float>(count - 1)) - 1.0f;
    constexpr float halfSpanM = 1.65f;
    if (layout == WordLayout::PartitaSteps) {
        const auto columns = std::min<std::size_t>(count, 3);
        const auto column = index * columns / count;
        const float step = 2.0f * (static_cast<float>(column) / static_cast<float>(columns - 1)) - 1.0f;
        return {halfSpanM * std::lerp(along, step, 0.24f), 0.44f * step, 0.32f * step};
    }
    // Scale jitter with the gap between words so long phrases stay in order.
    const float jitter = (std::min)(1.0f, 5.0f / static_cast<float>(count - 1));
    const auto sample = seed + index * 0x9e3779b97f4a7c15ULL;
    return {halfSpanM * along, jitter * 0.33f * signedSample(sample),
            jitter * 0.44f * signedSample(sample ^ 0x243f6a8885a308d3ULL)};
}

inline Vec3 wordAnchor(const WordPlane& parent, Vec3 offset) {
    return parent.anchor + parent.right * offset.x + parent.up * offset.y + parent.depth * offset.z;
}

inline void nudge(WordBlock& word, const WordPlane& parent, const WordFirstPlacement& first,
                  WordLayout layout, std::size_t index, std::size_t count, std::uint64_t seed) {
    if (!first.projection || !first.protection || !(first.protection->area() > 0) ||
        !(first.halfWidthM > 0 && first.halfHeightM > 0) ||
        !std::isfinite(first.halfWidthM) || !std::isfinite(first.halfHeightM)) return;

    const auto& projection = *first.projection;
    const auto viewport = projection.viewport();
    const auto protection = viewport.intersect(*first.protection);
    const auto projectQuad = [&](const WordBlock& candidate) {
        return projection.quad(candidate.quad(first.halfWidthM, first.halfHeightM));
    };
    const auto initial = projectQuad(word);
    const float initialOverlap = clippedQuadArea(initial, protection);
    if (!(initialOverlap > 0)) return;

    const float focal = projection.focalLength();
    const auto center = projection.project(word.plane.anchor, focal);
    if (!center) return;
    const auto centerOf = [&](std::size_t neighbor) {
        return projection.project(wordAnchor(parent, offset(layout, neighbor, count, seed)), focal);
    };
    const auto previous = index > 0 ? centerOf(index - 1) : std::nullopt;
    const auto next = index + 1 < count ? centerOf(index + 1) : std::nullopt;
    // Each word can move within its own projected horizontal band.
    const float left = previous ? (previous->x + center->x) * 0.5f : viewport.left;
    const float right = next ? (next->x + center->x) * 0.5f : viewport.right;
    const float visible = clippedQuadArea(initial, viewport);
    auto best = word;
    float bestCost = initialOverlap;
    for (const float lift : {0.16f, -0.16f, 0.34f, -0.34f}) {
        auto candidate = word;
        candidate.plane.anchor = word.plane.anchor + parent.up * lift;
        if ((candidate.plane.anchor - parent.anchor).length() > maxWordScatterRadiusM) continue;
        const auto point = projection.project(candidate.plane.anchor, focal);
        if (!point || point->x <= left || point->x >= right) continue;
        const auto quad = projectQuad(candidate);
        const float candidateVisible = clippedQuadArea(quad, viewport);
        if (!(candidateVisible > 0)) continue;
        const float cost = clippedQuadArea(quad, protection) +
                           (std::max)(0.0f, visible - candidateVisible);
        if (cost < bestCost) {
            bestCost = cost;
            best = candidate;
            if (cost == 0) break;
        }
    }
    word = best;
}

} // namespace word_detail

class WordPool {
public:
    static constexpr int minWordSlots = display_fields::lyrics3DMaxWordSlots.min;
    static constexpr int defaultWordSlots = display_fields::defaultLyrics3DWordSlots;
    static constexpr int maxWordSlots = display_fields::lyrics3DMaxWordSlots.max;

    explicit WordPool(int limit = defaultWordSlots, std::uint64_t seed = 0) : seed_(seed) {
        setLimit(limit);
    }

    void setLimit(int limit) {
        limit_ = std::clamp(limit, minWordSlots, maxWordSlots);
        const auto capacity = static_cast<std::size_t>(limit_);
        if (count_ > capacity) evictOldest(count_ - capacity);
    }

    int limit() const { return limit_; }
    std::span<const WordBlock> words() const { return {slots_.data(), count_}; }
    void clear() { count_ = 0; }

    void clearLine(std::uint64_t lineToken) {
        const auto end = slots_.begin() + count_;
        count_ = std::remove_if(slots_.begin(), end, [&](const WordBlock& word) {
            return word.key.lineToken == lineToken;
        }) - slots_.begin();
    }

    // Call once the unit is ready to present with its first drawable bounds.
    // Evicted or cleared units stay spent until the caller creates a new generation.
    // A returned pointer is valid until the next pool mutation.
    const WordBlock* spawn(WordLine& line, std::size_t index, WordLayout layout, const Config& config,
                           const WordFirstPlacement& first = {}) {
        if (layout == WordLayout::InLine || !line.plane_) return nullptr;
        const auto unit = std::lower_bound(line.spatialUnits_.begin(), line.spatialUnits_.end(), index);
        if (unit == line.spatialUnits_.end() || *unit != index) return nullptr;
        const auto rank = static_cast<std::size_t>(unit - line.spatialUnits_.begin());
        const WordKey key{line.id_.lineToken, index, line.id_.generation};
        for (const auto& word : words()) {
            if (word.key == key) return &word;
        }
        if (line.spawned_[rank]) return nullptr;

        const auto seed = word_detail::mixSeed(seed_ ^ line.id_.sessionId) ^
                          word_detail::mixSeed(line.id_.lineToken) ^
                          word_detail::mixSeed(line.id_.generation + 0x9e3779b97f4a7c15ULL);
        const auto& parent = *line.plane_;
        const auto count = line.spawned_.size();
        WordBlock word{key, parent};
        word.plane.anchor = word_detail::wordAnchor(parent, word_detail::offset(layout, rank, count, seed));
        if (layout == WordLayout::LuminousScatter && config.rollRandomDeg > 0) {
            const float rollLimit = (std::min)(config.rollRandomDeg,
                                               static_cast<float>(display_fields::rollRandom.max));
            word.rollRad = word_detail::signedSample(seed ^ word_detail::mixSeed(index + 1)) *
                           (rollLimit * std::numbers::pi_v<float> / 180.0f);
        }
        if (config.avoidEntityOverlap) word_detail::nudge(word, parent, first, layout, rank, count, seed);
        if (count_ == static_cast<std::size_t>(limit_)) evictOldest(1);
        line.spawned_[rank] = true;
        slots_[count_] = word;
        return &slots_[count_++];
    }

private:
    void evictOldest(std::size_t count) {
        std::move(slots_.begin() + count, slots_.begin() + count_, slots_.begin());
        count_ -= count;
    }

    std::array<WordBlock, maxWordSlots> slots_{};
    std::uint64_t seed_;
    std::size_t count_{};
    int limit_{};
};

} // namespace caption::lyrics3d
