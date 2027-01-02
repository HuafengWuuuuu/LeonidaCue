#include "../../src/lyrics3d_state.hpp"
#include "../../src/lyrics3d_placement.hpp"
#include "../../src/lyrics3d_warp.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numbers>
#include <vector>

namespace lyrics3d_words_tests {
void run();
}

namespace lyrics3d_tests {

using namespace caption::lyrics3d;
using caption::lyrics3d::State;

constexpr float pi = std::numbers::pi_v<float>;
constexpr CameraBasis camera{};

bool withinTolerance(float a, float b, float tolerance = 1e-5f) {
    return std::abs(a - b) <= tolerance;
}

Config centered() {
    Config cfg;
    cfg.spreadDeg = 0;
    cfg.heightRandomM = 0;
    cfg.baseHeightOffsetM = 0;
    cfg.distanceRandomPct = 0;
    return cfg;
}

void configurationAndBasis() {
    Config cfg;
    assert(!cfg.enabled && cfg.carRadioOnly && cfg.fallbackOutsideCar && cfg.aboveGround);
    assert(!cfg.followPosition && !cfg.followView);
    assert(cfg.initSpeedPct == 120 && cfg.speedDecay == .3f && cfg.fadeInSec == .35f && cfg.fadeOutSec == .5f);
    assert(cfg.baseDistanceM == 20 && cfg.speedExtraDistanceM == 15 && cfg.speedMaxRefMps == 55);
    assert(cfg.spreadDeg == 24 && cfg.yawTiltDeg == 30 && cfg.heightRandomM == 4 && cfg.baseHeightOffsetM == 1 &&
           cfg.distanceRandomPct == 15);
    cfg.initSpeedPct = -1;
    assert(cfg.maxPitchDeg == 22 && cfg.maxYawFollowDeg == 90 && cfg.rollRandomDeg == 0);
    cfg.maxPitchDeg = 61;
    cfg.maxYawFollowDeg = 181;
    cfg.rollRandomDeg = 31;
    cfg.speedDecay = 4;
    cfg.fadeInSec = -1;
    cfg.fadeOutSec = 2;
    cfg.baseDistanceM = std::numeric_limits<float>::quiet_NaN();
    cfg.speedExtraDistanceM = -1;
    cfg.speedMaxRefMps = 101;
    cfg.spreadDeg = 70;
    cfg.yawTiltDeg = 61;
    cfg.heightRandomM = 11;
    cfg.baseHeightOffsetM = -5;
    cfg.distanceRandomPct = 61;
    cfg.clamp();
    assert(cfg.initSpeedPct == 0 && cfg.speedDecay == 3 && cfg.fadeInSec == 0.1f && cfg.fadeOutSec == 1.5f);
    assert(cfg.baseDistanceM == 20 && cfg.speedExtraDistanceM == 0 && cfg.speedMaxRefMps == 100);
    assert(cfg.spreadDeg == 65 && cfg.yawTiltDeg == 60 && cfg.heightRandomM == 10 &&
           cfg.baseHeightOffsetM == -4 && cfg.distanceRandomPct == 60);
    cfg.speedDecay = -1;
    assert(cfg.maxPitchDeg == 60 && cfg.maxYawFollowDeg == 180 && cfg.rollRandomDeg == 30);
    cfg.maxPitchDeg = -1;
    cfg.maxYawFollowDeg = std::numeric_limits<float>::quiet_NaN();
    cfg.rollRandomDeg = -1;
    cfg.yawTiltDeg = -1;
    cfg.baseDistanceM = 7;
    cfg.speedExtraDistanceM = 51;
    cfg.baseHeightOffsetM = 11;
    cfg.heightRandomM = -1;
    cfg.clamp();
    assert(cfg.yawTiltDeg == 0 && cfg.speedDecay == .1f && cfg.baseDistanceM == 8 &&
           cfg.speedExtraDistanceM == 50 && cfg.baseHeightOffsetM == 10 && cfg.heightRandomM == 0);
    cfg.baseDistanceM = 51;
    assert(cfg.maxPitchDeg == 0 && cfg.maxYawFollowDeg == 90 && cfg.rollRandomDeg == 0);
    cfg.initSpeedPct = 181;
    cfg.clamp();
    assert(cfg.baseDistanceM == 50 && cfg.initSpeedPct == 180);

    const auto turned = basisFromCamRotRad({1, 2, 3}, {pi / 6, 1, pi / 2}, 75);
    assert((turned.pos == Vec3{1, 2, 3}) && turned.fovDeg == 75);
    assert(withinTolerance(turned.forward.x, -std::sqrt(0.75f)) && withinTolerance(turned.forward.z, 0.5f));
    for (float pitch : {0.4f, pi / 2, -pi / 2}) {
        const auto cam = basisFromCamRotRad({}, {pitch, 0, 0.7f}, 60);
        assert(cam.forward.valid() && cam.right.valid() && cam.up.valid());
        assert(withinTolerance(cam.forward.length(), 1) && withinTolerance(cam.right.length(), 1) && withinTolerance(cam.up.length(), 1));
        assert(withinTolerance(cam.forward.dot(cam.right), 0) && withinTolerance(cam.forward.dot(cam.up), 0));
        assert(withinTolerance(cam.right.dot(cam.up), 0));
    }
}

float distanceAt(float speed) {
    const Config cfg = centered();
    State state;
    for (int i = 0; i < 100; ++i) {
        state.step(0.1f, camera, speed, {0, speed, 0}, cfg);
    }
    return state.spawn(1, 0, camera, {0, speed, 0}, cfg).spawnDistance;
}

void speedAndCoast() {
    const Config cfg = centered();
    assert(distanceAt(0) == cfg.baseDistanceM && distanceAt(0.139f) == distanceAt(0));
    assert(distanceAt(12) > distanceAt(0) && distanceAt(12) < distanceAt(55));
    assert(withinTolerance(distanceAt(90), cfg.baseDistanceM + cfg.speedExtraDistanceM));

    State filtered;
    filtered.step(10, camera, 50, {}, cfg);
    assert(withinTolerance(filtered.smoothSpeed(), 50.0f * (1.0f - std::exp(-0.4f))));
    const float accelerating = filtered.smoothSpeed();
    filtered.step(-1, camera, 50, {}, cfg);
    assert(filtered.smoothSpeed() == accelerating);
    filtered.step(0.1f, camera, 0, {}, cfg);
    assert(filtered.smoothSpeed() > 0 && filtered.smoothSpeed() < accelerating);
    assert(filtered.spawn(1, 0, camera, {0.139f, 0, 0}, cfg).vel == Vec3{});

    State sixty, oneTwenty;
    const Vec3 vehicle{20, -10, 2};
    const auto start = sixty.spawn(1, 0, camera, vehicle, cfg);
    assert(start.vel == vehicle * 1.2f);
    oneTwenty.spawn(1, 0, camera, vehicle, cfg);
    for (int i = 0; i < 60; ++i) {
        sixty.step(1.0f / 60, camera, 40, {0, 40, 0}, cfg);
        oneTwenty.step(1.0f / 120, camera, 40, {0, 40, 0}, cfg);
        oneTwenty.step(1.0f / 120, camera, 40, {0, 40, 0}, cfg);
    }
    const auto& line = sixty.lines().front();
    const float decay = std::exp(-cfg.speedDecay);
    assert((line.vel - start.vel * decay).length() < 3e-5f);
    assert((line.pos - (start.pos + start.vel * ((1 - decay) / cfg.speedDecay))).length() < 3e-5f);
    assert((line.pos - oneTwenty.lines().front().pos).length() < 3e-5f);
    assert((line.vel - oneTwenty.lines().front().vel).length() < start.vel.length() * 3e-6f);
    for (int i = 0; i < 250; ++i) {
        sixty.step(0.1f, camera, 40, {0, 40, 0}, cfg);
    }
    assert(line.vel == Vec3{});
    const Vec3 stopped = line.pos;
    sixty.step(0.1f, camera, 40, {0, 40, 0}, cfg);
    assert(line.pos == stopped);
}

void followModes() {
    constexpr float dt = 0.1f;
    const auto turned = basisFromCamRotRad({3, 6, 2}, {0, 0, pi/2}, 60);
    const auto quarterTurn = [](Vec3 v){return Vec3{-v.y,v.x,v.z};};
    for (bool followPosition : {false,true}) for (bool followView : {false,true}) {
        Config cfg = centered();
        cfg.followPosition = followPosition;
        cfg.followView = followView;
        State state;
        const auto start = state.spawn(1, 0, camera, {0, 5, 0}, cfg);
        state.finish(1);
        state.step(dt, turned, 60, {2, 60, 1}, cfg);
        const auto line = state.lines().front();
        const auto shift = followPosition ? turned.pos :
            start.vel * ((1-std::exp(-cfg.speedDecay*dt))/cfg.speedDecay);
        const auto expected = followView ? turned.pos + quarterTurn(start.pos + shift - turned.pos) : start.pos + shift;
        assert((line.pos - expected).length() < 1e-5f && line.fading);
        assert((line.planeNormal - (followView?quarterTurn(start.planeNormal):start.planeNormal)).length() < 1e-5f);
        assert((line.planeRight - (followView?quarterTurn(start.planeRight):start.planeRight)).length() < 1e-5f);
        assert((line.planeUp - (followView?quarterTurn(start.planeUp):start.planeUp)).length() < 1e-5f);
        if (followPosition) {
            assert(line.vel == Vec3{});
            auto moved = turned;
            moved.pos = moved.pos + Vec3{6, 0, 0};
            state.step(dt, moved, 80, {80, 0, 0}, cfg);
            assert((state.lines().front().pos - moved.pos - (line.pos - turned.pos)).length() < 1e-5f);
            moved.pos = moved.pos + Vec3{51, 0, 0};
            const auto beforeTeleport = state.lines().front().pos;
            state.step(dt, moved, 0, {}, cfg);
            assert(state.lines().front().pos == beforeTeleport);
        } else {
            assert((line.vel - start.vel * std::exp(-cfg.speedDecay*dt)).length() < 1e-5f);
        }
    }
}

void lockedPoseAndQuads() {
    Config cfg = centered();
    cfg.baseDistanceM = 10;
    State state;
    const auto start = state.spawn(1, 0, camera, {}, cfg);
    const auto turned = basisFromCamRotRad({3, 22, 1}, {-0.5f, 0, pi}, 55);
    state.step(0.1f, turned, 60, {80, -20, 1}, cfg);
    const auto& line = state.lines().front();
    assert(line.pos == start.pos && line.planeUp == start.planeUp);
    assert(line.planeNormal == start.planeNormal && line.planeRight == start.planeRight);
    assert((line.planeNormal - Vec3{0, -1, 0}).length() < 1e-6f);
    assert((line.planeRight - camera.right).length() < 1e-6f && line.planeUp == camera.up);
    const auto [tl, tr, br, bl] = quadWorld(line, 300, 100, 1);
    assert((tr - tl).dot(camera.right) > 0 && (bl - tl).dot(camera.up) < 0);
    assert((tl + br) * 0.5f == line.pos);
    assert(withinTolerance((tr - tl).length() / (bl - tl).length(), 3));
    assert(withinTolerance((bl - tl).length(), 0.703125f));
    const auto scaled = quadWorld(line, 300, 100, 2);
    assert(withinTolerance((scaled[1] - scaled[0]).length(), (tr - tl).length() * 2));
    auto distantLine = line;
    distantLine.spawnDistance = 20;
    distantLine.pos.y += 10;
    const auto farther = quadWorld(distantLine, 300, 100, 1);
    assert(withinTolerance((farther[1] - farther[0]).length(), (tr - tl).length()));
    assert(withinTolerance((farther[3] - farther[0]).length(), (bl - tl).length()));
    assert(quadWorld(line, 300, 0, 1)[0] == line.pos);

    const auto pitched = basisFromCamRotRad({}, {.5f, 0, 0}, 60);
    auto facing = state.spawn(2, 0, pitched, {}, cfg, {3, 4, 8});
    assert((facing.planeNormal - Vec3{-.6f, -.8f, 0}).length() < 1e-6f);
    assert((facing.planeRight - Vec3{.8f, -.6f, 0}).length() < 1e-6f);
    assert((facing.planeUp == Vec3{0, 0, 1}));
    const auto fallback = state.spawn(3, 0, pitched, {}, cfg, {0, 0, 1});
    assert(fallback.planeNormal == start.planeNormal && fallback.planeUp == start.planeUp);
}

void assertBasis(const LineInstance& line) {
    for (const auto axis : {line.planeRight, line.planeUp, line.planeNormal}) {
        assert(axis.valid() && withinTolerance(axis.length(), 1, 1e-6f));
    }
    assert(withinTolerance(line.planeRight.dot(line.planeUp), 0, 1e-6f));
    assert(withinTolerance(line.planeRight.dot(line.planeNormal), 0, 1e-6f));
    assert(withinTolerance(line.planeUp.dot(line.planeNormal), 0, 1e-6f));
    assert((line.planeRight.cross(line.planeUp) - line.planeNormal).length() < 1e-6f);
}

void followViewBasis() {
    Config cfg = centered();
    cfg.followView = true;
    cfg.rollRandomDeg = 24;
    for (float spread : {0.f, 55.f}) {
        cfg.spreadDeg = spread;
        State state, reference;
        const auto initial = basisFromCamRotRad({}, {.3f, 0, .2f}, 60);
        const auto start = state.spawn(1, 0, initial, {}, cfg, {1, 0, 0});
        const auto expected = reference.spawn(1, 0, initial, {}, cfg, {0, 1, 0});
        assert(start.planeNormal == expected.planeNormal && start.planeRight == expected.planeRight);
        if (spread == 0) {
            assert((start.planeNormal + initial.forward).length() < 1e-6f);
        } else {
            const auto side = (start.pos - initial.pos).dot(initial.right);
            assert(side * start.planeNormal.dot(initial.right) < 0);
        }
        const auto local = [](const CameraBasis& cam, Vec3 v) {
            return Vec3{v.dot(cam.right), v.dot(cam.up), v.dot(cam.forward)};
        };
        for (const Vec3 rotation : {Vec3{.8f, 0, .2f}, Vec3{-.5f, 0, .2f},
                                    Vec3{-.5f, 0, 1.f}, Vec3{-.5f, 0, -1.f}, Vec3{pi/2, 0, -1.f}}) {
            const auto cam = basisFromCamRotRad({}, rotation, 60);
            state.step(.1f, cam, 0, {}, cfg);
            const auto& line = state.lines().front();
            assertBasis(line);
            assert((line.fixedNormal + cam.forward).length() < 1e-5f);
            assert(withinTolerance(line.planeNormal.z, -cam.forward.z));
            const auto right = Vec3{-std::sin(line.yaw + start.yawTilt), std::cos(line.yaw + start.yawTilt), 0};
            assert(withinTolerance(right.dot(line.planeRight), std::cos(start.roll)));
            assert(withinTolerance(right.dot(line.planeUp), -std::sin(start.roll)));
            assert((local(cam, line.pos) - local(initial, start.pos)).length() < 1e-5f);
        }
    }
}

void targetFacingModes() {
    for (auto mode : {FacingFixedWorld, FacingEntity, FacingCamera}) {
        Config cfg = centered();
        cfg.facingMode = mode;
        cfg.spreadDeg = 45;
        cfg.yawTiltDeg = 28;
        cfg.rollRandomDeg = 30;
        State state(417), replica(417);
        bool positive = false, negative = false;
        for (std::uint64_t i = 1; i <= 64; ++i) {
            const auto spawned = state.spawn(i, 0, camera, {}, cfg, {}, Vec3{0, 0, 30});
            const auto& copy = replica.spawn(i, 0, camera, {}, cfg, {}, Vec3{0, 0, 30});
            assert(spawned.roll == copy.roll && std::abs(spawned.roll) <= pi / 6);
            positive |= spawned.roll > 0;
            negative |= spawned.roll < 0;
            const float angle = std::atan2(spawned.pos.x, spawned.pos.y);
            const float expectedTilt = -std::copysign(28 * pi / 180 *
                (.5f + .5f * std::abs(angle) / (pi / 4)), angle);
            assert(withinTolerance(spawned.yawTilt, expectedTilt));
            const float initialHeading = mode == FacingFixedWorld ? -pi / 2
                : std::atan2(-spawned.pos.y, -spawned.pos.x);
            assert(withinTolerance(std::remainder(spawned.yaw - initialHeading, 2*pi), 0));

            const auto check = [&](const LineInstance& line) {
                assertBasis(line);
                assert(line.yawTilt == spawned.yawTilt && line.roll == spawned.roll);
                const float heading = line.yaw + expectedTilt;
                const Vec3 expectedNormal{std::cos(line.pitch)*std::cos(heading),
                    std::cos(line.pitch)*std::sin(heading), std::sin(line.pitch)};
                const auto right = Vec3{0, 0, 1}.cross(expectedNormal).normalized();
                const auto up = expectedNormal.cross(right);
                assert((line.planeNormal - expectedNormal).length() < 1e-6f);
                assert((line.planeRight - right * std::cos(line.roll) - up * std::sin(line.roll)).length() < 1e-6f);
                assert((line.planeUp - up * std::cos(line.roll) + right * std::sin(line.roll)).length() < 1e-6f);
            };
            check(spawned);
            auto moved = camera;
            moved.pos = spawned.pos + Vec3{10, -4, 12};
            state.step(.02f, moved, 0, {}, cfg, moved.pos);
            replica.step(.02f, moved, 0, {}, cfg, moved.pos);
            const auto& updated = state.lines().back();
            if (mode != FacingFixedWorld) assert(updated.yaw != spawned.yaw);
            if (mode == FacingEntity) assert(updated.pitch == 0);
            check(updated);
        }
        assert(positive && negative);
        cfg.rollRandomDeg = 0;
        const auto zero = state.spawn(65, 0, camera, {}, cfg);
        assert(zero.roll == 0 && zero.planeRight.z == 0);
    }
}

void facingLimits() {
    Config cfg = centered();
    cfg.facingMode = FacingCamera;
    State state;
    const auto start = state.spawn(1, 0, camera, {}, cfg);
    auto moved = camera;
    moved.pos = start.pos + Vec3{0, 10, 100};
    state.step(.016f, moved, 0, {}, cfg);
    const auto first = state.lines().front().planeNormal;
    assert(first.dot(start.planeNormal) > .9f && first.z > 0);
    for (int i = 0; i < 100; ++i) state.step(.016f, moved, 0, {}, cfg);
    const auto settled = state.lines().front().planeNormal;
    assert(withinTolerance(settled.z, std::sin(22 * pi / 180)));
    assert(withinTolerance(settled.y, 0));
}

void facingSingularities() {
    for (auto mode : {FacingEntity, FacingCamera}) {
        Config cfg = centered();
        cfg.facingMode = mode;
        cfg.maxYawFollowDeg = 20;
        cfg.maxPitchDeg = 12;
        State state;
        auto cam = basisFromCamRotRad({}, {0, 0, pi/2}, 60);
        const auto line = state.spawn(1, 0, cam, {}, cfg, {}, cam.pos);
        const auto aim = [&](Vec3 direction) -> const LineInstance& {
            cam.pos = line.pos + direction;
            state.step(.1f, cam, 0, {}, cfg, cam.pos);
            const auto& pose = state.lines().front();
            assertBasis(pose);
            assert(std::abs(pose.pitch) <= cfg.maxPitchDeg * pi / 180 + 1e-6f);
            return pose;
        };
        const auto turn = [&](float degrees) {
            const float angle = degrees * pi / 180;
            return aim({5*std::cos(angle), 5*std::sin(angle), 0}).yaw;
        };
        turn(90);
        const auto nearSeam = turn(179);
        const auto pastSeam = turn(-179);
        assert(pastSeam >= nearSeam);
        assert(state.lines().front().targetYaw > pi);
        for (int i = 0; i < 20; ++i) turn(-170);
        assert(withinTolerance(state.lines().front().yaw, cfg.maxYawFollowDeg * pi / 180));

        cfg.maxYawFollowDeg = 180;
        for (int i = 0; i < 24; ++i) turn(-170);
        assert(withinTolerance(state.lines().front().yaw, 190 * pi / 180));
        const float heading = state.lines().front().targetYaw;
        for (float z : {100.f, -100.f, 0.f}) {
            for (int i = 0; i < 20; ++i) {
                const auto& pose = aim({mode == FacingCamera && z != 0 ? .002f : 0.f, 0, z});
                assert(pose.targetYaw == heading);
            }
            if (mode == FacingCamera && z != 0) {
                assert(withinTolerance(state.lines().front().pitch, std::copysign(12 * pi / 180, z)));
            }
        }
    }

    // The world origin is a valid entity target, even when the camera has moved.
    Config cfg = centered();
    cfg.facingMode = FacingEntity;
    State entity;
    const auto start = entity.spawn(1, 0, camera, {}, cfg, {}, Vec3{});
    auto moved = camera;
    moved.pos = {20, 20, 0};
    entity.step(.1f, moved, 0, {}, cfg, Vec3{});
    assert(entity.lines().front().planeNormal == start.planeNormal);
    entity.step(.1f, moved, 0, {}, cfg);
    assert(entity.lines().front().planeNormal.x > start.planeNormal.x);
}

void backsideModes() {
    Config cfg = centered();
    State state;
    const auto line = state.spawn(1, 0, camera, {}, cfg);
    const auto front = quadWorld(line, 300, 100, 1);
    const std::array flipped{front[1], front[0], front[3], front[2]};
    const auto view = [&](float cosine) {
        auto cam = camera;
        cam.pos = line.pos + line.planeRight + line.planeNormal * cosine;
        state.step(.016f, cam, 0, {}, cfg);
        return visibleQuadWorld(state.lines().front(), 300, 100, 1, cfg);
    };
    assert(view(-.1f) == front);
    cfg.backsideMode = BacksideFlipReadable;
    assert(view(-.1f) == flipped);
    assert(state.lines().front().windingRevision == 1);
    for (float nearEdge : {-.01f, .01f, -.01f, .01f}) {
        assert(view(nearEdge) == flipped);
        assert(state.lines().front().windingRevision == 1);
    }
    assert(view(.1f) == front);
    assert(view(-.01f) == front);
    assert(state.lines().front().windingRevision == 2);
    cfg.backsideMode = BacksideHide;
    assert(!view(-.1f));
    assert(!view(.01f));
    assert(view(.1f) == front);
}

void randomizedPlacement() {
    Config cfg;
    cfg.aboveGround = false;
    const auto cam = basisFromCamRotRad({10, 20, 30}, {0, 0, 1.3f}, 65);
    State state(417), replica(417);
    float previousAngle = 0, previousHeight = 0;
    for (std::uint64_t i = 0; i < 100; ++i) {
        const auto& line = state.spawn(i, 0, cam, {}, cfg);
        assert(line.pos == replica.spawn(i, 0, cam, {}, cfg).pos);
        const Vec3 offset = line.pos - cam.pos;
        const float angle = std::atan2(offset.dot(cam.right), offset.dot(cam.forward)) * 180.0f / pi;
        const float height = offset.z - cfg.baseHeightOffsetM;
        assert(std::abs(angle) <= cfg.spreadDeg + 1e-5f && std::abs(height) <= cfg.heightRandomM + 1e-5f);
        assert(line.spawnDistance >= 17.f && line.spawnDistance <= 23.f);
        assert(withinTolerance(std::hypot(offset.x, offset.y), line.spawnDistance));
        assert(std::abs(angle) >= cfg.spreadDeg * .25f - 1e-5f);
        if (i) {
            assert(angle * previousAngle < 0);
            assert(height * previousHeight < 0 && std::abs(height) >= cfg.heightRandomM * .25f - 1e-5f);
        }
        const float inward = line.planeNormal.dot(cam.right);
        const float tilt = cfg.yawTiltDeg * pi / 180 * (.5f + .5f * std::abs(angle) / cfg.spreadDeg);
        assert(inward * angle < 0 && withinTolerance(std::abs(inward), std::sin(tilt)));
        assert(withinTolerance(line.planeNormal.length(), 1) && withinTolerance(line.planeRight.length(), 1));
        assert((line.planeUp - Vec3{0, 0, 1}).length() < 1e-6f);
        assertBasis(line);
        previousAngle = angle;
        previousHeight = height;
    }

    const auto downward = basisFromCamRotRad({0, 0, 4}, {-pi / 2, 0, 0}, 60);
    State ground;
    cfg = centered();
    assert(ground.spawn(1, 0, downward, {}, cfg).pos.z == downward.pos.z - 2.0f);
    assert(ground.lines().front().planeRight.valid() && withinTolerance(ground.lines().front().planeRight.length(), 1));
    cfg.aboveGround = false;
    assert(ground.spawn(2, 0, downward, {}, cfg).pos.z < downward.pos.z - 2.0f);

    cfg = centered();
    cfg.heightRandomM = 4.f;
    cfg.baseHeightOffsetM = 1.f;
    State staggered(417);
    float previousZ = staggered.spawn(1, 0, camera, {}, cfg).pos.z;
    bool reachedLowerHalf = false;
    for (std::uint64_t token = 2; token <= 20; ++token) {
        const float z = staggered.spawn(token, 0, camera, {}, cfg).pos.z;
        assert(z >= -2.f);
        assert((z - 1.f) * (previousZ - 1.f) < 0);
        reachedLowerHalf |= z < -.5f;
        previousZ = z;
    }
    assert(reachedLowerHalf);

    State previous(13), fresh(13);
    cfg = centered();
    cfg.spreadDeg = 16;
    const Vec3 initial = previous.spawn(1, 0, camera, {}, cfg).pos;
    fresh.spawn(1, 0, camera, {}, cfg);
    fresh.finish(1);
    for (int i = 0; i < 6; ++i) {
        fresh.step(0.1f, camera, 0, {}, cfg);
    }
    assert(fresh.lines().empty());
    cfg.heightRandomM = 2;
    cfg.aboveGround = false;
    const Vec3 afterFade = fresh.spawn(2, 0, camera, {}, cfg).pos;
    assert(afterFade.x * initial.x < 0);
    CameraBasis moved = camera;
    moved.pos = initial - afterFade;
    const auto adjusted = previous.spawn(2, 0, moved, {}, cfg);
    assert((adjusted.pos.x - moved.pos.x) * initial.x < 0);
    assert((adjusted.pos - initial).length() >= 1.2f - 1e-5f);
}

void fadeAndCapacity() {
    Config cfg = centered();
    cfg.fadeInSec = 0.4f;
    cfg.fadeOutSec = 0.5f;
    State state;
    state.spawn(1, 0.25f, camera, {}, cfg);
    assert(state.lines().front().alpha(cfg) == 0);
    state.step(0.1f, camera, 0, {}, cfg);
    state.step(0.1f, camera, 0, {}, cfg);
    assert(withinTolerance(state.lines().front().alpha(cfg), 0.5f) && !state.lines().front().fading);
    state.step(0.1f, camera, 0, {}, cfg);
    assert(state.lines().front().fading && withinTolerance(state.lines().front().fadeAgeSec, 0.05f));
    for (int i = 0; i < 4; ++i) {
        state.step(0.1f, camera, 0, {}, cfg);
    }
    assert(state.lines().front().alpha(cfg) < 0.03f);
    state.step(0.1f, camera, 0, {}, cfg);
    assert(state.lines().empty());

    for (std::uint64_t token = 1; token <= 5; ++token) {
        state.spawn(token, 0, camera, {}, cfg);
        assert(state.lines().size() == std::min<std::size_t>(token, cfg.maxVisibleLines));
    }
    assert(state.lines()[0].token == 3 && state.lines()[0].fading);
    assert(state.lines()[1].token == 4 && state.lines()[1].fading);
    assert(state.lines()[2].token == 5 && !state.lines()[2].fading);
    state.finish(5);
    assert(state.lines()[2].fading);
    state.step(0.1f, camera, 0, {}, cfg);
    state.finish(5);
    assert(withinTolerance(state.lines()[2].fadeAgeSec, 0.1f));

    cfg.maxVisibleLines = 100;
    for (std::uint64_t token = 6; token <= 15; ++token) state.spawn(token, 0, camera, {}, cfg);
    assert(State::maxSlots == 6 && state.lines().size() == State::maxSlots);
    assert(state.lines().front().token == 10 && state.lines().back().token == 15);
    cfg.maxVisibleLines = 1;
    state.step(0, camera, 0, {}, cfg);
    assert(state.lines().size() == 1 && state.lines().front().token == 15);
}

void firstRasterPlacement() {
    Config cfg = centered();
    State state;
    const Vec3 center{0,10,0};
    const Vec3 initial = state.spawn(1,0,camera,{},cfg).pos;
    const PlacementProjection projection{camera,1200,600};
    const auto protect = projection.protection(center,false,true);
    const auto original = projection.quad(quadWorld(state.lines().front(),140,40,1));
    assert(protect && withinTolerance(clippedQuadArea(original,*protect),clippedQuadArea(original)));

    placeFirstLyrics3D(state,0,projection,cfg,center,false,true,0,40,1,false);
    assert(!state.lines().front().placementLocked && state.lines().front().pos==initial);
    placeFirstLyrics3D(state,0,projection,cfg,center,false,true,140,40,1,false);
    const auto accepted = state.lines().front();
    assert(accepted.placementLocked && accepted.pos!=initial);
    const auto placed = projection.quad(quadWorld(accepted,140,40,1));
    assert(clippedQuadArea(placed,*protect)<0.2f*clippedQuadArea(placed));
    assert(clippedQuadArea(placed,*protect)<0.2f*protect->area());

    const Vec3 movedSubject = accepted.pos*0.5f;
    state.step(0.1f,camera,0,{},cfg,movedSubject);
    placeFirstLyrics3D(state,0,projection,cfg,movedSubject,true,true,140,40,1,false);
    assert(state.lines().front().pos==accepted.pos && state.lines().front().spawnAngle==accepted.spawnAngle);

    State failed;
    failed.spawn(2,0,camera,{},cfg);
    const auto reverse = basisFromCamRotRad({}, {0,0,pi},60);
    placeFirstLyrics3D(failed,0,{reverse,1200,600},cfg,std::nullopt,false,true,140,40,1,false);
    assert(failed.lines().front().placementLocked && failed.lines().front().pos==initial);
    assert(projection.quad(quadWorld(failed.lines().front(),140,40,1)).valid);

    for (const bool drawn : {false,true}) {
        State unchanged;
        cfg.avoidEntityOverlap = drawn;
        unchanged.spawn(3,0,camera,{},cfg);
        placeFirstLyrics3D(unchanged,0,projection,cfg,center,false,true,140,40,1,drawn);
        assert(unchanged.lines().front().placementLocked && unchanged.lines().front().pos==initial);
    }

    assert(!projection.protection(std::nullopt,false,false));
    assert(projection.protection(std::nullopt,false,true));
    assert(projection.protection(center,true,true)->area()>protect->area());
    const ScreenQuad diamond{{0,-1},{1,0},{0,1},{-1,0},true};
    assert(clippedQuadArea(diamond)==2 && clippedQuadArea(diamond,PlacementRect{0,0,1,1})==0.5f);
}

void spaceTuning() {
    auto cfg = centered();
    cfg.speedFilterMs = 1000;
    cfg.speedDeadzoneTenths = 5.0f;
    State filtered;
    filtered.step(0.1f,camera,0.49f,{},cfg);
    assert(filtered.smoothSpeed()==0);
    filtered.step(0.1f,camera,10,{},cfg);
    assert(withinTolerance(filtered.smoothSpeed(),10*(1-std::exp(-0.1f))));
    assert(filtered.spawn(1,0,camera,{0.49f,0,0},cfg).vel==Vec3{});

    cfg.maxVisibleDistanceM = 80.0f;
    cfg.farFadeStartPct = 50;
    LineInstance line;
    line.pos = {0,40,0};
    assert(line.distanceAlpha(camera,cfg)==1);
    line.pos.y = 60;
    assert(line.distanceAlpha(camera,cfg)==0.5f);
    line.pos.y = 80;
    assert(line.distanceAlpha(camera,cfg)==0);

    cfg.groundClearanceM = 4.0f;
    cfg.baseHeightOffsetM = -4.0f;
    State ground;
    assert(ground.spawn(1,0,camera,{},cfg,{},Vec3{0,10,1}).pos.z==4.0f);

    cfg = centered();
    cfg.spreadDeg = 40;
    cfg.heightRandomM = 4;
    State avoidCenter, unrestricted;
    const auto noCenter = avoidCenter.spawn(1,0,camera,{},cfg);
    cfg.centerAvoidRatioPct = 0;
    const auto withCenter = unrestricted.spawn(1,0,camera,{},cfg);
    assert(std::abs(withCenter.spawnAngle)<std::abs(noCenter.spawnAngle));
    assert(std::abs(withCenter.spawnHeight)<std::abs(noCenter.spawnHeight));

    line.planeRight = {1,0,0};
    line.planeUp = {0,0,1};
    cfg.transitionStyle = TransitionScale;
    assert(line.animatedPose(cfg).planeRight.length()<1);
    cfg.transitionStyle = TransitionDrift;
    assert(line.animatedPose(cfg).pos.z<line.pos.z);
    line.ageSec = cfg.fadeInSec;
    assert(line.animatedPose(cfg).pos==line.pos);
    line.fading = true;
    line.fadeAgeSec = cfg.fadeOutSec*0.5f;
    assert(line.animatedPose(cfg).pos.z>line.pos.z);

    line.pos = {100,20,0};
    const PlacementProjection projection{camera,1200,600};
    const auto world = quadWorld(line,140,40,1);
    assert(!projection.quad(world).valid);
    const auto onScreen = projection.quad(world,true);
    assert(onScreen.valid && clippedQuadArea(onScreen,projection.viewport())==clippedQuadArea(onScreen));
}

using Color = std::array<std::uint8_t, 4>;
constexpr Color red{255, 0, 0, 255}, green{0, 255, 0, 255};
constexpr Color blue{0, 0, 255, 255}, white{255, 255, 255, 255}, clear{};
constexpr int side = 8;

WarpSource prepareSource(std::span<const std::uint8_t> rgba, int w, int h) {
    WarpSource source;
    source.prepare(rgba, w, h);
    return source;
}

WarpSource markers(int width = side) {
    std::vector<std::uint8_t> source;
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < width; ++x) {
            const Color& color = y < side / 2 ? (x < width / 2 ? red : green)
                                             : (x < width / 2 ? blue : white);
            source.insert(source.end(), color.begin(), color.end());
        }
    }
    return prepareSource(source, width, side);
}

