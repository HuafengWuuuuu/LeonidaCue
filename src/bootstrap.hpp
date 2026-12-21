#pragma once
#include <bcrypt.h>
#include <array>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>
#pragma comment(lib,"bcrypt.lib")
namespace lc {
// Runtime accepts only the release-provided, version-bound catalog.
// Mapping generation remains a developer-side build step and is never run
// from the game process.
struct CatalogSetup {
    U status{1};
    static bool digest(const fs::path& path,std::string& out){
        std::ifstream file(path,std::ios::binary);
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
            file.read(buffer.data(),buffer.size());
            auto count=file.gcount();
            if(count>0)ok=BCryptHashData(hash,reinterpret_cast<PUCHAR>(buffer.data()),ULONG(count),0)==0;
        }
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
        if(!binary||binary.gcount()!=sizeof magic||memcmp(magic,"LC080v1",8)!=0){status=3;return false;}
        std::istringstream fields(line);
        std::string profile,pack,expected,actual;
        if(!(fields>>profile>>pack>>expected)||profile.rfind("1.0.2.1-",0)!=0||
           !digest(catalog,actual)||expected.size()!=64||_stricmp(expected.c_str(),actual.c_str())!=0){
            status=4;return false;
        }
        status=0;return true;
    }
};}
