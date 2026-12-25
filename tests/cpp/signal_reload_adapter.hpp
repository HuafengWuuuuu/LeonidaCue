#pragma once
#if !defined(LC_RELOAD_PROBE) || !defined(LC_TEST)
#error Signal reload tests require LC_RELOAD_PROBE and LC_TEST in both probe translation units
#endif
#include "live.hpp"

namespace reload_test {
bool active() noexcept;
bool testMode() noexcept;
lc::Live& live() noexcept;
bool ready();
lc::U status() noexcept;
}