Color pixelAt(const std::vector<std::uint8_t>& pixels, const WarpOutput& output, int x, int y) {
    assert(x >= 0 && x < output.texW && y >= 0 && y < output.texH);
    const std::size_t i = (static_cast<std::size_t>(y) * output.canvasW + x) * 4;
    return {pixels[i], pixels[i + 1], pixels[i + 2], pixels[i + 3]};
}

Color referenceSample(std::span<const std::uint8_t> rgba, int w, int h, double u, double v) {
    constexpr double edgeTolerance = 1e-12;
    if (u < -edgeTolerance || u > 1 + edgeTolerance || v < -edgeTolerance || v > 1 + edgeTolerance)
        return {};
    const double x = std::clamp(u, 0.0, 1.0) * w - 0.5;
    const double y = std::clamp(v, 0.0, 1.0) * h - 0.5;
    const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
    std::array<double, 4> channels{};
    for (int dy = 0; dy <= 1; ++dy) for (int dx = 0; dx <= 1; ++dx) {
        const int sx = ix + dx, sy = iy + dy;
        if (sx < 0 || sx >= w || sy < 0 || sy >= h) continue;
        const auto* px = rgba.data() + (static_cast<std::size_t>(sy) * w + sx) * 4;
        const double weight = (1 - std::abs(x - sx)) * (1 - std::abs(y - sy)) * px[3];
        for (int c = 0; c < 3; ++c) channels[c] += weight * px[c];
        channels[3] += weight;
    }
    const auto rounded = [](double x) { return static_cast<std::uint8_t>(x + 0.5000000001); };
    const auto alpha = rounded(channels[3]);
    if (!alpha) return {};
    return {rounded(channels[0] / channels[3]), rounded(channels[1] / channels[3]),
            rounded(channels[2] / channels[3]), alpha};
}

