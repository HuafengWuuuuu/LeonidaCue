#pragma once
#include "game_offsets.hpp"
#include "live_pool.hpp"
#include "cue.hpp"
#include <algorithm>

namespace lc::live_radio {
using live_pool::read;
using live_pool::Bucket;
struct Radio {
    U station{},track{},control=NA,ms=NA,duration{};
    bool trackKnown=true;
    P object{},asset{};
};
inline bool receiverActive(float value){
    // Aggregate receiver activity is a zero check only, never source dB.
    return std::isfinite(value)&&value>0;
}

struct StationTable {
    // Station control IDs belong to the station, independent of player state.
    // Snapshot the table once per scan. Only query clocks for matched resources.
    struct Slot { P object{},address{}; bool duplicate{},queried{}; Radio data{}; };
    std::array<Slot,205> slots{};
    P manager{};
    bool pendingStations{};
    bool batchControlReads=true;
    size_t maxBatchSpan=2048;
    struct Stats {
        U builds{},built{},slotsFilled{};
        U resolves{},cached{},first{};
        U native0{},native1{},native3{};
        U outOfRange{},empty{},duplicate{},inactive{},invalid{};
        P firstIdReads{},activeIdReads{};
        // Exact 0, 1–63, 64–511, 512–4095, 4096–65535, 65536+ bytes.
        std::array<P,6> idGaps{};
        P tableUs{},resolveUs{};
        U batchCalls{},batchFallback{};
        bool operator==(const Stats&) const=default;
    } stats;

