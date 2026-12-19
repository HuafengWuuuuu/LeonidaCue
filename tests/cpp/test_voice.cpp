#include "voice_log.hpp"
#include <iostream>
#include <map>
#include <fcntl.h>
#include <io.h>
// Replay a sparse synthetic snapshot. Only read data supplied on stdin.
int main(){
    using namespace voice;
    _setmode(_fileno(stdin),_O_BINARY);
    std::map<P,std::vector<char>> blocks;
    Log log;
    P addr;
    U size;
    while(std::cin.read(reinterpret_cast<char*>(&addr),8)){
        if(!std::cin.read(reinterpret_cast<char*>(&size),4)||size>1000000)return 2;
        if(!addr){
            log.poll(0x140000000,size,L"status.log",[&](P a,auto& result){
                auto it=blocks.upper_bound(a);
                if(it==blocks.begin())return false;
                --it;
                P off=a-it->first;
                if(off+sizeof result>it->second.size())return false;
                std::memcpy(&result,it->second.data()+off,sizeof result);
                return true;
            });
        }else{
            auto& buf=blocks[addr];
            buf.resize(size);
            if(!std::cin.read(buf.data(),size))return 3;
        }
    }
}
