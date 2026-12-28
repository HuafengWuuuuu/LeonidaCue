#pragma once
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
    Block<16> text,check;
    constexpr P maxAddress=(std::numeric_limits<P>::max)();
    if(!record||record>maxAddress-31)return;
    if(!read(record+16,text))return;
    B flag=text.at<B>(15);
    if(flag&128){
        U len=flag&127;
        if(len && len<=14 && !text.bytes[len])
            lines.emplace(reinterpret_cast<const char*>(text.bytes.data()),len);
    }else{
        U len=text.at<H>(8);
        P p=text.at<P>(0);
        if(!len||len>1024||!p||p>maxAddress-len||text.at<H>(10)<=len)return;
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
        if(read(record+16,check)&&check==text)lines.emplace(bytes.data(),len);
    }
}
template<class Reader>
void activeLine(const Block<0x118>& h,U id,Reader& read,Lines& lines){
    U groups=h.at<U>(0x58);
    P table=h.at<P>(0x60);
    if(!groups||groups>256||!table||(groups&(groups-1)))return;
    U hash=(id^(id>>16))*0x85ebca6bu;
    hash=(hash^(hash>>13))*0xc2b2ae35u;
    hash^=hash>>16;
    for(U j=0;j<groups;++j){
        P g=table+(((hash>>7)+j)&(groups-1))*0x710;
        Block<16> flags;
        if(!read(g,flags))return;
        for(U i=0;i<16;++i){
            if(flags.at<B>(i)!=(hash&127))continue;
            P row=g+16+i*0x70;
            U key{};
            if(read(row,key)&&key==id){lineAt(row+16,read,lines);return;}
        }
    }
}
template<class Reader>
Native inspect(P base,Reader read,const std::unordered_set<U>& own={},Lines* lines=nullptr){
    Lines found;
    if(lines)lines->clear();
    P manager{},again{};
    Block<0x118> h,end;
    if(!read(base+0xab7eca0,manager)||!manager||!read(manager,h))return {};
    U categories=h.at<U>(4),queued=h.at<U>(0x114);
    if(categories>5||queued>20)return {};
    Native n{0,0};
    for(U i=0;i<categories;++i){
        U offset=8+i*16,count=h.at<U>(offset+4);
        P p=h.at<P>(offset+8);
        if(count>256||count>h.at<U>(offset)||(count&&!p))return {};
        for(U j=0;j<count;++j){
            U id{};
            if(!read(p+4*j,id))return {};
            if(!own.contains(id)){++n.visible;if(lines)activeLine(h,id,read,found);}
        }
    }
    for(U i=0;i<queued;++i){
        U id{};
        if(!read(manager+0x120+i*0x70,id))return {};
        if(!own.contains(id)){++n.pending;if(lines)lineAt(manager+0x130+i*0x70,read,found);}
    }
    if(!read(base+0xab7eca0,again)||again!=manager||!read(manager,end)||
       end.at<U>(0x114)!=queued||std::memcmp(h.bytes.data()+4,end.bytes.data()+4,84))return {};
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
    if(!read(node+0x32,fields)||!read(base+0xa924088,mixer)||!mixer)return {};
    Route r{fields.at<H>(2),fields.at<B>(5),0};
    if((fields.at<B>(6)&3)==3)r.paused=1;
    if(r.channel!=255){
        B paused{};
        if(r.channel>127||!read(mixer+0x3ce10+r.channel,paused))return {};
        if(paused)r.paused=1;
    }
    if(r.control!=0xffff){
        Block<4> status;
        if(r.control>204||!read(mixer+0x1660+0x3030+0x468*r.control+0x460,status)||!status.at<B>(0))return {};
        if(status.at<B>(2))r.paused=1;
    }
    return r;
}
}
