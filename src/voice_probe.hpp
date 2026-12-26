#pragma once
// 1.0.2.1, diagnostic only. No game function calls and no PCM reads.
#include <array>
#include <cstdio>
#include <string>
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
inline bool samePage(P address,size_t size){
    return size<=4096-address%4096;
}
// Batch fields of the same object. A failed batch or page boundary leaves
// each field on its original read path, in the caller's validation order.
template<size_t N,class Reader> struct PageFields {
    P address;
    Reader& read;
    Block<N> block;
    bool loaded=samePage(address,N)&&read(address,block);
    template<size_t Offset,class T> bool get(T& value)const{
        static_assert(Offset+sizeof(T)<=N);
        if(!loaded)return read(address+Offset,value);
        value=block.template at<T>(Offset);
        return true;
    }
};
template<size_t N,class Reader> auto pageFields(P address,Reader& read){
    return PageFields<N,Reader>{address,read,{}};
}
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
    H slotRate{}; U codec{11},channels{1};
    float gain{};
    bool initial{},enabled{},source{};
    P total{};
};
inline bool ready(const Frame& f) {
    return f.enabled && !f.initial && f.id.rate>0 && f.sample<f.id.length &&
        (f.source || (std::isfinite(f.gain) && f.gain>0));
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
// Diagnostic data only. Addresses never leave the process. Counters count
// observations, not distinct resources or players.
struct Stats {
    U sources{},active{},nodes{},groups{},voices{},compressed{},opus{},rings{},banks{},frames{},invalid{};
    U kindMismatch{},badGroups{},emptyGroups{},badVoices{},sharedDecoders{},truncated{};
    std::array<U,256> types{},codec{},layout{};
    std::array<U,6> family{};
    std::array<U,4> slots{};
    U legacy[5]{}; // decoder null, clip null, read error, different type, accepted
    std::unordered_map<std::string,U> leaves,states,sourceShapes,slotShapes;
    std::unordered_map<U,U> otherTables;
    std::unordered_map<P,U> seen;
    struct Detail {
        U node,group,voice,slot,codec,table,bank,ord,layout,stream,rate,channels,head,available;
    };
    std::vector<Detail> details;
    std::string report(P now) const {
        std::string out="{\"survey\":"+std::to_string(now);
        auto field=[&](const char* k,U v){out+=",\""+std::string(k)+"\":"+std::to_string(v);};
        field("active",active);field("validVoices",voices);field("eligible",compressed);
        field("badGroups",badGroups);field("badVoiceRefs",badVoices);field("emptyGroups",emptyGroups);
        field("kindMismatch",kindMismatch);field("sharedDecoders",sharedDecoders);field("truncated",truncated);
        auto start=[&](const char* k){out+=",\""+std::string(k)+"\":{";};
        auto pair=[&](std::string key,U value){
            if(!value)return;
            if(out.back()!='{')out+=',';
            out+="\""+key+"\":"+std::to_string(value);
        };
        auto hist=[&](const char* k,const auto& list){
            start(k);U i=0;for(auto count:list)pair(std::to_string(i++),count);out+='}';
        };
        hist("types",types);hist("codec",codec);hist("layout",layout);hist("family",family);hist("slots",slots);
        start("legacy");
        const char* labels[]={"nullDecoder","nullClip","readFailed","differentTable","match11"};
        for(U i=0;i<5;i++)pair(labels[i],legacy[i]);
        out+="}";start("leaves");for(auto& [key,count]:leaves)pair(key,count);
        out+="}";start("states");for(auto& [key,count]:states)pair(key,count);
        out+="}";start("slotShapes");for(auto& [key,count]:slotShapes)pair(key,count);
        out+="}";start("sourceShapes");for(auto& [key,count]:sourceShapes)pair(key,count);
        out+="}";start("otherTables");for(auto& [key,count]:otherTables)pair(std::to_string(key),count);
        out+="},\"examples\":[";
        for(auto& d:details){
            if(out.back()!= '[')out+=',';
            char buf[256];
            std::snprintf(buf,sizeof buf,"[%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u]",
                d.node,d.group,d.voice,d.slot,d.codec,d.table,d.bank,d.ord,d.layout,d.stream,d.rate,d.channels,d.head,d.available);
            out+=buf;
        }
        return out+"]}\n";
    }
};
inline U decoderFamily(P image,P table) {
    if(table==image+0x65f4730)return 1;
    if(table==image+0x65f4fc0)return 2;
    if(table==image+0x65f4f30)return 3;
    return 0;
}
inline bool codecMatches(U family,U code){
    return (family==1 && code==11)||(family==2 && code==5)||(family==3 && code<=3);
}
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
    if(!table||num<=id.ord||num>32768||header.at<U>(12)<32+4*num)return false;
    // The first two stream words and the existing tail read are contiguous
    // for one- and two-entry directories.
    Block<24> pair;
    if(num==1&&samePage(table,sizeof tail)&&read(table,tail)){
        first=word=tail.at<U>(0);
    }else if(num==2&&samePage(table,sizeof pair)&&read(table,pair)){
        word=pair.at<U>(4*id.ord);
        first=pair.at<U>(0);
        std::memcpy(tail.bytes.data(),pair.bytes.data()+4,sizeof tail);
    }else if(num>2&&id.ord==1){
        auto words=pageFields<8>(table,read);
        if(!words.template get<4>(word)||!words.template get<0>(first)||
           !read(table+4*num-4,tail))return false;
    }else if(!read(table+4*id.ord,word)||!read(table,first)||!read(table+4*num-4,tail)){
        return false;
    }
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
Stats scan(P base,P now,Reader read,Emit emit,bool details=false) {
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
    U groupSteps=0,voiceSteps=0;
    for(U j=0;j<pool.count;++j){
        if(!(bits.bytes[j/8]&(1u<<(j%8)))) continue;
        ++s.types[kinds.bytes[j]];
        ++s.active;
        P node=pool.base+P(j)*pool.stride;
        Block<0x200> n;
        if(!read(node,n)){++s.invalid;continue;}
        constexpr U tables[]={0x65f4e20,0x65f4ad0,0,0x65f4d30,0x65f5050,0x65f49e0};
        U kind=kinds.bytes[j];
        if(kind>=6||!tables[kind])continue;
        if(n.at<P>(0)!=base+tables[kind]){++s.kindMismatch;continue;}
        if(kind>1)continue;
        if(!kinds.bytes[j]){
            if(n.at<P>(0)!=base+0x65f4e20)continue;
            ++s.sources;
            // Sample the broader standalone population before the legacy mono filter.
            if(details){
                H bank=n.at<H>(0x68),ord=n.at<H>(0x6a);
                P resource{}; Block<24> refs; Block<16> header;
                U flag=256,stream=~0u,word{};
                if(bank<32768 && read(banks+P(bank)*0x868+8,resource) && resource &&
                   read(resource+0x30,refs) && refs.at<P>(0) && read(refs.at<P>(0),header) &&
                   header.at<U>(0)==0x54414441 && header.at<U>(8)<=32768 && ord<header.at<U>(8)){
                    flag=header.at<B>(6);
                    if(refs.at<P>(16) && read(refs.at<P>(16)+4*ord,word))stream=word&0x1fffffff;
                }
                char key[100];
                std::snprintf(key,sizeof key,"%u/%u/%u/%u/%u/%u/%u",flag,
                    (n.at<U>(0x114)>>17)&15,U(n.at<H>(0x78)),U(n.at<H>(0xbc)),U(bank),U(ord),stream);
                ++s.sourceShapes[key];
            }
            Frame f{};
            if(standalone(base,banks,node,now,n,read,f))frames.push_back(f);
            continue;
        }
        if(n.at<P>(0)!=base+0x65f4ad0)continue;
        ++s.nodes;
        U groups=n.at<U>(0x10c);
        if(groups>64||groups>n.at<U>(0x108)||!n.at<P>(0x110)){++s.badGroups;continue;}
        for(U k=0;k<groups;++k){
            if(++groupSteps>512){++s.truncated;break;}
            P gp=n.at<P>(0x110)+k*8,g{};
            Block<0x1b0> group;
            if(!read(gp,g)||!g||!read(g,group)||!group.at<P>(0)){++s.badGroups;continue;}
            ++s.groups;
            U count=group.at<U>(0xc4);
            if(!count){++s.emptyGroups;continue;}
            if(count>32||!group.at<P>(0xc8)){++s.badGroups;continue;}
            for(U l=0;l<count;++l){
                if(++voiceSteps>512){++s.truncated;break;}
                P vp=group.at<P>(0xc8)+8*l,v{};
                Block<0x118> voice;
                if(!read(vp,v)||!v||!read(v,voice)){++s.badVoices;continue;}
                ++s.voices;
                auto inspectVoice=[&]()->const char* {
                    U slot=voice.at<B>(0xc3),count=voice.at<B>(0xc2);
                    if(voice.at<B>(0xc8)!=1)return "uninitialized";
                    if(voice.at<B>(0x113)!=1)return "flag113";
                    if(!count||count>3)return "slotCount";
                    if(slot>=count)return "slotIndex";
                    ++s.compressed;++s.slots[slot];
                    Frame f{};
                    auto& id=f.id;
                    id.node=node;id.group=g;id.voice=v;id.slot=H(slot);
                    id.decoder=voice.at<P>(slot*0x30);id.clip=voice.at<P>(0xd0);
                    U mask=0;
                    for(U i=0;i<count;i++)if(voice.at<P>(i*0x30))mask|=1u<<i;
                    // Even a missing current decoder can have a valid clip or a sibling slot.
                    U missingFormat=256;
                    if(!id.decoder && id.clip){
                        P info{};B code{};
                        if(read(id.clip+0x30,info)&&info&&read(info+28,code))missingFormat=code;
                    }
                    char shape[64];
                    std::snprintf(shape,sizeof shape,"%u/%u/%u/%u/%u/%u/%u",count,slot,mask,
                        U(id.clip!=0),U(voice.at<B>(0xc7)),U(voice.at<B>(0xc9)),missingFormat);
                    ++s.slotShapes[shape];
                    if(!id.decoder){++s.legacy[0];return "nullDecoder";}
                    if(!id.clip){++s.legacy[1];return "nullClip";}
                    Block<0x140> dec;
                    if(!read(id.decoder,dec)){++s.legacy[2];return "decoderRead";}
                    P tableId=dec.at<P>(0);
                    U family=decoderFamily(base,tableId),codec=dec.at<U>(8);
                    ++s.family[family];++s.legacy[family==1?4:3];
                    if(family==1)++s.opus;
                    if(++s.seen[id.decoder]>1)++s.sharedDecoders;
                    U rva=tableId>=base && tableId-base<0x8000000?U(tableId-base):0;
                    if(!family)++s.otherTables[rva];
                    Block<0x60> c;Block<32> fmt;
                    if(!read(id.clip,c))return "clipRead";
                    if(!c.at<P>(0x30))return "nullFormat";
                    if(!read(c.at<P>(0x30),fmt))return "formatRead";
                    U format=fmt.at<B>(28);++s.codec[format];
                    id.bank=c.at<H>(0x50);id.ord=c.at<H>(0x52);id.size=c.at<U>(0x5c);
                    id.length=fmt.at<U>(0);id.rate=fmt.at<H>(8);
                    if(id.bank>=32768||id.ord>=32768)return "invalidLocation";
                    P b=banks+P(id.bank)*0x868;
                    Block<24> refs;Block<16> header;
                    if(!read(b+8,id.resource)||!id.resource)return "noResource";
                    if(!read(id.resource+0x30,refs)||!refs.at<P>(0)||!read(refs.at<P>(0),header))return "bankRead";
                    if(header.at<U>(0)!=0x54414441)return "bankMagic";
                    U layout=header.at<B>(6);++s.layout[layout];
                    U num=header.at<U>(8),word{},first{};
                    P table=refs.at<P>(16);
                    if(!table||num<=id.ord||num>32768||!read(table+4*id.ord,word))return "streamTable";
                    id.stream=word&0x1fffffff;
                    U ro=family==1?0x100:0x10;
                    Ring ring{};
                    id.cursor=dec.at<P>(ro+0x38);id.capacity=dec.at<U>(ro+12);
                    bool ringOk=codecMatches(family,codec) && codec==format && id.cursor &&
                        dec.at<U>(ro+0x34)==1 && id.capacity && read(id.cursor,ring);
                    if(details && s.details.size()<32)
                        s.details.push_back({j,k,l,slot,format,rva,id.bank,id.ord,layout,id.stream,id.rate,
                            fmt.at<B>(29),ringOk?ring.read:~0u,ringOk?ring.available:~0u});
                    if(!family)return "otherDecoder";
                    if(!codecMatches(family,codec)||format!=codec)return "codecMismatch";
                    if(!ringOk)return "ringUnavailable";
                    if(ring.base||ring.read>=id.capacity||(ring.read&1)||ring.write>=id.capacity||
                       ring.available>id.capacity)return "ringBounds";
                    ++s.rings;
                    if(!id.size||!id.length||!id.rate)return "dimensions";
                    Block<0xb8> bank;
                    if(!read(b,bank)||bank.at<H>(0xb4)!=id.bank)return "staleBank";
                    if(layout==0x25)return "stemNeedsBinding";
                    if(layout!=2&&layout!=0x21&&layout!=0x61)return "unknownLayout";
                    if(header.at<U>(12)<32+4*num)return "shortDirectory";
                    if(fmt.at<B>(29)!=1)return "multiChannel";
                    Block<20> tail;
                    if(!read(table,first)||!read(table+4*num-4,tail))return "directoryKey";
                    ++s.banks;
                    std::memcpy(id.dir.bytes.data(),header.bytes.data(),16);
                    std::memcpy(id.dir.bytes.data()+16,&first,4);
                    std::memcpy(id.dir.bytes.data()+20,tail.bytes.data(),20);
                    id.origin=voice.at<U>(slot*0x30+0x18);
                    U relative=voice.at<U>(slot*0x30+0x1c);
                    if(id.origin>=id.length||relative>id.length-id.origin)return "position";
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
                       !read(b+8,check)||check!=id.resource||!read(id.decoder,check)||check!=tableId||
                       !read(id.decoder+ro+0x38,check)||check!=id.cursor){++s.invalid;return "changed";}
                    f.codec=format;f.channels=fmt.at<B>(29);
                    frames.push_back(f);
                    return "accepted";
                };
                ++s.leaves[inspectVoice()];
            }
        }
    }
    Pool after{};
    if(!read(base+0x9af29f8,after)||after!=pool){++s.invalid;return s;}
    for(auto& f:frames){emit(f);++s.frames;}
    return s;
}
}