    void reportStats(cue::Trace& trace){
        if(!stats.builds&&!stats.resolves)return;
        const auto s=stats;
        stats={};
        if(!trace.f&&!trace.tap)return;
        // Each event uses the existing handle/value columns, in that order.
        trace.event("radio_table_builds",{},s.builds,s.built);
        trace.event("radio_table_stats",{},s.slotsFilled,s.tableUs);
        trace.event("radio_resolve_stats",{},s.resolves,s.resolveUs);
        trace.event("radio_resolve_cache",{},s.cached,s.first);
        trace.event("radio_resolve_native_0_1",{},s.native0,s.native1);
        trace.event("radio_resolve_native_3",{},s.native3);
        trace.event("radio_resolve_range_empty",{},s.outOfRange,s.empty);
        trace.event("radio_resolve_duplicate_inactive",{},s.duplicate,s.inactive);
        trace.event("radio_resolve_invalid",{},s.invalid);
        trace.event("radio_table_first_id_reads",{},0,s.firstIdReads);
        trace.event("radio_table_active_id_reads",{},0,s.activeIdReads);
        for(U i=0;i<s.idGaps.size();++i)trace.event("radio_table_id_gap",{},i,s.idGaps[i]);
        if(s.batchCalls||s.batchFallback)trace.event("radio_table_batch_reads",{},s.batchCalls,s.batchFallback);
    }
    // Invalidate even a failed snapshot every scan. No clocks cross a scan boundary.
    void stations(){
        pendingStations=true;manager=0;
    }
    template<bool Diagnose>
    void readControls(const Block<0x800>& table,U count,std::array<H,256>& ids,auto reader){
        struct Entry { P address; U index; };
        std::array<Entry,256> entries;
        U size{};
        ids.fill(0xffff);
        const auto single=[&](P address,U index){
            H id{};
            if(reader(address,&id,sizeof id))ids[index]=id;
        };
        for(U i=0;i<count;++i){
            const P object=table.at<P>(8*i);
            if(!object)continue;
            entries[size++]={object+game_offsets::radio::station_control,i};
        }
        // Sort by page, retaining the original order within each page for fallback.
        std::sort(entries.begin(),entries.begin()+size,[](const Entry& a,const Entry& b){
            const P pageA=a.address>>12,pageB=b.address>>12;
            return pageA==pageB?a.index<b.index:pageA<pageB;
        });
        B bytes[4096];
        for(U first=0;first<size;){
            const P page=entries[first].address>>12;
            P low=entries[first].address,high{};
            U end=first,withinPage{};
            while(end<size&&(entries[end].address>>12)==page){
                const P address=entries[end].address;
                if(voice::samePage(address,sizeof(H))){
                    low=std::min(low,address);
                    high=std::max(high,address);
                    ++withinPage;
                }
                ++end;
            }
            bool loaded=false;
            if(withinPage>1&&high-low+sizeof(H)<=maxBatchSpan){
                if constexpr(Diagnose)++stats.batchCalls;
                loaded=reader(low,bytes,high-low+sizeof(H));
                if constexpr(Diagnose)stats.batchFallback+=!loaded;
            }
            for(U j=first;j<end;++j){
                const auto [address,index]=entries[j];
                if(loaded&&address<=high)std::memcpy(&ids[index],bytes+(address-low),sizeof(H));
                else single(address,index);
            }
            first=end;
        }
    }
    template<bool Diagnose=false>
    void ensureStations(P base,U& failures){
        if(!pendingStations)return;
        P began{};
        if constexpr(Diagnose){began=live_pool::profileUs();++stats.builds;}
        pendingStations=false;slots.fill({});
        P mgr{},vt{};U count{};
        Block<0x800> table;
        if(!read<Bucket::RadioTable>(base+game_offsets::radio::manager,mgr)||!read<Bucket::RadioTable>(mgr,vt)||vt!=base+game_offsets::radio::manager_vtable||
           !read<Bucket::RadioTable>(mgr+game_offsets::radio::station_count,count)||!count||count>256||!read<Bucket::RadioTable>(mgr+game_offsets::radio::station_table,table)){
            ++failures;
            if constexpr(Diagnose)stats.tableUs+=live_pool::profileUs()-began;
            return;
        }
        manager=mgr;
        std::array<H,256> ids;
        if(batchControlReads)readControls<Diagnose>(table,count,ids,live_pool::readBytes<Bucket::RadioTable>);
        P priorId{};
        for(U i=0;i<count;i++){
            P st=table.at<P>(8*i);H id{};
            if constexpr(Diagnose){
                if(st){
                    ++stats.firstIdReads;
                    const P address=st+game_offsets::radio::station_control;
                    if(priorId){
                        const P gap=address>=priorId?address-priorId:priorId-address;
                        ++stats.idGaps[gap==0?0:gap<64?1:gap<512?2:gap<4096?3:gap<65536?4:5];
                    }
                    priorId=address;
                }else priorId=0;
            }
            if(!st)continue;
            if(batchControlReads)id=ids[i];
            else if(!read<Bucket::RadioTable>(st+game_offsets::radio::station_control,id))continue;
            if(id>=slots.size())continue;
            auto& x=slots[id];
            if(x.object){x.duplicate=true;continue;}
            x.object=st;x.address=mgr+game_offsets::radio::station_table+8*i;
            if constexpr(Diagnose)++stats.slotsFilled;
        }
        if constexpr(Diagnose){++stats.built;stats.tableUs+=live_pool::profileUs()-began;}
    }
    template<bool Diagnose=false>
    Radio resolveStation(P base,U& failures,U ctrl,auto one){
        // Resolver time includes any lazy snapshot it triggers.
        P began{};
        if constexpr(Diagnose){began=live_pool::profileUs();++stats.resolves;}
        auto finish=[&](Radio result,U Stats::*native,U Stats::*reason=nullptr){
            if constexpr(Diagnose){
                ++(stats.*native);
                if(reason)++(stats.*reason);
                stats.resolveUs+=live_pool::profileUs()-began;
            }
            return result;
        };
        if(ctrl>=slots.size())return finish({},&Stats::native0,&Stats::outOfRange);
        ensureStations<Diagnose>(base,failures);
        auto& x=slots[ctrl];
        if(!x.object||x.duplicate)
            return finish({},&Stats::native0,Diagnose&&x.object?&Stats::duplicate:&Stats::empty);
        if(x.queried)return finish(x.data,&Stats::native0,&Stats::cached);
        x.queried=true;
        if constexpr(Diagnose)++stats.first;
        Block<0x640> st;
        P check{},asset{};U station{},currentStation{};H id{};
        bool inactive{};
        if(!read<Bucket::RadioTable>(x.object,st)||st.at<H>(game_offsets::radio::station_control)!=ctrl||
           (inactive=!receiverActive(st.at<float>(game_offsets::radio::station_gain)))||
           !(asset=st.at<P>(game_offsets::radio::station_asset))||!read<Bucket::RadioTable>(asset+game_offsets::radio::asset_id,station)||!station||station==NA)
            return finish({},&Stats::native0,Diagnose&&inactive?&Stats::inactive:&Stats::invalid);
        Radio r{station,one(0x82c12348be8ef532ull,{station}),ctrl};
        auto native=&Stats::native1;
        if(r.track==NA){r.track=0;r.trackKnown=false;}
        if(r.track){
            float t=std::bit_cast<float>(one(0x9f04fc8ddb7dc4caull,{station}));
            float d=std::bit_cast<float>(one(0xbd161dcea2827a85ull,{station}));
            if constexpr(Diagnose)native=&Stats::native3;
            if(t>=0&&t<d&&d<86400){r.ms=U(t*1000);r.duration=U(d*1000);}
        }
        const auto recheckFields=[&]{
            if constexpr(Diagnose)++stats.activeIdReads;
            const P address=x.object+game_offsets::radio::station_control;
            constexpr size_t assetOffset=game_offsets::radio::station_asset-game_offsets::radio::station_control;
            constexpr size_t span=assetOffset+sizeof(P);
            if(batchControlReads&&voice::samePage(address,span)){
                Block<span> fields;
                if constexpr(Diagnose)++stats.batchCalls;
                if(read<Bucket::RadioTable>(address,fields))
                    return fields.at<H>(0)==ctrl&&fields.at<P>(assetOffset)==asset;
                if constexpr(Diagnose)++stats.batchFallback;
            }
            return read<Bucket::RadioTable>(address,id)&&id==ctrl&&
                   read<Bucket::RadioTable>(address+assetOffset,check)&&check==asset;
        };
        if(!read<Bucket::RadioTable>(base+game_offsets::radio::manager,check)||check!=manager||!read<Bucket::RadioTable>(x.address,check)||check!=x.object||
           !recheckFields()||
           !read<Bucket::RadioTable>(asset+game_offsets::radio::asset_id,currentStation)||currentStation!=station)
            return finish({},native,&Stats::invalid);
        r.object=x.object;r.asset=asset;
        return finish(x.data=r,native);
    }
};

inline bool stem(P banks,P node,P now,const Block<game_offsets::node::snapshot_span>& n,auto& readMeta,Frame& f){
    auto& id=f.id;
    id.node=id.voice=node;id.bank=n.at<H>(game_offsets::node::bank);id.ord=n.at<H>(game_offsets::node::ordinal);
    id.clip=n.at<P>(game_offsets::node::clip);id.decoder=n.at<P>(game_offsets::node::decoder);
    id.length=n.at<U>(game_offsets::node::length);id.rate=n.at<H>(game_offsets::node::rate);
    f.channels=n.at<H>(game_offsets::node::channels);f.sample=n.at<U>(game_offsets::node::sample);
    if(!id.clip||!id.decoder||id.bank>=32768||id.ord!=1||!id.rate||
       !id.length||f.sample>=id.length||!f.channels||f.channels>2)return false;
    Block<32> fmt;Block<24> refs;Block<16> header;U word{},index{};P resource{},clip{};
    P bank=banks+P(id.bank)*game_offsets::bank::stride+game_offsets::bank::resource;
    if(!readMeta(id.clip,fmt)||fmt.at<B>(game_offsets::clip::format_codec)!=11||fmt.at<B>(game_offsets::clip::format_channels)!=f.channels||
       fmt.at<H>(game_offsets::clip::format_rate)!=id.rate||fmt.at<U>(game_offsets::clip::format_samples)!=id.length||
       !readMeta(bank,id.resource)||!readMeta(id.resource+game_offsets::bank::directory_refs,refs)||!readMeta(refs.at<P>(game_offsets::bank::header_ptr),header)||
       header.at<U>(game_offsets::bank::magic)!=0x54414441||header.at<B>(game_offsets::bank::layout)!=0x25||header.at<U>(game_offsets::bank::stream_count)!=2||
       !readMeta(refs.at<P>(game_offsets::bank::stream_words)+4,word)||!readMeta(bank,resource)||resource!=id.resource)return false;
    auto end=voice::pageFields<16>(node+game_offsets::node::bank,readMeta);
    if(!end.template get<game_offsets::node::bank_clip>(clip)||clip!=id.clip||!end.template get<game_offsets::node::bank_at_slice>(index)||index!=n.at<U>(game_offsets::node::bank))return false;
    f.total=n.at<P>(game_offsets::node::total_samples);
    id.stream=word&0x1fffffff;
    f.enabled=f.source=true;f.ms=now;return true;
}
inline cue::Key key(const Frame& f,bool layered){
    auto& id=f.id;cue::Key k{};
    if(!layered)memcpy(k.dir,id.dir.bytes.data(),40);
    k.ordinal=id.ord;k.stream=id.stream;k.samples=id.length;k.rate=id.rate;
    k.extent=layered?f.channels:id.size;k.layout=layered?37:2;
    return k;
}

inline U sourceClock(const Frame& f,bool layered){
    // ADAT stems count interleaved samples, including both stereo channels.
    return U(P(f.sample)*1000/(P(f.id.rate)*(layered?f.channels:1)));
}
inline bool usesStationClock(bool layered,const cue::Entry& entry,const Radio& r){
    return layered&&entry.track&&r.track==entry.track&&r.ms!=NA;
}
}
