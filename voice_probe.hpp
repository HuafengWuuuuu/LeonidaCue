#pragma once
// 1.0.2.1, diagnostic only. No game function calls and no PCM reads.
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>
namespace voice {
using P=std::uint64_t;
using U=std::uint32_t;
using H=std::uint16_t;
using B=std::uint8_t;
template<size_t N> struct Block {
    std::array<B,N> bytes{};
    template<class T> T at(size_t i) const {
        T v{};
        if(i<=N && sizeof(T)<=N-i) std::memcpy(&v,bytes.data()+i,sizeof(T));
        return v;
    }
    bool operator==(const Block&) const = default;
};
struct Identity {
    P node{},group{},voice{},clip{},decoder{},cursor{},resource{};
    U origin{},capacity{},length{},size{},stream{};
    H bank{},ord{},rate{},slot{};
    Block<40> dir{};
    bool operator==(const Identity&) const = default;
};
struct Frame {
    Identity id;
    P ms{};
    U sample{},head{},queued{},mixTick{};
    H slotRate{};
    float gain{};
    bool initial{},enabled{},source{};
    P total{};
};
inline bool ready(const Frame& f) {
    return f.enabled && !f.initial && f.id.rate>0 && f.sample<f.id.length &&
        (f.source || (f.slotRate==f.id.rate && std::isfinite(f.gain) && f.gain>0));
}
inline const char* classify(const Frame* a,const Frame& b) {
    if(b.initial) return b.source?"no_decoder":"prefill";
    if(!b.enabled) return "inactive";
    if(!b.source && (!std::isfinite(b.gain)||b.gain<=0)) return "muted";
    if(!ready(b)) return "unverified";
    if(!a||a->id!=b.id||!ready(*a)||b.ms<=a->ms||b.ms-a->ms>100) return "start";
    if((!b.source && b.mixTick==a->mixTick) || b.sample==a->sample) return "idle";
    if(b.sample<a->sample || b.mixTick<a->mixTick) return "reset";
    P delta=b.sample-a->sample, cap=b.id.capacity;
    if(b.source && (b.total<a->total || b.total-a->total!=delta))return "discontinuity";
    if(delta>1024+(b.ms-a->ms)*b.id.rate*2/1000) return "jump";
    // A render position may advance through starvation. Require the same amount
    // of real mono PCM consumption, including wrap, without aliasing a full lap.
    if(!cap||2*delta>=cap||a->head>=cap||b.head>=cap||
       (a->head+2*delta)%cap!=b.head) return "unconfirmed";
    return b.source?"read":"consume";
}
struct Pool { P base; U count,stride; bool operator==(const Pool&) const = default; };
struct Ring { U read,write,available,base; };
struct Stats { U sources{},active{},nodes{},groups{},voices{},compressed{},opus{},rings{},banks{},frames{},invalid{}; };
// Standalone source node, separate from the multi-layer mixer.
// 34eb0 -> 35362 / 352f7 consumes PCM, 4e38600 updates +40 and +ac.
// This branch has no verified final bus gain. Report read, never audible.
template<class Reader>
bool standalone(P base,P banks,P node,P now,const Block<0x200>& n,Reader& read,Frame& f) {
    auto& id=f.id;
    id.voice=id.node=node;
    id.clip=n.at<P>(0x70); id.decoder=n.at<P>(0x60);
    id.bank=n.at<H>(0x68);id.ord=n.at<H>(0x6a);
    id.size=n.at<U>(0xe0);id.length=n.at<U>(0xd8);id.rate=n.at<H>(0xbc);
    if(!id.clip||id.bank>=32768||id.ord>=32768||!id.size||!id.length||
       n.at<H>(0x78)!=1||(id.rate!=32000 && id.rate!=48000))return false;
    Block<32> fmt;
    if(!read(id.clip,fmt)||fmt.at<B>(28)!=11||fmt.at<H>(8)!=id.rate||
       fmt.at<U>(0)!=id.length)return false;
    P bank=banks+P(id.bank)*0x868;
    Block<24> refs;
    Block<16> header;
    if(!read(bank+8,id.resource)||!id.resource||!read(id.resource+0x30,refs)||
       !refs.at<P>(0)||!read(refs.at<P>(0),header)||header.at<U>(0)!=0x54414441||
       header.at<B>(6)!=2)return false;
    U num=header.at<U>(8),word{},first{};
    P table=refs.at<P>(16);
    Block<20> tail;
    if(!table||num<=id.ord||num>32768||header.at<U>(12)<32+4*num||
       !read(table+4*id.ord,word)||!read(table,first)||!read(table+4*num-4,tail))return false;
    id.stream=word&0x1fffffff;
    std::memcpy(id.dir.bytes.data(),header.bytes.data(),16);
    std::memcpy(id.dir.bytes.data()+16,&first,4);
    std::memcpy(id.dir.bytes.data()+20,tail.bytes.data(),20);
    f.ms=now;f.source=true;
    f.sample=n.at<U>(0xac);f.total=n.at<P>(0x40);
    f.initial=!id.decoder;
    f.enabled=n.at<U>(0xc0)==1 && (n.at<B>(0x117)&3)==2 &&
              n.at<U>(0xd0)!=0xffffffff && (n.at<B>(0x38)&3)!=3;
    if(id.decoder){
        Block<0x140> dec;
        Ring ring{};
        if(!read(id.decoder,dec)||dec.at<P>(0)!=base+0x65f4730||dec.at<U>(8)!=11||
           dec.at<U>(0x134)!=1)return false;
        id.cursor=dec.at<P>(0x138);id.capacity=dec.at<U>(0x10c);
        if(!id.cursor||!id.capacity||!read(id.cursor,ring)||ring.base||
           ring.read>=id.capacity||(ring.read&1)||ring.available>id.capacity)return false;
        f.head=ring.read;f.queued=ring.available;
    }
    Block<0x120> end;
    P check{};
    return read(node,end)&&end.at<P>(0)==base+0x65f4e20&&end.at<P>(0x60)==id.decoder&&
           end.at<P>(0x70)==id.clip&&end.at<U>(0x68)==n.at<U>(0x68)&&
           end.at<P>(0x40)==f.total&&end.at<U>(0xac)==f.sample&&
           end.at<U>(0xc0)==n.at<U>(0xc0)&&end.at<U>(0xd0)==n.at<U>(0xd0)&&
           end.at<B>(0x117)==n.at<B>(0x117)&&read(bank+8,check)&&check==id.resource;
}
template<class Reader,class Emit>
Stats scan(P base,P now,Reader read,Emit emit) {
    Stats s;
    Pool pool{};
    Block<256> bits;
    Block<2048> kinds;
    P banks{};
    if(!read(base+0x9af29f8,pool)||!pool.base||!pool.count||pool.count>2048||
       pool.stride<0x200||pool.stride>0x10000||!read(base+0x9aeb630,bits)||
       !read(base+0x9aeb630+0xaa8,kinds)||!read(base+0xa9246e8,banks)||!banks){
        ++s.invalid;return s;
    }
    std::vector<Frame> frames;
    for(U j=0;j<pool.count && s.voices<512;++j){
        if(!(bits.bytes[j/8]&(1u<<(j%8)))||kinds.bytes[j]>1) continue;
        ++s.active;
        P node=pool.base+P(j)*pool.stride;
        Block<0x200> n;
        if(!read(node,n))continue;
        if(!kinds.bytes[j]){
            if(n.at<P>(0)!=base+0x65f4e20)continue;
            ++s.sources;
            Frame f{};
            if(standalone(base,banks,node,now,n,read,f))frames.push_back(f);
            continue;
        }
        if(n.at<P>(0)!=base+0x65f4ad0)continue;
        ++s.nodes;
        U groups=n.at<U>(0x10c);
        if(groups>64||groups>n.at<U>(0x108)||!n.at<P>(0x110)) continue;
        for(U k=0;k<groups && s.voices<512;++k){
            P gp=n.at<P>(0x110)+k*8,g{};
            Block<0x1b0> group;
            if(!read(gp,g)||!g||!read(g,group)||!group.at<P>(0))continue;
            ++s.groups;
            U count=group.at<U>(0xc4);
            if(count>32||!group.at<P>(0xc8))continue;
            for(U l=0;l<count && s.voices<512;++l){
                P vp=group.at<P>(0xc8)+8*l,v{};
                Block<0x118> voice;
                if(!read(vp,v)||!v||!read(v,voice))continue;
                ++s.voices;
                U slot=voice.at<B>(0xc3);
                if(voice.at<B>(0xc8)!=1||voice.at<B>(0x113)!=1||
                   slot>=voice.at<B>(0xc2)||voice.at<B>(0xc2)>3)continue;
                ++s.compressed;
                Frame f{};
                auto& id=f.id;
                id.node=node;id.group=g;id.voice=v;id.slot=H(slot);
                id.decoder=voice.at<P>(slot*0x30);id.clip=voice.at<P>(0xd0);
                Block<0x140> dec;
                if(!id.decoder||!id.clip||!read(id.decoder,dec)||dec.at<P>(0)!=base+0x65f4730)continue;
                ++s.opus;
                id.cursor=dec.at<P>(0x138);id.capacity=dec.at<U>(0x10c);
                Block<0x60> c;
                Block<32> fmt;
                Ring ring{};
                if(!id.cursor||dec.at<U>(0x134)!=1||dec.at<U>(8)!=11||!id.capacity||!read(id.cursor,ring)||
                   ring.base||ring.read>=id.capacity||(ring.read&1)||ring.write>=id.capacity||ring.available>id.capacity||
                   !read(id.clip,c)||!c.at<P>(0x30)||!read(c.at<P>(0x30),fmt)||fmt.at<B>(28)!=11)continue;
                ++s.rings;
                id.bank=c.at<H>(0x50);id.ord=c.at<H>(0x52);id.size=c.at<U>(0x5c);
                id.length=fmt.at<U>(0);id.rate=fmt.at<H>(8);
                if(id.bank>=32768||id.ord>=32768||!id.size||!id.length||!id.rate)continue;
                P b=banks+P(id.bank)*0x868;
                Block<0xb8> bank;
                Block<24> refs;
                Block<16> header;
                if(!read(b,bank)||bank.at<H>(0xb4)!=id.bank||!(id.resource=bank.at<P>(8))||
                   !read(id.resource+0x30,refs)||!refs.at<P>(0)||!read(refs.at<P>(0),header)||
                   header.at<U>(0)!=0x54414441||header.at<B>(6)!=2)continue;
                ++s.banks;
                U num=header.at<U>(8),word{},first{};
                P table=refs.at<P>(16);
                Block<20> tail;
                if(!table||num<=id.ord||num>32768||header.at<U>(12)<32+4*num||
                   !read(table+4*id.ord,word)||!read(table,first)||!read(table+4*num-4,tail))continue;
                id.stream=word&0x1fffffff;
                std::memcpy(id.dir.bytes.data(),header.bytes.data(),16);
                std::memcpy(id.dir.bytes.data()+16,&first,4);
                std::memcpy(id.dir.bytes.data()+20,tail.bytes.data(),20);
                id.origin=voice.at<U>(slot*0x30+0x18);
                U relative=voice.at<U>(slot*0x30+0x1c);
                if(id.origin>=id.length||relative>id.length-id.origin)continue;
                f.sample=id.origin+relative;f.slotRate=voice.at<H>(slot*0x30+0x26);
                f.gain=voice.at<float>(0xa8);f.initial=voice.at<B>(0xc9)!=0;
                f.enabled=(group.at<B>(0x1a7)&0x40)&&voice.at<B>(0xc7)==1&&!voice.at<B>(0xc6);
                f.ms=now;f.mixTick=n.at<U>(0x1ec);f.head=ring.read;f.queued=ring.available;
                P check{};
                Block<0x118> end;
                U link{};
                if(!read(v,end)||end.at<H>(slot*0x30+0x26)!=f.slotRate||end.at<P>(0xd0)!=id.clip||end.at<B>(0xc3)!=slot||
                   end.at<P>(slot*0x30)!=id.decoder||end.at<P>(slot*0x30+0x18)!=voice.at<P>(slot*0x30+0x18)||
                   end.at<U>(0xc6)!=voice.at<U>(0xc6)||!read(gp,check)||check!=g||
                   !read(vp,check)||check!=v||!read(id.clip+0x50,link)||link!=c.at<U>(0x50)||
                   !read(b+8,check)||check!=id.resource){++s.invalid;continue;}
                frames.push_back(f);
            }
        }
    }
    Pool after{};
    if(!read(base+0x9af29f8,after)||after!=pool){++s.invalid;return s;}
    for(auto& f:frames){emit(f);++s.frames;}
    return s;
}
}
