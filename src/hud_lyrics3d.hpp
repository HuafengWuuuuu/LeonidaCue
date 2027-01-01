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
            slot->smooth(item,now);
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
        int align{},language{},backdrop{};
        std::shared_ptr<Layer::Image> image;
        lyrics3d::WarpCache warp;
        Texture texture;
        std::vector<uint8_t> pixels;
        lyrics3d::ScreenQuad smoothedQuad{},sampleQuad{};
        std::array<lyrics3d::Point2,4> velQuad{};
        uint64_t sampleMs{},lastFrameMs{};
        float avgSampleDt{.016f};

        void smooth(const Lyrics3DItem& item,uint64_t now){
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
                    const auto& last=sampleQuad.*corner;
                    const float dx=next.x-last.x,dy=next.y-last.y;
                    maxMotionSquared=std::max(maxMotionSquared,dx*dx+dy*dy);
                }
                snap=snap||observed-sampleMs>250||maxMotionSquared>160.f*160.f;
                if(snap){
                    smoothedQuad=quad;
                    velQuad={};
                    avgSampleDt=.016f;
                }else{
                    const float sampleDt=std::clamp(float(observed-sampleMs)*.001f,.002f,.1f);
                    avgSampleDt=std::lerp(avgSampleDt,sampleDt,.2f);
                    for(size_t i=0;i<corners.size();++i){
                        const auto& next=quad.*corners[i];
                        const auto& last=sampleQuad.*corners[i];
                        auto& vel=velQuad[i];
                        vel.x=std::lerp(vel.x,(next.x-last.x)/sampleDt,.45f);
                        vel.y=std::lerp(vel.y,(next.y-last.y)/sampleDt,.45f);
                    }
                }
                sampleQuad=quad;
                sampleMs=observed;
            }
            if(!snap&&now>lastFrameMs){
                // Run between script samples too, with bounded lookahead when updates stall.
                const float age=float(now>=sampleMs?now-sampleMs:0)*.001f;
                const float extrapDt=std::min(age,std::min(.05f,avgSampleDt*1.5f));
                const float renderDt=float(now-lastFrameMs)*.001f;
                const float weight=-std::expm1(-renderDt/.016f);
                for(size_t i=0;i<corners.size();++i){
                    auto& point=smoothedQuad.*corners[i];
                    const auto& sample=sampleQuad.*corners[i];
                    point.x=std::lerp(point.x,sample.x+velQuad[i].x*extrapDt,weight);
                    point.y=std::lerp(point.y,sample.y+velQuad[i].y*extrapDt,weight);
                }
            }
            lastFrameMs=now;
        }

        void retire(const CanvasApi& api){
            texture.clear(api);
            token=0;
            smoothedQuad.valid=false;
            input.reset();
            styled={};
            image.reset();
            type=TypefaceBinding{Typeface{}};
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
            slot.backdrop==backdrop&&(!backdrop||slot.styled.opacity==opacity);
        if(sameSourceStyle&&slot.input==input&&slot.language==style.language&&slot.styled.opacity==opacity)
            return !slot.image->data.empty();
        Line line=*input;
        line.opacity=opacity;
        line.prefix=0;
        line.mainStyle.reset();
        line.originalStyle.reset();
        line.titleStyle.reset();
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
        if(!warped.reused||!slot.texture.id){
            HudStageTimer timer{stats?&stats->uploadUs:nullptr};
            // Both buffers are tightly packed. Restore the warp buffer's
            // identity before the next call so a cache hit can reuse it.
            packing_.padded.swap(slot.pixels);
            const bool uploaded=slot.texture.upload(api,packing_,warped.texW,warped.texH);
            packing_.padded.swap(slot.pixels);
            if(!uploaded)return false;
        }
        const float alpha=item.alpha*(slot.backdrop?1.f:slot.styled.mainAlpha());
        if(slot.texture.draw(api,warped.texW,warped.drawX,warped.drawY,alpha,
                             warped.drawW/float(warped.texW),warped.drawH/float(warped.texH)))return true;
        slot.texture.clear(api);
        return false;
    }

    Bitmap bitmap_;
    CanvasPacking packing_;
    std::array<Slot,lyrics3d::State::maxSlots> slots_{};
};

}