void referenceSampling() {
    constexpr int w = 113, h = 31;
    std::vector<std::uint8_t> rgba(w * h * 4);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        auto* px = rgba.data() + (y * w + x) * 4;
        px[0] = static_cast<std::uint8_t>((x * 19 + y * 31) % 256);
        px[1] = static_cast<std::uint8_t>((x * 13 + y * 19) % 256);
        px[2] = static_cast<std::uint8_t>((x * 11 + y * 37) % 256);
        px[3] = static_cast<std::uint8_t>((x / 5 + y / 3) % 3 ? (x * 7 + y * 11) % 256 : 0);
    }
    const auto source = prepareSource(rgba, w, h);
    const ScreenQuad skew{{31.25f, 29.75f}, {931.5f, 5.25f}, {1029.125f, 241.25f}, {83.5f, 198.5f}, true};
    const std::array quads{
        skew,
        ScreenQuad{skew.tr, skew.tl, skew.bl, skew.br, true},
        ScreenQuad{{-63.f, -26.f}, {1067.f, 28.f}, {920.f, 277.f}, {47.f, 175.f}, true},
        ScreenQuad{{0, 0}, {w, 0}, {w, h}, {0, h}, true},
        ScreenQuad{{12, 12.5f}, {52, 12.5f}, {62, 32.5f}, {2, 32.5f}, true}
    };
    int maxError = 0;
    for (const auto& quad : quads) {
        WarpCache cache;
        std::vector<std::uint8_t> pixels;
        const auto out = cache.warp(source, 1, quad, 1024, 256, pixels, 1024, 128, 64);
        assert(!out.empty && out.canvasW % 128 == 0 && out.canvasH % 64 == 0);
        const auto [tl, tr, br, bl, valid] = quad;
        // Solve the projective equations in screen coordinates for each pixel.
        const double sx = tr.x - br.x, sy = tr.y - br.y;
        const double tx = bl.x - br.x, ty = bl.y - br.y;
        const double dx = double(tl.x) - tr.x + br.x - bl.x;
        const double dy = double(tl.y) - tr.y + br.y - bl.y;
        const double det = sx * ty - sy * tx;
        const double g = (dx * ty - dy * tx) / det, k = (sx * dy - sy * dx) / det;
        for (int row = 0; row < out.texH; ++row) for (int col = 0; col < out.texW; ++col) {
            const double x = out.drawX + (col + 0.5) * out.drawW / out.texW;
            const double y = out.drawY + (row + 0.5) * out.drawH / out.texH;
            const double a = tr.x - tl.x + (tr.x - x) * g, b = bl.x - tl.x + (bl.x - x) * k;
            const double c = tr.y - tl.y + (tr.y - y) * g, d = bl.y - tl.y + (bl.y - y) * k;
            const double u = ((x - tl.x) * d - (y - tl.y) * b) / (a * d - c * b);
            const double v = ((y - tl.y) * a - (x - tl.x) * c) / (a * d - c * b);
            const auto expected = referenceSample(rgba, w, h, u, v);
            const auto actual = pixelAt(pixels, out, col, row);
            for (std::size_t channel = 0; channel < actual.size(); ++channel)
                maxError = std::max(maxError, std::abs(int(actual[channel]) - expected[channel]));
        }
    }
    std::cout << "3D warp reference maximum channel error: " << maxError << std::endl;
    assert(maxError <= 1);
}

