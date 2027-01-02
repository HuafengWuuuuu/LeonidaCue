#pragma once
#include "hud_layer.hpp"
#include "lyric_overlay.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace caption {
inline bool prepareLyricLayer(Layer& layer,const CanvasApi& api,const Line& line,float size,int limit,
                              const Anchor& style,int vw,int vh,HudStats* stats,Layer::RasterSource* source,
                              bool* waiting,const TypefaceBinding& type){
    if(line.text.empty())return true;
    if(layer.id&&layer.cached.size()==1&&layer.cached.front().samePixels(line)&&layer.rasterSize==size&&
       layer.wrap==limit&&layer.align==style.align&&layer.rendered.sameRaster(type)&&
       layer.viewport==vw&&layer.screen==vh)return true;
    return layer.upload(api,{line},size,limit,style.align,0,vh,0,vw,type,false,false,nullptr,stats,source,waiting);
}

// The same shaped line provides the glyph pixels and the positions of its
// reveal units. Only the sampled active cue is composed again during playback.
struct LyricSweep {
    struct Region {int x,y,w,h;bool rtl;size_t unit;};
    Texture texture;
    CanvasPacking packing;
    std::unique_ptr<Bitmap> bitmap;
    std::shared_ptr<Layer::Image> mask;
    std::vector<uint8_t> rgba;
    std::vector<Region> regions;
    std::vector<lyrics::LyricUnitProgress> lastProgress;
    std::optional<lyrics::LyricPlan> plan;
    size_t planOffset{};
    Line input;
    TypefaceBinding type{Typeface{}};
    float size{};
    int limit{},align{};
    unsigned sampled=UINT_MAX;
    lyrics::TriStateStyle sampledStyle;
    lyrics::LyricRevealMode reveal{};
    bool estimated{};

    void invalidate(){
        plan.reset();mask.reset();regions.clear();lastProgress.clear();
        type.resources.reset();bitmap.reset();input={};sampled=UINT_MAX;
    }
    void clear(const CanvasApi& api){texture.clear(api);invalidate();}

