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

struct SlotSnapshot {
    P token{},generation{},observedMs{};
    U cue{},poolId{};
    float sx{},sy{};
    U distanceCm{};
    bool visible{};
    P motionEpoch{},fadeUntil{};
    bool operator==(const SlotSnapshot&)const=default;
};
struct CandidateInput {
    P token{},generation{},deadlineMs{};
    U cue{},poolId{},node{};
    Identity playback;
    bool barEligible{},detached{};
};
enum class Placement { Overhead, FallbackBar, Hidden };

struct Routing {
    std::array<SlotSnapshot,slotLimit> slots{};
    std::vector<P> hidden;
    const SlotSnapshot* slot(P token)const{
        for(const auto& s:slots)if(s.visible&&s.token==token)return &s;
        return nullptr;
    }
    bool blocksBar(P token)const{
        return slot(token)||std::find(hidden.begin(),hidden.end(),token)!=hidden.end();
    }
};

class Tracker {
    using Point=spatial::Point;
    static constexpr size_t limit=slotLimit;
    static constexpr P losLifetime=100,initialClearDelay=150,restoreClearDelay=250;
    static constexpr P visibilityGrace=400,minRemaining=400;
    static constexpr U cameraMoveCm=30,entityJumpCm=200;

    enum class Phase { Initial, Waiting, Restored, Locked };
    struct Los {
        P at;
        Point camera,origin;
        bool clear;
    };
    struct Line {
        CandidateInput input;
        Phase phase=Phase::Initial;
        bool seen{},shownOnce{},suppressBar{};
        P lastLos{};
        P motionEpoch{};
        std::optional<Point> lastOrigin;
        std::optional<Los> los;
        std::optional<P> clearSince,blockedSince,offscreenSince;

        void invalidate(){
            los.reset();clearSince.reset();
        }
        void obstructed(){
            clearSince.reset();
            if(!shownOnce)phase=Phase::Waiting;
        }
        void withdraw(bool overheadOnly){
            clearSince.reset();blockedSince.reset();offscreenSince.reset();
            phase=overheadOnly&&phase!=Phase::Restored?Phase::Waiting:Phase::Locked;
        }
    };
    struct Target {
        Line* line{};
        Point origin{},head{};
        U distanceCm{};
        float sx{},sy{};
        bool inScreen{};
        P ped{};
    };

    std::unordered_map<P,Line> lines_;
    std::array<SlotSnapshot,limit> slots_{};
    size_t visible_{};
    P losOrder_{};
    bool overheadOnly_{};

    static bool sameBinding(const CandidateInput& a,const CandidateInput& b){
        return a.generation==b.generation&&a.cue==b.cue&&a.poolId==b.poolId&&
               a.node==b.node&&a.playback==b.playback;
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
        return call.boolean()==True&&t.sx>=0&&t.sx<=1&&t.sy>=0&&t.sy<=1;
    }
    static std::optional<bool> clearLos(const vise_host_api_v1& api,Point head,float highZ){
        using namespace overhead_probe;
        const auto player=invoke(api,playerId);
        if(player.result(2)!=True||!player.ctx.returns[0])return {};
        const auto a=player.ctx.returns[0],b=player.ctx.returns[1];
        if(invoke(api,exists,{a,b}).boolean()!=True)return {};
        auto probe=[&](float z){
            return invoke(api,losCoord,{a,b,xy(head.x,head.y),std::bit_cast<U>(z),0,0}).boolean();
        };
        const auto result=probe(head.z);
        if(result==False)return probe(highZ)==True;
        if(result==True)return true;
        return {};
    }

public:
    void clear(){
        lines_.clear();slots_={};visible_=0;losOrder_=0;overheadOnly_=false;
    }
    struct Settings {
        bool enabled{};
        int distance=15;
        float headOffsetZ=1.f;
        bool overheadOnly{};
    };

    // A returned snapshot is a value copy in nearest-first order. Only the
    // visible prefix is populated. Consume placement after each script tick.
    std::array<SlotSnapshot,limit> snapshots()const{return slots_;}
    Placement placement(const CandidateInput& input)const{
        if(!input.detached){
            const auto it=lines_.find(input.token);
            if(it!=lines_.end()&&sameBinding(it->second.input,input)){
                for(size_t i=0;i<visible_;++i)
                    if(slots_[i].token==input.token)return Placement::Overhead;
                if(it->second.suppressBar)return Placement::Hidden;
            }
        }
        return input.barEligible&&!overheadOnly_?Placement::FallbackBar:Placement::Hidden;
    }

