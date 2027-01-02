#pragma once
#include "hud_style.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace caption {
struct OverheadMotion {
    uint64_t token{},generation{},at{},epoch{},start{};
    uint32_t poolId{};
    float x{},y{},vx{},vy{},sampleX{},sampleY{},viewport{},screen{};

    float ax{},ay{},tvx{},tvy{},avgSampleDt{.033f},smoothDistanceCm{};
    uint64_t renderedAt{};
    float avoidOx{},avoidOy{};
    bool avoiding{};

    struct MotionStats {
        struct Series {
            uint64_t at{};
            float x{},y{},dx{},dy{},dtSum{},jerkSum{};
            unsigned intervals{},jerks{};
            bool hasDelta{};

            void record(uint64_t now,float px,float py){
                if(at&&now<=at)return;
                if(at){
                    const float nextDx=px-x,nextDy=py-y;
                    if(hasDelta){
                        jerkSum+=std::hypot(nextDx-dx,nextDy-dy);
                        ++jerks;
                    }
                    dx=nextDx;dy=nextDy;hasDelta=true;
                    dtSum+=float(now-at);
                    ++intervals;
                }
                at=now;x=px;y=py;
            }
            void breakHistory(){at=0;hasDelta=false;}
            static uint32_t mean(float sum,unsigned count){
                return count?uint32_t(std::round(std::min(sum/count,65535.f))):0;
            }
            uint32_t intervalMs()const{return mean(dtSum,intervals);}
            uint32_t jerkTenthPx()const{return mean(jerkSum*10.f,jerks);}
        };
        uint64_t since{};
        Series raw,draw;
    } stats;

    bool sameActor(const auto& slot)const{
        return token==slot.token&&generation==slot.generation&&poolId==slot.poolId;
    }
    bool continuousWith(const auto& slot,float vw,float vh)const{
        return sameActor(slot)&&epoch==slot.motionEpoch&&viewport==vw&&screen==vh&&
               slot.observedMs>=at&&slot.observedMs-at<=250&&
               std::hypot((slot.sx*vw-sampleX)/vw,(slot.sy*vh-sampleY)/vh)<=.2f;
    }

    void sample(const auto& slot,float vw,float vh,uint64_t now=0){
        const float sx=slot.sx*vw,sy=slot.sy*vh;
        if(!sameActor(slot))start=slot.observedMs;
        if(!continuousWith(slot,vw,vh)){
            x=ax=sampleX=sx;y=ay=sampleY=sy;
            vx=vy=tvx=tvy=0.f;
            avgSampleDt=.033f;
            smoothDistanceCm=float(slot.distanceCm);
            avoidOx=avoidOy=0.f;
            avoiding=false;
            renderedAt=now?now:slot.observedMs;
        }else if(slot.observedMs!=at){
            const float dt=std::max(float(slot.observedMs-at)*.001f,.004f);
            avgSampleDt=avgSampleDt*.8f+std::min(dt,.1f)*.2f;
            const float dead=std::max(2.f,3.8f*(vh/1440.f));
            const float ex=sx-ax,ey=sy-ay,ed=std::hypot(ex,ey);
            const float pull=ed>dead?(ed-dead)/ed:0.f;
            const float nax=ax+ex*pull,nay=ay+ey*pull;
            float rvx=(nax-ax)/dt,rvy=(nay-ay)/dt;
            const float cap=std::hypot(vw,vh)*1.2f,rsp=std::hypot(rvx,rvy);
            if(rsp>cap){rvx*=cap/rsp;rvy*=cap/rsp;}
            if(rsp<20.f||rvx*tvx+rvy*tvy<0.f){tvx*=.25f;tvy*=.25f;}
            const float va=1.f-std::exp(-dt/.055f);
            tvx+=(rvx-tvx)*va;tvy+=(rvy-tvy)*va;
            ax=nax;ay=nay;
            const float targetD=float(slot.distanceCm);
            const float dd=targetD-smoothDistanceCm;
            if(smoothDistanceCm<=0.f)smoothDistanceCm=targetD;
            else if(std::abs(dd)>20.f)
                smoothDistanceCm+=(dd-std::copysign(20.f,dd))*(1.f-std::exp(-dt/.18f));
            sampleX=sx;sampleY=sy;
        }
        token=slot.token;generation=slot.generation;poolId=slot.poolId;
        at=slot.observedMs;epoch=slot.motionEpoch;viewport=vw;screen=vh;
    }

