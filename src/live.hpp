#pragma once
#include "game_offsets.hpp"
#include "live_selection.hpp"
#include "brief.hpp"
#include "dialogue.hpp"
#include "host.hpp"
#include "live_hooks.hpp"
#include "playback_gate.hpp"
#include "perf_ring.hpp"
#include <initializer_list>

namespace lc {
struct Live : LiveSelection<NativeDialogue::Ticket> {
private:
    HostBinding api_;
public:
    Live()=default;
    explicit Live(const vise_host_api_v1* api):api_(api){}
    const vise_host_api_v1* hostApi()const noexcept{return api_.get();}
    void clearHost()noexcept{api_.clear();}
    cue::Catalog catalog;
    bool projectionFilterEnabled=true;
    BriefProbe brief;
    std::unique_ptr<NativeDialogue> ui;
    overhead::Tracker overheadTracker;
    bool overheadActive{};
    unsigned overheadMode{};
    struct Lyrics3DLive {
        caption::lyrics3d::State world;
        std::array<std::shared_ptr<const caption::Line>,caption::lyrics3d::State::maxSlots> text;
        P token{},refreshed{},lastActiveMs{};
        Handle player{};
        bool nearReceiver{};
        bool bottomTranslation{};
    };
    std::unique_ptr<Lyrics3DLive> lyrics3d;
    caption::lyrics3d::CameraCutTracker lyrics3dCamera;
    struct Lyrics3DDiagnostics {
        struct State {
            P token{};
            U flags{};
            P detail{};
            bool operator==(const State&)const=default;
        };
        struct Stage {
            std::optional<State> previous;
            P loggedAt{};
            bool report(P now,State state,bool abnormal=false){
                if(previous==state&&(!abnormal||now-loggedAt<1000))return false;
                previous=state;
                loggedAt=now;
                return true;
            }
        };
        Stage playback,telemetry,refreshTelemetry,route,selection,world,publication,hud;
        Stage hudFailure;
        P failuresReported{},hudSize{};
    };
    std::unique_ptr<Lyrics3DDiagnostics> lyrics3dDiagnostics;
    void enableLyrics3DDiagnostics(){
        lyrics3dDiagnostics=std::make_unique<Lyrics3DDiagnostics>();
        ui->display.enableLyrics3DDiagnostics();
    }
    void logLyrics3D(Lyrics3DDiagnostics::Stage& stage,const char* event,
                     Lyrics3DDiagnostics::State state,bool abnormal=false);
    void logLyrics3DWorld();
    void logLyrics3DHud();

