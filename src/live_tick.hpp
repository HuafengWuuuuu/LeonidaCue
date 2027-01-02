#pragma once
#include "live.hpp"

namespace lc {
inline void Live::logLyrics3D(Lyrics3DDiagnostics::Stage& stage,const char* event,
                              Lyrics3DDiagnostics::State state,bool abnormal){
    if(!stage.report(trace.now,state,abnormal))return;
    cue::Choice id;
    id.kind=3;
    id.token=state.token;
    trace.event(event,id,state.flags,state.detail);
}

inline void Live::logLyrics3DWorld(){
    const auto lines=lyrics3d?lyrics3d->world.lines():std::span<const caption::lyrics3d::LineInstance>{};
    const P active=lyrics3d?lyrics3d->token:0;
    U fading{};
    for(size_t i=0;i<lines.size();++i)if(lines[i].fading)fading|=1u<<i;
    if(!lyrics3dDiagnostics->world.report(trace.now,{active,U(lines.size()),fading}))return;
    cue::Choice id;
    id.kind=3;
    id.token=active;
    trace.event("lyrics3d_world",id,U(lines.size()),fading);
    for(size_t i=0;i<lines.size();++i){
        id.token=lines[i].token;
        trace.event("lyrics3d_world_slot",id,U(i),lines[i].fading);
    }
}

inline void Live::logLyrics3DHud(){
    auto& diag=*lyrics3dDiagnostics;
    const auto hud=ui->display.lyrics3DHudStatus();
    // Keep the original nibbles and encode slots 5–6 above the existing flags.
    const auto mask=[](U slots,unsigned stage){
        return ((slots&15u)<<(4*stage))|((slots>>4)<<(16+2*stage));
    };
    const U stages=mask(hud.stages.prepared,0)|mask(hud.stages.quad,1)|mask(hud.stages.drawn,2)|
        (U(hud.parked)<<12)|(U(hud.renderedGeneration!=0)<<13)|(U(hud.stages.failures!=0)<<14);
    const P size=P(U(hud.vw))<<32|U(hud.vh);
    const bool wake=diag.hud.previous&&diag.hud.previous->detail!=hud.wakeCount;
    const bool resize=diag.hudSize!=size;
    diag.hudSize=size;
    if(diag.hud.report(trace.now,{hud.activeToken,stages,hud.wakeCount})||resize){
        cue::Choice id;
        id.kind=3;
        id.token=hud.activeToken;
        trace.event("lyrics3d_hud",id,stages,size);
        trace.event("lyrics3d_hud_frame",id,U(hud.renderedGeneration),hud.generation);
        if(wake)trace.event("lyrics3d_wake_hud",id,0,hud.wakeCount);
    }
    if(hud.failureCount>diag.failuresReported&&diag.hudFailure.report(trace.now,{},true)){
        cue::Choice id;
        id.kind=3;
        id.token=hud.activeToken;
        trace.event("lyrics3d_draw_failure",id,stages,hud.failureCount);
        diag.failuresReported=hud.failureCount;
    }
}

namespace lyrics3d_diagnostics {
// Preserve the original 16-bit masks in flags. Extended native bits occupy
// bits 16–31 and 32–47 of value, above visibility and route.
inline U nativeMasks(const caption::lyrics3d::TelemetryNativeResults& results){
    return (results.succeeded&0xffffu)|((results.failed&0xffffu)<<16);
}
inline P visibility(const caption::lyrics3d::TelemetrySample& telemetry,
                    const caption::lyrics3d::TelemetryNativeResults& results){
    return P(telemetry.valid)|(P(telemetry.gameplayVisible)<<1)|(P(telemetry.personalRadioActive())<<2)|
        P(results.succeeded&0xffff0000u)|(P(results.failed&0xffff0000u)<<16);
}
}
inline void Live::finishLyrics3D(){
    if(lyrics3d->token){
        lyrics3d->world.finish(std::exchange(lyrics3d->token,0));
        if(lyrics3dDiagnostics)logLyrics3DWorld();
    }
}

inline bool pendingLyrics3DPlacement(const caption::lyrics3d::State& state){
    return std::ranges::any_of(state.lines(),[](const auto& line){return !line.placementLocked;});
}

inline void Live::clearLyrics3D(){
    lyrics3dCamera.observe(caption::lyrics3d::CameraSource::None,{});
    if(!lyrics3d)return;
    lyrics3d.reset();
    ui->display.clearLyrics3D();
    if(lyrics3dDiagnostics){
        logLyrics3DWorld();
        logLyrics3D(lyrics3dDiagnostics->publication,"lyrics3d_publish",{});
    }
}

inline void Live::publishLyrics3D(P observed,const vise_host_api_v1& api,
                                 const caption::lyrics3d::TelemetrySample& telemetry){
    using namespace caption::lyrics3d;
    auto& active=*lyrics3d;
    const auto& style=ui->display.anchors[3];
    auto cfg=style.lyrics3d;
    cfg.visualStyle=StyleClassic;
    cfg.clamp();
    const auto lines=active.world.lines();
    if(lines.empty()){
        // Keep the admitted token until selection changes, even if its
        // timed fade has already ended.
        if(!active.token)clearLyrics3D();
        else{
            ui->display.clearLyrics3D();
            if(lyrics3dDiagnostics){
                logLyrics3DWorld();
                logLyrics3D(lyrics3dDiagnostics->publication,"lyrics3d_publish",{});
            }
        }
        return;
    }
    const auto metrics=ui->display.lyrics3DFeedback();
    CaptionDisplay::Lyrics3DFrame frame;
    frame.vw=metrics.vw;
    frame.vh=metrics.vh;
    frame.until=observed+250;
    frame.activeToken=active.token;
    frame.style=style;
    frame.style.lyrics3d.visualStyle=cfg.visualStyle;
    frame.camera=telemetry.camera;
    frame.hasCamera=true;
    const PlacementProjection projection{telemetry.camera,float(frame.vw),float(frame.vh)};
    const float scale=style.lyrics3dStyle.scale*.01f;
    const bool spatial=caption::lyrics3DRequestedLayout(style)!=WordLayout::InLine;
    for(std::size_t index=0;index<lines.size();++index){
        const auto& line=lines[index];
        auto text=std::ranges::find_if(active.text,[&](const auto& entry){return entry&&entry->token==line.token;});
        if(text==active.text.end())continue;
        const auto source=std::ranges::find(metrics.sources,line.token,&caption::Lyrics3DMetrics::Source::token);
        const bool validSource=source!=metrics.sources.end()&&source->width>0&&source->height>0;
        if(validSource&&!line.placementLocked){
            const auto groundZ=cfg.aboveGround&&!source->drawn?probeLyrics3DGround(api,line.pos):std::nullopt;
            placeFirstLyrics3D(active.world,index,projection,cfg,telemetry.placementCenter(),
                               telemetry.inVehicle,telemetry.ordinaryThirdPerson(),
                               float(source->width),float(source->height),scale,source->drawn,groundZ);
        }
        const auto pose=line.animatedPose(cfg);
        auto& item=frame.items[frame.count++];
        const float rangeAlpha=pose.distanceAlpha(telemetry.camera,cfg);
        item={line.token,*text,{},line.alpha(cfg)*rangeAlpha,observed,
              line.ageSec,line.durationSec,line.fading,line.fadeAgeSec,
              pose.pos,pose.planeRight,pose.planeUp,pose.planeNormal,true,line.windingRevision,active.world.cameraEpoch()};
        if(spatial&&line.placementLocked){
            item.lockedPlane=line;
            if(cfg.avoidEntityOverlap)
                item.protection=projection.protection(telemetry.placementCenter(),telemetry.inVehicle,
                                                      telemetry.ordinaryThirdPerson());
        }
        if(item.alpha>0.005f&&validSource){
            const auto world=visibleQuadWorld(pose,float(source->width),float(source->height),scale,cfg);
            if(world)item.quad=projection.quad(*world,cfg.stayOnScreen);
        }
    }
    if(lyrics3dDiagnostics){
        logLyrics3DWorld();
        U quad{};
        for(size_t i=0;i<frame.count;++i)if(frame.items[i].quad.valid)quad|=1u<<i;
        logLyrics3D(lyrics3dDiagnostics->publication,"lyrics3d_publish",
                    {frame.activeToken,U(frame.count)|(quad<<4),P(U(frame.vw))<<32|U(frame.vh)});
    }
    ui->display.publishLyrics3D(std::move(frame));
}

inline void Live::refreshLyrics3D(P now){
    using namespace caption::lyrics3d;
    if(!lyrics3d)return;
    const auto& anchor=ui->display.anchors[3];
    auto cfg=anchor.lyrics3d;
    cfg.visualStyle=StyleClassic;
    const auto* api=hostApi();
    const auto player=playback.player();
    if(!cfg.enabled||anchor.panorama2D()||!ui->display.enabled(3)||!api||!player.a||player!=lyrics3d->player){
        clearLyrics3D();
        return;
    }
    if(lyrics3d->world.lines().empty()||now<=lyrics3d->refreshed)return;
    TelemetryNativeResults nativeResults;
    const auto telemetry=sampleTelemetry(*api,player,{
        .portableRadio=needsHeadphoneState(anchor.lyrics3DAudioScope),
        .entityForward=false,.entityPosition=cfg.facingMode==FacingEntity||
            (cfg.avoidEntityOverlap&&pendingLyrics3DPlacement(lyrics3d->world)),
        .requireVehicleState=anchor.lyrics3DAudioScope!=caption::MusicAudioScope::All,.cinematicMode=cfg.cinematicMode
    },lyrics3dDiagnostics?&nativeResults:nullptr);
    const auto route=decideRoute(cfg,anchor.lyrics3DAudioScope,telemetry);
    if(lyrics3dDiagnostics)logLyrics3D(lyrics3dDiagnostics->refreshTelemetry,"lyrics3d_refresh_telemetry",
        {0,lyrics3d_diagnostics::nativeMasks(nativeResults),lyrics3d_diagnostics::visibility(telemetry,nativeResults)|(U(route)<<4)},!telemetry.valid||nativeResults.failed);
    const P observed=us()/1000;
    if(route!=RouteDecision::Render3D){
        clearLyrics3D();
        return;
    }
    // A refresh has no selected cue to reformat under a new translation policy.
    if(lyrics3d->bottomTranslation!=caption::lyrics::usesBottomTranslationOverlay(anchor.lyrics3d.styleId))return;
    const auto dt=float(observed-std::exchange(lyrics3d->refreshed,observed))*.001f;
    const auto epoch=lyrics3dCamera.observe(telemetry.cameraSource,telemetry.camera);
    lyrics3d->world.step(dt,telemetry.camera,telemetry.speedMps,telemetry.velocity,cfg,
                           telemetry.entityPosition(),epoch,telemetry.cinematicAnchor());
    publishLyrics3D(observed,*api,telemetry);
}

inline void Live::tickDialogue(std::vector<Ticket*>& options,P now,const overhead::Routing* routing){
    using namespace caption::lyrics3d;
    const auto& anchor=ui->display.anchors[3];
    auto cfg=anchor.lyrics3d;
    cfg.visualStyle=StyleClassic;
    auto* diag=lyrics3dDiagnostics.get();
    Ticket* renewed=nullptr;
    if(const auto token=std::exchange(requalifyWorldToken,0)){
        const auto source=std::ranges::find_if(states,[&](const auto& entry){return entry.second.ticket.line.token==token;});
        if(source!=states.end())renewed=&source->second.ticket;
    }
    const auto settleResume=[&](bool render3D){
        if(!renewed)return false;
        if(render3D&&!renewed->done&&!renewed->noticeSent){
            renewed->deadline=0;
            return true;
        }
        if(renewed->deadline&&renewed->deadline<=now)renewed->done=true;
        return false;
    };
    const auto music=std::ranges::find_if(options,[](const auto* ticket){
        return ticket->line.kind==3&&ticket->line.token&&!ticket->done&&!ticket->quiet;
    });
    const Ticket* candidate=music==options.end()?nullptr:*music;
    const auto music2DAllowed=[&](const TelemetrySample* previous=nullptr){
        return ui->display.enabled(3)&&((!candidate&&!ui->retainsLyricsNotification())||
            allowsMusic2D(anchor.musicAudioScope,hostApi(),playback.player(),previous));
    };
    if(!cfg.enabled||anchor.panorama2D()||!ui->display.enabled(3)){
        settleResume(false);
        if(diag){
            logLyrics3D(diag->route,"lyrics3d_route",{0,U(RouteDecision::FallbackRegular),0});
            logLyrics3D(diag->selection,"lyrics3d_dialogue",{});
        }
        if(lyrics3d)clearLyrics3D();
        ui->tick(options,trace,true,routing,nullptr,music2DAllowed());
        return;
    }
    const Ticket* observedMusic=candidate;
    if(diag&&!observedMusic){
        const auto musicOption=std::ranges::find_if(options,[](const auto* ticket){return ticket->line.kind==3;});
        if(musicOption!=options.end())observedMusic=*musicOption;
    }
    // Ticket token identifies the audio source. The flags retain the
    // reason a source was filtered out before the dialogue gate.
    const auto reportRoute=[&](RouteDecision route,bool near,bool sampled){
        const U flags=U(route)|(U(near)<<4)|(U(candidate!=nullptr)<<5)|(U(sampled)<<6)|
            (U(observedMusic&&observedMusic->quiet)<<7)|(U(observedMusic&&observedMusic->done)<<8);
        logLyrics3D(diag->route,"lyrics3d_route",{observedMusic?observedMusic->line.token:0,flags,0});
    };
    if(!candidate&&!lyrics3d&&!ui->retainsLyricsNotification()){
        settleResume(false);
        if(diag){
            reportRoute(RouteDecision::Suppress,false,false);
            logLyrics3D(diag->selection,"lyrics3d_dialogue",{});
        }
        // Keep the 3D route closed while advancing the other dialogue lanes.
        NativeDialogue::Lyrics3DSelection idle{RouteDecision::Suppress};
        ui->tick(options,trace,true,routing,&idle);
        return;
    }
    // Keep receiver evidence in the route trace, including cases where
    // a meter bypass leaves the ticket without a leader index.
    U cm=NA;
    if(diag&&candidate){
        const auto leader=states.find(leaders[1]);
        if(leader!=states.end() && &leader->second.ticket==candidate)cm=receiverCm(leader->second);
        else for(const auto& [index,source]:states){
            if(&source.ticket!=candidate)continue;
            cm=receiverCm(source);
            break;
        }
    }
    const auto receiverDistance=caption::display_fields::nearReceiverDistance;
    const U footLimitCm=10u*receiverDistance.encode(receiverDistance.bounded(cfg.nearReceiverDistanceM,5.0f));
    const auto* api=hostApi();
    const auto player=playback.player();
    const bool maySpawn=candidate&&(!lyrics3d||candidate->line.token!=lyrics3d->token);
    const bool usesForward=cfg.facingMode<FacingCamera&&
        !(cfg.facingMode<=FacingFixedWorld&&cfg.followView);
    TelemetryNativeResults nativeResults;
    const auto telemetry=api?sampleTelemetry(*api,player,{
        .portableRadio=needsHeadphoneState(anchor.lyrics3DAudioScope),
        .entityForward=maySpawn&&usesForward,
        .entityPosition=((candidate||lyrics3d)&&cfg.facingMode==FacingEntity)||(maySpawn&&cfg.aboveGround)||
            (cfg.avoidEntityOverlap&&lyrics3d&&pendingLyrics3DPlacement(lyrics3d->world)),
        .requireVehicleState=anchor.lyrics3DAudioScope!=caption::MusicAudioScope::All,.cinematicMode=cfg.cinematicMode
    },diag?&nativeResults:nullptr):TelemetrySample{};
    const bool confirmedNear=candidate ? cm!=NA&&cm<=(telemetry.inVehicle?500u:footLimitCm)
                                       : lyrics3d&&lyrics3d->nearReceiver;
    const bool nearReceiver=candidate ? cm==NA||confirmedNear : confirmedNear||telemetry.personalRadioActive();
    const P observed=us()/1000;
    NativeDialogue::Lyrics3DSelection selection{
        decideRoute(cfg,anchor.lyrics3DAudioScope,telemetry),
        candidate,lyrics3d?lyrics3d->token:0
    };
    dialogue::Admission admission{};
    if(diag){
        selection.admission=&admission;
        logLyrics3D(diag->telemetry,"lyrics3d_telemetry",
            {0,lyrics3d_diagnostics::nativeMasks(nativeResults),lyrics3d_diagnostics::visibility(telemetry,nativeResults)},!telemetry.valid||nativeResults.failed);
        reportRoute(selection.route,nearReceiver,true);
    }
    if(selection.route!=RouteDecision::Render3D||!api){
        settleResume(false);
        clearLyrics3D();
        if(diag)logLyrics3D(diag->selection,"lyrics3d_dialogue",{0,0,selection.continuing});
        ui->tick(options,trace,true,routing,&selection,
                 selection.route==RouteDecision::FallbackRegular&&music2DAllowed(&telemetry));
        return;
    }
    if(settleResume(candidate==renewed))selection.continuing=renewed->line.token;
    ui->tick(options,trace,true,routing,&selection);
    const auto* selected=selection.selected;
    if(diag)logLyrics3D(diag->selection,"lyrics3d_dialogue",
        {selected?selected->line.token:0,U(admission),selection.continuing});
    if(!selected&&!lyrics3d)return;
    if(!lyrics3d){
        lyrics3d=std::make_unique<Lyrics3DLive>();
        lyrics3d->player=player;
        lyrics3d->refreshed=observed>=20?observed-20:0;
    }
    auto& active=*lyrics3d;
    const auto dt=float(observed-std::exchange(active.refreshed,observed))*.001f;
    const auto epoch=lyrics3dCamera.observe(telemetry.cameraSource,telemetry.camera);
    const auto token=selected?selected->line.token:0;
    const bool cut=epoch!=active.world.cameraEpoch();
    // A cue retired on the cut frame belongs to the outgoing shot.
    if(cut&&token!=active.token)finishLyrics3D();
    active.world.step(dt,telemetry.camera,telemetry.speedMps,telemetry.velocity,cfg,
                           telemetry.entityPosition(),epoch,telemetry.cinematicAnchor());
    if(token!=active.token)finishLyrics3D();
    const bool bottomTranslation=caption::lyrics::usesBottomTranslationOverlay(anchor.lyrics3d.styleId);
    if(active.bottomTranslation!=bottomTranslation){
        active.world.discardFading();
        active.bottomTranslation=bottomTranslation;
    }
    if(token&&token!=active.token){
        // A re-admitted cue may still have an outgoing fade in the world
        // after a pause or source gap. Replace it using its original deadline.
        if(std::ranges::any_of(active.world.lines(),[&](const auto& line){return line.token==token;}))
            active.world=caption::lyrics3d::State{};
        const auto& cue=selected->line;
        const float remaining=cue.end>cue.position&&selected->deadline>now?float(selected->deadline-now)*.001f:0.f;
        active.world.spawn(token,remaining,telemetry.camera,telemetry.velocity,cfg,telemetry.entityForward,
                           telemetry.entityPosition(),telemetry.cinematicAnchor(),epoch);
        active.token=token;
    }
    for(auto& text:active.text)if(text&&std::ranges::none_of(active.world.lines(),[&](const auto& line){
        return line.token==text->token;
    }))text.reset();
    if(selected&&token==active.token&&std::ranges::any_of(active.world.lines(),[&](const auto& line){
        return line.token==token;
    })){
        auto row=ui->display.formatLyrics3D(selected->line,selected->deadline);
        if(auto line=caption::toLine(row)){
            auto text=std::ranges::find_if(active.text,[&](const auto& entry){return entry&&entry->token==token;});
            if(text==active.text.end())text=std::ranges::find_if(active.text,[](const auto& entry){return !entry;});
            if(text!=active.text.end()&&(!*text||**text!=*line||(*text)->clock!=line->clock))
                *text=std::make_shared<const caption::Line>(std::move(*line));
        }else{
            const auto text=std::ranges::find_if(active.text,[&](const auto& entry){return entry&&entry->token==token;});
            if(text!=active.text.end())text->reset();
        }
    }
    active.nearReceiver=confirmedNear;
    publishLyrics3D(observed,*api,telemetry);
}

inline void Live::tick(const fs::path& root,P image,P now,bool diagnostics){
    if(disabled)return;
    if(now-lastScan<20){
        if(lyrics3d&&base==image)refreshLyrics3D(now);
        if(initialized&&!playback.holding()&&overheadActive&&ui&&ui->display.overheadAvailable()&&base==image&&
           overheadTracker.hasVisible()&&now>=lastOverheadRefresh+4){
            if(const auto* api=hostApi())refreshOverhead(now,*api);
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
            ui=std::make_unique<NativeDialogue>(hostApi());
        ui->display.setHudProfiling(diagnostics&&profiling(),sampleStages);
        if(diagnostics&&trace.f)enableLyrics3DDiagnostics();
        // A replaced UI still needs fonts and titles. The panel's original
        // UI already has both and may contain unsaved user edits.
        const auto data=levelsPath.empty()?root/L"plugins/LeonidaCue":levelsPath.parent_path();
        ui->display.ensureConfigured(data/L"Display.ini");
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
        hookStatus=live_hooks::startMixer(image,trace,hostApi());
        for(U i=0;i<4;i++){
            cue::Choice id;id.kind=i;
            trace.event("level_init",id,hookStatus,U(-thresholds[i].db));
        }
#endif
    }
    const bool profilingEnabled=profiling();
    ui->display.sampleGlowClock(hostApi(),now);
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
        if(lyrics3dDiagnostics)logLyrics3DHud();
        if(trace.f)brief.poll(base,now,[](P p,auto& v){return read(p,v);},trace);
    }
    std::vector<Ticket*> options;
    const auto state=samplePlayback();
    using enum PlaybackGate::State;
    if(lyrics3dDiagnostics)logLyrics3D(lyrics3dDiagnostics->playback,"lyrics3d_playback",{0,U(state),0});
    if(state==repeated||state==waiting){
        if(lyrics3d)refreshLyrics3D(now);
        finish();
        return;
    }
    if(state!=advancing){
        suspendSources(state==boundary);
        if(lyrics3d)refreshLyrics3D(now);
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
        const auto& anchor=ui->display.anchors[line.kind];
        if(line.kind==3&&anchor.lyrics3d.enabled)return false; // Defer until the output route is known.
        return !NativeDialogue::hasSelectedLanguage(line,anchor.language);
    });
    const bool overheadEnabled=subject.a&&npcStyle.overhead&&hostApi()&&ui->display.overheadAvailable();
    applyLevels(options,subject,overheadEnabled);
    if(overheadEnabled){
        const auto routing=[&]{
            StageTimer timer(Overhead);
            overheadActive=true;
            return routeOverhead(options,*hostApi(),subject);
        }();
        {
            StageTimer timer(Selection);
            chooseParty(options,&routing);
            chooseBroadcast(options);
        }
        StageTimer timer(UiTick);
        tickDialogue(options,now,&routing);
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
        tickDialogue(options,now);
    }
    finish();
}

inline void Live::reportTick(P began,P now,bool diagnostics,bool profilingEnabled){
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
}