    bool prepare(const Line& line,const Anchor& style,float px,int width,HudStats* stats,
                 Layer::RasterSource* source,bool* waiting){
        auto rasterType=style.type;
        if(line.mainStyle){
            px=Line::nextSize(px,line.mainStyle->scale);
            rasterType.weight=line.mainStyle->weight;
            rasterType.outline=line.mainStyle->outline;
        }
        rasterType.customInkRgb=0xffffff;
        const auto* current=line.lyricPresentation?line.lyricPresentation->active():nullptr;
        const auto* cached=input.lyricPresentation?input.lyricPresentation->active():nullptr;
        const bool timingChanged=current!=cached&&
            (!current||!cached||current->firstWords!=cached->firstWords);
        if(!plan||lyricBody(line)!=lyricBody(input)||timingChanged||
           line.clock.lineStartMs!=input.clock.lineStartMs||line.clock.lineEndMs!=input.clock.lineEndMs||
           !type.sameRaster(rasterType)||size!=px||limit!=width||align!=style.align||
           reveal!=style.lyrics2DRevealMode||estimated!=style.lyrics2DAllowEstimatedFallback){
            plan.reset();mask.reset();regions.clear();lastProgress.clear();sampled=UINT_MAX;
            input=line;size=px;limit=width;align=style.align;type=rasterType;
            reveal=style.lyrics2DRevealMode;estimated=style.lyrics2DAllowEstimatedFallback;
            const auto body=lyricPlanBody(input);
            plan=makeLyricPlan(input,style,body);
            planOffset=body.offset;
        }
        if(plan->revealMode()==lyrics::LyricRevealMode::Line)return false;
        if(mask)return !regions.empty();

        Line normal{0,std::wstring(lyricBody(input))};
        std::optional<Layer::RasterResult> result;
        if(source)result=source->get(normal,size,limit,align,type);
        else{
            if(!bitmap)bitmap=std::make_unique<Bitmap>();
            result=Layer::rasterize(*bitmap,normal,size,limit,align,type,stats);
        }
        if(!result){if(waiting)*waiting=true;return false;}
        mask=std::move(result->image);
        if(!mask||mask->data.empty()||mask->w>2048||mask->h>512||type.privateFontUnavailable())return false;
        auto factory=DWriteFonts::createFactory();
        if(!factory)return false;
        DWriteRaster layout;
        const auto* fonts=type.privateFonts();
        const bool nativeBold=type.slot==0&&type.weight>=700&&fonts&&fonts->faces[0].hasNativeBold;
        const int pad=rasterPadding(type.outline*std::min(1.f,size/12.f),type);
        int w{},h{};
        bool tooWide{};
        if(!layout.layout(*factory,normal.text,size,limit,align,0,type.family.data(),type.slot,fonts,
                          nativeBold?DWRITE_FONT_WEIGHT_BOLD:DWRITE_FONT_WEIGHT_NORMAL,pad,w,h,tooWide,type.lineSpacing)||
           w!=mask->w||h!=mask->h)return false;
        size_t index=0;
        for(const auto& unit:plan->units()){
            const auto start=index==0?0:planOffset+unit.range.start;
            const auto end=index+1==plan->units().size()?normal.text.size():planOffset+unit.range.end;
            if(start>end||end>normal.text.size()||end>UINT32_MAX){
                regions.clear();
                return false;
            }
            for(const auto& box:layout.hitRegions(UINT32(start),UINT32(end-start))){
                const int x=std::clamp(int(std::lround(box.left)),0,w);
                const int y=std::clamp(int(std::lround(box.top)),0,h);
                const int right=std::clamp(int(std::lround(box.left+box.width)),x,w);
                const int bottom=std::clamp(int(std::lround(box.top+box.height)),y,h);
                if(right>x&&bottom>y)regions.push_back({x,y,right-x,bottom-y,(box.bidiLevel&1)!=0,index});
            }
            ++index;
        }
        return !regions.empty();
    }
    bool paint(const CanvasApi& api,const LyricClock& clock,const lyrics::TriStateStyle& style,
               Box box,float alpha,uint64_t now,HudStats* stats){
        using namespace lyrics;
        const auto period=plan->renderHints().length==LineLength::Normal?25u:8u;
        const auto position=clock.timelineMs(now);
        const auto sample=position<clock.lineStartMs||position>=clock.lineEndMs?position:
                          position-(position-clock.lineStartMs)%period;
        if(!texture.id||sample!=sampled||sampledStyle!=style){
            auto progress=evaluateLyricProgress(*plan,sample);
            const auto stable=[](const auto& a,const auto& b){return a.state==b.state&&a.progress==b.progress;};
            if(!texture.id||sampledStyle!=style||!std::ranges::equal(progress,lastProgress,stable)){
                render(progress,style);
                auto [w,h]=texture.capacity(mask->w,mask->h);
                packing.prepare(w,h);
                packing.copy(rgba.data(),0,0,mask->w,mask->h);
                HudStageTimer timer{stats?&stats->uploadUs:nullptr};
                if(!texture.upload(api,packing,w,h))return false;
                lastProgress=std::move(progress);
            }
            sampled=sample;sampledStyle=style;
        }
        return texture.draw(api,mask->w,box.x,box.y,alpha,box.w/mask->w,box.h/mask->h);
    }
    void render(const std::vector<lyrics::LyricUnitProgress>& progress,const lyrics::TriStateStyle& styles){
        using namespace lyrics;
        rgba.assign(mask->data.size(),0);
        const int width=mask->w,height=mask->h;
        const auto pixelAt=[&](int x,int y){
            return &mask->data[(size_t(std::clamp(y,0,height-1))*width+std::clamp(x,0,width-1))*4];
        };
        std::vector<TriStateVisual> visuals;
        visuals.reserve(progress.size());
        for(const auto& unit:progress)
            visuals.push_back(evaluateTriStateVisual(unit,styles,plan->renderHints(),plan->estimatedWordTiming()));
        for(const auto& region:regions){
            const auto& visual=visuals[region.unit];
            const auto state=progress[region.unit].state;
            const float cx=region.x+region.w*.5f,cy=region.y+region.h*.5f;
            const int expansion=3+int(std::ceil(visual.style.blurPx));
            const int left=std::max(0,int(cx-region.w*.5f*visual.style.scale)-expansion);
            const int right=std::min(width,int(cx+region.w*.5f*visual.style.scale)+expansion);
            const int top=std::max(0,int(cy-region.h*.5f*visual.style.scale-visual.style.liftPx)-expansion);
            const int bottom=std::min(height,int(cy+region.h*.5f*visual.style.scale-visual.style.liftPx)+expansion);
            const int blur=int(std::ceil(visual.style.blurPx));
            for(int y=top;y<bottom;++y)for(int x=left;x<right;++x){
                const int sx=int(std::lround(cx+(x-cx)/visual.style.scale));
                const int sy=int(std::lround(cy+(y-cy+visual.style.liftPx)/visual.style.scale));
                const bool outerLeft=region.unit==0&&sx>=region.x-3;
                const bool outerRight=region.unit+1==progress.size()&&sx<region.x+region.w+3;
                if((sx<region.x&&!outerLeft)||(sx>=region.x+region.w&&!outerRight)||
                   sy<region.y-3||sy>=region.y+region.h+3)continue;
                const auto* pixel=pixelAt(sx,sy);
                auto neighbors=[&](int radius){
                    return (pixelAt(sx-radius,sy)[3]+pixelAt(sx+radius,sy)[3]+
                            pixelAt(sx,sy-radius)[3]+pixelAt(sx,sy+radius)[3])*.25f;
                };
                float coverage=pixel[3];
                if(visual.style.weightOffset)
                    coverage+=visual.style.weightOffset/300.f*neighbors(1)*.5f;
                if(blur)coverage=std::lerp(coverage,neighbors(blur),std::min(.8f,visual.style.blurPx*.3f));
                if(visual.style.glowStrength)coverage+=visual.style.glowStrength*neighbors(2)*.45f;
                auto color=visual.style.colorRgb;
                float opacity=visual.style.opacity;
                if(state==LyricProgressState::Active&&visual.sweepProgress<1.f){
                    const float local=(sx-region.x+.5f)/region.w;
                    const float progressX=region.rtl?1.f-local:local;
                    const float feather=std::max(.01f,visual.style.sweepFeather);
                    const float mix=effects_detail::smoothStep(.5f+(visual.sweepProgress-progressX)/feather);
                    color=effects_detail::mixRgb(styles.waiting.colorRgb,color,mix);
                    opacity=std::lerp(styles.waiting.opacity,opacity,mix);
                }
                auto* dest=&rgba[(size_t(y)*width+x)*4];
                const auto r=uint8_t(((color>>16)&255)*(pixel[3]?pixel[0]:255)/255);
                const auto g=uint8_t(((color>>8)&255)*(pixel[3]?pixel[1]:255)/255);
                const auto b=uint8_t((color&255)*(pixel[3]?pixel[2]:255)/255);
                const auto a=unsigned(std::clamp(coverage*opacity,0.f,255.f));
                compositeBehind(dest,a,(uint32_t(r)<<16)|(uint32_t(g)<<8)|b);
            }
        }
    }
};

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
    struct EffectsState {
        std::array<Layer,9> windowLayers;
        Layer effectTitle,companion,translation;
        LyricSweep sweep;
        lyrics::BottomTranslationOverlay overlay;
        uint32_t effectCue{},effectTrack{},effectStation{},overlayTrack{},overlayStation{};
        uint64_t effectToken{},effectStarted{},overlayCue{};
        double effectFrom{},effectCenter{};
        Lyrics2DStyle effectStyle{};
        double previousCenter{};
    };
    std::unique_ptr<EffectsState> effects;

    void stop(){
        started=0;previous={};compactLayout=partial=false;
        if(effects){effects->effectToken=0;effects->effectStarted=0;}
    }
    void invalidateFont(){
        for(auto layer:{&title,&current,&upcoming,&departing})layer->invalidateFont();
        if(effects){
            for(auto& layer:effects->windowLayers)layer.invalidateFont();
            for(auto layer:{&effects->effectTitle,&effects->companion,&effects->translation})layer->invalidateFont();
            effects->sweep.invalidate();
        }
        style.type.resources.reset();
        viewport=0;
    }
    void clear(const CanvasApi& api){
        for(auto layer:{&title,&current,&upcoming,&departing})layer->clear(api);
        if(effects){
            for(auto& layer:effects->windowLayers)layer.clear(api);
            for(auto layer:{&effects->effectTitle,&effects->companion,&effects->translation})layer->clear(api);
            effects->sweep.clear(api);
            effects.reset();
        }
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
    void updateTranslation(const Anchor& anchor,const Line* line,uint64_t now,bool floatingLyrics=false){
        const bool enabled=!floatingLyrics&&anchor.custom&&lyrics::usesBottomTranslationOverlay(anchor.lyrics2DStyle());
        if(!effects&&enabled&&line)effects=std::make_unique<EffectsState>();
        if(!effects)return;
        auto& state=*effects;
        if(!enabled){
            state.overlay.clear();
            state.overlayCue=0;
        }else if(line&&line->lyricPresentation){
            if(line->track!=state.overlayTrack||line->station!=state.overlayStation){state.overlay.clear();state.overlayCue=0;}
            state.overlayTrack=line->track;state.overlayStation=line->station;
            const auto& bands=*line->lyricPresentation;
            const auto position=line->clock.timelineMs(now);
            const auto remaining=line->clock.lineEndMs>position?line->clock.lineEndMs-position:0;
            if(line->clock.playing&&remaining<=lyrics::BottomTranslationStyle{}.fadeOutMs&&
               state.overlayCue==line->token)
                state.overlay.fadeOut(now);
            else{
                state.overlay.update(true,bands.overlayPrimary,bands.overlayTranslation,line->token,now);
                state.overlayCue=line->token;
            }
        }else state.overlay.fadeOut(now);
    }
    bool translationPending(uint64_t now)const{return effects&&effects->overlay.snapshot(now).suppressOrdinaryTranslation();}
    void paintTranslation(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& anchor,uint64_t now,
                          HudStats* stats,Layer::RasterSource* source){
        if(!effects)return;
        const auto overlayFrame=effects->overlay.snapshot(now);
        if(!overlayFrame.visible()||!api.create||!api.update||!api.draw)return;
        const auto visual=overlayFrame.rowVisual(0);
        const int vw=int(hud.viewport_width),vh=int(hud.viewport_height);
        const int length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,overlayFrame.text.data(),int(overlayFrame.text.size()),nullptr,0);
        if(length<=0)return;
        Line item{0,std::wstring(length,L'\0')};
        if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,overlayFrame.text.data(),int(overlayFrame.text.size()),item.text.data(),length))
            return;
        auto translated=anchor;
        translated.align=VISE_TEXT_ALIGN_CENTER;
        translated.backdrop=35;
        translated.background.radial=true;
        const float px=std::clamp(vh*anchor.scale/5200.f,12.f,68.f)*visual.scale;
        if(!prepareLyricLayer(effects->translation,api,item,px,vw*4/5,translated,vw,vh,stats,source,nullptr,translated.type))return;
        const Box box{float(vw-effects->translation.width)*.5f,
                      std::max(0.f,vh-vh*.064f-effects->translation.height),
                      float(effects->translation.width),float(effects->translation.height)};
        translated.backdrop=int(translated.backdrop*visual.opacity);
        if(visual.softBackdrop)drawBackground(api,hud,translated,box);
        draw(api,effects->translation,box,visual.opacity*anchor.opacity*.01f);
    }

    bool paintEffects(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,const Line& line,
                      bool selected,Box& box,const std::vector<Box>* busy,uint64_t now,HudStats* stats,
                      Layer::RasterSource* source,bool* waiting){
        if(!effects)effects=std::make_unique<EffectsState>();
        auto& state=*effects;
        using namespace lyrics;
        const int vw=int(hud.viewport_width),vh=int(hud.viewport_height);
        const int limit=a.textLimit(float(vw));
        const float px=std::clamp(std::round(vh*a.scale/4000.f),12.f,108.f);
        auto config=a.rollingConfig();
        const auto* context=line.lyricPresentation.get();
        const auto* active=context?context->active():nullptr;
        const size_t center=active?context->current:0;
        const size_t count=active?context->lines.size():1;
        const auto durationMs=timing_detail::duration(line.clock.lineStartMs,line.clock.lineEndMs);
        const auto hints=computeRenderHints(durationMs);
        if(!a.rollsLyrics2D()||hints.length==LineLength::Micro)
            config.previousLines=config.nextLines=0;
        if(state.effectToken!=line.token||state.effectStyle!=a.lyrics2DStyle()){
            state.effectFrom=double(center);
            state.effectStarted=now;
            if(active&&state.effectToken&&state.effectStyle==a.lyrics2DStyle()&&
               state.effectTrack==line.track&&state.effectStation==line.station&&state.effectCue<line.cue&&
               line.cue-state.effectCue<=4){
                const auto last=std::ranges::find(context->lines,state.effectCue,&LyricDisplayCue::cue);
                if(last!=context->lines.end())
                    state.effectFrom=double(last-context->lines.begin())+(state.effectCenter-state.previousCenter);
            }
            state.effectToken=line.token;
            state.effectCue=line.cue;state.effectTrack=line.track;state.effectStation=line.station;
            state.effectStyle=a.lyrics2DStyle();
        }
        state.previousCenter=double(center);
        state.effectCenter=rollingWindowCenter(state.effectFrom,double(center),now>=state.effectStarted?now-state.effectStarted:0,config,hints);
        const auto range=rollingWindowRange(center,count,config);
        const bool suppress=translationPending(now)||a.monet2D;
        const auto shape=[&](Layer& layer,const Line& item,float size,const TypefaceBinding& type,bool* pending=nullptr){
            return prepareLyricLayer(layer,api,item,size,limit,a,vw,vh,stats,source,pending,type);
        };
        const float lyricOpacity=a.opacity*.01f;
        Line primary{0,std::wstring(lyricBody(line))};
        if(primary.text.empty())return false;
        const bool timed=state.sweep.prepare(line,a,px,limit,stats,source,waiting);
        if(waiting&&*waiting)return false;

        struct Row {
            Layer* layer{};
            float width{},height{},alpha{1.f},lift{};
            Box area{};
        };
        auto styled=[&](Layer& layer,Line item,const std::optional<Anchor::SubStyle>& band,
                        WordVisualStyle word,RollingLineVisual rolling,bool currentRow,bool* pending=nullptr)->Row{
            auto type=a.type;
            float size=px*word.scale,alpha=lyricOpacity*word.opacity*rolling.opacity;
            if(band){
                size=Line::nextSize(size,band->scale);
                alpha=band->opacity*.01f*word.opacity*rolling.opacity;
                type.weight=band->weight;type.outline=band->outline;
            }
            type.customInkRgb=int(word.colorRgb);
            type.weight=weightStep(type.weight+int(std::lround(word.weightOffset)));
            type.glowStrength=std::max(type.glowStrength,int(std::lround(word.glowStrength*100)));
            if(word.glowStrength>0.f)type.glowRgb=int(word.colorRgb);
            item.softBlurTenths=int(std::lround((word.blurPx+rolling.blurPx)*10));
            if(!currentRow&&rolling.state==LyricProgressState::Waiting){
                size=Line::nextSize(size,a.nextScale);
                alpha*=a.nextOpacity*.01f;
            }
            if(!shape(layer,item,size,type,pending))return {};
            return {&layer,layer.width*rolling.scale,layer.height*rolling.scale,alpha,word.liftPx};
        };
        std::array<Row,9> rows;
        const auto currentRolling=evaluateRollingLine(center,center,state.effectCenter,config);
        const auto elapsed=line.clock.elapsedMs(now);
        const auto activeState=line.clock.timelineMs(now)<line.clock.lineStartMs?LyricProgressState::Waiting:
            durationMs&&elapsed>=durationMs?LyricProgressState::Passed:LyricProgressState::Active;
        const auto peak=evaluateTriStateVisual({activeState,.5},a.lyrics2DTriState,hints,false).style;
        auto& main=rows[center-range.first];
        if(timed){
            main={nullptr,state.sweep.mask->w*currentRolling.scale,state.sweep.mask->h*currentRolling.scale,
                  (line.mainStyle?line.mainStyle->opacity*.01f:lyricOpacity)*currentRolling.opacity,0};
        }else{
            main=styled(state.windowLayers[line.cue%state.windowLayers.size()],std::move(primary),line.mainStyle,
                        peak,currentRolling,true,waiting);
            if(!main.layer)return false;
        }
        Row sub;
        if(!suppress&&line.originalAt&&line.originalAt<line.text.size()){
            Line item{0,line.text.substr(line.originalAt)};
            if(!line.firstOriginal)item.mainStyle=line.originalStyle;
            item.opacity=a.opacity;
            if(shape(state.companion,item,px,a.type))
                sub={&state.companion,float(state.companion.width),float(state.companion.height),item.mainAlpha(),0};
        }else if(!a.rollsLyrics2D()&&!line.next.empty()){
            Line item{0,line.next};
            item.mainStyle=line.nextMainStyle;item.originalAt=line.nextOriginalAt;
            item.originalStyle=line.originalStyle;item.opacity=a.opacity;
            if(shape(state.companion,item,Line::nextSize(px,a.nextScale),a.type))
                sub={&state.companion,float(state.companion.width),float(state.companion.height),item.mainAlpha()*a.nextOpacity*.01f,0};
        }
        Row heading;
        if(line.hasTitle()){
            Line item{0,line.text.substr(0,line.prefix)};
            item.mainStyle=line.titleStyle;
            if(shape(state.effectTitle,item,px,a.type))
                heading={&state.effectTitle,float(state.effectTitle.width),float(state.effectTitle.height),item.mainAlpha(),0};
        }
        const float gap=std::max(2.f,px*.16f);
        const float pitch=std::max(px*1.18f,main.height+gap);
        const float cx=float(a.anchorX(float(vw)));
        const float cy=std::clamp(vh*a.y*.01f,main.height*.5f+heading.height+(heading.layer?gap:0),
                                  std::max(main.height*.5f+heading.height+(heading.layer?gap:0),
                                           vh-main.height*.5f-sub.height-(sub.layer?gap:0)));
        const auto seat=[&](Row& row,float y){
            const float fit=std::min(1.f,vw/std::max(1.f,row.width));
            row.width*=fit;row.height*=fit;
            row.area={std::clamp(cx-row.width*a.align*.5f,0.f,vw-row.width),
                      y-row.height*.5f-row.lift,row.width,row.height};
        };
        seat(main,cy+float(currentRolling.offsetLines)*pitch);
        if(heading.layer)seat(heading,main.area.y-gap-heading.height*.5f);
        if(sub.layer)seat(sub,main.area.y+main.area.h+gap+sub.height*.5f+a.paragraphGap);
        box=main.area;
        const auto extend=[&](Box rect){
            const float right=std::max(box.x+box.w,rect.x+rect.w),bottom=std::max(box.y+box.h,rect.y+rect.h);
            box.x=std::min(box.x,rect.x);box.y=std::min(box.y,rect.y);box.w=right-box.x;box.h=bottom-box.y;
        };
        if(heading.layer)extend(heading.area);
        if(sub.layer)extend(sub.area);
        float above=box.y,below=box.y+box.h;
        const auto neighbor=[&](size_t i,bool before){
            const auto& band=context->lines[i];
            if(band.first.empty())return;
            auto rolling=evaluateRollingLine(i,center,state.effectCenter,config);
            rolling.blurPx=evaluateRollingLine(i,center,double(center),config).blurPx;
            auto visual=evaluateTriStateVisual({rolling.state,0},a.lyrics2DTriState,hints,false).style;
            std::optional<Anchor::SubStyle> base;
            if(band.firstTrack==LyricTrack::Original)base=a.originalStyle;
            Line item{0,band.first};
            if(!suppress&&!band.second.empty()){
                item.originalAt=item.text.size()+1;
                item.text+=L"\n"+band.second;
                item.originalStyle=a.originalStyle;
                item.originalStyle->customInkRgb=int(visual.colorRgb);
                if(base){
                    item.mainStyle=item.originalStyle;
                    item.mainStyle->scale=100;
                    item.mainStyle->opacity=100;
                    item.mainStyle->weight=weightStep(a.originalStyle.weight+int(std::lround(visual.weightOffset)));
                }
                item.paragraphGap=a.paragraphGap;
            }
            auto& row=rows[i-range.first];
            row=styled(state.windowLayers[band.cue%state.windowLayers.size()],std::move(item),base,visual,rolling,false);
            if(!row.layer)return;
            float y=cy+float(rolling.offsetLines)*pitch;
            y=before?std::min(y,above-gap-row.height*.5f):std::max(y,below+gap+row.height*.5f);
            seat(row,y);
            if(before)above=row.area.y;else below=row.area.y+row.area.h;
            if(row.area.y<0||row.area.y+row.area.h>vh){row={};return;}
            extend(row.area);
        };
        for(size_t i=center;i>range.first;)neighbor(--i,true);
        for(size_t i=center+1;i<range.end;++i)neighbor(i,false);
        const float shift=busy?avoidOverlap(box,vh,*busy,0,a.overlapGap):0.f;
        box.y+=shift;
        drawBackground(api,hud,a,box);
        const auto paintRow=[&](const Row& row){
            if(!row.layer)return true;
            auto rect=row.area;rect.y+=shift;
            return draw(api,*row.layer,rect,row.alpha);
        };
        for(const auto& row:rows)if(!paintRow(row))return false;
        if(!paintRow(heading)||!paintRow(sub))return false;
        if(timed){
            auto rect=main.area;rect.y+=shift;
            if(!state.sweep.paint(api,line.clock,a.lyrics2DTriState,rect,main.alpha,now,stats))return false;
        }
        if(selected){
            if(a.widthBP){
                box.w=float(a.manualWidth(float(vw)));
                box.x=std::clamp(cx-box.w*a.align*.5f,0.f,vw-box.w);
            }
            if(hud.draw_rect_outline)hud.draw_rect_outline(hud.ctx,box.x,box.y,box.w,box.h,1,1,1,1,2,2);
        }
        return true;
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
