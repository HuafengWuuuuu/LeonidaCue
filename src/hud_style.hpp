#pragma once
#include "dwrite_raster.hpp"
#include "lyrics3d_state.hpp"
#include "lyric_tracks.hpp"
#include "lyric_effects.hpp"
#include "lyric_overlay.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <vise.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace caption {
struct Typeface {
    int slot{},weight=600,ink{};
    float outline=2.0f;
    std::array<wchar_t,LF_FACESIZE> family{};
    std::array<wchar_t,LF_FACESIZE> fallback{};
    int supersample=1;
    int customInkRgb=-1,outlineRgb=0;
    int shadowOpacity=0,shadowX=1,shadowY=2;
    int glowStrength=0,glowRadius=4,glowRgb=0xffffff;
    bool glowNightOnly{};
    float lineSpacing=1.f;
    bool operator==(const Typeface&)const=default;
};

class TypefaceResources {
public:
    using Files=std::array<std::filesystem::path,display_fields::fontSlots>;
    explicit TypefaceResources(Files files):files(std::move(files)){}

    const DWriteFonts* privateFonts()const{
        loadDirect();
        return direct.get();
    }
    bool privateFontUnavailable(int slot)const{
        loadDirect();
        return directUnavailable[0]||
            (slot>=0&&slot<int(directUnavailable.size())&&directUnavailable[slot]);
    }

private:
    const Files files;
    mutable std::once_flag directOnce;
    mutable std::shared_ptr<const DWriteFonts> direct;
    mutable std::array<bool,display_fields::fontSlots> directUnavailable{};

    void loadDirect()const{
        std::call_once(directOnce,[this]{
            direct=DWriteFonts::load(files);
            for(size_t i=0;i<files.size();++i)
                directUnavailable[i]=!files[i].empty()&&(!direct||!direct->faces[i].collection);
        });
    }
};

// Keep field access and `type = {}` working while CaptionDisplay still
// carries the font binding through Anchor. Config assignment preserves the
// binding, while copying another binding copies both its config and resources.
struct TypefaceBinding : Typeface {
    std::shared_ptr<const TypefaceResources> resources;

