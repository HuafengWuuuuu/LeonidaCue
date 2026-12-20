#pragma once
#include <windows.h>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>

namespace caption {
// Only observe the music winner, never change admission or generate a lyric.
struct SongTitles {
    std::unordered_map<uint32_t,std::wstring> names;
    uint64_t candidate{},since{},last{},announced{},until{};
    static constexpr uint64_t settle=160,grace=250,duration=3500;
    void load(const std::filesystem::path& path){
        *this={};
        std::error_code ec;
        if(std::filesystem::file_size(path,ec)>256*1024||ec)return;
        std::ifstream file(path,std::ios::binary);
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
        if(file.eof()&&!file.bad())names.swap(parsed);
    }
    // True only when the HUD needs a new snapshot. The HUD also expires it
    // against its own monotonic clock if the script callback is delayed.
    bool update(uint64_t now,bool enabled,uint32_t station,uint32_t track){
        const auto old=until;
        if(!enabled){
            candidate=announced=until=last=0;
            return old!=0;
        }
        if(now>=until)until=0;
        uint64_t key=station&&track?(uint64_t(station)<<32)|track:0;
        if(!key){
            if(now-last>grace)candidate=until=0;
            return old!=until;
        }
        if(key!=candidate||now-last>grace){
            candidate=key;since=now;until=0;
        }
        last=now;
        if(now-since>=settle&&announced!=key){
            announced=key;
            until=names.contains(track)?now+duration:0;
        }
        return old!=until;
    }
};
}
