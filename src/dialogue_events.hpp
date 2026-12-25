#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "cue.hpp"

namespace dialogue {

// Output code can report decisions and query diagnostic capabilities through
// this view. It cannot change the trace clock, file or subscription.
class Events {
public:
    explicit Events(cue::Trace& trace) : trace_(trace) {}

    uint64_t now() const { return trace_.now; }
    bool logging() const { return trace_.f != nullptr; }
    bool watchingScreen() const { return trace_.tap != nullptr; }
    bool requestsReceipt() const { return logging() || watchingScreen(); }

    void emit(const char* name, const cue::Choice& line = {}, uint32_t id = 0, uint64_t value = 0) const {
        trace_.event(name,line,id,value);
    }

    void screen(const cue::Choice& line, uint32_t id) const {
        if(trace_.tap)trace_.tap->push("screen",line,id,0);
    }

private:
    cue::Trace& trace_;
};

} // namespace dialogue
