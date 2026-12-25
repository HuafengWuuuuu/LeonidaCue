#define LC_TEST
#include "bridge.cpp"
#include "signal_reload_adapter.hpp"

// Resolve the current image's runtime on each call, including after shutdown.
namespace reload_test {
bool active() noexcept {return lc::rt!=nullptr;}
bool testMode() noexcept {return lc::rt->testMode;}
lc::Live& live() noexcept {return lc::rt->live;}
bool ready(){return lc::rt->bootstrap.ready();}
lc::U status() noexcept {return lc::rt->bootstrap.status;}
}
