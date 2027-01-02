#pragma once
#include "hud_bitmap.hpp"
#include "hud_canvas.hpp"
#include "hud_overhead.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace caption {
// Absolute coordinates let a continuing sentence keep its place even when
// another sentence above it expires. Only new arrivals compete for free space.
struct Seat {uint64_t token;int top,height,left{},width{};};
inline bool arrange(std::vector<Seat>& seats,const std::vector<Seat>& old,int center,int screen){
    std::vector<Seat> used;
    for(auto& seat:seats){
        for(auto& prev:old)if(prev.token==seat.token&&prev.height==seat.height){
            seat.top=prev.top;used.push_back(seat);break;
        }
    }
    int total=0;
    for(auto& seat:seats)total+=seat.height;
    int room=std::min(screen,1024);
    if(total>room)return false;
    for(auto& seat:seats)if(seat.top<0){
        std::sort(used.begin(),used.end(),[](auto& a,auto& b){return a.top<b.top;});
        int low=0,high=screen;
        if(!used.empty()){
            low=std::max(low,used.back().top+used.back().height-room);
            high=std::min(high,used.front().top+room);
        }
        int preferred=center-seat.height/2;
        auto consider=[&](int end){
            if(end-low<seat.height)return;
            int y=std::clamp(preferred,low,end-seat.height);
            if(seat.top<0||std::abs(y-preferred)<=std::abs(seat.top-preferred))seat.top=y;
        };
        for(auto& busy:used){consider(busy.top);low=busy.top+busy.height;}
        consider(high);
        if(seat.top<0){
            // Fragmented space or a screen edge: compact only when unavoidable.
            int y=std::clamp(center-total/2,0,screen-total);
            for(auto& item:seats){item.top=y;y+=item.height;}
            break;
        }
        used.push_back(seat);
    }
    return true;
}

// Only custom lanes participate. Keep a displaced line at the same offset
// until it finishes; editing always shows the player's original anchors.
inline int avoidOverlap(Box box,int screen,const std::vector<Box>& occupied,int preferred,int gap=4){
    int best=0,cost=INT_MAX;
    auto tryTop=[&](int top){
        if(top<0||top+box.h>screen)return;
        for(auto b:occupied)if(box.x<b.x+b.w+gap+2&&box.x+box.w+gap+2>b.x&&
            top<b.y+b.h+gap&&top+box.h+gap>b.y)return;
        int d=std::abs(top-int(box.y)-preferred);
        if(d<cost){best=top-int(box.y);cost=d;}
    };
    tryTop(int(box.y)+preferred);tryTop(int(box.y));
    for(auto b:occupied){
        tryTop(int(b.y-box.h)-gap);
        tryTop(int(b.y+b.h)+gap);
    }
    return best;
}

struct Timing {
    static constexpr uint64_t overheadFadeOutMs=100;
    uint64_t token{},start{},until{};
    bool firstFrame{};
    SubtitleMotion motion;
    float alpha(uint64_t now)const{
        if(now>=until)return 0;
        if(until<=start||until-start<uint64_t(motion.shortLineMs))return 1;
        // Start at readable contrast, even on the first HUD frame.
        const float readable=motion.initialOpacity*.01f;
        const auto age=now>start?now-start:0;
        if(age<uint64_t(motion.fadeInMs))return std::lerp(readable,1.f,float(age)/motion.fadeInMs);
        if(!motion.fadeOutMs)return 1.f;
        return std::clamp(float(until-now)/motion.fadeOutMs,firstFrame?readable:0.f,1.f);
    }
    float overheadAlpha(uint64_t now)const{
        if(now>=until)return 0;
        const auto duration=until>start?until-start:1;
        const auto age=now>start?now-start:0;
        const auto ease=[](float t){t=std::min(t,1.f);return t*t*(3-2*t);};
        const auto half=std::max(uint64_t{1},duration/2);
        return std::lerp(.65f,1.f,ease(float(age)/std::min(half,uint64_t{140})))*
               ease(float(until-now)/std::min(half,overheadFadeOutMs));
    }
};

struct Layer : Texture {
    int shift{};
    int width{},height{},wrap{},align{};
    float pixels{};
    int center{},screen{},anchorX{},viewport{};
    std::vector<Line> cached;
    static constexpr size_t maxRasterText=8192;
    struct Image {int w{},h{};std::vector<uint8_t> data;int mainHeight{};};
    struct WarpStyle {
        int backdrop{},glow{};
        BackgroundStyle background{0x05080d,5,3};
        bool operator==(const WarpStyle&)const=default;
    };
    struct RasterResult {
        std::shared_ptr<Image> image;
        bool tooWide{};
        std::shared_ptr<const lyrics3d::WarpSource> warp;
    };
    struct RasterSource {
        virtual std::optional<RasterResult> get(const Line&,float,int,int,const TypefaceBinding&)=0;
        virtual std::optional<RasterResult> getWarp(const Line&,float,int,int,const TypefaceBinding&,WarpStyle){return {};}
        virtual ~RasterSource()=default;
    };
    struct RowTexture {
        Texture main,next;
        std::shared_ptr<Image> raster;
        void clear(const CanvasApi& api){main.clear(api);next.clear(api);raster.reset();}
        bool upload(const CanvasApi& api,const std::shared_ptr<Image>& image,CanvasPacking& packing,HudStats* stats){
            if(raster==image)return true;
            HudStageTimer timer{stats?&stats->uploadUs:nullptr};
            auto write=[&](Texture& texture,int top,int h){
                if(!h){texture.clear(api);return true;}
                auto [cw,ch]=texture.capacity(image->w,h);
                packing.prepare(cw,ch);
                packing.copy(image->data.data()+size_t(top)*image->w*4,0,0,image->w,h);
                return texture.upload(api,packing,cw,ch);
            };
            if(!write(main,0,image->mainHeight)||!write(next,image->mainHeight,image->h-image->mainHeight)){
                clear(api);return false;
            }
            raster=image;
            return true;
        }
    };
    std::vector<RowTexture> parts;
    std::vector<Timing> priorTiming;
    std::vector<int> moveFrom;
    uint64_t moveStarted{},moveUntil{};
    std::optional<int> presentedLanguage;
    uint64_t presentedAt{};