void perspectiveAndBackFace() {
    const auto source = markers();
    std::vector<std::uint8_t> pixels;
    WarpCache cache;
    const ScreenQuad front{{30, 10}, {90, 10}, {110, 90}, {10, 90}, true};
    const auto out = cache.warp(source, 1, front, 120, 100, pixels);
    assert(!out.empty && !out.reused && out.texW == 100 && out.texH == 80);
    assert(out.drawX == 10 && out.drawY == 10 && out.drawW == 100 && out.drawH == 80);
    // The upper quarter maps to y=23.33 and the lower quarter to y=61.43.
    assert(pixelAt(pixels, out, 33, 13) == red && pixelAt(pixels, out, 66, 13) == green);
    assert(pixelAt(pixels, out, 29, 51) == blue && pixelAt(pixels, out, 70, 51) == white);
    for (int y = 0; y < out.texH; ++y) {
        const float border = 20.0f - (static_cast<float>(y) + 0.5f) / 4.0f;
        for (int x = 0; x < out.texW; ++x) {
            const float center = static_cast<float>(x) + 0.5f;
            if (center < border || center > 100.0f - border) {
                assert(pixelAt(pixels, out, x, y) == clear);
            }
        }
    }
    const auto frontPixels = pixels;
    const ScreenQuad back{front.tr, front.tl, front.bl, front.br, true};
    const auto mirror = cache.warp(source, 1, back, 120, 100, pixels);
    assert(!mirror.empty && !mirror.reused && mirror.texW == out.texW && mirror.texH == out.texH);
    for (int y = 0; y < out.texH; ++y) {
        for (int x = 0; x < out.texW; ++x) {
            const auto mirrored = pixelAt(pixels, mirror, x, y);
            const auto expected = pixelAt(frontPixels, out, out.texW - 1 - x, y);
            for (std::size_t c = 0; c < mirrored.size(); ++c)
                assert(std::abs(int(mirrored[c]) - expected[c]) <= 1);
        }
    }

    // A skewed quad exercises both projective coefficients. These locations are
    // the forward projections of the centers of the four source quadrants.
    const ScreenQuad skew{{20, 10}, {100, 20}, {134, 93}, {8, 106}, true};
    const auto skewed = cache.warp(source, 1, skew, 150, 120, pixels);
    assert(!skewed.empty);
    assert(pixelAt(pixels, skewed, 34, 18) == red);
    assert(pixelAt(pixels, skewed, 78, 21) == green);
    assert(pixelAt(pixels, skewed, 37, 60) == blue);
    assert(pixelAt(pixels, skewed, 92, 57) == white);
}

