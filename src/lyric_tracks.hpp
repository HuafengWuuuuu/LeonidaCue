#pragma once

#include "display_fields.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace caption {
enum class LyricTrack { Chinese, Original };

struct LyricClock {
    // Source position is on the adjusted lyric timeline.
    uint32_t sourcePositionMs{},lineStartMs{},lineEndMs{};
    uint64_t observedMs{};
    bool playing{};

    uint32_t elapsedMs(uint64_t now)const{
        if(lineEndMs<=lineStartMs)return 0;
        const auto span=lineEndMs-lineStartMs;
        const auto elapsed=std::clamp(sourcePositionMs,lineStartMs,lineEndMs)-lineStartMs;
        const auto advance=playing&&now>observedMs?now-observedMs:0;
        return elapsed+uint32_t(std::min<uint64_t>(advance,span-elapsed));
    }
    uint32_t timelineMs(uint64_t now)const{
        return sourcePositionMs<lineStartMs?sourcePositionMs:lineStartMs+elapsedMs(now);
    }
    bool operator==(const LyricClock&)const=default;
};

struct LyricPolicy {
    int language;
    PrimaryTrack primary;
    bool strictOriginal{};
    bool filterStaffLines{};
    bool operator==(const LyricPolicy&)const=default;

    LyricPolicy effective(bool folia)const{
        return folia?LyricPolicy{Dual,PrimaryTrack::OriginalFirst,false,filterStaffLines}:*this;
    }
};

inline constexpr std::string_view musicNoteStart="♪ ",musicNoteEnd=" ♪";
inline bool hasMusicNotes(std::string_view text){
    return text.size()>=musicNoteStart.size()+musicNoteEnd.size()&&
        text.starts_with(musicNoteStart)&&text.ends_with(musicNoteEnd);
}
inline std::string_view withoutMusicNotes(std::string_view text){
    if(!hasMusicNotes(text))return text;
    text.remove_prefix(musicNoteStart.size());
    text.remove_suffix(musicNoteEnd.size());
    return text;
}

inline std::string_view trimLyric(std::string_view text){
    const auto begin=text.find_first_not_of(" \t\r\n");
    if(begin==text.npos)return {};
    return text.substr(begin,text.find_last_not_of(" \t\r\n")-begin+1);
}

inline bool isStaffOrPlaceholder(std::string_view text){
    text=trimLyric(text);
    if(text.empty())return true;
    const auto colon=text.find(':');
    const auto wideColon=text.find("：");
    const auto separator=std::min(colon,wideColon);
    if(separator!=text.npos){
        std::string label(trimLyric(text.substr(0,separator)));
        for(auto& ch:label)if(ch>='A'&&ch<='Z')ch=char(ch-'A'+'a');
        constexpr std::string_view credits[]{
            "词","曲","作词","填词","作曲","作词/作曲","词曲","编曲","混音","制作","制作人","监制","录音","母带","和声",
            "lyrics","lyricist","composer","composition","arrangement","arranger","mixing","mixed by",
            "producer","produced by","production","written by","music by","engineer","mastering","credits","staff"
        };
        if(std::ranges::find(credits,label)!=std::end(credits))return true;
    }
    const int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),nullptr,0);
    if(count<=0)return false;
    std::wstring wide(count,L'\0');
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),wide.data(),count))return false;
    std::vector<WORD> types(count);
    return GetStringTypeW(CT_CTYPE1,wide.data(),count,types.data())&&
        std::ranges::none_of(types,[](WORD type){return type&(C1_ALPHA|C1_DIGIT);});
}

struct LyricBand {
    std::string_view text;
    LyricTrack track{};
};
struct LyricTracks {
    LyricBand first,second;
    bool hasTranslation{};
};

inline LyricTracks selectLyricTracks(std::string_view chinese,std::string_view original,LyricPolicy policy){
    chinese=trimLyric(withoutMusicNotes(trimLyric(chinese)));
    original=trimLyric(withoutMusicNotes(trimLyric(original)));
    if(policy.filterStaffLines){
        if(isStaffOrPlaceholder(chinese))chinese={};
        if(isStaffOrPlaceholder(original))original={};
    }
    const LyricBand translated{chinese,LyricTrack::Chinese},source{original,LyricTrack::Original};
    const bool hasTranslation=!chinese.empty()&&!original.empty()&&chinese!=original;
    if(policy.language==Chinese)return {translated,{},hasTranslation};
    if(policy.language==Original){
        return {original.empty()&&!policy.strictOriginal?translated:source,{},hasTranslation};
    }
    if(original.empty())return {translated,{},hasTranslation};
    if(!hasTranslation){
        const auto single=!chinese.empty()&&policy.primary==PrimaryTrack::ChineseFirst?translated:source;
        return {single,{},false};
    }
    if(policy.primary==PrimaryTrack::OriginalFirst)return {source,translated,true};
    return {translated,source,true};
}
}
