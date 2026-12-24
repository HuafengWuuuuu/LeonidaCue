#pragma once
#include <memory>
#include <span>

namespace lc {
struct Runtime;
namespace level {struct Settings;}
}

namespace level_test {
class Panel {
    std::unique_ptr<lc::Runtime> runtime;
public:
    Panel();
    ~Panel();
    void controls(bool local,bool down);
    bool visible() const;
    bool hasSession() const;
    std::span<const lc::level::Settings> thresholds() const;
    void select(unsigned index);
    void setLimit(int db,bool toggle=false,bool reset=false);
};
}
