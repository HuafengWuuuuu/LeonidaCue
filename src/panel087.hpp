#pragma once
#include <Xinput.h>
namespace lc {
// Read the system XInput device. Do not write input, alter bindings or take
// ownership of the launcher's controller. Only poll a connected slot per tick.
struct PadInput {
    using Read=DWORD (WINAPI*)(DWORD,XINPUT_STATE*);
    Read get{};
    bool initialized{};
    U slot=4;
    P probeAt{};
    void start(){
        initialized=true;
        wchar_t path[MAX_PATH]{};
        U n=GetSystemDirectoryW(path,MAX_PATH);
        if(!n||n+17>=MAX_PATH)return;
        wcscat_s(path,L"\\xinput1_4.dll");
        if(auto mod=LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32))
            get=reinterpret_cast<Read>(GetProcAddress(mod,"XInputGetState"));
    }
    bool sample(P now,XINPUT_GAMEPAD& pad){
        if(!initialized)start();
        if(!get)return false;
        XINPUT_STATE state{};
        if(slot<4){
            if(get(slot,&state)==ERROR_SUCCESS){pad=state.Gamepad;return true;}
            slot=4;probeAt=now+500;return false;
        }
        if(now<probeAt)return false;
        probeAt=now+1000;
        for(U i=0;i<4;++i)if(get(i,&state)==ERROR_SUCCESS){
            slot=i;pad=state.Gamepad;return true;
        }
        return false;
    }
};
struct RepeatKey {
    P next{},began{};
    bool pressed{};
    bool hit(bool down,P now,bool repeat=true){
        if(!down){pressed=false;return false;}
        if(!pressed){pressed=true;began=now;next=now+420;return true;}
        if(!repeat||now<next)return false;
        next=now+(now-began>=1400?80:145);return true;
    }
};
struct PadMenu {
    bool latched{},neutral{},editing{};
    P heldAt{};
    int direction{};
    bool toggle(bool local,bool connected,const XINPUT_GAMEPAD& pad,P now){
        constexpr WORD mask=XINPUT_GAMEPAD_BACK|XINPUT_GAMEPAD_RIGHT_THUMB;
        if(!local||!connected){*this={};return false;}
        if((pad.wButtons&mask)!=mask){heldAt=0;latched=false;return false;}
        if(!heldAt)heldAt=now;
        if(latched||now-heldAt<500)return false;
        latched=true;neutral=false;direction=0;return true;
    }
    int move(const XINPUT_GAMEPAD& pad){
        if(!editing||heldAt)return direction=0;
        int x=pad.sThumbRX,y=pad.sThumbRY;
        int ax=std::abs(x),ay=std::abs(y);
        if(std::max(ax,ay)<10500){neutral=true;return direction=0;}
        if(!neutral||std::max(ax,ay)<20500)return 0;
        // A diagonal never changes both row and level.
        if(ax>ay+4000)return direction=x>0?1:-1;
        if(ay>ax+4000)return direction=y>0?2:-2;
        return 0;
    }
};
}
