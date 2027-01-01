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
                          int vw,int vh,HudStats* stats=nullptr){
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
            const bool drawn=item.quad.valid&&item.alpha>0.005f&&draw(api,*slot,item,vw,vh,stats);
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
        int align{},language{};
        std::shared_ptr<Layer::Image> image;
        lyrics3d::WarpCache warp;
        Texture texture;
        std::vector<uint8_t> pixels;

        void retire(const CanvasApi& api){
            texture.clear(api);
            token=0;
            input.reset();
            styled={};
            image.reset();
            type=TypefaceBinding{Typeface{}};
        }
    };

    bool prepare(Slot& slot,const std::shared_ptr<const Line>& input,const Anchor& a,HudStats* stats){
        // Match the 1080p reference lyric size. World scale and perspective
        // change the quad, so camera motion never changes the glyph raster.
        constexpr float size=27.f;
        constexpr int wrap=864;
        if(slot.image&&slot.input==input&&slot.align==a.align&&slot.type.sameRaster(a.type)&&
           slot.language==a.language&&slot.styled.opacity==a.opacity&&
           (!slot.styled.mainStyle||*slot.styled.mainStyle==a.originalStyle)&&
           (!slot.styled.originalStyle||*slot.styled.originalStyle==a.originalStyle)&&
           (!slot.styled.titleStyle||*slot.styled.titleStyle==a.titleStyle))return !slot.image->data.empty();
        Line line=*input;
        line.opacity=a.opacity;
        line.applyStyles(a);
        if(!slot.image||slot.align!=a.align||!slot.type.sameRaster(a.type)||!slot.styled.samePixels(line)){
            if(stats)++stats->cacheMisses;
            slot.image=Layer::rasterize(bitmap_,line,size,wrap,a.align,a.type,stats).image;
            ++slot.sourceVersion;
        }
        slot.input=input;
        slot.styled=std::move(line);
        slot.type=a.type;
        slot.align=a.align;
        slot.language=a.language;
        return slot.image&&!slot.image->data.empty();
    }

    bool draw(const CanvasApi& api,Slot& slot,const Lyrics3DItem& item,int vw,int vh,HudStats* stats){
        const auto& image=*slot.image;
        const auto warped=[&]{
            HudStageTimer timer{stats?&stats->warpUs:nullptr};
            return slot.warp.warp(image.data,image.w,image.h,slot.sourceVersion,item.quad,vw,vh,slot.pixels);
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
        if(slot.texture.draw(api,warped.texW,warped.drawX,warped.drawY,item.alpha*slot.styled.mainAlpha(),
                             warped.drawW/float(warped.texW),warped.drawH/float(warped.texH)))return true;
        slot.texture.clear(api);
        return false;
    }

    Bitmap bitmap_;
    CanvasPacking packing_;
    std::array<Slot,lyrics3d::State::maxSlots> slots_{};
};

}
