#pragma once
#include "live.hpp"
#include <new>

namespace lc {
inline void Live::tick(const fs::path& root,P image,P now,bool diagnostics){
    if(disabled)return;
    if(now-lastScan<20){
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
        hookStatus=live_hooks::startMixer(image,trace);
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
        P setupUs{};
        if(!vqObserver){
            const P started=diagnosticUs();
            vqObserver.reset(new(std::nothrow) vq_probe::Observer);
            setupUs=diagnosticUs()-started;
        }
        if(vqObserver){
            vqObserver->beginScan(now);
            vqObserver->addElapsed(setupUs);
            profile.reads.vqObserver=vqObserver.get();
        }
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
            profile.reads.vqObserver=nullptr;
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

inline void Live::reportTick(P began,P now,bool diagnostics,bool profilingEnabled){
    if(profilingEnabled){
        P elapsed=diagnosticUs()-began;
        if(auto* observer=profile.reads.vqObserver)elapsed-=std::min(elapsed,observer->elapsed());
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
            if(auto* observer=profile.reads.vqObserver){
                observer->report(trace,vq_probe::Target::NodeWindow,U(Bucket::NodeWindow));
                observer->report(trace,vq_probe::Target::RadioTable,U(Bucket::RadioTable));
            }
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
