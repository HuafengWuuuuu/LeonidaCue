#pragma once

#include <cmath>
#include <cstdint>

namespace caption::lyrics3d {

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
    const Vec3 up = right.cross(forward);
    const float cosRoll = std::cos(rotRad.y), sinRoll = std::sin(rotRad.y);
    return {pos, forward, right * cosRoll - up * sinRoll, up * cosRoll + right * sinRoll, fovDeg};
}

enum class CameraSource { None, Gameplay, CinematicFinal };

struct CameraCutTracker {
    std::uint64_t observe(CameraSource source, const CameraBasis& camera) {
        constexpr float axisCutCos = 0.9063078f; // cos(25 degrees)
        if (source != source_ ||
            (source != CameraSource::None &&
             ((camera.pos - camera_.pos).length() > 4.0f ||
              camera.forward.dot(camera_.forward) < axisCutCos ||
              camera.up.dot(camera_.up) < axisCutCos ||
              std::abs(camera.fovDeg - camera_.fovDeg) > 10.0f))) {
            ++epoch_;
        }
        source_ = source;
        camera_ = camera;
        return epoch_;
    }

private:
    CameraSource source_ = CameraSource::None;
    CameraBasis camera_{};
    std::uint64_t epoch_{};
};

} // namespace caption::lyrics3d
