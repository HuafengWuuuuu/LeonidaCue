#pragma once
// Both translation units must see the same substitutions in panel.hpp.
// Inline state also keeps the synthetic RAWINPUT handle identical across them.
#define LC_TEST
#include "survey.hpp"
// Test fixture only. A hidden client window gives T09 a valid process and
// client rectangle without bringing the runner to the foreground.
inline HWND testForeground{};
inline bool testPinned{};
inline unsigned foregroundHits{},clipHits{},packetHits{};
inline BOOL simulatedClip(RECT* clip){
    if(!testForeground)return GetClipCursor(clip);
    ++clipHits;
    if(!testPinned){*clip={0,0,1920,1080};return TRUE;}
    RECT client{};
    if(!GetClientRect(testForeground,&client))return FALSE;
    POINT center{client.right/2,client.bottom/2};
    if(!ClientToScreen(testForeground,&center))return FALSE;
    *clip={center.x,center.y,center.x+1,center.y+1};
    return TRUE;
}
#define GetForegroundWindow() (testForeground?(++foregroundHits,testForeground): ::GetForegroundWindow())
#define GetClipCursor simulatedClip
#include "survey.hpp"
// Force a transient low-level installation failure without touching the
// launcher's raw device. All other requests use the real Windows APIs.
inline int failLowAttempts{},failedLowCalls{};
inline HHOOK attemptHook(int kind,HOOKPROC fn,HINSTANCE module,DWORD thread){
    if(kind==WH_MOUSE_LL&&failLowAttempts>0){
        --failLowAttempts;
        ++failedLowCalls;
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return nullptr;
    }
    return SetWindowsHookExW(kind,fn,module,thread);
}
// Only the synthetic packet below uses the stub. Keep the real Windows
// function for all other messages, including registered-device tests.
inline RAWINPUT fixturePacket{};
inline UINT readPacket(HRAWINPUT h,UINT type,LPVOID out,PUINT size,UINT header){
    if(h==reinterpret_cast<HRAWINPUT>(&fixturePacket)&&type==RID_INPUT&&out&&*size>=sizeof fixturePacket){
        ++packetHits;
        *static_cast<RAWINPUT*>(out)=fixturePacket;
        return sizeof fixturePacket;
    }
    return GetRawInputData(h,type,out,size,header);
}
#define GetRawInputData readPacket
#define SetWindowsHookExW attemptHook
