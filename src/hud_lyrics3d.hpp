#pragma once

#include "hud_layer.hpp"
#include "hud_lyrics3d_yu7.hpp"
#include "lyrics3d_state.hpp"
#include "lyrics3d_warp.hpp"

namespace caption {

struct Lyrics3DItem {
    uint64_t token{};
    std::shared_ptr<const Line> line;
    lyrics3d::ScreenQuad quad{};
    float alpha{};
    uint64_t observedMs{};
    float ageSec{};
    float durationSec{};
    bool fading{};
    float fadeAgeSec{};
    lyrics3d::Vec3 worldPos{};
    lyrics3d::Vec3 planeRight{1,0,0},planeUp{0,0,1},planeNormal{0,-1,0};
    bool hasBasis{};
    uint32_t windingRevision{};
    uint64_t cameraEpoch{};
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

struct Lyrics3DDrawStages {
    // Masks are indexed by the published frame's item order.
    unsigned prepared{},quad{},drawn{},failures{};
};

class Lyrics3DRenderer {
public:
    int activeYu7RandomPalette() const { return yu7_.activeRandomPaletteIndex(); }

    void clear(const CanvasApi& api){
        for(auto& slot:slots_)slot.retire(api);
        yu7_.clear(api);
        lastVisualStyle_=-1;
    }

