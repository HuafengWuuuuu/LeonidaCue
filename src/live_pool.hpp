#pragma once
#include "game_offsets.hpp"
#include "capture_io.hpp"
#include "vq_probe.hpp"
#include <bit>
#include <limits>

namespace lc::live_pool {
enum class Bucket : U {
    Other, PoolSnapshot, NodeWindow, DecoderMeta, StringRead, Spatial,
    RadioTable, MixProbe, NearbyList, OverheadWorld, NativeOutput, Count
};

struct ReadProfile {
    struct Totals {
        P calls{},failures{},bytes{},elapsedUs{};
        P logicalReads{},logicalFailed{},requestedBytes{};
    };
    std::array<Totals,static_cast<size_t>(Bucket::Count)> buckets{};
    enum Decoder : U {Stem,Standalone,Route,SilentRecheck,RetryFallback,BeforeObserve,DecoderCount};
    struct Timing { P calls{},elapsedUs{}; };
    std::array<Timing,DecoderCount> decoder{};
    struct Nodes {
        std::array<P,8> runs{};
        std::array<P,3> batches{}; // 2, 3, 4+ slots
        std::array<P,4> wideBatches{}; // 5 through 8 slots
        P bridgedGaps{};
        P batchBytes{},minSpan{},maxSpan{},singleFallback{},headers{},unknownVtable{},filtered{};
        U minStride{},maxStride{};
    } nodes;
    vq_probe::Observer* vqObserver{};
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

inline P profileUs(){
    return diagnosticUs();
}

struct DecoderTimer {
    ReadProfile::Timing* totals;
    P began{};
    explicit DecoderTimer(ReadProfile::Decoder id)
        :totals(activeProfile?&activeProfile->decoder[id]:nullptr){
        if(totals)began=profileUs();
    }
    ~DecoderTimer(){
        if(!totals)return;
        ++totals->calls;
        totals->elapsedUs+=profileUs()-began;
    }
};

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
        ++totals.logicalReads;
        totals.logicalFailed+=!ok;
        totals.requestedBytes+=size;
        if constexpr(bucket==Bucket::NodeWindow||bucket==Bucket::RadioTable){
            if(auto* observer=profile->vqObserver){
                constexpr auto target=bucket==Bucket::NodeWindow?vq_probe::Target::NodeWindow
                                                                 :vq_probe::Target::RadioTable;
                const P probeBegan=profileUs();
                observer->observe(target,addr,size,ok);
                observer->addElapsed(profileUs()-probeBegan);
            }
        }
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
    if(addr>0xffff&&addr<0x800000000000ull-size)return rpm<bucket>(addr,out,size);
    if(auto* profile=activeProfile){
        auto& totals=profile->buckets[static_cast<size_t>(bucket)];
        ++totals.logicalReads;
        ++totals.logicalFailed;
        totals.requestedBytes+=size;
    }
    return false;
}
template<Bucket bucket=Bucket::Other>
inline bool read(P addr,auto& v){return readBytes<bucket>(addr,&v,sizeof(v));}
// Share the full snapshot among active type-0 sources on one page.
// Identity, progress and route rechecks still read live.
struct NodeWindow {
    B bytes[4096];
    U first{},end{};
    bool bridgeSamePageGaps=false;
    bool get(const Pool& pool,const Block<256>& bits,const Block<2048>& types,
             U j,Block<game_offsets::node::snapshot_span>& node,auto reader){
        if(j<first||j>=end){
            const U count=std::min(pool.count,U(types.bytes.size()));
            if(j>=count)return false;
            constexpr P maxAddress=(std::numeric_limits<P>::max)();
            const P nodeOffset=P(j)*pool.stride;
            if(nodeOffset>maxAddress-pool.base)return false;
            const P address=pool.base+nodeOffset;
            if(address>maxAddress-(sizeof node-1))return false;

            U lastActive=j,gaps=0;
            size_t span=sizeof node;
            const size_t remaining=sizeof bytes-(address%sizeof bytes);
            if(sizeof node<=remaining&&pool.stride>=sizeof node){
                const size_t lastOffset=remaining-sizeof node;
                size_t offset=pool.stride;
                for(U k=j+1;k<count&&offset<=lastOffset;++k,offset+=pool.stride){
                    if(!(bits.bytes[k/8]&(1u<<(k%8)))||types.bytes[k]!=0){
                        if(!bridgeSamePageGaps)break;
                        continue;
                    }
                    gaps+=k-lastActive-1;
                    lastActive=k;
                    span=offset+sizeof node;
                }
            }
            first=j;end=lastActive+1;
            const bool batch=lastActive>j;
            if(batch&&activeProfile){
                auto& stats=activeProfile->nodes;
                const U width=end-j;
                ++stats.batches[std::min(width,4u)-2];
                if(width>4)++stats.wideBatches[width-5];
                stats.bridgedGaps+=gaps;
                stats.batchBytes+=span;
                stats.minSpan=stats.minSpan?std::min(stats.minSpan,P(span)):span;
                stats.maxSpan=std::max(stats.maxSpan,P(span));
            }
            if(!batch||!reader(address,bytes,span)){
                if(batch&&activeProfile)++activeProfile->nodes.singleFallback;
                first=end=j+1;
                return reader(address,&node,sizeof node);
            }
        }
        std::memcpy(&node,bytes+size_t(j-first)*pool.stride,sizeof node);
        return true;
    }
};

// Count complete runs of adjacent active sources on the same page.
struct NodeRuns {
    ReadProfile::Nodes* stats;
    U stride,previous{},length{};
    P page{};
    NodeRuns(ReadProfile::Nodes* stats,U stride):stats(stats),stride(stride){
        if(!stats)return;
        stats->minStride=stats->minStride?std::min(stats->minStride,stride):stride;
        stats->maxStride=std::max(stats->maxStride,stride);
    }
    void add(U index,P address){
        const P currentPage=address/4096;
        const bool fits=address%4096<=4096-game_offsets::node::snapshot_span;
        if(length&&(index!=previous+1||currentPage!=page||!fits))finish();
        ++length;
        previous=index;
        page=currentPage;
        if(!fits)finish();
    }
    void finish(){
        if(length)++stats->runs[std::min(length,8u)-1];
        length=0;
    }
    ~NodeRuns(){finish();}
};

struct PoolSnapshot {
    Pool pool{};
    Block<256> bits;
    Block<2048> types;
    P banks{};

    bool load(P base){
        constexpr auto bucket=Bucket::PoolSnapshot;
        return read<bucket>(base+game_offsets::audio::node_pool,pool)&&pool.base&&pool.count&&pool.count<=2048&&
            pool.stride>=512&&pool.stride<=65536&&read<bucket>(base+game_offsets::audio::active_nodes,bits)&&
            read<bucket>(base+game_offsets::audio::active_nodes+game_offsets::audio::node_kinds_delta,types)&&read<bucket>(base+game_offsets::audio::bank_table,banks)&&banks;
    }
    ActiveSources active()const{return {bits,pool.count};}
};
}
