#define LC_TEST
#include "live.hpp"
#include "level_adapter.hpp"
#include <cassert>
#include <iostream>
#include <random>
using namespace lc;
using namespace lc::level;

static void put(P addr,U off,auto val){std::memcpy((void*)(addr+off),&val,sizeof val);}
static U calls;
static P got[6];
static void meter(P input,U n,const float* samples,P bus,const float* current,const float* previous){
    auto lease=level::gate.enter();
    assert(lease);
    level::meter(input,n,samples,bus,current,previous,lease);
}
__declspec(noinline) static void fakeSend(P input,U n,const float* x,P bus,const float* a,const float* b){
    ++calls;got[0]=input;got[1]=n;got[2]=P(x);got[3]=bus;got[4]=P(a);got[5]=P(b);
}
static void publish(ReturnPower& slot,U tick,P mixer,float power){
    auto lease=level::gate.enter();
    assert(lease);
    slot.publish(tick,mixer,power,lease);
}
static void checkEnergy(){
    for(auto [name,expected]:{std::pair{"sfx mix",hash("sfx mix")},{"spatial_reverb",hash("spatial_reverb")},
            {"bed channels",hash("bed channels")},{"scannerpos",hash("scannerpos")},{"scannerfe",hash("scannerfe")}})
        assert(hashName(name)==expected);
    Block<0x820> target;
    P bus=P(&target);
    put(bus,0x7d0,16u);put(bus,0x7f8,1u);
    for(U i=0;i<16;i++)put(bus,0x670+8*i,P(i+1));
    float x[256]{},p[16]{},q[16]{};
    x[0]=1;q[0]=1;
    assert(energy(x,1,bus,q,p)==1.f/(256*256*256));
    x[0]=0;x[255]=1;assert(energy(x,1,bus,q,p)==1.f/256);
    q[0]=1e-5f;assert(energy(x,1,bus,q,p)==0);
    q[0]=-1;assert(energy(x,1,bus,q,p)==0);
    q[0]=1;
    for(U offset:{0x802u,0x807u}){
        put(bus,offset,B(1));assert(energy(x,1,bus,q,p)<0);put(bus,offset,B(0));
    }
    put(bus,0x670,P(0));assert(energy(x,1,bus,q,p)<0);put(bus,0x670,P(1));
    assert(energy(x,17,bus,q,p)<0);
    std::mt19937 rnd(83);std::uniform_real_distribution<float> val(-1,1);
    for(int j=0;j<1000;j++){
        U n=1+rnd()%16;
        for(auto& v:x)v=val(rnd);
        double best=0;
        for(U i=0;i<n;i++){
            q[i]=val(rnd);p[i]=j%2?q[i]:val(rnd);
            if(std::max(p[i],q[i])<=1e-5f)continue;
            double power=0;
            for(int k=0;k<256;k++){
                double y=x[k]*(p[i]+(double(q[i])-p[i])*(k+1)/256);
                power+=y*y;
            }
            best=std::max(best,power/256);
        }
        assert(std::abs(energy(x,n,bus,q,p)-best)<1e-6);
    }
    std::cout<<"PASS 1000 ordinary sends versus sample-by-sample reference, ramp and exclusions\n";
}
static void checkPolicy(){
    level::Decision d;level::Settings s;
    assert(s.db==-35 && s.enabled);
    level::Decision boundary;
    Batch nearLimit{.0004f,1};
    assert(!boundary.allow(1,50,{.00031f,1},s));
    assert(!boundary.allow(1,75,nearLimit,s));
    assert(!boundary.allow(1,125,nearLimit,s));
    assert(boundary.allow(1,175,nearLimit,s));
    assert(!boundary.allow(2,200,nearLimit,s));
    assert(!boundary.allow(2,250,nearLimit,s));
    assert(!boundary.allow(2,405,nearLimit,s));
    assert(!boundary.allow(2,450,nearLimit,s));
    assert(!boundary.allow(3,505,nearLimit,s));
    assert(!boundary.allow(3,555,nearLimit,s));
    ++s.revision;
    assert(!boundary.allow(3,605,nearLimit,s));
    assert(boundary.allow(3,625,{.00064f,1},s));
    assert(!boundary.allow(4,700,nearLimit,s));
    for(U t=701;t<799;++t)assert(!boundary.allow(4,t,nearLimit,s));
    assert(boundary.allow(4,800,nearLimit,s));
    Batch loud{.01f,1},soft{1e-9f,1},silence{0,1};
    assert(!d.allow(1,1,{},s)&&!d.allow(1,50,soft,s));
    assert(d.allow(1,100,loud,s));
    assert(d.allow(1,150,silence,s)&&d.allow(1,200,{},s));
    for(U t=250;t<1250;t+=50)assert(d.allow(1,t,soft,s));
    assert(!d.allow(1,1250,soft,s));
    assert(d.allow(1,1300,loud,s));
    s.change(21);assert(!d.allow(1,1350,loud,s));
    s.change(-21);assert(d.allow(1,1400,loud,s));
    assert(!d.allow(2,1500,{},s)&&d.allow(2,1601,{},s));
    s.change(0,true);assert(d.allow(3,1700,soft,s));
    s.change(0,false,true);assert(!d.allow(3,1750,soft,s));
    for(U gap:{410u,557u,623u,634u,905u}){
        level::Decision dip;
        assert(dip.allow(41,1000,loud,s,true));
        for(U t=1050;t<1050+gap;t+=50)assert(dip.allow(41,t,soft,s,true));
        assert(dip.allow(41,1050+gap,loud,s,true));
        assert(!dip.allow(42,1060+gap,soft,s,true));
    }
    int passed=0;
    for(float rms:{.00044f,.00025f,.02614f,.00813f,.00004f}){
        level::Decision gate;
        passed+=gate.allow(1,1,{rms*rms,1},s,true);
    }
    assert(passed==1);
    level::Decision radio;
    assert(!radio.allow(4,2000,{},s,true)&&!radio.allow(4,2220,{},s,true));
    assert(!radio.allow(4,2240,soft,s,true)&&radio.allow(4,2300,loud,s,true));
    assert(radio.allow(4,2350,{},s,true)&&!radio.allow(4,2421,{},s,true));
    assert(!radio.allow(4,2460,soft,s,true));
    Batch timed;timed.add(.5f,4,20);timed.add(-1,5,200);
    assert(timed.last==20&&timed.count==1&&timed.unknown==1);
    level_test::Panel panel;
    constexpr int initialDb[]={-35,-37,-35,-40};
    for(U i=0;i<4;++i)assert(panel.thresholds()[i].db==initialDb[i]);
    panel.controls(true,true);
    assert(panel.visible()&&!panel.hasSession());
    panel.controls(true,true);assert(panel.visible());
    panel.setLimit(-34);assert(panel.thresholds()[0].db==-34);
    panel.setLimit(0,true);
    for(auto& v:panel.thresholds())assert(!v.enabled);
    for(U i=0;i<4;i++){
        panel.select(i);
        panel.setLimit(initialDb[i]+1);
        assert(panel.thresholds()[i].db==initialDb[i]+1);
        panel.setLimit(initialDb[i]+1,false,true);
        assert(panel.thresholds()[i].db==initialDb[i]);
    }
    panel.controls(true,false);panel.controls(true,true);assert(!panel.visible());
    std::cout<<"PASS independent attack, release, gap, cue turnover and F11 settings\n";
}

struct HookHost {
    struct Entry {
        void* detour{};
        vise_handle_t handle{};
    };
    static constexpr U rvas[]={game_offsets::mixer::send_hook,pedpos::target,receiver::getter};
    static constexpr U lengths[]={16,19,32};
    Entry entries[3];
    vise_host_api_v1 api{};
    P base{};
    unsigned queries{},registrations{},removals{};
    bool available=true,keepMixer{},fallback{};
    vise_status_t queryStatus=VISE_OK,registrationStatus=VISE_OK;

