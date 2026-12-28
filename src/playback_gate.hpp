#pragma once

#include "host.hpp"
#include <optional>

namespace lc {
class PlaybackGate {
public:
    enum class State { waiting, advancing, repeated, suspended, boundary };
    using U = std::uint32_t;

private:
    U frame_{}, timer_{};
    Handle player_{};
    bool sampled_{}, frameAdvanced_{}, timerAdvanced_{};
    unsigned repeats_{};
    State state_{State::waiting};
    std::uint64_t elapsed_{};

public:
    // Unsigned subtraction admits counter wrap without converting a reset
    // to a large interval. A reset starts a fresh playback generation.
    State update(Handle player, U frame, U timer) {
        if (player_.a && player_ != player) reset();
        player_ = player;
        const U frames = frame - frame_;
        const U millis = timer - timer_;
        frame_ = frame;
        timer_ = timer;
        if (!sampled_) {
            sampled_ = true;
            return state_;
        }
        if (frames >= 0x80000000u || millis >= 0x80000000u) {
            elapsed_ = 0;
            repeats_ = 0;
            frameAdvanced_ = timerAdvanced_ = false;
            return state_ = State::boundary;
        }
        elapsed_ += millis;
        frameAdvanced_ |= frames != 0;
        timerAdvanced_ |= millis != 0;
        if (frameAdvanced_ && timerAdvanced_) {
            repeats_ = 0;
            frameAdvanced_ = timerAdvanced_ = false;
            return state_ = State::advancing;
        }
        if (state_ == State::suspended || ++repeats_ >= 2) {
            unavailable();
            return state_;
        }
        return state_ = State::repeated;
    }

    void unavailable() {
        frameAdvanced_ = timerAdvanced_ = false;
        state_ = State::suspended;
    }
    void reset() { *this = {}; }
    bool advancing() const { return state_ == State::advancing; }
    bool holding() const { return state_ == State::repeated || state_ == State::suspended; }
    std::uint64_t elapsed() const { return elapsed_; }
    Handle player() const { return player_; }
};
}
