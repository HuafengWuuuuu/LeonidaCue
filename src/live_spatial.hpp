#pragma once
#include "game_offsets.hpp"
#include "live.hpp"

namespace lc {
inline P Live::resolvePed(P image,const Handle& handle){
#ifdef LC_TEST
    return testResolvePed?testResolvePed(image,handle):0;
#else
    using Lookup=P(*)(const Handle*);
    __try{return reinterpret_cast<Lookup>(image+game_offsets::ped::lookup)(&handle);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
#endif
}

inline bool Live::withinSpatialBudget(P start){
    const bool within=us()-start<3000;
    if(!within&&activeTickProfile)activeTickProfile->budget=true;
    return within;
}

inline bool Live::nearbyActors(Handle player,P start,auto& snap,
                      const std::vector<std::pair<U,Source*>>& unlinked,
                      std::vector<spatial::Member>& active){
    if(!snap.ready||!snap.player.valid()||!withinSpatialBudget(start))return false;
    if(!lookupChecked){
        lookupChecked=true;
        constexpr std::array<B,22> signature={0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,
            0x53,0x48,0x83,0xec,0x38,0x48,0x83,0x39,0,0x0f,0x84,0x3f,1,0};
        std::array<B,signature.size()> actual{};
        lookupReady=read<Bucket::NearbyList>(base+game_offsets::ped::lookup,actual)&&actual==signature;
    }
    if(!lookupReady)return false;
    alignas(16) P result[8]{};
    nativeQuery(0x8173b594dc070a03ull,{player.a,player.b,P(result),0xffffffff},0);
    P list=result[0],count{},after{};
    std::array<Handle,128> peds{};
    if(!list||!read<Bucket::NearbyList>(list+game_offsets::ped::nearby_count,count)||!count||count>peds.size()||
       !live_pool::rpm<Bucket::NearbyList>(list+game_offsets::ped::nearby_items,peds.data(),count*sizeof(Handle))||
       !read<Bucket::NearbyList>(list+game_offsets::ped::nearby_count,after)||after!=count)return false;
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
        if(nativeOne(0xd1f0e9882bd42914ull,{h.a,h.b})!=1||!withinSpatialBudget(start)||
           nativeOne(0xd225b15a307e896eull,{h.a,h.b})!=1||!withinSpatialBudget(start)||
           nativeOne(0xa05c61368d6f8dcaull,{h.a,h.b})!=1)continue;
        spatial::Member verified{};
        if(snap.participant(ped,verified)&&verified==speaker&&withinSpatialBudget(start)&&resolvePed(base,h)==ped)
            active.push_back(verified);
    }
    return withinSpatialBudget(start);
}

inline void Live::setLocation(Ticket& ticket,std::optional<capture::LocationSnapshot> location){
    const auto& observed=ticket.observation;
    if(observed.token())
        ticket.observation={observed.observedMs(),observed.token(),observed.generation(),location};
}

inline void Live::observeSpatial(Handle player,const std::vector<Ticket*>& options,std::vector<GroupLog>* logs,
                        bool overheadEnabled){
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
    auto xyz=nativeQuery(overhead_probe::entityCoords,{player.a,player.b,1},2);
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
        trace.event("position_init",{},0,live_hooks::startReceiver(base,hostApi()));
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

inline overhead::Routing Live::routeOverhead(const std::vector<Ticket*>& options,const vise_host_api_v1& api,Handle player){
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
    routing.totalLimit=size_t(caption::display_fields::npcTotalLimit.bounded(style.npcTotalLimit,6));
    routing.groupLimit=size_t(caption::display_fields::npcGroupLimit.bounded(style.npcGroupLimit,3));
    overheadTracker.update({true,style.overheadDistance,style.overheadZ,style.overheadOnly(),style.headSlots()},now,sessionGeneration,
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

inline void Live::refreshOverhead(P now,const vise_host_api_v1& api){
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
}
