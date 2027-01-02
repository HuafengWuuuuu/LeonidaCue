#pragma once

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

enum FacingMode : int { FacingFixedWorld = 0, FacingEntity = 1, FacingCamera = 2 };
enum BacksideMode : int { BacksideMirror = 0, BacksideFlipReadable = 1, BacksideHide = 2 };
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

struct Config {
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
    float heightRandomM = 4.0f;
    float baseHeightOffsetM = 1.0f;
    int distanceRandomPct = 15;
    bool aboveGround = true;
    bool followPosition = false;
    bool followView = false;
    int facingMode = FacingFixedWorld;
    int backsideMode = BacksideMirror;
    bool vehicleOnly = false;
    int visualStyle = StyleClassic;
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

    bool operator==(const Config&) const = default;

    void clamp() {
        const Config defaults;
        const auto bounded = [](float v, float lo, float hi, float fallback) {
            return std::isnan(v) ? fallback : std::clamp(v, lo, hi);
        };
        initSpeedPct = std::clamp(initSpeedPct, 0, 180);
        speedDecay = bounded(speedDecay, 0.1f, 3.0f, defaults.speedDecay);
        fadeInSec = bounded(fadeInSec, 0.1f, 1.0f, defaults.fadeInSec);
        fadeOutSec = bounded(fadeOutSec, 0.2f, 1.5f, defaults.fadeOutSec);
        baseDistanceM = bounded(baseDistanceM, 8.0f, 50.0f, defaults.baseDistanceM);
        speedExtraDistanceM = bounded(speedExtraDistanceM, 0.0f, 50.0f, defaults.speedExtraDistanceM);
        speedMaxRefMps = bounded(speedMaxRefMps, 10.0f, 100.0f, defaults.speedMaxRefMps);
        spreadDeg = bounded(spreadDeg, 0.0f, 65.0f, defaults.spreadDeg);
        yawTiltDeg = bounded(yawTiltDeg, 0.0f, 60.0f, defaults.yawTiltDeg);
        heightRandomM = bounded(heightRandomM, 0.0f, 10.0f, defaults.heightRandomM);
        baseHeightOffsetM = bounded(baseHeightOffsetM, -4.0f, 10.0f, defaults.baseHeightOffsetM);
        distanceRandomPct = std::clamp(distanceRandomPct, 0, 60);
        facingMode = std::clamp(facingMode, int(FacingFixedWorld), int(FacingCamera));
        backsideMode = std::clamp(backsideMode, int(BacksideMirror), int(BacksideHide));
        visualStyle = supportedVisualStyle(visualStyle);
        yu7Theme = std::clamp(yu7Theme, int(Yu7ThemeAuto), int(Yu7ThemeAmber));
        yu7WingDensity = std::clamp(yu7WingDensity, 0, 12);
        yu7WingSpread = std::clamp(yu7WingSpread, 50, 160);
        yu7BlurStrength = std::clamp(yu7BlurStrength, 0, 160);
        yu7PosX = std::clamp(yu7PosX, 5, 95);
        yu7PosY = std::clamp(yu7PosY, 5, 95);
        yu7CenterScale = std::clamp(yu7CenterScale, 60, 180);
        yu7ZhFont = std::clamp(yu7ZhFont, int(Yu7ZhDefault), int(Yu7ZhWenKai));
        yu7EnFont = std::clamp(yu7EnFont, int(Yu7FontDefault), int(Yu7FontParisienne));
    }
};

struct Vec3 {
    float x{}, y{}, z{};

    constexpr Vec3 operator+(Vec3 rhs) const { return {x + rhs.x, y + rhs.y, z + rhs.z}; }
    constexpr Vec3 operator-(Vec3 rhs) const { return {x - rhs.x, y - rhs.y, z - rhs.z}; }
    constexpr Vec3 operator*(float scale) const { return {x * scale, y * scale, z * scale}; }
    constexpr float dot(Vec3 rhs) const { return x * rhs.x + y * rhs.y + z * rhs.z; }
    constexpr Vec3 cross(Vec3 rhs) const {
        return {y * rhs.z - z * rhs.y, z * rhs.x - x * rhs.z, x * rhs.y - y * rhs.x};
    }
    constexpr bool operator==(const Vec3&) const = default;
    float length() const { return std::hypot(x, y, z); }
    bool valid() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
    Vec3 normalized() const {
        const float magnitude = length();
        return magnitude > 0 && std::isfinite(magnitude)
            ? Vec3{x / magnitude, y / magnitude, z / magnitude} : Vec3{};
    }
};