    float advance(uint64_t now){
        if(!at)return 0.f;
        const auto tNow=now?now:at;
        const float rdt=renderInterval(tNow);
        renderedAt=tNow;
        if(rdt)integrate(tNow,rdt,x,y,vx,vy);
        return rdt;
    }
    bool settled()const{
        return !at||(std::hypot(vx,vy)<6.f&&std::hypot(tvx,tvy)<6.f&&std::hypot(ax-x,ay-y)<.5f);
    }
    std::pair<float,float> predict(uint64_t now,bool snapWhenStill=true)const{
        float px=x,py=y,dx=vx,dy=vy;
        const float dt=renderInterval(now);
        if(at&&dt)integrate(now,dt,px,py,dx,dy);
        if(at&&snapWhenStill&&settled()){px=std::round(px);py=std::round(py);}
        return {std::clamp(px,0.f,viewport),std::clamp(py,0.f,screen)};
    }
private:
    float renderInterval(uint64_t now)const{
        return renderedAt&&now>renderedAt?std::min(float(now-renderedAt)*.001f,.08f):0.f;
    }
    void integrate(uint64_t now,float dt,float& px,float& py,float& dx,float& dy)const{
        const float sp=std::hypot(tvx,tvy),w=std::min(10.f+.04f*sp,38.f);
        const float maxLead=std::min({.024f,avgSampleDt*.35f,.9f/w});
        const float age=now>at?std::min(float(now-at)*.001f,maxLead):0.f;
        const float lead=age*std::clamp((sp-40.f)/120.f,0.f,1.f);
        const float e=std::exp(-w*dt);
        const auto axis=[&](float anchor,float targetV,float& pos,float& vel){
            const float goal=anchor+targetV*lead;
            const float d=pos-goal,t=(vel+w*d)*dt;
            const float next=goal+(d+t)*e;
            vel=(vel-w*t)*e;
            // The newest measured anchor bounds speculative travel. Without
            // this bound, a dropped feed-forward term can pull a fast stop back.
            pos=std::clamp(next,std::min(pos,anchor),std::max(pos,anchor));
            if(pos!=next)vel=0.f;
        };
        axis(ax,tvx,px,dx);axis(ay,tvy,py,dy);
    }
};

struct OverheadPlacement {
    static constexpr float inset=6.f;
    float vw,vh;
    const std::vector<Box>& occupied;
    float gap=6.f;

    Box reticle()const{return {vw*.45f,vh*.44f,vw*.10f,vh*.12f};}
    Box bottom()const{return {0,vh*.86f,vw,vh*.14f};}
    bool fits(float w,float h)const{return w<=vw-2*inset&&h<=vh-2*inset;}
    Box constrained(Box box)const{
        box.x=std::clamp(box.x,inset,vw-box.w-inset);
        box.y=std::clamp(box.y,inset,vh-box.h-inset);
        return box;
    }
    bool collides(Box box,float margin=0.f)const{
        const float separation=gap+margin;
        const auto overlaps=[&](const Box& other){
            return box.x<other.x+other.w+separation&&other.x<box.x+box.w+separation&&
                   box.y<other.y+other.h+separation&&other.y<box.y+box.h+separation;
        };
        return overlaps(reticle())||overlaps(bottom())||std::any_of(occupied.begin(),occupied.end(),overlaps);
    }
    bool usable(Box box)const{
        return box.x>=inset&&box.y>=inset&&box.x+box.w<=vw-inset&&box.y+box.h<=vh-inset&&
               !collides(box);
    }
    std::optional<Box> nearest(Box ideal)const;
};