    TypefaceBinding(Typeface config):Typeface(std::move(config)){}
    TypefaceBinding& operator=(Typeface config){
        static_cast<Typeface&>(*this)=std::move(config);
        return *this;
    }
    bool sameRaster(const TypefaceBinding& other)const{
        return *this==other&&resources==other.resources;
    }
    const DWriteFonts* privateFonts()const{return resources?resources->privateFonts():nullptr;}
    bool privateFontUnavailable()const{
        return resources&&resources->privateFontUnavailable(slot);
    }
};
inline constexpr std::array<uint32_t,display_fields::inkCount> palette{
    0xffffff,0xffedce,0xffd469,0xffaaa4,0xffb7dd,0xc7b6ff,0x8fdeff,0x89f4ce
};
inline int padding(float radius){return std::max(3,int(std::ceil(radius))+1);}
inline int rasterPadding(float radius,const Typeface& type){
    return padding(radius)+std::max(type.glowStrength?type.glowRadius:0,
        type.shadowOpacity?std::max(std::abs(type.shadowX),std::abs(type.shadowY)):0);
}
struct BackgroundStyle {
    int rgb=0x05080d,radius=4,padding=3;
    bool radial{};
    bool operator==(const BackgroundStyle&)const=default;
};
struct SubtitleMotion {
    int fadeInMs=70,fadeOutMs=100,moveMs=180,initialOpacity=65,shortLineMs=400;
    bool operator==(const SubtitleMotion&)const=default;
};
struct Anchor {
    bool custom{};
    int x=50,y=50,scale=100,align=VISE_TEXT_ALIGN_CENTER,backdrop=0;
    // A notification uses the game's own HUD notice surface. Keep this
    // separate from custom so old Display.ini files remain compatible.
    bool notification{};
    void mode(int choice){custom=choice==2;notification=choice==1;}
    TypefaceBinding type{Typeface{}};
    // Store manual geometry relative to the viewport. Keep sub-percent
    // precision so dragging one edge does not make the other edge jump.
    int widthBP{},xFine{};
    int opacity=100,nextScale=80,nextOpacity=65;
    int language=Chinese;
    bool rolling{};
    lyrics::LyricRevealMode lyrics2DRevealMode{};
    bool lyrics2DAllowEstimatedFallback=true;
    int rollingPrevLines=2,rollingNextLines=2;
    lyrics::RollingEasing rollingEasing{};
    lyrics::TriStateStyle lyrics2DTriState;
    PrimaryTrack primaryTrack=PrimaryTrack::OriginalFirst;
    int lyricOffsetMs{};
    bool filterStaffLines{},fallbackNextWhenNoTranslation{};
    MusicAudioScope musicAudioScope=MusicAudioScope::All;
    MusicAudioScope lyrics3DAudioScope=MusicAudioScope::Personal;
    int overhead=0,overheadDistance=15,overheadScale=100;
    int npcGroupLimit=3,npcTotalLimit=6,overheadSlots=4,overheadBackdrop=0;
    float overheadZ=1.f;
    int overheadShrinkStart=6,overheadShrinkEnd=0,overheadFadeStart=75,overheadFadeEnd=100;
    size_t headSlots()const{
        return size_t(std::clamp(overheadSlots,0,display_fields::npcTotalLimit.bounded(npcTotalLimit,6)));
    }
    BackgroundStyle background;
    SubtitleMotion motion;
    int speakerRgb=-1,paragraphGap=0,wrapLimit=1018,overlapGap=4,tailMs=200,nativePreviewMs=3000;
    struct SubStyle {
        int scale=100,opacity=100,weight=600,ink{};
        float outline=2.f;
        int customInkRgb=-1;
        bool operator==(const SubStyle&)const=default;
    };
    SubStyle originalStyle{85,85,600,0,2.f};
    SubStyle titleStyle{84,100,600,7,2.f};
    lyrics3d::Config lyrics3d{};
    struct Lyrics3DStyle {
        TypefaceBinding type{Typeface{.slot=0,.weight=800,.ink=0,.outline=0.0f}};
        int scale=100,opacity=70,backdrop=0;
        int align=VISE_TEXT_ALIGN_CENTER,language=Dual;
        bool showTitle=false,showNotes=false;
        PrimaryTrack primaryTrack=PrimaryTrack::OriginalFirst;
        SubStyle originalStyle{85,70,700,0,0.f};
        BackgroundStyle background{0x05080d,5,3};
        int paragraphGap=0,wrapLimit=display_fields::floatingWrapLimit.max;
        lyrics::LyricRevealMode revealMode=lyrics::LyricRevealMode::Line;
        bool allowEstimatedFallback=true;
        Lyrics3DWordPresentation wordPresentation=Lyrics3DWordPresentation::InLine;
        int maxWordSlots=display_fields::defaultLyrics3DWordSlots;
        lyrics::TriStateStyle triState{
            lyrics::TriStateStyle{}.waiting,
            {0xffffff, 1.f, 1.05f, 60.f, 2.f, 0.65f, 0.12f, 0.f},
            lyrics::TriStateStyle{}.passed
        };
        bool operator==(const Lyrics3DStyle&)const=default;
    } lyrics3dStyle{};
    bool monet2D{};
    LyricPolicy lyricPolicy(bool floating)const{
        if(floating){
            const bool folia=lyrics::usesBottomTranslationOverlay(lyrics3d.styleId);
            return LyricPolicy{lyrics3dStyle.language,lyrics3dStyle.primaryTrack,true,filterStaffLines}.effective(folia);
        }
        return LyricPolicy{language,primaryTrack,false,filterStaffLines}.effective(custom&&monet2D);
    }
    bool panorama2D()const{return custom&&usesPanorama();}
    bool usesPanorama() const { return lyrics3d.visualStyle == lyrics3d::StyleYU7Skyscreen; }
    void usePanorama(bool enabled) {
        lyrics3d.visualStyle = enabled ? lyrics3d::StyleYU7Skyscreen : lyrics3d::StyleClassic;
        if (enabled) monet2D = false;
    }
    void setLyrics2DStyle(Lyrics2DStyle selected){
        usePanorama(selected==Lyrics2DStyle::Panorama2D);
        monet2D=selected==Lyrics2DStyle::Monet2D;
        if(selected==Lyrics2DStyle::Classic2D||selected==Lyrics2DStyle::Rolling2D)
            rolling=selected==Lyrics2DStyle::Rolling2D;
    }
    bool rollsLyrics2D()const{
        const auto selected=lyrics2DStyle();
        return selected==Lyrics2DStyle::Rolling2D||selected==Lyrics2DStyle::Monet2D;
    }
    lyrics::RollingWindowConfig rollingConfig()const{
        lyrics::RollingWindowConfig config{size_t(std::clamp(rollingPrevLines,0,4)),
                                           size_t(std::clamp(rollingNextLines,0,4)),320,rollingEasing};
        if(monet2D){
            config.transitionMs=420;
            config.easing=lyrics::RollingEasing::Smooth;
            config.scaleStep=.075f;
            config.blurStepPx=.8f;
        }
        return config;
    }
    Lyrics2DStyle lyrics2DStyle() const {
        if (usesPanorama()) return Lyrics2DStyle::Panorama2D;
        if (monet2D) return Lyrics2DStyle::Monet2D;
        return rolling ? Lyrics2DStyle::Rolling2D : Lyrics2DStyle::Classic2D;
    }
    bool overheadOnly()const{return overhead==2;}
    int anchorX(float vw)const{return int(std::round(vw*(x*100+xFine)/10000.f));}
    int manualWidth(float vw)const{
        return std::clamp(int(std::round(vw*widthBP/10000.f)),48,int(vw));
    }
    int textLimit(float viewport)const{
        if(!widthBP)return std::clamp(int(viewport*.8f),100,wrapLimit);
        return std::max(1,manualWidth(viewport)-2*background.padding-2*rasterPadding(type.outline,type));
    }
    void resize(float left,float right,float vw){
        widthBP=int(std::round((right-left)*10000/vw));
        int origin=int(std::round((left+(right-left)*align*.5f)*10000/vw));
        x=std::clamp((origin+50)/100,1,99);
        xFine=origin-100*x;
    }
    bool operator==(const Anchor&)const=default;
};
using Layout=std::array<Anchor,4>;
inline const Layout defaults{{{false,50,28},{false,50,45},{false,50,61},{false,50,74}}};
struct Box {float x{},y{},w{},h{};};

