#pragma once
#include "dwrite_raster.hpp"
#include "hud_style.hpp"
#include "perf_ring.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <cwctype>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#pragma comment(lib,"gdi32.lib")

namespace caption {
using lc::perf::HudStats;

inline int glowRadiusBucket(float radius){
    if(!std::isfinite(radius)||radius<1.f)return 0;
    if(radius<3.f)return 2;
    if(radius<6.f)return 4;
    return 8;
}

// Compose a static, soft halo from the glyph alpha on the worker. Draw-time
// color and alpha can then change without shaping or filtering again.
inline void compositeBehind(uint8_t* pixel,unsigned opacity,uint32_t rgb){
    const unsigned foreground=pixel[3]*255;
    const unsigned background=opacity*(255-pixel[3]);
    if(!background)return;
    const unsigned alpha=foreground+background;
    for(int c=0;c<3;++c)
        pixel[c]=uint8_t((pixel[c]*foreground+((rgb>>(16-8*c))&255)*background+alpha/2)/alpha);
    pixel[3]=uint8_t((alpha+127)/255);
}

inline void addRasterGlow(std::vector<uint8_t>& rgba,int width,int height,int radius,
                          int strength=38,uint32_t color=0xffffff){
    std::vector<uint16_t> horizontal(size_t(width)*height);
    const int span=2*radius+1;
    for(int y=0;y<height;++y){
        const auto at=[&](int x){return x>=0&&x<width?rgba[(size_t(y)*width+x)*4+3]:0;};
        int sum=0;
        for(int x=0;x<radius;++x)sum+=at(x);
        for(int x=0;x<width;++x){
            sum+=at(x+radius)-at(x-radius-1);
            horizontal[size_t(y)*width+x]=uint16_t(sum);
        }
    }
    const int weight=span*span*100;
    for(int x=0;x<width;++x){
        const auto at=[&](int y){return y>=0&&y<height?horizontal[size_t(y)*width+x]:0;};
        int sum=0;
        for(int y=0;y<radius;++y)sum+=at(y);
        for(int y=0;y<height;++y){
            sum+=at(y+radius)-at(y-radius-1);
            auto* pixel=rgba.data()+(size_t(y)*width+x)*4;
            compositeBehind(pixel,(sum*strength+weight/2)/weight,color);
        }
    }
}

// Use the same QPC-backed microsecond clock as the enclosing HUD timer.
// A null destination bypasses both the clock and the accumulator.
class HudStageTimer {
    lc::P* elapsed;
    lc::P start;
public:
    explicit HudStageTimer(lc::P* elapsed):elapsed(elapsed),start(elapsed?lc::diagnosticUs():0){}
    ~HudStageTimer(){if(elapsed)*elapsed+=lc::diagnosticUs()-start;}
    void next(lc::P* destination){
        if(!elapsed)return;
        const auto now=lc::diagnosticUs();
        *elapsed+=now-start;
        elapsed=destination;
        start=now;
    }
};

struct RasterPixels {
    std::vector<uint8_t> mask;
    std::vector<uint16_t> grid;
    int maskStride{},maskHeight{},maskPad{};
    struct Tap {int offset;unsigned opacity,distance;};
    std::vector<Tap> taps;
    int tapStride{};
    float tapRadius=-1;
    struct Span {int first,last;};
    std::vector<Span> spans;

