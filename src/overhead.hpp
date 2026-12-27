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
inline constexpr size_t slotLimit=4;
inline constexpr size_t pedLimit=6;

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
    bool pedMeasured{},held{};
};
enum class Placement { Overhead, FallbackBar, Hidden };
enum class Drop : U { OutOfRange=1, Offscreen, LosBlocked, WorldMiss, Detached, Evicted, Expired, EntityGone };
struct Position {
    std::optional<spatial::Point> point;
    Drop missing=Drop::WorldMiss;
    Position(std::optional<spatial::Point> p,Drop reason=Drop::WorldMiss):point(p),missing(reason){}
};

struct Routing {
    std::array<SlotSnapshot,slotLimit> slots{};
    std::vector<P> hidden;
    std::vector<P> retainedHeads;
    std::vector<P> heldHeads;
    std::optional<std::span<const P>> retainedBar;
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
        return pedLimit-std::count_if(slots.begin(),slots.end(),[](const auto& slot){return slot.visible;});
    }
};

class Tracker {
    using Point=spatial::Point;
    static constexpr size_t limit=slotLimit,projectLimit=12;
    static constexpr P losRefreshMs=100,losExpireMs=500,initialClearDelay=150,restoreClearDelay=250;
    static constexpr P occlusionGrace=750,offscreenGrace=400,minRemaining=400;
    static constexpr U cameraMoveCm=50,entityJumpCm=200;

    enum class Phase { Initial, Waiting, Restored, Locked };
    struct Los {
        P at;
        Point camera,origin;
        bool clear;
    };
    struct Line {
        CandidateInput input;
        Phase phase=Phase::Initial;
        bool seen{},shownOnce{},suppressBar{},active{},losDirty{};
        P lastLos{};
        P motionEpoch{};
        std::optional<Point> lastOrigin;
        std::optional<Los> los;
        std::optional<P> clearSince,blockedSince,offscreenSince;

        void invalidate(){
            los.reset();clearSince.reset();losDirty=true;
        }
        void obstructed(){
            clearSince.reset();
            if(!shownOnce)phase=Phase::Waiting;
        }
        void withdraw(bool overheadOnly){
            invalidate();blockedSince.reset();offscreenSince.reset();active=false;
            phase=overheadOnly&&phase!=Phase::Restored?Phase::Waiting:Phase::Locked;
        }
    };
    struct Target {
        Line* line{};
        Point origin{},head{};
        U distanceCm{};
        float sx{},sy{};
        bool inScreen{};
    };

    std::unordered_map<P,Line> lines_;
    std::array<SlotSnapshot,limit> slots_{};
    size_t visible_{};
    P losOrder_{};
    bool overheadOnly_{};
    float headOffsetZ_{};
    U maxDistanceCm_{};

