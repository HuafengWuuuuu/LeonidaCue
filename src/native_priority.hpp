#pragma once
#include "game_offsets.hpp"
#include "voice_probe.hpp"
#include <unordered_set>
#include <string>
#include <limits>
namespace voice {
// Native display handles are presentation IDs, never audio IDs.
struct Native {
    int visible=-1,pending=-1;
    bool clear() const {return visible==0 && pending==0;}
    bool operator==(const Native&) const = default;
};
// Inline/heap game string created by 1bd1f0. Keep the bytes local.
// A text key or missing string cannot establish identical displayed text.
using Lines=std::unordered_set<std::string>;
template<class Reader>
void lineAt(P record,Reader& read,Lines& lines){
    Block<game_offsets::subtitle::string_span> text,check;
    constexpr P maxAddress=(std::numeric_limits<P>::max)();
    if(!record||record>maxAddress-31)return;
    if(!read(record+game_offsets::subtitle::record_text,text))return;
    B flag=text.at<B>(game_offsets::subtitle::text_flags);
    if(flag&128){
        U len=flag&127;
        if(len && len<=14 && !text.bytes[len])
            lines.emplace(reinterpret_cast<const char*>(text.bytes.data()),len);
    }else{
        U len=text.at<H>(game_offsets::subtitle::text_size);
        P p=text.at<P>(game_offsets::subtitle::text_data);
        if(!len||len>1024||!p||p>maxAddress-len||text.at<H>(game_offsets::subtitle::text_capacity)<=len)return;
        std::array<char,1025> bytes;
        bool loaded=false;
        if constexpr(requires { read(p,bytes.data(),size_t{}); }){
            // Read exactly the declared payload and its terminator. A short
            // read or page boundary keeps the original byte-by-byte checks.
            loaded=samePage(p,len+1)&&read(p,bytes.data(),len+1);
        }
        if(loaded){
            if(bytes[len]||std::memchr(bytes.data(),0,len))return;
        }else{
            for(U i=0;i<=len;++i){
                B c{};
                if(!read(p+i,c)||(!c)!=(i==len))return;
                bytes[i]=char(c);
            }
        }
        if(read(record+game_offsets::subtitle::record_text,check)&&check==text)lines.emplace(bytes.data(),len);
    }
}
template<class Reader>
void activeLine(const Block<game_offsets::subtitle::header_span>& h,U id,Reader& read,Lines& lines){
    U groups=h.at<U>(game_offsets::subtitle::group_count);
    P table=h.at<P>(game_offsets::subtitle::groups);
    if(!groups||groups>256||!table||(groups&(groups-1)))return;
    U hash=(id^(id>>16))*0x85ebca6bu;
    hash=(hash^(hash>>13))*0xc2b2ae35u;
    hash^=hash>>16;
    for(U j=0;j<groups;++j){
        P g=table+(((hash>>7)+j)&(groups-1))*game_offsets::subtitle::group_stride;
        Block<game_offsets::subtitle::group_control_bytes> flags;
        if(!read(g,flags))return;
        for(U i=0;i<game_offsets::subtitle::group_control_bytes;++i){
            if(flags.at<B>(i)!=(hash&127))continue;
            P row=g+game_offsets::subtitle::group_control_bytes+i*game_offsets::subtitle::row_stride;
            U key{};
            if(read(row,key)&&key==id){lineAt(row+game_offsets::subtitle::record_header,read,lines);return;}
        }
    }
}
template<class Reader>
Native inspect(P base,Reader read,const std::unordered_set<U>& own={},Lines* lines=nullptr){
    Lines found;
    if(lines)lines->clear();
    P manager{},again{};
    Block<game_offsets::subtitle::header_span> h,end;
    if(!read(base+game_offsets::subtitle::manager,manager)||!manager||!read(manager,h))return {};
    U categories=h.at<U>(game_offsets::subtitle::display_count),queued=h.at<U>(game_offsets::subtitle::pending_count);
    if(categories>5||queued>20)return {};
    Native n{0,0};
    for(U i=0;i<categories;++i){
        U offset=game_offsets::subtitle::display_arrays+i*game_offsets::subtitle::display_stride,count=h.at<U>(offset+game_offsets::subtitle::display_length);
        P p=h.at<P>(offset+game_offsets::subtitle::display_ids);
        if(count>256||count>h.at<U>(offset)||(count&&!p))return {};
        for(U j=0;j<count;++j){
            U id{};
            if(!read(p+4*j,id))return {};
            if(!own.contains(id)){++n.visible;if(lines)activeLine(h,id,read,found);}
        }
    }
    for(U i=0;i<queued;++i){
        U id{};
        if(!read(manager+game_offsets::subtitle::pending_rows+i*game_offsets::subtitle::row_stride,id))return {};
        if(!own.contains(id)){++n.pending;if(lines)lineAt(manager+(game_offsets::subtitle::pending_text)+i*game_offsets::subtitle::row_stride,read,found);}
    }
    if(!read(base+game_offsets::subtitle::manager,again)||again!=manager||!read(manager,end)||
       end.at<U>(game_offsets::subtitle::pending_count)!=queued||std::memcmp(h.bytes.data()+game_offsets::subtitle::display_count,end.bytes.data()+game_offsets::subtitle::display_count,game_offsets::subtitle::display_check_span))return {};
    if(lines)*lines=std::move(found);
    return n;
}
// Used per playback occurrence, with separate state per subtitle interval.
// Unknown audibility never grants permission. A newly confirmed duplicate
// retires even a previously visible line.
enum class Decision { hide,show,retain,retire };
struct CueGate {
    bool skipped{},showing{};
    Decision evaluate(Native n,const Lines& lines,const std::string& cue,bool background,
                      bool inWindow,bool consumption,bool audible){
        return update(n,background,inWindow&&!cue.empty()&&lines.contains(cue),inWindow,consumption,audible);
    }
    Decision update(Native n,bool background,bool duplicate,bool inWindow,
                    bool consumption,bool audible){
        if(duplicate || (inWindow&&!n.clear()&&!background)) skipped=true;
        bool allow=!skipped && n.clear() && inWindow && consumption && audible;
        auto d=allow?(showing?Decision::retain:Decision::show):
                     (showing?Decision::retire:Decision::hide);
        showing=allow;
        return d;
    }
};
struct Route {
    H control=0xffff;
    B channel=0xff;
    int paused=-1;
    bool operator==(const Route&) const = default;
};
// Mirror the two pause checks at 34fbd and 34fd9. These identifiers can
// be reused. Neither the control nor its pitch multiplier is a gain.
template<class Reader>
Route route(P base,P node,Reader read){
    Block<8> fields;
    P mixer{};
    if(!read(node+game_offsets::node::route_slice,fields)||!read(base+game_offsets::mixer::global,mixer)||!mixer)return {};
    Route r{fields.at<H>(game_offsets::node::route_control),fields.at<B>(game_offsets::node::route_channel),0};
    if((fields.at<B>(game_offsets::node::route_flags)&3)==3)r.paused=1;
    if(r.channel!=255){
        B paused{};
        if(r.channel>127||!read(mixer+game_offsets::mixer::channel_paused+r.channel,paused))return {};
        if(paused)r.paused=1;
    }
    if(r.control!=0xffff){
        Block<4> status;
        if(r.control>204||!read(mixer+game_offsets::mixer::control_region+game_offsets::mixer::controls+game_offsets::mixer::control_stride*r.control+game_offsets::mixer::control_state,status)||!status.at<B>(game_offsets::mixer::control_active))return {};
        if(status.at<B>(game_offsets::mixer::control_paused))r.paused=1;
    }
    return r;
}
}
