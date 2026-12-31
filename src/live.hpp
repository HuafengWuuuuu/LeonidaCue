#pragma once
#include "live_selection.hpp"
#include "brief.hpp"
#include "dialogue.hpp"
#include "host.hpp"
#include "playback_gate.hpp"
#include "perf_ring.hpp"
#include <initializer_list>

namespace lc {
struct Live : LiveSelection<NativeDialogue::Ticket> {
    cue::Catalog catalog;
    BriefProbe brief;
    std::unique_ptr<NativeDialogue> ui;
    overhead::Tracker overheadTracker;
    bool overheadActive{};
    unsigned overheadMode{};
    Meters meters{};
    PlaybackGate playback;
    P lastGameScan{},lastActiveScan{};
    bool sourcesSuspended{};
    P mixInactiveAt{};
    live_radio::StationTable radio;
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

    P serial{},sessionGeneration{},lastScan{},previousScan{},lastOverheadRefresh{},summary{},cost{},peak{};
    U scans{},reads{},hits{},progress{},lines{},failures{};
    bool initialized{},disabled{},positionAttempted{};
    U hookStatus=99;
    P base{};
    using Bucket=live_pool::Bucket;
    enum Stage : U {ScanRetain=1,Spatial,Selection,Overhead,UiTick,NativeQuery};
    struct TickProfile {
        live_pool::ReadProfile reads;
        P stageUs[NativeQuery+1]{},nativeCalls{};
        bool budget{};

        void report(cue::Trace& trace){
            for(U bucket=0;bucket<reads.buckets.size();++bucket){
                const auto& totals=reads.buckets[bucket];
                if(totals.calls){
                    trace.event("rpm_calls",{},bucket,totals.calls);
                    trace.event("rpm_bytes",{},bucket,totals.bytes);
                    trace.event("rpm_us",{},bucket,totals.elapsedUs);
                    if(totals.failures)trace.event("rpm_fails",{},bucket,totals.failures);
                }
                if(totals.logicalReads){
                    trace.event("logical_reads",{},bucket,totals.logicalReads);
                    trace.event("logical_failed",{},bucket,totals.logicalFailed);
                    trace.event("requested_bytes",{},bucket,totals.requestedBytes);
                }
            }
            for(U stage=ScanRetain;stage<=NativeQuery;++stage)
                trace.event("tick_stage_us",{},stage,stageUs[stage]);
            trace.event("tick_native_calls",{},0,nativeCalls);
            for(U i=0;i<reads.decoder.size();++i){
                trace.event("decoder_meta_calls",{},i,reads.decoder[i].calls);
                trace.event("decoder_meta_us",{},i,reads.decoder[i].elapsedUs);
            }
            const auto& n=reads.nodes;
            for(U i=0;i<n.runs.size();++i)trace.event("node_page_run",{},i+1,n.runs[i]);
            for(U i=0;i<n.batches.size();++i)trace.event("node_batch_slots",{},i+2,n.batches[i]);
            trace.event("node_stride_range",{},n.minStride,n.maxStride);
            trace.event("node_batch_span_range",{},U(n.minSpan),n.maxSpan);
            trace.event("node_batch_bytes",{},0,n.batchBytes);
            trace.event("node_fallback_reads",{},0,n.singleFallback);
            trace.event("node_unknown_vtable",{},U(n.headers),n.unknownVtable);
        }
    } profile;
    struct ReadCost {
        P calls{},elapsedUs{};
        ReadCost()=default;
        explicit ReadCost(const live_pool::ReadProfile& reads){
            for(const auto& entry:reads.buckets){
                calls+=entry.calls;
                elapsedUs+=entry.elapsedUs;
            }
        }
    };
    struct AuxiliaryProfile {
        live_pool::ReadProfile reads;
        U count{};
        P wallUs{};
        void report(cue::Trace& trace,const char* wall,const char* calls,const char* rpm,const char* nonRpm){
            if(!count)return;
            const ReadCost cost(reads);
            trace.event(wall,{},count,wallUs);
            trace.event(calls,{},0,cost.calls);
            trace.event(rpm,{},0,cost.elapsedUs);
            trace.event(nonRpm,{},0,wallUs-std::min(wallUs,cost.elapsedUs));
            *this={};
        }
    } refreshProfile,probeProfile;
    bool sampleStages{};
    perf::Ring samples;
    P hudWindowUs{};
    struct AuxiliaryScope {
        live_pool::ReadScope reads;
        AuxiliaryProfile* active;
        P began;
        explicit AuxiliaryScope(AuxiliaryProfile* active)
            :reads(active?&active->reads:nullptr),active(active),began(active?diagnosticUs():0){}
        ~AuxiliaryScope(){
            if(!active)return;
            ++active->count;
            active->wallUs+=diagnosticUs()-began;
        }
    };
    bool profiling()const{return trace.f.load(std::memory_order_relaxed)||trace.tap;}
    void writeSamples(){
        if(!samples.count||trace.outputPath.empty())return;
        auto path=trace.outputPath;
        path.replace_extension(L".stages.csv");
        FILE* file{};
        if(_wfopen_s(&file,path.c_str(),L"wbx")){
            trace.event("stage_samples_open_error");
            return;
        }
        const bool written=samples.write(file);
        if(fclose(file)||!written)trace.event("stage_samples_write_error");
    }
    P profileSummary{};
    static inline thread_local TickProfile* activeTickProfile{};
    struct ProfileScope {
        live_pool::ReadScope reads;
        TickProfile* previous=activeTickProfile;
        bool changed;
        explicit ProfileScope(TickProfile* active)
            :reads(active?&active->reads:nullptr),changed(active!=previous){
            if(changed)activeTickProfile=active;
        }
        ~ProfileScope(){if(changed)activeTickProfile=previous;}
    };
    struct StageTimer {
        TickProfile* active=activeTickProfile;
        Stage stage;
        P began,nativeBefore;
        explicit StageTimer(Stage id):stage(id){
            if(active){
                nativeBefore=active->stageUs[NativeQuery];
                began=live_pool::profileUs();
            }
        }
        ~StageTimer(){
            if(!active)return;
            const P elapsed=live_pool::profileUs()-began;
            if(stage==NativeQuery){
                ++active->nativeCalls;
                active->stageUs[stage]+=elapsed;
            }else{
                // Native queries are reported separately from their caller's stage.
                active->stageUs[stage]+=elapsed-(active->stageUs[NativeQuery]-nativeBefore);
            }
        }
    };
    template<Bucket bucket=Bucket::Other>
    static bool read(P addr,auto& v){return live_pool::read<bucket>(addr,v);}
    static std::optional<Handle> queryResult(P hash,std::initializer_list<P> args={},U count=1){
        vise_native_ctx_v1 c{sizeof c,U(args.size())};
        std::copy(args.begin(),args.end(),c.args);
        const auto* api=liveHost();
        const auto status=[&]{
            StageTimer timer(NativeQuery);
            return api->invoke_native(api->ctx,hash,&c);
        }();
        if(status!=VISE_OK||c.return_count<count)return {};
        return Handle{c.returns[0],c.returns[1]};
    }
    static Handle query(P hash,std::initializer_list<P> args={},U count=1){
        return queryResult(hash,args,count).value_or(Handle{count==1?P(NA):0,0});
    }
    static U one(P hash,std::initializer_list<P> args={}){return U(query(hash,args).a);}
    bool previewPaused()const{return !playback.advancing();}
    bool previewPaused(P now){
        if(now==lastScan)return previewPaused();
        const auto state=samplePlayback();
        if(state==PlaybackGate::State::boundary)invalidatePlayback(now);
        if(state==PlaybackGate::State::suspended)unavailablePlayback(now);
        return state!=PlaybackGate::State::advancing;
    }

