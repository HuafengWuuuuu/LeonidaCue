#pragma once

#include "display_fields.hpp"
#include "lyrics3d_camera.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>
#include <random>
#include <span>
#include <utility>

namespace caption::lyrics3d {

enum CinematicMode : int { CinematicContinue3D = 0, CinematicFallback2D = 1, CinematicHide = 2 };
enum FacingMode : int { FacingFixedWorld = 0, FacingEntity = 1, FacingCamera = 2 };
enum BacksideMode : int { BacksideMirror = 0, BacksideFlipReadable = 1, BacksideHide = 2 };
enum TransitionStyle : int { TransitionFade = 0, TransitionScale = 1, TransitionDrift = 2 };
enum VisualStyle : int { StyleClassic = 0, StyleYU7Skyscreen = 1 };
inline constexpr VisualStyle supportedVisualStyle(int style) {
    switch (style) {
    case StyleYU7Skyscreen: return StyleYU7Skyscreen;
    default: return StyleClassic;
    }
}
enum Yu7Theme : int {
    Yu7ThemeAuto = 0,
    Yu7ThemeRose = 1,
    Yu7ThemeViolet = 2,
    Yu7ThemeViceCyan = 3,
    Yu7ThemeAmber = 4
};
enum Yu7EnFont : int {
    Yu7FontDefault = 0,
    Yu7FontPlayfair = 1,    // 电影衬线 (Playfair Display Italic)
    Yu7FontDancing = 2,     // 优雅花体 (Dancing Script)
    Yu7FontGreatVibes = 3,  // 浪漫手写 (Great Vibes)
    Yu7FontParisienne = 4   // 法式手札 (Parisienne)
};
enum Yu7ZhFont : int {
    Yu7ZhDefault = 0,       // 黑体 (Noto Sans SC)
    Yu7ZhSkySerif = 1,      // 粗宋 (思源特粗窄宋)
    Yu7ZhCinemaSerif = 2,   // 宋体 (思源粗宋，经典电影衬线)
    Yu7ZhXiaoWei = 3,       // 小薇 (站酷小薇 LOGO 窄长宋体)
    Yu7ZhWenKai = 4         // 文楷 (霞鹜文楷文艺楷宋)
};

// Panorama is a 2D style. The current renderer still receives it through
// Config while the legacy output route is in use.
struct PanoramaConfig {
    int yu7Theme = Yu7ThemeAuto;
    bool yu7Sparkles = true;
    bool yu7AmbientBar = true;
    bool yu7Karaoke = true;
    int yu7WingDensity = 8;
    int yu7WingSpread = 100;
    int yu7BlurStrength = 100;
    int yu7PosX = 50;
    int yu7PosY = 16;
    int yu7CenterScale = 100;
    int yu7ZhFont = Yu7ZhSkySerif;
    int yu7EnFont = Yu7FontPlayfair;

    int panoramaScale = 100;

    bool operator==(const PanoramaConfig&) const = default;
};

struct Config : PanoramaConfig {
    bool enabled = false;
    bool carRadioOnly = true;
    bool fallbackOutsideCar = true;
    int initSpeedPct = 120;
    float speedDecay = 0.3f;
    float fadeInSec = 0.35f;
    float fadeOutSec = 0.50f;
    float baseDistanceM = 20.0f;
    float speedExtraDistanceM = 15.0f;
    float speedMaxRefMps = 55.0f;
    float spreadDeg = 24.0f;
    float yawTiltDeg = 30.0f;
    float maxPitchDeg = 22.0f;
    float maxYawFollowDeg = 90.0f;
    float rollRandomDeg = 0.0f;
    float heightRandomM = 4.0f;
    float baseHeightOffsetM = 1.0f;
    int distanceRandomPct = 15;
    bool aboveGround = true;
    bool followPosition = false;
    bool followView = false;
    int facingMode = FacingFixedWorld;
    int backsideMode = BacksideMirror;
    bool vehicleOnly = false;
    CinematicMode cinematicMode = CinematicContinue3D;
    bool cinematicCutFade = true;
    int visualStyle = StyleClassic;
    Lyrics3DStyleId styleId = Lyrics3DStyleId::Classic3D;
    bool avoidEntityOverlap = true;
    int maxVisibleLines = 3;
    float maxVisibleDistanceM = 120.0f;
    int farFadeStartPct = 75;
    float nearReceiverDistanceM = 5.0f;
    bool allowExternalRadioOutsideCar = false;
    float groundClearanceM = 2.0f;
    float minLineSpacingM = 1.2f;
    bool stayOnScreen = false;
    int transitionStyle = TransitionFade;
    int centerAvoidRatioPct = 25;
    int speedFilterMs = 250;
    float speedDeadzoneTenths = 1.4f;