void clippingAndSampling() {
    const auto source = markers();
    std::vector<std::uint8_t> pixels;
    WarpCache cache;
    const ScreenQuad huge{{-1300, -1000}, {3000, -1000}, {3000, 2900}, {-1300, 2900}, true};
    const auto large = cache.warp(source, 1, huge, 2500, 1200, pixels, 5000);
    assert(!large.empty && large.drawX == 0 && large.drawY == 0 && large.drawW == 2500 && large.drawH == 1200);
    assert(large.texW == 1024 && large.texH == 492 && pixels.size() == 1024u * 492u * 4u);
    const auto limited = cache.warp(source, 1, huge, 2500, 1200, pixels);
    assert(limited.texW == 1024 && limited.texH == 492);

    const ScreenQuad square{{0, 0}, {4, 0}, {4, 4}, {0, 4}, true};
    const std::array<std::uint8_t, 8> alphaPixels{255, 0, 0, 255, 0, 255, 0, 0};
    const auto alphaSource = prepareSource(alphaPixels, 2, 1);
    const auto blended = cache.warp(alphaSource, 2, square, 6, 6, pixels);
    assert((pixelAt(pixels, blended, 1, 1) == Color{255, 0, 0, 167}));
    assert(pixelAt(pixels, blended, 3, 1) == clear);
    const ScreenQuad cropped{{-2, 0}, {2, 0}, {2, 4}, {-2, 4}, true};
    const auto clipped = cache.warp(alphaSource, 2, cropped, 6, 6, pixels);
    assert(clipped.drawX == 0 && clipped.drawW == 2);
    assert((pixelAt(pixels, clipped, 0, 1) == Color{255, 0, 0, 56}));

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const std::array<ScreenQuad, 9> invalid{{
        {},
        {{nan, 0}, {4, 0}, {4, 4}, {0, 4}, true},
        {{1, 1}, {2, 2}, {3, 3}, {4, 4}, true},
        {{0, 5}, {4, 5}, {8, 5}, {12, 5}, true},
        {{5, 0}, {5, 4}, {5, 8}, {5, 12}, true},
        {{0, 0}, {2, 0}, {2, 1}, {0, 1}, true},
        {{0, 0}, {4, 0}, {4, 4}, {4, 4}, true},
        {{0, 0}, {4, 4}, {4, 0}, {0, 4}, true},
        {{-6, 0}, {-4, 0}, {-4, 4}, {-6, 4}, true}
    }};
    for (const auto& quad : invalid) {
        assert(cache.warp(source, 1, quad, 16, 16, pixels).empty && pixels.empty());
    }
    // The whole quad has sufficient area, but the three corners near the origin
    // make the projective solve singular to within its normalized tolerance.
    const ScreenQuad nearSingular{{1000, 1000}, {0, 1}, {0, 0}, {1e-14f, 0}, true};
    assert(cache.warp(source, 1, nearSingular, 16, 16, pixels).empty && pixels.empty());
    assert(cache.warp(prepareSource(alphaPixels, 2, 2), 2, square, 6, 6, pixels).empty);
}

