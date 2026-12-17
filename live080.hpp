#pragma once
#include "dialogue080.hpp"
#include "level083.hpp"
namespace lc {
struct Live {
    using Ticket=NativeDialogue::Ticket;
    cue080::Catalog catalog;
    cue080::Trace trace;
    std::unique_ptr<NativeDialogue> ui;
    struct Source {
        level::Decision volume;
        P logged{};
        Frame prev{};
        const cue080::Entry* match{};
        Ticket ticket{};
        P advanced{},last{},mixed{},measuredToken{};
        bool identified{},silentRun{};
        U station{},control{};
    };
    std::map<U,Source> states;
    Meters meters{};
    level::Settings threshold;
    U hookStatus=99,measured{},suppressed{},unknown{};
    int levels[4]{-121,-121,-121,-121};
    void applyLevels(std::vector<Ticket*>& options){
        std::fill_n(levels,4,-121);
        measured=suppressed=unknown=0;
        for(auto t:options){
            t->quiet=false;
            if(t->done||!level::running||t->line.kind>3)continue;
            for(auto& [index,s]:states){
                if(&s.ticket!=t||index>=2048)continue;
                auto& c=t->line;
                auto b=level::watches[index].pull(level::identify(s.prev,c.kind),c.token,trace.now);
                auto& d=s.volume;
                bool newLine=d.token!=c.token,was=d.visible,known=d.known;
                bool allowed=d.allow(c.token,trace.now,b,threshold);
                t->quiet=!allowed;
                if(b.count){
                    ++measured;
                    levels[c.kind]=std::max(levels[c.kind],int(std::round(10*std::log10(std::max(1e-12f,b.power)))));
                }else ++unknown;
                if(!allowed)++suppressed;
                if(newLine||was!=allowed||known!=d.known||trace.now-s.logged>=500){
                    trace.event(!threshold.enabled?"level_off":!b.count?"level_unknown":
                        allowed?"level_pass":"level_low",c,b.bus,b.count?bits(b.power):NA);
                    s.logged=trace.now;
                }
                break;
            }
        }
    }
    P serial{},lastScan{},summary{},cost{},peak{};
    U scans{},reads{},hits{},progress{},lines{},failures{};
    bool initialized{},disabled{};
    P base{};
    struct Radio {
        U station{},track{},control=NA,ms=NA,duration{};
        Handle car{};
        U tuned{};
    } previous;
    static bool read(P addr,auto& v){
        SIZE_T n{};
        return addr>0xffff&&addr<0x800000000000ull-sizeof(v)&&
            ReadProcessMemory(GetCurrentProcess(),(void*)addr,&v,sizeof(v),&n)&&n==sizeof(v);
    }
    static Handle query(P hash,std::initializer_list<P> args={},U count=1){
        vise_native_ctx_v1 c{sizeof c,U(args.size())};
        std::copy(args.begin(),args.end(),c.args);
        if(host->invoke_native(host->ctx,hash,&c)!=VISE_OK||c.return_count<count)return {count==1?P(NA):0,0};
        return {c.returns[0],c.returns[1]};
    }
    static U one(P hash,std::initializer_list<P> args={}){return U(query(hash,args).a);}
    Radio carRadio(Handle player){
        auto car=query(0xe5d157829f6b52feull,{player.a,player.b,0},2);
        if(!car.a||one(0xd1f0e9882bd42914ull,{car.a,car.b})!=1||
            one(0x2d6c7d8a73506b74ull,{car.a,car.b,0})!=1||
            one(0x53342055dcf38688ull,{0})!=1)return {};
        U station=one(0x0329d4db2fc4c2d5ull);
        U tuned=one(0x54a9d57abe784094ull,{car.a,car.b});
        if(!station||station==NA||one(0x383462bd52ad0e50ull,{car.a,car.b})!=station||
            tuned==NA)return {};
        P mgr{},vt{},st{},asset{},again{};U name{};H ctrl{};B on{};
        if(!read(base+0xab5cdf8,mgr)||!read(mgr,vt)||vt!=base+0x61da110||
           !read(mgr+0xf60,st)||!read(mgr+0x1000,on)||on!=1||
           !read(st+0x360,asset)||!read(asset+8,name)||name!=station||
           !read(st+8,ctrl)||ctrl>204||!read(mgr+0xf60,again)||st!=again)return {};
        Radio r{station,one(0x82c12348be8ef532ull,{station}),ctrl};
        r.car=car;r.tuned=tuned;
        float t=std::bit_cast<float>(one(0x9f04fc8ddb7dc4caull,{station}));
        float d=std::bit_cast<float>(one(0xbd161dcea2827a85ull,{station}));
        if(t>=0&&t<d&&d<86400){r.ms=U(t*1000);r.duration=U(d*1000);}
        return r;
    }
    bool stem(P banks,P node,const Block<0x200>& n,Frame& f){
        auto& id=f.id;
        id.node=id.voice=node;id.bank=n.at<H>(0x68);id.ord=n.at<H>(0x6a);
        id.clip=n.at<P>(0x70);id.decoder=n.at<P>(0x60);
        id.length=n.at<U>(0xd8);id.rate=n.at<H>(0xbc);
        f.channels=n.at<H>(0x78);f.sample=n.at<U>(0xac);
        if(!id.clip||!id.decoder||id.bank>=32768||id.ord!=1||!id.rate||
           !id.length||f.sample>=id.length||!f.channels||f.channels>2)return false;
        Block<32> fmt;Block<24> refs;Block<16> header;U word{},index{};P resource{},clip{};
        P bank=banks+P(id.bank)*0x868+8;
        if(!read(id.clip,fmt)||fmt.at<B>(28)!=11||fmt.at<B>(29)!=f.channels||
           fmt.at<H>(8)!=id.rate||fmt.at<U>(0)!=id.length||
           !read(bank,id.resource)||!read(id.resource+0x30,refs)||!read(refs.at<P>(0),header)||
           header.at<U>(0)!=0x54414441||header.at<B>(6)!=0x25||header.at<U>(8)!=2||
           !read(refs.at<P>(16)+4,word)||!read(bank,resource)||resource!=id.resource||
           !read(node+0x70,clip)||clip!=id.clip||!read(node+0x68,index)||index!=n.at<U>(0x68))return false;
        id.stream=word&0x1fffffff;
        f.enabled=f.source=true;f.ms=trace.now;return true;
    }
    static cue080::Key key(const Frame& f,bool layered){
        auto& id=f.id;cue080::Key k{};
        if(!layered)memcpy(k.dir,id.dir.bytes.data(),40);
        k.ordinal=id.ord;k.stream=id.stream;k.samples=id.length;k.rate=id.rate;
        k.extent=layered?f.channels:id.size;k.layout=layered?37:2;
        return k;
    }
    static bool podcast(const Radio& r,const cue080::Entry& e,const Frame& f){
        // In the observed podcast player the car retains the last tuned FM
        // station. Require a matching live program, duration and clock instead.
        if(r.station!=0x48548c26||r.control!=153||e.kind!=2||!e.track||
           e.track!=r.track||r.ms==NA||!r.duration||!f.id.rate||!f.channels)return false;
        P expected=P(f.id.length)*1000/(P(f.id.rate)*f.channels);
        return expected<=P(r.duration)+2&&P(r.duration)<=expected+2;
    }
    void observe(U j,const Frame& f,bool layered,U control,const Radio& r,std::vector<Ticket*>& options){
        auto& s=states[j];auto& old=s.prev;
        bool reset=!s.last||f.id!=old.id||f.channels!=old.channels||f.sample<old.sample||
            f.ms-s.last>150||s.control!=control;
        if(reset&&s.last&&layered&&s.match&&s.match->track&&s.match->track==r.track&&
           s.match->key==key(f,true)&&s.station==r.station&&r.car==previous.car&&
           s.control==control&&s.advanced&&f.ms-s.advanced<=145&&previous.ms!=NA&&
           r.ms!=NA&&r.ms>previous.ms&&r.ms-previous.ms<=300){
            // A new decoder for the same stem keeps the original ticket.
            old=f;s.last=f.ms;reset=false;
        }
        if(reset){
            // A rotating decoder is not a new conversation. Only carry identity
            // across a gap when both native clocks and the resource agree.
            bool continued=!layered&&s.ticket.line.token&&f.ms>s.last&&f.ms-s.last<=600&&
                s.control==control&&f.id.node==old.id.node&&f.id.clip==old.id.clip&&
                f.id.resource==old.id.resource&&f.id.bank==old.id.bank&&key(f,false)==key(old,false)&&
                f.sample>=old.sample&&f.total>=old.total&&f.total-old.total==f.sample-old.sample&&
                f.sample-old.sample<=1024+(f.ms-s.last)*f.id.rate*2/1000;
            if(!continued||(s.silentRun&&f.ms-s.last>150))s={};
            else if(s.silentRun){
                // Do not re-issue the tail of an already displayed spoken line
                // after a verified no-output interval. A new cue gets a new ticket.
                s.ticket.done=true;
                s.silentRun=false;
                trace.event("output_return",s.ticket.line,j,f.sample);
            }else trace.event("same_instance",s.ticket.line,j,f.ms-s.last);
            s.match=catalog.lookup(key(f,layered));s.control=control;
        }
        auto e=s.match;
        bool moving=!reset&&f.sample>old.sample;
        if(moving&&!layered)moving=!strcmp(classify(&old,f),"read");
        old=f;s.last=f.ms;
        if(!e)return;
        ++hits;
        // ADAT stems count interleaved samples, including both stereo channels.
        U pos=U(P(f.sample)*1000/(P(f.id.rate)*(layered?f.channels:1)));
        if(e->kind>=2){
            if(!r.station||r.control!=control||(e->track&&r.track!=e->track)||
               (r.tuned&&r.tuned!=r.station&&!(layered&&podcast(r,*e,f)))){
                s.ticket={};s.advanced=0;return;
            }
            if(s.station!=r.station||previous.car!=r.car||previous.track!=r.track){
                s.ticket={};s.advanced=0;moving=false;
            }
            s.station=r.station;
            if(e->kind==3||(e->kind==2&&e->track&&layered)){
                if(r.ms==NA||previous.ms==NA||!e->track)return;
                if(r.ms<previous.ms||r.ms-previous.ms>1200){s.advanced=0;s.ticket={};return;}
                moving=moving&&r.ms>previous.ms;
                pos=r.ms;
            }
        }
        if(moving){s.advanced=f.ms;++progress;}
        if(!s.advanced||f.ms-s.advanced>110){
            if(ui&&mayHold(s,r,f.ms)&&ui->presenting(s.ticket.line.token)&&
               pos>=s.ticket.line.start&&pos<s.ticket.line.end){
                s.ticket.line.position=pos;options.push_back(&s.ticket);
                trace.event("progress_gap",s.ticket.line,j,f.ms-s.advanced);
            }
            return;
        }
        if(!s.identified){
            cue080::Choice id;
            id.kind=e->kind;id.cue=e->first;id.position=pos;
            id.station=s.station;id.track=e->track;
            trace.event("playing",id,j,e->count);s.identified=true;
        }
        cue080::Choice c;
        if(!catalog.resolve(*e,pos,c))return;
        if(e->kind>=2){c.station=r.station;c.track=r.track;}
        auto& t=s.ticket;
        if(!t.line.token||t.line.cue!=c.cue){
            t={};c.token=++serial;trace.event("candidate",c);++lines;
        }else c.token=t.line.token;
        t.line=std::move(c);options.push_back(&t);
    }
    // Bridge an inconclusive read for an existing line only. This cannot create
    // a candidate, extend a deadline, or overrule pause, seek, reuse or stop.
    static bool mayHold(const Source& s,const Radio& r,P now){
        auto& t=s.ticket;
        return t.line.token&&!t.done&&t.deadline>now&&s.advanced&&now-s.advanced<=145&&
            (t.line.kind<2||(r.station&&r.station==t.line.station&&r.track==t.line.track&&r.control==s.control));
    }
    void retry(U j,const Block<0x200>& n,const Radio& r,std::vector<Ticket*>& options){
        auto it=states.find(j);if(it==states.end())return;
        auto& s=it->second;auto& t=s.ticket;
        if(!mayHold(s,r,trace.now)||!ui->presenting(t.line.token))return;
        auto& id=s.prev.id;
        if(n.at<P>(0x60)!=id.decoder||n.at<P>(0x70)!=id.clip||n.at<H>(0x68)!=id.bank||
           n.at<H>(0x6a)!=id.ord||n.at<H>(0x34)!=s.control||(n.at<B>(0x38)&3)==3||
           n.at<U>(0xac)<s.prev.sample||n.at<U>(0xac)>=id.length)return;
        if(t.line.kind<2&&n.at<U>(0xc0)!=1)return;
        t.line.position=std::max(t.line.position,U(t.line.end-(t.deadline-trace.now)));
        options.push_back(&t);
        trace.event("read_gap",t.line,j,trace.now-s.advanced);
    }
    // Keep an already verified program across a short decoder hand-off only.
    // Never start a track from the station clock or advance it with wall time.
    void retainProgram(const Radio& r,std::vector<Ticket*>& options){
        if(!r.station||!r.track||r.ms==NA||previous.ms==NA||r.ms<=previous.ms||
           r.ms-previous.ms>300||r.track!=previous.track||r.station!=previous.station||
           r.control!=previous.control||r.car!=previous.car)return;
        for(auto& [j,s]:states){
            auto& t=s.ticket;
            if(!s.match||s.match->kind<2||s.match->track!=r.track||!mayHold(s,r,trace.now)||
               !ui->presenting(t.line.token)||r.ms<t.line.start||r.ms>=t.line.end||
               (r.tuned&&r.tuned!=r.station&&!podcast(r,*s.match,s.prev)))continue;
            if(std::any_of(options.begin(),options.end(),[&](auto p){
                return p==&t||p->line.id==t.line.id;
            }))continue;
            t.line.position=r.ms;
            trace.event("program_clock",t.line,j,trace.now-s.advanced);
            options.push_back(&t);
        }
    }
    // A type-0 node with no output buffer can keep counting samples.
    // Follow that identity for deduplication only. Never submit from this path.
    bool noteSilent(U j,const Block<0x200>& n,bool confirmed){
        auto it=states.find(j);
        if(it==states.end())return false;
        auto& s=it->second;
        auto& t=s.ticket;
        const auto& id=s.prev.id;
        U sample=n.at<U>(0xac);
        P total=n.at<P>(0x40);
        if(!t.line.token||t.done||t.line.kind>=2||t.deadline<=trace.now||
           (!s.silentRun&&!confirmed)||!s.prev.source||n.at<H>(8)!=0xffff||
           n.at<P>(0x60)||n.at<P>(0x70)!=id.clip||n.at<H>(0x68)!=id.bank||
           n.at<H>(0x6a)!=id.ord||n.at<H>(0x34)!=s.control||n.at<H>(0xbc)!=id.rate||
           n.at<U>(0xd8)!=id.length||n.at<U>(0xc0)!=1||(n.at<B>(0x38)&3)==3||
           trace.now<=s.last||trace.now-s.last>150||sample<=s.prev.sample||sample>=id.length||
           total<s.prev.total||total-s.prev.total!=sample-s.prev.sample||
           sample-s.prev.sample>1024+(trace.now-s.last)*id.rate*2/1000)return false;
        if(!s.silentRun)trace.event("output_detached",t.line,j,sample);
        s.silentRun=true;
        s.advanced=0;
        s.last=s.prev.ms=trace.now;
        s.prev.sample=sample;s.prev.total=total;
        s.prev.id.decoder=0;s.prev.initial=true;
        return true;
    }
    void scan(const Radio& r,std::vector<Ticket*>& options){
        Pool pool{};Block<256> bits;Block<2048> types;P banks{};
        auto reader=[](P addr,auto& v){return read(addr,v);};
        if(!read(base+0x9af29f8,pool)||!pool.base||!pool.count||pool.count>2048||
           pool.stride<512||pool.stride>65536||!read(base+0x9aeb630,bits)||
           !read(base+0x9aeb630+0xaa8,types)||!read(base+0xa9246e8,banks)||!banks){++failures;return;}
        Mix mix;bool sampled=false;
        for(U j=0;j<pool.count;++j){
            if(!(bits.bytes[j/8]&(1u<<(j%8)))||types.bytes[j]!=0)continue;
            P node=pool.base+P(j)*pool.stride;Block<0x200> n;
            if(!read(node,n)||n.at<P>(0)!=base+0x65f4e20)continue;
            if(!n.at<P>(0x60)){
                auto it=states.find(j);
                if(it!=states.end()&&it->second.prev.id.node==node&&n.at<H>(8)==0xffff){
                    auto token=it->second.ticket.line.token;
                    Block<0xe0> again;
                    if(token&&it->second.ticket.line.kind<2&&read(node,again)&&again.at<P>(0)==n.at<P>(0)&&
                       again.at<H>(8)==0xffff&&!again.at<P>(0x60)&&
                       again.at<P>(0x70)==n.at<P>(0x70)&&again.at<U>(0x68)==n.at<U>(0x68)&&
                       again.at<P>(0x40)==n.at<P>(0x40)&&again.at<U>(0xac)==n.at<U>(0xac))
                        noteSilent(j,n,ui&&ui->confirmed(token));
                }
                continue;
            }
            U ctrl=n.at<H>(0x34);Frame f{};
            bool layered=r.station&&r.control==ctrl&&stem(banks,node,n,f);
            if(!layered){
                f={};
                if(n.at<H>(0x78)!=1||!standalone(base,banks,node,trace.now,n,reader,f)){
                    retry(j,n,r,options);continue;
                }
                if(!ready(f))continue;
            }
            auto link=route(base,node,reader);
            if(link.paused<0){retry(j,n,r,options);continue;}
            if(link.paused||link.control!=ctrl){
                if(auto it=states.find(j);it!=states.end())it->second.advanced=0;
                continue;
            }
            auto before=options.size();
            ++reads;observe(j,f,layered,ctrl,r,options);
            if(options.size()!=before&&options.back()->line.kind==0){
                auto& state=states[j];
                auto& line=options.back()->line;
                if(trace.now-state.mixed>=40||state.measuredToken!=line.token){
                    state.mixed=trace.now;state.measuredToken=line.token;
                    if(!sampled)sampled=mix.begin(base,reader);
                    if(!sampled){trace.event("route_unknown",line,j);continue;}
                    auto sends=mix.sample(f,line.token,meters,reader);
                    if(sends.empty())trace.event("route_unknown",line,j);
                    for(auto& a:sends){
                        trace.event(a.blocked?"route_blocked":"route_gain",line,a.hash,std::bit_cast<U>(a.target));
                        if(a.phaseClosed)trace.event(a.idle?"bus_idle":"bus_closed",line,a.hash,mix.tick);
                        if(a.source.rms>=0)trace.event("input_rms",line,a.input,std::bit_cast<U>(a.source.rms));
                    }
                }
            }
        }
    }
    void tick(const fs::path& root,P image,P now){
        if(disabled||now-lastScan<20)return;
        P began=us();lastScan=trace.now=now;
        if(!initialized){
            initialized=true;base=image;
            trace.open(root/L"leonida-diagnostics",now);
            if(!catalog.open(root/L"plugins/LeonidaCue/catalog.bin")){
                disabled=true;trace.event("catalog_error");return;
            }
            ui=std::make_unique<NativeDialogue>(host);trace.event("ready");
#ifndef LC_TEST
            hookStatus=level::start(image);
            trace.event("level_init",{},hookStatus,U(-threshold.db));
#endif
        }
        std::vector<Ticket*> options;
        Radio radio{};
        if(one(0x6f9a64f38e2b40a7ull)==0&&one(0xe140157f368c1995ull)!=1){
            auto player=query(0x6471f11ff69d8a77ull,{},2);
            if(player.a&&one(0xd1f0e9882bd42914ull,{player.a,player.b})==1){
                radio=carRadio(player);scan(radio,options);retainProgram(radio,options);
            }
        }
        if(radio.station!=previous.station||radio.track!=previous.track){
            cue080::Choice c;c.track=radio.track;c.station=radio.station;
            trace.event("station",c,radio.control,radio.ms);
        }
        previous=radio;
        for(auto it=states.begin();it!=states.end();)
            if(now-it->second.last>600)it=states.erase(it);else ++it;
        applyLevels(options);
        ui->tick(options,trace);
        P elapsed=us()-began;peak=std::max(peak,elapsed);cost+=elapsed;++scans;
        if(now-summary>=5000){
            trace.event("scans_us",{},scans,cost);trace.event("peak_us",{},failures,peak);
            trace.event("sources_matched",{},reads,hits);trace.event("advances_lines",{},progress,lines);
            scans=reads=hits=progress=lines=failures=0;peak=cost=0;summary=now;
        }
    }
};
}
