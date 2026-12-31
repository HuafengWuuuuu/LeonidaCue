#pragma once
#include "hud.hpp"
#include <format>
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")

namespace menu {
using caption::Box;
enum class Action {None,Move,Close,Filter,Layout,Select,Threshold,Reset,Mode,Scale,
    Align,Backdrop,Save,Cancel,Undo,Redo,Diagnostics,Record,Capture,Marker,Text,Corner,Speaker,
    FaceStep,Weight,InkColor,Outline,ApplyType,Category,Label,SongTitle,WidthLeft,WidthRight,AutoWidth,CenterX,Opacity,Bilingual,Rolling,NextScale,NextOpacity,MusicNotes,
    Overhead,OverheadDistance,OverheadScale,SmoothMotion,Content,General,WidthSlider,NativePreview,FilterCategory,Supersample,
    SelectStyle,ResetStyle};
enum class Page {Hidden,Levels,Editor,General,Tools,Recording};
enum class StyleTarget {Chinese=0,Original=1,Title=2};
inline bool styleAvailable(StyleTarget target,int category,int language,int showTitle){
    switch(target){
        case StyleTarget::Chinese:return language!=caption::Original;
        case StyleTarget::Original:return language!=caption::Chinese;
        case StyleTarget::Title:return category==3&&showTitle!=0;
    }
    return false;
}
inline StyleTarget availableStyle(StyleTarget target,int category,int language,int showTitle){
    if(styleAvailable(target,category,language,showTitle))return target;
    return language==caption::Original?StyleTarget::Original:StyleTarget::Chinese;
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
struct Model {
    Page page{};
    int selected{};
    bool testing{},capturing{},recording{},mouse{},canUndo{},canRedo{},editing{},dirty{},canReset{};
    bool showSpeaker{true},hasOriginals{};
    int showTitle{1},showNotes{1};
    bool smoothMotion{true};
    int supersample{1};
    std::array<int,4> threshold{},level{},modes{};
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
    std::wstring note,diagnostics,fontLabel,hotkey;
    bool operator==(const Model&)const=default;
    // Only the panel texture and its controls are cached. The display draws
    // the pointer and hover outline separately using the current mouse state.
    bool sameVisual(const Model& other)const{
        if(page!=other.page||note!=other.note)return false;
        if(page==Page::Hidden||page==Page::Recording)return true;
        if(selected!=other.selected||testing!=other.testing||categories!=other.categories||
           modes!=other.modes||canUndo!=other.canUndo||canRedo!=other.canRedo||
           editing!=other.editing||dirty!=other.dirty||canReset!=other.canReset)return false;
        switch(page){
            case Page::Levels:
                return style==other.style&&reading(selected)==other.reading(selected)&&
                       threshold[selected]==other.threshold[selected]&&labels==other.labels&&
                       showTitle==other.showTitle&&showNotes==other.showNotes;
            case Page::Editor:
                return style==other.style&&styleTarget==other.styleTarget&&fontLabel==other.fontLabel&&
                       hasOriginals==other.hasOriginals&&showTitle==other.showTitle&&showNotes==other.showNotes;
            case Page::General:
                return filterCount()==other.filterCount()&&showSpeaker==other.showSpeaker&&
                       smoothMotion==other.smoothMotion&&supersample==other.supersample&&hotkey==other.hotkey;
            case Page::Tools:
                return recording==other.recording&&capturing==other.capturing&&diagnostics==other.diagnostics;
            default:return true;
        }
    }
};
struct Hit {
    Box area;
    Action action{};
    int index{};
    bool contains(float x,float y)const{
        // The title bar tiles meet at their edges. Sliders still accept both endpoints.
        if(action==Action::Move||action==Action::Close)
            return x>=area.x&&y>=area.y&&x<area.x+area.w&&y<area.y+area.h;
        return x>=area.x&&y>=area.y&&x<=area.x+area.w&&y<=area.y+area.h;
    }
};
struct Frame {
    float vw{},vh{};
    Box panel{};
    Page page{};
    std::vector<Hit> controls;
    std::array<Box,4> captions{};
    int selection{-1},modeIndex{};
    bool captionHandles{};
    StyleTarget styleTarget{};
    Hit hit(float x,float y,int selected)const{
        if(Hit{panel}.contains(x,y)){
            for(auto& h:controls)if(h.contains(x,y))return h;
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
    static constexpr unsigned white=0xfffafafa,muted=0xffb8b8c0,idle=0xffc8c8ce,
        ink=0xff111114,tile=0x26ffffff,line=0x1fffffff,base=0xad08080b,green=0xff4ade80;
    static constexpr float left=142,right=624,workWidth=right-left,footer=415;
    void rect(float x,float y,float w,float h,unsigned c,float r=2){
        if(w<=0||h<=0)return;
        Gdiplus::SolidBrush brush{Color(c)};
        float d=std::min({2*r,w,h});
        if(d<2){g.FillRectangle(&brush,x,y,w,h);return;}
        Gdiplus::GraphicsPath path;
        path.AddArc(x,y,d,d,180.f,90.f);path.AddArc(x+w-d,y,d,d,270.f,90.f);
        path.AddArc(x+w-d,y+h-d,d,d,0.f,90.f);path.AddArc(x,y+h-d,d,d,90.f,90.f);
        path.CloseFigure();g.FillPath(&brush,&path);
    }
    void text(float x,float y,float w,float h,const std::wstring& str,unsigned c=white,
              int px=16,int align=0,bool bold=false){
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
                bool on=false,float h=28,bool enabled=true){
        if(enabled)rect(x,y,w,h,on?white:tile,4);
        text(x,y,w,h,s,on?ink:enabled?white:muted,14,1,on);
        if(enabled)hits.push_back({{x,y,w,h},a,i});
    }
    void slide(float x,float y,float w,float t,Action a,int i=0){
        const float pos=x+std::clamp(t,0.f,1.f)*w;
        rect(x,y-2,w,4,0x55ffffff,0);
        rect(x,y-2,pos-x,4,white,0);
        rect(pos-4,y-5,8,10,white,4);
        hits.push_back({{x,y-10,w,20},a,i});
    }
    void metric(float x,float y,float w,const wchar_t* label,const std::wstring& value,
                float fraction,Action action){
        text(x,y,w-60,20,label,muted,14);
        text(x+w-64,y,66,20,value,white,14,2);
        slide(x+4,y+28,w-8,fraction,action);
    }
    void divider(float y){rect(left,y,workWidth,1,line,0);}
    void rail(const Model& m){
        rect(0,44,126,footer-44,0x42000000,0);
        rect(125,44,1,footer-44,line,0);
        static constexpr const wchar_t* modeLabels[]={L"原生",L"通知",L"自定义"};
        const bool category=m.page==Page::Levels||m.page==Page::Editor;
        for(int i=0;i<4;++i){
            float y=56+i*39.f;
            bool on=category&&m.selected==i;
            if(on)rect(8,y,110,33,white,4);
            rect(17,y+13,7,7,m.categories[i]?green:0x42ffffff,4);
            text(27,y,44,33,labels[i],on?ink:idle,15,0,on);
            text(67,y,49,33,modeLabels[m.modes[i]],on?ink:idle,12,2);
            hits.push_back({{8,y,110,33},Action::Select,i});
        }
        rect(8,217,110,1,line,0);
        button(8,226,110,L"通用",Action::General,0,m.page==Page::General,33);
        if(m.testing)button(8,265,110,L"诊断",Action::Diagnostics,0,m.page==Page::Tools,33);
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
    void content(const Model& m){
        const int i=m.selected;
        const auto& a=m.style;
        button(left,131,112,m.categories[i]?L"字幕  开":L"字幕  关",Action::Category,i,m.categories[i]);
        if(i<3)button(262,131,112,m.labels[i]?L"说话人  开":L"说话人  关",Action::Label,i,m.labels[i]);
        else{
            static constexpr const wchar_t* titles[]={L"歌名 关",L"歌名 仅中",L"歌名 仅原",L"歌名 双开"};
            static constexpr const wchar_t* notes[]={L"音符 关",L"音符 仅中",L"音符 仅原",L"音符 双开"};
            const auto* title=a.custom&&m.showTitle?L"歌名 开":titles[m.showTitle];
            button(262,131,112,title,Action::SongTitle,i,m.showTitle!=0);
            button(382,131,122,notes[m.showNotes],Action::MusicNotes,i,m.showNotes!=0);
        }
        divider(169);
        text(left,179,100,28,L"轻声过滤");
        const auto state=m.reading(i);
        text(242,179,158,28,soundStatus(state),state==Model::Reading::Audible?green:muted,14);
        button(552,179,72,m.filtered[i]?L"开启":L"关闭",Action::FilterCategory,i,m.filtered[i]);
        slide(left+4,223,workWidth-8,(m.threshold[i]+90)/90.f,Action::Threshold,i);
        text(left,233,132,24,L"字幕更多",muted,14);
        text(325,233,116,24,std::format(L"{} dB",m.threshold[i]),white,14,1);
        text(492,233,132,24,L"字幕更少",muted,14,2);
        if(i==1){
            divider(268);
            text(left,280,110,28,L"头顶字幕");
            static constexpr const wchar_t* overheadLabels[]={L"关",L"头顶+原栏",L"仅头顶"};
            for(int n=0;n<3;++n)
                button(310+n*106.f,280,102,overheadLabels[n],Action::Overhead,n,a.overhead==n);
            if(a.overhead){
                metric(left,324,232,L"头顶距离",std::format(L"{} m",a.overheadDistance),(a.overheadDistance-5)/35.f,Action::OverheadDistance);
                metric(392,324,232,L"头顶字号",std::format(L"{}%",a.overheadScale),(a.overheadScale-50)/150.f,Action::OverheadScale);
            }
        }
        if(i==3&&a.custom){
            divider(268);
            text(left,280,110,28,L"滚动歌词");
            button(552,280,72,a.rolling?L"开启":L"关闭",Action::Rolling,0,a.rolling);
            if(a.rolling){
                metric(left,324,232,L"下句字号",std::format(L"{}%",a.nextScale),(a.nextScale-50)/100.f,Action::NextScale);
                metric(392,324,232,L"下句不透明度",std::format(L"{}%",a.nextOpacity),a.nextOpacity/100.f,Action::NextOpacity);
            }
        }
    }
    void appearance(const Model& m){
        const auto& a=m.style;
        static constexpr const wchar_t* languages[]={L"仅中文",L"仅原文",L"双语"};
        if(!a.custom){
            text(left,136,workWidth,30,L"当前使用游戏原生样式",white,18,0,true);
            text(left,166,workWidth,30,L"字体和显示位置由游戏管理。",muted,15);
            text(left,198,80,28,L"显示语言",muted,14);
            for(int i=0;i<3;++i)button(232+i*90.f,198,84,languages[i],Action::Bilingual,i,a.language==i);
            button(left,240,156,a.notification?L"发一条通知预览":L"发一条字幕预览",Action::NativePreview);
            if(m.selected==3){
                text(left,284,80,28,L"歌名位置",muted,14);
                button(232,284,72,L"关闭",Action::SongTitle,0,m.showTitle==0);
                button(310,284,76,L"仅中文",Action::SongTitle,1,m.showTitle==1);
                button(392,284,76,L"仅原文",Action::SongTitle,2,m.showTitle==2);
                button(474,284,88,L"两行都开",Action::SongTitle,3,m.showTitle==3);
                text(left,326,80,28,L"歌词音符",muted,14);
                button(232,326,72,L"关闭",Action::MusicNotes,0,m.showNotes==0);
                button(310,326,76,L"仅中文",Action::MusicNotes,1,m.showNotes==1);
                button(392,326,76,L"仅原文",Action::MusicNotes,2,m.showNotes==2);
                button(474,326,88,L"两行都开",Action::MusicNotes,3,m.showNotes==3);
            }
            return;
        }
        text(left,126,36,28,L"对齐",muted,14);
        static constexpr const wchar_t* aligns[]={L"左",L"中",L"右"};
        for(int i=0;i<3;++i)button(178+i*38.f,126,34,aligns[i],Action::Align,i,a.align==i);
        button(294,126,50,L"居中",Action::CenterX);
        for(int i=0;i<3;++i)button(364+i*88.f,126,84,languages[i],Action::Bilingual,i,a.language==i);
        button(left,162,64,L"自动宽",Action::AutoWidth,0,!a.widthBP);
        const auto width=a.widthBP?std::format(L"{:g}%",a.widthBP/100.0):std::wstring(L"自动");
        metric(212,156,170,L"宽度",width,
               (a.widthBP-minWidthBP)/float(maxWidthBP-minWidthBP),Action::WidthSlider);
        button(396,162,26,L"‹",Action::FaceStep,-1);
        text(424,162,110,28,m.fontLabel,white,14,1);
        button(536,162,26,L"›",Action::FaceStep,1);
        button(566,162,58,L"套用",Action::ApplyType);
        divider(198);

        static constexpr const wchar_t* styles[]={L"中文样式",L"原文样式",L"歌名样式"};
        for(int i=0;i<3;++i){
            const auto target=static_cast<StyleTarget>(i);
            const bool enabled=styleAvailable(target,m.selected,a.language,m.showTitle);
            if(target==StyleTarget::Title&&!enabled)continue;
            button(left+i*114.f,204,108,styles[i],Action::SelectStyle,i,target==m.styleTarget,26,enabled);
        }
        button(536,204,88,L"重置子样式",Action::ResetStyle,0,false,26);
        const auto style=subStyle(a,m.styleTarget);
        metric(left,238,232,L"字号",std::format(L"{}%",style.scale),(style.scale-50)/150.f,Action::Scale);
        metric(392,238,232,L"字重",std::to_wstring(style.weight),(style.weight-400)/400.f,Action::Weight);
        metric(left,278,232,L"文字不透明度",std::format(L"{}%",style.opacity),style.opacity/100.f,Action::Opacity);
        metric(392,278,232,L"描边",std::format(L"{:.1f}",style.outline),style.outline/6.f,Action::Outline);
        metric(left,318,232,L"背景强度",std::format(L"{}%",a.backdrop),a.backdrop/100.f,Action::Backdrop);
        text(392,326,232,24,L"中文 / 原文 / 歌名共享字体",muted,14);
        static constexpr const wchar_t* colors[]={L"中文颜色",L"原文颜色",L"歌名颜色"};
        text(left,366,72,26,colors[int(m.styleTarget)],muted,14);
        for(int i=0;i<int(caption::palette.size());++i){
            const float x=221+i*51.f;
            if(i==style.ink)rect(x-2,364,42,30,white,4);
            rect(x,366,38,26,0xff000000|caption::palette[i],3);
            if(i==style.ink)text(x,366,38,26,L"✓",ink,16,1,true);
            hits.push_back({{x,366,38,26},Action::InkColor,i});
        }
    }
    void general(const Model& m){
        text(left,53,workWidth,40,L"通用",white,21,0,true);
        divider(99);
        text(left,114,325,30,L"轻声过滤");
        button(510,115,114,m.filterLabel(),Action::Filter,0,m.filterCount()==4);
        divider(155);
        text(left,169,325,30,L"全局显示说话人");
        button(510,170,114,m.showSpeaker?L"开启":L"关闭",Action::Speaker,0,m.showSpeaker);
        divider(210);
        text(left,224,325,30,L"自定义字幕平滑动效");
        button(510,225,114,m.smoothMotion?L"开启":L"关闭",Action::SmoothMotion,0,m.smoothMotion);
        divider(265);
        text(left,279,260,30,L"自定义字体超采样");
        static constexpr int ssValues[]={1,2,4};
        static constexpr const wchar_t* ssLabels[]={L"1×",L"2×",L"4×"};
        for(int n=0;n<3;++n)
            button(456+n*58.f,280,52,ssLabels[n],Action::Supersample,ssValues[n],m.supersample==ssValues[n]);
        divider(320);
        text(left,332,workWidth,36,L"按 "+m.hotkey+L" 打开或关闭面板，Esc 关闭。",muted,14);
        text(left,366,workWidth,36,L"拖动顶栏可移动面板。",muted,14);
    }
    void diagnostics(const Model& m){
        text(left,53,workWidth,40,L"诊断",white,21,0,true);
        divider(99);
        button(left,112,233,m.recording?L"停止录音":L"录制游戏声音",Action::Record,0,m.recording);
        button(391,112,233,m.capturing?L"停止采集":L"采集诊断数据",Action::Capture,0,m.capturing);
        text(left,151,workWidth,232,m.diagnostics,white,15);
        if(m.capturing){
            text(left,374,56,26,L"标记",muted,14);
            for(int i=0;i<9;++i)button(209+i*46.f,374,41,std::to_wstring(i+1),Action::Marker,i);
        }
    }
    void paint(const Model& m){
        const float h=float(height(m.page));
        rect(0,0,panelWidth,h,base,0);
        if(m.page==Page::Recording){text(16,0,608,h,m.note);return;}
        rect(0,0,panelWidth,44,0x5c000000,0);
        rect(0,43,panelWidth,1,0x33ffffff,0);
        text(14,0,400,43,L"LEONIDA CUE  |  字幕设置",white,16,0,true);
        button(596,7,30,L"×",Action::Close);
        hits.push_back({{0,0,596,43},Action::Move});
        hits.push_back({{626,0,panelWidth-626,43},Action::Move});
        hits.push_back({{596,0,30,7},Action::Move});
        hits.push_back({{596,35,30,8},Action::Move});
        rail(m);
        const bool category=m.page==Page::Levels||m.page==Page::Editor;
        if(category){
            text(left,53,162,38,labels[m.selected],white,21,0,true);
            static constexpr const wchar_t* names[]={L"原生字幕",L"原生通知",L"自定义"};
            for(int i=0;i<3;++i)button(345+i*94.f,58,91,names[i],Action::Mode,i,mode(m.style)==i);
            text(left,91,108,28,L"内容与过滤",m.page==Page::Levels?white:idle,14,1);
            text(256,91,108,28,L"外观与布局",m.page==Page::Editor?white:idle,14,1);
            hits.push_back({{left,91,108,30},Action::Content});
            hits.push_back({{256,91,108,30},Action::Layout});
            divider(119);
            rect(m.page==Page::Levels?left:256,119,108,2,white,0);
            if(m.page==Page::Levels)content(m);
            else appearance(m);
        }else if(m.page==Page::General)general(m);
        else if(m.testing)diagnostics(m);

        rect(0,footer,panelWidth,1,line,0);
        if(category){
            button(12,423,54,L"撤销",Action::Undo,0,false,28,m.canUndo);
            button(72,423,54,L"重做",Action::Redo,0,false,28,m.canRedo);
            button(132,423,80,L"重置本类",Action::Reset,0,false,28,m.canReset);
        }
        if(m.editing){
            button(494,423,58,L"取消",Action::Cancel);
            button(560,423,64,L"保存",Action::Save,0,m.dirty);
        }
        const auto hint=!m.note.empty()?m.note:m.page==Page::Editor&&m.style.custom?
            (m.style.language!=caption::Chinese&&!m.hasOriginals?L"当前字幕库仅含中文":L"拖动字幕框移动，左右调宽，四角调字号"):
            m.dirty?L"布局有未保存的修改":m.page==Page::Levels||m.page==Page::General?L"内容与过滤即时保存":L"";
        const float start=category?222.f:left;
        text(start,420,(m.editing?484.f:right)-start,34,hint,muted,13);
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
        if(!id||!model.sameVisual(cached)){
            std::vector<uint8_t> pixels;
            if(!raster(model,pixels))return false;
            if(id&&height(cached.page)!=h){api.destroy(api.ctx,id);id=0;}
            if(!id)id=api.create(api.ctx,textureWidth,textureHeight(h));
            if(!id)return false;
            if(!api.update(api.ctx,id,pixels.data(),pixels.size(),textureWidth*4)){
                api.destroy(api.ctx,id);id=0;
                return false;
            }
            cached=model;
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
        frame.panel={x,y,w,hh};
        for(auto item:controls){
            auto [u,v,a,b]=item.area;
            item.area={x+u*scale,y+v*scale,a*scale,b*scale};
            frame.controls.push_back(item);
        }
        if(api.draw(api.ctx,id,x,y,w,hh,1,1,1,1))return true;
        // Stale surface after a renderer reset. Recreate on the next retry.
        api.destroy(api.ctx,id);id=0;
        return false;
    }
};
}
