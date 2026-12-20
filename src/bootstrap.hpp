#pragma once
#include <fstream>
#include <string>
namespace lc {
// Runtime accepts only the release-provided, version-bound catalog.
// Mapping generation remains a developer-side build step and is never run
// from the game process.
struct CatalogSetup {
    U status{1};
    bool ready(const fs::path& root){
        if(status!=1)return status==0;
        auto dir=root/L"plugins/LeonidaCue";
        auto catalog=dir/L"catalog.bin";
        auto stamp=dir/L"catalog.version";
        std::ifstream binary(catalog,std::ios::binary);
        char magic[8]{};
        binary.read(magic,sizeof magic);
        std::ifstream version(stamp);
        std::string line;
        std::getline(version,line);
        if(!binary||binary.gcount()!=sizeof magic||memcmp(magic,"LC080v1",8)!=0||
           line.rfind("1.0.2.1-",0)!=0){status=3;return false;}
        status=0;return true;
    }
};}
