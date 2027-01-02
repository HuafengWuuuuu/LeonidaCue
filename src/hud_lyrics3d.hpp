#pragma once

#include "hud_layer.hpp"
#include "lyrics3d_state.hpp"
#include "lyrics3d_warp.hpp"

namespace caption {

struct Lyrics3DItem {
    uint64_t token{};
    std::shared_ptr<const Line> line;
    lyrics3d::ScreenQuad quad{};
    float alpha{};
    uint64_t observedMs{};
};

struct Lyrics3DMetrics {
    struct Source {
        uint64_t token{};
        int width{},height{};
        bool drawn{};
    };
    int vw{},vh{};
    std::array<Source,lyrics3d::State::maxSlots> sources{};
};

class Lyrics3DRenderer {
public:
    void clear(const CanvasApi& api){
        for(auto& slot:slots_)slot.retire(api);
    }

    Lyrics3DMetrics paint(const CanvasApi& api,std::span<const Lyrics3DItem> items,const Anchor& style,
                          int vw,int vh,uint64_t now,HudStats* stats=nullptr){
        Lyrics3DMetrics metrics{vw,vh};
        for(auto& slot:slots_){
            if(slot.token&&std::ranges::none_of(items,[&](const auto& item){return item.token==slot.token;}))
                slot.retire(api);
        }
        size_t count=0;
        for(const auto& item:items){
            if(!item.token||!item.line||count==slots_.size())continue;
            auto slot=std::ranges::find(slots_,item.token,&Slot::token);
            if(slot==slots_.end())slot=std::ranges::find(slots_,uint64_t{},&Slot::token);
            if(slot==slots_.end())break;
            slot->token=item.token;
            if(!prepare(*slot,item.line,style,stats))continue;
            slot->smooth(item,vh,vw,now);
            const bool drawn=slot->smoothedQuad.valid&&item.alpha>0.005f&&draw(api,*slot,item,vw,vh,stats);
            metrics.sources[count++]={slot->token,slot->image->w,slot->image->h,drawn};
        }
        return metrics;
    }

private:
    struct Slot {
        uint64_t token{},sourceVersion{};
        std::shared_ptr<const Line> input;
        Line styled;
        TypefaceBinding type{Typeface{}};
        Anchor::SubStyle originalStyle{};
        int align{},language{},backdrop{};
        std::shared_ptr<Layer::Image> image;
        lyrics3d::WarpCache warp;
        Texture texture;
        std::vector<uint8_t> pixels;
        lyrics3d::ScreenQuad rawSample{},anchorQuad{},smoothedQuad{};
        std::array<lyrics3d::Point2,4> targetVel{},velQuad{};
        uint64_t sampleMs{},lastFrameMs{};
        float avgSampleDt{.016f};

