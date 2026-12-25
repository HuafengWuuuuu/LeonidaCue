#pragma once
#include <windows.h>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>

namespace caption {
// Static track-name metadata. Admission and lyric timing remain owned by the
// normal audio cue path.
struct SongTitles {
    std::unordered_map<uint32_t,std::wstring> names;
    bool loaded{};
    void load(const std::filesystem::path& path){
        *this={};
        std::error_code ec;
        if(std::filesystem::file_size(path,ec)>256*1024||ec)return;
        std::ifstream file(path,std::ios::binary);
        if(!file)return;
        std::string line;
        std::unordered_map<uint32_t,std::wstring> parsed;
        while(std::getline(file,line)){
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
    std::string withTitle(uint32_t track,const std::string& text,bool separateLine)const{
        auto it=names.find(track);
        if(it==names.end())return text;
        int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,it->second.data(),int(it->second.size()),nullptr,0,nullptr,nullptr);
        if(n<=0)return text;
        std::string title(n,'\0');
        if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,it->second.data(),int(it->second.size()),title.data(),n,nullptr,nullptr))return text;
        return title+(separateLine?"\n":": ")+text;
    }
    size_t size()const{return names.size();}
    bool has(uint32_t track)const{return track&&names.find(track)!=names.end();}
};
}
