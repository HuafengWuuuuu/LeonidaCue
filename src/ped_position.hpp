#pragma once
#include "game_offsets.hpp"
#include <intrin.h>
#include <span>
#include "spatial.hpp"
#include "live_hook.hpp"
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
using Mixer=P(*)(P,P,P,P);
inline live_hooks::Hook<Mixer> hook;
constexpr U target=game_offsets::ped::position_hook, caller=game_offsets::ped::position_return;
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
        P owner=get<P>(ctx,game_offsets::ped::context_owner); // [rbp+aa8], ctx = rbp+3d0
        if(!owner||!work||get<P>(owner,game_offsets::ped::owner_work)!=work)return false;
        j=get<H>(owner,game_offsets::ped::owner_node);
        if(j>=slots.size()||slots[j].wantedGeneration.load(std::memory_order_acquire)!=generation)
            return false;
        out.token=slots[j].wanted.load(std::memory_order_acquire);
        if(!out.token)return false;
        P table=base+game_offsets::audio::node_pool;
        P first=get<P>(table,game_offsets::audio::pool_base);
        U count=get<U>(table,game_offsets::audio::pool_count),stride=get<U>(table,game_offsets::audio::pool_stride);
        if(!first||j>=count||count>2048||stride<512||stride>65536)return false;
        P n=first+P(j)*stride;
        if(get<P>(n,game_offsets::node::vptr)!=base+game_offsets::node::source_vtable)return false;
        auto& k=out.identity;
        k={n,get<P>(n,game_offsets::node::decoder),get<P>(n,game_offsets::node::clip),get<U>(n,game_offsets::node::bank),get<H>(n,game_offsets::node::control)};
        spatial::Point p{get<float>(ctx,game_offsets::ped::context_x),get<float>(ctx,game_offsets::ped::context_y),get<float>(ctx,game_offsets::ped::context_z)};
        if(!k.decoder||!k.clip||k.control!=get<H>(owner,game_offsets::ped::owner_control)||
           !p.valid()||(!p.x&&!p.y&&!p.z)||get<H>(owner,game_offsets::ped::owner_node)!=j||
           get<P>(n,game_offsets::node::decoder)!=k.decoder||get<P>(n,game_offsets::node::clip)!=k.clip||
           get<U>(n,game_offsets::node::bank)!=k.bankOrd||get<H>(n,game_offsets::node::control)!=k.control)return false;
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
    return hook.forward()(mixer,ctx,work,fourth);
}
inline U start(P base,const vise_host_api_v1* api=nullptr){
    auto matches=[&](U off,std::initializer_list<B> bytesExpected,std::span<B> result={}){
        B bytes[32];
        if(result.empty())result=bytes;
        return bytesExpected.size()<=result.size()&&
            ReadProcessMemory(GetCurrentProcess(),(void*)(base+off),result.data(),bytesExpected.size(),nullptr)&&
            !std::memcmp(result.data(),bytesExpected.begin(),bytesExpected.size());
    };
    B expected[19]{};
    if(!matches(target,{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x98,4,0,0},expected)||
       !matches(game_offsets::ped::position_owner_check,{0x48,0x89,0x9d,0xa8,0x0a,0,0})||
       !matches(game_offsets::ped::position_context_check,{0x4c,0x8d,0xb5,0xd0,3,0,0,0xc5,0xf8,0x57,0xc0,0x4c,0x8b,0x8d,0xa8,0x0a,0,0})||
       !matches(game_offsets::ped::position_call_check,{0x4d,0x8b,0x84,0x24,0,1,0,0,0x48,0x8b,0x0d,0x21,0xed,0x9c,8,
                            0x48,0x83,0xec,0x20,0x4c,0x89,0xf2,0xe8,0x75,0xbb,0x92,3}))return 2;
    const auto status=live_hooks::positionStartStatus(hook.start((void*)(base+target),target,&observe,expected,api));
    if(status)return status;
    image.store(base,std::memory_order_release);
    if(!gate.restart(base)){image=0;hook.stop();return 1;}
    return 0;
}
inline void stop(bool detachHost=true){
    gate.close();
    hook.stop(detachHost);
    gate.drain();
    image.store(0,std::memory_order_release);
}
} // namespace lc::pedpos
