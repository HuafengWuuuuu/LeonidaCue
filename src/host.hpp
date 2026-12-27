#pragma once
#include <cstdint>
#include <vise.h>

namespace lc {
struct Handle {std::uint64_t a{},b{};bool operator==(const Handle&) const=default;};

// Borrowed by the runtime on the script thread. Pinning plugin code keeps
// late callbacks safe to reject, but does not extend the host table lifetime.
const vise_host_api_v1* liveHost() noexcept;
}
