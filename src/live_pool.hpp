#pragma once
#include "capture_io.hpp"
#include <bit>

namespace lc::live_pool {
// The 2048-slot snapshot is little-endian. Skip empty groups without
// changing the order of active sources or the cadence of the scan.
struct ActiveSources {
    const Block<256>& bits;
    U count,offset{};
    uint64_t word{};
    bool next(U& index){
        while(!word){
            if(offset>=count)return false;
            word=bits.at<uint64_t>(offset/8);
            offset+=64;
        }
        index=offset-64+std::countr_zero(word);
        word&=word-1;
        return index<count;
    }
};
inline bool readBytes(P addr,void* out,size_t size){
    SIZE_T n{};
    return addr>0xffff&&addr<0x800000000000ull-size&&
        ReadProcessMemory(GetCurrentProcess(),(void*)addr,out,size,&n)&&n==size;
}
inline bool read(P addr,auto& v){return readBytes(addr,&v,sizeof(v));}
// Share the first header read only among adjacent active sources on
// one page. All identity, progress and route rechecks still read live.
struct NodeWindow {
    B bytes[4096];
    U first{},end{};
    bool get(const Pool& pool,const Block<256>& bits,const Block<2048>& types,
             U j,Block<0x200>& node,auto reader){
        if(j<first||j>=end){
            P address=pool.base+P(j)*pool.stride;
            first=j;end=j+1;
            size_t span=sizeof node;
            const size_t remaining=sizeof bytes-(address%sizeof bytes);
            while(end<pool.count&&end-j<4&&span+pool.stride<=remaining&&
                  (bits.bytes[end/8]&(1u<<(end%8)))&&types.bytes[end]==0){
                ++end;span+=pool.stride;
            }
            if(end==j+1||!reader(address,bytes,span)){
                first=end=j+1;
                return reader(address,&node,sizeof node);
            }
        }
        std::memcpy(&node,bytes+(j-first)*pool.stride,sizeof node);
        return true;
    }
};

struct PoolSnapshot {
    Pool pool{};
    Block<256> bits;
    Block<2048> types;
    P banks{};

    bool load(P base){
        return read(base+0x9af29f8,pool)&&pool.base&&pool.count&&pool.count<=2048&&
            pool.stride>=512&&pool.stride<=65536&&read(base+0x9aeb630,bits)&&
            read(base+0x9aeb630+0xaa8,types)&&read(base+0xa9246e8,banks)&&banks;
    }
    ActiveSources active()const{return {bits,pool.count};}
};
}
