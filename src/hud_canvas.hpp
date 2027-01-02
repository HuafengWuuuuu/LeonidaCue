#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <vise.h>
#include "lyrics3d_warp.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace caption {
// Size-checked prefix of vise_luau_ui_bridge_v1. The canvas operations
// predate their addition to the optional tail of vise_draw_api_v1.
struct CanvasApi {
    enum class Status { Pending, Missing, Available };
    using Query=int (VISE_CALL*)(void*,uint32_t);
    uint32_t size;
    void* ctx;
    void (VISE_CALL *widgets[20])();
    uint32_t (VISE_CALL *create)(void*,uint32_t,uint32_t);
    int (VISE_CALL *update)(void*,uint32_t,const uint8_t*,size_t,uint32_t);
    int (VISE_CALL *draw)(void*,uint32_t,float,float,float,float,float,float,float,float);
    void (VISE_CALL *destroy)(void*,uint32_t);
    bool valid()const{return size>=sizeof(CanvasApi)&&create&&update&&draw&&destroy;}
    static CanvasApi fromDraw(const vise_draw_api_v1& draw){
        if(draw.size<offsetof(vise_draw_api_v1,destroy_canvas)+sizeof(void*)||
           !draw.create_canvas||!draw.update_canvas||!draw.draw_canvas||!draw.destroy_canvas)return {};
        return {sizeof(CanvasApi),draw.ctx,{},draw.create_canvas,draw.update_canvas,
                draw.draw_canvas,draw.destroy_canvas};
    }
    static Status probeExport(Query query,CanvasApi& out){
        out={};
        if(!query)return Status::Missing;
        if(!query(&out,sizeof out))return Status::Pending;
        return out.valid()?Status::Available:Status::Missing;
    }
    static Status probe(HMODULE module,CanvasApi& out){
        if(!module)return Status::Pending;
        return probeExport(reinterpret_cast<Query>(GetProcAddress(module,"vise_core_get_ui_bridge")),out);
    }
    static Status resolve(CanvasApi& out){
        return probe(GetModuleHandleW(L"vise_core.dll"),out);
    }
};
static_assert(offsetof(CanvasApi,create)==176 && sizeof(CanvasApi)==208);

// Scoped to the 3D pass. Count attempted host operations, including failures.
struct BudgetedCanvas {
    const CanvasApi& host;
    lyrics3d::RenderBudget& budget;

    CanvasApi api(){
        CanvasApi wrapped{};
        wrapped.size=host.size;
        wrapped.ctx=this;
        wrapped.create=[](void* ctx,uint32_t w,uint32_t h){
            auto& frame=*static_cast<BudgetedCanvas*>(ctx);
            if(!frame.budget.canUpload(size_t(w)*h*4)){
                ++frame.budget.degradations;
                return uint32_t{};
            }
            return frame.host.create(frame.host.ctx,w,h);
        };
        wrapped.update=[](void* ctx,uint32_t id,const uint8_t* pixels,size_t bytes,uint32_t pitch){
            auto& frame=*static_cast<BudgetedCanvas*>(ctx);
            if(!frame.budget.canUpload(bytes)){
                ++frame.budget.degradations;
                return 0;
            }
            frame.budget.uploadBytes+=bytes;
            return frame.host.update(frame.host.ctx,id,pixels,bytes,pitch);
        };
        wrapped.draw=[](void* ctx,uint32_t id,float x,float y,float w,float h,float r,float g,float b,float a){
            auto& frame=*static_cast<BudgetedCanvas*>(ctx);
            if(!frame.budget.canDraw()){
                ++frame.budget.degradations;
                return 0;
            }
            ++frame.budget.drawCalls;
            return frame.host.draw(frame.host.ctx,id,x,y,w,h,r,g,b,a);
        };
        wrapped.destroy=[](void* ctx,uint32_t id){
            auto& frame=*static_cast<BudgetedCanvas*>(ctx);
            frame.host.destroy(frame.host.ctx,id);
        };
        return wrapped;
    }
};

struct CanvasPacking {
    std::vector<uint8_t> padded,tile;
    struct Region {int x,y,w,h;};
    std::vector<Region> written;
    int width{},height{};

    void prepare(int w,int h){
        if(w!=width||h!=height){
            padded.assign(size_t(w)*h*4,0);
            width=w;height=h;
        }else for(auto [x,y,rw,rh]:written){
            for(int row=y;row<y+rh;++row)
                std::fill_n(padded.data()+(size_t(row)*width+x)*4,rw*4,0);
        }
        written.clear();
    }

    void copy(const uint8_t* source,int x,int y,int w,int h){
        for(int row=0;row<h;++row)
            std::copy_n(source+size_t(row)*w*4,w*4,padded.data()+(size_t(y+row)*width+x)*4);
        written.push_back({x,y,w,h});
    }
};

struct Texture {
    uint32_t id{};
    std::vector<uint32_t> tiles; // Additional horizontal canvases for wide rows.
    int capacityW{},capacityH{};

    void clear(const CanvasApi& api){
        if(id)api.destroy(api.ctx,id);
        for(auto tile:tiles)api.destroy(api.ctx,tile);
        tiles.clear();
        id=0;capacityW=capacityH=0;
    }
    std::pair<int,int> capacity(int w,int h)const{
        int cw=std::max(capacityW,(w+255)/256*256);
        if(capacityW>1024&&w<=capacityW-1024)cw=(w+255)/256*256;
        return {cw,std::max(capacityH,(h+127)/128*128)};
    }
    bool upload(const CanvasApi& api,CanvasPacking& packing,int cw,int ch){
        // VISE accepts up to 1024 px per texture. Split after shaping and wrapping.
        const bool grow=!id||cw!=capacityW||ch!=capacityH;
        if(grow)clear(api);
        for(int start=0;start<cw;start+=1024){
            const int span=std::min(1024,cw-start);
            uint32_t target=grow?api.create(api.ctx,span,ch):(start?tiles[start/1024-1]:id);
            if(!target){clear(api);return false;}
            if(grow){
                if(start)tiles.push_back(target);
                else id=target;
            }
            const uint8_t* data=packing.padded.data();
            if(cw>1024){
                auto& tile=packing.tile;
                const size_t bytes=size_t(span)*ch*4;
                if(tile.size()<bytes)tile.resize(bytes);
                for(int y=0;y<ch;++y)
                    std::copy_n(data+(y*cw+start)*4,span*4,tile.data()+y*span*4);
                data=tile.data();
            }
            if(!api.update(api.ctx,target,data,size_t(span)*ch*4,span*4)){
                clear(api);return false;
            }
        }
        capacityW=cw;capacityH=ch;
        return true;
    }
    bool draw(const CanvasApi& api,int width,float x,float y,float alpha,float sx=1,float sy=1,
              const std::array<float,3>& tint={1,1,1})const{
        for(int start=0;start<width;start+=1024){
            auto target=start?tiles[start/1024-1]:id;
            if(!api.draw(api.ctx,target,x+start*sx,y,std::min(1024,capacityW-start)*sx,
                         capacityH*sy,tint[0],tint[1],tint[2],alpha))return false;
        }
        return true;
    }
};
}
