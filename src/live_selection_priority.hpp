#pragma once
#include "live_selection.hpp"

namespace lc {
template<class TicketValue>
inline bool LiveSelection<TicketValue>::competing(const Source& s)const{
    if(!s.match||s.match->kind<2||s.match->kind>3||!s.advanced||trace.now-s.advanced>145||
       (s.monitor!=trace.now&&s.polled!=trace.now)||!s.broadcastAt||trace.now-s.broadcastAt>120)return false;
    if(s.polled==trace.now)return !s.ticket.quiet&&!s.ticket.done;
    // Allow a foreground instrumental break to hold its lane, but never
    // let a sub-threshold background broadcast take priority by proximity.
    auto limit=distanceLimit(thresholds[s.match->kind],receiverCm(s));
    return !limit.enabled||(s.admitted&&s.volume.visible)||s.broadcastPower>=std::pow(10.f,limit.effective()/10.f);
}

template<class TicketValue>
inline void LiveSelection<TicketValue>::chooseBroadcast(std::vector<Ticket*>& options){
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

template<class TicketValue>
inline bool LiveSelection<TicketValue>::grouped(const Source& s)const{
    return s.groupId&&s.partyToken==s.ticket.line.token&&
        s.groupSlot<roster.size()&&roster[s.groupSlot].id==s.groupId&&
        trace.now-s.groupVerified<=350&&trace.now-s.partyAt<=250;
}

template<class TicketValue>
inline U LiveSelection<TicketValue>::individual(U j,const Source& s,const char*& method)const{
    // The original member position is preferable to a processed emitter.
    if(s.partyToken==s.ticket.line.token&&trace.now-s.partyAt<=250&&s.personal!=NA){
        method="solo_member";return s.personal;
    }
    pedpos::Sample point{};
    if(listenerAt&&trace.now-listenerAt<=250&&listener.valid()&&
       pedpos::sample(j,s.observationToken(),pedpos::key(s.prev.id,s.control),trace.now,point)){
        U d=listener.cm(point.position);
        if(d!=NA){method="solo_emitter";return d;}
    }
    method="solo_unknown";return NA;
}

template<class TicketValue>
inline void LiveSelection<TicketValue>::chooseParty(const std::vector<Ticket*>& options,const overhead::Routing* routing){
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
    bool below=false,routedTurn=routing&&pedVote.current&&routing->blocksBar(pedVote.current);
    for(auto& [j,s]:states){
        auto& t=s.ticket;
        if(routing&&routing->blocksBar(t.line.token)){
            routedTurn|=t.line.token==pedVote.current||(pedVote.group&&s.groupId==pedVote.group);
            s.distant=false;continue;
        }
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
    if(routedTurn&&prior==NA&&std::none_of(units.begin(),units.end(),[&](const auto& unit){
        return pedVote.group&&unit.group==pedVote.group;
    }))pedVote={};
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
    if(!routing&&!units[best].group){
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
    std::array<size_t,overhead::pedLimit> bar{};
    size_t selected=0;
    if(routing){
        const size_t capacity=routing->barLimit();
        std::vector<U> order;
        for(U i=0;i<units.size();++i)if(i!=best)order.push_back(i);
        std::sort(order.begin(),order.end(),[&](U a,U b){
            return units[a].cm!=units[b].cm?units[a].cm<units[b].cm:louder(a,b);
        });
        order.insert(order.begin(),best);
        for(U unit:order){
            U seats=0;
            for(size_t i=0;i<members.size()&&selected<capacity;++i){
                if(members[i].index!=unit)continue;
                bar[selected++]=i;
                if(units[unit].group&&++seats>=routing->groupLimit)break;
            }
            if(selected==capacity)break;
        }
    }
    const auto barPicks=std::span(bar).first(selected);
    for(size_t i=0;i<members.size();++i){
        auto& m=members[i];
        auto& s=*m.s;
        bool skip=routing?std::find(barPicks.begin(),barPicks.end(),i)==barPicks.end():
            std::find(picks.begin(),picks.end(),m.index)==picks.end();
        if(!skip&&(!routing||m.index==best)&&pedVote.group&&s.ticket.deadline>trace.now&&s.pedToken==s.ticket.line.token&&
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
}