    bool hasTexture()const{return id||!parts.empty();}
    void stopMotion(){priorTiming.clear();moveFrom.clear();}
    void forgetPresentation(){stopMotion();presentedLanguage.reset();}
    int topAt(size_t i,uint64_t now)const{
        if(i>=moveFrom.size()||now>=moveUntil)return seats[i].top;
        if(now<=moveStarted)return moveFrom[i];
        float t=float(now-moveStarted)/float(moveUntil-moveStarted);
        t=t*t*(3-2*t);
        return int(std::lround(std::lerp(float(moveFrom[i]),float(seats[i].top),t)));
    }
    static bool rasterizeReveal(Bitmap& bitmap,std::wstring_view text,std::span<const Line::RevealRun> runs,
                                float px,int limit,int justify,const TypefaceBinding& type,Image& dest,HudStats* stats){
        struct Piece { Image image; int x,y,row; float opacity,sweep,feather; };
        std::vector<Piece> pieces;
        std::vector<int> rowWidths(1);
        const int margin=int(std::ceil(px*.4f))+rasterPadding(type.outline,type)+12;
        const int pitch=int(std::ceil(px*1.65f));
        const int sourceLimit=std::min(limit,8192);
        int row=0;
        size_t start=0;
        for(const auto& run:runs){
            if(run.end<=start||run.end>text.size())return false;
            const auto segment=text.substr(start,run.end-start);
            start=run.end;
            const auto first=segment.find_first_not_of(L" \t\r\n");
            const auto last=segment.find_last_not_of(L" \t\r\n");
            const bool blank=first==segment.npos;
            const auto word=blank?std::wstring{}:std::wstring(segment.substr(first,last-first+1));
            Image nominal;
            if(!blank&&!bitmap.render(word,px,sourceLimit,0,nominal.w,nominal.h,nominal.data,0,0xffffff,type,stats))
                return false;
            const int body=blank?0:std::max(1,nominal.w-2*rasterPadding(type.outline,type));
            const int space=std::max(1,int(px*.28f));
            int before=int(blank?segment.size():first)*space;
            const int after=blank?0:int(segment.size()-last-1)*space;
            const bool lineBreak=segment.find(L'\n')!=segment.npos;
            if((rowWidths[row]&&rowWidths[row]+before+body>sourceLimit)||lineBreak){
                if((row+2)*pitch+2*margin>1024)return false;
                ++row;
                rowWidths.push_back(0);
                before=0;
            }
            if(!blank){
                auto font=type;
                font.customInkRgb=int(run.style.colorRgb);
                font.weight=std::clamp(type.weight+int(run.style.weightOffset),100,999);
                font.glowStrength=int(run.style.glowStrength*100.f);
                font.glowRadius=std::max(type.glowRadius,int(run.style.blurPx*2.f));
                font.glowRgb=font.customInkRgb;
                Image part;
                if(!bitmap.render(word,px*run.style.scale,sourceLimit,0,part.w,part.h,part.data,0,0xffffff,font,stats))
                    return false;
                const int x=rowWidths[row]+before+(body-part.w)/2;
                const int y=(pitch-part.h)/2-int(std::round(run.style.liftPx*px/96.f));
                pieces.push_back({std::move(part),x,row*pitch+y,row,run.style.opacity,run.sweep,run.style.sweepFeather});
            }
            rowWidths[row]+=before+body+after;
        }
        if(start!=text.size())return false;
        const int width=*std::ranges::max_element(rowWidths);
        dest.w=width+2*margin;
        dest.h=dest.mainHeight=int(rowWidths.size())*pitch+2*margin;
        if(dest.h>1024||size_t(dest.w)*dest.h>1024*1024)return false;
        dest.data.resize(size_t(dest.w)*dest.h*4);
        for(const auto& piece:pieces){
            const int left=margin+piece.x+(width-rowWidths[piece.row])*justify/2;
            for(int y=0;y<piece.image.h;++y){
                const int destY=margin+piece.y+y;
                if(destY<0||destY>=dest.h)continue;
                for(int x=0;x<piece.image.w;++x){
                    const int destX=left+x;
                    if(destX<0||destX>=dest.w)continue;
                    const auto* src=&piece.image.data[(size_t(y)*piece.image.w+x)*4];
                    if(!src[3])continue;
                    auto* dst=&dest.data[(size_t(destY)*dest.w+destX)*4];
                    const float edge=std::max(.01f,piece.feather);
                    const float amount=piece.sweep<=0.f||piece.sweep>=1.f?1.f:
                        std::lerp(.65f,1.f,std::clamp((piece.sweep-float(x)/piece.image.w)/edge+.5f,0.f,1.f));
                    const auto alpha=unsigned(std::lround(src[3]*piece.opacity*amount));
                    const uint32_t behind=uint32_t(dst[0])<<16|uint32_t(dst[1])<<8|dst[2];
                    const unsigned oldAlpha=dst[3];
                    std::copy_n(src,3,dst);
                    dst[3]=uint8_t(alpha);
                    compositeBehind(dst,oldAlpha,behind);
                }
            }
        }
        return true;
    }
    static RasterResult rasterize(Bitmap& bitmap,const Line& line,float size,int limit,int justify,
                                  const TypefaceBinding& type,HudStats* stats){
        std::array<Image,5> bands;
        std::array<int,5> gaps{};
        int count=0;
        auto band=[&](const std::wstring& text,float px,size_t prefix,uint32_t rgb,
                      const std::optional<Anchor::SubStyle>& style,int opacity,
                      std::span<const Line::RevealRun> runs={}){
            auto& dest=bands[count++];
            std::optional<TypefaceBinding> font;
            int width=limit;
            if(style){
                px=Line::nextSize(px,style->scale);
                font=type;
                font->weight=style->weight;font->ink=style->ink;font->outline=style->outline;
                font->customInkRgb=style->customInkRgb;
                width-=2*std::max(0,padding(font->outline)-padding(type.outline));
                opacity=style->opacity;
            }
            const auto& useFont=font?*font:type;
            if((runs.empty()||!rasterizeReveal(bitmap,text,runs,px,width,justify,useFont,dest,stats))&&
               !bitmap.render(text,px,width,justify,dest.w,dest.h,dest.data,prefix,rgb,useFont,stats))
                return !bitmap.tooWide&&dest.h>1024;
            // The fill and outline already share a straight-alpha pixel.
            if(opacity!=100)for(size_t i=3;i<dest.data.size();i+=4)
                dest.data[i]=uint8_t((dest.data[i]*opacity+50)/100);
            if(line.softBlurTenths&&!dest.data.empty())soften(dest,line.softBlurTenths*.1f);
            return true;
        };
        auto body=[&](const std::wstring& text,float px,size_t prefix,uint32_t rgb,
                      size_t originalAt,const std::optional<Anchor::SubStyle>& firstStyle,bool bakeOpacity,
                      std::span<const Line::RevealRun> runs={}){
            if(line.originalStyle&&originalAt&&originalAt<text.size()){
                if(originalAt>1&&!band(text.substr(0,originalAt-1),px,prefix,rgb,firstStyle,line.opacity,runs))
                    return false;
                if(originalAt>1)gaps[count]=line.paragraphGap;
                return firstStyle?band(text.substr(originalAt),px,0,0xffffff,{},line.opacity):
                    band(text.substr(originalAt),px,0,0xffffff,line.originalStyle,100);
            }
            return band(text,px,prefix,rgb,firstStyle,bakeOpacity?line.opacity:100,runs);
        };
        const bool hasTitle=bool(line.titleStyle);
        if(hasTitle){
            if(!band(line.text.substr(0,line.prefix),size,0,0xffffff,line.titleStyle,100))
                return {{},bitmap.tooWide};
            const size_t start=line.prefix+1;
            if(!body(line.text.substr(start),size,0,0xffffff,
                     line.originalAt>start?line.originalAt-start:0,line.mainStyle,true,line.revealRuns))return {{},bitmap.tooWide};
        }else if(!body(line.text,size,line.prefix,line.rgb,line.originalAt,line.mainStyle,false,line.revealRuns))
            return {{},bitmap.tooWide};
        const int mainCount=count;
        if(!line.next.empty()&&!body(line.next,Line::nextSize(size,line.nextScale),0,0xffffff,
                                   line.nextOriginalAt,line.nextMainStyle,false))
            return {{},bitmap.tooWide};
        auto image=std::make_shared<Image>();
        auto& fresh=*image;
        if(count==1){
            fresh=std::move(bands.front());
            fresh.mainHeight=fresh.h;
            if(line.radialOpacity&&!fresh.data.empty())
                compositeBackdrop(fresh,line.radialOpacity,line.textAlpha(),line.background);
            return {std::move(image)};
        }
        for(int i=0;i<count;i++){
            fresh.w=std::max(fresh.w,bands[i].w);
            fresh.h+=bands[i].h+gaps[i];
            if(i<mainCount)fresh.mainHeight+=bands[i].h+gaps[i];
        }
        if(fresh.h<=1024){
            fresh.data.resize(size_t(fresh.w)*fresh.h*4);
            int top=0;
            for(int i=0;i<count;i++){
                const auto& part=bands[i];
                top+=gaps[i];
                int left=(fresh.w-part.w)*justify/2;
                const bool accessory=(hasTitle&&i==0)||i>=mainCount;
                if(line.bands==Line::Bands::All||accessory==(line.bands==Line::Bands::Accessories)){
                    for(int y=0;y<part.h;y++)
                        std::copy_n(part.data.data()+size_t(y)*part.w*4,part.w*4,
                                    fresh.data.data()+(size_t(top+y)*fresh.w+left)*4);
                }
                top+=part.h;
            }
            if(line.radialOpacity)compositeBackdrop(fresh,line.radialOpacity,line.textAlpha(),line.background);
        }
        return {std::move(image)};
    }
    static void soften(Image& image,float radius){
        const int reach=std::min(8,int(std::ceil(radius)));
        if(!reach)return;
        auto source=image.data;
        const auto pass=[&](int dx,int dy){
            for(int y=0;y<image.h;++y)for(int x=0;x<image.w;++x){
                float r=0,g=0,b=0,alpha=0,total=0;
                for(int offset=-reach;offset<=reach;++offset){
                    const float weight=std::max(0.f,radius+1.f-std::abs(float(offset)));
                    const int sx=x+offset*dx,sy=y+offset*dy;
                    total+=weight;
                    if(sx<0||sx>=image.w||sy<0||sy>=image.h)continue;
                    const auto* p=&source[(size_t(sy)*image.w+sx)*4];
                    const float a=weight*p[3];
                    r+=p[0]*a;g+=p[1]*a;b+=p[2]*a;alpha+=a;
                }
                auto* dest=&image.data[(size_t(y)*image.w+x)*4];
                if(alpha>0){dest[0]=uint8_t(r/alpha);dest[1]=uint8_t(g/alpha);dest[2]=uint8_t(b/alpha);}
                dest[3]=uint8_t(alpha/total);
            }
        };
        pass(1,0);
        source=image.data;
        pass(0,1);
    }
    static void compositeBackdrop(Image& image,int opacity,float textAlpha,const BackgroundStyle& style={}){
        const int pad=style.padding;
        const int contentHeight=image.mainHeight?image.mainHeight:image.h;
        const int w=image.w+2*pad,h=contentHeight+2*pad;
        const int radius=std::min({style.radius,w/2,h/2});
        const int backgroundAlpha=(opacity*255+50)/100;
        std::array<int,256> foregroundAlpha{};
        for(size_t i=0;i<foregroundAlpha.size();++i)
            foregroundAlpha[i]=int(std::lround(float(i)*textAlpha));
        const int totalHeight=image.h+2*pad;
        std::vector<uint8_t> rgba(size_t(w)*totalHeight*4);
        for(int y=0;y<h;++y){
            const int dy=std::max({0,radius-y-1,y-h+radius});
            const auto* glyphRow=y>=pad&&y<h-pad?image.data.data()+size_t(y-pad)*image.w*4:nullptr;
            auto* pixel=rgba.data()+size_t(y)*w*4;
            for(int x=0;x<w;++x,pixel+=4){
                const int dx=std::max({0,radius-x-1,x-w+radius});
                int background=radius==0||dx*dx+dy*dy<radius*radius?backgroundAlpha:0;
                if(style.radial){
                    const float nx=(2.f*x+1-w)/w,ny=(2.f*y+1-h)/h;
                    const float edge=std::clamp(1.f-nx*nx-ny*ny,0.f,1.f);
                    background=int(std::lround(backgroundAlpha*edge*edge));
                }
                const auto* glyph=glyphRow&&x>=pad&&x<w-pad?glyphRow+(x-pad)*4:nullptr;
                const int foreground=glyph?foregroundAlpha[glyph[3]]:0;
                if(foreground)std::copy_n(glyph,3,pixel);
                pixel[3]=uint8_t(foreground);
                compositeBehind(pixel,background,uint32_t(style.rgb));
            }
        }
        for(int y=contentHeight;y<image.h;++y)
            std::copy_n(image.data.data()+size_t(y)*image.w*4,image.w*4,
                        rgba.data()+(size_t(y+2*pad)*w+pad)*4);
        image.w=w;image.h=totalHeight;image.mainHeight=h;
        image.data=std::move(rgba);
    }

