#pragma once
#include "capture_snapshot.hpp"
#include "hud.hpp"
#include "cue.hpp"
#include "overhead.hpp"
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
    size_t originalAt{},nextOriginalAt{};
    bool firstOriginal{},nextFirstOriginal{};
    LyricClock clock;
    std::shared_ptr<const cue::LyricWindow> lyricWindow;
    std::optional<LyricPolicy> lyricPolicy;
    int lyricNotes{};
    bool lyricOverlay{};
    std::string overlayPrimary,overlayTranslation;
    std::string bottomTranslation;
    bool operator==(const CaptionRow&)const=default;
    bool samePresentation(const CaptionRow& other)const{
        return until==other.until&&plain==other.plain&&clock==other.clock&&sameLineSource(*this,other);
    }
    friend bool sameLineSource(const CaptionRow&,const CaptionRow&);
};

struct OverheadRow {
    CaptionRow row;
    lc::overhead::SlotSnapshot slot;
    bool operator==(const OverheadRow&)const=default;
};

inline bool sameLineSource(const CaptionRow& a,const CaptionRow& b){
    return std::tie(a.token,a.kind,a.text,a.prefix,a.rgb,a.next,a.track,a.station,a.cue,a.originalAt,
                    a.nextOriginalAt,a.firstOriginal,a.nextFirstOriginal,a.lyricWindow,a.lyricPolicy,a.lyricNotes,a.lyricOverlay,
                    a.overlayPrimary,a.overlayTranslation,a.bottomTranslation)==
           std::tie(b.token,b.kind,b.text,b.prefix,b.rgb,b.next,b.track,b.station,b.cue,b.originalAt,
                    b.nextOriginalAt,b.firstOriginal,b.nextFirstOriginal,b.lyricWindow,b.lyricPolicy,b.lyricNotes,b.lyricOverlay,
                    b.overlayPrimary,b.overlayTranslation,b.bottomTranslation);
}

inline std::wstring wideLyric(std::string_view text){
    if(text.empty())return {};
    const auto n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),nullptr,0);
    if(n<=0)return {};
    std::wstring result(n,L'\0');
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),result.data(),n))return {};
    return result;
}
inline std::shared_ptr<const LyricPresentation> convertLyricPresentation(const CaptionRow& row);

inline std::optional<Line> toLine(const CaptionRow& row){
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,row.text.data(),int(row.text.size()),nullptr,0);
    if(n<=0)return {};
    Line line{row.token,std::wstring(n,L'\0'),0,row.rgb};
    if(!MultiByteToWideChar(CP_UTF8,0,row.text.data(),int(row.text.size()),line.text.data(),n))return {};
    const auto wideOffset=[](const std::string& text,size_t offset)->size_t{
        return offset&&offset<=text.size()
            ?MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(offset),nullptr,0):0;
    };
    line.prefix=wideOffset(row.text,row.prefix);
    line.originalAt=wideOffset(row.text,row.originalAt);
    line.music=row.kind==3;
    line.firstOriginal=row.firstOriginal;line.nextFirstOriginal=row.nextFirstOriginal;
    line.clock=row.clock;
    if(row.lyricPolicy)line.lyricPresentation=convertLyricPresentation(row);
    line.bottomTranslation=row.bottomTranslation;
    line.track=row.track;line.station=row.station;line.cue=row.cue;
    if(row.kind==3&&!row.next.empty()){
        int length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,row.next.data(),int(row.next.size()),nullptr,0);
        if(length){
            line.next.resize(length);
            MultiByteToWideChar(CP_UTF8,0,row.next.data(),int(row.next.size()),line.next.data(),length);
            line.nextOriginalAt=wideOffset(row.next,row.nextOriginalAt);
        }
    }
    return line;
}

inline std::string bodyText(const cue::Choice& c){
    if(c.kind==3)return c.text;
    if(!c.plain.empty())return c.plain;
    auto marker=c.text.find("~s~");
    return marker==std::string::npos?c.text:c.text.substr(marker+3);
}