    PlaybackGate::State samplePlayback(){
        using enum PlaybackGate::State;
        const auto unavailable=[&]{playback.unavailable();return suspended;};
        const auto invalid=[&]{playback.reset();return boundary;};
        const auto loading=queryResult(0x6f9a64f38e2b40a7ull);
        if(!loading||U(loading->a)>1)return unavailable();
        if(U(loading->a))return invalid();
        const auto ped=queryResult(0x6471f11ff69d8a77ull,{},2);
        if(!ped)return unavailable();
        if(!ped->a)return invalid();
        const auto exists=queryResult(0xd1f0e9882bd42914ull,{ped->a,ped->b});
        if(!exists||U(exists->a)>1)return unavailable();
        if(!U(exists->a))return invalid();
        const bool replaced=playback.player().a&&playback.player()!=*ped;
        if(replaced)playback.reset();
        const auto frame=queryResult(0x030eff3e882056a7ull);
        const auto timer=queryResult(0x582c0998b0981713ull);
        if(!frame||!timer)return replaced?boundary:unavailable();
        const auto state=playback.update(*ped,U(frame->a),U(timer->a));
        return replaced?boundary:state;
    }

    void invalidatePlayback(P now){
        playback.reset();
        trace.now=now;
        suspendSources(true);
    }
    void unavailablePlayback(P now){
        playback.unavailable();
        trace.now=now;
        suspendSources(false);
    }

    void suspendSources(bool discard){
        if(!discard&&sourcesSuspended)return;
        sourcesSuspended=true;
        if(discard)lastGameScan=lastActiveScan=0;
        focus={};leaders={NA,NA};pedVote={};roster={};
        listenerAt=nextRange=lastOverheadRefresh=0;
        overheadTracker.clear();overheadActive=false;overheadMode=0;
        std::fill_n(levels,4,-121);
        for(auto it=states.begin();it!=states.end();){
            auto& [index,s]=*it;
            pedpos::watch(index,0);
            if(discard||!s.match||s.last!=lastActiveScan||s.silentRun||
               (!s.resumePending&&s.advanced!=s.last&&s.monitor!=s.last)){
                it=states.erase(it);
                continue;
            }
            const auto location=s.ticket.observation.location();
            const U speaker=s.resumePending?s.resumeSpeaker:
                location&&s.ticket.observation.generation()==sessionGeneration?location->entityHandle():NA;
            const bool notified=ui&&ui->notified(s.ticket.line.token);
            Source saved{};
            saved.match=s.match;saved.prev=s.prev;saved.last=s.last;
            saved.clock=s.clock;saved.station=s.station;saved.control=s.control;
            saved.routeChannel=s.routeChannel;saved.resumeSpeaker=speaker;
            saved.resumePending=true;saved.resumeGameAt=s.resumePending?s.resumeGameAt:lastGameScan;
            saved.resumeHud=s.resumeHud||
                (ui&&s.ticket.line.token&&ui->display.visible(s.ticket.line.token));
            saved.cueStyle=s.cueStyle;saved.cueTrackEnd=s.cueTrackEnd;
            saved.ticket.line=std::move(s.ticket.line);
            saved.ticket.done=s.ticket.done;
            saved.ticket.deadline=s.ticket.deadline;
            saved.ticket.noticeSent=notified||s.ticket.noticeSent;
            s=std::move(saved);
            ++it;
        }
        if(!ui)return;
        ui->setPaused(true);
        ui->clearPed(trace);
    }

