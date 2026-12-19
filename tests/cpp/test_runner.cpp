#include <windows.h>
#include <vise.h>
#include <cassert>
#include <cstdio>
#include <string_view>

// Load the packaged ASI against a separately compiled host ABI without launching a game.
int wmain(int argc,wchar_t** argv){
    assert(argc==2);
    auto dll=LoadLibraryW(argv[1]);assert(dll);
    auto init=(vise_plugin_entry_fn)GetProcAddress(dll,"vise_plugin_init");
    auto shutdown=(vise_plugin_shutdown_fn)GetProcAddress(dll,"vise_plugin_shutdown");
    assert(init && shutdown);
    static vise_tick_fn tick;
    static int queries;
    vise_host_api_v1 host{};
    host.size=sizeof host;host.abi_major=VISE_ABI_MAJOR;host.abi_minor=VISE_ABI_MINOR;
    host.register_tick=[](void*,vise_tick_fn fn,void*,vise_handle_t* token){
        tick=fn;*token={42,1};return VISE_OK;
    };
    host.unregister_tick=[](void*,vise_handle_t token){
        assert(token.id==42 && token.generation==1);tick=nullptr;return VISE_OK;
    };
    host.invoke_native=[](void*,uint64_t,vise_native_ctx_v1*){return VISE_ERR_UNAVAILABLE;};
    host.emit_event=[](void*,vise_str_view_t,vise_str_view_t,uint32_t){return VISE_OK;};
    host.target_image=[](void*,vise_target_image_info_v1* image){
        assert(image->size==sizeof *image);++queries;return VISE_ERR_UNAVAILABLE;
    };
    vise_plugin_info_v1 info{};
    assert(init(&host,&info)==VISE_OK && tick);
    assert(info.abi_major==host.abi_major && info.abi_minor<=host.abi_minor);
    tick(nullptr,0.016);assert(queries==1);
    shutdown(&host);assert(!tick);
    printf("PASS %.*s ABI %u.%u on host %u.%u init, callback, shutdown\n",
        (int)info.version.len,info.version.data,info.abi_major,info.abi_minor,host.abi_major,host.abi_minor);
    FreeLibrary(dll);
}
