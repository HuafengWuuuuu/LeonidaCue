#pragma once
#include "game_offsets.hpp"
#include "live_hook.hpp"
#include "lifecycle_gate.hpp"

// Observe the game's own world position result. Never invoke a getter from
// the subtitle tick or retain a reference to the caller's output buffer.
namespace lc::receiver {
constexpr U getter=game_offsets::receiver::getter, table=game_offsets::receiver::vtable;
struct Key {
    P object{},station{},transform{},a{},b{};
    U state{};
    bool operator==(const Key&)const=default;
};
struct Sample {
    Key key;
    P ms{};
    float xyz[3]{};
};
struct Cell {
    std::atomic_flag busy{};
    P generation{};
    std::array<Sample,2> values{};
};
inline DecoupledGate gate;
inline std::array<Cell,256> cache;
inline Cell& cell(P r){return cache[((r>>4)^(r>>12)^(r>>20))&255];}
inline void publish(const Sample& sample,const DecoupledGate::Lease& lease){
    auto& c=cell(sample.key.object);
    if(c.busy.test_and_set(std::memory_order_acquire))return;
    if(lease.current()){
        if(c.generation!=lease.generation()){
            c.generation=lease.generation();
            c.values={};
        }
        auto& a=c.values[0];
        auto& b=c.values[1];
        // Keep one identity per object. A station change replaces the
        // old identity even if the other way in this cell is available.
        auto* entry=a.ms<=b.ms?&a:&b;
        for(auto& existing:c.values){
            if(existing.key.object==sample.key.object){
                entry=&existing;
                break;
            }
        }
        if(entry->ms<=sample.ms)*entry=sample;
    }
    c.busy.clear(std::memory_order_release);
}
enum Code : U {
    Direct, Native, NoGetter, ConstantZero, NoPosition, Changed, Unknown, NoPlayer,
    Pending, Expired, ReadLimit, NoStation, NoSound, Multiple, NoSignal
};
inline Code lookup(const Key& key,P now,Sample& out){
    auto& c=cell(key.object);
    const auto generation=gate.current();
    if(!(generation&1))return Pending;
    if(c.busy.test_and_set(std::memory_order_acquire))return Pending;
    bool found=false;
    if(c.generation==generation){
        for(const auto& sample:c.values){
            if(sample.ms&&sample.key==key){
                out=sample;
                found=true;
                break;
            }
        }
    }
    c.busy.clear(std::memory_order_release);
    if(!found||gate.current()!=generation)return Pending;
    if(out.ms>now||now-out.ms>150)return Expired;
    return Native;
}
using Getter=P(*)(P,P);
inline live_hooks::Hook<Getter> hook;
#ifdef LC_TEST
inline auto& original=hook.original; // Test fixture installs a synthetic getter.
#endif
inline bool identity(P object,P vt,Key& k) noexcept {
    __try {
        if(*(volatile P*)object!=vt)return false;
        k={object,*(volatile P*)(object+game_offsets::receiver::station),*(volatile P*)(object+game_offsets::receiver::transform),
           *(volatile P*)(object+game_offsets::receiver::sound_a),*(volatile P*)(object+game_offsets::receiver::sound_b),*(volatile U*)(object+game_offsets::receiver::state)};
        return k.station&&k.transform&&k.state&&k.state!=4;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline P forward(P object,P output,DecoupledGate::Lease& lease){
    P result;
    __try{result=hook.original.load(std::memory_order_acquire)(object,output);}
    __finally{if(AbnormalTermination())lease.release();}
    return result;
}
inline bool copyPosition(P output,Sample& sample) noexcept{
    __try{
        std::memcpy(sample.xyz,(void*)output,sizeof sample.xyz);
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline P observe(P object,P output){
    auto lease=gate.enter();
    P vt=lease.payload();
    Sample sample{};
    bool track=vt&&identity(object,vt,sample.key);
    P result=forward(object,output,lease);
    Key after{};
    if(track&&lease.current()&&result==output&&output&&identity(object,vt,after)&&after==sample.key&&
       copyPosition(output,sample)){
        sample.ms=us()/1000;
        publish(sample,lease);
    }
    return result;
}
// Installed once, only after observing an active transformed receiver.
// The existing audio meter owns MinHook initialization and pins this module.
inline U start(P base){
    constexpr B expected[]={0x56,0x48,0x83,0xec,0x30,0xc5,0xf8,0x28,0x81,0xf0,3,0,0,0x48,0x89,0xd6,
        0xc5,0xf8,0x29,2,0x48,0x8b,0x81,0x10,4,0,0,0x48,0x85,0xc0,0x74,0x14,
        0x48,0x89,0xc1,0x48,0x89,0xf2,0xe8,0x35,0,0,0};
    void* target=(void*)(base+getter);
    B actual[sizeof expected]{};
    P slot{};
    if(!ReadProcessMemory(GetCurrentProcess(),(void*)(base+table+game_offsets::receiver::vtable_position),&slot,sizeof slot,nullptr)||slot!=P(target)||
       !ReadProcessMemory(GetCurrentProcess(),target,actual,sizeof actual,nullptr)||
       std::memcmp(actual,expected,sizeof actual))return 2;
    if(hook.observer.address){
        if(!hook.observer.resume(target))return 1;
    }else{
        if(!hook.create(target,&observe))return 3;
        if(!hook.observer.resume(target))return 4;
    }
    if(!gate.restart(base+table)){hook.observer.stop();return 1;}
    return 0;
}
inline void stop(){
    gate.close();
    hook.observer.stop();
    gate.drain();
}
} // namespace lc::receiver