inline CaptionRow formatText(const cue::Choice& c,uint64_t until,char letter,std::string text){
    CaptionRow row{c.token,until,c.kind,std::move(text)};
    if(c.kind==3)row.clock={c.position,c.start,c.end,c.observedMs,c.playing};
    row.plain=c.plain;
    if(c.kind==3||!row.text.starts_with("~HC_0x"))return row;
    auto marker=row.text.find('~',1),reset=row.text.find("~s~");
    if(marker==std::string::npos||reset==std::string::npos||reset<=marker+1)return row;
    row.prefix=reset-marker-1;
    row.text=row.text.substr(marker+1,row.prefix)+row.text.substr(reset+3);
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
inline CaptionRow format(const cue::Choice& c,uint64_t until,char letter=0,bool includeSpeaker=true){
    return formatText(c,until,letter,includeSpeaker?c.text:bodyText(c));
}
inline std::string withMusicNotes(const std::string& text){
    if(text.empty()||hasMusicNotes(text))return text;
    return "♪ "+text+" ♪";
}
struct TextLines {
    std::string first,second;
    LyricTrack firstTrack{},secondTrack{};
    bool hasTranslation{};
    std::string joined(std::string_view separator)const{
        if(second.empty())return first;
        return first+std::string(separator)+second;
    }
};
inline bool hasSelectedLanguage(const cue::Choice& c,int language){
    return language!=Original||!c.original.empty()||!c.text.empty();
}
inline TextLines dialogueLines(const cue::Choice& c,int language,bool includeSpeaker){
    if(!hasSelectedLanguage(c,language))return {};
    if(language==Original&&c.original.empty())
        return {includeSpeaker||!c.text.starts_with("~HC_0x")?c.text:bodyText(c),{}};
    if(language==Original){
        std::string first;
        if(includeSpeaker&&c.text.starts_with("~HC_0x")){
            if(auto end=c.text.find("~s~");end!=std::string::npos){
                end+=3;
                if(end<c.text.size()&&c.text[end]==' ')++end;
                first=c.text.substr(0,end);
            }
        }
        return {first+c.original,{}};
    }
    auto body=bodyText(c);
    auto second=language==Dual&&c.original!=body?c.original:std::string{};
    return {includeSpeaker?c.text:std::move(body),std::move(second)};
}
inline TextLines lyricLines(std::string_view chinese,std::string_view original,LyricPolicy policy,int notes){
    const auto tracks=selectLyricTracks(chinese,original,policy);
    const auto decorate=[&](LyricBand band){
        const int mask=band.track==LyricTrack::Original?2:1;
        return notes&mask?withMusicNotes(std::string(band.text)):std::string(band.text);
    };
    return {decorate(tracks.first),decorate(tracks.second),tracks.first.track,tracks.second.track,tracks.hasTranslation};
}
inline std::shared_ptr<const LyricPresentation> convertLyricPresentation(const CaptionRow& row){
    auto result=std::make_shared<LyricPresentation>();
    result->overlayPrimary=row.overlayPrimary;
    result->overlayTranslation=row.overlayTranslation;
    if(!row.lyricWindow)return result;
    result->current=row.lyricWindow->current;
    for(const auto& input:row.lyricWindow->lines){
        const auto bands=lyricLines(input.chinese,input.original,*row.lyricPolicy,row.lyricNotes);
        LyricDisplayCue output{input.cue,input.start,input.end,wideLyric(bands.first),
                               row.lyricOverlay?std::wstring{}:wideLyric(bands.second),
                               bands.firstTrack,bands.secondTrack};
        const auto& words=bands.firstTrack==LyricTrack::Original?input.originalWords:input.chineseWords;
        for(const auto& word:words)output.firstWords.push_back({word.text,word.start,word.end});
        result->lines.push_back(std::move(output));
    }
    return result;
}
inline int lyricTitleMask(const TextLines& lines,int title){
    if(lines.second.empty())return int(title!=0);
    const auto visible=[&](LyricTrack track){return (title&(track==LyricTrack::Original?2:1))!=0;};
    return int(visible(lines.firstTrack))|(int(visible(lines.secondTrack))<<1);
}
inline Line example(unsigned kind,bool includeSpeaker,bool showMusicNotes=true){
    static const caption::Line samples[]{
        {0,L"调度中心: 附近有巡逻车吗？",5,0xffd16a},
        {0,L"路人 A: 晚上一起去海边吗？",5,0x71ddff},
        {0,L"电台: 接下来请欣赏",3,0x82f1e7},
        {0,L"歌曲名称\n沿着海岸一路向南",4,0x82f1e7}};
    auto line=samples[kind];
    line.music=kind==3;
    if(kind==3&&showMusicNotes)line.text=L"歌曲名称\n♪ 沿着海岸一路向南 ♪";
    // Music titles are part of the lyric presentation and remain visible
    // even when the three dialogue speaker labels are hidden.
    if(!includeSpeaker&&line.prefix&&kind!=3){
        line.text.erase(0,line.prefix+1);
        line.prefix=0;
        line.rgb=0xffffff;
    }
    return line;
}

inline Line editorExample(unsigned kind,bool speaker,int language,bool rolling,int title,int notes,
                          PrimaryTrack primary=PrimaryTrack::OriginalFirst){
    auto line=example(kind,speaker,false);
    static constexpr const wchar_t* original[]{
        L"Any units nearby?",L"Beach tonight?",L"Coming up next",L"South along the coast"};
    if(kind==3){
        auto body=line.text.substr(line.prefix+1);
        if(title)line.text.resize(line.prefix+1);
        else{line.text.clear();line.prefix=0;}
        const auto appendLyrics=[&](std::wstring& dest,size_t& originalAt,bool& firstOriginal,
                                    std::wstring chinese,std::wstring english){
            if(notes&1)chinese=L"♪ "+chinese+L" ♪";
            if(notes&2)english=L"♪ "+english+L" ♪";
            firstOriginal=language==Original||(language==Dual&&primary==PrimaryTrack::OriginalFirst);
            dest+=firstOriginal?english:chinese;
            if(language==Dual){
                originalAt=dest.size()+1;
                dest+=L"\n"+(firstOriginal?chinese:english);
            }
        };
        appendLyrics(line.text,line.originalAt,line.firstOriginal,std::move(body),original[kind]);
        if(rolling)appendLyrics(line.next,line.nextOriginalAt,line.nextFirstOriginal,L"沿途亮起灯光",L"The lights come on");
    }else if(language==Original){
        line.text.resize(line.prefix?line.prefix+1:0);
        line.text+=original[kind];
    }else if(language==Dual){
        line.originalAt=line.text.size()+1;
        line.text+=L"\n";
        line.text+=original[kind];
    }
    return line;
}

inline Line editorLyricExample(const Anchor& anchor,int title,int notes,uint64_t now){
    const auto policy=anchor.lyricPolicy(false);
    auto line=editorExample(3,true,policy.language,anchor.rollsLyrics2D(),title,notes,policy.primary);
    auto context=std::make_shared<LyricPresentation>();
    const std::pair<std::string_view,std::string_view> phrases[]{
        {"天色慢慢暗下","The evening sky grows dim"},
        {"街角依然明亮","The corner stays bright"},
        {"沿着海岸一路向南","South along the coast"},
        {"沿途亮起灯光","The lights come on"},
        {"晚风吹过车窗","The breeze drifts through"}
    };
    const auto elapsed=uint32_t(now%3800);
    context->current=2;
    for(size_t i=0;i<std::size(phrases);++i){
        const auto [chinese,original]=phrases[i];
        const auto bands=lyricLines(chinese,original,policy,notes);
        const auto start=uint32_t(i)*3800;
        context->lines.push_back({uint32_t(i),start,start+3800,wideLyric(bands.first),wideLyric(bands.second),
                                  bands.firstTrack,bands.secondTrack});
        if(i==context->current&&anchor.monet2D){
            context->overlayPrimary=bands.first;
            context->overlayTranslation=bands.second;
        }
    }
    if(anchor.monet2D&&line.originalAt){
        line.text.resize(line.originalAt-1);
        line.originalAt=0;line.next.clear();line.nextOriginalAt=0;
    }
    line.token=UINT64_MAX;line.cue=uint32_t(context->current);
    const auto& current=*context->active();
    line.clock={current.start+elapsed,current.start,current.end,now,true};
    line.lyricPresentation=std::move(context);
    return line;
}

// Line owns the per-band opacity used by rasterization and its draw alpha.
inline void applyTextStyle(Line& line,const Anchor& style,bool useSubStyles=true){
    line.opacity=style.opacity;
    if(useSubStyles)line.applyStyles(style);
    if(!line.music&&line.prefix&&style.speakerRgb>=0)line.rgb=uint32_t(style.speakerRgb);
    line.paragraphGap=style.paragraphGap;
    line.background=style.background;
    line.radialOpacity=style.background.radial?style.backdrop:0;
    if(!line.next.empty()){
        line.nextScale=style.nextScale;
        line.nextOpacity=style.nextOpacity;
    }
}
}
