#include "../../src/lyrics3d_telemetry.hpp"

// The existing raster headers fill byte buffers with an integer zero.
// Keep the compatibility suppression outside the Wave 2 renderer and tests.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4244)
#endif
#include "../../src/hud_bitmap.hpp"
#include "../../src/hud_canvas.hpp"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include "../../src/hud_lyrics3d.hpp"

#include <cassert>
#include <iostream>

using namespace caption;
using namespace caption::lyrics3d;

namespace {

struct Host {
    lc::Handle player{101,102},vehicle{201,202};
    bool inVehicle=true,firstPerson=true,rendering=true;
    bool faded{},switching{},loading{},missingVehicle{},brokenCamera{};
    bool badProjection{},nanProjection{},projectionUnavailable{};
    unsigned calls{},projections{};
    vise_host_api_v1 api{};

    Host(){
        api.ctx=this;
        api.invoke_native=invoke;
    }

    static uint64_t xy(float x,float y){
        return uint64_t(std::bit_cast<uint32_t>(x))|(uint64_t(std::bit_cast<uint32_t>(y))<<32);
    }

    static vise_status_t VISE_CALL invoke(void* ctx,uint64_t hash,vise_native_ctx_v1* call){
        auto& host=*static_cast<Host*>(ctx);
        ++host.calls;
        assert(call->size==sizeof(*call));
        const auto arguments=[&](std::initializer_list<uint64_t> slots){
            assert(call->arg_count==slots.size());
            assert(std::equal(slots.begin(),slots.end(),call->args));
        };
        const auto scalar=[&](uint64_t value){
            call->return_count=1;
            call->returns[0]=value;
        };
        const auto vector=[&](float x,float y,float z){
            call->return_count=2;
            call->returns[0]=xy(x,y);
            call->returns[1]=std::bit_cast<uint32_t>(z);
        };
        const auto entity=host.inVehicle&&!host.missingVehicle?host.vehicle:host.player;
        switch(hash){
        case 0xE2DA35F466854298ull:
            arguments({host.player.a,host.player.b,0,0,0});scalar(host.inVehicle);break;
        case 0xE5D157829F6B52FEull:
            assert(host.inVehicle);
            arguments({host.player.a,host.player.b,0});
            call->return_count=2;
            call->returns[0]=host.missingVehicle?0:host.vehicle.a;
            call->returns[1]=host.vehicle.b;
            break;
        case 0x5ACC207E04945AEFull:
            arguments({entity.a,entity.b});scalar(std::bit_cast<uint32_t>(entity==host.vehicle?24.5f:1.25f));break;
        case 0x27306B56B7FA2D4Eull:
            arguments({entity.a,entity.b,0xffffffffull});vector(1.5f,-2.f,3.f);break;
        case 0xF467A691A6ACDFDFull:
            arguments({});vector(1.f,2.f,3.f);break;
        case 0xA7D6A859FDAD2D4Aull:
            arguments({2});
            if(host.brokenCamera)return VISE_ERR_UNAVAILABLE;
            vector(0.f,0.f,std::numbers::pi_v<float>*.5f);break;
        case 0x311391AF095691A5ull:
            arguments({});scalar(std::bit_cast<uint32_t>(75.f));break;
        case 0xE391F2AC5DB3E2CBull:
            arguments({1,1,1});scalar(host.firstPerson);break;
        case 0xB7CB1BED799F158Eull:
            arguments({});scalar(host.rendering);break;
        case 0x20D007B80AB8D37Full:
            arguments({});scalar(host.faded);break;
        case 0xAD6886E212DF34E0ull:
            arguments({});scalar(host.switching);break;
        case 0x6F9A64F38E2B40A7ull:
            arguments({});scalar(host.loading);break;
        case 0x3374F13934AF2850ull:{
            assert(call->arg_count==4);
            ++host.projections;
            if(host.projectionUnavailable)return VISE_ERR_UNAVAILABLE;
            const auto x=std::bit_cast<float>(uint32_t(call->args[0]));
            assert(std::bit_cast<float>(uint32_t(call->args[0]>>32))==5.f);
            const auto z=std::bit_cast<float>(uint32_t(call->args[1]));
            assert(call->args[1]==std::bit_cast<uint32_t>(z));
            *reinterpret_cast<float*>(call->args[2])=host.nanProjection?
                std::numeric_limits<float>::quiet_NaN():x*.25f+.5f;
            *reinterpret_cast<float*>(call->args[3])=.5f-z*.25f;
            scalar(!host.badProjection);
            break;
        }
        default:assert(false);return VISE_ERR_UNAVAILABLE;
        }
        return VISE_OK;
    }
};

void telemetry(){
    Host host;
    assert(!sampleTelemetry(host.api,{}).valid&&host.calls==0);
    auto sample=sampleTelemetry(host.api,host.player);
    assert(sample.valid&&sample.gameplayVisible&&sample.firstPerson&&sample.inVehicle);
    assert(sample.speedMps==24.5f&&(sample.velocity==Vec3{1.5f,-2.f,3.f}));
    assert(sample.camera.fovDeg==75.f&&(sample.camera.pos==Vec3{1.f,2.f,3.f}));
    assert(std::abs(sample.camera.forward.x+1.f)<1e-5f);
    assert(std::abs(sample.camera.forward.dot(sample.camera.right))<1e-5f);
    host.missingVehicle=true;
    assert(sampleTelemetry(host.api,host.player).speedMps==1.25f);
    host.inVehicle=host.firstPerson=false;
    sample=sampleTelemetry(host.api,host.player);
    assert(sample.valid&&!sample.inVehicle&&!sample.firstPerson&&sample.speedMps==1.25f);
    for(auto flag:{&Host::faded,&Host::switching,&Host::loading,&Host::rendering}){
        host.*flag=!(host.*flag);
        const auto before=host.calls;
        sample=sampleTelemetry(host.api,host.player);
        assert(sample.valid&&!sample.gameplayVisible&&host.calls==before+4);
        host.*flag=!(host.*flag);
    }
    host.brokenCamera=true;
    assert(!sampleTelemetry(host.api,host.player).valid);
}

void projection(){
    Host host;
    constexpr CameraBasis camera{};
    std::array<Vec3,4> world{{{-1,5,1},{1,5,1},{1,5,-1},{-1,5,-1}}};
    const auto quad=projectQuad(host.api,camera,world,800,400);
    assert(quad.valid&&host.projections==4);
    assert(quad.tl.x==200&&quad.tr.x==600&&quad.br.y==300&&quad.bl.y==300&&quad.tl.y==100);
    world[2].y=-1;
    assert(!projectQuad(host.api,camera,world,800,400).valid&&host.projections==4);
    world[2].y=.35f;
    assert(!projectQuad(host.api,camera,world,800,400).valid&&host.projections==4);
    world[2].y=5;
    host.badProjection=true;
    assert(!projectQuad(host.api,camera,world,800,400).valid&&host.projections==5);
    host.badProjection=false;
    host.nanProjection=true;
    assert(!projectQuad(host.api,camera,world,800,400).valid&&host.projections==6);
    host.projectionUnavailable=true;
    assert(!projectQuad(host.api,camera,world,800,400).valid&&host.projections==7);
}

void routes(){
    using enum RouteDecision;
    for(bool enabled:{false,true})for(bool carOnly:{false,true})for(bool fallback:{false,true})
        for(bool car:{false,true})for(bool radio:{false,true})for(bool visible:{false,true}){
            const Config cfg{.enabled=enabled,.carRadioOnly=carOnly,.fallbackOutsideCar=fallback};
            RouteDecision expected=FallbackRegular;
            if(enabled){
                expected=Suppress;
                if(visible){
                    if(!carOnly||(car&&radio))expected=Render3D;
                    else if(fallback)expected=FallbackRegular;
                }
            }
            assert(decideRoute(cfg,car,radio,visible)==expected);
        }
}

struct Canvas {
    unsigned creates{},updates{},draws{},destroys{};
    uint32_t width{},height{};
    float alpha{};
    std::vector<uint8_t> pixels;
    std::array<bool,8> allocated{};
    bool failUpload{};

