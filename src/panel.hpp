#pragma once
#include <format>
#include <mutex>
namespace lc {
// A launcher can feed mouse counts directly to the camera before PAD actions.
// Only the active editor owns these movements. Never register a replacement
// raw device: doing that can shut down VODKA's dedicated input thread.
struct PanelMotion {
    HWND game{},sink{};
    ULONGLONG refreshed{};
    int64_t dx{},dy{};
    unsigned packets{};
    bool initialized{},relative{},clicked{};
    void start(HWND window,HWND target,ULONGLONG now){
        *this={};game=window;sink=target;refreshed=now;
    }
    bool accept(HWND target,HWND foreground,ULONGLONG now,const RAWINPUT& packet){
        if(!game||game!=foreground||sink!=target||now-refreshed>500||
           packet.header.dwType!=RIM_TYPEMOUSE)return false;
        auto& mouse=packet.data.mouse;
        if(!(mouse.usFlags&MOUSE_MOVE_ABSOLUTE)){
            dx+=mouse.lLastX;dy+=mouse.lLastY;
        }
        if(mouse.usButtonFlags&RI_MOUSE_LEFT_BUTTON_DOWN)clicked=true;
        ++packets;
        return true;
    }
    void frame(menu::Pointer& pos,POINT point,LONG width,LONG height,bool visible){
        if(!initialized){
            pos.x=float(point.x)/width;pos.y=float(point.y)/height;initialized=true;
        }
        bool centered=std::abs(point.x-width/2)<=1&&std::abs(point.y-height/2)<=1;
        if(visible&&!centered)relative=false;
        else if(dx||dy)relative=true;
        if(relative){
            pos.x=std::clamp(pos.x+float(dx)/width,0.f,1.f);
            pos.y=std::clamp(pos.y+float(dy)/height,0.f,1.f);
        }else{
            pos.x=float(point.x)/width;pos.y=float(point.y)/height;
        }
        pos.draw=relative||!visible;
        dx=dy=0;
    }
};

struct PanelMouseRoute {
    inline static std::mutex guard;
    inline static PanelMotion motion;
    HHOOK filter{};
    HWND window{},receiver{};
    ULONGLONG nextCheck{};
    static LRESULT CALLBACK message(int code,WPARAM removed,LPARAM param){
        if(code==HC_ACTION&&removed==PM_REMOVE&&param){
            auto& msg=*reinterpret_cast<MSG*>(param);
            // A separate message-only sink may receive RIM_INPUTSINK even
            // while the game window is foreground. Check the actual HWND.
            if(msg.message==WM_INPUT){
                RAWINPUT raw{};UINT size=sizeof raw;
                auto n=GetRawInputData(reinterpret_cast<HRAWINPUT>(msg.lParam),RID_INPUT,
                                       &raw,&size,sizeof(RAWINPUTHEADER));
                if(n!=UINT(-1)&&n>=offsetof(RAWINPUT,data)+sizeof(RAWMOUSE)){
                    HWND foreground=GetForegroundWindow();
                    bool handled;
                    {
                        std::lock_guard lock(guard);
                        handled=motion.accept(msg.hwnd,foreground,GetTickCount64(),raw);
                    }
                    if(handled){
                        // Foreground WM_INPUT needs default cleanup even when
                        // the launcher will not dispatch it to its camera.
                        if(GET_RAWINPUT_CODE_WPARAM(msg.wParam)==RIM_INPUT)
                            DefWindowProcW(msg.hwnd,WM_INPUT,msg.wParam,msg.lParam);
                        msg.message=WM_NULL;msg.wParam=0;msg.lParam=0;
                    }
                }
            }
        }
        return CallNextHookEx(nullptr,code,removed,param);
    }
    static HWND registeredMouse(HWND game){
        RAWINPUTDEVICE devices[64]{};
        UINT count=UINT(std::size(devices));
        auto n=GetRegisteredRawInputDevices(devices,&count,sizeof(RAWINPUTDEVICE));
        if(n==UINT(-1))return nullptr;
        for(UINT i=0;i<n;i++){
            auto& d=devices[i];
            if(d.usUsagePage==1&&d.usUsage==2)
                return d.hwndTarget?d.hwndTarget:game;
        }
        return nullptr;
    }
    void stop(){
        {std::lock_guard lock(guard);motion={};}
        if(filter)UnhookWindowsHookEx(filter);
        filter=nullptr;receiver=window=nullptr;nextCheck=0;
    }
    void refresh(HWND game,ULONGLONG now){
        if(window==game&&now<nextCheck)return;
        HWND target=registeredMouse(game);
        if(!filter||game!=window||target!=receiver){
            stop();
            window=game;
            DWORD pid{};
            DWORD thread=target?GetWindowThreadProcessId(target,&pid):0;
            // Never install a global filter or touch a different process.
            if(thread&&pid==GetCurrentProcessId()){
                filter=SetWindowsHookExW(WH_GETMESSAGE,message,nullptr,thread);
                if(filter){
                    receiver=target;
                    std::lock_guard lock(guard);
                    motion.start(game,target,now);
                }
            }
        }
        nextCheck=now+250;
    }
    bool sample(HWND game,menu::Pointer& pos,POINT point,LONG width,LONG height,bool visible){
        auto now=GetTickCount64();
        refresh(game,now);
        std::lock_guard lock(guard);
        motion.refreshed=now;
        motion.frame(pos,point,width,height,visible);
        bool click=motion.clicked;
        motion.clicked=false;
        return click;
    }
    void report(cue::Trace& trace){
        unsigned flags=filter?(receiver==window?1:2):0,count{};
        {
            std::lock_guard lock(guard);
            if(motion.relative)flags|=4;
            count=motion.packets;
        }
        trace.event("panel_mouse",{},flags,count);
    }
};
struct MenuInput {
    PanelMouseRoute route;
    using Set=void(VISE_CALL*)(int);
    Set capture{},menuOpen{};
    bool owns{},pressed{},escape{};
    menu::Pointer pos;
    menu::Hit drag;
    struct Point{float x{},y{};} start;
    caption::Anchor original;
    bool tools{},draining{},blockFailed{};
    // VISE's UI capture and the game's mapped actions are separate. Disable
    // only mouse-related actions for this tick, including the release click.
    void blockGame(const vise_host_api_v1* host,bool foreground,bool supported,bool wasOwned,bool down){
        if(!foreground||!supported||!host||!host->invoke_native){
            draining=false;blockFailed=owns;return;
        }
        if(!owns&&!wasOwned&&!draining)return;
        draining=!owns&&down;
        static constexpr uint32_t actions[]{
            0xa987235f,0xd2047988, // look LR, UD
            0xc0651d40,0x8ed92e16,0x08f8bc6d,0xa1eb1353, // directional look
            0x07ce1e61,0xf84fa74f,0xf8982f00, // attack, aim, lock on
            0xb2f377e8,0x215bd5f2,0x72c288e6, // melee
            0xd0842edf,0xf78d7337,0xa5bdcd3c,0x430593aa, // weapons, zoom
            0x9959a6f0,0x39ccabd5, // look behind, vehicle mouse control
            0xd7cafcef,0xf4330038,0xee2804d0,0x27ad4433, // vehicle and passenger
            0x889a626f,0x0c97bac7 // next and previous vehicle weapon
        };
        blockFailed=false;
        for(auto action:actions){
            vise_native_ctx_v1 call{sizeof call,3};
            call.args[1]=action; // PAD::DISABLE_CONTROL_ACTION(0, action, false)
            if(host->invoke_native(host->ctx,0xf863094301664992ull,&call)!=VISE_OK){
                blockFailed=true;
            }
        }
    }
    void release(){
        if(route.window)route.stop();
        if(owns){capture(0);menuOpen(0);}
        owns=false;pressed=false;drag={};tools=false;
    }
    void acquire(const vise_host_api_v1* host){
        if(owns||!host)return;
        int32_t busy=0;
        if(host->is_menu_open&&host->is_menu_open(host->ctx,&busy)==VISE_OK&&busy)return;
        auto dll=GetModuleHandleW(L"vise_core.dll");
        if(!dll)return;
        capture=reinterpret_cast<Set>(GetProcAddress(dll,"vise_core_set_input_capture"));
        menuOpen=reinterpret_cast<Set>(GetProcAddress(dll,"vise_core_set_menu_open"));
        if(!capture||!menuOpen)return;
        pressed=(GetAsyncKeyState(VK_LBUTTON)&0x8000)!=0;
        capture(1);menuOpen(1);owns=true;
    }
};
inline const wchar_t* catalogMessage(U code){
    switch(code){
    case 0:return L"";
    case 1:return L"正在准备本地字幕…";
    case 2:return L"未找到字幕包，已使用本地缓存";
    case 3:return L"缺少字幕包 pack.zh-Hans.zip";
    case 4:return L"字幕包校验失败，已使用本地缓存";
    case 5:return L"需要原版 v1.2.0 简体中文字幕包";
    case 6:return L"未找到游戏目录，请配置 GameDir";
    case 7:return L"请检查 LeonidaCue.ini 中的 GameDir";
    case 8:return L"请检查游戏文件及版本 1.0.2.1";
    case 11:return L"无法启动 LeonidaCatalog.exe";
    default:return L"请检查游戏版本、目录和文件权限";
    }
}
struct LayoutEditor {
    bool active{};
    U message{};
    CaptionDisplay::Layout original{};
    struct Step {U kind;caption::Anchor value;};
    std::vector<Step> undo,redo;
    bool changed{};
    void remember(U kind,const caption::Anchor& from,const caption::Anchor& to){
        if(changed||from==to)return;
        if(undo.size()==64)undo.erase(undo.begin());
        undo.push_back({kind,from});redo.clear();changed=true;
    }
    void restore(bool backwards,CaptionDisplay::Layout& anchors,U& selected){
        auto& source=backwards?undo:redo;
        auto& dest=backwards?redo:undo;
        if(source.empty())return;
        auto step=source.back();source.pop_back();
        selected=step.kind;
        dest.push_back({selected,anchors[selected]});
        anchors[selected]=step.value;
    }
};
}
