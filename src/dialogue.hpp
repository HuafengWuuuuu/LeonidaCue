#pragma once

#include "output_custom.hpp"
#include "output_native.hpp"
#include "output_notification.hpp"
#include "lyrics3d_telemetry.hpp"

// Script tick owns the game-facing state. Coordinate all channels only after
// the shared timing and priority rules and the individual channel gates.
class NativeDialogue {
public:
    using Ticket = dialogue::Ticket;
    using SpeakerLabels = dialogue::SpeakerLabels;
    struct Lyrics3DSelection {
        caption::lyrics3d::RouteDecision route;
        const Ticket* candidate{};
        uint64_t continuing{};
        const Ticket* selected{};
        dialogue::Admission* admission{};
    };

    static bool hasSelectedLanguage(const cue::Choice& line,int language){
        return caption::hasSelectedLanguage(line,language)||!line.text.empty();
    }

    bool storyObserved_{};
    CaptionDisplay display;

private:
    using Choice = cue::Choice;

    const vise_host_api_v1* host_;
    dialogue::NativeOutput native_;
    dialogue::NotificationOutput notifications_;
    dialogue::CustomOutput custom_{display};

#ifdef LC_TEST
    friend struct FakeUI;
#endif

    // Detached copies, never pointers to a disappearing or recycled audio slot.
    static constexpr size_t pedLimit=lc::overhead::pedLimit;
    SpeakerLabels labels;
    uintptr_t labelManager{};
    std::vector<Ticket> heldPed;
    struct HeadTicket {Ticket ticket;bool confirmed{};};
    std::vector<HeadTicket> headTickets_;
    uintptr_t heldManager{};
    std::optional<dialogue::NotificationRow> previewNotice;
    // Keep preview IDs distinct from live tickets and exactly representable in Luau.
    uint64_t previewToken=1ull<<52;
    uint64_t previewSent{};
    bool paused_{};

    static void updateHeldPosition(Ticket& ticket,uint64_t now){
        const auto remaining=ticket.deadline-now;
        if(remaining<=ticket.line.end)ticket.line.position=ticket.line.end-uint32_t(remaining);
    }

    static std::string plainNotification(std::string_view text){
        std::string body;
        body.reserve(text.size());
        while(!text.empty()){
            if(text.starts_with("~HC_0x")){
                constexpr size_t prefix=6;
                const auto end=text.find_first_not_of("0123456789abcdefABCDEF",prefix);
                if(end!=std::string_view::npos&&end>prefix&&text[end]=='~'){
                    text.remove_prefix(end+1);
                    continue;
                }
            }
            if(text.starts_with("~s~")){
                text.remove_prefix(3);
                continue;
            }
            if(text.starts_with("\r\n"))text.remove_prefix(1);
            const auto ch=static_cast<unsigned char>(text.front());
            if(ch=='\n')body+="~n~";
            else body+=ch<0x20||ch==0x7f?' ':text.front();
            text.remove_prefix(1);
        }
        return body;
    }

    static std::string formatNotification(const caption::TextLines& lines){
        constexpr size_t limit=255;
        constexpr std::string_view separator="~n~";
        auto body=plainNotification(lines.first);
        if(body.size()>limit){
            auto end=limit;
            // Never cut a UTF-8 code point or a game newline marker in half.
            while(end&&(static_cast<unsigned char>(body[end])&0xc0)==0x80)--end;
            if(!end)return {};
            const auto marker=body.rfind(separator,end-1);
            if(marker!=std::string::npos&&marker+separator.size()>end)end=marker;
            body.resize(end);
        }else if(!lines.second.empty()){
            auto original=plainNotification(lines.second);
            if(!original.empty()&&body.size()+separator.size()+original.size()<=limit){
                body+=separator;
                body+=original;
            }
        }
        return body;
    }

    bool holding(uint64_t token)const{
        return std::any_of(heldPed.begin(),heldPed.end(),[&](auto& p){return p.line.token==token;});
    }

