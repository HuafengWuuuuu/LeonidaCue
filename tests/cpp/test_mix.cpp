#define LC_TEST
#include "live_radio.hpp"
#include <cassert>
#include <iostream>
using namespace voice;

static void checkStationIdentity(){
    using namespace lc;
    live_radio::StationTable stations;
    P manager{};
    const P base=P(&manager)-0xab5cdf8;
    alignas(4096) Block<0x850> table;
    alignas(4096) Block<0x640> a,b;
    Block<16> assetA,assetB;
    auto put=[](auto& block,U offset,auto value){
        std::memcpy(block.bytes.data()+offset,&value,sizeof value);
    };
    manager=P(&table);
    put(table,0,base+0x61da110);put(table,0x840,2u);
    put(table,0x40,P(&a));put(table,0x48,P(&b));
    put(a,8,H(10));put(b,8,H(11));
    put(a,0x360,P(&assetA));put(b,0x360,P(&assetB));
    put(a,0x638,1.f);put(b,0x638,1.f);
    put(assetA,8,21u);put(assetB,8,22u);
    U track=31,failures=0;
    bool swapId=false;
    auto one=[&](P hash,std::initializer_list<P> args)->U{
        if(hash==0x82c12348be8ef532ull){
            if(swapId){assert(*args.begin()==21);put(assetA,8,23u);}
            return track;
        }
        return std::bit_cast<U>(hash==0x9f04fc8ddb7dc4caull?2.f:60.f);
    };
    auto resolve=[&](U control){return stations.resolveStation(base,failures,control,one);};
    stations.stations();
    swapId=true;assert(!resolve(10).station);swapId=false;
    stations.stations();
    assert(resolve(10).station==23&&resolve(10).track==31&&resolve(10).ms==2000);

    // The manager, station objects and assets keep the same addresses.
    put(table,0x40,P(&b));put(table,0x48,P(&a));track=32;
    stations.stations();
    assert(resolve(10).track==32&&resolve(11).station==22);
    put(b,8,H(10));stations.stations();
    assert(!resolve(10).station&&!resolve(11).station);
    put(b,8,H(12));put(assetA,8,0u);stations.stations();
    assert(!resolve(10).station&&resolve(12).station==22);
    put(assetA,8,24u);stations.stations();
    assert(resolve(10).station==24);
    put(a,0x638,0.f);stations.stations();
    assert(!resolve(10).station&&!failures);

    // A new table starts with empty scan-local state after reload.
    stations={};put(a,0x638,1.f);stations.stations();
    assert(resolve(10).station==24&&resolve(12).station==22);
    assert(stations.stats==live_radio::StationTable::Stats{});
    stations.stations();
    const auto profiled=[&](U id){return stations.resolveStation<true>(base,failures,id,one);};
    assert(profiled(10).station==24&&profiled(10).station==24);
    assert(stations.stats.firstIdReads==2&&stations.stats.activeIdReads==1&&stations.stats.cached==1);
    assert(stations.stats.idGaps[3]+stations.stats.idGaps[4]+stations.stats.idGaps[5]==1);
    std::cout<<"PASS station revalidation, same-address changes, reorder, duplicate, miss, retune and reload\n";
}

