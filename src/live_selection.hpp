#pragma once
#include "overhead.hpp"
#include "live_radio.hpp"
#include "level.hpp"
#include "ped_position.hpp"
#include <map>

namespace lc {
template<class TicketValue>
struct LiveSelection {
    using Ticket=TicketValue;
    using Radio=live_radio::Radio;
    cue::Trace trace;
    struct Source {
        Radio clock{};
        P monitor{},polled{},meterLog{};
        P rangeAt{},partyAt{},partyToken{};
        P groupId{},groupVerified{};
        U groupSlot=NA,groupDistance=NA,groupMember=NA;
        bool distant{},soloKnown{};
        U personal=NA;
        P pedToken{},pedAt{},soloToken{},soloLog{};
        double pedPower{};
        void meterPed(P now,const level::Batch& b){
            if(!b.count||b.power<0||!std::isfinite(b.power))return;
            P t=b.last?std::min(now,b.last):now;
            if(pedToken!=ticket.line.token||!pedAt||t<pedAt||t-pedAt>120)pedPower=b.power;
            else pedPower+=(b.power-pedPower)*(1.-std::exp(-double(t-pedAt)/200.));
            pedAt=t;pedToken=ticket.line.token;
        }
        spatial::Range range{};
        U rangeStation{},rangeControl=NA;
        bool farther{},deferred{};
        P broadcastAt{};
        float broadcastPower=-1,displayPower=-1;
        void meterBroadcast(P now,float power){
            if(!std::isfinite(power)||power<0)return;
            if(!broadcastAt||now-broadcastAt>120)broadcastPower=power;
            else broadcastPower+=(power-broadcastPower)*(1.f-std::exp(-float(now-broadcastAt)/200.f));
            broadcastAt=now;
        }
        U rejection{};
        U gapStage=NA,scannerSeen{};
        level::Decision volume;
        // Admission belongs to one continuous broadcast. Display tickets,
        // native handles and deadlines always belong to individual cues.
        P run{},gateAt{},lineToken{},admitted{},bridgeAt{};
        // Only bridge a delayed callback within one already painted broadcast
        // cue. A shared title, a wall clock or an active station alone cannot
        // identify an uninterrupted playback.
        bool continuousCue(const Frame& f,const Radio& r,U ctrl,const cue::Entry* entry)const{
            const auto& c=ticket.line;
            if(!entry||entry!=match||entry->kind<2||!entry->track||ctrl!=control||
               !station||station!=r.station||r.control!=ctrl||clock.track!=r.track||
               r.track!=entry->track||clock.ms==NA||r.ms==NA||r.ms<=clock.ms||
               !c.token||c.token!=admitted||c.token!=lineToken||!volume.visible||
               ticket.done||ticket.quiet||ticket.deadline<=f.ms||!advanced||
               r.ms<c.start||r.ms>=c.displayEnd()||!last||gateAt!=last||f.ms<=last||
               f.id.node!=prev.id.node||f.channels!=prev.channels||f.sample<=prev.sample)return false;
            P elapsed=f.ms-last,delta=r.ms-clock.ms;
            return elapsed>120&&elapsed<=400&&delta+40>=elapsed&&delta<=elapsed+40;
        }
        U tuned{},trackId{},sound{},revision{};
        const cue::Entry* program{};
        P binding(P now,P& counter,const level::Settings& limit){
            if(!run||program!=match||tuned!=station||trackId!=clock.track||
               sound!=control||now-gateAt>120){
                run=(P(1)<<63)|++counter;
                volume={};admitted=0;broadcastAt=0;
                program=match;tuned=station;trackId=clock.track;
                sound=control;
            }
            revision=limit.revision;
            gateAt=now;
            return run;
        }
        bool accept(P cue,P now,const level::Batch& b,const level::Settings& limit,bool lead){
            // Keep the active cue and receiver measurement across edits.
            // Other cues still need to qualify under the new setting.
            if(volume.revision!=limit.revision&&(!cue||admitted!=cue)){
                volume={};admitted=0;broadcastAt=0;
            }
            if(!lead&&lineToken!=cue)volume={};
            bool on=volume.allow(run,now,b,limit,true);
            if(!cue){
                // Continue ageing the previous leader through a text gap.
                // An interlude alone cannot open the gate for the first line.
                if(!lead||!admitted){volume.visible=false;volume.forget();}
                if(!on)admitted=0;
                return false;
            }
            if(!on){admitted=0;return false;}
            if(limit.enabled&&admitted!=cue&&(!b.count||!(b.power>0)||
               !std::isfinite(b.power)||(b.unknown&&volume.db<limit.effective())))return false;
            admitted=cue;
            return true;
        }
        P logged{};
        Frame prev{};
        const cue::Entry* match{};
        Ticket ticket{};
        bool resumePending{},resumeHud{};
        P resumeGameAt{},resumeBinding{};
        U resumeSpeaker=NA,routeChannel=NA;
        U cueStyle{},cueTrackEnd{};
        P observationToken()const{return ticket.resumedCue?resumeBinding:ticket.line.token;}
        P advanced{},last{},mixed{},measuredToken{};
        bool identified{},silentRun{};
        U station{},control{};
        P overheadToken{};
        U overheadPool=NA;
        P overheadVerified{},overheadReturned{};
        bool overheadDetached{};
    };
    std::map<U,Source> states;
    // Police, pedestrians, radio programmes, lyrics. Reset and startup agree.
    static constexpr std::array<level::Settings,4> defaults{{
        {level::initial}, {-37}, {level::initial}, {-40}
    }};
    std::array<level::Settings,4> thresholds=defaults;
    static int db(float power){
        return int(std::round(10*std::log10(std::max(1e-12f,power))));
    }
    void recordMeter(Source& s,U kind,const level::Batch& b);
    // Keep both groups independent. A gap in the leading song does not
    // authorize lyrics from a background station. No new UI ticket here.
    std::array<U,2> leaders{NA,NA};
    // Decoder indices can rotate or be reused. Songs have a native track;
    // a radio clip is identified by its catalog timeline, not just a station.
    struct Content {
        U station{},track{},first{};
        bool operator==(const Content&)const=default;
        static Content of(const Source& s){
            if(!s.station||!s.match)return {};
            auto& e=*s.match;
            return {s.station,e.track,e.kind==3&&e.track?0:e.first};
        }
    };
    struct Focus {
        Content current{},pending{};
        P last{},since{},poll{};
        bool challenge(Content next,P now){
            if(next!=pending||now-poll>150){pending=next;since=now;}
            poll=now;
            return now-since>=400;
        }
    };
    std::array<Focus,2> focus{};
    // Centimetres. The F11 setting is a near-field base. A change of range
    // must not reset the broadcast binding, user revision or release timer.
    static level::Settings distanceLimit(level::Settings base,U cm){
        base.distanceDb=0;
        if(!base.enabled||cm==NA)return base;
        // Evaluate at the latest measured distance for every gate decision.
        // No metre buckets or switch point. The slope reaches 1 dB/m at
        // ~10.71 m, then keeps increasing up to the normal 0 dBFS ceiling.
        const double m=double(cm)*0.01;
        const double squared=(m/10.)*(m/10.);
        base.distanceDb=float(1.35*(.25*m+squared*squared));
        return base;
    }
    U receiverCm(const Source& s)const;
    U gateCm(U index,const Source& s,U kind)const;
    bool competing(const Source& s)const;
    void chooseBroadcast(std::vector<Ticket*>& options);
    U measured{},suppressed{},unknown{};
    int levels[4]{-121,-121,-121,-121};
    struct GroupLog {Source* source;U index;spatial::Result result;};
    void reportGroup(const GroupLog& g);
    void applyLevels(std::vector<Ticket*>& options,bool spatial,P previousScan,
                     const std::vector<GroupLog>& groupLogs,bool routeFirst=false);
    U programs{};
    P meterSerial{};
    struct Roster {std::array<U,3> ids{};P id{};U distance=NA;P at{};};
    std::array<Roster,16> roster{};
    void noteGroup(Source& s,const spatial::Result& r);
    struct PedVote {
        P current{},challenge{},since{},last{},group{};
        P turnUntil{};
        U slot=NA;
        std::array<P,3> overlap{};
        // No wait for a new sentence. Only a *still eligible* incumbent can
        // require another speaker to demonstrate a sustained advantage.
        bool switchByPower(P next,P now,bool advantage){
            if(!advantage){challenge=0;return false;}
            if(challenge!=next||now-last>120){challenge=next;since=now;}
            last=now;
            return now-since>=200;
        }
    } pedVote;
    spatial::Point listener{};
    P listenerAt{};
    bool grouped(const Source& s)const;
    static bool activePed(const Ticket& t,P now){
        return t.line.kind==1&&t.line.token&&!t.done&&
            (!t.deadline||t.deadline>now)&&t.line.position<t.line.end;
    }
    static bool selectable(const Ticket& t,P now){return !t.quiet&&activePed(t,now);}
    U individual(U j,const Source& s,const char*& method)const;
    void chooseParty(const std::vector<Ticket*>& options,const overhead::Routing* routing=nullptr);
};
}

#include "live_selection_meter.hpp"
#include "live_selection_priority.hpp"
