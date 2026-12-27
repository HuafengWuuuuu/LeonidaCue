#define LC_TEST
#include "bridge.cpp"
#include "signal_reload_adapter.hpp"
#include <cassert>

// Resolve the current image's runtime on each call, including after shutdown.
namespace reload_test {
bool active() noexcept {return lc::rt!=nullptr;}
bool testMode() noexcept {return lc::rt->testMode;}
lc::Live& live() noexcept {return lc::rt->live;}
bool ready(){return lc::rt->bootstrap.ready();}
lc::U status() noexcept {return lc::rt->bootstrap.status;}
}

static std::atomic_int captureState{},menuState{};

extern "C" __declspec(dllexport) void VISE_CALL vise_core_set_input_capture(int value){
    captureState=value;
}

extern "C" __declspec(dllexport) void VISE_CALL vise_core_set_menu_open(int value){
    menuState=value;
}

extern "C" __declspec(dllexport) int input_probe(){
    return captureState+2*menuState;
}

extern "C" __declspec(dllexport) void lifecycle_probe(int step){
    static HHOOK filter{};
    auto& runtime=*lc::rt;
    auto& mouse=runtime.mouse;
    if(step==0){
        filter=SetWindowsHookExW(WH_GETMESSAGE,lc::PanelMouseRoute::message,nullptr,GetCurrentThreadId());
        assert(filter&&!mouse.owns()&&!mouse.route.filter);
        mouse.route.filter=filter;
        auto core=GetModuleHandleW(L"vise_core.dll");
        assert(core);
        mouse.capture=reinterpret_cast<lc::MenuInput::Set>(GetProcAddress(core,"vise_core_set_input_capture"));
        mouse.menuOpen=reinterpret_cast<lc::MenuInput::Set>(GetProcAddress(core,"vise_core_set_menu_open"));
        assert(mouse.capture&&mouse.menuOpen);
        mouse.claim(nullptr,false,false);
        if(runtime.testMode){
            runtime.begin(lc::us()/1000);
            runtime.rec=std::make_unique<lc::calibration::Recorder>();
            auto& rec=*runtime.rec;
            // Exercise the stop handshake without opening an audio endpoint.
            rec.thread=std::thread([&rec]{
                while(!rec.stopping)Sleep(1);
                rec.finished=true;
            });
        }
    }else if(step==1){
        assert(mouse.owns()&&mouse.route.filter==filter&&lc::liveHost()&&lc::level::running);
        if(runtime.testMode){
            assert(runtime.live.trace.f&&!runtime.session->stop&&!runtime.rec->stopping);
        }
    }else{
        assert(!mouse.owns()&&!mouse.route.filter&&!lc::liveHost()&&!lc::level::running);
        assert(!UnhookWindowsHookEx(filter));
        if(runtime.testMode){
            assert(!runtime.live.trace.f&&runtime.session->stop&&runtime.rec->stopping);
            const auto start=GetTickCount64();
            while(!runtime.session->finished||!runtime.rec->finished){
                assert(GetTickCount64()-start<5000);
                Sleep(1);
            }
        }
    }
}
