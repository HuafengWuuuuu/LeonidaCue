#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "cue.hpp"
#include <bcrypt.h>
#include <atomic>
#include <thread>
#include <share.h>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>
#pragma comment(lib,"bcrypt.lib")
namespace lc {
inline std::filesystem::path packageDataDirectory(const std::filesystem::path& module){
    const auto plugins=module.parent_path();
    const auto package=plugins.parent_path();
    std::error_code error;
    if(_wcsicmp(module.filename().c_str(),L"LeonidaAudioBridge.asi")==0&&
       _wcsicmp(plugins.filename().c_str(),L"plugins")==0&&
       std::filesystem::is_regular_file(package/L"vise.mod.json",error))
        return package/L"LeonidaCue";
    return {};
}

// Runtime accepts only the release-provided, version-bound catalog.
// Mapping generation remains a developer-side build step and is never run
// from the game process.
struct CatalogSetup {
    uint32_t status{1};
    std::filesystem::path packageDirectory;
    std::filesystem::path dataDirectory(const std::filesystem::path& root) const{
        return packageDirectory.empty()?root/L"plugins/LeonidaCue":packageDirectory;
    }
    static bool digest(std::ifstream& file,std::string& out,std::stop_token stop){
        if(!file)return false;
        BCRYPT_ALG_HANDLE algorithm{};BCRYPT_HASH_HANDLE hash{};
        DWORD objectSize=0,result=0,hashSize=0;
        if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)!=0)return false;
        bool ok=BCryptGetProperty(algorithm,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&objectSize),sizeof objectSize,&result,0)==0&&
            BCryptGetProperty(algorithm,BCRYPT_HASH_LENGTH,reinterpret_cast<PUCHAR>(&hashSize),sizeof hashSize,&result,0)==0&&
            objectSize&&hashSize==32;
        std::vector<UCHAR> object(ok?objectSize:0),value(ok?hashSize:0);
        if(ok)ok=BCryptCreateHash(algorithm,&hash,object.data(),objectSize,nullptr,0,0)==0;
        std::vector<char> buffer(1024*1024);
        while(ok&&file){
            if(stop.stop_requested()){ok=false;break;}
            file.read(buffer.data(),buffer.size());
            auto count=file.gcount();
            if(count>0)ok=BCryptHashData(hash,reinterpret_cast<PUCHAR>(buffer.data()),ULONG(count),0)==0;
        }
        if(file.bad()||!file.eof())ok=false;
        if(ok)ok=BCryptFinishHash(hash,value.data(),hashSize,0)==0;
        if(hash)BCryptDestroyHash(hash);
        if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);
        if(!ok)return false;
        std::ostringstream text;
        text<<std::hex<<std::setfill('0');
        for(auto byte:value)text<<std::setw(2)<<unsigned(byte);
        out=text.str();
        return true;
    }
    // The script thread only polls. The worker has no access to the HUD or
    // game API and publishes a fully initialized mapping exactly once.
    bool ready(){
        if(status==1)status=result.load(std::memory_order_acquire);
        return status==0;
    }
    void start(const std::filesystem::path& root,cue::Catalog& target){
        if(worker.joinable()||status!=1)return;
        try{
            worker=std::jthread([this,dir=dataDirectory(root),&target](std::stop_token stop){
                uint32_t code=10;
                try{code=verify(dir,target,stop);}catch(...){}
                result.store(code,std::memory_order_release);
            });
        }catch(...){status=10;}
    }
private:
    static uint32_t verify(const std::filesystem::path& dir,cue::Catalog& target,std::stop_token stop){
        auto catalog=dir/L"catalog.bin";
        auto stamp=dir/L"catalog.version";
        // Deny writes and replacement from the header check through mapping.
        std::ifstream binary(catalog,std::ios::binary,_SH_DENYWR);
        char magic[8]{};
        binary.read(magic,sizeof magic);
        std::ifstream version(stamp);
        std::string line;
        std::getline(version,line);
        if(!binary||binary.gcount()!=sizeof magic||std::memcmp(magic,"LC080v1",8)!=0)return 3;
        binary.seekg(0);
        std::istringstream fields(line);
        std::string profile,pack,expected,actual;
        if(!(fields>>profile>>pack>>expected)||profile.rfind("1.0.2.1-",0)!=0||
           expected.size()!=64||!digest(binary,actual,stop)||_stricmp(expected.c_str(),actual.c_str())!=0)return 4;
        if(stop.stop_requested()||!target.open(catalog,stop))return 10;
        return 0;
    }
    std::atomic<uint32_t> result{1};
    // Destroyed first so cancellation and join precede result/target teardown.
    std::jthread worker;
};
}