    void compose(const uint32_t* src,int srcPitch,int ss,int w,int h,float radius,int pad,
                 size_t prefix,uint32_t rgb,const Typeface& type,std::vector<uint8_t>& rgba,
                 HudStageTimer& stage,HudStats* stats){
        // Coverage is grayscale, not LCD subpixels. Keep a separate color
        // tag for the speaker. Reduce to a half-pixel grid before weighting.
        const int step=(weightStep(type.weight)-400)/100;
        const int stride=w+2*pad;
        const size_t maskSize=size_t(stride)*(h+2*pad);
        if(mask.size()<maskSize)mask.resize(maskSize);
        if(stride!=maskStride||h!=maskHeight||pad!=maskPad){
            // The sampling loops overwrite the interior. Clear the guard
            // bands when a different geometry maps old ink into them.
            const int border=pad+1;
            std::fill_n(mask.data(),size_t(border)*stride,0);
            for(int y=border;y<h+pad-1;++y){
                auto* row=mask.data()+size_t(y)*stride;
                std::fill_n(row,border,0);
                std::fill_n(row+stride-border,border,0);
            }
            std::fill_n(mask.data()+size_t(h+pad-1)*stride,size_t(border)*stride,0);
            maskStride=stride;maskHeight=h;maskPad=pad;
        }
        rgba.resize(size_t(w)*h*4);
        if(ss==1){
            // Work directly in output pixels. Weight expansion uses at most
            // half of the neighboring pixel's additional coverage.
            for(int y=1;y<h-1;++y)for(int x=1;x<w-1;++x){
                const auto p=src+size_t(srcPitch)*y+x;
                const auto base=*p&0xff00ff;
                auto strongest=base;
                if(step)for(int d:{-1,1,-srcPitch,srcPitch})
                    if((p[d]&0xff0000)>(strongest&0xff0000))strongest=p[d]&0xff00ff;
                const auto ink=(base>>16)*(8-step)+(strongest>>16)*step;
                mask[(y+pad)*stride+x+pad]=uint8_t((ink+4)/8);
                rgba[4*(y*w+x)]=uint8_t(prefix&&ink&&!((base?base:strongest)&255));
            }
        }else{
            const int pitch=2*w;
            const size_t gridSize=size_t(pitch)*2*h;
            if(grid.size()<gridSize)grid.resize(gridSize);
            for(int y=0;y<2*h;++y)for(int x=0;x<pitch;++x){
                unsigned sum;
                if(ss==4){
                    auto p=src+size_t(srcPitch)*2*y+2*x;
                    sum=((p[0]&0xff00ff)+(p[1]&0xff00ff)+(p[srcPitch]&0xff00ff)+(p[srcPitch+1]&0xff00ff));
                }else sum=(src[size_t(srcPitch)*y+x]&0xff00ff)*4;
                grid[y*pitch+x]=uint16_t(((sum>>16)+2)/4+((sum&0xffff)?256:0));
            }
            // Expand Regular by up to half a pixel in the half-pixel grid.
            for(int y=1;y<h-1;++y)for(int x=1;x<w-1;++x){
                const auto samples=grid.data()+2*y*pitch+2*x;
                unsigned sum=0,bodyInk=0;
                for(int offset:{0,1,pitch,pitch+1}){
                    auto p=samples+offset;
                    int strongest=*p;
                    if(step)for(int d:{-1,1,-pitch,pitch})
                        if((p[d]&255)>(strongest&255))strongest=p[d];
                    int ink=(*p&255)*(4-step)+(strongest&255)*step;
                    sum+=ink;
                    if((*p?*p:strongest)&256)bodyInk+=ink;
                }
                mask[(y+pad)*stride+x+pad]=uint8_t((sum+8)/16);
                rgba[4*(y*w+x)]=uint8_t(prefix&&bodyInk*2<sum);
            }
        }
        if(stats)stage.next(&stats->outlineUs);
        const auto body=type.customInkRgb<0?palette.at(type.ink):uint32_t(type.customInkRgb);
        outline(w,h,radius,pad,rgba,rgb,body,uint32_t(type.outlineRgb));
        if(type.glowStrength||type.shadowOpacity) {
            std::vector<uint8_t> inkAlpha;
            if(type.shadowOpacity){
                inkAlpha.resize(size_t(w)*h);
                for(size_t i=0;i<inkAlpha.size();++i)inkAlpha[i]=rgba[i*4+3];
            }
            if(type.glowStrength)addRasterGlow(rgba,w,h,type.glowRadius,type.glowStrength,uint32_t(type.glowRgb));
            if(type.shadowOpacity)for(int y=0;y<h;++y)for(int x=0;x<w;++x){
                const int sx=x-type.shadowX,sy=y-type.shadowY;
                if(sx>=0&&sx<w&&sy>=0&&sy<h)
                    compositeBehind(rgba.data()+(size_t(y)*w+x)*4,
                                    (inkAlpha[size_t(sy)*w+sx]*type.shadowOpacity+50)/100,0);
            }
        }
    }

