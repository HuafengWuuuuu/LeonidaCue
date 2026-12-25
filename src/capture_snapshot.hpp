#pragma once
#include <cstdint>
#include <optional>

namespace capture {
// The encoded pool handle includes the slot and its reuse stamp. A zero
// handle is valid; absence is represented by an empty optional.
class LocationSnapshot {
public:
    constexpr LocationSnapshot(std::uint64_t observedMs,std::uint32_t entityHandle,
                               std::uint32_t distanceCm) noexcept
        : observedMs_(observedMs),entityHandle_(entityHandle),distanceCm_(distanceCm){}
    constexpr auto observedMs()const noexcept{return observedMs_;}
    constexpr auto entityHandle()const noexcept{return entityHandle_;}
    constexpr auto entityGeneration()const noexcept{return entityHandle_>>17;}
    // UINT32_MAX means the distance was unavailable.
    constexpr auto distanceCm()const noexcept{return distanceCm_;}
    bool operator==(const LocationSnapshot&)const=default;
private:
    std::uint64_t observedMs_;
    std::uint32_t entityHandle_,distanceCm_;
};

// The token is the existing cue playback instance. The session generation
// qualifies it within a loaded image. Location has its own observation time.
class ObservationSnapshot {
public:
    constexpr ObservationSnapshot() noexcept=default;
    constexpr ObservationSnapshot(std::uint64_t observedMs,std::uint64_t token,
                                  std::uint64_t generation,
                                  std::optional<LocationSnapshot> location={}) noexcept
        : observedMs_(observedMs),token_(token),generation_(generation),location_(location){}
    constexpr auto observedMs()const noexcept{return observedMs_;}
    constexpr auto token()const noexcept{return token_;}
    constexpr auto generation()const noexcept{return generation_;}
    constexpr auto location()const noexcept{return location_;}
    bool operator==(const ObservationSnapshot&)const=default;
private:
    std::uint64_t observedMs_{},token_{},generation_{};
    std::optional<LocationSnapshot> location_;
};
}
