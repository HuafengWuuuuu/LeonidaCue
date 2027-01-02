#pragma once
#include "overhead_probe.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace lc::overhead {
inline constexpr size_t defaultSlotLimit=4,defaultPedLimit=6;
inline constexpr size_t slotLimit=12,pedLimit=12;

struct SlotSnapshot {
    P token{},generation{},observedMs{};
    U cue{},poolId{};
    float sx{},sy{};
    U distanceCm{};
    bool visible{};
    P motionEpoch{},fadeUntil{};
    size_t rank=slotLimit;
    bool operator==(const SlotSnapshot&)const=default;
};
struct CandidateInput {
    P token{},generation{},deadlineMs{};
    U cue{},poolId{},node{};
    Identity playback;
    bool barEligible{},detached{};
    double pedPower{};
    bool pedMeasured{},held{},barCommitted{};
};
enum class Placement { Overhead, FallbackBar, Hidden };
enum class Drop : U { OutOfRange=1, Offscreen, LosBlocked, WorldMiss, Detached, Evicted, Expired, EntityGone };
struct Position {
    std::optional<spatial::Point> point;
    Drop missing=Drop::WorldMiss;
    P entity{};
    Position(std::optional<spatial::Point> p,Drop reason=Drop::WorldMiss,P identity=0)
        :point(p),missing(reason),entity(identity){}
};

struct Routing {
    std::array<SlotSnapshot,slotLimit> slots{};
    std::vector<P> hidden;
    std::vector<P> retainedHeads;
    std::vector<P> heldHeads;
    std::optional<std::span<const P>> retainedBar;
    size_t totalLimit=defaultPedLimit,groupLimit=3;
    const SlotSnapshot* slot(P token)const{
        for(const auto& s:slots)if(s.visible&&s.token==token)return &s;
        return nullptr;
    }
    bool blocksBar(P token)const{
        if(retainedBar)
            return std::find(retainedBar->begin(),retainedBar->end(),token)==retainedBar->end();
        return slot(token)||std::find(hidden.begin(),hidden.end(),token)!=hidden.end();
    }
    bool retainsHead(P token)const{
        return slot(token)||std::find(retainedHeads.begin(),retainedHeads.end(),token)!=retainedHeads.end();
    }
    bool holdsHead(P token)const{
        return std::find(heldHeads.begin(),heldHeads.end(),token)!=heldHeads.end();
    }
    size_t barLimit()const{
        const size_t total=std::min(totalLimit,pedLimit);
        const size_t occupied=std::count_if(slots.begin(),slots.end(),[](const auto& slot){return slot.visible;});
        return total-std::min(total,occupied);
    }
};

class Tracker {
    using Point=spatial::Point;
    static constexpr size_t limit=slotLimit,projectLimit=12;
    static constexpr P losRefreshMs=100,losExpireMs=500,initialClearDelay=150,restoreClearDelay=250;
    static constexpr P occlusionGrace=750,offscreenGrace=400,minRemaining=400;
    static constexpr P firstProbeMs=240,worldGrace=100,boundaryGrace=120;
    static constexpr U cameraMoveCm=50,entityJumpCm=200,boundaryCm=35;

    enum class Phase { Initial, Waiting, Restored, Locked };
    struct Los {
        P at;
        Point camera,origin;
        bool clear;
    };
    struct Line {
        CandidateInput input;
        Phase phase=Phase::Initial;
        bool seen{},shownOnce{},suppressBar{},active{},losDirty{},frozen{};
        P lastLos{},lastProjection{},firstProbeUntil{},motionEpoch{},worldAt{},entity{};
        std::optional<Point> lastOrigin,lastRelative;
        std::optional<P> outsideSince,unseatedSince;
        SlotSnapshot sample;
        std::optional<Los> los;
        std::optional<P> clearSince,blockedSince,offscreenSince;