    explicit HookHost(P image):base(image){
        api.size=sizeof(api);
        api.abi_minor=6;
        api.ctx=this;
        api.query_capability=[](void* ctx,vise_str_view_t name,int32_t* out){
            auto& self=*static_cast<HookHost*>(ctx);
            assert(std::string_view(name.data,name.len)=="hooks");
            ++self.queries;
            *out=self.available;
            return self.queryStatus;
        };
        api.register_hook=[](void* ctx,const vise_hook_desc_v1* desc,vise_handle_t* out){
            auto& self=*static_cast<HookHost*>(ctx);
            ++self.registrations;
            assert(desc->size==sizeof(*desc)&&!desc->flags&&!desc->reserved);
            assert(desc->detour&&desc->original&&desc->expected);
            if(self.fallback)return self.registrationStatus;
            unsigned i{};
            while(i<std::size(rvas)&&rvas[i]!=desc->target_rva)++i;
            assert(i<std::size(rvas)&&desc->expected_len==lengths[i]);
            assert(!std::memcmp(desc->expected,(void*)(self.base+rvas[i]),lengths[i]));
            if(self.registrationStatus!=VISE_OK)return self.registrationStatus;
            auto& entry=self.entries[i];
            if(entry.handle.id)return VISE_ERR_ALREADY_REGISTERED;
            switch(i){
            case 0:{
                *desc->original=reinterpret_cast<void*>(&fakeSend);
                // VISE may publish the detour before register_hook returns.
                const auto before=calls;
                reinterpret_cast<SendFn>(desc->detour)(71,0,nullptr,0,nullptr,nullptr);
                assert(calls==before+1&&got[0]==71);
                break;
            }
            case 1:
                *desc->original=reinterpret_cast<void*>(+[](P a,P b,P c,P d)->P{return a+b+c+d;});
                break;
            case 2:
                *desc->original=reinterpret_cast<void*>(+[](P,P output)->P{return output;});
                break;
            }
            entry={desc->detour,{i+1,self.registrations}};
            *out=entry.handle;
            return VISE_OK;
        };
        api.unregister_hook=[](void* ctx,vise_handle_t handle){
            auto& self=*static_cast<HookHost*>(ctx);
            ++self.removals;
            assert(handle.id>0&&handle.id<=std::size(rvas));
            const auto i=handle.id-1;
            auto& entry=self.entries[i];
            assert(entry.handle.id==handle.id&&entry.handle.generation==handle.generation);
            const DecoupledGate* gates[]={&level::gate,&pedpos::gate,&receiver::gate};
            assert(!(gates[i]->current()&1));
            if(i==0&&self.keepMixer)return VISE_ERR_UNAVAILABLE;
            entry={};
            return VISE_OK;
        };
    }
};

static void checkHostHooks(){
    const auto base=P(VirtualAlloc(nullptr,0x7000000,MEM_RESERVE,PAGE_NOACCESS));
    assert(base);
    const auto write=[&](U off,std::initializer_list<B> bytes){
        assert(VirtualAlloc((void*)(base+off),bytes.size(),MEM_COMMIT,PAGE_READWRITE));
        std::memcpy((void*)(base+off),bytes.begin(),bytes.size());
    };
    namespace mixer=game_offsets::mixer;
    namespace ped=game_offsets::ped;
    write(mixer::send_hook,{0x55,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x53,0x48,0x83,0xec,0x58});
    write(mixer::send_call,{0xe8,0xfe,1,0,0,0xc5,0xfc,0x10,6});
    write(mixer::send_mode_check,{0x80,0xbf,7,8,0,0,0,0x75,0x6d,0x83,0xbf,0xf8,7,0,0,1});
    write(mixer::send_gain_check,{0xc4,0x81,0x7a,0x10,0x0c,0xb1,0xc4,0x81,0x7a,0x10,4,0xb0});
    write(ped::position_hook,{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x98,4,0,0});
    write(ped::position_owner_check,{0x48,0x89,0x9d,0xa8,0x0a,0,0});
    write(ped::position_context_check,{0x4c,0x8d,0xb5,0xd0,3,0,0,0xc5,0xf8,0x57,0xc0,0x4c,0x8b,0x8d,0xa8,0x0a,0,0});
    write(ped::position_call_check,{0x4d,0x8b,0x84,0x24,0,1,0,0,0x48,0x8b,0x0d,0x21,0xed,0x9c,8,
                                   0x48,0x83,0xec,0x20,0x4c,0x89,0xf2,0xe8,0x75,0xbb,0x92,3});
    write(receiver::getter,{0x56,0x48,0x83,0xec,0x30,0xc5,0xf8,0x28,0x81,0xf0,3,0,0,0x48,0x89,0xd6,
                            0xc5,0xf8,0x29,2,0x48,0x8b,0x81,0x10,4,0,0,0x48,0x85,0xc0,0x74,0x14,
                            0x48,0x89,0xc1,0x48,0x89,0xf2,0xe8,0x35,0,0,0});
    const auto position=receiver::table+game_offsets::receiver::vtable_position;
    assert(VirtualAlloc((void*)(base+position),sizeof(P),MEM_COMMIT,PAGE_READWRITE));
    put(base,position,base+receiver::getter);
    HookHost host(base);
    host.registrationStatus=VISE_ERR_NOT_FOUND;
    assert(level::start(base,&host.api)==1&&host.registrations==1);
    host.registrationStatus=VISE_OK;
    cue::Trace trace;
    assert(!live_hooks::startMixer(base,trace,&host.api));
    assert(!live_hooks::startReceiver(base,&host.api)&&host.registrations==4);
    assert((pedpos::gate.current()&1)&&(receiver::gate.current()&1));
    assert(reinterpret_cast<pedpos::Mixer>(host.entries[1].detour)(1,2,3,4)==10);
    assert(reinterpret_cast<receiver::Getter>(host.entries[2].detour)(0,99)==99);
    auto send=reinterpret_cast<SendFn>(host.entries[0].detour);
    host.keepMixer=true;
    live_hooks::stop();
    live_hooks::stop();
    assert(host.removals==3&&level::hook.lastUnregister()==VISE_ERR_UNAVAILABLE);
    send(73,0,nullptr,0,nullptr,nullptr);
    assert(got[0]==73);
    assert(level::start(base,&host.api)==5&&host.registrations==5);
    host.entries[0]={}; // VISE completed automatic cleanup before reload.
    host.keepMixer=false;
    assert(!level::start(base,&host.api)&&host.registrations==6);
    level::stop();
    assert(host.removals==4&&level::hook.lastUnregister()==VISE_OK);
    host.api.query_capability=nullptr;
    host.api.abi_minor=VISE_ABI_MINOR;
    assert(!level::start(base,&host.api));
    live_hooks::stop(false);
    live_hooks::stop();
    assert(host.removals==4&&!(level::gate.current()&1));
    assert(VirtualFree((void*)base,0,MEM_RELEASE));
    std::cout<<"PASS VISE hook descriptors, forwarding, conflict, retained detach and reload\n";
}

static live_hooks::Hook<SendFn> fallbackHook;
static void fallbackSend(P input,U n,const float* x,P bus,const float* a,const float* b){
    fallbackHook.forward()(input+1,n,x,bus,a,b);
}
static void checkHookFallback(){
    using live_hooks::HookStart;
    HookHost host(0);
    host.fallback=true;
    const auto attempt=[&]{
        constexpr B expected[]={0x55};
        assert(fallbackHook.start(reinterpret_cast<void*>(&fakeSend),HookHost::rvas[0],&fallbackSend,
                                  expected,&host.api)==HookStart::Started);
        SendFn volatile dispatch=fakeSend;
        dispatch(41,0,nullptr,0,nullptr,nullptr);
        assert(got[0]==42);
        fallbackHook.stop();
        dispatch(41,0,nullptr,0,nullptr,nullptr);
        assert(got[0]==41);
    };
    host.registrationStatus=VISE_ERR_NOT_SUPPORTED;
    attempt();
    host.registrationStatus=VISE_ERR_UNAVAILABLE;
    attempt();
    assert(host.registrations==2);
    host.api.abi_minor=5;
    attempt();
    host.api.abi_minor=6;
    const auto fullSize=host.api.size;
    host.api.size=offsetof(vise_host_api_v1,unregister_hook);
    attempt();
    assert(host.queries==2);
    host.api.size=fullSize;
    host.available=false;
    attempt();
    host.available=true;
    host.queryStatus=VISE_ERR_UNAVAILABLE;
    attempt();
    assert(host.queries==4&&host.registrations==2&&!host.removals);
    std::cout<<"PASS MinHook fallback for host status, old and truncated ABI, and capability checks\n";
}

