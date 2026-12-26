#pragma once
#include "hud.hpp"
#include <format>
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")

namespace menu {
using caption::Box;
enum class Action {None,Move,Close,Filter,Layout,Select,Threshold,Reset,Mode,Scale,
    Align,Backdrop,Save,Cancel,Undo,Redo,Diagnostics,Record,Capture,Marker,Return,Text,Corner,Speaker,
    FaceStep,Weight,InkColor,Outline,ApplyType,Category,Label,SongTitle,WidthLeft,WidthRight,AutoWidth,CenterX,Opacity,Bilingual,Rolling,NextScale,NextOpacity,MusicNotes,
    Overhead,OverheadDistance,OverheadScale,SmoothMotion};
enum class Page {Hidden,Levels,Editor,Tools,Recording};
struct Model {
    Page page{};
    int selected{};
    bool testing{},capturing{},recording{},mouse{},canUndo{},canRedo{};
    bool showSpeaker{true},showTitle{true},showNotes{true},hasOriginals{};
    bool smoothMotion{true};
    std::array<int,4> threshold{},level{};
    std::array<bool,4> categories{},filtered{};
    int filterCount()const{return int(std::count(filtered.begin(),filtered.end(),true));}
    const wchar_t* filterLabel()const{
        int count=filterCount();
        return count==4?L"已开启":count?L"部分开启":L"已关闭";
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
    std::wstring note,diagnostics,fontLabel;
    bool operator==(const Model&)const=default;
    // Only the panel texture and its controls are cached. The display draws
    // the pointer and hover outline separately using the current mouse state.
    bool sameVisual(const Model& other)const{
        if(page!=other.page||note!=other.note)return false;
        switch(page){
            case Page::Levels:
                if(selected!=other.selected||testing!=other.testing||
                   showSpeaker!=other.showSpeaker||showTitle!=other.showTitle||
                   threshold!=other.threshold||categories!=other.categories||
                   filtered!=other.filtered||labels!=other.labels)return false;
                for(int i=0;i<4;++i)if(reading(i)!=other.reading(i))return false;
                return true;
            case Page::Editor:
                return selected==other.selected&&style==other.style&&fontLabel==other.fontLabel&&
                       canUndo==other.canUndo&&canRedo==other.canRedo&&hasOriginals==other.hasOriginals&&
                       (selected!=3||showNotes==other.showNotes)&&(!style.custom||smoothMotion==other.smoothMotion);
            case Page::Hidden: // The display skips Hidden; Painter would use the Tools fallback.
            case Page::Tools:
                return recording==other.recording&&capturing==other.capturing&&diagnostics==other.diagnostics;
            case Page::Recording:
                return true; // Only the note is painted.
        }
        return false;
    }
};
struct Hit {
    Box area;
    Action action{};
    int index{};
    bool contains(float x,float y)const{
        return x>=area.x&&y>=area.y&&x<=area.x+area.w&&y<=area.y+area.h;
    }
};
struct Frame {
    float vw{},vh{};
    Box panel{};
    Page page{};
    std::vector<Hit> controls;
    std::array<Box,4> captions{};
    Hit hit(float x,float y,int selected)const{
        if(Hit{panel}.contains(x,y)){
            for(auto& h:controls)if(h.contains(x,y))return h;
            return {};
        }
        if(page!=Page::Editor)return {};
        for(int pass=4;pass>=0;--pass){
            int i=pass==4?selected:pass;
            auto b=captions[i];
            if(!b.w)continue;
            if(i==selected){
                // Reserve the middle even when a one-line box is short.
                if(std::abs(y-b.y-b.h/2)<=std::max(5.f,b.h/2-8)){
                    if(std::abs(x-b.x)<=10)return {b,Action::WidthLeft,i};
                    if(std::abs(x-b.x-b.w)<=10)return {b,Action::WidthRight,i};
                }
                for(float u:{b.x,b.x+b.w})for(float v:{b.y,b.y+b.h})
                    if(std::abs(x-u)<=11&&std::abs(y-v)<=11)return {b,Action::Corner,i};
            }
            if(Hit{b}.contains(x,y))return {b,Action::Text,i};
        }
        return {};
    }
};
struct Pointer {float x=-1,y=-1,dx=.035f,dy=.07f;bool draw{};};
inline constexpr const wchar_t* labels[]={L"警频",L"路人",L"电台",L"音乐"};
inline constexpr float panelWidth=600.f;
inline int height(Page p){
    switch(p){
        case Page::Levels:return 458;
        case Page::Editor:return 588;
        case Page::Recording:return 54;
        default:return 460;
    }
}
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
    static constexpr unsigned white=0xfffafafa,muted=0xffd3d3d5,accent=0xfff7f7f7,
        ink=0xff131315,tile=0x50aaaaaa,focused=0xfff4f4f4,base=0x9908080b;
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
    void button(float x,float y,float w,const std::wstring& s,Action a,int i=0,bool on=false){
        rect(x,y,w,34,on?accent:tile);
        text(x,y,w,34,s,on?ink:white,15,1,on);
        hits.push_back({{x,y,w,34},a,i});
    }
    void slide(float x,float y,float w,float t,Action a,int i=0,bool invert=false){
        float pos=x+std::clamp(t,0.f,1.f)*w;
        auto c=invert?ink:white;
        auto baseColor=invert?0xffc3c3c3:0xff626266;
        rect(x,y-2,w,4,baseColor,0);
        if(pos>x)rect(x,y-2,pos-x,4,c,0);
        if(a==Action::Weight)for(int j=0;j<=4;++j)
            rect(x+w*j/4-2,y-5,4,10,c,0);
        rect(pos-2,y-7,4,14,c,0);
        hits.push_back({{x,y-13,w,26},a,i});
    }
    void soundStatus(float y,Model::Reading state,unsigned fg){
        using enum Model::Reading;
        const wchar_t* label=L"";
        switch(state){
            case Off:label=L"过滤已关";break;
            case Missing:label=L"未测到音量";break;
            case Silent:label=L"当前静音";break;
            case Quiet:label=L"声音太小";break;
            case Audible:label=L"音量达标";break;
        }
        text(188,y+3,96,26,label,fg,15,1);
    }
    void paint(const Model& m){
        int h=height(m.page);
        rect(0,0,panelWidth,float(h),base,6);
        if(m.page==Page::Recording){text(16,0,568,54,m.note,white);return;}
        rect(0,0,panelWidth,52,0x70000000,5);
        const bool editing=m.page==Page::Editor;
        text(14,8,240,36,editing?L"字幕布局":m.page==Page::Tools?L"测试工具":L"字幕设置",white,23,0,true);
        text(343,10,180,32,L"LEONIDA CUE",muted,13,2,true);
        button(539,9,44,L"×",Action::Close);
        hits.push_back({{0,0,534,49},Action::Move});
        rect(0,51,panelWidth,1,0x90ffffff);
        if(editing){
            for(int i=0;i<4;++i)button(16+i*144.f,64,136,labels[i],Action::Select,i,i==m.selected);
            auto a=m.style;
            button(16,111,136,L"原生字幕",Action::Mode,0,!a.custom&&!a.notification);
            button(160,111,136,L"原生通知",Action::Mode,1,a.notification);
            button(304,111,136,L"自定义",Action::Mode,2,a.custom);
            text(448,111,136,34,std::format(L"{}% × {}%",a.x,a.y),muted,15,2);
            text(16,154,72,34,L"对齐",muted);
            for(int i=0;i<3;++i)button(96+164.f*i,154,160,i==0?L"左对齐":i==1?L"居中":L"右对齐",Action::Align,i,a.align==i);
            text(16,194,72,34,L"字号",muted);
            slide(105,211,393,(a.scale-50)/150.f,Action::Scale);
            text(510,194,74,34,std::format(L"{}%",a.scale),white,16,2);
            text(16,228,86,34,L"背景强度",muted);
            slide(105,245,124,a.backdrop/100.f,Action::Backdrop);
            text(230,228,60,34,std::format(L"{}%",a.backdrop),white,15,2);
            if(a.custom){
                text(301,228,100,34,L"文字不透明度",muted,15);
                slide(406,245,115,a.opacity/100.f,Action::Opacity);
                text(524,228,60,34,std::format(L"{}%",a.opacity),white,15,2);
            }
            rect(16,267,568,1,0x60ffffff);
            if(a.custom){
                text(16,276,80,34,L"字体",muted);
                button(96,276,46,L"＜",Action::FaceStep,-1);
                text(146,276,232,34,m.fontLabel,white,16,1);
                button(382,276,46,L"＞",Action::FaceStep,1);
                button(436,276,148,L"样式应用到全部",Action::ApplyType);
                text(16,316,80,34,L"字重",muted);
                slide(105,333,393,(a.type.weight-400)/400.f,Action::Weight);
                text(510,316,74,34,std::format(L"{}",a.type.weight),white,16,2);
                text(16,356,80,34,L"描边",muted);
                slide(105,373,393,a.type.outline/6.f,Action::Outline);
                text(510,356,74,34,std::format(L"{:.1f}",a.type.outline),white,16,2);
                text(16,396,80,34,L"正文颜色",muted);
                for(int i=0;i<int(caption::palette.size());++i){
                    float x=96+i*62.f;
                    rect(x,396,54,34,0xff000000|caption::palette[i]);
                    if(i==a.type.ink)text(x,396,54,34,L"✓",ink,18,1,true);
                    hits.push_back({{x,396,54,34},Action::InkColor,i});
                }
                button(16,436,140,a.widthBP?L"自动宽度  关":L"自动宽度  开",Action::AutoWidth,0,!a.widthBP);
                button(164,436,112,L"水平居中",Action::CenterX);
                button(284,436,146,a.bilingual?L"中文与原文":L"仅中文",Action::Bilingual,0,a.bilingual);
                if(m.selected==3){
                    button(438,436,146,a.rolling?L"滚动歌词  开":L"滚动歌词  关",Action::Rolling,0,a.rolling);
                    if(a.rolling){
                        text(16,474,90,34,L"下句字号",muted,15);
                        slide(105,491,124,(a.nextScale-50)/100.f,Action::NextScale);
                        text(230,474,60,34,std::format(L"{}%",a.nextScale),white,15,2);
                        text(301,474,107,34,L"下句不透明度",muted,15);
                        slide(406,491,115,a.nextOpacity/100.f,Action::NextOpacity);
                        text(524,474,60,34,std::format(L"{}%",a.nextOpacity),white,15,2);
                    }
                }else if(m.selected==1){
                    const wchar_t* label=a.overhead==2?L"仅头顶字幕":a.overhead==1?L"头顶+原栏":L"头顶字幕  关";
                    button(438,436,146,label,Action::Overhead,0,a.overhead>0);
                    if(a.overhead>0){
                        text(16,474,90,34,L"头顶距离",muted,15);
                        slide(105,491,124,(a.overheadDistance-5)/35.f,Action::OverheadDistance);
                        text(230,474,60,34,std::format(L"{}m",a.overheadDistance),white,15,2);
                        text(301,474,107,34,L"头顶字号",muted,15);
                        slide(406,491,115,(a.overheadScale-50)/150.f,Action::OverheadScale);
                        text(524,474,60,34,std::format(L"{}%",a.overheadScale),white,15,2);
                    }
                }
            }else{
                text(16,310,568,38,L"当前使用游戏原生字体",white,18,1,true);
                text(16,350,568,32,L"选择「自定义」后，可单独设置本类字幕的字体、字重、颜色和描边。",muted,15,1);
            }
            text(16,506,a.custom?424.f:568.f,30,m.note.empty()?(a.custom&&a.bilingual&&!m.hasOriginals?L"当前字幕库仅含中文，请更新字幕库":a.custom?L"拖动左右边调宽，四角调字号，框内移动。长句自动换行。":L"原生显示方式保留游戏内样式"):m.note,muted,14);
            if(a.custom)button(448,504,136,m.smoothMotion?L"平滑动效  开":L"平滑动效  关",Action::SmoothMotion,0,m.smoothMotion);
            if(m.canUndo)button(16,540,64,L"撤销",Action::Undo);
            else text(16,540,64,34,L"撤销",muted,15,1);
            if(m.canRedo)button(86,540,64,L"重做",Action::Redo);
            else text(86,540,64,34,L"重做",muted,15,1);
            button(156,540,94,L"重置本类",Action::Reset);
            if(m.selected==3)button(258,540,132,m.showNotes?L"歌词音符  开":L"歌词音符  关",Action::MusicNotes,3,m.showNotes);
            button(398,540,68,L"取消",Action::Cancel);
            button(472,540,112,L"保存布局",Action::Save,0,true);
        }else if(m.page==Page::Levels){
            text(16,61,90,34,L"轻声过滤",white,17,0,true);
            text(110,61,377,34,L"向左拖，轻声也显示　　向右拖，只看较响的声音",muted,15);
            button(497,61,87,m.filterLabel(),Action::Filter,0,m.filterCount()==4);
            for(int i=0;i<4;++i){
                float y=106+63.f*i;
                bool sel=i==m.selected;
                auto fg=sel?ink:white;
                if(sel)rect(0,y,388,62,focused,0);
                else rect(16,y,568,1,0x55ffffff);
                text(16,y,70,62,labels[i],fg,18,0,true);
                text(91,y+3,94,26,L"← 字幕更多",fg,15);
                soundStatus(y,m.reading(i),fg);
                text(287,y+3,96,26,L"字幕更少 →",fg,15,2);
                slide(96,y+43,282,(m.threshold[i]+90)/90.f,Action::Threshold,i,sel);
                if(i<3)button(396,y+14,90,m.labels[i]?L"说话人 开":L"说话人 关",Action::Label,i,m.labels[i]);
                else button(396,y+14,90,m.showTitle?L"歌名 开":L"歌名 关",Action::SongTitle,3,m.showTitle);
                button(494,y+14,90,m.categories[i]?L"字幕 开":L"字幕 关",Action::Category,i,m.categories[i]);
                hits.push_back({{0,y,panelWidth,62},Action::Select,i});
            }
            rect(16,358,568,1,0x55ffffff);
            text(16,360,568,29,!m.note.empty()?m.note:
                 m.filterCount()==4?L"漏掉轻声对白就往左拖，远处的字幕太多就往右拖。松手自动保存。":
                 m.filterCount()?L"仅部分分类过滤轻声，点击「部分开启」可全部开启":
                 L"已关闭轻声过滤。滑杆位置会保留，重新开启后生效。",muted,14);
            const int count=m.testing?4:3;
            constexpr float gap=8.f;
            const float bw=(panelWidth-32-gap*(count-1))/count;
            auto action=[&](int index,const wchar_t* label,Action a,bool on=false){
                button(16+index*(bw+gap),402,bw,label,a,0,on);
            };
            action(0,L"重置本类",Action::Reset);
            if(m.testing)action(1,L"测试工具",Action::Diagnostics);
            action(count-2,m.showSpeaker?L"全局说话人 开":L"全局说话人 关",Action::Speaker,m.showSpeaker);
            action(count-1,L"编辑字幕布局",Action::Layout,true);
        }else{
            text(16,55,568,46,m.note,white,15);
            button(16,107,280,m.recording?L"停止录音":L"录制游戏声音",Action::Record,0,m.recording);
            button(304,107,280,m.capturing?L"停止采集":L"采集诊断数据",Action::Capture,0,m.capturing);
            rect(16,154,568,193,tile);
            text(26,156,548,188,m.diagnostics,white,15);
            if(m.capturing){
                text(16,356,64,34,L"标记",muted);
                for(int i=0;i<9;i++)button(85+56.f*i,356,51,std::to_wstring(i+1),Action::Marker,i);
            }
            button(16,408,110,L"返回设置",Action::Return);
        }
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
