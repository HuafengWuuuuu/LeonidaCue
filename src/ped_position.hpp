#pragma once
#include <intrin.h>
#include "spatial.hpp"
#include "observer.hpp"
#include "lifecycle_gate.hpp"

// The spatial mixer already selected the parameter block (possibly inherited)
// and adjusted the point. Observe that result, never call the mixer ourselves.
namespace lc::pedpos {
struct Key {
    P node{},decoder{},clip{};
    U bankOrd{},control{};
    bool operator==(const Key&)const=default;
};
inline Key key(const Identity& id,U control){
    return {id.node,id.decoder,id.clip,U(id.bank)|(U(id.ord)<<16),control};
}
struct Sample {
    Key identity{};
    P token{},ms{};
    spatial::Point position{};
};
struct Cell {
    std::atomic<P> wanted{};
    std::atomic<P> wantedGeneration{};
    std::atomic_flag busy{};
    P generation{};
    Sample point{};
};
inline std::array<Cell,2048> slots;
inline DecoupledGate gate;
inline std::atomic<P> image{};
inline std::atomic<U> faults{};
inline RetainedObserver observer;
using Mixer=P(*)(P,P,P,P);
inline std::atomic<Mixer> original{};
constexpr U target=0x4dad4b0, caller=0x148193b;
inline void watch(U j,P token){
    if(j>=slots.size())return;
    auto& slot=slots[j];
    slot.wanted.store(token,std::memory_order_release);
    slot.wantedGeneration.store(gate.current(),std::memory_order_release);
}
inline bool sample(U j,P token,const Key& binding,P now,Sample& result){
    if(j>=slots.size()||!token)return false;
    const auto generation=gate.current();
    if(!(generation&1))return false;
    auto& slot=slots[j];
    if(slot.wantedGeneration.load(std::memory_order_acquire)!=generation||
       slot.wanted.load(std::memory_order_acquire)!=token||
       slot.busy.test_and_set(std::memory_order_acquire))return false;
    const bool current=slot.generation==generation;
    result=slot.point;
    slot.busy.clear(std::memory_order_release);
    return current&&gate.current()==generation&&result.token==token&&result.identity==binding&&result.ms&&
        result.ms<=now&&now-result.ms<=150;
}
template<class T> inline T get(P p,U offset){
    return *reinterpret_cast<volatile const T*>(p+offset);
}
// Called only for the verified direct call at 1481936. No locks held while
// inspecting game objects. The association is with the playing node, not
// with the higher level speech request (which uses +126 instead of +21c).
inline bool readPoint(P base,P ctx,P work,P generation,U& j,Sample& out,bool& fault) noexcept {
    __try {
        P owner=get<P>(ctx,0x6d8); // [rbp+aa8], ctx = rbp+3d0
        if(!owner||!work||get<P>(owner,0x100)!=work)return false;
        j=get<H>(owner,0x21c);
        if(j>=slots.size()||slots[j].wantedGeneration.load(std::memory_order_acquire)!=generation)
            return false;
        out.token=slots[j].wanted.load(std::memory_order_acquire);
        if(!out.token)return false;
        P table=base+0x9af29f8;
        P first=get<P>(table,0);
        U count=get<U>(table,8),stride=get<U>(table,12);
        if(!first||j>=count||count>2048||stride<512||stride>65536)return false;
        P n=first+P(j)*stride;
        if(get<P>(n,0)!=base+0x65f4e20)return false;
        auto& k=out.identity;
        k={n,get<P>(n,0x60),get<P>(n,0x70),get<U>(n,0x68),get<H>(n,0x34)};
        spatial::Point p{get<float>(ctx,0x10),get<float>(ctx,0x14),get<float>(ctx,0x18)};
        if(!k.decoder||!k.clip||k.control!=get<H>(owner,0x232)||
           !p.valid()||(!p.x&&!p.y&&!p.z)||get<H>(owner,0x21c)!=j||
           get<P>(n,0x60)!=k.decoder||get<P>(n,0x70)!=k.clip||
           get<U>(n,0x68)!=k.bankOrd||get<H>(n,0x34)!=k.control)return false;
        out.position=p;
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){fault=true;return false;}
}
inline void capture(P base,P ctx,P work,const DecoupledGate::Lease& lease){
    Sample point{};
    U j{};
    bool fault=false;
    if(!readPoint(base,ctx,work,lease.generation(),j,point,fault)){
        if(fault&&lease.current()){++faults;image=0;}
        return;
    }
    point.ms=us()/1000;
    auto& slot=slots[j];
    if(slot.busy.test_and_set(std::memory_order_acquire))return;
    if(lease.current()&&slot.wantedGeneration.load(std::memory_order_acquire)==lease.generation()&&
       slot.wanted.load(std::memory_order_relaxed)==point.token&&
       (slot.generation!=lease.generation()||slot.point.ms<=point.ms)){
        slot.generation=lease.generation();
        slot.point=point;
    }
    slot.busy.clear(std::memory_order_release);
}
__declspec(noinline) inline P observe(P mixer,P ctx,P work,P fourth){
    {
        auto lease=gate.enter();
        P base=lease.payload();
        if(base&&P(_ReturnAddress())==base+caller&&image.load(std::memory_order_relaxed)==base)
            capture(base,ctx,work,lease);
    }
    return original.load(std::memory_order_acquire)(mixer,ctx,work,fourth);
}
// Uses the same pinned module and MinHook lifetime as the level observer.
inline U start(P base){
    auto matches=[&](U off,std::initializer_list<B> expected){
        B bytes[32]{};
        return expected.size()<=sizeof bytes&&
            ReadProcessMemory(GetCurrentProcess(),(void*)(base+off),bytes,expected.size(),nullptr)&&
            !std::memcmp(bytes,expected.begin(),expected.size());
    };
    if(!matches(target,{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x98,4,0,0})||
       !matches(0x147eb9b,{0x48,0x89,0x9d,0xa8,0x0a,0,0})||
       !matches(0x14818a4,{0x4c,0x8d,0xb5,0xd0,3,0,0,0xc5,0xf8,0x57,0xc0,0x4c,0x8b,0x8d,0xa8,0x0a,0,0})||
       !matches(0x1481920,{0x4d,0x8b,0x84,0x24,0,1,0,0,0x48,0x8b,0x0d,0x21,0xed,0x9c,8,
                            0x48,0x83,0xec,0x20,0x4c,0x89,0xf2,0xe8,0x75,0xbb,0x92,3}))return 2;
    void* fn=(void*)(base+target);
    if(observer.address){
        if(!observer.resume(fn))return 1;
    }else{
        void* trampoline{};
        if(MH_CreateHook(fn,(void*)&observe,&trampoline)!=MH_OK)return 3;
        original.store(reinterpret_cast<Mixer>(trampoline),std::memory_order_release);
        observer.address=fn;
        observer.stopped=true;
        if(!observer.resume(fn))return 4;
    }
    image.store(base,std::memory_order_release);
    if(!gate.restart(base)){image=0;observer.stop();return 1;}
    return 0;
}
inline void stop(){
    gate.close();
    observer.stop();
    gate.drain();
    image.store(0,std::memory_order_release);
}
} // namespace lc::pedpos