static void checkNodeWindow(){
    using namespace lc::live_pool;
    alignas(4096) Block<8192> memory;
    constexpr P sourceTable=0x12345678;
    constexpr size_t nodeSize=0x200;
    const P base=P(memory.bytes.data());
    voice::Pool pool{base,8,nodeSize};
    Block<256> active;
    Block<2048> types;
    for(size_t i=0;i<memory.bytes.size();++i)memory.bytes[i]=B((i%251)+i/nodeSize);
    for(U i=0;i<pool.count;++i){
        std::memcpy(memory.bytes.data()+i*nodeSize,&sourceTable,sizeof sourceTable);
    }
    std::vector<std::pair<P,size_t>> reads;
    bool partial=false;
    auto reader=[&](P address,void* out,size_t size){
        reads.emplace_back(address,size);
        assert(size==nodeSize||samePage(address,size));
        if(partial&&size>nodeSize){
            std::memset(out,0xff,0x118);
            return false;
        }
        return readBytes<Bucket::NodeWindow>(address,out,size);
    };
    auto sample=[&](NodeWindow& window,U index){
        Block<nodeSize> node;
        assert(window.get(pool,active,types,index,node,reader));
        const auto offset=pool.base-base+P(index)*pool.stride;
        assert(std::memcmp(node.bytes.data(),memory.bytes.data()+offset,nodeSize)==0);
        return node;
    };
    auto rpmStats=[](const ReadProfile& profile)->const ReadProfile::Totals&{
        return profile.buckets[static_cast<size_t>(Bucket::NodeWindow)];
    };
    for(U width=5;width<=8;++width){
        active.bytes[0]=B((1u<<width)-1);
        NodeWindow wide;
        ReadProfile profile;
        ReadScope measured(&profile);
        reads.clear();
        for(U i=0;i<width;++i)sample(wide,i);
        assert((reads==decltype(reads){{base,width*nodeSize}}));
        assert(rpmStats(profile).calls==1&&rpmStats(profile).bytes==width*nodeSize);
        const auto& stats=profile.nodes;
        for(U bin=0;bin<stats.wideBatches.size();++bin)assert(stats.wideBatches[bin]==(bin==width-5));
        assert((stats.batches==std::array<P,3>{0,0,1}));
        assert(!stats.bridgedGaps&&!stats.singleFallback);
    }

    constexpr std::array<U,4> slots{0,2,5,7};
    active.bytes[0]=0xad; // Slot 3 is active but has a foreign type.
    types.bytes[3]=2;
    auto sparse=[&](bool bridge){
        NodeWindow window;
        if(bridge)window.bridgeSamePageGaps=true;
        ReadProfile profile;
        ReadScope measured(&profile);
        reads.clear();
        std::array<Block<nodeSize>,slots.size()> result;
        for(size_t i=0;i<slots.size();++i)result[i]=sample(window,slots[i]);
        if(bridge){
            assert((reads==decltype(reads){{base,4096}}));
            assert(profile.nodes.wideBatches[3]==1&&profile.nodes.bridgedGaps==4);
        }else{
            assert((reads==decltype(reads){{base,nodeSize},{base+0x400,nodeSize},
                                           {base+0xa00,nodeSize},{base+0xe00,nodeSize}}));
            assert(!profile.nodes.batchBytes&&!profile.nodes.bridgedGaps);
        }
        assert(rpmStats(profile).calls==(bridge?1:slots.size()));
        assert(!profile.nodes.singleFallback);
        return result;
    };
    assert(sparse(false)==sparse(true));

    // Unknown vtables use the same full-block schedule without a secondary read.
    std::memset(memory.bytes.data(),0,sizeof(P));
    std::memset(memory.bytes.data()+5*nodeSize,0,sizeof(P));
    const auto mixed=sparse(true);
    assert(mixed==sparse(false));
    assert(!mixed[0].at<P>(0)&&mixed[1].at<P>(0)==sourceTable&&
           !mixed[2].at<P>(0)&&mixed[3].at<P>(0)==sourceTable);

    active.bytes[0]=0x0d;
    {
        NodeWindow fallback;
        fallback.bridgeSamePageGaps=true;
        ReadProfile profile;
        ReadScope measured(&profile);
        partial=true;reads.clear();
        sample(fallback,0);
        assert(fallback.first==1&&fallback.end==1);
        assert((reads==decltype(reads){{base,0x600},{base,nodeSize}}));
        sample(fallback,2);
        assert(reads.back()==std::make_pair(base+0x400,nodeSize)&&reads.size()==3);
        assert(profile.nodes.batches[1]==1&&profile.nodes.bridgedGaps==1);
        assert(profile.nodes.batchBytes==0x600&&profile.nodes.minSpan==0x600&&profile.nodes.maxSpan==0x600);
        assert(profile.nodes.singleFallback==1&&rpmStats(profile).calls==2);
        partial=false;
    }

    ReadProfile::Nodes stats;
    {
        NodeRuns runs(&stats,0x200);
        for(U i=0;i<8;++i)runs.add(i,base+P(i)*0x200);
        runs.add(8,base+4096);
        runs.add(10,base+4096+0x400);
        runs.add(11,base+4096+0x600);
    }
    assert(stats.runs[7]==1&&stats.runs[0]==1&&stats.runs[1]==1);
    assert(stats.minStride==0x200&&stats.maxStride==0x200);

    active.bytes[0]=0x0f;types.bytes[3]=0;
    pool={base+0xc00,4,nodeSize};
    NodeWindow edge;
    reads.clear();
    for(U i=0;i<pool.count;++i)sample(edge,i);
    assert((reads==decltype(reads){{base+0xc00,0x400},{base+0x1000,0x400}}));

    pool.base=base+0xc80;
    NodeWindow unaligned;
    reads.clear();
    for(U i=0;i<pool.count;++i)sample(unaligned,i);
    assert((reads==decltype(reads){{base+0xc80,nodeSize},{base+0xe80,nodeSize},{base+0x1080,0x400}}));

    reads.clear();
    NodeWindow rejected;
    auto pageReader=[&](P address,void*,size_t size){
        reads.emplace_back(address,size);
        assert(!samePage(address,size));
        return false;
    };
    Block<nodeSize> node;
    assert(!rejected.get(pool,active,types,1,node,pageReader));
    assert((reads==decltype(reads){{base+0xe80,nodeSize}}));

    pool.base=(std::numeric_limits<P>::max)()-0xff;
    NodeWindow overflow;
    reads.clear();
    assert(!overflow.get(pool,active,types,0,node,reader));
    assert(!overflow.get(pool,active,types,1,node,reader));
    assert(reads.empty());
    std::cout<<"PASS NodeWindow RPM: dense 5-8 slots 1 each, sparse bridge off/on 4/1; "
                "byte parity, mixed vtables, partial fallback, page boundary and overflow\n";
}

