#define LC_TEST
#include "live.hpp"
#include "overhead.hpp"
#include "spatial_adapter.hpp"
#include <cassert>
#include <iostream>
#include <latch>
using namespace lc;
using namespace lc::spatial;
static void put(P addr,U off,auto val){std::memcpy((void*)(addr+off),&val,sizeof val);}
struct FakeUI {
    static void bind(NativeDialogue& ui,P base){ui.native_.base_=base;}
    static bool bar(const NativeDialogue& ui,P token){
        return std::any_of(ui.display.current.begin(),ui.display.current.end(),[&](auto& row){return row.token==token;});
    }
    static void checkPedText(const NativeDialogue& ui,P token,bool overhead,std::string_view body){
        if(overhead){
            for(const auto& entry:ui.display.pendingOverhead)if(entry.row.token==token){
                assert(!entry.row.prefix&&entry.row.text==body);return;
            }
        }else{
            for(const auto& row:ui.display.current)if(row.token==token){
                assert(row.prefix&&row.text.starts_with("路人 A:")&&row.text.ends_with(body));return;
            }
        }
        assert(false);
    }
    static auto headAcknowledgement(const CaptionDisplay& display){
        return std::pair{display.overheadRevision,display.paintedHeads};
    }
    static const overhead::SlotSnapshot& pendingHead(const CaptionDisplay& display,P token){
        for(const auto& entry:display.pendingOverhead)if(entry.slot.token==token)return entry.slot;
        std::abort();
    }
    static size_t held(const NativeDialogue& ui){return ui.heldPed.size();}
    static bool native(const NativeDialogue& ui,P token){return ui.native_.contains(token);}
    static bool notification(const NativeDialogue& ui,P token){return ui.notifications_.presenting(token);}
};
__declspec(noinline) static P fakeGetter(P object,P out){
    put(out,0,Point{33,0,0});
    return out;
}
static void checkNearest(){
    Live live;live.trace.now=1000;
    live.roster[1].id=48;live.roster[2].id=49;live.roster[3].id=51;
    std::vector<Live::Ticket*> options;
    for(U i=1;i<=6;i++){
        auto& s=live.states[i];
        s.ticket.line.kind=1;s.ticket.line.token=i;s.ticket.line.end=5000;
        options.push_back(&s.ticket);
        if(i<=5)live.noteGroup(s,{"npc_unique",std::min(i,3u),100+i,i==1?1516u:i==2?1137u:551u});
    }
    auto choose=[&](U mask){
        for(auto t:options)t->quiet=false;
        live.chooseParty(options);
        for(U i=1;i<=6;++i)assert(live.states[i].ticket.quiet==!(mask&(1u<<i)));
    };
    choose(56); // all three members, unlocated single does not displace them
    live.trace.now=1160;
    live.noteGroup(live.states[3],{"npc_provisional",3,103,600});
    choose(56);
    live.roster[3].id=52;
    // Current group is invalid; old group distance must never be used.
    assert(!live.grouped(live.states[3]));
    live.pedVote={};
    choose(4);
    live.states[1].ticket.line.token=121;
    assert(!live.grouped(live.states[1]));
    live.trace.now=1600;
    for(auto& [j,s]:live.states)assert(!live.grouped(s));
    live.chooseParty({});
    assert(!live.pedVote.current);
}
static void checkConversationGap(){
    auto scenario=[](U distance,bool recycled,bool below,P gap,bool stay){
        Live live;
        auto& a=live.states[1];auto& b=live.states[2];auto& reply=live.states[3];
        live.roster[1].id=51;live.roster[2].id=53;
        auto speech=[&](Live::Source& s,U token,U slot,U cm){
            auto& c=s.ticket.line;
            c.kind=1;c.token=s.pedToken=token;c.end=5000;
            s.pedPower=.01;s.pedAt=live.trace.now;s.volume.visible=true;
            live.noteGroup(s,{"npc_unique",slot,100+token,cm,cm});
            auto& r=live.roster[slot];r.at=live.trace.now;r.distance=cm;
        };
        live.trace.now=1000;
        speech(a,1,1,400);a.ticket.deadline=1100;
        live.chooseParty({&a.ticket});
        live.trace.now=1110;live.chooseParty({});
        live.trace.now=1000+gap;
        live.roster[1].at=live.trace.now;
        if(recycled)live.roster[1].id=60;
        speech(b,2,2,distance);
        std::vector<Live::Ticket*> options{&b.ticket};
        if(below){
            speech(reply,3,1,400);reply.ticket.quiet=true;
            options.push_back(&reply.ticket);
        }
        live.chooseParty(options);
        assert(b.ticket.quiet==stay);
        if(stay){
            live.trace.now+=50;b.ticket.quiet=false;
            speech(reply,3,1,400);live.chooseParty({&b.ticket,&reply.ticket});
            assert(live.pedVote.current==3&&b.ticket.quiet&&!reply.ticket.quiet);
        }
    };
    scenario(430,false,false,700,true);
    scenario(320,false,false,700,false);
    scenario(430,true,false,700,false);
    scenario(430,false,true,700,false);
    scenario(430,false,false,1050,false);
    std::cout<<"PASS verified NPC turn gap, closer challenger, roster reuse, threshold and expiry\n";
}
static void checkSoloRows(){
    Live live;live.trace.now=3000;
    live.roster[1].id=91;live.roster[2].id=92;
    std::vector<Live::Ticket*> options;
    for(U i=1;i<=7;++i){
        auto& s=live.states[i];auto& c=s.ticket.line;
        c.token=i;c.kind=1;c.end=2500;c.cue=i;
        s.pedAt=live.trace.now;s.pedToken=i;s.pedPower=i*.001;
        options.push_back(&s.ticket);
    }
    auto solo=[&](U i,U d){live.noteGroup(live.states[i],{"npc_provisional",3,i,NA,d});};
    auto group=[&](U i,U slot,U d){live.noteGroup(live.states[i],{"npc_unique",slot,i,d,d});};
    auto check=[&](unsigned mask,unsigned filtered=0){
        for(auto t:options)t->quiet=(filtered>>t->line.token)&1;
        live.chooseParty(options);
        unsigned active=0;
        for(auto t:options)if(Live::selectable(*t,live.trace.now))active|=1u<<t->line.token;
        assert(active==mask);
    };
    for(U i=1;i<=4;++i)solo(i,500-100*i);
    group(5,1,800);group(6,1,800);group(7,2,710);
    check(28); // solo 4, 3, 2 despite two other parties
    solo(1,290);check(28); // no churn around the third row
    solo(1,240);check(26); // 4, 3, 1
    check(22,8); // 3 is below limit, replace immediately
    group(5,1,45);group(6,1,45);check(96); // no third row from another group or solo
    check(32,64); // group remains exclusive even with one speaker
    check(128,126);
    for(U i=1;i<=4;++i)solo(i,NA);
    live.pedVote={};check(28,224); // fallback to power
    live.states[4].ticket.deadline=3000;check(14,224);
    live.states[3].ticket.done=true;check(6,224);
    live.states[1].ticket.line.position=2500;check(4,224);
    std::cout<<"PASS up to three independent speakers or one exclusive native party\n";
}
static void checkTurnTaking(){
    Live live;
    Live::Source& a=live.states[1];auto& b=live.states[2];auto& c=live.states[3];
    live.roster[1].id=9;
    for(auto& [j,s]:live.states){
        s.ticket.line.kind=1;s.ticket.line.token=j;s.ticket.line.end=5000;
    }
    std::vector<Live::Ticket*> options{&a.ticket,&b.ticket,&c.ticket};
    auto step=[&](P now,U cm,double power,U expected){
        live.trace.now=now;
        for(auto& [j,s]:live.states){
            s.ticket.quiet=false;
            s.pedToken=s.ticket.line.token;s.pedAt=now;s.pedPower=j==3?power:.01;
            if(j<3)live.noteGroup(s,{"npc_unique",1,100+j,500,550});
            else live.noteGroup(s,{"npc_provisional",5,103,200,cm});
        }
        live.chooseParty(options);
        assert(live.pedVote.current==expected);
        auto active=[&](const Live::Source& s){return Live::selectable(s.ticket,now);};
        assert(active(c)==(expected==c.ticket.line.token));
        assert(active(a)==(expected==1)&&active(b)==active(a));
    };
    step(1000,500,.015,1); // combined .02 wins, even though each person is quieter
    step(1050,451,.04,1);
    step(1100,450,.001,3); // ungrouped nearer by 50 cm
    step(1150,549,.001,3);
    step(1200,550,.001,1);
    step(1250,NA,.039,1);
    step(1300,NA,.041,1);
    step(1350,NA,.02,1); // transient lead resets timer
    step(1400,NA,.041,1);
    step(1500,NA,.041,1);
    step(1599,NA,.041,1);
    step(1600,NA,.041,3);
    step(1650,NA,.001,3);
    c.ticket.deadline=1670;
    step(1670,NA,.1,1); // expired line never blocks the next speaker
    c.ticket.deadline=0;c.ticket.line.token=4;
    a.ticket.done=b.ticket.done=true;
    step(1680,NA,.0001,4); // next line, even without distance
    a.ticket.done=b.ticket.done=false;
    step(1720,NA,.001,4);
    step(1940,NA,.001,4); // gap prevents a false sustained lead
    c.ticket.done=true;
    step(1950,NA,.001,1);
    live.pedVote={};c.ticket.done=false;
    step(2000,500,.021,4);
    level::Batch batch;batch.add(.01f,0,2100);
    c.ticket.line.token=7;c.meterPed(2100,batch);
    assert(c.pedToken==7&&std::abs(c.pedPower-.01)<1e-6);
    batch.power=.04f;batch.last=2150;c.meterPed(2150,batch);
    assert(c.pedPower>.01&&c.pedPower<.02);
    live.pedVote={};
    step(2200,600,.03,1);
    a.ticket.done=true;
    live.trace.now=2250;
    b.ticket.quiet=c.ticket.quiet=false;
    live.noteGroup(c,{"npc_unlinked"});
    live.chooseParty(options);
    assert(live.pedVote.current==2&&!b.ticket.quiet&&c.ticket.quiet);
    b.ticket.done=true;c.ticket.quiet=false;
    live.chooseParty(options);
    assert(live.pedVote.current==7&&!c.ticket.quiet);
    // Fresh distance and threshold changes take effect without a timer.
    live.pedVote={};
    step(2300,NA,.01,7);
    a.ticket.done=b.ticket.done=false;
    step(2350,100,.001,7);
    step(2400,700,.05,1);
    live.trace.now=2450;
    a.ticket.quiet=b.ticket.quiet=true;
    c.ticket.quiet=false;
    live.chooseParty(options);
    assert(live.pedVote.current==7&&!c.ticket.quiet);
}
static void checkPosition(P b,P node){
    P ctx=b+0x200000,owner=ctx+0x1000,work=ctx+0x2000;
    put(ctx,0x6d8,owner);put(owner,0x100,work);put(owner,0x21c,H(2));put(owner,0x232,H(6));
    put(ctx,0x10,Point{34,4,0});
    put(node,0,b+0x65f4e20);put(node,0x34,H(6));
    assert(pedpos::start(b)==2);
    assert(pedpos::gate.start(b));
    auto& slot=pedpos::slots[2];
    pedpos::watch(2,100);
    auto binding=pedpos::Key{node,42,43,0x10002,6};
    pedpos::Sample sample;
    {auto lease=pedpos::gate.enter();pedpos::capture(b,ctx,work,lease);}
    auto now=slot.point.ms;
    assert(now&&pedpos::sample(2,100,binding,now,sample));
    assert(!pedpos::sample(2,100,binding,now+151,sample));
    assert(!pedpos::sample(2,100,binding,now-1,sample));
    auto wrong=binding;wrong.decoder++;
    assert(!pedpos::sample(2,100,wrong,now,sample));
    Live live;live.listener={31,0,0};live.listenerAt=live.trace.now=now;
    auto& s=live.states[2];s.ticket.line.token=100;s.control=6;
    auto& id=s.prev.id;id.node=node;id.decoder=42;id.clip=43;id.bank=2;id.ord=1;
    const char* method=nullptr;
    assert(live.individual(2,s,method)==500&&!strcmp(method,"solo_emitter"));
    s.ticket.line.kind=1;s.ticket.line.end=5000;
    auto& other=live.states[1];
    other.ticket.line.kind=1;other.ticket.line.token=99;other.ticket.line.end=5000;
    live.roster[0].id=10;
    live.noteGroup(other,{"npc_unique",0,42,950,1000});
    live.chooseParty({&other.ticket,&s.ticket});
    assert(other.ticket.quiet&&!s.ticket.quiet&&live.pedVote.current==100);
    pedpos::watch(2,101);
    assert(live.individual(2,s,method)==NA);
    put(owner,0x232,H(7));{auto lease=pedpos::gate.enter();pedpos::capture(b,ctx,work,lease);}
    assert(slot.point.token==100);
    put(owner,0x232,H(6));put(ctx,0x10,Point{});
    {auto lease=pedpos::gate.enter();pedpos::capture(b,ctx,work,lease);}assert(slot.point.token==100);
    put(ctx,0x10,Point{NAN,0,0});
    {auto lease=pedpos::gate.enter();pedpos::capture(b,ctx,work,lease);}assert(slot.point.token==100);
    pedpos::watch(2,0);pedpos::stop();
}
static void distanceGate(){
    Live l;l.trace.now=4000;
    level::Settings base;
    assert(base.db==-35);
    // Replay the original -40 distance fixtures with a manual F11 offset.
    base.change(-5);
    l.thresholds[1]=base;
    assert(Live::distanceLimit(base,NA).effective()==-40);
    float prior=-40;
    for(U cm=0;cm<10000;cm++){
        auto limit=Live::distanceLimit(base,cm);
        float db=limit.effective();
        assert(limit.db==base.db&&limit.revision==base.revision);
        const double m=cm/100.;
        const double expected=std::min(0.,-40.+1.35*(m/4.+std::pow(m/10.,4)));
        assert(std::abs(db-expected)<.00001);
        assert(cm==0||db==0||db>prior);
        assert(db>=prior&&db-prior<.064f);
        prior=db;
    }
    auto limitAt=[&](U cm){return Live::distanceLimit(base,cm).effective();};
    assert(limitAt(1231)<limitAt(1232));
    assert(std::abs(limitAt(1000)+35.275f)<.00001f);
    assert(std::abs(limitAt(2000)+11.65f)<.00001f);
    assert(limitAt(2215)<0&&limitAt(2216)==0);
    assert(limitAt(1070)-limitAt(1069)<.01f);
    assert(limitAt(1072)-limitAt(1071)>.01f);
    assert(limitAt(1232)-limitAt(1231)>limitAt(401)-limitAt(400));
    assert(limitAt(2001)-limitAt(2000)>limitAt(1601)-limitAt(1600));
    assert(limitAt(NA-1)==0.f);
    base.change(30);assert(Live::distanceLimit(base,4000).effective()==0);
    base.change(0,true);assert(Live::distanceLimit(base,4000).effective()==-10);
    auto& n=l.states[97];auto& t=n.ticket;
    t.line.kind=1;t.line.token=880;t.line.end=5100;
    l.roster[0].id=500;
    l.noteGroup(n,{"npc_unique",0,42,1000,2000});
    assert(l.gateCm(97,n,1)==1000&&l.gateCm(97,n,0)==NA);
    l.roster[0].id=501;
    assert(l.gateCm(97,n,1)==2000);
    l.trace.now+=251;assert(l.gateCm(97,n,1)==NA);
    l.trace.now=4400;
    n.rangeAt=4400;n.station=n.rangeStation=42;n.control=n.rangeControl=99;
    n.range={2000,2,0,2};
    for(U k:{2u,3u}){
        assert(l.gateCm(97,n,k)==2000);
        n.range.missing=1;assert(l.gateCm(97,n,k)==NA);n.range.missing=0;
        n.rangeControl=11;assert(l.gateCm(97,n,k)==NA);n.rangeControl=99;
        n.station=11;assert(l.gateCm(97,n,k)==NA);n.station=42;
        n.range.nativeAt=4230;assert(l.gateCm(97,n,k)==NA);n.range.nativeAt=0;
        l.trace.now=4551;assert(l.gateCm(97,n,k)==NA);l.trace.now=4400;
    }
    // No other contestant. The farther speaker must still clear the higher limit.
    level::running=true;
    std::vector<Live::Ticket*> opts{&t};
    auto drive=[&](U cm,float power){
        l.trace.now+=50;
        l.noteGroup(n,{"npc_unique",0,42,cm,cm});
        auto& w=level::watches[97];
        w.pull(level::identify(n.prev,1),t.line.token,l.trace.now);
        w.batch.add(power,1,l.trace.now);
        l.applyLevels(opts,{1,0});
        return !t.quiet;
    };
    assert(!drive(2000,.001f));
    assert(drive(500,.001f));
    assert(drive(2000,.001f)); // release survives movement
    ++t.line.token;assert(!drive(2000,.001f));
    assert(!drive(2000,.005f));
    assert(!drive(2000,.03f));
    assert(!drive(2000,.08f));assert(!drive(2000,.08f));assert(drive(2000,.08f)); // still audible above the far-field limit
    ++t.line.token;assert(!drive(1500,.001f));
    assert(!drive(1400,.001f));assert(!drive(1400,.001f));assert(drive(1400,.001f));
    for(U d:{1390u,1410u,1390u,1410u})assert(drive(d,.001f));
    ++t.line.token;assert(!drive(1200,.00011f));
    assert(!drive(100,.00011f));assert(!drive(100,.00011f));assert(drive(100,.00011f));
    // 4.0 and 4.4 metres have different limits even within one dB.
    ++t.line.token;assert(!drive(440,std::pow(10.f,-38.55f/10.f)));
    for(int i=0;i<2;++i)assert(!drive(400,std::pow(10.f,-38.55f/10.f)));
    assert(drive(400,std::pow(10.f,-38.55f/10.f)));
    ++t.line.token;
    const float between=std::pow(10.f,(Live::distanceLimit(l.thresholds[1],1231).effective()+
                                       Live::distanceLimit(l.thresholds[1],1232).effective())/20.f);
    assert(!drive(1232,between));
    assert(!drive(1231,between));assert(!drive(1231,between));assert(drive(1231,between)); // same source, same power, one centimetre closer
    ++t.line.token;assert(!drive(2800,.018f));
    assert(!drive(1800,.018f));assert(!drive(1800,.018f));assert(drive(1800,.018f));
    level::running=false;
    std::cout<<"PASS distance curve, sole speaker, group and receiver binding, stale data, near/far and release\n";
}
static void checkIndependentCrowd(P image,P manager,P entities,P flags,P raw,Identity id){
    struct Crowd {
        P header[5]{0,0,128};
        std::array<Handle,128> peds{};
    } crowd;
    static_assert(offsetof(Crowd,peds)==40);
    struct Native {
        Crowd* crowd{};
        std::array<P,128> resolved{};
        std::array<bool,128> speaking{};
        std::array<std::array<U,3>,128> calls{};
        U lists{},lookups{};
        P changeAddress{},changeGeneration{},changeSpeech{};
        bool expire{};
    } native{&crowd};
    for(U i=0;i<crowd.peds.size();++i){
        crowd.peds[i]={P(i)+2,23};
        native.resolved[i]=entities+i*0x200;
        put(flags,4*i,0x40001u);
    }
    for(U index:{1u,2u,3u,4u})native.speaking[index]=true;
    put(manager+0x14d0,8,0u);
    put(manager+0x14d0+15*0x420,8,0u);
    vise_host_api_v1 api{};
    api.ctx=&native;
    api.invoke_native=[](void* ctx,P hash,vise_native_ctx_v1* c)->vise_status_t{
        auto& n=*static_cast<Native*>(ctx);
        c->return_count=1;
        if(hash==0x6c660bb25792a0f9ull){
            c->return_count=2;c->returns[0]=bits(31.f);c->returns[1]=0;
        }else if(hash==0x8173b594dc070a03ull){
            ++n.lists;
            put(c->args[2],0,P(n.crowd));
        }else{
            assert(c->args[0]>=2&&c->args[0]<130&&c->args[1]==23);
            U index=U(c->args[0]-2);
            if(hash==0xd1f0e9882bd42914ull){
                ++n.calls[index][0];c->returns[0]=1;
            }else if(hash==0xd225b15a307e896eull){
                ++n.calls[index][1];c->returns[0]=1;
            }else{
                assert(hash==0xa05c61368d6f8dcaull);
                ++n.calls[index][2];c->returns[0]=n.speaking[index];
                if(index==2){
                    if(n.changeAddress)n.resolved[index]=n.changeAddress;
                    if(n.changeGeneration)put(n.changeGeneration,0,0x60001u);
                    if(n.changeSpeech)put(n.changeSpeech,0,H(3));
                    if(n.expire)Sleep(5);
                }
            }
        }
        return VISE_OK;
    };
    Live::testResolvePed=[](P,const Handle& handle)->P{
        auto& n=*static_cast<Native*>(liveHost()->ctx);
        assert(handle.a>=2&&handle.a<130&&handle.b==23);
        ++n.lookups;
        return n.resolved[size_t(handle.a-2)];
    };
    spatial_test::setHost(&api);
    Live live;live.base=image;live.trace.now=100;
    constexpr std::array<B,22> lookupSignature={0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,
        0x53,0x48,0x83,0xec,0x38,0x48,0x83,0x39,0,0x0f,0x84,0x3f,1,0};
    put(image,0x4372d0,lookupSignature);
    std::vector<Live::Ticket*> options;
    auto add=[&](U slot,Identity identity){
        auto& source=live.states[slot];
        source.prev.id=identity;
        source.ticket.line.kind=1;source.ticket.line.token=70+slot;
        source.ticket.observation={95,70+slot,4};
        options.push_back(&source.ticket);
    };
    add(2,id);
    bool exactCounts=true,fullCoverage=true;
    auto check=[&](const char* scenario,std::initializer_list<P> expected,
                    std::initializer_list<U> candidates,U firstDistance=NA,bool overheadEnabled=false){
        native.calls={};native.lists=native.lookups=0;
        for(auto& [slot,source]:live.states)source.monitor=live.trace.now;
        live.observeSpatial({1,0},options,nullptr,overheadEnabled);
        U calls=0,wanted=0;
        for(U index=0;index<native.calls.size();++index){
            bool target=std::find(candidates.begin(),candidates.end(),index)!=candidates.end();
            for(U n:native.calls[index]){
                calls+=n;wanted+=target;
                exactCounts&=n==U(target);
            }
        }
        std::cout<<"CROWD "<<scenario<<" state_queries="<<calls<<" expected="<<wanted
                 <<" list_queries="<<native.lists<<" handle_lookups="<<native.lookups<<std::endl;
        assert(native.lists==1&&options.size()==expected.size());
        size_t i=0;
        for(P actor:expected){
            const auto& ticket=*options[i++];
            const auto& observation=ticket.observation;
            const auto location=observation.location();
            assert(ticket.actor==actor&&observation.token()==ticket.line.token&&
                   observation.generation()==4&&observation.observedMs()==95);
            assert(bool(location)==bool(actor));
            if(actor)assert(location->observedMs()==live.trace.now&&location->entityHandle()==actor-1&&
                             location->entityGeneration()==((actor-1)>>17)&&
                             location->distanceCm()==(i==1?firstDistance:NA));
        }
        live.trace.now+=125;
    };
    check("first",{0x40003},{2});
    fullCoverage&=native.lookups==129;
    check("refresh",{0x40003},{2});
    fullCoverage&=native.lookups==129;
    put(raw+0x800,0x126,H(2));
    check("new-same-slot-competitor",{0},{2,4});
    put(raw+0x800,0x108,0x10004u);
    check("competitor-different-bank",{0},{2,4});
    put(raw+0x800,0x108,0x10002u);
    native.speaking[2]=false;
    check("stopped-and-replaced",{0x40005},{2,4});
    native.resolved[2]=0;
    put(flags,16,0x60001u);
    check("replacement-new-generation",{0x60005},{4});
    native.resolved[4]=0;
    check("lost",{0},{});
    native.resolved[2]=entities+0x400;native.speaking[2]=true;
    native.resolved[4]=entities+0x800;
    put(raw+0x800,0x126,H(4));
    id.node+=0x200;add(3,id);
    check("two-targets",{0x40003,0x40004},{2,3});
    put(raw+0x800,0x126,H(2));
    check("conflict-and-independent",{0,0x40004},{2,3,4});
    assert(exactCounts);
    assert(fullCoverage);

    put(raw+0x800,0x126,H(4));
    crowd.peds[125]=crowd.peds[2];crowd.peds[126]={1,0};crowd.peds[127]={};
    check("duplicate-player-invalid",{0x40003,0x40004},{2,3});
    assert(native.lookups==127);
    native.changeAddress=entities+0x800;
    check("handle-replaced-during-query",{0,0x40004},{2,3});
    native.changeAddress=0;native.resolved[2]=entities+0x400;
    native.changeGeneration=flags+8;
    check("generation-changed-during-query",{0,0x40004},{2,3});
    native.changeGeneration=0;put(flags,8,0x40001u);
    native.changeSpeech=raw+0x400+0x126;
    check("speech-changed-during-query",{0,0x40004},{2,3});
    native.changeSpeech=0;put(raw+0x400,0x126,H(2));
    native.expire=true;
    check("budget-exhausted",{0,0},{2});
    native.expire=false;
    put(manager+0x14d0,8,3u);
    check("joined-conversation",{0x40003,0x40004},{3},500);
    assert(live.grouped(live.states.at(2)));
    check("overhead-bindings-for-grouped-and-independent",{0x40003,0x40004},{3},500,true);
    for(U index:{2u,3u}){
        const auto& source=live.states.at(index);
        assert(source.overheadToken==70+index&&source.overheadPool==0x40000+index);
    }
    auto& tracked=live.states.at(2);
    const auto refresh=[&]{
        for(auto& [slot,source]:live.states)source.monitor=live.trace.now;
        std::vector<Live::GroupLog> logs;
        live.observeSpatial({1,0},options,&logs,true);
        live.trace.now+=125;
        const auto match=std::find_if(logs.begin(),logs.end(),[&](const auto& log){return log.source==&tracked;});
        assert(match!=logs.end());
        return std::string_view(match->result.status);
    };
    const P otherGroup=manager+0x14d0+15*0x420;
    put(otherGroup,8,3u);
    const U otherMember=*reinterpret_cast<U*>(otherGroup+0x70);
    put(otherGroup,0x70,0x40061u);
    tracked.overheadPool=NA;
    assert(refresh()=="npc_provisional"&&tracked.overheadPool==0x40002);
    const auto verifiedAt=tracked.overheadVerified;
    assert(verifiedAt==live.trace.now-125);
    put(image,0x9dc5c30,P{});
    assert(refresh()=="npc_manager_gap"&&tracked.overheadPool==0x40002);
    assert(tracked.overheadVerified==verifiedAt);
    put(image,0x9dc5c30,manager);
    put(manager+0x14d0,8,0u);
    native.expire=true;
    assert(refresh()=="npc_partial"&&tracked.overheadPool==0x40002);
    native.expire=false;
    put(otherGroup,8,0u);put(otherGroup,0x70,otherMember);
    std::cout<<"PASS provisional overhead binding and retained pool on manager gap and nearby timeout\n";
    put(manager+0x14d0,8,0u);
    native.resolved[2]=0;put(raw+0x800,0x126,H(2));
    check("left-conversation-new-actor",{0x60005,0x40004},{3,4});
    assert(!live.grouped(live.states.at(2)));
    assert(exactCounts);
    Live::testResolvePed=nullptr;
    spatial_test::setHost(nullptr);
}
static void checkOverheadProbe(){
    using namespace overhead_probe;
    struct Tap : cue::EventTap {
        struct Event {std::string name;P token;U handle;P value;};
        std::vector<Event> events;
        void push(const char* name,const cue::Choice& c,U handle,P value,P)override{
            events.push_back({name,c.token,handle,value});
        }
        const Event& get(std::string_view name)const{
            auto it=std::find_if(events.begin(),events.end(),[&](const auto& e){return e.name==name;});
            assert(it!=events.end());return *it;
        }
    } tap;
    struct Native {
        std::vector<P> calls;
        bool extraReturns{},failPlayer{},shortCamera{},invalidBone{},blocked{};
        U projection=1;
    } native;
    constexpr Point origin{-12.5f,42.25f,-3.f},head{-11.f,41.f,2.f},cam{16.f,80.f,4.f};
    vise_host_api_v1 api{};
    api.ctx=&native;
    api.invoke_native=[](void* opaque,P hash,vise_native_ctx_v1* call)->vise_status_t{
        auto& n=*static_cast<Native*>(opaque);
        n.calls.push_back(hash);
        assert(call->size==sizeof *call&&call->flags==0);
        auto arg=call->args;
        call->return_count=1;
        switch(hash){
        case playerId:
            assert(!call->arg_count);
            if(n.failPlayer)return VISE_ERR_UNAVAILABLE;
            call->return_count=2;call->returns[0]=0x123456789ull;call->returns[1]=0x23456789aull;
            break;
        case exists:
            assert(call->arg_count==2&&arg[0]==0x123456789ull&&arg[1]==0x23456789aull);
            call->returns[0]=1;
            break;
        case screen: {
            assert(call->arg_count==4&&arg[2]&&arg[3]&&arg[2]!=arg[3]);
            auto worldPoint=Point{std::bit_cast<float>(U(arg[0])),std::bit_cast<float>(U(arg[0]>>32)),
                                  std::bit_cast<float>(U(arg[1]))};
            assert(worldPoint.z==2.f?(worldPoint.x==-11.f&&worldPoint.y==41.f):
                   (worldPoint.x==-12.5f&&worldPoint.y==42.25f&&worldPoint.z==-3.f));
            auto sx=reinterpret_cast<float*>(arg[2]),sy=reinterpret_cast<float*>(arg[3]);
            assert(std::isnan(*sx)&&std::isnan(*sy)&&arg[1]>>32==0);
            // 1.0.2.1 writes (-1,-1) for unprojectable and off-screen points.
            *sx=n.projection==0?-1.f:n.projection==2?1.25f:.25f;
            *sy=n.projection==0?-1.f:.75f;
            call->returns[0]=n.projection!=0;
            break;
        }
        case losCoord:
            assert(call->arg_count==6&&arg[0]==0x123456789ull&&arg[1]==0x23456789aull);
            assert(std::bit_cast<float>(U(arg[2]))==-12.5f&&std::bit_cast<float>(U(arg[2]>>32))==42.25f&&
                   arg[3]==std::bit_cast<U>(-3.f)&&!arg[4]&&!arg[5]);
            call->returns[0]=!n.blocked;
            break;
        case camera:
            assert(!call->arg_count);
            call->return_count=n.shortCamera?1u:2u;
            call->returns[0]=xy(16.f,80.f);call->returns[1]=std::bit_cast<U>(4.f);
            break;
        case bone:
            assert(call->arg_count==5&&arg[0]==0x123456789ull&&arg[1]==0x23456789aull&&
                   arg[2]==31086&&!arg[3]&&!arg[4]);
            call->return_count=2;
            if(!n.invalidBone){call->returns[0]=xy(-11.f,41.f);call->returns[1]=std::bit_cast<U>(2.f);}
            break;
        default: assert(false);
        }
        if(n.extraReturns){
            // Nonzero padding must not be interpreted as part of the result.
            for(U i=call->return_count;i<3;++i)call->returns[i]=0xdeadbeefull;
            call->return_count=3;
        }
        return VISE_OK;
    };
    overhead_probe::Probe probe;
    Live::Source source;
    source.ticket.line.token=17;source.ticket.line.kind=1;
    constexpr U poolId=0x60002;
    bool hasTarget=true,hasPosition=true;
    U finds=0,positions=0;
    auto find=[&]()->std::optional<Target>{
        ++finds;
        if(!hasTarget)return {};
        return Target{source.ticket.line,poolId,2,source.prev.id};
    };
    auto position=[&](const Target&)->std::optional<Point>{
        ++positions;
        return hasPosition?std::optional{origin}:std::nullopt;
    };
    cue::Trace trace;
    FILE* traceFile{};
    assert(tmpfile_s(&traceFile)==0&&traceFile);
    trace.f=traceFile;
    trace.tap=&tap;
    auto run=[&](P now,bool testMode=true){
        trace.now=now;
        probe.sample(testMode,now,trace,api,find,position);
    };
    run(1000,false);
    assert(native.calls.empty()&&tap.events.empty()&&!finds&&!positions&&ftell(trace.f)==0);
    native.extraReturns=true;
    run(1000);
    assert((native.calls==std::vector<P>{playerId,exists,screen,losCoord,camera,bone,screen}));
    auto checkPoint=[&](const char* name,Point p){
        const auto& e=tap.get(name);
        assert(e.token==17&&std::bit_cast<float>(e.handle)==p.z&&
               std::bit_cast<float>(U(e.value))==p.x&&std::bit_cast<float>(U(e.value>>32))==p.y);
    };
    checkPoint("t05_probe_npc_origin",origin);
    checkPoint("t05_probe_player_head",head);
    checkPoint("t05_probe_camera_xyz",cam);
    checkPoint("t05_probe_npc_xy",{.25f,.75f,0});
    checkPoint("t05_probe_player_xy",{.25f,.75f,0});
    assert(tap.get("t05_probe_skip").handle==NoNpcScriptHandle&&tap.get("t05_probe_skip").value==poolId);
    for(const char* event:{"t05_probe_player","t05_probe_player_exists","t05_probe_npc_screen",
                          "t05_probe_los_coord","t05_probe_camera","t05_probe_player_bone",
                          "t05_probe_player_screen"})assert(tap.get(event).handle==True);
    rewind(trace.f);
    char row[512];
    std::string tsv;
    while(fgets(row,sizeof row,trace.f))tsv+=row;
    assert(tsv.find("1000\tt05_probe_npc_origin\t17\t1\t")!=std::string::npos);
    assert(tsv.find("1000\tt05_probe_los_coord\t17\t1\t")!=std::string::npos);
    assert(fseek(trace.f,0,SEEK_END)==0);
    native.calls.clear();tap.events.clear();
    run(1249);
    assert(native.calls.empty()&&tap.events.empty()&&finds==1&&positions==1);

    native.extraReturns=false;
    native.projection=0;native.blocked=true;native.shortCamera=true;native.invalidBone=true;
    run(1250);
    assert((native.calls==std::vector<P>{playerId,exists,screen,losCoord,camera,bone}));
    assert(tap.get("t05_probe_npc_screen").handle==False&&tap.get("t05_probe_los_coord").handle==False);
    checkPoint("t05_probe_npc_xy",{-1.f,-1.f,0});
    assert(tap.get("t05_probe_camera").handle==BadCount&&tap.get("t05_probe_player_bone").handle==BadValue);
    native.calls.clear();tap.events.clear();
    native.projection=2;
    run(1500);
    assert(tap.get("t05_probe_npc_screen").handle==Outside);
    checkPoint("t05_probe_npc_xy",{1.25f,.75f,0});

    native.calls.clear();tap.events.clear();
    native.failPlayer=true;
    run(1750);
    assert((native.calls==std::vector<P>{playerId}));
    assert(tap.get("t05_probe_player").handle==HostError&&
           tap.get("t05_probe_player").value>>32==VISE_ERR_UNAVAILABLE&&
           tap.get("t05_probe_skip").handle==NoPlayer);
    native.calls.clear();tap.events.clear();
    native.failPlayer=false;hasPosition=false;
    run(2000);
    assert((native.calls==std::vector<P>{playerId,exists})&&tap.get("t05_probe_skip").handle==StalePosition);
    native.calls.clear();tap.events.clear();
    hasTarget=false;
    run(2250);run(2500);
    assert(native.calls.empty()&&tap.events.size()==1&&tap.get("t05_probe_skip").handle==NoTarget);
    fclose(trace.f);trace.f=nullptr;
    run(2750); // EventTap alone enables the probe.
    trace.tap=nullptr;
    const U before=finds;
    run(3000);
    assert(finds==before&&native.calls.empty());
    std::cout<<"PASS T05 mode, actual TSV, packed native arguments, projection, LOS and throttling\n";
}

