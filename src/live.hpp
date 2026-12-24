#pragma once
#include "capture_io.hpp"
#include "host.hpp"
#include "dialogue.hpp"
#include "brief.hpp"
#include "level.hpp"
#include "ped_position.hpp"
#include <bit>
namespace lc {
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
struct Live {
    using Ticket=NativeDialogue::Ticket;
    cue::Catalog catalog;
    cue::Trace trace;
    BriefProbe brief;
    std::unique_ptr<NativeDialogue> ui;
    struct Radio {
        U station{},track{},control=NA,ms=NA,duration{};
    };
    struct Source {
        Radio clock{};
        P monitor{},polled{},meterLog{};
        P rangeAt{},partyAt{},partyToken{};
        P groupId{},groupVerified{};
        U groupSlot=NA,groupDistance=NA,groupMember=NA;
        bool distant{},soloKnown{};
        U personal=NA;
        P pedToken{},pedAt{},soloToken{},soloLog{};
        double pedPower{};
        void meterPed(P now,const level::Batch& b){
            if(!b.count||b.power<0||!std::isfinite(b.power))return;
            P t=b.last?std::min(now,b.last):now;
            if(pedToken!=ticket.line.token||!pedAt||t<pedAt||t-pedAt>120)pedPower=b.power;
            else pedPower+=(b.power-pedPower)*(1.-std::exp(-double(t-pedAt)/200.));
            pedAt=t;pedToken=ticket.line.token;
        }
        spatial::Range range{};
        U rangeStation{},rangeControl=NA;
        bool farther{},deferred{};
        P broadcastAt{};
        float broadcastPower=-1,displayPower=-1;
        void meterBroadcast(P now,float power){
            if(!std::isfinite(power)||power<0)return;
            if(!broadcastAt||now-broadcastAt>120)broadcastPower=power;
            else broadcastPower+=(power-broadcastPower)*(1.f-std::exp(-float(now-broadcastAt)/200.f));
            broadcastAt=now;
        }
        U rejection{};
        U gapStage=NA,scannerSeen{};
        level::Decision volume;
        // Admission belongs to one continuous broadcast. Display tickets,
        // native handles and deadlines always belong to individual cues.
        P run{},gateAt{},lineToken{},admitted{},bridgeAt{};
        // Only bridge a delayed callback within one already painted broadcast
        // cue. A shared title, a wall clock or an active station alone cannot
        // identify an uninterrupted playback.
        bool continuousCue(const Frame& f,const Radio& r,U ctrl,const cue::Entry* entry)const{
            const auto& c=ticket.line;
            if(!entry||entry!=match||entry->kind<2||!entry->track||ctrl!=control||
               !station||station!=r.station||r.control!=ctrl||clock.track!=r.track||
               r.track!=entry->track||clock.ms==NA||r.ms==NA||r.ms<=clock.ms||
               !c.token||c.token!=admitted||c.token!=lineToken||!volume.visible||
               ticket.done||ticket.quiet||ticket.deadline<=f.ms||!advanced||
               r.ms<c.start||r.ms>=c.displayEnd()||!last||gateAt!=last||f.ms<=last||
               f.id.node!=prev.id.node||f.channels!=prev.channels||f.sample<=prev.sample)return false;
            P elapsed=f.ms-last,delta=r.ms-clock.ms;
            return elapsed>120&&elapsed<=400&&delta+40>=elapsed&&delta<=elapsed+40;
        }
        U tuned{},trackId{},sound{},revision{};
        const cue::Entry* program{};
        P binding(P now,P& counter,const level::Settings& limit){
            if(!run||program!=match||tuned!=station||trackId!=clock.track||
               sound!=control||now-gateAt>120||revision!=limit.revision){
                run=(P(1)<<63)|++counter;
                volume={};admitted=0;broadcastAt=0;
                program=match;tuned=station;trackId=clock.track;
                sound=control;revision=limit.revision;
            }
            gateAt=now;
            return run;
        }
        bool accept(P cue,P now,const level::Batch& b,const level::Settings& limit,bool lead){
            if(!lead&&lineToken!=cue)volume={};
            bool on=volume.allow(run,now,b,limit,true);
            if(!cue){
                // Continue ageing the previous leader through a text gap.
                // An interlude alone cannot open the gate for the first line.
                if(!lead||!admitted){volume.visible=false;volume.forget();}
                if(!on)admitted=0;
                return false;
            }
            if(!on){admitted=0;return false;}
            if(limit.enabled&&admitted!=cue&&(!b.count||!(b.power>0)||
               !std::isfinite(b.power)||(b.unknown&&volume.db<limit.effective())))return false;
            admitted=cue;
            return true;
        }
        P logged{};
        Frame prev{};
        const cue::Entry* match{};
        Ticket ticket{};
        P advanced{},last{},mixed{},measuredToken{};
        bool identified{},silentRun{};
        U station{},control{};
    };
    std::map<U,Source> states;
    Meters meters{};
    // Police, pedestrians, radio programmes, lyrics. Reset and startup agree.
    static constexpr std::array<level::Settings,4> defaults{{
        {level::initial}, {-37}, {level::initial}, {-40}
    }};
    std::array<level::Settings,4> thresholds=defaults;
    std::filesystem::path levelsPath;
    void configureLevels(const std::filesystem::path& file){
        levelsPath=file;thresholds=defaults;
        static const wchar_t* db[]={L"PoliceDb",L"NpcDb",L"RadioDb",L"MusicDb"};
        static const wchar_t* enabled[]={L"PoliceEnabled",L"NpcEnabled",L"RadioEnabled",L"MusicEnabled"};
        for(unsigned i=0;i<4;++i){
            int value=GetPrivateProfileIntW(L"Levels",db[i],thresholds[i].db,file.c_str());
            if(value>=-90&&value<=0)thresholds[i].db=value;
            int on=GetPrivateProfileIntW(L"Levels",enabled[i],thresholds[i].enabled?1:0,file.c_str());
            thresholds[i].enabled=on!=0;
            ++thresholds[i].revision;
        }
    }
    bool saveLevels()const{
        if(levelsPath.empty())return true;
        static const wchar_t* db[]={L"PoliceDb",L"NpcDb",L"RadioDb",L"MusicDb"};
        static const wchar_t* enabled[]={L"PoliceEnabled",L"NpcEnabled",L"RadioEnabled",L"MusicEnabled"};
        std::wstring text=L"[Levels]\r\n";
        for(unsigned i=0;i<4;++i){
            text+=db[i];text+=L"="+std::to_wstring(thresholds[i].db)+L"\r\n";
            text+=enabled[i];text+=thresholds[i].enabled?L"=1\r\n":L"=0\r\n";
        }
        return CaptionDisplay::writeConfig(levelsPath,text);
    }
    U selected{};
    static int db(float power){
        return int(std::round(10*std::log10(std::max(1e-12f,power))));
    }
    void recordMeter(Source& s,U kind,const level::Batch& b){
        if(!b.count){++unknown;return;}
        ++measured;
        if(kind<2){
            levels[kind]=std::max(levels[kind],db(b.power));
            return;
        }
        // The panel still needs a reading when everything is below threshold.
        levels[kind]=std::max(levels[kind],db(b.power));
        s.meterBroadcast(trace.now,b.power);
        s.displayPower=b.power;
    }
    // Keep both groups independent. A gap in the leading song does not
    // authorize lyrics from a background station. No new UI ticket here.
    std::array<U,2> leaders{NA,NA};
    // Decoder indices can rotate or be reused. Songs have a native track;
    // a radio clip is identified by its catalog timeline, not just a station.
    struct Content {
        U station{},track{},first{};
        bool operator==(const Content&)const=default;
        static Content of(const Source& s){
            if(!s.station||!s.match)return {};
            auto& e=*s.match;
            return {s.station,e.track,e.kind==3&&e.track?0:e.first};
        }
    };
    struct Focus {
        Content current{},pending{};
        P last{},since{},poll{};
        bool challenge(Content next,P now){
            if(next!=pending||now-poll>150){pending=next;since=now;}
            poll=now;
            return now-since>=400;
        }
    };
    std::array<Focus,2> focus{};
    // Centimetres. The F11 setting is a near-field base. A change of range
    // must not reset the broadcast binding, user revision or release timer.
    static level::Settings distanceLimit(level::Settings base,U cm){
        base.distanceDb=0;
        if(!base.enabled||cm==NA)return base;
        // Evaluate at the latest measured distance for every gate decision.
        // No metre buckets or switch point. The slope reaches 1 dB/m at
        // ~10.71 m, then keeps increasing up to the normal 0 dBFS ceiling.
        const double m=double(cm)*0.01;
        const double squared=(m/10.)*(m/10.);
        base.distanceDb=float(1.35*(.25*m+squared*squared));
        return base;
    }
    U receiverCm(const Source& s)const{
        const auto& r=s.range;
        if(!s.rangeAt||trace.now<s.rangeAt||trace.now-s.rangeAt>150||!s.station||
           s.rangeStation!=s.station||s.rangeControl!=s.control||r.expired(trace.now)||
           r.missing||!r.positive)return NA;
        // For a shared station only tighten as far as the closest active
        // receiver permits. Ranking still requires an unambiguous receiver.
        return r.distance;
    }
    U gateCm(U index,const Source& s,U kind)const{
        if(kind==2||kind==3)return receiverCm(s);
        if(kind!=1)return NA;
        if(grouped(s))return s.groupDistance;
        const char* method=nullptr;
        return individual(index,s,method);
    }
    bool competing(const Source& s)const{
        if(!s.match||s.match->kind<2||s.match->kind>3||!s.advanced||trace.now-s.advanced>145||
           (s.monitor!=trace.now&&s.polled!=trace.now)||!s.broadcastAt||trace.now-s.broadcastAt>120)return false;
        if(s.polled==trace.now)return !s.ticket.quiet&&!s.ticket.done;
        // Allow a foreground instrumental break to hold its lane, but never
        // let a sub-threshold background broadcast take priority by proximity.
        auto limit=distanceLimit(thresholds[s.match->kind],receiverCm(s));
        return !limit.enabled||(s.admitted&&s.volume.visible)||s.broadcastPower>=std::pow(10.f,limit.effective()/10.f);
    }
    void chooseBroadcast(std::vector<Ticket*>& options){
        std::array<U,2> loud{NA,NA},nearby{NA,NA};
        U nearest[2]={NA,NA},count[2]{};
        bool complete[2]={true,true};
        auto stronger=[&](U j,U old,U k){
            if(old==NA)return true;
            float a=states.at(j).broadcastPower,b=states.at(old).broadcastPower;
            return a>b||(a==b&&j==leaders[k]);
        };
        for(auto& [j,s]:states){
            s.farther=s.deferred=false;
            if(!competing(s))continue;
            U k=s.match->kind-2;
            ++count[k];
            if(stronger(j,loud[k],k))loud[k]=j;
            auto& r=s.range;
            if(receiverCm(s)==NA||r.positive!=1){
                complete[k]=false;continue;
            }
            if(r.distance<nearest[k]||(r.distance==nearest[k]&&stronger(j,nearby[k],k))){
                nearest[k]=r.distance;nearby[k]=j;
            }
        }
        std::array<U,2> best=loud;
        for(U k=0;k<2;k++)if(complete[k]&&count[k]>1)best[k]=nearby[k];
        bool held[2]{},reserved[2]{},changed[2]{};
        for(U k=0;k<2;++k){
            auto& f=focus[k];
            U owner=NA;
            if(f.current.station)for(auto& [j,s]:states){
                if(!s.match||s.match->kind!=k+2||Content::of(s)!=f.current||!competing(s))continue;
                if(j==leaders[k]){owner=j;break;}
                if(stronger(j,owner,k))owner=j;
            }
            if(owner!=NA){
                f.last=trace.now;
                if(owner==best[k]){f.pending={};continue;}
                // A real change of proximity can displace a continuing
                // programme. Use the existing distance curve and 3 dB onset
                // margin; never switch just because the other meter peaked.
                const auto& old=states.at(owner);
                const auto& next=states.at(best[k]);
                auto penalty=[](U cm){return distanceLimit(level::Settings{},cm).distanceDb;};
                bool closer=complete[k]&&penalty(old.range.distance)-penalty(nearest[k])>=3.f;
                if(!closer)f.pending={};
                if(!closer||!f.challenge(Content::of(next),trace.now)){
                    held[k]=true;best[k]=owner;
                    continue;
                }
                trace.event("closer_content",next.ticket.line,best[k],owner);
            }else if(auto it=states.find(leaders[k]);it!=states.end()&&f.current.station){
                const auto& s=it->second;
                f.pending={};
                // Protect a short read gap, or a weak advancing line still
                // under notification grace. This cannot issue a new ticket.
                if(s.match&&s.match->kind==k+2&&Content::of(s)==f.current&&
                   s.advanced&&trace.now-s.advanced<=145){
                    const bool weak=s.polled==trace.now&&s.ticket.noticeAdvancing&&
                        !s.ticket.noticeGap&&s.ticket.deadline>trace.now;
                    const bool missing=!s.broadcastAt||trace.now-s.broadcastAt>120||
                        (s.polled==trace.now&&s.ticket.noticeGap);
                    if((weak&&trace.now-f.last<400)||(missing&&trace.now-f.last<150)){
                        reserved[k]=held[k]=true;best[k]=leaders[k];
                        continue;
                    }
                }
            }
            f={};
            if(best[k]!=NA){
                f.current=Content::of(states.at(best[k]));
                changed[k]=f.current.station!=0;
                f.last=trace.now;
            }
        }
        // Keep the historical range_lead metric as a loudness-only baseline.
        for(auto& [j,s]:states){
            if(!s.match||s.match->kind<2||s.match->kind>3)continue;
            U k=s.match->kind-2;
            s.deferred=held[k]&&best[k]!=j;
            s.farther=complete[k]&&count[k]>1&&competing(s)&&s.range.distance>nearest[k];
            if(!s.rangeAt||s.rangeAt!=trace.now||!trace.f)continue;
            auto c=s.ticket.line;
            c.kind=s.match->kind;c.station=s.station;c.track=s.match->track;
            if(s.polled!=trace.now||s.ticket.quiet||s.ticket.done)c.token=0;
            auto& r=s.range;
            P detail=(P(r.total)<<16)|(P(r.missing)<<8)|r.positive;
            trace.event(loud[k]==j?"range_lead":"range_other",c,j,(detail<<32)|r.distance);
            if(count[k]>1&&competing(s))trace.event("range_reason",c,j,r.reason);
            if(best[k]==j&&best[k]==nearby[k]&&complete[k]&&count[k]>1)
                trace.event("distance_pick",c,j,loud[k]);
        }
        Ticket* winner[2]{};
        for(U k=0;k<2;k++){
            if(best[k]!=NA){
                auto& s=states.at(best[k]);
                winner[k]=&s.ticket;
                if(!reserved[k])levels[k+2]=s.broadcastAt==trace.now?db(s.displayPower):-121;
                if(best[k]!=leaders[k]||changed[k]){
                    cue::Choice id;id.kind=k+2;id.track=s.match->track;id.station=s.station;
                    trace.event(k?"music_lead":"radio_lead",id,best[k],bits(s.broadcastPower));
                }
            }
            leaders[k]=best[k];
        }
        for(auto t:options){
            if(t->line.kind<2||t->line.kind>3||t->done||t->quiet)continue;
            bool farther=false,deferred=false;
            for(auto& [index,source]:states)if(&source.ticket==t){farther=source.farther;deferred=source.deferred;break;}
            auto& lead=winner[t->line.kind-2];
            if(!lead)lead=t; // Meter bypass still limits each group to one.
            if(t!=lead){
                t->noticeGap=true;
                t->quiet=true;++suppressed;
                if(!t->secondary||t->farther!=farther||t->deferred!=deferred)
                    trace.event(deferred?"content_held":farther?"not_nearest":"not_loudest",t->line);
                t->deferred=deferred;
                t->farther=farther;
                t->secondary=true;
            }else t->secondary=false;
        }
    }
    bool positionAttempted{};
    U hookStatus=99,measured{},suppressed{},unknown{};
    int levels[4]{-121,-121,-121,-121};
    struct GroupLog {Source* source;U index;spatial::Result result;};
    void reportGroup(const GroupLog& g){
        const auto& result=g.result;
        auto& t=g.source->ticket;
        P key=0;
        if(result.slot<16)key=((roster[result.slot].id&0x3fff)<<18)|
            (P(!t.quiet)<<17)|(result.person&0x1ffff);
        trace.event(result.status,t.line,g.index,(key<<32)|result.distance);
    }
    void applyLevels(std::vector<Ticket*>& options,Handle player={}){
        std::vector<GroupLog> groupLogs;
        if(player.a)observeSpatial(player,options,&groupLogs);
        std::fill_n(levels,4,-121);
        measured=suppressed=unknown=0;
        for(auto t:options){
            t->quiet=false;t->noticeGap=false;t->noticeAdvancing=false;
            if(t->done||!level::running||t->line.kind>3)continue;
            for(auto& [index,s]:states){
                if(&s.ticket!=t||index>=2048)continue;
                auto& c=t->line;
                s.polled=trace.now;
                U cm=player.a?gateCm(index,s,c.kind):NA;
                auto threshold=distanceLimit(thresholds[c.kind],cm);
                const bool settingChanged=s.run&&s.revision!=threshold.revision;
                P binding=c.kind>=2?s.binding(trace.now,meterSerial,threshold):c.token;
                auto b=level::watches[index].pull(level::identify(s.prev,c.kind),binding,trace.now,threshold.db);
                auto& d=s.volume;
                bool newLine=s.lineToken!=c.token,was=d.visible,known=d.known;
                bool allowed=c.kind>=2?s.accept(c.token,trace.now,b,threshold,leaders[c.kind-2]==index)
                                      :d.allow(c.token,trace.now,b,threshold,c.kind==1&&threshold.effective()>thresholds[1].db);
                if(c.kind>=2&&s.bridgeAt&&s.bridgeAt==trace.now&&!newLine&&!allowed&&
                   !b.count&&b.progress==2&&t->deadline>trace.now){
                    // Binding reset means no measurement this tick. A real
                    // mute, a competing winner or a second miss still wins.
                    allowed=true;
                    trace.event("hud_meter_bridge",c,index,trace.now-previousScan);
                }
                if(!c.kind&&!t->deadline&&allowed)
                    t->scannerRoute=(b.front.in>0&&b.front.out>0)||(b.spatial.in>0&&b.spatial.out>0);
                if(newLine&&allowed&&c.kind>=2&&threshold.enabled&&d.db<threshold.effective())
                    trace.event("program_continue",c,index,bits(b.power));
                s.lineToken=c.token;
                if(trace.tap){
                    if(c.kind)trace.tap->push("gate_range_mdb",c,cm,U(std::lround(-1000*threshold.effective())),b.peakAt);
                    trace.tap->push(allowed?"gate_pass":"gate_wait",c,U(std::lround(-threshold.effective())),b.count?bits(b.power):NA,b.peakAt);
                    auto path=[&](const level::PathPeak& v,const char* upstream,const char* downstream){
                        if(v.out<0)return;
                        trace.tap->push(upstream,c,v.tick,bits(v.in),v.at);
                        trace.tap->push(downstream,c,v.tick,bits(v.out),v.at);
                    };
                    path(b.spatial,"pos_lane","pos_mix");
                    path(b.filtered,"pos_raw","pos_sum");
                    path(b.sharedLow,"shared_raw","shared_low");
                    path(b.weakReturn,"fallback_raw","fallback_low");
                    path(b.room,"room_lane","room_send");
                    path(b.front,"fe_lane","fe_bed");
                    if(b.scannerOut>=0)trace.tap->push("police_mix",c,b.bus,bits(b.scannerOut));
                }
                t->quiet=!allowed;
                t->noticeGap=!b.count;
                t->noticeAdvancing=c.kind>=2&&!allowed&&!settingChanged&&s.advanced==trace.now&&
                    (b.count?(b.power>0&&std::isfinite(b.power)):b.progress==2);
                recordMeter(s,c.kind,b);
                if(c.kind==1)s.meterPed(trace.now,b);
                if(!allowed)++suppressed;
                // First pull arms the binding. Preserve the first real gap
                // even for a cue shorter than the 500 ms summary interval.
                if(c.kind>=2&&!b.count&&(newLine||s.gapStage!=b.progress||trace.now-s.logged>=500))
                    trace.event("meter_gap",c,b.progress,b.target);
                s.gapStage=b.count?NA:b.progress;
                if(newLine)s.scannerSeen=0;
                U routes=b.spatialFallback|(b.spatialCount?1u:0u)|(b.sharedLow.out>=0?512u:0u);
                bool firstRoute=c.kind==0&&(routes&~s.scannerSeen);
                s.scannerSeen|=routes;
                if(newLine||firstRoute||was!=allowed||known!=d.known||trace.now-s.logged>=500){
                    if(c.kind)trace.event("distance_mdb",c,cm,U(std::lround(-1000*threshold.effective())));
                    trace.event(!threshold.enabled?"level_off":!b.count?"level_unknown":
                        allowed?"level_pass":"level_low",c,b.bus,b.count?bits(b.power):NA);
                    if(c.kind>=2&&b.count)
                        trace.event(c.kind==3?"music_receiver":"radio_receiver",c,b.bus,bits(b.power));
                    if(c.kind>=2&&b.viaDynamic)
                        trace.event("dyn_receiver",c,b.bus,bits(b.power));
                    if(c.kind==0&&b.spatialCount){
                        trace.event("pos_direct",c,b.filtered.tick,bits(b.filtered.out));
                        trace.event("pos_input",c,b.spatialReaders,bits(b.filtered.in));
                    }
                    if(c.kind==0&&b.sharedLow.out>=0)
                        trace.event("pos_shared_low",c,b.sharedLow.tick,bits(b.sharedLow.out));
                    if(c.kind==0&&b.weakReturn.out>=0)
                        trace.event("pos_weak_return",c,b.weakReturn.tick,bits(b.weakReturn.out));
                    if(c.kind==0&&b.spatialFallback)
                        trace.event("pos_fallback",c,b.spatialFallback,b.spatialCount);
                    if(c.kind==0&&b.scannerPos>=0)
                        trace.event("scanner_pos_mix",c,b.spatial.bus,bits(b.scannerPos));
                    if(c.kind==0&&b.scannerOut>=0)
                        trace.event("scanner_pair",c,bits(b.scannerIn),bits(b.scannerOut));
                    s.logged=trace.now;
                }
                break;
            }
        }
        programs=0;
        for(auto& [j,s]:states){
            if(s.monitor!=trace.now||!s.match||s.match->kind<2)continue;
            ++programs;
            if(!level::running||j>=2048||s.polled==trace.now)continue;
            U kind=s.match->kind;
            auto limit=distanceLimit(thresholds[kind],player.a?receiverCm(s):NA);
            auto binding=s.binding(trace.now,meterSerial,limit);
            auto b=level::watches[j].pull(level::identify(s.prev,kind),binding,trace.now);
            s.accept(0,trace.now,b,limit,leaders[kind-2]==j);
            recordMeter(s,kind,b);
            if(!s.meterLog||trace.now-s.meterLog>=1000){
                cue::Choice id;id.kind=kind;id.station=s.station;id.track=s.match->track;
                id.cue=s.match->first;
                trace.event(b.count?"program_meter":"program_no_send",id,j,b.count?bits(b.power):NA);
                if(!b.count)trace.event("program_gap",id,b.progress,b.target);
                s.meterLog=trace.now;
            }
        }
        if(player.a){
            for(auto& g:groupLogs)reportGroup(g);
            chooseParty(options);
        }else{pedVote={};listenerAt=0;}
        chooseBroadcast(options);
    }
    U programs{};
    P meterSerial{},serial{},lastScan{},previousScan{},summary{},cost{},peak{};
    U scans{},reads{},hits{},progress{},lines{},failures{};
    bool initialized{},disabled{};
    P base{};
    static bool readBytes(P addr,void* out,size_t size){
        SIZE_T n{};
        return addr>0xffff&&addr<0x800000000000ull-size&&
            ReadProcessMemory(GetCurrentProcess(),(void*)addr,out,size,&n)&&n==size;
    }
    static bool read(P addr,auto& v){return readBytes(addr,&v,sizeof(v));}
    // Share the first header read only among adjacent active sources on
    // one page. All identity, progress and route rechecks still read live.
    struct NodeWindow {
        B bytes[4096];
        U first{},end{};
        bool get(const Pool& pool,const Block<256>& bits,const Block<2048>& types,
                 U j,Block<0x200>& node,auto reader){
            if(j<first||j>=end){
                P address=pool.base+P(j)*pool.stride;
                first=j;end=j+1;
                size_t span=sizeof node;
                const size_t remaining=sizeof bytes-(address%sizeof bytes);
                while(end<pool.count&&end-j<4&&span+pool.stride<=remaining&&
                      (bits.bytes[end/8]&(1u<<(end%8)))&&types.bytes[end]==0){
                    ++end;span+=pool.stride;
                }
                if(end==j+1||!reader(address,bytes,span)){
                    first=end=j+1;
                    return reader(address,&node,sizeof node);
                }
            }
            std::memcpy(&node,bytes+(j-first)*pool.stride,sizeof node);
            return true;
        }
    };
    static Handle query(P hash,std::initializer_list<P> args={},U count=1){
        vise_native_ctx_v1 c{sizeof c,U(args.size())};
        std::copy(args.begin(),args.end(),c.args);
        const auto* api=liveHost();
        if(api->invoke_native(api->ctx,hash,&c)!=VISE_OK||c.return_count<count)return {count==1?P(NA):0,0};
        return {c.returns[0],c.returns[1]};
    }
    static U one(P hash,std::initializer_list<P> args={}){return U(query(hash,args).a);}
    // Station control IDs belong to the station, independent of player state.
    // Snapshot the table once per scan. Only query clocks for matched resources.
    struct Slot { P object{},address{}; bool duplicate{},queried{}; Radio data{}; };
    std::array<Slot,205> slots{};
    P manager{};
    bool pendingStations{};
    // Invalidate even a failed snapshot every scan. No clocks cross a scan boundary.
    void stations(){
        pendingStations=true;manager=0;
    }
    void ensureStations(){
        if(!pendingStations)return;
        pendingStations=false;slots.fill({});
        P mgr{},vt{};U count{};
        Block<0x800> table;
        if(!read(base+0xab5cdf8,mgr)||!read(mgr,vt)||vt!=base+0x61da110||
           !read(mgr+0x840,count)||!count||count>256||!read(mgr+0x40,table)){
            ++failures;return;
        }
        manager=mgr;
        for(U i=0;i<count;i++){
            P st=table.at<P>(8*i);H id{};
            if(!st||!read(st+8,id)||id>=slots.size())continue;
            auto& x=slots[id];
            if(x.object){x.duplicate=true;continue;}
            x.object=st;x.address=mgr+0x40+8*i;
        }
    }
    static bool receiverActive(float value){
        // Aggregate receiver activity is a zero check only, never source dB.
        return std::isfinite(value)&&value>0;
    }
    Radio resolveStation(U ctrl){
        if(ctrl>=slots.size())return {};
        ensureStations();
        auto& x=slots[ctrl];
        if(!x.object||x.duplicate)return {};
        if(x.queried)return x.data;
        x.queried=true;
        Block<0x640> st;
        P check{},asset{};U station{};H id{};
        if(!read(x.object,st)||st.at<H>(8)!=ctrl||
           !receiverActive(st.at<float>(0x638))||
           !(asset=st.at<P>(0x360))||!read(asset+8,station)||!station||station==NA)return {};
        Radio r{station,one(0x82c12348be8ef532ull,{station}),ctrl};
        if(r.track==NA)r.track=0;
        if(r.track){
            float t=std::bit_cast<float>(one(0x9f04fc8ddb7dc4caull,{station}));
            float d=std::bit_cast<float>(one(0xbd161dcea2827a85ull,{station}));
            if(t>=0&&t<d&&d<86400){r.ms=U(t*1000);r.duration=U(d*1000);}
        }
        if(!read(base+0xab5cdf8,check)||check!=manager||!read(x.address,check)||check!=x.object||
           !read(x.object+8,id)||id!=ctrl||!read(x.object+0x360,check)||check!=asset)return {};
        return x.data=r;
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
    static cue::Key key(const Frame& f,bool layered){
        auto& id=f.id;cue::Key k{};
        if(!layered)memcpy(k.dir,id.dir.bytes.data(),40);
        k.ordinal=id.ord;k.stream=id.stream;k.samples=id.length;k.rate=id.rate;
        k.extent=layered?f.channels:id.size;k.layout=layered?37:2;
        return k;
    }
    void observe(U j,const Frame& f,bool layered,U control,Radio r,std::vector<Ticket*>& options){
        auto& s=states[j];auto& old=s.prev;
        auto previous=s.clock;
        auto entry=s.last&&f.id==old.id&&f.channels==old.channels?s.match:catalog.lookup(key(f,layered));
        if(entry&&entry->kind>=2&&!r.station)r=resolveStation(control);
        bool reset=!s.last||f.id!=old.id||f.channels!=old.channels||f.sample<old.sample||
            f.ms-s.last>150||s.control!=control;
        if(layered&&s.continuousCue(f,r,control,entry)&&ui&&ui->confirmed(s.ticket.line.token)&&
           ui->display.presenting(s.ticket.line.token)&&s.advanced==s.last&&s.last==previousScan&&
           leaders[entry->kind-2]==j&&s.revision==thresholds[entry->kind].revision){
            // Keep the deadline and token. Let binding() re-arm the meter.
            s.bridgeAt=f.ms;
            reset=false;
        }
        if(reset&&s.last&&layered&&s.match&&s.match->track&&s.match->track==r.track&&
           s.match->key==key(f,true)&&s.station==r.station&&
           s.control==control&&s.advanced&&f.ms-s.advanced<=145&&previous.ms!=NA&&
           r.ms!=NA&&r.ms>previous.ms&&r.ms-previous.ms<=300){
            // A new decoder for the same stem keeps the original ticket.
            old=f;s.last=f.ms;reset=false;
        }
        if(reset){
            s.run=0;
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
            s.match=entry;s.control=control;
        }
        s.clock=r;
        auto e=s.match;
        bool moving=!reset&&f.sample>old.sample;
        if(moving&&!layered)moving=!strcmp(classify(&old,f),"read");
        U oldSample=old.sample;P oldTime=old.ms;
        old=f;s.last=f.ms;
        if(!e)return;
        ++hits;
        // ADAT stems count interleaved samples, including both stereo channels.
        U pos=U(P(f.sample)*1000/(P(f.id.rate)*(layered?f.channels:1)));
        if(e->kind>=2){
            if(!r.station||r.control!=control||(e->track&&r.track&&r.track!=e->track)){
                U reason=r.station?2:1;
                if(s.rejection!=reason){
                    auto id=s.ticket.line;id.kind=e->kind;id.station=r.station;id.track=e->track;
                    id.position=pos;id.cue=e->first;
                    trace.event(r.station?"track_conflict":"station_unresolved",id,j,control);
                    s.rejection=reason;
                }
                s.run=0;s.ticket={};s.advanced=0;s.station=0;s.broadcastAt=0;s.identified=false;return;
            }
            s.rejection=0;
            const bool clocked=layered&&e->track&&r.track==e->track&&r.ms!=NA;
            if(s.station!=r.station||previous.station!=r.station||
               (layered&&e->track&&(previous.track!=r.track||(r.track&&(previous.ms==NA)!=(r.ms==NA))))){
                s.run=0;s.ticket={};s.advanced=0;s.broadcastAt=0;moving=false;s.identified=false;
            }
            s.station=r.station;
            if(clocked){
                if(previous.ms==NA||r.ms<previous.ms||r.ms-previous.ms>1200){
                    s.run=0;s.advanced=0;s.ticket={};return;
                }
                moving=moving&&r.ms>previous.ms;
                pos=r.ms;
            }else if(layered&&moving&&P(f.sample-oldSample)>P(f.id.rate)*f.channels*(f.ms-oldTime+150)/500){
                s.run=0;s.advanced=0;s.ticket={};return;
            }
        }
        if(moving){s.advanced=f.ms;++progress;}
        if(!s.advanced||f.ms-s.advanced>110){
            if(ui&&mayHold(s,r,f.ms)&&ui->presenting(s.ticket.line.token)&&
               pos>=s.ticket.line.start&&pos<s.ticket.line.displayEnd()){
                s.ticket.line.position=pos;options.push_back(&s.ticket);
                trace.event("progress_gap",s.ticket.line,j,f.ms-s.advanced);
            }
            return;
        }
        s.monitor=f.ms;
        if(!s.identified){
            cue::Choice id;
            id.kind=e->kind;id.cue=e->first;id.position=pos;
            id.station=s.station;id.track=e->track;
            trace.event("playing",id,j,e->count);
            if(e->kind>=2)trace.event(layered&&e->track&&r.track&&r.ms!=NA?"station_clock":"source_clock",id,control,r.ms);
            s.identified=true;
        }
        cue::Choice c;
        const auto* style=ui&&ui->display.custom(e->kind)?&ui->display.anchors[e->kind]:nullptr;
        const U trackEnd=layered&&e->track&&r.track==e->track&&r.ms!=NA?r.duration:0;
        if(!catalog.resolve(*e,pos,c,style&&style->bilingual,style&&style->rolling,trackEnd))return;
        if(e->kind>=2){c.station=r.station;c.track=e->track;}
        auto& t=s.ticket;
        // During a short decoder stall the station clock can cross a lyric
        // boundary. Only an already presented line may survive that gap.
        if(e->kind==3&&!moving&&(!t.line.token||t.line.cue!=c.cue||
           (ui&&!ui->presenting(t.line.token))))return;
        if(!t.line.token||t.line.cue!=c.cue){
            t={};c.token=++serial;trace.event("candidate",c);++lines;
        }else c.token=t.line.token;
        // An advancing decoder renews the short HUD lease. A stopped
        // decoder, station change or missing source cannot renew it.
        if(moving&&bool(c.rollingUntil)!=bool(t.line.rollingUntil)){
            t.deadline=0;t.done=false;
        }else if(moving&&c.rollingUntil&&t.deadline<f.ms+250)t.deadline=0;
        t.line=std::move(c);options.push_back(&t);
    }
    // Bridge an inconclusive read for an existing line only. This cannot create
    // a candidate, extend a deadline, or overrule pause, seek, reuse or stop.
    static bool mayHold(const Source& s,const Radio& r,P now){
        auto& t=s.ticket;
        return t.line.token&&!t.done&&t.deadline>now&&s.advanced&&now-s.advanced<=145&&
            (t.line.kind<2||(r.station&&r.station==t.line.station&&(!t.line.track||!r.track||r.track==t.line.track)&&r.control==s.control));
    }
    void retry(U j,const Block<0x200>& n,std::vector<Ticket*>& options){
        auto it=states.find(j);if(it==states.end())return;
        auto& s=it->second;auto& t=s.ticket;
        Radio r=t.line.kind>=2?resolveStation(s.control):Radio{};
        if(!mayHold(s,r,trace.now)||!ui->presenting(t.line.token))return;
        auto& id=s.prev.id;
        if(n.at<P>(0x60)!=id.decoder||n.at<P>(0x70)!=id.clip||n.at<H>(0x68)!=id.bank||
           n.at<H>(0x6a)!=id.ord||n.at<H>(0x34)!=s.control||(n.at<B>(0x38)&3)==3||
           n.at<U>(0xac)<s.prev.sample||n.at<U>(0xac)>=id.length)return;
        if(t.line.kind<2&&n.at<U>(0xc0)!=1)return;
        if(!t.line.rollingUntil)t.line.position=std::max(t.line.position,U(t.line.end-(t.deadline-trace.now)));
        options.push_back(&t);
        trace.event("read_gap",t.line,j,trace.now-s.advanced);
    }
    // Keep an already verified program across a short decoder hand-off only.
    // Never start a track from the station clock or advance it with wall time.
    void retainProgram(std::vector<Ticket*>& options){
        for(auto& [j,s]:states){
            auto& t=s.ticket;
            if(!s.match||s.match->kind<2||!s.match->track||s.last==trace.now||
               !s.advanced||trace.now-s.advanced>145||!ui->presenting(t.line.token))continue;
            auto r=resolveStation(s.control);
            auto previous=s.clock;
            if(!r.station||!r.track||r.ms==NA||previous.ms==NA||r.ms<=previous.ms||
               r.ms-previous.ms>300||r.track!=previous.track||r.station!=previous.station||
               r.control!=previous.control||s.match->track!=r.track||!mayHold(s,r,trace.now)||
               r.ms<t.line.start||r.ms>=t.line.displayEnd())continue;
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
    // Only an inconclusive read can use this path. An inactive slot, paused
    // route, changed resource or real end must still clear the row immediately.
    void recoverReadMiss(Source& s,std::vector<Ticket*>& options){
        auto& t=s.ticket;
        if(!ui||!t.line.token||!ui->display.presenting(t.line.token)||
           !ui->display.visible(t.line.token)||t.quiet||s.silentRun)return;
        auto r=t.line.kind>=2?resolveStation(s.control):Radio{};
        if(!mayHold(s,r,trace.now)||(!t.line.rollingUntil&&t.deadline-trace.now>t.line.end))return;
        if(t.line.kind>=2&&r.ms!=NA&&s.clock.ms!=NA&&t.line.track&&
           (r.ms<s.clock.ms||r.ms>=t.line.displayEnd()||r.ms<t.line.start))return;
        if(!t.line.rollingUntil)t.line.position=std::max(t.line.position,U(t.line.end-(t.deadline-trace.now)));
        options.push_back(&t);
        trace.event("hud_read_gap",t.line);
    }
    void scan(std::vector<Ticket*>& options){
        Pool pool{};Block<256> bits;Block<2048> types;P banks{};
        auto reader=[](P addr,auto& v){return read(addr,v);};
        if(!read(base+0x9af29f8,pool)||!pool.base||!pool.count||pool.count>2048||
           pool.stride<512||pool.stride>65536||!read(base+0x9aeb630,bits)||
           !read(base+0x9aeb630+0xaa8,types)||!read(base+0xa9246e8,banks)||!banks){
            ++failures;
            for(auto& [index,s]:states)recoverReadMiss(s,options);
            return;
        }
        Mix mix;bool sampled=false;NodeWindow nodes;
        ActiveSources active{bits,pool.count};
        U j;
        while(active.next(j)){
            if(types.bytes[j]!=0)continue;
            P node=pool.base+P(j)*pool.stride;Block<0x200> n;
            if(!nodes.get(pool,bits,types,j,n,readBytes)){
                auto it=states.find(j);
                if(it!=states.end()&&it->second.prev.id.node==node)recoverReadMiss(it->second,options);
                continue;
            }
            if(n.at<P>(0)!=base+0x65f4e20)continue;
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
            bool layered=ctrl<slots.size()&&n.at<H>(0x6a)==1&&stem(banks,node,n,f);
            if(!layered){
                f={};
                if(n.at<H>(0x78)!=1||!standalone(base,banks,node,trace.now,n,reader,f)){
                    retry(j,n,options);continue;
                }
                if(!ready(f))continue;
            }
            auto link=route(base,node,reader);
            if(link.paused<0){retry(j,n,options);continue;}
            if(link.paused||link.control!=ctrl){
                if(auto it=states.find(j);it!=states.end())it->second.advanced=0;
                continue;
            }
            auto before=options.size();
            ++reads;observe(j,f,layered,ctrl,{},options);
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
    P nextRange{},nextGroupId{};
    struct Roster {std::array<U,3> ids{};P id{};U distance=NA;P at{};};
    std::array<Roster,16> roster{};
    // Same handle lookup used by the game's speech-context native (1.0.2.1).
    // Run only on the script tick. No new hook and no guessed voice/position join.
    static P resolvePed(P image,const Handle& handle){
#ifdef LC_TEST
        return 0;
#else
        using Lookup=P(*)(const Handle*);
        __try{return reinterpret_cast<Lookup>(image+0x4372d0)(&handle);}
        __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
#endif
    }
    bool lookupChecked{},lookupReady{};
    bool nearbyActors(Handle player,P start,auto& snap,std::vector<spatial::Member>& active){
        if(!snap.ready||!snap.player.valid()||us()-start>=3000)return false;
        if(!lookupChecked){
            lookupChecked=true;
            constexpr std::array<B,22> signature={0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,
                0x53,0x48,0x83,0xec,0x38,0x48,0x83,0x39,0,0x0f,0x84,0x3f,1,0};
            std::array<B,signature.size()> actual{};
            lookupReady=read(base+0x4372d0,actual)&&actual==signature;
        }
        if(!lookupReady)return false;
        alignas(16) P result[8]{};
        query(0x8173b594dc070a03ull,{player.a,player.b,P(result),0xffffffff},0);
        P list=result[0],count{},after{};
        std::array<Handle,128> peds{};
        SIZE_T got{};
        if(!list||!read(list+16,count)||!count||count>peds.size()||
           !ReadProcessMemory(GetCurrentProcess(),(void*)(list+40),peds.data(),count*sizeof(Handle),&got)||
           got!=count*sizeof(Handle)||!read(list+16,after)||after!=count)return false;
        for(size_t i=0;i<count;++i){
            if(us()-start>=3000)return false;
            auto h=peds[i];
            if(!h.a||h==player||one(0xd1f0e9882bd42914ull,{h.a,h.b})!=1||
               one(0xd225b15a307e896eull,{h.a,h.b})!=1||
               one(0xa05c61368d6f8dcaull,{h.a,h.b})!=1)continue;
            P ped=resolvePed(base,h);
            spatial::Member speaker{};
            if(snap.participant(ped,speaker)&&resolvePed(base,h)==ped)active.push_back(speaker);
        }
        return us()-start<3000;
    }
    void noteGroup(Source& s,const spatial::Result& r){
        auto token=s.ticket.line.token;
        P id=r.slot<roster.size()?roster[r.slot].id:0;
        bool verified=!strcmp(r.status,"npc_unique");
        if(!s.ticket.named&&(verified||!strcmp(r.status,"npc_no_pair")||!strcmp(r.status,"npc_provisional")))
            s.ticket.actor=P(r.person)+1;
        bool keep=!strcmp(r.status,"npc_provisional")&&token==s.partyToken&&
            s.groupId==id&&s.groupMember==r.person&&trace.now-s.groupVerified<=350;
        if(token!=s.partyToken)s.distant=false;
        s.partyAt=trace.now;s.partyToken=token;s.personal=r.personal;
        if(!id||r.distance==NA||(!verified&&!keep)){
            s.groupId=0;return;
        }
        s.groupSlot=r.slot;s.groupMember=r.person;s.groupId=id;s.groupDistance=r.distance;
        if(verified)s.groupVerified=trace.now;
    }
    struct PedVote {
        P current{},challenge{},since{},last{},group{};
        P turnUntil{};
        U slot=NA;
        std::array<P,3> overlap{};
        // No wait for a new sentence. Only a *still eligible* incumbent can
        // require another speaker to demonstrate a sustained advantage.
        bool switchByPower(P next,P now,bool advantage){
            if(!advantage){challenge=0;return false;}
            if(challenge!=next||now-last>120){challenge=next;since=now;}
            last=now;
            return now-since>=200;
        }
    } pedVote;
    spatial::Point listener{};
    P listenerAt{};
    bool grouped(const Source& s)const{
        return s.groupId&&s.partyToken==s.ticket.line.token&&
            s.groupSlot<roster.size()&&roster[s.groupSlot].id==s.groupId&&
            trace.now-s.groupVerified<=350&&trace.now-s.partyAt<=250;
    }
    static bool selectable(const Ticket& t,P now){
        return t.line.kind==1&&t.line.token&&!t.done&&!t.quiet&&
            (!t.deadline||t.deadline>now)&&t.line.position<t.line.end;
    }
    U individual(U j,const Source& s,const char*& method)const{
        // The original member position is preferable to a processed emitter.
        if(s.partyToken==s.ticket.line.token&&trace.now-s.partyAt<=250&&s.personal!=NA){
            method="solo_member";return s.personal;
        }
        pedpos::Sample point{};
        if(listenerAt&&trace.now-listenerAt<=250&&listener.valid()&&
           pedpos::sample(j,s.ticket.line.token,pedpos::key(s.prev.id,s.control),trace.now,point)){
            U d=listener.cm(point.position);
            if(d!=NA){method="solo_emitter";return d;}
        }
        method="solo_unknown";return NA;
    }
    void chooseParty(const std::vector<Ticket*>& options){
        struct Unit {
            P first{},group{};
            U cm=NA;
            double power{};
            bool measured{},current{};
        };
        struct Member {Source* s;U j,index;};
        std::vector<Member> members;
        std::vector<Unit> units;
        U prior=NA;
        bool below=false;
        for(auto& [j,s]:states){
            auto& t=s.ticket;
            if(t.line.kind==1&&t.quiet&&!t.done&&s.groupId==pedVote.group&&grouped(s)&&
               std::find(options.begin(),options.end(),&t)!=options.end())below=true;
            if(!selectable(t,trace.now)||std::find(options.begin(),options.end(),&t)==options.end()){
                s.distant=false;continue;
            }
            P group=grouped(s)?s.groupId:0;
            t.party=group;
            U index=U(units.size());
            if(group)for(U i=0;i<units.size();++i)if(units[i].group==group){index=i;break;}
            if(index==units.size())units.push_back({t.line.token,group});
            auto& u=units[index];
            const char* method="party_distance";
            U d=group?s.groupDistance:individual(j,s,method);
            if(!group&&(s.soloToken!=t.line.token||s.soloKnown!=(d!=NA)||trace.now-s.soloLog>=500)){
                trace.event(method,t.line,j,d);
                s.soloKnown=d!=NA;s.soloToken=t.line.token;s.soloLog=trace.now;
            }
            u.cm=std::min(u.cm,d);
            u.first=std::min(u.first,t.line.token);
            if(s.pedToken==t.line.token&&s.pedAt&&trace.now-s.pedAt<=120){
                u.power+=s.pedPower;u.measured=true;
            }
            if(t.line.token==pedVote.current){prior=index;u.current=true;}
            members.push_back({&s,j,index});
        }
        // Preserve a verified conversation through a short turn-taking pause.
        // Only a fresh roster can block a new line. Never synthesize speech
        // or renew the reservation from the roster itself.
        const Roster* turn=pedVote.slot<roster.size()?&roster[pedVote.slot]:nullptr;
        if(!turn||turn->id!=pedVote.group||trace.now>=pedVote.turnUntil||
           turn->distance==NA||!turn->at||trace.now-turn->at>250)turn=nullptr;
        if(prior==NA&&pedVote.group)for(auto& m:members){
            if(units[m.index].group!=pedVote.group)continue;
            P token=m.s->ticket.line.token;
            if(!turn&&std::find(pedVote.overlap.begin(),pedVote.overlap.end(),token)==pedVote.overlap.end())continue;
            prior=m.index;units[prior].current=true;pedVote.current=token;break;
        }
        if(prior==NA&&below)pedVote.turnUntil=0;
        if(units.empty()){
            if(trace.now>=pedVote.turnUntil)pedVote={};
            else pedVote.current=pedVote.challenge=0;
            return;
        }
        auto louder=[&](U i,U other){
            if(other==NA)return true;
            auto& a=units[i];auto& b=units[other];
            if(a.measured!=b.measured)return a.measured;
            if(a.power!=b.power)return a.power>b.power;
            if(a.current!=b.current)return a.current;
            return a.first<b.first;
        };
        U nearest=NA,unknown=NA;
        for(U i=0;i<units.size();++i){
            auto cm=units[i].cm;
            if(cm==NA){
                if(louder(i,unknown))unknown=i;
            }else if(nearest==NA||cm<units[nearest].cm||
                     (cm==units[nearest].cm&&louder(i,nearest)))nearest=i;
        }
        // Only compare the best located unit with the loudest unlocated one.
        // Never sort by a non-transitive mix of distance and loudness.
        U best=nearest;
        if(unknown!=NA&&(best==NA||(units[best].measured&&units[unknown].measured&&
                louder(unknown,best))))best=unknown;
        if(prior==NA&&turn&&!below){
            if(nearest==NA||units[nearest].cm+50>turn->distance){
                for(auto& m:members){
                    auto& s=*m.s;
                    if(!s.distant)trace.event("turn_wait",s.ticket.line,m.j,pedVote.group);
                    s.ticket.quiet=s.distant=true;++suppressed;
                }
                pedVote.current=pedVote.challenge=0;
                return;
            }
            best=nearest;
        }
        if(prior!=NA&&prior!=best){
            auto& next=units[best];auto& old=units[prior];
            if(next.cm!=NA&&old.cm!=NA&&next.cm!=old.cm){
                pedVote.challenge=0;
                if(next.cm>=old.cm||old.cm-next.cm<50)best=prior;
            }else{
                // 3 dB in linear power. A gap in the measurements restarts the vote.
                bool tied=next.cm!=NA&&next.cm==old.cm;
                bool advantage=next.measured&&old.measured&&next.power>old.power&&
                    (tied||next.power>=old.power*1.995262315);
                if(!pedVote.switchByPower(next.first,trace.now,advantage))best=prior;
            }
        }else pedVote.challenge=0;
        if(best!=prior){
            pedVote.current=units[best].first;
            pedVote.challenge=0;
            for(auto& m:members)if(m.s->ticket.line.token==pedVote.current){
                trace.event(prior==NA?"party_start":"party_switch",m.s->ticket.line,m.j,units[best].cm);
                break;
            }
        }
        // Keep the original distance/power vote between parties and individuals.
        // A verified party wins new admissions. Otherwise fill spare rows only with
        // independent voices, without adding their powers to the primary vote.
        std::array<U,3> picks{best,NA,NA};
        if(!units[best].group){
            auto previous=[&](U i){
                return !pedVote.group&&std::find(pedVote.overlap.begin(),pedVote.overlap.end(),
                    units[i].first)!=pedVote.overlap.end();
            };
            for(U slot=1;slot<picks.size();++slot){
                U next=NA;
                for(U i=0;i<units.size();++i){
                    if(units[i].group||std::find(picks.begin(),picks.end(),i)!=picks.end())continue;
                    if(next==NA||units[i].cm<units[next].cm||
                       (units[i].cm==units[next].cm&&louder(i,next)))next=i;
                }
                if(next==NA)break;
                // Preserve a current extra row on a small distance or level wobble.
                if(!previous(next)){
                    U incumbent=NA;
                    for(U i=0;i<units.size();++i){
                        if(units[i].group||!previous(i)||std::find(picks.begin(),picks.end(),i)!=picks.end())continue;
                        auto& old=units[i];auto& challenger=units[next];
                        if(old.cm!=NA&&challenger.cm!=NA){
                            if(old.cm-challenger.cm>=50)continue;
                        }else if(old.cm!=challenger.cm||(!old.measured&&challenger.measured)||
                                 (challenger.measured&&challenger.power>old.power*1.995262315))continue;
                        if(incumbent==NA||old.cm<units[incumbent].cm||
                           (old.cm==units[incumbent].cm&&louder(i,incumbent)))incumbent=i;
                    }
                    if(incumbent!=NA)next=incumbent;
                }
                picks[slot]=next;
            }
        }
        if(pedVote.group!=units[best].group)pedVote.turnUntil=0;
        pedVote.group=units[best].group;
        pedVote.overlap={};
        U n=0;
        for(auto& m:members){
            auto& s=*m.s;
            bool skip=std::find(picks.begin(),picks.end(),m.index)==picks.end();
            if(!skip&&pedVote.group&&s.ticket.deadline>trace.now&&s.pedToken==s.ticket.line.token&&
               s.pedAt&&trace.now-s.pedAt<=120&&s.volume.visible){
                pedVote.slot=s.groupSlot;
                pedVote.turnUntil=trace.now+level::releaseMs;
            }
            if(!skip&&n<pedVote.overlap.size())pedVote.overlap[n++]=s.ticket.line.token;
            if(skip){
                if(!s.distant)trace.event("party_wait",s.ticket.line,m.j,
                    (P(units[best].cm)<<32)|units[m.index].cm);
                s.ticket.quiet=true;++suppressed;
            }
            s.distant=skip;
        }
    }
    // Recheck member identity independently of trace availability.
    void observeSpatial(Handle player,const std::vector<Ticket*>& options,std::vector<GroupLog>* logs=nullptr){
        bool npc=false,radio=false;
        auto due=[&](const Source& s){
            const auto& t=s.ticket;
            return s.monitor==trace.now&&t.line.kind==1&&t.line.token&&!t.done&&
                   (s.partyToken!=t.line.token||trace.now-s.partyAt>=125)&&
                   std::find(options.begin(),options.end(),&t)!=options.end();
        };
        for(auto& [j,s]:states){
            bool watch=s.ticket.line.kind==1&&s.ticket.line.token&&!s.ticket.done&&
                std::find(options.begin(),options.end(),&s.ticket)!=options.end();
            pedpos::watch(j,watch?s.ticket.line.token:0);
            npc|=due(s);
            if(!s.match||s.match->kind<2||s.match->kind>3)continue;
            bool visibleOption=std::find(options.begin(),options.end(),&s.ticket)!=options.end();
            if(s.monitor!=trace.now&&!visibleOption)continue;
            radio|=trace.now>=nextRange||!s.rangeAt||s.rangeStation!=s.station||
                   s.rangeControl!=s.control||s.range.expired(trace.now);
        }
        if(!npc&&!radio)return;
        P start=us();
        auto xyz=query(0x6c660bb25792a0f9ull,{player.a,player.b,1},2);
        spatial::Point pos{std::bit_cast<float>(U(xyz.a)),std::bit_cast<float>(U(xyz.a>>32)),
                           std::bit_cast<float>(U(xyz.b))};
        if(!pos.valid()||(!xyz.a&&!U(xyz.b)))pos.x=NAN;
        auto reader=[&](P addr,auto& value){return us()-start<3000&&read(addr,value);};
        spatial::Snapshot<decltype(reader)> snap{base,reader,pos};
        std::vector<std::pair<U,Source*>> unlinked;
        if(npc){
            listener=pos;listenerAt=trace.now;
            snap.scan();
            for(U i=0;i<roster.size();i++){
                auto ids=snap.groups[i].ids;
                if(!snap.ready||!snap.groups[i].state){roster[i]={};continue;}
                std::sort(ids.begin(),ids.end());
                if(!roster[i].id||ids!=roster[i].ids)roster[i]={ids,++nextGroupId};
                roster[i].distance=snap.nearest[i];roster[i].at=trace.now;
            }
            trace.event("npc_scan",{},(snap.issues<<8)|snap.seen,
                        (P(snap.incomplete)<<32)|(P(snap.pairs)<<16)|snap.speakers);
            for(auto& [j,s]:states)if(due(s)){
                auto result=snap.match(j,s.prev.id);
                if(!s.ticket.named)s.ticket.actor=0;
                noteGroup(s,result);
                if(!s.ticket.named&&!s.ticket.actor&&
                   (!strcmp(result.status,"npc_unlinked")||!strcmp(result.status,"npc_partial")))
                    unlinked.emplace_back(j,&s);
                GroupLog entry{&s,j,result};
                if(logs)logs->push_back(entry);else reportGroup(entry);
            }
        }
        bool needPosition=false;
        if(radio){
            nextRange=trace.now+100;
            for(auto& [j,s]:states){
                if(!s.match||s.match->kind<2||s.match->kind>3)continue;
                if(s.monitor!=trace.now&&std::find(options.begin(),options.end(),&s.ticket)==options.end())continue;
                spatial::Range r{NA,0,1};
                if(s.control<slots.size()){
                    ensureStations();
                    auto& x=slots[s.control];
                    if(!x.duplicate&&x.data.station==s.station&&x.object&&snap.same(x.address,x.object)){
                        r=snap.range(x.object,s.control);
                        if(!snap.same(x.address,x.object))r={NA,0,1};
                    }
                }
                if(r.missing&&us()-start>=3000)r.reason=receiver::ReadLimit;
                needPosition|=r.requested;
                s.range=r;s.rangeAt=trace.now;s.rangeStation=s.station;s.rangeControl=s.control;
            }
        }
#ifndef LC_TEST
        if(needPosition&&!positionAttempted&&!hookStatus&&level::running){
            positionAttempted=true;
            trace.event("position_init",{},0,receiver::start(base));
        }
#endif
        // Extra identity work is last so it cannot crowd out any
        // conversation matches. Unlinked speakers remain ungrouped.
        std::vector<spatial::Member> active;
        if(!unlinked.empty()&&nearbyActors(player,start,snap,active)){
            for(auto [node,source]:unlinked){
                source->ticket.actor=snap.independent(active,node,source->prev.id);
                if(source->ticket.actor)
                    trace.event("npc_actor",source->ticket.line,node,source->ticket.actor);
            }
        }
        trace.event("spatial_us",{},(npc?1:0)|(radio?2:0),us()-start);
    }
    void tick(const fs::path& root,P image,P now,bool diagnostics=false){
        if(disabled||now-lastScan<20)return;
        P began=us();previousScan=lastScan;lastScan=trace.now=now;
        if(!initialized){
            initialized=true;base=image;
            if(diagnostics)trace.open(root/L"leonida-diagnostics",now);
            if(!catalog.loaded()){
                disabled=true;trace.event("catalog_error");return;
            }
            if(!ui)
                ui=std::make_unique<NativeDialogue>(liveHost());
            // A replaced UI still needs fonts and titles. The panel's original
            // UI already has both and may contain unsaved user edits.
            ui->display.ensureConfigured(root/L"plugins/LeonidaCue/Display.ini");
            trace.event("ready");
            if(diagnostics&&catalog.hasOriginals())trace.event("originals_ready");
            if(diagnostics){
                cue::Choice titleStatus{};titleStatus.kind=3;
                trace.event(ui->display.titleTableLoaded()?"title_table_ready":"title_table_missing",
                            titleStatus,ui->display.titleCount());
            }
#ifndef LC_TEST
            // A quick reload can still see the last session's meter and
            // position samples. Never reuse their ticket or run identifiers.
            static P generation{};
            serial=meterSerial=(generation++ << 32);
            hookStatus=level::start(image);
            if(!hookStatus)trace.event("ped_position_init",{},0,pedpos::start(image));
            for(U i=0;i<4;i++){
                cue::Choice id;id.kind=i;
                trace.event("level_init",id,hookStatus,U(-thresholds[i].db));
            }
#endif
        }
        if(diagnostics){
            ui->display.drainHud(trace);
            if(trace.f)brief.poll(base,now,[](P p,auto& v){return read(p,v);},trace);
        }
        Handle subject{};
        std::vector<Ticket*> options;
        if(one(0x6f9a64f38e2b40a7ull)==0&&one(0xe140157f368c1995ull)!=1){
            auto player=query(0x6471f11ff69d8a77ull,{},2);
            if(player.a&&one(0xd1f0e9882bd42914ull,{player.a,player.b})==1){
                subject=player;
                stations();scan(options);retainProgram(options);
            }
        }
        for(auto it=states.begin();it!=states.end();)
            if(now-it->second.last>600){pedpos::watch(it->first,0);it=states.erase(it);}else ++it;
        if(!subject.a){
            ui->clearPed(trace);
            focus={};leaders={NA,NA};
            for(auto& [j,s]:states)s.run=0;
        }
        applyLevels(options,subject);
        ui->tick(options,trace,/*lyricsResolved=*/true);
        P elapsed=us()-began;peak=std::max(peak,elapsed);cost+=elapsed;++scans;
        if(now-summary>=5000){
            if(pedpos::faults)trace.event("ped_position_fault",{},0,pedpos::faults.load());
            if(diagnostics)trace.event("meter_state",{},level::running.load()?1u:0u,hookStatus);
            trace.event("scans_us",{},scans,cost);trace.event("peak_us",{},failures,peak);
            trace.event("sources_matched",{},reads,hits);trace.event("advances_lines",{},progress,lines);
            scans=reads=hits=progress=lines=failures=0;peak=cost=0;summary=now;
        }
    }
};
}