inline Box place(const Anchor& a,float width,float height,float w,float h){
    float shrink=std::min({1.f,width/w,height/h});
    w*=shrink;h*=shrink;
    return {std::clamp(width*a.x/100.f-w*a.align/2.f,0.f,std::max(0.f,width-w)),
            std::clamp(height*a.y/100.f-h/2,0.f,std::max(0.f,height-h)),w,h};
}

struct LyricDisplayCue {
    uint32_t cue{},start{},end{};
    std::wstring first,second;
    LyricTrack firstTrack{},secondTrack{};
    struct Word {
        std::wstring text;
        uint32_t start{},end{};
        bool operator==(const Word&)const=default;
    };
    std::vector<Word> firstWords;
};
struct LyricPresentation {
    std::vector<LyricDisplayCue> lines;
    size_t current{};
    std::string overlayPrimary,overlayTranslation;

    const LyricDisplayCue* active()const{
        return current<lines.size()?&lines[current]:nullptr;
    }
};

struct Line {
    enum class Bands { All, Body, Accessories };
    struct RevealRun {
        size_t end{};
        lyrics::WordVisualStyle style;
        float sweep=1.f;
        bool operator==(const RevealRun&)const=default;
    };
    uint64_t token{};
    std::wstring text;
    size_t prefix{};
    uint32_t rgb=0xffffff;
    std::wstring next;
    int opacity=100,nextScale=80,nextOpacity=65;
    uint32_t track{},station{},cue{};
    // Offsets point to the second band after the separator.
    size_t originalAt{},nextOriginalAt{};
    bool music{};
    bool firstOriginal{},nextFirstOriginal{};
    std::optional<Anchor::SubStyle> mainStyle,originalStyle,titleStyle,nextMainStyle;
    LyricClock clock;
    int paragraphGap{};
    BackgroundStyle background;
    int radialOpacity{};
    int softBlurTenths{};
    std::shared_ptr<const LyricPresentation> lyricPresentation;
    std::string bottomTranslation;
    std::vector<RevealRun> revealRuns;
    Bands bands=Bands::All;
    static float nextSize(float size,int scale){return std::max(.25f,size*scale/100.f);}
    bool hasTitle()const{return prefix&&prefix<text.size()&&text[prefix]==L'\n';}
    void applyStyles(const Anchor& anchor){
        applyTrackStyles(anchor.originalStyle,!music&&anchor.language==Original);
        if(music&&hasTitle())titleStyle=anchor.titleStyle;
    }
    void applyTrackStyles(const Anchor::SubStyle& original,bool legacyOriginal=false){
        if(firstOriginal||legacyOriginal)mainStyle=original;
        if(originalAt||nextOriginalAt)originalStyle=original;
        if(nextFirstOriginal||legacyOriginal)nextMainStyle=original;
    }
    float textAlpha()const{return mainStyle||(originalAt&&originalStyle)||titleStyle?1.f:opacity*.01f;}
    float mainAlpha()const{return radialOpacity?1.f:textAlpha();}
    float nextAlpha()const{
        return nextOpacity*.01f*(music&&!nextMainStyle&&!(nextOriginalAt&&originalStyle)?opacity*.01f:1.f);
    }
    bool samePixels(const Line& other)const{
        return text==other.text&&prefix==other.prefix&&rgb==other.rgb&&next==other.next&&
            nextScale==other.nextScale&&originalAt==other.originalAt&&nextOriginalAt==other.nextOriginalAt&&
            firstOriginal==other.firstOriginal&&nextFirstOriginal==other.nextFirstOriginal&&
            mainStyle==other.mainStyle&&originalStyle==other.originalStyle&&titleStyle==other.titleStyle&&
            nextMainStyle==other.nextMainStyle&&paragraphGap==other.paragraphGap&&
            radialOpacity==other.radialOpacity&&softBlurTenths==other.softBlurTenths&&background==other.background&&
            revealRuns==other.revealRuns&&bands==other.bands&&
            (!(originalAt||nextOriginalAt||titleStyle||radialOpacity)||opacity==other.opacity);
    }
    bool operator==(const Line& other)const{
        return token==other.token&&track==other.track&&station==other.station&&cue==other.cue&&
            music==other.music&&opacity==other.opacity&&nextOpacity==other.nextOpacity&&
            lyricPresentation==other.lyricPresentation&&bottomTranslation==other.bottomTranslation&&samePixels(other);
    }
};

