#pragma once
#include "dwrite_raster.hpp"
#include "lyrics3d_state.hpp"
#include "lyric_tracks.hpp"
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

namespace caption {
struct Typeface {
    int slot{},weight=600,ink{};
    float outline=2.0f;
    std::array<wchar_t,LF_FACESIZE> family{};
    std::array<wchar_t,LF_FACESIZE> fallback{};
    int supersample=1;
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
    PrimaryTrack primaryTrack=PrimaryTrack::OriginalFirst;
    int lyricOffsetMs{};
    bool filterStaffLines{},fallbackNextWhenNoTranslation{};
    int overhead=0,overheadDistance=15,overheadScale=100;
    struct SubStyle {
        int scale=100,opacity=100,weight=600,ink{};
        float outline=2.f;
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
        bool operator==(const Lyrics3DStyle&)const=default;
    } lyrics3dStyle{};
    bool monet2D{}; // Reserved selection until Monet rendering is available.
    LyricPolicy lyricPolicy(bool floating)const{
        if(floating){
            const bool folia=lyrics3d.styleId==Lyrics3DStyleId::Luminous3D||
                lyrics3d.styleId==Lyrics3DStyleId::Partita3D;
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
        if(!widthBP)return std::clamp(int(viewport*.8f),100,1018);
        return manualWidth(viewport)-6-2*padding(type.outline);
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

struct Line {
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
    float mainAlpha()const{return mainStyle||(originalAt&&originalStyle)||titleStyle?1.f:opacity*.01f;}
    float nextAlpha()const{
        return nextOpacity*.01f*(music&&!nextMainStyle&&!(nextOriginalAt&&originalStyle)?opacity*.01f:1.f);
    }
    bool samePixels(const Line& other)const{
        return text==other.text&&prefix==other.prefix&&rgb==other.rgb&&next==other.next&&
            nextScale==other.nextScale&&originalAt==other.originalAt&&nextOriginalAt==other.nextOriginalAt&&
            firstOriginal==other.firstOriginal&&nextFirstOriginal==other.nextFirstOriginal&&
            mainStyle==other.mainStyle&&originalStyle==other.originalStyle&&titleStyle==other.titleStyle&&
            nextMainStyle==other.nextMainStyle&&
            (!(originalAt||nextOriginalAt||titleStyle)||opacity==other.opacity);
    }
    bool operator==(const Line& other)const{
        return token==other.token&&track==other.track&&station==other.station&&cue==other.cue&&
            music==other.music&&opacity==other.opacity&&nextOpacity==other.nextOpacity&&samePixels(other);
    }
};
}