void cacheInvalidation() {
    const auto source = markers();
    const auto smaller = markers(4);
    std::vector<std::uint8_t> pixels, replacement;
    WarpCache cache;
    const ScreenQuad quad{{10, 10}, {30, 10}, {30, 30}, {10, 30}, true};
    const auto render = [&](const ScreenQuad& target, std::uint64_t version = 1, int vw = 100,
                            int limit = 512, int width = side) {
        return cache.warp(width == side ? source : smaller, version, target, vw, 100, pixels, limit);
    };
    assert(!render(quad).reused);
    const auto original = pixels;
    auto moved = quad;
    moved.tl.x += 0.09f;
    assert(render(moved).reused && pixels == original);
    moved.tl.y += 0.25f;
    assert(!render(moved).reused);
    assert(render(moved).reused);
    assert(!render(moved, 2).reused);
    assert(!render(moved, 2, 20).reused);
    assert(!render(moved, 2, 20, 16).reused);
    assert(!render(moved, 2, 20, 16, 4).reused);
    assert(!cache.warp(smaller, 2, moved, 20, 100, replacement, 16).reused);
    assert(render({}, 2, 20, 16, 4).empty);
    assert(!render(moved, 2, 20, 16, 4).reused);
}

void translationReuse() {
    const auto source = markers();
    std::vector<std::uint8_t> pixels;
    WarpCache cache;
    const ScreenQuad quad{{10, 12}, {34, 10}, {32, 30}, {12, 28}, true};
    const auto render = [&](const ScreenQuad& target) {
        return cache.warp(source, 1, target, 100, 100, pixels);
    };
    const auto first = render(quad);
    const auto original = pixels;
    for (float dx : {12.5f, -5.25f, 0.f}) {
        auto moved = quad;
        for (auto* corner : {&moved.tl, &moved.tr, &moved.br, &moved.bl}) {
            corner->x += dx;
            corner->y += 8.25f;
        }
        const auto translated = render(moved);
        assert(translated.reused && translated.drawX == first.drawX + dx &&
               translated.drawY == first.drawY + 8.25f);
        assert(translated.texW == first.texW && translated.texH == first.texH && pixels == original);
    }
    const auto scaled = [&](float scale) {
        auto target = quad;
        for (auto* corner : {&target.tl, &target.tr, &target.br, &target.bl}) {
            corner->x = corner->x * scale + 9;
            corner->y = corner->y * scale + 11;
        }
        return target;
    };
    for (float ratio : {0.9f, 1.1f}) {
        const auto zoom = render(scaled(ratio));
        assert(zoom.reused && pixels == original);
        assert(withinTolerance(zoom.drawX, first.drawX * ratio + 9) && withinTolerance(zoom.drawY, first.drawY * ratio + 11));
        assert(withinTolerance(zoom.drawW, first.drawW * ratio) && withinTolerance(zoom.drawH, first.drawH * ratio));
    }
    auto deformed = quad;
    deformed.tr.x += .125f;
    assert(render(deformed).reused);
    deformed.tr.x += .125f;
    assert(!render(deformed).reused); // The last rasterized shape stays the reference.
    assert(!render(scaled(1.25f)).reused);
    assert(!render(scaled(.75f)).reused);

    ScreenQuad crossing = quad;
    crossing.tl.x = 0.03125f;
    assert(!render(crossing).reused);
    crossing.tl.x = -0.03125f;
    assert(!render(crossing).reused);
    crossing.tl.x = 0.03125f;
    assert(!render(crossing).reused);
}

