#pragma once
#include "hud.hpp"
#include <format>
#include <initializer_list>
#include <tuple>
#include <type_traits>
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")

namespace menu {
using caption::Box;
enum class Action {None,Move,Close,Filter,Layout,Select,Threshold,Reset,Mode,Scale,
    Align,Backdrop,Save,Cancel,Undo,Redo,Diagnostics,Record,Capture,Marker,Text,Corner,Speaker,
    FaceStep,Weight,InkColor,Outline,ApplyType,Category,Label,SongTitle,WidthLeft,WidthRight,AutoWidth,CenterX,Opacity,Bilingual,LyricsStyle,NextScale,NextOpacity,MusicNotes,
    Overhead,OverheadDistance,OverheadScale,SmoothMotion,Content,General,WidthSlider,NativePreview,FilterCategory,Supersample,
    SelectStyle,ResetStyle,Lyrics3DTab,Lyrics3DGroup,Lyrics3DEnabled,Lyrics3DRange,Lyrics3DFallback,
    Lyrics3DFollowPos,Lyrics3DFollowView,
    Lyrics3DCinematic,Lyrics3DAvoidEntity,Lyrics3DTransition,Lyrics3DStayOnScreen,Lyrics3DCutFade,
    Lyrics3DGround,Lyrics3DFacing,Lyrics3DBackside,Lyrics3DLanguage,Lyrics3DAlign,Lyrics3DShowTitle,Lyrics3DShowNotes,
    Lyrics3DReset,Lyrics3DFont,Lyrics3DStyleTarget,Lyrics3DInk,Lyrics3DSlider,
    Lyrics3DSongStyle,Lyrics3DReveal,Lyrics3DEstimate,Lyrics3DWordPresentation,Lyrics3DWordSlots,
    Lyrics3DState,Lyrics3DStateColor,Lyrics3DStateValue,
    Lyrics3DYu7Theme,Lyrics3DYu7ZhFont,Lyrics3DYu7EnFont,Lyrics3DYu7Sparkles,Lyrics3DYu7AmbientBar,Lyrics3DYu7Karaoke,
    Lyrics3DYu7ResetPos,Yu7Drag,Yu7Corner,
    PresetsTab,PresetApplyBuiltin,PresetApplyUser,PresetSaveNew,PresetOverwrite,PresetDelete,PresetPageStep,
    Advanced,ScrollThumb,PrimaryTrack,Lyrics3DPrimaryTrack,LyricOffset,FilterStaffLines,FallbackNextLine,MusicScope,HudValue,ColorChannel,CustomColor,GlowNight,RadialBackdrop,
    Lyrics2DReveal,Lyrics2DEstimate,RollingCounts,RollingEasing,LyricAppearanceBand,LyricAppearanceValue,LyricAppearanceColor,LyricAppearanceReset};
enum class Page {Hidden,Levels,Editor,General,Tools,Recording,Lyrics3D,Presets};
enum class Lyrics3DGroup {Basic,Motion,Space,Style,StyleActive,StylePassed};
inline constexpr Lyrics3DGroup lyrics3DTabGroup(Lyrics3DGroup group){
    return std::min(group,Lyrics3DGroup::Style);
}
inline constexpr int lyrics3DStateIndex(Lyrics3DGroup group){
    return std::max(0,int(group)-int(Lyrics3DGroup::Style));
}
inline constexpr std::array lyrics3DStateFields{caption::display_fields::lyricOpacity,
    caption::display_fields::lyricStateScale,caption::display_fields::lyricStateGlow};
inline constexpr auto lyrics3DStateValues=std::array{&caption::lyrics::WordVisualStyle::opacity,
    &caption::lyrics::WordVisualStyle::scale,&caption::lyrics::WordVisualStyle::glowStrength};
inline constexpr std::array lyrics3dGroupLabels{L"基础",L"跟随",L"空间",L"外观"};
inline constexpr float panelWidth=860.f,bodyLeft=142.f,bodyRight=824.f,footerTop=532.f;
inline constexpr int height(Page page){return page==Page::Recording?54:580;}
inline constexpr Box bodyViewport(Page page){
    const float top=page==Page::Lyrics3D?168.f:120.f;
    return {bodyLeft,top,bodyRight-bodyLeft,footerTop-top};
}
inline constexpr Box scrollbarTrack(Page page){
    const auto body=bodyViewport(page);
    return {bodyRight+10.f,body.y,12.f,body.h};
}
inline constexpr float panoramaTop=442.f;
inline constexpr float motionAdvancedTop=460.f,motionAdvancedBottom=586.f;
inline constexpr float spaceAdvancedTop=448.f,spaceAdvancedBottom=682.f;
inline Box scrollThumb(Page page,int scroll,int limit){
    if(!limit)return {};
    const auto scrollbar=scrollbarTrack(page);
    const float thumbHeight=std::max(36.f,scrollbar.h*scrollbar.h/(scrollbar.h+limit));
    return {scrollbar.x,scrollbar.y+(scrollbar.h-thumbHeight)*scroll/limit,scrollbar.w,thumbHeight};
}
inline bool panoramaControls(Page page,int selected,const caption::Anchor& style){
    return page==Page::Levels&&selected==3&&style.usesPanorama();
}
inline float musicAdvancedTop(const caption::Anchor& style){
    if(style.usesPanorama())return 1008.f;
    if(!style.custom)return 580.f;
    return style.rollsLyrics2D()?968.f:880.f;
}
inline int scrollLimit(Page page,int selected,const caption::Anchor& style,Lyrics3DGroup group,bool advanced){
    if(page==Page::Levels){
        if(selected==3)return int(musicAdvancedTop(style)+(advanced?96.f:36.f)-footerTop);
        if(advanced)return int((selected==1?740.f:560.f)-footerTop);
    }
    if(page==Page::Editor&&style.custom&&advanced)return int(1116-footerTop);
    group=lyrics3DTabGroup(group);
    if(page==Page::Lyrics3D&&group==Lyrics3DGroup::Basic)
        return int((caption::lyrics::usesBottomTranslationOverlay(style.lyrics3d.styleId)?676.f:602.f)-footerTop);
    if(page==Page::Lyrics3D&&advanced){
        if(group==Lyrics3DGroup::Motion)return int(motionAdvancedBottom-footerTop);
        if(group==Lyrics3DGroup::Space)return int(spaceAdvancedBottom-footerTop);
        if(group==Lyrics3DGroup::Style)return int(1230-footerTop);
    }
    if(page==Page::Lyrics3D&&group==Lyrics3DGroup::Style)return int(804-footerTop);
    return 0;
}
inline constexpr wchar_t lyrics3dRadioRangeLabel[]=L"车内和耳机";
inline constexpr wchar_t lyrics3dFallbackLabel[]=L"其余场景回退常规";
inline constexpr const wchar_t* backdropLabel=L"背景不透明度";

enum class HudField {
    Shadow,ShadowX,ShadowY,Glow,GlowRadius,BackgroundRadius,BackgroundPadding,LineSpacing,ParagraphGap,Wrap,
    FadeIn,FadeOut,Move,InitialOpacity,ShortLine,Overlap,Tail,NativePreview,
    NpcTotal,NpcGroup,HeadSlots,HeadZ,HeadShrinkStart,HeadShrinkEnd,HeadFadeStart,HeadFadeEnd,HeadBackdrop
};
enum class HudColor {Ink,Outline,Speaker,Glow,Background};
enum class LyricAppearanceField {Opacity,Scale,Weight,Lift,Glow,Blur,Count};
template<class Band,class Use>
void withLyricAppearance(Band& band,LyricAppearanceField field,const Use& use){
    using enum LyricAppearanceField;
    namespace n=caption::display_fields;
    switch(field){
        case Opacity:return use(L"不透明度",n::lyricOpacity,band.opacity);
        case Scale:return use(L"文字大小",n::lyricScale,band.scale);
        case Weight:return use(L"字重变化",n::lyricWeight,band.weightOffset);
        case Lift:return use(L"上浮距离",n::lyricLift,band.liftPx);
        case Glow:return use(L"发光强度",n::lyricGlow,band.glowStrength);
        case Blur:return use(L"柔焦程度",n::lyricBlur,band.blurPx);
        default:break;
    }
}

template<class Anchor,class Use>
void withHudValue(Anchor& a,HudField field,bool floating,const Use& use){
    using enum HudField;
    namespace n=caption::display_fields;
    auto& type=floating?a.lyrics3dStyle.type:a.type;
    auto& bg=floating?a.lyrics3dStyle.background:a.background;
    switch(field){
        case Shadow:return use(L"投影不透明度",n::shadowOpacity,type.shadowOpacity);
        case ShadowX:return use(L"投影横向偏移",n::shadowOffset,type.shadowX);
        case ShadowY:return use(L"投影纵向偏移",n::shadowOffset,type.shadowY);
        case Glow:return use(L"辉光强度",n::glowStrength,type.glowStrength);
        case GlowRadius:return use(L"辉光半径",n::glowRadius,type.glowRadius);
        case BackgroundRadius:return use(L"背景圆角",n::backdropRadius,bg.radius);
        case BackgroundPadding:return use(L"背景留白",n::backdropPadding,bg.padding);
        case LineSpacing:return use(L"行距 (%)",n::lineSpacing,type.lineSpacing);
        case ParagraphGap:return use(L"双语段落间距",n::paragraphGap,floating?a.lyrics3dStyle.paragraphGap:a.paragraphGap);
        case Wrap:return use(L"自动换行最大宽度",floating?n::floatingWrapLimit:n::wrapLimit,
                             floating?a.lyrics3dStyle.wrapLimit:a.wrapLimit);
        case FadeIn:return use(L"淡入 (ms)",n::fadeInMs,a.motion.fadeInMs);
        case FadeOut:return use(L"淡出 (ms)",n::fadeOutMs,a.motion.fadeOutMs);
        case Move:return use(L"空位平移 (ms)",n::moveMs,a.motion.moveMs);
        case InitialOpacity:return use(L"起始不透明度 (%)",n::initialOpacity,a.motion.initialOpacity);
        case ShortLine:return use(L"短句直接显示 (ms)",n::shortLineMs,a.motion.shortLineMs);
        case Overlap:return use(L"字幕避让间距",n::overlapGap,a.overlapGap);
        case Tail:return use(L"忽略残句 (ms)",n::tailMs,a.tailMs);
        case NativePreview:return use(L"原生预览时长 (ms)",n::nativePreviewMs,a.nativePreviewMs);
        case NpcTotal:return use(L"路人字幕总量",n::npcTotalLimit,a.npcTotalLimit);
        case NpcGroup:return use(L"同组路人字幕上限",n::npcGroupLimit,a.npcGroupLimit);
        case HeadSlots:{
            auto spec=n::overheadSlots;spec.max=a.npcTotalLimit;
            return use(L"头顶字幕上限",spec,a.overheadSlots);
        }
        case HeadZ:return use(L"头顶字幕抬高 (m)",n::overheadZ,a.overheadZ);
        case HeadShrinkStart:return use(L"开始远距缩小 (m)",n::shrinkStart,a.overheadShrinkStart);
        case HeadShrinkEnd:return use(L"结束远距缩小 (m)",n::shrinkEnd,a.overheadShrinkEnd);
        case HeadFadeStart:return use(L"开始远距淡出 (%)",n::overheadFadeStart,a.overheadFadeStart);
        case HeadFadeEnd:return use(L"结束远距淡出 (%)",n::overheadFadeEnd,a.overheadFadeEnd);
        case HeadBackdrop:return use(L"头顶背景不透明度",n::backdrop,a.overheadBackdrop);
    }
}
enum class Lyrics3DField {
    InitialSpeed,Decay,FadeIn,FadeOut,Distance,ExtraDistance,Spread,Height,HeightOffset,DistanceRandom,
    Scale,Opacity,Outline,Weight,Backdrop,YawTilt,
    Yu7WingDensity,Yu7WingSpread,Yu7BlurStrength,Yu7Scale,Yu7CenterScale,SpeedMaxRef,
    MaxPitch,MaxYawFollow,Roll,NearReceiver,MaxLines,MaxDistance,FarFadeStart,LineSpacing,
    GroundClearance,CenterAvoidRatio,SpeedFilter,SpeedDeadzone
};
struct Lyrics3DMetric {
    const wchar_t* label;
    const wchar_t* format;
    int low,high,step=1;
    float factor=1.f;
    float displayScale=1.f;

