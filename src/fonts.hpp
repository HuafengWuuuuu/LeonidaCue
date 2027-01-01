#pragma once
#include "hud_style.hpp"
#include <filesystem>
#include <fstream>
#include <span>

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
        if(!bundledBold.empty()){
            RemoveFontResourceExW(bundledBold.c_str(),FR_PRIVATE|FR_NOT_ENUM,nullptr);
            bundledBold.clear();
        }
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
        const auto directory=std::filesystem::absolute(dir,ec);
        if(ec||!std::filesystem::is_directory(directory,ec))return;
        auto install=[&](int i,const std::filesystem::path& file,const std::wstring& label){
            auto name=fontFamily(file);
            if(name.empty())return;
            Face face{name,label.empty()?name:label,file};
            if(AddFontResourceExW(file.c_str(),FR_PRIVATE|FR_NOT_ENUM,nullptr))
                faces[i]=std::move(face);
        };
        install(0,directory/L"NotoSansSC-Regular.otf",L"Noto Sans SC");
        if(!faces[0].file.empty()){
            auto bold=directory/bundledBoldFilename;
            if(std::filesystem::is_regular_file(bold,ec)&&
               AddFontResourceExW(bold.c_str(),FR_PRIVATE|FR_NOT_ENUM,nullptr))
                bundledBold=std::move(bold);
        }
        for(int i=1;i<int(faces.size());++i)
            install(i,directory/(L"Custom"+std::to_wstring(i)+L".ttf"),L"");
        TypefaceResources::Files files;
        for(size_t i=0;i<files.size();++i)files[i]=faces[i].file;
        resources=std::make_shared<TypefaceResources>(std::move(files));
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
    static uint16_t be16(const uint8_t* data){
        return uint16_t(unsigned(data[0])<<8|data[1]);
    }
    static uint32_t be32(const uint8_t* data){
        return uint32_t(be16(data))<<16|be16(data+2);
    }

    struct FontFile {
        std::ifstream input;
        size_t size;

        bool read(size_t offset,std::span<uint8_t> bytes){
            if(offset>size||bytes.size()>size-offset)return false;
            input.seekg(std::streamoff(offset));
            return bool(input.read(reinterpret_cast<char*>(bytes.data()),bytes.size()));
        }
    };

    static std::wstring decodeName(std::span<const uint8_t> bytes,bool macRoman){
        std::wstring name;
        if(macRoman){
            if(bytes.size()>=LF_FACESIZE)return {};
            wchar_t buffer[LF_FACESIZE]{};
            const int length=MultiByteToWideChar(10000,0,reinterpret_cast<const char*>(bytes.data()),
                                                 int(bytes.size()),buffer,LF_FACESIZE);
            name.assign(buffer,length);
        }else{
            if(bytes.size()%2||bytes.size()/2>=LF_FACESIZE)return {};
            for(size_t i=0;i<bytes.size();i+=2)name.push_back(wchar_t(be16(bytes.data()+i)));
        }
        if(name.find(L'\0')!=std::wstring::npos)return {};
        return name;
    }

    static std::wstring readNames(FontFile& file,size_t offset,size_t length,LANGID locale){
        // The storage offset, string offsets and string lengths are all 16-bit.
        if(length<6||offset>file.size||length>file.size-offset)return {};
        std::vector<uint8_t> data(std::min(length,size_t(3)*UINT16_MAX));
        if(!file.read(offset,data)||be16(data.data())>1)return {};
        const size_t count=be16(data.data()+2),storage=be16(data.data()+4);
        if(storage<6+12*count||storage>data.size())return {};
        std::wstring family;
        int best=-1;
        for(size_t i=0;i<count;++i){
            const auto* record=data.data()+6+12*i;
            const auto platform=be16(record),encoding=be16(record+2);
            const auto language=be16(record+4),kind=be16(record+6);
            const bool macRoman=platform==1&&encoding==0;
            if((kind!=1&&kind!=16)||(platform!=3&&platform!=0&&!macRoman))continue;
            // GDI uses the legacy family name; prefer its Windows UI language.
            int rank=(kind==1?16:0)+(platform==3?8:platform==0?4:0);
            if(platform==3){
                if(language==locale)rank+=3;
                else if(language==0x0409)rank+=2;
            }
            if(rank<=best)continue;
            const size_t bytes=be16(record+8),start=storage+be16(record+10);
            if(!bytes||start>data.size()||bytes>data.size()-start)continue;
            auto name=decodeName(std::span(data).subspan(start,bytes),macRoman);
            if(name.empty())continue;
            family=std::move(name);
            best=rank;
        }
        return family;
    }

    static std::wstring faceFamily(FontFile& file,size_t offset,LANGID locale){
        std::array<uint8_t,12> header{};
        if(!file.read(offset,header))return {};
        const auto signature=be32(header.data());
        if(signature!=0x00010000&&signature!=0x4f54544f&&
           signature!=0x74727565&&signature!=0x74797031)return {};
        std::vector<uint8_t> tables(size_t(be16(header.data()+4))*16);
        if(tables.empty()||!file.read(offset+header.size(),tables))return {};
        for(size_t i=0;i<tables.size();i+=16){
            const auto* table=tables.data()+i;
            if(be32(table)==0x6e616d65)
                return readNames(file,be32(table+8),be32(table+12),locale);
        }
        return {};
    }

    static std::wstring fontFamily(const std::filesystem::path& path){
        std::error_code ec;
        const auto size=std::filesystem::file_size(path,ec);
        if(ec||size<12||size>24*1024*1024)return {};
        FontFile file{std::ifstream(path,std::ios::binary),size_t(size)};
        std::array<uint8_t,12> header{};
        if(!file.read(0,header))return {};
        const auto locale=GetUserDefaultUILanguage();
        if(be32(header.data())!=0x74746366)return faceFamily(file,0,locale);

        // A TTC can offer several families. Keep one selectable GDI family per slot.
        const auto count=be32(header.data()+8);
        if(!count||count>(file.size-header.size())/4)return {};
        std::vector<uint8_t> offsets(size_t(count)*4);
        if(!file.read(header.size(),offsets))return {};
        std::wstring family;
        for(size_t i=0;i<offsets.size();i+=4){
            auto name=faceFamily(file,be32(offsets.data()+i),locale);
            if(!name.empty()&&(family.empty()||name<family))family=std::move(name);
        }
        return family;
    }

    std::filesystem::path bundledBold;
    std::shared_ptr<const TypefaceResources> resources;
};
}
