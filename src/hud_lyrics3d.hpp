#pragma once

#include "hud_layer.hpp"
#include "hud_lyrics3d_yu7.hpp"
#include "lyrics3d_state.hpp"

namespace caption {

inline constexpr size_t lyrics3dItemLimit=32;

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
    // Word blocks can animate their tint and opacity independently of the source.
    std::array<float,3> tint{1.f,1.f,1.f};
    float glowRadius{};
    bool wordBlock{};
};

struct Lyrics3DMetrics {
    struct Source {
        uint64_t token{};
        int width{},height{};
        bool drawn{};
    };
    int vw{},vh{};
    std::array<Source,lyrics3dItemLimit> sources{};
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

    Lyrics3DMetrics paint(const CanvasApi& host,std::span<const Lyrics3DItem> items,const Anchor& style,
                          int vw,int vh,uint64_t now,HudStats* stats=nullptr,
                          const lyrics3d::CameraBasis* camera=nullptr,
                          Lyrics3DDrawStages* stages=nullptr,Layer::RasterSource* rasters=nullptr,
                          lyrics3d::RenderBudget budget={}){
        BudgetedCanvas canvas{host,budget};
        const auto api=canvas.api();
        const auto recordBudget=[&]{
            if(!stats)return;
            stats->warpPixels3D+=budget.warpPixels;
            stats->uploadBytes3D+=budget.uploadBytes;
            stats->cacheHits3D+=budget.cacheHits;
            stats->degradations3D+=budget.degradations;
            stats->drawCalls3D+=budget.drawCalls;
        };
        items=items.first(std::min(items.size(),slots_.size()));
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
            recordBudget();
            return metrics;
        }
        Lyrics3DMetrics metrics{vw,vh};
        for(auto& slot:slots_){
            if(slot.token&&std::ranges::none_of(items,[&](const auto& item){return item.token==slot.token;}))
                slot.retire(api);
        }
        size_t count=0,remainingWords=std::ranges::count(items,true,&Lyrics3DItem::wordBlock);
        const auto paintItem=[&](size_t i){
            const auto& item=items[i];
            const size_t sharing=item.wordBlock?remainingWords--:1;
            if(!item.token||!item.line)return;
            if(item.line->text.size()>Layer::maxRasterText){
                if(stages)++stages->failures;
                return;
            }
            auto slot=std::ranges::find(slots_,item.token,&Slot::token);
            if(slot==slots_.end())slot=std::ranges::find(slots_,uint64_t{},&Slot::token);
            if(slot==slots_.end())return;
            slot->token=item.token;
            if(!prepare(*slot,item,style,stats,rasters)){
                if(stages&&slot->rasterFailed)++stages->failures;
                return;
            }
            slot->smooth(item,vh,vw,now);
            const bool attempt=slot->smoothedQuad.valid&&item.alpha>0.005f;
            const auto result=attempt?draw(api,*slot,item,vw,vh,stats,budget,sharing):DrawResult::Skipped;
            if(stages){
                const auto bit=1u<<i;
                stages->prepared|=bit;
                if(slot->smoothedQuad.valid)stages->quad|=bit;
                if(result==DrawResult::Drawn)stages->drawn|=bit;
                if(result==DrawResult::Failed)++stages->failures;
            }
            metrics.sources[count++]={slot->token,slot->source->width,slot->source->height,result==DrawResult::Drawn};
        };
        // Complete lines have first use of the budget. Decorative word blocks
        // share what remains, including when a line's projection is cached.
        for(bool words:{false,true})
            for(size_t i=0;i<items.size();++i)if(items[i].wordBlock==words)paintItem(i);
        recordBudget();
        return metrics;
    }

