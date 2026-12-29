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
    voice::Pool pool{P(&memory),5,0x200};
    Block<256> active;
    Block<2048> types;
    active.bytes[0]=0x15; // Active slots 0, 2 and 4.
    for(U i=0;i<pool.count;++i){
        auto* p=memory.bytes.data()+i*pool.stride;
        std::memcpy(p,&sourceTable,sizeof sourceTable);
        p[0x117]=B(i+1);
        p[0x1ff]=99;
    }
    std::vector<std::pair<P,size_t>> reads;
    bool partial=false;
    auto reader=[&](P address,void* out,size_t size){
        reads.emplace_back(address,size);
        if(partial&&size>0x200){
            std::memset(out,0xff,0x118);
            return false;
        }
        return readBytes(address,out,size);
    };
    auto sample=[&](NodeWindow& window,U index){
        Block<0x200> node;
        assert(window.get(pool,active,types,index,node,reader));
        return node;
    };
    NodeWindow sparse;
    assert(sample(sparse,0).bytes[0x117]==1);
    assert(sample(sparse,2).bytes[0x117]==3);
    assert(sample(sparse,4).bytes[0x117]==5);
    const std::vector<std::pair<P,size_t>> sparseReads{
        {pool.base,0x200},{pool.base+0x400,0x200},{pool.base+0x800,0x200},
    };
    assert(reads==sparseReads);

    active.bytes[0]|=2;
    NodeWindow fallback;
    ReadProfile profile;
    ReadScope measured(&profile);
    partial=true;reads.clear();
    const auto full=sample(fallback,0);
    assert(full.at<P>(0)==sourceTable&&full.bytes[0x1ff]==99);
    assert(reads.size()==2&&reads[0].second==0x600&&reads[1].second==0x200);
    partial=false;reads.clear();

    // Mixed vtables share the full window. A foreign slot type ends it.
    std::memset(memory.bytes.data(),0,sizeof(P));
    NodeWindow mixed;
    assert(!sample(mixed,0).at<P>(0));
    assert(sample(mixed,1).at<P>(0)==sourceTable);
    assert(sample(mixed,2).bytes[0x1ff]==99);
    assert(reads.size()==1&&reads[0].second==0x600);
    types.bytes[1]=2;reads.clear();
    NodeWindow foreign;
    assert(sample(foreign,0).bytes[0x1ff]==99&&foreign.end==1);
    assert(reads.size()==1&&reads[0].second==0x200);
    {
        NodeRuns runs(&profile.nodes,0x200);
        for(U i=0;i<8;++i)runs.add(i,P(&memory)+P(i)*0x200);
        runs.add(8,P(&memory)+4096);
        runs.add(10,P(&memory)+4096+0x400);
        runs.add(11,P(&memory)+4096+0x600);
    }
    const auto& stats=profile.nodes;
    assert(stats.runs[7]==1&&stats.runs[0]==1&&stats.runs[1]==1);
    assert(stats.minStride==0x200&&stats.maxStride==0x200);
    assert(stats.batches[1]==2&&stats.batchBytes==0xc00&&stats.minSpan==0x600&&stats.maxSpan==0x600);
    assert(stats.singleFallback==1);

    reads.clear();pool.base=P(&memory)+0xe80;pool.count=1;
    NodeWindow edge;
    auto pageReader=[&](P address,void*,size_t size){
        reads.emplace_back(address,size);
        assert(!samePage(address,size));
        return false;
    };
    Block<0x200> node;
    assert(!edge.get(pool,active,types,0,node,pageReader));
    assert(reads.size()==1&&reads[0].second==0x200);
    std::cout<<"PASS full node reads, adjacent mixed vtables, sparse gaps, partial fallback and page edge\n";
}

int main(){
    checkStationIdentity();
    checkNodeWindow();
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
