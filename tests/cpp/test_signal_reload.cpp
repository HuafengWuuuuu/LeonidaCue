// Two different images in the same process, as in a VISE 0.9.7 shadow reload.
// Only the test DLL exports the probe. No game process or audio hook is used.
#ifdef LC_RELOAD_PROBE
#define LC_TEST
#include "signal_reload_adapter.hpp"
#include <cassert>
using namespace lc;

namespace caption {
struct RasterWorkerTest {
    static bool running(const RasterWorker& worker){return worker.thread.joinable();}
};
}

extern "C" __declspec(dllexport) int VISE_CALL vise_core_get_ui_bridge(void* data,uint32_t size){
    if(size!=sizeof(caption::CanvasApi))return 0;
    auto& api=*static_cast<caption::CanvasApi*>(data);
    api.size=size;
    api.create=[](void*,uint32_t,uint32_t){return 1u;};
    api.update=[](void*,uint32_t,const uint8_t*,size_t,uint32_t){return 1;};
    api.draw=[](void*,uint32_t,float,float,float,float,float,float,float,float){return 1;};
    api.destroy=[](void*,uint32_t){};
    return 1;
}

struct FakeUI {
    static int raster(int step){
        auto& display=reload_test::live().ui->display;
        if(step==2)return !caption::RasterWorkerTest::running(display.raster);
        constexpr uint64_t token=101;
        if(step==0){
            assert(!caption::RasterWorkerTest::running(display.raster));
            const auto now=display.clockMs();
            display.anchors[2].mode(2);
            display.publish({{token,now+10000,2,"Shadow reload caption"}},now);
            assert(!caption::RasterWorkerTest::running(display.raster));
        }
        return display.visible(token);
    }
    static void check(bool mode){
        auto& live=reload_test::live();
        assert(reload_test::testMode()==mode&&live.initialized&&!live.disabled&&live.catalog.loaded());
        assert(bool(live.trace.f)==mode&&live.thresholds[1].enabled&&live.thresholds[1].db==-37);
        assert(!level::running);
        level::running=true; // Feed the watch at the mixer boundary.
        auto& ui=*live.ui;
        ui.native_.base_=live.base;
        ui.display.anchors[1].mode(1);
        auto mem=(B*)live.base;
        auto map=[&](U at){assert(VirtualAlloc(mem+at,8,MEM_COMMIT,PAGE_READWRITE));};
        map(ui.native_.manager_rva);map(ui.native_.next_id_rva);
        alignas(16) static B manager[0x1000]{};
        static U id=99;
        auto put=[](B* p,auto value){memcpy(p,&value,sizeof value);};
        put(mem+ui.native_.manager_rva,P(manager));put(mem+ui.native_.next_id_rva,123u);
        put(manager+4,1u);put(manager+8,1u);put(manager+16,P(&id));put(manager+0x68,20u);

        // Same mapped NPC as test_subtitles. Replay it twice without a reload.
        const char* hex="41444154010002ff6c06000060810100506107e07e76f9ffd04603800e0000366081010000140055";
        for(U node:{5u,6u}){
            Frame f{};auto& key=f.id;
            for(U k=0;k<40;++k)key.dir.bytes[k]=B(std::stoi(std::string(hex+k*2,2),nullptr,16));
            key.ord=957;key.stream=318735329;key.length=493671;key.rate=48000;
            key.size=86016;key.capacity=65536;f.source=f.enabled=true;
            f.ms=live.trace.now;f.sample=key.rate/5;f.total=f.sample;
            std::vector<Live::Ticket*> options;
            Live::Radio r{101,201,18};
            live.observe(node,f,false,18,r,options);assert(options.empty());
            f.ms+=40;f.sample+=1000;f.total+=1000;
            live.observe(node,f,false,18,r,options);assert(options.empty());
            f.ms+=40;f.sample+=1000;f.total+=1000;f.head=2000;
            live.observe(node,f,false,18,r,options);assert(options.size()==1);
            auto& ticket=*options.front();
            assert(ticket.line.kind==1);
            auto poll=[&](int delta,float power){
                live.trace.now+=delta;
                if(power>=0)level::watches[node].batch.add(power,1,live.trace.now);
                live.applyLevels(options);
            };
            live.trace.now=f.ms;
            poll(0,-1);
            assert(live.unknown==1&&live.levels[1]==-121&&ticket.quiet);
            // Missing samples alone can allow unlocated NPC speech after 100 ms.
            if(node==5){
                for(int i=0;i<4;++i)poll(50,-1);
                assert(live.unknown==1&&live.levels[1]==-121&&!ticket.quiet);
            }else{
                poll(20,0);
                assert(live.measured==1&&live.levels[1]==-120&&ticket.quiet);
            }
            poll(20,0.01f);
            assert(!ticket.quiet&&live.measured==1&&live.levels[1]==-20);
            // A stale sample must disappear. Fresh input must restore the reading.
            poll(150,-1);
            assert(live.unknown==1&&live.levels[1]==-121);
            poll(20,0.01f);
            assert(live.measured==1&&live.levels[1]==-20&&!ticket.quiet);
            ui.tick(options,live.trace);
            assert(ui.presenting(ticket.line.token));
            // Keep the decoder moving but invalidate one catalog key field.
            // Once the previous notice expires, no new candidate means no reading.
            const auto token=ticket.line.token;
            ++f.id.size;
            assert(!live.catalog.lookup(live_radio::key(f,false)));
            for(int i=0;i<120;++i){
                f.ms=live.trace.now+=50;
                f.sample+=2400;f.total+=2400;f.head+=4800;
                options.clear();
                live.observe(node,f,false,18,r,options);
                assert(options.empty());
                live.applyLevels(options);
                assert(!live.measured&&!live.unknown&&live.levels[1]==-121);
                ui.tick(options,live.trace);
            }
            assert(!ui.presenting(token));
        }
    }
};
extern "C" __declspec(dllexport) int raster_probe(int step){return FakeUI::raster(step);}
extern "C" __declspec(dllexport) void probe(int step,int mode){
    _set_error_mode(_OUT_TO_STDERR);
    if(step==0){assert(!reload_test::active()&&!level::running);return;}
    assert(reload_test::active());
    if(step==1){
        auto start=GetTickCount64();
        while(!reload_test::ready()&&reload_test::status()==1&&GetTickCount64()-start<180000)Sleep(10);
        assert(reload_test::ready());
    }else if(step==3){
        // The host has removed the stamp: an early worker would reject it
        // without reading or mapping the catalog.
        const auto until=GetTickCount64()+200;
        do{
            assert(!reload_test::ready()&&reload_test::status()==1);
            Sleep(1);
        }while(GetTickCount64()<until);
    }else FakeUI::check(mode!=0);
}
#else
#include <windows.h>
#include <vise.h>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <string_view>
#include <thread>

