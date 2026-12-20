#pragma once
#include "hud.hpp"
#include <filesystem>
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")

namespace caption {
// Slot numbers are permanent across installs and independent of directory order.
// Registration is private to this process and undone on plug-in shutdown.
struct Fonts {
    struct Face {std::wstring name,label;std::filesystem::path file;};
    // Five supported choices are fixed in this order. All five are read from
    // the Mod's private fonts directory and are prepared automatically by the
    // installer or can be imported into that directory.
    std::array<Face,13> faces{};
    Fonts(){
        faces[0]={L"MiSans",L"MiSans"};
        faces[1]={L"Microsoft YaHei UI",L"微软雅黑"};
        faces[2]={L"SimSun",L"宋体"};
        faces[3]={L"LXGWWenKaiGBLite",L"霞鹜文楷 GB 轻便版"};
        faces[4]={L"ChillRoundGothic",L"寒蝉圆黑体"};
    }
    Fonts(const Fonts&)=delete;
    Fonts& operator=(const Fonts&)=delete;
    void clear(){
        for(auto& f:faces)if(!f.file.empty()){
            RemoveFontResourceExW(f.file.c_str(),FR_PRIVATE|FR_NOT_ENUM,nullptr);
            f={};
        }
        faces[0]={L"MiSans",L"MiSans"};
        faces[1]={L"Microsoft YaHei UI",L"微软雅黑"};
        faces[2]={L"SimSun",L"宋体"};
        faces[3]={L"LXGWWenKaiGBLite",L"霞鹜文楷 GB 轻便版"};
        faces[4]={L"ChillRoundGothic",L"寒蝉圆黑体"};
    }
    ~Fonts(){clear();}
    void load(const std::filesystem::path& dir){
        clear();
        std::error_code ec;
        if(!std::filesystem::is_directory(dir,ec))return;
        ULONG_PTR token{};
        Gdiplus::GdiplusStartupInput input;
        if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok)return;
        auto install=[&](int i,const std::filesystem::path& file,const std::wstring& label){
            auto size=std::filesystem::file_size(file,ec);
            if(ec||size<12||size>24*1024*1024)return;
            Gdiplus::PrivateFontCollection fonts;
            Gdiplus::FontFamily family;
            wchar_t name[LF_FACESIZE]{};int count=0;
            if(fonts.AddFontFile(file.c_str())!=Gdiplus::Ok||
               fonts.GetFamilies(1,&family,&count)!=Gdiplus::Ok||count!=1||
               family.GetFamilyName(name)!=Gdiplus::Ok||!*name||
               !AddFontResourceExW(file.c_str(),FR_PRIVATE|FR_NOT_ENUM,nullptr))return;
            faces[i]={name,label.empty()?name:label,file};
        };
        auto installFixed=[&](int i,const std::filesystem::path& file,const wchar_t* family,const wchar_t* label){
            auto size=std::filesystem::file_size(file,ec);
            if(ec||size<12||size>24*1024*1024)return;
            if(!AddFontResourceExW(file.c_str(),FR_PRIVATE|FR_NOT_ENUM,nullptr))return;
            faces[i]={family,label,file};
        };
        auto local=[&](int slot,const wchar_t* file,const wchar_t* label){
            auto path=dir/file;
            if(std::filesystem::exists(path,ec)){
                if(slot==0)installFixed(slot,path,L"MiSans",label);
                else if(slot==1)installFixed(slot,path,L"Microsoft YaHei UI",label);
                else installFixed(slot,path,L"SimSun",label);
            }
        };
        local(0,L"MiSans.ttf",L"MiSans");
        local(1,L"MicrosoftYaHeiUI.ttf",L"微软雅黑");
        local(2,L"SimSun.ttf",L"宋体");
        if(faces[0].file.empty())local(0,L"MiSans-Regular.ttf",L"MiSans");
        for(int i=3;i<int(faces.size());++i){
            auto file=dir/(i==3?L"LXGWWenKaiGBLite-Regular.ttf":i==4?L"ChillRoundGothic-Regular.ttf":
                L"Custom"+std::to_wstring(i-4)+L".ttf");
            install(i,file,i==3?L"霞鹜文楷 GB 轻便版":i==4?L"寒蝉圆黑体":L"");
        }
        Gdiplus::GdiplusShutdown(token);
    }
    void select(Typeface& type,int slot)const{
        type.slot=slot>=0&&slot<int(faces.size())&&!faces[slot].label.empty()?slot:0;
        type.family={};
        wcscpy_s(type.family.data(),type.family.size(),faces[type.slot].name.c_str());
    }
    void cycle(Typeface& type,int dir)const{
        int slot=type.slot,n=int(faces.size());
        do{slot=(slot+n+dir)%n;}while(faces[slot].label.empty());
        select(type,slot);
    }
};
}
