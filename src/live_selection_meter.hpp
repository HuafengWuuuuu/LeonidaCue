#pragma once
#include "live_selection.hpp"

namespace lc {
template<class TicketValue>
inline void LiveSelection<TicketValue>::recordMeter(Source& s,U kind,const level::Batch& b){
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

template<class TicketValue>
inline U LiveSelection<TicketValue>::receiverCm(const Source& s)const{
    const auto& r=s.range;
    if(!s.rangeAt||trace.now<s.rangeAt||trace.now-s.rangeAt>150||!s.station||
       s.rangeStation!=s.station||s.rangeControl!=s.control||r.expired(trace.now)||
       r.missing||!r.positive)return NA;
    // For a shared station only tighten as far as the closest active
    // receiver permits. Ranking still requires an unambiguous receiver.
    return r.distance;
}

template<class TicketValue>
inline U LiveSelection<TicketValue>::gateCm(U index,const Source& s,U kind)const{
    if(kind==2||kind==3)return receiverCm(s);
    if(kind!=1)return NA;
    if(grouped(s))return s.groupDistance;
    const char* method=nullptr;
    return individual(index,s,method);
}

template<class TicketValue>
inline void LiveSelection<TicketValue>::reportGroup(const GroupLog& g){
    const auto& result=g.result;
    auto& t=g.source->ticket;
    P key=0;
    if(result.slot<16)key=((roster[result.slot].id&0x3fff)<<18)|
        (P(!t.quiet)<<17)|(result.person&0x1ffff);
    trace.event(result.status,t.line,g.index,(key<<32)|result.distance);
}

template<class TicketValue>
inline void LiveSelection<TicketValue>::applyLevels(std::vector<Ticket*>& options,bool spatial,P previousScan,
                     const std::vector<GroupLog>& groupLogs,bool routeFirst){
    std::fill_n(levels,4,-121);
    measured=suppressed=unknown=0;
    for(auto t:options){
        t->quiet=false;t->noticeGap=false;t->noticeAdvancing=false;
        if(t->done||!level::running||t->line.kind>3)continue;
        for(auto& [index,s]:states){
            if(&s.ticket!=t||index>=2048)continue;
            auto& c=t->line;
            s.polled=trace.now;
            U cm=spatial?gateCm(index,s,c.kind):NA;
            auto threshold=distanceLimit(thresholds[c.kind],cm);
            const bool settingChanged=s.run&&s.revision!=threshold.revision;
            P binding=c.kind>=2?s.binding(trace.now,meterSerial,threshold):s.observationToken();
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
        auto limit=distanceLimit(thresholds[kind],spatial?receiverCm(s):NA);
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
    if(spatial){
        for(auto& g:groupLogs)reportGroup(g);
        if(!routeFirst)chooseParty(options);
    }else{pedVote={};listenerAt=0;}
    if(!routeFirst)chooseBroadcast(options);
}

template<class TicketValue>
inline void LiveSelection<TicketValue>::noteGroup(Source& s,const spatial::Result& r){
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
}
