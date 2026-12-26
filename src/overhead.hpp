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
struct SlotSnapshot {
    P token{},generation{},observedMs{};
    U cue{},poolId{};
    float sx{},sy{};
    U distanceCm{};
    bool visible{};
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
    std::array<SlotSnapshot,3> slots{};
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
    static constexpr size_t limit=3;
    static constexpr P losLifetime=100,clearDelay=150,minRemaining=400;
    static constexpr U entityJumpCm=200;

    enum class Phase { Initial, Waiting, Restored, Locked };
    struct Los {
        P at;
        Point camera,origin;
        bool clear;
    };
    struct Line {
        CandidateInput input;
        Phase phase=Phase::Initial;
        bool seen{};
        P lastLos{};
        std::optional<Point> lastOrigin;
        std::optional<Los> los;
        std::optional<P> clearSince;

        void invalidate(){
            los.reset();clearSince.reset();
        }
        void obstructed(){
            clearSince.reset();
            phase=phase==Phase::Restored?Phase::Locked:Phase::Waiting;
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
    static std::optional<bool> clearLos(const vise_host_api_v1& api,Point head){
        using namespace overhead_probe;
        const auto player=invoke(api,playerId);
        if(player.result(2)!=True||!player.ctx.returns[0])return {};
        const auto a=player.ctx.returns[0],b=player.ctx.returns[1];
        if(invoke(api,exists,{a,b}).boolean()!=True)return {};
        const auto result=invoke(api,losCoord,{a,b,xy(head.x,head.y),std::bit_cast<U>(head.z),0,0}).boolean();
        if(result!=True&&result!=False)return {};
        return result==True;
    }

public:
    void clear(){
        lines_.clear();slots_={};visible_=0;losOrder_=0;
    }
    struct Settings {
        bool enabled{};
        int distance=15;
        float headOffsetZ=1.f;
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
            }
        }
        return input.barEligible?Placement::FallbackBar:Placement::Hidden;
    }

    // Supply the complete set of current NPC lines and the current listener
    // position, including lines that fail the bar's loudness filter. The
    // position callback must revalidate pool identity and current playback.
    void update(Settings settings,P now,P generation,std::span<const CandidateInput> candidates,
                Point listener,const vise_host_api_v1& api,auto position){
        slots_={};visible_=0;
        for(auto& [token,line]:lines_)line.seen=false;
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
            const auto origin=position(line.input);
            const U cm=origin&&origin->valid()?listener.cm(*origin):NA;
            if(cm>maxCm){
                line.phase=Phase::Locked;
                line.invalidate();
                continue;
            }
            if(line.lastOrigin&&origin->cm(*line.lastOrigin)>=entityJumpCm)line.invalidate();
            line.lastOrigin=origin;
            Point head=*origin;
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
            *at={&line,*origin,head,cm};
        }
        if(!count)return;
        const auto view=camera(api);
        Target* due=nullptr;
        for(auto& t:std::span(targets).first(count)){
            auto& line=*t.line;
            t.inScreen=project(api,t);
            if(!t.inScreen){
                line.invalidate();line.obstructed();
                continue;
            }
            if(!view){line.invalidate();continue;}
            if(line.los){
                const auto& last=*line.los;
                const auto p=last.camera;
                if(now<last.at||t.origin.cm(last.origin)>=entityJumpCm)line.invalidate();
                else{
                    if(now-last.at>losLifetime)line.clearSince.reset();
                    if(view->x!=p.x||view->y!=p.y||view->z!=p.z)line.los.reset();
                }
            }
            if((!line.los||now-line.los->at>=losLifetime)&&(!due||line.lastLos<due->line->lastLos))due=&t;
        }
        if(due){
            auto& line=*due->line;
            line.lastLos=++losOrder_;
            const auto clear=clearLos(api,due->head);
            if(clear)line.los=Los{now,*view,due->origin,*clear};
            else line.invalidate();
        }
        for(const auto& t:std::span(targets).first(count)){
            auto& line=*t.line;
            if(!t.inScreen||!line.los||now-line.los->at>=losLifetime){
                line.clearSince.reset();
                continue;
            }
            if(!line.los->clear){line.obstructed();continue;}
            const auto& input=line.input;
            if(line.phase==Phase::Waiting){
                if(!line.clearSince)line.clearSince=now;
                if(now-*line.clearSince<clearDelay||input.deadlineMs-now<minRemaining)continue;
                line.phase=Phase::Restored;
            }
            slots_[visible_++]={input.token,input.generation,now,input.cue,input.poolId,
                                t.sx,t.sy,t.distanceCm,true};
        }
    }

    // Reuse the mode-16 forward/reverse pool lookup and playback checks.
    void update(Settings settings,P now,P generation,std::span<const CandidateInput> candidates,
                Point listener,const vise_host_api_v1& api,P base,auto& read){
        const cue::Choice unused{};
        update(settings,now,generation,candidates,listener,api,[&](const CandidateInput& line){
            return overhead_probe::world(base,{unused,line.poolId,line.node,line.playback},read);
        });
    }
};
}
