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
