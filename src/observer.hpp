#pragma once
#include <MinHook.h>

namespace lc {
// Shutdown leaves the pinned callback and trampoline alive for in-flight calls.
// Only the plugin lifecycle thread touches this state. Callers validate the
// original target again before resuming a successfully stopped observer.
struct RetainedObserver {
    void* address{};
    bool stopped{};
    void stop(){
        if(address&&!stopped)stopped=MH_DisableHook(address)==MH_OK;
    }
    bool resume(void* verified){
        if(!stopped||verified!=address||MH_EnableHook(address)!=MH_OK)return false;
        stopped=false;
        return true;
    }
};
}
