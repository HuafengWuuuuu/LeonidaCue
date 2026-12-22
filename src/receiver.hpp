#pragma once
#include "observer.hpp"

// Observe the game's own world position result. Never invoke a getter from
// the subtitle tick or retain a reference to the caller's output buffer.
namespace lc::receiver {
constexpr U getter=0x4ea6040, table=0x61d96f0;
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
    Sample value{};
};
inline std::array<Cell,256> cache;
inline Cell& cell(P r){return cache[((r>>4)^(r>>12)^(r>>20))&255];}
inline void publish(const Sample& sample){
    auto& c=cell(sample.key.object);
    if(c.busy.test_and_set(std::memory_order_acquire))return;
    if(c.value.ms<=sample.ms)c.value=sample;
    c.busy.clear(std::memory_order_release);
}
enum Code : U {
    Direct, Native, NoGetter, ConstantZero, NoPosition, Changed, Unknown, NoPlayer,
    Pending, Expired, ReadLimit, NoStation, NoSound, Multiple, NoSignal
};
inline Code lookup(const Key& key,P now,Sample& out){
    auto& c=cell(key.object);
    if(c.busy.test_and_set(std::memory_order_acquire))return Pending;
    out=c.value;
    c.busy.clear(std::memory_order_release);
    if(!out.ms||out.key!=key)return Pending;
    if(out.ms>now||now-out.ms>150)return Expired;
    return Native;
}
inline P (*original)(P,P);
inline RetainedObserver observer;
inline std::atomic<P> enabledTable{};
inline bool identity(P object,P vt,Key& k) noexcept {
    __try {
        if(*(volatile P*)object!=vt)return false;
        k={object,*(volatile P*)(object+0x1c0),*(volatile P*)(object+0x410),
           *(volatile P*)(object+0x338),*(volatile P*)(object+0x340),*(volatile U*)(object+0x38c)};
        return k.station&&k.transform&&k.state&&k.state!=4;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline P observe(P object,P output){
    P vt=enabledTable.load(std::memory_order_acquire);
    Sample sample{};
    bool track=vt&&identity(object,vt,sample.key);
    P result=original(object,output);
    Key after{};
    if(track&&result==output&&output&&identity(object,vt,after)&&after==sample.key){
        std::memcpy(sample.xyz,(void*)output,sizeof sample.xyz);
        sample.ms=us()/1000;
        publish(sample);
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
    if(!ReadProcessMemory(GetCurrentProcess(),(void*)(base+table+0x40),&slot,sizeof slot,nullptr)||slot!=P(target)||
       !ReadProcessMemory(GetCurrentProcess(),target,actual,sizeof actual,nullptr)||
       std::memcmp(actual,expected,sizeof actual))return 2;
    if(observer.address){
        if(!observer.resume(target))return 1;
    }else{
        if(MH_CreateHook(target,(void*)&observe,(void**)&original)!=MH_OK)return 3;
        if(MH_EnableHook(target)!=MH_OK){MH_RemoveHook(target);return 4;}
        observer.address=target;
    }
    enabledTable.store(base+table,std::memory_order_release);
    return 0;
}
inline void stop(){
    enabledTable.store(0,std::memory_order_release);
    observer.stop();
}
} // namespace lc::receiver