    Radio resolveStation(U ctrl){
        if(trace.f||trace.tap)return radio.resolveStation<true>(base,failures,ctrl,one);
        return radio.resolveStation(base,failures,ctrl,one);
    }
    void applyLevels(std::vector<Ticket*>& options,Handle player={},bool overheadEnabled=false){
        std::vector<GroupLog> groupLogs;
        if(player.a){
            StageTimer timer(Spatial);
            observeSpatial(player,options,&groupLogs,overheadEnabled);
        }
        StageTimer timer(Selection);
        LiveSelection::applyLevels(options,bool(player.a),previousScan,groupLogs,overheadEnabled);
    }
    void observe(U j,const Frame& f,bool layered,U control,Radio r,std::vector<Ticket*>& options,U routeChannel=NA){
        auto& s=states[j];auto& old=s.prev;
        // The renderer can expire a HUD row while script callbacks are absent.
        // Keep an acknowledgment with this ticket before that can happen.
        if(ui&&!s.resumeHud&&s.ticket.line.token&&s.ticket.deadline&&
           f.ms<s.ticket.deadline&&ui->display.visible(s.ticket.line.token))
            s.resumeHud=true;
        auto previous=s.clock;
        bool resuming=s.resumePending;
        bool sameAsset=s.last&&f.id==old.id&&f.channels==old.channels;
        if(resuming&&sameAsset)sameAsset=s.match&&s.match->key==live_radio::key(f,layered);
        auto entry=sameAsset?s.match:lookup(f,layered);
        if(entry&&entry->kind>=2&&!r.station)r=resolveStation(control);
        bool resumeMoving=false;
        if(resuming){
            const bool sameRadio=entry&&entry->kind>=2&&r.station&&r.station==previous.station&&
                r.control==previous.control&&r.trackKnown&&previous.trackKnown&&r.track==previous.track&&
                r.object==previous.object&&r.asset==previous.asset&&
                (r.ms==NA)==(previous.ms==NA);
            const bool routeMatches=s.control==control&&s.routeChannel==routeChannel;
            if(sameAsset&&(!routeMatches||(entry->kind>=2&&!sameRadio)))
                entry=lookup(f,layered);
            const bool sameInstance=sameAsset&&routeMatches&&(entry->kind<2||sameRadio);
            const bool clocked=sameRadio&&live_radio::usesStationClock(layered,*entry,r);
            const P interval=playback.elapsed()-s.resumeGameAt;
            const bool stationary=sameInstance&&old.sample==f.sample&&old.total==f.total&&
                old.head==f.head&&(!clocked||previous.ms==r.ms);
            if(stationary&&interval<=600){s.last=f.ms;return;}
            if(sameInstance&&interval&&f.sample>old.sample&&interval<=150){
                if(layered){
                    const P delta=f.sample-old.sample;
                    resumeMoving=f.total>=old.total&&f.total-old.total==delta&&
                        delta<=1024+interval*f.id.rate*f.channels*2/1000&&
                        (!clocked||(r.ms>previous.ms&&r.ms-previous.ms<=interval+40));
                }else{
                    Frame proof=f;
                    proof.ms=old.ms+std::min<P>(100,interval);
                    resumeMoving=!strcmp(classify(&old,proof),"read");
                }
                if(resumeMoving&&entry->kind==1){
                    const overhead_probe::Target target{s.ticket.line,s.resumeSpeaker,j,f.id};
                    const auto reader=[](P address,auto& value){return read<Bucket::Spatial>(address,value);};
                    resumeMoving=s.resumeSpeaker!=NA&&overhead_probe::entityPosition(
                        base,s.resumeSpeaker,reader,&target).binding==overhead_probe::Binding::Current;
                }
            }
            if(!resumeMoving){
                s={};s.last=f.ms;s.prev=f;s.match=entry;s.clock=r;
                s.station=r.station;s.control=control;s.routeChannel=routeChannel;
                return;
            }
            s.resumePending=false;
            s.identified=true;
        }
        bool reset=!s.last||f.id!=old.id||f.channels!=old.channels||f.sample<old.sample||
            f.ms-s.last>150||s.control!=control;
        if(resumeMoving)reset=false;
        if(layered&&s.continuousCue(f,r,control,entry)&&ui&&ui->confirmed(s.ticket.line.token)&&
           ui->display.presenting(s.ticket.line.token)&&s.advanced==s.last&&s.last==previousScan&&
           leaders[entry->kind-2]==j&&s.revision==thresholds[entry->kind].revision){
            // Keep the deadline and token. Let binding() re-arm the meter.
            s.bridgeAt=f.ms;
            reset=false;
        }
        if(reset&&s.last&&layered&&s.match&&s.match->track&&s.match->track==r.track&&
           s.match->key==live_radio::key(f,true)&&s.station==r.station&&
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
                f.id.resource==old.id.resource&&f.id.bank==old.id.bank&&live_radio::key(f,false)==live_radio::key(old,false)&&
                f.sample>=old.sample&&f.total>=old.total&&f.total-old.total==f.sample-old.sample&&
                f.sample-old.sample<=1024+(f.ms-s.last)*f.id.rate*2/1000;
            if(!continued||(s.silentRun&&f.ms-s.last>150))s={};
            else if(s.silentRun){
                // Do not re-issue the tail of an already displayed spoken line
                // after a verified no-output interval. A new cue gets a new ticket.
                s.ticket.done=true;
                if(s.ticket.line.kind==1)s.overheadReturned=s.ticket.line.token;
                s.silentRun=false;
                trace.event("output_return",s.ticket.line,j,f.sample);
            }else trace.event("same_instance",s.ticket.line,j,f.ms-s.last);
            s.match=entry;s.control=control;
        }
        s.clock=r;
        s.routeChannel=routeChannel;
        auto e=s.match;
        bool moving=!reset&&f.sample>old.sample;
        if(moving&&!layered&&!resumeMoving)moving=!strcmp(classify(&old,f),"read");
        U oldSample=old.sample;P oldTime=old.ms;
        old=f;s.last=f.ms;
        s.overheadDetached=false;
        if(!e)return;
        ++hits;
        U pos=live_radio::sourceClock(f,layered);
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
            const bool clocked=live_radio::usesStationClock(layered,*e,r);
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
        auto& t=s.ticket;
        const auto* anchor=ui&&e->kind<ui->display.anchors.size()?&ui->display.anchors[e->kind]:nullptr;
        const auto* style=anchor&&ui->display.custom(e->kind)?anchor:nullptr;
        const U cueStyle=(anchor&&anchor->language!=caption::Chinese?1u:0u)|(style&&style->rolling?2u:0u);
        const U trackEnd=live_radio::usesStationClock(layered,*e,r)?r.duration:0;
        if(resumeMoving&&t.line.token&&s.cueStyle==cueStyle&&s.cueTrackEnd==trackEnd&&
           catalog.current(*e,t.line,pos)){
            c=t.line;c.position=pos;
        }else if(!resolveCue(*e,pos,c,cueStyle,trackEnd))return;
        s.cueStyle=cueStyle;s.cueTrackEnd=trackEnd;
        if(e->kind>=2){c.station=r.station;c.track=e->track;}
        // During a short decoder stall the station clock can cross a lyric
        // boundary. Only an already presented line may survive that gap.
        if(e->kind==3&&!moving&&(!t.line.token||t.line.cue!=c.cue||
           (ui&&!ui->presenting(t.line.token))))return;
        if(!t.line.token||t.line.cue!=c.cue){
            t={};c.token=++serial;trace.event("candidate",c);++lines;
            s.resumeHud=false;
        }else{
            c.token=t.line.token;
            if(resumeMoving){
                t.resumedCue=true;
                s.resumeBinding=(P(1)<<63)|++meterSerial;
                // Requalify an already painted HUD cue at its verified
                // audio position. Queued or notified requests keep expiry.
                if(s.resumeHud&&style&&!t.done&&!t.noticeSent)t.deadline=0;
                if(t.deadline&&t.deadline<=f.ms)t.done=true;
                s.resumeHud=false;
            }
        }
        // An advancing decoder renews the short HUD lease. A stopped
        // decoder, station change or missing source cannot renew it.
        const bool renewRolling=!t.resumedCue||(!resumeMoving&&!t.done);
        if(moving&&renewRolling&&bool(c.rollingUntil)!=bool(t.line.rollingUntil)){
            t.deadline=0;t.done=false;
        }else if(moving&&renewRolling&&c.rollingUntil&&t.deadline<f.ms+250)t.deadline=0;
        t.observation={f.ms,c.token,sessionGeneration,t.observation.location()};
        t.line=std::move(c);options.push_back(&t);
    }
#ifdef LC_TEST
    U resumeLookups{},resumeResolves{};
#endif
    const cue::Entry* lookup(const Frame& f,bool layered){
#ifdef LC_TEST
        ++resumeLookups;
#endif
        return catalog.lookup(live_radio::key(f,layered));
    }
    bool resolveCue(const cue::Entry& entry,U pos,cue::Choice& c,U style,U trackEnd){
#ifdef LC_TEST
        ++resumeResolves;
#endif
        return catalog.resolve(entry,pos,c,style&1,style&2,trackEnd);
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
    template<class MixProbe=Mix>
    bool scan(std::vector<Ticket*>& options){
        // A scan without consumers makes earlier diagnostic samples stale.
        if(!trace.f&&!trace.tap)mixInactiveAt=trace.now;
        live_pool::PoolSnapshot snapshot;
        auto reader=[](P addr,auto& v){return read<Bucket::DecoderMeta>(addr,v);};
        if(!snapshot.load(base)){
            ++failures;
            for(auto& [index,s]:states)recoverReadMiss(s,options);
            return false;
        }
        MixProbe mix;bool sampled=false;live_pool::NodeWindow nodes;
        const auto& [pool,bits,types,banks]=snapshot;
        auto* stats=live_pool::activeProfile?&live_pool::activeProfile->nodes:nullptr;
        live_pool::NodeRuns runs(stats,pool.stride);
        auto active=snapshot.active();
        U j;
        while(active.next(j)){
            if(types.bytes[j]!=0)continue;
            P node=pool.base+P(j)*pool.stride;Block<0x200> n;
            if(stats)runs.add(j,node);
            using enum live_pool::ReadProfile::Decoder;
            live_pool::DecoderTimer early(BeforeObserve);
            auto detachHead=[&]{
                auto it=states.find(j);
                if(it!=states.end()&&it->second.prev.id.node==node)it->second.overheadDetached=true;
            };
            if(!nodes.get(pool,bits,types,j,n,live_pool::readBytes<Bucket::NodeWindow>)){
                auto it=states.find(j);
                if(it!=states.end()&&it->second.prev.id.node==node)recoverReadMiss(it->second,options);
                continue;
            }
            const bool known=n.at<P>(0)==base+0x65f4e20;
            if(stats){++stats->headers;stats->unknownVtable+=!known;}
            if(!known){detachHead();continue;}
            if(!n.at<P>(0x60)){
                auto it=states.find(j);
                if(it!=states.end()&&it->second.prev.id.node==node&&n.at<H>(8)==0xffff){
                    auto token=it->second.ticket.line.token;
                    Block<0xe0> again;
                    if(token&&it->second.ticket.line.kind<2){
                        live_pool::DecoderTimer timer(SilentRecheck);
                        if(reader(node,again)&&again.at<P>(0)==n.at<P>(0)&&
                       again.at<H>(8)==0xffff&&!again.at<P>(0x60)&&
                       again.at<P>(0x70)==n.at<P>(0x70)&&again.at<U>(0x68)==n.at<U>(0x68)&&
                       again.at<P>(0x40)==n.at<P>(0x40)&&again.at<U>(0xac)==n.at<U>(0xac))
                            noteSilent(j,n,ui&&ui->confirmed(token));
                    }
                }
                continue;
            }
            U ctrl=n.at<H>(0x34);Frame f{};
            auto fallback=[&]{
                live_pool::DecoderTimer timer(RetryFallback);
                retry(j,n,options);
            };
            const bool layered=ctrl<radio.slots.size()&&n.at<H>(0x6a)==1&&[&]{
                live_pool::DecoderTimer timer(Stem);
                return live_radio::stem(banks,node,trace.now,n,reader,f);
            }();
            if(!layered){
                f={};
                if(n.at<H>(0x78)!=1||![&]{
                    live_pool::DecoderTimer timer(Standalone);
                    return standalone(base,banks,node,trace.now,n,reader,f);
                }()){
                    fallback();continue;
                }
                if(!ready(f)){
                    if(!f.enabled||f.sample>=f.id.length)detachHead();
                    continue;
                }
            }
            auto link=[&]{
                live_pool::DecoderTimer timer(Route);
                return route(base,node,reader);
            }();
            if(link.paused<0){fallback();continue;}
            if(link.paused||link.control!=ctrl){
                if(auto it=states.find(j);it!=states.end()){
                    it->second.advanced=0;
                    it->second.overheadDetached=true;
                }
                continue;
            }
            if(layered){
                const auto prior=states.find(j);
                if(prior!=states.end()&&prior->second.resumePending){
                    live_pool::DecoderTimer timer(Route);
                    Block<0x78> current;
                    if(!reader(node+0x40,current)||current.at<P>(0)!=f.total||
                       current.at<P>(0x20)!=f.id.decoder||current.at<U>(0x28)!=n.at<U>(0x68)||
                       current.at<P>(0x30)!=f.id.clip||current.at<U>(0x6c)!=f.sample)continue;
                }
            }
            auto before=options.size();
            early.totals=nullptr;
            ++reads;observe(j,f,layered,ctrl,{},options,link.channel);
            if(options.size()!=before&&options.back()->line.kind==0&&(trace.f||trace.tap)){
                auto& state=states[j];
                auto& line=options.back()->line;
                if(state.mixed<mixInactiveAt||trace.now-state.mixed>=40||state.measuredToken!=line.token){
                    state.mixed=trace.now;state.measuredToken=line.token;
                    auto mixReader=[](P addr,auto& v){return read<Bucket::MixProbe>(addr,v);};
                    if(!sampled)sampled=mix.begin(base,mixReader);
                    if(!sampled){trace.event("route_unknown",line,j);continue;}
                    auto sends=mix.sample(f,line.token,meters,mixReader);
                    if(sends.empty())trace.event("route_unknown",line,j);
                    for(auto& a:sends){
                        trace.event(a.blocked?"route_blocked":"route_gain",line,a.hash,std::bit_cast<U>(a.target));
                        if(a.phaseClosed)trace.event(a.idle?"bus_idle":"bus_closed",line,a.hash,mix.tick);
                        if(a.source.rms>=0)trace.event("input_rms",line,a.input,std::bit_cast<U>(a.source.rms));
                    }
                }
            }
        }
        return true;
    }
    P nextRange{},nextGroupId{};
    // Same handle lookup used by the game's speech-context native (1.0.2.1).
    // Run only on the script tick. No new hook and no guessed voice/position join.
#ifdef LC_TEST
    static inline P(*testResolvePed)(P,const Handle&){};
#endif
    static P resolvePed(P image,const Handle& handle){
#ifdef LC_TEST
        return testResolvePed?testResolvePed(image,handle):0;
#else
        using Lookup=P(*)(const Handle*);
        __try{return reinterpret_cast<Lookup>(image+0x4372d0)(&handle);}
        __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
#endif
    }
    bool lookupChecked{},lookupReady{};
    static bool withinSpatialBudget(P start){
        const bool within=us()-start<3000;
        if(!within&&activeTickProfile)activeTickProfile->budget=true;
        return within;
    }
    bool nearbyActors(Handle player,P start,auto& snap,
                      const std::vector<std::pair<U,Source*>>& unlinked,
                      std::vector<spatial::Member>& active){
        if(!snap.ready||!snap.player.valid()||!withinSpatialBudget(start))return false;
        if(!lookupChecked){
            lookupChecked=true;
            constexpr std::array<B,22> signature={0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,
                0x53,0x48,0x83,0xec,0x38,0x48,0x83,0x39,0,0x0f,0x84,0x3f,1,0};
            std::array<B,signature.size()> actual{};
            lookupReady=read<Bucket::NearbyList>(base+0x4372d0,actual)&&actual==signature;
        }
        if(!lookupReady)return false;
        alignas(16) P result[8]{};
        query(0x8173b594dc070a03ull,{player.a,player.b,P(result),0xffffffff},0);
        P list=result[0],count{},after{};
        std::array<Handle,128> peds{};
        if(!list||!read<Bucket::NearbyList>(list+16,count)||!count||count>peds.size()||
           !live_pool::rpm<Bucket::NearbyList>(list+40,peds.data(),count*sizeof(Handle))||
           !read<Bucket::NearbyList>(list+16,after)||after!=count)return false;
        for(size_t i=0;i<count;++i){
            if(!withinSpatialBudget(start))return false;
            auto h=peds[i];
            auto prior=peds.begin()+i;
            if(!h.a||h==player||std::find(peds.begin(),prior,h)!=prior)continue;
            P ped=resolvePed(base,h);
            spatial::Member speaker{};
            // Scan every handle for competitors on the target slot. Bank and
            // ordinal are checked by independent() after it checks uniqueness.
            const auto matches=[&](const auto& source){return source.first==speaker.link.node;};
            if(!snap.participant(ped,speaker)||std::none_of(unlinked.begin(),unlinked.end(),matches))continue;
            if(!withinSpatialBudget(start))return false;
            if(one(0xd1f0e9882bd42914ull,{h.a,h.b})!=1||!withinSpatialBudget(start)||
               one(0xd225b15a307e896eull,{h.a,h.b})!=1||!withinSpatialBudget(start)||
               one(0xa05c61368d6f8dcaull,{h.a,h.b})!=1)continue;
            spatial::Member verified{};
            if(snap.participant(ped,verified)&&verified==speaker&&withinSpatialBudget(start)&&resolvePed(base,h)==ped)
                active.push_back(verified);
        }
        return withinSpatialBudget(start);
    }
    static void setLocation(Ticket& ticket,std::optional<capture::LocationSnapshot> location){
        const auto& observed=ticket.observation;
        if(observed.token())
            ticket.observation={observed.observedMs(),observed.token(),observed.generation(),location};
    }
    // Recheck member identity independently of trace availability.
    void observeSpatial(Handle player,const std::vector<Ticket*>& options,std::vector<GroupLog>* logs=nullptr,
                        bool overheadEnabled=false){
        bool npc=false,broadcast=false;
        auto due=[&](const Source& s){
            const auto& t=s.ticket;
            return s.monitor==trace.now&&t.line.kind==1&&t.line.token&&!t.done&&
                   (s.partyToken!=t.line.token||trace.now-s.partyAt>=125)&&
                   std::find(options.begin(),options.end(),&t)!=options.end();
        };
        for(auto& [j,s]:states){
            bool watch=s.ticket.line.kind==1&&s.ticket.line.token&&!s.ticket.done&&
                std::find(options.begin(),options.end(),&s.ticket)!=options.end();
            pedpos::watch(j,watch?s.observationToken():0);
            npc|=due(s);
            if(!s.match||s.match->kind<2||s.match->kind>3)continue;
            bool visibleOption=std::find(options.begin(),options.end(),&s.ticket)!=options.end();
            if(s.monitor!=trace.now&&!visibleOption)continue;
            broadcast|=trace.now>=nextRange||!s.rangeAt||s.rangeStation!=s.station||
                   s.rangeControl!=s.control||s.range.expired(trace.now);
        }
        if(!npc&&!broadcast)return;
        const bool measured=profiling();
        const P diagnosticStart=measured?diagnosticUs():0;
        P start=us();
        auto xyz=query(overhead_probe::entityCoords,{player.a,player.b,1},2);
        spatial::Point pos{std::bit_cast<float>(U(xyz.a)),std::bit_cast<float>(U(xyz.a>>32)),
                           std::bit_cast<float>(U(xyz.b))};
        if(!pos.valid()||(!xyz.a&&!U(xyz.b)))pos.x=NAN;
        listener=pos;listenerAt=trace.now;
        auto reader=[&](P addr,auto& value,size_t size=0){
            return withinSpatialBudget(start)&&live_pool::readBytes<Bucket::Spatial>(addr,&value,size?size:sizeof value);
        };
        spatial::Snapshot<decltype(reader)> snap{base,reader,pos};
        std::vector<std::pair<U,Source*>> unlinked;
        if(npc){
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
                const bool verified=!strcmp(result.status,"npc_unique")||!strcmp(result.status,"npc_no_pair")||
                    !strcmp(result.status,"npc_provisional");
                setLocation(s.ticket,s.ticket.observation.token()&&verified?std::optional{capture::LocationSnapshot{
                    trace.now,result.person,result.personal}}:std::nullopt);
                if(overheadEnabled){
                    if(s.overheadToken!=s.ticket.line.token){
                        s.overheadToken=s.ticket.line.token;
                        s.overheadPool=NA;
                        s.overheadVerified=0;
                    }
                    if(verified&&result.person!=NA){
                        s.overheadPool=result.person;
                        s.overheadVerified=trace.now;
                    }
                }
                if((overheadEnabled||(!s.ticket.named&&!s.ticket.actor))&&
                   (!strcmp(result.status,"npc_unlinked")||!strcmp(result.status,"npc_partial")))
                    unlinked.emplace_back(j,&s);
                GroupLog entry{&s,j,result};
                if(logs)logs->push_back(entry);else reportGroup(entry);
            }
        }
        bool needPosition=false;
        if(broadcast){
            nextRange=trace.now+100;
            for(auto& [j,s]:states){
                if(!s.match||s.match->kind<2||s.match->kind>3)continue;
                if(s.monitor!=trace.now&&std::find(options.begin(),options.end(),&s.ticket)==options.end())continue;
                spatial::Range r{NA,0,1};
                if(s.control<radio.slots.size()){
                    if(trace.f||trace.tap)radio.ensureStations<true>(base,failures);
                    else radio.ensureStations(base,failures);
                    auto& x=radio.slots[s.control];
                    if(!x.duplicate&&x.data.station==s.station&&x.object&&snap.same(x.address,x.object)){
                        r=snap.range(x.object,s.control);
                        if(!snap.same(x.address,x.object))r={NA,0,1};
                    }
                }
                if(r.missing&&!withinSpatialBudget(start))r.reason=receiver::ReadLimit;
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
        if(!unlinked.empty()&&nearbyActors(player,start,snap,unlinked,active)){
            for(auto [node,source]:unlinked){
                const P actor=snap.independent(active,node,source->prev.id);
                if(overheadEnabled&&actor&&source->overheadPool==NA)
                    source->overheadPool=U(actor-1);
                if(!source->ticket.named&&!source->ticket.actor&&actor){
                    source->ticket.actor=actor;
                    setLocation(source->ticket,capture::LocationSnapshot{trace.now,U(actor-1),NA});
                    trace.event("npc_actor",source->ticket.line,node,actor);
                }
            }
        }
        if(measured){
            const P elapsed=diagnosticUs()-diagnosticStart;
            if(activeTickProfile&&elapsed>=3000)activeTickProfile->budget=true;
            trace.event("spatial_us",{},(npc?1:0)|(broadcast?2:0),elapsed);
        }
    }
    overhead::Routing routeOverhead(const std::vector<Ticket*>& options,const vise_host_api_v1& api,Handle player={}){
        constexpr P transientGrace=350;
        overhead::Routing routing;
        const auto& style=ui->display.anchors[1];
        auto* diagnostics=trace.f||trace.tap?&trace:nullptr;
        const unsigned mode=unsigned(style.overhead)|(unsigned(style.custom)<<2)|(unsigned(style.notification)<<3);
        if(overheadMode&&overheadMode!=mode){
            overheadTracker.clear(diagnostics);
            ui->clearHeads();
        }
        overheadMode=mode;
        std::vector<overhead::CandidateInput> candidates;
        const auto now=trace.now;
        for(auto& [node,s]:states){
            const auto& t=s.ticket;
            if(!activePed(t,now)||!NativeDialogue::hasSelectedLanguage(t.line,style.language)||
               std::find(options.begin(),options.end(),&t)==options.end())continue;
            const bool barEligible=selectable(t,now);
            const auto* binding=overheadTracker.binding(t.line.token);
            if(s.overheadToken!=t.line.token||s.overheadPool==NA||(!binding&&now-s.partyAt>250)){
                if(style.overheadOnly()||!barEligible)routing.hidden.push_back(t.line.token);
                continue;
            }
            if(s.silentRun||(binding&&binding->held)){
                routing.hidden.push_back(t.line.token);
                continue;
            }
            const auto deadline=now+(t.line.end-t.line.position);
            candidates.push_back({t.line.token,t.observation.generation(),
                t.deadline?std::min(t.deadline,deadline):deadline,t.line.cue,s.overheadPool,node,s.prev.id,
                barEligible,s.overheadDetached||(!binding&&s.monitor!=now),
                s.pedPower,s.pedToken==t.line.token&&s.pedAt&&now-s.pedAt<=120,
                false,ui->presentingBar(t.line.token)});
        }
        // The dialogue cache contains only staged rows. Require HUD confirmation
        // before retaining a ticket whose decoder no longer supplies an option.
        for(const auto& head:ui->headTickets()){
            const auto& t=head.ticket;
            if(!NativeDialogue::hasSelectedLanguage(t.line,style.language))continue;
            const auto* binding=overheadTracker.binding(t.line.token);
            if(!binding||t.deadline<=now)continue;
            const auto source=states.find(binding->node);
            if(source!=states.end()){
                const auto& s=source->second;
                if(s.ticket.line.token!=t.line.token||s.overheadDetached||
                   (s.overheadToken==t.line.token&&s.overheadPool!=binding->poolId))continue;
                if(!binding->held&&!s.silentRun&&s.overheadReturned!=t.line.token&&
                   (s.monitor==now||std::find(options.begin(),options.end(),&s.ticket)!=options.end()))continue;
                if(s.ticket.done&&s.overheadReturned!=t.line.token)continue;
            }
            if(!ui->confirmedHead(head))continue;
            auto held=*binding;
            held.barEligible=false;held.held=true;
            held.deadlineMs=std::min(held.deadlineMs,t.deadline);
            candidates.push_back(held);
        }
        if(!candidates.empty()&&player.a&&listenerAt!=now){
            const auto call=overhead_probe::invoke(api,overhead_probe::entityCoords,{player.a,player.b,1});
            if(call.result(2)==overhead_probe::True&&overhead_probe::useful(call.vector())){
                listener=call.vector();listenerAt=now;
            }
        }
        const auto pos=listenerAt==now?listener:spatial::Point{NAN,0,0};
        auto reader=[](P address,auto& value){return read<Bucket::OverheadWorld>(address,value);};
        const cue::Choice unused{};
        lastOverheadRefresh=now;
        overheadTracker.update({true,style.overheadDistance,1.f,style.overheadOnly()},now,sessionGeneration,
            candidates,pos,api,[&](const overhead::CandidateInput& line)->overhead::Position{
                const overhead_probe::Target target{unused,line.poolId,line.node,line.playback};
                const auto sample=overhead_probe::entityPosition(base,line.poolId,reader,line.held?nullptr:&target);
                using enum overhead_probe::Binding;
                if(sample.binding==EntityGone)return {std::nullopt,overhead::Drop::EntityGone};
                if(sample.binding==PlaybackChanged)return {std::nullopt,overhead::Drop::Detached};
                if(line.held)return {sample.point,overhead::Drop::WorldMiss,sample.entity};
                auto& s=states.at(line.node);
                if(sample.binding==Current){
                    s.overheadVerified=now;
                    return {sample.point,overhead::Drop::WorldMiss,sample.entity};
                }
                if(!s.overheadVerified||now-s.overheadVerified>transientGrace){
                    if(sample.entity)return {std::nullopt,overhead::Drop::Detached};
                    return {std::nullopt};
                }
                if(!overheadTracker.binding(line.token))return {std::nullopt};
                return {sample.point,overhead::Drop::WorldMiss,sample.entity};
            },diagnostics);
        routing.slots=overheadTracker.snapshots();
        for(const auto& input:candidates){
            if(overheadTracker.placement(input)==overhead::Placement::Hidden)routing.hidden.push_back(input.token);
            if(overheadTracker.retained(input.token))routing.retainedHeads.push_back(input.token);
            if(input.held)routing.heldHeads.push_back(input.token);
        }
        return routing;
    }
    void refreshOverhead(P now,const vise_host_api_v1& api){
        AuxiliaryScope measured(profiling()?&refreshProfile:nullptr);
        lastOverheadRefresh=now;
        const auto entityWorld=[&](U poolId){
            const auto sample=overhead_probe::entityPosition(base,poolId,[](P address,auto& value){
                return read<Bucket::OverheadWorld>(address,value);
            });
            return overhead::Position{sample.point,overhead::Drop::WorldMiss,sample.entity};
        };
        if(overheadTracker.refreshPositions(now,api,entityWorld))
            ui->display.updateOverheadPositions(overheadTracker.snapshots());
    }
    void tick(const fs::path& root,P image,P now,bool diagnostics=false){
        if(disabled)return;
        if(now-lastScan<20){
            if(initialized&&!playback.holding()&&overheadActive&&ui&&ui->display.overheadAvailable()&&base==image&&
               overheadTracker.hasVisible()&&now>=lastOverheadRefresh+4){
                if(const auto* api=liveHost())refreshOverhead(now,*api);
            }
            return;
        }
        const bool profileRequested=profiling()||(!initialized&&diagnostics);
        const P began=profileRequested?diagnosticUs():0;
        std::optional<perf::Sample> sample;
        if(profileRequested&&sampleStages){
            if(!samples.hz)samples.hz=perf::frequency();
            if(samples.hz){
                sample.emplace();
                sample->qpc=perf::counter();
                sample->cpuUs=cpu();
            }
        }
        previousScan=lastScan;lastScan=trace.now=now;
        if(!initialized){
            initialized=true;base=image;
            if(diagnostics)trace.open(root/L"leonida-diagnostics",now);
            if(!catalog.loaded()){
                disabled=true;trace.event("catalog_error");return;
            }
            if(!ui)
                ui=std::make_unique<NativeDialogue>(liveHost());
            ui->display.setHudProfiling(diagnostics&&profiling(),sampleStages);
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
            static P generation{};
            sessionGeneration=++generation;
#ifndef LC_TEST
            // A quick reload can still see the last session's meter and
            // position samples. Never reuse their ticket or run identifiers.
            serial=meterSerial=((sessionGeneration-1) << 32);
            hookStatus=level::start(image);
            if(!hookStatus)trace.event("ped_position_init",{},0,pedpos::start(image));
            for(U i=0;i<4;i++){
                cue::Choice id;id.kind=i;
                trace.event("level_init",id,hookStatus,U(-thresholds[i].db));
            }
#endif
        }
        const bool profilingEnabled=profiling();
        if(profilingEnabled&&profileSummary!=summary){
            profile={};
            profileSummary=summary;
        }
        ProfileScope profiling(profilingEnabled?&profile:nullptr);
        if(sample&&profilingEnabled){
            const ReadCost before(profile.reads);
            sample->rpmCalls=before.calls;
            sample->rpmUs=before.elapsedUs;
            std::copy_n(profile.stageUs+1,sample->stages.size(),sample->stages.begin());
            profile.budget=false;
        }
        auto finish=[&]{
            if(profilingEnabled){
                const P hud=ui->display.takeHudElapsed();
                hudWindowUs+=hud;
                if(sample){
                    const ReadCost after(profile.reads);
                    sample->rpmCalls=after.calls-sample->rpmCalls;
                    sample->rpmUs=after.elapsedUs-sample->rpmUs;
                    for(size_t i=0;i<sample->stages.size();++i)
                        sample->stages[i]=profile.stageUs[i+1]-sample->stages[i];
                    sample->hudUs=hud;
                    sample->budget=profile.budget;
                    sample->hud=ui->display.takeHudStats();
                }
            }
            reportTick(began,now,diagnostics,profilingEnabled);
            if(sample&&profilingEnabled){
                const P end=perf::counter(),cpuEnd=cpu();
                sample->wallUs=perf::micros(end-sample->qpc,samples.hz);
                sample->cpuUs=cpuEnd>=sample->cpuUs?cpuEnd-sample->cpuUs:0;
                samples.push(*sample);
            }
        };
        if(diagnostics){
            ui->display.drainHud(trace);
            if(trace.f)brief.poll(base,now,[](P p,auto& v){return read(p,v);},trace);
        }
        std::vector<Ticket*> options;
        const auto state=samplePlayback();
        using enum PlaybackGate::State;
        if(state==repeated||state==waiting){
            finish();
            return;
        }
        if(state!=advancing){
            suspendSources(state==boundary);
            {
                StageTimer timer(UiTick);
                ui->tick(options,trace,/*lyricsResolved=*/true);
            }
            finish();
            return;
        }
        const Handle subject=playback.player();
        // A callback gap may contain no script work at all. Only retain
        // candidates when game time also shows a short interval across it.
        if(lastActiveScan&&now-lastActiveScan>150&&playback.elapsed()-lastGameScan<=100&&!sourcesSuspended){
            suspendSources(false);
            StageTimer timer(UiTick);
            ui->tick(options,trace,/*lyricsResolved=*/true);
        }
        sourcesSuspended=false;
        ui->setPaused(false);
        bool sampledPool;
        {
            StageTimer timer(ScanRetain);
            radio.stations();sampledPool=scan(options);retainProgram(options);
        }
        if(sampledPool){
            lastGameScan=playback.elapsed();
            lastActiveScan=now;
        }
        {
            StageTimer timer(Selection);
            for(auto it=states.begin();it!=states.end();)
                if(now-it->second.last>600||
                   (sampledPool&&it->second.resumePending&&it->second.last!=now)){
                    pedpos::watch(it->first,0);
                    it=states.erase(it);
                }else ++it;
        }
        const auto& npcStyle=ui->display.anchors[1];
        std::erase_if(options,[&](const auto* ticket){
            const auto& line=ticket->line;
            return !NativeDialogue::hasSelectedLanguage(line,ui->display.anchors[line.kind].language);
        });
        const bool overheadEnabled=subject.a&&npcStyle.overhead&&liveHost()&&ui->display.overheadAvailable();
        applyLevels(options,subject,overheadEnabled);
        if(overheadEnabled){
            const auto routing=[&]{
                StageTimer timer(Overhead);
                overheadActive=true;
                return routeOverhead(options,*liveHost(),subject);
            }();
            {
                StageTimer timer(Selection);
                chooseParty(options,&routing);
                chooseBroadcast(options);
            }
            StageTimer timer(UiTick);
            ui->tick(options,trace,/*lyricsResolved=*/true,&routing);
        }else{
            if(overheadActive){
                StageTimer timer(Overhead);
                overheadTracker.clear();
                overheadActive=false;
                overheadMode=0;
                for(auto& [node,s]:states)s.overheadToken=0;
                ui->clearHeads();
            }
            StageTimer timer(UiTick);
            ui->tick(options,trace,/*lyricsResolved=*/true);
        }
        finish();
    }
    void reportTick(P began,P now,bool diagnostics,bool profilingEnabled){
        if(profilingEnabled){
            const P elapsed=diagnosticUs()-began;
            peak=std::max(peak,elapsed);cost+=elapsed;++scans;
        }
        if(now-summary>=5000){
            if(profilingEnabled){
                if(pedpos::faults)trace.event("ped_position_fault",{},0,pedpos::faults.load());
                if(diagnostics)trace.event("meter_state",{},level::running.load()?1u:0u,hookStatus);
                trace.event("scans_us",{},scans,cost);trace.event("peak_us",{},failures,peak);
                trace.event("sources_matched",{},reads,hits);trace.event("advances_lines",{},progress,lines);
                radio.reportStats(trace);
                const ReadCost scan(profile.reads);
                trace.event("scan_non_rpm_us",{},scans,cost-std::min(cost,scan.elapsedUs));
                trace.event("hud_callback_us",{},0,hudWindowUs);
                profile.report(trace);
                refreshProfile.report(trace,"overhead_refresh_us","overhead_refresh_rpm_calls",
                                      "overhead_refresh_rpm_us","overhead_refresh_non_rpm_us");
                probeProfile.report(trace,"overhead_probe_us","overhead_probe_rpm_calls",
                                    "overhead_probe_rpm_us","overhead_probe_non_rpm_us");
                profile={};
                profileSummary=now;
            }else{
                radio.reportStats(trace);
                if(refreshProfile.count)refreshProfile={};
                if(probeProfile.count)probeProfile={};
            }
            hudWindowUs=0;
            scans=reads=hits=progress=lines=failures=0;peak=cost=0;summary=now;
        }
    }
};
}
