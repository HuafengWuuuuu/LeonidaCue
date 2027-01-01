#include <windows.h>
#include <vise.h>
#include <cassert>
#include <cstdio>
#include <string_view>

// Load the packaged ASI against a separately compiled host ABI without launching a game.
int wmain(int argc,wchar_t** argv){
    assert(argc==2||argc==3);
    const bool timeout=argc==3&&std::wstring_view(argv[2])==L"timeout";
    _set_error_mode(_OUT_TO_STDERR);
    assert(!GetModuleHandleW(L"dwrite.dll"));
    auto dll=LoadLibraryW(argv[1]);assert(dll);
    assert(!GetModuleHandleW(L"dwrite.dll"));
    auto init=(vise_plugin_entry_fn)GetProcAddress(dll,"vise_plugin_init");
    auto shutdown=(vise_plugin_shutdown_fn)GetProcAddress(dll,"vise_plugin_shutdown");
    assert(init && shutdown);
    static vise_tick_fn tick;
    static void* tickUser;
    static bool failUnregister,stopFromTick,stopWhileRegistering;
    static vise_plugin_shutdown_fn stop;
    static const vise_host_api_v1* api;
    static int queries,keyRegistrations;
    vise_host_api_v1 host{};
    stop=shutdown;
    api=&host;
    host.size=sizeof host;host.abi_major=VISE_ABI_MAJOR;host.abi_minor=VISE_ABI_MINOR;
    host.register_tick=[](void*,vise_tick_fn fn,void* user,vise_handle_t* token){
        assert(user);tick=fn;tickUser=user;*token={42,1};
        if(stopWhileRegistering){
            stop(api);
        }
        tick(tickUser,0.016);
        assert(!queries);
        return VISE_OK;
    };
    host.register_key=[](void*,vise_key_fn,void*,vise_handle_t* token){
        ++keyRegistrations;*token={43,1};return VISE_OK;
    };
    host.unregister_key=[](void*,vise_handle_t token){
        assert(token.id==43);return VISE_OK;
    };
    host.unregister_tick=[](void*,vise_handle_t token){
        assert(token.id==42 && token.generation==1);
        const int before=queries;
        tick(tickUser,0.016);
        assert(queries==before);
        if(failUnregister)return VISE_ERR_INTERNAL;
        tick=nullptr;
        return VISE_OK;
    };
    host.invoke_native=[](void*,uint64_t,vise_native_ctx_v1*){return VISE_ERR_UNAVAILABLE;};
    host.emit_event=[](void*,vise_str_view_t,vise_str_view_t,uint32_t){return VISE_OK;};
    host.target_image=[](void*,vise_target_image_info_v1* image){
        assert(image->size==sizeof *image);++queries;
        if(stopFromTick)stop(api);
        else tick(tickUser,0.016); // Synchronous reentry into a running tick.
        return VISE_ERR_UNAVAILABLE;
    };
    vise_plugin_info_v1 info{};
    const auto full=host;
    constexpr auto v15=offsetof(vise_host_api_v1,return_to_pause_entry)+sizeof(void*);
    auto rejected=[&](){assert(init(&host,&info)==VISE_ERR_UNAVAILABLE&&!tick);};
    host.size=v15-1;rejected();
    host.size=v15;host.abi_minor=4;rejected();
    host.abi_minor=5;host.abi_major=2;rejected();
    host.abi_major=1;
    stopWhileRegistering=true;
    rejected();
    assert(!queries&&!keyRegistrations);
    stopWhileRegistering=false;
    assert(init(&host,&info)==VISE_OK && tick);
    assert(!GetModuleHandleW(L"dwrite.dll"));
    assert(info.abi_major==1&&info.abi_minor==5);
    assert(keyRegistrations==1&&init(&host,&info)==VISE_ERR_UNAVAILABLE);
    shutdown(&full);
    assert(tick);
    const auto firstTick=tick;
    const auto firstUser=tickUser;
    shutdown(&host);assert(!tick);
    firstTick(firstUser,0.016);assert(queries==0);
    host=full;
    assert(init(&host,&info)==VISE_OK && tick);
    assert(info.abi_major==host.abi_major && info.abi_minor<=host.abi_minor);
    assert(tickUser!=firstUser);
    firstTick(firstUser,0.016);tick(nullptr,0.016);assert(queries==0);
    stopFromTick=timeout;
    tick(tickUser,0.016);assert(queries==1);
    if(!timeout){
        failUnregister=true;
        shutdown(&host);
    }
    assert(tick&&init(&host,&info)==VISE_ERR_UNAVAILABLE);
    tick(tickUser,0.016);assert(queries==1);
    printf("PASS %.*s ABI %u.%u on host %u.%u startup shutdown, reload, late identity, reentry, retained shutdown\n",
        (int)info.version.len,info.version.data,info.abi_major,info.abi_minor,host.abi_major,host.abi_minor);
    FreeLibrary(dll);
}
