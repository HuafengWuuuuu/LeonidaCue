#pragma once
#include "observer.hpp"
#include <atomic>
#include <cstddef>
#include <vise.h>
#include <windows.h>

namespace lc::live_hooks {
inline bool hostHooksAvailable(const vise_host_api_v1* api){
    constexpr auto prefix=offsetof(vise_host_api_v1,unregister_hook)+sizeof(void*);
    if(!api||api->size<prefix||api->abi_minor<6||!api->register_hook||!api->unregister_hook)return false;
    if(!api->query_capability)return true;
    int32_t available{};
    return api->query_capability(api->ctx,{"hooks",5},&available)==VISE_OK&&available!=0;
}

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

    bool initialize(){
        const auto status=MH_Initialize();
        rollback_=status==MH_OK;
        return rollback_||status==MH_ERROR_ALREADY_INITIALIZED;
    }
    void retain()noexcept{rollback_=false;}
};

enum class HookStart {Started, ResumeFailed, PinFailed, InitFailed, CreateFailed,
                      EnableFailed, SignatureMismatch, HostFailed};

inline unsigned positionStartStatus(HookStart status){
    switch(status){
    case HookStart::Started:return 0;
    case HookStart::ResumeFailed:return 1;
    case HookStart::SignatureMismatch:return 2;
    case HookStart::EnableFailed:return 4;
    default:return 3;
    }
}

template<class Function>
struct Hook {
    std::atomic<Function> original{};

    Function forward()const noexcept{
        const auto retained=original.load(std::memory_order_acquire);
        return retained?retained:reinterpret_cast<Function>(firstHostOriginal);
    }

    template<std::size_t N>
    HookStart start(void* address,uint64_t rva,Function detour,const uint8_t (&expected)[N],
                    const vise_host_api_v1* api){
        static_assert(N>0&&N<=VISE_HOOK_MAX_EXPECTED_BYTES);
        if(host||(target&&address!=target)||(observer.address&&!observer.stopped))
            return HookStart::ResumeFailed;
        if(!pinned&&!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                                      reinterpret_cast<LPCWSTR>(detour),&pinned))
            return HookStart::PinFailed;
        if(hostHooksAvailable(api)){
            void* trampoline{};
            // VISE writes the first trampoline before any call can enter the
            // detour. Later registrations leave that storage untouched.
            void** output=original.load(std::memory_order_acquire)?&trampoline:&firstHostOriginal;
            const vise_hook_desc_v1 desc{sizeof(desc),0,rva,reinterpret_cast<void*>(detour),
                                         output,expected,N,0};
            vise_handle_t handle{};
            const auto status=api->register_hook(api->ctx,&desc,&handle);
            if(status==VISE_OK){
                target=address;
                original.store(reinterpret_cast<Function>(*output),std::memory_order_release);
                host=api;
                hostHandle=handle;
                return HookStart::Started;
            }
            if(status==VISE_ERR_NOT_FOUND)return HookStart::SignatureMismatch;
            if(status!=VISE_ERR_NOT_SUPPORTED&&status!=VISE_ERR_UNAVAILABLE)return HookStart::HostFailed;
        }
        if(observer.address){
            original.store(minHookOriginal,std::memory_order_release);
            return observer.resume(address)?HookStart::Started:HookStart::ResumeFailed;
        }
        MinHookStartup startup;
        if(!startup.initialize())return HookStart::InitFailed;
        if(!create(address,detour))return HookStart::CreateFailed;
        target=address;
        startup.retain();
        return observer.resume(address)?HookStart::Started:HookStart::EnableFailed;
    }

    void stop(bool detachHost=true){
        if(host){
            const auto* api=host;
            const auto handle=hostHandle;
            host=nullptr;
            hostHandle={};
            // An unavailable detach can leave the detour live until VISE
            // cleans up. Its trampoline and this module stay valid.
            if(detachHost)lastUnregister_=api->unregister_hook(api->ctx,handle);
        }else observer.stop();
    }

    vise_status_t lastUnregister()const noexcept{return lastUnregister_;}

private:
    void* firstHostOriginal{};
    void* target{};
    HMODULE pinned{};
    RetainedObserver observer;
    Function minHookOriginal{};
    const vise_host_api_v1* host{};
    vise_handle_t hostHandle{};
    vise_status_t lastUnregister_=VISE_OK;

    bool create(void* address,Function detour){
        void* trampoline{};
        if(MH_CreateHook(address,reinterpret_cast<void*>(detour),&trampoline)!=MH_OK)return false;
        minHookOriginal=reinterpret_cast<Function>(trampoline);
        original.store(minHookOriginal,std::memory_order_release);
        observer.address=address;
        observer.stopped=true;
        return true;
    }
};
}
