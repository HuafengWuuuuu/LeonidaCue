#pragma once
#include "perf_ring.hpp"
#include "cue.hpp"
#include <limits>
#include <numeric>
#include <span>

namespace lc::vq_probe {
enum class Target {NodeWindow,RadioTable};
inline constexpr std::array<unsigned,4> capacities{8,16,32,64};
inline constexpr std::array<P,3> ttlMs{0,50,200}; // 0 expires at the next scan.

struct Region {
    P base{},end{},allocBase{};
    DWORD protect{},state{};
    bool contains(P addr)const{return base<=addr&&addr<end;}
    bool readable()const{
        if(state!=MEM_COMMIT||(protect&PAGE_GUARD))return false;
        switch(protect&0xff){
        case PAGE_READONLY: case PAGE_READWRITE: case PAGE_WRITECOPY:
        case PAGE_EXECUTE_READ: case PAGE_EXECUTE_READWRITE: case PAGE_EXECUTE_WRITECOPY:
            return true;
        default:
            return false;
        }
    }
    bool operator==(const Region&)const=default;
};

struct Summary {
    P requests{},vqCalls{},vqTicks{},readableCommit{},crossRegion{},
      unreadableOrGuard{},queryFailed{},protectChanges{},layoutChanges{};
    // Queried region sizes: <=4 KiB, <=64 KiB, <=2 MiB, larger.
    std::array<P,4> regionSizes{};
};
struct CacheCounts {
    P sameScanHits{},crossScanHits{},fallbacks{};
};

// The real metadata is checked once per scan per resident region. Each
// simulated policy has its own LRU, with expiry measured from the last fill.
// A hit on the starting address skips the modeled VQ even if the request
// crosses a boundary. Such requests still count as RPM fallbacks.
class Observer {
    struct Entry {
        Region region;
        P used{},scan{},filledMs{};
    };
    struct BucketState {
        Summary summary;
        std::array<Entry,capacities.back()> verified{};
        static constexpr auto modelSlots=std::accumulate(capacities.begin(),capacities.end(),size_t{});
        std::array<std::array<Entry,modelSlots>,ttlMs.size()> models{};
        std::array<std::array<CacheCounts,capacities.size()>,ttlMs.size()> counts{};
    };
    std::array<BucketState,2> buckets{};
    P hz=perf::frequency(),scan{},nowMs{},tickUs{};
    P sequence{};

    static Entry* find(std::span<Entry> cache,P addr){
        for(auto& entry:cache)if(entry.region.contains(addr))return &entry;
        return nullptr;
    }
    void store(std::span<Entry> cache,Region region,P used,bool verified=false){
        Entry* oldest=&cache.front();
        for(auto& entry:cache){
            const auto& old=entry.region;
            // Keep older partial overlaps in the verified table. If a
            // region splits, its other part still has a comparison baseline.
            if((verified?region.base<=old.base&&old.end<=region.end
                        :old.base<region.end&&region.base<old.end))entry={};
            if(entry.used<oldest->used)oldest=&entry;
        }
        *oldest={region,used,scan,nowMs};
    }
    Region verify(BucketState& bucket,P addr,P used){
        Entry* previous=nullptr;
        for(auto& entry:bucket.verified){
            if(entry.region.contains(addr)&&(!previous||entry.scan>previous->scan))previous=&entry;
        }
        if(previous&&previous->scan==scan){
            previous->used=used;
            return previous->region;
        }
        MEMORY_BASIC_INFORMATION mbi{};
        const P began=perf::counter();
        const auto size=VirtualQuery(reinterpret_cast<const void*>(addr),&mbi,sizeof mbi);
        bucket.summary.vqTicks+=perf::counter()-began;
        ++bucket.summary.vqCalls;
        const P base=reinterpret_cast<P>(mbi.BaseAddress);
        if(size!=sizeof mbi||mbi.RegionSize>(std::numeric_limits<P>::max)()-base){
            if(previous)*previous={};
            return {};
        }
        const Region region{base,base+mbi.RegionSize,reinterpret_cast<P>(mbi.AllocationBase),
                            mbi.Protect,mbi.State};
        if(!region.contains(addr)){
            if(previous)*previous={};
            return {};
        }
        if(previous){
            bucket.summary.protectChanges+=previous->region.protect!=region.protect;
            bucket.summary.layoutChanges+=previous->region!=region;
        }
        const auto bytes=region.end-region.base;
        ++bucket.summary.regionSizes[bytes<=4096?0:bytes<=65536?1:bytes<=2097152?2:3];
        store(bucket.verified,region,used,true);
        return region;
    }

public:
    void beginScan(P now){
        ++scan;
        nowMs=now;
        tickUs=0;
    }
    void addElapsed(P us){tickUs+=us;}
    P elapsed()const{return tickUs;}
    const Summary& summary(Target target)const{return buckets[size_t(target)].summary;}
    const CacheCounts& cache(Target target,size_t ttl,size_t capacity)const{
        return buckets[size_t(target)].counts[ttl][capacity];
    }