int wmain(int argc,wchar_t** argv){
    _set_error_mode(_OUT_TO_STDERR);
    assert(argc==4);
    const int mode=_wtoi(argv[1]);
    namespace fs=std::filesystem;
    const auto font=fs::path(__FILE__).parent_path().parent_path().parent_path()/
        L"third_party/fonts/NotoSansSC-Regular.otf";
    const auto localFonts=fs::path(L"plugins/LeonidaCue/fonts");
    fs::create_directories(localFonts);
    assert(CopyFileW(font.c_str(),(localFonts/font.filename()).c_str(),FALSE));
    assert(!GetModuleHandleW(L"dwrite.dll"));
    // A separate fixture image provides only the input capture setters used by
    // the plugin. Its startup entry point is never invoked.
    assert(CopyFileW(argv[2],L"vise_core.dll",TRUE));
    const auto core=LoadLibraryW(L".\\vise_core.dll");
    assert(core);
    const auto inputProbe=reinterpret_cast<int(*)()>(GetProcAddress(core,"input_probe"));
    assert(inputProbe&&inputProbe()==0);
    static vise_tick_fn tick;
    static void* tickUser;
    static vise_hud_fn hud;
    static void* hudUser;
    static int notices,clears;
    static bool queried;
    static void (*lifecycle)(int);
    static HANDLE entered=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    static HANDLE finish=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    assert(entered&&finish);
    static void* mem=VirtualAlloc(nullptr,184995840,MEM_RESERVE,PAGE_READWRITE);
    assert(mem);
    vise_host_api_v1 api{};
    api.size=sizeof api;api.abi_major=VISE_ABI_MAJOR;api.abi_minor=VISE_ABI_MINOR;
    api.register_tick=[](void*,vise_tick_fn fn,void* user,vise_handle_t* token){
        assert(!tick&&user);tick=fn;tickUser=user;*token={42,1};return VISE_OK;
    };
    api.unregister_tick=[](void*,vise_handle_t token){
        assert(tick&&token.id==42);tick=nullptr;return VISE_OK;
    };
    api.register_hud=[](void*,vise_hud_fn fn,void* user,vise_handle_t* token){
        assert(!hud&&user);hud=fn;hudUser=user;*token={43,1};return VISE_OK;
    };
    api.unregister_hud=[](void*,vise_handle_t token){
        assert(hud&&token.id==43);hud=nullptr;return VISE_OK;
    };
    api.invoke_native=[](void*,uint64_t,vise_native_ctx_v1*){return VISE_ERR_UNAVAILABLE;};
    api.emit_event=[](void*,vise_str_view_t name,vise_str_view_t payload,uint32_t){
        if(std::string_view(name.data,name.len)=="leonida.caption.notification"){
            const std::string_view json(payload.data,payload.len);
            if(json.ends_with("\"items\":[]}")){++clears;return VISE_OK;}
            assert(json.find("\"kind\":1,")!=std::string_view::npos);
            ++notices;
        }
        return VISE_OK;
    };
    api.target_image=[](void*,vise_target_image_info_v1* image){
        if(lifecycle){
            lifecycle(0);
            assert(SetEvent(entered));
            assert(WaitForSingleObject(finish,5000)==WAIT_OBJECT_0);
            return VISE_ERR_UNAVAILABLE;
        }
        if(queried)return VISE_ERR_UNAVAILABLE;
        queried=true;image->base_address=(uintptr_t)mem;image->image_size=184995840;
        image->coff_timestamp=0x6af783d4;image->build={"1.0.2.1",7};return VISE_OK;
    };
    struct Copy {
        HMODULE dll;
        vise_plugin_entry_fn init;
        vise_plugin_shutdown_fn stop;
        void (*probe)(int,int);
        void (*lifecycleProbe)(int);
        int (*rasterProbe)(int);
        explicit Copy(const wchar_t* path){
            dll=LoadLibraryW(path);assert(dll);
            init=(vise_plugin_entry_fn)GetProcAddress(dll,"vise_plugin_init");
            stop=(vise_plugin_shutdown_fn)GetProcAddress(dll,"vise_plugin_shutdown");
            probe=(void(*)(int,int))GetProcAddress(dll,"probe");
            lifecycleProbe=(void(*)(int))GetProcAddress(dll,"lifecycle_probe");
            rasterProbe=(int(*)(int))GetProcAddress(dll,"raster_probe");
            assert(init&&stop&&probe&&lifecycleProbe&&rasterProbe);
        }
    };
    auto run=[&](Copy& copy){
        queried=false;notices=clears=0;
        const auto dwrite=GetModuleHandleW(L"dwrite.dll");
        vise_plugin_info_v1 info{};
        constexpr auto stamp=L"plugins/LeonidaCue/catalog.version";
        constexpr auto parked=L"plugins/LeonidaCue/catalog.version.before-tick";
        copy.probe(0,mode);
        assert(MoveFileW(stamp,parked));
        assert(copy.init(&api,&info)==VISE_OK&&tick);
        assert(hud&&copy.rasterProbe(2));
        copy.probe(3,mode);
        assert(GetModuleHandleW(L"dwrite.dll")==dwrite);
        assert(MoveFileW(parked,stamp));
        tick(tickUser,.016);assert(queried);
        copy.probe(1,mode);
        queried=false;
        tick(tickUser,.016);assert(queried);
        copy.probe(2,mode);assert(notices==2&&clears==2);
        assert(hud&&!copy.rasterProbe(0));
        vise_draw_api_v1 draw{};
        draw.size=sizeof draw;draw.viewport_width=1280;draw.viewport_height=720;
        const auto start=GetTickCount64();
        do{
            hud(hudUser,&draw);
            assert(GetTickCount64()-start<5000);
            Sleep(1);
        }while(!copy.rasterProbe(1));
    };
    Copy first(argv[2]);run(first);
    Copy next(argv[3]);assert(first.dll!=next.dll);
    next.probe(0,mode);
    const auto oldTick=tick;
    const auto oldUser=tickUser;
    first.stop(&api);assert(!tick&&!hud);first.probe(0,mode);
    run(first);
    queried=false;
    oldTick(oldUser,.016);assert(!queried);
    first.stop(&api);assert(!tick&&!hud);first.probe(0,mode);
    run(next);
    lifecycle=next.lifecycleProbe;
    std::thread callback([&]{
        tick(tickUser,.016);
        lifecycle(2);
        assert(inputProbe()==0);
    });
    assert(WaitForSingleObject(entered,5000)==WAIT_OBJECT_0);
    next.stop(&api);assert(tick&&hud&&next.rasterProbe(2));
    lifecycle(1);
    assert(inputProbe()==3);
    assert(SetEvent(finish));
    callback.join();
    lifecycle=nullptr;
    queried=false;
    tick(tickUser,.016);assert(!queried);
    vise_plugin_info_v1 info{};
    assert(next.init(&api,&info)==VISE_ERR_UNAVAILABLE);
    CloseHandle(entered);CloseHandle(finish);
    FreeLibrary(core);
    assert(DeleteFileW(L"vise_core.dll"));
    printf("PASS TestMode=%d first-tick catalog, lazy HUD raster, cold/same-image/shadow reload, NPC notifications, signal recovery and deferred shutdown\n",mode);
}
#endif
