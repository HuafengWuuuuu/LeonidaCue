#pragma once
#include "game_offsets.hpp"
#include "voice_probe.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>

namespace lc::level {
using voice::B;
using voice::H;
using voice::P;
using voice::U;

constexpr U hashName(const char* s){
    U h=0;
    for(;*s;s++){h=(h+U(*s))*1025;h^=h>>6;}
    h*=9;return (h^(h>>11))*32769;
}
// Keep fixed bus names out of the mixer callback, including in non-inlined builds.
consteval U hash(const char* s){return hashName(s);}
template<class T> inline T at(P ptr,U offset){
    T x;std::memcpy(&x,(const void*)(ptr+offset),sizeof x);return x;
}

// One scratch block for the current mixer iteration.
// No game pointers are dereferenced after the callback that validated them.
namespace spatialGate {
enum Reason : U { Direct=0, Missing=1, SharedDsp=2, SharedPos=3, Front=4,
                  Unsupported=5, Busy=6, OtherPath=7, Timeout=8 };
struct Reading {
    P mixer{},source{};
    U tick{},reason=Missing,readers{};
    float power=-1,room=-1;
    bool shared{},cleared{};
};
struct Sum {
    alignas(32) float planes[16][256]{};
    U mask{};
    void clear(){
        for(U pending=mask;pending;pending&=pending-1)
            std::fill_n(planes[std::countr_zero(pending)],256,0.f);
        mask=0;
    }
    bool send(const float* x,U n,const float* cur,const float* prev){
        if(!x||!cur||!prev||!n||n>16)return false;
        for(U i=0;i<n;i++){
            float a=prev[i],b=cur[i];
            if(!std::isfinite(a)||!std::isfinite(b))return false;
            if(std::max(a,b)<=1e-5f)continue;
            mask|=1u<<i;
            float step=(b-a)/256.f;
            for(U j=0;j<256;j++)planes[i][j]+=x[j]*(a+step*float(j+1));
        }
        return true;
    }
    float power()const{
        double best=0;
        for(U pending=mask;pending;pending&=pending-1){
            U i=std::countr_zero(pending);
            double v=0;
            for(float x:planes[i])v+=double(x)*x;
            if(!std::isfinite(v))return -1;
            best=std::max(best,v/256);
        }
        float p=float(best);
        return std::isfinite(p)?p:-1;
    }
};
struct Block {
    Sum sum;
    Reading r{};
    P pos{},dest{};
    void reset(P m,U t){
        sum.clear();r={m,0,t,Direct};pos=dest=0;
    }
    void reject(U why){if(!r.reason)r.reason=why;}
    void link(P dsp,P target,bool valid,bool shared=false){
        if(!valid)reject(SharedDsp);
        r.shared=shared;
        if(pos)reject(SharedPos);
        r.source=dsp;pos=target;
    }
    void receive(P from,P to,const float* x,U n,const float* cur,const float* prev,bool cleared=false){
        if(!pos||from!=pos||(dest&&dest!=to)){reject(SharedPos);return;}
        dest=to;
        if(!r.reason&&!cleared&&!sum.send(x,n,cur,prev))reject(Unsupported);
        r.cleared=cleared&&(!r.readers||r.cleared);
        ++r.readers;
    }
    Reading finish(){
        if(!r.readers||!pos||!r.source)reject(Missing);
        if(!r.reason){
            r.power=sum.power();
            if(r.power<0)reject(Unsupported);
        }
        sum.clear();
        return r;
    }
};
struct Slot {std::atomic_flag busy{};Reading value{};};
struct Meter {
    Slot done[32]{};
    Block block{};
    std::atomic_flag writing{};
    std::atomic<bool> collision{};
    std::atomic<P> active{};
    std::atomic<U> stamp{};
    // Never wait in an audio callback. Discard a contended iteration.
    bool enter(){
        if(!writing.test_and_set(std::memory_order_acquire))return true;
        collision.store(true,std::memory_order_release);return false;
    }
    void leave(){writing.clear(std::memory_order_release);}
    void advance(P m,U tick){
        if(!active.load(std::memory_order_acquire)||
           (active.load(std::memory_order_relaxed)==m&&stamp.load(std::memory_order_relaxed)==tick))return;
        if(!enter())return;
        auto& r=block.r;
        if(active.load()&&(r.mixer!=m||r.tick!=tick)){
            if(collision.exchange(false)||r.mixer!=m||tick-r.tick!=1)block.reject(Busy);
            auto v=block.finish();
            auto& s=done[v.tick%32];
            if(!s.busy.test_and_set(std::memory_order_acquire)){
                s.value=v;s.busy.clear(std::memory_order_release);
            }
            active.store(0,std::memory_order_release);
        }
        leave();
    }
    bool begin(P m,U tick){
        if(!enter())return false;
        if(!active.load()){
            block.reset(m,tick);
            stamp.store(tick,std::memory_order_relaxed);
            active.store(m,std::memory_order_release);
        }
        bool ok=block.r.mixer==m&&block.r.tick==tick;
        if(!ok)block.reject(Busy);
        leave();return ok;
    }
    template<class Fn> void update(P m,U t,Fn fn){
        if(active.load(std::memory_order_acquire)!=m||!enter())return;
        if(block.r.mixer==m&&block.r.tick==t)fn(block);
        leave();
    }
    bool read(P m,U t,Reading& out){
        auto& s=done[t%32];
        if(s.busy.test_and_set(std::memory_order_acquire))return false;
        bool ok=s.value.mixer==m&&s.value.tick==t;
        if(ok)out=s.value;
        s.busy.clear(std::memory_order_release);return ok;
    }
};
inline Meter meter;
// A single send count is necessary but insufficient. The corresponding
// callback, mono selector and node binding are checked separately.
inline bool activeMono(P b){
    return at<U>(b,game_offsets::bus::contributors)>0&&at<U>(b,game_offsets::bus::channels)==1&&at<B>(b,game_offsets::bus::source_selector)==1&&
        !at<B>(b,game_offsets::bus::flag_80a)&&!at<B>(b,game_offsets::bus::flag_807)&&at<U>(b,game_offsets::bus::mode)==1;
}
inline U checkPos(P base,P table,U count,P up){
    if(!activeMono(up)||at<U>(up,game_offsets::bus::contributors)!=1)return SharedPos;
    U links=at<U>(up,game_offsets::bus::input_count);
    if(!links)return Direct;
    if(links!=1)return SharedPos;
    U id=at<H>(up,game_offsets::bus::input_edges);
    if(id>=4096)return Unsupported;
    P edge=base+game_offsets::mixer::edges+game_offsets::edge::stride*id;
    U src=at<H>(edge,game_offsets::edge::source);
    if(src>=count||at<B>(edge,game_offsets::edge::destination)!=at<U>(up,game_offsets::bus::index))return Unsupported;
    P fe=table+P(src)*game_offsets::bus::stride;
    if(at<U>(fe,game_offsets::bus::index)!=src||at<U>(fe,game_offsets::bus::name_hash)!=hash("scannerfe"))return SharedPos;
    if(at<B>(fe,game_offsets::bus::source_selector)!=1||at<B>(fe,game_offsets::bus::flag_80a)!=1||at<U>(fe,game_offsets::bus::contributors)!=0)return Front;
    return Direct;
}
} // namespace spatialGate
} // namespace lc::level
