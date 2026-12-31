#pragma once
#include "survey.hpp"
#include "receiver.hpp"
// Diagnostic reader for 1.0.2.1. No game calls, ownership or display decisions.
namespace lc::spatial {
struct Point {
    float x{},y{},z{};
    bool valid()const{return std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z);}
    U cm(Point p)const{
        double d=100.*std::hypot(double(x)-p.x,double(y)-p.y,double(z)-p.z);
        return d<NA-1?U(d+0.5):NA;
    }
};
struct Packed {
    Point p;
    int16_t sx{},sy{};
    Point world()const{return {p.x+32.f*sx,p.y+32.f*sy,p.z};}
};
static_assert(sizeof(Packed)==16);
struct Result {
    const char* status="npc_unlinked";
    U slot=NA,person{},distance=NA,personal=NA;
};
struct Party {
    U state{};
    std::array<U,3> ids{};
    bool operator==(const Party&)const=default;
};
struct Speech {
    P outer{},request{},handle{},voice{};
    H node{};
    U bankOrd{};
    bool operator==(const Speech&)const=default;
};
struct Member {
    U slot{},id{},component{};
    P ped{};
    Speech link{};
    U personal=NA;
    bool operator==(const Member&)const=default;
};
struct Range {
    U distance=NA,positive{},missing{},total{};
    receiver::Code reason=receiver::NoStation;
    P nativeAt{};
    bool requested{};
    bool expired(P now)const{return nativeAt&&now>nativeAt&&now-nativeAt>150;}
};
template<class Reader> struct Snapshot {
    P base;
    Reader rd;
    Point player;
    P manager{},pool{},entities{},flags{};
    U stride{},mask{},incomplete{},seen{},pairs{},speakers{};
    mutable U issues{};
    bool gap(U bit)const{issues|=bit;return false;}
    std::array<Party,16> groups{};
    std::array<U,16> nearest{};
    std::array<Member,48> members{};
    bool ready{};
    template<typename T> bool same(P address,T value)const{
        T now{};return rd(address,now)&&now==value;
    }
    // 4da31b0, both stamp tables.
    P sound(P handle)const{
        U stamp=U(handle),index=U(handle>>32)&2047,which=U(handle>>48)&15,step{};
        P pools{},raw{};
        if(!stamp||index==2047||which==15||!rd(base+0xab73aa0,pools)||!pools||
           !rd(base+0xab73a88,step)||step<0x128||step>65536)return 0;
        P table=pools+which*0x8ad0;
        if(!same(table+((handle>>52)&1?0x7608:0x6208)+4*index,stamp)||
           !rd(table+0x8ab8,raw)||!raw)return 0;
        return raw+P(index)*step;
    }
    bool party(U i,Party& out)const{
        Block<0x90> row;
        if(!rd(manager+0x14d0+i*0x420,row))return false;
        out.state=row.at<U>(8);
        for(U k=0;k<3;k++)out.ids[k]=row.at<U>(0x70+k*12);
        return true;
    }
    std::optional<P> entityAddress(U id)const{
        U f{},index=id&0x1ffff;
        if(index==0x1ffff)return P{};
        if(!rd(flags+4*index,f))return std::nullopt;
        if((f&mask)!=mask||(f&0x7fe0000)!=(id&0xfffe0000))return P{};
        return entities+P(index)*stride;
    }
    P entity(U id)const{return entityAddress(id).value_or(0);}
    // 5009180, standard +160 path only. No calls through untrusted vtables.
    bool component(U key,P& out)const{
        P t{},desc{},items{},size{},obj{},vt{},extension{},links{},storage{},array{},bits{};
        U step{},nbytes{},required{},state{};
        H idx{},count{};B enabled{};
        if((key&0x3e0000)!=0x60000)return false;
        auto tables=voice::pageFields<0x24>(base+0xabbeecc,rd);
        if(!tables.template get<0>(step)||step<=9||step>4096||
           !tables.template get<0xc>(t)||!t||!tables.template get<0x1c>(desc)||!desc||
           !rd(t+2*(P(key&0x1ffff)*step+9),idx))return false;
        if(idx==0xffff)return true;
        auto descriptor=voice::pageFields<16>(desc+0x90,rd);
        if(!descriptor.template get<0>(items)||!items||!descriptor.template get<8>(size)||size<0x68||size>65536||
           !rd(items+idx*size+0x60,obj))return false;
        if(!obj)return true;
        if(!rd(obj,vt)||!vt||!same(vt+0x160,base+0x504c120))return false;
        extension=obj+0x130;
        auto ext=voice::pageFields<0x2f>(extension+0x18,rd);
        if(!ext.template get<0x2e>(enabled)||!ext.template get<8>(count)||count>512)return false;
        if(!(enabled&8)||!count)return true;
        if(!ext.template get<0>(links)||!links)return false;
        P linkRecords[64];
        const size_t linkBytes=count*sizeof(P);
        bool batched=false;
        if constexpr(requires{rd(links,linkRecords,linkBytes);}){
            if(count>1&&count<=64&&voice::samePage(links,linkBytes))
                batched=rd(links,linkRecords,linkBytes);
        }
        U lo=0,hi=count;
        while(lo<hi){
            U mid=(lo+hi)/2,hash{};
            if(batched)hash=U(linkRecords[mid]);
            else if(!rd(links+8*mid,hash))return false;
            if(hash<0xe41402ca)lo=mid+1;else hi=mid;
        }
        if(lo==count)return true;
        P record{};
        if(!rd(links+8*lo,record))return false;
        if(U(record)!=0xe41402ca)return true;
        idx=H(record>>32);
        if(!rd(base+0x758fc30,storage)||!storage)return false;
        auto store=voice::pageFields<0x34>(storage,rd);
        if(!store.template get<0>(array)||!array||
           !store.template get<8>(nbytes)||nbytes<8||nbytes>65536||
           !store.template get<0x28>(bits)||!bits||
           !store.template get<0x30>(required)||!rd(bits+4*U(idx),state)||(state&required)!=required||
           !rd(array+P(idx)*nbytes,out))return false;
        if(out)out+=0x68;
        return true;
    }
    bool speech(U key,Speech& out)const{
        P comp{},list{};H count{};
        if(!component(key,comp))return gap(4);
        if(!comp)return true;
        auto fields=voice::pageFields<10>(comp+0x10,rd);
        if(!fields.template get<8>(count)||count>32)return gap(8);
        if(!count)return true;
        if(!fields.template get<0>(list)||!list)return gap(8);
        // Only the direct fast predicate of 51dc740. Ambiguous slow paths
        // cannot contribute a verified link.
        B prefer{};
        for(U i=0;i<count;i++){
            P item{};B tag{};U state{};
            if(!rd(list+8*i,item)||!item||!rd(item+0x2ac,tag)||!rd(item+0x214,state))return gap(8);
            if(!(tag&2)||state==6){
                if(state==5)return gap(16);
                continue;
            }
            if(!out.outer||!prefer){
                out.outer=item;
                if(!rd(item+0x1e4,prefer))return gap(8);
            }
        }
        if(!out.outer)return true;
        P type{};
        if(!same(comp+0x18,count)||!same(comp+0x10,list))return gap(8);
        if(!rd(out.outer+0x1c8,out.request)||!out.request||!rd(out.request+0x1c8,out.handle))return gap(32);
        out.voice=sound(out.handle);
        if(!out.voice)return gap(64);
        if(!rd(out.voice+0x18,type)||!type||!same(type,B(4)))return gap(128);
        auto voiceFields=voice::pageFields<0x20>(out.voice+0x108,rd);
        if(!voiceFields.template get<0x1e>(out.node)||out.node>=2048||
           !voiceFields.template get<0>(out.bankOrd))return gap(256);
        return true;
    }
    // Receiver virtual +40. Only the transformed path uses an observed result.
    U receiverDistance(P r,P station,U state,Range& detail)const{
        namespace rx=receiver;
        P vt{},fn{},ptr{};Point pos{};
        detail.reason=rx::NoGetter;
        if(!rd(r,vt)||!vt||!rd(vt+0x40,fn))return NA;
        detail.reason=rx::NoPosition;
        if(fn==base+0x51d9d90||fn==base+rx::getter){
            P transform{};
            if(fn==base+rx::getter&&!rd(r+0x410,transform))return NA;
            if(transform){
                if(vt!=base+rx::table){detail.reason=rx::Unknown;return NA;}
                detail.requested=true;
                rx::Key key{r,station,transform,0,0,state};
                auto handles=voice::pageFields<16>(r+0x338,rd);
                if(!handles.template get<0>(key.a)||!handles.template get<8>(key.b))return NA;
                rx::Sample sample;
                detail.reason=rx::lookup(key,us()/1000,sample);
                if(detail.reason!=rx::Native)return NA;
                if(!same(r+0x410,transform)||!same(r+0x338,key.a)||!same(r+0x340,key.b)){
                    detail.reason=rx::Changed;return NA;
                }
                pos={sample.xyz[0],sample.xyz[1],sample.xyz[2]};
                detail.nativeAt=sample.ms;
            }else{
                if(!rd(r+0x3e8,ptr))return NA;
                if(ptr){
                    Packed xyz{};
                    if(!rd(ptr+0x70,xyz)||!same(r+0x3e8,ptr))return NA;
                    pos=xyz.world();
                }else if(!rd(r+0x3f0,pos))return NA;
                if(fn==base+rx::getter&&!same(r+0x410,P(0))){detail.reason=rx::Changed;return NA;}
            }
        }else if(fn==base+0x245cb20){
            if(!rd(r+0x3f0,pos))return NA;
        }else if(fn==base+0x54d6370){
            if(!rd(r+0x3f0,ptr)||!ptr||!rd(ptr,pos)||!same(r+0x3f0,ptr))return NA;
        }else{detail.reason=fn==base+0x10eef20?rx::ConstantZero:rx::Unknown;return NA;}
        if(!same(r,vt)){detail.reason=rx::Changed;return NA;}
        if(!player.valid()){detail.reason=rx::NoPlayer;return NA;}
        if(!pos.valid()||!(pos.x||pos.y||pos.z)){detail.reason=rx::NoPosition;return NA;}
        U d=player.cm(pos);
        detail.reason=d==NA?rx::NoPosition:detail.nativeAt?rx::Native:rx::Direct;
        return d;
    }
    Range range(P station,U control)const{
        Range out;P list{};U size{};
        if(!station||!same(station+8,H(control)))return {NA,0,1};
        auto fields=voice::pageFields<16>(station+0x350,rd);
        if(!fields.template get<0>(size)||!fields.template get<4>(out.total)||out.total>size||out.total>64||
           !fields.template get<8>(list)||!list)return {NA,0,1};
        out.reason=receiver::NoSignal;
        receiver::Code error=receiver::NoSignal;
        for(U i=0;i<out.total;i++){
            P r{};U state{};
            if(!rd(list+8*i,r)||!r||!same(r+0x1c0,station)||!rd(r+0x38c,state)){
                error=receiver::Changed;++out.missing;continue;
            }
            if(!state||state==4)continue;
            bool positive=false,known=false;
            for(U off:{0x338u,0x340u}){
                P h{};H level{};
                if(!rd(r+off,h))continue;
                P v=sound(h);
                if(!v||!rd(v+0x6a,level)||level>=0x7c00||!same(r+off,h)||sound(h)!=v)continue;
                known=true;positive|=level!=0; // positive, finite binary16
            }
            if(!known){error=receiver::NoSound;++out.missing;continue;}
            if(!positive)continue;
            ++out.positive;
            Range candidate;
            U dist=receiverDistance(r,station,state,candidate);
            out.requested|=candidate.requested;
            if(dist==NA){error=candidate.reason;++out.missing;}
            else if(!same(list+8*i,r)||!same(r+0x1c0,station)||!same(r+0x38c,state)){
                error=receiver::Changed;++out.missing;
            }else if(dist<out.distance){
                out.distance=dist;
                out.nativeAt=candidate.nativeAt;
                out.reason=candidate.reason;
            }
        }
        if(!same(station+0x354,out.total)||!same(station+0x358,list)||
           !same(station+8,H(control)))return {NA,0,1};
        if(out.missing)out.reason=error;
        else if(out.positive>1)out.reason=receiver::Multiple;
        return out;
    }
    void scan(){
        nearest.fill(NA);
        if(!rd(base+0x9dc5c30,manager)||!manager||!rd(base+0xabb6918,pool)||!pool)return;
        auto fields=voice::pageFields<0x34>(pool,rd);
        if(!fields.template get<0>(entities)||!entities||
           !fields.template get<8>(stride)||stride<0xa0||stride>0x100000||
           !fields.template get<0x28>(flags)||!flags||!fields.template get<0x30>(mask))return;
        for(U i=0;i<16;i++){
            auto& g=groups[i];
            if(!party(i,g)){issues|=1;++incomplete;continue;}
            if(!g.state)continue;
            ++seen;
            U count=0;
            bool valid=true;
            for(U k=0;k<3;k++){
                U id=g.ids[k];
                if(id==0x1ffff)continue;
                P p=entity(id);
                Packed pos{};U key{};
                if(!p||std::find(g.ids.begin(),g.ids.begin()+k,id)!=g.ids.begin()+k){valid=false;continue;}
                auto ped=voice::pageFields<0x30>(p+0x70,rd);
                if(!ped.template get<0>(pos)||!ped.template get<0x2c>(key)){valid=false;continue;}
                if(!pos.world().valid()){valid=false;continue;}
                ++count;
                nearest[i]=std::min(nearest[i],player.cm(pos.world()));
                Speech link{};
                if(!speech(key,link)){++incomplete;continue;}
                if(link.outer)members[speakers++]={i,id,key,p,link,player.cm(pos.world())};
            }
            Party check{};
            if(!valid||!party(i,check)||check!=g){issues|=2;++incomplete;nearest[i]=NA;}
            else if(count>=2)++pairs;
            else nearest[i]=NA;
        }
        ready=same(base+0x9dc5c30,manager)&&same(base+0xabb6918,pool);
    }
    // Convert only a current entity in this very same pool. A script
    // handle, pool slot without its generation or a coordinate is not an ID.
    bool participant(P ped,Member& m)const{
        if(!ready||!ped||ped<entities||!stride||(ped-entities)%stride)return false;
        P index=(ped-entities)/stride;
        U f{},key{};
        if(index>=0x1ffff||!rd(flags+4*index,f))return false;
        U id=U(index)|(f&0x7fe0000);
        Speech link{};
        if(entity(id)!=ped||!rd(ped+0x9c,key)||!speech(key,link)||!link.outer)return false;
        m={NA,id,key,ped,link,NA};
        return true;
    }
    bool playing(const Member& m,U j,const Identity& id)const{
        Speech check{};Pool nodes{};
        U packed=U(id.bank)|(U(id.ord)<<16);
        if(!(m.link.node==j&&entity(m.id)==m.ped&&same(m.ped+0x9c,m.component)&&
            speech(m.component,check)&&check==m.link&&packed==check.bankOrd&&
            rd(base+0x9af29f8,nodes)&&j<nodes.count&&nodes.base+P(j)*nodes.stride==id.node))return false;
        const auto node=voice::pageFields<0x18>(id.node+0x60,rd);
        U bankOrd{};
        P decoder{},clip{};
        return node.template get<8>(bankOrd)&&bankOrd==packed&&
            node.template get<0>(decoder)&&decoder==id.decoder&&
            node.template get<16>(clip)&&clip==id.clip;
    }
    P independent(const std::vector<Member>& nearby,U j,const Identity& id)const{
        const Member* only=nullptr;
        for(auto& m:nearby)if(m.link.node==j){
            if(only&&only->id!=m.id)return 0;
            only=&m;
        }
        return only&&playing(*only,j,id)&&same(base+0xabb6918,pool)?P(only->id)+1:0;
    }
    Result match(U j,const Identity& id)const{
        if(!ready)return {"npc_manager_gap"};
        if(!player.valid())return {"npc_position_gap"};
        Result r{incomplete?"npc_partial":"npc_unlinked"};
        U hits=0;
        for(U k=0;k<speakers;k++){
            auto& m=members[k];
            if(m.link.node!=j)continue;
            if(++hits>1)return {"npc_conflict"};
            Party after{};
            if(!party(m.slot,after)||after!=groups[m.slot]||!playing(m,j,id)){
                r={"npc_changed"};continue;
            }
            if(nearest[m.slot]==NA){r={"npc_no_pair",NA,m.id,NA,m.personal};continue;}
            r={incomplete?"npc_provisional":"npc_unique",m.slot,m.id,nearest[m.slot],m.personal};
        }
        return r;
    }
};
}