struct OverheadHost {
    vise_host_api_v1 api{};
    std::vector<P> calls;
    std::vector<float> projected,checked,losZ;
    std::vector<std::string> notices;
    Point view{1,2,3},listener{31,0,0};
    float headOffset=1;
    float sx{},sy=1.f;
    float screenMin=-INFINITY;
    float blockedBelow=-INFINITY;
    float losErrorX=-INFINITY;
    bool blocked{},clearHigh{},clearLow{},outside{},behind{},badPlayer{},badLos{},badHigh{},badCamera{},centered{};
    vise_hud_fn hud{};
    void* hudUser{};

    OverheadHost(){
        using namespace overhead_probe;
        api.ctx=this;
        api.invoke_native=[](void* opaque,P hash,vise_native_ctx_v1* ctx)->vise_status_t{
            auto& h=*static_cast<OverheadHost*>(opaque);
            h.calls.push_back(hash);
            const auto a=ctx->args;
            assert(ctx->size==sizeof *ctx);
            ctx->return_count=3;
            ctx->returns[0]=1;
            ctx->returns[1]=0x5678;
            ctx->returns[2]=0xdeadbeef;
            switch(hash){
            case camera:
                assert(!ctx->arg_count);
                if(h.badCamera)return VISE_ERR_UNAVAILABLE;
                ctx->returns[0]=xy(h.view.x,h.view.y);ctx->returns[1]=std::bit_cast<U>(h.view.z);
                break;
            case playerId:
                assert(!ctx->arg_count);
                ctx->returns[0]=0x1234;ctx->return_count=h.badPlayer?1:3;
                break;
            case exists:
                assert(ctx->arg_count==2);
                assert(a[0]==0x1234&&a[1]==0x5678);
                break;
            case screen:
                assert(ctx->arg_count==4&&a[1]==std::bit_cast<U>(h.headOffset));
                h.projected.push_back(std::bit_cast<float>(U(a[0])));
                *reinterpret_cast<float*>(a[2])=h.outside?1.20f:h.centered?.5f:h.sx;
                *reinterpret_cast<float*>(a[3])=h.centered?.5f:h.sy;
                ctx->returns[0]=!h.behind&&h.projected.back()>=h.screenMin;
                break;
            case 0x6c660bb25792a0f9ull:
                assert(ctx->arg_count==3&&a[0]==0x1234&&a[1]==0x5678&&a[2]==1);
                ctx->returns[0]=xy(h.listener.x,h.listener.y);ctx->returns[1]=std::bit_cast<U>(h.listener.z);
                break;
            case losCoord:{
                const float z=std::bit_cast<float>(U(a[3]));
                assert(ctx->arg_count==6&&a[0]==0x1234&&a[1]==0x5678&&!a[4]&&!a[5]);
                h.checked.push_back(std::bit_cast<float>(U(a[2])));
                h.losZ.push_back(z);
                if(h.checked.back()==h.losErrorX)return VISE_ERR_UNAVAILABLE;
                if(h.badHigh&&z==1.55f)return VISE_ERR_UNAVAILABLE;
                ctx->returns[0]=(!h.blocked&&h.checked.back()>=h.blockedBelow)||
                    (h.clearHigh&&z==1.55f)||(h.clearLow&&z==.55f);
                ctx->return_count=h.badLos?0:3;
                break;
            }
            default:assert(false);
            }
            return VISE_OK;
        };
    }
    void reset(){calls.clear();projected.clear();checked.clear();losZ.clear();}
};