    bool operator==(const Config&) const = default;
    float speedDeadzoneMps() const { return speedDeadzoneTenths / 10.0f; }

    void clamp() {
        const Config defaults;
        const auto bound = [&](display_fields::Number field, auto member) {
            this->*member = field.bounded(this->*member, defaults.*member);
        };
        display_fields::motion<Config>(bound);
        display_fields::panorama<Config>([&](display_fields::Number field, const wchar_t*, auto member) {
            bound(field, member);
        });
        visualStyle = supportedVisualStyle(visualStyle);
        styleId = display_fields::style3D(static_cast<int>(styleId));
    }
};

inline float smoothstep(float lo, float hi, float value) {
    const float t = std::clamp((value - lo) / (hi - lo), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct LineInstance {
    std::uint64_t token{};
    Vec3 pos{}, vel{};
    Vec3 planeRight{}, planeUp{}, planeNormal{};
    Vec3 fixedNormal{}; // Untilted spawn normal, transported only in fixed-world follow-view mode.
    float initialYaw{}, targetYaw{}, yaw{}, pitch{}; // Angles are in radians and yaw stays unwrapped.
    float yawTilt{}, roll{};
    bool backSide{};
    // Odd revisions use readable back-face winding. Every change invalidates interpolation.
    std::uint32_t windingRevision{};
    float spawnDistance{}, spawnAngle{}, spawnHeight{};
    bool placementLocked{};
    bool detached{};
    float ageSec{};
    float durationSec{};
    bool fading{};
    float fadeAgeSec{};

    float alpha(const Config& cfg) const {
        const float entrance = smoothstep(0, cfg.fadeInSec, ageSec);
        return fading ? entrance * (1.0f - smoothstep(0, cfg.fadeOutSec, fadeAgeSec)) : entrance;
    }

    float distanceAlpha(const CameraBasis& cam, const Config& cfg) const {
        const float limit = cfg.maxVisibleDistanceM;
        return 1.0f - smoothstep(limit * cfg.farFadeStartPct * 0.01f, limit, (pos - cam.pos).length());
    }

    LineInstance animatedPose(const Config& cfg) const {
        auto pose = *this;
        const float visibility = alpha(cfg);
        if (cfg.transitionStyle == TransitionScale) {
            const float scale = std::lerp(0.78f, 1.0f, visibility);
            pose.planeRight = planeRight * scale;
            pose.planeUp = planeUp * scale;
        } else if (cfg.transitionStyle == TransitionDrift) {
            pose.pos.z += fading
                ? 0.55f * smoothstep(0, cfg.fadeOutSec, fadeAgeSec)
                : -0.55f * (1.0f - visibility);
        }
        return pose;
    }
};

// In TL, TR, BR, BL order. Source pixels have a fixed world-space size.
inline std::array<Vec3, 4> quadWorld(const LineInstance& line, float texW, float texH, float userScale) {
    if (!(texW > 0 && texH > 0 && userScale > 0) ||
        !std::isfinite(texW) || !std::isfinite(texH) || !std::isfinite(userScale)) {
        return {line.pos, line.pos, line.pos, line.pos};
    }
    constexpr float metersPerPx = 0.0125f * (54.0f / 96.0f);
    const float halfWidth = 0.5f * texW * metersPerPx * userScale;
    const float halfHeight = 0.5f * texH * metersPerPx * userScale;
    const Vec3 right = line.planeRight * halfWidth;
    const Vec3 up = line.planeUp * halfHeight;
    return {line.pos - right + up, line.pos + right + up,
            line.pos + right - up, line.pos - right - up};
}

inline std::optional<std::array<Vec3, 4>> visibleQuadWorld(const LineInstance& line, float texW,
    float texH, float userScale, const Config& cfg) {
    if (line.backSide && cfg.backsideMode == BacksideHide) return std::nullopt;
    auto quad = quadWorld(line, texW, texH, userScale);
    if (line.windingRevision % 2 != 0) {
        std::swap(quad[0], quad[1]);
        std::swap(quad[2], quad[3]);
    }
    return quad;
}

struct CinematicAnchor {
    Vec3 pos, forward;
};

class State {
public:
    static constexpr std::size_t maxSlots = display_fields::maxVisibleLines.max;

    explicit State(std::mt19937::result_type seed = std::mt19937::default_seed) : rng_(seed) {}

    // The caller decides which lyrics to route here based on the config's mode flags.
    std::span<const LineInstance> lines() const { return {slots_.data(), count_}; }
    std::uint64_t cameraEpoch() const { return cameraEpoch_; }
    float smoothSpeed() const { return smoothSpeed_; }

    float targetDistance(const Config& cfg) const {
        return cfg.baseDistanceM + cfg.speedExtraDistanceM * smoothstep(0, cfg.speedMaxRefMps, smoothSpeed_);
    }

    void step(float dt, const CameraBasis& cam, float entitySpeedMps, Vec3, Config cfg,
              std::optional<Vec3> entityPos = std::nullopt, std::uint64_t cameraEpoch = 0,
              std::optional<CinematicAnchor> cinematic = std::nullopt) {
        cfg.clamp();
        const bool cut = hasCamera_ && cameraEpoch != cameraEpoch_;
        const bool changedPlacement = bool(cinematic) != bool(cinematic_);
        dt = std::isnan(dt) ? 0.0f : std::clamp(dt, 0.0f, 0.1f);
        const float speed = std::isfinite(entitySpeedMps) && entitySpeedMps >= cfg.speedDeadzoneMps()
            ? entitySpeedMps : 0.0f;
        smoothSpeed_ += (speed - smoothSpeed_) * -std::expm1(-1000.0f * dt / cfg.speedFilterMs);
        Vec3 translation;
        if (cfg.followPosition && hasCamera_ && !cut && !changedPlacement && cam.pos.valid()) {
            const Vec3 delta = cinematic ? cinematic->pos - cinematic_->pos : cam.pos - camera_.pos;
            if (delta.length() <= 50.0f) translation = delta;
        }
        const auto rotateWithView = [&](Vec3 vector) {
            return cam.right * vector.dot(camera_.right) + cam.up * vector.dot(camera_.up)
                 + cam.forward * vector.dot(camera_.forward);
        };
        const bool rotates = cfg.followView && hasCamera_ && !cut && !cinematic && cam.pos.valid() &&
            (cam.forward != camera_.forward || cam.right != camera_.right || cam.up != camera_.up);
        const float decayFactor = std::exp(-cfg.speedDecay * dt);
        const float displacement = -std::expm1(-cfg.speedDecay * dt) / cfg.speedDecay;
        const float facingBlend = -std::expm1(-dt / 0.12f);

        std::size_t survivors = 0;
        for (std::size_t i = 0; i < count_; ++i) {
            LineInstance& line = slots_[i];
            if (cut && (line.fading || i + 1 < count_)) {
                line.detached = true;
                if (cfg.cinematicCutFade) {
                    line.fading = true;
                    line.vel = {};
                }
            }
            if (changedPlacement && !line.fading && i + 1 == count_) {
                line.pos = placement(line, cam, cfg, cinematic, entityPos);
            }
            if (cfg.followPosition && !line.detached) {
                line.pos = line.pos + translation;
                line.vel = {};
            } else {
                line.pos = line.pos + line.vel * displacement;
                line.vel = line.vel * decayFactor;
                if (line.vel.length() < 0.02f) line.vel = {};
            }
            if (rotates && !line.detached) {
                line.pos = cam.pos + rotateWithView(line.pos - cam.pos);
                if (cfg.facingMode == FacingFixedWorld) {
                    line.fixedNormal = rotateWithView(line.fixedNormal).normalized();
                }
            }

            line.ageSec += dt;
            if (line.fading) {
                line.fadeAgeSec += dt;
            } else if (line.durationSec > 0 && line.ageSec >= line.durationSec) {
                line.fading = true;
                line.fadeAgeSec = line.ageSec - line.durationSec;
            }
            if (!line.fading || line.fadeAgeSec < cfg.fadeOutSec) {
                if (cinematic || !cut || !line.detached) {
                    updateFacing(line, cam, cfg, entityPos, cut ? 1.0f : facingBlend, false, bool(cinematic));
                }
                slots_[survivors++] = line;
            }
        }
        count_ = survivors;
        trimSlots(cfg.maxVisibleLines);
        camera_ = cam;
        cameraEpoch_ = cameraEpoch;
        cinematic_ = cinematic;
        hasCamera_ = cam.pos.valid();
    }

    void finish(std::uint64_t token) {
        for (std::size_t i = 0; i < count_; ++i) {
            if (slots_[i].token == token) {
                slots_[i].fading = true;
            }
        }
    }

    void discardFading() {
        size_t survivors=0;
        for(size_t i=0;i<count_;++i){
            if(!slots_[i].fading)slots_[survivors++]=slots_[i];
        }
        count_=survivors;
    }

    // Score the current pose only when a valid raster first reaches the simulation.
    // The score returns zero for immediate acceptance and nullopt for an unusable pose.
    template<class Score>
    void lockInitialPlacement(std::size_t index, const CameraBasis& cam, const Config& cfg,
                              std::optional<Vec3> entityPos, bool alreadyDrawn,
                              std::optional<float> groundZ, bool hasProtection, const Score& score) {
        auto& line = slots_[index];
        if (line.placementLocked) return;
        line.placementLocked = true;
        if (alreadyDrawn) return;
        if (cfg.aboveGround && groundZ && std::isfinite(*groundZ) && line.pos.z < *groundZ+cfg.groundClearanceM) {
            line.pos.z = *groundZ+cfg.groundClearanceM;
            updateFacing(line, cam, cfg, entityPos, 1.0f, false, bool(cinematic_));
        }
        if (!cfg.avoidEntityOverlap || !hasProtection) return;

        const LineInstance* previous = index == 0 ? nullptr : &slots_[index - 1];
        auto best = line;
        auto bestCost = score(line, previous, 0.0f);
        if (bestCost == 0.0f) return;
        constexpr float nudge = 5.0f * radiansPerDegree;
        constexpr float lift = 0.65f;
        constexpr std::array offsets{std::pair{-nudge, 0.0f}, std::pair{nudge, 0.0f},
                                     std::pair{0.0f, 2.0f * lift}, std::pair{0.0f, lift}};
        const Vec3 forward = cinematic_ ? cinematic_->forward : cam.forward;
        const Vec3 right = cinematic_ ? forward.cross({0, 0, 1}).normalized() : cam.right;
        const float distance = placementDistance(line, cinematic_);
        for (const auto& [angle, height] : offsets) {
            auto candidate = line;
            const float before = line.spawnAngle;
            const float after = before + angle;
            candidate.pos = line.pos + (forward * (std::cos(after) - std::cos(before)) +
                right * (std::sin(after) - std::sin(before))) * distance + Vec3{0, 0, height};
            if (cfg.aboveGround) candidate.pos.z = std::max(candidate.pos.z, line.pos.z);
            candidate.spawnAngle = after;
            candidate.spawnHeight += height;
            updateFacing(candidate, cam, cfg, entityPos, 1.0f, false, bool(cinematic_));
            const float offset = std::abs(angle) / nudge + height / (2.0f * lift);
            if (const auto cost = score(candidate, previous, offset); cost && (!bestCost || *cost < *bestCost)) {
                best = candidate;
                bestCost = cost;
                if (*cost == 0.0f) break;
            }
        }
        line = best;
    }

    // Starts the outgoing line's fade. The returned reference is valid until the next mutation.
    const LineInstance& spawn(std::uint64_t token, float durationSec, const CameraBasis& cam,
                              Vec3 entityVelocity, Config cfg, Vec3 facingForward = {},
                              std::optional<Vec3> entityPos = std::nullopt,
                              std::optional<CinematicAnchor> cinematic = std::nullopt, std::uint64_t cameraEpoch = 0) {
        cfg.clamp();
        const float spread = cfg.spreadDeg * radiansPerDegree;
        const float distanceVariation = static_cast<float>(cfg.distanceRandomPct) / 100.0f;
        LineInstance line;
        line.token = token;
        line.durationSec = durationSec;
        const float sample = sampleSigned();
        const int side = spread == 0 ? 0 : lastSide_ ? -lastSide_ : sample < 0 ? -1 : 1;
        const float centerRatio = cfg.centerAvoidRatioPct * 0.01f;
        const float minAngle = centerRatio * spread;
        float angle = static_cast<float>(side) * std::lerp(minAngle, spread, std::abs(sample));
        lastSide_ = side;
        const float heightSample = sampleSigned();
        const int heightSide = cfg.heightRandomM == 0 ? 0 : lastHeightSide_ ? -lastHeightSide_
                                                        : heightSample < 0 ? -1 : 1;
        const float minHeight = centerRatio * cfg.heightRandomM;
        const float height = static_cast<float>(heightSide) *
            std::lerp(minHeight, cfg.heightRandomM, std::abs(heightSample));
        const float lowHeight = heightSide < 0 ? -cfg.heightRandomM : minHeight;
        const float highHeight = heightSide < 0 ? -minHeight : cfg.heightRandomM;
        lastHeightSide_ = heightSide;
        line.spawnDistance = targetDistance(cfg) * (1.0f + sampleSigned() * distanceVariation);

        line.spawnAngle = angle;
        line.spawnHeight = height;
        line.pos = placement(line, cam, cfg, cinematic, entityPos);
        if (count_ != 0) {
            LineInstance& previous = slots_[count_ - 1];
            if (cinematic || cfg.visualStyle != StyleYU7Skyscreen) {
                const float separation = cfg.minLineSpacingM;
                float bestDistance = (line.pos - previous.pos).length();
                if (bestDistance < separation) {
                    const float radius = placementDistance(line, cinematic);
                    const float angleNudge = 2.0f * std::asin(std::min(1.0f, separation / (2.0f * radius)));
                    const float lo = side < 0 ? -spread : minAngle;
                    const float hi = side < 0 ? -minAngle : spread;
                    const std::array alternatives{
                        std::pair{std::clamp(angle - angleNudge, lo, hi), height},
                        std::pair{std::clamp(angle + angleNudge, lo, hi), height},
                        std::pair{angle, std::max(lowHeight, height - separation)},
                        std::pair{angle, std::min(highHeight, height + separation)}
                    };
                    for (const auto& [offset, elevation] : alternatives) {
                        auto alternative = line;
                        alternative.spawnAngle = offset;
                        alternative.spawnHeight = elevation;
                        const Vec3 pos = placement(alternative, cam, cfg, cinematic, entityPos);
                        const float distance = (pos - previous.pos).length();
                        if (distance > bestDistance) {
                            line.pos = pos;
                            line.spawnAngle = offset;
                            line.spawnHeight = elevation;
                            angle = offset;
                            bestDistance = distance;
                        }
                    }
                }
            }
            previous.fading = true;
        }

        constexpr Vec3 up{0, 0, 1};
        const Vec3 cameraNormal = up.cross(cam.right).normalized();
        if (cfg.facingMode == FacingFixedWorld && cfg.followView) {
            line.fixedNormal = cam.forward * -1.0f;
        } else {
            const Vec3 horizontal{facingForward.x, facingForward.y, 0};
            const Vec3 cameraHorizontal{cam.forward.x, cam.forward.y, 0};
            line.fixedNormal = facingForward.valid() && horizontal.length() > 1e-6f
                ? horizontal.normalized() * -1.0f
                : cameraHorizontal.length() > 1e-6f ? cameraHorizontal.normalized() * -1.0f
                                                   : cameraNormal;
        }
        // At a pole the camera's right axis still defines a horizontal heading.
        line.yaw = line.targetYaw = std::atan2(cameraNormal.y, cameraNormal.x);
        if (angle != 0 && cfg.yawTiltDeg > 0) {
            const float tilt = cfg.yawTiltDeg * radiansPerDegree *
                (0.5f + 0.5f * std::abs(angle) / std::max(spread, 1e-3f));
            line.yawTilt = -std::copysign(tilt, angle);
        }
        if (cfg.rollRandomDeg > 0) line.roll = sampleSigned() * cfg.rollRandomDeg * radiansPerDegree;
        updateFacing(line, cam, cfg, entityPos, 1.0f, true, bool(cinematic));
        if (!count_) {
            camera_ = cam;
            cinematic_ = cinematic;
            cameraEpoch_ = cameraEpoch;
            hasCamera_ = cam.pos.valid();
        }
        if (!cfg.followPosition && entityVelocity.valid() && entityVelocity.length() >= cfg.speedDeadzoneMps()) {
            line.vel = entityVelocity * (static_cast<float>(cfg.initSpeedPct) / 100.0f);
        }

        trimSlots(cfg.maxVisibleLines - 1);
        slots_[count_] = line;
        return slots_[count_++];
    }

private:
    void trimSlots(std::size_t limit) {
        while (count_ > limit) {
            std::size_t oldest = 0;
            for (std::size_t i = 1; i < count_; ++i) {
                if (slots_[i].fading && (!slots_[oldest].fading ||
                    slots_[i].fadeAgeSec > slots_[oldest].fadeAgeSec)) {
                    oldest = i;
                }
            }
            for (std::size_t i = oldest + 1; i < count_; ++i) {
                slots_[i - 1] = slots_[i];
            }
            --count_;
        }
    }

    static constexpr float radiansPerDegree = std::numbers::pi_v<float> / 180.0f;
    static constexpr float fullTurn = 2 * std::numbers::pi_v<float>;

    static float placementDistance(const LineInstance& line, const std::optional<CinematicAnchor>& cinematic) {
        return cinematic ? std::clamp(line.spawnDistance * 0.25f, 2.0f, 5.0f) : line.spawnDistance;
    }

    static Vec3 placement(const LineInstance& line, const CameraBasis& cam, const Config& cfg,
                          const std::optional<CinematicAnchor>& cinematic, std::optional<Vec3> entityPos) {
        const Vec3 origin = cinematic ? cinematic->pos : cam.pos;
        const Vec3 forward = cinematic ? cinematic->forward : cam.forward;
        const Vec3 right = cinematic ? forward.cross({0, 0, 1}).normalized() : cam.right;
        const Vec3 ray = forward * std::cos(line.spawnAngle) + right * std::sin(line.spawnAngle);
        Vec3 pos = origin + ray * placementDistance(line, cinematic);
        pos.z += cfg.baseHeightOffsetM + line.spawnHeight;
        // Use the subject's approximate footing when available. The camera-relative
        // estimate retains the legacy floor at the default clearance.
        if (cfg.aboveGround) {
            const float estimatedGround = entityPos && !cinematic ? entityPos->z - 1.0f : origin.z - 4.0f;
            pos.z = std::max(pos.z, estimatedGround + cfg.groundClearanceM);
        }
        return pos;
    }

    static void updateFacing(LineInstance& line, const CameraBasis& cam, const Config& cfg,
                             std::optional<Vec3> entityPos, float blend, bool spawning, bool cinematic) {
        const bool fixed = !cinematic && cfg.facingMode == FacingFixedWorld;
        const bool entity = !cinematic && cfg.facingMode == FacingEntity;
        const Vec3 toCamera = cam.pos - line.pos;
        Vec3 direction = fixed ? line.fixedNormal : toCamera;
        if (entity) {
            if (entityPos && entityPos->valid()) direction = *entityPos - line.pos;
            direction.z = 0;
        }
        const float horizontal = std::hypot(direction.x, direction.y);
        const float distance = direction.length();
        float targetPitch = entity ? 0.0f : line.pitch;
        if (std::isfinite(distance) && distance > 1e-4f) {
            if (horizontal > std::max(1e-4f, distance * 1e-3f)) {
                const float heading = std::atan2(direction.y, direction.x);
                line.targetYaw += std::remainder(heading - line.targetYaw, fullTurn);
            }
            targetPitch = std::atan2(direction.z, horizontal);
        }
        if (spawning) line.initialYaw = line.targetYaw;
        const float yawLimit = cfg.maxYawFollowDeg * radiansPerDegree;
        const auto limitYaw = [&](float yaw) {
            return cinematic || fixed || cfg.maxYawFollowDeg == 180.0f ? yaw
                : std::clamp(yaw, line.initialYaw - yawLimit, line.initialYaw + yawLimit);
        };
        const float pitchLimit = cfg.maxPitchDeg * radiansPerDegree;
        const auto limitPitch = [&](float pitch) {
            return cinematic || fixed ? pitch : std::clamp(pitch, -pitchLimit, pitchLimit);
        };
        line.yaw = limitYaw(std::lerp(line.yaw, limitYaw(line.targetYaw), cinematic || fixed ? 1.0f : blend));
        line.pitch = entity ? 0.0f
            : limitPitch(std::lerp(line.pitch, limitPitch(targetPitch), cinematic || fixed ? 1.0f : blend));

        const float yaw = std::remainder(line.yaw, fullTurn) + line.yawTilt;
        const float cosYaw = std::cos(yaw), sinYaw = std::sin(yaw);
        const float cosPitch = std::max(0.0f, std::cos(line.pitch));
        const float sinPitch = std::sin(line.pitch);
        if (spawning && cfg.facingMode != FacingFixedWorld) {
            line.fixedNormal = {cosPitch * std::cos(line.initialYaw), cosPitch * std::sin(line.initialYaw), sinPitch};
        }
        line.planeNormal = {cosPitch * cosYaw, cosPitch * sinYaw, sinPitch};
        // This is normalize(Z x N) away from the poles, with its limiting axis at a pole.
        const Vec3 right{-sinYaw, cosYaw, 0};
        const Vec3 up = line.planeNormal.cross(right);
        const float cosRoll = std::cos(line.roll), sinRoll = std::sin(line.roll);
        line.planeRight = right * cosRoll + up * sinRoll;
        line.planeUp = up * cosRoll - right * sinRoll;

        // A cosine dead band keeps winding stable regardless of distance to the camera.
        constexpr float sideThreshold = 0.015f;
        const float viewSide = toCamera.normalized().dot(line.planeNormal);
        if (viewSide < -sideThreshold) line.backSide = true;
        else if (viewSide > sideThreshold) line.backSide = false;
        const bool flip = line.backSide && cfg.backsideMode == BacksideFlipReadable;
        if (flip != (line.windingRevision % 2 != 0)) ++line.windingRevision;
    }

    float sampleSigned() {
        // Convert the high 24 bits directly so a seed gives the same samples across libraries.
        return static_cast<float>(rng_() >> 8) * (2.0f / 16777216.0f) - 1.0f;
    }

    std::mt19937 rng_;
    std::array<LineInstance, maxSlots> slots_{};
    std::size_t count_{};
    int lastSide_{};
    int lastHeightSide_{};
    float smoothSpeed_{};
    CameraBasis camera_{};
    std::optional<CinematicAnchor> cinematic_;
    std::uint64_t cameraEpoch_{};
    bool hasCamera_{};
};

} // namespace caption::lyrics3d
