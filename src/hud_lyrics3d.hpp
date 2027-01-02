#pragma once

#include "hud_layer.hpp"
#include "hud_lyrics3d_yu7.hpp"
#include "lyrics3d_state.hpp"
#include "lyrics3d_words.hpp"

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
    std::optional<lyrics3d::LineInstance> lockedPlane;
    std::optional<lyrics3d::PlacementRect> protection;
    std::optional<lyrics3d::WordBlock> block;
    float wordScale=1.f;
    bool reuseWordWarp{};
    uint64_t layerParent{};
};

inline lyrics3d::WordLayout lyrics3DRequestedLayout(const Anchor& style){
    using enum lyrics3d::WordLayout;
    if(style.lyrics3dStyle.wordPresentation==Lyrics3DWordPresentation::Spatial){
        if(style.lyrics3d.styleId==Lyrics3DStyleId::Luminous3D)return LuminousScatter;
        if(style.lyrics3d.styleId==Lyrics3DStyleId::Partita3D)return PartitaSteps;
    }
    return InLine;
}

inline size_t lyrics3DWordCapacity(const lyrics3d::RenderBudget& budget,size_t lines,int limit){
    // Reserve one 128 × 64 staging tile per layer. The warp can downsample
    // individual tiles further if a wide projection needs a larger surface.
    constexpr size_t tile=128*64;
    const auto draws=budget.maxDrawCalls-std::min(budget.maxDrawCalls,budget.drawCalls);
    const auto pixels=budget.maxWarpPixels-std::min(budget.maxWarpPixels,budget.warpPixels);
    const auto upload=budget.maxUploadBytes-std::min(budget.maxUploadBytes,budget.uploadBytes);
    const auto surfaces=std::min({draws,lyrics3dItemLimit,pixels/tile,upload/(4*tile)});
    return std::min(size_t(display_fields::lyrics3DMaxWordSlots.normalized(limit)),surfaces-std::min(lines,surfaces));
}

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
        resetWords();
        bottom_.clear();
        outgoingBottom_.clear();
    }

    Lyrics3DMetrics paint(const CanvasApi& host,std::span<const Lyrics3DItem> items,const Anchor& style,
                          int vw,int vh,uint64_t now,HudStats* stats=nullptr,
                          const lyrics3d::CameraBasis* camera=nullptr,
                          Lyrics3DDrawStages* stages=nullptr,Layer::RasterSource* rasters=nullptr,
                          lyrics3d::RenderBudget budget={},const vise_draw_api_v1* hud=nullptr){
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
            resetWords();
            bottom_.clear();
            outgoingBottom_.clear();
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
        std::array<Lyrics3DItem,lyrics3dItemLimit> prepared;
        const auto parents=items;
        if(camera&&std::ranges::any_of(items,&Lyrics3DItem::hasBasis)){
            const lyrics3d::PlacementProjection projection{*camera,float(vw),float(vh)};
            items=preparePresentation(items,prepared,style,projection,budget,now);
        }
        Lyrics3DMetrics metrics{vw,vh};
        for(auto& slot:slots_){
            if(slot.token&&std::ranges::none_of(items,[&](const auto& item){return item.token==slot.token;}))
                slot.retire(api);
        }
        size_t count=0,remainingLayers=items.size()-std::ranges::count(items,true,&Lyrics3DItem::reuseWordWarp);
        const bool hasPreparedWords=items.size()>parents.size();
        size_t remainingWords=std::ranges::count(items,true,&Lyrics3DItem::wordBlock);
        const auto paintItem=[&](size_t i){
            const auto& item=items[i];
            const size_t sharing=hasPreparedWords?(item.reuseWordWarp?1:remainingLayers--):
                item.wordBlock?remainingWords--:1;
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
            auto projected=item;
            if(item.block&&camera){
                constexpr float halfMetersPerPixel=.5f*.0125f*(54.f/96.f);
                const float scale=halfMetersPerPixel*item.wordScale*style.lyrics3dStyle.scale*.01f;
                const lyrics3d::PlacementProjection projection{*camera,float(vw),float(vh)};
                projected.quad=projection.quad(item.block->quad(slot->source->width*scale,slot->source->height*scale),
                                               style.lyrics3d.stayOnScreen);
                // Word accents update at HUD cadence even when the game pose repeats.
                projected.observedMs=now;
            }
            slot->smooth(projected,vh,vw,now);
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
            const auto parentToken=item.block?item.block->key.lineToken:item.layerParent;
            if(parentToken&&result==DrawResult::Drawn){
                const auto parentSource=std::ranges::find(metrics.sources,parentToken,&Lyrics3DMetrics::Source::token);
                if(parentSource!=metrics.sources.end())parentSource->drawn=true;
                if(stages){
                    const auto parent=std::ranges::find(parents,parentToken,&Lyrics3DItem::token);
                    if(parent!=parents.end())stages->drawn|=1u<<(parent-parents.begin());
                }
            }
        };
        // Complete lines have first use of the budget. Decorative word blocks
        // share what remains, including when a line's projection is cached.
        for(bool words:{false,true})
            for(size_t i=0;i<items.size();++i)if(items[i].wordBlock==words)paintItem(i);
        if(hud)paintTranslation(*hud,parents,style,now);
        recordBudget();
        return metrics;
    }