static overhead::CandidateInput overheadLine(P token,U poolId,bool loud=false){
    return {token,6,4000,U(token),poolId,poolId,{},loud,false};
}

static void checkOverheadCandidateQueue(){
    using namespace overhead;
    for(bool only:{false,true}){
        for(U crowd:{4,12}){
            OverheadHost host;
            Tracker tracker;
            if(crowd==4)host.blockedBelow=5;
            else host.screenMin=13;
            std::vector<CandidateInput> lines;
            for(U i=1;i<=crowd+1;++i)lines.push_back(overheadLine(i,i,true));
            const auto tick=[&](P now){
                host.reset();
                tracker.update({true,15,1.f,only},now,6,lines,{},host.api,[](const auto& line){
                    return std::optional{Point{float(line.poolId),0,0}};
                });
                assert(host.projected.size()<=12);
                assert(host.checked.empty()||std::all_of(host.checked.begin(),host.checked.end(),
                    [&](float x){return x==host.checked.front();}));
            };
            for(P now=1000;now<=1200;now+=20)tick(now);
            assert(tracker.placement(lines.back())==Placement::Overhead);
            assert(tracker.placement(lines.front())==(only?Placement::Hidden:Placement::FallbackBar));
        }
    }
    std::cout<<"PASS blocked and behind-player crowds yield to a visible speaker\n";
}

