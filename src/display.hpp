#pragma once
#include "async_raster.hpp"
#include "cue.hpp"
#include "display_config.hpp"
#include "display_text.hpp"
#include "fonts.hpp"
#include "song_titles.hpp"
#include "display_panel.hpp"
#include "lifecycle_gate.hpp"
#include "capture_io.hpp"
#include <atomic>
#include <mutex>
#include <chrono>
#include <span>
#include <unordered_map>
#include <unordered_set>

class CaptionDisplay : public caption::DisplayConfig {
public:
    using Anchor=caption::Anchor;
    using Layout=caption::Layout;
    using Row=caption::CaptionRow;
    caption::Fonts fonts;
    caption::SongTitles titles;
    int lyricAppearanceBand{};
    ~CaptionDisplay(){raster.stop();}
    size_t titleCount()const{return titles.size();}
    bool titleTableLoaded()const{return titles.loaded;}
    bool hasSongTitle(uint32_t track)const{return titles.has(track);}
    caption::TextLines songLines(const cue::Choice& c,bool custom,bool nativeColor,
                                 size_t* prefix=nullptr,bool* titleApplied=nullptr)const{
        const auto& anchor=anchors[3];
        const auto policy=custom?anchor.lyricPolicy(false):
            caption::LyricPolicy{anchor.language,anchor.primaryTrack,false,anchor.filterStaffLines};
        auto lines=caption::lyricLines(c.text,c.original,policy,showNotes);
        if(custom&&anchor.custom&&caption::lyrics::usesBottomTranslationOverlay(anchor.lyrics2DStyle()))
            lines.second.clear();
        const int mask=custom?int(showTitle!=0):caption::lyricTitleMask(lines,showTitle);
        lines=addSongTitle(c.track,std::move(lines),enabled(3)?mask:0,custom,nativeColor,prefix,titleApplied);
        if(!custom&&anchors[3].fallbackNextWhenNoTranslation&&!lines.hasTranslation&&!lines.first.empty())
            lines.second=caption::lyricLines(c.next,c.nextOriginal,anchors[3].lyricPolicy(false),showNotes).first;
        return lines;
    }
private:
    caption::TextLines addSongTitle(uint32_t track,caption::TextLines lines,int mask,bool custom,bool nativeColor,
                                    size_t* prefix=nullptr,bool* titleApplied=nullptr)const{
        if(titleApplied)*titleApplied=false;
        const auto addTitle=[&](std::string& target){
            if(target.empty())return;
            auto titled=titles.withTitle(track,target,custom,nativeColor);
            if(titled.size()==target.size())return;
            if(prefix&&custom)*prefix=titled.size()-target.size()-1;
            if(titleApplied)*titleApplied=true;
            target=std::move(titled);
        };
        if(mask&1)addTitle(lines.first);
        if(mask&2)addTitle(lines.second);
        return lines;
    }
public:
    std::string songText(const cue::Choice& c)const{
        // The admitted cue already identifies the track, including across a receiver gap.
        if(c.kind!=3||!enabled(3))return c.text;
        return songLines(c,anchors[3].custom,false).joined(anchors[3].custom?"\n":"~n~");
    }
    static Row format(const cue::Choice& c,uint64_t until,char letter=0,bool includeSpeaker=true){
        return caption::format(c,until,letter,includeSpeaker);
    }
    static std::string bodyText(const cue::Choice& c){return caption::bodyText(c);}
    Row formatCurrent(const cue::Choice& c,uint64_t until,char letter=0,
                      const capture::ObservationSnapshot& observation={})const{
        if(c.kind!=3)return dialogueRow(c,until,letter,speaker(c.kind),observation);
        auto row=format(c,until,letter);
        row.observation=observation;
        const auto body=songLines(c,true,false,&row.prefix);
        row.text=body.joined("\n");
        row.firstOriginal=body.firstTrack==caption::LyricTrack::Original;
        if(!body.second.empty())row.originalAt=body.first.size()+1;
        if(row.prefix)row.rgb=0x82f1e7;
        row.track=c.track;row.station=c.station;row.cue=c.cue;
        const auto& anchor=anchors[3];
        row.lyricWindow=c.lyricWindow;
        row.lyricPolicy=anchor.lyricPolicy(false);
        row.lyricNotes=showNotes;
        row.lyricOverlay=anchor.custom&&caption::lyrics::usesBottomTranslationOverlay(anchor.lyrics2DStyle());
        if(row.lyricOverlay){
            const auto bands=caption::lyricLines(c.text,c.original,*row.lyricPolicy,showNotes);
            row.overlayPrimary=bands.first;
            row.overlayTranslation=bands.second;
        }
        if(!row.lyricOverlay&&(anchor.rollsLyrics2D()||anchor.panorama2D()||
                             (anchor.fallbackNextWhenNoTranslation&&!body.hasTranslation)))
            addLyricPreview(row,c,anchor.lyricPolicy(false),showNotes);
        return row;
    }
    Row formatLyrics3D(const cue::Choice& line,uint64_t deadline)const{
        const auto& anchor=anchors[3];
        const auto& style=anchor.lyrics3dStyle;
        const auto policy=anchor.lyricPolicy(true);
        auto body=caption::lyricLines(line.text,line.original,policy,style.showNotes?3:0);
        std::string bottomTranslation;
        const auto overlay=caption::lyrics::selectBottomTranslation(anchor.lyrics3d.styleId,body.first,body.second,line.token);
        if(overlay.suppressOrdinaryTranslation()){
            bottomTranslation.assign(overlay.text);
            body.second.clear();
        }
        size_t prefix{};
        body=addSongTitle(line.track,std::move(body),style.showTitle?1:0,true,false,&prefix);
        auto row=caption::formatText(line,deadline,0,body.joined("\n"));
        row.bottomTranslation=std::move(bottomTranslation);
        row.prefix=prefix;
        row.firstOriginal=body.firstTrack==caption::LyricTrack::Original;
        if(!body.second.empty())row.originalAt=body.first.size()+1;
        if(anchor.fallbackNextWhenNoTranslation&&!body.hasTranslation){
            auto previewPolicy=policy;
            if(caption::lyrics::usesBottomTranslationOverlay(anchor.lyrics3d.styleId))
                previewPolicy.language=caption::Original;
            addLyricPreview(row,line,previewPolicy,style.showNotes?3:0);
        }
        row.track=line.track;row.station=line.station;row.cue=line.cue;
        return row;
    }
    static void addLyricPreview(Row& row,const cue::Choice& c,caption::LyricPolicy policy,int notes){
        const auto next=caption::lyricLines(c.next,c.nextOriginal,policy,notes);
        row.next=next.joined("\n");
        row.nextFirstOriginal=next.firstTrack==caption::LyricTrack::Original;
        if(!next.second.empty())row.nextOriginalAt=next.first.size()+1;
    }
    Row formatOverhead(const cue::Choice& c,uint64_t until,
                       const capture::ObservationSnapshot& observation)const{
        return dialogueRow(c,until,0,false,observation);
    }
    Row dialogueRow(const cue::Choice& c,uint64_t until,char letter,bool includeSpeaker,
                    const capture::ObservationSnapshot& observation)const{
        auto lines=caption::dialogueLines(c,anchors[c.kind].language,includeSpeaker);
        auto row=caption::formatText(c,until,letter,std::move(lines.first));
        row.observation=observation;
        if(!lines.second.empty()){
            row.originalAt=row.text.size()+1;
            row.text+="\n"+lines.second;
        }
        return row;
    }
    static std::string readable(const cue::Choice& c){return format(c,0).text;}
    static caption::Line example(unsigned kind,bool includeSpeaker,bool showMusicNotes=true){
        return caption::example(kind,includeSpeaker,showMusicNotes);
    }
    static uint64_t clockMs(){
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    bool ready()const{
#ifdef LC_TEST
        if(!hudHost)return !closed;
#endif
        if(!connected())return false;
        const auto lastBeat=beat.load();
        return !closed&&lastBeat&&lastBeat+1000>=clockMs();
    }
    unsigned available()const{
        if(!ready())return 0;
        const auto now=clockMs();
        unsigned lanes=0;
        for(size_t i=0;i<laneRetryAt.size();++i)
            if(now>=laneRetryAt[i].load())lanes|=1u<<i;
        return lanes;
    }
    bool overheadAvailable(){
        // Dialogue checks this on the script thread, including with a closed panel.
        if(!connected())serviceConnection(clockMs());
        return ready();
    }
    bool custom(unsigned kind)const{return enabled(kind)&&anchors[kind].custom&&(available()&(1u<<kind));}
    bool notification(unsigned kind)const{return enabled(kind)&&!anchors[kind].custom&&anchors[kind].notification;}
    bool native(unsigned kind)const{return enabled(kind)&&!anchors[kind].custom&&!anchors[kind].notification;}
    bool hasRows()const{return !current.empty()||!pendingOverhead.empty();}
    bool presentingBar(uint64_t token)const{
        return std::any_of(current.begin(),current.end(),[&](const auto& r){return r.token==token;});
    }
    bool presenting(uint64_t token)const{
        return std::any_of(current.begin(),current.end(),[&](auto& r){return r.token==token;})||
            std::any_of(pendingOverhead.begin(),pendingOverhead.end(),[&](auto& r){return r.row.token==token;})||
            (token&&pendingLyrics3D&&pendingLyrics3D->frame.activeToken==token);
    }
    bool visible(uint64_t token)const{
        std::lock_guard guard(lock);
        return std::find(painted.begin(),painted.end(),token)!=painted.end();
    }
    bool visible2D(uint64_t token)const{
        std::lock_guard guard(lock);
        return std::find(painted2D.begin(),painted2D.end(),token)!=painted2D.end();
    }
    uint64_t lastDrawnLyrics3D()const{
        std::lock_guard guard(lock);
        return drawnLyrics3D;
    }
    bool headVisible(uint64_t token)const{
        std::lock_guard guard(lock);
        return token&&std::find(paintedHeads.begin(),paintedHeads.end(),token)!=paintedHeads.end();
    }
    void ensureConfigured(const std::filesystem::path& file){
        if(path!=file)configure(file);
    }
    void configure(const std::filesystem::path& file){
        path=file;anchors=caption::defaults;
        fonts.load(file.parent_path()/L"fonts");
        titles.load(file.parent_path()/L"song-titles.tsv");
        readConfig(fonts);
        std::lock_guard guard(lock);
        ++fontRevision;
        raster.invalidate();
        if(pendingLyrics3D){
            pendingLyrics3D->frame.style.lyrics3dStyle.type.resources=anchors[3].lyrics3dStyle.type.resources;
            pendingLyrics3D->frame.style.type.resources=anchors[3].type.resources;
        }
        hudSmoothMotion=smoothMotion;
        hudSupersample=supersample;
        submitEditPreview(-1);
        wakeHud();
    }
    void preview(int selected,std::optional<int> sampling={}){
        std::lock_guard guard(lock);
        hudSmoothMotion=smoothMotion;
        const int samples=caption::normalizeSupersample(sampling.value_or(supersample));
        if(hudSupersample!=samples){
            hudSupersample=samples;
            ++fontRevision;
            wakeHud();
        }
        submitEditPreview(selected);
        if(auto focus=panel.selected();focus>=0){
            laneRetryAt[focus]=0;
        }
    }

    void sampleGlowClock(const vise_host_api_v1* api,uint64_t now){
        const auto enabled=[](const caption::Typeface& type){return type.glowNightOnly&&type.glowStrength>0;};
        const auto& music=anchors[3];
        if(!std::ranges::any_of(anchors,[&](const auto& a){return enabled(a.type);})&&
           !enabled(music.lyrics3dStyle.type)){
            nextGlowClock=0;
            return;
        }
        if(now<nextGlowClock)return;
        nextGlowClock=now+1000;
        constexpr uint64_t getClockHours=0x3D4E6E6637D30DF7ull; // CLOCK::GET_CLOCK_HOURS on 1.0.2.1
        vise_native_ctx_v1 ctx{sizeof ctx};
        const bool valid=api&&api->invoke_native&&
            api->invoke_native(api->ctx,getClockHours,&ctx)==VISE_OK&&ctx.return_count&&ctx.returns[0]<24;
        const bool night=valid&&(ctx.returns[0]>=20||ctx.returns[0]<6);
        if(glowNight.exchange(night,std::memory_order_relaxed)!=night)wakeHud();
    }
    bool setPanel(menu::Model model){
        std::lock_guard guard(lock);
        const bool wasHidden=panel.hidden();
        settingsPanelOpen=model.page!=menu::Page::Hidden&&model.page!=menu::Page::Recording;
        panel.submit(caption::PreviewCommand{panel.nextGeneration(),std::move(model)},clockMs);
        if(!wasHidden||!panel.hidden())wakeHud();
        return connected()&&ready()&&panel.retryAt()<=clockMs();
    }
    menu::Frame geometry(menu::Pointer point){
        std::lock_guard guard(lock);
        panel.submit(caption::PreviewCommand{panel.nextGeneration(),point});
        return panel.geometry();
    }
    bool interactive()const{return connected()&&panel.painted()&&ready();}
    bool pendingPage()const{
        return connected()&&ready()&&clockMs()<panel.deadline();
    }
    bool connected()const{return hud.connected();}
    // Called by the script thread. The HUD thread only appends bounded
    // transitions, never writes files or calls into the recording subsystem.
    void drainHud(cue::Trace& trace){
        if(!trace.f&&!trace.tap)return;
        std::vector<Transition> events;
        unsigned lost{};
        {
            std::lock_guard guard(lock);
            tracking=true;
            if(changes.empty()&&!dropped)return;
            events.swap(changes);lost=dropped;dropped=0;
        }
        for(auto& change:events){
            cue::Choice c;c.token=change.token;c.kind=change.kind;
            trace.event(change.event,c,change.handle,change.motionSummary?change.value:
                        (change.ms>=trace.start?change.ms-trace.start:0));
        }
        if(lost)trace.event("hud_overflow",{},0,lost);
    }
    void setHudProfiling(bool enabled,bool stages=true){
        raster.setProfiling(enabled&&stages);
        profileHud.store(enabled?(stages?HudProfiling::Stages:HudProfiling::Total):HudProfiling::Off,
                         std::memory_order_relaxed);
    }
    lc::P takeHudElapsed(){return profiledHudUs.exchange(0,std::memory_order_relaxed);}
    caption::HudStats takeHudStats(){
        const auto preparation=raster.takeStats();
        std::lock_guard guard(hudStatsLock);
        auto frame=std::exchange(profiledHudStats,{});
        frame.layoutUs+=preparation.layoutUs;
        frame.gdiUs+=preparation.gdiUs;
        frame.downsampleUs+=preparation.downsampleUs;
        frame.outlineUs+=preparation.outlineUs;
        return frame;
    }
    struct Lyrics3DFrame {
        std::array<caption::Lyrics3DItem,caption::lyrics3dItemLimit> items{};
        size_t count{};
        int vw{},vh{};
        uint64_t until{},activeToken{},generation{};
        Anchor style;
        caption::lyrics3d::CameraBasis camera{};
        bool hasCamera{};
    };
    struct Lyrics3DHudStatus {
        uint64_t generation{},renderedGeneration{},wakeCount{},failureCount{};
        uint64_t activeToken{};
        int vw{},vh{};
        caption::Lyrics3DDrawStages stages{};
        bool parked{};
    };
    void enableLyrics3DDiagnostics(){
        std::lock_guard guard(lock);
        lyrics3dHud.emplace();
    }
    Lyrics3DHudStatus lyrics3DHudStatus()const{
        std::lock_guard guard(lock);
        auto status=lyrics3dHud.value_or(Lyrics3DHudStatus{});
        status.parked=parked.load();
        return status;
    }
    void publishLyrics3D(Lyrics3DFrame frame){
        std::lock_guard guard(lock);
        frame.count=std::min(frame.count,frame.items.size());
        const auto items=std::span(frame.items).first(frame.count);
        for(auto it=items.rbegin();it!=items.rend();++it)if(it->line&&!it->fading){
            const auto song=std::pair{it->line->track,it->line->station};
            if(lyrics3dSong&&*lyrics3dSong!=song)raster.invalidate();
            lyrics3dSong=song;
            break;
        }
        frame.style.type.supersample=hudSupersample;
        if(lyrics3dHud){
            frame.generation=++lyrics3dHud->generation;
            if(parked.load())++lyrics3dHud->wakeCount;
        }
        if(!pendingLyrics3D)pendingLyrics3D=std::make_unique<Lyrics3DPresentation>();
        pendingLyrics3D->frame=std::move(frame);
        wakeHud();
    }
    void clearLyrics3D(){
        std::lock_guard guard(lock);
        if(lyrics3dHud&&pendingLyrics3D){
            ++lyrics3dHud->generation;
            if(parked.load())++lyrics3dHud->wakeCount;
        }
        if(pendingLyrics3D)raster.invalidate();
        pendingLyrics3D.reset();
        lyrics3dSong.reset();
        wakeHud();
    }
    caption::Lyrics3DMetrics lyrics3DFeedback()const{
        std::lock_guard guard(lock);
        return pendingLyrics3D?pendingLyrics3D->metrics:caption::Lyrics3DMetrics{};
    }
    void updateOverheadPositions(std::span<const lc::overhead::SlotSnapshot> slots){
        std::lock_guard guard(lock);
        bool changed=false;
        for(const auto& slot:slots){
            if(!slot.visible)continue;
            for(auto& entry:pendingOverhead){
                auto& prior=entry.slot;
                if(prior.token!=slot.token||prior.generation!=slot.generation||prior.poolId!=slot.poolId)
                    continue;
                if(prior.observedMs==slot.observedMs&&prior.sx==slot.sx&&prior.sy==slot.sy&&
                   prior.distanceCm==slot.distanceCm&&prior.motionEpoch==slot.motionEpoch)break;
                prior.sx=slot.sx;prior.sy=slot.sy;
                prior.distanceCm=slot.distanceCm;prior.observedMs=slot.observedMs;
                prior.motionEpoch=slot.motionEpoch;
                changed=true;
                break;
            }
        }
        if(changed)wakeHud();
    }
    void publish(std::vector<Row> rows,uint64_t now,const std::unordered_set<std::string>* originals=nullptr,
                 bool lyricsResolved=false,std::vector<caption::OverheadRow> overhead={},
                 const lc::overhead::Routing* routing=nullptr){
        const bool overheadOnly=anchors[1].overheadOnly();
        std::erase_if(rows,[&](const Row& row){return row.until<=now||(overheadOnly&&row.kind==1);});
        // A delayed or temporarily incomplete script snapshot must not make a
        // sentence disappear before its own deadline. An exact original
        // subtitle, a mode switch or a replacement is an explicit change.
        for(const auto& old:current){
            if(old.kind==1&&(overheadOnly||(routing&&routing->blocksBar(old.token))))continue;
            // A completed selection already includes any short lyric hold
            // authorized by the source clock and receiver gate.
            if(old.kind==3&&lyricsResolved)continue;
            if(originals&&!old.plain.empty()&&originals->contains(old.plain))continue;
            if(old.until<=now||!custom(old.kind)||std::any_of(rows.begin(),rows.end(),[&](const Row& row){
                // A new winner replaces only its own broadcast lane.
                return row.token==old.token||(old.kind>=2&&row.kind==old.kind);
            }))continue;
            rows.push_back(old);
        }
        const bool sameRows=std::equal(rows.begin(),rows.end(),current.begin(),current.end(),
            [](const Row& row,const Row& old){return row.samePresentation(old);});
        if(sameRows&&overhead==pendingOverhead){
            if(rows==current)return;
            std::lock_guard guard(lock);
            for(size_t i=0;i<rows.size();++i)
                pending[i].observation=current[i].observation=rows[i].observation;
            return;
        }
        std::lock_guard guard(lock);
        for(const auto& old:current)
            if(old.kind<4&&old.until>now&&std::none_of(rows.begin(),rows.end(),[&](const Row& row){
                return row.token==old.token;
            }))++motionRevision[old.kind];
        decltype(pendingStarts) starts;
        auto admit=[&](const Row& row){
            auto old=pendingStarts.find(row.token);
            starts.try_emplace(row.token,old==pendingStarts.end()?now:old->second);
        };
        for(const auto& row:rows)admit(row);
        for(const auto& entry:overhead)admit(entry.row);
        pendingStarts=std::move(starts);
        if(!std::ranges::equal(rows,current,caption::sameLineSource))raster.invalidate();
        current=std::move(rows);
        pending=current;
        if(!sameRows)++barRevision;
        if(overhead!=pendingOverhead){
            replaceOverhead(std::move(overhead));
        }
        submitEditPreview(panel.selected());
        wakeHud();
#ifdef LC_TEST
        if(!connected()){
            painted.clear();for(auto& row:current)painted.push_back(row.token);
            paintedHeads={};
            for(size_t i=0;i<pendingOverhead.size();++i){
                const auto token=pendingOverhead[i].row.token;
                painted.push_back(token);
                if(i<paintedHeads.size())paintedHeads[i]=token;
            }
            painted2D=painted;
        }
#endif
    }
    void clearOverhead(){
        if(pendingOverhead.empty())return;
        std::lock_guard guard(lock);
        replaceOverhead({});
        wakeHud();
    }
    void clear(){
        current.clear();
        std::lock_guard guard(lock);
        // Clearing active rows must not discard static song metadata. The
        // player can briefly become unavailable during a transition while
        // the next lyric ticket still belongs to the same configured table.
        if(!pending.empty())raster.invalidate();
        pending.clear();
        ++barRevision;
        pendingStarts.clear();
        for(auto& revision:motionRevision)++revision;
        if(!pendingOverhead.empty()){
            replaceOverhead({});
        }
        wakeHud();
    }
    bool connect(const vise_host_api_v1* host){
        if(!hudHost)hudHost=host;
        return serviceConnection(clockMs());
    }
#ifdef LC_TEST
    // Deterministic canvas fixtures can opt out of async preparation.
    bool connect(const vise_host_api_v1* host,caption::CanvasApi api,bool async=false){
        if(!connected())synchronousHudForTest=!async;
        if(!hudHost)hudHost=host;
        return serviceConnection(clockMs(),&api);
    }
#endif
    void closeCallbacks(){closed=true;hud.close();raster.stop();}
    bool drainCallbacks(lc::ContextGate<CaptionDisplay>::Clock::time_point until){return hud.drain(until);}
    bool disconnect(const vise_host_api_v1* host){
        closeCallbacks();
        if(!hud.drain(HudGate::deadline())||!hud.detach([&](vise_handle_t handle){
            return host->unregister_hud(host->ctx,handle)==VISE_OK;
        }))return false;
        // Unregister hands official Canvas resources back to VISE. Only the
        // legacy bridge has a context that can still be used outside a frame.
        clearCanvases(canvasBackend==CanvasBackend::Legacy?legacyCanvas:discardCanvas);
        deferredOfficialCanvases.clear();
        canvasBackend=CanvasBackend::None;
        if(pendingLyrics3D)clearLyrics3D();
        clearOverhead();
        return true;
    }
private:
#ifdef LC_TEST
    friend struct FakeUI;
    bool synchronousHudForTest{};
#endif
    bool asyncHud()const{
#ifdef LC_TEST
        return !synchronousHudForTest;
#else
        return true;
#endif
    }
    enum class Connection { Pending, Disabled, Missing };
    Connection connection=Connection::Pending;
    const vise_host_api_v1* hudHost{};
    uint64_t nextConnectionAttempt{};
    using CanvasProbe=caption::CanvasApi::Status(*)(caption::CanvasApi&);
    bool serviceConnection(uint64_t now,const caption::CanvasApi* supplied=nullptr,
                           CanvasProbe probe=caption::CanvasApi::resolve){
        if(connected())return true;
        if(closed||!hudHost||connection!=Connection::Pending||now<nextConnectionAttempt)return false;
        nextConnectionAttempt=now+2000;
        const auto* host=hudHost;
        if(host->size<offsetof(vise_host_api_v1,unregister_hud)+sizeof(host->unregister_hud)||
           !host->register_hud||!host->unregister_hud){
            connection=Connection::Missing;
            return false;
        }
        if(host->query_capability){
            int32_t available=0;
            const auto status=host->query_capability(host->ctx,{"overlay_draw",12},&available);
            if(status==VISE_ERR_UNAVAILABLE)return false;
            if(status==VISE_OK&&!available){
                connection=Connection::Disabled;
                if(host->log){
                    constexpr char reason[]="Leonida Cue: overlay_draw unavailable. Check VISE overlay and frame_gen_compat. Panel input disabled.";
                    host->log(host->ctx,VISE_LOG_WARN,{reason,sizeof(reason)-1});
                }
                return false;
            }
        }
        caption::CanvasApi api{};
        if(supplied){
            if(!supplied->valid())return false;
            api=*supplied;
        }else{
            const auto status=probe(api);
            if(status!=caption::CanvasApi::Status::Available){
                if(host->abi_minor<10){
                    if(status==caption::CanvasApi::Status::Missing)connection=Connection::Missing;
                    return false;
                }
                api={};
            }
        }
        return hud.attach(*this,[&](void* user,vise_handle_t* handle){
            beat=0;
            legacyCanvas=api;
            const auto status=host->register_hud(host->ctx,callback,user,handle);
            if(status==VISE_ERR_ABI_MISMATCH||status==VISE_ERR_NOT_SUPPORTED||status==VISE_ERR_ALREADY_REGISTERED)
                connection=Connection::Missing;
            return status==VISE_OK;
        });
    }
    std::vector<Row> current,pending;
    uint64_t barRevision{};
    std::unordered_map<uint64_t,uint64_t> pendingStarts;
    std::array<unsigned,4> motionRevision{},renderedMotionRevision{};
    bool hudSmoothMotion=true;
    uint64_t nextGlowClock{};
    std::atomic_bool glowNight{};
    int hudSupersample=1;
    void submitEditPreview(int selected){
        caption::EditPreview edit{anchors,selected};
        edit.setSupersample(hudSupersample);
        const auto& prior=panel.editPreview();
        if(prior.sameRendering(edit))return;
        raster.invalidate();
        panel.submit(caption::PreviewCommand{panel.nextGeneration(),std::move(edit)});
        wakeHud();
    }
    // Shared with the HUD under lock. Script-side presenting() reads its own writes.
    std::vector<caption::OverheadRow> pendingOverhead;
    struct Lyrics3DPresentation {
        Lyrics3DFrame frame;
        caption::Lyrics3DMetrics metrics;
    };
    std::unique_ptr<Lyrics3DPresentation> pendingLyrics3D;
    std::optional<std::pair<uint32_t,uint32_t>> lyrics3dSong;
    std::optional<Lyrics3DHudStatus> lyrics3dHud;

    void recordLyrics3DHud(const Lyrics3DFrame* frame,int vw,int vh,caption::Lyrics3DDrawStages stages={}){
        auto& status=*lyrics3dHud; // Called with lock held.
        status.renderedGeneration=frame?frame->generation:0;
        status.activeToken=frame?frame->activeToken:0;
        status.vw=frame?vw:0;
        status.vh=frame?vh:0;
        status.stages=stages;
        status.failureCount+=stages.failures;
    }
    mutable std::mutex lock;
    std::vector<uint64_t> painted,painted2D;
    uint64_t drawnLyrics3D{};
    std::array<uint64_t,lc::overhead::slotLimit> paintedHeads{};
    struct Transition {
        const char* event;
        uint64_t token,ms;
        unsigned kind;
        uint32_t handle{};
        uint64_t value{};
        bool motionSummary{};
    };
    std::vector<Transition> changes;
    bool tracking{};
    unsigned dropped{};
    std::vector<std::pair<uint64_t,unsigned>> seenRows;
    void updatePainted(std::vector<uint64_t> shown,const std::vector<const Row*>& rows,uint64_t now,bool preview,unsigned faults,
                       std::span<const caption::OverheadRow> overheadRows={},
                       std::span<const caption::Lyrics3DMetrics::Source> lyrics3dSources={}){
        if(tracking){
            auto note=[&](const char* name,uint64_t token,unsigned kind){
                if(changes.size()<256)changes.push_back({name,token,now,kind});
                else ++dropped;
            };
            for(auto [token,kind]:seenRows)if(std::find(shown.begin(),shown.end(),token)==shown.end())
                note(preview?"hud_edit":(faults&(1u<<kind))?"hud_draw_error":"hud_hide",token,kind);
            seenRows.clear();
            auto record=[&](const Row& row){
                if(std::find(shown.begin(),shown.end(),row.token)==shown.end()){
                    if(!preview&&(faults&(1u<<row.kind))&&std::find(painted.begin(),painted.end(),row.token)==painted.end())
                        note("hud_draw_error",row.token,row.kind);
                    return;
                }
                if(std::find(painted.begin(),painted.end(),row.token)==painted.end())
                    note("hud_show",row.token,row.kind);
                seenRows.emplace_back(row.token,row.kind);
            };
            for(const auto* row:rows)record(*row);
            for(const auto& entry:overheadRows)record(entry.row);
            for(const auto& source:lyrics3dSources)if(source.drawn){
                if(std::find(painted.begin(),painted.end(),source.token)==painted.end())
                    note("hud_show",source.token,3);
                seenRows.emplace_back(source.token,3);
            }
        }
        painted=std::move(shown);
    }
    std::array<unsigned,4> misses{};
    static constexpr uint64_t laneRetryMs=1000;
    std::array<std::atomic<uint64_t>,4> laneRetryAt{};
    std::atomic_bool closed{};
    std::atomic<uint64_t> drawRetryUntil{};
    std::atomic<uint64_t> beat{};
    using HudGate=lc::ContextGate<CaptionDisplay>;
    lc::ContextRegistration<CaptionDisplay,vise_handle_t> hud;
    // Script writes wake the render loop while holding lock. The raster worker
    // has a separate completion signal because it never takes the frame lock.
    std::atomic_bool parked{};
    std::atomic_bool rasterIdle{true};
    void wakeHud(){parked=false;}
    bool hudParked(){return parked.load()&&rasterIdle.exchange(true);}
    caption::RasterWorker raster{rasterIdle};
    enum class CanvasBackend { None, Legacy, Official };
    CanvasBackend canvasBackend=CanvasBackend::None;
    caption::CanvasApi legacyCanvas{};
    std::vector<uint32_t> deferredOfficialCanvases;
    static constexpr caption::CanvasApi discardCanvas{.destroy=[](void*,uint32_t){}};

    void clearCanvases(const caption::CanvasApi& api){
        if(lyrics3dRenderer){
            lyrics3dRenderer->clear(api);
            lyrics3dRenderer.reset();
        }
        for(auto& layer:layers)layer.clear(api);
        lyrics.clear(api);
        panelLayer.clear(api);
        clearOverheadLayers(api);
    }
    const caption::CanvasApi& selectCanvas(const caption::CanvasApi& official){
        const auto backend=official.valid()?CanvasBackend::Official:
            legacyCanvas.valid()?CanvasBackend::Legacy:CanvasBackend::None;
        if(backend!=canvasBackend){
            if(canvasBackend!=CanvasBackend::None)raster.invalidate();
            if(canvasBackend==CanvasBackend::Legacy)clearCanvases(legacyCanvas);
            if(canvasBackend==CanvasBackend::Official){
                // A truncated draw table may be temporary. Keep only the
                // old IDs until a callback supplies a valid official context.
                // Reserve enough space before retiring the 3D renderer. The
                // deferred list owns the IDs even if another lane fails to clear.
                auto& ids=deferredOfficialCanvases;
                ids.reserve(ids.size()+caption::lyrics3dItemLimit);
                caption::CanvasApi defer{};
                defer.ctx=&ids;
                defer.destroy=[](void* ctx,uint32_t id){
                    static_cast<std::vector<uint32_t>*>(ctx)->push_back(id);
                };
                clearCanvases(defer);
            }
            canvasBackend=backend;
            failedCanvasFrames=0;
        }
        if(backend==CanvasBackend::Official){
            for(auto id:deferredOfficialCanvases)official.destroy(official.ctx,id);
            deferredOfficialCanvases.clear();
            return official;
        }
        return backend==CanvasBackend::Legacy?legacyCanvas:discardCanvas;
    }
    struct CanvasFrame {
        const caption::CanvasApi& host;
        bool failed{},drew{};
        caption::CanvasApi api(){
            caption::CanvasApi wrapped{};
            wrapped.size=host.size;
            wrapped.ctx=this;
            wrapped.create=[](void* ctx,uint32_t w,uint32_t h){
                auto& frame=*static_cast<CanvasFrame*>(ctx);
                const auto id=frame.host.create?frame.host.create(frame.host.ctx,w,h):0;
                frame.failed|=!id;
                return id;
            };
            wrapped.update=[](void* ctx,uint32_t id,const uint8_t* pixels,size_t bytes,uint32_t pitch){
                auto& frame=*static_cast<CanvasFrame*>(ctx);
                const auto ok=frame.host.update(frame.host.ctx,id,pixels,bytes,pitch);
                frame.failed|=!ok;
                return ok;
            };
            wrapped.draw=[](void* ctx,uint32_t id,float x,float y,float w,float h,float r,float g,float b,float a){
                auto& frame=*static_cast<CanvasFrame*>(ctx);
                const auto ok=frame.host.draw(frame.host.ctx,id,x,y,w,h,r,g,b,a);
                frame.failed|=!ok;
                frame.drew|=ok!=0;
                return ok;
            };
            wrapped.destroy=[](void* ctx,uint32_t id){
                auto& frame=*static_cast<CanvasFrame*>(ctx);
                frame.host.destroy(frame.host.ctx,id);
            };
            return wrapped;
        }
    };
    static constexpr unsigned canvasFailureThreshold=3;
    unsigned failedCanvasFrames{};
    void diagnoseCanvas(const CanvasFrame& frame){
        if(frame.drew){failedCanvasFrames=0;return;}
        // Count attempted frames only. Panel retries and async raster work can
        // both leave gaps between Canvas calls.
        if(!frame.failed||failedCanvasFrames>=canvasFailureThreshold)return;
        if(++failedCanvasFrames==canvasFailureThreshold&&hudHost&&hudHost->log){
            std::string reason="Leonida Cue: HUD callbacks are active, but the current external HUD does not support "
                "working dynamic Canvas rendering. Set the affected subtitle categories to NativeSubtitle in Display.ini "
                "as a temporary fallback.";
            switch(canvasBackend){
                case CanvasBackend::Official: reason+=" Active backend is the official ABI 1.10 Canvas.";break;
                case CanvasBackend::Legacy: reason+=" Active backend is the legacy vise_core_get_ui_bridge.";break;
                case CanvasBackend::None: reason+=" ABI 1.10 Canvas unavailable and legacy vise_core_get_ui_bridge unavailable.";break;
            }
            hudHost->log(hudHost->ctx,VISE_LOG_WARN,{reason.data(),reason.size()});
        }
    }
    void drawCanvasNotice(const vise_draw_api_v1& draw)const{
        if(canvasBackend!=CanvasBackend::None&&failedCanvasFrames<canvasFailureThreshold)return;
        if(draw.size<offsetof(vise_draw_api_v1,measure_text)+sizeof(void*)||!draw.draw_rect)return;
        const bool pixels=draw.size>=offsetof(vise_draw_api_v1,measure_text_px)+sizeof(void*)&&
                          draw.draw_text_px&&draw.measure_text_px;
        if(!pixels&&(!draw.draw_text||!draw.measure_text))return;
        constexpr std::string_view message="当前外部 HUD 不支持动态 Canvas，请在 Display.ini 切换到 NativeSubtitle 或升级 VISE";
        const vise_str_view_t text{message.data(),message.size()};
        constexpr int weight=VISE_TEXT_WEIGHT_REGULAR;
        constexpr float pad=10.f;
        float size=pixels?std::clamp(draw.viewport_height*.019f,14.f,24.f):1.f;
        float width{},height{};
        const auto measure=[&]{
            if(pixels)draw.measure_text_px(draw.ctx,text,size,weight,&width,&height);
            else draw.measure_text(draw.ctx,text,size,&width,&height);
            return std::isfinite(width)&&std::isfinite(height)&&width>0&&height>0;
        };
        if(!measure())return;
        const float maxWidth=draw.viewport_width-4*pad;
        if(width>maxWidth){
            size*=maxWidth/width;
            if(!measure())return;
        }
        const float x=draw.viewport_width*.5f,y=std::round(draw.viewport_height*.06f);
        draw.draw_rect(draw.ctx,x-width*.5f-pad,y-pad*.5f,width+2*pad,height+pad,0,0,0,.78f,4);
        if(pixels)draw.draw_text_px(draw.ctx,x,y,text,size,weight,1,1,1,1,VISE_TEXT_ALIGN_CENTER);
        else draw.draw_text(draw.ctx,x,y,text,size,1,1,1,1,VISE_TEXT_ALIGN_CENTER);
    }
    std::atomic_flag rendering{};
    bool paintedEditorPreview{};
    // The serialized HUD callback owns its copy. Observation-only updates in
    // pending do not change any of the fields used in drawing or HUD events.
    uint64_t renderedBarRevision{};
    std::vector<Row> barRows;
    std::vector<std::optional<caption::Line>> convertedLines;
    std::shared_ptr<const caption::Line> panoramaLine;
    enum class PanoramaSource {None,Preview,Playback};
    PanoramaSource panoramaSource{};
    bool barLinesDirty{};
    unsigned fontRevision{},renderedFontRevision{};
    std::array<caption::Layer,4> layers;
    static constexpr size_t overheadLimit=lc::overhead::slotLimit;
    std::vector<caption::Layer> overheadLayers=std::vector<caption::Layer>(overheadLimit);
    std::vector<caption::OverheadMotion> overheadMotion=std::vector<caption::OverheadMotion>(overheadLimit);
    uint64_t overheadRevision{};
    bool overheadLayersActive{};
    void flushOverheadMotion(caption::OverheadMotion& motion){
        auto& stats=motion.stats;
        if(!stats.since)return;
        if(stats.raw.intervals||stats.draw.intervals){
            const auto handle=stats.raw.intervalMs()<<16|stats.draw.intervalMs();
            const auto value=stats.raw.jerkTenthPx()<<16|stats.draw.jerkTenthPx();
            std::lock_guard guard(lock);
            if(changes.size()<256)
                changes.push_back({"overhead_motion",motion.token,0,1,handle,value,true});
            else ++dropped;
        }
        stats={};
    }
    void clearOverheadLayers(const caption::CanvasApi& api,bool trackMotion=false){
        if(!overheadLayersActive)return;
        for(auto& layer:overheadLayers)layer.clear(api);
        if(trackMotion)for(auto& motion:overheadMotion)flushOverheadMotion(motion);
        std::ranges::fill(overheadMotion,caption::OverheadMotion{});
        overheadLayersActive=false;
    }
    void replaceOverhead(std::vector<caption::OverheadRow> rows){
        if(!std::ranges::equal(rows,pendingOverhead,[](const auto& a,const auto& b){
            return caption::sameLineSource(a.row,b.row);
        }))raster.invalidate();
        for(const auto& old:pendingOverhead){
            const auto token=old.row.token;
            if(std::none_of(rows.begin(),rows.end(),[&](const auto& r){
                return r.row.token==token&&r.slot.generation==old.slot.generation;
            })){
                std::replace(paintedHeads.begin(),paintedHeads.end(),token,uint64_t{});
                if(std::none_of(current.begin(),current.end(),[&](const auto& r){return r.token==token;}))
                    std::erase(painted,token);
            }
        }
        pendingOverhead=std::move(rows);
        ++overheadRevision;
    }

    std::array<uint64_t,overheadLimit> paintOverhead(const caption::CanvasApi& api,
                                         const vise_draw_api_v1& draw,const Anchor& style,
                                         uint64_t now,std::span<const caption::OverheadRow> overheadRows,
                                         std::vector<caption::Box>& occupied,
                                         std::array<caption::Timing,overheadLimit>& timing,bool smooth,bool trackMotion,
                                         caption::HudStats* stats,caption::Layer::RasterSource* source){
        overheadLayersActive=true;
        std::array<uint64_t,overheadLimit> shown{};
        const size_t count=std::min(overheadRows.size(),overheadLayers.size());
        const size_t none=overheadLayers.size();
        std::array<size_t,overheadLimit> indices;
        indices.fill(none);
        std::array<bool,overheadLimit> used{};
        // Reserve textures by actor identity. The published Tracker order
        // still determines draw order and which rows get first use of the space.
        for(size_t i=0;i<count;++i){
            if(overheadRows[i].row.until<=now)continue;
            const auto& slot=overheadRows[i].slot;
            for(size_t j=0;j<none;++j){
                const auto& prior=overheadMotion[j];
                if(!used[j]&&prior.token==slot.token&&prior.generation==slot.generation&&prior.poolId==slot.poolId){
                    indices[i]=j;used[j]=true;break;
                }
            }
        }
        for(size_t i=0;i<count;++i){
            const auto& entry=overheadRows[i];
            if(entry.row.until<=now)continue;
            const auto& slot=entry.slot;
            auto line=caption::toLine(entry.row);
            if(!line)continue;
            auto index=indices[i];
            if(index==none){
                index=std::find(used.begin(),used.end(),false)-used.begin();
                used[index]=true;
            }
            caption::applyTextStyle(*line,style,style.custom);
            auto& motion=overheadMotion[index];
            if(trackMotion){
                if(!motion.sameActor(slot))flushOverheadMotion(motion);
                else if(!motion.continuousWith(slot,draw.viewport_width,draw.viewport_height)){
                    motion.stats.raw.breakHistory();
                    motion.stats.draw.breakHistory();
                }
            }
            motion.sample(slot,draw.viewport_width,draw.viewport_height,now);
            const float rdt=motion.advance(now);
            if(trackMotion){
                if(!motion.stats.since)motion.stats.since=now;
                motion.stats.raw.record(slot.observedMs,motion.sampleX,motion.sampleY);
            }
            timing[i].start=std::max(timing[i].start,motion.start);
            if(smooth&&slot.fadeUntil)timing[i].until=std::min(timing[i].until,slot.fadeUntil);
            const float alpha=smooth?timing[i].overheadAlpha(now):1.f;
            if(alpha>0&&overheadLayers[index].paintOverhead(api,draw,style,*line,motion,
                    slot.distanceCm,occupied,alpha,now,rdt,stats,source)){
                shown[i]=slot.token;
                if(trackMotion)motion.stats.draw.record(now,occupied.back().x,occupied.back().y);
            }
            if(trackMotion&&now>=motion.stats.since+1000)flushOverheadMotion(motion);
        }
        for(size_t i=0;i<none;++i)if(!used[i]){
            overheadLayers[i].clear(api);
            if(trackMotion)flushOverheadMotion(overheadMotion[i]);
            overheadMotion[i]={};
        }
        return shown;
    }
    caption::LyricGroup lyrics;
    std::unique_ptr<caption::Lyrics3DRenderer> lyrics3dRenderer;

    menu::Surface panelLayer;
    caption::DisplayPanel panel;
    bool settingsPanelOpen{}; // Guarded by lock, including during Canvas retries.
    enum class HudProfiling { Off, Total, Stages };
    std::atomic<HudProfiling> profileHud{};
    std::atomic<lc::P> profiledHudUs{};
    std::mutex hudStatsLock;
    caption::HudStats profiledHudStats;
    void addHudStats(const caption::HudStats& frame){
        // Transfer a full frame at once, so a tick cannot split its stages
        // and cache decisions across different CSV rows.
        std::lock_guard guard(hudStatsLock);
        profiledHudStats.layoutUs+=frame.layoutUs;
        profiledHudStats.gdiUs+=frame.gdiUs;
        profiledHudStats.downsampleUs+=frame.downsampleUs;
        profiledHudStats.outlineUs+=frame.outlineUs;
        profiledHudStats.uploadUs+=frame.uploadUs;
        profiledHudStats.warpUs+=frame.warpUs;
        profiledHudStats.cacheHits+=frame.cacheHits;
        profiledHudStats.cacheMisses+=frame.cacheMisses;
        profiledHudStats.warpPixels3D+=frame.warpPixels3D;
        profiledHudStats.uploadBytes3D+=frame.uploadBytes3D;
        profiledHudStats.cacheHits3D+=frame.cacheHits3D;
        profiledHudStats.degradations3D+=frame.degradations3D;
        profiledHudStats.drawCalls3D+=frame.drawCalls3D;
    }
    void renderProfiled(const vise_draw_api_v1& draw){
        struct FrameStats {
            CaptionDisplay& display;
            caption::HudStats stats;
            ~FrameStats(){display.addHudStats(stats);}
        } frame{*this,{}};
        render(draw,clockMs(),&frame.stats,asyncHud());
    }
    static void VISE_CALL callback(void* user,const vise_draw_api_v1* draw) noexcept{
        auto lease=HudGate::enter(user);
        if(!lease)return;
        auto& self=*lease;
        if(self.rendering.test_and_set(std::memory_order_acquire))return;
        struct RenderExit {
            std::atomic_flag& flag;
            ~RenderExit(){flag.clear(std::memory_order_release);}
        } renderExit{self.rendering};
        struct HudTimer {
            std::atomic<lc::P>* total;
            lc::P start;
            ~HudTimer(){
                if(total)total->fetch_add(lc::diagnosticUs()-start,std::memory_order_relaxed);
            }
        };
        const auto mode=self.profileHud.load(std::memory_order_relaxed);
        const bool profile=mode!=HudProfiling::Off;
        HudTimer timer{profile?&self.profiledHudUs:nullptr,profile?lc::diagnosticUs():0};
        try{
            if(self.drawRetryUntil.load()>clockMs())return;
            if(!draw||draw->size<offsetof(vise_draw_api_v1,measure_text)+sizeof(void*)||
                !std::isfinite(draw->viewport_width)||!std::isfinite(draw->viewport_height)||
                draw->viewport_width<320||draw->viewport_height<200||
               draw->viewport_width>32768||draw->viewport_height>32768){
                self.beat=0;
                self.panel.invalidatePaint();return;
            }
            if(!self.closed){
                if(mode==HudProfiling::Stages)self.renderProfiled(*draw);
                else self.render(*draw,clockMs(),nullptr,self.asyncHud());
            }
            self.drawRetryUntil=0;
        }catch(...){self.panel.invalidatePaint();self.drawRetryUntil=clockMs()+250;}
    }
    // Never access game objects or retain draw pointers across HUD callbacks.
    void render(const vise_draw_api_v1& draw,uint64_t now=clockMs(),caption::HudStats* stats=nullptr,
                bool async=false){
        beat=now;
        // VISE dispatches this callback even with the overlay hidden. Keep
        // the heartbeat, but skip the shared model lock and empty frame work.
        const auto officialCanvas=caption::CanvasApi::fromDraw(draw);
        const auto& activeCanvas=selectCanvas(officialCanvas);
        if(hudParked())return;
        std::vector<const Row*> rows;
        std::vector<caption::OverheadRow> overheadRows;
        std::optional<Lyrics3DFrame> lyrics3dFrame;
        bool trackLyrics3D=false;
        caption::PreviewSnapshot preview{};
        bool panelOk=false,showCanvasNotice=false,emptyFrame=false,smooth=false,resetFonts=false,trackMotion=false;
        uint64_t pendingOverheadRevision{},rasterGeneration{};
        std::vector<caption::Timing> rowTiming;
        std::array<caption::Timing,overheadLimit> overheadTiming{};
        std::array<unsigned,4> revisions{};
        menu::Frame geometry{draw.viewport_width,draw.viewport_height};
        {
            std::lock_guard guard(lock);
            if(renderedFontRevision!=fontRevision){
                resetFonts=true;
                renderedFontRevision=fontRevision;
            }
            preview=panel.snapshot(now);
            showCanvasNotice=settingsPanelOpen;
            if(renderedBarRevision!=barRevision){
                auto next=pending;
                if(!std::ranges::equal(next,barRows,caption::sameLineSource))barLinesDirty=true;
                barRows=std::move(next);
                renderedBarRevision=barRevision;
            }
            smooth=hudSmoothMotion&&preview.edit.selected<0;
            revisions=motionRevision;
            overheadRows=pendingOverhead;
            trackMotion=tracking;
            pendingOverheadRevision=overheadRevision;
            rasterGeneration=raster.generation();
            if(pendingLyrics3D&&now<pendingLyrics3D->frame.until)lyrics3dFrame=pendingLyrics3D->frame;
            trackLyrics3D=lyrics3dFrame&&lyrics3dFrame->generation;
            // A delayed script callback is not an instruction to hide a cue.
            // Explicit clears and each cue's original deadline remain authoritative.
            auto timingFor=[&](const Row& row){
                const auto start=pendingStarts.find(row.token);
                const bool first=std::find(painted.begin(),painted.end(),row.token)==painted.end();
                return caption::Timing{row.token,start==pendingStarts.end()?now:start->second,row.until,first,
                    preview.edit.style[row.kind].motion};
            };
            for(const auto& row:barRows){
                if(row.kind>=4||!preview.edit.style[row.kind].custom||row.until<=now)continue;
                rows.push_back(&row);
                if(smooth)rowTiming.push_back(timingFor(row));
            }
            emptyFrame=rows.empty()&&overheadRows.empty()&&!lyrics3dFrame&&!lyrics.translationPending(now)&&preview.edit.selected<0&&
                preview.model.page==menu::Page::Hidden;
            if(emptyFrame){
                panel.clearGeometry();paintedHeads={};painted2D.clear();updatePainted({},rows,now,false,0);
                // A retrying panel is only temporarily hidden.
                if(panel.hidden())parked=true;
                if(lyrics3dHud&&lyrics3dHud->renderedGeneration)recordLyrics3DHud(nullptr,0,0);
            }
            if(smooth)for(size_t i=0;i<std::min(overheadTiming.size(),overheadRows.size());++i)
                overheadTiming[i]=timingFor(overheadRows[i].row);
        }
        if(resetFonts){
            for(auto& layer:layers)layer.invalidateFont();
            for(auto& layer:overheadLayers)layer.invalidateFont();
            lyrics.invalidateFont();
            if(lyrics3dRenderer){
                lyrics3dRenderer->clear(activeCanvas);
                lyrics3dRenderer.reset();
            }
        }
        if(barRows.empty()){
            convertedLines.clear();
            barLinesDirty=false;
        }else if(barLinesDirty&&preview.edit.selected<0){
            convertedLines.clear();
            convertedLines.reserve(barRows.size());
            for(const auto& row:barRows)convertedLines.push_back(caption::toLine(row));
            barLinesDirty=false;
        }
        const auto focus=preview.edit.selected;
        if(std::exchange(paintedEditorPreview,focus>=0)&&focus<0){
            // Only live textures may be held while waiting for another cue.
            for(auto& layer:layers){
                layer.clearTexture(activeCanvas);
                layer.forgetPresentation();
            }
            lyrics.clear(activeCanvas);
        }
        const bool yu7Editing=preview.model.panorama()&&preview.edit.style[3].usesPanorama();
        const Row* panoramaRow=nullptr;
        if(focus<0&&preview.edit.style[3].panorama2D()){
            const auto music=std::ranges::find_if(rows,[](const Row* row){return row->kind==3;});
            if(music!=rows.end())panoramaRow=*music;
        }
        const bool paintLiveLyrics3D=lyrics3dFrame&&!preview.edit.style[3].panorama2D()&&!yu7Editing;
        const auto nextPanoramaSource=panoramaRow?PanoramaSource::Playback:
            yu7Editing&&focus<0?PanoramaSource::Preview:PanoramaSource::None;
        if(std::exchange(panoramaSource,nextPanoramaSource)!=nextPanoramaSource&&lyrics3dRenderer)
            lyrics3dRenderer->clear(activeCanvas);
        if(!panoramaRow)panoramaLine.reset();
        trackLyrics3D=trackLyrics3D&&paintLiveLyrics3D;
        if((!lyrics3dFrame&&!yu7Editing&&!panoramaRow)||focus>=0){
            if(lyrics3dRenderer){
                lyrics3dRenderer->clear(activeCanvas);
                lyrics3dRenderer.reset();
            }
        }
        if(emptyFrame){
            misses.fill(0);
            for(auto& layer:layers)layer.forgetPresentation();
            lyrics.stop();
            clearOverheadLayers(activeCanvas,trackMotion);
            if(showCanvasNotice)drawCanvasNotice(draw);
            return;
        }
        auto& style=preview.edit.style;
        if(!glowNight.load(std::memory_order_relaxed)){
            for(auto& anchor:style)if(anchor.type.glowNightOnly)anchor.type.glowStrength=0;
            if(lyrics3dFrame&&lyrics3dFrame->style.lyrics3dStyle.type.glowNightOnly)
                lyrics3dFrame->style.lyrics3dStyle.type.glowStrength=0;
        }
        const auto& model=preview.model;
        const auto& cursor=preview.pointer;
        CanvasFrame canvasFrame{activeCanvas};
        const auto api=canvasFrame.api();
        caption::RasterWorker::Frame rasters{raster,rasterGeneration,renderedFontRevision};
        auto* source=async?&rasters:nullptr;
        std::vector<caption::Line> lines[4];
        std::vector<caption::Timing> timing[4];
        std::vector<uint64_t> shown;
        caption::Lyrics3DMetrics frameMetrics;
        caption::Lyrics3DDrawStages stages;
        unsigned faults=0;
        if((lyrics3dFrame||yu7Editing||panoramaRow)&&focus<0){
            const int vw=int(draw.viewport_width),vh=int(draw.viewport_height);
            if(!lyrics3dRenderer)lyrics3dRenderer=std::make_unique<caption::Lyrics3DRenderer>();
            if(panoramaRow){
                if(const auto& line=convertedLines[panoramaRow-barRows.data()]){
                    const auto panoramaStyle=caption::yu7::screenStyle(style[3]);
                    const auto clock=panoramaRow->clock;
                    const float age=clock.elapsedMs(now)*.001f;
                    const float duration=clock.lineEndMs>clock.lineStartMs?(clock.lineEndMs-clock.lineStartMs)*.001f:0.f;
                    if(panoramaLine&&(panoramaLine->track!=line->track||panoramaLine->station!=line->station))
                        lyrics3dRenderer->clear(api);
                    if(!panoramaLine||*panoramaLine!=*line||panoramaLine->clock!=clock){
                        auto sample=*line;
                        sample.clock=clock;
                        panoramaLine=std::make_shared<const caption::Line>(std::move(sample));
                    }
                    caption::Lyrics3DItem item{
                        panoramaLine->token,panoramaLine,{},1.f,clock.observedMs,age,duration
                    };
                    const auto metrics=lyrics3dRenderer->paint(api,std::span(&item,1),panoramaStyle,vw,vh,now,stats);
                    if(metrics.sources[0].drawn)shown.push_back(metrics.sources[0].token);
                }
            }else if(paintLiveLyrics3D){
                auto& frame=*lyrics3dFrame;
                if(frame.vw!=vw||frame.vh!=vh)
                    for(auto& item:frame.items)item.quad.valid=false;
                frameMetrics=lyrics3dRenderer->paint(api,std::span(frame.items).first(frame.count),frame.style,vw,vh,now,stats,
                                                     frame.hasCamera?&frame.camera:nullptr,trackLyrics3D?&stages:nullptr,
                                                     source,{},&draw);
            }else if(yu7Editing){
                // Sample panorama layout when editing without an active song.
                static const std::array<std::shared_ptr<const caption::Line>,3> demoLines{[] {
                    auto mk=[](uint64_t tok,std::wstring_view zh,std::wstring_view en,const wchar_t* next){
                        auto l=std::make_shared<caption::Line>();
                        l->token=tok;l->music=true;l->track=0x595537u;l->station=1u;
                        l->text=std::wstring(zh)+L"\n"+std::wstring(en);
                        l->originalAt=zh.size()+1;l->next=next;
                        return l;
                    };
                    return std::array<std::shared_ptr<const caption::Line>,3>{
                        mk(90001,L"电车拐过清晨的街角",L"A streetcar rounds the corner at dawn",L"云影爬上旧仓库"),
                        mk(90002,L"云影爬上旧仓库",L"Cloud shadows climb the old warehouse",L"桥下浮起一圈涟漪"),
                        mk(90003,L"桥下浮起一圈涟漪",L"A ripple spreads beneath the bridge",L"电车拐过清晨的街角")
                    };
                }()};
                const size_t idx=size_t((now/3200)%demoLines.size());
                const auto elapsed=uint32_t(now%3200);
                auto line=std::make_shared<caption::Line>(*demoLines[idx]);
                line->clock={elapsed,0,3200,now,true};
                caption::Lyrics3DItem sample{
                    line->token,line,{},1.f,now,elapsed*.001f,3.2f,false,0.f
                };
                lyrics3dRenderer->paint(api,std::span(&sample,1),caption::yu7::screenStyle(style[3]),vw,vh,now,stats);
            }
            if(yu7Editing){
                const auto geom=caption::yu7::computeLayout(style[3],vw,vh);
                geometry.yu7Box=geom.bounds;
                geometry.yu7Center={geom.cx,geom.cy};
                if(draw.draw_rect_outline)
                    draw.draw_rect_outline(draw.ctx,geom.bounds.x,geom.bounds.y,geom.bounds.w,geom.bounds.h,1,1,1,.92f,2,2);
                if(draw.draw_rect){
                    for(float x:{geom.bounds.x,geom.bounds.x+geom.bounds.w})
                        for(float y:{geom.bounds.y,geom.bounds.y+geom.bounds.h})
                            draw.draw_rect(draw.ctx,x-5,y-5,10,10,1,1,1,1,1);
                }
            }
        }
        if(focus>=0){
            // Stable editing samples never count as real displayed subtitles.
            for(int i=0;i<4;++i){
                const auto policy=style[i].lyricPolicy(false);
                if(i==3)lines[i].push_back(caption::editorLyricExample(style[i],model.showTitle,model.showNotes,now));
                else lines[i].push_back(caption::editorExample(i,model.showSpeaker&&model.labels[i],
                    policy.language,false,model.showTitle,model.showNotes,policy.primary));
            }
        }else if(!rows.empty()){
            for(size_t i=0;i<rows.size();++i){
                const auto& row=*rows[i];
                if((row.kind==1&&style[1].overheadOnly())||
                   (row.kind==3&&(yu7Editing||panoramaRow||paintLiveLyrics3D)))continue;
                if(const auto& line=convertedLines[rows[i]-barRows.data()]){
                    lines[row.kind].push_back(*line);
                    lines[row.kind].back().clock=row.clock;
                    if(smooth)timing[row.kind].push_back(rowTiming[i]);
                }
            }
        }
        if(lines[3].size()!=1||!style[3].custom)lyrics.stop();
        const auto* music=lines[3].size()==1?&lines[3].front():nullptr;
        const bool lyricEnded=music&&music->clock.lineEndMs&&music->clock.timelineMs(now)>=music->clock.lineEndMs;
        lyrics.updateTranslation(style[3],lyricEnded?nullptr:music,now,focus<0&&paintLiveLyrics3D);
        // Draw the selected lane last, without manufacturing any playback tickets.
        std::vector<caption::Box> occupied;
        for(size_t i=0;i<layers.size();++i){
            if(lines[i].empty()||!style[i].custom)layers[i].forgetPresentation();
            else if(!smooth||renderedMotionRevision[i]!=revisions[i])layers[i].stopMotion();
        }
        renderedMotionRevision=revisions;
        for(int pass=0;pass<5;pass++){
            int i=pass==4?focus:pass;
            if(i<0||(pass<4&&i==focus))continue;
            if(!style[i].custom||lines[i].empty()){misses[i]=0;continue;}
            const auto retryAt=laneRetryAt[i].load();
            if(now<retryAt)continue;
            caption::Box box;
            for(auto& line:lines[i])caption::applyTextStyle(line,style[i]);
            bool drawn=false,waiting=false;
            auto busy=focus<0?&occupied:nullptr;
            const bool effects=i==3&&lines[i].size()==1&&lines[i].front().lyricPresentation;
            const bool legacyRolling=i==3&&!effects&&style[i].rollsLyrics2D()&&lines[i].size()==1;
            if(effects||legacyRolling){
                drawn=effects?lyrics.paintEffects(api,draw,style[i],lines[i].front(),i==focus,box,busy,now,stats,source,&waiting):
                    lyrics.paint(api,draw,style[i],lines[i].front(),i==focus,box,busy,now,stats,source,&waiting);
                if(drawn){
                    layers[i].forgetPresentation();
                    if(focus<0&&!waiting)shown.push_back(lines[i].front().token);
                }
            }
            if(!drawn&&(!waiting||(legacyRolling&&lyrics.compactLayout)))
                drawn=layers[i].paint(api,draw,style[i],lines[i],i==focus,box,busy,timing[i],now,stats,source,
                                      &waiting,focus<0?&shown:nullptr);
            if(!drawn){
                if(waiting)continue;
                // A lost texture must not disable the settings panel or other lanes.
                faults|=1u<<i;
                if(retryAt||++misses[i]>=3)laneRetryAt[i]=now+laneRetryMs;
                continue;
            }
            misses[i]=0;
            if(retryAt)laneRetryAt[i]=0;
            if(focus<0){
                auto occupiedBox=box;
                if(style[i].backdrop&&!style[i].background.radial){
                    const float pad=float(style[i].background.padding);
                    occupiedBox={box.x-pad,box.y-pad,box.w+2*pad,box.h+2*pad};
                }
                occupied.push_back(occupiedBox);
            }
            geometry.captions[i]=box;
            if(focus==i&&draw.draw_rect)for(float x:{box.x,box.x+box.w}){
                for(float y:{box.y,box.y+box.h})draw.draw_rect(draw.ctx,x-5,y-5,10,10,1,1,1,1,1);
                draw.draw_rect(draw.ctx,x-4,box.y+box.h/2-6,8,12,.3f,.9f,1,1,2);
            }
        }
        std::array<uint64_t,overheadLimit> shownOverhead{};
        if(!overheadRows.empty()&&focus<0&&style[1].overhead){
            auto headStyle=style[1];
            if(!headStyle.custom){
                const caption::Typeface bundled;
                headStyle.type.slot=bundled.slot;
                headStyle.type.weight=bundled.weight;
                headStyle.type.ink=bundled.ink;
                headStyle.type.outline=bundled.outline;
                // Anchor carries the binding snapshot, so font reload on the
                // script thread cannot change the resources used by this frame.
                headStyle.type.family=style[1].type.fallback;
                headStyle.type.fallback=style[1].type.fallback;
                headStyle.widthBP=0;
                headStyle.opacity=100;
            }
            headStyle.backdrop=headStyle.overheadBackdrop;
            shownOverhead=paintOverhead(api,draw,headStyle,now,overheadRows,occupied,overheadTiming,smooth,trackMotion,
                                       stats,source);
        }else clearOverheadLayers(activeCanvas,trackMotion);
        lyrics.paintTranslation(api,draw,style[3],now,stats,source);
        if(model.page!=menu::Page::Hidden){
            try{
                panelOk=panelLayer.draw(api,model,cursor,geometry);
                if(!panelOk)panel.retryAfter(now);
                if(cursor.x>=0&&cursor.y>=0&&model.mouse){
                    auto x=cursor.x*geometry.vw,y=cursor.y*geometry.vh;
                    auto hit=geometry.hit(x,y,model.selected);
                    if(hit.action!=menu::Action::None&&hit.action!=menu::Action::Move&&draw.draw_rect_outline){
                        auto b=hit.area;draw.draw_rect_outline(draw.ctx,b.x,b.y,b.w,b.h,1,1,1,.9f,2,1);
                    }
                    if(cursor.draw&&draw.draw_rect){
                        draw.draw_rect(draw.ctx,x-6,y-6,12,12,.01f,.05f,.1f,1,6);
                        draw.draw_rect(draw.ctx,x-4,y-4,8,8,1,1,1,1,4);
                    }
                }
            }catch(...){panelOk=false;panel.retryAfter(now);}
        }
        diagnoseCanvas(canvasFrame);
        if(showCanvasNotice)drawCanvasNotice(draw);
        std::lock_guard guard(lock);
        // A script clear or replacement may have arrived during host drawing.
        if(pendingOverheadRevision!=overheadRevision){
            std::erase_if(overheadRows,[&](const auto& drawn){
                return std::none_of(pendingOverhead.begin(),pendingOverhead.end(),[&](const auto& pending){
                    return pending.row.token==drawn.row.token&&pending.slot.generation==drawn.slot.generation;
                });
            });
            for(auto& token:shownOverhead)if(token&&std::none_of(overheadRows.begin(),overheadRows.end(),
                [&](const auto& drawn){return drawn.row.token==token;}))token=0;
        }
        paintedHeads=shownOverhead;
        for(auto token:shownOverhead)if(token)shown.push_back(token);
        if(lyrics3dHud&&(trackLyrics3D||lyrics3dHud->renderedGeneration)){
            recordLyrics3DHud(trackLyrics3D?&*lyrics3dFrame:nullptr,
                              int(draw.viewport_width),int(draw.viewport_height),stages);
        }
        if(paintLiveLyrics3D&&pendingLyrics3D){
            for(auto& source:frameMetrics.sources)
                if(source.token&&std::ranges::none_of(pendingLyrics3D->frame.items,[&](const auto& item){
                    return item.token==source.token;
                }))source={};
            pendingLyrics3D->metrics=frameMetrics;
            for(const auto& source:frameMetrics.sources)if(source.drawn&&source.token==pendingLyrics3D->frame.activeToken)
                drawnLyrics3D=source.token;
        }else frameMetrics={};
        painted2D=shown;
        for(const auto& source:frameMetrics.sources)if(source.drawn)shown.push_back(source.token);
        updatePainted(std::move(shown),rows,now,focus>=0,faults,overheadRows,frameMetrics.sources);
        panel.completeFrame(preview.generation,std::move(geometry),panelOk,model.page);
    }
};
