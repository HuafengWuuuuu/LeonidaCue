// Match test_level.cpp for the shared inline definitions in live.hpp.
#define LC_TEST
#include "bridge.cpp"
#include "level_adapter.hpp"

namespace level_test {
Panel::Panel():runtime(std::make_unique<lc::Runtime>()){}
Panel::~Panel()=default;
void Panel::controls(bool local,bool down){runtime->controls(local,down);}
bool Panel::visible() const{return runtime->panel;}
bool Panel::hasSession() const{return bool(runtime->session);}
std::span<const lc::level::Settings> Panel::thresholds() const{return runtime->live.thresholds;}
void Panel::select(unsigned index){runtime->live.selected=index;}
void Panel::setLimit(int db,bool toggle,bool reset){runtime->setLimit(db,toggle,reset);}
}