static void checkOverheadMotion(){
    using namespace overhead;
    for(int distance:{5,15})for(float speed:{0.f,20.f,40.f}){
        Tracker tracker;
        OverheadHost host;
        auto line=overheadLine(1,1,true);
        line.deadlineMs=1440;
        const float limit=float(distance);
        float range=limit;
        P entity=100;
        bool missing=false;
        const auto tick=[&](P now){
            const float x=speed*float(now-1000)/1000.f;
            host.view.x=x;
            tracker.update({true,distance,1.f,true},now,6,std::span(&line,1),{x,0,0},host.api,
                [&](const auto&)->Position{
                    return {missing?std::nullopt:std::optional{Point{x+range,0,0}},Drop::WorldMiss,entity};
                });
            return tracker.snapshots()[0];
        };
        for(P now=1000;now<=1120;now+=60){
            const auto row=tick(now);
            assert(row.visible&&row.distanceCm==U(distance)*100&&row.motionEpoch==0);
        }
        range=limit+.15f;
        assert(tick(1140).visible&&tick(1160).observedMs==1120);
        range=limit-.05f;
        assert(tick(1180).distanceCm==U(distance)*100-5);
        missing=true;
        assert(tick(1200).visible&&tick(1260).observedMs==1180);
        missing=false;
        assert(tick(1280).visible);
        range=limit-2.5f;
        assert(tick(1300).motionEpoch==1);
        range=limit+.60f;
        assert(!tick(1320).visible);
        range=limit;
        assert(!tick(1340).visible);
        tracker.clear();
        assert(tick(1360).visible);
        ++entity;
        assert(!tick(1380).visible);
        tracker.clear();
        assert(tick(1400).visible);
        line.deadlineMs=1500; // The original sentence cannot gain time.
        missing=true;
        assert(!tick(1440).visible);
        tracker.clear();
        missing=false;line.deadlineMs=2000;
        assert(tick(1460).visible);
        range=limit+.15f;
        assert(tick(1480).visible&&tick(1599).visible&&!tick(1600).visible);
        tracker.clear();range=limit;
        assert(tick(1620).visible);
        missing=true;
        assert(tick(1720).visible&&!tick(1721).visible);
    }
    std::cout<<"PASS paired static, 72/144 km/h, 5/15 m, boundary, missing world, expiry and replacement\n";
}

static void checkOverheadBudget(){
    using namespace overhead;
    using enum Placement;
    OverheadHost h;
    Tracker tracker;
    Tracker::Settings settings;
    const std::array lines{overheadLine(1,15,true),overheadLine(2,9),overheadLine(3,11),
                           overheadLine(4,12),overheadLine(5,14)};
    unsigned reads=0;
    auto tick=[&](P now,P generation=6){
        h.reset();
        tracker.update(settings,now,generation,lines,{},h.api,[&](auto& line){
            ++reads;
            return std::optional{Point{float(line.poolId),0,0}};
        });
        assert(h.projected.size()<=12&&h.checked.size()<=3);
        if(!h.checked.empty()){
            assert(std::all_of(h.checked.begin(),h.checked.end(),[&](float x){return x==h.checked.front();}));
            assert(std::count(h.calls.begin(),h.calls.end(),overhead_probe::playerId)==1);
            assert(std::count(h.calls.begin(),h.calls.end(),overhead_probe::exists)==1);
        }
    };
    tick(990);
    assert(h.calls.empty()&&!reads&&tracker.placement(lines[1])==Hidden&&tracker.placement(lines[0])==FallbackBar);
    settings.enabled=true;settings.headOffsetZ=2;h.headOffset=2;
    for(U i=0;i<4;++i){
        tick(1000+i*10);
        assert((h.projected==std::vector<float>{9,11,12,14,15}));
        assert((h.checked==std::vector<float>{float(lines[i+1].poolId)}));
        assert(tracker.placement(lines[0])==Hidden&&tracker.placement(lines[i+1])==Overhead);
    }
    const auto first=tracker.snapshots();
    for(U i=0;i<4;++i){
        const auto& s=first[i];
        assert(s.visible&&s.token==lines[i+1].token&&s.generation==6&&s.observedMs==1030);
        assert(s.cue==lines[i+1].cue&&s.poolId==lines[i+1].poolId&&s.distanceCm==s.poolId*100&&s.sx==0&&s.sy==1);
    }
    tick(1099);assert((h.checked==std::vector<float>{15})&&tracker.snapshots()[2].visible);
    tick(1100);assert((h.checked==std::vector<float>{9}));
    tick(1110);assert((h.checked==std::vector<float>{11}));
    tick(1120);assert((h.checked==std::vector<float>{12}));
    h.view.x+=.49f;
    tick(1121);assert(h.checked.empty()&&tracker.snapshots()[2].visible);
    h.view.x+=.01f;
    tick(1122);assert((h.checked==std::vector<float>{14}));
    for(U i=1;i<lines.size();++i)assert(tracker.placement(lines[i])==Overhead);
    tick(1123);assert((h.checked==std::vector<float>{15}));
    h.blocked=h.clearHigh=true;
    tick(1124);assert((h.checked==std::vector<float>{9,9})&&(h.losZ==std::vector<float>{2.f,1.55f}));
    settings.headOffsetZ=h.headOffset=1.f;
    h.clearHigh=false;h.clearLow=true;
    tick(1125);assert((h.checked==std::vector<float>{11,11,11})&&
                      (h.losZ==std::vector<float>{1.f,1.55f,.55f}));
    assert(tracker.placement(lines[3])==Overhead);
    h.blocked=h.clearLow=false;
    std::vector<float> refreshed;
    for(P now=1185;now<=1605;now+=60){
        h.view.x+=.55f;
        tick(now);
        assert(h.checked.size()==1);
        refreshed.push_back(h.checked.front());
        for(U i=1;i<lines.size();++i)assert(tracker.placement(lines[i])==Overhead);
    }
    for(float x:{9.f,11.f,12.f,14.f,15.f})
        assert(std::find(refreshed.begin(),refreshed.end(),x)!=refreshed.end());
    assert(tracker.placement(lines[0])==FallbackBar);
    tick(1606,7);assert(h.calls.empty()&&!tracker.snapshots()[0].visible&&first[3].visible);
    tick(1607);assert(h.calls.empty()&&!tracker.snapshots()[0].visible);
}

static void checkHeadAnchor(){
    using namespace overhead;
    OverheadHost host;
    const std::array lines{overheadLine(1,15),overheadLine(2,9),overheadLine(3,11),
                           overheadLine(4,12),overheadLine(5,14)};
    Tracker tracker;
    host.headOffset=4.f;
    tracker.update({true},1000,6,lines,{0,0,3},host.api,[](const auto& line){
        return std::optional{Point{float(line.poolId),0,3}};
    });
    assert((host.projected==std::vector<float>{9,11,12,14,15})&&host.losZ==std::vector<float>{4.f}&&
           std::count(host.calls.begin(),host.calls.end(),overhead_probe::bone)==0);
}

static void checkOverheadFairness(){
    using namespace overhead;
    using enum Placement;
    OverheadHost host;
    Tracker tracker;
    const std::array lines{overheadLine(1,2,true),overheadLine(2,3,true),
                           overheadLine(3,4,true),overheadLine(4,7,true)};
    struct Journal : cue::EventTap {
        unsigned expired{};
        void push(const char* name,const cue::Choice&,U reason,P,P)override{
            if(std::string_view(name)=="overhead_drop"&&reason==U(Drop::Expired))++expired;
        }
    } journal;
    cue::Trace trace;trace.tap=&journal;
    float move=0;
    auto tick=[&](P now,size_t count){
        host.reset();
        tracker.update({true},now,6,std::span(lines).first(count),{},host.api,[&](const auto& line){
            return std::optional{Point{float(line.poolId)+move,0,0}};
        },&trace);
        assert(host.checked.size()<=1);
    };
    tick(1000,2);tick(1020,2);
    move=2.25f;
    tick(1040,2);
    assert((host.checked==std::vector<float>{4.25f}));
    for(size_t i=0;i<2;++i)assert(tracker.placement(lines[i])==Overhead);
    tick(1060,2);
    assert((host.checked==std::vector<float>{5.25f}));
    for(size_t i=0;i<2;++i)assert(tracker.placement(lines[i])==Overhead);
    assert(!journal.expired);

    tracker.clear();move=0;
    tick(1100,3);tick(1120,3);tick(1140,3);
    host.losErrorX=7;
    std::array<unsigned,4> checks{};
    for(P now=1160;now<=2060;now+=60){
        tick(now,4);
        if(!host.checked.empty()){
            const auto x=host.checked.front();
            ++checks[x==7?3:size_t(x)-2];
        }
        for(size_t i=0;i<3;++i)assert(tracker.placement(lines[i])==Overhead);
        assert(tracker.placement(lines[3])==(now<1400?Hidden:FallbackBar));
    }
    assert(!journal.expired&&std::all_of(checks.begin(),checks.end(),[](auto n){return n>=3;}));
    std::cout<<"PASS simultaneous head jumps and fair LOS with a persistently failing target\n";
}