private:
    enum class DrawResult { Skipped, Failed, Drawn };

    struct WordPresentation {
        struct WordText {
            std::shared_ptr<const Line> line;
            lyrics::TextRange range;
        };
        lyrics3d::WordLine timed;
        std::optional<lyrics::LyricPlan> inlinePlan;
        lyrics3d::WordLayoutTransition transition;
        lyrics3d::WordLayout layout;
        lyrics::LyricRevealMode reveal;
        bool allowEstimate;
        std::vector<WordText> text;
        std::shared_ptr<const Line> inlineLine;
        std::shared_ptr<const Line> wordRevealInput,splitInput,bodyLayer,accessoryLayer;
        uint64_t bodyToken{},accessoryToken{};
        uint64_t cameraEpoch{},lastMs{},lastInlineMs{};

        WordPresentation(lyrics3d::WordLine line,lyrics3d::WordLayout layout,
                         const Anchor::Lyrics3DStyle& style,uint64_t epoch)
            :timed(std::move(line)),transition(layout),layout(layout),reveal(style.revealMode),
             allowEstimate(style.allowEstimatedFallback),cameraEpoch(epoch){}
    };

    void resetWords(){
        if(!words_.words().empty())words_.clear();
        for(auto& cue:cues_)cue.reset();
    }

    void paintTranslation(const vise_draw_api_v1& hud,std::span<const Lyrics3DItem> items,
                          const Anchor& style,uint64_t now){
        const auto current=std::ranges::find_if(items.rbegin(),items.rend(),[](const auto& item){
            return item.line&&!item.fading;
        });
        if(!lyrics::usesBottomTranslationOverlay(style.lyrics3d.styleId)){
            bottom_.clear();
            outgoingBottom_.clear();
        }else if(current==items.rend()){
            bottom_.fadeOut(now);
        }else{
            const auto song=std::pair{current->line->track,current->line->station};
            if(bottomSong_!=song){
                bottom_.clear();
                outgoingBottom_.clear();
            }
            bottomSong_=song;
            const auto old=bottom_.snapshot(now);
            if(old.visible()&&old.token!=current->token){
                outgoingBottom_=std::move(bottom_);
                outgoingBottom_.fadeOut(now);
                bottom_.clear();
            }
            bottom_.updateSelectedTranslation(current->line->bottomTranslation,current->token,now);
        }
        drawTranslation(hud,outgoingBottom_.snapshot(now));
        drawTranslation(hud,bottom_.snapshot(now));
    }

    static void drawTranslation(const vise_draw_api_v1& hud,const lyrics::BottomTranslationSnapshot& snapshot){
        if(!snapshot.suppressOrdinaryTranslation()||!snapshot.visible())return;
        const bool pixels=hud.size>=offsetof(vise_draw_api_v1,measure_text_px)+sizeof(void*)&&
                          hud.draw_text_px&&hud.measure_text_px;
        if(!pixels&&(!hud.draw_text||!hud.measure_text))return;
        const float center=hud.viewport_width*.5f;
        const float y=hud.viewport_height*.88f;
        const auto row=snapshot.rowVisual(0);
        const vise_str_view_t text{snapshot.text.data(),snapshot.text.size()};
        float size=pixels?std::clamp(hud.viewport_height*.027f,16.f,42.f):1.f;
        float w{},h{};
        const auto measure=[&]{
            if(pixels)hud.measure_text_px(hud.ctx,text,size,VISE_TEXT_WEIGHT_REGULAR,&w,&h);
            else hud.measure_text(hud.ctx,text,size,&w,&h);
        };
        measure();
        if(w>hud.viewport_width*.88f){
            size*=hud.viewport_width*.88f/w;
            measure();
        }
        if(row.softBackdrop&&w>0&&h>0)
            Layer::drawBackdrop(hud,{center-w*.5f-12.f,y-4.f,w+24.f,h+8.f},
                                {0x05080d,10,3},row.opacity*.38f);
        const float alpha=row.opacity*.92f;
        if(pixels)hud.draw_text_px(hud.ctx,center,y,text,size,VISE_TEXT_WEIGHT_REGULAR,1,1,1,alpha,
                                   VISE_TEXT_ALIGN_CENTER);
        else hud.draw_text(hud.ctx,center,y,text,size,1,1,1,alpha,VISE_TEXT_ALIGN_CENTER);
    }

    std::span<const Lyrics3DItem> preparePresentation(std::span<const Lyrics3DItem> items,
        std::span<Lyrics3DItem> output,const Anchor& style,const lyrics3d::PlacementProjection& projection,
        const lyrics3d::RenderBudget& budget,uint64_t now);

    struct Slot {
        uint64_t token{},sourceVersion{};
        std::shared_ptr<const Line> input;
        Line styled;
        TypefaceBinding type{Typeface{}};
        Anchor::SubStyle originalStyle{};
        int align{},language{},wrap{};
        Layer::WarpStyle warpStyle{};
        bool rasterFailed{},textureCurrent{},sourcePending{};
        lyrics3d::WarpOutput drawnWarp;
        int drawnVw{},drawnVh{};
        uint32_t drawnWinding{};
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
            rasterFailed=textureCurrent=sourcePending=false;
            drawnWarp={};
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
        if(item.wordBlock&&item.lockedPlane)type.customInkRgb=0xffffff;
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
        const bool finishPending=slot.sourcePending&&slot.input&&sameStyle&&!input->revealRuns.empty()&&
            slot.input->text==input->text&&slot.input->originalAt==input->originalAt&&slot.input->next==input->next&&
            slot.input->prefix==input->prefix&&slot.input->firstOriginal==input->firstOriginal&&
            slot.input->nextFirstOriginal==input->nextFirstOriginal&&slot.input->bands==input->bands;
        if((!sameStyle||slot.input!=input)&&!finishPending){
            Line line{.text=input->text,.prefix=input->prefix,.rgb=input->rgb,.next=input->next,
                      .opacity=style.opacity,.nextScale=a.nextScale,.nextOpacity=a.nextOpacity,
                      .originalAt=input->originalAt,.nextOriginalAt=input->nextOriginalAt,
                      .music=input->music,.firstOriginal=input->firstOriginal,.nextFirstOriginal=input->nextFirstOriginal,
                      .revealRuns=input->revealRuns,.bands=input->bands};
            line.applyTrackStyles(style.originalStyle,!input->music&&style.language==Original);
            if(item.wordBlock&&item.lockedPlane&&line.mainStyle)line.mainStyle->customInkRgb=0xffffff;
            line.titleStyle=titleStyle;
            line.paragraphGap=style.paragraphGap;
            if(slot.align!=style.align||slot.wrap!=wrap||slot.warpStyle!=warpStyle||!slot.type.sameRaster(type)||
               (warpStyle.backdrop&&slot.styled.opacity!=line.opacity)||!slot.styled.samePixels(line)){
                const bool keepSource=slot.input&&slot.styled.text==line.text&&slot.styled.originalAt==line.originalAt&&
                    slot.align==style.align&&slot.wrap==wrap&&slot.type.sameRaster(type)&&
                    (item.wordBlock||!line.revealRuns.empty());
                if(!keepSource)slot.source.reset();
                slot.sourcePending=true;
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
        if(slot.source&&!slot.sourcePending){
            if(stats)++stats->cacheHits3D;
            return true;
        }
        if(slot.rasterFailed)return bool(slot.source);
        if(stats&&!rasters)++stats->cacheMisses;
        const auto result=rasters?rasters->getWarp(slot.styled,size,wrap,slot.align,slot.type,slot.warpStyle):
            std::optional{Layer::rasterizeWarp(bitmap_,slot.styled,size,wrap,slot.align,slot.type,slot.warpStyle,stats)};
        if(!result)return bool(slot.source);
        if(result->warp)slot.source=result->warp;
        slot.sourcePending=false;
        slot.rasterFailed=result->tooWide;
        if(result->warp){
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
        const float alpha=item.alpha*(slot.warpStyle.backdrop?1.f:slot.styled.mainAlpha());
        const auto drawTile=[&](const lyrics3d::WarpOutput& tile){
            return slot.texture.draw(api,tile.canvasW,tile.drawX,tile.drawY,alpha,
                                     tile.drawW/float(tile.texW),tile.drawH/float(tile.texH),item.tint);
        };
        if(item.reuseWordWarp){
            if(slot.drawnWarp.empty||slot.drawnVw!=vw||slot.drawnVh!=vh||
               slot.drawnWinding!=item.windingRevision)return DrawResult::Skipped;
            if(drawTile(slot.drawnWarp))return DrawResult::Drawn;
            slot.drawnWarp={};
            slot.texture.clear(api);
            slot.textureCurrent=false;
            return DrawResult::Failed;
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
        if(drawTile(warped)){
            slot.drawnWarp=warped;
            slot.drawnVw=vw;slot.drawnVh=vh;
            slot.drawnWinding=item.windingRevision;
            return DrawResult::Drawn;
        }
        slot.drawnWarp={};
        slot.texture.clear(api);
        slot.textureCurrent=false;
        return DrawResult::Failed;
    }

    Bitmap bitmap_;
    std::array<Slot,lyrics3dItemLimit> slots_{};
    yu7::Renderer yu7_;
    int lastVisualStyle_{-1};
    std::array<std::optional<WordPresentation>,lyrics3d::State::maxSlots> cues_;
    lyrics3d::WordPool words_;
    lyrics::BottomTranslationOverlay bottom_,outgoingBottom_;
    std::pair<uint32_t,uint32_t> bottomSong_{};
    uint64_t generation_{},wordToken_{UINT64_MAX};
};

inline std::span<const Lyrics3DItem> Lyrics3DRenderer::preparePresentation(std::span<const Lyrics3DItem> items,
    std::span<Lyrics3DItem> output,const Anchor& style,const lyrics3d::PlacementProjection& projection,
    const lyrics3d::RenderBudget& budget,uint64_t now){
    using namespace lyrics3d;
    using namespace lyrics;
    const auto& settings=style.lyrics3dStyle;
    const auto requested=lyrics3DRequestedLayout(style);
    if(requested==WordLayout::InLine&&settings.revealMode==LyricRevealMode::Line){
        resetWords();
        return items;
    }
    const int maxSlots=display_fields::lyrics3DMaxWordSlots.normalized(settings.maxWordSlots);
    if(words_.limit()!=maxSlots){
        resetWords();
        words_.setLimit(maxSlots);
    }
    for(auto& state:cues_)if(state&&std::ranges::none_of(items,[&](const auto& item){
        return item.line&&item.token==state->timed.id().lineToken;
    })){
        words_.clearLine(state->timed.id().lineToken);
        state.reset();
    }
    std::ranges::copy(items,output.begin());
    size_t count=items.size();
    const auto draws=budget.maxDrawCalls-std::min(budget.maxDrawCalls,budget.drawCalls);
    size_t fadeSlots=draws-std::min(items.size(),draws);
    size_t wordSlots=maxSlots;
    const auto newToken=[&]{
        uint64_t token;
        do{token=wordToken_--;}
        while(!token||std::ranges::any_of(items,[&](const auto& item){return item.token==token;}));
        return token;
    };
    const auto preparedWord=[&](uint64_t token){
        const auto slot=std::ranges::find(slots_,token,&Slot::token);
        return slot!=slots_.end()&&slot->source&&slot->smoothedQuad.valid;
    };
    // Existing word layouts get time to finish their line fade before their
    // placement slots are handed to a new cue.
    for(size_t index=0;index<items.size();++index){
        const auto& parent=items[index];
        if(!parent.line||parent.wordBlock||parent.line->text.size()>Layer::maxRasterText)continue;
        const auto& line=*parent.line;
        const auto body=lyricBody(line);
        if(body.empty())continue;
        const auto& clock=line.clock;
        const bool simultaneous=settings.revealMode==LyricRevealMode::Line;
        auto entry=std::ranges::find_if(cues_,[&](const auto& cue){
            return cue&&cue->timed.id().lineToken==parent.token;
        });
        if(entry==cues_.end())entry=std::ranges::find_if(cues_,[](const auto& cue){return !cue;});
        if(entry==cues_.end())continue;
        if(!*entry||(*entry)->layout!=requested||(*entry)->reveal!=settings.revealMode||
           (*entry)->allowEstimate!=settings.allowEstimatedFallback||(*entry)->cameraEpoch!=parent.cameraEpoch||
           (*entry)->timed.plan().text()!=body||(*entry)->timed.plan().lineStartMs()!=clock.lineStartMs||
           (*entry)->timed.plan().lineEndMs()!=clock.lineEndMs){
            words_.clearLine(parent.token);
            const auto planFor=[&](LyricRevealMode mode){
                return LyricPlan::build(body,clock.lineStartMs,clock.lineEndMs,
                    {mode,simultaneous||settings.allowEstimatedFallback});
            };
            const bool spatial=requested!=WordLayout::InLine;
            auto plan=planFor(spatial?LyricRevealMode::Word:settings.revealMode);
            entry->emplace(WordLine{{parent.cameraEpoch,parent.token,++generation_},std::move(plan),
                                    !line.bottomTranslation.empty()},requested,settings,parent.cameraEpoch);
            if(spatial&&settings.revealMode==LyricRevealMode::Char)
                (*entry)->inlinePlan=planFor(LyricRevealMode::Char);
        }
        auto& state=**entry;
        const auto& plan=state.timed.plan();
        if(plan.revealMode()==LyricRevealMode::Line)continue;
        const auto position=clock.lineStartMs+clock.elapsedMs(now);
        const auto& inlinePlan=state.inlinePlan?*state.inlinePlan:plan;
        if(!simultaneous&&inlinePlan.units().size()<=256){
            if(!state.inlineLine||now<state.lastInlineMs||now-state.lastInlineMs>=80||
               state.inlineLine->text!=line.text||state.inlineLine->originalAt!=line.originalAt||
               state.inlineLine->next!=line.next||state.inlineLine->prefix!=line.prefix||
               state.inlineLine->firstOriginal!=line.firstOriginal||state.inlineLine->nextFirstOriginal!=line.nextFirstOriginal||
               state.inlineLine->nextOriginalAt!=line.nextOriginalAt){
                auto styled=std::make_shared<Line>(line);
                const auto progress=evaluateLyricProgress(inlinePlan,position);
                styled->revealRuns.reserve(progress.size());
                for(size_t unit=0;unit<progress.size();++unit){
                    auto value=progress[unit];
                    value.progress=std::round(value.progress*8.0)/8.0;
                    const auto effect=evaluateTriStateVisual(value,settings.triState,
                        inlinePlan.renderHints(),inlinePlan.estimatedWordTiming());
                    styled->revealRuns.push_back({inlinePlan.units()[unit].range.end,effect.style,effect.sweepProgress});
                }
                if(!state.inlineLine||!state.inlineLine->samePixels(*styled))state.inlineLine=std::move(styled);
                state.lastInlineMs=now;
            }
            output[index].line=state.inlineLine;
        }
        if(requested==WordLayout::InLine||!parent.lockedPlane||!parent.quad.valid)continue;
        state.timed.lockPlacement(*parent.lockedPlane);
        const auto units=state.timed.spatialUnits();
        if(units.empty())continue;
        const bool accessories=line.hasTitle()||!line.next.empty();
        // Retain the full parent as a fallback while its two bands warm up.
        const size_t extra=accessories?2:0;
        const bool roomForLayers=extra<=fadeSlots&&extra<=output.size()-count;
        const size_t reserved=roomForLayers?extra:0;
        const size_t remaining=roomForLayers?std::min({wordSlots,fadeSlots-reserved,output.size()-count-reserved,
            lyrics3DWordCapacity(budget,count+reserved,maxSlots)}):0;
        const size_t canAllocate=state.text.empty()?size_t(maxSlots)-words_.words().size():remaining;
        const auto target=chooseWordLayout(requested,units.size(),std::min(canAllocate,remaining));
        if(state.text.empty()&&target!=WordLayout::InLine&&!parent.fading){
            state.text.reserve(units.size());
            for(const auto unit:units){
                const auto range=plan.units()[unit].range;
                auto piece=std::make_shared<Line>();
                const auto text=plan.text().substr(range.start,range.size());
                const auto first=std::min(text.find_first_not_of(L" \t\r\n"),text.size());
                const auto last=text.find_last_not_of(L" \t\r\n");
                const TextRange visible=first==text.size()?range:TextRange{range.start+first,range.start+last+1};
                piece->text=plan.text().substr(visible.start,visible.size());
                piece->music=true;
                piece->firstOriginal=line.firstOriginal;
                piece->token=newToken();
                state.text.push_back({std::move(piece),visible});
            }
        }
        const bool charBlocks=state.inlinePlan&&state.inlineLine&&!state.inlineLine->revealRuns.empty();
        const auto revealInput=charBlocks?state.inlineLine:nullptr;
        if(!state.text.empty()&&(state.wordRevealInput!=revealInput||state.text.front().line->firstOriginal!=line.firstOriginal)){
            for(auto& word:state.text){
                auto piece=std::make_shared<Line>(*word.line);
                piece->firstOriginal=line.firstOriginal;
                piece->revealRuns.clear();
                if(revealInput){
                    const auto& runs=revealInput->revealRuns;
                    auto run=std::ranges::upper_bound(runs,word.range.start,{},&Line::RevealRun::end);
                    for(;run!=runs.end();++run){
                        auto local=*run;
                        local.end=std::min(run->end,word.range.end)-word.range.start;
                        piece->revealRuns.push_back(local);
                        if(run->end>=word.range.end)break;
                    }
                }
                word.line=std::move(piece);
            }
            state.wordRevealInput=revealInput;
        }
        const bool split=accessories&&roomForLayers&&!state.text.empty()&&
            (target!=WordLayout::InLine||state.bodyLayer);
        if(split&&state.splitInput!=output[index].line){
            if(!state.bodyToken){state.bodyToken=newToken();state.accessoryToken=newToken();}
            state.splitInput=output[index].line;
            auto bodyLayer=std::make_shared<Line>(*state.splitInput);
            bodyLayer->bands=Line::Bands::Body;
            state.bodyLayer=std::move(bodyLayer);
            auto accessoryLayer=std::make_shared<Line>(*state.splitInput);
            accessoryLayer->bands=Line::Bands::Accessories;
            state.accessoryLayer=std::move(accessoryLayer);
        }
        const bool layersReady=split&&preparedWord(state.bodyToken)&&preparedWord(state.accessoryToken);
        const bool ready=target!=WordLayout::InLine&&!state.text.empty()&&(!accessories||layersReady)&&
            std::ranges::all_of(state.text,[&](const auto& word){return preparedWord(word.line->token);});
        const float dt=state.lastMs&&now>state.lastMs?std::min(.05f,float(now-state.lastMs)*.001f):0.f;
        state.lastMs=now;
        const auto mix=state.transition.update(units.size(),ready?remaining:0,dt);
        if(state.text.empty()||(mix.spatialOpacity<=0.f&&target==WordLayout::InLine)){
            state.bodyLayer.reset();state.splitInput.reset();state.accessoryLayer.reset();
            continue;
        }
        const bool outgoing=target==WordLayout::InLine;
        size_t bodyIndex=index;
        if(split){
            bodyIndex=count;
            for(bool accessory:{false,true}){
                auto& layer=output[count++]=parent;
                layer.token=accessory?state.accessoryToken:state.bodyToken;
                layer.line=accessory?state.accessoryLayer:state.bodyLayer;
                layer.layerParent=parent.token;
                layer.alpha=layersReady?parent.alpha:0.f;
            }
            fadeSlots-=extra;
            if(layersReady)output[index].alpha=0.f;
        }
        const size_t drawCount=accessories&&!split?0:std::min({units.size(),wordSlots,
            outgoing?fadeSlots:remaining,output.size()-count});
        const float scale=settings.scale*.01f;
        const auto progress=state.timed.progress(position);
        size_t visibleBlocks=0;
        for(size_t word=0;word<drawCount;++word){
            const auto unit=units[word];
            const auto& text=state.text[word].line;
            auto& item=output[count++];
            item=parent;
            item.line=text;
            item.token=text->token;
            item.wordBlock=true;
            item.reuseWordWarp=outgoing;
            item.alpha=0.f;
            item.quad={};
            const auto slot=std::ranges::find(slots_,text->token,&Slot::token);
            if(slot==slots_.end()||!slot->source)continue;
            constexpr float halfMetersPerPixel=.5f*.0125f*(54.f/96.f);
            const WordFirstPlacement first{
                halfMetersPerPixel*scale*slot->source->width,
                halfMetersPerPixel*scale*slot->source->height,&projection,parent.protection
            };
            const auto* placement=words_.spawn(state.timed,unit,requested,style.lyrics3d,first);
            if(!placement)continue;
            auto block=*placement;
            // Carry the locked local offset with the current readable plane.
            const auto& fixed=*state.timed.plane();
            const auto local=block.plane.anchor-fixed.anchor;
            auto right=parent.planeRight;
            if(parent.windingRevision%2)right=right*-1.f;
            const auto up=parent.planeUp;
            block.plane.anchor=parent.worldPos+right*local.dot(fixed.right)+up*local.dot(fixed.up)-
                parent.planeNormal*local.dot(fixed.depth);
            block.plane.right=right;
            block.plane.up=up;
            block.plane.depth=parent.planeNormal*-1.f;
            const auto effect=charBlocks?TriStateVisual{}:evaluateTriStateVisual(
                simultaneous?LyricUnitProgress{LyricProgressState::Passed,1.0}:progress[unit],
                settings.triState,plan.renderHints(),plan.estimatedWordTiming());
            block.plane.anchor=block.plane.anchor+up*(effect.style.liftPx*halfMetersPerPixel*2.f*scale);
            item.alpha=(!accessories||layersReady)?parent.alpha*mix.spatialOpacity*effect.style.opacity:0.f;
            item.block=block;
            item.wordScale=effect.style.scale;
            item.tint={float((effect.style.colorRgb>>16)&255)/255.f,float((effect.style.colorRgb>>8)&255)/255.f,
                       float(effect.style.colorRgb&255)/255.f};
            item.glowRadius=effect.style.glowStrength*8.f;
            if(slot->smoothedQuad.valid&&(!outgoing||!slot->drawnWarp.empty))++visibleBlocks;
        }
        output[bodyIndex].alpha*=1.f-mix.spatialOpacity*float(visibleBlocks)/float(units.size());
        wordSlots-=drawCount;
        fadeSlots-=drawCount;
    }
    return output.first(count);
}

}
