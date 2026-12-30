#pragma once
#include <windows.h>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <unordered_map>

namespace caption {
// Static track-name metadata. Admission and lyric timing remain owned by the
// normal audio cue path.
struct SongTitles {
    std::unordered_map<uint32_t,std::wstring> names;
    bool loaded{};
    static std::string nativePrefix(std::string_view name){
        // Match the native radio speaker prefix used by cue::Catalog.
        return "~HC_0x20D8288E~"+std::string(name)+":~s~ ";
    }
    void load(const std::filesystem::path& path){
        // Replacing the table also replaces its cache, even on a failed load.
        *this={};
        std::error_code ec;
        if(std::filesystem::file_size(path,ec)>256*1024||ec)return;
        std::ifstream file(path,std::ios::binary);
        if(!file)return;
        std::string line;
        std::unordered_map<uint32_t,std::wstring> parsed;
        bool firstLine=true;
        while(std::getline(file,line)){
            if(firstLine&&line.starts_with("\xef\xbb\xbf"))line.erase(0,3);
            firstLine=false;
            if(!file.eof()&&!line.empty()&&line.back()=='\r')line.pop_back();
            if(line.size()<10||line.size()>512||line[8]!='\t')return;
            uint32_t id{};
            auto r=std::from_chars(line.data(),line.data()+8,id,16);
            if(r.ec!=std::errc{}||r.ptr!=line.data()+8||!id)return;
            std::wstring name(line.size()-9,0);
            int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,line.data()+9,int(name.size()),name.data(),int(name.size()));
            if(n<=0||n>128)return;
            name.resize(n);
            for(auto ch:name)if(ch<32||ch==L'~')return;
            if(!parsed.emplace(id,std::move(name)).second)return;
        }
        if(file.eof()&&!file.bad()){
            names.swap(parsed);
            loaded=true;
        }
    }
    std::string withTitle(uint32_t track,const std::string& text,bool separateLine,bool nativeColor=false)const{
        if(!track)return text;
        auto it=names.find(track);
        if(it==names.end())return text;
        // The public map can be edited without loading a new table.
        if(cached.track!=track||cached.wide!=it->second)
            cached={track,it->second,toUtf8(it->second)};
        if(cached.utf8.empty())return text;
        if(nativeColor)return nativePrefix(cached.utf8)+text;
        return cached.utf8+(separateLine?"\n":": ")+text;
    }
    size_t size()const{return names.size();}
    bool has(uint32_t track)const{return track&&names.find(track)!=names.end();}

private:
    struct CachedTitle {
        uint32_t track{};
        std::wstring wide;
        std::string utf8;
    };
    mutable CachedTitle cached;

    static std::string toUtf8(const std::wstring& name){
        int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,name.data(),int(name.size()),nullptr,0,nullptr,nullptr);
        if(n<=0)return {};
        std::string title(n,'\0');
        if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,name.data(),int(name.size()),title.data(),n,nullptr,nullptr))return {};
        return title;
    }
};
}