inline std::wstring_view lyricBody(const Line& line){
    const size_t start=line.hasTitle()?line.prefix+1:0;
    const size_t end=line.originalAt>start?line.originalAt-1:line.text.size();
    return std::wstring_view(line.text).substr(start,end-start);
}

struct LyricPlanBody {
    std::wstring_view text;
    size_t offset{};
};

inline LyricPlanBody lyricPlanBody(const Line& line){
    auto text=lyricBody(line);
    if(text.starts_with(L"♪ ")&&text.ends_with(L" ♪")&&text.size()>4){
        text.remove_prefix(2);
        text.remove_suffix(2);
        return {text,2};
    }
    return {text,0};
}

inline lyrics::LyricPlan makeLyricPlan(const Line& line,const Anchor& style,LyricPlanBody body){
    const auto* cue=line.lyricPresentation?line.lyricPresentation->active():nullptr;
    std::vector<lyrics::TimedWord> precise;
    if(cue){
        precise.reserve(cue->firstWords.size());
        for(const auto& word:cue->firstWords)precise.push_back({word.text,word.start,word.end});
    }
    return lyrics::LyricPlan::build(body.text,line.clock.lineStartMs,line.clock.lineEndMs,
        {.revealMode=style.lyrics2DRevealMode,.allowEstimatedFallback=style.lyrics2DAllowEstimatedFallback},precise);
}

inline lyrics::LyricPlan makeLyricPlan(const Line& line,const Anchor& style){
    return makeLyricPlan(line,style,lyricPlanBody(line));
}
}