static void checkIntegration(){
    assert(!signatures(0));
    assert(MH_Initialize()==MH_OK);
    void* trampoline{};
    assert(MH_CreateHook((void*)&fakeSend,(void*)&onSend,&trampoline)==MH_OK);
    original=reinterpret_cast<SendFn>(trampoline);
    assert(MH_EnableHook((void*)&fakeSend)==MH_OK);
    SendFn volatile dispatch=fakeSend;
    Block<0x300> nodes[5];
    image=P(VirtualAlloc(nullptr,0xb000000,MEM_RESERVE,PAGE_READWRITE));
    assert(image);
    for(U off:{0x9af29f8u,0xa924088u})
        assert(VirtualAlloc((void*)(image+off),16,MEM_COMMIT,PAGE_READWRITE));
    put(image,0x9af29f8,Pool{P(nodes),5,0x300});
    Block<0x1550> mix;P m=P(&mix);
    put(image,0xa924088,m);put(m,0x1548,7u);
    Block<0x820> buses[2];P up=P(buses),out=P(&buses[1]);
    put(m,0x14,2u);put(m,0x18,up);
    put(up,0x7d4,0u);put(up,0x802,B(1));
    put(out,0x7d4,1u);put(out,0x7d0,1u);put(out,0x7f8,1u);put(out,0x670,P(100));put(out,0x810,hash("sfx mix"));
    P ret=P(&nodes[4]);
    put(ret,0,image+0x65f4d30);put(ret,0x36,B(3));put(ret,0x240,1u);
    put(ret,8,H(7));put(ret,0x40,P(1));put(ret,0x48,H(0x3c00));
    Live live;
    Block<0x820> target;
    P bus=P(&target);
    put(bus,0x7d0,3u);put(bus,0x7f8,1u);put(bus,0x670,P(1));
    alignas(32) float x[256],g[16]{};
    std::fill_n(x,256,.5f);
    Block<0x600> input;
    P in=P(&input);
    put(in,0x5f4,7u);
    assert(gate.start(image));
    running=true;
    put(in,0x5f8,H(4));
    auto& watch=watches[4];
    watch.until=1;
    meter(in,1,x,bus,g,g);
    assert(!watch.until.load());
    P next=us()/1000+1000;
    watch.until=next;
    meter(in,1,x,bus,g,g);
    assert(watch.until.load()==next);
    watch.until=0;
    std::cout<<"PASS retire elapsed watch and retain fresh deadline\n";
    std::vector<Live::Ticket*> options;
    for(U i=0;i<4;i++){
        P node=P(&nodes[i]);
        put(node,0,image+0x65f4e20);put(node,8,H(7));
        auto& s=live.states[i];auto& id=s.prev.id;
        id.node=node;id.clip=50+i;id.decoder=60+i;id.ord=1;
        put(node,0x60,id.decoder);put(node,0x70,id.clip);put(node,0x68,65536u);
        s.ticket.line.kind=i;s.ticket.line.token=i+1;
        options.push_back(&s.ticket);
    }
    cue::Entry music{},radio{};music.kind=3;radio.kind=2;
    live.states[3].match=&music;live.states[2].match=&radio;
    auto sample=[&](){
        // The real HUD only polls once per frame. Two synthetic polls in
        // the same millisecond would show the previous frame's meter.
        live.trace.now=std::max(live.trace.now+1,us()/1000);
        for(U i:{2u,3u})live.states[i].advanced=live.trace.now;
        live.applyLevels(options);
    };
    U routes[]={hash("spchdsp_2"),hash("speech"),hash("radiodjsc_7"),hash("radiodjsc_3")};
    // Use the same synthetic speech source before, during and after a reload.
    RetainedObserver local{(void*)&fakeSend};
    assert(!local.resume(local.address));
    put(in,0x5f8,H(1));put(bus,0x810,routes[1]);g[0]=.5f;
    auto speech=[&](){
        // Stopping and starting the observer can take longer than the
        // 100 ms watch lifetime. Arm this source on each fresh tick.
        auto& s=live.states.at(1);
        auto pull=[&](){return watches[1].pull(identify(s.prev,1),s.ticket.line.token,us()/1000);};
        assert(!pull().count);
        auto before=calls;
        dispatch(in,3,x,bus,g,g);
        assert(calls==before+1);
        return pull();
    };
    assert(speech().count);
    for(int reload=0;reload<3;++reload){
        gate.close();running=false;local.stop();local.stop();
        assert(gate.drain());
        assert(local.stopped&&!local.resume(nullptr));
        assert(!speech().count);
        assert(local.resume((void*)&fakeSend)&&!local.stopped);
        assert(!local.resume(local.address));
        assert(gate.start(image));running=true;
        assert(speech().count);
    }
    // Start the four-source scenario with fresh bindings and deadlines.
    sample();
    assert(!live.measured&&live.levels[1]==-121);
    auto beforeChecks=calls;
    std::cout<<"PASS same speech source resumes after three observer reloads\n";
    for(U i=0;i<4;i++){
        put(in,0x5f8,H(i));
        put(bus,0x810,hash("delay_reflection"));
        g[0]=1;dispatch(in,3,x,bus,g,g);
        put(bus,0x810,routes[i]);
        g[0]=i%2?.5f:.00001f;
        dispatch(in,3,x,bus,g,g);
        assert(got[0]==in&&got[1]==3&&got[2]==P(x)&&got[3]==bus&&got[4]==P(g)&&got[5]==P(g));
    }
    put(in,0x5f8,H(4));
    for(auto name:{"radio_m_7","radio_s_3"}){
        put(up,0x810,hashName(name));meter(in,1,x,out,g,g);
    }
    put(in,0x5f8,H(3));
    sample();
    assert(calls==beforeChecks+8&&live.measured==4&&live.suppressed==1&&!faults.load());
    for(U i=0;i<4;i++)assert(options[i]->quiet==(i==0));
    put(bus,0x802,B(1));
    dispatch(in,3,x,bus,g,g);sample();
    assert(!live.measured&&live.states.at(3).gapStage==9);
    assert(live.levels[3]==-121); // no open source route
    put(bus,0x802,B(0));
    put(bus,0x807,B(1));
    // No source RMS is required. Keep the same receiver despite zero
    // upstream coefficient and an unsupported source energy calculation.
    g[0]=0;
    dispatch(in,3,x,bus,g,g);sample();
    assert(live.measured==1&&live.levels[3]==-12&&!options[3]->quiet);
    put(bus,0x810,hash("radio"));
    meter(in,3,x,bus,g,g);sample();
    assert(!live.measured&&live.states.at(3).gapStage==8);
    put(bus,0x810,routes[3]);
    g[0]=.5f;
    put(bus,0x807,B(0));
    put(P(&nodes[3]),0x70,P(999));
    dispatch(in,3,x,bus,g,g);sample();assert(!live.measured);
    Sleep(165);live.trace.now=us()/1000;
    live.applyLevels(options);
    assert(options[3]->quiet);
    cue::Entry program{};program.kind=3;
    auto& src=live.states[3];src.match=&program;
    src.monitor=++live.trace.now;
    put(P(&nodes[3]),0x70,src.prev.id.clip);
    std::vector<Live::Ticket*> noText;
    live.applyLevels(noText);assert(live.programs==1);
    dispatch(in,3,x,bus,g,g);
    src.advanced=src.monitor=++live.trace.now;
    live.applyLevels(noText);
    assert(live.measured==1&&live.levels[3]>-35&&noText.empty());
    Watch test;
    Binding id{1,2,3,4,2};P now=us()/1000;
    test.pull(id,10,now);
    test.direct(m,8,routes[3],3,1.f,now);
    auto gap=test.pull(id,10,now);
    assert(!gap.count&&gap.progress==7&&gap.target==routes[3]); // tick 7 cannot satisfy 8
    put(m,0x1548,8u);put(in,0x5f8,H(4));
    put(up,0x810,hash("radio_m_5"));meter(in,1,x,out,g,g);
    test.direct(m,8,routes[3],3,1.f,now);
    assert(!test.pull(id,10,now).count); // other station
    put(up,0x810,hash("radio_m_3"));g[0]=.001f;meter(in,1,x,out,g,g);
    test.direct(m,8,routes[3],3,1.f,now);
    auto weak=test.pull(id,10,now);
    assert(weak.count&&weak.power<1e-6);
    g[0]=.25f;meter(in,1,x,out,g,g);
    test.direct(m,8,routes[3],3,1.f,now);
    auto strong=test.pull(id,10,now);assert(strong.count&&strong.power>.01f);
    // A louder unrelated direct send in the same tick must leave the
    // measured radio return and its admission threshold unchanged.
    put(in,0x5fa,H(0));put(in,0x5f8,H(2));
    g[0]=1.f;meter(in,1,x,out,g,g);
    put(in,0x5f8,H(4));
    test.direct(m,8,routes[3],3,1.f,now);
    auto isolated=test.pull(id,10,now);
    assert(isolated.count&&isolated.power==strong.power);
    level::Settings base;
    level::Decision song,farSong;
    assert(song.allow(50,100,isolated,base,true));
    assert(!farSong.allow(50,100,isolated,Live::distanceLimit(base,3000),true));
    std::cout<<"PASS unrelated direct send ignored, receiver and distance preserved\n";
    // The scanner return remains diagnostic even if it is much quieter.
    Watch police;
    Binding who{1,2,3,4,1};
    assert(speechLane(0x789db58e)==4&&speechLane(hash("speech"))<0);
    police.pull(who,12,now);
    put(out,0x810,hash("scannerpos"));put(up,0x810,hash("spchdsp_4"));
    g[0]=.0005f;meter(in,1,x,out,g,g);
    police.batch.add(.01f,0x789db58e,now);
    police.direct(m,8,0x789db58e,4,.01f,now);
    auto audit=police.pull(who,12,now);
    assert(audit.scannerOut>0&&audit.scannerOut<1e-6&&audit.scannerIn==.01f&&audit.power==.01f);
    police.direct(m,9,0x789db58e,4,.01f,now);
    assert(police.pull(who,12,now).scannerOut<0);
    publish(scanner[4][9],9,m,.00001f);
    auto delayed=police.pull(who,12,now+21);
    assert(delayed.scannerIn==.01f&&delayed.scannerOut==.00001f&&!delayed.count);
    assert(police.pull(who,12,now+22).scannerOut<0);
    put(out,0x810,hash("sfx mix"));put(up,0x810,hash("radio_m_3"));g[0]=.25f;
    test.direct(m,8,routes[3],3,.000001f,now);
    assert(test.pull(id,10,now).power==strong.power); // same return despite weak source
    test.direct(m,8,routes[3],3,1.f,now);
    assert(!test.pull(id,11,now).count);
    // The old direct receiver never saw Radio_M_4 -> Dyn7 -> SFX Mix.
    static_assert(dynHashes[7]==0xfd22fd01&&dynHashes[9]==0xcfce2258&&dynHashes[15]==0xdae169f2);
    Block<0x820> chain[3]{};
    P upstreamBus=P(chain),mid=P(&chain[1]),sink=P(&chain[2]);
    put(m,0x14,3u);put(m,0x18,upstreamBus);
    for(U j=0;j<3;j++){
        P q=P(&chain[j]);put(q,0x7d4,j);put(q,0x7d0,1u);put(q,0x7f8,1u);put(q,0x670,P(100));
    }
    put(upstreamBus,0x802,B(1));put(upstreamBus,0x810,hash("radio_m_4"));
    put(mid,0x810,hash("dyn7"));put(sink,0x810,hash("sfx mix"));
    auto first=[&](U tick){
        put(m,0x1548,tick);put(mid,0x802,B(0));put(mid,0x7dc,1u);
        put(ret,0x4a,H(0));g[0]=.71f;meter(in,1,x,mid,g,g);
    };
    auto last=[&](U tick,U count=1){
        put(m,0x1548,tick);put(mid,0x802,B(1));put(mid,0x7dc,count);
        put(ret,0x4a,H(1));g[0]=.025f;meter(in,1,x,sink,g,g);
        return dynamicReturns[4][tick%32].get(tick,m);
    };
    first(25);
    assert(dynamicReturns[4][25].get(25,m)<0);
    auto returnPower=last(25);
    assert(std::abs(returnPower-.00015625f)<1e-8f&&dynamicReturns[3][25].get(25,m)<0);
    test.direct(m,25,hash("radiodjsc_4"),4,-1,now);
    auto pair=test.pull(id,11,now);assert(pair.viaDynamic&&pair.power==returnPower);
    publish(returns[4][25],25,m,.02f);test.direct(m,25,hash("radiodjsc_4"),4,-1,now);
    pair=test.pull(id,11,now);assert(!pair.viaDynamic&&pair.power==.02f);
    first(26);assert(last(26,2)<0); // shared bus
    assert(last(27)<0); // no link on this tick
    put(upstreamBus,0x810,hash("radio_s_4"));first(28);assert(last(28)<0);
    put(upstreamBus,0x810,hash("radio_m_4"));put(mid,0x810,hash("dynstereo7"));first(29);assert(last(29)<0);
    put(mid,0x810,hash("dyn7"));first(30);put(mid,0x810,hash("dyn8"));assert(last(30)<0);
    put(mid,0x810,hash("scannerpos"));put(upstreamBus,0x810,hash("spchdsp_4"));
    first(31);last(31);
    police.direct(m,31,hash("spchdsp_4"),4,.01f,now);
    auto tail=police.pull(who,12,now);
    assert(!tail.count&&tail.scannerPos>0&&tail.scannerPos<tail.scannerOut);
    put(sink,0x810,hash("spatial_reverb"));first(32);last(32);
    police.direct(m,32,hash("spchdsp_4"),4,.04f,now);
    auto room=police.pull(who,12,now);
    assert(room.room.out>0&&room.front.out<0&&room.spatial.out<0);
    // A delayed SFX return remains bound to its original tick.
    put(sink,0x810,hash("sfx mix"));last(32);
    auto late=police.pull(who,12,now+10);
    assert(late.spatial.tick==32&&late.spatial.out>0&&!late.count);
    put(mid,0x810,hash("scannerfe"));put(sink,0x810,hash("bed channels"));
    first(33);last(33);
    police.direct(m,33,hash("spchdsp_4"),4,.1f,now);
    auto fe=police.pull(who,12,now+11);
    assert(fe.front.tick==33&&fe.front.out>0&&fe.spatial.out<0&&!fe.count);
    // Loudest scanner input and loudest spatial output are on different ticks.
    for(U tick:{34u,35u}){
        float send=tick==34?.1f:.01f;
        publish(scanner[4][tick%32],tick,m,send);
        publish(scannerPosIn[4][tick%32],tick,m,send);
        publish(scannerPosOutput[tick%32],tick,m,tick==34?.001f:.006f);
        police.direct(m,tick,hash("spchdsp_4"),4,.5f,now);
    }
    auto peak=police.pull(who,12,now+20);
    assert(!peak.count&&peak.scannerOut==.1f&&peak.spatial.tick==35&&
           peak.spatial.out==.006f&&peak.spatial.in==.01f&&peak.front.out<0);
    // 0.8.20. A complete game-like chain through the actual callback and UI poll.
    assert(VirtualAlloc((void*)(image+0x9ac81c0),32,MEM_COMMIT,PAGE_READWRITE));
    Block<0x820> graph[5]{};
    P dsp=P(graph),pos=P(graph+1),sfx=P(graph+2),feBus=P(graph+3),wet=P(graph+4);
    put(m,0x14,5u);put(m,0x18,dsp);
    for(U j=0;j<5;++j){
        P b=P(graph+j);
        put(b,0x7d4,j);put(b,0x7d0,j==2?16u:1u);
        put(b,0x7f8,1u);put(b,0x7dc,1u);put(b,0x670,P(1));
    }
    put(dsp,0x810,hash("spchdsp_1"));put(pos,0x810,hash("scannerpos"));
    put(sfx,0x810,hash("sfx mix"));put(wet,0x810,hash("spatial_reverb"));
    put(feBus,0x810,hash("scannerfe"));put(feBus,0x802,B(1));put(feBus,0x7dc,0u);
    put(pos,0x7c8,1u);put(image+0x9ac81c0,0x18,H(3));put(image+0x9ac81c0,0x1a,B(1));
    auto& ps=live.states[0];
    U t=200;
    float opposite[256];std::fill_n(opposite,256,-.5f);
    float cleared[256]{};
    enum { Cleared=12, ClearedSharedPos, ClearedWithQuietReturn, ClearedWithoutPosInput };
    auto verify=[&](float gain,int mode,bool quiet,int expected){
        ++ps.ticket.line.token;
        sample(); // arm new binding
        put(m,0x1548,t);put(in,0x5f8,H(0));
        put(dsp,0x802,B(0));put(pos,0x802,B(0));put(feBus,0x80a,B(mode==3?0:1));
        put(dsp,0x7dc,mode==11?3u:1u);
        put(pos,0x7dc,(mode==4||mode==ClearedSharedPos)?2u:1u);
        g[0]=.1f;meter(in,1,x,dsp,g,g);
        if(mode==7){put(bus,0x810,hash("speech"));meter(in,1,x,bus,g,g);}
        if(mode==2||mode==3||mode==4||mode==7||mode==8)put(dsp,0x7dc,2u);
        put(dsp,0x802,B(1));put(in,0x5f8,H(4));put(ret,0x4a,H(0));
        meter(in,1,mode==ClearedWithoutPosInput?cleared:x,pos,g,g);
        put(pos,0x802,B(1));put(ret,0x4a,H(1));
        g[0]=gain;
        if(mode!=5)meter(in,16,mode>=Cleared?cleared:x,sfx,g,g);
        if(mode==ClearedWithQuietReturn){g[0]=.001f;meter(in,16,x,sfx,g,g);}
        if(mode==1||mode==6){
            sample();assert(ps.ticket.quiet); // no partial decision
            meter(in,16,mode==6?opposite:x,sfx,g,g);
        }
        if(mode==9){
            put(ret,0x48,H(0x3800));meter(in,16,x,sfx,g,g);put(ret,0x48,H(0x3c00));
        }
        if(mode==10){
            put(ret,0x240,2u);meter(in,16,x,sfx,g,g);put(ret,0x240,1u);
        }
        if(mode==8){g[0]=.05f;meter(in,1,x,wet,g,g);}
        put(m,0x1548,++t);put(in,0x5f8,H(65535));meter(in,1,x,bus,g,g);
        sample();
        assert(ps.ticket.quiet==quiet&&live.levels[0]==expected);
    };
    verify(.001f,0,true,-66);verify(.1f,0,false,-26);
    verify(.012f,1,true,-38);verify(.1f,6,true,-120);
    verify(.001f,2,true,-66);verify(.1f,2,false,-26);
    verify(.001f,11,true,-66);
    for(int mode:{3,5,7,9,10})verify(.001f,mode,false,-26);
    for(int mode:{4,8})verify(.001f,mode,true,-66);
    live.thresholds[0].change(-35);verify(.001f,0,false,-66);
    live.thresholds[0].change(0,false,true);
    verify(.1f,Cleared,false,-26);
    verify(.1f,ClearedSharedPos,false,-26); // The cleared tail cannot veto an ambiguous path.
    verify(.1f,ClearedWithQuietReturn,true,-66);
    verify(.1f,ClearedWithoutPosInput,true,-120);
    verify(0.f,Cleared,true,-120); // Both gain endpoints are closed.
    live.thresholds[0].change(15);verify(.1f,Cleared,true,-26);
    live.thresholds[0].change(0,false,true);
    assert(hash("Pad")==0x5eefefd6u&&family(hash("Pad"))==1);
    std::cout<<"PASS spatial scanner return gate, FE, multi-input, ramp boundary, room, missing and other sends\n";
    assert(!faults.load());gate.close();assert(gate.drain());VirtualFree((void*)image,0,MEM_RELEASE);
    running=false;sample();for(auto t:options)assert(!t->quiet);
    local.stop();
    dispatch(in,3,x,bus,g,g);assert(calls==beforeChecks+13);
    assert(MH_Uninitialize()==MH_OK);
    original=nullptr;
    std::cout<<"PASS local send callback, all 4 kinds, simultaneous levels, reuse, bypass and unchanged forwarding\n";
}
static void checkMusic(){
    assert(level::gate.start(1));
    Live live;
    cue::Entry track{};track.kind=3;
    auto& a=live.states[0];auto& b=live.states[1];
    Live::Ticket npc{},radio{};npc.line.kind=1;radio.line.kind=2;
    std::vector<Live::Ticket*> opts{&npc,&a.ticket,&b.ticket,&radio};
    live.trace.now=1500;
    for(auto s:{&a,&b}){s->match=&track;s->monitor=s->advanced=1500;s->ticket.line.kind=3;}
    Batch low;low.add(.000001f,0,1500);
    live.recordMeter(a,3,low);live.chooseBroadcast(opts);
    assert(live.levels[3]==-60&&live.leaders[1]==NA);
    a.broadcastAt=0;b.ticket.quiet=false;
    a.meterBroadcast(1500,.007f);b.meterBroadcast(1500,.01f);
    live.chooseBroadcast(opts);
    assert(live.leaders[1]==1&&a.ticket.quiet&&!b.ticket.quiet&&!npc.quiet&&!radio.quiet);
    opts={&a.ticket};a.ticket.quiet=false;live.chooseBroadcast(opts);
    assert(a.ticket.quiet); // no lyrics during a foreground instrumental
    b.advanced=0;a.ticket.quiet=false;live.chooseBroadcast(opts);
    assert(live.leaders[1]==0&&!a.ticket.quiet);
    auto& x=live.states[2];auto& y=live.states[3];
    cue::Entry speech{};speech.kind=2;
    for(auto row:{&x,&y}){row->match=&speech;row->monitor=row->advanced=1500;row->ticket.line.kind=2;}
    x.meterBroadcast(1500,.01f);y.meterBroadcast(1500,.02f);
    a.station=4;x.station=4;y.station=5;
    opts={&x.ticket,&y.ticket,&a.ticket,&npc};
    live.chooseBroadcast(opts);
    assert(x.ticket.quiet&&!y.ticket.quiet&&!npc.quiet&&!a.ticket.quiet);
    assert(live.leaders[0]==3&&live.leaders[1]==0);
    for(auto p:{&x,&y}){
        p->rangeAt=1500;p->rangeStation=p->station;p->rangeControl=p->control;
        p->range={300,1,0,1};
    }
    x.range.distance=100;
    auto select=[&](U expected){
        live.focus[0]={}; // unrelated distance cases, no shared history
        x.ticket.quiet=y.ticket.quiet=false;
        live.chooseBroadcast(opts);
        assert(live.leaders[0]==expected&&live.leaders[1]==0);
        assert(x.ticket.quiet==(expected==3)&&y.ticket.quiet==(expected==2));
    };
    select(2);assert(y.ticket.farther);
    x.range.positive=2;select(3);
    x.range.positive=1;y.range.missing=1;select(3);
    y.range.missing=0;y.rangeAt=1300;select(3);
    y.rangeAt=1500;x.rangeStation=9;select(3);
    x.rangeStation=4;x.range.distance=300;select(3);
    x.range.distance=100;x.polled=1500;x.ticket.quiet=true;
    live.chooseBroadcast(opts);assert(live.leaders[0]==3);
    x.ticket.quiet=false;y.advanced=0;
    opts={&x.ticket,&a.ticket};live.chooseBroadcast(opts);
    assert(!x.ticket.quiet&&!a.ticket.quiet);
    Watch w;Binding id{7,2,3,4,2};
    w.pull(id,33,1500);
    level::Settings music{};
    assert(identify({},3).receiverOnly()&&identify({},2).receiverOnly()&&!identify({},1).receiverOnly());
    for(U i=0;i<3;i++){
        float x=i==2?.00001f:.0631f,rx=i==1?.000001f:.00158f;
        publish(returns[0][i],i,8,rx);w.direct(8,i,1,0,x,1500);
        auto batch=w.pull(id,33,1500);
        level::Decision d;
        assert(d.allow(1,1500,batch,music,true)==(i!=1));
    }
    // Only the return matters even when the upstream levels are reversed.
    publish(returns[0][6],6,8,.000001f);
    publish(returns[0][7],7,8,.1f);
    w.direct(8,6,1,0,.1f,1510);w.direct(8,7,1,0,.000001f,1510);
    auto split=w.pull(id,33,1510);
    assert(split.power==.1f);
    Binding song=id;++song.clip;
    assert(!w.pull(song,33,1510).count);
    w.direct(8,6,1,0,.1f,1510);
    auto tooQuiet=w.pull(song,33,1510);
    level::Decision gate;
    assert(!gate.allow(33,1510,tooQuiet,music,true));
    w.direct(8,7,1,0,-1,1510);
    auto rx=w.pull(song,33,1510);
    assert(rx.power==.1f&&gate.allow(33,1510,rx,music,true));
    live.trace.now=1510;a.monitor=1510;
    live.recordMeter(a,3,rx);live.chooseBroadcast(opts);
    assert(live.levels[3]==-10);
    w.direct(8,8,1,0,-1,1510);
    assert(!w.pull(song,33,1510).count);
    publish(returns[1][8],8,8,.5f);
    publish(returns[0][8],8,9,.5f);
    assert(!w.pull(song,33,1520).count);
    publish(returns[0][8],8,8,.02f);
    assert(w.pull(song,33,1530).power==.02f);
    assert(!w.pull(song,33,1531).count);
    w.direct(8,9,1,0,-1,1530);
    assert(!w.pull(song,33,1530).count);
    publish(returns[0][9],9,8,.1f);
    assert(!w.pull(song,34,1540).count&&!w.pull(song,34,1541).count);
    w.direct(8,10,1,0,-1,1541);
    assert(!w.pull(song,34,1545).count);
    publish(returns[0][10],10,8,.1f);
    assert(!w.pull(song,34,1642).count);
    level::gate.close();
    std::cout<<"PASS radio and music receiver only, delayed pairing, isolation and expiry\n";
}
static void checkBriefProbe(){
    using B=lc::BriefProbe;
    B probe;cue::Trace trace;
    B::Stats snapshot{{0,98,3},5};
    assert(snapshot.valid());
    auto reader=[&](uint64_t p,auto& out){
        const unsigned char a[]={0x48,0x8b,0x0d,0x17,0x31,0x29,0x08};
        const unsigned char b[]={0x48,0x8b,0x0d,0xbf,0xfe,0x92,0x05};
        uint64_t ptr=0x20000; const void* source=nullptr;
        switch(p){
            case 0x1b91caa:source=a;break;
            case 0x44f4f02:source=b;break;
            case 0x9e24dc8:source=&ptr;break;
            case 0x20000+0x710:source=&snapshot.ring;break;
            case 0x20000+0xdc+0xc:source=&snapshot.kind;break;
            default:return false;
        }
        memcpy(&out,source,sizeof out);return true;
    };
    probe.poll(0,100,reader,trace);assert(probe.seen&&probe.prev==snapshot);
    snapshot.ring.write=100;probe.poll(0,200,reader,trace);assert(probe.missing);
    snapshot.ring.write=0;snapshot.ring.count=101;probe.poll(0,300,reader,trace);assert(probe.missing);
    snapshot.ring.count=2;probe.poll(0,400,reader,trace);assert(!probe.missing);
    B unknown;unknown.poll(1,100,reader,trace);assert(!unknown.supported&&!unknown.seen);
    std::cout<<"PASS history ring snapshot, invalid count, index and profile guards\\n";
}

