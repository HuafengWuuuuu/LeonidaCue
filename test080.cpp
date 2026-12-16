#define LC_TEST
#include "bridge.cpp"
#include <cassert>
#include <iostream>
using namespace lc;
struct FakeUI {
    // Only fake creation/removal. Inspect the same native queue, ID table and text as production.
    static void check(cue080::Choice line){
        auto mem=(B*)VirtualAlloc(nullptr,0xb000000,MEM_RESERVE,PAGE_READWRITE);
        assert(mem);
        NativeDialogue ui(nullptr);ui.base_=P(mem);
        auto map=[&](U at){assert(VirtualAlloc(mem+at,8,MEM_COMMIT,PAGE_READWRITE));};
        map(ui.manager_rva);map(ui.next_id_rva);
        alignas(16) B m[0x1000]{},table[0x710]{};
        auto put=[](B* p,auto v){memcpy(p,&v,sizeof v);};
        put(mem+ui.manager_rva,P(m));put(mem+ui.next_id_rva,123u);
        U id=99;
        put(m+4,1u);put(m+8,1u);put(m+12,1u);put(m+16,P(&id));put(m+0x68,20u);
        cue080::Trace log;log.open("build/trace080",100);assert(log.f);log.event("candidate",line);
        NativeDialogue::Ticket t{line};std::vector<NativeDialogue::Ticket*> v{&t};
        ui.tick(v,log);assert(t.blocked&&t.done&&!ui.own_);
        put(m+12,0u);ui.tick(v,log);assert(!ui.own_);
        t={line};ui.tick(v,log);assert(ui.own_&&ui.own_->id==123&&!ui.own_->seen);
        put(m+0x114,1u);put(m+0x120,123u);
        ui.tick(v,log);assert(!ui.own_->seen&&!t.blocked);
        id=123;put(m+0x114,0u);put(m+12,1u);put(m+0x58,1u);put(m+0x5c,1u);put(m+0x60,P(table));
        U h=id;h=(h^(h>>16))*0x85ebca6b;h=(h^(h>>13))*0xc2b2ae35;h^=h>>16;
        table[0]=h&127;put(table+16,id);put(table+48,P(line.text.data()));put(table+56,H(line.text.size()));
        ui.tick(v,log);assert(ui.own_->seen);
        log.now+=line.end-line.position;v.clear();ui.tick(v,log);
        assert(ui.own_->retiring&&ui.own_->last_removal);
        put(m+12,0u);put(m+0x5c,0u);ui.tick(v,log);assert(!ui.own_);
        // Two separate NPCs and a song use three independently timed lines.
        NativeDialogue::Ticket a{line},b{line},song{line};
        a.line.token=701;b.line.token=702;song.line.token=703;
        b.line.text="乙";b.line.id="npc_B";b.line.end=line.position+900;
        song.line.text="♪ 音乐 ♪";song.line.id="song";song.line.kind=3;
        id=130;put(mem+ui.next_id_rva,id);put(table+16,id);
        h=id;h=(h^(h>>16))*0x85ebca6b;h=(h^(h>>13))*0xc2b2ae35;h^=h>>16;table[0]=h&127;
        v={&song,&b,&a};
        for(auto q:v)log.event("candidate",q->line);
        ui.tick(v,log);
        assert(ui.own_&&ui.submitted.size()==3);
        auto combined=ui.own_->text;
        assert(combined==line.text+"~n~乙~n~♪ 音乐 ♪");
        put(m+12,1u);put(m+0x5c,1u);put(table+48,P(combined.data()));put(table+56,H(combined.size()));
        log.now+=50;ui.tick(v,log);
        assert(ui.own_->seen&&!ui.own_->retiring);
        auto due=a.deadline;
        Live::Source src{};src.ticket=a;src.advanced=log.now;
        assert(Live::mayHold(src,{},log.now+100)&&!Live::mayHold(src,{},log.now+146));
        log.now+=50;ui.tick(v,log);
        assert(a.deadline==due&&ui.own_->id==130&&!ui.own_->retiring);
        log.now+=800;put(mem+ui.next_id_rva,124u);ui.tick(v,log);
        assert(ui.own_&&ui.own_->id==124&&b.done&&ui.own_->text==line.text+"~n~♪ 音乐 ♪");
        assert(a.deadline==due&&!a.done&&!song.done);
        log.now+=30;put(m+0x114,1u);put(m+0x120,124u);
        ui.tick(v,log);assert(ui.own_&&!ui.own_->retiring&&!a.done);
        VirtualFree(mem,0,MEM_RELEASE);
    }
};
static Frame frame(const char* hex,U i,U h,U n,U r,U z){
    Frame f{};auto& id=f.id;
    for(U k=0;k<40;++k)id.dir.bytes[k]=B(std::stoi(std::string(hex+k*2,2),nullptr,16));
    id.ord=H(i);id.stream=h;id.length=n;id.rate=H(r);id.size=z;
    id.capacity=65536;f.ms=1000;f.source=f.enabled=true;
    return f;
}
static void replay(Live& live,const char* path){
    std::ifstream in(path);assert(in);
    U frameNpc=0,frameMusic=0,twoNpc=0,combined=0;
    std::string d;
    U j,gen,ord,h,n,r,z,ch,ctrl,layout;
    P ms,prevMs=0;Live::Radio car,last;Frame f{};
    std::vector<NativeDialogue::Ticket*> opts;
    std::set<U> cues[4];
    std::set<std::string> assets[4];
    while(in>>ms>>j>>gen>>d>>ord>>h>>n>>r>>z>>ch>>f.sample>>f.total>>f.id.capacity>>f.head
         >>ctrl>>car.station>>car.track>>car.control>>car.ms>>layout){
        auto x=frame(d.c_str(),ord,h,n,r,z);
        x.ms=ms;x.channels=ch;x.sample=f.sample;x.total=f.total;x.id.capacity=f.id.capacity;
        x.head=f.head;x.id.clip=gen;opts.clear();
        live.trace.now=ms;
        if(ms!=prevMs){
            twoNpc+=frameNpc>1;combined+=frameNpc&&frameMusic;
            frameNpc=frameMusic=0;
            live.previous=last;prevMs=ms;last=car;
        }
        live.observe(j,x,layout==37,ctrl,car,opts);
        if(!opts.empty()){
            auto& v=opts.front()->line;
            assert(v.start<=v.position&&v.position<v.end);
            frameNpc+=v.kind==1;frameMusic+=v.kind>=2;
            cues[v.kind].insert(v.cue);assets[v.kind].insert(v.id);
        }
    }
    std::cout<<"concurrent frames npc/npc "<<twoNpc<<" npc/radio "<<combined<<std::endl;
    for(int k=0;k<4;++k)std::cout<<"replay kind "<<k<<" assets "<<assets[k].size()<<" cues "<<cues[k].size()<<std::endl;
}
int main(int argc,char** argv){
    Live live;assert(live.catalog.open("build/catalog.bin"));
    if(argc>1){replay(live,argc>2?argv[2]:"build/replay080.txt");return 0;}
    auto npc=frame("41444154010002ff6c06000060810100506107e07e76f9ffd04603800e0000366081010000140055",957,318735329,493671,48000,86016);
    auto police=frame("41444154010002ffa8070000b01301004b6f0080cf10fd9fb023012003000036b013010000010055",307,83184639,29641,32000,2048);
    auto radio=frame("41444154010002ff2a010000f8290000e0ce2680acc6fa9ff8f901e013000036f8290000001d0055",104,187868480,219133,48000,40960);
    std::vector<NativeDialogue::Ticket*> opts;
    for(auto f:{npc,police,radio}){
        Live::Radio r{101,201,18};live.previous=r;opts.clear();
        auto e=live.catalog.lookup(Live::key(f,false));assert(e);
        auto key=Live::key(f,false);key.extent++;assert(!live.catalog.lookup(key));
        f.sample=f.id.rate/5;f.total=f.sample;
        live.observe(5,f,false,18,r,opts);assert(opts.empty());
        f.ms+=40;f.sample+=1000;f.total+=1000;
        live.observe(5,f,false,18,r,opts);assert(opts.empty());
        f.ms+=40;f.sample+=1000;f.total+=1000;f.head=2000;
        live.observe(5,f,false,18,r,opts);assert(opts.size()==1);
        auto& line=opts.front()->line;
        std::cout<<line.id<<" "<<line.text<<std::endl;
        assert(line.kind==(f.id.ord==957?1:f.id.ord==307?0:2));
        if(line.kind==1){
            FakeUI::check(line);
            auto token=line.token;
            f.id.decoder=123;
            opts.clear();f.ms+=55;f.sample+=2400;f.total+=2400;f.head+=4800;
            live.observe(5,f,false,18,r,opts);
            assert(live.states[5].ticket.line.token==token);
            opts.clear();f.ms+=45;f.sample+=2160;f.total+=2160;f.head+=4320;
            live.observe(5,f,false,18,r,opts);
            assert(opts.size()==1&&opts[0]->line.token==token);
            f.id.clip=12345;f.ms+=40;opts.clear();live.observe(5,f,false,18,r,opts);
            assert(!live.states[5].ticket.line.token&&opts.empty());
        }
        cue080::Choice ignored;
        if(!line.kind)assert(!live.catalog.resolve(*e,line.end,ignored));
    }
    Frame f{};f.id.ord=1;f.id.stream=49522517;f.id.length=28911370;f.id.rate=48000;f.channels=2;
    f.ms=4995;f.sample=12687480;
    Live::Radio r{4086899508u,476030366,13,46000,301160};
    auto run=[&](U ctrl){
        opts.clear();live.observe(242,f,true,ctrl,r,opts);live.previous=r;
        f.ms+=40;f.sample+=1920;r.ms+=40;
    };
    run(12);run(12);assert(opts.empty());run(13);run(13);assert(opts.size()==1);
    assert(opts.front()->line.text.starts_with("♪ ")&&opts.front()->line.id=="1c5fa59e");
    ++r.track;run(13);assert(opts.empty());
    std::cout<<"PASS real keys, consumption, background exclusion, lyrics, native priority and visibility\n";
}
