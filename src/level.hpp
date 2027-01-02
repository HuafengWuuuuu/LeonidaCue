#pragma once
#include "game_offsets.hpp"
#include "live_hook.hpp"
#include "lifecycle_gate.hpp"
#include "scanner.hpp"
#include <bit>
#include <span>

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
constexpr U family(U h){
    if(h==hash("speech")||h==hash("scannerpos")||h==hash("scannerfe")||h==hash("Pad"))return 1;
    if(h==hash("radio"))return 2;
    constexpr U speech[]={0x8b645b27,0x3d313ec2,0x95906f73,0x7fce43ef,0x789db58e,0x61ee8830,0xda69f925,0xccb35db8};
    constexpr U radio[]={0xb20acf4e,0x9ba8a28a,0x8d9e0675,0x723f983,0xf90e5d58,0x74af9d5,0xf9155d6a,0x31f94f31};
    for(U i=0;i<8;i++){if(h==speech[i])return 1;if(h==radio[i])return 2;}
    return 0;
}
// Maximum lane mean square, not a sum across different or parallel routes.
// 4dce080 signed cutoff and 4dce3f1 inclusive ramp. -1 means unknown.
inline float energy(const float* x,U n,P bus,const float* cur,const float* prev,bool* cleared=nullptr){
    if(cleared)*cleared=false;
    if(!x||!cur||!prev||!n||n>16||at<U>(bus,game_offsets::bus::channels)<n||at<U>(bus,game_offsets::bus::channels)>16||
       at<U>(bus,game_offsets::bus::mode)!=1||at<B>(bus,game_offsets::bus::flag_807)||at<B>(bus,game_offsets::bus::source_selector)||at<int>(bus,game_offsets::bus::status)<0)return -1;
    U active=0;
    bool ramp=false;
    for(U i=0;i<n;i++){
        if(!std::isfinite(cur[i])||!std::isfinite(prev[i]))return -1;
        if(std::max(cur[i],prev[i])<=1e-5f)continue;
        if(!at<P>(bus,game_offsets::bus::channel_pointers+8*i))return -1;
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
    // Darner can clear the entire ScannerPos buffer after routing it to the pad.
    if(cleared&&e0==0)*cleared=std::all_of(x,x+256,[](float sample){
        return (std::bit_cast<U>(sample)&0x7fffffffu)==0;
    });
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
    U spatialFallback{},spatialWait{},spatialCount{},spatialReaders{};
    void resolve(const spatialGate::Reading& r,P dsp,float raw,U target,P now,float limit,
                 float tail=-1,bool hasPosInput=false){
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
        if(r.cleared&&hasPosInput&&raw>0){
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
inline DecoupledGate gate;
struct ReturnPower {
    mutable std::atomic_flag busy{};
    bool cleared{};
    P generation{},stamp{};
    U tick{};
    float power=-1;
    void publish(U observedTick,P mixer,float value,const DecoupledGate::Lease& lease,bool isCleared=false){
        if(!(value>=0)||!std::isfinite(value)||busy.test_and_set(std::memory_order_acquire))return;
        // For a tick with several returns, keep the peak from measured buffers.
        if(lease.current()&&(generation!=lease.generation()||tick!=observedTick||stamp!=mixer||
                            (cleared==isCleared?power<value:cleared))){
            generation=lease.generation();tick=observedTick;stamp=mixer;power=value;
            cleared=isCleared;
        }
        busy.clear(std::memory_order_release);
    }
    float get(U observedTick,P mixer,bool* isCleared=nullptr)const{
        if(busy.test_and_set(std::memory_order_acquire))return -1.f;
        const auto version=gate.current();
        const bool valid=(version&1)&&generation==version&&tick==observedTick&&stamp==mixer;
        const float value=valid?power:-1.f;
        if(isCleared)*isCleared=valid&&cleared;
        busy.clear(std::memory_order_release);
        return value;
    }
};
static_assert(std::atomic<P>::is_always_lock_free);
inline ReturnPower returns[8][32], dynamicReturns[8][32];
// 180e110 creates 32 mono buses. Never identify them by a fixed bus
// index alone. The game can assign the very same bus to another source.
constexpr auto dynHashes=[]{
    std::array<U,32> names{};
    for(U i=0;i<32;++i){
        char name[6]={'d','y','n',char('0'+(i<10?i:i/10)),char(i<10?0:'0'+i%10),0};
        names[i]=hashName(name);
    }
    return names;
}();
// Bits 16..23 distinguish the 32 known buses. The full ID check is still
// required: unrelated mixer sends can share the same byte.
constexpr unsigned dynBucket(U h){return (h>>16)&255;}
constexpr auto dynIndex=[]{
    std::array<int8_t,256> slots{};
    slots.fill(-1);
    for(U i=0;i<dynHashes.size();++i)slots[dynBucket(dynHashes[i])]=int8_t(i);
    return slots;
}();
constexpr int dynSlot(U h){
    int slot=dynIndex[dynBucket(h)];
    return slot>=0&&dynHashes[slot]==h?slot:-1;
}
static_assert([]{
    for(int i=0;i<int(dynHashes.size());++i)if(dynSlot(dynHashes[i])!=i)return false;
    return true;
}(),"Dynamic bus IDs must use distinct buckets");
struct Relay {
    std::atomic_flag busy{};
    P generation{},mixer{},bus{};
    U tick{};
    int lane=-1;
    void bind(P m,U t,P b,int v,const DecoupledGate::Lease& lease){
        if(busy.test_and_set(std::memory_order_acquire))return;
        if(lease.current()){
            if(generation==lease.generation()&&mixer==m&&tick==t&&bus==b&&lane!=v)v=-1;
            generation=lease.generation();mixer=m;tick=t;bus=b;lane=v;
        }
        busy.clear(std::memory_order_release);
    }
    int resolve(P m,U t,P b,const DecoupledGate::Lease& lease){
        if(busy.test_and_set(std::memory_order_acquire))return -1;
        int v=lease.current()&&generation==lease.generation()&&mixer==m&&tick==t&&bus==b?lane:-1;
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
    P generation{},token{};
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
        if(used==std::size(pending)){
            if(!dsp)return false;
            // A diagnostic retry has already contributed its voice level.
            // Make room for a new spatial measurement before using raw power.
            auto end=pending+used;
            auto retry=std::find_if(pending,end,[](const Pending& p){return !p.dsp;});
            if(retry==end)return false;
            std::move(retry+1,end,retry);
            --used;
        }
        pending[used++]={mixer,now,tick,target,lane,power,false,dsp};return true;
    }
    Batch pull(Binding wanted,P serial,P now,int policeDb=initial){
        Batch result;
        if(busy.test_and_set(std::memory_order_acquire)){result.progress=1;return result;}
        U waiting=0;
        const auto version=gate.current();
        if(generation==version&&id==wanted&&serial==token){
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
                        const float posInput=scannerPosIn[p.lane][j].get(p.tick,p.mixer);
                        if(posInput>=0&&!(scannerFEIn[p.lane][j].get(p.tick,p.mixer)>0)){
                            bool cleared=false;
                            tail=scannerPosOutput[j].get(p.tick,p.mixer,&cleared);
                            if(cleared&&posInput>0)tail=-1;
                        }
                        result.resolve(r,p.dsp,p.power,p.target,p.at,limit,tail,posInput>0);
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
                if(downstream>result.power)result.viaDynamic=indirect>directPower;
                result.add(downstream,p.target,p.at);
            }
        }else result.progress=2;
        used=waiting;
        generation=version;id=wanted;token=serial;batch={};
        until.store(now+100,std::memory_order_relaxed);
        busy.clear(std::memory_order_release);
        return result;
    }
};
inline Watch watches[2048];
inline std::atomic<U> faults{},skipped{};
inline std::atomic<bool> running{};
inline P image{}; // controller only; detours get the bound image from their lease
using SendFn=void(*)(P,U,const float*,P,const float*,const float*);
inline live_hooks::Hook<SendFn> hook;
#ifdef LC_TEST
inline auto& original=hook.original; // Test fixture installs a synthetic send.
#endif
inline void receiver(U index,P input,U n,const float* samples,P bus,const float* cur,const float* prev,
                     const DecoupledGate::Lease& lease){
    const P image=lease.payload();
    const P pool=image+game_offsets::audio::node_pool;
    U stride=at<U>(pool,game_offsets::audio::pool_stride);
    if(index>=at<U>(pool,game_offsets::audio::pool_count)||stride<0x244||stride>65536)return;
    P node=at<P>(pool,game_offsets::audio::pool_base)+P(index)*stride;
    if(at<P>(node,game_offsets::node::vptr)!=image+game_offsets::node::dsp_vtable||at<B>(node,game_offsets::node::kind)!=3)return;
    if(at<U>(node,game_offsets::dsp::route_count)!=1||(at<B>(node,game_offsets::node::flags)&2)||
       at<U>(input,game_offsets::input::buffer)>=65535||at<U>(input,game_offsets::input::buffer)!=at<H>(node,game_offsets::node::buffers)||
       !at<P>(node,game_offsets::dsp::routes)||at<H>(node,game_offsets::dsp::route_format)!=0x3c00){
        // Never use a partial sum if another receiver of ScannerPos has
        // a composite selector or an unsupported scale.
        if(!spatialGate::meter.active.load(std::memory_order_relaxed))return;
        P m=at<P>(image,game_offsets::mixer::global);
        if(!m)return;
        P table=at<P>(m,game_offsets::mixer::outputs);
        U count=at<U>(m,game_offsets::mixer::bus_count),slots=at<U>(node,game_offsets::dsp::route_count),t=at<U>(m,game_offsets::mixer::tick);
        bool unclear=!table||count>4096||slots>32;
        for(U j=0;!unclear&&j<slots;j++){
            U src=at<H>(node,game_offsets::dsp::route_source+game_offsets::dsp::route_stride*j);
            if(src<count&&at<U>(table+P(src)*game_offsets::bus::stride,game_offsets::bus::name_hash)==hash("scannerpos"))unclear=true;
        }
        if(unclear&&lease.current())spatialGate::meter.update(m,t,[&](auto& b){
            if(lease.current())b.reject(spatialGate::Unsupported);
        });
        return;
    }
    P mixer=at<P>(image,game_offsets::mixer::global);
    if(!mixer)return;
    U tick=at<U>(mixer,game_offsets::mixer::tick),count=at<U>(mixer,game_offsets::mixer::bus_count),src=at<H>(node,game_offsets::dsp::route_source);
    P table=at<P>(mixer,game_offsets::mixer::outputs);
    if(!table||count>4096||src>=count||at<U>(bus,game_offsets::bus::index)>=count||
       table+P(at<U>(bus,game_offsets::bus::index))*game_offsets::bus::stride!=bus)return;
    P up=table+P(src)*game_offsets::bus::stride;
    if(at<U>(up,game_offsets::bus::index)!=src||at<B>(up,game_offsets::bus::source_selector)!=1)return;
    U target=at<U>(bus,game_offsets::bus::name_hash),origin=at<U>(up,game_offsets::bus::name_hash);
    const bool toMix=target==hash("sfx mix");
    const bool spatial=toMix&&origin==hash("scannerpos");
    const bool speech=target==hash("scannerpos")||target==hash("scannerfe");
    const bool room=target==hash("spatial_reverb")&&origin==hash("scannerpos");
    const bool bed=target==hash("bed channels")&&origin==hash("scannerfe");
    auto stable=[&]{
        return at<U>(mixer,game_offsets::mixer::tick)==tick&&at<H>(node,game_offsets::dsp::route_source)==src&&at<H>(input,game_offsets::input::node_index)==index&&
               at<U>(bus,game_offsets::bus::name_hash)==target&&at<U>(up,game_offsets::bus::name_hash)==origin;
    };
    int lane=speech?speechLane(origin):radioLane(origin,true);
    bool cleared=false;
    float measured=spatial?energy(samples,n,bus,cur,prev,&cleared):-1;
    if(spatialGate::meter.active.load(std::memory_order_relaxed)==mixer&&
       (origin==hash("scannerpos")||speech)){
        const bool mono=at<P>(node,game_offsets::dsp::routes)==1;
        const bool validDsp=spatialGate::activeMono(up)&&!at<U>(up,game_offsets::bus::input_count);
        const bool shared=at<U>(up,game_offsets::bus::contributors)>1;
        const bool fromPos=origin==hash("scannerpos");
        const U reason=fromPos?spatialGate::checkPos(image,table,count,up):0;
        if(!spatial)measured=energy(samples,n,bus,cur,prev);
        const float e=measured;
        const bool valid=mono&&stable()&&e>=0;
        if(lease.current())spatialGate::meter.update(mixer,tick,[&](spatialGate::Block& b){
            if(!lease.current())return;
            __try{
                if(!valid)b.reject(spatialGate::Unsupported);
                else if(speech){
                    if(target==hash("scannerfe")){if(e>0)b.reject(spatialGate::Front);}
                    else if(lane>=0&&n==1)b.link(up,bus,validDsp,shared);
                    else b.reject(spatialGate::SharedPos);
                }else if(reason)b.reject(reason);
                else if(toMix)b.receive(up,bus,samples,n,cur,prev,cleared);
                else if(room)b.r.room=std::max(b.r.room,e);
                else if(e>0)b.reject(spatialGate::OtherPath);
            }__finally{
                // The spatial meter acquired its flag before invoking us.
                if(AbnormalTermination())spatialGate::meter.leave();
            }
        });
    }
    if(room||bed){
        float power=(!samples||at<B>(bus,game_offsets::bus::source_selector))?0:measured>=0?measured:energy(samples,n,bus,cur,prev);
        if(stable()&&power>=0)(room?scannerReverb:scannerBed)[tick%32].publish(tick,mixer,power,lease);
        return;
    }
    if(!toMix&&!speech){
        // 4dcc9b1 counts sends before this callback. Require a single
        // active ordinary send, never use the intermediate level as a gate.
        int slot=dynSlot(target);
        if(slot>=0&&lane>=0&&origin==monoRadio[lane]&&at<P>(node,game_offsets::dsp::routes)==1&&
           n==1&&at<U>(bus,game_offsets::bus::channels)==1&&at<U>(bus,game_offsets::bus::contributors)==1&&
           samples&&cur&&prev&&std::isfinite(*cur)&&std::isfinite(*prev)&&
           std::max(*cur,*prev)>1e-5f&&!at<B>(bus,game_offsets::bus::source_selector)&&!at<B>(bus,game_offsets::bus::flag_807)&&
           at<U>(bus,game_offsets::bus::mode)==1&&at<int>(bus,game_offsets::bus::status)>=0&&at<P>(bus,game_offsets::bus::channel_pointers)&&stable())
            relays[slot].bind(mixer,tick,bus,lane,lease);
        return;
    }
    bool relayed=false;
    if(toMix&&!spatial&&lane<0){
        int slot=dynSlot(origin);
        if(slot<0||at<P>(node,game_offsets::dsp::routes)!=1||at<U>(up,game_offsets::bus::channels)!=1||at<U>(up,game_offsets::bus::contributors)!=1)return;
        lane=relays[slot].resolve(mixer,tick,up,lease);relayed=true;
    }
    if(lane<0&&!spatial)return;
    float power=(!samples||at<B>(bus,game_offsets::bus::source_selector))?0:
        (spatial||measured>=0)?measured:energy(samples,n,bus,cur,prev);
    if(!stable())return;
    if(spatial){
        scannerPosOutput[tick%32].publish(tick,mixer,power,lease,cleared);
        return;
    }
    if(relayed&&at<U>(up,game_offsets::bus::contributors)!=1)return;
    if(target==hash("scannerpos"))scannerPosIn[lane][tick%32].publish(tick,mixer,power,lease);
    if(target==hash("scannerfe"))scannerFEIn[lane][tick%32].publish(tick,mixer,power,lease);
    auto& sink=speech?scanner:(relayed?dynamicReturns:returns);
    sink[lane][tick%32].publish(tick,mixer,power,lease);
}
inline void observe(Watch& w,U index,P input,U n,const float* samples,P bus,
                    const float* current,const float* previous,P now,const DecoupledGate::Lease& lease){
    const P image=lease.payload();
    Binding id=w.id;
    if(!id.node||w.until.load(std::memory_order_relaxed)<now)return;
    U target=at<U>(bus,game_offsets::bus::name_hash);
    if(!lease.current())return;
    if(w.batch.progress<3){w.batch.progress=3;w.batch.target=target;}
    if(family(target)!=id.family)return;
    if(w.batch.progress<4){w.batch.progress=4;w.batch.target=target;}
    const P pool=image+game_offsets::audio::node_pool;
    U lane=at<H>(input,game_offsets::input::lane);
    U buf=at<U>(input,game_offsets::input::buffer);
    if(index>=at<U>(pool,game_offsets::audio::pool_count)||at<P>(pool,game_offsets::audio::pool_base)+P(index)*at<U>(pool,game_offsets::audio::pool_stride)!=id.node||
       lane>=4||buf>=0xffff||at<H>(id.node,game_offsets::node::buffers+2*lane)!=buf||
       at<P>(id.node,game_offsets::node::vptr)!=image+game_offsets::node::source_vtable||at<P>(id.node,game_offsets::node::decoder)!=id.decoder||
       at<P>(id.node,game_offsets::node::clip)!=id.clip||at<U>(id.node,game_offsets::node::bank)!=id.bankOrd||!lease.current())return;
    // Here the native 4dccc25 gate is about to run. Unlike later polling,
    // null input or a closed bus proves zero contribution for this send.
    if(w.batch.progress<5){w.batch.progress=5;w.batch.target=target;}
    if(id.receiverOnly()){
        // Verify the station route, without measuring the upstream samples or
        // comparing a source gain. A plain Radio bus has no verified lane.
        const int route=radioLane(target);
        if(route<0){w.batch.progress=8;return;}
        if(!samples||at<B>(bus,game_offsets::bus::source_selector)){w.batch.progress=9;return;}
        P mixer=at<P>(image,game_offsets::mixer::global);
        if(!mixer)return;
        U tick=at<U>(mixer,game_offsets::mixer::tick);
        if(at<P>(id.node,game_offsets::node::decoder)!=id.decoder||at<P>(id.node,game_offsets::node::clip)!=id.clip||
           at<U>(id.node,game_offsets::node::bank)!=id.bankOrd||at<H>(input,game_offsets::input::node_index)!=index||
           at<U>(bus,game_offsets::bus::name_hash)!=target||at<U>(mixer,game_offsets::mixer::tick)!=tick||!lease.current())return;
        w.batch.progress=6;
        w.direct(mixer,tick,target,route,-1.f,now);
        return;
    }
    float value=(!samples||at<B>(bus,game_offsets::bus::source_selector))?0:energy(samples,n,bus,current,previous);
    if(at<P>(id.node,game_offsets::node::decoder)==id.decoder&&at<P>(id.node,game_offsets::node::clip)==id.clip&&
       at<U>(id.node,game_offsets::node::bank)==id.bankOrd&&at<H>(input,game_offsets::input::node_index)==index&&lease.current())
    {
        int lane=speechLane(target);

        if(lane>=0&&value>=0){
            w.batch.progress=6;w.batch.target=target;
            P mixer=at<P>(image,game_offsets::mixer::global);
            if(mixer){
                U tick=at<U>(mixer,game_offsets::mixer::tick),slot=at<U>(bus,game_offsets::bus::index);
                bool observePos=id.police&&value>0&&n==1&&slot<at<U>(mixer,game_offsets::mixer::bus_count)&&
                    slot<4096&&at<P>(mixer,game_offsets::mixer::outputs)+P(slot)*game_offsets::bus::stride==bus&&
                    at<U>(bus,game_offsets::bus::contributors)>0&&lease.current()&&spatialGate::meter.begin(mixer,tick);
                if(!lease.current())return;
                if(w.direct(mixer,tick,target,lane,value,now,observePos?bus:0)&&observePos)return;
                if(id.police&&value>0)w.batch.spatialFallback|=1u<<(at<U>(bus,game_offsets::bus::contributors)>1?
                    spatialGate::SharedDsp:spatialGate::Missing);
            }
        }
        w.batch.add(value,target,now);
    }
}
inline void meter(P input,U n,const float* samples,P bus,const float* current,const float* previous,
                  const DecoupledGate::Lease& lease){
    Watch* volatile acquired=nullptr;
    __try{
        if(spatialGate::meter.active.load(std::memory_order_acquire)){
            P m=at<P>(lease.payload(),game_offsets::mixer::global);
            U tick=m?at<U>(m,game_offsets::mixer::tick):0;
            if(m&&lease.current())spatialGate::meter.advance(m,tick);
        }
        U index=at<H>(input,game_offsets::input::node_index);
        if(index>=2048)return;
        U target=at<U>(bus,game_offsets::bus::name_hash);
        bool auxiliary=target==hash("spatial_reverb")||target==hash("bed channels");
        if(auxiliary||target==hash("sfx mix")||target==hash("scannerpos")||target==hash("scannerfe")||
           dynSlot(target)>=0||spatialGate::meter.active.load(std::memory_order_relaxed)){
            receiver(index,input,n,samples,bus,current,previous,lease);
            if(auxiliary||target==hash("sfx mix"))return;
        }
        Watch& w=watches[index];
        P until=w.until.load(std::memory_order_relaxed);
        if(!until)return;
        P now=us()/1000;
        if(now>until){
            // Stop sampling the clock on every send for a reused slot. A
            // concurrent pull can renew the deadline, so never clear blindly.
            if(lease.current())w.until.compare_exchange_strong(until,0,std::memory_order_relaxed);
            return;
        }
        if(w.busy.test_and_set(std::memory_order_acquire)){if(lease.current())++skipped;return;}
        acquired=&w;
        if(w.generation==lease.generation()&&lease.current())
            observe(w,index,input,n,samples,bus,current,previous,now,lease);
    }__except(EXCEPTION_EXECUTE_HANDLER){
        if(lease.current()){++faults;running=false;}
    }
    if(acquired)acquired->busy.clear(std::memory_order_release);
}
inline void onSend(P input,U n,const float* samples,P bus,const float* current,const float* previous){
    {
        auto lease=gate.enter();
        if(lease&&running.load(std::memory_order_relaxed))meter(input,n,samples,bus,current,previous,lease);
    }
    hook.forward()(input,n,samples,bus,current,previous);
}
inline bool signatures(P base,std::span<B> entry={}){
    auto matches=[&](U offset,std::initializer_list<B> expected,std::span<B> result={}){
        B bytes[16];SIZE_T size{};
        if(result.empty())result=bytes;
        return expected.size()<=result.size()&&
            ReadProcessMemory(GetCurrentProcess(),(void*)(base+offset),result.data(),expected.size(),&size)&&
            size==expected.size()&&!memcmp(result.data(),expected.begin(),size);
    };
    return matches(game_offsets::mixer::send_hook,{0x55,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x53,0x48,0x83,0xec,0x58},entry)
        &&matches(game_offsets::mixer::send_call,{0xe8,0xfe,1,0,0,0xc5,0xfc,0x10,6})
        &&matches(game_offsets::mixer::send_mode_check,{0x80,0xbf,7,8,0,0,0,0x75,0x6d,0x83,0xbf,0xf8,7,0,0,1})
        &&matches(game_offsets::mixer::send_gain_check,{0xc4,0x81,0x7a,0x10,0x0c,0xb1,0xc4,0x81,0x7a,0x10,4,0xb0});
}
inline U start(P base,const vise_host_api_v1* api=nullptr){
    B expected[16]{};
    if(!signatures(base,expected))return 1;
    if(faults.load())return 2;
    constexpr auto rva=game_offsets::mixer::send_hook;
    using live_hooks::HookStart;
    switch(hook.start((void*)(base+rva),rva,&onSend,expected,api)){
    case HookStart::Started:break;
    case HookStart::SignatureMismatch:return 1;
    case HookStart::ResumeFailed:return 2;
    case HookStart::PinFailed:return 3;
    case HookStart::InitFailed:return 4;
    case HookStart::EnableFailed:return 6;
    case HookStart::CreateFailed:
    case HookStart::HostFailed:return 5;
    }
    image=base;
    if(!gate.restart(base,[]{
        // No observation can still hold the meter flags when a new
        // generation opens. The script thread is the sole reader here.
        auto& spatial=spatialGate::meter;
        spatial.active=0;spatial.stamp=0;spatial.collision=false;
        spatial.block.reset(0,0);
        for(auto& slot:spatial.done)slot.value={};
        running=true;
    })){hook.stop();return 2;}
    return 0;
}
inline void stop(bool detachHost=true){
    gate.close();
    running=false;
    hook.stop(detachHost);
    gate.drain();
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
            if(changed&&known&&db<s.effective())visible=false;
            if(!requireSend)low=0;
            if(!requireSend&&!known&&!batch.spatialWait&&now-began>=100)visible=true;
            return visible;
        }
        if(now-last>120)low=0;
        last=batch.last?std::min(batch.last,now):now;known=true;
        db=10.f*std::log10(std::max(1e-12f,batch.power));
        if(db>=s.effective()){
            if(!visible)visible=onset(now,db-s.effective());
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
