#pragma once
#include "game_offsets.hpp"
#include "live.hpp"

namespace lc {
inline int configuredLyricOffset(const NativeDialogue* ui,unsigned kind){
    return kind==3&&ui?ui->display.anchors[3].lyricOffsetMs:0;
}

inline void Live::observe(U j,const Frame& f,bool layered,U control,Radio r,std::vector<Ticket*>& options,U routeChannel){
    auto& s=states[j];auto& old=s.prev;
    // The renderer can expire a HUD row while script callbacks are absent.
    // Keep an acknowledgment with this ticket before that can happen.
    if(ui&&!s.resumeHud&&s.ticket.line.token&&s.ticket.deadline&&
       f.ms<s.ticket.deadline&&ui->display.visible2D(s.ticket.line.token))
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
    const int lyricOffset=configuredLyricOffset(ui.get(),e->kind);
    const U lyricPos=e->kind==3?cue::shiftedLyricPosition(pos,lyricOffset):pos;
    if(!s.advanced||f.ms-s.advanced>110){
        if(ui&&mayHold(s,r,f.ms)&&ui->presenting(s.ticket.line.token)&&
           lyricPos>=s.ticket.line.start&&lyricPos<s.ticket.line.displayEnd()){
            if(e->kind==3)s.ticket.line.playing=false;
            else s.ticket.line.position=pos;
            options.push_back(&s.ticket);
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
    const bool music=e->kind==3&&anchor;
    const bool context=music&&style;
    const bool needOriginal=anchor&&(context||anchor->language!=caption::Chinese||
        (music&&(anchor->lyricPolicy(false).language!=caption::Chinese||anchor->fallbackNextWhenNoTranslation||
                 (anchor->lyrics3d.enabled&&anchor->lyricPolicy(true).language!=caption::Chinese))));
    const bool preview=music&&(anchor->panorama2D()||anchor->fallbackNextWhenNoTranslation);
    const U cueStyle=(needOriginal?1u:0u)|(style&&style->rollsLyrics2D()?2u:0u)|(preview?4u:0u)|(context?8u:0u);
    const U trackEnd=live_radio::usesStationClock(layered,*e,r)?r.duration:0;
    if(resumeMoving&&t.line.token&&s.cueStyle==cueStyle&&s.cueTrackEnd==trackEnd&&
       t.line.lyricOffsetMs==lyricOffset&&catalog.current(*e,t.line,lyricPos)){
        c=t.line;c.position=lyricPos;
    }else{
        if(s.cueStyle==cueStyle&&s.cueTrackEnd==trackEnd)c.lyricWindow=t.line.lyricWindow;
        if(!resolveCue(*e,pos,c,cueStyle,trackEnd))return;
    }
    s.cueStyle=cueStyle;s.cueTrackEnd=trackEnd;
    if(e->kind>=2){c.station=r.station;c.track=e->track;}
    // During a short decoder stall the station clock can cross a lyric
    // boundary. Only an already presented line may survive that gap.
    if(e->kind==3&&!moving&&(!t.line.token||t.line.cue!=c.cue||
       (ui&&!ui->presenting(t.line.token))))return;
    if(e->kind==3){
        c.observedMs=f.ms;c.playing=moving;
        if(!moving)c.position=t.line.position;
    }
    if(!t.line.token||t.line.cue!=c.cue||t.line.lyricOffsetMs!=c.lyricOffsetMs){
        t={};c.token=++serial;trace.event("candidate",c);++lines;
        s.resumeHud=false;
    }else{
        c.token=t.line.token;
        if(resumeMoving){
            t.resumedCue=true;
            s.resumeBinding=(P(1)<<63)|++meterSerial;
            // Requalify an already painted HUD cue at its verified
            // audio position. Queued or notified requests keep expiry.
            const bool canRenew=!t.done&&!t.noticeSent;
            if(s.resumeHud&&style&&canRenew)t.deadline=0;
            if(canRenew&&t.line.token==resumeWorldToken){
                requalifyWorldToken=t.line.token;
                resumeWorldToken=0;
            }else if(t.deadline&&t.deadline<=f.ms)t.done=true;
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

inline const cue::Entry* Live::lookup(const Frame& f,bool layered){
#ifdef LC_TEST
    ++resumeLookups;
#endif
    return catalog.lookup(live_radio::key(f,layered));
}

inline bool Live::resolveCue(const cue::Entry& entry,U pos,cue::Choice& c,U style,U trackEnd){
#ifdef LC_TEST
    ++resumeResolves;
#endif
    return catalog.resolve(entry,pos,c,style&1,style&2,trackEnd,style&4,
                           configuredLyricOffset(ui.get(),entry.kind),style&8);
}

inline bool Live::mayHold(const Source& s,const Radio& r,P now){
    auto& t=s.ticket;
    return t.line.token&&!t.done&&t.deadline>now&&s.advanced&&now-s.advanced<=145&&
        (t.line.kind<2||(r.station&&r.station==t.line.station&&(!t.line.track||!r.track||r.track==t.line.track)&&r.control==s.control));
}

inline bool Live::recoverPosition(Ticket& ticket,P now){
    if(ticket.line.kind==3){
        ticket.line.playing=false;
        return true;
    }
    if(ticket.line.rollingUntil)return true;
    const P remaining=ticket.deadline-now; // Both callers have checked mayHold.
    if(remaining>ticket.line.end)return false;
    ticket.line.position=std::max(ticket.line.position,U(ticket.line.end-remaining));
    return true;
}

inline void Live::retry(U j,const Block<game_offsets::node::snapshot_span>& n,std::vector<Ticket*>& options){
    auto it=states.find(j);if(it==states.end())return;
    auto& s=it->second;auto& t=s.ticket;
    Radio r=t.line.kind>=2?resolveStation(s.control):Radio{};
    if(!mayHold(s,r,trace.now)||!ui->presenting(t.line.token))return;
    auto& id=s.prev.id;
    if(n.at<P>(game_offsets::node::decoder)!=id.decoder||n.at<P>(game_offsets::node::clip)!=id.clip||n.at<H>(game_offsets::node::bank)!=id.bank||
       n.at<H>(game_offsets::node::ordinal)!=id.ord||n.at<H>(game_offsets::node::control)!=s.control||(n.at<B>(game_offsets::node::flags)&3)==3||
       n.at<U>(game_offsets::node::sample)<s.prev.sample||n.at<U>(game_offsets::node::sample)>=id.length)return;
    if(t.line.kind<2&&n.at<U>(game_offsets::node::enabled)!=1)return;
    if(!recoverPosition(t,trace.now))return;
    options.push_back(&t);
    trace.event("read_gap",t.line,j,trace.now-s.advanced);
}

inline void Live::retainProgram(std::vector<Ticket*>& options){
    for(auto& [j,s]:states){
        auto& t=s.ticket;
        if(!s.match||s.match->kind<2||!s.match->track||s.last==trace.now||
           !s.advanced||trace.now-s.advanced>145||!ui->presenting(t.line.token))continue;
        auto r=resolveStation(s.control);
        auto previous=s.clock;
        const U position=t.line.kind==3?cue::shiftedLyricPosition(r.ms,t.line.lyricOffsetMs):r.ms;
        if(!r.station||!r.track||r.ms==NA||previous.ms==NA||r.ms<=previous.ms||
           r.ms-previous.ms>300||r.track!=previous.track||r.station!=previous.station||
           r.control!=previous.control||s.match->track!=r.track||!mayHold(s,r,trace.now)||
           position<t.line.start||position>=t.line.displayEnd())continue;
        if(std::any_of(options.begin(),options.end(),[&](auto p){
            return p==&t||p->line.id==t.line.id;
        }))continue;
        t.line.position=position;
        if(t.line.kind==3){t.line.observedMs=trace.now;t.line.playing=true;}
        trace.event("program_clock",t.line,j,trace.now-s.advanced);
        options.push_back(&t);
    }
}

inline bool Live::noteSilent(U j,const Block<game_offsets::node::snapshot_span>& n,bool confirmed){
    auto it=states.find(j);
    if(it==states.end())return false;
    auto& s=it->second;
    auto& t=s.ticket;
    const auto& id=s.prev.id;
    U sample=n.at<U>(game_offsets::node::sample);
    P total=n.at<P>(game_offsets::node::total_samples);
    if(!t.line.token||t.done||t.line.kind>=2||t.deadline<=trace.now||
       (!s.silentRun&&!confirmed)||!s.prev.source||n.at<H>(game_offsets::node::buffers)!=0xffff||
       n.at<P>(game_offsets::node::decoder)||n.at<P>(game_offsets::node::clip)!=id.clip||n.at<H>(game_offsets::node::bank)!=id.bank||
       n.at<H>(game_offsets::node::ordinal)!=id.ord||n.at<H>(game_offsets::node::control)!=s.control||n.at<H>(game_offsets::node::rate)!=id.rate||
       n.at<U>(game_offsets::node::length)!=id.length||n.at<U>(game_offsets::node::enabled)!=1||(n.at<B>(game_offsets::node::flags)&3)==3||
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

inline void Live::recoverReadMiss(Source& s,std::vector<Ticket*>& options){
    auto& t=s.ticket;
    if(!ui||!t.line.token||!ui->display.presenting(t.line.token)||
       !ui->display.visible(t.line.token)||t.quiet||s.silentRun)return;
    auto r=t.line.kind>=2?resolveStation(s.control):Radio{};
    if(!mayHold(s,r,trace.now))return;
    const U position=t.line.kind==3?cue::shiftedLyricPosition(r.ms,t.line.lyricOffsetMs):r.ms;
    if(t.line.kind>=2&&r.ms!=NA&&s.clock.ms!=NA&&t.line.track&&
       (r.ms<s.clock.ms||position>=t.line.displayEnd()||position<t.line.start))return;
    if(!recoverPosition(t,trace.now))return;
    options.push_back(&t);
    trace.event("hud_read_gap",t.line);
}

template<class MixProbe>
inline bool Live::scan(std::vector<Ticket*>& options){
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
        P node=pool.base+P(j)*pool.stride;Block<game_offsets::node::snapshot_span> n;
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
        const bool known=n.at<P>(game_offsets::node::vptr)==base+game_offsets::node::source_vtable;
        if(stats){++stats->headers;stats->unknownVtable+=!known;}
        if(!known){detachHead();continue;}
        if(!n.at<P>(game_offsets::node::decoder)){
            auto it=states.find(j);
            if(it!=states.end()&&it->second.prev.id.node==node&&n.at<H>(game_offsets::node::buffers)==0xffff){
                auto token=it->second.ticket.line.token;
                Block<0xe0> again;
                if(token&&it->second.ticket.line.kind<2){
                    live_pool::DecoderTimer timer(SilentRecheck);
                    if(reader(node,again)&&again.at<P>(game_offsets::node::vptr)==n.at<P>(game_offsets::node::vptr)&&
                   again.at<H>(game_offsets::node::buffers)==0xffff&&!again.at<P>(game_offsets::node::decoder)&&
                   again.at<P>(game_offsets::node::clip)==n.at<P>(game_offsets::node::clip)&&again.at<U>(game_offsets::node::bank)==n.at<U>(game_offsets::node::bank)&&
                   again.at<P>(game_offsets::node::total_samples)==n.at<P>(game_offsets::node::total_samples)&&again.at<U>(game_offsets::node::sample)==n.at<U>(game_offsets::node::sample))
                        noteSilent(j,n,ui&&ui->confirmed(token));
                }
            }
            continue;
        }
        U ctrl=n.at<H>(game_offsets::node::control);
        if(projectionFilterEnabled&&catalog.projectionReady()&&states.find(j)==states.end()){
            using namespace game_offsets::node;
            const auto ord=n.at<H>(ordinal),channelsInNode=n.at<H>(channels),hz=n.at<H>(rate);
            const auto lengthInNode=n.at<U>(length),bytes=n.at<U>(data_bytes);
            // Both decoders build these key fields from this same snapshot.
            const bool common=n.at<P>(clip)&&n.at<H>(bank)<32768&&lengthInNode&&
                n.at<U>(sample)<lengthInNode;
            const bool stemPossible=common&&ctrl<radio.slots.size()&&ord==1&&hz&&
                channelsInNode>=1&&channelsInNode<=2&&
                catalog.mayMatchProjection(37,ord,lengthInNode,hz,channelsInNode);
            const bool standalonePossible=common&&channelsInNode==1&&ord<32768&&bytes&&
                (hz==32000||hz==48000)&&n.at<U>(enabled)==1&&(n.at<B>(decoder_flags)&3)==2&&
                n.at<U>(state)!=0xffffffff&&(n.at<B>(flags)&3)!=3&&
                catalog.mayMatchProjection(2,ord,lengthInNode,hz,bytes);
            if(!stemPossible&&!standalonePossible){
                if(stats)++stats->filtered;
                continue;
            }
            // Either projection only admits the node. Stem keeps priority.
        }
        Frame f{};
        auto fallback=[&]{
            live_pool::DecoderTimer timer(RetryFallback);
            retry(j,n,options);
        };
        const bool layered=ctrl<radio.slots.size()&&n.at<H>(game_offsets::node::ordinal)==1&&[&]{
            live_pool::DecoderTimer timer(Stem);
            return live_radio::stem(banks,node,trace.now,n,reader,f);
        }();
        if(!layered){
            f={};
            if(n.at<H>(game_offsets::node::channels)!=1||![&]{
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
                if(!reader(node+game_offsets::node::total_samples,current)||current.at<P>(game_offsets::node::current_total)!=f.total||
                   current.at<P>(game_offsets::node::current_decoder)!=f.id.decoder||current.at<U>(game_offsets::node::current_bank)!=n.at<U>(game_offsets::node::bank)||
                   current.at<P>(game_offsets::node::current_clip)!=f.id.clip||current.at<U>(game_offsets::node::current_sample)!=f.sample)continue;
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
}