static void checkVqLayout(){
    using namespace lc::vq_probe;
    constexpr auto target=Target::NodeWindow;
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const size_t page=info.dwPageSize;
    auto* memory=VirtualAlloc(nullptr,4*page,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    assert(memory);
    const P base=P(memory);
    auto protect=[&](size_t index,DWORD flags){
        DWORD old{};
        assert(VirtualProtect(reinterpret_cast<void*>(base+index*page),page,flags,&old));
    };
    protect(2,PAGE_NOACCESS);
    protect(3,PAGE_READWRITE|PAGE_GUARD);

    Observer observer;
    observer.beginScan(1000);
    observer.observe(target,base,1,true);
    observer.observe(target,base+page-1,2,true); // Both pages are in the same VQ region.
    observer.observe(target,base+2*page,1,false);
    observer.observe(target,base+3*page,1,false); // Only query guard attributes.
    const auto& s=observer.summary(target);
    assert(s.requests==4&&s.vqCalls==3&&s.readableCommit==2&&!s.crossRegion);
    assert(s.unreadableOrGuard==2&&!s.queryFailed&&!s.protectChanges);

    protect(1,PAGE_READONLY);
    observer.beginScan(1020);
    observer.observe(target,base+page-1,2,true);
    observer.observe(target,base+2*page-1,2,false);
    assert(s.vqCalls==6&&s.crossRegion==2&&s.readableCommit==3);
    assert(s.unreadableOrGuard==3&&s.protectChanges==1&&s.layoutChanges==2);
    assert(observer.cache(target,0,0).fallbacks==4);
    observer.observe(target,base+page,1,true);
    assert(observer.cache(target,0,0).fallbacks==4);
    assert(observer.cache(target,1,0).fallbacks==5); // The TTL model still has the old range.
    MEMORY_BASIC_INFORMATION guard{};
    assert(VirtualQuery(reinterpret_cast<void*>(base+3*page),&guard,sizeof guard)==sizeof guard);
    assert(guard.Protect&PAGE_GUARD);
    assert(VirtualFree(memory,0,MEM_RELEASE));
}

static void checkVqCache(){
    using namespace lc::vq_probe;
    constexpr auto target=Target::RadioTable;
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const size_t page=info.dwPageSize;
    auto* memory=VirtualAlloc(nullptr,64*page,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    assert(memory);
    const P base=P(memory);
    for(size_t i=1;i<64;i+=2){
        DWORD old{};
        assert(VirtualProtect(reinterpret_cast<void*>(base+i*page),page,PAGE_READONLY,&old));
    }
    for(const size_t regions:{9,17,33,64}){
        Observer observer;
        observer.beginScan(1000);
        for(int pass=0;pass<2;++pass)
            for(size_t i=0;i<regions;++i)observer.observe(target,base+i*page,1,true);
        assert(observer.summary(target).vqCalls==regions);
        for(size_t t=0;t<ttlMs.size();++t){
            for(size_t c=0;c<capacities.size();++c){
                const auto& counts=observer.cache(target,t,c);
                assert(counts.sameScanHits==(regions<=capacities[c]?regions:0));
                assert(!counts.crossScanHits&&!counts.fallbacks);
            }
        }
    }

    Observer observer;
    observer.beginScan(1000);
    observer.observe(target,base,1,true);
    observer.beginScan(1049);
    observer.observe(target,base,1,true);
    observer.beginScan(1050);
    observer.observe(target,base,1,true);
    observer.beginScan(1200);
    observer.observe(target,base,1,true);
    assert(observer.summary(target).vqCalls==4);
    for(size_t c=0;c<capacities.size();++c){
        assert(!observer.cache(target,0,c).crossScanHits);
        assert(observer.cache(target,1,c).crossScanHits==1);
        assert(observer.cache(target,2,c).crossScanHits==2);
    }
    struct Tap : cue::EventTap {
        unsigned summaries{},models{};
        P requests=4;
        void push(const char* event,const cue::Choice& row,U handle,P value,P)override{
            assert(handle==U(lc::live_pool::Bucket::RadioTable));
            if(std::string_view(event)=="vq_probe_summary"){
                ++summaries;
                if(row.id=="requests")assert(value==requests);
            }else{
                assert(std::string_view(event)=="vq_probe_cache");
                ++models;
                if(row.id=="q_ppm")
                    assert(value==(row.position==0?1000000:row.position==50?750000:500000));
                if(row.id=="f_ppm")assert(!value);
            }
        }
    } tap;
    cue::Trace trace;
    trace.tap=&tap;
    observer.report(trace,target,U(lc::live_pool::Bucket::RadioTable));
    assert(tap.summaries==14&&tap.models==48);
    assert(!observer.summary(target).requests&&!observer.cache(target,2,3).crossScanHits);
    tap.requests=0;
    observer.report(trace,target,U(lc::live_pool::Bucket::RadioTable));
    assert(tap.summaries==15&&tap.models==48);
    observer.beginScan(1201);
    observer.observe(target,base,1,true);
    assert(observer.cache(target,1,3).crossScanHits==1&&observer.cache(target,2,3).crossScanHits==1);
    assert(VirtualFree(memory,0,MEM_RELEASE));
}

static void checkVqRpmTiming(){
    using namespace lc::live_pool;
    using lc::vq_probe::Target;
    lc::vq_probe::Observer observer;
    observer.beginScan(1000);
    static size_t clockReads;
    lc::testDiagnosticClock=[]()->P{
        constexpr P timestamps[]{10,17,20,10020};
        assert(clockReads<std::size(timestamps));
        return timestamps[clockReads++];
    };
    const U input=1234;
    U out=0;
    ReadProfile profile;
    ReadScope measured(&profile);
    auto read=[&]{
        clockReads=0;
        out=0;
        assert(rpm<Bucket::NodeWindow>(P(&input),&out,sizeof out)&&out==input);
    };
    const auto& totals=profile.buckets[size_t(Bucket::NodeWindow)];
    read();
    assert(totals.calls==1&&totals.elapsedUs==7&&clockReads==2);
    assert(!observer.summary(Target::NodeWindow).vqCalls);
    profile.vqObserver=&observer;
    read();
    assert(totals.calls==2&&totals.elapsedUs==14&&clockReads==4);
    assert(observer.summary(Target::NodeWindow).vqCalls==1&&observer.elapsed()==10000);
    lc::testDiagnosticClock=nullptr;
    std::cout<<"PASS VQ layout, guard, cache capacities, scan/TTL expiry and RPM timing isolation\n";
}

int main(){
    checkStationIdentity();
    checkNodeWindow();
    checkVqLayout();
    checkVqCache();
    checkVqRpmTiming();
    Block<0x600> v{};
    Block<12> masks{};
    auto put=[](auto& block,U offset,auto value){
        std::memcpy(block.bytes.data()+offset,&value,sizeof value);
    };
    put(v,21,B(1));
    put(masks,4,U(1));
    assert(!alternateCandidate(v,masks));
    put(masks,8,U(1));
    assert(alternateCandidate(v,masks));
    put(v,21,B(2));
    assert(!alternateCandidate(v,masks));
    put(masks,8,U(0x60));
    put(v,6*24+21,B(1));
    assert(!alternateCandidate(v,masks));
    put(v,5*24+21,B(1));
    assert(alternateCandidate(v,masks));

    P ring=0x70000,input=0x40000;
    U offset=4352;
    Meter history{};
    std::array<std::int16_t,4608> wave{};
    auto read=[&](P p,auto& out){
        if(p==input+0x5e0&&sizeof(out)==8){std::memcpy(&out,&ring,8);return true;}
        if(p==input+0x5e8&&sizeof(out)==4){std::memcpy(&out,&offset,4);return true;}
        if(p<ring||p-ring+sizeof(out)>sizeof(wave))return false;
        std::memcpy(&out,reinterpret_cast<char*>(wave.data())+p-ring,sizeof(out));return true;
    };
    auto at=[&](P now,P serial=1){return measure(input,serial,now,ring,offset,history,read,true);};
    assert(at(100).rms<0);
    for(int i=4352;i<4608;i++)wave[i]=(i&1)?-16384:16384;
    offset=0;
    auto full=at(145);
    assert(std::abs(full.rms-.5)<.0001 && full.peak==full.rms);
    assert(std::abs(full.first-257.0/512)<1e-6);
    assert(std::abs(full.second-257.0*513/(6*256*256))<1e-6);
    assert(at(170).rms<0);
    offset=256;
    assert(at(210).rms==0);
    offset=512;wave[300]=32767;
    auto impulse=at(260);
    assert(impulse.peak==1&&impulse.rms==.0625f);
    assert(impulse.first==45.f/256 && impulse.second==impulse.first*impulse.first);
    offset=768;assert(at(300,2).rms<0);
    offset=1024;assert(at(400,2).rms<0);
    offset=1025;assert(at(450,2).rms<0);
    assert(measure(input,2,470,ring,1280,history,read).rms<0);
    std::cout<<"PASS input meter: wrap, silence, impulse, stall, reuse, gap, torn snapshot\n";
}