        void invalidate(){
            los.reset();clearSince.reset();losDirty=true;
        }
        void obstructed(){
            clearSince.reset();firstProbeUntil=0;
            if(!shownOnce)phase=Phase::Waiting;
        }
        void withdraw(bool overheadOnly){
            invalidate();blockedSince.reset();offscreenSince.reset();outsideSince.reset();unseatedSince.reset();
            active=false;suppressBar=false;firstProbeUntil=0;
            phase=overheadOnly&&phase!=Phase::Restored?Phase::Waiting:Phase::Locked;
        }
    };
    struct Target {
        Line* line{};
        Point origin{},head{};
        U distanceCm{};
        float sx{},sy{};
        bool inScreen{},frozen{};
    };

    std::unordered_map<P,Line> lines_;
    std::array<SlotSnapshot,limit> slots_{};
    size_t visible_{};
    P losOrder_{},projectionOrder_{};
    bool overheadOnly_{};
    float headOffsetZ_{};
    U maxDistanceCm_{};

    static bool sameBinding(const CandidateInput& a,const CandidateInput& b){
        return a.generation==b.generation&&a.cue==b.cue&&a.poolId==b.poolId&&
               a.node==b.node&&a.playback.node==b.playback.node&&a.playback.clip==b.playback.clip&&
               a.playback.resource==b.playback.resource&&a.playback.bank==b.playback.bank&&
               a.playback.ord==b.playback.ord;
    }
    static Point relative(Point origin,Point listener){
        return {origin.x-listener.x,origin.y-listener.y,origin.z-listener.z};
    }
    static void report(cue::Trace* trace,const Line& line,const char* event,U reason,P value){
        if(!trace)return;
        cue::Choice choice;
        choice.token=line.input.token;choice.cue=line.input.cue;choice.kind=1;
        trace->event(event,choice,reason,value);
    }
    static void drop(cue::Trace* trace,const Line& line,Drop reason){
        report(trace,line,"overhead_drop",U(reason),line.input.poolId);
    }
    static void lock(Line& line,cue::Trace* trace,Drop reason){
        if(line.phase==Phase::Locked)return;
        if(trace){
            drop(trace,line,reason);
            if(line.input.held)report(trace,line,"overhead_hold",0,line.input.poolId);
        }
        line.withdraw(false);
    }
    static std::optional<Point> camera(const vise_host_api_v1& api){
        using namespace overhead_probe;
        const auto call=invoke(api,overhead_probe::camera);
        if(call.result(2)!=True)return {};
        const auto point=call.vector();
        if(!point.valid())return {};
        return point;
    }
    static bool project(const vise_host_api_v1& api,Target& t){
        using namespace overhead_probe;
        t.sx=t.sy=std::numeric_limits<float>::quiet_NaN();
        const auto call=invoke(api,screen,{xy(t.head.x,t.head.y),std::bit_cast<U>(t.head.z),P(&t.sx),P(&t.sy)});
        return call.boolean()==True&&t.sx>=-.18f&&t.sx<=1.18f&&t.sy>=-.12f&&t.sy<=1.16f;
    }
    static std::optional<bool> clearLos(const vise_host_api_v1& api,Point head,float originZ){
        using namespace overhead_probe;
        const auto player=invoke(api,playerId);
        if(player.result(2)!=True||!player.ctx.returns[0])return {};
        const auto a=player.ctx.returns[0],b=player.ctx.returns[1];
        if(invoke(api,exists,{a,b}).boolean()!=True)return {};
        auto probe=[&](float z){
            return invoke(api,losCoord,{a,b,xy(head.x,head.y),std::bit_cast<U>(z),0,0}).boolean();
        };
        const auto result=probe(head.z);
        if(result==True)return true;
        if(result!=False)return {};
        const auto high=probe(originZ+1.55f);
        if(high==True)return true;
        const auto low=probe(originZ+.55f);
        if(low==True)return true;
        if(high==False&&low==False)return false;
        return {};
    }

public:
    void clear(cue::Trace* trace=nullptr){
        if(trace)for(auto& [token,line]:lines_)if(line.input.held)lock(line,trace,Drop::Detached);
        lines_.clear();slots_={};visible_=0;losOrder_=projectionOrder_=0;overheadOnly_=false;
    }
    struct Settings {
        bool enabled{};
        int distance=15;
        float headOffsetZ=1.f;
        bool overheadOnly{};
        size_t slots=defaultSlotLimit;
    };