    void confirmPed(uint64_t now,const Ticket& p,uintptr_t manager,size_t barLimit){
        if(display.anchors[1].overheadOnly()||!display.enabled(1)||!p.deadline||now>=p.deadline||
           holding(p.line.token)||heldPed.size()>=barLimit)return;
        heldPed.push_back(p);
        heldManager=manager;
    }

    void clearOutputs(const dialogue::Events& events){
        native_.clearPedestrians();
        heldPed.clear();
        headTickets_.clear();
        heldManager=0;
        custom_.clear();
        previewNotice.reset();
        notifications_.clear(events);
    }

public:
    explicit NativeDialogue(const vise_host_api_v1* host):host_(host),native_(host),notifications_(host){}

    void setPaused(bool paused){
        paused_=paused;
        if(paused_)previewNotice.reset();
    }

    bool previewNative(unsigned kind,cue::Trace& trace,bool available=true,
                       std::optional<int> notes={},std::optional<int> title={}){
        if(kind>=display.anchors.size()||display.anchors[kind].custom)return false;
        const auto now=trace.now?trace.now:CaptionDisplay::clockMs();
        const auto& anchor=display.anchors[kind];
        const bool notification=anchor.notification;
        Choice sample;
        sample.kind=kind;
        trace.event("panel_preview_request",sample,notification?1u:0u);
        if(paused_||!available)return false;
        static constexpr const char* examples[]={
            "字幕预览：调度中心，收到。","字幕预览：今晚去海边吗？",
            "字幕预览：接下来是天气预报。","字幕预览：沿着海岸一路向南。"
        };
        static constexpr const char* originals[]={
            "Dispatch, copy that.","Want to go to the beach tonight?",
            "Coming up next: the weather forecast.","Heading south along the coast."
        };
        sample.text=examples[kind];
        sample.original=originals[kind];
        auto lines=kind==3?caption::lyricLines(sample.text,sample.original,anchor.lyricPolicy(false),notes.value_or(display.showNotes)):
                           caption::dialogueLines(sample,anchor.language,false);
        if(kind==3){
            const int mask=caption::lyricTitleMask(lines,title.value_or(display.showTitle));
            if(mask){
                const auto prefix=caption::SongTitles::nativePrefix("歌曲名称");
                if((mask&1)&&!lines.first.empty())lines.first.insert(0,prefix);
                if((mask&2)&&!lines.second.empty())lines.second.insert(0,prefix);
            }
        }
        sample.text=notification?formatNotification(lines):lines.joined("~n~");
        const auto duration=uint32_t(display.anchors[kind].nativePreviewMs);
        if(!notification)return native_.preview(sample.text.c_str(),duration,dialogue::Events(trace));
        if(!host_||!host_->emit_event)return false;
        sample.token=++previewToken;
        previewNotice=dialogue::NotificationRow{.line=std::move(sample),.key=previewToken,.until=now+duration,.preview=true};
        return true;
    }

    void clearPed(cue::Trace& trace){clearOutputs(dialogue::Events(trace));}
    bool notified(uint64_t token)const{return token&&notifications_.presenting(token);}
    bool retainsLyricsNotification()const{return display.notification(3)&&notifications_.retains(3);}
    bool confirmed(uint64_t token) const {return native_.confirmed(token)||custom_.confirmed(token);}
    bool confirmedHead(const HeadTicket& head)const{
        return head.confirmed||display.headVisible(head.ticket.line.token);
    }
    const auto& headTickets()const{return headTickets_;}
    bool presentingBar(uint64_t token)const{
        return holding(token)||native_.presenting(token)||notifications_.presenting(token)||display.presentingBar(token);
    }
    void clearHeads(){headTickets_.clear();display.clearOverhead();}
    bool presenting(uint64_t token) const {
        return native_.presenting(token)||custom_.presenting(token)||notifications_.presenting(token);
    }