void cameraCuts() {
    using enum CameraSource;
    const CameraBasis original{};
    CameraCutTracker cuts;
    assert(cuts.observe(None, original) == 0);
    assert(cuts.observe(Gameplay, original) == 1);
    assert(cuts.observe(Gameplay, {.pos = {4, 0, 0}, .fovDeg = 70}) == 1);
    const CameraBasis jump{.pos = {8.01f, 0, 0}, .fovDeg = 70};
    assert(cuts.observe(Gameplay, jump) == 2);
    auto turn = basisFromCamRotRad(jump.pos, {0, 0, .5f}, 70);
    assert(cuts.observe(Gameplay, turn) == 3);
    turn = basisFromCamRotRad(jump.pos, {0, .5f, .5f}, 70);
    assert(cuts.observe(Gameplay, turn) == 4);
    turn.fovDeg = 81;
    assert(cuts.observe(Gameplay, turn) == 5);
    assert(cuts.observe(CinematicFinal, turn) == 6);
    assert(cuts.observe(CinematicFinal, turn) == 6);
    assert(cuts.observe(None, {}) == 7);
    assert(cuts.observe(Gameplay, original) == 8);

    Config cfg{.spreadDeg = 0, .heightRandomM = 0, .baseHeightOffsetM = 0,
               .distanceRandomPct = 0, .followPosition = true, .followView = true};
    State state;
    state.step(.10f, original, 0, {}, cfg, std::nullopt, 1);
    const auto line = state.spawn(1, 3, original, {}, cfg);
    state.step(.10f, turn, 0, {}, cfg, std::nullopt, 2);
    const auto& current = state.lines().front();
    assert(state.cameraEpoch() == 2 && current.pos == line.pos && current.planeNormal == line.planeNormal);
    assert(current.ageSec == .10f && current.durationSec == 3.f && !current.fading);
    assert(state.smoothSpeed() == 0);

    cfg.followPosition = false;
    for (bool fade : {false, true}) {
        cfg.cinematicCutFade = fade;
        State world;
        world.step(.10f, original, 0, {}, cfg, std::nullopt, 1);
        const auto outgoing = world.spawn(1, 3, original, {3, 0, 0}, cfg);
        const auto active = world.spawn(2, 3, original, {}, cfg);
        world.step(.10f, turn, 0, {}, cfg, std::nullopt, 2);
        assert(world.lines()[0].fading && world.lines()[0].fadeAgeSec == .10f);
        assert(world.lines()[0].detached && (world.lines()[0].pos == outgoing.pos) == fade);
        assert((world.lines()[0].vel == Vec3{}) == fade);
        assert(world.lines()[1].pos == active.pos && !world.lines()[1].fading);
        for(int frame = 0; frame < 5; ++frame)
            world.step(.10f, turn, 0, {}, cfg, std::nullopt, 2);
        assert(world.lines().size() == 1 && world.lines()[0].token == 2);
    }
}

