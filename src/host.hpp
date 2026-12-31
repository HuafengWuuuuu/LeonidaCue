#pragma once
#include <cstdint>
#include <string_view>
#include <vise.h>

namespace lc {
struct Handle {std::uint64_t a{},b{};bool operator==(const Handle&) const=default;};

inline vise_str_view_t sv(std::string_view s){return {s.data(),s.size()};}

// Offline adapters that construct a runtime outside the plugin lifecycle
// provide their fixture API through this compatibility entry point.
const vise_host_api_v1* liveHost() noexcept;

class HostBinding {
    const vise_host_api_v1* api_{};
    bool bound_{};
public:
    HostBinding()=default;
    explicit HostBinding(const vise_host_api_v1* api):api_(api),bound_(true){}
    const vise_host_api_v1* get()const noexcept{return bound_?api_:liveHost();}
    void clear()noexcept{api_=nullptr;bound_=true;}
};
}
