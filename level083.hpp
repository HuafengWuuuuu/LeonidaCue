#pragma once
#include "third_party/minhook/include/MinHook.h"

// The send callback is synchronous. Never retain samples, allocate, log,
// call natives, or wait for a lock on the mixer thread.
namespace lc::level {
constexpr int initial=-35;
struct Settings {
    int db=initial;
    bool enabled=true;
    U revision{};
    void change(int delta,bool toggle=false,bool reset=false){
        if(reset){db=initial;enabled=true;}
        if(toggle)enabled=!enabled;
        if(delta){db=std::clamp(db+delta,-90,0);enabled=true;}
        ++revision;
    }
};
constexpr U hash(const char* s){
    U h=0;
    for(;*s;s++){h=(h+U(*s))*1025;h^=h>>6;}
    h*=9;return (h^(h>>11))*32769;
}
constexpr U family(U h){
    if(h==hash("speech")||h==hash("scannerpos")||h==hash("scannerfe"))return 1;
    if(h==hash("radio"))return 2;
    constexpr U speech[]={0x8b645b27,0x3d313ec2,0x95906f73,0x7fce43ef,0x789db58e,0x61ee8830,0xda69f925,0xccb35db8};
    constexpr U radio[]={0xb20acf4e,0x9ba8a28a,0x8d9e0675,0x723f983,0xf90e5d58,0x74af9d5,0xf9155d6a,0x31f94f31};
    for(U i=0;i<8;i++){if(h==speech[i])return 1;if(h==radio[i])return 2;}
    return 0;
}
template<class T> inline T at(P ptr,U offset){
    T x;std::memcpy(&x,(const void*)(ptr+offset),sizeof x);return x;
}
// Maximum lane mean square, not a sum across different or parallel routes.
// 4dce080 signed cutoff and 4dce3f1 inclusive ramp. -1 means unknown.
inline float energy(const float* x,U n,P bus,const float* cur,const float* prev){
    if(!x||!cur||!prev||!n||n>16||at<U>(bus,0x7d0)<n||at<U>(bus,0x7d0)>16||
       at<U>(bus,0x7f8)!=1||at<B>(bus,0x807)||at<B>(bus,0x802)||at<int>(bus,0x7e4)<0)return -1;
    U active=0;
    bool ramp=false;
    for(U i=0;i<n;i++){
        if(!std::isfinite(cur[i])||!std::isfinite(prev[i]))return -1;
        if(std::max(cur[i],prev[i])<=1e-5f)continue;
        if(!at<P>(bus,0x670+8*i))return -1;
        active|=1u<<i;
        ramp|=cur[i]!=prev[i];
    }
    if(!active)return 0;
    double e0=0,e1=0,e2=0;
    for(U i=0;i<256;i++){
        double e=double(x[i])*x[i];
        e0+=e;
        if(ramp){double t=(i+1)/256.;e1+=e*t;e2+=e*t*t;}
    }
    if(!std::isfinite(e0))return -1;
    double best=0;
    for(U i=0;i<n;i++)if(active&(1u<<i)){
        double p=prev[i],d=double(cur[i])-p;
        best=std::max(best,p*p*e0+2*p*d*e1+d*d*e2);
    }
    float value=float(best/256);
    return std::isfinite(value)?value:-1;
}
struct Batch {
    float power=-1;
    U count{},unknown{},bus{};
    P last{};
    void add(float value,U target,P now){
        if(value<0||!std::isfinite(value)){++unknown;return;}
        last=now;
        if(value>power){power=value;bus=target;}
        ++count;
    }
};
struct Binding {
    P node{},decoder{},clip{};
    U bankOrd{},family{};
    bool operator==(const Binding&)const=default;
};
inline Binding identify(const Frame& f,U kind){
    return {f.id.node,f.id.decoder,f.id.clip,U(f.id.bank)|(U(f.id.ord)<<16),kind<2?1u:2u};
}
struct alignas(64) Watch {
    std::atomic_flag busy{};
    std::atomic<P> until{};
    Binding id{};
    P token{};
    Batch batch{};
    Batch pull(Binding wanted,P serial,P now){
        if(busy.test_and_set(std::memory_order_acquire))return {};
        Batch result;
        if(id==wanted&&serial==token&&batch.last<=now+20&&batch.last+100>=now)result=batch;
        id=wanted;token=serial;batch={};
        until.store(now+100,std::memory_order_relaxed);
        busy.clear(std::memory_order_release);
        return result;
    }
};
inline Watch watches[2048];
inline std::atomic<U> faults{},skipped{};
inline std::atomic<bool> running{};
inline P image{};
using SendFn=void(*)(P,U,const float*,P,const float*,const float*);
inline SendFn original{};
inline void* entry{};
inline void observe(Watch& w,U index,P input,U n,const float* samples,P bus,
                    const float* current,const float* previous,P now){
    Binding id=w.id;
    if(!id.node||w.until.load(std::memory_order_relaxed)<now)return;
    U target=at<U>(bus,0x810);
    if(family(target)!=id.family)return;
    const P pool=image+0x9af29f8;
    U lane=at<H>(input,0x5fa);
    U buf=at<U>(input,0x5f4);
    if(index>=at<U>(pool,8)||at<P>(pool,0)+P(index)*at<U>(pool,12)!=id.node||
       lane>=4||buf>=0xffff||at<H>(id.node,8+2*lane)!=buf||
       at<P>(id.node,0)!=image+0x65f4e20||at<P>(id.node,0x60)!=id.decoder||
       at<P>(id.node,0x70)!=id.clip||at<U>(id.node,0x68)!=id.bankOrd)return;
    // Here the native 4dccc25 gate is about to run. Unlike later polling,
    // null input or a closed bus proves zero contribution for this send.
    float value=(!samples||at<B>(bus,0x802))?0:energy(samples,n,bus,current,previous);
    if(at<P>(id.node,0x60)==id.decoder&&at<P>(id.node,0x70)==id.clip&&
       at<U>(id.node,0x68)==id.bankOrd&&at<H>(input,0x5f8)==index)
        w.batch.add(value,target,now);
}
inline void meter(P input,U n,const float* samples,P bus,const float* current,const float* previous){
    Watch* volatile acquired=nullptr;
    __try{
        U index=at<H>(input,0x5f8);
        if(index>=2048)return;
        Watch& w=watches[index];
        P until=w.until.load(std::memory_order_relaxed);
        if(!until)return;
        P now=us()/1000;
        if(now>until)return;
        if(w.busy.test_and_set(std::memory_order_acquire)){++skipped;return;}
        acquired=&w;
        observe(w,index,input,n,samples,bus,current,previous,now);
    }__except(EXCEPTION_EXECUTE_HANDLER){
        ++faults;running=false;
    }
    if(acquired)acquired->busy.clear(std::memory_order_release);
}
inline void onSend(P input,U n,const float* samples,P bus,const float* current,const float* previous){
    if(running.load(std::memory_order_relaxed))meter(input,n,samples,bus,current,previous);
    original(input,n,samples,bus,current,previous);
}
inline bool signatures(P base){
    auto matches=[&](U offset,std::initializer_list<B> expected){
        B bytes[16];SIZE_T size{};
        return ReadProcessMemory(GetCurrentProcess(),(void*)(base+offset),bytes,expected.size(),&size)
            &&size==expected.size()&&!memcmp(bytes,expected.begin(),size);
    };
    return matches(0x4dccc10,{0x55,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x53,0x48,0x83,0xec,0x58})
        &&matches(0x4dcca0d,{0xe8,0xfe,1,0,0,0xc5,0xfc,0x10,6})
        &&matches(0x4dcccc4,{0x80,0xbf,7,8,0,0,0,0x75,0x6d,0x83,0xbf,0xf8,7,0,0,1})
        &&matches(0x4dce080,{0xc4,0x81,0x7a,0x10,0x0c,0xb1,0xc4,0x81,0x7a,0x10,4,0xb0});
}
inline U start(P base){
    if(!signatures(base))return 1;
    if(entry)return 2;
    HMODULE pinned{};
    // Keep code and the original trampoline alive even if shutdown races an audio callback.
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
         reinterpret_cast<LPCWSTR>(&onSend),&pinned))return 3;
    if(MH_Initialize()!=MH_OK)return 4;
    image=base;
    void* addr=(void*)(base+0x4dccc10);
    if(MH_CreateHook(addr,(void*)&onSend,(void**)&original)!=MH_OK){MH_Uninitialize();return 5;}
    if(MH_EnableHook(addr)!=MH_OK){MH_Uninitialize();return 6;}
    entry=addr;running=true;return 0;
}
inline void stop(){
    running=false;
    if(entry)MH_DisableHook(entry);
}
struct Decision {
    P token{},began{},last{},low{};
    U revision{};
    bool visible{},known{};
    float db=-120;
    bool allow(P serial,P now,const Batch& batch,const Settings& s,bool requireSend=false){
        bool fresh=token!=serial;
        if(fresh){*this={};token=serial;began=now;}
        bool changed=revision!=s.revision;
        revision=s.revision;
        if(!s.enabled){visible=true;known=false;last=low=0;began=now;return true;}
        if(changed&&!known){visible=false;began=now;}
        // A preloaded program cannot pass just because no send was observed.
        // Drop the latch too, so a later weak first send gets no release grace.
        if(requireSend&&(!known||now-last>120)){
            visible=known=false;low=0;
        }
        if(!batch.count||batch.power<0||!std::isfinite(batch.power)||
           (batch.unknown&&batch.power<std::pow(10.f,s.db/10.f))){
            low=0;
            if(!requireSend&&!known&&now-began>=100)visible=true;
            return visible;
        }
        if(now-last>120)low=0;
        last=batch.last?std::min(batch.last,now):now;known=true;
        db=10.f*std::log10(std::max(1e-12f,batch.power));
        if(db>=s.db){visible=true;low=0;}
        else if(changed||!visible){visible=false;low=0;}
        else if(db<s.db-3){
            if(!low)low=now;
            if(now-low>=350)visible=false;
        }else low=0;
        return visible;
    }
};
} // namespace lc::level