    // The visible prefix is in stable rendering order. Position refreshes
    // update the samples in place; only a full update assigns ranks.
    std::array<SlotSnapshot,limit> snapshots()const{return slots_;}
    const CandidateInput* binding(P token)const{
        const auto it=lines_.find(token);
        return it!=lines_.end()&&it->second.phase!=Phase::Locked&&it->second.lastOrigin
            ?&it->second.input:nullptr;
    }
    bool retained(P token)const{
        const auto it=lines_.find(token);
        return it!=lines_.end()&&it->second.active&&it->second.suppressBar;
    }
    Placement placement(const CandidateInput& input)const{
        const auto it=lines_.find(input.token);
        if(input.held||(it!=lines_.end()&&it->second.input.held)){
            for(size_t i=0;i<visible_;++i)
                if(slots_[i].token==input.token)return Placement::Overhead;
            return Placement::Hidden;
        }
        if(!input.detached){
            if(it!=lines_.end()&&sameBinding(it->second.input,input)){
                for(size_t i=0;i<visible_;++i)
                    if(slots_[i].token==input.token)return Placement::Overhead;
                if(it->second.suppressBar)return Placement::Hidden;
            }
        }
        return input.barEligible&&!overheadOnly_?Placement::FallbackBar:Placement::Hidden;
    }

    bool hasVisible()const{return visible_>0;}
    bool refreshPositions(P now,const vise_host_api_v1& api,auto entityWorldFn){
        if(!api.invoke_native)return false;
        bool refreshed=false;
        for(auto& slot:std::span(slots_).first(visible_)){
            auto& line=lines_.at(slot.token);
            if(now>=line.input.deadlineMs||line.frozen)continue;
            const Position location=entityWorldFn(slot.poolId);
            if(!location.point||!location.point->valid()||
               (line.entity&&location.entity!=line.entity))continue;
            const auto origin=*location.point;
            // Between scans only the visual position is updated. Leave range,
            // motion epochs and LOS to a scan with a paired listener sample.
            const P elapsed=now-line.worldAt;
            if(!line.lastOrigin||origin.cm(*line.lastOrigin)>std::max<P>(entityJumpCm,5*elapsed))continue;
            Point head=origin;
            head.z+=headOffsetZ_;
            Target target{&line,origin,head};
            if(!head.valid()||!project(api,target))continue;
            slot.sx=target.sx;slot.sy=target.sy;slot.observedMs=now;
            line.sample=slot;
            refreshed=true;
        }
        return refreshed;
    }