struct CameraBasis {
    Vec3 pos{};
    Vec3 forward{0, 1, 0};
    Vec3 right{1, 0, 0};
    Vec3 up{0, 0, 1};
    float fovDeg = 60.0f;
};

inline CameraBasis basisFromCamRotRad(Vec3 pos, Vec3 rotRad, float fovDeg) {
    const float sinYaw = std::sin(rotRad.z);
    const float cosYaw = std::cos(rotRad.z);
    const float cosPitch = std::cos(rotRad.x);
    const Vec3 forward{-sinYaw * cosPitch, cosYaw * cosPitch, std::sin(rotRad.x)};
    const Vec3 horizontal = forward.cross({0, 0, 1});
    const Vec3 right = horizontal.length() > 1e-6f
        ? horizontal.normalized() : Vec3{cosYaw, sinYaw, 0};
    return {pos, forward, right, right.cross(forward), fovDeg};
}

inline float smoothstep(float lo, float hi, float value) {
    const float t = std::clamp((value - lo) / (hi - lo), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct LineInstance {
    std::uint64_t token{};
    Vec3 pos{}, vel{};
    Vec3 planeRight{}, planeUp{}, planeNormal{};
    float spawnDistance{};
    float ageSec{};
    float durationSec{};
    bool fading{};
    float fadeAgeSec{};

    float alpha(const Config& cfg) const {
        const float entrance = smoothstep(0, cfg.fadeInSec, ageSec);
        return fading ? entrance * (1.0f - smoothstep(0, cfg.fadeOutSec, fadeAgeSec)) : entrance;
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
    float texH, float userScale, const CameraBasis& cam, const Config& cfg) {
    const bool back = (cam.pos - line.pos).dot(line.planeNormal) < 0.0f;
    if (back && cfg.backsideMode == BacksideHide) return std::nullopt;
    auto quad = quadWorld(line, texW, texH, userScale);
    if (back && cfg.backsideMode == BacksideFlipReadable) {
        std::swap(quad[0], quad[1]);
        std::swap(quad[2], quad[3]);
    }
    return quad;
}

class State {
public:
    static constexpr std::size_t maxSlots = 3;
    static constexpr float speedDeadzone = 0.14f;

    explicit State(std::mt19937::result_type seed = std::mt19937::default_seed) : rng_(seed) {}

    // The caller decides which lyrics to route here based on the config's mode flags.
    std::span<const LineInstance> lines() const { return {slots_.data(), count_}; }
    float smoothSpeed() const { return smoothSpeed_; }

    float targetDistance(const Config& cfg) const {
        return cfg.baseDistanceM + cfg.speedExtraDistanceM * smoothstep(0, cfg.speedMaxRefMps, smoothSpeed_);
    }

    void step(float dt, const CameraBasis& cam, float entitySpeedMps, Vec3, Config cfg,
              Vec3 entityPos = {}) {
        cfg.clamp();
        dt = std::isnan(dt) ? 0.0f : std::clamp(dt, 0.0f, 0.1f);
        const float speed = std::isfinite(entitySpeedMps) && entitySpeedMps >= speedDeadzone
            ? entitySpeedMps : 0.0f;
        // A 0.25 s time constant keeps the filter consistent across frame rates.
        smoothSpeed_ += (speed - smoothSpeed_) * -std::expm1(-4.0f * dt);
        Vec3 translation;
        if (cfg.followPosition && hasCamera_ && cam.pos.valid()) {
            const Vec3 delta = cam.pos - camera_.pos;
            if (delta.length() <= 50.0f) translation = delta;
        }
        const auto rotateWithView = [&](Vec3 vector) {
            return cam.right * vector.dot(camera_.right) + cam.up * vector.dot(camera_.up)
                 + cam.forward * vector.dot(camera_.forward);
        };
        const bool rotates = cfg.followView && hasCamera_ && cam.pos.valid() &&
            (cam.forward != camera_.forward || cam.right != camera_.right || cam.up != camera_.up);
        const float decayFactor = std::exp(-cfg.speedDecay * dt);
        const float displacement = -std::expm1(-cfg.speedDecay * dt) / cfg.speedDecay;

        std::size_t survivors = 0;
        for (std::size_t i = 0; i < count_; ++i) {
            LineInstance& line = slots_[i];
            if (cfg.followPosition) {
                line.pos = line.pos + translation;
                line.vel = {};
            } else {
                line.pos = line.pos + line.vel * displacement;
                line.vel = line.vel * decayFactor;
                if (line.vel.length() < 0.02f) line.vel = {};
            }
            if (rotates) {
                line.pos = cam.pos + rotateWithView(line.pos - cam.pos);
                if (cfg.facingMode == FacingFixedWorld) {
                    line.planeNormal = rotateWithView(line.planeNormal).normalized();
                    line.planeRight = rotateWithView(line.planeRight).normalized();
                    line.planeUp = rotateWithView(line.planeUp).normalized();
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
                updateFacing(line, cam, cfg.facingMode, entityPos);
                slots_[survivors++] = line;
            }
        }
        count_ = survivors;
        camera_ = cam;
        hasCamera_ = cam.pos.valid();
    }

    void finish(std::uint64_t token) {
        for (std::size_t i = 0; i < count_; ++i) {
            if (slots_[i].token == token) {
                slots_[i].fading = true;
            }
        }
    }

    // Starts the outgoing line's fade. The returned reference is valid until the next mutation.
    const LineInstance& spawn(std::uint64_t token, float durationSec, const CameraBasis& cam,
                              Vec3 entityVelocity, Config cfg, Vec3 facingForward = {},
                              Vec3 entityPos = {}) {
        cfg.clamp();
        constexpr float radiansPerDegree = std::numbers::pi_v<float> / 180.0f;
        const float spread = cfg.spreadDeg * radiansPerDegree;
        const float distanceVariation = static_cast<float>(cfg.distanceRandomPct) / 100.0f;
        LineInstance line;
        line.token = token;
        line.durationSec = durationSec;
        const float sample = sampleSigned();
        const int side = spread == 0 ? 0 : lastSide_ ? -lastSide_ : sample < 0 ? -1 : 1;
        const float minAngle = 0.25f * spread;
        float angle = static_cast<float>(side) * std::lerp(minAngle, spread, std::abs(sample));
        lastSide_ = side;
        const float heightSample = sampleSigned();
        const int heightSide = cfg.heightRandomM == 0 ? 0 : lastHeightSide_ ? -lastHeightSide_
                                                        : heightSample < 0 ? -1 : 1;
        const float minHeight = lastHeightSide_ ? 0.25f * cfg.heightRandomM : 0.0f;
        const float height = static_cast<float>(heightSide) *
            std::lerp(minHeight, cfg.heightRandomM, std::abs(heightSample));
        const float lowHeight = heightSide < 0 ? -cfg.heightRandomM : minHeight;
        const float highHeight = heightSide < 0 ? -minHeight : cfg.heightRandomM;
        lastHeightSide_ = heightSide;
        line.spawnDistance = targetDistance(cfg) * (1.0f + sampleSigned() * distanceVariation);

        const auto placement = [&](float offset, float elevation) {
            const Vec3 ray = cam.forward * std::cos(offset) + cam.right * std::sin(offset);
            Vec3 pos = cam.pos + ray * line.spawnDistance;
            pos.z += cfg.baseHeightOffsetM + elevation;
            if (cfg.aboveGround) {
                pos.z = std::max(pos.z, cam.pos.z - 2.0f);
            }
            return pos;
        };
        line.pos = placement(angle, height);
        if (count_ != 0) {
            LineInstance& previous = slots_[count_ - 1];
            if (cfg.visualStyle != StyleYU7Skyscreen) {
                constexpr float separation = 1.2f;
                float bestDistance = (line.pos - previous.pos).length();
                if (bestDistance < separation) {
                    const float angleNudge = separation / line.spawnDistance;
                    const float lo = side < 0 ? -spread : minAngle;
                    const float hi = side < 0 ? -minAngle : spread;
                    const std::array alternatives{
                        std::pair{std::clamp(angle - angleNudge, lo, hi), height},
                        std::pair{std::clamp(angle + angleNudge, lo, hi), height},
                        std::pair{angle, std::max(lowHeight, height - separation)},
                        std::pair{angle, std::min(highHeight, height + separation)}
                    };
                    for (const auto& [offset, elevation] : alternatives) {
                        const Vec3 pos = placement(offset, elevation);
                        const float distance = (pos - previous.pos).length();
                        if (distance > bestDistance) {
                            line.pos = pos;
                            angle = offset;
                            bestDistance = distance;
                        }
                    }
                }
            }
            previous.fading = true;
        }

        Vec3 baseNormal, baseRight;
        if (cfg.facingMode == FacingFixedWorld && cfg.followView) {
            line.planeUp = cam.up;
            baseNormal = cam.forward * -1.0f;
            baseRight = cam.right;
        } else {
            line.planeUp = {0, 0, 1};
            const Vec3 horizontal{facingForward.x, facingForward.y, 0};
            const Vec3 cameraHorizontal{cam.forward.x, cam.forward.y, 0};
            const Vec3 forward = facingForward.valid() && horizontal.length() > 1e-6f
                ? horizontal.normalized()
                : cameraHorizontal.length() > 1e-6f ? cameraHorizontal.normalized()
                                                   : line.planeUp.cross(cam.right).normalized();
            baseNormal = forward * -1.0f;
            baseRight = line.planeUp.cross(baseNormal).normalized();
        }
        line.planeNormal = baseNormal;
        if (cfg.facingMode == FacingFixedWorld && angle != 0 && cfg.yawTiltDeg > 0) {
            const float tilt = cfg.yawTiltDeg * radiansPerDegree *
                (0.5f + 0.5f * std::abs(angle) / std::max(spread, 1e-3f));
            const float inward = -std::copysign(std::sin(tilt), angle);
            line.planeNormal = (baseNormal * std::cos(tilt) + baseRight * inward).normalized();
        }
        line.planeRight = line.planeUp.cross(line.planeNormal).normalized();
        updateFacing(line, cam, cfg.facingMode, entityPos);
        if (!count_) {
            camera_ = cam;
            hasCamera_ = cam.pos.valid();
        }
        if (!cfg.followPosition && entityVelocity.valid() && entityVelocity.length() >= speedDeadzone) {
            line.vel = entityVelocity * (static_cast<float>(cfg.initSpeedPct) / 100.0f);
        }

        if (count_ == maxSlots) {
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
        slots_[count_] = line;
        return slots_[count_++];
    }

private:
    static void updateFacing(LineInstance& line, const CameraBasis& cam, int mode, Vec3 entityPos) {
        if (mode == FacingEntity) {
            const Vec3 target = entityPos.valid() && entityPos != Vec3{} ? entityPos : cam.pos;
            const Vec3 toTarget{target.x - line.pos.x, target.y - line.pos.y, 0};
            if (toTarget.length() > 1e-4f) {
                line.planeUp = {0, 0, 1};
                line.planeNormal = toTarget.normalized();
                line.planeRight = line.planeUp.cross(line.planeNormal).normalized();
            }
        } else if (mode == FacingCamera) {
            const Vec3 toCam = cam.pos - line.pos;
            const Vec3 normal = toCam.length() > 1e-4f ? toCam.normalized() : cam.forward * -1.0f;
            const Vec3 right = cam.up.cross(normal);
            line.planeNormal = normal;
            line.planeRight = (right.length() > 1e-4f ? right : cam.right).normalized();
            line.planeUp = normal.cross(line.planeRight).normalized();
        }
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
    bool hasCamera_{};
};

} // namespace caption::lyrics3d
