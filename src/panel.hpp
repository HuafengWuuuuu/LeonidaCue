#pragma once
#include "display.hpp"
#include "vise.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>
namespace lc {
// A launcher can feed mouse counts directly to the camera before PAD actions.
// Only the active editor owns these movements. Never register a replacement
// raw device: doing that can shut down VODKA's dedicated input thread.
struct PanelMotion {
    struct Button {UINT down,up,doubleClick;int key;USHORT rawDown,rawUp;};
    inline static constexpr Button buttons[]{
        {WM_LBUTTONDOWN,WM_LBUTTONUP,WM_LBUTTONDBLCLK,VK_LBUTTON,RI_MOUSE_LEFT_BUTTON_DOWN,RI_MOUSE_LEFT_BUTTON_UP},
        {WM_RBUTTONDOWN,WM_RBUTTONUP,WM_RBUTTONDBLCLK,VK_RBUTTON,RI_MOUSE_RIGHT_BUTTON_DOWN,RI_MOUSE_RIGHT_BUTTON_UP},
        {WM_MBUTTONDOWN,WM_MBUTTONUP,WM_MBUTTONDBLCLK,VK_MBUTTON,RI_MOUSE_MIDDLE_BUTTON_DOWN,RI_MOUSE_MIDDLE_BUTTON_UP},
        {WM_XBUTTONDOWN,WM_XBUTTONUP,WM_XBUTTONDBLCLK,VK_XBUTTON1,RI_MOUSE_BUTTON_4_DOWN,RI_MOUSE_BUTTON_4_UP},
        {WM_XBUTTONDOWN,WM_XBUTTONUP,WM_XBUTTONDBLCLK,VK_XBUTTON2,RI_MOUSE_BUTTON_5_DOWN,RI_MOUSE_BUTTON_5_UP},
    };
    static unsigned physicalButtons(){
        unsigned mask=0;
        for(unsigned i=0;i<std::size(buttons);++i)
            if(GetAsyncKeyState(buttons[i].key)&0x8000)mask|=1u<<i;
        return mask;
    }
    static unsigned buttonMask(UINT message,WORD xbutton,bool& up){
        for(unsigned i=0;i<std::size(buttons);++i){
            if(i>=3&&xbutton!=i-2)continue;
            auto& b=buttons[i];
            if(message==b.down||message==b.doubleClick||message==b.up){
                up=message==b.up;return 1u<<i;
            }
        }
        return 0;
    }
    HWND game{},sink{};
    ULONGLONG refreshed{};
    int64_t dx{},dy{},lowDx{},lowDy{};
    int64_t wheelDelta{};
    unsigned packets{};
    bool initialized{},relative{},clicked{},lowInitialized{},leftHeld{},pinned{},rawMoved{};
    POINT lowPoint{},lastPoint{};
    bool localButtons{};
    bool legacyWheel{};
    bool freeCursor{};
    unsigned held{},gameHeld{},rawHeld{},gameRawHeld{};
    void start(HWND window,HWND target,ULONGLONG now){
        *this={};game=window;sink=target;refreshed=now;
    }
    void addWheel(WORD delta){wheelDelta+=static_cast<SHORT>(delta);}
    int64_t takeWheel(){
        const auto steps=wheelDelta/WHEEL_DELTA;
        wheelDelta%=WHEEL_DELTA;
        return steps;
    }
    bool button(UINT message,WORD xbutton,bool releaseOnly=false){
        bool up=false;
        auto mask=buttonMask(message,xbutton,up);
        if(!mask)return !releaseOnly&&(message==WM_MOUSEWHEEL||message==WM_MOUSEHWHEEL);
        if(up){
            bool owned=(held&mask)!=0;
            held&=~mask;
            gameHeld&=~mask;
            if(mask==1)leftHeld=false;
            return owned;
        }
        if(releaseOnly||(gameHeld&mask)){
            held&=~mask;gameHeld|=mask;
            return false;
        }
        held|=mask;
        if(mask==1)clicked=leftHeld=true;
        return true;
    }
    bool suppressPacket(USHORT flags,bool releaseOnly){
        unsigned down=0,up=0;
        for(unsigned i=0;i<std::size(buttons);++i){
            if(flags&buttons[i].rawDown)down|=1u<<i;
            if(flags&buttons[i].rawUp)up|=1u<<i;
        }
        // The packet is indivisible. A game-owned release takes precedence
        // even when the packet also contains movement or other button edges.
        bool suppress=releaseOnly?up&&(up&~rawHeld)==0&&!down:!((up|down)&gameRawHeld);
        rawHeld&=~(up|down);
        gameRawHeld&=~(up|down);
        if(suppress)rawHeld|=down&~up;
        else gameRawHeld|=down&~up;
        return suppress;
    }
    bool accept(HWND target,HWND foreground,ULONGLONG now,const RAWINPUT& packet){
        if(!game||game!=foreground||sink!=target||now-refreshed>500||
           packet.header.dwType!=RIM_TYPEMOUSE)return false;
        auto& mouse=packet.data.mouse;
        if(mouse.usButtonFlags&RI_MOUSE_WHEEL)addWheel(mouse.usButtonData);
        if(!(mouse.usFlags&MOUSE_MOVE_ABSOLUTE)){
            dx+=mouse.lLastX;dy+=mouse.lLastY;
            if(mouse.lLastX||mouse.lLastY)rawMoved=true;
        }
        if(!localButtons&&(mouse.usButtonFlags&RI_MOUSE_LEFT_BUTTON_DOWN))clicked=true;
        ++packets;
        return true;
    }
    bool acceptLow(HWND foreground,ULONGLONG now,WPARAM message,const MSLLHOOKSTRUCT& packet){
        if(!game||game!=foreground||message==WM_MOUSEMOVE&&lowInitialized&&
           packet.pt.x==lowPoint.x&&packet.pt.y==lowPoint.y)return false;
        if(!lowInitialized){lowPoint=packet.pt;lowInitialized=true;}
        lowDx+=packet.pt.x-lowPoint.x;lowDy+=packet.pt.y-lowPoint.y;lowPoint=packet.pt;
        button(UINT(message),HIWORD(packet.mouseData));
        refreshed=now;return true;
    }
    bool interceptLow(WPARAM message,WORD xbutton=0)const{
        // A 1x1 clip fixes the legacy cursor. Let movement reach WM_INPUT.
        // A press that predates capture still needs its matching release.
        bool up=false;
        auto mask=buttonMask(UINT(message),xbutton,up);
        if(mask)return up?(held&mask)!=0:!(gameHeld&mask);
        if(message==WM_MOUSEMOVE)return !(pinned||freeCursor);
        return message==WM_MOUSEWHEEL||message==WM_MOUSEHWHEEL;
    }
    void frame(menu::Pointer& pos,POINT point,LONG width,LONG height,bool visible){
        // A visible unlocked cursor on a dedicated raw route needs legacy
        // motion for GetCursorPos. The raw filter still owns camera deltas.
        freeCursor=visible&&!pinned&&sink&&sink!=game;
        bool changed=initialized&&(point.x!=lastPoint.x||point.y!=lastPoint.y);
        lastPoint=point;
        if(!initialized){
            pos.x=float(point.x)/width;pos.y=float(point.y)/height;initialized=true;
        }
        bool centered=std::abs(point.x-width/2)<=1&&std::abs(point.y-height/2)<=1;
        // A raw packet and a legacy move can describe the same displacement.
        if(!rawMoved){dx=lowDx;dy=lowDy;}
        rawMoved=false;
        if(localButtons)relative=pinned;
        else if(pinned)relative=true;
        else if(!centered&&(visible||(changed&&!dx&&!dy&&sink&&sink!=game)))relative=false;
        else if(dx||dy)relative=true;
        if(relative){
            pos.x=std::clamp(pos.x+float(dx)/width,0.f,1.f);
            pos.y=std::clamp(pos.y+float(dy)/height,0.f,1.f);
        }else{
            pos.x=float(point.x)/width;pos.y=float(point.y)/height;
        }
        pos.draw=relative||!visible;
        dx=dy=lowDx=lowDy=0;
    }
};

struct PanelMouseRoute {
    inline static std::mutex guard;
    inline static PanelMotion motion;
    inline static bool suppressRaw{};
    inline static bool releaseOnly{};
    // Both callbacks can outlive UnhookWindowsHookEx. Only the panel tick
    // can renew suppression, never incoming mouse messages.
    inline static ULONGLONG lastSample{};
    static bool active(HWND foreground,ULONGLONG now){
        // Called with guard held.
        if(motion.game&&motion.game==foreground&&now-lastSample<=500)return true;
        motion.wheelDelta=0;
        return false;
    }
    HHOOK filter{};
    HHOOK lowFilter{},buttonFilter{};
    bool scoped{};
    DWORD routeError{};
    bool usable(bool pinned)const{
        // An unregistered, free cursor can still use normal client coordinates.
        if(!filter)return !pinned&&!routeError;
        return scoped||lowFilter;
    }
    DWORD lastLowError{};
    unsigned lowFailures{};
    HWND window{},receiver{};
    ULONGLONG nextCheck{},releasedAt{};
    static bool routeRaw(HWND target,HWND foreground,ULONGLONG now,const RAWINPUT& raw){
        if(!active(foreground,now)||raw.header.dwType!=RIM_TYPEMOUSE)return false;
        if(target!=motion.sink)return !releaseOnly&&suppressRaw&&target==motion.game;
        if(!motion.suppressPacket(raw.data.mouse.usButtonFlags,releaseOnly))return false;
        return releaseOnly||motion.accept(target,foreground,now,raw);
    }
    // The LMB title window pairs button edges. With no raw device the
    // title queue also provides the only wheel source.
    static bool routeButton(HWND target,HWND foreground,ULONGLONG now,UINT msg,WORD xbutton=0){
        if(target!=motion.game||!active(foreground,now))return false;
        if(motion.legacyWheel){
            if(releaseOnly||msg!=WM_MOUSEWHEEL)return false;
            motion.addWheel(xbutton);
            return true;
        }
        if(!motion.localButtons)return false;
        // The raw receiver is the sole wheel source while registered.
        return motion.button(msg,xbutton,releaseOnly);
    }
    static LRESULT CALLBACK message(int code,WPARAM removed,LPARAM param){
        if(code==HC_ACTION&&removed==PM_REMOVE&&param){
            auto& msg=*reinterpret_cast<MSG*>(param);
            // A separate message-only sink may receive RIM_INPUTSINK even
            // while the game window is foreground. Check the actual HWND.
            if(msg.message>=WM_LBUTTONDOWN&&msg.message<=WM_MOUSELAST){
                auto foreground=GetForegroundWindow();
                std::lock_guard lock(guard);
                if(routeButton(msg.hwnd,foreground,GetTickCount64(),msg.message,HIWORD(msg.wParam))){
                    msg.message=WM_NULL;msg.wParam=0;msg.lParam=0;
                }
            }else if(msg.message==WM_INPUT){
                RAWINPUT raw{};UINT size=sizeof raw;
                auto n=GetRawInputData(reinterpret_cast<HRAWINPUT>(msg.lParam),RID_INPUT,
                                       &raw,&size,sizeof(RAWINPUTHEADER));
                if(n!=UINT(-1)&&n>=offsetof(RAWINPUT,data)+sizeof(RAWMOUSE)){
                    HWND foreground=GetForegroundWindow();
                    bool handled;
                    {
                        std::lock_guard lock(guard);
                        auto now=GetTickCount64();
                        handled=routeRaw(msg.hwnd,foreground,now,raw);
                    }
                    if(handled){
                        // Foreground WM_INPUT needs default cleanup even when
                        // the launcher will not dispatch it to its camera.
                        if(GET_RAWINPUT_CODE_WPARAM(msg.wParam)==RIM_INPUT)
                            DefWindowProcW(msg.hwnd,WM_INPUT,msg.wParam,msg.lParam);
                        // WH_GETMESSAGE runs before Windows finishes removing
                        // the packet. Replacing WM_INPUT with WM_NULL strands
                        // one USER object per packet. Preserve the packet for
                        // cleanup and omit only the DispatchMessage target.
                        msg.hwnd=nullptr;
                    }
                }
            }
        }
        return CallNextHookEx(nullptr,code,removed,param);
    }
    static LRESULT CALLBACK lowMessage(int code,WPARAM message,LPARAM param){
        if(code==HC_ACTION&&param&&message>=WM_MOUSEFIRST&&message<=WM_MOUSELAST){
            auto& packet=*reinterpret_cast<MSLLHOOKSTRUCT*>(param);
            HWND foreground=GetForegroundWindow();
            std::lock_guard lock(guard);
            auto now=GetTickCount64();
            if(suppressRaw){
                auto xbutton=HIWORD(packet.mouseData);
                if(!active(foreground,now)){
                    // The other window receives its input normally. Retire a
                    // matching edge locally if focus returns before the tick.
                    motion.button(UINT(message),xbutton,true);
                    motion.clicked=false;
                }else if(releaseOnly){
                    if(motion.button(UINT(message),xbutton,true))return 1;
                }else if(motion.interceptLow(message,xbutton)){
                    motion.acceptLow(foreground,now,message,packet);
                    return 1;
                }else{
                    motion.button(UINT(message),xbutton);
                }
            }
        }
        return CallNextHookEx(nullptr,code,message,param);
    }
    static HMODULE selfModule(){
        HMODULE module{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&lowMessage),&module);
        return module;
    }
    static HWND registeredMouse(HWND game,DWORD* error=nullptr){
        RAWINPUTDEVICE devices[64]{};
        UINT count=UINT(std::size(devices));
        auto n=GetRegisteredRawInputDevices(devices,&count,sizeof(RAWINPUTDEVICE));
        if(n==UINT(-1)){
            if(error)*error=GetLastError();
            return nullptr;
        }
        for(UINT i=0;i<n;i++){
            auto& d=devices[i];
            if(d.usUsagePage==1&&d.usUsage==2)
                return d.hwndTarget?d.hwndTarget:game;
        }
        return nullptr;
    }
    void stop(){
        {
            std::lock_guard lock(guard);
            suppressRaw=false;
            releaseOnly=false;
            lastSample=0;
            motion={};
        }
        if(buttonFilter)UnhookWindowsHookEx(buttonFilter);
        buttonFilter=nullptr;scoped=false;routeError=0;
        if(filter)UnhookWindowsHookEx(filter);
        if(lowFilter)UnhookWindowsHookEx(lowFilter);
        filter=nullptr;receiver=window=nullptr;nextCheck=releasedAt=0;
        lowFilter=nullptr;
        lastLowError=0;
        lowFailures=0;
    }
    void release(){
        {
            std::lock_guard lock(guard);
            motion.wheelDelta=0;
            if(motion.held||motion.rawHeld){
                releaseOnly=true;
                motion.leftHeld=motion.clicked=false;
                return;
            }
        }
        stop();
    }
    void reap(HWND foreground,ULONGLONG now,unsigned physical){
        {
            std::lock_guard lock(guard);
            if(!releaseOnly)return;
            if(active(foreground,now)&&(motion.held||motion.rawHeld)){
                // An up outside the title window may never reach its queue.
                // Allow an already queued up time to arrive before unhooking.
                // Low-level hooks see the up directly, even outside the window.
                if(!releasedAt&&!((motion.held|motion.rawHeld)&physical)&&
                   (!lowFilter||!motion.held))releasedAt=now;
                if(!releasedAt||now-releasedAt<250){lastSample=now;return;}
            }
        }
        stop();
    }
    bool releasingLowButtons()const{
        std::lock_guard lock(guard);
        return lowFilter&&releaseOnly&&motion.held;
    }
    void refresh(HWND game,ULONGLONG now){
        if(window==game&&now<nextCheck)return;
        DWORD lookupError{};
        HWND target=registeredMouse(game,&lookupError);
        if(routeError||game!=window||target!=receiver||(target&&!filter)){
            auto physical=PanelMotion::physicalButtons();
            stop();
            window=game;
            routeError=lookupError;
            DWORD pid{};
            DWORD thread=target?GetWindowThreadProcessId(target,&pid):0;
            // Never install a global filter or touch a different process.
            if(thread&&pid==GetCurrentProcessId()){
                filter=SetWindowsHookExW(WH_GETMESSAGE,message,nullptr,thread);
                if(!filter){
                    routeError=GetLastError();
                    if(!routeError)routeError=ERROR_INVALID_HOOK_HANDLE;
                }
                else{
                    receiver=target;
                    wchar_t name[64]{};
                    if(target!=game&&GetClassNameW(target,name,64)&&wcscmp(name,L"LarpRawMouseSink")==0){
                        DWORD owner{};
                        DWORD title=GetWindowThreadProcessId(game,&owner);
                        if(!title||owner!=pid)routeError=ERROR_INVALID_WINDOW_HANDLE;
                        else if(title!=thread){
                            buttonFilter=SetWindowsHookExW(WH_GETMESSAGE,message,nullptr,title);
                            if(!buttonFilter)routeError=GetLastError();
                        }
                        scoped=!routeError&&(title==thread||buttonFilter);
                        if(!scoped&&!routeError)routeError=ERROR_INVALID_HOOK_HANDLE;
                    }
                    std::lock_guard lock(guard);
                    motion.start(game,target,now);
                    motion.localButtons=scoped;
                    motion.gameHeld=motion.gameRawHeld=physical;
                    lastSample=now;
                }
            }else if(target)routeError=ERROR_INVALID_WINDOW_HANDLE;
            else if(!routeError){
                const DWORD title=GetWindowThreadProcessId(game,&pid);
                if(!title||pid!=GetCurrentProcessId())routeError=ERROR_INVALID_WINDOW_HANDLE;
                else if(!(buttonFilter=SetWindowsHookExW(WH_GETMESSAGE,message,nullptr,title))){
                    routeError=GetLastError();
                    if(!routeError)routeError=ERROR_INVALID_HOOK_HANDLE;
                }
                else{
                    std::lock_guard lock(guard);
                    motion.start(game,nullptr,now);
                    motion.legacyWheel=true;
                    lastSample=now;
                }
            }
        }
        // The receiver may remain registered after the low-level hook fails.
        // Retry only the missing part at the existing route check interval.
        // Rebuilding the raw route here would reset the pointer and drag.
        if(filter&&!scoped&&!routeError&&!lowFilter){
            lowFilter=SetWindowsHookExW(WH_MOUSE_LL,lowMessage,selfModule(),0);
            if(!lowFilter){
                lastLowError=GetLastError();
                ++lowFailures;
            }else{
                std::lock_guard lock(guard);
                suppressRaw=true;
            }
        }
        nextCheck=now+250;
    }
    void resume(){
        std::lock_guard lock(guard);
        if(!releaseOnly)return;
        releaseOnly=false;releasedAt=0;lastSample=motion.refreshed=GetTickCount64();
        auto physical=PanelMotion::physicalButtons();
        motion.gameHeld=physical&~motion.held;
        motion.gameRawHeld=physical&~motion.rawHeld;
        motion.initialized=motion.lowInitialized=false;
        motion.dx=motion.dy=motion.lowDx=motion.lowDy=0;
    }
    bool sample(HWND game,menu::Pointer& pos,POINT point,LONG width,LONG height,bool visible,bool pinned=false,
                unsigned physical=PanelMotion::physicalButtons()){
        auto now=GetTickCount64();
        refresh(game,now);
        std::lock_guard lock(guard);
        if(now-lastSample>500){
            const bool legacy=motion.legacyWheel;
            motion.start(motion.game,motion.sink,now);
            motion.localButtons=scoped;
            motion.legacyWheel=legacy;
            motion.gameHeld=motion.gameRawHeld=physical;
        }
        lastSample=motion.refreshed=now;
        motion.pinned=pinned;
        motion.frame(pos,point,width,height,visible);
        if(scoped){
            motion.gameHeld&=physical;
            if(!(physical&1))motion.leftHeld=false;
        }
        bool click=motion.clicked||motion.leftHeld;
        motion.clicked=false;
        return click;
    }
    int64_t takeWheel(bool discard){
        std::lock_guard lock(guard);
        if(discard)motion.wheelDelta=0;
        return motion.takeWheel();
    }
    // During a short page transition keep guarding the game, discard
    // clicks on the outgoing page and wait for a fresh edge after paint.
    void hold(ULONGLONG now){
        std::lock_guard lock(guard);
        lastSample=motion.refreshed=now;
        motion.clicked=false;
    }
    void report(cue::Trace& trace){
        unsigned flags=filter?(receiver==window?1:2):0,count{};
        if(lowFilter)flags|=8;
        if(scoped)flags|=16;
        {
            std::lock_guard lock(guard);
            if(motion.relative)flags|=4;
            count=motion.packets;
        }
        trace.event("panel_mouse",{},flags,count);
        if(lowFailures)trace.event("panel_low_error",{},lastLowError,lowFailures);
    }
};
// Aggregate evidence only while a testing panel is open. Do not persist
// coordinates, button identities, raw reports or window handles.
struct PanelActivity {
    enum : unsigned { Valid=1, Locked=2, Showing=4, SystemMove=8, PanelMove=16,
                      Hit=32, Yielded=64, Waiting=128, Busy=256, ReadFailed=512,
                      Sampled=1024, DrawPointer=2048 };
    unsigned flags{};
    POINT previous{};
    bool sampled{};
    void sample(POINT point,bool visible,const menu::Pointer& before,const menu::Pointer& pos,
                const menu::Frame& frame,int selected){
        flags|=Sampled;
        if(visible)flags|=Showing;
        if(pos.draw)flags|=DrawPointer;
        if(sampled){
            if(point.x!=previous.x||point.y!=previous.y)flags|=SystemMove;
            if(pos.x!=before.x||pos.y!=before.y)flags|=PanelMove;
        }
        previous=point;sampled=true;
        if(frame.vw&&frame.vh&&frame.hit(pos.x*frame.vw,pos.y*frame.vh,selected).action!=menu::Action::None)
            flags|=Hit;
    }
    void report(cue::Trace& trace){
        if(flags)trace.event("panel_activity",{},flags,GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS));
        flags=0;
    }
};
struct MenuInput {
    PanelMouseRoute route;
    struct Focus {
        HWND window{};
        bool pinned{},yielded{};
        static bool centerClip(HWND game,const RECT& client){
            RECT clip{};POINT center{client.right/2,client.bottom/2};
            return GetClipCursor(&clip)&&ClientToScreen(game,&center)&&
                clip.left==center.x&&clip.top==center.y&&
                clip.right==center.x+1&&clip.bottom==center.y+1;
        }
    } focus;
    using Set=void(VISE_CALL*)(int);
    Set capture{},menuOpen{};
    enum class State {Idle,Active,Redrawing,Unavailable};
    State state{};
    ULONGLONG retryAt{};
    DWORD failedRoute{};
    bool owns()const{return state==State::Active||state==State::Redrawing;}
    bool paused()const{return state==State::Redrawing;}
    bool canRetry(ULONGLONG now)const{return state!=State::Unavailable||now>=retryAt;}
    bool pressed{},escape{};
    menu::Pointer pos;
    menu::Hit drag;
    struct Point{float x{},y{};} start;
    int scrollAtPress{};
    float scrollTravel{};
    caption::Anchor original;
    bool draining{},blockFailed{};
    ULONGLONG drainUntil{};
    static constexpr ULONGLONG releaseGraceMs=250;
    // Never renew a release guard from a stuck asynchronous button state.
    void blockGame(const vise_host_api_v1* host,bool foreground,bool supported,bool wasOwned,bool down,
                   ULONGLONG now=GetTickCount64()){
        if(state==State::Unavailable||focus.yielded||!foreground||!supported||!host||!host->invoke_native){
            draining=false;drainUntil=0;blockFailed=owns();return;
        }
        if(!owns()&&!wasOwned&&!draining)return;
        if(owns()){draining=false;drainUntil=0;}
        else{
            if(wasOwned)drainUntil=now+releaseGraceMs;
            if(now>=drainUntil){draining=false;drainUntil=0;return;}
            draining=down;
            if(!down)drainUntil=0;
        }
        static constexpr uint32_t axes[]{
            0x4d8fb4c1,0xfda83190, // move LR, UD
            0xa987235f,0xd2047988, // look LR, UD
            0xc0651d40,0x8ed92e16,0x08f8bc6d,0xa1eb1353, // directional look
            0x9959a6f0,0x39ccabd5, // look behind, vehicle mouse control
        };
        static constexpr uint32_t buttons[]{
            0x07ce1e61,0xf84fa74f,0xf8982f00, // attack, aim, lock on
            0xb2f377e8,0x215bd5f2,0x72c288e6, // melee
            0xd0842edf,0xf78d7337,0xa5bdcd3c,0x430593aa, // weapons, zoom
            0xd7cafcef,0xf4330038,0xee2804d0,0x27ad4433, // vehicle and passenger
            0x889a626f,0x0c97bac7 // next and previous vehicle weapon
        };
        blockFailed=false;
        auto block=[&](uint32_t action){
            vise_native_ctx_v1 call{sizeof call,3};
            call.args[1]=action; // PAD::DISABLE_CONTROL_ACTION(0, action, false)
            if(host->invoke_native(host->ctx,0xf863094301664992ull,&call)!=VISE_OK){
                blockFailed=true;
            }
        };
        // Restore camera movement on the very tick the panel closes.
        if(owns())for(auto action:axes)block(action);
        for(auto action:buttons)block(action);
    }
    void release(){
        if(route.window||route.filter||route.lowFilter||route.buttonFilter)route.release();
        if(owns()){capture(0);menuOpen(0);}
        state=State::Idle;pressed=false;drag={};retryAt=0;
    }
    void unavailable(ULONGLONG now){
        release();
        state=State::Unavailable;retryAt=now+250;
    }
    bool waitForPaint(HWND window,bool pending){
        if(!pending||!owns()||window!=focus.window||focus.yielded){
            release();return false;
        }
        state=State::Redrawing;drag={};pressed=true;
        route.hold(GetTickCount64());
        return true;
    }
    bool resume(bool down){
        if(paused()){
            state=State::Active;
            pressed=down;
            return !down;
        }
        return owns();
    }
    // The launcher can keep the same foreground HWND while releasing its
    // center clip. Wait for the original input context, not a guessed hotkey.
    bool followHost(HWND window,bool pinned){
        focus.yielded=focus.window&&(focus.window!=window||(focus.pinned&&!pinned));
        if(focus.yielded){
            release();
            return false;
        }
        if(owns()){focus.window=window;focus.pinned=pinned;}
        return true;
    }
    void claim(HWND window,bool pinned,bool down){
        focus={window,pinned};
        pressed=down;failedRoute=0;
        route.resume();
        capture(1);menuOpen(1);state=State::Active;
    }
    void acquire(const vise_host_api_v1* host,HWND window,bool pinned){
        if(owns()||!host||!canRetry(GetTickCount64()))return;
        int32_t busy=0;
        if(host->is_menu_open&&host->is_menu_open(host->ctx,&busy)==VISE_OK&&busy)return;
        auto dll=GetModuleHandleW(L"vise_core.dll");
        if(!dll)return;
        capture=reinterpret_cast<Set>(GetProcAddress(dll,"vise_core_set_input_capture"));
        menuOpen=reinterpret_cast<Set>(GetProcAddress(dll,"vise_core_set_menu_open"));
        if(!capture||!menuOpen)return;
        // A VISE grant alone does not make a locked cursor usable.
        auto now=GetTickCount64();
        route.refresh(window,now);
        if(!route.usable(pinned)){
            failedRoute=route.routeError?route.routeError:route.lastLowError;
            unavailable(now);
            return;
        }
        claim(window,pinned,(PanelMotion::physicalButtons()&1)!=0);
    }
};
inline const wchar_t* catalogMessage(U code){
    switch(code){
    case 0:return L"";
    case 1:return L"正在准备本地字幕…";
    case 2:return L"未找到预构建映射表，已保留当前功能";
    case 3:return L"缺少预构建字幕映射表";
    case 4:return L"预构建映射表校验失败，已保留当前功能";
    case 5:return L"需要匹配当前游戏版本的字幕映射表";
    case 6:return L"未找到匹配的字幕映射表";
    case 7:return L"请检查字幕映射表与当前游戏版本是否匹配";
    case 8:return L"请检查 VISE 配置与字幕映射表版本";
    case 11:return L"无法读取预构建字幕映射表";
    default:return L"请检查 VISE、映射表和文件权限";
    }
}
struct LayoutEditor {
    bool active{},suspended{};
    menu::StyleTarget styleTarget{};
    struct Options {
        int showNotes{1},showTitle{1};
        bool smoothMotion{true};
        int supersample{1};
        std::array<bool,3> labels{true,true,true};
        static Options capture(const caption::DisplayConfig& display){
            return {display.showNotes,display.showTitle,display.smoothMotion,display.supersample,display.labels};
        }
        void apply(caption::DisplayConfig& display)const{
            display.showNotes=showNotes;display.showTitle=showTitle;
            display.smoothMotion=smoothMotion;display.supersample=supersample;display.labels=labels;
        }
        bool operator==(const Options&)const=default;
    } options;
    U message{};
    CaptionDisplay::Layout original{};
    std::unique_ptr<CaptionDisplay::Layout> parked;
    struct Step {
        U kind;
        caption::Anchor value;
        std::optional<CaptionDisplay::Layout> all;
        std::optional<Options> options;
    };
    std::vector<Step> undo,redo;
    bool changed{};
    bool dirty(const CaptionDisplay& display)const{
        return original!=display.anchors||options!=Options::capture(display);
    }
    void park(CaptionDisplay::Layout& anchors){
        parked=std::make_unique<CaptionDisplay::Layout>(anchors);
        anchors=original;
    }
    void restoreDraft(CaptionDisplay::Layout& anchors){
        if(parked){anchors=std::move(*parked);parked.reset();}
    }
    void remember(U kind,const caption::Anchor& from,const caption::Anchor& to,
                  std::optional<Options> previousOptions={}){
        if(previousOptions==options)previousOptions.reset();
        if(changed||(from==to&&!previousOptions))return;
        if(undo.size()==64)undo.erase(undo.begin());
        undo.push_back({kind,from,{},previousOptions});redo.clear();changed=true;
    }
    void applyFont(CaptionDisplay::Layout& anchors,U selected,const caption::Fonts& fonts){
        auto before=anchors;
        const int slot=before[selected].type.slot;
        for(auto& a:anchors)if(a.type.slot!=slot)fonts.select(a.type,slot);
        if(before==anchors)return;
        if(undo.size()==64)undo.erase(undo.begin());
        undo.push_back({selected,{},before});redo.clear();changed=true;
    }
    void restore(bool backwards,CaptionDisplay::Layout& anchors,U& selected){
        auto& source=backwards?undo:redo;
        auto& dest=backwards?redo:undo;
        if(source.empty())return;
        auto step=source.back();source.pop_back();
        selected=step.kind;
        if(step.all){
            dest.push_back({selected,{},anchors});
            anchors=*step.all;
            return;
        }
        dest.push_back({selected,anchors[selected],{},step.options?std::optional{options}:std::nullopt});
        anchors[selected]=step.value;
        if(step.options)options=*step.options;
    }
};
}