static void checkOverheadTransitions(){
    using namespace overhead;
    using enum Placement;
    OverheadHost h;
    Tracker tracker;
    auto line=overheadLine(10,8);
    std::optional<Point> origin=Point{9,12,0};
    auto tick=[&](P now,bool present=true){
        h.reset();
        const auto lines=present?std::span<const CandidateInput>(&line,1):std::span<const CandidateInput>{};
        tracker.update({true},now,6,lines,{},h.api,[&](auto&){return origin;});
        return tracker.placement(line);
    };
    assert(tick(1000)==Overhead&&tracker.snapshots()[0].distanceCm==1500);
    origin=Point{9,12.6f,0};
    assert(tick(1001)==Hidden&&h.calls.empty()); // Out of range locks this token.
    origin=Point{8,0,0};
    assert(tick(1002)==Hidden&&h.calls.empty());
    line=overheadLine(11,8,true);
    assert(tick(1010)==Overhead);
    h.blocked=true;
    assert(tick(1109)==Overhead&&h.checked.empty());
    assert(tick(1110)==Overhead&&(h.losZ==std::vector<float>{1.f,1.55f,.55f}));
    assert(tracker.snapshots()[0].fadeUntil==1860);
    assert(tick(1859)==Overhead&&tracker.snapshots()[0].fadeUntil==1860);
    assert(tick(1860)==FallbackBar);
    h.blocked=false;
    assert(tick(1861)==FallbackBar&&h.calls.empty());

    line=overheadLine(12,8,true);
    assert(tick(1870)==Overhead);
    for(const auto [sx,sy]:{std::pair{-.16f,.5f},{1.16f,.5f},{.5f,-.10f},{.5f,1.14f}}){
        h.sx=sx;h.sy=sy;
        assert(tick(1871)==Overhead&&tracker.snapshots()[0].sx==sx&&tracker.snapshots()[0].sy==sy);
    }
    h.behind=true;
    assert(tick(1880)==Hidden&&h.checked.empty());
    h.behind=false;
    assert(tick(1929)==Overhead);
    h.sx=-.20f;
    assert(tick(1930)==Hidden);
    assert(tick(2329)==Hidden);
    assert(tick(2330)==FallbackBar);
    h.sx=0.f;
    assert(tick(2331)==FallbackBar&&h.calls.empty());

    line=overheadLine(13,8,true);
    assert(tick(2400)==Overhead);
    line.detached=true;
    assert(tick(2401)==FallbackBar&&h.calls.empty());
    line.detached=false;
    assert(tick(2402)==FallbackBar&&h.calls.empty());
    line=overheadLine(14,8,true);
    assert(tick(2410)==Overhead);
    assert(tick(2411,false)==FallbackBar&&h.calls.empty());
    assert(tick(2412)==FallbackBar&&h.calls.empty());
    line=overheadLine(15,8);tick(2420);
    origin.reset();
    assert(tick(2421)==Overhead&&h.calls.empty());
    origin=Point{8,0,0};
    assert(tick(2422)==Overhead);
    line=overheadLine(16,8);assert(tick(2430)==Overhead);
    ++line.playback.clip;
    assert(tick(2431)==Hidden&&h.calls.empty());
    --line.playback.clip;
    assert(tick(2432)==Hidden&&h.calls.empty());

    line=overheadLine(17,8,true);h.badPlayer=true;
    assert(tick(2440)==Hidden&&h.checked.empty());
    h.badPlayer=false;h.badLos=true;
    assert(tick(2441)==Hidden&&!h.checked.empty());
    h.badLos=false;
    assert(tick(2442)==Overhead);
    line.deadlineMs=2443;
    assert(tick(2443)==FallbackBar&&h.calls.empty());
    line=overheadLine(18,8,true);
    assert(tick(2450)==Overhead);
    origin=Point{9.5f,0,0};
    assert(tick(2451)==Overhead&&h.checked.empty());
    origin=Point{7.2f,0,0};h.blocked=true;
    assert(tick(2452)==Overhead&&(h.checked==std::vector<float>{7.2f,7.2f,7.2f}));
}

static void checkOverheadOnly(){
    using namespace overhead;
    using enum Placement;
    OverheadHost h;
    Tracker tracker;
    auto line=overheadLine(1,8,true);
    std::optional<Point> origin=Point{8,0,0};
    auto tick=[&](P now){
        tracker.update({true,15,1.f,true},now,6,std::span(&line,1),{},h.api,[&](auto&){return origin;});
        return tracker.placement(line);
    };
    assert(tick(100)==Overhead);
    h.blocked=true;
    assert(tick(200)==Overhead);
    h.blocked=false;
    assert(tick(300)==Overhead); // A clear sample resets the occlusion grace.
    h.blocked=true;
    assert(tick(400)==Overhead&&tick(1149)==Overhead&&tick(1150)==Hidden);
    h.blocked=false;
    assert(tick(1249)==Hidden&&tick(1250)==Hidden&&tick(1350)==Hidden);
    h.outside=true;
    assert(tick(1360)==Hidden); // Break the first recovery window.
    h.outside=false;
    assert(tick(1370)==Hidden&&tick(1470)==Hidden&&tick(1570)==Hidden);
    line.deadlineMs=2020;
    assert(tick(1619)==Hidden&&tick(1620)==Overhead);
    h.outside=true;
    assert(tick(1621)==Hidden&&tick(2020)==Hidden);
    // Use a longer deadline to exercise exhaustion of the one recovery.
    tracker.clear();line.deadlineMs=4000;h.outside=false;
    assert(tick(1700)==Overhead);
    h.outside=true;
    assert(tick(1701)==Hidden&&tick(2100)==Hidden&&tick(2101)==Hidden);
    h.outside=false;
    assert(tick(2102)==Hidden&&tick(2202)==Hidden&&tick(2302)==Hidden&&tick(2352)==Overhead);
    h.outside=true;
    assert(tick(2353)==Hidden&&tick(2753)==Hidden);
    h.outside=false;
    assert(tick(2754)==Hidden&&tick(2854)==Hidden&&tick(2954)==Hidden&&tick(3004)==Hidden);
    auto unbound=overheadLine(2,0,true);
    assert(tracker.placement(unbound)==Hidden);
    line=overheadLine(3,8,true);
    assert(tick(3100)==Overhead);
    origin=Point{16,0,0};
    assert(tick(3101)==Hidden);
    line=overheadLine(4,8,true);origin.reset();
    assert(tick(3102)==Hidden);
    line=overheadLine(5,8,true);origin=Point{8,0,0};
    assert(tick(3110)==Overhead);
    line.detached=true;
    assert(tick(3111)==Hidden);
}

static void checkOverheadDelays(){
    using namespace overhead;
    OverheadHost host;
    Tracker tracker;
    const std::array lines{overheadLine(1,1,true),overheadLine(2,2,true),
                           overheadLine(3,3,true),overheadLine(4,4,true)};
    auto tick=[&](P now){
        tracker.update({true,15,1.f,true},now,6,lines,{},host.api,[](const auto& line){
            return std::optional{Point{float(line.poolId),0,0}};
        });
    };
    auto visible=[&](U i){return tracker.placement(lines[i])==Placement::Overhead;};
    host.behind=true;tick(1000);host.behind=false;
    for(P now=1060;now<=1420;now+=60){
        tick(now);
        for(U i=0;i<4;++i)assert(visible(i)==(now>=1240+60*i));
    }
    host.badCamera=true;tick(1480);host.badCamera=false;
    for(U i=0;i<4;++i)assert(visible(i));
    host.blocked=host.badHigh=true;
    tick(1540);
    for(U i=0;i<4;++i)assert(visible(i));
    for(const auto& slot:tracker.snapshots())assert(!slot.fadeUntil);
    host.blocked=host.badHigh=false;
    for(P now=1600;now<=1780;now+=60)tick(now);
    host.behind=true;
    for(P now=1840;now<=2260;now+=60)tick(now);
    host.behind=false;
    for(P now=2320;now<=2800;now+=60){
        tick(now);
        const auto slots=tracker.snapshots();
        assert(std::count_if(slots.begin(),slots.end(),[](const auto& row){return row.visible;})==
               std::min<ptrdiff_t>(4,now<2620?0:ptrdiff_t((now-2620)/60+1)));
    }
    std::cout<<"PASS head LOS at 60 ms, clear delays, camera and fallback errors\n";
}

static void checkOverheadOrderHysteresis(){
    using namespace overhead;
    OverheadHost host;
    Tracker tracker;
    const std::array lines{overheadLine(1,1,true),overheadLine(2,2,true)};
    float first=8.f,second=8.20f;
    const auto tick=[&](P now){
        tracker.update({true,15,1.f,true},now,6,lines,{},host.api,[&](const auto& line){
            return std::optional{Point{line.poolId==1?first:second,0,0}};
        });
    };
    tick(1000);tick(1060);
    assert(tracker.hasVisible()&&tracker.snapshots()[0].token==1&&tracker.snapshots()[1].token==2);
    for(P now=1080;now<=1240;now+=20){
        std::swap(first,second);
        tick(now);
        assert(tracker.snapshots()[0].token==1&&tracker.snapshots()[1].token==2);
    }
    first=8.40f;second=8.f;
    tick(1260);
    assert(tracker.snapshots()[0].token==2&&tracker.snapshots()[1].token==1);
    std::cout<<"PASS overhead drawing order stays stable with +/-10 cm and follows a clear distance lead\n";
}

static void checkOverheadBarPriority(){
    using namespace overhead;
    OverheadHost host;
    host.screenMin=5;
    Tracker tracker;
    Live live;
    std::array<CandidateInput,6> lines{};
    std::vector<Live::Ticket*> options;
    for(U i=0;i<6;++i){
        lines[i]=overheadLine(i+1,i+1,true);
        auto& s=live.states[i+1];
        auto& t=s.ticket;
        t.line.kind=1;t.line.token=i+1;t.line.end=4000;
        s.partyToken=i+1;s.partyAt=1010;s.personal=100*(i+1);
        options.push_back(&t);
    }
    auto position=[](const auto& line){return std::optional{Point{float(line.poolId),0,0}};};
    for(P now:{1000,1010})tracker.update({true},now,6,lines,{},host.api,position);
    Routing routing;
    routing.slots=tracker.snapshots();
    assert(routing.slot(5)&&routing.slot(6)&&routing.barLimit()==4);
    live.trace.now=1010;
    live.chooseParty(options,&routing);
    for(auto t:options)assert(!t->quiet);

    live.roster[1]={{},71,100,1010};
    live.roster[2]={{},72,180,1010};
    live.noteGroup(live.states[5],{"npc_unique",1,5,100,100});
    live.noteGroup(live.states[6],{"npc_unique",1,6,100,100});
    live.noteGroup(live.states[2],{"npc_unique",2,2,180,180});
    live.noteGroup(live.states[3],{"npc_unique",2,3,180,180});
    live.pedVote.current=5;live.pedVote.group=71;live.pedVote.slot=1;live.pedVote.turnUntil=1250;
    live.chooseParty(options,&routing);
    assert(live.pedVote.group!=71&&live.pedVote.current!=5);
    for(auto t:options)assert(!t->quiet);

    tracker.clear();host.screenMin=-INFINITY;
    for(U i=0;i<6;++i){lines[i].pedMeasured=true;lines[i].pedPower=i+1;}
    auto equal=[](const auto&){return std::optional{Point{6,0,0}};};
    for(P now:{1050,1060,1070,1080})tracker.update({true},now,6,lines,{},host.api,equal);
    const auto ranked=tracker.snapshots();
    for(U i=0;i<4;++i)assert(ranked[i].visible&&ranked[i].token==6-i);
    tracker.clear();
    auto old=overheadLine(8,6,true),fresh=overheadLine(9,6,true);
    fresh.node=7;
    tracker.update({true},1100,6,std::span(&old,1),{},host.api,position);
    old.held=true;
    const std::array takeover{old,fresh};
    tracker.update({true},1120,6,takeover,{},host.api,position);
    assert(tracker.placement(fresh)==Placement::Overhead&&tracker.placement(old)==Placement::Hidden);
    std::cout<<"PASS head priority, behind-player candidates, group reservation and loudness tie-break\n";
}

