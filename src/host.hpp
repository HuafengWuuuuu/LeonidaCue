#pragma once
#include <cstdint>
#include <vise.h>

namespace lc {
struct Handle {std::uint64_t a{},b{};bool operator==(const Handle&) const=default;};

const vise_host_api_v1* liveHost() noexcept;
}