    static void drawBackdrop(const vise_draw_api_v1& hud,Box box,const BackgroundStyle& style,
                             float alpha,float scale=1.f){
        if(!hud.draw_rect||alpha<=0.f)return;
        const auto rgb=uint32_t(style.rgb);
        hud.draw_rect(hud.ctx,box.x,box.y,box.w,box.h,
                      ((rgb>>16)&255)/255.f,((rgb>>8)&255)/255.f,(rgb&255)/255.f,
                      alpha,style.radius*scale);
    }

    static RasterResult rasterizeWarp(Bitmap& bitmap,const Line& line,float size,int limit,int justify,
                                      const TypefaceBinding& type,WarpStyle style,HudStats* stats){
        if(line.text.size()>maxRasterText)return {.tooWide=true};
        // Preserve full-width sentence sources while capping premultiplied
        // texels at 8 MiB per slot, including the transparent border.
        constexpr size_t maxTexels=1024*1024;
        const int pad=style.glow+(style.backdrop?style.background.padding:0)+1;
        for(;size>=24.f;size*=.5f){
            auto result=rasterize(bitmap,line,size,limit,justify,type,stats);
            if(result.tooWide)continue;
            auto& image=result.image;
            if(!image)return {};
            if(image->data.empty()||size_t(image->w+2*pad)*(image->h+2*pad)>maxTexels)continue;
            if(style.glow){
                const int w=image->w+2*style.glow,h=image->h+2*style.glow;
                std::vector<uint8_t> padded(size_t(w)*h*4);
                for(int y=0;y<image->h;++y)
                    std::copy_n(image->data.data()+size_t(y)*image->w*4,image->w*4,
                                padded.data()+(size_t(y+style.glow)*w+style.glow)*4);
                addRasterGlow(padded,w,h,style.glow);
                image->w=w;image->h=h;image->mainHeight=h;image->data=std::move(padded);
            }
            if(style.backdrop)compositeBackdrop(*image,line.bands==Line::Bands::Accessories?0:style.backdrop,
                                                line.mainAlpha(),style.background);
            auto source=std::make_shared<lyrics3d::WarpSource>();
            source->prepare(image->data,image->w,image->h);
            return {.warp=std::move(source)};
        }
        return {.tooWide=true};
    }

