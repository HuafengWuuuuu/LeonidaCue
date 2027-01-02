#pragma once
#include "cue.hpp"
#include "level.hpp"
#include "ped_position.hpp"
#include "receiver.hpp"

namespace lc::live_hooks {
inline U startMixer(P image,cue::Trace& trace,const vise_host_api_v1* api){
    const auto status=level::start(image,api);
    if(!status)trace.event("ped_position_init",{},0,pedpos::start(image,api));
    return status;
}

inline U startReceiver(P image,const vise_host_api_v1* api){return receiver::start(image,api);}

inline void stop(bool detachHost=true){
    pedpos::stop(detachHost);
    receiver::stop(detachHost);
    level::stop(detachHost);
}
}