    constexpr Lyrics3DMetric(const wchar_t* label,const wchar_t* format,int low,int high,
                             int step=1,float factor=1.f)
        :label(label),format(format),low(low),high(high),step(step),factor(factor){}
    constexpr Lyrics3DMetric(const wchar_t* label,const wchar_t* format,caption::display_fields::Number field,
                             float displayScale=1.f)
        :label(label),format(format),low(field.min),high(field.max),factor(float(field.units)),displayScale(displayScale){}
};
inline constexpr std::array lyrics3dMetrics{
        Lyrics3DMetric{L"出现时的移动速度",L"{:.0f}%",0,180},
        Lyrics3DMetric{L"移动减速强度",L"{:.1f} /s",1,30,1,10.f},
        Lyrics3DMetric{L"渐入时长",L"{:.2f} s",10,100,1,100.f},
        Lyrics3DMetric{L"渐隐时长",L"{:.2f} s",20,150,1,100.f},
        Lyrics3DMetric{L"基础距离",L"{:.0f} m",8,50},
        Lyrics3DMetric{L"高速时额外拉远",L"+{:.0f} m",0,50},
        Lyrics3DMetric{L"左右出现范围",L"±{:.0f}°",0,65},
        Lyrics3DMetric{L"高度随机",L"±{:.1f} m",0,100,1,10.f},
        Lyrics3DMetric{L"基础高度偏移",L"{:+.1f} m",-40,100,1,10.f},
        Lyrics3DMetric{L"距离随机幅度",L"±{:.0f}%",0,60},
        Lyrics3DMetric{L"字号倍率",L"{:.0f}%",50,400},
        Lyrics3DMetric{L"不透明度",L"{:.0f}%",20,100},
        Lyrics3DMetric{L"描边粗细",L"{:.1f} px",0,60,1,10.f},
        Lyrics3DMetric{L"字重",L"{:.0f}",400,800,100},
        Lyrics3DMetric{backdropLabel,L"{:.0f}%",0,100},
        Lyrics3DMetric{L"立体偏转角",L"{:.0f}°",0,60},
        Lyrics3DMetric{L"侧翼词量",L"{:.0f} 词",0,12},
        Lyrics3DMetric{L"全景展宽",L"{:.0f}%",50,160},
        Lyrics3DMetric{L"景深虚化",L"{:.0f}%",0,160},
        Lyrics3DMetric{L"整体大小",L"{:.0f}%",50,220},
        Lyrics3DMetric{L"主词大小",L"{:.0f}%",60,180},
        Lyrics3DMetric{L"达到最大拉远的车速",L"{:.1f} m/s",caption::display_fields::speedMaxRef.min,
                       caption::display_fields::speedMaxRef.max,1,10.f},
        Lyrics3DMetric{L"最大上下俯仰角",L"{:.0f}°",caption::display_fields::maxPitch},
        Lyrics3DMetric{L"最大水平跟随角",L"{:.0f}°",caption::display_fields::maxYawFollow},
        Lyrics3DMetric{L"随机歪头（Roll）",L"±{:.0f}°",caption::display_fields::rollRandom},
        Lyrics3DMetric{L"车外近音源距离",L"{:.1f} m",caption::display_fields::nearReceiverDistance},
        Lyrics3DMetric{L"同时悬浮句数",L"{:.0f} 句",caption::display_fields::maxVisibleLines},
        Lyrics3DMetric{L"最大可视距离",L"{:.0f} m",caption::display_fields::maxVisibleDistance},
        Lyrics3DMetric{L"远处开始淡出",L"{:.0f}%",caption::display_fields::farFadeStart},
        Lyrics3DMetric{L"句间防重叠距离",L"{:.1f} m",caption::display_fields::minLineSpacing},
        Lyrics3DMetric{L"离地保护高度",L"{:.1f} m",caption::display_fields::groundClearance},
        Lyrics3DMetric{L"避开画面中心比例",L"{:.0f}%",caption::display_fields::centerAvoidRatio},
        Lyrics3DMetric{L"速度滤波时间",L"{:.0f} ms",caption::display_fields::speedFilter},
        Lyrics3DMetric{L"速度死区",L"{:.2f} m/s",caption::display_fields::speedDeadzone,0.1f},
};
inline bool effectiveLyrics3DOriginalTarget(const caption::Anchor& anchor,bool preferOriginal){
    const int language=anchor.lyricPolicy(true).language;
    return language==caption::Original||(language==caption::Dual&&preferOriginal);
}
inline const Lyrics3DMetric& lyrics3DMetric(Lyrics3DField field,bool original){
    static constexpr Lyrics3DMetric originalScale{L"原文字号",L"{:.0f}%",50,200};
    return field==Lyrics3DField::Scale&&original?originalScale:lyrics3dMetrics[int(field)];
}
template<class Anchor,class F>
void withLyrics3DValue(Anchor& a,Lyrics3DField field,bool original,F&& use){
    using enum Lyrics3DField;
    auto& cfg=a.lyrics3d;
    auto& style=a.lyrics3dStyle;
    switch(field){
        case InitialSpeed:use(cfg.initSpeedPct);break;
        case Decay:use(cfg.speedDecay);break;
        case FadeIn:use(cfg.fadeInSec);break;
        case FadeOut:use(cfg.fadeOutSec);break;
        case Distance:use(cfg.baseDistanceM);break;
        case ExtraDistance:use(cfg.speedExtraDistanceM);break;
        case Spread:use(cfg.spreadDeg);break;
        case Height:use(cfg.heightRandomM);break;
        case HeightOffset:use(cfg.baseHeightOffsetM);break;
        case DistanceRandom:use(cfg.distanceRandomPct);break;
        case Scale:use(original?style.originalStyle.scale:style.scale);break;
        case Opacity:use(original?style.originalStyle.opacity:style.opacity);break;
        case Outline:use(original?style.originalStyle.outline:style.type.outline);break;
        case Weight:use(original?style.originalStyle.weight:style.type.weight);break;
        case Backdrop:use(style.backdrop);break;
        case YawTilt:use(cfg.yawTiltDeg);break;
        case Yu7WingDensity:use(cfg.yu7WingDensity);break;
        case Yu7WingSpread:use(cfg.yu7WingSpread);break;
        case Yu7BlurStrength:use(cfg.yu7BlurStrength);break;
        case Yu7Scale:use(cfg.panoramaScale);break;
        case Yu7CenterScale:use(cfg.yu7CenterScale);break;
        case SpeedMaxRef:use(cfg.speedMaxRefMps);break;
        case MaxPitch:use(cfg.maxPitchDeg);break;
        case MaxYawFollow:use(cfg.maxYawFollowDeg);break;
        case Roll:use(cfg.rollRandomDeg);break;
        case NearReceiver:use(cfg.nearReceiverDistanceM);break;
        case MaxLines:use(cfg.maxVisibleLines);break;
        case MaxDistance:use(cfg.maxVisibleDistanceM);break;
        case FarFadeStart:use(cfg.farFadeStartPct);break;
        case LineSpacing:use(cfg.minLineSpacingM);break;
        case GroundClearance:use(cfg.groundClearanceM);break;
        case CenterAvoidRatio:use(cfg.centerAvoidRatioPct);break;
        case SpeedFilter:use(cfg.speedFilterMs);break;
        case SpeedDeadzone:use(cfg.speedDeadzoneTenths);break;
    }
}
inline void setLyrics3DValue(caption::Anchor& a,int index,float fraction,bool original){
    const auto field=Lyrics3DField(index);
    const auto& metric=lyrics3DMetric(field,original);
    const int steps=(metric.high-metric.low)/metric.step;
    const float value=(metric.low+int(std::round(fraction*steps))*metric.step)/metric.factor;
    withLyrics3DValue(a,field,original,[&](auto& target){
        target=static_cast<std::remove_reference_t<decltype(target)>>(value);
    });
}
enum class StyleTarget {Chinese=0,Original=1,Title=2,Next=3,Overhead=4};
inline bool styleAvailable(StyleTarget target,int category,const caption::Anchor& anchor,int showTitle){
    const int language=anchor.lyricPolicy(false).language;
    switch(target){
        case StyleTarget::Chinese:return language!=caption::Original;
        case StyleTarget::Original:return language!=caption::Chinese;
        case StyleTarget::Title:return category==3&&showTitle!=0;
        case StyleTarget::Next:return category==3&&anchor.rollsLyrics2D();
        case StyleTarget::Overhead:return category==1&&anchor.overhead!=0;
    }
    return false;
}
inline StyleTarget availableStyle(StyleTarget target,int category,const caption::Anchor& anchor,int showTitle){
    if(styleAvailable(target,category,anchor,showTitle))return target;
    return styleAvailable(StyleTarget::Chinese,category,anchor,showTitle)?StyleTarget::Chinese:StyleTarget::Original;
}
inline caption::Anchor::SubStyle subStyle(const caption::Anchor& a,StyleTarget target){
    if(target==StyleTarget::Original)return a.originalStyle;
    if(target==StyleTarget::Title)return a.titleStyle;
    return {a.scale,a.opacity,a.type.weight,a.type.ink,a.type.outline,a.type.customInkRgb};
}
inline void setSubStyle(caption::Anchor& a,StyleTarget target,const caption::Anchor::SubStyle& style){
    if(target==StyleTarget::Original)a.originalStyle=style;
    else if(target==StyleTarget::Title)a.titleStyle=style;
    else{
        a.scale=style.scale;
        a.opacity=style.opacity;
        a.type.weight=style.weight;
        a.type.ink=style.ink;
        a.type.outline=style.outline;
        a.type.customInkRgb=style.customInkRgb;
    }
}
inline int& hudColor(caption::Anchor& a,HudColor color,bool floating,StyleTarget target){
    auto& type=floating?a.lyrics3dStyle.type:a.type;
    switch(color){
        case HudColor::Outline:return type.outlineRgb;
        case HudColor::Speaker:return a.speakerRgb;
        case HudColor::Glow:return type.glowRgb;
        case HudColor::Background:return floating?a.lyrics3dStyle.background.rgb:a.background.rgb;
        case HudColor::Ink:
            if(target==StyleTarget::Title)return a.titleStyle.customInkRgb;
            if(target==StyleTarget::Original)
                return floating?a.lyrics3dStyle.originalStyle.customInkRgb:a.originalStyle.customInkRgb;
            return type.customInkRgb;
    }
    return type.customInkRgb;
}
inline int colorDefault(const caption::Anchor& a,HudColor color,bool floating,StyleTarget target){
    if(color==HudColor::Speaker)return 0xffffff;
    const int ink=floating?(target==StyleTarget::Original?a.lyrics3dStyle.originalStyle.ink:a.lyrics3dStyle.type.ink):
        subStyle(a,target).ink;
    return int(caption::palette[ink]);
}
inline int mode(const caption::Anchor& a){return a.custom?2:a.notification?1:0;}
inline constexpr int minWidthBP=2000,maxWidthBP=9500;
inline constexpr int presetRows(int kind){return kind==3?2:3;}
inline constexpr int presetPages(int kind,int count){
    const int rows=presetRows(kind);
    return std::max(1,(count+rows-1)/rows);
}
struct PresetItem {
    std::wstring name,summary;
    bool applied{};
    int index{};
    bool operator==(const PresetItem&)const=default;
};
struct Model {
    Page page{};
    int selected{};
    bool testing{},capturing{},recording{},mouse{},canUndo{},canRedo{},editing{},dirty{},canReset{};
    bool showSpeaker{true},hasOriginals{};
    int showTitle{1},showNotes{1};
    bool smoothMotion{true};
    int supersample{1};
    std::array<int,4> threshold{},level{};
    std::array<bool,4> categories{},filtered{};
    int filterCount()const{return int(std::count(filtered.begin(),filtered.end(),true));}
    const wchar_t* filterLabel()const{
        int count=filterCount();
        return count==4?L"全部开启":count?L"部分开启":L"全部关闭";
    }
    enum class Reading {Off,Missing,Silent,Quiet,Audible};
    Reading reading(int i)const{
        if(!filtered[i])return Reading::Off;
        if(level[i]<-120)return Reading::Missing;
        if(level[i]==-120)return Reading::Silent;
        return level[i]<threshold[i]?Reading::Quiet:Reading::Audible;
    }
    std::array<bool,3> labels{};
    caption::Anchor style;
    StyleTarget styleTarget{};
    int lyricAppearanceBand{};
    Lyrics3DGroup lyrics3dGroup{};
    bool lyrics3dOriginalTarget{};
    bool canResetLyrics3D{};
    std::vector<PresetItem> builtinPresets,userPresets;
    int userPresetCount{},presetPage{},presetPageCount{1},maxUserPresets{};
    unsigned presetRevision{};
    int scroll{};
    bool advanced{};
    uint64_t layoutRevision{};
    std::wstring note,diagnostics,fontLabel,hotkey;
    bool operator==(const Model&)const=default;
    bool categoryPage()const{return page==Page::Levels||page==Page::Editor||page==Page::Lyrics3D||page==Page::Presets;}
    bool panorama()const{return panoramaControls(page,selected,style);}
    bool panoramaPreviewOnly()const{return panorama()&&!style.custom;}
    int maxScroll()const{return scrollLimit(page,selected,style,lyrics3dGroup,advanced);}
    auto layoutKey()const{
        const auto target=availableStyle(styleTarget,selected,style,showTitle);
        const bool customInk=subStyle(style,target).customInkRgb>=0;
        const bool floatingCustomInk=(lyrics3dOriginalTarget?style.lyrics3dStyle.originalStyle.customInkRgb:
                                      style.lyrics3dStyle.type.customInkRgb)>=0;
        return std::tuple{page,selected,mode(style),styleTarget,style.language,style.overhead,style.lyrics2DStyle(),
                          showTitle,lyricAppearanceBand,lyrics3dGroup,style.lyrics3d.enabled,style.lyrics3DAudioScope,style.musicAudioScope,style.lyrics3d.followPosition,style.lyrics3d.facingMode,
                          style.lyrics3dStyle.language,style.lyrics3d.styleId,lyrics3dOriginalTarget,presetPage,presetRevision,
                          customInk,floatingCustomInk,style.speakerRgb>=0,scroll,advanced,layoutRevision};
    }
    std::wstring footerHint()const{
        if(!note.empty())return note;
        if(page==Page::General)
            return editing?L"外观草稿仍处于编辑中，可保存或取消":L"通用设置即时生效并自动保存";
        if(panorama())return L"拖动全景屏移动位置，拖动四角改变大小";
        if(page==Page::Editor&&style.custom)
            return style.language!=caption::Chinese&&!hasOriginals?L"当前字幕库仅含中文":
                L"拖动字幕框移动，左右调宽，四角调字号";
        return dirty?L"修改后点击右侧「保存」生效":L"";
    }
    // Use the model painted by Painter as the cache key. Convert raw meter
    // readings to stable values within their displayed bands.
    Model presentation()const{
        if(page==Page::Recording||page==Page::Hidden)return Model{.page=page,.note=note};
        Model view=*this;
        view.mouse=false;
        view.layoutRevision=0;
        view.level.fill(0);
        if(page==Page::Levels){
            switch(reading(selected)){
                case Reading::Missing:view.level[selected]=-121;break;
                case Reading::Silent:view.level[selected]=-120;break;
                case Reading::Quiet:view.level[selected]=threshold[selected]-1;break;
                case Reading::Audible:view.level[selected]=std::max(-119,threshold[selected]);break;
                case Reading::Off:break;
            }
        }
        return view;
    }
    bool sameVisual(const Model& other)const{return presentation()==other.presentation();}
};
struct Hit {
    Box area;
    Action action{};
    int index{};
    Box track{}; // Full slider track before clipping.
    caption::lyrics3d::Point2 scaleCenter{};
    bool contains(float x,float y)const{
        // Sliders accept both endpoints. Adjacent buttons share no hit pixels.
        switch(action){
            using enum Action;
            case None:
                return x>=area.x&&y>=area.y&&x<=area.x+area.w&&y<=area.y+area.h;
            case Threshold:case Scale:case Backdrop:case Weight:case Outline:case Opacity:
            case NextScale:case NextOpacity:case OverheadDistance:case OverheadScale:case WidthSlider:case Lyrics3DSlider:
            case LyricOffset:case RollingCounts:case LyricAppearanceValue:case LyricAppearanceColor:
            case Lyrics3DWordSlots:case Lyrics3DStateValue:
                return x>=area.x&&y>=area.y&&x<=area.x+area.w&&y<area.y+area.h;
            default:
                return x>=area.x&&y>=area.y&&x<area.x+area.w&&y<area.y+area.h;
        }
    }
};
struct Frame {
    float vw{},vh{};
    Box panel{};
    Page page{};
    std::vector<Hit> controls;
    std::array<Box,4> captions{};
    Box yu7Box{};
    caption::lyrics3d::Point2 yu7Center{};
    int selection{-1},modeIndex{};
    bool captionHandles{};
    StyleTarget styleTarget{};
    int lyricAppearanceBand{};
    Lyrics3DGroup lyrics3dGroup{};
    bool lyrics3dEnabled{},lyrics3dFollowPos{},lyrics3dFollowView{},lyrics3dGround{};
    caption::MusicAudioScope lyrics3dAudioScope{};
    int lyrics3dFacing=caption::lyrics3d::FacingFixedWorld;
    int lyrics3dVisualStyle=caption::lyrics3d::StyleClassic;
    caption::Lyrics3DStyleId lyrics3dStyleId{};
    bool lyrics3dOriginalTarget{};
    caption::Anchor::Lyrics3DStyle lyrics3dStyle;
    int presetPage{};
    unsigned presetRevision{};
    Box body{};
    int scroll{},maxScroll{};
    float scrollTravel{};
    bool panorama{};
    uint64_t layoutRevision{};
    Hit hit(float x,float y,int selected)const{
        if(Hit{panel}.contains(x,y)){
            for(auto& h:controls)if(h.contains(x,y))return h;
            return {};
        }
        if(panorama&&yu7Box.w>0){
            const auto b=yu7Box;
            for(float u:{b.x,b.x+b.w})for(float v:{b.y,b.y+b.h})
                if(std::abs(x-u)<=14&&std::abs(y-v)<=14)return {b,Action::Yu7Corner,3,{},yu7Center};
            if(Hit{b}.contains(x,y))return {b,Action::Yu7Drag,3};
            return {};
        }
        if(page!=Page::Editor||!captionHandles)return {};
        const int count=int(captions.size());
        if(selected>=0&&selected<count){
            auto b=captions[selected];
            if(b.w){
                // Reserve the middle even when a one-line box is short.
                if(std::abs(y-b.y-b.h/2)<=std::max(5.f,b.h/2-8)){
                    if(std::abs(x-b.x)<=10)return {b,Action::WidthLeft,selected};
                    if(std::abs(x-b.x-b.w)<=10)return {b,Action::WidthRight,selected};
                }
                for(float u:{b.x,b.x+b.w})for(float v:{b.y,b.y+b.h})
                    if(std::abs(x-u)<=11&&std::abs(y-v)<=11)return {b,Action::Corner,selected};
                if(Hit{b}.contains(x,y))return {b,Action::Text,selected};
            }
        }
        for(int i=count-1;i>=0;--i){
            if(i==selected)continue;
            auto b=captions[i];
            if(b.w&&Hit{b}.contains(x,y))return {b,Action::Text,i};
        }
        return {};
    }
};
struct Pointer {float x=-1,y=-1,dx=.035f,dy=.07f;bool draw{};};
inline constexpr const wchar_t* labels[]={L"警频",L"路人",L"电台",L"音乐"};
// The same control geometry drives the painted panel and all pointer hits.
struct Painter {
    using Color=Gdiplus::Color;
    Gdiplus::Graphics& g;
    static const wchar_t* panelFace(){
        static const bool available=[]{
            Gdiplus::FontFamily f(L"Noto Sans SC");
            return f.IsAvailable()&&f.IsStyleAvailable(Gdiplus::FontStyleRegular);
        }();
        return available?L"Noto Sans SC":L"Microsoft YaHei UI";
    }
    Gdiplus::FontFamily face{panelFace()};
    std::vector<Hit>& hits;
    static constexpr unsigned white=0xfffafafa,muted=0xffb8b8c0,dim=0xff6e6e78,
        ink=0xff111114,tile=0x26ffffff,line=0x1fffffff,base=0xe30c0d12,green=0xff4ade80,
        tray=0x69000000,trayEdge=0x1cffffff,header=0x5c000000,railBackground=0x42000000,
        switchOff=0x42ffffff,switchKnobOff=0xffc8c8ce;
    static constexpr float H_NAV=32.f,H_CTRL=28.f,H_COMPACT=24.f;
    static constexpr float R_TRAY=6.f,TRAY_PAD=3.f,R_PILL=R_TRAY-TRAY_PAD,R_CTRL=4.f,R_MINI=2.f;
    static constexpr int T_TITLE=20,T_HEAD=15,T_BODY=13,T_CAPTION=12;
    static constexpr float SWITCH_W=44.f,SWITCH_KNOB=18.f,MINI_W=32.f,MINI_H=18.f,MINI_KNOB=14.f;
    static constexpr float left=bodyLeft,right=bodyRight,workWidth=right-left,footer=footerTop;
    static constexpr float column=(workWidth-18)/2,second=left+column+18;
    void rect(float x,float y,float w,float h,unsigned c,float r=0,unsigned border=0){
        if(w<=0||h<=0)return;
        Gdiplus::SolidBrush brush{Color(c)};
        float d=std::min({2*r,w,h});
        if(d<2){g.FillRectangle(&brush,x,y,w,h);return;}
        Gdiplus::GraphicsPath path;
        path.AddArc(x,y,d,d,180.f,90.f);path.AddArc(x+w-d,y,d,d,270.f,90.f);
        path.AddArc(x+w-d,y+h-d,d,d,0.f,90.f);path.AddArc(x,y+h-d,d,d,90.f,90.f);
        path.CloseFigure();g.FillPath(&brush,&path);
        if(border){
            Gdiplus::Pen edge{Color(border)};
            g.DrawPath(&edge,&path);
        }
    }
    void text(float x,float y,float w,float h,const std::wstring& str,unsigned c=white,
              int px=T_BODY,int align=0,bool bold=false){
        Gdiplus::Font font(&face,float(px),bold&&face.IsStyleAvailable(Gdiplus::FontStyleBold)?
            Gdiplus::FontStyleBold:Gdiplus::FontStyleRegular,Gdiplus::UnitPixel);
        Gdiplus::SolidBrush brush{Color(c)};
        Gdiplus::StringFormat format;
        format.SetAlignment(Gdiplus::StringAlignment(align));
        format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        format.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        if(h<50)format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        g.DrawString(str.c_str(),-1,&font,Gdiplus::RectF(x,y,w,h),&format,&brush);
    }
    void button(float x,float y,float w,const std::wstring& s,Action a,int i=0,
                bool on=false,bool enabled=true,float h=H_CTRL,int px=T_BODY){
        rect(x,y,w,h,on?white:enabled?tile:0x10ffffff,R_CTRL);
        text(x,y,w,h,s,on?ink:enabled?white:dim,px,1,on);
        if(enabled)hits.push_back({{x,y,w,h},a,i});
    }
    struct Segment {
        const wchar_t* text;
        int value;
        bool enabled=true;
    };
    void segments(float x,float y,float w,Action action,int selected,std::initializer_list<Segment> items,
                  float h=H_CTRL){
        rect(x+.5f,y+.5f,w-1,h-1,tray,R_TRAY-.5f,trayEdge);
        const float inner=w-2*TRAY_PAD;
        size_t i=0;
        for(const auto& item:items){
            const float start=x+TRAY_PAD+inner*i/items.size();
            const float end=x+TRAY_PAD+inner*++i/items.size();
            const bool active=item.enabled&&item.value==selected;
            if(active)rect(start,y+TRAY_PAD,end-start,h-2*TRAY_PAD,white,R_PILL);
            text(start,y,end-start,h,item.text,active?ink:item.enabled?muted:dim,T_BODY,1,active);
            if(item.enabled)hits.push_back({{start,y,end-start,h},action,item.value});
        }
    }
    void switchTrack(float x,float y,float w,float h,float knob,bool on,bool enabled=true){
        const float pad=(h-knob)/2;
        rect(x,y,w,h,enabled&&on?green:switchOff,h/2);
        rect(on?x+w-pad-knob:x+pad,y+pad,knob,knob,enabled?(on?white:switchKnobOff):dim,knob/2);
    }
    void toggleAt(float x,float y,Action action,bool on,bool enabled=true,int index=0){
        switchTrack(x,y,SWITCH_W,H_COMPACT,SWITCH_KNOB,on,enabled);
        if(enabled)hits.push_back({{x,y,SWITCH_W,H_COMPACT},action,index});
    }
    void toggle(float y,Action action,bool on,int index=0){
        toggleAt(right-SWITCH_W,y,action,on,true,index);
    }
    void slide(float x,float y,float w,float t,Action a,int i=0,bool enabled=true){
        const float pos=x+std::clamp(t,0.f,1.f)*w;
        rect(x,y-2,w,4,0x55ffffff,R_MINI);
        rect(x,y-2,pos-x,4,enabled?white:dim,R_MINI);
        rect(pos-4,y-5,8,10,enabled?white:dim,R_CTRL);
        if(enabled){
            const Box track{x,y-7,w,14};
            hits.push_back({track,a,i,track});
        }
    }
    void metric(float x,float y,float w,const wchar_t* label,const std::wstring& value,
                float fraction,Action action,int index=0,bool enabled=true){
        constexpr float valueWidth=82.f;
        text(x,y,w-valueWidth,20,label,enabled?muted:dim);
        text(x+w-valueWidth,y,valueWidth,20,value,enabled?white:dim,T_BODY,2);
        slide(x+4,y+24,w-8,fraction,action,index,enabled);
    }
    void divider(float y){rect(left,y,workWidth,1,line);}
    void lyricTracks(const caption::Anchor& a,float y,bool floating,bool enabled=true){
        const auto policy=a.lyricPolicy(floating);
        const bool priority=enabled&&policy.language==caption::Dual&&
            (floating?a.lyrics3d.styleId==caption::Lyrics3DStyleId::Classic3D:!(a.custom&&a.monet2D));
        text(left,y,78,H_CTRL,L"双语顺序",priority?muted:dim);
        segments(228,y,right-228,floating?Action::Lyrics3DPrimaryTrack:Action::PrimaryTrack,int(policy.primary),
                 {{L"原文优先",0,priority},{L"中文优先",1,priority}});
        text(left,y+36,144,H_COMPACT,L"隐藏制作人员行",enabled?white:dim);
        toggleAt(left+column-SWITCH_W,y+36,Action::FilterStaffLines,a.filterStaffLines,enabled);
        text(second,y+36,176,H_COMPACT,L"无译文时预览下一句",enabled?white:dim);
        toggleAt(right-SWITCH_W,y+36,Action::FallbackNextLine,a.fallbackNextWhenNoTranslation,
                 enabled&&(floating||!a.custom||!a.rollsLyrics2D()));
        constexpr auto offset=caption::display_fields::lyricOffsetMs;
        metric(left,y+66,column,L"歌词提前 / 延后",std::format(L"{:+} ms",a.lyricOffsetMs),
               (a.lyricOffsetMs-offset.min)/float(offset.max-offset.min),Action::LyricOffset,0,enabled);
    }
    void lyricEffects2D(const Model& m,float y){
        const auto& a=m.style;
        text(left,y,80,H_CTRL,L"歌词点亮",muted);
        segments(228,y,right-228,Action::Lyrics2DReveal,int(a.lyrics2DRevealMode),
                 {{L"整句",0},{L"逐字",1},{L"逐词",2}});
        text(left,y+36,240,H_CTRL,L"自动推算逐字节奏",muted);
        toggle(y+38,Action::Lyrics2DEstimate,a.lyrics2DAllowEstimatedFallback);
        if(a.usesPanorama())return;
        y+=80;
        if(a.rollsLyrics2D()){
            metric(left,y,column,L"显示前几句",std::to_wstring(a.rollingPrevLines),
                   a.rollingPrevLines/4.f,Action::RollingCounts,0);
            metric(second,y,column,L"显示后几句",std::to_wstring(a.rollingNextLines),
                   a.rollingNextLines/4.f,Action::RollingCounts,1);
            if(!a.monet2D){
                text(left,y+42,80,H_CTRL,L"滚动手感",muted);
                segments(228,y+42,right-228,Action::RollingEasing,int(a.rollingEasing),{{L"平滑",0},{L"弹性",1}});
            }
            y+=88;
        }
        divider(y);
        y+=10;
        const int selected=m.lyricAppearanceBand;
        const auto& band=a.lyrics2DTriState.band(selected);
        segments(left,y,488,Action::LyricAppearanceBand,selected,{{L"还没唱到",0},{L"正在唱",1},{L"已经唱过",2}});
        button(right-82,y,82,L"重置此项",Action::LyricAppearanceReset,selected);
        y+=38;
        constexpr float third=(workWidth-36)/3;
        const wchar_t* channels[]{L"红",L"绿",L"蓝"};
        for(int i=0;i<3;++i){
            const auto value=(band.colorRgb>>(16-i*8))&255;
            metric(left+i*(third+18),y,third,channels[i],std::to_wstring(value),
                   value/255.f,Action::LyricAppearanceColor,selected*3+i);
        }
        y+=42;
        using Field=LyricAppearanceField;
        constexpr int fields=int(Field::Count);
        for(int i=0;i<fields;++i){
            withLyricAppearance(band,Field(i),[&](const wchar_t* label,caption::display_fields::Number field,float value){
                const int raw=field.encode(value);
                const auto display=field.units==1000?std::format(L"{:.1f}%",value*100.f):
                    field.units==100?std::format(L"{}%",raw):
                    field.units==10?std::format(L"{:.1f}",value):std::to_wstring(raw);
                metric(i%2?second:left,y+42*(i/2),column,label,display,
                       float(raw-field.min)/(field.max-field.min),Action::LyricAppearanceValue,selected*fields+i);
            });
        }
    }
    void rail(const Model& m){
        rect(0,44,126,footer-44,railBackground);
        rect(125,44,1,footer-44,line);
        const bool category=m.categoryPage();
        for(int i=0;i<4;++i){
            const float y=56+i*38.f;
            const bool on=category&&m.selected==i,enabled=m.categories[i];
            if(on)rect(8,y,110,H_NAV,white,R_CTRL);
            text(16,y,62,H_NAV,labels[i],enabled?(on?ink:muted):dim,T_HEAD,0,on);
            hits.push_back({{8,y,70,H_NAV},Action::Select,i});
            switchTrack(80,y+7,MINI_W,MINI_H,MINI_KNOB,enabled);
            hits.push_back({{78,y,40,H_NAV},Action::Category,i});
        }
        rect(8,216,110,1,line);
        button(8,225,110,L"通用设置",Action::General,0,m.page==Page::General,true,H_NAV,T_HEAD);
        if(m.testing)button(8,263,110,L"诊断",Action::Diagnostics,0,m.page==Page::Tools,true,H_NAV,T_HEAD);
    }
    static const wchar_t* soundStatus(Model::Reading state){
        using enum Model::Reading;
        switch(state){
            case Off:return L"过滤已关";
            case Missing:return L"未测到音量";
            case Silent:return L"当前静音";
            case Quiet:return L"声音太小";
            case Audible:return L"音量达标";
        }
        return L"";
    }
    static constexpr const wchar_t* previewLabel(const caption::Anchor& a){
        return a.notification?L"发送一条通知预览":L"发送一条字幕预览";
    }
    void lyricsSlider(const caption::Anchor& a,float x,float y,float w,Lyrics3DField field,
                      bool enabled=true,bool original=false){
        const auto& spec=lyrics3DMetric(field,original);
        withLyrics3DValue(a,field,original,[&](auto value){
            const float stored=float(value);
            const float shown=stored*spec.displayScale;
            metric(x,y,w,spec.label,std::vformat(spec.format,std::make_wformat_args(shown)),
                   (stored*spec.factor-spec.low)/(spec.high-spec.low),Action::Lyrics3DSlider,int(field),enabled);
        });
    }
    void panorama(const Model& m){
        using namespace caption::lyrics3d;
        using enum Lyrics3DField;
        const auto& a=m.style;
        const auto& cfg=a.lyrics3d;
        const float y=panoramaTop;
        divider(y);
        text(left,y+8,115,H_NAV,L"天际全景屏",white,T_HEAD,0,true);
        if(m.panoramaPreviewOnly())
            text(left+128,y+8,workWidth-128,H_NAV,L"仅预览，切到自定义后生效",muted,T_CAPTION);
        text(left,y+48,80,H_CTRL,L"氛围主题",muted);
        segments(228,y+48,right-228,Action::Lyrics3DYu7Theme,cfg.yu7Theme,
                 {{L"随机",Yu7ThemeAuto},{L"玫瑰",Yu7ThemeRose},{L"电紫",Yu7ThemeViolet},
                  {L"冰蓝",Yu7ThemeViceCyan},{L"琥珀",Yu7ThemeAmber}});
        text(left,y+84,80,H_CTRL,L"中文字体",muted);
        segments(228,y+84,right-228,Action::Lyrics3DYu7ZhFont,cfg.yu7ZhFont,
                 {{L"黑体",Yu7ZhDefault},{L"粗宋",Yu7ZhSkySerif},{L"宋体",Yu7ZhCinemaSerif},
                  {L"小薇",Yu7ZhXiaoWei},{L"文楷",Yu7ZhWenKai}});
        text(left,y+120,80,H_CTRL,L"英文字体",muted);
        segments(228,y+120,right-228,Action::Lyrics3DYu7EnFont,cfg.yu7EnFont,
                 {{L"默认",Yu7FontDefault},{L"衬线",Yu7FontPlayfair},{L"花体",Yu7FontDancing},
                  {L"手写",Yu7FontGreatVibes},{L"手札",Yu7FontParisienne}});
        constexpr float third=(workWidth-36)/3;
        const auto effect=[&](float x,const wchar_t* label,Action action,bool on){
            text(x,y+158,third-SWITCH_W-8,H_COMPACT,label,muted);
            toggleAt(x+third-SWITCH_W,y+158,action,on);
        };
        effect(left,L"星光微粒",Action::Lyrics3DYu7Sparkles,cfg.yu7Sparkles);
        effect(left+third+18,L"氛围光带",Action::Lyrics3DYu7AmbientBar,cfg.yu7AmbientBar);
        effect(right-third,L"逐字流光",Action::Lyrics3DYu7Karaoke,cfg.yu7Karaoke);
        lyricsSlider(a,left,y+194,column,Yu7Scale);
        lyricsSlider(a,second,y+194,column,Yu7CenterScale);
        lyricsSlider(a,left,y+242,third,Yu7WingDensity);
        lyricsSlider(a,left+third+18,y+242,third,Yu7WingSpread);
        lyricsSlider(a,right-third,y+242,third,Yu7BlurStrength);
        button(right-106,y+290,106,L"居中置顶",Action::Lyrics3DYu7ResetPos);
    }
    void audioScope(float y,Action action,caption::MusicAudioScope scope,bool enabled=true){
        text(left,y,72,H_CTRL,L"音源范围",enabled?muted:dim);
        segments(228,y,right-228,action,int(scope),
                 {{L"全部电台",0,enabled},{lyrics3dRadioRangeLabel,1,enabled},
                  {L"仅车内",2,enabled},{L"仅耳机",3,enabled}});
    }
    void advancedButton(float y,bool open){
        divider(y-8);
        button(left,y,148,open?L"▾ 高级设置":L"▸ 高级设置",Action::Advanced,0,open);
    }
    void hudValue(const Model& m,float x,float y,HudField field,bool floating=false){
        withHudValue(m.style,field,floating,[&](const wchar_t* label,caption::display_fields::Number n,auto value){
            const int raw=n.encode(value);
            std::wstring shown=std::to_wstring(raw);
            if(field==HudField::HeadZ)shown=std::format(L"{:.1f}",float(raw)/10.f);
            if(field==HudField::HeadShrinkEnd&&!raw)shown=L"触发距离";
            metric(x,y,column,label,shown,(raw-n.min)/float(n.max-n.min),Action::HudValue,int(field));
        });
    }
    void colorSliders(const Model& m,float y,HudColor color,const wchar_t* label,bool floating,StyleTarget target){
        auto style=m.style;
        const int value=hudColor(style,color,floating,target);
        const bool optional=color==HudColor::Ink||color==HudColor::Speaker;
        const int rgb=value<0?colorDefault(style,color,floating,target):value;
        rect(left,y+2,24,H_COMPACT-4,0xff000000|rgb,R_MINI);
        text(left+32,y,92,H_COMPACT,label,muted);
        if(optional)toggleAt(left+128,y,Action::CustomColor,value>=0,true,int(color));
        constexpr float section=(workWidth-220)/3;
        static constexpr std::array names{L"红",L"绿",L"蓝"};
        for(int i=0;i<3;++i){
            const int channel=(rgb>>(16-i*8))&255;
            metric(left+184+i*(section+12),y-6,section,names[i],std::to_wstring(channel),
                   channel/255.f,Action::ColorChannel,int(color)*3+i,!optional||value>=0);
        }
    }
    void surfaceControls(const Model& m,float y,bool floating,StyleTarget target){
        using enum HudField;
        const auto& a=m.style;
        const auto& type=floating?a.lyrics3dStyle.type:a.type;
        const auto& bg=floating?a.lyrics3dStyle.background:a.background;
        colorSliders(m,y,HudColor::Ink,L"自定义文字色",floating,target);
        colorSliders(m,y+44,HudColor::Outline,L"描边颜色",floating,target);
        colorSliders(m,y+88,HudColor::Glow,L"辉光颜色",floating,target);
        colorSliders(m,y+132,HudColor::Background,L"底板颜色",floating,target);
        const auto pair=[&](float offset,HudField first,HudField secondField){
            hudValue(m,left,y+offset,first,floating);
            hudValue(m,second,y+offset,secondField,floating);
        };
        pair(170,Shadow,ShadowX);
        pair(212,ShadowY,Glow);
        hudValue(m,left,y+254,GlowRadius,floating);
        text(second,y+258,132,H_COMPACT,L"仅夜间启用辉光",muted);
        toggleAt(right-SWITCH_W,y+258,Action::GlowNight,type.glowNightOnly);
        pair(296,BackgroundRadius,BackgroundPadding);
        pair(338,LineSpacing,ParagraphGap);
        hudValue(m,left,y+380,Wrap,floating);
        text(second,y+384,132,H_COMPACT,L"柔光暗底",muted);
        toggleAt(right-SWITCH_W,y+384,Action::RadialBackdrop,bg.radial);
        if(floating)return;
        if(m.selected!=3)colorSliders(m,y+428,HudColor::Speaker,L"说话人颜色",false,target);
        pair(470,FadeIn,FadeOut);
        pair(512,Move,InitialOpacity);
        pair(554,ShortLine,Overlap);
    }
    void content(const Model& m){
        const int i=m.selected;
        const auto& a=m.style;
        const bool music=i==3;
        text(left,128,68,H_CTRL,L"显示语言",muted);
        segments(214,128,right-214,Action::Bilingual,a.language,{{L"仅中文",0},{L"仅原文",1},{L"双语",2}});
        if(!music){
            text(left,164,120,H_CTRL,L"显示说话人");
            toggle(166,Action::Label,m.labels[i],i);
        }else{
            const std::initializer_list<Segment> four={{L"关闭",0},{L"仅中文",1},{L"仅原文",2},{L"两行都开",3}};
            if(a.custom){
                text(left,164,120,H_CTRL,L"歌名独立成行");
                toggle(166,Action::SongTitle,m.showTitle!=0);
            }else{
                text(left,164,68,H_CTRL,L"歌名位置",muted);
                segments(214,164,right-214,Action::SongTitle,m.showTitle,four);
            }
            text(left,200,68,H_CTRL,L"歌词音符",muted);
            segments(214,200,right-214,Action::MusicNotes,m.showNotes,four);
        }
        if(music)audioScope(236,Action::MusicScope,a.musicAudioScope);
        const float filterY=music?274.f:202.f;
        divider(filterY);
        text(left,filterY+9,84,H_CTRL,L"轻声过滤",white,T_HEAD,0,true);
        const auto state=m.reading(i);
        text(226,filterY+9,158,H_CTRL,soundStatus(state),state==Model::Reading::Audible?green:muted);
        toggle(filterY+12,Action::FilterCategory,m.filtered[i],i);
        metric(left,filterY+44,workWidth,L"音量门槛",std::format(L"{} dB",m.threshold[i]),
               (m.threshold[i]+90)/90.f,Action::Threshold,i);
        text(left,filterY+74,132,20,L"字幕更多",dim,T_CAPTION);
        text(right-132,filterY+74,132,20,L"字幕更少",dim,T_CAPTION,2);
        const float triggerY=filterY+108;
        divider(triggerY);
        if(i==1){
            text(left,triggerY+10,68,H_CTRL,L"头顶字幕",muted);
            segments(214,triggerY+10,right-214,Action::Overhead,a.overhead,{{L"关闭",0},{L"头顶+原栏",1},{L"仅头顶",2}});
            if(a.overhead)
                metric(left,triggerY+38,a.custom?232.f:302.f,L"触发距离",std::format(L"{} m",a.overheadDistance),
                       (a.overheadDistance-5)/35.f,Action::OverheadDistance);
        }
        if(music){
            using enum caption::Lyrics2DStyle;
            text(left,triggerY+10,80,H_CTRL,L"2D 歌词样式",muted);
            segments(228,triggerY+10,right-228,Action::LyricsStyle,int(a.lyrics2DStyle()),
                     {{L"经典",int(Classic2D)},{L"滚动",int(Rolling2D)},
                      {L"莫奈",int(Monet2D)},{L"天际全景屏",int(Panorama2D)}});
            if(m.panorama()){
                panorama(m);
                lyricTracks(a,776,false);
                lyricEffects2D(m,888);
            }else{
                lyricTracks(a,428,false);
                if(a.custom)lyricEffects2D(m,536);
            }
        }
        if(!a.custom&&!m.panorama()){
            const float y=music?494.f:i==1?(a.overhead?380.f:356.f):triggerY+10;
            if(!music)text(left,y,336,H_CTRL,a.notification?L"当前使用游戏原生通知":L"当前使用游戏原生字幕",muted,T_CAPTION);
            button(right-140,y,140,previewLabel(a),Action::NativePreview);
        }
        const float advancedY=music?musicAdvancedTop(a):448.f;
        advancedButton(advancedY,m.advanced);
        if(m.advanced){
            using enum HudField;
            hudValue(m,left,advancedY+36,Tail);
            hudValue(m,second,advancedY+36,NativePreview);
            if(i==1){
                hudValue(m,left,advancedY+78,NpcTotal);hudValue(m,second,advancedY+78,NpcGroup);
                hudValue(m,left,advancedY+120,HeadSlots);hudValue(m,second,advancedY+120,HeadZ);
                hudValue(m,left,advancedY+162,HeadShrinkStart);hudValue(m,second,advancedY+162,HeadShrinkEnd);
                hudValue(m,left,advancedY+204,HeadFadeStart);hudValue(m,second,advancedY+204,HeadFadeEnd);
                hudValue(m,left,advancedY+246,HeadBackdrop);
            }
        }
    }
    void appearance(const Model& m){
        const auto& a=m.style;
        if(!a.custom){
            text(left,130,workWidth,H_CTRL,L"当前使用游戏原生样式，字体与显示位置由游戏控制",muted,T_CAPTION);
            text(left,158,workWidth,H_CTRL,m.selected==3?L"显示语言、歌名与歌词音符可在「内容与触发」中调整。":
                 L"显示语言可在「内容与触发」中调整。",muted,T_CAPTION);
            button(left,198,140,previewLabel(a),Action::NativePreview);
            return;
        }
        segments(left,126,114,Action::Align,a.align,{{L"左",0},{L"中",1},{L"右",2}});
        button(262,126,52,L"居中",Action::CenterX);
        text(322,126,60,H_CTRL,L"自动宽度",muted);
        toggleAt(385,128,Action::AutoWidth,!a.widthBP);
        const auto width=a.widthBP?std::format(L"{:g}%",a.widthBP/100.0):std::wstring(L"自动");
        metric(448,124,right-448,L"换行宽度",width,
               (a.widthBP-minWidthBP)/float(maxWidthBP-minWidthBP),Action::WidthSlider);
        text(left,162,34,H_CTRL,L"字体",muted);
        button(178,164,H_COMPACT,L"‹",Action::FaceStep,-1,false,true,H_COMPACT);
        text(204,162,108,H_CTRL,m.fontLabel,white,T_BODY,1);
        button(314,164,H_COMPACT,L"›",Action::FaceStep,1,false,true,H_COMPACT);
        button(344,162,96,L"同步全部字体",Action::ApplyType);
        metric(452,160,right-452,backdropLabel,std::format(L"{}%",a.backdrop),a.backdrop/100.f,Action::Backdrop);
        divider(198);

        using enum StyleTarget;
        const auto target=availableStyle(m.styleTarget,m.selected,a,m.showTitle);
        const auto tab=[&](StyleTarget t,const wchar_t* name){
            return Segment{name,int(t),styleAvailable(t,m.selected,a,m.showTitle)};
        };
        const auto chinese=tab(Chinese,L"中文正文"),original=tab(Original,L"原文");
        if(m.selected==3)
            segments(left,208,394,Action::SelectStyle,int(target),{chinese,original,tab(Title,L"歌名"),tab(Next,L"下一句")});
        else if(m.selected==1)
            segments(left,208,394,Action::SelectStyle,int(target),{chinese,original,tab(Overhead,L"头顶字幕")});
        else
            segments(left,208,260,Action::SelectStyle,int(target),{chinese,original});
        button(right-82,208,82,L"重置此项",Action::ResetStyle);
        advancedButton(462,m.advanced);
        if(m.advanced)surfaceControls(m,502,false,
            target==Next||target==Overhead?StyleTarget::Chinese:target);

        if(target==Next){
            metric(left,254,column,L"字号",std::format(L"{}%",a.nextScale),(a.nextScale-50)/100.f,Action::NextScale);
            metric(second,254,column,L"不透明度",std::format(L"{}%",a.nextOpacity),a.nextOpacity/100.f,Action::NextOpacity);
            text(left,314,workWidth,H_COMPACT,L"下一句继承当前歌词的字体、字重、描边与颜色。",muted,T_CAPTION);
            text(left,340,workWidth,H_COMPACT,L"如需关闭下一句滚动显示，请前往「内容与触发」。",dim,T_CAPTION);
            return;
        }
        if(target==Overhead){
            metric(left,254,column,L"字号",std::format(L"{}%",a.overheadScale),(a.overheadScale-50)/150.f,Action::OverheadScale);
            hudValue(m,second,254,HudField::HeadBackdrop);
            text(left,314,workWidth,H_COMPACT,L"头顶字幕触发模式与距离请在「内容与触发」中调整。",muted,T_CAPTION);
            return;
        }
        const auto style=subStyle(a,target);
        static constexpr const wchar_t* weights[]={L"细体",L"常规",L"中粗",L"粗体",L"特粗"};
        metric(left,248,column,L"字号",std::format(L"{}%",style.scale),(style.scale-50)/150.f,Action::Scale);
        metric(second,248,column,L"字重",std::format(L"{} · {}",weights[std::clamp((style.weight-400)/100,0,4)],style.weight),
               (style.weight-400)/400.f,Action::Weight);
        metric(left,296,column,L"不透明度",std::format(L"{}%",style.opacity),style.opacity/100.f,Action::Opacity);
        metric(second,296,column,L"描边粗细",std::format(L"{:.1f} px",style.outline),style.outline/6.f,Action::Outline);
        static constexpr const wchar_t* colors[]={L"中文颜色",L"原文颜色",L"歌名颜色"};
        text(left,352,68,H_COMPACT,colors[int(target)],muted);
        for(int i=0;i<int(caption::palette.size());++i){
            const float x=221+i*51.f;
            if(i==style.ink&&style.customInkRgb<0)rect(x-2,350,42,H_CTRL,white,R_CTRL);
            rect(x,352,38,H_COMPACT,0xff000000|caption::palette[i],R_MINI);
            if(i==style.ink&&style.customInkRgb<0)text(x,352,38,H_COMPACT,L"✓",ink,T_HEAD,1,true);
            hits.push_back({{x,352,38,H_COMPACT},Action::InkColor,i});
        }
        text(left,387,workWidth,H_COMPACT,L"提示：原文 / 歌名 / 下一句的字号均以中文「基础字号」为 100% 等比缩放",dim,T_CAPTION);
    }
    void lyrics3DHeader(const Model& m){
        text(left,128,96,H_CTRL,L"3D 悬浮歌词",white,T_HEAD,0,true);
        toggleAt(244,130,Action::Lyrics3DEnabled,m.style.lyrics3d.enabled);
        segments(298,128,right-298,Action::Lyrics3DGroup,int(lyrics3DTabGroup(m.lyrics3dGroup)),
                 {{lyrics3dGroupLabels[0],0},{lyrics3dGroupLabels[1],1},
                  {lyrics3dGroupLabels[2],2},{lyrics3dGroupLabels[3],3}});
        divider(164);
    }
    void lyrics3D(const Model& m){
        using enum Lyrics3DField;
        const auto& a=m.style;
        const auto& cfg=a.lyrics3d;
        const auto& style=a.lyrics3dStyle;
        const bool enabled=cfg.enabled;
        const bool original=m.lyrics3dOriginalTarget;
        const auto slider=[&](float x,float y,Lyrics3DField field,bool active){
            lyricsSlider(a,x,y,column,field,active,original);
        };
        const auto color=enabled?muted:dim;
        const auto reset=[&](float y){
            button(right-112,y,112,L"重置 3D 设置",Action::Lyrics3DReset,0,false,
                   m.canResetLyrics3D,H_COMPACT,T_CAPTION);
        };
        const auto advanced=[&](float y){
            divider(y-10);
            button(left,y,148,m.advanced?L"▾ 高级设置":L"▸ 高级设置",Action::Advanced,0,m.advanced);
        };
        switch(lyrics3DTabGroup(m.lyrics3dGroup)){
            case Lyrics3DGroup::Basic:{
                audioScope(174,Action::Lyrics3DRange,a.lyrics3DAudioScope,enabled);
                if(a.lyrics3DAudioScope!=caption::MusicAudioScope::All){
                    const wchar_t* modes[]={L"原生字幕",L"原生通知",L"自定义"};
                    text(left,212,174,H_COMPACT,lyrics3dFallbackLabel,color);
                    text(320,212,right-382,H_COMPACT,modes[mode(a)],color,T_CAPTION,2);
                    toggleAt(right-SWITCH_W,212,Action::Lyrics3DFallback,cfg.fallbackOutsideCar,enabled);
                }
                text(left,248,124,H_CTRL,L"开启电影视角时",color);
                segments(276,248,right-276,Action::Lyrics3DCinematic,cfg.cinematicMode,
                         {{L"继续 3D",0,enabled},{L"改回 2D",1,enabled},{L"隐藏",2,enabled}});
                text(left,294,78,H_CTRL,L"悬浮样式",color);
                segments(228,294,right-228,Action::Lyrics3DSongStyle,int(cfg.styleId),
                         {{L"经典 3D",0,enabled},{L"流光",1,enabled},{L"云阶",2,enabled}});
                const bool folia=caption::lyrics::usesBottomTranslationOverlay(cfg.styleId);
                const float y=340.f;
                if(folia){
                    text(left,y,86,H_CTRL,L"歌词位置",color);
                    text(228,y,workWidth-86,H_CTRL,L"原文在空间中悬浮，译文固定在屏幕底部",color);
                }else{
                    text(left,y,68,H_CTRL,L"显示语言",color);
                    segments(222,y,right-222,Action::Lyrics3DLanguage,style.language,
                             {{L"仅中文",caption::Chinese,enabled},{L"仅原文",caption::Original,enabled},
                              {L"双语",caption::Dual,enabled}});
                }
                text(left,y+38,68,H_CTRL,L"对齐方式",color);
                segments(222,y+38,right-222,Action::Lyrics3DAlign,style.align,
                         {{L"左",0,enabled},{L"中",1,enabled},{L"右",2,enabled}});
                text(left,y+76,96,H_COMPACT,L"显示歌名",color);
                toggleAt(left+column-SWITCH_W,y+76,Action::Lyrics3DShowTitle,style.showTitle,enabled);
                text(second,y+76,96,H_COMPACT,L"显示音符",color);
                toggleAt(right-SWITCH_W,y+76,Action::Lyrics3DShowNotes,style.showNotes,enabled);
                divider(454);
                reset(468);
                text(left,500,78,H_CTRL,L"显影方式",color);
                segments(228,500,right-228,Action::Lyrics3DReveal,int(style.revealMode),
                         {{L"整句",0,enabled},{L"逐字",1,enabled},{L"逐词",2,enabled}});
                text(left,544,186,H_CTRL,L"自动推算逐字节奏",color);
                toggleAt(right-SWITCH_W,546,Action::Lyrics3DEstimate,style.allowEstimatedFallback,enabled);
                if(folia){
                    text(left,582,78,H_CTRL,L"词块呈现",color);
                    segments(228,582,right-228,Action::Lyrics3DWordPresentation,int(style.wordPresentation),
                             {{L"句内显影",0,enabled},{L"空间词块",1,enabled}});
                    constexpr auto slots=caption::display_fields::lyrics3DMaxWordSlots;
                    metric(left,620,workWidth,L"同屏词块上限",std::format(L"{} 个",style.maxWordSlots),
                           (style.maxWordSlots-slots.min)/float(slots.max-slots.min),
                           Action::Lyrics3DWordSlots,0,enabled&&style.wordPresentation==caption::Lyrics3DWordPresentation::Spatial);
                }
                break;
            }
            case Lyrics3DGroup::Motion:{
                using namespace caption::lyrics3d;
                text(left,174,144,H_COMPACT,L"位置跟随",color);
                toggleAt(left+column-SWITCH_W,174,Action::Lyrics3DFollowPos,cfg.followPosition,enabled);
                text(second,174,144,H_COMPACT,L"视角跟随",color);
                toggleAt(right-SWITCH_W,174,Action::Lyrics3DFollowView,cfg.followView,enabled);
                text(left,210,68,H_CTRL,L"字幕朝向",color);
                segments(222,210,right-222,Action::Lyrics3DFacing,cfg.facingMode,
                         {{L"固定世界",FacingFixedWorld,enabled},{L"面向角色",FacingEntity,enabled},
                          {L"面向镜头",FacingCamera,enabled}});
                const bool backsideEnabled=enabled&&cfg.facingMode!=FacingCamera;
                text(left,248,68,H_CTRL,L"背面显示",backsideEnabled?muted:dim);
                segments(222,248,right-222,Action::Lyrics3DBackside,cfg.backsideMode,
                         {{L"镜像反字",BacksideMirror,backsideEnabled},{L"正向可读",BacksideFlipReadable,backsideEnabled},
                          {L"背面隐藏",BacksideHide,backsideEnabled}});
                slider(left,286,MaxPitch,enabled&&cfg.facingMode==FacingCamera);
                slider(second,286,MaxYawFollow,enabled&&cfg.facingMode!=FacingFixedWorld);
                slider(left,332,YawTilt,enabled);
                slider(second,332,Roll,enabled);
                text(left,378,180,H_COMPACT,L"避开遮挡人物/载具",color);
                toggleAt(left+column-SWITCH_W,378,Action::Lyrics3DAvoidEntity,cfg.avoidEntityOverlap,enabled);
                text(second,378,110,H_COMPACT,L"回屏保持",color);
                toggleAt(right-SWITCH_W,378,Action::Lyrics3DStayOnScreen,cfg.stayOnScreen,enabled);
                text(left,414,88,H_CTRL,L"入退场动效",color);
                segments(246,414,right-246,Action::Lyrics3DTransition,cfg.transitionStyle,
                         {{L"淡入淡出",TransitionFade,enabled},{L"缩放弹出",TransitionScale,enabled},
                          {L"上下漂移",TransitionDrift,enabled}});
                advanced(motionAdvancedTop);
                if(m.advanced){
                    slider(left,500,InitialSpeed,enabled&&!cfg.followPosition);
                    slider(second,500,Decay,enabled&&!cfg.followPosition);
                    text(left,542,170,H_COMPACT,L"切机位时旧句柔和淡出",color);
                    toggleAt(left+column-SWITCH_W,542,Action::Lyrics3DCutFade,cfg.cinematicCutFade,enabled);
                }
                break;
            }
            case Lyrics3DGroup::Space:
                text(left,174,160,H_COMPACT,L"避免字幕沉入地面",color);
                toggleAt(left+column-SWITCH_W,174,Action::Lyrics3DGround,cfg.aboveGround,enabled);
                slider(left,210,Distance,enabled);slider(second,210,ExtraDistance,enabled);
                slider(left,255,HeightOffset,enabled);slider(second,255,SpeedMaxRef,enabled);
                slider(left,300,FadeIn,enabled);slider(second,300,FadeOut,enabled);
                slider(left,345,MaxLines,enabled);slider(second,345,MaxDistance,enabled);
                slider(left,390,LineSpacing,enabled);slider(second,390,FarFadeStart,enabled);
                advanced(spaceAdvancedTop);
                if(m.advanced){
                    slider(left,502,Spread,enabled);slider(second,502,DistanceRandom,enabled);
                    slider(left,540,Height,enabled);slider(second,540,GroundClearance,enabled&&cfg.aboveGround);
                    slider(left,586,CenterAvoidRatio,enabled);slider(second,586,SpeedFilter,enabled);
                    slider(left,632,SpeedDeadzone,enabled);
                }
                break;
            case Lyrics3DGroup::Style:{
                const int language=a.lyricPolicy(true).language;
                text(left,172,34,H_COMPACT,L"字体",color);
                button(178,172,H_COMPACT,L"‹",Action::Lyrics3DFont,-1,false,enabled,H_COMPACT);
                text(204,172,140,H_COMPACT,m.fontLabel,enabled?white:dim,T_BODY,1);
                button(350,172,H_COMPACT,L"›",Action::Lyrics3DFont,1,false,enabled,H_COMPACT);
                slider(second,172,Backdrop,enabled);
                segments(left,212,220,Action::Lyrics3DStyleTarget,original,
                         {{L"中文正文",0,enabled&&language!=caption::Original},
                          {L"原文",1,enabled&&language!=caption::Chinese}});
                reset(212);
                slider(left,252,Scale,enabled);slider(second,252,Weight,enabled);
                slider(left,298,Opacity,enabled);slider(second,298,Outline,enabled);
                text(left,348,66,H_COMPACT,original?L"原文颜色":L"中文颜色",color);
                const int selectedInk=original?style.originalStyle.ink:style.type.ink;
                for(int i=0;i<int(caption::palette.size());++i){
                    const float x=215+i*45.f;
                    rect(x,348,38,H_COMPACT,(enabled?0xff000000:0x50000000)|caption::palette[i],R_MINI);
                    const int rgb=original?style.originalStyle.customInkRgb:style.type.customInkRgb;
                    if(i==selectedInk&&rgb<0)text(x,348,38,H_COMPACT,L"✓",enabled?ink:dim,T_HEAD,1,true);
                    if(enabled)hits.push_back({{x,348,38,H_COMPACT},Action::Lyrics3DInk,i});
                }
                text(left,382,workWidth,H_COMPACT,L"原文样式与中文独立可调，原文字号按中文字号等比缩放",dim,T_CAPTION);
                lyricTracks(a,408,true,enabled);
                advancedButton(520,m.advanced);
                if(m.advanced)surfaceControls(m,558,true,original?StyleTarget::Original:StyleTarget::Chinese);
                lyrics3DStateEditor(m,m.advanced?992.f:566.f);
                break;
            }
            default:break;
        }
    }
    void lyrics3DStateEditor(const Model& m,float y){
        const bool enabled=m.style.lyrics3d.enabled;
        const int state=lyrics3DStateIndex(m.lyrics3dGroup);
        const auto& look=m.style.lyrics3dStyle.triState.band(state);
        divider(y);
        text(left,y+10,88,H_CTRL,L"歌词状态",enabled?muted:dim);
        segments(234,y+10,right-234,Action::Lyrics3DState,state,
                 {{L"还没唱到",0,enabled},{L"正在唱",1,enabled},{L"已经唱过",2,enabled}});
        text(left,y+50,66,H_CTRL,L"文字颜色",enabled?muted:dim);
        for(int i=0;i<int(caption::palette.size());++i){
            const float x=234+i*45.f;
            rect(x,y+50,38,H_CTRL,(enabled?0xff000000:0x50000000)|caption::palette[i],R_CTRL);
            if(look.colorRgb==caption::palette[i])text(x,y+50,38,H_CTRL,L"✓",ink,T_BODY,1,true);
            if(enabled)hits.push_back({{x,y+50,38,H_CTRL},Action::Lyrics3DStateColor,i});
        }
        rect(right-38,y+50,38,H_CTRL,0xff000000|look.colorRgb,R_CTRL);
        constexpr std::array names{L"不透明度",L"大小",L"发光"};
        for(int i=0;i<int(names.size());++i){
            const auto spec=lyrics3DStateFields[i];
            const int value=spec.encode(look.*lyrics3DStateValues[i]);
            metric(i==1?second:left,y+(i==2?132:86),column,names[i],std::format(L"{}%",value),
                   (value-spec.min)/float(spec.max-spec.min),Action::Lyrics3DStateValue,i,enabled);
        }
        constexpr std::array channels{L"红色",L"绿色",L"蓝色"};
        constexpr float channelWidth=(workWidth-36)/3;
        for(int i=0;i<int(channels.size());++i){
            const auto value=(look.colorRgb>>(16-8*i))&255u;
            metric(left+i*(channelWidth+18),y+176,channelWidth,channels[i],std::to_wstring(value),
                   value/255.f,Action::Lyrics3DStateValue,int(names.size())+i,enabled);
        }
    }
    void presets(const Model& m){
        constexpr float rowHeight=36;
        const auto row=[&](const PresetItem& item,float y,bool builtin){
            const float textWidth=workWidth-(builtin?92.f:196.f);
            text(left,y,textWidth,18,item.name,white,T_BODY);
            text(left,y+18,textWidth,16,item.summary,muted,T_CAPTION);
            button(builtin?right-72:right-184,y+5,72,item.applied?L"已套用":L"套用",
                   builtin?Action::PresetApplyBuiltin:Action::PresetApplyUser,item.index,
                   item.applied,!item.applied,H_COMPACT,T_CAPTION);
            if(!builtin){
                button(right-106,y+5,50,L"覆盖",Action::PresetOverwrite,item.index,false,true,H_COMPACT,T_CAPTION);
                button(right-50,y+5,50,L"删除",Action::PresetDelete,item.index,false,true,H_COMPACT,T_CAPTION);
            }
        };
        text(left,124,workWidth,20,L"官方预设",white,T_HEAD,0,true);
        float y=146;
        for(const auto& item:m.builtinPresets){row(item,y,true);y+=rowHeight;}
        divider(y);
        y+=7;
        text(left,y,158,H_COMPACT,std::format(L"我的预设（{} / {}）",m.userPresetCount,m.maxUserPresets),
             white,T_HEAD,0,true);
        if(m.presetPageCount>1){
            button(306,y,24,L"‹",Action::PresetPageStep,-1,false,m.presetPage>0,H_COMPACT);
            text(334,y,40,H_COMPACT,std::format(L"{}/{}",m.presetPage+1,m.presetPageCount),muted,T_CAPTION,1);
            button(378,y,24,L"›",Action::PresetPageStep,1,false,m.presetPage+1<m.presetPageCount,H_COMPACT);
        }
        button(right-164,y,164,L"+ 保存当前为新预设",Action::PresetSaveNew,0,false,
               m.userPresetCount<m.maxUserPresets,H_COMPACT,T_CAPTION);
        y+=29;
        if(m.userPresets.empty())
            text(left,y,workWidth,28,L"暂无自定义预设，点击右上角保存当前设置；可在 Presets.ini 中自定义名称。",
                 muted,T_CAPTION);
        for(const auto& item:m.userPresets){row(item,y,false);y+=rowHeight;}
    }
    void general(const Model& m){
        const auto row=[&](float y,const wchar_t* title,const wchar_t* detail){
            text(left,y,410,20,title,white,T_BODY,0,true);
            text(left,y+20,410,20,detail,muted,T_CAPTION);
            divider(y+49);
        };
        row(130,L"全局轻声过滤",L"开启后会略过低于音量门槛的字幕");
        if(m.filterCount()>0&&m.filterCount()<4)
            text(right-138,135,84,H_COMPACT,m.filterLabel(),muted,T_CAPTION,2);
        toggle(135,Action::Filter,m.filterCount()==4);
        row(192,L"全局显示说话人",L"在警频、路人与电台的字幕前显示说话人");
        toggle(199,Action::Speaker,m.showSpeaker);
        row(254,L"字幕切换动画",L"切句时让字幕平滑进出");
        toggle(261,Action::SmoothMotion,m.smoothMotion);
        row(316,L"自定义字体清晰度",L"倍率越高，字体越细腻，绘制开销也越大");
        segments(right-238,321,238,Action::Supersample,m.supersample,{{L"1× 流畅",1},{L"2× 均衡",2},{L"4× 极清",4}});
        text(left,373,workWidth,32,L"按 "+m.hotkey+L" 打开面板，按 Esc 关闭。拖动顶栏可移动面板。",muted,T_CAPTION);
    }
    void diagnostics(const Model& m){
        button(left,128,column,m.recording?L"停止录音":L"录制游戏声音",Action::Record,0,m.recording);
        button(second,128,column,m.capturing?L"停止采集":L"采集诊断数据",Action::Capture,0,m.capturing);
        text(left,166,workWidth,219,m.diagnostics,white,T_BODY);
        if(m.capturing){
            text(left,389,56,H_CTRL,L"标记",muted);
            for(int i=0;i<9;++i)button(209+i*46.f,389,41,std::to_wstring(i+1),Action::Marker,i);
        }
    }
    void body(const Model& m){
        const int limit=m.maxScroll(),offset=std::clamp(m.scroll,0,limit);
        const auto clip=bodyViewport(m.page);
        const auto state=g.Save();
        g.SetClip(Gdiplus::RectF(clip.x,clip.y,clip.w,clip.h));
        g.TranslateTransform(0,-float(offset));
        const auto start=hits.size();
        switch(m.page){
            case Page::Levels:content(m);break;
            case Page::Editor:appearance(m);break;
            case Page::Lyrics3D:lyrics3D(m);break;
            case Page::Presets:presets(m);break;
            case Page::General:general(m);break;
            case Page::Tools:diagnostics(m);break;
            default:break;
        }
        g.Restore(state);
        auto visible=hits.begin()+start;
        for(auto src=visible;src!=hits.end();++src){
            auto item=*src;
            if(item.track.w)item.track.y-=offset;
            const auto [x,y,w,h]=item.area;
            const float x0=std::max(x,clip.x),x1=std::min(x+w,clip.x+clip.w);
            const float y0=std::max(y-offset,clip.y),y1=std::min(y+h-offset,clip.y+clip.h);
            if(x1<=x0||y1<=y0)continue;
            item.area={x0,y0,x1-x0,y1-y0};
            *visible++=item;
        }
        hits.erase(visible,hits.end());
        if(limit){
            const auto thumb=scrollThumb(m.page,offset,limit);
            const auto scrollbar=scrollbarTrack(m.page);
            rect(scrollbar.x,scrollbar.y,scrollbar.w,scrollbar.h,tray,scrollbar.w/2);
            rect(thumb.x,thumb.y,thumb.w,thumb.h,muted,thumb.w/2);
            hits.push_back({thumb,Action::ScrollThumb});
        }
    }
    void paint(const Model& m){
        constexpr float top=44.f,closeX=panelWidth-44.f,closeY=8.f;
        const float h=float(height(m.page));
        rect(0,0,panelWidth,h,base);
        if(m.page==Page::Recording){text(16,0,panelWidth-32,h,m.note,white,T_HEAD);return;}
        rect(0,0,panelWidth,top,header);
        rect(0,top-1,panelWidth,1,line);
        text(16,0,400,top,L"LEONIDA CUE  |  字幕设置",white,T_HEAD,0,true);
        button(closeX,closeY,H_CTRL,L"×",Action::Close);
        hits.push_back({{0,0,closeX,top},Action::Move});
        hits.push_back({{closeX+H_CTRL,0,panelWidth-closeX-H_CTRL,top},Action::Move});
        hits.push_back({{closeX,0,H_CTRL,closeY},Action::Move});
        hits.push_back({{closeX,closeY+H_CTRL,H_CTRL,top-closeY-H_CTRL},Action::Move});
        rail(m);
        const bool category=m.categoryPage();
        if(category){
            text(left,52,150,H_NAV,labels[m.selected],white,T_TITLE,0,true);
            segments(right-278,54,278,Action::Mode,mode(m.style),{{L"原生字幕",0},{L"原生通知",1},{L"自定义",2}});
            divider(116);
            const auto tab=[&](float x,const wchar_t* label,Action action,bool active){
                constexpr float w=114.f;
                text(x,88,w,H_CTRL,label,active?white:muted,T_HEAD,1,active);
                if(active)rect(x,115,w,2,white,R_MINI);
                hits.push_back({{x,88,w,H_CTRL},action});
            };
            tab(left,L"内容与触发",Action::Content,m.page==Page::Levels);
            tab(264,L"外观与排版",Action::Layout,m.page==Page::Editor);
            if(m.selected==3){
                tab(386,L"3D 悬浮",Action::Lyrics3DTab,m.page==Page::Lyrics3D);
                if(m.style.lyrics3d.enabled)rect(480,99,6,6,green,3);
            }
            tab(m.selected==3?508.f:386.f,L"预设",Action::PresetsTab,m.page==Page::Presets);
            if(m.page==Page::Lyrics3D)lyrics3DHeader(m);
        }else{
            text(left,52,workWidth,H_NAV,m.page==Page::General?L"通用设置":L"诊断",white,T_TITLE,0,true);
            divider(116);
        }
        body(m);

        rect(0,footer,panelWidth,1,line);
        if(category||m.editing){
            button(12,footer+10,54,L"撤销",Action::Undo,0,false,m.canUndo);
            button(72,footer+10,54,L"重做",Action::Redo,0,false,m.canRedo);
        }
        if(category)button(132,footer+10,80,m.page==Page::Levels?L"重置门槛":L"重置本类",
                           Action::Reset,0,false,m.canReset);
        if(m.editing){
            button(right-130,footer+10,58,L"取消",Action::Cancel);
            button(right-64,footer+10,64,L"保存",Action::Save,0,true);
        }
        const float hintX=category?222.f:m.editing?136.f:left;
        text(hintX,footer+8,(m.editing?right-140:right)-hintX,32,m.footerHint(),muted,T_CAPTION);
        Gdiplus::Pen border{Color(0x29ffffff)};
        g.DrawRectangle(&border,.5f,.5f,panelWidth-1,h-1);
    }
};
struct Surface {
    // Keep both axes within the 1024px VISE canvas limit.
    static constexpr int textureWidth=1024;
    static constexpr float density=textureWidth/panelWidth;
    static int textureHeight(int h){return int(std::ceil(h*density));}
    ULONG_PTR context{};
    uint32_t id{};
    Model cached;
    std::vector<Hit> controls;
    void clear(const caption::CanvasApi& api){
        if(id)api.destroy(api.ctx,id);
        if(context)Gdiplus::GdiplusShutdown(context);
        context=0;id=0;
    }
    bool raster(const Model& model,std::vector<uint8_t>& pixels){
        if(!context){
            Gdiplus::GdiplusStartupInput input;
            if(Gdiplus::GdiplusStartup(&context,&input,nullptr)!=Gdiplus::Ok)return false;
        }
        int h=height(model.page);
        const int th=textureHeight(h);
        pixels.resize(size_t(textureWidth)*th*4);
        Gdiplus::Bitmap bmp(textureWidth,th,textureWidth*4,PixelFormat32bppARGB,pixels.data());
        {
            Gdiplus::Graphics g(&bmp);
            g.Clear(Gdiplus::Color(0,0,0,0));g.ScaleTransform(density,float(th)/h);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
            controls.clear();
            Painter pen{.g=g,.hits=controls};
            if(!pen.face.IsAvailable())return false;
            pen.paint(model);
        }
        for(size_t i=0;i<pixels.size();i+=4)std::swap(pixels[i],pixels[i+2]);
        return true;
    }
    bool draw(const caption::CanvasApi& api,const Model& model,Pointer cursor,Frame& frame){
        int h=height(model.page);
        auto view=model.presentation();
        if(!id||view!=cached){
            std::vector<uint8_t> pixels;
            if(!raster(view,pixels))return false;
            if(id&&height(cached.page)!=h){api.destroy(api.ctx,id);id=0;}
            if(!id)id=api.create(api.ctx,textureWidth,textureHeight(h));
            if(!id)return false;
            if(!api.update(api.ctx,id,pixels.data(),pixels.size(),textureWidth*4)){
                api.destroy(api.ctx,id);id=0;
                return false;
            }
            cached=std::move(view);
        }
        const float scale=std::min({std::clamp(frame.vh/1000.f,.85f,1.8f),
                                   frame.vw/(panelWidth+10.f),std::max(0.f,frame.vh-10)/h});
        const float w=panelWidth*scale,hh=h*scale;
        const float x=std::clamp(cursor.dx*frame.vw,0.f,frame.vw-w);
        const float y=std::clamp(cursor.dy*frame.vh,0.f,frame.vh-hh);
        setGeometry(model,frame,{x,y,w,hh});
        if(api.draw(api.ctx,id,x,y,w,hh,1,1,1,1))return true;
        // Stale surface after a renderer reset. Recreate on the next retry.
        api.destroy(api.ctx,id);id=0;
        return false;
    }
    void setGeometry(const Model& model,Frame& frame,Box panel)const{
        const float scale=panel.w/panelWidth;
        const auto map=[&](Box b){
            const auto [u,v,w,h]=b;
            const float x0=panel.x+u*scale,y0=panel.y+v*scale;
            return Box{x0,y0,panel.x+(u+w)*scale-x0,panel.y+(v+h)*scale-y0};
        };
        frame.page=model.page;
        frame.selection=model.selected;
        frame.modeIndex=mode(model.style);
        frame.captionHandles=model.page==Page::Editor&&model.style.custom;
        frame.styleTarget=model.styleTarget;
        frame.lyricAppearanceBand=model.lyricAppearanceBand;
        frame.lyrics3dGroup=model.lyrics3dGroup;
        frame.lyrics3dEnabled=model.style.lyrics3d.enabled;
        frame.lyrics3dAudioScope=model.style.lyrics3DAudioScope;
        frame.lyrics3dFollowPos=model.style.lyrics3d.followPosition;
        frame.lyrics3dFollowView=model.style.lyrics3d.followView;
        frame.lyrics3dGround=model.style.lyrics3d.aboveGround;
        frame.lyrics3dFacing=model.style.lyrics3d.facingMode;
        frame.lyrics3dVisualStyle=model.style.lyrics3d.visualStyle;
        frame.lyrics3dStyleId=model.style.lyrics3d.styleId;
        frame.lyrics3dOriginalTarget=model.lyrics3dOriginalTarget;
        if(model.page==Page::Lyrics3D)frame.lyrics3dStyle=model.style.lyrics3dStyle;
        frame.presetPage=model.presetPage;
        frame.presetRevision=model.presetRevision;
        frame.panel=panel;
        frame.body=map(bodyViewport(model.page));
        frame.panorama=model.panorama();
        frame.maxScroll=model.maxScroll();
        frame.scroll=std::clamp(model.scroll,0,frame.maxScroll);
        frame.scrollTravel=frame.maxScroll?
            (scrollbarTrack(model.page).h-scrollThumb(model.page,0,frame.maxScroll).h)*scale:0.f;
        frame.layoutRevision=model.layoutRevision;
        frame.controls.clear();
        frame.controls.reserve(controls.size());
        for(auto item:controls){
            item.area=map(item.area);
            if(item.track.w)item.track=map(item.track);
            frame.controls.push_back(item);
        }
    }
};
}
