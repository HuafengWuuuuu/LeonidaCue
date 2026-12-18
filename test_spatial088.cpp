#define LC_TEST
#include "bridge.cpp"
#include <cassert>
#include <iostream>
using namespace lc;
using namespace lc::spatial;
static void put(P addr,U off,auto val){std::memcpy((void*)(addr+off),&val,sizeof val);}
__declspec(noinline) static P fakeGetter(P object,P out){
    put(out,0,Point{33,0,0});
    return out;
}
static void checkNearest(){
    Live live;live.trace.now=1000;
    live.roster[1].id=48;live.roster[2].id=49;live.roster[3].id=51;
    std::vector<Live::Ticket*> options;
    for(U i=1;i<=5;i++){
        auto& s=live.states[i];
        s.ticket.line.kind=1;s.ticket.line.token=i;options.push_back(&s.ticket);
        if(i<5)live.noteGroup(s,{"npc_unique",std::min(i,3u),100+i,i==1?1516u:i==2?1137u:551u});
    }
    auto choose=[&](){
        for(auto t:options)t->quiet=false;
        live.chooseParty(options);
    };
    choose();
    for(U i=1;i<=5;i++)assert(live.states[i].ticket.quiet==(i<3));
    live.trace.now=1160;
    live.noteGroup(live.states[3],{"npc_provisional",3,103,600});
    choose();assert(live.states[1].ticket.quiet&&!live.states[5].ticket.quiet);
    live.roster[3].id=52;
    choose();assert(!live.states[2].ticket.quiet&&!live.states[3].ticket.quiet);
    live.states[1].ticket.line.token=121;
    choose();assert(!live.states[1].ticket.quiet);
    live.trace.now=1600;choose();
    for(auto t:options)assert(!t->quiet);
}
int main(){
    checkNearest();
    // Fake image only. Exercise the exact read-only code used in production.
    P b=P(VirtualAlloc(nullptr,0xac00000,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    assert(b);
    P root=b+0x10000,pool=b+0x20000,entities=b+0x30000,flags=b+0x40000,t=b+0x50000;
    P desc=b+0x60000,items=b+0x70000,vtable=b+0x81000,storage=b+0x90000;
    P sounds=b+0xb0000,raw=b+0xc0000,node=b+0xd0000;
    put(b,0x9dc5c30,root);put(b,0xabb6918,pool);put(pool,0,entities);
    put(pool,8,0x200u);put(pool,0x28,flags);put(pool,0x30,1u);
    put(b,0xabbeecc,32u);put(b,0xabbeed8,t);put(b,0xabbeee8,desc);
    put(desc,0x90,items);put(desc,0x98,P(256));put(vtable,0x160,b+0x504c120);
    put(b,0x758fc30,storage);put(storage,0,storage+0x1000);put(storage,8,8u);
    put(storage,0x28,storage+0x2000);put(storage,0x30,1u);
    put(b,0xab73aa0,sounds);put(b,0xab73a88,0x200u);put(sounds,0x8ab8,raw);
    put(b,0x9af29f8,Pool{node,5,0x200});
    auto group=[&](U i,U x,U y){
        P row=root+0x14d0+i*0x420;
        put(row,8,3u);put(row,0x70,0x40000u+x);put(row,0x7c,0x40000u+y);put(row,0x88,0x1ffffu);
    };
    group(0,1,2);group(15,3,4);
    for(U i=1;i<=4;i++){
        P obj=b+0xa0000+i*0x2000,ped=entities+i*0x200,v=raw+i*0x200,n=node+i*0x200;
        put(flags,i*4,0x40001u);put(ped,0x9c,0x60000u+i);
        put(ped,0x70,Packed{{float(i*2),0,0},1,0});
        put(t,2*(i*32+9),H(i));put(items,i*256+0x60,obj);put(obj,0,vtable);
        put(obj,0x148,obj+0x200);put(obj,0x150,H(1));put(obj,0x176,B(8));
        put(obj,0x200,0xe41402cau);put(obj,0x204,H(i));put(storage,0x2000+4*i,1u);
        put(storage,0x1000+8*i,obj+0x300);put(obj,0x378,obj+0x400);
        put(obj,0x380,H(1));put(obj,0x400,obj+0x500);
        put(obj,0x7ac,B(2));put(obj,0x6c8,obj+0x900);
        put(obj,0xac8,(P(i)<<32)|(100+i));put(sounds,0x6208+4*i,100+i);
        put(v,0x18,obj+0x1000);put(obj,0x1000,B(4));put(v,0x126,H(i));
        put(v,0x108,0x10002u);put(n,0x68,0x10002u);put(n,0x60,P(42));put(n,0x70,P(43));
    }
    auto read=[](P p,auto& v){return Live::read(p,v);};
    auto collect=[&](){Snapshot<decltype(read)> s{b,read,{31,0,0}};s.scan();return s;};
    auto s=collect();
    assert(s.ready&&s.pairs==2&&s.speakers==4&&!s.incomplete);
    Identity id{};id.bank=2;id.ord=1;id.node=node+0x400;id.decoder=42;id.clip=43;
    auto a=s.match(2,id);
    assert(a.slot==0&&a.distance==300&&a.person==0x40002&&!strcmp(a.status,"npc_unique"));
    assert(s.nearest[15]==700);
    put(sounds,0x6210,999u);
    assert(!strcmp(s.match(2,id).status,"npc_changed"));
    assert(!strcmp(collect().match(2,id).status,"npc_partial"));
    put(sounds,0x6210,102u);put(raw+0x600,0x126,H(2));
    assert(!strcmp(collect().match(2,id).status,"npc_conflict"));
    put(raw+0x600,0x126,H(3));put(flags,4,0x60001u);
    assert(!strcmp(collect().match(2,id).status,"npc_no_pair"));
    put(flags,4,0x40001u);put(node+0x400,0x68,0x10004u);
    assert(!strcmp(s.match(2,id).status,"npc_changed"));
    put(node+0x400,0x68,0x10002u);
    P station=b+0xe0000,r=station+0x1000,list=station+0x900,vt=station+0x3000;
    put(station,8,H(7));put(station,0x350,2u);put(station,0x354,2u);put(station,0x358,list);
    for(U i=0;i<2;i++){
        P x=r+i*0x500;
        put(list,8*i,x);put(x,0,vt+0x100*i);put(x,0x1c0,station);put(x,0x38c,1u);
        put(x,0x338,(P(i+1)<<32)|(101+i));put(raw+0x200*(i+1),0x6a,H(0x3c00));
    }
    put(vt,0x40,b+0x245cb20);put(r,0x3f0,Point{32,0,0});
    put(vt,0x140,b+0x51d9d90);put(r+0x500,0x3e8,entities+0x400);
    auto range=[&](){return s.range(station,7);};
    assert(range().distance==100&&range().positive==2&&!range().missing);
    put(raw+0x200,0x6a,H(0));assert(range().distance==500&&range().positive==1);
    put(r+0x500,0x1c0,P(0));assert(range().distance==NA&&range().missing==1);
    put(r+0x500,0x1c0,station);put(vt,0x140,b+0x10eef20);
    assert(range().distance==NA&&range().missing==1);
    put(vt,0x140,b+0x4ea6040);put(r+0x500,0x410,P(1));
    assert(range().distance==NA&&range().missing==1);
    assert(range().reason==receiver::Unknown);
    // Same receiver, station and output. The native world result differs
    // from both the stored vector and the entity's position.
    P obj=r+0x500,table=b+receiver::table;
    put(obj,0,table);put(table,0x40,b+receiver::getter);
    assert(range().requested&&range().reason==receiver::Pending);
    assert(receiver::start(b)==2); // wrong signature
    receiver::enabledTable=table;
    assert(MH_Initialize()==MH_OK);
    void* getter=(void*)&fakeGetter;
    assert(MH_CreateHook(getter,(void*)&receiver::observe,(void**)&receiver::original)==MH_OK);
    assert(MH_EnableHook(getter)==MH_OK);
    Point dst{};
    assert(fakeGetter(obj,P(&dst))==P(&dst)&&dst.x==33);
    assert(MH_DisableHook(getter)==MH_OK);
    assert(MH_Uninitialize()==MH_OK);
    auto hit=range();
    assert(hit.distance==200&&hit.reason==receiver::Native&&!hit.missing);
    assert(!hit.expired(hit.nativeAt+150)&&hit.expired(hit.nativeAt+151));
    receiver::Sample old{};
    receiver::Key key{};
    assert(receiver::identity(obj,table,key));
    assert(receiver::lookup(key,hit.nativeAt+151,old)==receiver::Expired);
    for(U off:{0x410u,0x340u,0x338u}){
        P prev{};assert(read(obj+off,prev));put(obj,off,prev+1);
        assert(range().distance==NA);put(obj,off,prev);
    }
    auto other=key;other.station++;
    assert(receiver::lookup(other,hit.nativeAt,old)==receiver::Pending);
    receiver::original=[](P,P out)->P{put(out,0,Point{});return out;};
    receiver::observe(obj,P(&dst));
    assert(range().reason==receiver::NoPosition&&range().distance==NA);
    receiver::original=[](P p,P out)->P{put(p,0x410,P(9));put(out,0,Point{77,0,0});return out;};
    receiver::observe(obj,P(&dst));assert(range().reason==receiver::Pending);
    receiver::stop();put(obj,0,vt+0x100);
    put(vt,0x140,b+0x54d6370);put(r+0x500,0x3f0,r+0x3f0);
    assert(range().distance==100);
    vise_host_api_v1 api{};
    api.invoke_native=[](void*,P hash,vise_native_ctx_v1* c)->vise_status_t{
        assert(hash==0x6c660bb25792a0f9ull);
        c->return_count=2;c->returns[0]=bits(31.f);c->returns[1]=0;return VISE_OK;
    };
    host=&api;
    Live live;
    live.base=b;live.trace.now=100;
    auto& source=live.states[2];
    source.monitor=100;source.prev.id=id;
    source.ticket.line.kind=1;source.ticket.line.token=77;source.ticket.quiet=true;
    cue080::Entry music{};music.kind=3;
    auto& song=live.states[3];
    song.monitor=100;song.match=&music;song.station=111;song.control=7;
    song.ticket.line.token=78;song.ticket.line.kind=3;
    song.polled=song.advanced=100;song.meterBroadcast(100,.1f);live.leaders[1]=3;
    auto& x=live.slots[7];x.object=station;x.address=station+0x800;x.data.station=111;
    put(x.address,0,station);
    assert(!fopen_s(&live.trace.f,"build/spatial088-test.tsv","w+b"));
    std::vector<Live::Ticket*> options{&source.ticket,&song.ticket};
    live.observeSpatial({1,0},options);
    live.chooseBroadcast(options);
    assert(source.ticket.quiet&&!song.ticket.quiet&&live.leaders[1]==3&&options.size()==2);
    auto written=live.trace.written;
    live.observeSpatial({1,0},options);
    assert(written&&live.trace.written==written);
    rewind(live.trace.f);
    char lines[2048]{};
    assert(fread(lines,1,sizeof(lines)-1,live.trace.f)==written);
    assert(strstr(lines,"npc_unique\t77\t1")&&strstr(lines,"range_lead\t78\t3"));
    host=nullptr;
    VirtualFree((void*)b,0,MEM_RELEASE);
    std::cout<<"PASS native party join, stale handles, conflict, receiver selection and unknown positions\n";
}