inline float rangeProgress(float distance,float start,float end){
    if(distance<=start)return 0.f;
    return end<=start?1.f:std::min(1.f,(distance-start)/(end-start));
}

inline std::optional<Box> OverheadPlacement::nearest(Box ideal)const{
    if(usable(ideal))return ideal;
    const auto [left,top,w,h]=ideal;
    const Box reticle=this->reticle(),bottom=this->bottom();
    const float dx=std::round(std::max(std::min(w+gap,160.f),96.f));
    const float dy=std::round(std::max(h+gap,64.f));
    std::optional<Box> result;
    float best=std::numeric_limits<float>::infinity();
    const std::array xs{left,left-dx,left+dx,std::floor(reticle.x-w-gap),std::ceil(reticle.x+reticle.w+gap)};
    const std::array ys{top,top-dy,top+dy,top-2*dy,std::floor(reticle.y-h-gap),
                        std::ceil(reticle.y+reticle.h+gap),std::floor(bottom.y-h-gap)};
    const auto xAt=[&](size_t i){
        if(i<xs.size())return xs[i];
        i-=xs.size();
        const auto& other=occupied[i/2];
        return i%2?std::ceil(other.x+other.w+gap):std::floor(other.x-w-gap);
    };
    const auto yAt=[&](size_t i){
        if(i<ys.size())return ys[i];
        i-=ys.size();
        const auto& other=occupied[i/2];
        return i%2?std::ceil(other.y+other.h+gap):std::floor(other.y-h-gap);
    };
    const size_t edges=2*occupied.size();
    for(size_t yi=0;yi<ys.size()+edges;++yi){
        const float yy=yAt(yi);
        if(yy<inset||yy+h>vh-inset)continue;
        for(size_t xi=0;xi<xs.size()+edges;++xi){
            const float xx=xAt(xi);
            const Box box{xx,yy,w,h};
            if(box.x<inset||box.x+w>vw-inset)continue;
            const float ox=xx-left,oy=yy-top,cost=ox*ox+oy*oy;
            if(cost>=best)continue;
            if(collides(box))continue;
            result=box;best=cost;
        }
    }
    return result;
}
inline std::optional<Box> overheadBox(float x,float y,float w,float h,float vw,float vh,
                                      const std::vector<Box>& occupied){
    const OverheadPlacement placement{vw,vh,occupied};
    if(x<0||x>vw||y<0||y>vh||!placement.fits(w,h))return {};
    return placement.nearest(placement.constrained({x-w/2,y-h-placement.gap,w,h}));
}

inline std::optional<Box> trackOverheadBox(const OverheadPlacement& placement,Box ideal,
                                          OverheadMotion& motion,float rdt){
    constexpr float hysteresis=8.f;
    const auto offset=[&](float ox,float oy){return Box{ideal.x+ox,ideal.y+oy,ideal.w,ideal.h};};
    auto target=placement.nearest(ideal);
    if(!target)return {};
    if(motion.avoiding&&placement.collides(ideal,hysteresis)){
        const Box sticky=placement.constrained(offset(motion.avoidOx,motion.avoidOy));
        const float cost=std::hypot(sticky.x-ideal.x,sticky.y-ideal.y);
        const float nearestCost=std::hypot(target->x-ideal.x,target->y-ideal.y);
        if(cost<=nearestCost+std::max(2*hysteresis,.5f*std::min(ideal.w,ideal.h))&&placement.usable(sticky))
            target=sticky;
    }
    const float targetOx=target->x-ideal.x,targetOy=target->y-ideal.y;
    motion.avoiding=std::hypot(targetOx,targetOy)>1.f;
    if(rdt>0.f){
        const float a=1.f-std::exp(-rdt/.045f);
        const float ox=std::lerp(motion.avoidOx,targetOx,a),oy=std::lerp(motion.avoidOy,targetOy,a);
        const Box interp=offset(ox,oy);
        if(placement.usable(interp)){
            motion.avoidOx=ox;motion.avoidOy=oy;
            return interp;
        }
    }
    motion.avoidOx=targetOx;motion.avoidOy=targetOy;
    return target;
}
}