    void observe(Target target,P addr,size_t size,bool rpmOk){
        auto& bucket=buckets[size_t(target)];
        auto& stats=bucket.summary;
        // Window resets leave cache history and LRU ordering intact.
        const P used=++sequence;
        ++stats.requests;
        const bool valid=size&&size<=(std::numeric_limits<P>::max)()-addr;
        const P end=valid?addr+size:addr;
        const Region first=valid?verify(bucket,addr,used):Region{};
        const bool cross=first.end&&end>first.end;
        bool unreadable=false,queryFailed=!first.end;
        for(Region region=first;region.end;){
            unreadable|=!region.readable();
            if(region.end>=end)break;
            region=verify(bucket,region.end,used);
            queryFailed|=!region.end;
        }
        stats.crossRegion+=cross;
        stats.unreadableOrGuard+=unreadable;
        stats.queryFailed+=queryFailed;
        stats.readableCommit+=!unreadable&&!queryFailed;
        const bool fallback=cross||unreadable||queryFailed||!rpmOk;
        for(size_t t=0;t<ttlMs.size();++t){
            size_t offset=0;
            for(size_t c=0;c<capacities.size();++c){
                auto model=std::span(bucket.models[t]).subspan(offset,capacities[c]);
                offset+=capacities[c];
                auto& counts=bucket.counts[t][c];
                auto* entry=valid?find(model,addr):nullptr;
                const bool sameScan=entry&&entry->scan==scan;
                const bool hit=sameScan||(entry&&ttlMs[t]&&nowMs-entry->filledMs<ttlMs[t]);
                bool stale=false;
                if(hit){
                    counts.sameScanHits+=sameScan;
                    counts.crossScanHits+=!sameScan;
                    entry->used=used;
                    stale=entry->region!=first;
                }else if(first.end)store(model,first,used);
                counts.fallbacks+=fallback||stale;
            }
        }
    }

    // TSV: handle = bucket, asset = metric, cue = capacity, pos = TTL ms.
    // q is the VQ miss rate, f is the observed fallback rate. A request
    // can contribute to both when querying still leads to RPM.
    void report(cue::Trace& trace,Target target,U bucketId){
        auto& bucket=buckets[size_t(target)];
        const auto& s=bucket.summary;
        cue::Choice row;
        auto emit=[&](const char* event,const char* metric,P value){
            row.id=metric;
            trace.event(event,row,bucketId,value);
        };
        auto total=[&](const char* metric,P value){emit("vq_probe_summary",metric,value);};
        total("requests",s.requests);
        if(!s.requests)return;
        auto ppm=[&](P count){return count*1000000/s.requests;};
        total("vq_calls",s.vqCalls);
        total("vq_us",hz?perf::micros(s.vqTicks,hz):0);
        total("readable_commit",s.readableCommit);
        total("readable_ppm",ppm(s.readableCommit));
        total("cross_region",s.crossRegion);
        total("unreadable_or_guard",s.unreadableOrGuard);
        total("query_failed",s.queryFailed);
        total("protect_changes",s.protectChanges);
        total("layout_changes",s.layoutChanges);
        constexpr std::array names{"region_le_4k","region_le_64k","region_le_2m","region_gt_2m"};
        for(size_t i=0;i<names.size();++i)total(names[i],s.regionSizes[i]);
        for(size_t t=0;t<ttlMs.size();++t){
            row.position=U(ttlMs[t]);
            for(size_t c=0;c<capacities.size();++c){
                row.cue=capacities[c];
                auto& counts=bucket.counts[t][c];
                auto metric=[&](const char* name,P value){emit("vq_probe_cache",name,value);};
                metric("same_scan_hits",counts.sameScanHits);
                metric("cross_scan_hits",counts.crossScanHits);
                metric("q_ppm",ppm(s.requests-counts.sameScanHits-counts.crossScanHits));
                metric("f_ppm",ppm(counts.fallbacks));
                counts={};
            }
        }
        bucket.summary={};
    }
};
}
