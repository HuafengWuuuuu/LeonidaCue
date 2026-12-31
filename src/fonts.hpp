#pragma once
#include "dwrite_raster.hpp"
#include "hud_style.hpp"
#include <filesystem>
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")

namespace caption {
// Slot numbers are permanent across installs and independent of directory order.
// Registration is private to this process and undone on plug-in shutdown.
struct Fonts {
    struct Face {std::wstring name,label;std::filesystem::path file;};
    // Slot 0 is the bundled Google Noto Sans SC fallback. Slots 1-8 are
    // optional fonts imported by the user into the Mod directory.
    std::array<Face,9> faces{};
    Fonts(){faces[0]={L"Noto Sans SC",L"Noto Sans SC",{}};}
    Fonts(const Fonts&)=delete;
    Fonts& operator=(const Fonts&)=delete;
    void clear(){
        resources.reset();
        for(auto& f:faces)if(!f.file.empty()){
            RemoveFontResourceExW(f.file.c_str(),FR_PRIVATE|FR_NOT_ENUM,nullptr);
            f={};
        }
        faces[0]={L"Noto Sans SC",L"Noto Sans SC",{}};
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
        install(0,dir/L"NotoSansSC-Regular.otf",L"Noto Sans SC");
        for(int i=1;i<int(faces.size());++i)
            install(i,dir/(L"Custom"+std::to_wstring(i)+L".ttf"),L"");
        Gdiplus::GdiplusShutdown(token);
        std::array<std::filesystem::path,9> files;
        for(size_t i=0;i<files.size();++i)files[i]=faces[i].file;
        auto loaded=std::make_shared<TypefaceResources>();
        loaded->direct=DWriteFonts::load(files);
        for(size_t i=0;i<files.size();++i)
            loaded->directUnavailable[i]=!files[i].empty()&&
                (!loaded->direct||!loaded->direct->faces[i].collection);
        resources=std::move(loaded);
    }
    void select(TypefaceBinding& type,int slot)const{
        type.slot=slot>=0&&slot<int(faces.size())&&!faces[slot].label.empty()?slot:0;
        if(faces[type.slot].label.empty())
            for(int i=0;i<int(faces.size());++i)if(!faces[i].label.empty()){type.slot=i;break;}
        type.resources=resources;
        type.family={};
        wcscpy_s(type.family.data(),type.family.size(),faces[type.slot].name.c_str());
        type.fallback={};
        if(!faces[0].file.empty())
            wcscpy_s(type.fallback.data(),type.fallback.size(),faces[0].name.c_str());
    }
    void cycle(TypefaceBinding& type,int dir)const{
        int slot=type.slot,n=int(faces.size());
        bool any=false;for(auto& face:faces)if(!face.label.empty()){any=true;break;}
        if(!any){type.slot=0;type.family={};return;}
        do{slot=(slot+n+dir)%n;}while(faces[slot].label.empty());
        select(type,slot);
    }
private:
    std::shared_ptr<const TypefaceResources> resources;
};
}