    void outline(int w,int h,float radius,int pad,std::vector<uint8_t>& rgba,uint32_t rgb,uint32_t body,
                 uint32_t stroke=0){
        const int stride=w+2*pad;
        if(tapStride!=stride||tapRadius!=radius){
            taps.clear();
            tapStride=stride;tapRadius=radius;
            const int reach=int(std::ceil(radius));
            if(radius>0)for(int dy=-reach;dy<=reach;++dy)for(int dx=-reach;dx<=reach;++dx){
                if(!dx&&!dy)continue;
                float coverage=std::clamp(1+radius-std::sqrt(float(dx*dx+dy*dy)),0.f,1.f);
                if(coverage>0)
                    taps.push_back({dy*stride+dx,unsigned(std::lround(255*coverage)),unsigned(dx*dx+dy*dy)});
            }
            // Try the nearby opaque taps first to reach the saturation exit.
            std::sort(taps.begin(),taps.end(),[](Tap a,Tap b){return a.distance<b.distance;});
        }
        spans.resize(h);
        for(int y=0;y<h;++y){
            const auto* row=mask.data()+(y+pad)*stride+pad;
            const auto* first=std::find_if(row,row+w,[](uint8_t c){return c!=0;});
            int last=w;
            while(last>first-row&&!row[last-1])--last;
            spans[y]={int(first-row),last};
        }
        const int reach=taps.empty()?0:int(std::ceil(radius));
        for(int y=0;y<h;++y){
            int left=w,right=0;
            for(int ny=std::max(0,y-reach);ny<std::min(h,y+reach+1);++ny){
                const auto [first,last]=spans[ny];
                if(first==last)continue;
                left=std::min(left,std::max(0,first-reach));
                right=std::max(right,std::min(w,last+reach));
            }
            auto out=rgba.data()+size_t(y)*w*4;
            std::fill_n(out,left*4,0);
            if(left>=right)continue;
            const auto* p=mask.data()+(y+pad)*stride+pad+left;
            out+=left*4;
            for(int x=left;x<right;++x,++p,out+=4){
                const int c=*p;
                const uint32_t tint=c&&*out?rgb:body;
                if(c==255){
                    out[0]=uint8_t(tint>>16);
                    out[1]=uint8_t(tint>>8);
                    out[2]=uint8_t(tint);
                    out[3]=255;
                    continue;
                }
                unsigned shadow=0;
                for(auto tap:taps){
                    shadow=std::max(shadow,p[tap.offset]*tap.opacity);
                    if(shadow==255*255)break;
                }
                shadow=(shadow+127)/255;
                if(!c){
                    const uint32_t edge=shadow?stroke:0;
                    out[0]=uint8_t(edge>>16);out[1]=uint8_t(edge>>8);out[2]=uint8_t(edge);
                    out[3]=uint8_t(shadow);
                    continue;
                }
                // Gentle S curve preserves faint diagonal pixels at both ends.
                const unsigned ink=c+(c-128)*c*(255-c)/98304;
                const unsigned alpha=ink+(255-ink)*shadow/255;
                const unsigned value=alpha?ink*255/alpha:0;
                for(int c=0;c<3;++c){
                    const int shift=16-8*c;
                    out[c]=uint8_t((value*((tint>>shift)&255)+(255-value)*((stroke>>shift)&255))/255);
                }
                out[3]=uint8_t(alpha);
            }
            std::fill_n(out,(w-right)*4,0);
        }
    }
};

struct Bitmap {
    static int breakAt(const wchar_t* text,int fit,int length){
        // GDI returns a count of UTF-16 code units. Never wrap inside a pair,
        // even when a closing mark moves the boundary back by one character.
        auto previous=[&](int end){
            return end-(end>=2&&IS_LOW_SURROGATE(text[end-1])&&IS_HIGH_SURROGATE(text[end-2])?2:1);
        };
        int count=std::max(1,fit);
        if(count>=length)return length;
        if(IS_HIGH_SURROGATE(text[count-1])&&IS_LOW_SURROGATE(text[count]))count+=count==1?1:-1;
        if(count==length)return count;
        auto word=[](wchar_t c){return c<128&&iswalnum(c);};
        int fallback=0;
        for(int cut=count;cut>0;cut=previous(cut)){
            if(wcschr(L"，。、！？：；”》）…】,.!?:;)]",text[cut])||wcschr(L"（《“【([",text[cut-1]))continue;
            if(!word(text[cut])||!word(text[cut-1]))return cut;
            if(!fallback)fallback=cut;
        }
        return fallback?fallback:count; // Even an unbroken word must advance.
    }
    static constexpr size_t maxFonts=16;
    static constexpr size_t maxDibBytes=rasterByteLimit;
    struct Dib {
        HBITMAP image{};
        void* bits{};
        int w{},h{},stride{}; // 32-bit pixels per row
        ~Dib(){clear();}
        void clear(){
            if(image)DeleteObject(image);
            image=nullptr;bits=nullptr;w=h=stride=0;
        }
        bool ensure(HDC dc,int width,int height){
            if(image&&w>=width&&h>=height)return true;
            const int wider=std::max(w,width),taller=std::max(h,height);
            if(size_t(wider)*taller*sizeof(uint32_t)<=maxDibBytes){
                width=wider;height=taller;
            }
            clear();
            BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth=width;bi.bmiHeader.biHeight=-height;bi.bmiHeader.biPlanes=1;
            bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
            image=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
            if(!image||!bits){clear();return false;}
            w=stride=width;h=height;
            return true;
        }
    } dib;
    bool tooWide{};
    Bitmap()=default;
    explicit Bitmap(IDWriteFactory3* factory):directEnabled(factory!=nullptr){
        if(factory){
            factory->AddRef();
            dwriteFactory=DWriteFonts::Factory(factory,[](IDWriteFactory3* value){value->Release();});
        }
    }
    int actualSupersample()const{return realizedSamples;}
    Bitmap(const Bitmap&)=delete;
    Bitmap& operator=(const Bitmap&)=delete;
    ~Bitmap(){clear();}
    void clear(){
        realizedSamples=0;
        direct.clearFontCache();
        // Selection guards restore the stock objects before this can run.
        dib.clear();
        for(auto& entry:fonts){
            if(entry.font)DeleteObject(entry.font);
            entry={};
        }
        if(dc)DeleteDC(dc);
        dc=nullptr;owner=0;nextFont=0;family={};fallback={};supersample=1;tooWide=false;
    }
private:
    friend struct BitmapTest;
    DWriteFonts::Factory dwriteFactory;
    bool directEnabled=true;
    DWriteRaster direct;
    RasterPixels pixels;
    int realizedSamples{};
    HDC dc{};
    DWORD owner{};
    // A change in either candidate or the requested sampling clears the font cache.
    std::array<wchar_t,LF_FACESIZE> family{},fallback{};
    int supersample=1;
    struct Run { size_t at;int count,width; };
    std::vector<Run> runs;
    struct FontEntry {int height{};HFONT font{};};
    std::array<FontEntry,maxFonts> fonts{};
    size_t nextFont{};
    struct Selection {
        HDC dc;
        HGDIOBJ old;
        Selection(HDC target,HGDIOBJ object):dc(target),old(SelectObject(target,object)){}
        ~Selection(){if(old)SelectObject(dc,old);}
    };
    HFONT findFont(int height){
        for(const auto& entry:fonts)if(entry.font&&entry.height==height)return entry.font;
        // Native mode delegates text to the game. For custom positions use a
        // locally installed Chinese face, never the Latin-only HUD atlas.
        for(const wchar_t* name:{std::as_const(family).data(),std::as_const(fallback).data(),
                                 L"Microsoft YaHei UI",L"Microsoft YaHei",L"Noto Sans SC"}){
            if(!*name)continue;
            auto font=CreateFontW(-height,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                OUT_TT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,name);
            if(!font)continue;
            if(verified(font,name)){
                auto& entry=fonts[nextFont];
                if(entry.font)DeleteObject(entry.font);
                entry={height,font};
                nextFont=(nextFont+1)%fonts.size();
                return font;
            }
            DeleteObject(font);
        }
        return nullptr;
    }
    bool verified(HFONT font,const wchar_t* name)const{
        Selection selected(dc,font);
        if(!selected.old)return false;
        wchar_t actual[LF_FACESIZE]{};
        GetTextFaceW(dc,LF_FACESIZE,actual);
        // Missing fonts can silently resolve to an unrelated Chinese font.
        bool exact=!_wcsicmp(name,actual)||
            (!_wcsicmp(name,L"SimSun")&&!wcscmp(actual,L"宋体"))||
            (!_wcsicmp(name,L"Microsoft YaHei UI")&&!wcscmp(actual,L"微软雅黑 UI"))||
            (!_wcsicmp(name,L"Microsoft YaHei")&&!wcscmp(actual,L"微软雅黑"));
        WORD glyphs[2]{};
        return exact&&GetGlyphIndicesW(dc,L"路语",2,glyphs,GGI_MARK_NONEXISTING_GLYPHS)==2&&
            glyphs[0]!=0xffff&&glyphs[1]!=0xffff;
    }
public:
    bool render(const std::wstring& text,float px,int limit,int align,int& w,int& h,std::vector<uint8_t>& rgba,
                size_t prefix=0,uint32_t rgb=0xffffff,const TypefaceBinding& type=Typeface{},HudStats* stats=nullptr){
        if(renderDirect(text,px,limit,align,w,h,rgba,prefix,rgb,type,stats))return true;
        if(tooWide)return false;
        w=h=0;
        return renderGdi(text,px,limit,align,w,h,rgba,prefix,rgb,type,stats);
    }
    bool renderDirect(const std::wstring& text,float px,int limit,int align,int& w,int& h,
                      std::vector<uint8_t>& rgba,size_t prefix,uint32_t rgb,const TypefaceBinding& type,
                      HudStats* stats=nullptr){
        tooWide=false;
        realizedSamples=0;
        if(!directEnabled||limit<=0||text.empty()||type.privateFontUnavailable())return false;
        if(!dwriteFactory)dwriteFactory=DWriteFonts::createFactory();
        if(!dwriteFactory)return false;
        prefix=rasterPrefix(text,prefix);
        const float radius=std::clamp(type.outline,0.f,6.f)*std::min(1.f,px/12.f);
        const int pad=rasterPadding(radius,type);
        HudStageTimer stage{stats?&stats->layoutUs:nullptr};
        const auto* privateFonts=type.privateFonts();
        const bool nativeBold=type.slot==0&&type.weight>=700&&privateFonts&&privateFonts->faces[0].hasNativeBold;
        const auto weight=nativeBold?DWRITE_FONT_WEIGHT_BOLD:DWRITE_FONT_WEIGHT_NORMAL;
        if(!direct.layout(*dwriteFactory,text,px,limit,align,prefix,type.family.data(),type.slot,
                          privateFonts,weight,pad,w,h,tooWide,type.lineSpacing))return false;
        int ss=normalizeSupersample(type.supersample);
        while(ss>1&&size_t(w)*h*ss*ss>maxDibBytes/sizeof(uint32_t))ss/=2;
        if(h>1024||size_t(w)*h*ss*ss>maxDibBytes/sizeof(uint32_t)){
            tooWide=true; // The caller must retry at a smaller font size.
            direct.discardLayout();
            return false;
        }
        if(stats)stage.next(&stats->gdiUs);
        if(!direct.draw(*dwriteFactory,w,h,ss))return false;
        if(stats)stage.next(&stats->downsampleUs);
        realizedSamples=ss;
        Typeface rasterType=type;
        if(nativeBold)rasterType.weight=400; // The selected face already supplies the weight.
        pixels.compose(direct.pixels(),direct.stride(),ss,w,h,radius,pad,prefix,rgb,rasterType,rgba,stage,stats);
        return true;
    }
    bool renderGdi(const std::wstring& text,float px,int limit,int align,int& w,int& h,std::vector<uint8_t>& rgba,
                size_t prefix=0,uint32_t rgb=0xffffff,const TypefaceBinding& type=Typeface{},HudStats* stats=nullptr){
        tooWide=false;
        realizedSamples=0;
        if(limit<=0||text.empty())return false;
        prefix=rasterPrefix(text,prefix);
        const DWORD thread=GetCurrentThreadId();
        const int requested=normalizeSupersample(type.supersample);
        if(dc&&(owner!=thread||family!=type.family||fallback!=type.fallback||supersample!=requested))clear();
        if(!dc){
            dc=CreateCompatibleDC(nullptr);
            if(!dc)return false;
            owner=thread;family=type.family;fallback=type.fallback;supersample=requested;
        }
        const float radius=std::clamp(type.outline,0.f,6.f)*std::min(1.f,px/12.f);
        const int pad=rasterPadding(radius,type);
        HudStageTimer stage{stats?&stats->layoutUs:nullptr};
        int ss=requested,lineHeight{};
        std::optional<Selection> selectedFont;
        for(;;ss/=2){
            auto font=findFont(std::max(1,int(ss*px)));
            if(!font)return false;
            selectedFont.emplace(dc,font);
            if(!selectedFont->old)return false;
            // Measure with the actual font for each tier. Wrap the whole
            // sentence before splitting out the speaker's name.
            TEXTMETRICW metrics{};
            if(!GetTextMetricsW(dc,&metrics))return false;
            int longest=0;
            runs.clear();
            for(size_t at=0;at<text.size();){
                size_t stop=std::min(text.size(),text.find(L'\n',at));
                int count=0;SIZE extent{};
                if(stop>at){
                    if(!GetTextExtentExPointW(dc,text.data()+at,int(stop-at),ss*limit,&count,nullptr,&extent))return false;
                    count=breakAt(text.data()+at,count,int(stop-at));
                    if(!GetTextExtentPoint32W(dc,text.data()+at,count,&extent))return false;
                }
                longest=std::max(longest,int(extent.cx));
                runs.push_back({at,count,int(extent.cx)});
                at+=count;
                while(at<stop&&text[at]==L' ')++at;
                if(at==stop)++at;
            }
            w=std::max((longest+ss-1)/ss+2*pad,8);
            lineHeight=(metrics.tmHeight+ss-1)/ss;
            h=lineHeight+int(runs.size()-1)*int(std::lround(lineHeight*type.lineSpacing))+2*pad;
            tooWide=longest>ss*limit;
            if(size_t(ss)*w*h<=maxDibBytes/sizeof(uint32_t)/ss)break;
            if(ss==1)return false;
            selectedFont.reset();
        }
        if(h>1024||tooWide)return false;
        if(stats)stage.next(&stats->gdiUs);
        const int dibW=ss*w,dibH=ss*h;
        auto& surface=dib;
        if(!surface.ensure(dc,dibW,dibH))return false;
        Selection selectedImage(dc,surface.image);
        if(!selectedImage.old)return false;
        RECT full{0,0,dibW,dibH};FillRect(dc,&full,(HBRUSH)GetStockObject(BLACK_BRUSH));
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));
        int baseline=ss*pad;
        for(auto [at,n,advance]:runs){
            int x=ss*pad+(ss*(w-2*pad)-advance)*align/2;
            int lead=at<prefix?std::min(n,int(prefix-at)):0;
            if(lead){
                // Red marks the prefix in this private coverage mask.
                SetTextColor(dc,RGB(255,0,0));
                SIZE size{};
                if(!TextOutW(dc,x,baseline,text.data()+at,lead))return false;
                if(stats)stage.next(&stats->layoutUs);
                if(!GetTextExtentPoint32W(dc,text.data()+at,lead,&size))return false;
                if(stats)stage.next(&stats->gdiUs);
                x+=size.cx;
            }
            SetTextColor(dc,RGB(255,255,255));
            if(n>lead&&!TextOutW(dc,x,baseline,text.data()+at+lead,n-lead))return false;
            baseline+=ss*int(std::lround(lineHeight*type.lineSpacing));
        }
        GdiFlush();
        if(stats)stage.next(&stats->downsampleUs);
        realizedSamples=ss;
        pixels.compose(static_cast<const uint32_t*>(surface.bits),surface.stride,ss,w,h,
                       radius,pad,prefix,rgb,type,rgba,stage,stats);
        return true;
    }
};
}
