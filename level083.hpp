#pragma once
#include "third_party/minhook/include/MinHook.h"

// The send callback is synchronous. Never retain samples, allocate, log,
// call natives, or wait for a lock on the mixer thread.
namespace lc::level {
constexpr int initial=-35;
constexpr P releaseMs=1000;
struct Settings {
    int db=initial;
    bool enabled=true;
    U revision{};
    float distanceDb{};
    float effective()const{return std::min(0.f,float(db)+distanceDb);}
    void change(int delta,bool toggle=false,bool reset=false,int defaultDb=initial){
        if(reset){db=defaultDb;enabled=true;}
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
// A downstream peak and its own upstream observation must belong to
// the same mixer iteration. These peak pairs remain diagnostic only.
struct PathPeak {
    float out=-1,in=-1;
    U tick{},bus{};
    P at{};
    void consider(float x,float y,U t,U h,P stamp){
        if(x>=0&&y>out){in=x;out=y;tick=t;bus=h;at=stamp;}
    }
};
#include "scanner0820.hpp"
struct Batch {
    float power=-1;
    U count{},unknown{},bus{};
    P last{};
    U progress{},target{};
    float scannerIn=-1,scannerOut=-1,scannerPos=-1;
    bool viaDynamic{};
    U scannerBus{};
    P peakAt{};
    PathPeak spatial,room,front,filtered,sharedLow;
    PathPeak weakReturn;
    float background=-1;
    U spatialFallback{},spatialWait{},spatialCount{},spatialReaders{};
    void resolve(const spatialGate::Reading& r,P dsp,float raw,U target,P now,float limit,float tail=-1){
        U why=r.reason;
        if(!why&&r.source!=dsp)why=spatialGate::SharedDsp;
        if(!why&&r.room>=limit)why=spatialGate::OtherPath;
        if(!why&&(!(r.power>=0)||!std::isfinite(r.power)))why=spatialGate::Unsupported;
        if(why){
            spatialFallback|=1u<<why;
            // A quiet spatial return can veto an ambiguous upstream send.
            // Never boost it with a shared receiver or suppress a separate FE/Speech send.
            if((why==spatialGate::SharedPos||why==spatialGate::OtherPath||
                why==spatialGate::SharedDsp)&&tail>=0&&tail<limit){
                weakReturn.consider(raw,tail,r.tick,target,now);
                raw=std::min(raw,tail);
            }
            add(raw,target,now);return;
        }
        if(r.shared){
            // Only a veto on the entire quiet destination. A loud shared bus
            // never supplies positive evidence for a particular voice.
            if(r.power<limit){
                sharedLow.consider(raw,r.power,r.tick,target,now);
                add(std::min(raw,r.power),target,now);
            }else{
                spatialFallback|=1u<<spatialGate::SharedDsp;
                add(raw,target,now);
            }
            return;
        }
        ++spatialCount;
        if(r.power>filtered.out)spatialReaders=r.readers;
        filtered.consider(raw,r.power,r.tick,target,now);
        // A shared return can only reduce, never raise, the independent gate.
        add(std::min(raw,r.power),target,now);
    }
    void add(float value,U target,P now){
        if(value<0||!std::isfinite(value)){++unknown;return;}
        last=std::max(last,now);
        if(value>power){power=value;bus=target;peakAt=now;}
        ++count;
    }
};
struct Binding {
    P node{},decoder{},clip{};
    U bankOrd{},family{};
    bool police{};
    bool receiverOnly()const{return family==2;}
    bool operator==(const Binding&)const=default;
};
inline Binding identify(const Frame& f,U kind){
    return {f.id.node,f.id.decoder,f.id.clip,U(f.id.bank)|(U(f.id.ord)<<16),kind<2?1u:2u,kind==0};
}
// Each RadioDjSc_i feeds Radio_S_i and then Radio_M_i. A type-3
// selector takes one of these buses into a receiver. Validate the same
// mix tick, lane and mixer. Both broadcast types use receiver volume only.
// Never assign a shared bus reading to an individual voice.
inline constexpr U monoRadio[]={0xbb7d3103,0x3b69b0ea,0x30751b01,0x62ceffb4,0xf4162244,0x511ddc42,0xe37700f6,0x15bde583};
constexpr int radioLane(U h,bool upstream=false){
    constexpr U dj[]={0xb20acf4e,0x9ba8a28a,0x8d9e0675,0x723f983,0xf90e5d58,0x74af9d5,0xf9155d6a,0x31f94f31};
    constexpr U stereo[]={0x600cb520,0xb130d76b,0xc3f6fcf7,0x44ea7edc,0x0711032a,0x184ca5a1,0x6a8f4a25,0xebe4ccce};
    for(int i=0;i<8;++i)if(upstream?(h==monoRadio[i]||h==stereo[i]):h==dj[i])return i;
    return -1;
}
struct ReturnPower {
    std::atomic<P> stamp{},data{};
    void publish(U tick,P mixer,float power){
        if(!(power>=0)||!std::isfinite(power))return;
        P old=data.load(std::memory_order_relaxed);
        if(U(old>>32)==tick&&stamp.load(std::memory_order_relaxed)==mixer&&
           std::bit_cast<float>(U(old))>=power)return;
        stamp.store(mixer,std::memory_order_relaxed);
        data.store((P(tick)<<32)|bits(power),std::memory_order_release);
    }
    float get(U tick,P mixer)const{
        P r=data.load(std::memory_order_acquire);
        return U(r>>32)==tick&&stamp.load(std::memory_order_relaxed)==mixer?
            std::bit_cast<float>(U(r)):-1.f;
    }
};
static_assert(std::atomic<P>::is_always_lock_free);
inline ReturnPower returns[8][32], dynamicReturns[8][32];
// Use only separately identified type-0 sources sent straight to SFX Mix.
// Keep the strongest two distinct nodes so a receiver never competes with
// its own source. Never read the mixed samples or subtract unrelated peaks.
struct DirectFloor {
    std::atomic_flag busy{};
    P mixer{},node[2]{};
    U tick{};
    float p[2]{-1,-1};
    void publish(P m,U t,P src,float v){
        if(!src||!(v>0)||!std::isfinite(v)||busy.test_and_set(std::memory_order_acquire))return;
        if(m!=mixer||t!=tick){
            mixer=m;tick=t;
            node[0]=node[1]=0;p[0]=p[1]=-1;
        }
        int i=node[0]==src?0:1;
        if(v>p[i]){node[i]=src;p[i]=v;}
        if(p[1]>p[0]){std::swap(node[0],node[1]);std::swap(p[0],p[1]);}
        busy.clear(std::memory_order_release);
    }
    float other(P m,U t,P src){
        if(busy.test_and_set(std::memory_order_acquire))return -1;
        float v=m==mixer&&t==tick?p[node[0]==src?1:0]:-1;
        busy.clear(std::memory_order_release);
        return v;
    }
};
inline DirectFloor floorAt[32];
inline std::atomic<U> listenUntil{};
inline Settings withBackground(Settings limit,float other){
    if(limit.enabled&&other>0&&std::isfinite(other)){
        // Compare on the same destination bus. The receiver must be
        // within 6 dB of a direct competitor. Cap only the reference
        // at full scale, leaving stronger distance settings untouched.
        float minimum=10.f*std::log10(std::min(1.f,other))-6.f;
        limit.distanceDb+=std::max(0.f,minimum-limit.effective());
    }
    return limit;
}
// 180e110 creates 32 mono buses. Never identify them by a fixed bus
// index alone. The game can assign the very same bus to another source.
constexpr auto dynHashes=[]{
    std::array<U,32> names{};
    for(U i=0;i<32;++i){
        char name[6]={'d','y','n',char('0'+(i<10?i:i/10)),char(i<10?0:'0'+i%10),0};
        names[i]=hash(name);
    }
    return names;
}();
inline int dynSlot(U h){
    for(U i=0;i<dynHashes.size();i++)if(dynHashes[i]==h)return int(i);
    return -1;
}
struct Relay {
    std::atomic_flag busy{};
    P mixer{},bus{};
    U tick{};
    int lane=-1;
    void bind(P m,U t,P b,int v){
        if(busy.test_and_set(std::memory_order_acquire))return;
        if(mixer==m&&tick==t&&bus==b&&lane!=v)v=-1;
        mixer=m;tick=t;bus=b;lane=v;
        busy.clear(std::memory_order_release);
    }
    int resolve(P m,U t,P b){
        if(busy.test_and_set(std::memory_order_acquire))return -1;
        int v=mixer==m&&tick==t&&bus==b?lane:-1;
        busy.clear(std::memory_order_release);
        return v;
    }
};
inline Relay relays[32];
inline ReturnPower scannerPosIn[8][32],scannerPosOutput[32],scannerReverb[32];
inline ReturnPower scannerFEIn[8][32],scannerBed[32];
// A scanner return is shared. Keep independent observations for diagnostics
// only. Never substitute this measurement for the individual speech send.
inline ReturnPower scanner[8][32];
constexpr int speechLane(U h){
    constexpr U names[]={hash("spchdsp_0"),hash("spchdsp_1"),hash("spchdsp_2"),hash("spchdsp_3"),
                         hash("spchdsp_4"),hash("spchdsp_5"),hash("spchdsp_6"),hash("spchdsp_7")};
    for(int i=0;i<8;i++)if(names[i]==h)return i;
    return -1;
}
struct Pending {
    P mixer,at;
    U tick,target;
    int lane;
    float power;
    bool retried{};
    P dsp{};
};
struct alignas(64) Watch {
    std::atomic_flag busy{};
    std::atomic<P> until{};
    Binding id{};
    P token{};
    Batch batch{};
    Pending pending[24]{};
    U used{};
    bool direct(P mixer,U tick,U target,int lane,float power,P now,P dsp=0){
        if((power<0&&!id.receiverOnly())||!mixer||lane<0||lane>=8)return false;
        if(used&&pending[used-1].tick==tick&&pending[used-1].lane==lane&&pending[used-1].mixer==mixer){
            auto& last=pending[used-1];
            if(last.dsp!=dsp)return false;
            last.power=std::max(power,last.power);return true;
        }
        if(used>=24)return false;
        pending[used++]={mixer,now,tick,target,lane,power,false,dsp};return true;
    }
    Batch pull(Binding wanted,P serial,P now,int policeDb=initial){
        Batch result;
        if(busy.test_and_set(std::memory_order_acquire)){result.progress=1;return result;}
        U waiting=0;
        if(id==wanted&&serial==token){
            if(batch.last<=now+20&&batch.last+100>=now)result=batch;
            result.progress=batch.progress;
            result.target=batch.target;
            const float limit=id.police&&used?std::pow(10.f,policeDb/10.f):0;
            for(U i=0;i<used;++i){
                auto p=pending[i];
                if(p.at>now+20||p.at+100<now)continue;
                if(id.family==1){
                    if(p.dsp){
                        spatialGate::Reading r;
                        if(!spatialGate::meter.read(p.mixer,p.tick,r)){
                            if(now<p.at+25){
                                ++result.spatialWait;pending[waiting++]=p;continue;
                            }
                            r.reason=spatialGate::Timeout;
                        }
                        const U j=p.tick%32;
                        float tail=-1;
                        if(scannerPosIn[p.lane][j].get(p.tick,p.mixer)>=0&&
                           !(scannerFEIn[p.lane][j].get(p.tick,p.mixer)>0))
                            tail=scannerPosOutput[j].get(p.tick,p.mixer);
                        result.resolve(r,p.dsp,p.power,p.target,p.at,limit,tail);
                        p.dsp=0; // later diagnostic retries must not re-admit this sample
                    }
                    float down=scanner[p.lane][p.tick%32].get(p.tick,p.mixer);
                    // The scanner callback can arrive just after polling.
                    // Retry the diagnostic pair only, never the voice gate.
                    if(down<0){pending[waiting++]=p;continue;}
                    U slot=p.tick%32;
                    auto pos=scannerPosIn[p.lane][slot].get(p.tick,p.mixer);
                    auto fe=scannerFEIn[p.lane][slot].get(p.tick,p.mixer);
                    auto tail=scannerPosOutput[slot].get(p.tick,p.mixer);
                    auto bed=scannerBed[slot].get(p.tick,p.mixer);
                    // Leave a late return one poll to arrive. No substitution
                    // from a later mix tick even when the same node is reused.
                    if(!p.retried&&((pos>=0&&tail<0)||(fe>=0&&bed<0))){
                        pending[waiting]=p;pending[waiting].retried=true;++waiting;
                    }
                    result.spatial.consider(pos,tail,p.tick,p.target,p.at);
                    result.room.consider(pos,scannerReverb[slot].get(p.tick,p.mixer),p.tick,p.target,p.at);
                    result.front.consider(fe,bed,p.tick,p.target,p.at);
                    result.scannerPos=result.spatial.out;
                    if(!p.retried&&down>result.scannerOut){
                        result.scannerIn=p.power;result.scannerOut=down;result.scannerBus=p.target;
                    }
                    continue;
                }
                result.progress=7;result.target=p.target;
                float directPower=returns[p.lane][p.tick%32].get(p.tick,p.mixer);
                float indirect=dynamicReturns[p.lane][p.tick%32].get(p.tick,p.mixer);
                float downstream=std::max(directPower,indirect);
                // A pull can fall between the route callback and its return.
                // Keep only unresolved broadcast routes for the exact original
                // mixer/tick, within the age limit and the same cue binding.
                if(downstream<0){
                    pending[waiting++]=p;
                    continue;
                }
                if(downstream>result.power){
                    result.viaDynamic=indirect>directPower;
                    result.background=floorAt[p.tick%32].other(p.mixer,p.tick,id.node);
                }
                result.add(downstream,p.target,p.at);
            }
        }else result.progress=2;
        used=waiting;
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
inline void receiver(U index,P input,U n,const float* samples,P bus,const float* cur,const float* prev){
    const P pool=image+0x9af29f8;
    U stride=at<U>(pool,12);
    if(index>=at<U>(pool,8)||stride<0x244||stride>65536)return;
    P node=at<P>(pool,0)+P(index)*stride;
    if(at<P>(node,0)==image+0x65f4e20&&at<U>(bus,0x810)==hash("sfx mix")){
        P m=at<P>(image,0xa924088);
        if(!m||!samples)return;
        U t=at<U>(m,0x1548),slot=at<U>(bus,0x7d4),ch=at<H>(input,0x5fa);
        U buf=at<U>(input,0x5f4);
        if(listenUntil.load(std::memory_order_relaxed)-t>24u||ch>=4||buf>=65535||
           at<H>(node,8+2*ch)!=buf||slot>=4096||slot>=at<U>(m,0x14)||
           at<P>(m,0x18)+P(slot)*0x820!=bus)return;
        float v=energy(samples,n,bus,cur,prev);
        if(v>0&&at<U>(m,0x1548)==t&&at<H>(input,0x5f8)==index&&
           at<H>(node,8+2*ch)==buf&&at<U>(bus,0x810)==hash("sfx mix"))
            floorAt[t%32].publish(m,t,node,v);
        return;
    }
    if(at<P>(node,0)!=image+0x65f4d30||at<B>(node,0x36)!=3)return;
    if(at<U>(node,0x240)!=1||(at<B>(node,0x38)&2)||
       at<U>(input,0x5f4)>=65535||at<U>(input,0x5f4)!=at<H>(node,8)||
       !at<P>(node,0x40)||at<H>(node,0x48)!=0x3c00){
        // Never use a partial sum if another receiver of ScannerPos has
        // a composite selector or an unsupported scale.
        if(!spatialGate::meter.active.load(std::memory_order_relaxed))return;
        P m=at<P>(image,0xa924088);
        if(!m)return;
        P table=at<P>(m,0x18);
        U count=at<U>(m,0x14),slots=at<U>(node,0x240),t=at<U>(m,0x1548);
        bool unclear=!table||count>4096||slots>32;
        for(U j=0;!unclear&&j<slots;j++){
            U src=at<H>(node,0x4a+16*j);
            if(src<count&&at<U>(table+P(src)*0x820,0x810)==hash("scannerpos"))unclear=true;
        }
        if(unclear)spatialGate::meter.update(m,t,[](auto& b){b.reject(spatialGate::Unsupported);});
        return;
    }
    P mixer=at<P>(image,0xa924088);
    if(!mixer)return;
    U tick=at<U>(mixer,0x1548),count=at<U>(mixer,0x14),src=at<H>(node,0x4a);
    P table=at<P>(mixer,0x18);
    if(!table||count>4096||src>=count||at<U>(bus,0x7d4)>=count||
       table+P(at<U>(bus,0x7d4))*0x820!=bus)return;
    P up=table+P(src)*0x820;
    if(at<U>(up,0x7d4)!=src||at<B>(up,0x802)!=1)return;
    U target=at<U>(bus,0x810),origin=at<U>(up,0x810);
    const bool toMix=target==hash("sfx mix");
    const bool speech=target==hash("scannerpos")||target==hash("scannerfe");
    const bool room=target==hash("spatial_reverb")&&origin==hash("scannerpos");
    const bool bed=target==hash("bed channels")&&origin==hash("scannerfe");
    auto stable=[&]{
        return at<U>(mixer,0x1548)==tick&&at<H>(node,0x4a)==src&&at<H>(input,0x5f8)==index&&
               at<U>(bus,0x810)==target&&at<U>(up,0x810)==origin;
    };
    int lane=speech?speechLane(origin):radioLane(origin,true);
    float measured=-1;
    if(spatialGate::meter.active.load(std::memory_order_relaxed)==mixer&&
       (origin==hash("scannerpos")||speech)){
        const bool mono=at<P>(node,0x40)==1;
        const bool validDsp=spatialGate::activeMono(up)&&!at<U>(up,0x7c8);
        const bool shared=at<U>(up,0x7dc)>1;
        const bool fromPos=origin==hash("scannerpos");
        const U reason=fromPos?spatialGate::checkPos(image,table,count,up):0;
        const float e=measured=samples?energy(samples,n,bus,cur,prev):-1;
        const bool valid=mono&&stable()&&e>=0;
        spatialGate::meter.update(mixer,tick,[&](spatialGate::Block& b){
            if(!valid){b.reject(spatialGate::Unsupported);return;}
            if(speech){
                if(target==hash("scannerfe")){if(e>0)b.reject(spatialGate::Front);}
                else if(lane>=0&&n==1)b.link(up,bus,validDsp,shared);
                else b.reject(spatialGate::SharedPos);
            }else if(reason)b.reject(reason);
            else if(toMix)b.receive(up,bus,samples,n,cur,prev);
            else if(room)b.r.room=std::max(b.r.room,e);
            else if(e>0)b.reject(spatialGate::OtherPath);
        });
    }
    if(room||bed){
        float power=(!samples||at<B>(bus,0x802))?0:measured>=0?measured:energy(samples,n,bus,cur,prev);
        if(stable()&&power>=0)(room?scannerReverb:scannerBed)[tick%32].publish(tick,mixer,power);
        return;
    }
    if(!toMix&&!speech){
        // 4dcc9b1 counts sends before this callback. Require a single
        // active ordinary send, never use the intermediate level as a gate.
        int slot=dynSlot(target);
        if(slot>=0&&lane>=0&&origin==monoRadio[lane]&&at<P>(node,0x40)==1&&
           n==1&&at<U>(bus,0x7d0)==1&&at<U>(bus,0x7dc)==1&&
           samples&&cur&&prev&&std::isfinite(*cur)&&std::isfinite(*prev)&&
           std::max(*cur,*prev)>1e-5f&&!at<B>(bus,0x802)&&!at<B>(bus,0x807)&&
           at<U>(bus,0x7f8)==1&&at<int>(bus,0x7e4)>=0&&at<P>(bus,0x670)&&stable())
            relays[slot].bind(mixer,tick,bus,lane);
        return;
    }
    bool spatial=toMix&&origin==hash("scannerpos");
    bool relayed=false;
    if(toMix&&!spatial&&lane<0){
        int slot=dynSlot(origin);
        if(slot<0||at<P>(node,0x40)!=1||at<U>(up,0x7d0)!=1||at<U>(up,0x7dc)!=1)return;
        lane=relays[slot].resolve(mixer,tick,up);relayed=true;
    }
    if(lane<0&&!spatial)return;
    float power=(!samples||at<B>(bus,0x802))?0:measured>=0?measured:energy(samples,n,bus,cur,prev);
    if(!stable())return;
    if(spatial){
        scannerPosOutput[tick%32].publish(tick,mixer,power);
        return;
    }
    if(relayed&&at<U>(up,0x7dc)!=1)return;
    if(target==hash("scannerpos"))scannerPosIn[lane][tick%32].publish(tick,mixer,power);
    if(target==hash("scannerfe"))scannerFEIn[lane][tick%32].publish(tick,mixer,power);
    auto& sink=speech?scanner:(relayed?dynamicReturns:returns);
    sink[lane][tick%32].publish(tick,mixer,power);
}
inline void observe(Watch& w,U index,P input,U n,const float* samples,P bus,
                    const float* current,const float* previous,P now){
    Binding id=w.id;
    if(!id.node||w.until.load(std::memory_order_relaxed)<now)return;
    U target=at<U>(bus,0x810);
    if(w.batch.progress<3){w.batch.progress=3;w.batch.target=target;}
    if(family(target)!=id.family)return;
    if(w.batch.progress<4){w.batch.progress=4;w.batch.target=target;}
    const P pool=image+0x9af29f8;
    U lane=at<H>(input,0x5fa);
    U buf=at<U>(input,0x5f4);
    if(index>=at<U>(pool,8)||at<P>(pool,0)+P(index)*at<U>(pool,12)!=id.node||
       lane>=4||buf>=0xffff||at<H>(id.node,8+2*lane)!=buf||
       at<P>(id.node,0)!=image+0x65f4e20||at<P>(id.node,0x60)!=id.decoder||
       at<P>(id.node,0x70)!=id.clip||at<U>(id.node,0x68)!=id.bankOrd)return;
    // Here the native 4dccc25 gate is about to run. Unlike later polling,
    // null input or a closed bus proves zero contribution for this send.
    if(w.batch.progress<5){w.batch.progress=5;w.batch.target=target;}
    if(id.receiverOnly()){
        // Verify the station route, without measuring the upstream samples or
        // comparing a source gain. A plain Radio bus has no verified lane.
        const int route=radioLane(target);
        if(route<0){w.batch.progress=8;return;}
        if(!samples||at<B>(bus,0x802)){w.batch.progress=9;return;}
        P mixer=at<P>(image,0xa924088);
        if(!mixer)return;
        U tick=at<U>(mixer,0x1548);
        if(at<P>(id.node,0x60)!=id.decoder||at<P>(id.node,0x70)!=id.clip||
           at<U>(id.node,0x68)!=id.bankOrd||at<H>(input,0x5f8)!=index||
           at<U>(bus,0x810)!=target||at<U>(mixer,0x1548)!=tick)return;
        w.batch.progress=6;
        listenUntil.store(tick+24,std::memory_order_relaxed);
        w.direct(mixer,tick,target,route,-1.f,now);
        return;
    }
    float value=(!samples||at<B>(bus,0x802))?0:energy(samples,n,bus,current,previous);
    if(at<P>(id.node,0x60)==id.decoder&&at<P>(id.node,0x70)==id.clip&&
       at<U>(id.node,0x68)==id.bankOrd&&at<H>(input,0x5f8)==index)
    {
        int lane=speechLane(target);

        if(lane>=0&&value>=0){
            w.batch.progress=6;w.batch.target=target;
            P mixer=at<P>(image,0xa924088);
            if(mixer){
                U tick=at<U>(mixer,0x1548),slot=at<U>(bus,0x7d4);
                bool observePos=id.police&&value>0&&n==1&&slot<at<U>(mixer,0x14)&&
                    slot<4096&&at<P>(mixer,0x18)+P(slot)*0x820==bus&&
                    at<U>(bus,0x7dc)>0&&spatialGate::meter.begin(mixer,tick);
                if(w.direct(mixer,tick,target,lane,value,now,observePos?bus:0)&&observePos)return;
                if(id.police&&value>0)w.batch.spatialFallback|=1u<<(at<U>(bus,0x7dc)>1?
                    spatialGate::SharedDsp:spatialGate::Missing);
            }
        }
        w.batch.add(value,target,now);
    }
}
inline void meter(P input,U n,const float* samples,P bus,const float* current,const float* previous){
    Watch* volatile acquired=nullptr;
    __try{
        if(spatialGate::meter.active.load(std::memory_order_acquire)){
            P m=at<P>(image,0xa924088);
            if(m)spatialGate::meter.advance(m,at<U>(m,0x1548));
        }
        U index=at<H>(input,0x5f8);
        if(index>=2048)return;
        U target=at<U>(bus,0x810);
        bool auxiliary=target==hash("spatial_reverb")||target==hash("bed channels");
        if(auxiliary||target==hash("sfx mix")||target==hash("scannerpos")||target==hash("scannerfe")||
           dynSlot(target)>=0||spatialGate::meter.active.load(std::memory_order_relaxed)){
            receiver(index,input,n,samples,bus,current,previous);
            if(auxiliary||target==hash("sfx mix"))return;
        }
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
    // A full-strength onset needs no delay. Near the limit, count only
    // fresh polls, with real elapsed time even on a high-refresh display.
    P hits[12]{};
    U used{};
    void forget(){used=0;}
    bool onset(P now,float margin){
        if(margin>=3.f){forget();return true;}
        U kept=0;
        for(U i=0;i<used;++i)if(now-hits[i]<=200)hits[kept++]=hits[i];
        used=kept;
        if((!used||now-hits[used-1]>=20)&&used<12)hits[used++]=now;
        if(used<3||now-hits[0]<100)return false;
        forget();return true;
    }
    bool allow(P serial,P now,const Batch& batch,const Settings& s,bool requireSend=false){
        bool fresh=token!=serial;
        if(fresh){*this={};token=serial;began=now;}
        bool changed=revision!=s.revision;
        revision=s.revision;
        if(changed||!s.enabled||now-last>120)forget();
        if(!s.enabled){visible=true;known=false;last=low=0;began=now;return true;}
        if(changed&&!known){visible=false;began=now;}
        // A preloaded program cannot pass just because no send was observed.
        // Drop the latch too, so a later weak first send gets no release grace.
        if(requireSend&&(!known||now-last>120)){
            visible=known=false;low=0;
        }
        if(!batch.count||batch.power<0||!std::isfinite(batch.power)||
           (batch.unknown&&batch.power<std::pow(10.f,s.effective()/10.f))){
            if(!requireSend)low=0;
            if(!requireSend&&!known&&!batch.spatialWait&&now-began>=100)visible=true;
            return visible;
        }
        if(now-last>120)low=0;
        last=batch.last?std::min(batch.last,now):now;known=true;
        db=10.f*std::log10(std::max(1e-12f,batch.power));
        if(db>=s.effective()){
            if(!visible||changed)visible=onset(now,db-s.effective());
            low=0;
        }
        else if(changed||!visible){visible=false;low=0;}
        else if(requireSend||db<s.effective()-3){
            if(!low)low=now;
            if(now-low>=releaseMs)visible=false;
        }else low=0;
        return visible;
    }
};
} // namespace lc::level
