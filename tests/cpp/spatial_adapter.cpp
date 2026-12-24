// Match test_spatial.cpp for the shared inline definitions in live.hpp.
#define LC_TEST
#include "bridge.cpp"
#include "spatial_adapter.hpp"

void spatial_test::setHost(const vise_host_api_v1* host) noexcept {
    lc::host=host;
}