    Lyrics3DMetrics paint(const CanvasApi& api,std::span<const Lyrics3DItem> items,const Anchor& style,
                          int vw,int vh,uint64_t now,HudStats* stats=nullptr,
                          const lyrics3d::CameraBasis* camera=nullptr,
                          Lyrics3DDrawStages* stages=nullptr){
        const int visualStyle=lyrics3d::supportedVisualStyle(style.lyrics3d.visualStyle);
        if(lastVisualStyle_>=0&&lastVisualStyle_!=visualStyle){
            if(visualStyle==lyrics3d::StyleYU7Skyscreen){
                for(auto& slot:slots_)slot.retire(api);
            }else{
                yu7_.clear(api);
            }
        }
        lastVisualStyle_=visualStyle;
        if(visualStyle==lyrics3d::StyleYU7Skyscreen){
            auto metrics=yu7_.paint<std::span<const Lyrics3DItem>,Lyrics3DMetrics>(
                api,items,style,camera?*camera:lyrics3d::CameraBasis{},camera!=nullptr,vw,vh,now,stats);
            if(stages){
                // The screen-space panorama reports its held center lyric, without a world quad.
                const auto& center=metrics.sources[0];
                stages->prepared=center.token!=0;
                stages->drawn=center.drawn;
            }
            return metrics;
        }
        Lyrics3DMetrics metrics{vw,vh};
        for(auto& slot:slots_){
            if(slot.token&&std::ranges::none_of(items,[&](const auto& item){return item.token==slot.token;}))
                slot.retire(api);
        }
        size_t count=0;
        for(size_t i=0;i<items.size();++i){
            const auto& item=items[i];
            if(!item.token||!item.line||count==slots_.size())continue;
            auto slot=std::ranges::find(slots_,item.token,&Slot::token);
            if(slot==slots_.end())slot=std::ranges::find(slots_,uint64_t{},&Slot::token);
            if(slot==slots_.end())break;
            slot->token=item.token;
            if(!prepare(*slot,item.line,style,stats)){
                if(stages)++stages->failures;
                continue;
            }
            slot->smooth(item,vh,vw,now);
            const bool attempt=slot->smoothedQuad.valid&&item.alpha>0.005f;
            const bool drawn=attempt&&draw(api,*slot,item,vw,vh,stats);
            if(stages){
                const auto bit=1u<<i;
                stages->prepared|=bit;
                if(slot->smoothedQuad.valid)stages->quad|=bit;
                if(drawn)stages->drawn|=bit;
                if(attempt&&!drawn)++stages->failures;
            }
            metrics.sources[count++]={slot->token,slot->source.width,slot->source.height,drawn};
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
        bool hasRaster{};
        lyrics3d::WarpSource source;
        lyrics3d::WarpCache warp;
        Texture texture;
        CanvasPacking packing;
        lyrics3d::ScreenQuad rawSample{},anchorQuad{},smoothedQuad{};
        std::array<lyrics3d::Point2,4> targetVel{},velQuad{};
        uint64_t sampleMs{},lastFrameMs{};
        uint32_t windingRevision{};
        uint64_t lastCameraEpoch{};
        float avgSampleDt{.016f};

        void smooth(const Lyrics3DItem& item,int vh,int vw,uint64_t now){
            using lyrics3d::ScreenQuad;
            constexpr std::array corners{&ScreenQuad::tl,&ScreenQuad::tr,&ScreenQuad::br,&ScreenQuad::bl};
            const auto& quad=item.quad;
            const bool cut=lastCameraEpoch!=item.cameraEpoch;
            if(!quad.valid){
                if(cut){
                    rawSample=anchorQuad=smoothedQuad={};
                    targetVel=velQuad={};
                    sampleMs=lastFrameMs=0;
                    lastCameraEpoch=item.cameraEpoch;
                }
                smoothedQuad.valid=false;
                return;
            }
            const auto observed=item.observedMs;
            bool snap=cut||!smoothedQuad.valid||!sampleMs||observed<sampleMs||
                now<lastFrameMs||now-lastFrameMs>250||windingRevision!=item.windingRevision;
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
                windingRevision=item.windingRevision;
                lastCameraEpoch=item.cameraEpoch;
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
            windingRevision=0;
            lastCameraEpoch=0;
            avgSampleDt=.016f;
            input.reset();
            styled={};
            source={};
            hasRaster=false;
            type=TypefaceBinding{Typeface{}};
            originalStyle={};
        }
    };

    static void compositeBackdrop(Layer::Image& image,int opacity,float textAlpha){
        constexpr int radius=5,pad=3;
        constexpr std::array<unsigned,3> color{5,8,13};
        const int w=image.w+2*pad,h=image.h+2*pad;
        const int backgroundAlpha=(opacity*255+50)/100;
        const std::array<uint8_t,4> backgroundPixel{
            uint8_t(color[0]),uint8_t(color[1]),uint8_t(color[2]),uint8_t(backgroundAlpha)};
        std::array<int,256> foregroundAlpha{};
        for(size_t i=0;i<foregroundAlpha.size();++i)
            foregroundAlpha[i]=int(std::lround(float(i)*textAlpha));
        std::vector<uint8_t> rgba(size_t(w)*h*4);
        for(int y=0;y<h;++y){
            const int dy=std::max({0,radius-y-1,y-h+radius});
            const auto* glyphRow=y>=pad&&y<h-pad?image.data.data()+size_t(y-pad)*image.w*4:nullptr;
            auto* pixel=rgba.data()+size_t(y)*w*4;
            for(int x=0;x<w;++x,pixel+=4){
                const int dx=std::max({0,radius-x-1,x-w+radius});
                const int background=dx*dx+dy*dy<radius*radius?backgroundAlpha:0;
                const auto* glyph=glyphRow&&x>=pad&&x<w-pad?glyphRow+(x-pad)*4:nullptr;
                const int foreground=glyph?foregroundAlpha[glyph[3]]:0;
                if(!foreground){
                    if(background)std::ranges::copy(backgroundPixel,pixel);
                    continue;
                }
                const int uncovered=background*(255-foreground);
                const int alpha=foreground*255+uncovered;
                for(size_t channel=0;channel<color.size();++channel)
                    pixel[channel]=uint8_t((glyph[channel]*foreground*255+color[channel]*uncovered+alpha/2)/alpha);
                pixel[3]=uint8_t((alpha+127)/255);
            }
        }
        image.w=w;image.h=h;
        image.data=std::move(rgba);
    }

    bool prepare(Slot& slot,const std::shared_ptr<const Line>& input,const Anchor& a,HudStats* stats){
        // Keep a high-resolution source independent of camera motion and quad scale.
        constexpr float size=96.f;
        constexpr int wrap=8192;
        const auto& style=a.lyrics3dStyle;
        std::optional<TypefaceBinding> singleSample;
        if(style.type.supersample!=1){
            singleSample=style.type;
            singleSample->supersample=1;
        }
        const auto& type=singleSample?*singleSample:style.type;
        const int opacity=style.opacity,backdrop=style.backdrop;
        const bool sameSourceStyle=slot.hasRaster&&slot.align==style.align&&slot.type.sameRaster(type)&&
            slot.originalStyle==style.originalStyle&&slot.backdrop==backdrop&&(!backdrop||slot.styled.opacity==opacity);
        if(sameSourceStyle&&slot.input==input&&slot.language==style.language&&slot.styled.opacity==opacity)
            return !slot.source.texels.empty();
        Line line=*input;
        line.next.clear();
        line.nextOriginalAt=0;
        line.opacity=opacity;
        line.prefix=0;
        line.mainStyle.reset();
        line.originalStyle.reset();
        line.titleStyle.reset();
        if(style.language==Original)line.mainStyle=style.originalStyle;
        else if(style.language==Dual&&line.originalAt)line.originalStyle=style.originalStyle;
        if(!sameSourceStyle||!slot.styled.samePixels(line)){
            if(stats)++stats->cacheMisses;
            auto image=Layer::rasterize(bitmap_,line,size,wrap,style.align,type,stats).image;
            if(backdrop&&image&&!image->data.empty())compositeBackdrop(*image,backdrop,line.mainAlpha());
            if(image)slot.source.prepare(image->data,image->w,image->h);
            else slot.source.prepare({},0,0);
            slot.hasRaster=bool(image);
            ++slot.sourceVersion;
        }
        slot.input=input;
        slot.styled=std::move(line);
        slot.type=type;
        slot.originalStyle=style.originalStyle;
        slot.align=style.align;
        slot.language=style.language;
        slot.backdrop=backdrop;
        return !slot.source.texels.empty();
    }

    bool draw(const CanvasApi& api,Slot& slot,const Lyrics3DItem& item,int vw,int vh,HudStats* stats){
        const auto warped=[&]{
            HudStageTimer timer{stats?&stats->warpUs:nullptr};
            return slot.warp.warp(slot.source,slot.sourceVersion,slot.smoothedQuad,
                                  vw,vh,slot.packing.padded,1024,128,64);
        }();
        if(warped.empty)return false;
        const int cw=warped.canvasW,ch=warped.canvasH;
        if(!warped.reused||!slot.texture.id){
            HudStageTimer timer{stats?&stats->uploadUs:nullptr};
            if(!slot.texture.upload(api,slot.packing,cw,ch))return false;
        }
        const float alpha=item.alpha*(slot.backdrop?1.f:slot.styled.mainAlpha());
        if(slot.texture.draw(api,cw,warped.drawX,warped.drawY,alpha,
                             warped.drawW/float(warped.texW),warped.drawH/float(warped.texH)))return true;
        slot.texture.clear(api);
        return false;
    }

    Bitmap bitmap_;
    std::array<Slot,lyrics3d::State::maxSlots> slots_{};
    yu7::Renderer yu7_;
    int lastVisualStyle_{-1};
};

}