    // Supply the complete set of current NPC lines and the current listener
    // position, including lines that fail the bar's loudness filter. The
    // position callback must revalidate pool identity and current playback.
    void update(Settings settings,P now,P generation,std::span<const CandidateInput> candidates,
                Point listener,const vise_host_api_v1& api,auto position,auto handle){
        slots_={};visible_=0;
        overheadOnly_=settings.overheadOnly;
        for(auto& [token,line]:lines_){line.seen=false;line.suppressBar=false;}
        for(const auto& input:candidates){
            if(!input.token||input.deadlineMs<=now)continue;
            auto it=lines_.find(input.token);
            if(it==lines_.end()){
                if(!settings.enabled||input.generation!=generation)continue;
                it=lines_.try_emplace(input.token).first;
                it->second.input=input;
            }
            auto& line=it->second;
            if(line.seen||input.detached||input.generation!=generation||!sameBinding(line.input,input))
                line.phase=Phase::Locked;
            line.seen=true;
            line.input.deadlineMs=input.deadlineMs;
        }
        std::erase_if(lines_,[&](const auto& item){return item.second.input.deadlineMs<=now;});

        std::array<Target,limit> targets{};
        size_t count=0;
        const U maxCm=U(std::clamp(settings.distance,5,40))*100;
        for(auto& [token,line]:lines_){
            if(!line.seen)line.phase=Phase::Locked;
            if(line.phase==Phase::Locked||!settings.enabled||!listener.valid()||!api.invoke_native){
                line.invalidate();
                continue;
            }
            const auto actor=position(line.input);
            const U cm=actor&&actor->origin.valid()?listener.cm(actor->origin):NA;
            if(cm>maxCm){
                line.phase=Phase::Locked;
                line.invalidate();
                continue;
            }
            const auto origin=actor->origin;
            if(line.lastOrigin&&origin.cm(*line.lastOrigin)>=entityJumpCm){
                line.invalidate();
                ++line.motionEpoch;
            }
            line.lastOrigin=origin;
            Point head=origin;
            head.z+=settings.headOffsetZ;
            if(!head.valid()){line.invalidate();continue;}
            // At most one line per entity. Equal distances are stable by
            // token, independently of the input or hash table order.
            auto closer=[&](const Target& t){
                return cm<t.distanceCm||(cm==t.distanceCm&&token<t.line->input.token);
            };
            auto end=targets.begin()+count;
            const auto same=std::find_if(targets.begin(),end,[&](const Target& t){
                return t.line->input.poolId==line.input.poolId;
            });
            if(same!=end){
                if(!closer(*same)){line.invalidate();continue;}
                same->line->invalidate();
                end=std::move(same+1,end,same);
                --count;
            }
            auto at=std::find_if(targets.begin(),end,closer);
            if(at==targets.end()){line.invalidate();continue;}
            if(count==limit){targets.back().line->invalidate();--end;}
            else ++count;
            std::move_backward(at,end,end+1);
            *at={&line,origin,head,cm,0,0,false,actor->ped};
        }
        if(!count)return;
        const auto view=camera(api);
        Target* due=nullptr;
        for(auto& t:std::span(targets).first(count)){
            auto& line=*t.line;
            if(const auto head=overhead_probe::head(api,handle(line.input,t.ped)))t.head=*head;
            t.inScreen=project(api,t);
            if(!t.inScreen){
                line.invalidate();
                continue;
            }
            if(!view){line.invalidate();continue;}
            if(line.los){
                const auto& last=*line.los;
                if(now<last.at||t.origin.cm(last.origin)>=entityJumpCm)line.invalidate();
                else{
                    if(now-last.at>losLifetime)line.clearSince.reset();
                    if(view->cm(last.camera)>=cameraMoveCm)line.los.reset();
                }
            }
            if((!line.los||now-line.los->at>=losLifetime)&&(!due||line.lastLos<due->line->lastLos))due=&t;
        }
        if(due){
            auto& line=*due->line;
            line.lastLos=++losOrder_;
            const auto clear=clearLos(api,due->head,due->origin.z+1.45f);
            if(clear)line.los=Los{now,*view,due->origin,*clear};
            else line.invalidate();
        }
        for(const auto& t:std::span(targets).first(count)){
            auto& line=*t.line;
            const bool active=line.shownOnce&&line.phase!=Phase::Waiting;
            if(!t.inScreen){
                line.blockedSince.reset();
                line.obstructed();
                if(active){
                    if(!line.offscreenSince){line.offscreenSince=now;++line.motionEpoch;}
                    if(now-*line.offscreenSince>=visibilityGrace)line.withdraw(overheadOnly_);
                    else line.suppressBar=true;
                }
                continue;
            }
            const bool fresh=line.los&&now-line.los->at<losLifetime;
            if(fresh&&line.los->clear){
                line.blockedSince.reset();line.offscreenSince.reset();
            }else if(line.offscreenSince){
                // Returning to the viewport also requires a clear LOS.
                if(now-*line.offscreenSince>=visibilityGrace)line.withdraw(overheadOnly_);
                else line.suppressBar=true;
                continue;
            }else if(line.blockedSince||(line.los&&!line.los->clear)){
                line.obstructed();
                if(!active)continue;
                if(!line.blockedSince)line.blockedSince=now;
                if(now-*line.blockedSince>=visibilityGrace){line.withdraw(overheadOnly_);continue;}
            }else if(!line.los||(!fresh&&!active)){
                line.clearSince.reset();
                continue;
            }
            const auto& input=line.input;
            if(line.phase==Phase::Waiting){
                if(!line.clearSince)line.clearSince=now;
                const P delay=line.shownOnce?restoreClearDelay:initialClearDelay;
                if(now-*line.clearSince<delay||input.deadlineMs-now<minRemaining)continue;
                line.phase=line.shownOnce?Phase::Restored:Phase::Initial;
            }
            line.shownOnce=true;
            slots_[visible_++]={input.token,input.generation,now,input.cue,input.poolId,
                                t.sx,t.sy,t.distanceCm,true,line.motionEpoch,
                                line.blockedSince?*line.blockedSince+visibilityGrace:0};
        }
    }

    void update(Settings settings,P now,P generation,std::span<const CandidateInput> candidates,
                Point listener,const vise_host_api_v1& api,auto position){
        update(settings,now,generation,candidates,listener,api,[&](const CandidateInput& line){
            const auto origin=position(line);
            return origin?std::optional{overhead_probe::ActorPosition{*origin}}:std::nullopt;
        },[](const CandidateInput&,P){return Handle{};});
    }
};
}