void cinematicPlacement() {
    const CinematicAnchor anchor{{70, 80, 20}, {0, 1, 0}};
    const CameraBasis cam{.pos = {67, 63, 22}};
    const Config cfg{.spreadDeg = 24, .maxPitchDeg = 0, .maxYawFollowDeg = 0,
                     .rollRandomDeg = 20, .heightRandomM = 0, .baseHeightOffsetM = 0,
                     .distanceRandomPct = 0, .followView = true, .facingMode = FacingEntity,
                     .backsideMode = BacksideHide};
    State world;
    const auto line = world.spawn(1, 3, cam, {}, cfg, anchor.forward, anchor.pos, anchor, 1);
    assert(std::abs((line.pos - anchor.pos).length() - 5) < 1e-4f);
    assert(line.yawTilt != 0 && line.roll != 0);
    assert(!line.backSide && line.planeNormal.dot((cam.pos - line.pos).normalized()) > .85f);
    const CameraBasis reverse{.pos = {72, 96, 25}};
    world.step(.10f, reverse, 0, {}, cfg, anchor.pos, 2, anchor);
    const auto& current = world.lines().front();
    assert(current.pos == line.pos && current.yawTilt == line.yawTilt && current.roll == line.roll);
    assert(!current.backSide && current.planeNormal.dot((reverse.pos - current.pos).normalized()) > .85f);
    assert(current.ageSec == .10f && !current.fading);
}

void run() {
    translationReuse();
    configurationAndBasis();
    cameraCuts();
    cinematicPlacement();
    speedAndCoast();
    followModes();
    lockedPoseAndQuads();
    followViewBasis();
    targetFacingModes();
    facingLimits();
    facingSingularities();
    backsideModes();
    randomizedPlacement();
    fadeAndCapacity();
    firstRasterPlacement();
    spaceTuning();
    perspectiveAndBackFace();
    clippingAndSampling();
    cacheInvalidation();
    referenceSampling();
    lyrics3d_words_tests::run();
    std::cout << "lyrics3d tests passed\n";
}

} // namespace lyrics3d_tests

#include "test_lyrics3d_words.cpp"

#ifndef LC_LAYOUT_LYRICS3D_TESTS
int main() { lyrics3d_tests::run(); }
#endif