static void checkSongTitle(){
    Live live;
    live.ui=std::make_unique<NativeDialogue>(nullptr);
    auto& d=live.ui->display;
    auto& titles=d.titles;
    titles.names={{101,L"First"},{202,L"Second"}};
    titles.loaded=true;
    cue::Choice song{};song.kind=3;song.track=101;song.text="♪ lyric ♪";
    d.anchors[3].custom=true;
    assert(d.songText(song)=="First\n♪ lyric ♪");
    d.anchors[3].custom=false;d.anchors[3].notification=true;
    assert(d.songText(song)=="First: ♪ lyric ♪");
    d.categories[3]=false;assert(d.songText(song)==song.text);
    d.categories[3]=true;
    d.anchors[3].notification=false;
    assert(d.songText(song)=="First: ♪ lyric ♪");
    d.showTitle=false;assert(d.songText(song)==song.text);
    d.showTitle=true;song.track=303;
    assert(d.songText(song)==song.text);
    d.showNotes=false;
    assert(d.songText(song)=="lyric");
    d.showTitle=false;
    for(const std::string incomplete:{"♪", "♪ lyric", "lyric ♪", "♪ ♪"}){
        song.text=incomplete;
        assert(d.songText(song)==incomplete);
    }
    song.text="♪  ♪";assert(d.songText(song).empty());
    song.text="♪ lyric ♪";d.categories[3]=false;assert(d.songText(song)==song.text);
    d.categories[3]=true;song.kind=2;assert(d.songText(song)==song.text);
    std::cout<<"PASS song title direct lookup, notes opt-out and exact wrapper boundaries\n";
}

