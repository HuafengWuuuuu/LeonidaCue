#pragma once
#include "capture_io.hpp"
#include <bit>

namespace lc::live_pool {
enum class Bucket : U {
    Other, PoolSnapshot, NodeWindow, DecoderMeta, StringRead, Spatial,
    RadioTable, MixProbe, NearbyList, OverheadWorld, NativeOutput, Count
};

struct ReadProfile {
    struct Totals { P calls{},failures{},bytes{},elapsedUs{}; };
    std::array<Totals,static_cast<size_t>(Bucket::Count)> buckets{};
};
inline thread_local ReadProfile* activeProfile{};
struct ReadScope {
    ReadProfile* previous=activeProfile;
    bool changed;
    explicit ReadScope(ReadProfile* active):changed(active!=previous){
        if(changed)activeProfile=active;
    }
    ~ReadScope(){if(changed)activeProfile=previous;}
};

#ifdef LC_TEST
inline thread_local P(*testProfileClock)(){};
#endif
inline P profileUs(){
#ifdef LC_TEST
    if(testProfileClock)return testProfileClock();
#endif
    return us();
}

template<Bucket bucket>
inline bool rpm(P addr,void* out,size_t size){
    SIZE_T n{};
    if(auto* profile=activeProfile){
        const P began=profileUs();
        const bool ok=ReadProcessMemory(GetCurrentProcess(),(void*)addr,out,size,&n)&&n==size;
        const P elapsed=profileUs()-began;
        auto& totals=profile->buckets[static_cast<size_t>(bucket)];
        ++totals.calls;
        totals.failures+=!ok;
        // Count actual transfer, including bytes returned by a partial read.
        totals.bytes+=n;
        totals.elapsedUs+=elapsed;
        return ok;
    }
    return ReadProcessMemory(GetCurrentProcess(),(void*)addr,out,size,&n)&&n==size;
}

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
template<Bucket bucket=Bucket::Other>
inline bool readBytes(P addr,void* out,size_t size){
    return addr>0xffff&&addr<0x800000000000ull-size&&rpm<bucket>(addr,out,size);
}
template<Bucket bucket=Bucket::Other>
inline bool read(P addr,auto& v){return readBytes<bucket>(addr,&v,sizeof(v));}
// Share the first header read among nearby active sources on one page.
// All identity, progress and route rechecks still read live.
struct NodeWindow {
    B bytes[4096];
    U first{},end{};
    size_t headerSize{};
    bool get(const Pool& pool,const Block<256>& bits,const Block<2048>& types,
             U j,Block<0x200>& node,auto reader,P sourceTable=0){
        const P address=pool.base+P(j)*pool.stride;
        if(j<first||j>=end){
            first=j;end=j+1;
            const size_t remaining=sizeof bytes-(address%sizeof bytes);
            // Only the verified standalone layout uses the shorter prefix.
            // Keep full reads for page edges and unfamiliar vtables.
            headerSize=sourceTable&&sizeof node<=remaining?0x118:sizeof node;
            for(U next=j+1;next<pool.count&&next-j<4;++next){
                if(P(next-j)*pool.stride+sizeof node>remaining)break;
                if(!(bits.bytes[next/8]&(1u<<(next%8))))continue;
                if(types.bytes[next]!=0)break;
                end=next+1;
            }
            const size_t span=P(end-j-1)*pool.stride+headerSize;
            if((end==j+1&&headerSize==sizeof node)||!reader(address,bytes,span)){
                first=end=j+1;
                return reader(address,&node,sizeof node);
            }
        }
        const B* header=bytes+P(j-first)*pool.stride;
        if(headerSize!=sizeof node){
            P table{};
            std::memcpy(&table,header,sizeof table);
            if(table!=sourceTable)return reader(address,&node,sizeof node);
            std::memset(node.bytes.data()+headerSize,0,sizeof node-headerSize);
        }
        std::memcpy(&node,header,headerSize);
        return true;
    }
};

struct PoolSnapshot {
    Pool pool{};
    Block<256> bits;
    Block<2048> types;
    P banks{};

    bool load(P base){
        constexpr auto bucket=Bucket::PoolSnapshot;
        return read<bucket>(base+0x9af29f8,pool)&&pool.base&&pool.count&&pool.count<=2048&&
            pool.stride>=512&&pool.stride<=65536&&read<bucket>(base+0x9aeb630,bits)&&
            read<bucket>(base+0x9aeb630+0xaa8,types)&&read<bucket>(base+0xa9246e8,banks)&&banks;
    }
    ActiveSources active()const{return {bits,pool.count};}
};
}
