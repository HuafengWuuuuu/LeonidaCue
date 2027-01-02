#pragma once
#include "hud_layer.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace caption {
// Keep the title and both lyric groups in independent textures. During a
// transition only draw transforms change. Wrapped and bilingual lines move
// as a unit, and another track can never inherit the departing caption.
struct LyricGroup {
    Layer title,current,upcoming,departing;
    Texture radialBackdrop;
    CanvasPacking backdropPacking;
    int radialRgb=-1;
    Line previous;
    bool compactLayout{},partial{};
    Anchor style;
    Box last{},from{},priorLine{},priorNext{},lastLine{},lastNext{};
    float priorNextAlpha=1.f;
    int viewport{},screen{};
    uint64_t started{};
    static constexpr int duration=340;
    void stop(){started=0;previous={};compactLayout=partial=false;}
    void invalidateFont(){
        for(auto layer:{&title,&current,&upcoming,&departing})layer->invalidateFont();
        style.type.resources.reset();
        viewport=0;
    }
    void clear(const CanvasApi& api){
        for(auto layer:{&title,&current,&upcoming,&departing})layer->clear(api);
        radialBackdrop.clear(api);
        radialRgb=-1;
        style.type.resources.reset();
        stop();
    }
    static float ease(float t){
        t=std::clamp(t,0.f,1.f);
        return t*t*(3.f-2.f*t);
    }
    static Box blend(Box a,Box b,float t){
        return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.w+(b.w-a.w)*t,a.h+(b.h-a.h)*t};
    }
    static bool draw(const CanvasApi& api,const Layer& layer,Box rect,float opacity){
        if(opacity<=0||!rect.w||!rect.h)return true;
        if(!layer.id||!layer.width||!layer.height)return false;
        float sx=rect.w/layer.width,sy=rect.h/layer.height;
        return layer.Texture::draw(api,layer.width,rect.x,rect.y,opacity,sx,sy);
    }
    static float upcomingAlpha(const Line& line){
        return line.mainAlpha();
    }
    void drawBackground(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,Box box){
        if(!a.backdrop)return;
        const float pad=float(a.background.padding);
        box={box.x-pad,box.y-pad,box.w+2*pad,box.h+2*pad};
        const float opacity=a.backdrop*.01f;
        if(!a.background.radial){
            Layer::drawBackdrop(hud,box,a.background,opacity);
            return;
        }
        constexpr int tile=64;
        if(!radialBackdrop.id||radialRgb!=a.background.rgb){
            Layer::Image image{tile,tile,std::vector<uint8_t>(tile*tile*4)};
            Layer::compositeBackdrop(image,100,1.f,{a.background.rgb,0,0,true});
            backdropPacking.prepare(tile,tile);
            backdropPacking.copy(image.data.data(),0,0,tile,tile);
            if(!radialBackdrop.upload(api,backdropPacking,tile,tile))return;
            radialRgb=a.background.rgb;
        }
        if(!radialBackdrop.draw(api,tile,box.x,box.y,opacity,box.w/tile,box.h/tile))
            radialBackdrop.clear(api);
    }
    bool paint(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,const Line& line,
               bool selected,Box& box,const std::vector<Box>* busy,uint64_t now,HudStats* stats=nullptr,
               Layer::RasterSource* source=nullptr,bool* waiting=nullptr){
        int vw=int(hud.viewport_width),vh=int(hud.viewport_height);
        int cx=a.anchorX(float(vw)),cy=int(std::round(vh*a.y/100.f));
        int px=std::clamp(int(std::round(vh*a.scale/4000.f)),12,108);
        int limit=a.textLimit(float(vw));
        if(style.type.family!=a.type.family||style.type.fallback!=a.type.fallback)invalidateFont();
        bool same=a==style&&a.type.sameRaster(style.type)&&viewport==vw&&screen==vh;
        // A measured overflow can reuse the compact layout. A failed device
        // operation leaves the next frame free to try the rolling layout again.
        if(compactLayout&&same&&previous.samePixels(line))return false;
        auto fail=[&](bool layoutFailure){
            clear(api);
            if(layoutFailure){
                compactLayout=true;
                previous=line;style=a;viewport=vw;screen=vh;
            }
            return false;
        };
        bool showTitle=title.id!=0,showNext=upcoming.id!=0;
        const bool changed=!same||previous!=line;
        if(changed||partial){
            const bool named=line.hasTitle();
            const size_t start=named?line.prefix+1:0;
            Line body{0,line.text.substr(start)};
            if(body.text.empty())return false;
            body.opacity=a.opacity;
            body.paragraphGap=line.paragraphGap;
            body.mainStyle=line.mainStyle;
            body.originalAt=line.originalAt>start?line.originalAt-start:0;
            if(body.originalAt)body.originalStyle=line.originalStyle;
            Line name{0,named?line.text.substr(0,line.prefix):std::wstring{}};
            name.mainStyle=a.titleStyle;
            Line next{0,line.next};
            next.opacity=a.opacity;
            next.paragraphGap=line.paragraphGap;
            next.mainStyle=line.nextMainStyle;
            next.originalAt=line.nextOriginalAt;
            if(next.originalAt)next.originalStyle=line.originalStyle;
            bool advance=!compactLayout&&same&&busy&&lastNext.w>0&&previous.token&&line.token!=previous.token&&
                line.track==previous.track&&line.station==previous.station&&line.cue==previous.cue+1&&
                previous.next==body.text&&previous.nextOriginalAt==body.originalAt&&
                line.prefix==previous.prefix&&previous.text.compare(0,line.prefix,name.text)==0;
            const float nextSize=Line::nextSize(float(px),a.nextScale);
            auto reusable=[&](const Layer& layer,const Line& item,float size){
                return layer.id&&layer.rasterSize==size&&layer.cached.size()==1&&layer.cached[0].samePixels(item)&&
                    layer.wrap==limit&&layer.align==a.align&&layer.screen==vh&&layer.viewport==vw&&
                    layer.rendered.sameRaster(a.type);
            };
            auto ready=[&](const Layer& layer,const Line& item,float size){
                if(!source||item.text.empty()||reusable(layer,item,size)||
                   source->get(item,size,limit,a.align,a.type))return true;
                if(stats)++stats->cacheMisses;
                return false;
            };
            const bool currentReady=ready(advance?departing:current,body,float(px));
            const bool titleReady=ready(title,name,float(px));
            const bool nextReady=ready(upcoming,next,nextSize);
            const bool restyling=!same&&previous.token==line.token&&previous.text==line.text&&
                previous.next==line.next&&style.language==a.language&&viewport==vw&&screen==vh;
            if(!currentReady||(restyling&&(!titleReady||!nextReady))){
                if(waiting)*waiting=true;
                // Continue the committed animation without moving any textures into the new cue.
                if(compactLayout||!same||previous.text.empty()||!current.id)return false;
            }else{
                compactLayout=false;
                if(changed)started=advance?now:0;
                if(advance){
                    std::swap(current,departing);
                    priorLine=lastLine;priorNext=lastNext;from=last;
                    priorNextAlpha=upcomingAlpha(upcoming.cached.front());
                }
                bool layoutFailure=false;
                auto prepare=[&](Layer& layer,const Line& item,float size){
                    if(item.text.empty()){if(layer.id)layer.clear(api);return true;}
                    if(reusable(layer,item,size)){layer.cached.front()=item;return true;}
                    return layer.upload(api,{item},size,limit,a.align,cy,vh,cx,vw,a.type,
                                        false,false,&layoutFailure,stats,source,waiting);
                };
                if((titleReady&&!prepare(title,name,float(px)))||
                   !prepare(current,body,float(px))||
                   (nextReady&&!prepare(upcoming,next,nextSize)))return fail(layoutFailure);
                if(changed&&!titleReady)title.clear(api);
                if(changed&&!nextReady)upcoming.clear(api);
                partial=!titleReady||!nextReady;
                showTitle=titleReady&&title.id;
                showNext=nextReady&&upcoming.id;
                previous=line;style=a;viewport=vw;screen=vh;
            }
        }
        if(!busy||now<started||now-started>=duration)started=0;
        const float t=started?float(now-started)/duration:1.f;
        const float move=ease(t);
        int gap=std::max(2,px/7);
        int header=showTitle?title.height+gap:0;
        int next=showNext?upcoming.height+gap:0;
        int width=std::max({showTitle?title.width:0,current.width,showNext?upcoming.width:0});
        int height=header+current.height+next;
        // The compact painter fits exceptionally tall, narrow columns.
        if(height>vh||width>vw)return fail(true);
        int left=std::clamp(cx-width*a.align/2,0,vw-width);
        int top=std::clamp(cy-height/2,0,vh-height);
        Box target{float(left),float(top),float(width),float(height)};
        box=started?blend(from,target,move):target;
        if(busy)box.y+=avoidOverlap(box,vh,*busy,0,a.overlapGap);
        auto place=[&](const Layer& layer,int dy){
            return Box{std::round(box.x+(box.w-layer.width)*a.align*.5f),box.y+dy,
                       float(layer.width),float(layer.height)};
        };
        drawBackground(api,hud,a,box);
        const float alpha=current.cached.front().mainAlpha(),dim=style.nextOpacity*.01f;
        if(showTitle&&!draw(api,title,place(title,0),title.cached.front().mainAlpha()))return fail(false);
        auto active=place(current,header);
        auto below=showNext?place(upcoming,header+current.height+gap):Box{};
        if(started){
            // Fade the outgoing line before it touches the stationary title.
            float out=ease(t/.53f);
            auto old=priorLine;old.y-=out*gap;
            if(!draw(api,departing,old,departing.cached.front().mainAlpha()*(1-out)))return fail(false);
            auto rising=blend(priorNext,active,move);
            if(!draw(api,current,rising,std::lerp(priorNextAlpha*dim,alpha,move)))return fail(false);
        }else if(!draw(api,current,active,alpha))return fail(false);
        if(showNext){
            float enter=ease((t-.38f)/.62f);
            auto pos=below;
            pos.y+=std::min(px*.32f*(1-enter),std::max(0.f,vh-pos.y-pos.h));
            if(!draw(api,upcoming,pos,upcomingAlpha(upcoming.cached.front())*dim*enter))return fail(false);
        }
        lastLine=active;lastNext=below;last=box;
        if(selected){
            if(a.widthBP){
                box.w=float(a.manualWidth(float(vw)));
                box.x=std::clamp(float(cx)-std::round(box.w*a.align*.5f),0.f,vw-box.w);
            }
            if(hud.draw_rect_outline)hud.draw_rect_outline(hud.ctx,box.x,box.y,box.w,box.h,1,1,1,1,2,2);
        }
        return true;
    }
};
}