        void smooth(const Lyrics3DItem& item,int vh,int vw,uint64_t now){
            using lyrics3d::ScreenQuad;
            constexpr std::array corners{&ScreenQuad::tl,&ScreenQuad::tr,&ScreenQuad::br,&ScreenQuad::bl};
            const auto& quad=item.quad;
            if(!quad.valid){
                smoothedQuad.valid=false;
                return;
            }
            const auto observed=item.observedMs;
            bool snap=!smoothedQuad.valid||!sampleMs||observed<sampleMs||
                now<lastFrameMs||now-lastFrameMs>250;
            if(snap||observed>sampleMs){
                float maxMotionSquared=0.f;
                for(auto corner:corners){
                    const auto& next=quad.*corner;
                    if(!std::isfinite(next.x)||!std::isfinite(next.y)){
                        smoothedQuad.valid=false;
                        return;
                    }
                    const auto& last=rawSample.*corner;
                    const float dx=next.x-last.x,dy=next.y-last.y;
                    maxMotionSquared=std::max(maxMotionSquared,dx*dx+dy*dy);
                }
                snap=snap||observed-sampleMs>250||maxMotionSquared>160.f*160.f;
                if(snap){
                    smoothedQuad=anchorQuad=quad;
                    velQuad=targetVel={};
                    avgSampleDt=.016f;
                }else{
                    const float sampleDt=std::clamp(float(observed-sampleMs)*.001f,.002f,.1f);
                    avgSampleDt=std::lerp(avgSampleDt,sampleDt,.2f);
                    const float dead=std::max(1.2f,2.f*(float(vh)/1440.f));
                    const float cap=std::hypot(float(vw),float(vh))*1.5f;
                    const float va=-std::expm1(-sampleDt/.055f);
                    for(size_t i=0;i<corners.size();++i){
                        const auto& next=quad.*corners[i];
                        auto& anchor=anchorQuad.*corners[i];
                        const float ex=next.x-anchor.x,ey=next.y-anchor.y,ed=std::hypot(ex,ey);
                        const float pull=ed>dead?(ed-dead)/ed:0.f;
                        const lyrics3d::Point2 nextAnchor{anchor.x+ex*pull,anchor.y+ey*pull};
                        float rvx=(nextAnchor.x-anchor.x)/sampleDt,rvy=(nextAnchor.y-anchor.y)/sampleDt;
                        const float speed=std::hypot(rvx,rvy);
                        if(speed>cap){
                            rvx*=cap/speed;
                            rvy*=cap/speed;
                        }
                        auto& target=targetVel[i];
                        if(speed<15.f||rvx*target.x+rvy*target.y<0.f){
                            target.x*=.25f;
                            target.y*=.25f;
                        }
                        target.x+=(rvx-target.x)*va;
                        target.y+=(rvy-target.y)*va;
                        anchor=nextAnchor;
                    }
                }
                rawSample=quad;
                sampleMs=observed;
            }
            if(!snap&&now>lastFrameMs){
                // All corners use the same spring frequency to preserve the projected shape.
                float sp=0.f;
                for(const auto& target:targetVel)sp=std::max(sp,std::hypot(target.x,target.y));
                const float w=std::min(14.f+.045f*sp,42.f);
                const float maxLead=std::min({.024f,avgSampleDt*.45f,.9f/w});
                const float age=now>sampleMs?std::min(float(now-sampleMs)*.001f,maxLead):0.f;
                const float lead=age*std::clamp((sp-30.f)/100.f,0.f,1.f);
                const float renderDt=std::min(float(now-lastFrameMs)*.001f,.08f);
                const float e=std::exp(-w*renderDt);
                const auto integrate=[&](float anchor,float target,float& pos,float& vel){
                    const float goal=anchor+target*lead;
                    const float d=pos-goal,t=(vel+w*d)*renderDt;
                    const float next=goal+(d+t)*e;
                    vel=(vel-w*t)*e;
                    pos=std::clamp(next,std::min(pos,goal),std::max(pos,goal));
                    if(pos!=next)vel=0.f;
                };
                for(size_t i=0;i<corners.size();++i){
                    auto& point=smoothedQuad.*corners[i];
                    const auto& anchor=anchorQuad.*corners[i];
                    integrate(anchor.x,targetVel[i].x,point.x,velQuad[i].x);
                    integrate(anchor.y,targetVel[i].y,point.y,velQuad[i].y);
                }
            }
            lastFrameMs=now;
        }

        void retire(const CanvasApi& api){
            texture.clear(api);
            token=0;
            rawSample=anchorQuad=smoothedQuad={};
            targetVel=velQuad={};
            sampleMs=lastFrameMs=0;
            avgSampleDt=.016f;
            input.reset();
            styled={};
            image.reset();
            type=TypefaceBinding{Typeface{}};
            originalStyle={};
        }
    };

    static void compositeBackdrop(Layer::Image& image,int opacity,float textAlpha){
        constexpr int radius=5,pad=3;
        constexpr std::array<unsigned,3> color{5,8,13};
        const int w=image.w+2*pad,h=image.h+2*pad;
        std::vector<uint8_t> rgba(size_t(w)*h*4);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            const int dx=std::max({0,radius-x-1,x-w+radius});
            const int dy=std::max({0,radius-y-1,y-h+radius});
            const int background=dx*dx+dy*dy<radius*radius?(opacity*255+50)/100:0;
            const bool inside=x>=pad&&x<w-pad&&y>=pad&&y<h-pad;
            const auto* glyph=inside?image.data.data()+(size_t(y-pad)*image.w+x-pad)*4:nullptr;
            const int foreground=glyph?int(std::lround(glyph[3]*textAlpha)):0;
            const int uncovered=background*(255-foreground);
            const int alpha=foreground*255+uncovered;
            if(!alpha)continue;
            auto* pixel=rgba.data()+(size_t(y)*w+x)*4;
            for(size_t channel=0;channel<color.size();++channel){
                const unsigned text=glyph?glyph[channel]:0;
                pixel[channel]=uint8_t((text*foreground*255+color[channel]*uncovered+alpha/2)/alpha);
            }
            pixel[3]=uint8_t((alpha+127)/255);
        }
        image.w=w;image.h=h;
        image.data=std::move(rgba);
    }