static void checkOverheadRouting(P image,P node){
    std::array<B,0x118> manager{};
    put(image,0xab7eca0,P(manager.data()));
    OverheadHost host;
    host.centered=true;
    host.api.size=sizeof host.api;
    host.api.register_hud=[](void* ctx,vise_hud_fn hud,void* user,vise_handle_t* id){
        auto& host=*static_cast<OverheadHost*>(ctx);
        host.hud=hud;host.hudUser=user;*id={1,1};return VISE_OK;
    };
    host.api.unregister_hud=[](void* ctx,vise_handle_t){
        static_cast<OverheadHost*>(ctx)->hud=nullptr;return VISE_OK;
    };
    U textures{};
    caption::CanvasApi canvas{};
    canvas.size=sizeof canvas;
    canvas.ctx=&textures;
    canvas.create=[](void* ctx,U,U){return ++*static_cast<U*>(ctx);};
    canvas.update=[](void*,U,const uint8_t*,size_t,U){return 1;};
    canvas.draw=[](void*,U,float,float,float,float,float,float,float,float){return 1;};
    canvas.destroy=[](void*,U){};
    Live live;
    live.base=image;live.sessionGeneration=6;live.listener={31,0,0};
    live.ui=std::make_unique<NativeDialogue>(&host.api);
    auto& ui=*live.ui;
    FakeUI::bind(ui,image);
    ui.display.anchors[1].custom=true;ui.display.anchors[1].language=caption::Dual;
    ui.display.anchors[1].overhead=1;
    ui.display.showSpeaker=ui.display.labels[1]=true;
    assert(ui.display.connect(&host.api,canvas));
    vise_draw_api_v1 draw{};
    draw.size=sizeof draw;draw.viewport_width=1920;draw.viewport_height=1080;
    host.hud(host.hudUser,&draw); // Prime the availability heartbeat.
    const auto now=CaptionDisplay::clockMs();
    std::vector<Live::Ticket*> options;
    for(U i:{2u,3u}){
        auto& s=live.states[i];
        auto& t=s.ticket;
        s.prev.id.bank=2;s.prev.id.ord=1;s.prev.id.node=node+i*0x200;s.prev.id.decoder=42;s.prev.id.clip=43;
        s.overheadPool=0x40000+i;s.overheadToken=i;s.partyAt=now;
        t.quiet=i==3;t.line.kind=1;t.line.token=i;t.line.cue=i;t.line.end=4000;
        t.actor=i;t.line.id=t.line.plain=i==2?"响亮":"轻声";
        t.line.text="~HC_0x12345678~路人:~s~"+t.line.plain;
        t.line.original=i==2?"Loud":"Soft";
        t.observation={now,i,6,{}};
        options.push_back(&t);
    }
    auto tick=[&](P elapsed){
        live.listenerAt=live.trace.now=now+elapsed;
        for(auto& [index,s]:live.states)s.monitor=s.partyAt=live.trace.now;
        auto routing=live.routeOverhead(options,host.api);
        ui.tick(options,live.trace,true,&routing);
        host.hud(host.hudUser,&draw);
        return routing;
    };
    auto first=tick(20);
    assert(first.slot(2)&&first.blocksBar(3)&&!FakeUI::bar(ui,3)&&!options[1]->named);
    auto routing=tick(40);
    assert(routing.slot(2)&&routing.slot(3)&&options[1]->quiet);
    assert(ui.confirmed(2)&&ui.confirmed(3)&&!FakeUI::bar(ui,2)&&!FakeUI::bar(ui,3));
    FakeUI::checkPedText(ui,2,true,"响亮\nLoud");
    // At 60 Hz every other callback is inside the full scan's 20 ms gate.
    live.initialized=live.overheadActive=true;
    spatial_test::setHost(&host.api);
    const auto acknowledgement=FakeUI::headAcknowledgement(ui.display);
    host.centered=false;host.sy=.45f;
    for(P elapsed:{40u,74u,108u}){
        live.lastScan=now+elapsed;
        const P refreshAt=live.lastScan+17;
        host.sx=.2f+float(elapsed)*.001f;
        host.reset();
        live.tick({},image,refreshAt);
        assert(live.lastScan==now+elapsed&&live.lastOverheadRefresh==refreshAt&&live.trace.now==now+40);
        assert(host.calls.size()==2&&std::all_of(host.calls.begin(),host.calls.end(),[](P hash){
            return hash==overhead_probe::screen;
        }));
        for(P token:{2u,3u}){
            const auto& head=FakeUI::pendingHead(ui.display,token);
            assert(head.sx==host.sx&&head.sy==host.sy&&head.observedMs==refreshAt);
        }
        assert(FakeUI::headAcknowledgement(ui.display)==acknowledgement);
        live.tick({},image,refreshAt+1);
        assert(host.calls.size()==2);
    }
    spatial_test::setHost(nullptr);
    std::cout<<"PASS overhead 60 Hz throttled callbacks only reproject and preserve HUD acknowledgement\n";
    host.centered=true;
    host.blocked=true;
    tick(120);
    routing=tick(140);
    assert(routing.slot(2)&&routing.slot(3)&&!FakeUI::bar(ui,2));
    tick(870);
    routing=tick(890);
    assert(!routing.slot(2)&&!routing.slot(3)&&routing.blocksBar(3)&&!routing.blocksBar(2));
    assert(ui.confirmed(2)&&FakeUI::bar(ui,2)&&!ui.presenting(3)&&!ui.display.visible(3));
    FakeUI::checkPedText(ui,2,false,"响亮\nLoud");
    host.outside=true;
    tick(910);
    assert(FakeUI::bar(ui,2)&&!ui.presenting(3)&&FakeUI::held(ui)==1);
    ui.display.anchors[1].overhead=2;
    live.states[2].overheadPool=NA;
    routing=tick(930);
    assert(routing.blocksBar(2)&&!ui.presenting(2)&&!FakeUI::held(ui)&&!FakeUI::bar(ui,2));
    ui.tick(options,live.trace,true); // No script routing is available.
    assert(!FakeUI::bar(ui,2)&&!FakeUI::held(ui));
    ui.clearPed(live.trace);
    host.hud(host.hudUser,&draw);
    assert(!ui.display.hasRows()&&!ui.display.visible(2)&&!ui.display.visible(3));
    assert(ui.display.disconnect(&host.api));
    put(image,0xab7eca0,P{});
    std::cout<<"PASS T05 Live bindings, quiet and loud HUD confirmation, exclusive bar routing and blocked fallback\n";
}

static void checkNativeHeadModes(P image,P node){
    for(int mode:{0,1}){
        std::array<B,0x118> manager{};
        put(P(manager.data()),0x68,20u);
        put(image,0xab7eca0,P(manager.data()));
        put(image,0x6979778,17u);
        OverheadHost host;
        host.centered=true;
        host.api.emit_event=[](void* ctx,vise_str_view_t,vise_str_view_t payload,U){
            static_cast<OverheadHost*>(ctx)->notices.emplace_back(payload.data,payload.len);
            return VISE_OK;
        };
        Live live;
        live.base=image;live.sessionGeneration=6;live.listener={31,0,0};
        live.ui=std::make_unique<NativeDialogue>(&host.api);
        auto& ui=*live.ui;
        FakeUI::bind(ui,image);
        auto& style=ui.display.anchors[1];
        style.mode(mode);style.overhead=1;
        auto& s=live.states[2];
        s.prev.id={};
        s.prev.id.bank=2;s.prev.id.ord=1;s.prev.id.node=node+0x400;s.prev.id.decoder=42;s.prev.id.clip=43;
        s.overheadPool=0x40002;s.overheadToken=22;
        auto& ticket=s.ticket;
        ticket.line.kind=1;ticket.line.token=22;ticket.line.cue=2;ticket.line.end=4000;
        ticket.line.text=ticket.line.id=ticket.line.plain="路人对白";
        ticket.observation={1000,22,6,{}};
        std::vector<Live::Ticket*> options{&ticket};
        auto tick=[&](P now){
            host.reset();
            live.listenerAt=live.trace.now=s.monitor=s.partyAt=now;
            auto routing=live.routeOverhead(options,host.api);
            ui.tick(options,live.trace,true,&routing);
            return routing;
        };
        assert(tick(1000).slot(22)&&ui.display.visible(22));
        assert(std::count(host.calls.begin(),host.calls.end(),overhead_probe::bone)==0);
        FakeUI::checkPedText(ui,22,true,"路人对白");
        assert(!FakeUI::native(ui,22)&&host.notices.empty()&&!FakeUI::held(ui));

        host.blocked=true;
        assert(tick(1100).slot(22));
        assert(std::count(host.calls.begin(),host.calls.end(),overhead_probe::bone)==0);
        assert(!tick(1850).slot(22)&&!ui.display.visible(22));
        if(mode==0)assert(FakeUI::native(ui,22)&&host.notices.empty());
        else assert(!FakeUI::native(ui,22)&&host.notices.size()==1&&host.notices.front().find("路人对白")!=std::string::npos);

        style.overhead=2;
        assert(tick(1870).blocksBar(22)&&!FakeUI::native(ui,22)&&!FakeUI::held(ui));
        assert(mode==0?host.notices.empty():host.notices.back().find("\"items\":[]")!=std::string::npos);
        const auto notices=host.notices.size();
        host.blocked=false;
        s.overheadToken=ticket.line.token=23;
        ticket.observation={1890,23,6,{}};
        assert(tick(1890).slot(23)&&ui.display.visible(23));
        s.overheadPool=NA;
        assert(tick(1910).blocksBar(23)&&!ui.display.visible(23)&&!FakeUI::held(ui));
        assert(!FakeUI::native(ui,23)&&host.notices.size()==notices);
        style.language=caption::Original;
        s.overheadPool=0x40002;
        s.overheadToken=ticket.line.token=24;
        ticket.observation={1930,24,6,{}};
        assert(tick(1930).slot(24)&&ui.display.visible(24));
        FakeUI::checkPedText(ui,24,true,"路人对白");
        assert(ticket.line.original.empty());
        ticket.line.original="Pedestrian line";
        assert(tick(1950).slot(24)&&ui.display.visible(24));
        FakeUI::checkPedText(ui,24,true,"Pedestrian line");
        put(image,0xab7eca0,P{});
        put(image,0x6979778,0u);
    }
    std::cout<<"PASS T05 native and notification head modes, origin anchor, blocked fallbacks and exclusive leases\n";
}

static void checkOverheadFirstFrame(P image,P node){
    for(bool only:{false,true}){
        std::array<B,0x118> manager{};
        put(image,0xab7eca0,P(manager.data()));
        OverheadHost host;
        host.centered=true;
        host.api.emit_event=[](void* ctx,vise_str_view_t,vise_str_view_t payload,U){
            static_cast<OverheadHost*>(ctx)->notices.emplace_back(payload.data,payload.len);
            return VISE_OK;
        };
        Live live;
        live.base=image;live.sessionGeneration=6;
        live.ui=std::make_unique<NativeDialogue>(&host.api);
        auto& ui=*live.ui;
        FakeUI::bind(ui,image);
        ui.display.anchors[1].mode(1);
        ui.display.anchors[1].overhead=only?2:1;
        std::vector<Live::Ticket*> options;
        for(U i:{2u,3u}){
            auto& source=live.states[i];
            source.prev.id.bank=2;source.prev.id.ord=1;source.prev.id.decoder=42;source.prev.id.clip=43;
            source.prev.id.node=node+i*0x200;
            source.overheadPool=0x40000+i;source.overheadToken=i;
            auto& ticket=source.ticket;
            ticket.actor=source.overheadPool+1;ticket.line.kind=1;ticket.line.cue=i;
            ticket.line.token=i;ticket.line.end=3000;ticket.line.plain=i==2?"可见":"遮挡";
            ticket.line.text="~HC_0x12345678~路人:~s~"+ticket.line.plain;
            ticket.observation={1000,i,6,{}};
            options.push_back(&ticket);
        }
        const auto tick=[&](P now){
            live.trace.now=now;
            for(auto& [id,source]:live.states)source.monitor=source.partyAt=now;
            auto routing=live.routeOverhead(options,host.api,{0x1234,0x5678});
            ui.tick(options,live.trace,true,&routing);
            return routing;
        };
        auto first=tick(1000);
        assert(first.slot(2)&&first.blocksBar(3)&&!options[1]->named&&host.notices.empty());
        host.blocked=true;
        auto blocked=tick(1020);
        assert(blocked.slot(2)&&!blocked.slot(3)&&blocked.blocksBar(3)==only);
        assert((only?host.notices.empty():host.notices.size()==1)&&options[1]->named!=only);
        assert(only||host.notices.front().find("遮挡")!=std::string::npos);
        host.blocked=false;
        for(P now=1040;now<=1300;now+=20){
            auto clear=tick(now);
            assert(clear.slot(2)&&(!clear.slot(3)||only));
        }
        assert(ui.display.headVisible(3)==only);
        assert(only?host.notices.empty():host.notices.size()==1);
        put(image,0xab7eca0,P{});
    }
    std::cout<<"PASS simultaneous notification candidates, bounded waiting, labels and exclusive fallback\n";
}

