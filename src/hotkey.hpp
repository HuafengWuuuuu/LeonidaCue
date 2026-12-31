#pragma once
#include <windows.h>
#include <cwchar>
#include <filesystem>
#include <iterator>
#include <fstream>
#include <string>
#include <string_view>

namespace lc {
struct PanelHotkey {
    int key=VK_OEM_PLUS;
    unsigned mods{};
    std::wstring label=L"=";
    bool invalid{};

    static std::wstring keyName(int vk){
        if((vk>='A'&&vk<='Z')||(vk>='0'&&vk<='9'))return std::wstring(1,wchar_t(vk));
        if(vk>=VK_F1&&vk<=VK_F24)return L"F"+std::to_wstring(vk-VK_F1+1);
        if(vk>=VK_NUMPAD0&&vk<=VK_NUMPAD9)return L"NumPad"+std::to_wstring(vk-VK_NUMPAD0);
        switch(vk){
            case VK_OEM_PLUS:return L"Equals";
            case VK_OEM_MINUS:return L"Minus";
            case VK_OEM_COMMA:return L"Comma";
            case VK_OEM_PERIOD:return L"Period";
            case VK_OEM_1:return L"Semicolon";
            case VK_OEM_2:return L"Slash";
            case VK_OEM_3:return L"Backtick";
            case VK_OEM_4:return L"LeftBracket";
            case VK_OEM_5:return L"Backslash";
            case VK_OEM_6:return L"RightBracket";
            case VK_OEM_7:return L"Quote";
            case VK_HOME:return L"Home";
            case VK_END:return L"End";
            case VK_PRIOR:return L"PageUp";
            case VK_NEXT:return L"PageDown";
            case VK_INSERT:return L"Insert";
            case VK_DELETE:return L"Delete";
            case VK_SPACE:return L"Space";
            case VK_UP:return L"Up";
            case VK_DOWN:return L"Down";
            case VK_LEFT:return L"Left";
            case VK_RIGHT:return L"Right";
            default:return {};
        }
    }
    static std::wstring trim(std::wstring_view s){
        auto i=s.find_first_not_of(L" \t\r");
        return i==s.npos?L"":std::wstring(s.substr(i,s.find_last_not_of(L" \t\r")-i+1));
    }
    static PanelHotkey parse(std::wstring_view s){
        PanelHotkey bad;bad.invalid=true;
        unsigned mask=0;
        for(;;){
            auto sep=s.find(L'+');
            if(sep==s.npos)break;
            auto mod=trim(s.substr(0,sep));
            unsigned flag=!_wcsicmp(mod.c_str(),L"Ctrl")?1:!_wcsicmp(mod.c_str(),L"Alt")?2:
                          !_wcsicmp(mod.c_str(),L"Shift")?4:0;
            if(!flag||(mask&flag))return bad;
            mask|=flag;s.remove_prefix(sep+1);
        }
        auto name=trim(s);
        if(name==L"=")name=L"Equals";
        if(name.empty()||name.find(L'\0')!=name.npos)return bad;
        for(int vk=1;vk<256;++vk){
            auto token=keyName(vk);
            if(_wcsicmp(token.c_str(),name.c_str()))continue;
            if(vk==VK_F4&&(mask&2))return bad;
            PanelHotkey out;
            out.key=vk;out.mods=mask;out.label.clear();
            if(mask&1)out.label+=L"Ctrl+";
            if(mask&2)out.label+=L"Alt+";
            if(mask&4)out.label+=L"Shift+";
            out.label+=vk==VK_OEM_PLUS?L"=":token;
            return out;
        }
        return bad;
    }
    static PanelHotkey load(const std::filesystem::path& file);
    static unsigned modifiers(){
        if((GetAsyncKeyState(VK_LWIN)|GetAsyncKeyState(VK_RWIN))&0x8000)return 8;
        return (GetAsyncKeyState(VK_CONTROL)&0x8000?1u:0u)|
               (GetAsyncKeyState(VK_MENU)&0x8000?2u:0u)|
               (GetAsyncKeyState(VK_SHIFT)&0x8000?4u:0u);
    }
};
// Runtime fields share the same decoding and section rules. GameDir is read
// separately by the offline catalog tool.
struct RuntimeIni {
    PanelHotkey hotkey;
    bool testMode{},perfSampling{};

    static RuntimeIni load(const std::filesystem::path& file){
        // INI names are ASCII. Accept UTF-8 (including BOM), ANSI and UTF-16LE.
        std::ifstream in(file,std::ios::binary);
        if(!in)return {};
        std::string bytes((std::istreambuf_iterator<char>(in)),{});
        std::wstring text;
        if(bytes.starts_with("\xff\xfe")){
            for(size_t i=2;i+1<bytes.size();i+=2)
                text+=wchar_t((unsigned char)bytes[i]|((unsigned char)bytes[i+1]<<8));
        }else{
            if(bytes.starts_with("\xef\xbb\xbf"))bytes.erase(0,3);
            text.assign(bytes.begin(),bytes.end());
        }
        RuntimeIni config;
        bool active=false,hotkeyRead=false,testRead=false,perfRead=false;
        std::wstring_view rest=text;
        while(!rest.empty()){
            const auto e=rest.find(L'\n');
            const auto line=PanelHotkey::trim(rest.substr(0,e));
            if(line.starts_with(L"[")){
                active=!_wcsicmp(line.c_str(),L"[LeonidaCue]");
            }else if(active&&!line.empty()&&line.front()!=L';'&&line.front()!=L'#'){
                const auto sep=line.find(L'=');
                if(sep!=line.npos){
                    const auto name=PanelHotkey::trim(line.substr(0,sep));
                    auto value=PanelHotkey::trim(line.substr(sep+1));
                    if(!hotkeyRead&&!_wcsicmp(name.c_str(),L"PanelHotkey")){
                        config.hotkey=PanelHotkey::parse(value);
                        hotkeyRead=true;
                    }else if(!testRead&&!_wcsicmp(name.c_str(),L"TestMode")){
                        config.testMode=unquote(value)==L"1";
                        testRead=true;
                    }else if(!perfRead&&!_wcsicmp(name.c_str(),L"PerfSampling")){
                        // Keep the profile API's decimal/0x prefix and trailing-text behavior.
                        const auto number=unquote(value);
                        const auto digits=std::wstring_view(number).substr(
                            !number.empty()&&(number[0]==L'+'||number[0]==L'-')?1:0);
                        const int base=digits.starts_with(L"0x")?16:10;
                        config.perfSampling=DWORD(std::wcstoll(number.c_str(),nullptr,base))==1;
                        perfRead=true;
                    }
                }
            }
            if(e==rest.npos)break;
            rest.remove_prefix(e+1);
        }
        return config;
    }
private:
    static std::wstring unquote(const std::wstring& value){
        if(value.size()>=2&&(value.front()==L'"'||value.front()==L'\'')&&value.front()==value.back())
            return value.substr(1,value.size()-2);
        return value;
    }
};

inline PanelHotkey PanelHotkey::load(const std::filesystem::path& file){
    return RuntimeIni::load(file).hotkey;
}
}