    // Only retain active rows of the last successful upload. A new NPC or
    // a layout drag can reuse unchanged glyphs without rerasterizing them.
    std::vector<std::shared_ptr<Image>> rasters;
    float rasterSize{};
    TypefaceBinding rendered{Typeface{}};
    std::vector<Seat> seats;
    std::unique_ptr<Bitmap> bitmap;
    CanvasPacking packing;
    void invalidateFont(){
        bitmap.reset();
        rendered.resources.reset();
        rasters.clear();
        for(auto& part:parts)part.raster.reset();
        rasterSize=0;
    }
    void clearTexture(const CanvasApi& api){
        Texture::clear(api);
        for(auto& part:parts)part.clear(api);
        parts.clear();cached.clear();rasters.clear();
    }
    void clear(const CanvasApi& api){
        clearTexture(api);
        invalidateFont();
        packing={};
        forgetPresentation();
    }
    bool upload(const CanvasApi& api,const std::vector<Line>& lines,float px,int limit,int justify,int cy,int vh,int cx,int vw,
                const TypefaceBinding& type=Typeface{},bool separate=false,bool compact=false,bool* exactLayoutFailed=nullptr,
                HudStats* stats=nullptr,RasterSource* source=nullptr,bool* waiting=nullptr,
                std::vector<size_t>* readyRows=nullptr){
        std::vector<std::shared_ptr<Image>> images(lines.size());
        std::vector<Seat> next;
        int w=0,h=0;
        int room=std::min(vh,1024);
        float size=px;
        for(;;){
            next.clear();w=h=0;
            if(readyRows)readyRows->clear();
            bool tooWide=false,pending=false,failed=false;
            for(size_t i=0;i<lines.size();++i){
                const auto& line=lines[i];
                images[i].reset();
                if(size==rasterSize&&type.sameRaster(rendered)&&wrap==limit&&align==justify){
                    auto match=std::find_if(cached.begin(),cached.end(),[&](const Line& old){
                        return line.samePixels(old);
                    });
                    if(match!=cached.end())images[i]=rasters[match-cached.begin()];
                }
                const bool local=bool(images[i]);
                if(!images[i]){
                    std::optional<RasterResult> result;
                    if(source)result=source->get(line,size,limit,justify,type);
                    else {
                        if(!bitmap)bitmap=std::make_unique<Bitmap>();
                        result=rasterize(*bitmap,line,size,limit,justify,type,stats);
                    }
                    if(!result)pending=true;
                    else if(result->tooWide){if(!failed)tooWide=true;}
                    else if(!result->image){if(!tooWide)failed=true;}
                    else images[i]=std::move(result->image);
                }
                if(stats){
                    if(local||(source&&images[i]))++stats->cacheHits;
                    else ++stats->cacheMisses;
                }
                if(!source&&(tooWide||failed))break;
                if(!images[i])continue;
                const auto& im=*images[i];
                h+=im.h;
                if(im.h>room)continue;
                if(readyRows)readyRows->push_back(i);
                next.push_back({line.token,-1,im.h,std::clamp(cx-im.w*justify/2,0,vw-im.w),im.w});
            }
            if(pending){if(waiting)*waiting=true;return false;}
            if(failed)return false;
            if(!tooWide&&h<=room)break;
            if(exactLayoutFailed){
                *exactLayoutFailed=true;
                return false;
            }
            // Preserve the usual 12px floor if possible. In a very narrow
            // column fit all rows together instead of dropping the lane.
            if(size<=.25f)return false;
            float fit=tooWide?size/2:size*std::sqrt(float(room)/h);
            // Below 12px the existing 4x coverage mask supports quarter-pixel steps.
            float step=size>12?1.f:.25f;
            size=std::clamp(std::floor(fit/step)*step,size>12?12.f:step,size-step);
        }
        bool retain=cy==center&&screen==vh&&px==pixels&&wrap==limit&&align==justify;
        if(!arrange(next,retain?seats:std::vector<Seat>{},cy,vh))return false;
        if(compact&&retain&&size==rasterSize){
            // The retained seats supply visual order. Pack the survivors
            // together without letting one continuing sentence cross another.
            std::vector<Seat*> ordered;
            for(auto& seat:next)ordered.push_back(&seat);
            std::sort(ordered.begin(),ordered.end(),[](auto a,auto b){return a->top<b->top;});
            int top=std::clamp(cy-h/2,0,vh-h);
            for(auto seat:ordered){seat->top=top;top+=seat->height;}
        }
        int top=vh,bottom=0,leftmost=vw,rightmost=0;
        for(auto& seat:next){
            top=std::min(top,seat.top);bottom=std::max(bottom,seat.top+seat.height);
            leftmost=std::min(leftmost,seat.left);rightmost=std::max(rightmost,seat.left+seat.width);
        }
        h=bottom-top;w=rightmost-leftmost;
        if(separate){
            Texture::clear(api);
            parts.resize(std::max(parts.size(),images.size()));
            // Keep the GPU copy when a row stays, including after reordering.
            for(size_t i=0;i<images.size();++i){
                auto match=std::find_if(parts.begin()+i,parts.end(),[&](const RowTexture& part){
                    return part.raster==images[i];
                });
                if(match!=parts.end())std::swap(parts[i],*match);
            }
            for(size_t i=0;i<images.size();++i)
                if(!parts[i].upload(api,images[i],packing,stats)){clearTexture(api);return false;}
            for(size_t i=images.size();i<parts.size();++i)parts[i].clear(api);
            parts.resize(images.size());
        }else{
            for(auto& part:parts)part.clear(api);
            parts.clear();
            HudStageTimer timer{stats?&stats->uploadUs:nullptr};
            auto [cw,ch]=capacity(w,h);
            packing.prepare(cw,ch);
            for(size_t i=0;i<images.size();++i){
                const auto& im=*images[i];
                packing.copy(im.data.data(),next[i].left-leftmost,next[i].top-top,im.w,im.h);
            }
            if(!Texture::upload(api,packing,cw,ch)){clearTexture(api);return false;}
        }
        cached=lines;rasters=std::move(images);rasterSize=size;seats=std::move(next);center=cy;screen=vh;anchorX=cx;viewport=vw;
        width=w;height=h;pixels=px;wrap=limit;align=justify;rendered=type;
        return true;
    }
    bool paintOverhead(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,
                       const Line& line,OverheadMotion& motion,uint32_t distanceCm,
                       std::vector<Box>& occupied,float motionAlpha=1,uint64_t now=0,float rdt=0,
                       HudStats* stats=nullptr,RasterSource* source=nullptr){
        const int vw=int(hud.viewport_width),vh=int(hud.viewport_height);
        const int px=std::clamp(int(std::round(vh*a.overheadScale/4000.f)),12,108);
        const int limit=a.textLimit(float(vw)),justify=VISE_TEXT_ALIGN_CENTER;
        bool waiting=false;
        auto refresh=[&]{return upload(api,{line},float(px),limit,justify,vh/2,vh,vw/2,vw,a.type,
                                       false,false,nullptr,stats,source,&waiting);};
        if(!id||!rasterSize||!rendered.sameRaster(a.type)||px!=pixels||limit!=wrap||screen!=vh||viewport!=vw||
           !line.samePixels(cached.front())){
            if(!refresh()){if(!waiting)clear(api);return false;}
        }
        const int pad=a.backdrop&&!a.background.radial?a.background.padding:0;
        const int maxDistanceM=std::clamp(a.overheadDistance,5,40);
        const float effDistanceCm=motion.smoothDistanceCm>0.f?motion.smoothDistanceCm:float(distanceCm);
        const float shrinkEnd=float(a.overheadShrinkEnd?a.overheadShrinkEnd:maxDistanceM);
        const float t=a.overheadShrinkEnd||shrinkEnd>a.overheadShrinkStart?
            rangeProgress(effDistanceCm,a.overheadShrinkStart*100.f,shrinkEnd*100.f):0.f;
        const float distScale=std::lerp(1.f,.65f,t);
        const float distancePct=effDistanceCm/maxDistanceM;
        const float alpha=motionAlpha*std::lerp(1.f,.45f,
            rangeProgress(distancePct,float(a.overheadFadeStart),float(a.overheadFadeEnd)));
        const auto [x,y]=motion.predict(now,false);
        const float w=(width+2*pad)*distScale,h=(height+2*pad)*distScale;
        const OverheadPlacement placement{float(vw),float(vh),occupied,float(a.overlapGap+2)};
        if(!placement.fits(w,h))return false;
        auto ideal=placement.constrained({x-w/2,y-h-placement.gap,w,h});
        if(motion.settled()&&distScale==1.f){
            ideal.x=std::round(ideal.x);ideal.y=std::round(ideal.y);
            ideal=placement.constrained(ideal);
        }
        const auto box=trackOverheadBox(placement,ideal,motion,rdt);
        if(!box)return false;
        if(a.backdrop&&!a.background.radial)
            drawBackdrop(hud,*box,a.background,a.backdrop*.01f*alpha,distScale);
        auto draw=[&]{
            return Texture::draw(api,width,box->x+pad*distScale,box->y+pad*distScale,line.mainAlpha()*alpha,
                                 distScale,distScale);
        };
        if(!draw()){
            clear(api);
            if(!refresh()||!draw()){clear(api);return false;}
        }
        occupied.push_back(*box);
        return true;
    }
    bool paintOverhead(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,
                       const Line& line,const OverheadMotion& motion,uint32_t distanceCm,
                       std::vector<Box>& occupied,float motionAlpha=1,uint64_t now=0){
        auto state=motion;
        return paintOverhead(api,hud,a,line,state,distanceCm,occupied,motionAlpha,now);
    }
    bool keepsSeatPositions(const std::vector<Line>& lines)const{
        // Matching rasters and anchors already fix seat sizes and left edges.
        // Check whether the new tokens would keep the same tops under the seat locks.
        auto next=seats;
        for(size_t i=0;i<lines.size();++i){
            next[i].token=lines[i].token;
            next[i].top=-1;
        }
        return arrange(next,seats,center,screen)&&
            std::equal(next.begin(),next.end(),seats.begin(),[](const Seat& a,const Seat& b){return a.top==b.top;});
    }
    bool paint(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,
               const std::wstring& text,bool selected,Box& box){
        Line line{1,text};line.opacity=a.opacity;
        return paint(api,hud,a,std::vector<Line>{std::move(line)},selected,box);
    }
    bool paint(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,
               const std::vector<Line>& lines,bool selected,Box& box,const std::vector<Box>* occupied=nullptr,
               const std::vector<Timing>& timing={},uint64_t now=0,HudStats* stats=nullptr,
               RasterSource* source=nullptr,bool* waiting=nullptr,std::vector<uint64_t>* shown=nullptr){
        if(lines.empty())return false;
        const float vw=hud.viewport_width,vh=hud.viewport_height;
        int cy=int(std::round(vh*a.y/100.f)),cx=a.anchorX(vw);
        // Rasterize at the physical pixel size. A fractional shift alone can
        // soften every stroke when a canvas is sampled with linear filtering.
        int px=std::clamp(int(std::round(vh*a.scale/4000.f)),12,108);
        int limit=a.textLimit(vw);
        bool continuing=occupied&&center==cy&&anchorX==cx&&screen==int(vh)&&viewport==int(vw)&&
            std::any_of(lines.begin(),lines.end(),[&](auto& line){
                return std::any_of(cached.begin(),cached.end(),[&](auto& old){return line.token==old.token;});
            });
        const bool multiple=lines.size()>1;
        const bool separate=(multiple&&!timing.empty())||std::any_of(lines.begin(),lines.end(),[&](const Line& line){
            return !line.next.empty()||line.mainAlpha()!=lines.front().mainAlpha();
        });
        bool needsUpload=!hasTexture()||!rasterSize||!rendered.sameRaster(a.type)||px!=pixels||limit!=wrap||align!=a.align||
            screen!=int(vh)||viewport!=int(vw)||(multiple&&(center!=cy||anchorX!=cx));
        const bool seatGeometryChanged=needsUpload||center!=cy||anchorX!=cx;
        needsUpload|=separate!=!parts.empty();
        const bool sameTokens=lines.size()==cached.size()&&std::equal(lines.begin(),lines.end(),cached.begin(),
            [](const Line& line,const Line& old){return line.token==old.token;});
        auto oldPosition=[&](uint64_t token){
            return std::find_if(seats.begin(),seats.end(),[&](const Seat& seat){return seat.token==token;});
        };
        // Only a naturally expired predecessor may release a seat lock.
        bool compact=!timing.empty()&&!seatGeometryChanged&&priorTiming.size()==seats.size()&&
            timing.size()<seats.size();
        if(compact){
            int lastTop=-1;
            for(const auto& time:timing){
                const auto old=oldPosition(time.token);
                if(old==seats.end()){compact=false;break;}
                lastTop=std::max(lastTop,old->top);
            }
            bool predecessor=false;
            for(size_t i=0;compact&&i<priorTiming.size();++i){
                const auto& old=priorTiming[i];
                if(std::any_of(timing.begin(),timing.end(),[&](const Timing& time){return time.token==old.token;}))
                    continue;
                if(old.until>now){compact=false;break;}
                predecessor|=seats[i].top<lastTop;
            }
            compact&=predecessor;
        }
        std::vector<int> from;
        if(compact)for(const auto& time:timing)
            from.push_back(topAt(oldPosition(time.token)-seats.begin(),now));
        const auto priorRasterSize=rasterSize;
        bool pending=false,holding=false;
        std::vector<size_t> readyRows;
        auto refresh=[&]{
            return upload(api,lines,float(px),limit,a.align,cy,int(vh),cx,int(vw),a.type,separate,compact,
                          nullptr,stats,source,&pending,source&&multiple&&shown?&readyRows:nullptr);
        };
        if(!needsUpload&&lines!=cached){
            needsUpload=!std::equal(lines.begin(),lines.end(),cached.begin(),cached.end(),
                [](const Line& line,const Line& old){return line.samePixels(old);})||
                (multiple&&!keepsSeatPositions(lines));
            if(!needsUpload){
                cached=lines;
                for(size_t i=0;i<lines.size();++i)seats[i].token=lines[i].token;
            }
        }
        if(needsUpload){
            if(!refresh()){
                if(!pending){
                    if(!refresh()&&!pending)return false;
                }
                if(pending){
                    if(waiting)*waiting=true;
                    if(!readyRows.empty()&&readyRows.size()<lines.size()){
                        std::vector<Line> ready;
                        std::vector<Timing> readyTiming;
                        for(auto i:readyRows){
                            ready.push_back(lines[i]);
                            if(!timing.empty())readyTiming.push_back(timing[i]);
                        }
                        if(!paint(api,hud,a,ready,selected,box,occupied,readyTiming,now,stats,source))return false;
                        for(const auto& line:ready)shown->push_back(line.token);
                        return true;
                    }
                    // A language change must not bring back the previous language.
                    const bool restyling=!rendered.sameRaster(a.type)||std::ranges::any_of(lines,[&](const Line& line){
                        return std::ranges::any_of(cached,[&](const Line& old){
                            return old.token==line.token&&old.text==line.text&&old.next==line.next&&!old.samePixels(line);
                        });
                    });
                    if(restyling||presentedLanguage!=a.language||!hasTexture()||viewport!=int(vw)||screen!=int(vh))return false;
                    holding=true;
                }
            }
        }
        if(!holding){
            if(compact&&rasterSize==priorRasterSize&&a.motion.moveMs){
                moveFrom=std::move(from);moveStarted=now;moveUntil=now+a.motion.moveMs;
                for(const auto& time:timing)moveUntil=std::min(moveUntil,time.until);
            }else if(timing.empty()||!sameTokens||seatGeometryChanged||needsUpload||now>=moveUntil){
                moveFrom.clear();
            }
            priorTiming=timing;
            if(lines.size()==1&&(center!=cy||anchorX!=cx)){
                anchorX=cx;seats.front().left=std::clamp(cx-width*a.align/2,0,int(vw)-width);
                center=cy;seats.front().top=std::clamp(cy-height/2,0,int(vh)-height);
            }
        }
        int left=int(vw),top=int(vh),bottom=0;
        for(size_t i=0;i<seats.size();++i){
            const int y=topAt(i,now);
            left=std::min(left,seats[i].left);top=std::min(top,y);
            bottom=std::max(bottom,y+seats[i].height);
        }
        box={float(left),float(top),float(width),float(bottom-top)};
        shift=occupied?avoidOverlap(box,int(vh),*occupied,continuing||holding?shift:0,a.overlapGap):0;
        box.y+=shift;
        auto [x,y,w,h]=box;
        const auto& drawnLines=holding?cached:lines;
        const auto& drawnTiming=holding?priorTiming:timing;
        const auto motionAlpha=[&](size_t i){
            return drawnTiming.empty()?1.f:drawnTiming[i].alpha(holding?presentedAt:now);
        };
        if(hud.draw_rect&&a.backdrop&&!a.background.radial)for(size_t i=0;i<seats.size();++i){
            const auto& seat=seats[i];
            const int pad=a.background.padding;
            const int x0=std::max(0,seat.left-pad),x1=std::min(int(vw),seat.left+seat.width+pad);
            const int y=topAt(i,now)+shift;
            const int y0=std::max(0,y-pad),y1=std::min(int(vh),y+seat.height+pad);
            drawBackdrop(hud,{float(x0),float(y0),float(x1-x0),float(y1-y0)},
                         a.background,a.backdrop*.01f*motionAlpha(i));
        }
        // Anchor the content, not the transparent padding. Retry a lost
        // canvas once in this frame without resubmitting the subtitle.
        auto draw=[&]{
            if(parts.empty())return Texture::draw(api,width,x,y,drawnLines.front().mainAlpha()*motionAlpha(0));
            for(size_t i=0;i<parts.size();++i){
                const auto& part=parts[i];
                const auto& seat=seats[i];
                const float rowY=float(topAt(i,now)+shift),alpha=motionAlpha(i);
                if(!part.main.draw(api,seat.width,float(seat.left),rowY,drawnLines[i].mainAlpha()*alpha))return false;
                if(part.next.id&&!part.next.draw(api,seat.width,float(seat.left),rowY+part.raster->mainHeight,
                                                 drawnLines[i].nextAlpha()*alpha))return false;
            }
            return true;
        };
        if(!draw()){
            clearTexture(api);
            if(holding||!refresh()||!draw()){
                if(pending&&waiting)*waiting=true;
                clear(api);return false;
            }
        }
        if(selected){
            if(a.widthBP){
                box.w=float(a.manualWidth(vw));
                box.x=std::clamp(float(cx)-std::round(box.w*a.align*.5f),0.f,vw-box.w);
            }
            if(hud.draw_rect_outline)hud.draw_rect_outline(hud.ctx,box.x,y,box.w,h,1,1,1,1,2,2);
        }
        if(!holding){
            presentedLanguage=a.language;presentedAt=now;
            if(shown)for(const auto& line:lines)shown->push_back(line.token);
        }
        return true;
    }
};
}