static void checkHeadContinuity(P image,P node,P entities,P flags){
    std::array<B,0x118> manager{};
    put(image,0xab7eca0,P(manager.data()));
    OverheadHost host;
    host.centered=true;
    Live live;
    live.base=image;live.sessionGeneration=6;live.listener={31,0,0};
    live.ui=std::make_unique<NativeDialogue>(&host.api);
    auto& ui=*live.ui;
    FakeUI::bind(ui,image);
    ui.display.anchors[1].overhead=1;
    struct Journal : cue::EventTap {
        std::vector<std::pair<std::string,U>> transitions;
        void push(const char* name,const cue::Choice&,U handle,P,P)override{
            if(std::string_view(name).starts_with("overhead_"))transitions.emplace_back(name,handle);
        }
    } journal;
    auto& s=live.states[2];
    auto& t=s.ticket;
    std::vector<Live::Ticket*> options;
    auto start=[&](P token,P now){
        s={};options={&t};
        s.prev.id.bank=2;s.prev.id.ord=1;s.prev.id.node=node+0x400;s.prev.id.decoder=42;s.prev.id.clip=43;
        s.overheadPool=0x40002;s.overheadToken=token;s.partyAt=now;
        t.line.kind=1;t.line.token=token;t.line.cue=U(token);t.line.end=1200;
        t.line.text=t.line.plain=t.line.id="路人台词";
        t.observation={now,token,6,{}};
    };
    auto tick=[&](P now,bool monitored=true){
        live.trace.now=now;
        if(monitored)s.monitor=now;
        auto routing=live.routeOverhead(options,host.api,{0x1234,0x5678});
        ui.tick(options,live.trace,true,&routing);
        return routing;
    };
    start(41,1000);
    assert(tick(1000).slot(41)&&ui.display.headVisible(41));
    assert(live.listenerAt==1000);
    s.prev.id.decoder=84;put(node+0x400,0x60,P(84));
    assert(tick(1020).slot(41)&&ui.display.headVisible(41));
    put(node+0x400,0x60,P(42));s.prev.id.decoder=42;
    s.advanced=1020;s.prev.id.length=20000;
    Block<0x200> decoder{};
    const P bytes=P(decoder.bytes.data());
    put(bytes,0x60,P(42));put(bytes,0x70,P(43));
    put(bytes,0x68,H(2));put(bytes,0x6a,H(1));put(bytes,0xc0,1u);
    live.trace.now=1040;options.clear();
    live.retry(2,decoder,options);
    assert(options.size()==1&&tick(1040,false).slot(41));
    live.trace.now=1060;options.clear();
    live.recoverReadMiss(s,options);
    assert(options.size()==1&&tick(1060,false).slot(41));
    assert(tick(1080,false).slot(41)&&ui.display.headVisible(41));
    put(node+0x400,0x60,P{});
    assert(tick(1100).slot(41)&&ui.display.headVisible(41));
    put(node+0x400,0x60,P(42));
    assert(tick(1270).slot(41)&&live.listenerAt==1270);
    put(image,0xab7eca0,P{});
    assert(tick(1290).slot(41)&&ui.display.headVisible(41));
    put(image,0xab7eca0,P(manager.data()));
    put(node+0x400,0x60,P{});
    assert(tick(1640).slot(41)); // Exactly 350 ms since complete validation.
    assert(!tick(1641).slot(41)&&!ui.display.headVisible(41));
    assert(journal.transitions.empty());
    put(node+0x400,0x60,P(42));

    live.trace.tap=&journal;
    start(42,1700);
    assert(tick(1700).slot(42)&&ui.display.headVisible(42)&&t.deadline==2900);
    live.trace.now=1720;
    s.last=1700;s.prev.source=true;s.prev.id.rate=48000;s.prev.id.length=20000;
    put(bytes,8,H(0xffff));put(bytes,0x60,P{});put(bytes,0xac,960u);put(bytes,0x40,P(960));
    put(bytes,0xbc,H(48000));put(bytes,0xd8,20000u);
    options.clear();
    assert(live.noteSilent(2,decoder,ui.confirmed(42)));
    put(entities+0x400,0x70,Packed{{5,0,0},1,0});
    auto hold=tick(1720,false);
    assert(hold.slot(42)&&hold.holdsHead(42)&&hold.slot(42)->distanceCm==600&&!FakeUI::bar(ui,42));
    s.silentRun=false;s.overheadReturned=42;t.done=true;options={&t};
    assert(tick(1760).slot(42)&&ui.display.headVisible(42)&&t.deadline==2900);
    assert(tick(2899).slot(42)&&ui.display.headVisible(42));
    assert(!tick(2900).slot(42)&&!ui.presenting(42)&&!FakeUI::bar(ui,42));
    using E=std::pair<std::string,U>;
    assert((journal.transitions==std::vector<E>{{"overhead_hold",1},{"overhead_drop",7},{"overhead_hold",0}}));
    journal.transitions.clear();
    put(entities+0x400,0x70,Packed{{4,0,0},1,0});

    start(43,3000);
    assert(tick(3000).slot(43));
    options.clear();s.silentRun=true;
    assert(tick(3020,false).slot(43));
    put(flags,8,0x60001u);
    assert(!tick(3040,false).slot(43)&&!ui.presenting(43));
    assert((journal.transitions==std::vector<E>{{"overhead_hold",1},{"overhead_drop",8},{"overhead_hold",0}}));
    put(flags,8,0x40001u);

    start(44,3100);
    s.silentRun=true;
    assert(!tick(3100).slot(44)&&!ui.presenting(44));
    start(45,3120);
    assert(tick(3120).slot(45));
    options.clear();
    assert(tick(3140,false).holdsHead(45));
    start(46,3160);
    const auto newer=tick(3160);
    assert(newer.slot(46)&&!newer.slot(45)&&!ui.presenting(45));
    assert(ui.display.headVisible(46));
    options.clear();s.silentRun=true;
    host.behind=true;
    assert(tick(3180,false).retainsHead(46)&&!ui.headTickets().empty());
    ui.display.categories[1]=false;
    assert(tick(3200,false).retainsHead(46)&&ui.headTickets().empty());
    ui.display.categories[1]=true;
    host.behind=false;
    assert(!tick(3220,false).slot(46)&&!ui.presenting(46));

    start(47,3240);
    assert(tick(3240).slot(47)&&ui.display.headVisible(47));
    put(node+0x400,0x70,P(44));
    assert(!tick(3260).slot(47)&&!ui.display.headVisible(47));
    put(node+0x400,0x70,P(43));
    assert(!tick(3280).slot(47));

    P token=48,now=3300;
    for(int distance:{5,15})for(float speed:{0.f,20.f,40.f}){
        const auto first=now;
        ui.display.anchors[1].overheadDistance=distance;
        start(token,first);
        for(unsigned frame=0;frame<5;++frame,now+=60){
            const float x=31+speed*float(now-first)/1000.f;
            host.listener.x=x;host.view.x=x;
            put(entities+0x400,0x70,Packed{{x+float(distance),0,0},0,0});
            host.reset();
            const auto routing=tick(now);
            const auto* slot=routing.slot(token);
            assert(slot&&slot->distanceCm==U(distance)*100&&slot->motionEpoch==0);
            assert(live.listenerAt==now&&std::count(host.calls.begin(),host.calls.end(),overhead_probe::entityCoords)==1);
        }
        ++token;
    }
    put(entities+0x400,0x70,Packed{{4,0,0},1,0});
    put(image,0xab7eca0,P{});
    std::cout<<"PASS head decoder rotation, soft gaps, manager miss, entity tracking, output return, expiry and diagnostics\n";
}

static void checkOverheadPedLimit(P image,int mode){
    std::array<B,0x118> manager{};
    put(P(manager.data()),0x68,20u);
    put(image,0xab7eca0,P(manager.data()));
    put(image,0x6979778,17u);
    OverheadHost host;
    host.api.emit_event=[](void*,vise_str_view_t,vise_str_view_t,U){return VISE_OK;};
    NativeDialogue ui(&host.api);
    FakeUI::bind(ui,image);
    auto& style=ui.display.anchors[1];
    style.mode(mode);style.overhead=1;
    cue::Trace trace;
    trace.now=1000;
    std::array<Live::Ticket,10> tickets{};
    std::vector<Live::Ticket*> options;
    for(U i=0;i<tickets.size();++i){
        auto& t=tickets[i];
        t.line.kind=1;t.line.token=i+1;t.line.cue=i+1;t.line.end=4000;
        t.line.text=t.line.plain=t.line.id="路人 "+std::to_string(i+1);
        t.party=i/3+1;
    }
    auto add=[&](U from,U until){
        for(U i=from;i<until;++i)options.push_back(&tickets[i]);
    };
    auto tick=[&](const overhead::Routing* routing=nullptr){
        trace.now+=20;
        ui.tick(options,trace,true,routing);
    };
    add(0,3);
    tick();tick();
    assert(FakeUI::held(ui)==3);
    add(3,6);
    tick();tick();
    assert(FakeUI::held(ui)==6);

    add(6,10);
    overhead::Routing routing;
    for(U i=0;i<4;++i)routing.slots[i]={i+7,1,trace.now,i+7,i+7,.5f,.5f,400,true};
    auto check=[&](U heads,U bars){
        tick(&routing);
        for(U i=0;i<tickets.size();++i){
            assert(FakeUI::bar(ui,i+1)==(mode==2&&i<bars));
            assert(FakeUI::notification(ui,i+1)==(mode==1&&i<bars));
            const bool barVisible=mode==2&&i<bars;
            const bool headVisible=i>=6&&i<6+heads;
            assert(ui.display.visible(i+1)==(barVisible||headVisible));
        }
        assert(FakeUI::held(ui)<=bars);
        tick(&routing);
        assert(FakeUI::held(ui)==bars);
    };
    check(4,2);
    routing.slots[3]={};
    routing.hidden.push_back(10);
    check(3,3);
    put(image,0xab7eca0,P{});
    put(image,0x6979778,0u);
    std::cout<<"PASS T05 shared 6-ped cap, head priority and exclusive leases in bar mode "<<mode<<"\n";
}