    // Supply the complete set of current NPC lines and the current listener
    // position, including lines that fail the bar's loudness filter. The
    // position callback must revalidate pool identity and current playback.
    void update(Settings settings,P now,P generation,std::span<const CandidateInput> candidates,
                Point listener,const vise_host_api_v1& api,auto position,cue::Trace* trace=nullptr){
        std::array<P,limit> prevTokens{};
        const auto previous=std::span(prevTokens).first(visible_);
        for(size_t i=0;i<previous.size();++i)previous[i]=slots_[i].token;
        slots_={};visible_=0;
        overheadOnly_=settings.overheadOnly;
        headOffsetZ_=settings.headOffsetZ;
        maxDistanceCm_=U(std::clamp(settings.distance,5,40))*100;
        for(auto& [token,line]:lines_){line.seen=false;line.suppressBar=false;}
        for(const auto& input:candidates){
            if(!input.token||input.deadlineMs<=now)continue;
            auto it=lines_.find(input.token);
            if(it==lines_.end()){
                if(!settings.enabled||input.held||input.generation!=generation)continue;
                it=lines_.try_emplace(input.token).first;
                it->second.input=input;
                it->second.firstProbeUntil=now+firstProbeMs;
            }
            auto& line=it->second;
            if(line.seen||input.detached||input.barCommitted||input.generation!=generation||!sameBinding(line.input,input)){
                lock(line,trace,Drop::Detached);
            }else if(line.phase!=Phase::Locked){
                if(input.held&&!line.input.held)
                    report(trace,line,"overhead_hold",1,line.input.poolId);
                line.input.playback=input.playback;
                line.input.barEligible=input.barEligible;
                line.input.pedPower=input.pedPower;
                line.input.pedMeasured=input.pedMeasured;
                line.input.held|=input.held;
            }
            line.input.deadlineMs=std::min(line.input.deadlineMs,input.deadlineMs);
            line.seen=true;
        }
        for(auto it=lines_.begin();it!=lines_.end();){
            if(it->second.input.deadlineMs>now){++it;continue;}
            lock(it->second,trace,Drop::Expired);
            it=lines_.erase(it);
        }

        std::unordered_map<U,Line*> speakers;
        for(auto& [token,line]:lines_){
            if(!line.seen)lock(line,trace,Drop::Detached);
            if(line.phase==Phase::Locked||!settings.enabled||!api.invoke_native)continue;
            line.suppressBar=!line.shownOnce&&now<line.firstProbeUntil;
            const auto [it,inserted]=speakers.try_emplace(line.input.poolId,&line);
            if(inserted)continue;
            auto& other=*it->second;
            const bool wins=line.input.held!=other.input.held?!line.input.held:token>other.input.token;
            auto& replaced=wins?other:line;
            lock(replaced,trace,Drop::Evicted);
            if(replaced.shownOnce)replaced.suppressBar=true;
            if(wins)it->second=&line;
        }
        const auto closer=[](const Target& a,const Target& b){
            if(a.distanceCm!=b.distanceCm)return a.distanceCm<b.distanceCm;
            const auto& x=a.line->input;
            const auto& y=b.line->input;
            if(x.pedMeasured!=y.pedMeasured)return x.pedMeasured;
            if(x.pedMeasured&&x.pedPower!=y.pedPower)return x.pedPower>y.pedPower;
            return x.token<y.token;
        };
        const auto wasVisible=[&](P token){
            return std::find(previous.begin(),previous.end(),token)!=previous.end();
        };
        std::vector<Target> targets;
        targets.reserve(speakers.size());
        for(auto [pool,linePtr]:speakers){
            auto& line=*linePtr;
            const Position location=position(line.input);
            if(location.missing==Drop::EntityGone||location.missing==Drop::Detached||
               (location.entity&&line.entity&&location.entity!=line.entity)){
                lock(line,trace,location.missing==Drop::Detached?Drop::Detached:Drop::EntityGone);
                continue;
            }
            line.frozen=false;
            auto freeze=[&]{
                line.frozen=true;
                targets.push_back({&line,{},{},line.sample.distanceCm,line.sample.sx,line.sample.sy,true,true});
            };
            if(!location.point||!location.point->valid()||!listener.valid()){
                if(line.active&&now-line.worldAt<=worldGrace){
                    if(wasVisible(line.input.token))freeze();
                    else line.suppressBar=true;
                }else if(line.active)withdraw(line,trace,Drop::WorldMiss);
                continue;
            }
            if(location.entity)line.entity=location.entity;
            const auto origin=*location.point;
            const U cm=listener.cm(origin);
            if(cm>maxDistanceCm_){
                if(line.active&&cm<=maxDistanceCm_+boundaryCm){
                    if(!line.outsideSince)line.outsideSince=now;
                    if(now-*line.outsideSince<boundaryGrace){
                        if(wasVisible(line.input.token))freeze();
                        else line.suppressBar=true;
                        continue;
                    }
                }
                lock(line,trace,Drop::OutOfRange);
                continue;
            }
            line.outsideSince.reset();
            const auto offset=relative(origin,listener);
            // Compare the paired displacement as well as the world step.
            // This excludes shared motion and a fast listener passing a stationary speaker.
            if(line.lastRelative&&offset.cm(*line.lastRelative)>=entityJumpCm&&
               origin.cm(*line.lastOrigin)>std::max<P>(100,5*(now-line.worldAt))){
                if(!line.active)line.invalidate();
                line.losDirty=true;
                ++line.motionEpoch;
            }
            line.lastOrigin=origin;line.lastRelative=offset;line.worldAt=now;
            Point head=origin;
            head.z+=settings.headOffsetZ;
            if(head.valid())targets.push_back({&line,origin,head,cm});
        }

        // Reproject the current rows and cycle the remaining budget through
        // the other candidates. A failed projection still advances its turn.
        std::sort(targets.begin(),targets.end(),[&](const Target& a,const Target& b){
            const bool av=wasVisible(a.line->input.token),bv=wasVisible(b.line->input.token);
            if(av!=bv)return av;
            if(a.line->lastProjection!=b.line->lastProjection)return a.line->lastProjection<b.line->lastProjection;
            return closer(a,b);
        });
        if(targets.size()>projectLimit)targets.resize(projectLimit);
        std::sort(targets.begin(),targets.end(),closer);
        for(auto& t:targets){
            if(t.frozen)continue;
            auto& line=*t.line;
            line.lastProjection=++projectionOrder_;
            t.inScreen=project(api,t);
            if(t.inScreen)continue;
            line.invalidate();
            line.blockedSince.reset();
            line.obstructed();
            line.suppressBar=false;
            if(!line.active)continue;
            if(!line.offscreenSince){line.offscreenSince=now;++line.motionEpoch;}
            if(now-*line.offscreenSince>=offscreenGrace)withdraw(line,trace,Drop::Offscreen);
            else line.suppressBar=true;
        }

        const auto view=std::any_of(targets.begin(),targets.end(),[](const auto& t){return t.inScreen&&!t.frozen;})
            ?camera(api):std::nullopt;
        Target* due=nullptr;
        bool dueExpiring=false;
        for(auto& t:targets){
            auto& line=*t.line;
            if(!t.inScreen||t.frozen)continue;
            bool expiring=false;
            if(line.los){
                const auto& last=*line.los;
                if(now-last.at>=losExpireMs)line.invalidate();
                else{
                    line.losDirty|=now-last.at>=losRefreshMs||t.origin.cm(last.origin)>=entityJumpCm||
                                   (view&&view->cm(last.camera)>=cameraMoveCm);
                    expiring=line.active&&last.clear&&now-last.at>=losExpireMs-140;
                }
            }
            if(!view){
                if(!line.active)line.invalidate();
                else line.losDirty=true;
                continue;
            }
            // Give an expiring visible row a turn before its LOS lease runs
            // out. Other checks take turns even when they fail.
            if((!line.los||line.losDirty)&&(!due||
               (expiring!=dueExpiring?expiring:line.lastLos<due->line->lastLos))){
                due=&t;dueExpiring=expiring;
            }
        }
        if(due){
            auto& line=*due->line;
            line.lastLos=++losOrder_;
            const auto clear=clearLos(api,due->head,due->origin.z);
            if(clear){
                line.los=Los{now,*view,due->origin,*clear};
                line.losDirty=false;
                if(!*clear){line.obstructed();line.suppressBar=false;}
            }else if(!line.active)line.invalidate();
            else line.losDirty=true;
        }

        std::vector<Target*> ready,grace;
        for(auto& t:targets){
            auto& line=*t.line;
            if(!t.inScreen)continue;
            if(t.frozen){ready.push_back(&t);continue;}
            const bool validLos=line.los&&now-line.los->at<losExpireMs;
            if(validLos&&line.los->clear&&(!line.offscreenSince||line.los->at>=*line.offscreenSince)){
                line.blockedSince.reset();line.offscreenSince.reset();
            }else if(line.offscreenSince){
                if(now-*line.offscreenSince>=offscreenGrace)withdraw(line,trace,Drop::Offscreen);
                else line.suppressBar=true;
                continue;
            }else if(line.blockedSince||(line.los&&!line.los->clear)){
                line.obstructed();
                if(!line.active)continue;
                if(!line.blockedSince)line.blockedSince=now;
                if(now-*line.blockedSince>=occlusionGrace){withdraw(line,trace,Drop::LosBlocked);continue;}
                grace.push_back(&t);
                continue;
            }else if(!validLos){
                if(line.active)withdraw(line,trace,Drop::Expired);
                continue;
            }
            if(line.phase==Phase::Waiting){
                if(!line.clearSince)line.clearSince=now;
                const P delay=line.shownOnce?restoreClearDelay:initialClearDelay;
                if(now-*line.clearSince<delay||line.input.deadlineMs-now<minRemaining)continue;
            }
            ready.push_back(&t);
        }

        // Clear incumbents retain their row. Waiting and occluded candidates
        // never reserve space ahead of another clear speaker.
        const auto admit=[&](Target& t){
            auto& line=*t.line;
            const auto& input=line.input;
            if(visible_>=std::min(settings.slots,limit)){
                if(line.active){
                    if(!line.unseatedSince)line.unseatedSince=now;
                    if(!overheadOnly_&&!line.input.held&&now-*line.unseatedSince>=firstProbeMs)
                        lock(line,trace,Drop::Evicted);
                    else line.suppressBar=true;
                }
                return;
            }
            line.unseatedSince.reset();
            if(line.phase==Phase::Waiting)line.phase=line.shownOnce?Phase::Restored:Phase::Initial;
            line.shownOnce=line.active=true;
            line.firstProbeUntil=0;
            if(!t.frozen){
                line.sample={input.token,input.generation,now,input.cue,input.poolId,
                             t.sx,t.sy,t.distanceCm,true,line.motionEpoch,
                             line.blockedSince?*line.blockedSince+occlusionGrace:0};
            }
            slots_[visible_++]=line.sample;
        };
        for(auto* t:ready)if(wasVisible(t->line->input.token))admit(*t);
        for(auto* t:ready)if(!wasVisible(t->line->input.token))admit(*t);
        for(auto* t:grace)admit(*t);
        // Admission priority and rendering order are independent.
        std::sort(slots_.begin(),slots_.begin()+visible_,[&](const auto& a,const auto& b){
            Target x{&lines_.at(a.token)},y{&lines_.at(b.token)};
            x.distanceCm=a.distanceCm;y.distanceCm=b.distanceCm;
            return closer(x,y);
        });
        // Only the rendering order receives hysteresis. Start each distance
        // band at its nearest member so no pair over 24 cm can be reordered.
        constexpr U orderBandCm=24;
        const auto visible=std::span(slots_).first(visible_);
        for(auto first=visible.begin();first!=visible.end();){
            const auto last=std::find_if(first,visible.end(),[cm=first->distanceCm](const auto& slot){
                return slot.distanceCm-cm>orderBandCm;
            });
            const auto rank=[&](P token){return std::find(previous.begin(),previous.end(),token)-previous.begin();};
            // Insertion sort keeps the distance/power order when ranks tie.
            for(auto slot=first+1;slot!=last;++slot){
                const auto value=*slot;
                auto position=slot;
                while(position!=first&&rank(value.token)<rank((position-1)->token)){
                    *position=*(position-1);
                    --position;
                }
                *position=value;
            }
            first=last;
        }
        for(size_t i=0;i<visible.size();++i)visible[i].rank=i;
    }
private:
    void withdraw(Line& line,cue::Trace* trace,Drop reason){
        if(line.input.held||!overheadOnly_||line.phase==Phase::Restored){
            lock(line,trace,reason);
        }else{
            drop(trace,line,reason);
            line.withdraw(true);
        }
    }
};
}