    void tick(std::vector<Ticket*>& options,cue::Trace& trace,bool lyricsResolved=false,
              const lc::overhead::Routing* routing=nullptr,Lyrics3DSelection* lyrics3d=nullptr,
              bool allowMusic2D=true){
        const dialogue::Events events(trace);
        using enum caption::lyrics3d::RouteDecision;
        const bool redirectMusic=lyrics3d&&lyrics3d->route!=FallbackRegular;
        const bool overheadOnly=display.anchors[1].overheadOnly();
        if(!display.overheadAvailable())routing=nullptr;
        const auto blocksBar=[&](uint64_t token){return routing&&routing->blocksBar(token);};
        // The tracker assigns head slots before the bar can claim its share.
        const size_t headCount=routing?std::count_if(routing->slots.begin(),routing->slots.end(),
                                                    [](const auto& slot){return slot.visible;}):0;
        const auto& npcStyle=display.anchors[1];
        const size_t barLimit=routing?routing->barLimit():
            size_t(caption::display_fields::npcTotalLimit.bounded(npcStyle.npcTotalLimit,6));
        const size_t partyLimit=size_t(caption::display_fields::npcGroupLimit.bounded(npcStyle.npcGroupLimit,3));
        if(overheadOnly)heldPed.clear();
        const bool nativeBound=native_.bound(events);
        if(nativeBound&&!native_.hasTracked()&&options.empty()&&heldPed.empty()&&headTickets_.empty()&&
           !custom_.hasPedestrians()&&notifications_.empty()&&!previewNotice&&!custom_.hasRows()){
            custom_.publishIdle(events.now());return;
        }
        dialogue::NativeOutput::Snapshot s{};
        const bool snapshotOk=nativeBound&&native_.snapshot(s,events);
        const bool storyUnknown=!snapshotOk||s.story_unknown;
        const uintptr_t activeManager=snapshotOk?s.manager:(heldManager?heldManager:labelManager);
        if(snapshotOk){
            if(labelManager!=s.manager){
                labels={};labelManager=s.manager;
            }
            if(native_.resetForManager(s.manager,events)){
                std::erase_if(heldPed,[&](const Ticket& p){
                    return p.barLane==dialogue::BarLane::native;
                });
            }
        }
        // Head slots have their own current binding. A bar lease from an
        // earlier frame cannot reappear after that binding is hidden or lost.
        const auto expiredOrRouted=[&](const Ticket& p){
            return !display.enabled(1)||p.deadline<=events.now()||blocksBar(p.line.token);
        };
        const bool trimBar=heldPed.size()>barLimit;
        if(headCount||trimBar){
            std::erase_if(heldPed,expiredOrRouted);
            if(heldPed.size()>barLimit)heldPed.resize(barLimit);
        }
        auto confirmBar=[&](const Ticket& p){
            if(!blocksBar(p.line.token))confirmPed(events.now(),p,activeManager,barLimit);
        };
        custom_.observe(activeManager,confirmBar);
        std::erase_if(heldPed,expiredOrRouted);
        if(snapshotOk){
            if(!native_.observe(s,events,[&](const std::vector<Ticket>& pedestrians){
                for(const auto& p:pedestrians)confirmBar(p);
            })){
                // A reused ID invalidates only the native lane. A pending
                // record with that ID need not be visible as a story line.
                std::erase_if(heldPed,[&](const Ticket& p){
                    return p.barLane==dialogue::BarLane::native;
                });
            }
        }
        const unsigned hudLanes=custom_.available();
        const auto barLane=[&](unsigned kind) {
            if(custom_.uses(kind,hudLanes))return dialogue::BarLane::custom;
            if(display.notification(kind))return dialogue::BarLane::notification;
            return dialogue::BarLane::native;
        };
        std::erase_if(heldPed,[&](const Ticket& p){return p.barLane!=barLane(1);});
        const bool native=snapshotOk&&s.story_visible;
        if(snapshotOk&&events.logging()&&native!=storyObserved_){
            storyObserved_=native;
            events.emit("brief_story_visible",{},0,native);
        }
        const bool queuedOther=snapshotOk&&s.pending>s.own_pending_count;
        dialogue::Originals originals;
        if(native&&(custom_.hasRows()||!heldPed.empty()||!headTickets_.empty()||!notifications_.empty()||std::any_of(options.begin(),options.end(),[](auto p){
            return !p->done&&p->line.kind>=2;
        }))){
            native_.readOriginals(originals,s);
        }
        // A confirmed line owns its row until its original deadline. A newer
        // playback sample may shorten it, but can never restart its duration.
        for(auto& p:heldPed){
            for(auto q:options)if(q->line.token==p.line.token){
                auto& c=q->line;
                if(c.position>=c.end)p.deadline=events.now();
                else p.deadline=std::min(p.deadline,events.now()+(c.end-c.position));
                if(!p.party&&q->party)p.party=q->party;
                if(q->observation.token()==c.token)p.observation=q->observation;
                if(!c.original.empty())p.line.original=c.original;
            }
            if(native&&originals.contains(p.line.plain)){
                events.emit("native_same_text",p.line);p.deadline=events.now();
            }
            if(p.deadline<=events.now()){
                for(auto q:options)if(q->line.token==p.line.token)q->done=true;
            }else updateHeldPosition(p,events.now());
        }
        std::erase_if(heldPed,[&](auto& p){return !display.enabled(1)||p.deadline<=events.now();});
        std::vector<Ticket*> render;
        for(auto& p:heldPed)render.push_back(&p);
        for(auto p:options)if(!holding(p->line.token)&&!(routing&&routing->holdsHead(p->line.token)))
            render.push_back(p);
        std::vector<HeadTicket> nextHeads;
        if(routing)for(auto& head:headTickets_){
            auto& t=head.ticket;
            if(!hasSelectedLanguage(t.line,display.anchors[1].language))continue;
            if(!display.enabled(1)||!routing->retainsHead(t.line.token)||t.deadline<=events.now())continue;
            if(native&&originals.contains(t.line.plain)){
                events.emit("native_same_text",t.line);
                for(auto p:options)if(p->line.token==t.line.token)p->done=true;
                continue;
            }
            head.confirmed=confirmedHead(head);
            if(routing->holdsHead(t.line.token)&&head.confirmed){
                updateHeldPosition(t,events.now());
                render.push_back(&t);
            }
            if(!routing->slot(t.line.token)&&head.confirmed)nextHeads.push_back(head);
        }
        // Reserve space for confirmed sentences in first-visible order. The
        // current distance vote only governs new admissions, never these tails.
        std::sort(render.begin()+heldPed.size(),render.end(),[](auto a,auto b){
            if(a->line.kind!=b->line.kind)return a->line.kind<b->line.kind;
            return a->line.token<b->line.token;
        });
        size_t bytes=0;
        std::vector<CaptionDisplay::Row> overlay;
        std::vector<caption::OverheadRow> overhead;
        auto customKind=[&](unsigned kind){
            return custom_.uses(kind,hudLanes);
        };
        std::vector<Choice> nextLines;
        std::vector<dialogue::NotificationRow> noticeRows;
        uint32_t duration=0;
        std::vector<Ticket> nextPed;
        std::optional<uint64_t> admitting; // zero is the ungrouped pool
        for(auto p:render){
            const auto& c=p->line;
            if(c.kind>=display.anchors.size())continue;
            const bool floating=c.kind==3&&redirectMusic;
            if(floating&&(lyrics3d->route!=Render3D||p!=lyrics3d->candidate))continue;
            if(c.kind==3&&!floating&&!allowMusic2D)continue;
            const auto& anchor=display.anchors[c.kind];
            const bool hasLanguage=c.kind==3?
                !caption::selectLyricTracks(c.text,c.original,anchor.lyricPolicy(floating)).first.text.empty():
                hasSelectedLanguage(c,anchor.language);
            if(!hasLanguage){
                if(floating&&lyrics3d->admission)*lyrics3d->admission=dialogue::Admission::Language;
                continue;
            }
            const auto* slot=routing&&c.kind==1?routing->slot(c.token):nullptr;
            if(c.kind==1&&!slot&&(overheadOnly||blocksBar(c.token)))continue;
            auto titleSkip=[&](const char* event){if(c.kind==3)events.emit(event,c);};
            if(c.kind==3)
                events.emit("title_stage",c,uint32_t(display.titleCount()),
                            floating?anchor.lyrics3dStyle.showTitle:display.showTitle!=0);
            const auto head=slot?std::find_if(headTickets_.begin(),headTickets_.end(),
                [&](const auto& prior){return prior.ticket.line.token==c.token;}):headTickets_.end();
            bool keep=holding(c.token)||(head!=headTickets_.end()&&confirmedHead(*head));
            if(slot&&keep&&native&&originals.contains(c.plain)){
                events.emit("native_same_text",c);p->done=true;continue;
            }
            bool custom=!floating&&customKind(c.kind);
            bool notification=!floating&&display.notification(c.kind);
            bool nativeChannel=!floating&&!slot&&!custom&&!notification;
            auto admit=[&](Ticket& ticket){return dialogue::eligible(ticket,keep,display.enabled(c.kind),native,queuedOther,
                nativeChannel,!floating&&storyUnknown&&!native,
                originals,nextLines,events,
                [&]{
                    if(floating)return lyrics3d->continuing==c.token;
                    if(slot)return head!=headTickets_.end()&&display.headVisible(c.token);
                    if(custom)return display.presentingBar(c.token);
                    if(notification)return notifications_.presenting(c.token);
                    return native_.presenting(c.token);
                },
                [&]{return custom&&anchor.rolling&&!anchor.panorama2D();},
                [&]{return !slot&&notification;},
                [&]{return notifications_.presenting(c.token);},
                [&](uint64_t until){return notifications_.continues(c,until,events.now());},
                floating?lyrics3d->admission:nullptr,uint32_t(anchor.tailMs));};
            const auto end=[&]{
                if(!slot||!p->quiet)return admit(*p);
                auto distanceOnly=*p;
                distanceOnly.quiet=false;
                auto allowed=admit(distanceOnly);
                p->done=distanceOnly.done;p->resume=distanceOnly.resume;
                p->blocked=distanceOnly.blocked;p->waiting=distanceOnly.waiting;
                return allowed;
            }();
            if(!end)continue;
            if(floating){
                p->deadline=*end;
                lyrics3d->selected=p;
                continue;
            }
            if(c.kind==1&&!keep&&!slot){
                if(!admitting)admitting=p->party;
                if(!routing&&*admitting!=p->party){titleSkip("title_skip_party");continue;}
                auto occupied=std::count_if(nextPed.begin(),nextPed.end(),
                    [&](const Ticket& q){return q.party==p->party;});
                const size_t groupBudget=p->party?partyLimit:3;
                if(nextPed.size()>=barLimit||((!routing||p->party)&&size_t(occupied)>=groupBudget)){
                    if(!p->waiting)events.emit("npc_limit",c);
                    p->waiting=true;titleSkip("title_skip_npc_limit");continue;
                }
            }
            auto line=c;
            labels.label(*p,line,events.now(),*end);
            p->applyRoute(line);
            if(c.kind!=3&&anchor.language==caption::Original){
                // Catalogs omit same-text originals. Keep the fallback local to rendering.
                if(line.original.empty())line.original=line.kind!=3&&line.text.starts_with("~HC_0x")?
                    caption::bodyText(line):line.text;
            }
            if(slot){
                p->deadline=*end;
                custom_.stageOverhead(overhead,line,*p,events,*slot);
                nextHeads.push_back({*p,head!=headTickets_.end()&&head->confirmed});
                continue;
            }
            caption::TextLines visible;
            if(line.kind==3){
                const bool titleHit=display.hasSongTitle(line.track);
                events.emit("title_reached",line,display.titleTableLoaded()?1:0,titleHit?1:0);
                bool applied=false;
                if(!custom)visible=display.songLines(line,false,true,nullptr,&applied);
                else applied=titleHit&&display.showTitle;
                if(display.titleTableLoaded()){
                    events.emit(applied?"title_applied":titleHit?"title_lookup_hit":"title_lookup_miss",
                                line,line.track,applied?1:0);
                }
            }else if(!custom)visible=caption::dialogueLines(line,anchor.language,display.speaker(line.kind));
            constexpr size_t nativeTextLimit=999;
            size_t combined=nativeChannel?bytes+visible.first.size()+(bytes?3:0):bytes;
            if(combined>nativeTextLimit){
                if(!p->waiting)events.emit("text_limit",c);
                p->waiting=true;continue;
            }
            if(notification)line.text=formatNotification(visible);
            else if(nativeChannel){
                if(!visible.second.empty()&&visible.second.size()+3<=nativeTextLimit-combined){
                    combined+=3+visible.second.size();
                    line.text=visible.joined("~n~");
                }else line.text=std::move(visible.first);
            }
            bytes=combined;
            nextLines.push_back(std::move(line));
            // Never extend the original expiry when a different speaker joins.
            p->deadline=*end;
            if(c.kind==1){
                auto& ped=nextPed.emplace_back(*p);
                ped.barLane=barLane(1);
            }
            if(custom){
                custom_.stage(overlay,nextLines.back(),c.kind==1?nextPed.back():*p,events);
                continue;
            }
            if(notification){
                // Cue offsets use the audio clock. Only the ticket deadline
                // shares the monotonic clock used by events.now().
                noticeRows.push_back({nextLines.back(),c.token,*end});
                continue;
            }
            duration=std::min(duration?duration:UINT32_MAX,uint32_t(p->deadline-events.now()));
        }
        // Split only after the common priority, timing, party and duplicate checks.
        custom_.setManager(activeManager);
        // Retire only the affected notifications. A failed event keeps the
        // previous snapshot active: defer that token until the next retry.
        if(previewNotice){
            const auto now=events.now();
            const auto key=previewNotice->key;
            // Retain the toast's identity in the shared snapshot until it expires.
            // An unsuccessful dispatch is consumed just like a successful click.
            if(paused_||now>=previewNotice->until||(previewSent==key&&!notifications_.presenting(key)))
                previewNotice.reset();
            else{
                previewSent=key;
                noticeRows.push_back(*previewNotice);
            }
        }
        notifications_.syncNotifications(std::move(noticeRows),options,originals,events,
                                         [&](unsigned kind){
            return (kind!=3||(!redirectMusic&&allowMusic2D))&&display.notification(kind);
        });
        // An older HUD snapshot can retain omitted rows through their deadline.
        // While heads occupy slots, retain only the bar rows admitted this tick.
        std::array<uint64_t,pedLimit> barTokens{};
        lc::overhead::Routing retention;
        const bool limitBarRows=headCount||barLimit!=lc::overhead::defaultPedLimit||trimBar;
        if(limitBarRows){
            size_t count=0;
            for(const auto& p:nextPed)
                if(!notifications_.presenting(p.line.token))barTokens[count++]=p.line.token;
            retention.retainedBar=std::span(barTokens).first(count);
        }
        custom_.publish(std::move(overlay),events.now(),originals,lyricsResolved||redirectMusic,
                        [&](uint64_t token){return notifications_.presenting(token);},std::move(overhead),
                        limitBarRows?&retention:routing);
        headTickets_=std::move(nextHeads);
        for(auto p:options)if(p->line.kind>=2&&notifications_.presenting(p->line.token))p->noticeSent=true;
        if(display.notification(1)){
            // Reserve the NPC slots for successfully dispatched toasts, even
            // if their source vanishes. Dispatch alone does not prove visibility.
            std::erase_if(nextPed,[&](const auto& p){return !notifications_.presenting(p.line.token);});
            const auto now=events.now();
            for(const auto& p:nextPed)confirmPed(now,p,activeManager,barLimit);
            nextPed.clear();
        }
        if(!snapshotOk)return;
        std::erase_if(nextLines,[&](auto& c){return customKind(c.kind);});
        std::erase_if(nextLines,[&](auto& c){return display.notification(c.kind)||notifications_.presenting(c.token);});
        std::erase_if(nextPed,[](const auto& p){return p.barLane!=dialogue::BarLane::native;});
        const bool holdingNativePed=native_.holdingPedestrian(heldPed,nextPed);
        native_.publish(s,std::move(nextLines),std::move(nextPed),options,bytes,duration,holdingNativePed,events);
    }
};
