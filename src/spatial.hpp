#pragma once
#include "game_offsets.hpp"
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
        if(!stamp||index==2047||which==15||!rd(base+game_offsets::spatial::sound_pools,pools)||!pools||
           !rd(base+game_offsets::spatial::sound_stride,step)||step<game_offsets::spatial::min_sound_stride||step>65536)return 0;
        P table=pools+which*game_offsets::spatial::sound_pool_stride;
        if(!same(table+((handle>>52)&1?game_offsets::spatial::sound_stamp_secondary:game_offsets::spatial::sound_stamp_primary)+4*index,stamp)||
           !rd(table+game_offsets::spatial::sound_items,raw)||!raw)return 0;
        return raw+P(index)*step;
    }
    bool party(U i,Party& out)const{
        Block<0x90> row;
        if(!rd(manager+game_offsets::spatial::party_rows+i*game_offsets::spatial::party_stride,row))return false;
        out.state=row.at<U>(game_offsets::spatial::party_state);
        for(U k=0;k<3;k++)out.ids[k]=row.at<U>(game_offsets::spatial::party_entities+k*game_offsets::spatial::party_entity_stride);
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
        auto tables=voice::pageFields<game_offsets::spatial::component_tables_span>(base+game_offsets::spatial::component_tables,rd);
        if(!tables.template get<game_offsets::spatial::component_stride>(step)||step<=game_offsets::spatial::component_index||step>4096||
           !tables.template get<game_offsets::spatial::component_indices>(t)||!t||!tables.template get<game_offsets::spatial::component_descriptor>(desc)||!desc||
           !rd(t+2*(P(key&0x1ffff)*step+game_offsets::spatial::component_index),idx))return false;
        if(idx==0xffff)return true;
        auto descriptor=voice::pageFields<16>(desc+game_offsets::spatial::component_descriptor_items,rd);
        if(!descriptor.template get<game_offsets::spatial::descriptor_items>(items)||!items||!descriptor.template get<game_offsets::spatial::descriptor_stride>(size)||size<game_offsets::spatial::min_component_stride||size>65536||
           !rd(items+idx*size+game_offsets::spatial::component_slot_object,obj))return false;
        if(!obj)return true;
        if(!rd(obj,vt)||!vt||!same(vt+game_offsets::spatial::component_vslot,base+game_offsets::spatial::component_getter))return false;
        extension=obj+game_offsets::spatial::component_extension;
        auto ext=voice::pageFields<game_offsets::spatial::component_link_span>(extension+game_offsets::spatial::component_link_header,rd);
        if(!ext.template get<game_offsets::spatial::link_enabled>(enabled)||!ext.template get<game_offsets::spatial::link_count>(count)||count>512)return false;
        if(!(enabled&8)||!count)return true;
        if(!ext.template get<game_offsets::spatial::link_items>(links)||!links)return false;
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
        if(!rd(base+game_offsets::spatial::component_storage,storage)||!storage)return false;
        auto store=voice::pageFields<0x34>(storage,rd);
        if(!store.template get<game_offsets::spatial::storage_items>(array)||!array||
           !store.template get<game_offsets::spatial::storage_stride>(nbytes)||nbytes<8||nbytes>65536||
           !store.template get<game_offsets::spatial::storage_flags>(bits)||!bits||
           !store.template get<game_offsets::spatial::storage_mask>(required)||!rd(bits+4*U(idx),state)||(state&required)!=required||
           !rd(array+P(idx)*nbytes,out))return false;
        if(out)out+=game_offsets::spatial::component_payload;
        return true;
    }
    bool speech(U key,Speech& out)const{
        P comp{},list{};H count{};
        if(!component(key,comp))return gap(4);
        if(!comp)return true;
        auto fields=voice::pageFields<10>(comp+game_offsets::spatial::speech_item_list,rd);
        if(!fields.template get<game_offsets::spatial::speech_slice_count>(count)||count>32)return gap(8);
        if(!count)return true;
        if(!fields.template get<game_offsets::spatial::speech_slice_items>(list)||!list)return gap(8);
        // Only the direct fast predicate of 51dc740. Ambiguous slow paths
        // cannot contribute a verified link.
        B prefer{};
        for(U i=0;i<count;i++){
            P item{};B tag{};U state{};
            if(!rd(list+8*i,item)||!item||!rd(item+game_offsets::spatial::speech_tag,tag)||!rd(item+game_offsets::spatial::speech_state,state))return gap(8);
            if(!(tag&2)||state==6){
                if(state==5)return gap(16);
                continue;
            }
            if(!out.outer||!prefer){
                out.outer=item;
                if(!rd(item+game_offsets::spatial::speech_preference,prefer))return gap(8);
            }
        }
        if(!out.outer)return true;
        P type{};
        if(!same(comp+game_offsets::spatial::speech_item_count,count)||!same(comp+game_offsets::spatial::speech_item_list,list))return gap(8);
        if(!rd(out.outer+game_offsets::spatial::speech_request,out.request)||!out.request||!rd(out.request+game_offsets::spatial::speech_handle,out.handle))return gap(32);
        out.voice=sound(out.handle);
        if(!out.voice)return gap(64);
        if(!rd(out.voice+game_offsets::spatial::sound_type,type)||!type||!same(type,B(4)))return gap(128);
        auto voiceFields=voice::pageFields<0x20>(out.voice+game_offsets::spatial::sound_voice_fields,rd);
        if(!voiceFields.template get<game_offsets::spatial::sound_node_index>(out.node)||out.node>=2048||
           !voiceFields.template get<game_offsets::spatial::sound_bank_ord>(out.bankOrd))return gap(256);
        return true;
    }
    // Receiver virtual +40. Only the transformed path uses an observed result.
    U receiverDistance(P r,P station,U state,Range& detail)const{
        namespace rx=receiver;
        P vt{},fn{},ptr{};Point pos{};
        detail.reason=rx::NoGetter;
        if(!rd(r,vt)||!vt||!rd(vt+game_offsets::receiver::vtable_position,fn))return NA;
        detail.reason=rx::NoPosition;
        if(fn==base+game_offsets::receiver::position_getter||fn==base+rx::getter){
            P transform{};
            if(fn==base+rx::getter&&!rd(r+game_offsets::receiver::transform,transform))return NA;
            if(transform){
                if(vt!=base+rx::table){detail.reason=rx::Unknown;return NA;}
                detail.requested=true;
                rx::Key key{r,station,transform,0,0,state};
                auto handles=voice::pageFields<16>(r+game_offsets::receiver::sound_a,rd);
                if(!handles.template get<game_offsets::receiver::first_handle>(key.a)||!handles.template get<game_offsets::receiver::second_handle>(key.b))return NA;
                rx::Sample sample;
                detail.reason=rx::lookup(key,us()/1000,sample);
                if(detail.reason!=rx::Native)return NA;
                if(!same(r+game_offsets::receiver::transform,transform)||!same(r+game_offsets::receiver::sound_a,key.a)||!same(r+game_offsets::receiver::sound_b,key.b)){
                    detail.reason=rx::Changed;return NA;
                }
                pos={sample.xyz[0],sample.xyz[1],sample.xyz[2]};
                detail.nativeAt=sample.ms;
            }else{
                if(!rd(r+game_offsets::receiver::attached_entity,ptr))return NA;
                if(ptr){
                    Packed xyz{};
                    if(!rd(ptr+game_offsets::ped::position,xyz)||!same(r+game_offsets::receiver::attached_entity,ptr))return NA;
                    pos=xyz.world();
                }else if(!rd(r+game_offsets::receiver::position,pos))return NA;
                if(fn==base+rx::getter&&!same(r+game_offsets::receiver::transform,P(0))){detail.reason=rx::Changed;return NA;}
            }
        }else if(fn==base+game_offsets::receiver::inline_getter){
            if(!rd(r+game_offsets::receiver::position,pos))return NA;
        }else if(fn==base+game_offsets::receiver::indirect_getter){
            if(!rd(r+game_offsets::receiver::position,ptr)||!ptr||!rd(ptr,pos)||!same(r+game_offsets::receiver::position,ptr))return NA;
        }else{detail.reason=fn==base+game_offsets::receiver::zero_getter?rx::ConstantZero:rx::Unknown;return NA;}
        if(!same(r,vt)){detail.reason=rx::Changed;return NA;}
        if(!player.valid()){detail.reason=rx::NoPlayer;return NA;}
        if(!pos.valid()||!(pos.x||pos.y||pos.z)){detail.reason=rx::NoPosition;return NA;}
        U d=player.cm(pos);
        detail.reason=d==NA?rx::NoPosition:detail.nativeAt?rx::Native:rx::Direct;
        return d;
    }
    Range range(P station,U control)const{
        Range out;P list{};U size{};
        if(!station||!same(station+game_offsets::radio::station_control,H(control)))return {NA,0,1};
        auto fields=voice::pageFields<16>(station+game_offsets::radio::receivers,rd);
        if(!fields.template get<game_offsets::radio::receiver_capacity>(size)||!fields.template get<game_offsets::radio::receiver_array_count>(out.total)||out.total>size||out.total>64||
           !fields.template get<game_offsets::radio::receiver_array_list>(list)||!list)return {NA,0,1};
        out.reason=receiver::NoSignal;
        receiver::Code error=receiver::NoSignal;
        for(U i=0;i<out.total;i++){
            P r{};U state{};
            if(!rd(list+8*i,r)||!r||!same(r+game_offsets::receiver::station,station)||!rd(r+game_offsets::receiver::state,state)){
                error=receiver::Changed;++out.missing;continue;
            }
            if(!state||state==4)continue;
            bool positive=false,known=false;
            for(U off:{static_cast<unsigned>(game_offsets::receiver::sound_a),static_cast<unsigned>(game_offsets::receiver::sound_b)}){
                P h{};H level{};
                if(!rd(r+off,h))continue;
                P v=sound(h);
                if(!v||!rd(v+game_offsets::spatial::sound_level,level)||level>=0x7c00||!same(r+off,h)||sound(h)!=v)continue;
                known=true;positive|=level!=0; // positive, finite binary16
            }
            if(!known){error=receiver::NoSound;++out.missing;continue;}
            if(!positive)continue;
            ++out.positive;
            Range candidate;
            U dist=receiverDistance(r,station,state,candidate);
            out.requested|=candidate.requested;
            if(dist==NA){error=candidate.reason;++out.missing;}
            else if(!same(list+8*i,r)||!same(r+game_offsets::receiver::station,station)||!same(r+game_offsets::receiver::state,state)){
                error=receiver::Changed;++out.missing;
            }else if(dist<out.distance){
                out.distance=dist;
                out.nativeAt=candidate.nativeAt;
                out.reason=candidate.reason;
            }
        }
        if(!same(station+game_offsets::radio::receiver_count,out.total)||!same(station+game_offsets::radio::receiver_list,list)||
           !same(station+game_offsets::radio::station_control,H(control)))return {NA,0,1};
        if(out.missing)out.reason=error;
        else if(out.positive>1)out.reason=receiver::Multiple;
        return out;
    }
    void scan(){
        nearest.fill(NA);
        if(!rd(base+game_offsets::spatial::party_manager,manager)||!manager||!rd(base+game_offsets::ped::pool,pool)||!pool)return;
        auto fields=voice::pageFields<game_offsets::ped::pool_header_span>(pool,rd);
        if(!fields.template get<game_offsets::ped::pool_entities>(entities)||!entities||
           !fields.template get<game_offsets::ped::pool_stride>(stride)||stride<0xa0||stride>0x100000||
           !fields.template get<game_offsets::ped::pool_flags>(flags)||!flags||!fields.template get<game_offsets::ped::pool_mask>(mask))return;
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
                auto ped=voice::pageFields<0x30>(p+game_offsets::ped::position,rd);
                if(!ped.template get<game_offsets::ped::position_origin>(pos)||!ped.template get<game_offsets::ped::position_component>(key)){valid=false;continue;}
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
        ready=same(base+game_offsets::spatial::party_manager,manager)&&same(base+game_offsets::ped::pool,pool);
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
        if(entity(id)!=ped||!rd(ped+game_offsets::ped::component_key,key)||!speech(key,link)||!link.outer)return false;
        m={NA,id,key,ped,link,NA};
        return true;
    }
    bool playing(const Member& m,U j,const Identity& id)const{
        Speech check{};Pool nodes{};
        U packed=U(id.bank)|(U(id.ord)<<16);
        if(!(m.link.node==j&&entity(m.id)==m.ped&&same(m.ped+game_offsets::ped::component_key,m.component)&&
            speech(m.component,check)&&check==m.link&&packed==check.bankOrd&&
            rd(base+game_offsets::audio::node_pool,nodes)&&j<nodes.count&&nodes.base+P(j)*nodes.stride==id.node))return false;
        const auto node=voice::pageFields<0x18>(id.node+game_offsets::node::decoder,rd);
        U bankOrd{};
        P decoder{},clip{};
        return node.template get<game_offsets::node::decoder_bank>(bankOrd)&&bankOrd==packed&&
            node.template get<game_offsets::node::decoder_at_slice>(decoder)&&decoder==id.decoder&&
            node.template get<game_offsets::node::decoder_clip>(clip)&&clip==id.clip;
    }
    P independent(const std::vector<Member>& nearby,U j,const Identity& id)const{
        const Member* only=nullptr;
        for(auto& m:nearby)if(m.link.node==j){
            if(only&&only->id!=m.id)return 0;
            only=&m;
        }
        return only&&playing(*only,j,id)&&same(base+game_offsets::ped::pool,pool)?P(only->id)+1:0;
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