    static bool sameBinding(const CandidateInput& a,const CandidateInput& b){
        return a.generation==b.generation&&a.cue==b.cue&&a.poolId==b.poolId&&
               a.node==b.node&&a.playback.node==b.playback.node&&a.playback.clip==b.playback.clip&&
               a.playback.resource==b.playback.resource&&a.playback.bank==b.playback.bank&&
               a.playback.ord==b.playback.ord;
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
        lines_.clear();slots_={};visible_=0;losOrder_=0;overheadOnly_=false;
    }
    struct Settings {
        bool enabled{};
        int distance=15;
        float headOffsetZ=1.f;
        bool overheadOnly{};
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
    bool refreshPositions(P now,Point listener,const vise_host_api_v1& api,auto entityWorldFn){
        if(!api.invoke_native)return false;
        bool refreshed=false;
        for(auto& slot:std::span(slots_).first(visible_)){
            const auto origin=entityWorldFn(slot.poolId);
            if(!origin||!origin->valid())continue;
            const U cm=listener.valid()?listener.cm(*origin):slot.distanceCm;
            if(cm>maxDistanceCm_)continue;
            auto& line=lines_.at(slot.token);
            Point head=*origin;
            head.z+=headOffsetZ_;
            Target target{&line,*origin,head,cm};
            if(!head.valid()||!project(api,target))continue;
            if(line.lastOrigin&&origin->cm(*line.lastOrigin)>=entityJumpCm){
                line.losDirty=true;
                ++line.motionEpoch;
            }
            line.lastOrigin=*origin;
            slot.sx=target.sx;slot.sy=target.sy;slot.distanceCm=cm;
            slot.observedMs=now;slot.motionEpoch=line.motionEpoch;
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
            }
            auto& line=it->second;
            if(line.seen||input.detached||input.generation!=generation||!sameBinding(line.input,input)){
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
            line.input.deadlineMs=line.input.held?std::min(line.input.deadlineMs,input.deadlineMs):input.deadlineMs;
            line.seen=true;
        }
        for(auto it=lines_.begin();it!=lines_.end();){
            if(it->second.input.deadlineMs>now){++it;continue;}
            lock(it->second,trace,Drop::Expired);
            it=lines_.erase(it);
        }

        std::array<Target,projectLimit> targets{};
        size_t count=0;
        for(auto& [token,line]:lines_){
            if(!line.seen)lock(line,trace,Drop::Detached);
            if(line.phase==Phase::Locked||!settings.enabled||!listener.valid()||!api.invoke_native){
                line.invalidate();
                continue;
            }
            const Position location=position(line.input);
            const U cm=location.point&&location.point->valid()?listener.cm(*location.point):NA;
            if(cm>maxDistanceCm_){
                lock(line,trace,cm==NA?location.missing:Drop::OutOfRange);
                continue;
            }
            const auto origin=*location.point;
            if(line.lastOrigin&&origin.cm(*line.lastOrigin)>=entityJumpCm){
                line.losDirty=true;
                ++line.motionEpoch;
            }
            line.lastOrigin=origin;
            Point head=origin;
            head.z+=settings.headOffsetZ;
            if(!head.valid()){line.invalidate();continue;}
            auto closer=[&](const Target& t){
                if(cm!=t.distanceCm)return cm<t.distanceCm;
                const auto& a=line.input;
                const auto& b=t.line->input;
                if(a.pedMeasured!=b.pedMeasured)return a.pedMeasured;
                if(a.pedMeasured&&a.pedPower!=b.pedPower)return a.pedPower>b.pedPower;
                return token<b.token;
            };
            auto end=targets.begin()+count;
            const auto same=std::find_if(targets.begin(),end,[&](const Target& t){
                return t.line->input.poolId==line.input.poolId;
            });
            if(same!=end){
                const auto& other=same->line->input;
                if(line.input.held!=other.held?line.input.held:token<other.token){
                    lock(line,trace,Drop::Evicted);continue;
                }
                lock(*same->line,trace,Drop::Evicted);
                end=std::move(same+1,end,same);
                --count;
            }
            auto at=std::find_if(targets.begin(),end,closer);
            if(at==targets.end()){evict(line,trace);continue;}
            if(count==projectLimit){evict(*targets.back().line,trace);--end;}
            else ++count;
            std::move_backward(at,end,end+1);
            *at={&line,origin,head,cm};
        }
        if(!count)return;
        std::array<Target*,limit> selected{};
        size_t selectedCount=0;
        for(auto& t:std::span(targets).first(count)){
            auto& line=*t.line;
            if(selectedCount==limit){evict(line,trace);continue;}
            t.inScreen=project(api,t);
            if(!t.inScreen){
                line.invalidate();
                line.blockedSince.reset();
                line.obstructed();
                if(!line.active)continue;
                if(!line.offscreenSince){line.offscreenSince=now;++line.motionEpoch;}
                if(now-*line.offscreenSince>=offscreenGrace){
                    withdraw(line,trace,Drop::Offscreen);
                    continue;
                }
            }
            selected[selectedCount++]=&t;
        }
        if(!selectedCount)return;
        const auto view=camera(api);
        Target* due=nullptr;
        const auto picked=std::span(selected).first(selectedCount);
        for(auto* t:picked){
            auto& line=*t->line;
            if(!t->inScreen)continue;
            if(line.los){
                const auto& last=*line.los;
                const bool jumped=t->origin.cm(last.origin)>=entityJumpCm;
                if(now<last.at||now-last.at>=losExpireMs||(jumped&&!line.active))
                    line.invalidate();
                else if(jumped||now-last.at>=losRefreshMs||(view&&view->cm(last.camera)>=cameraMoveCm))
                    line.losDirty=true;
            }
            if(!view){
                if(!line.active)line.invalidate();
                else line.losDirty=true;
                continue;
            }
            // Every attempt advances the queue, including errors and returning heads.
            if((!line.los||line.losDirty)&&(!due||line.lastLos<due->line->lastLos))due=t;
        }
        if(due){
            auto& line=*due->line;
            line.lastLos=++losOrder_;
            const auto clear=clearLos(api,due->head,due->origin.z);
            if(clear){
                line.los=Los{now,*view,due->origin,*clear};
                line.losDirty=false;
                if(!*clear)line.obstructed();
            }else if(!line.active)line.invalidate();
            else line.losDirty=true;
        }
        for(auto* target:picked){
            const auto& t=*target;
            auto& line=*t.line;
            if(!t.inScreen){
                line.suppressBar=true;
                continue;
            }
            const bool validLos=line.los&&now>=line.los->at&&now-line.los->at<losExpireMs;
            if(validLos&&line.los->clear&&(!line.offscreenSince||line.los->at>=*line.offscreenSince)){
                line.blockedSince.reset();line.offscreenSince.reset();
            }else if(line.offscreenSince){
                // Returning to the viewport also requires a clear LOS.
                if(now-*line.offscreenSince>=offscreenGrace)withdraw(line,trace,Drop::Offscreen);
                else line.suppressBar=true;
                continue;
            }else if(line.blockedSince||(line.los&&!line.los->clear)){
                line.obstructed();
                if(!line.active)continue;
                if(!line.blockedSince)line.blockedSince=now;
                if(now-*line.blockedSince>=occlusionGrace){withdraw(line,trace,Drop::LosBlocked);continue;}
            }else if(!validLos){
                if(line.active)withdraw(line,trace,Drop::Expired);
                continue;
            }
            const auto& input=line.input;
            if(line.phase==Phase::Waiting){
                if(!line.clearSince)line.clearSince=now;
                const P delay=line.shownOnce?restoreClearDelay:initialClearDelay;
                if(now-*line.clearSince<delay||input.deadlineMs-now<minRemaining)continue;
                line.phase=line.shownOnce?Phase::Restored:Phase::Initial;
            }
            line.shownOnce=line.active=true;
            slots_[visible_++]={input.token,input.generation,now,input.cue,input.poolId,
                                t.sx,t.sy,t.distanceCm,true,line.motionEpoch,
                                line.blockedSince?*line.blockedSince+occlusionGrace:0};
        }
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
    static void evict(Line& line,cue::Trace* trace){
        if(line.input.held){
            lock(line,trace,Drop::Evicted);
        }else{
            if(line.active)drop(trace,line,Drop::Evicted);
            line.invalidate();line.active=false;
            line.blockedSince.reset();line.offscreenSince.reset();
        }
    }
};
}
