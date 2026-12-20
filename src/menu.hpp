#pragma once
#include "hud.hpp"
#include <format>
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")

namespace menu {
using caption::Box;
enum class Action {None,Move,Close,Filter,Layout,Select,Threshold,Reset,Mode,Scale,
    Align,Backdrop,Save,Cancel,Undo,Redo,Diagnostics,Record,Capture,Marker,Return,Text,Corner,Speaker};
enum class Page {Hidden,Levels,Editor,Tools,Recording};
struct Model {
    Page page{};
    int selected{};
    bool enabled{},testing{},capturing{},recording{},mouse{},canUndo{},canRedo{};
    bool showSpeaker{true};
    std::array<int,4> threshold{},level{};
    caption::Anchor style;
    std::wstring note,diagnostics;
    bool operator==(const Model&)const=default;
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
        case Page::Editor:return 346;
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
            return f.IsAvailable()&&f.IsStyleAvailable(Gdiplus::FontStyleRegular)&&
                f.IsStyleAvailable(Gdiplus::FontStyleBold);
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
        Gdiplus::Font font(&face,float(px),bold?Gdiplus::FontStyleBold:Gdiplus::FontStyleRegular,Gdiplus::UnitPixel);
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
        for(int j=0;j<30;++j){
            float unit=w/30;
            rect(x+j*unit,y-3,unit-1,6,x+(j+.5f)*unit<pos?c:invert?0xffc3c3c3:0xff626266,0);
        }
        rect(pos-2,y-7,4,14,c,0);
        hits.push_back({{x,y-13,w,26},a,i});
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
            slide(105,245,393,a.backdrop/100.f,Action::Backdrop);
            text(510,228,74,34,std::format(L"{}%",a.backdrop),white,16,2);
            text(16,260,568,30,m.note.empty()?(a.custom?L"拖动字幕调整位置，拖动选框四角缩放":L"选择自定义或调整样式，即可预览字幕"):m.note,muted,14);
            if(m.canUndo)button(16,296,64,L"撤销",Action::Undo);
            else text(16,296,64,34,L"撤销",muted,15,1);
            if(m.canRedo)button(86,296,64,L"重做",Action::Redo);
            else text(86,296,64,34,L"重做",muted,15,1);
            button(156,296,94,L"重置本类",Action::Reset);
            button(398,296,68,L"取消",Action::Cancel);
            button(472,296,112,L"保存布局",Action::Save,0,true);
        }else if(m.page==Page::Levels){
            text(16,61,233,34,L"响度过滤",white,17,0,true);
            button(497,61,87,m.enabled?L"已开启":L"已关闭",Action::Filter,0,m.enabled);
            for(int i=0;i<4;++i){
                float y=106+63.f*i;
                int n=m.level[i];
                bool sel=i==m.selected;
                auto fg=sel?ink:white;
                if(sel)rect(0,y,panelWidth,62,focused,0);
                else rect(16,y,568,1,0x55ffffff);
                text(16,y,70,62,labels[i],fg,18,0,true);
                text(91,y+3,180,26,std::format(L"阈值  {} dBFS",m.threshold[i]),fg,15);
                text(376,y+3,208,26,n<-120?L"暂无信号":n==-120?L"静音":std::format(L"实时  {} dBFS",n),sel?ink:muted,14,2);
                slide(96,y+43,484,(m.threshold[i]+90)/90.f,Action::Threshold,i,sel);
                hits.push_back({{0,y,panelWidth,62},Action::Select,i});
            }
            rect(16,358,568,1,0x55ffffff);
            text(16,360,568,29,m.note.empty()?L"向右拖动提高阈值，过滤更多较轻的声音":m.note,muted,14);
            const int count=m.testing?4:3;
            constexpr float gap=8.f;
            const float bw=(panelWidth-32-gap*(count-1))/count;
            auto action=[&](int index,const wchar_t* label,Action a,bool on=false){
                button(16+index*(bw+gap),402,bw,label,a,0,on);
            };
            action(0,L"重置本类",Action::Reset);
            if(m.testing)action(1,L"测试工具",Action::Diagnostics);
            action(count-2,m.showSpeaker?L"说话人 开":L"说话人 关",Action::Speaker,m.showSpeaker);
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
        if(!id||model!=cached){
            std::vector<uint8_t> pixels;
            if(!raster(model,pixels))return false;
            if(id&&height(cached.page)!=h){api.destroy(api.ctx,id);id=0;}
            if(!id)id=api.create(api.ctx,textureWidth,textureHeight(h));
            if(!id||!api.update(api.ctx,id,pixels.data(),pixels.size(),textureWidth*4))return false;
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
        return api.draw(api.ctx,id,x,y,w,hh,1,1,1,1)!=0;
    }
};
}