    CanvasApi api(){
        CanvasApi out{};
        out.size=sizeof(out);
        out.ctx=this;
        out.create=[](void* ctx,uint32_t w,uint32_t h){
            auto& canvas=*static_cast<Canvas*>(ctx);
            assert(canvas.creates+1<canvas.allocated.size());
            canvas.width=w;canvas.height=h;
            canvas.allocated[++canvas.creates]=true;
            return canvas.creates;
        };
        out.update=[](void* ctx,uint32_t id,const uint8_t* pixels,size_t count,uint32_t pitch){
            auto& canvas=*static_cast<Canvas*>(ctx);
            assert(canvas.allocated[id]&&pitch==canvas.width*4&&count==size_t(pitch)*canvas.height);
            ++canvas.updates;
            Sleep(1);
            canvas.pixels.assign(pixels,pixels+count);
            return int(!canvas.failUpload);
        };
        out.draw=[](void* ctx,uint32_t id,float,float,float w,float h,float,float,float,float alpha){
            auto& canvas=*static_cast<Canvas*>(ctx);
            assert(canvas.allocated[id]&&w==float(canvas.width)&&h==float(canvas.height));
            ++canvas.draws;
            canvas.alpha=alpha;
            return 1;
        };
        out.destroy=[](void* ctx,uint32_t id){
            auto& canvas=*static_cast<Canvas*>(ctx);
            assert(canvas.allocated[id]);
            canvas.allocated[id]=false;
            ++canvas.destroys;
        };
        return out;
    }
};

void renderer(){
    Canvas canvas;
    const auto api=canvas.api();
    Lyrics3DRenderer renderer;
    Anchor style;
    style.language=Dual;
    auto line=std::make_shared<const Line>(Line{.token=1,.text=L"F.\nAnother line",.originalAt=3,.music=true});
    const ScreenQuad front{{20,30},{420,30},{420,230},{20,230},true};
    Lyrics3DItem item{1,line,{},0.f};
    const std::span items{&item,size_t{1}};
    HudStats stats;
    auto metrics=renderer.paint(api,items,style,800,600,&stats);
    assert(metrics.sources[0].token==1&&metrics.sources[0].width>0&&!metrics.sources[0].drawn);
    assert(canvas.creates==0&&stats.cacheMisses==1);
    item={1,line,front,.75f};
    metrics=renderer.paint(api,items,style,800,600,&stats);
    assert(metrics.sources[0].token==1&&metrics.sources[0].drawn&&metrics.sources[0].height>108);
    assert(canvas.creates==1&&canvas.updates==1&&canvas.draws==1&&canvas.alpha==.75f*(95*.01f));
    assert(stats.cacheMisses==1&&stats.warpUs>0&&stats.uploadUs>0);
    const auto first=canvas.pixels;
    const auto uploadUs=stats.uploadUs;
    item.quad.tl.x+=.1f;
    renderer.paint(api,items,style,800,600,&stats);
    assert(canvas.updates==1&&canvas.draws==2&&stats.cacheMisses==1&&stats.uploadUs==uploadUs);
    item.quad={front.tr,front.tl,front.bl,front.br,true};
    renderer.paint(api,items,style,800,600,&stats);
    assert(canvas.updates==2&&canvas.draws==3&&stats.cacheMisses==1&&canvas.pixels!=first);
    for(size_t y=0;y<canvas.height;++y)for(size_t x=0;x<canvas.width;++x){
        const auto original=(y*canvas.width+x)*4;
        const auto mirror=(y*canvas.width+canvas.width-x-1)*4;
        assert(std::equal(first.data()+original,first.data()+original+4,canvas.pixels.data()+mirror));
    }
    style.lyrics3dStyle.type.weight=800;
    canvas.failUpload=true;
    renderer.paint(api,items,style,800,600,&stats);
    assert(stats.cacheMisses==2&&canvas.destroys==1&&canvas.draws==3);
    canvas.failUpload=false;
    renderer.paint(api,items,style,800,600,&stats);
    assert(canvas.creates==2&&canvas.updates==4&&canvas.draws==4&&stats.cacheMisses==2);
    std::array extra{item,item,item};
    extra[1].token=2;extra[2].token=3;
    renderer.paint(api,extra,style,800,600);
    assert(canvas.creates==4&&canvas.destroys==1);
    item.quad.valid=false;
    renderer.paint(api,items,style,800,600);
    assert(canvas.destroys==3&&canvas.draws==7);
    renderer.paint(api,{},style,800,600);
    assert(canvas.destroys==4);
}

}

int main(){
    telemetry();
    projection();
    routes();
    renderer();
    std::cout<<"lyrics3d integration passed\n";
}