    Meters meters{};
    PlaybackGate playback;
    P lastGameScan{},lastActiveScan{};
    bool sourcesSuspended{};
    P resumeWorldToken{},requalifyWorldToken{};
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
            for(U i=0;i<n.wideBatches.size();++i)trace.event("node_wide_batch_slots",{},i+5,n.wideBatches[i]);
            trace.event("node_bridged_gaps",{},0,n.bridgedGaps);
            trace.event("node_stride_range",{},n.minStride,n.maxStride);
            trace.event("node_batch_span_range",{},U(n.minSpan),n.maxSpan);
            trace.event("node_batch_bytes",{},0,n.batchBytes);
            trace.event("node_fallback_reads",{},0,n.singleFallback);
            trace.event("node_unknown_vtable",{},U(n.headers),n.unknownVtable);
            trace.event("scan_filtered",{},0,n.filtered);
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
        static std::optional<Handle> queryWith(const vise_host_api_v1* api,P hash,std::initializer_list<P> args,U count){
        if(!api)return {};
        vise_native_ctx_v1 c{sizeof c,U(args.size())};
        std::copy(args.begin(),args.end(),c.args);
        const auto status=[&]{
            StageTimer timer(NativeQuery);
            return api->invoke_native(api->ctx,hash,&c);
        }();
        if(status!=VISE_OK||c.return_count<count)return {};
        return Handle{c.returns[0],c.returns[1]};
    }
    std::optional<Handle> nativeResult(P hash,std::initializer_list<P> args={},U count=1)const{
        return queryWith(hostApi(),hash,args,count);
    }
    static Handle nativeHandle(std::optional<Handle> result,U count){
        return result.value_or(Handle{count==1?P(NA):0,0});
    }
    Handle nativeQuery(P hash,std::initializer_list<P> args={},U count=1)const{
        return nativeHandle(nativeResult(hash,args,count),count);
    }
    U nativeOne(P hash,std::initializer_list<P> args={})const{return U(nativeQuery(hash,args).a);}
#ifdef LC_TEST
    static std::optional<Handle> queryResult(P hash,std::initializer_list<P> args={},U count=1){
        return queryWith(liveHost(),hash,args,count);
    }
    static Handle query(P hash,std::initializer_list<P> args={},U count=1){
        return nativeHandle(queryResult(hash,args,count),count);
    }
    static U one(P hash,std::initializer_list<P> args={}){return U(query(hash,args).a);}
#endif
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
        const auto loading=nativeResult(0x6f9a64f38e2b40a7ull);
        if(!loading||U(loading->a)>1)return unavailable();
        if(U(loading->a))return invalid();
        const auto ped=nativeResult(0x6471f11ff69d8a77ull,{},2);
        if(!ped)return unavailable();
        if(!ped->a)return invalid();
        const auto exists=nativeResult(0xd1f0e9882bd42914ull,{ped->a,ped->b});
        if(!exists||U(exists->a)>1)return unavailable();
        if(!U(exists->a))return invalid();
        const bool replaced=playback.player().a&&playback.player()!=*ped;
        if(replaced)playback.reset();
        const auto frame=nativeResult(0x030eff3e882056a7ull);
        const auto timer=nativeResult(0x582c0998b0981713ull);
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
        if(lyrics3d){
            if(discard)clearLyrics3D();
            else finishLyrics3D();
        }
        if(!discard&&sourcesSuspended)return;
        sourcesSuspended=true;
        resumeWorldToken=discard||!ui?0:ui->display.lastDrawnLyrics3D();
        requalifyWorldToken=0;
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
                (ui&&s.ticket.line.token&&ui->display.visible2D(s.ticket.line.token));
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
        auto query=[this](P hash,std::initializer_list<P> args){return nativeOne(hash,args);};
        if(trace.f||trace.tap)return radio.resolveStation<true>(base,failures,ctrl,query);
        return radio.resolveStation(base,failures,ctrl,query);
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
    void observe(U j,const Frame& f,bool layered,U control,Radio r,std::vector<Ticket*>& options,U routeChannel=NA);
#ifdef LC_TEST
    U resumeLookups{},resumeResolves{};
#endif
    const cue::Entry* lookup(const Frame& f,bool layered);
    bool resolveCue(const cue::Entry& entry,U pos,cue::Choice& c,U style,U trackEnd);
    // Bridge an inconclusive read for an existing line only. This cannot create
    // a candidate, extend a deadline, or overrule pause, seek, reuse or stop.
    static bool mayHold(const Source& s,const Radio& r,P now);
    static bool recoverPosition(Ticket& ticket,P now);
    void retry(U j,const Block<game_offsets::node::snapshot_span>& n,std::vector<Ticket*>& options);
    // Keep an already verified program across a short decoder hand-off only.
    // Never start a track from the station clock or advance it with wall time.
    void retainProgram(std::vector<Ticket*>& options);
    // A type-0 node with no output buffer can keep counting samples.
    // Follow that identity for deduplication only. Never submit from this path.
    bool noteSilent(U j,const Block<game_offsets::node::snapshot_span>& n,bool confirmed);
    // Only an inconclusive read can use this path. An inactive slot, paused
    // route, changed resource or real end must still clear the row immediately.
    void recoverReadMiss(Source& s,std::vector<Ticket*>& options);
    template<class MixProbe=Mix>
    bool scan(std::vector<Ticket*>& options);
    P nextRange{},nextGroupId{};
    // Same handle lookup used by the game's speech-context native (1.0.2.1).
    // Run only on the script tick. No new hook and no guessed voice/position join.
#ifdef LC_TEST
    static inline P(*testResolvePed)(P,const Handle&){};
#endif
    static P resolvePed(P image,const Handle& handle);
    bool lookupChecked{},lookupReady{};
    static bool withinSpatialBudget(P start);
    bool nearbyActors(Handle player,P start,auto& snap,
                      const std::vector<std::pair<U,Source*>>& unlinked,
                      std::vector<spatial::Member>& active);
    static void setLocation(Ticket& ticket,std::optional<capture::LocationSnapshot> location);
    // Recheck member identity independently of trace availability.
    void observeSpatial(Handle player,const std::vector<Ticket*>& options,std::vector<GroupLog>* logs=nullptr,
                        bool overheadEnabled=false);
    overhead::Routing routeOverhead(const std::vector<Ticket*>& options,const vise_host_api_v1& api,Handle player={});
    void refreshOverhead(P now,const vise_host_api_v1& api);
    void finishLyrics3D();
    void clearLyrics3D();
    void refreshLyrics3D(P now);
    void publishLyrics3D(P now,const vise_host_api_v1& api,const caption::lyrics3d::TelemetrySample& telemetry);
    void tickDialogue(std::vector<Ticket*>& options,P now,const overhead::Routing* routing=nullptr);
    void tick(const fs::path& root,P image,P now,bool diagnostics=false);
    void reportTick(P began,P now,bool diagnostics,bool profilingEnabled);
};
}

#include "live_sources.hpp"
#include "live_spatial.hpp"
#include "live_tick.hpp"
