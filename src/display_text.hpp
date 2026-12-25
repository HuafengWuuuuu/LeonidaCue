#pragma once
#include "capture_snapshot.hpp"
#include "hud.hpp"
#include "cue.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>

namespace caption {
struct CaptionRow {
    uint64_t token{},until{};
    uint32_t kind{};
    std::string text;
    size_t prefix{};
    uint32_t rgb=0xffffff;
    std::string plain,next;
    uint32_t track{},station{},cue{};
    capture::ObservationSnapshot observation;
    bool operator==(const CaptionRow&)const=default;
    bool samePresentation(const CaptionRow& other)const{
        return std::tie(token,until,kind,text,prefix,rgb,plain,next,track,station,cue)==
            std::tie(other.token,other.until,other.kind,other.text,other.prefix,other.rgb,
                     other.plain,other.next,other.track,other.station,other.cue);
    }
};

inline std::string bodyText(const cue::Choice& c){
    if(c.kind==3)return c.text;
    if(!c.plain.empty())return c.plain;
    auto marker=c.text.find("~s~");
    return marker==std::string::npos?c.text:c.text.substr(marker+3);
}

inline CaptionRow format(const cue::Choice& c,uint64_t until,char letter=0,bool includeSpeaker=true){
    CaptionRow row{c.token,until,c.kind,c.text};
    row.plain=c.plain;
    if(!includeSpeaker&&c.kind!=3){
        row.text=bodyText(c);
        row.prefix=0;
        row.rgb=0xffffff;
        return row;
    }
    if(c.kind==3||!c.text.starts_with("~HC_0x"))return row;
    auto marker=c.text.find('~',1),reset=c.text.find("~s~");
    if(marker==std::string::npos||reset==std::string::npos||reset<=marker+1)return row;
    row.prefix=reset-marker-1;
    row.text=c.text.substr(marker+1,row.prefix)+c.text.substr(reset+3);
    // Native color keys are palette identifiers, not RGB values.
    static constexpr uint32_t people[]{0x71ddff,0xffacde,0x94efb2,0xffd286,0xc6acff,0x82f1e7};
    if(c.kind==1)row.rgb=letter>='A'&&letter<='Z'?people[(letter-'A')%6]:0x71ddff;
    else if(c.kind==2)row.rgb=0x82f1e7;
    else if(row.text.starts_with("调度"))row.rgb=0xffd16a;
    else if(row.text.starts_with("机组警员:"))row.rgb=0xffab63;
    else if(row.text.starts_with("军方:"))row.rgb=0xc1d67d;
    else row.rgb=0xff8985;
    return row;
}
inline CaptionRow formatCurrent(const Layout& anchors,const cue::Choice& c,uint64_t until,char letter,
                                bool includeSpeaker,bool showMusicTitle,
                                const capture::ObservationSnapshot& observation={}){
    auto row=format(c,until,letter,includeSpeaker);
    row.observation=observation;
    // Music uses a two-line custom/notification layout.  Keep the title
    // as the label run so it follows the lane alignment and uses the
    // music speaker color, while the lyric line remains white.
    if(c.kind==3&&showMusicTitle&&(anchors[3].custom||anchors[3].notification)){
        if(auto split=row.text.find('\n');split!=std::string::npos&&split){
            row.prefix=split;
            row.rgb=0x82f1e7;
        }
    }
    if(c.kind<4&&anchors[c.kind].custom){
        const auto& style=anchors[c.kind];
        if(c.kind==3){
            row.track=c.track;row.station=c.station;row.cue=c.cue;
            // Strip only LC's wrapper. Keep the title and source punctuation intact.
            auto start=row.prefix?row.prefix+1:0;
            std::string_view lyric(row.text);lyric.remove_prefix(start);
            if(lyric.starts_with("♪ ")&&lyric.ends_with(" ♪")&&lyric.size()>=8){
                row.text.resize(row.text.size()-4);row.text.erase(start,4);
            }
            if(style.rolling&&!c.next.empty()){
                row.next=c.next;
                if(style.bilingual&&!c.nextOriginal.empty()&&c.nextOriginal!=c.next)row.next+="\n"+c.nextOriginal;
            }
        }
        if(style.bilingual&&!c.original.empty()&&c.original!=c.plain)row.text+="\n"+c.original;
    }
    return row;
}
inline Line example(unsigned kind,bool includeSpeaker){
    static const caption::Line samples[]{
        {0,L"调度中心: 附近有巡逻车吗？",5,0xffd16a},
        {0,L"路人 A: 晚上一起去海边吗？",5,0x71ddff},
        {0,L"电台: 接下来请欣赏",3,0x82f1e7},
        {0,L"歌曲名称\n沿着海岸一路向南",4,0x82f1e7}};
    auto line=samples[kind];
    // Music titles are part of the lyric presentation and remain visible
    // even when the three dialogue speaker labels are hidden.
    if(!includeSpeaker&&line.prefix&&kind!=3){
        line.text.erase(0,line.prefix+1);
        line.prefix=0;
        line.rgb=0xffffff;
    }
    return line;
}
}
