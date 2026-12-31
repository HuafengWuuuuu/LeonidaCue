#pragma once
#include "observer.hpp"
#include <atomic>

namespace lc::live_hooks {
// Roll back initialization until the first trampoline is published. From
// that point MinHook allocations stay with the pinned image across reloads,
// because a detour can still be forwarding after its observation gate closes.
class MinHookStartup {
    bool rollback_{};
public:
    MinHookStartup()=default;
    MinHookStartup(const MinHookStartup&)=delete;
    MinHookStartup& operator=(const MinHookStartup&)=delete;
    ~MinHookStartup(){if(rollback_)MH_Uninitialize();}

    bool initialize(){return rollback_=MH_Initialize()==MH_OK;}
    void retain()noexcept{rollback_=false;}
};

template<class Function>
struct Hook {
    RetainedObserver observer;
    std::atomic<Function> original{};

    bool create(void* address,Function detour){
        void* trampoline{};
        if(MH_CreateHook(address,reinterpret_cast<void*>(detour),&trampoline)!=MH_OK)return false;
        original.store(reinterpret_cast<Function>(trampoline),std::memory_order_release);
        observer.address=address;
        observer.stopped=true;
        return true;
    }
};
}