int main(){
    {
        caption::Anchor style;
        style.npcTotalLimit=2;
        assert(style.headSlots()==2);
        style.overheadSlots=-1;
        assert(style.headSlots()==0);
        overhead::Routing routing;
        routing.totalLimit=2;
        for(size_t i=0;i<3;++i)routing.slots[i].visible=true;
        assert(routing.barLimit()==0);
        routing.slots[1].visible=routing.slots[2].visible=false;
        assert(routing.barLimit()==1);
    }
    checkOverheadCandidateQueue();checkOverheadMotion();
    checkOverheadFairness();
    checkOverheadBudget();checkHeadAnchor();checkOverheadTransitions();checkOverheadOnly();
    checkOverheadDelays();checkOverheadBarPriority();checkOverheadOrderHysteresis();
    std::cout<<"PASS T05 tracker distance, visibility, native budget, cache, recovery and placement\n";
    checkOverheadProbe();
    distanceGate();
    checkSoloRows();checkNearest();checkTurnTaking();checkConversationGap();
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
    // Use a longer sorted link table for a measurable local search.
    const P firstObj=b+0xa2000,links=firstObj+0x200;
    put(firstObj,0x150,H(8));
    for(U i=0;i<8;++i)put(links,8*i,i==7?P(0x1e41402ca):P(i));
    bool scalar=false;
    auto read=[&](P p,auto& v,size_t len=0){
        const size_t size=len?len:sizeof v;
        if(scalar&&(len||size==0x24||size==0x2f||size==0x34||size==10||size==0x20||
                   size==0x30||(p==desc+0x90&&size==16)))return false;
        return live_pool::readBytes<live_pool::Bucket::Spatial>(p,&v,size);
    };
    auto collect=[&](){Snapshot<decltype(read)> s{b,read,{31,0,0}};s.scan();return s;};
    auto s=collect();
    assert(s.ready&&s.pairs==2&&s.speakers==4&&!s.incomplete);
    Identity id{};id.bank=2;id.ord=1;id.node=node+0x400;id.decoder=42;id.clip=43;
    auto a=s.match(2,id);
    assert(a.personal==500);
    {
        auto profile=[&](bool singles){
            scalar=singles;live_pool::ReadProfile reads;
            live_pool::ReadScope scope(&reads);
            const auto snapshot=collect();
            assert(snapshot.ready&&snapshot.groups==s.groups&&snapshot.members==s.members&&
                   snapshot.nearest==s.nearest&&snapshot.issues==s.issues);
            const auto& totals=reads.buckets[size_t(live_pool::Bucket::Spatial)];
            assert(!totals.failures);
            return totals.calls;
        };
        const P before=profile(true),after=profile(false);
        assert(after+40<=before);
        std::cout<<"PASS Spatial RPM calls, scalar "<<before<<", same-page "<<after<<"\n";
    }
    {
        const P comp=firstObj+0x368;
        std::latch reached(1),changed(1);
        std::thread replacement([&]{
            reached.wait();
            put(comp,0x18,H(2));
            changed.count_down();
        });
        bool sawItem=false;
        auto changing=[&](P p,auto& v,size_t len=0){
            if(p==firstObj+0x7ac){sawItem=true;reached.count_down();changed.wait();}
            return read(p,v,len);
        };
        Snapshot<decltype(changing)> check{b,changing,{31,0,0}};
        Speech link{};
        const bool accepted=check.speech(0x60001,link);
        if(!sawItem)reached.count_down();
        replacement.join();
        assert(sawItem&&!accepted&&check.issues==8&&!link.request);
        put(comp,0x18,H(1));
        std::cout<<"PASS Spatial same() rejects count change after the initial batch\n";
    }
    {
        Member single{},other{};
        assert(s.participant(entities+0x400,single)&&single.id==a.person);
        assert(!s.participant(entities+0x401,other)&&!s.participant(0,other));
        assert(s.independent({single},2,id)==P(a.person)+1);
        assert(s.independent({single},1,id)==0);
        other=single;++other.id;
        assert(!s.independent({single,other},2,id));
        auto wrong=id;wrong.clip++;
        assert(!s.independent({single},2,wrong));
        put(flags,8,0x60001u);
        assert(!s.independent({single},2,id));
        put(flags,8,0x40001u);
        Live::Source example;
        Live runtime;
        runtime.noteGroup(example,a);
        assert(example.ticket.actor==P(single.id)+1);
    }
    assert(a.slot==0&&a.distance==300&&a.person==0x40002&&!strcmp(a.status,"npc_unique"));
    {
        using namespace overhead_probe;
        Live live;
        live.trace.now=1000;live.sessionGeneration=6;live.roster[0].id=43;
        auto& source=live.states[2];
        auto& ticket=source.ticket;
        source.prev.id=id;source.monitor=1000;
        ticket.line.kind=1;ticket.line.token=17;ticket.line.end=2000;
        ticket.observation={1000,17,6,capture::LocationSnapshot{1000,a.person,a.personal}};
        live.noteGroup(source,a);
        auto find=[&](bool visible=true){return candidate(live,[&](P token){return visible&&token==17;});};
        assert(!find(false));
        ticket.line.kind=0;assert(!find());ticket.line.kind=1;
        ticket.quiet=true;assert(!find());ticket.quiet=false;
        source.silentRun=true;assert(!find());source.silentRun=false;
        source.partyAt=1001;assert(!find());source.partyAt=1000;
        source.monitor=999;assert(!find());source.monitor=1000;
        ticket.observation={1000,17,5,capture::LocationSnapshot{1000,a.person,a.personal}};
        assert(!find());
        ticket.observation={1000,17,6,capture::LocationSnapshot{1000,a.person,a.personal}};
        const auto target=find();
        assert(target&&target->node==2&&target->poolId==a.person);
        const auto p=world(b,*target,read);
        assert(p&&p->x==36.f&&p->y==0&&p->z==0);
        assert(entityWorld(b,a.person,read)->x==36.f);
        const auto sample=[&](auto reader){return entityPosition(b,a.person,reader,&*target);};
        const auto headerReads=[&](P header,bool failBatch){
            U batches=0,fields=0;
            const auto result=sample([&](P addr,auto& value){
                if(addr>=header&&addr<header+0x34){
                    if(sizeof value==0x34){
                        ++batches;
                        if(failBatch){
                            std::memset(&value,0xff,sizeof value);
                            return false;
                        }
                    }else ++fields;
                }
                return read(addr,value);
            });
            assert(result.binding==Binding::Current&&result.point&&result.point->x==36.f);
            return std::pair{batches,fields};
        };
        assert((headerReads(pool,false)==std::pair{2u,0u}));
        assert((headerReads(pool,true)==std::pair{2u,8u}));
        const P page=b+0xf0000,split=page+4096-32;
        std::memcpy((void*)split,(const void*)pool,0x34);
        put(b,0xabb6918,split);
        std::vector<std::pair<P,size_t>> splitReads;
        const auto splitSample=sample([&](P addr,auto& value){
            if(addr>=split&&addr<split+0x34)splitReads.emplace_back(addr-split,sizeof value);
            return read(addr,value);
        });
        const std::vector<std::pair<P,size_t>> expectedSplitReads{
            {0,sizeof(P)},{8,sizeof(U)},{0x28,sizeof(P)},{0x30,sizeof(U)},
            {0,sizeof(P)},{8,sizeof(U)},{0x28,sizeof(P)},{0x30,sizeof(U)},
        };
        assert(splitReads==expectedSplitReads);
        assert(splitSample.binding==Binding::Current&&splitSample.point&&splitSample.point->x==36.f);
        std::cout<<"PASS cross-page overhead header uses only the four scalar fields in both reads\n";
        DWORD protection{};
        assert(VirtualProtect((void*)(page+4096),4096,PAGE_NOACCESS,&protection));
        assert(sample(read).binding==Binding::Unavailable);
        DWORD oldProtection{};
        assert(VirtualProtect((void*)(page+4096),4096,protection,&oldProtection));
        put(b,0xabb6918,pool);
        const auto checkPoolChange=[&](P field,auto before,auto after){
            const auto result=sample([&](P addr,auto& value){
                const bool ok=read(addr,value);
                if(addr==entities+0x470)put(field,0,after);
                return ok;
            });
            assert(result.binding==Binding::Unavailable&&!result.point&&!result.entity);
            put(field,0,before);
        };
        checkPoolChange(b+0xabb6918,pool,split);
        checkPoolChange(pool,entities,entities+0x200);
        checkPoolChange(pool+8,0x200u,0x400u);
        checkPoolChange(pool+0x28,flags,flags+0x100);
        checkPoolChange(pool+0x30,1u,0u);
        for(U miss:{1u,5u}){
            U reads=0;
            const auto result=sample([&](P addr,auto& value){
                return !(addr==flags+8&&++reads==miss)&&read(addr,value);
            });
            assert(result.binding==Binding::Unavailable&&!result.point&&!result.entity);
        }
        const P speakerVoice=raw+0x400,playingNode=id.node;
        U traversals=0;
        const auto changedSpeech=sample([&](P addr,auto& value){
            if(addr==b+0xabbeecc&&++traversals==2)put(speakerVoice,0x126,H(3));
            return read(addr,value);
        });
        assert(traversals==2&&changedSpeech.binding==Binding::Unavailable);
        assert(sample(read).binding==Binding::PlaybackChanged);
        put(speakerVoice,0x126,H(2));
        U nodeBatches=0;
        const auto fallback=sample([&](P addr,auto& value){
            if(addr==playingNode+0x60&&sizeof value==0x18){
                ++nodeBatches;
                std::memset(&value,0xff,sizeof value);
                return false;
            }
            return read(addr,value);
        });
        assert(nodeBatches==1&&fallback.binding==Binding::Current);
        put(playingNode,0x60,P(49));
        assert(sample(read).binding==Binding::Unavailable);
        put(playingNode,0x60,id.decoder);
        put(playingNode,0x68,0x10004u);
        assert(sample(read).binding==Binding::PlaybackChanged);
        put(playingNode,0x68,0x10002u);
        assert(sample(read).binding==Binding::Current);
        const P splitNode=page+4096-0x70;
        Identity splitId=id;splitId.node=splitNode;
        const Target splitTarget{target->line,a.person,2,splitId};
        std::memcpy((void*)(splitNode+0x60),(const void*)(playingNode+0x60),0x18);
        put(b,0x9af29f8,Pool{splitNode-0x400,5,0x200});
        assert(entityPosition(b,a.person,read,&splitTarget).binding==Binding::Current);
        assert(VirtualProtect((void*)(page+4096),4096,PAGE_NOACCESS,&protection));
        assert(entityPosition(b,a.person,read,&splitTarget).binding==Binding::Unavailable);
        assert(VirtualProtect((void*)(page+4096),4096,protection,&oldProtection));
        put(b,0x9af29f8,Pool{node,5,0x200});
        std::cout<<"PASS T05 pool batches, page boundary, transient reads, layout and playback changes\n";
        auto recycled=[&](P addr,auto& value){
            const bool ok=read(addr,value);
            if(addr==entities+0x470)put(flags,8,0x60001u);
            return ok;
        };
        assert(!entityWorld(b,a.person,recycled));
        put(flags,8,0x40001u);
        OverheadHost host;
        overhead::Tracker tracker;
        const overhead::CandidateInput input{17,6,2000,ticket.line.cue,a.person,2,id,false,false};
        const auto tracked=std::span(&input,1);
        const auto position=[&](const overhead::CandidateInput&)->overhead::Position{
            const auto sample=entityPosition(b,target->poolId,read,&*target);
            return {sample.point,sample.binding==Binding::PlaybackChanged?
                    overhead::Drop::Detached:overhead::Drop::WorldMiss,sample.entity};
        };
        tracker.update({true},1000,6,tracked,{31,0,0},host.api,position);
        assert(tracker.placement(input)==overhead::Placement::Overhead&&tracker.snapshots()[0].distanceCm==500);
        put(flags,8,0x60001u);assert(!world(b,*target,read));put(flags,8,0x40001u);
        put(node+0x400,0x70,P(44));assert(!world(b,*target,read));
        tracker.update({true},1001,6,tracked,{31,0,0},host.api,position);
        assert(tracker.placement(input)==overhead::Placement::Hidden);
        put(node+0x400,0x70,P(43));
        tracker.update({true},1002,6,tracked,{31,0,0},host.api,position);
        assert(tracker.placement(input)==overhead::Placement::Hidden);
        std::cout<<"PASS T05 visible unique candidate, entity generation and current speech validation\n";
    }
    checkOverheadRouting(b,node);
    checkNativeHeadModes(b,node);
    checkOverheadFirstFrame(b,node);
    checkHeadContinuity(b,node,entities,flags);
    checkOverheadPedLimit(b,1);
    checkOverheadPedLimit(b,2);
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
    checkPosition(b,node+0x400);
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
    assert(receiver::gate.start(table));
    assert(MH_Initialize()==MH_OK);
    void* getter=(void*)&fakeGetter;
    void* trampoline{};
    assert(MH_CreateHook(getter,(void*)&receiver::observe,&trampoline)==MH_OK);
    receiver::original=reinterpret_cast<receiver::Getter>(trampoline);
    assert(MH_EnableHook(getter)==MH_OK);
    Point dst{};
    assert(fakeGetter(obj,P(&dst))==P(&dst)&&dst.x==33);
    assert(MH_DisableHook(getter)==MH_OK);
    assert(MH_Uninitialize()==MH_OK);
    auto hit=range();
    assert(hit.distance==200&&hit.reason==receiver::Native&&!hit.missing);
    assert(!hit.expired(hit.nativeAt+150)&&hit.expired(hit.nativeAt+151));
    // The nearer direct receiver must not inherit a stale timestamp from the other one.
    put(raw+0x200,0x6a,H(0x3c00));
    for(bool nativeFirst:{false,true}){
        put(list,0,nativeFirst?obj:r);
        put(list,8,nativeFirst?r:obj);
        const auto direct=range();
        assert(direct.distance==100&&direct.reason==receiver::Multiple&&direct.requested);
        assert(!direct.nativeAt&&!direct.expired(hit.nativeAt+151));
        put(r,0x3f0,Point{34,0,0});
        const auto nearestNative=range();
        assert(nearestNative.distance==200&&nearestNative.nativeAt==hit.nativeAt);
        put(r,0x3f0,Point{32,0,0});
    }
    put(list,0,r);put(list,8,obj);
    put(raw+0x200,0x6a,H(0));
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
    // Keep the original getter in flight across the bounded stop.
    put(obj,0x410,P(1));
    static std::latch entered(1),finish(1);
    receiver::original=[](P,P out)->P{
        entered.count_down();finish.wait();put(out,0,Point{77,0,0});return out;
    };
    std::thread late([&]{assert(receiver::observe(obj,P(&dst))==P(&dst));});
    entered.wait();
    receiver::stop();
    assert(!receiver::gate.start(table));
    finish.count_down();
    late.join();
    assert(dst.x==77&&receiver::gate.start(table));
    assert(receiver::lookup(key,us()/1000,old)==receiver::Pending);
    receiver::original=fakeGetter;
    assert(receiver::observe(obj,P(&dst))==P(&dst)&&dst.x==33);
    assert(receiver::lookup(key,us()/1000,old)==receiver::Native&&old.xyz[0]==33);
    receiver::stop();put(obj,0,vt+0x100);
    put(vt,0x140,b+0x54d6370);put(r+0x500,0x3f0,r+0x3f0);
    assert(range().distance==100);
    vise_host_api_v1 api{};
    api.invoke_native=[](void*,P hash,vise_native_ctx_v1* c)->vise_status_t{
        assert(hash==0x6c660bb25792a0f9ull);
        c->return_count=2;c->returns[0]=bits(31.f);c->returns[1]=0;return VISE_OK;
    };
    spatial_test::setHost(&api);
    Live live;
    live.base=b;live.trace.now=100;
    auto& source=live.states[2];
    source.monitor=100;source.prev.id=id;
    source.ticket.line.kind=1;source.ticket.line.token=77;source.ticket.quiet=true;
    source.ticket.observation={95,77,4};
    cue::Entry music{};music.kind=3;
    auto& song=live.states[3];
    song.monitor=100;song.match=&music;song.station=111;song.control=7;
    song.ticket.line.token=78;song.ticket.line.kind=3;
    song.polled=song.advanced=100;song.meterBroadcast(100,.1f);live.leaders[1]=3;
    auto& x=live.radio.slots[7];x.object=station;x.address=station+0x800;x.data.station=111;
    put(x.address,0,station);
    FILE* traceFile{};
    assert(!fopen_s(&traceFile,"build/spatial-test.tsv","w+b"));
    live.trace.f=traceFile;
    std::vector<Live::Ticket*> options{&source.ticket,&song.ticket};
    live.observeSpatial({1,0},options);
    const auto observation=source.ticket.observation;
    const auto location=observation.location();
    assert(observation.token()==77&&observation.generation()==4&&observation.observedMs()==95);
    assert(location&&location->observedMs()==100&&location->entityHandle()==a.person&&
           location->entityGeneration()==2&&location->distanceCm()==a.personal);
    live.chooseBroadcast(options);
    assert(source.ticket.quiet&&!song.ticket.quiet&&live.leaders[1]==3&&options.size()==2);
    auto written=live.trace.written;
    live.observeSpatial({1,0},options);
    assert(written&&live.trace.written==written);
    rewind(live.trace.f);
    char lines[2048]{};
    assert(fread(lines,1,sizeof(lines)-1,live.trace.f)==written);
    assert(strstr(lines,"npc_unique\t77\t1")&&strstr(lines,"range_lead\t78\t3"));
    spatial_test::setHost(nullptr);
    checkIndependentCrowd(b,root,entities,flags,raw,id);
    VirtualFree((void*)b,0,MEM_RELEASE);
    std::cout<<"PASS native party join, stale handles, conflict, receiver selection and unknown positions\n";
}
