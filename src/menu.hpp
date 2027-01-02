#pragma once
#include "hud.hpp"
#include <format>
#include <initializer_list>
#include <type_traits>
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")

namespace menu {
using caption::Box;
enum class Action {None,Move,Close,Filter,Layout,Select,Threshold,Reset,Mode,Scale,
    Align,Backdrop,Save,Cancel,Undo,Redo,Diagnostics,Record,Capture,Marker,Text,Corner,Speaker,
    FaceStep,Weight,InkColor,Outline,ApplyType,Category,Label,SongTitle,WidthLeft,WidthRight,AutoWidth,CenterX,Opacity,Bilingual,Rolling,NextScale,NextOpacity,MusicNotes,
    Overhead,OverheadDistance,OverheadScale,SmoothMotion,Content,General,WidthSlider,NativePreview,FilterCategory,Supersample,
    SelectStyle,ResetStyle,Lyrics3DTab,Lyrics3DGroup,Lyrics3DEnabled,Lyrics3DRange,Lyrics3DFallback,
    Lyrics3DFollowPos,Lyrics3DFollowView,
    Lyrics3DGround,Lyrics3DFacing,Lyrics3DBackside,Lyrics3DLanguage,Lyrics3DAlign,Lyrics3DShowTitle,Lyrics3DShowNotes,
    Lyrics3DReset,Lyrics3DFont,Lyrics3DStyleTarget,Lyrics3DInk,Lyrics3DSlider,
    Lyrics3DVehicleOnly,Lyrics3DVisualStyle,Lyrics3DYu7Theme,Lyrics3DYu7ZhFont,Lyrics3DYu7EnFont,Lyrics3DYu7Sparkles,Lyrics3DYu7AmbientBar,Lyrics3DYu7Karaoke,
    Lyrics3DYu7ResetPos,Yu7Drag,Yu7Corner,
    PresetsTab,PresetApplyBuiltin,PresetApplyUser,PresetSaveNew,PresetOverwrite,PresetDelete,PresetPageStep};
enum class Page {Hidden,Levels,Editor,General,Tools,Recording,Lyrics3D,Presets};
enum class Lyrics3DGroup {Basic,Motion,Space,Style,Skyscreen};
inline constexpr std::array lyrics3dGroupLabels{L"基础",L"跟随",L"空间",L"外观",L"天际全景屏"};
inline constexpr wchar_t lyrics3dRadioRangeLabel[]=L"车内/耳机电台";
inline constexpr wchar_t lyrics3dFallbackLabel[]=L"其余场景回退常规";
inline constexpr const wchar_t* backdropLabel=L"背景不透明度";
enum class Lyrics3DField {
    InitialSpeed,Decay,FadeIn,FadeOut,Distance,ExtraDistance,Spread,Height,HeightOffset,DistanceRandom,
    Scale,Opacity,Outline,Weight,Backdrop,YawTilt,
    Yu7WingDensity,Yu7WingSpread,Yu7BlurStrength,Yu7Scale,Yu7CenterScale
};
struct Lyrics3DMetric {
    const wchar_t* label;
    const wchar_t* format;
    int low,high,step=1;
    float factor=1.f;
};
inline constexpr std::array lyrics3dMetrics{
        Lyrics3DMetric{L"初速度比例",L"{:.0f}%",0,180},
        Lyrics3DMetric{L"速度衰减",L"{:.1f} /s",1,30,1,10.f},
        Lyrics3DMetric{L"渐入时长",L"{:.2f} s",10,100,1,100.f},
        Lyrics3DMetric{L"渐隐时长",L"{:.2f} s",20,150,1,100.f},
        Lyrics3DMetric{L"基础距离",L"{:.0f} m",8,50},
        Lyrics3DMetric{L"高速拉远",L"+{:.0f} m",0,50},
        Lyrics3DMetric{L"左右随机角",L"±{:.0f}°",0,65},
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
};
inline bool effectiveLyrics3DOriginalTarget(int language,bool preferOriginal){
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
    switch(target){
        case StyleTarget::Chinese:return anchor.language!=caption::Original;
        case StyleTarget::Original:return anchor.language!=caption::Chinese;
        case StyleTarget::Title:return category==3&&showTitle!=0;
        case StyleTarget::Next:return category==3&&anchor.rolling;
        case StyleTarget::Overhead:return category==1&&anchor.overhead!=0;
    }
    return false;
}
inline StyleTarget availableStyle(StyleTarget target,int category,const caption::Anchor& anchor,int showTitle){
    if(styleAvailable(target,category,anchor,showTitle))return target;
    return anchor.language==caption::Original?StyleTarget::Original:StyleTarget::Chinese;
}
inline caption::Anchor::SubStyle subStyle(const caption::Anchor& a,StyleTarget target){
    if(target==StyleTarget::Original)return a.originalStyle;
    if(target==StyleTarget::Title)return a.titleStyle;
    return {a.scale,a.opacity,a.type.weight,a.type.ink,a.type.outline};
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
    }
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
    Lyrics3DGroup lyrics3dGroup{};
    bool lyrics3dOriginalTarget{};
    bool canResetLyrics3D{};
    std::vector<PresetItem> builtinPresets,userPresets;
    int userPresetCount{},presetPage{},presetPageCount{1},maxUserPresets{};
    unsigned presetRevision{};
    std::wstring note,diagnostics,fontLabel,hotkey;
    bool operator==(const Model&)const=default;
    bool categoryPage()const{return page==Page::Levels||page==Page::Editor||page==Page::Lyrics3D||page==Page::Presets;}
    std::wstring footerHint()const{
        if(!note.empty())return note;
        if(page==Page::General)
            return editing?L"外观草稿仍处于编辑中，可保存或取消":L"通用设置即时生效并自动保存";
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
    bool contains(float x,float y)const{
        // Sliders accept both endpoints. Adjacent buttons share no hit pixels.
        switch(action){
            using enum Action;
            case None:case Threshold:case Scale:case Backdrop:case Weight:case Outline:case Opacity:
            case NextScale:case NextOpacity:case OverheadDistance:case OverheadScale:case WidthSlider:case Lyrics3DSlider:
                return x>=area.x&&y>=area.y&&x<=area.x+area.w&&y<=area.y+area.h;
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
    int selection{-1},modeIndex{};
    bool captionHandles{};
    StyleTarget styleTarget{};
    Lyrics3DGroup lyrics3dGroup{};
    bool lyrics3dEnabled{},lyrics3dCarOnly{},lyrics3dVehicleOnly{},lyrics3dFollowPos{},lyrics3dFollowView{};
    int lyrics3dFacing=caption::lyrics3d::FacingFixedWorld;
    int lyrics3dVisualStyle=caption::lyrics3d::StyleClassic;
    bool lyrics3dOriginalTarget{};
    caption::Anchor::Lyrics3DStyle lyrics3dStyle;
    int presetPage{};
    unsigned presetRevision{};
    Hit hit(float x,float y,int selected)const{
        if(Hit{panel}.contains(x,y)){
            for(auto& h:controls)if(h.contains(x,y))return h;
            return {};
        }
        if(page==Page::Lyrics3D&&lyrics3dEnabled&&
           lyrics3dVisualStyle==caption::lyrics3d::StyleYU7Skyscreen&&yu7Box.w>0){
            const auto b=yu7Box;
            for(float u:{b.x,b.x+b.w})for(float v:{b.y,b.y+b.h})
                if(std::abs(x-u)<=14&&std::abs(y-v)<=14)return {b,Action::Yu7Corner,3};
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
inline constexpr float panelWidth=640.f;
inline constexpr int height(Page page){return page==Page::Recording?54:458;}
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
    static constexpr float left=142,right=624,workWidth=right-left,footer=415;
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
        if(enabled)hits.push_back({{x,y-7,w,14},a,i});
    }
    void metric(float x,float y,float w,const wchar_t* label,const std::wstring& value,
                float fraction,Action action,int index=0,bool enabled=true){
        constexpr float valueWidth=82.f;
        text(x,y,w-valueWidth,20,label,enabled?muted:dim);
        text(x+w-valueWidth,y,valueWidth,20,value,enabled?white:dim,T_BODY,2);
        slide(x+4,y+24,w-8,fraction,action,index,enabled);
    }
    void divider(float y){rect(left,y,workWidth,1,line);}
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
    void content(const Model& m){
        const int i=m.selected;
        const auto& a=m.style;
        const bool music=i==3;
        text(left,128,68,H_CTRL,L"显示语言",muted);
        segments(214,128,410,Action::Bilingual,a.language,{{L"仅中文",0},{L"仅原文",1},{L"双语",2}});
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
                segments(214,164,410,Action::SongTitle,m.showTitle,four);
            }
            text(left,200,68,H_CTRL,L"歌词音符",muted);
            segments(214,200,410,Action::MusicNotes,m.showNotes,four);
        }
        const float filterY=music?238.f:202.f;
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
            segments(214,triggerY+10,410,Action::Overhead,a.overhead,{{L"关闭",0},{L"头顶+原栏",1},{L"仅头顶",2}});
            if(a.overhead)
                metric(left,triggerY+38,a.custom?232.f:302.f,L"触发距离",std::format(L"{} m",a.overheadDistance),
                       (a.overheadDistance-5)/35.f,Action::OverheadDistance);
        }
        if(music&&a.custom){
            text(left,triggerY+8,220,20,L"滚动下一句",white,T_BODY,0,true);
            text(left,triggerY+29,310,20,L"在当前歌词下方提前显示下一句",muted,T_CAPTION);
            toggle(triggerY+13,Action::Rolling,a.rolling);
        }
        if(!a.custom){
            const float y=i==1?(a.overhead?380.f:356.f):triggerY+10;
            text(left,y,336,H_CTRL,a.notification?L"当前使用游戏原生通知":L"当前使用游戏原生字幕",muted,T_CAPTION);
            button(484,y,140,previewLabel(a),Action::NativePreview);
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
        button(320,126,76,L"自动宽度",Action::AutoWidth,0,!a.widthBP);
        const auto width=a.widthBP?std::format(L"{:g}%",a.widthBP/100.0):std::wstring(L"自动");
        metric(408,124,216,L"换行宽度",width,
               (a.widthBP-minWidthBP)/float(maxWidthBP-minWidthBP),Action::WidthSlider);
        text(left,162,34,H_CTRL,L"字体",muted);
        button(178,164,H_COMPACT,L"‹",Action::FaceStep,-1,false,true,H_COMPACT);
        text(204,162,108,H_CTRL,m.fontLabel,white,T_BODY,1);
        button(314,164,H_COMPACT,L"›",Action::FaceStep,1,false,true,H_COMPACT);
        button(344,162,96,L"同步全部字体",Action::ApplyType);
        metric(452,160,172,backdropLabel,std::format(L"{}%",a.backdrop),a.backdrop/100.f,Action::Backdrop);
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
        button(542,208,82,L"重置此项",Action::ResetStyle);

        if(target==Next){
            metric(left,254,232,L"字号",std::format(L"{}%",a.nextScale),(a.nextScale-50)/100.f,Action::NextScale);
            metric(392,254,232,L"不透明度",std::format(L"{}%",a.nextOpacity),a.nextOpacity/100.f,Action::NextOpacity);
            text(left,314,workWidth,H_COMPACT,L"下一句继承当前歌词的字体、字重、描边与颜色。",muted,T_CAPTION);
            text(left,340,workWidth,H_COMPACT,L"如需关闭下一句滚动显示，请前往「内容与触发」。",dim,T_CAPTION);
            return;
        }
        if(target==Overhead){
            metric(left,254,232,L"字号",std::format(L"{}%",a.overheadScale),(a.overheadScale-50)/150.f,Action::OverheadScale);
            text(left,314,workWidth,H_COMPACT,L"头顶字幕触发模式与距离请在「内容与触发」中调整。",muted,T_CAPTION);
            return;
        }
        const auto style=subStyle(a,target);
        static constexpr const wchar_t* weights[]={L"细体",L"常规",L"中粗",L"粗体",L"特粗"};
        metric(left,248,232,L"字号",std::format(L"{}%",style.scale),(style.scale-50)/150.f,Action::Scale);
        metric(392,248,232,L"字重",std::format(L"{} · {}",weights[std::clamp((style.weight-400)/100,0,4)],style.weight),
               (style.weight-400)/400.f,Action::Weight);
        metric(left,296,232,L"不透明度",std::format(L"{}%",style.opacity),style.opacity/100.f,Action::Opacity);
        metric(392,296,232,L"描边粗细",std::format(L"{:.1f} px",style.outline),style.outline/6.f,Action::Outline);
        static constexpr const wchar_t* colors[]={L"中文颜色",L"原文颜色",L"歌名颜色"};
        text(left,352,68,H_COMPACT,colors[int(target)],muted);
        for(int i=0;i<int(caption::palette.size());++i){
            const float x=221+i*51.f;
            if(i==style.ink)rect(x-2,350,42,H_CTRL,white,R_CTRL);
            rect(x,352,38,H_COMPACT,0xff000000|caption::palette[i],R_MINI);
            if(i==style.ink)text(x,352,38,H_COMPACT,L"✓",ink,T_HEAD,1,true);
            hits.push_back({{x,352,38,H_COMPACT},Action::InkColor,i});
        }
        text(left,387,workWidth,H_COMPACT,L"提示：原文 / 歌名 / 下一句的字号均以中文「基础字号」为 100% 等比缩放",dim,T_CAPTION);
    }
    void lyrics3D(const Model& m){
        using enum Lyrics3DField;
        const auto& a=m.style;
        const auto& cfg=a.lyrics3d;
        const auto& style=a.lyrics3dStyle;
        const bool enabled=cfg.enabled;
        const bool original=m.lyrics3dOriginalTarget;
        const auto sliderW=[&](float x,float y,float w,Lyrics3DField field,bool active){
            const int i=int(field);
            const auto& spec=lyrics3DMetric(field,original);
            withLyrics3DValue(a,field,original,[&](auto value){
                const float shown=float(value);
                metric(x,y,w,spec.label,std::vformat(spec.format,std::make_wformat_args(shown)),
                       (shown*spec.factor-spec.low)/(spec.high-spec.low),Action::Lyrics3DSlider,i,active);
            });
        };
        const auto slider=[&](float x,float y,Lyrics3DField field,bool active){
            sliderW(x,y,232,field,active);
        };
        text(left,128,96,H_CTRL,L"3D 悬浮歌词",white,T_HEAD,0,true);
        toggleAt(244,130,Action::Lyrics3DEnabled,enabled,true);
        segments(298,128,326,Action::Lyrics3DGroup,int(m.lyrics3dGroup),
                 {{lyrics3dGroupLabels[0],0},{lyrics3dGroupLabels[1],1},
                  {lyrics3dGroupLabels[2],2},{lyrics3dGroupLabels[3],3},
                  {lyrics3dGroupLabels[4],4}});
        divider(164);
        const auto color=enabled?muted:dim;
        const auto reset=[&](float y){
            button(right-112,y,112,L"重置 3D 设置",Action::Lyrics3DReset,0,false,
                   m.canResetLyrics3D,H_COMPACT,T_CAPTION);
        };
        switch(m.lyrics3dGroup){
            case Lyrics3DGroup::Basic:{
                text(left,174,68,H_CTRL,L"触发范围",color);
                const int rangeSel=cfg.vehicleOnly?2:(cfg.carRadioOnly?0:1);
                segments(222,174,402,Action::Lyrics3DRange,rangeSel,
                         {{L"仅使用载具",2,enabled},{lyrics3dRadioRangeLabel,0,enabled},{L"始终触发",1,enabled}});
                const bool showFallback=cfg.carRadioOnly||cfg.vehicleOnly;
                if(showFallback){
                    const wchar_t* modes[]={L"原生字幕",L"原生通知",L"自定义"};
                    text(left,212,174,H_COMPACT,lyrics3dFallbackLabel,color);
                    text(320,212,250,H_COMPACT,modes[mode(a)],color,T_CAPTION,2);
                    toggleAt(right-SWITCH_W,212,Action::Lyrics3DFallback,cfg.fallbackOutsideCar,enabled);
                }
                const float y=showFallback?246.f:212.f;
                text(left,y,68,H_CTRL,L"显示语言",color);
                segments(222,y,402,Action::Lyrics3DLanguage,style.language,
                         {{L"仅中文",caption::Chinese,enabled},{L"仅原文",caption::Original,enabled},
                          {L"双语",caption::Dual,enabled}});
                text(left,y+38,68,H_CTRL,L"对齐方式",color);
                segments(222,y+38,402,Action::Lyrics3DAlign,style.align,
                         {{L"左",0,enabled},{L"中",1,enabled},{L"右",2,enabled}});
                text(left,y+76,96,H_COMPACT,L"显示歌名",color);
                toggleAt(374-SWITCH_W,y+76,Action::Lyrics3DShowTitle,style.showTitle,enabled);
                text(392,y+76,96,H_COMPACT,L"显示音符",color);
                toggleAt(right-SWITCH_W,y+76,Action::Lyrics3DShowNotes,style.showNotes,enabled);
                divider(357);
                text(left,371,360,H_COMPACT,L"3D 悬浮使用独立的语言与排版设置。",color,T_CAPTION);
                reset(371);
                break;
            }
            case Lyrics3DGroup::Motion:{
                using namespace caption::lyrics3d;
                text(left,174,144,H_COMPACT,L"位置跟随",color);
                toggleAt(374-SWITCH_W,174,Action::Lyrics3DFollowPos,cfg.followPosition,enabled);
                text(392,174,144,H_COMPACT,L"视角跟随",color);
                toggleAt(right-SWITCH_W,174,Action::Lyrics3DFollowView,cfg.followView,enabled);
                text(left,210,68,H_CTRL,L"字幕朝向",color);
                segments(222,210,402,Action::Lyrics3DFacing,cfg.facingMode,
                         {{L"固定世界",FacingFixedWorld,enabled},{L"面向角色",FacingEntity,enabled},
                          {L"面向镜头",FacingCamera,enabled}});
                const bool backsideEnabled=enabled&&cfg.facingMode!=FacingCamera;
                text(left,248,68,H_CTRL,L"背面显示",backsideEnabled?muted:dim);
                segments(222,248,402,Action::Lyrics3DBackside,cfg.backsideMode,
                         {{L"镜像反字",BacksideMirror,backsideEnabled},{L"正向可读",BacksideFlipReadable,backsideEnabled},
                          {L"背面隐藏",BacksideHide,backsideEnabled}});
                slider(left,290,InitialSpeed,enabled&&!cfg.followPosition);
                slider(392,290,Decay,enabled&&!cfg.followPosition);
                slider(left,334,YawTilt,enabled&&cfg.facingMode==FacingFixedWorld);
                if(cfg.followPosition)
                    text(392,334,232,20,L"位置跟随时速度与衰减不生效",color,T_CAPTION);
                if(cfg.facingMode!=FacingFixedWorld)
                    text(392,cfg.followPosition?354.f:334.f,232,20,cfg.facingMode==FacingCamera?
                         L"面向镜头时背面与偏转角不生效":L"立体偏转角仅在固定世界时生效",color,T_CAPTION);
                break;
            }
            case Lyrics3DGroup::Space:
                text(left,174,306,H_COMPACT,L"以屏幕中心为基准左右交替，同屏最多 3 句。",color,T_CAPTION);
                text(478,174,88,H_COMPACT,L"防沉地保护",color);
                toggleAt(right-SWITCH_W,174,Action::Lyrics3DGround,cfg.aboveGround,enabled);
                slider(left,210,Distance,enabled);slider(392,210,ExtraDistance,enabled);
                slider(left,251,Spread,enabled);slider(392,251,DistanceRandom,enabled);
                slider(left,292,Height,enabled);slider(392,292,HeightOffset,enabled);
                slider(left,333,FadeIn,enabled);slider(392,333,FadeOut,enabled);
                break;
            case Lyrics3DGroup::Style:{
                text(left,172,34,H_COMPACT,L"字体",color);
                button(178,172,H_COMPACT,L"‹",Action::Lyrics3DFont,-1,false,enabled,H_COMPACT);
                text(204,172,140,H_COMPACT,m.fontLabel,enabled?white:dim,T_BODY,1);
                button(350,172,H_COMPACT,L"›",Action::Lyrics3DFont,1,false,enabled,H_COMPACT);
                slider(392,172,Backdrop,enabled);
                segments(left,212,220,Action::Lyrics3DStyleTarget,original,
                         {{L"中文正文",0,enabled&&style.language!=caption::Original},
                          {L"原文",1,enabled&&style.language!=caption::Chinese}});
                reset(212);
                slider(left,252,Scale,enabled);slider(392,252,Weight,enabled);
                slider(left,298,Opacity,enabled);slider(392,298,Outline,enabled);
                text(left,348,66,H_COMPACT,original?L"原文颜色":L"中文颜色",color);
                const int selectedInk=original?style.originalStyle.ink:style.type.ink;
                for(int i=0;i<int(caption::palette.size());++i){
                    const float x=215+i*45.f;
                    rect(x,348,38,H_COMPACT,(enabled?0xff000000:0x50000000)|caption::palette[i],R_MINI);
                    if(i==selectedInk)text(x,348,38,H_COMPACT,L"✓",enabled?ink:dim,T_HEAD,1,true);
                    if(enabled)hits.push_back({{x,348,38,H_COMPACT},Action::Lyrics3DInk,i});
                }
                text(left,382,workWidth,H_COMPACT,L"原文样式与中文独立可调，原文字号按中文字号等比缩放",dim,T_CAPTION);
                break;
            }
            case Lyrics3DGroup::Skyscreen:{
                using namespace caption::lyrics3d;
                const bool yu7Active=enabled&&cfg.visualStyle==StyleYU7Skyscreen;
                const auto yu7Color=yu7Active?muted:dim;
                text(left,165,68,22,L"视觉样式",color);
                segments(222,165,402,Action::Lyrics3DVisualStyle,cfg.visualStyle,
                         {{L"经典 3D 悬浮",StyleClassic,enabled},{L"天际全景屏",StyleYU7Skyscreen,enabled}},22);
                text(left,190,68,22,L"氛围主题",yu7Color);
                segments(222,190,402,Action::Lyrics3DYu7Theme,cfg.yu7Theme,
                         {{L"随机",Yu7ThemeAuto,yu7Active},{L"玫瑰",Yu7ThemeRose,yu7Active},
                          {L"电紫",Yu7ThemeViolet,yu7Active},{L"冰蓝",Yu7ThemeViceCyan,yu7Active},
                          {L"琥珀",Yu7ThemeAmber,yu7Active}},22);
                text(left,215,68,22,L"中文字体",yu7Color);
                segments(222,215,402,Action::Lyrics3DYu7ZhFont,cfg.yu7ZhFont,
                         {{L"黑体",Yu7ZhDefault,yu7Active},{L"粗宋",Yu7ZhSkySerif,yu7Active},
                          {L"宋体",Yu7ZhCinemaSerif,yu7Active},{L"小薇",Yu7ZhXiaoWei,yu7Active},
                          {L"文楷",Yu7ZhWenKai,yu7Active}},22);
                text(left,240,68,22,L"英文花体",yu7Color);
                segments(222,240,402,Action::Lyrics3DYu7EnFont,cfg.yu7EnFont,
                         {{L"默认",Yu7FontDefault,yu7Active},{L"衬线",Yu7FontPlayfair,yu7Active},
                          {L"花体",Yu7FontDancing,yu7Active},{L"手写",Yu7FontGreatVibes,yu7Active},
                          {L"手札",Yu7FontParisienne,yu7Active}},22);
                text(left,266,164,22,L"仅使用载具",color);
                toggleAt(374-SWITCH_W,265,Action::Lyrics3DVehicleOnly,cfg.vehicleOnly,enabled);
                text(392,266,164,22,L"底部氛围光带",yu7Color);
                toggleAt(right-SWITCH_W,265,Action::Lyrics3DYu7AmbientBar,cfg.yu7AmbientBar,yu7Active);
                text(left,290,164,22,L"逐字星光粒子",yu7Color);
                toggleAt(374-SWITCH_W,289,Action::Lyrics3DYu7Sparkles,cfg.yu7Sparkles,yu7Active);
                text(392,290,164,22,L"逐字流光推进",yu7Color);
                toggleAt(right-SWITCH_W,289,Action::Lyrics3DYu7Karaoke,cfg.yu7Karaoke,yu7Active);
                slider(left,315,Yu7Scale,yu7Active);
                slider(392,315,Yu7CenterScale,yu7Active);
                sliderW(left,346,152,Yu7WingDensity,yu7Active);
                sliderW(307,346,152,Yu7WingSpread,yu7Active);
                sliderW(472,346,152,Yu7BlurStrength,yu7Active);
                divider(378);
                text(left,382,276,22,L"鼠标直接拖动天际全景屏移动，拖四角缩放",color,T_CAPTION);
                button(426,382,80,L"居中置顶",Action::Lyrics3DYu7ResetPos,0,false,yu7Active,22,T_CAPTION);
                button(right-112,382,112,L"重置 3D 设置",Action::Lyrics3DReset,0,false,
                       m.canResetLyrics3D,22,T_CAPTION);
                break;
            }
        }
    }
    void presets(const Model& m){
        constexpr float rowHeight=36;
        const auto row=[&](const PresetItem& item,float y,bool builtin){
            const float textWidth=builtin?390.f:286.f;
            text(left,y,textWidth,18,item.name,white,T_BODY);
            text(left,y+18,textWidth,16,item.summary,muted,T_CAPTION);
            button(builtin?552.f:440.f,y+5,72,item.applied?L"已套用":L"套用",
                   builtin?Action::PresetApplyBuiltin:Action::PresetApplyUser,item.index,
                   item.applied,!item.applied,H_COMPACT,T_CAPTION);
            if(!builtin){
                button(518,y+5,50,L"覆盖",Action::PresetOverwrite,item.index,false,true,H_COMPACT,T_CAPTION);
                button(574,y+5,50,L"删除",Action::PresetDelete,item.index,false,true,H_COMPACT,T_CAPTION);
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
        button(460,y,164,L"+ 保存当前为新预设",Action::PresetSaveNew,0,false,
               m.userPresetCount<m.maxUserPresets,H_COMPACT,T_CAPTION);
        y+=29;
        if(m.userPresets.empty())
            text(left,y,workWidth,28,L"暂无自定义预设，点击右上角保存当前设置；可在 Presets.ini 中自定义名称。",
                 muted,T_CAPTION);
        for(const auto& item:m.userPresets){row(item,y,false);y+=rowHeight;}
    }
    void general(const Model& m){
        text(left,52,workWidth,H_NAV,L"通用设置",white,T_TITLE,0,true);
        divider(94);
        const auto row=[&](float y,const wchar_t* title,const wchar_t* detail){
            text(left,y,244,20,title,white,T_BODY,0,true);
            text(left,y+20,244,20,detail,muted,T_CAPTION);
            divider(y+49);
        };
        row(107,L"全局轻声过滤",L"一键开启或关闭全部四类字幕的音量门槛");
        button(510,112,114,m.filterLabel(),Action::Filter,0,m.filterCount()==4);
        row(169,L"全局显示说话人",L"在警频、路人与电台字幕前显示说话人前缀");
        toggle(176,Action::Speaker,m.showSpeaker);
        row(231,L"自定义字幕平滑动效",L"切句与滚动歌词时启用淡入淡出和位移过渡");
        toggle(238,Action::SmoothMotion,m.smoothMotion);
        row(293,L"自定义字体清晰度",L"1× 流畅推荐；4× 最细腻但占用略高");
        segments(386,298,238,Action::Supersample,m.supersample,{{L"1× 流畅",1},{L"2× 均衡",2},{L"4× 极清",4}});
        text(left,350,workWidth,32,L"快捷键：按 "+m.hotkey+L" 打开或关闭面板，按 Esc 关闭，拖动顶栏可移动位置。",muted,T_CAPTION);
    }
    void diagnostics(const Model& m){
        text(left,52,workWidth,H_NAV,L"诊断",white,T_TITLE,0,true);
        divider(94);
        button(left,112,233,m.recording?L"停止录音":L"录制游戏声音",Action::Record,0,m.recording);
        button(391,112,233,m.capturing?L"停止采集":L"采集诊断数据",Action::Capture,0,m.capturing);
        text(left,151,workWidth,219,m.diagnostics,white,T_BODY);
        if(m.capturing){
            text(left,374,56,H_CTRL,L"标记",muted);
            for(int i=0;i<9;++i)button(209+i*46.f,374,41,std::to_wstring(i+1),Action::Marker,i);
        }
    }
    void paint(const Model& m){
        constexpr float top=44.f,closeX=596.f,closeY=8.f;
        const float h=float(height(m.page));
        rect(0,0,panelWidth,h,base);
        if(m.page==Page::Recording){text(16,0,608,h,m.note,white,T_HEAD);return;}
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
            segments(346,54,278,Action::Mode,mode(m.style),{{L"原生字幕",0},{L"原生通知",1},{L"自定义",2}});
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
            if(m.page==Page::Levels)content(m);
            else if(m.page==Page::Lyrics3D)lyrics3D(m);
            else if(m.page==Page::Presets)presets(m);
            else appearance(m);
        }else if(m.page==Page::General)general(m);
        else if(m.testing)diagnostics(m);

        rect(0,footer,panelWidth,1,line);
        if(category||m.editing){
            button(12,422,54,L"撤销",Action::Undo,0,false,m.canUndo);
            button(72,422,54,L"重做",Action::Redo,0,false,m.canRedo);
        }
        if(category)button(132,422,80,L"重置本类",Action::Reset,0,false,m.canReset);
        if(m.editing){
            button(494,422,58,L"取消",Action::Cancel);
            button(560,422,64,L"保存",Action::Save,0,true);
        }
        text(category?222.f:left,420,category?264.f:m.editing?344.f:workWidth,32,m.footerHint(),muted,T_CAPTION);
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
        float scale=std::min({std::clamp(frame.vh/1000.f,.85f,1.8f),frame.vw/(panelWidth+10.f),(frame.vh-10)/h});
        float w=panelWidth*scale,hh=h*scale;
        float x=std::clamp(cursor.dx*frame.vw,0.f,frame.vw-w);
        float y=std::clamp(cursor.dy*frame.vh,0.f,frame.vh-hh);
        frame.page=model.page;
        frame.selection=model.selected;
        frame.modeIndex=mode(model.style);
        frame.captionHandles=model.page==Page::Editor&&model.style.custom;
        frame.styleTarget=model.styleTarget;
        frame.lyrics3dGroup=model.lyrics3dGroup;
        frame.lyrics3dEnabled=model.style.lyrics3d.enabled;
        frame.lyrics3dCarOnly=model.style.lyrics3d.carRadioOnly;
        frame.lyrics3dVehicleOnly=model.style.lyrics3d.vehicleOnly;
        frame.lyrics3dFollowPos=model.style.lyrics3d.followPosition;
        frame.lyrics3dFollowView=model.style.lyrics3d.followView;
        frame.lyrics3dFacing=model.style.lyrics3d.facingMode;
        frame.lyrics3dVisualStyle=model.style.lyrics3d.visualStyle;
        frame.lyrics3dOriginalTarget=model.lyrics3dOriginalTarget;
        if(model.page==Page::Lyrics3D)frame.lyrics3dStyle=model.style.lyrics3dStyle;
        frame.presetPage=model.presetPage;
        frame.presetRevision=model.presetRevision;
        frame.panel={x,y,w,hh};
        for(auto item:controls){
            auto [u,v,a,b]=item.area;
            const float x0=x+u*scale,y0=y+v*scale;
            item.area={x0,y0,x+(u+a)*scale-x0,y+(v+b)*scale-y0};
            frame.controls.push_back(item);
        }
        if(api.draw(api.ctx,id,x,y,w,hh,1,1,1,1))return true;
        // Stale surface after a renderer reset. Recreate on the next retry.
        api.destroy(api.ctx,id);id=0;
        return false;
    }
};
}
