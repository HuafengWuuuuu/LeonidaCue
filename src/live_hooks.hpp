#pragma once
#include "cue.hpp"
#include "level.hpp"
#include "ped_position.hpp"
#include "receiver.hpp"

namespace lc::live_hooks {
inline U startMixer(P image,cue::Trace& trace){
    const auto status=level::start(image);
    if(!status)trace.event("ped_position_init",{},0,pedpos::start(image));
    return status;
}

inline U startReceiver(P image){return receiver::start(image);}

inline void stop(){
    // Each observer closes observations before disabling its retained detour.
    // The borrowed VISE table can be cleared once the script tick exits.
    pedpos::stop();
    receiver::stop();
    level::stop();
}
}