static void checkBroadcastFocus(U kind){
    Live live;
    cue::Entry first{},other{};
    first.kind=other.kind=kind;first.first=101;other.first=202;
    if(kind==3){first.track=101;other.track=202;}
    auto& a=live.states[1];auto& b=live.states[2];
    a.station=11;b.station=22;a.match=&first;b.match=&other;
    auto step=[&](P now,bool lyric,U expected,U distance=300,float power=.01f){
        live.trace.now=now;
        std::vector<Live::Ticket*> rows;
        for(auto* s:{&a,&b}){
            bool text=s==&b||lyric;
            s->monitor=s->advanced=s->broadcastAt=now;
            s->broadcastPower=s==&a?power:.03f;
            s->rangeStation=s->station;s->rangeControl=s->control;
            s->rangeAt=distance==NA?0:now;
            s->range={s==&a?distance:600,1,0,1};
            auto limit=Live::distanceLimit(live.thresholds[kind],s->range.distance);
            auto token=text?(s==&b?2ull:now<6000?1ull:3ull):0ull;
            s->run=s==&a?10:20;
            s->ticket.quiet=!s->accept(token,now,{s->broadcastPower,1},limit,live.leaders[kind-2]==(s==&a?1:2));
            s->lineToken=token;
            if(!text)continue;
            s->polled=now;s->ticket.line.kind=kind;s->ticket.line.token=token;
            rows.push_back(&s->ticket);
        }
        live.chooseBroadcast(rows);
        if(live.leaders[kind-2]!=expected)
            std::cerr<<"kind "<<kind<<" t="<<now<<" owner="<<live.leaders[kind-2]<<" expected "<<expected<<'\n';
        assert(live.leaders[kind-2]==expected);
        assert(b.ticket.quiet==(expected==1));
        if(lyric)assert(a.ticket.quiet==(expected==2));
        if(!lyric&&expected==1)assert(rows.size()==1&&rows.front()->quiet);
    };
    // Near A has lyrics at 1-3 and 6-7 seconds. Louder B must not fill
    // the break, even when both ranges are temporarily unavailable.
    for(P now=1000;now<7000;now+=50)
        step(now,now<3000||now>=6000,1,now>=2000&&now<6500?NA:300);
    // A falls below threshold during the break, without a priority change.
    for(P now=7000;now<8000;now+=50)step(now,false,1,300,.000001f);
    step(8000,false,2,300,.000001f);
    // A valid slot with a different song cannot inherit the previous lock.
    if(kind==3)other.track=303;else other.first=303;
    step(8050,true,1);
    // A moves away. A brief pass is ignored, a sustained approach wins.
    for(P now=8100;now<=8500;now+=50)step(now,false,now==8500?2:1,1200);
    std::cout<<"PASS broadcast "<<kind<<" across cues, interlude, lost distance, distance release and slot reuse\n";
}
static void checkStationHold(){
    Live live;
    cue::Entry radio{};radio.kind=2;
    auto& a=live.states[1];auto& b=live.states[2];
    a.station=11;b.station=22;
    std::vector<Live::Ticket*> options{&a.ticket,&b.ticket};
    auto step=[&](P t,bool wins,U expected,bool aMuted=false){
        live.trace.now=t;
        for(auto s:{&a,&b}){
            s->monitor=s->polled=s->advanced=s->broadcastAt=t;
            s->match=&radio;s->ticket.line.kind=2;s->ticket.quiet=false;
        }
        a.ticket.quiet=aMuted;a.broadcastPower=.02f;b.broadcastPower=wins?.03f:.01f;
        live.chooseBroadcast(options);
        assert(live.leaders[0]==expected);
        assert(a.ticket.quiet==(expected==2)&&b.ticket.quiet==(expected==1));
    };
    step(1000,false,1);
    for(P now=1050;now<=1500;now+=50)step(now,now%100!=0,1);
    for(P now=1550;now<1950;now+=50)step(now,true,1);
    step(1950,true,1); // a louder station alone cannot take over
    step(2000,true,2,true);
    b.station=33;step(2050,false,1);
    step(2100,true,2,true);
    for(auto p:{&a,&b}){
        p->rangeAt=2150;p->rangeStation=p->station;p->rangeControl=p->control;
        p->range={p==&a?100u:300u,1,0,1};
    }
    step(2150,true,2); // a small change alone does not cause oscillation
    b.range.distance=1200;
    for(P now=2200;now<=3000;now+=50){
        a.rangeAt=b.rangeAt=now;
        a.range.nativeAt=now==2550?2000:now; // stale range interrupts the vote
        step(now,true,now==3000?1:2);
    }
    std::cout<<"PASS station oscillation, sustained challenge, identity reuse, immediate mute and distance\n";
}
static void continuity(){
    for(U kind:{2u,3u}){
        cue::Entry e{};e.kind=kind;
        Live::Source s;s.match=&e;s.station=22;s.control=123;s.clock.track=32;
        level::Settings setting;P now=2000,seq=0;
        auto step=[&](P cue,float power,bool lead=true){
            now+=50;
            s.binding(now,seq,setting);
            Batch b;if(power>=0)b.add(power,1,now);
            auto pass=s.accept(cue,now,b,setting,lead);
            if(cue)s.lineToken=cue;
            return pass;
        };
        float low=.00008f,high=.001f;
        assert(!step(1,low)&&step(1,high));
        assert(step(2,low));
        for(int i=0;i<8;i++)assert(!step(0,low));
        assert(step(3,low)&&step(3,high));
        assert(!step(4,-1)&&!step(4,0)&&step(4,low));
        for(int i=0;i<20;i++)step(0,low);
        assert(!step(5,low)&&step(5,high));
        ++s.station;assert(!step(6,low)&&step(6,high));
        ++s.clock.track;assert(!step(7,low)&&step(7,high));
        ++s.control;assert(!step(8,low)&&step(8,high));
        setting.change(1);assert(!step(9,low)&&step(9,high));
        now+=180;assert(!step(10,low)&&step(10,high));
        assert(!step(11,low,false)&&step(11,high));
        s.run=0;assert(!step(12,low));
        step(0,high,false);assert(!step(13,low));
    }
    std::cout<<"PASS radio and lyrics cross-cue continuity, release and boundaries\n";
}
static void scannerMath(){
    spatialGate::Sum v;
    float x[256]{},a[2]{1,0},b[2]{0,1};
    x[0]=1;
    assert(v.send(x,1,a,b)&&v.power()==1.f/(256*256*256));
    v.clear();assert(v.power()==0);
    std::fill_n(x,256,.5f);
    assert(v.send(x,2,a,a)&&v.send(x,2,b,b)&&v.power()==.25f);
    assert(!v.send(nullptr,2,a,b)&&!v.send(x,17,a,b));
    v.clear();
    float sparse[16]{};
    sparse[15]=1;
    assert(v.send(x,16,sparse,sparse)&&v.power()==.25f);
    sparse[15]=0;sparse[7]=.5f;
    assert(v.send(x,16,sparse,sparse)&&v.power()==.25f);
    v.clear();
    assert(v.send(x,16,sparse,sparse)&&v.power()==.0625f);
    v.clear();
    sparse[7]=0;sparse[15]=.5f;
    assert(v.send(x,16,sparse,sparse)&&v.power()==.0625f);
    spatialGate::Meter agg;
    assert(agg.begin(7,1));agg.update(7,1,[&](auto& block){
        block.link(20,30,true);
        block.receive(30,40,x,2,a,a);
    });
    spatialGate::Reading r;
    assert(!agg.read(7,1,r));
    agg.advance(7,2);
    assert(!agg.read(8,1,r)&&!agg.read(7,33,r)&&agg.read(7,1,r)&&!r.reason&&r.power==.25f);
    auto unclear=r;unclear.reason=spatialGate::SharedPos;
    Batch distant;distant.resolve(unclear,20,.01f,1,2,.00031623f,.00012f);
    assert(distant.weakReturn.out==.00012f&&distant.power==.00012f);
    distant.add(.02f,hash("speech"),2);assert(distant.power==.02f);
    Batch ambient;ambient.resolve(unclear,20,.00001f,1,2,.00031623f,.05f);
    assert(ambient.power==.00001f&&ambient.weakReturn.out<0);
    for(U reason:{spatialGate::Front,spatialGate::Timeout,spatialGate::Unsupported}){
        unclear.reason=reason;
        Batch independent;independent.resolve(unclear,20,.1f,1,2,.00031623f,.00001f);
        assert(independent.power==.1f&&independent.weakReturn.out<0);
    }
    Batch cap;cap.resolve(r,20,.00001f,1,2,.0001f);
    assert(cap.power==.00001f&&cap.spatialCount==1);
    r.shared=true;
    Batch shared;shared.resolve(r,20,.00001f,1,2,.0001f);
    assert(shared.power==.00001f&&!shared.spatialCount&&shared.sharedLow.out<0);
    r.power=1e-8f;
    Batch soft;soft.resolve(r,20,.05f,1,2,.0001f);
    assert(soft.power==r.power&&soft.sharedLow.out==r.power&&!soft.spatialCount);
    Batch wrong;wrong.resolve(r,21,.05f,1,2,.0001f);
    assert(wrong.power==.05f&&wrong.sharedLow.out<0);
    r.shared=false;
    Watch w;Binding id{1,2,3,4,1,true};w.pull(id,100,100);
    assert(w.direct(9,19,hash("spchdsp_0"),0,.25f,100,20));
    assert(w.pull(id,100,105).spatialWait==1);
    auto fallback=w.pull(id,100,125);
    assert(fallback.power==.25f&&fallback.spatialFallback==(1u<<spatialGate::Timeout));
    assert(!w.pull(id,100,126).count);
    w.direct(9,20,hash("spchdsp_0"),0,.25f,127,20);
    assert(!w.pull(id,101,129).count&&!w.pull(id,101,160).count);
    level::Decision hold;level::Settings settings;Batch low; r.power=1e-9f;
    low.resolve(r,20,.1f,1,0,.0001f);
    assert(hold.allow(7,10,{.1f,1},settings));
    for(U t=60;t<1060;t+=50)assert(hold.allow(7,t,low,settings));
    assert(!hold.allow(7,1060,low,settings));
    settings.enabled=false;
    assert(hold.allow(8,1061,low,settings));
}
static void checkAudioLookups(){
    std::mt19937 rng(42);
    for(auto id:dynHashes){
        assert(dynSlot(id)>=0);
        assert(dynSlot(id^1u)==-1); // same bucket, different ID
    }
    for(int n=0;n<100000;n++){
        U id=rng();
        auto pos=std::find(dynHashes.begin(),dynHashes.end(),id);
        assert(dynSlot(id)==(pos==dynHashes.end()?-1:int(pos-dynHashes.begin())));
    }
    Block<256> flags;
    for(U count=0;count<=2048;++count){
        for(auto& b:flags.bytes)b=count%4==0?0:count%4==1?255:B(rng());
        live_pool::ActiveSources active{flags,count};
        U j;
        for(U i=0;i<count;++i)
            if(flags.bytes[i/8]&(1u<<(i%8)))assert(active.next(j)&&j==i);
        assert(!active.next(j));
    }
    std::cout<<"PASS mixer lookup and source order for all pool sizes\n";
}
static void checkThresholdRevision(){
    level::Settings limit;
    Batch loud{.01f,1}, nearLimit{.0005f,1}, edge{.0002f,1}, low{.0001f,1}, mute{0.f,1};
    level::Decision speech;
    assert(speech.allow(1,100,loud,limit));
    limit.change(1);
    assert(speech.allow(1,150,nearLimit,limit));
    for(P now=200;now<=1250;now+=50)assert(speech.allow(1,now,edge,limit));
    assert(speech.allow(1,1300,{},limit));
    for(P now=1350;now<2350;now+=50)assert(speech.allow(1,now,low,limit));
    assert(!speech.allow(1,2350,low,limit));
    level::Decision unknown, silent, preloaded;
    Batch unknownBus;unknownBus.add(-1.f,1,100);
    assert(!unknown.allow(1,100,unknownBus,limit)&&unknown.allow(1,200,unknownBus,limit));
    assert(!silent.allow(1,100,mute,limit)&&!silent.allow(1,200,mute,limit));
    assert(!preloaded.allow(1,100,{},limit,true)&&!preloaded.allow(1,200,unknownBus,limit,true));
    std::cout<<"PASS threshold edits, 3 dB speech hysteresis, 1000 ms release, missing/unknown/muted/preloaded\n";
}
static void checkBroadcastRevision(){
    Batch loud{.01f,1}, nearLimit{.0005f,1};
    for(U kind:{2u,3u}){
        Live::Source source;
        cue::Entry entry{};entry.kind=kind;source.match=&entry;
        source.station=10;source.clock.track=20;source.control=30;
        level::Settings setting;
        P seq=0, now=100;
        auto step=[&](P cue,const Batch& b){
            source.binding(now,seq,setting);
            bool accepted=source.accept(cue,now,b,setting,true);
            source.lineToken=cue;
            now+=50;
            return accepted;
        };
        assert(step(1,loud));
        setting.change(1);
        assert(step(1,nearLimit)&&step(1,{}));
        setting.change(8);
        assert(!step(1,{})); // An earlier level below the stricter limit does not hold.
        assert(!step(1,nearLimit));
        assert(step(1,loud));
        setting.change(-8);
        assert(!step(2,nearLimit)); // A different line does not inherit a revised gate.
        assert(step(2,loud));
        ++source.station;
        assert(!step(2,{})&&!step(2,nearLimit)&&step(2,loud));
    }
    std::cout<<"PASS broadcast threshold edits, sample gap, new cue and retune\n";
}
static void checkDiagnosticSaturation(){
    assert(gate.start(1));
    Watch watch;
    Binding police{1,2,3,4,1,true};
    constexpr U lane=hash("spchdsp_0");
    constexpr P mixer=9;
    watch.pull(police,77,100);
    for(U tick=100;tick<124;++tick)
        assert(watch.direct(mixer,tick,lane,0,.05f,100));
    assert(watch.used==24&&!watch.pull(police,77,105).count&&watch.used==24);
    float samples[256]{}, gain=1.f;
    std::fill_n(samples,256,.01f);
    auto& spatial=spatialGate::meter;
    assert(spatial.begin(mixer,124));
    spatial.update(mixer,124,[&](auto& block){
        block.link(20,30,true);
        block.receive(30,40,samples,1,&gain,&gain);
    });
    // The production fallback on a full queue is the strong upstream send.
    if(!watch.direct(mixer,124,lane,0,.05f,110,20))watch.batch.add(.05f,lane,110);
    spatial.advance(mixer,125);
    auto quiet=watch.pull(police,77,125);
    assert(quiet.count==1&&quiet.spatialCount==1&&quiet.power<.0002f);
    level::Decision distant;
    assert(!distant.allow(7,125,quiet,level::Settings{}));
    assert(!watch.pull(police,77,130).count); // Diagnostic retry cannot re-admit.
    // Modulo slot collision: the following return is a different mixer/tick.
    Watch radio;
    Binding broadcast{1,2,3,4,2,false};
    radio.pull(broadcast,78,140);
    assert(radio.direct(mixer,33,123,0,-1.f,145));
    publish(returns[0][1],65,mixer,.8f);
    assert(!radio.pull(broadcast,78,150).count);
    publish(returns[0][1],33,mixer+1,.9f);
    assert(!radio.pull(broadcast,78,155).count);
    publish(returns[0][1],33,mixer,0.f);
    auto measured=radio.pull(broadcast,78,160);
    assert(measured.count==1&&measured.power==0.f);
    assert(!radio.pull(broadcast,79,165).count);
    gate.close();assert(gate.drain());
    std::cout<<"PASS 24 diagnostic retries, distant police voice and two exact mixer/tick collision misses\n";
}
static void checkReceiverCollision(){
    using namespace receiver;
    assert(receiver::gate.start(1));
    {
        auto lease=receiver::gate.enter();
        Key a{0x10000,10,20,30,40,1};
        Key b{0x11010,11,21,31,41,1};
        assert(a.object!=b.object && &cell(a.object)==&cell(b.object));
        receiver::publish({a,100,{1,2,3}},lease);
        receiver::publish({b,110,{4,5,6}},lease);
        Sample out;
        assert(lookup(a,110,out)==receiver::Native&&out.xyz[0]==1);
        assert(lookup(b,110,out)==receiver::Native&&out.xyz[0]==4);
        assert(lookup(a,99,out)==receiver::Expired);
        assert(lookup(a,250,out)==receiver::Native&&lookup(a,251,out)==receiver::Expired);
        Key tuned=a;++tuned.station;
        assert(lookup(tuned,120,out)==receiver::Pending);
        receiver::publish({tuned,120,{7,8,9}},lease);
        receiver::publish({a,119,{1,2,3}},lease);
        assert(lookup(a,120,out)==receiver::Pending&&lookup(tuned,120,out)==receiver::Native&&out.xyz[0]==7);
        assert(lookup(b,120,out)==receiver::Native&&out.xyz[0]==4);
        Key c{0x12020,12,22,32,42,1};
        assert(&cell(c.object)==&cell(a.object));
        receiver::publish({c,130,{10,11,12}},lease);
        assert(lookup(b,130,out)==receiver::Pending);
        assert(lookup(tuned,130,out)==receiver::Native&&lookup(c,130,out)==receiver::Native&&out.xyz[0]==10);
    }
    receiver::gate.close();assert(receiver::gate.drain());
    assert(receiver::gate.start(1));
    Sample out;
    assert(lookup({0x12020,12,22,32,42,1},130,out)==receiver::Pending);
    receiver::gate.close();assert(receiver::gate.drain());
    std::cout<<"PASS receiver slot collisions, station replacement, old/future samples and reload\n";
}
int main(int argc,char** argv){
    _set_error_mode(_OUT_TO_STDERR);
    if(argc==2&&std::string_view(argv[1])=="onsets"){
        P serial,ms;
        U bitsPower;
        float adjustment;
        level::Settings s;
        level::Decision gate;
        while(std::cin>>serial>>ms>>bitsPower>>adjustment){
            s.distanceDb=adjustment;
            Batch sample;sample.add(std::bit_cast<float>(bitsPower),1,ms);
            if(gate.allow(serial,ms,sample,s,true))std::cout<<serial<<" "<<ms<<"\n";
        }
        return std::cin.eof()?0:2;
    }
    if(argc==2){
        std::string_view mode(argv[1]);
        if(mode=="m4b-threshold"){checkThresholdRevision();return 0;}
        if(mode=="m4b-broadcast"){checkBroadcastRevision();return 0;}
        if(mode=="m4b-scanner"){checkDiagnosticSaturation();return 0;}
        if(mode=="m4b-receiver"){checkReceiverCollision();return 0;}
        return 2;
    }
    checkThresholdRevision();
    checkBroadcastRevision();
    checkDiagnosticSaturation();
    checkReceiverCollision();
    checkAudioLookups();
    scannerMath();
    for(U k:{2u,3u}){
        Live::Source s;cue::Entry program{};program.kind=k;s.match=&program;
        level::Settings base;P seq=0;
        auto farLimit=Live::distanceLimit(base,3000);
        const auto run=s.binding(500,seq,farLimit);
        assert(!s.accept(1,500,{.001f,1},farLimit,true));
        assert(s.binding(550,seq,base)==run&&s.accept(1,550,{.001f,1},base,true));
        assert(s.binding(600,seq,farLimit)==run&&s.accept(2,600,{.001f,1},farLimit,true));
        for(P now=650;now<1600;now+=50){
            assert(s.binding(now,seq,farLimit)==run&&s.accept(2,now,{.001f,1},farLimit,true));
        }
        assert(!s.accept(2,1600,{.001f,1},farLimit,true));
    }
    checkBriefProbe();checkSongTitle();continuity();
    checkStationHold();checkBroadcastFocus(2);checkBroadcastFocus(3);
    checkEnergy();checkPolicy();checkIntegration();checkMusic();
    checkHostHooks();checkHookFallback();
}
