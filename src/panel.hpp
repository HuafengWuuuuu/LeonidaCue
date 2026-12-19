#pragma once
#include <format>
namespace lc {
struct MenuInput {
    using Set=void(VISE_CALL*)(int);
    Set capture{},menuOpen{};
    bool owns{},pressed{},escape{};
    menu::Pointer pos;
    menu::Hit drag;
    struct Point{float x{},y{};} start;
    caption::Anchor original;
    bool tools{};
    void release(){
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
};
}