private:
    enum class DrawResult { Skipped, Failed, Drawn };

    struct Slot {
        uint64_t token{},sourceVersion{};
        std::shared_ptr<const Line> input;
        Line styled;
        TypefaceBinding type{Typeface{}};
        Anchor::SubStyle originalStyle{};
        int align{},language{},wrap{};
        Layer::WarpStyle warpStyle{};
        bool rasterFailed{},textureCurrent{};
        std::shared_ptr<const lyrics3d::WarpSource> source;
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
            source.reset();
            rasterFailed=textureCurrent=false;
            warpStyle={};
            warp={};
            packing={};
            type=TypefaceBinding{Typeface{}};
            originalStyle={};
        }
    };

    bool prepare(Slot& slot,const Lyrics3DItem& item,const Anchor& a,HudStats* stats,
                 Layer::RasterSource* rasters){
        constexpr float size=96.f;
        const auto& style=a.lyrics3dStyle;
        const int wrap=style.wrapLimit;
        const auto& input=item.line;
        const Layer::WarpStyle warpStyle{style.backdrop,glowRadiusBucket(item.glowRadius),style.background};
        auto type=style.type;
        type.supersample=1;
        std::optional<Anchor::SubStyle> titleStyle;
        if(input->hasTitle()){
            const int rgb=a.titleStyle.customInkRgb;
            titleStyle=Anchor::SubStyle{100,style.opacity,type.weight,type.ink,type.outline,
                rgb<0?type.customInkRgb:rgb};
        }
        const bool sameTitle=slot.styled.titleStyle==titleStyle;
        const bool sameStyle=sameTitle&&slot.align==style.align&&slot.wrap==wrap&&slot.styled.paragraphGap==style.paragraphGap&&
            slot.warpStyle==warpStyle&&slot.type.sameRaster(type)&&
            slot.originalStyle==style.originalStyle&&
            slot.language==style.language&&slot.styled.opacity==style.opacity;
        if(!sameStyle||slot.input!=input){
            Line line{.text=input->text,.prefix=input->prefix,.rgb=input->rgb,.next=input->next,
                      .opacity=style.opacity,.nextScale=a.nextScale,.nextOpacity=a.nextOpacity,
                      .originalAt=input->originalAt,.nextOriginalAt=input->nextOriginalAt,
                      .music=input->music,.firstOriginal=input->firstOriginal,.nextFirstOriginal=input->nextFirstOriginal};
            line.applyTrackStyles(style.originalStyle,!input->music&&style.language==Original);
            line.titleStyle=titleStyle;
            line.paragraphGap=style.paragraphGap;
            if(slot.align!=style.align||slot.wrap!=wrap||slot.warpStyle!=warpStyle||!slot.type.sameRaster(type)||
               (warpStyle.backdrop&&slot.styled.opacity!=line.opacity)||!slot.styled.samePixels(line)){
                slot.source.reset();
                slot.rasterFailed=false;
            }
            slot.input=input;
            slot.styled=std::move(line);
            slot.type=std::move(type);
            slot.originalStyle=style.originalStyle;
            slot.align=style.align;
            slot.wrap=wrap;
            slot.language=style.language;
            slot.warpStyle=warpStyle;
        }
        if(slot.source){
            if(stats)++stats->cacheHits3D;
            return true;
        }
        if(slot.rasterFailed)return false;
        if(stats&&!rasters)++stats->cacheMisses;
        const auto result=rasters?rasters->getWarp(slot.styled,size,wrap,slot.align,slot.type,slot.warpStyle):
            std::optional{Layer::rasterizeWarp(bitmap_,slot.styled,size,wrap,slot.align,slot.type,slot.warpStyle,stats)};
        if(!result)return false;
        slot.source=result->warp;
        slot.rasterFailed=result->tooWide;
        if(slot.source){
            if(rasters&&stats)++stats->cacheHits3D;
            ++slot.sourceVersion;
            slot.textureCurrent=false;
        }
        return bool(slot.source);
    }

    DrawResult draw(const CanvasApi& api,Slot& slot,const Lyrics3DItem& item,int vw,int vh,HudStats* stats,
                    lyrics3d::RenderBudget& budget,size_t sharing){
        if(!budget.canDraw()){
            ++budget.degradations;
            return DrawResult::Skipped;
        }
        const auto warped=[&]{
            HudStageTimer timer{stats?&stats->warpUs:nullptr};
            return slot.warp.warp(*slot.source,slot.sourceVersion,slot.smoothedQuad,
                                  vw,vh,slot.packing.padded,1024,128,64,&budget,!slot.textureCurrent,sharing);
        }();
        if(warped.empty)return warped.budgetLimited?DrawResult::Skipped:DrawResult::Failed;
        const int cw=warped.canvasW,ch=warped.canvasH;
        if(!warped.reused||!slot.textureCurrent){
            HudStageTimer timer{stats?&stats->uploadUs:nullptr};
            slot.textureCurrent=slot.texture.upload(api,slot.packing,cw,ch);
            if(!slot.textureCurrent)return DrawResult::Failed;
        }
        const float alpha=item.alpha*(slot.warpStyle.backdrop?1.f:slot.styled.mainAlpha());
        if(slot.texture.draw(api,cw,warped.drawX,warped.drawY,alpha,
                             warped.drawW/float(warped.texW),warped.drawH/float(warped.texH),item.tint))
            return DrawResult::Drawn;
        slot.texture.clear(api);
        slot.textureCurrent=false;
        return DrawResult::Failed;
    }

    Bitmap bitmap_;
    std::array<Slot,lyrics3dItemLimit> slots_{};
    yu7::Renderer yu7_;
    int lastVisualStyle_{-1};
};

}