    bool prepare(Slot& slot,const std::shared_ptr<const Line>& input,const Anchor& a,HudStats* stats){
        // Keep a high-resolution source independent of camera motion and quad scale.
        constexpr float size=96.f;
        constexpr int wrap=8192;
        const auto& style=a.lyrics3dStyle;
        const auto& selectedType=style.type;
        std::optional<TypefaceBinding> sampledType;
        if(selectedType.supersample!=a.type.supersample){
            sampledType=selectedType;
            sampledType->supersample=a.type.supersample;
        }
        const auto& type=sampledType?*sampledType:selectedType;
        const int opacity=style.opacity,backdrop=style.backdrop;
        const bool sameSourceStyle=slot.image&&slot.align==style.align&&slot.type.sameRaster(type)&&
            slot.originalStyle==style.originalStyle&&slot.backdrop==backdrop&&(!backdrop||slot.styled.opacity==opacity);
        if(sameSourceStyle&&slot.input==input&&slot.language==style.language&&slot.styled.opacity==opacity)
            return !slot.image->data.empty();
        Line line=*input;
        line.opacity=opacity;
        line.prefix=0;
        line.mainStyle.reset();
        line.originalStyle.reset();
        line.titleStyle.reset();
        if(style.language==Original)line.mainStyle=style.originalStyle;
        else if(style.language==Dual&&line.originalAt)line.originalStyle=style.originalStyle;
        if(!sameSourceStyle||!slot.styled.samePixels(line)){
            if(stats)++stats->cacheMisses;
            slot.image=Layer::rasterize(bitmap_,line,size,wrap,style.align,type,stats).image;
            if(backdrop&&slot.image&&!slot.image->data.empty())
                compositeBackdrop(*slot.image,backdrop,line.mainAlpha());
            ++slot.sourceVersion;
        }
        slot.input=input;
        slot.styled=std::move(line);
        slot.type=type;
        slot.originalStyle=style.originalStyle;
        slot.align=style.align;
        slot.language=style.language;
        slot.backdrop=backdrop;
        return slot.image&&!slot.image->data.empty();
    }

    bool draw(const CanvasApi& api,Slot& slot,const Lyrics3DItem& item,int vw,int vh,HudStats* stats){
        const auto& image=*slot.image;
        const auto warped=[&]{
            HudStageTimer timer{stats?&stats->warpUs:nullptr};
            return slot.warp.warp(image.data,image.w,image.h,slot.sourceVersion,slot.smoothedQuad,
                                  vw,vh,slot.pixels,1024);
        }();
        if(warped.empty)return false;
        const auto bucket=[&](int extent,int capacity,int step){
            if(!slot.texture.id||extent>capacity||(capacity>2*step&&extent<=capacity-2*step))
                return (extent+step-1)/step*step;
            return capacity;
        };
        const int cw=bucket(warped.texW,slot.texture.capacityW,128);
        const int ch=bucket(warped.texH,slot.texture.capacityH,64);
        if(!warped.reused||!slot.texture.id){
            HudStageTimer timer{stats?&stats->uploadUs:nullptr};
            packing_.prepare(cw,ch);
            packing_.copy(slot.pixels.data(),0,0,warped.texW,warped.texH);
            if(!slot.texture.upload(api,packing_,cw,ch))return false;
        }
        const float alpha=item.alpha*(slot.backdrop?1.f:slot.styled.mainAlpha());
        if(slot.texture.draw(api,cw,warped.drawX,warped.drawY,alpha,
                             warped.drawW/float(warped.texW),warped.drawH/float(warped.texH)))return true;
        slot.texture.clear(api);
        return false;
    }

    Bitmap bitmap_;
    CanvasPacking packing_;
    std::array<Slot,lyrics3d::State::maxSlots> slots_{};
};

}
