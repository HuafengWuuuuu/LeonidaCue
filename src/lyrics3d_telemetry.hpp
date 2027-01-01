#pragma once

#include "host.hpp"
#include "lyrics3d_state.hpp"
#include "lyrics3d_warp.hpp"
#include <bit>
#include <initializer_list>
#include <limits>

namespace caption::lyrics3d {

namespace native {
inline constexpr uint64_t inVehicle=0xE2DA35F466854298ull;
inline constexpr uint64_t vehicle=0xE5D157829F6B52FEull;
inline constexpr uint64_t speed=0x5ACC207E04945AEFull;
inline constexpr uint64_t velocity=0x27306B56B7FA2D4Eull;
inline constexpr uint64_t cameraPos=0xF467A691A6ACDFDFull;
inline constexpr uint64_t cameraRot=0xA7D6A859FDAD2D4Aull;
inline constexpr uint64_t cameraFov=0x311391AF095691A5ull;
inline constexpr uint64_t firstPerson=0xE391F2AC5DB3E2CBull;
inline constexpr uint64_t gameplayCamera=0xB7CB1BED799F158Eull;
inline constexpr uint64_t fadedOut=0x20D007B80AB8D37Full;
inline constexpr uint64_t switching=0xAD6886E212DF34E0ull;
inline constexpr uint64_t loading=0x6F9A64F38E2B40A7ull;
inline constexpr uint64_t project=0x3374F13934AF2850ull;

inline bool invoke(const vise_host_api_v1& api,uint64_t hash,std::initializer_list<uint64_t> args,
                   vise_native_ctx_v1& ctx,uint32_t count=1){
    ctx={sizeof ctx,static_cast<uint32_t>(args.size())};
    std::copy(args.begin(),args.end(),ctx.args);
    return api.invoke_native&&api.invoke_native(api.ctx,hash,&ctx)==VISE_OK&&ctx.return_count>=count;
}
inline Vec3 vector(const vise_native_ctx_v1& ctx){
    return {std::bit_cast<float>(uint32_t(ctx.returns[0])),std::bit_cast<float>(uint32_t(ctx.returns[0]>>32)),
            std::bit_cast<float>(uint32_t(ctx.returns[1]))};
}
}

struct TelemetrySample {
    bool valid{},gameplayVisible{},inVehicle{},firstPerson{};
    float speedMps{};
    Vec3 velocity{};
    CameraBasis camera{};
};

inline TelemetrySample sampleTelemetry(const vise_host_api_v1& api,lc::Handle player){
    TelemetrySample sample;
    if(!player.a)return sample;
    vise_native_ctx_v1 ctx{};
    const auto boolean=[&](uint64_t hash,std::initializer_list<uint64_t> args,bool& value){
        if(!native::invoke(api,hash,args,ctx)||ctx.returns[0]>1)return false;
        value=ctx.returns[0]!=0;
        return true;
    };
    bool rendering{},faded{},switching{},loading{};
    if(!boolean(native::gameplayCamera,{},rendering)||!boolean(native::fadedOut,{},faded)||
       !boolean(native::switching,{},switching)||!boolean(native::loading,{},loading))return sample;
    sample.gameplayVisible=rendering&&!faded&&!switching&&!loading;
    if(!sample.gameplayVisible){sample.valid=true;return sample;}
    if(!boolean(native::inVehicle,{player.a,player.b,0,0,0},sample.inVehicle)||
       !boolean(native::firstPerson,{1,1,1},sample.firstPerson))return sample;
    auto entity=player;
    if(sample.inVehicle&&native::invoke(api,native::vehicle,{player.a,player.b,0},ctx,2)&&ctx.returns[0])
        entity={ctx.returns[0],ctx.returns[1]};
    if(!native::invoke(api,native::speed,{entity.a,entity.b},ctx))return sample;
    sample.speedMps=std::bit_cast<float>(uint32_t(ctx.returns[0]));
    if(!native::invoke(api,native::velocity,{entity.a,entity.b,uint64_t(uint32_t(-1))},ctx,2))return sample;
    sample.velocity=native::vector(ctx);
    if(!native::invoke(api,native::cameraPos,{},ctx,2))return sample;
    const auto pos=native::vector(ctx);
    if(!native::invoke(api,native::cameraRot,{2},ctx,2))return sample;
    const auto rot=native::vector(ctx);
    if(!native::invoke(api,native::cameraFov,{},ctx))return sample;
    const auto fov=std::bit_cast<float>(uint32_t(ctx.returns[0]));
    if(!pos.valid()||!rot.valid()||!std::isfinite(fov)||fov<=0||
       !std::isfinite(sample.speedMps)||!sample.velocity.valid())return sample;
    sample.camera=basisFromCamRotRad(pos,rot,fov);
    sample.valid=true;
    return sample;
}

inline ScreenQuad projectQuad(const vise_host_api_v1& api,const CameraBasis& cam,
                              const std::array<Vec3,4>& worldQuad,float vw,float vh){
    if(!(vw>0&&vh>0)||!std::isfinite(vw)||!std::isfinite(vh))return {};
    for(auto corner:worldQuad)
        if(!corner.valid()||!((corner-cam.pos).dot(cam.forward)>0.35f))return {};
    std::array<Point2,4> points{};
    for(size_t i=0;i<worldQuad.size();++i){
        const auto p=worldQuad[i];
        const uint64_t xy=uint64_t(std::bit_cast<uint32_t>(p.x))|(uint64_t(std::bit_cast<uint32_t>(p.y))<<32);
        float sx=std::numeric_limits<float>::quiet_NaN(),sy=sx;
        vise_native_ctx_v1 ctx{};
        if(!native::invoke(api,native::project,{xy,std::bit_cast<uint32_t>(p.z),uintptr_t(&sx),uintptr_t(&sy)},ctx)||
           ctx.returns[0]!=1)return {};
        points[i]={sx*vw,sy*vh};
        if(!std::isfinite(points[i].x)||!std::isfinite(points[i].y))return {};
    }
    return {points[0],points[1],points[2],points[3],true};
}

enum class RouteDecision { FallbackRegular, Render3D, Suppress };

inline RouteDecision decideRoute(const Config& cfg,bool inVehicle,bool isCarRadio,bool gameplayVisible){
    if(!cfg.enabled)return RouteDecision::FallbackRegular;
    if(!gameplayVisible)return RouteDecision::Suppress;
    if(!cfg.carRadioOnly||(inVehicle&&isCarRadio))return RouteDecision::Render3D;
    return cfg.fallbackOutsideCar?RouteDecision::FallbackRegular:RouteDecision::Suppress;
}

}
