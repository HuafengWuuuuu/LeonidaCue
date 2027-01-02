#pragma once

#include "host.hpp"
#include "lyrics3d_state.hpp"
#include "lyrics3d_warp.hpp"
#include <bit>
#include <initializer_list>

namespace caption::lyrics3d {

namespace native {
inline constexpr uint64_t inVehicle=0xE2DA35F466854298ull;
inline constexpr uint64_t localPlayerRadioOn=0x5B3F2FC4B516FABCull; // AUDIO::_GET_LOCAL_PLAYER_RADIO_IS_ON
inline constexpr uint64_t vehicle=0xE5D157829F6B52FEull;
inline constexpr uint64_t speed=0x5ACC207E04945AEFull;
inline constexpr uint64_t velocity=0x27306B56B7FA2D4Eull;
inline constexpr uint64_t entityForward=0xA44F6468DBED263Full;
inline constexpr uint64_t entityCoords=0x6C660BB25792A0F9ull;
inline constexpr uint64_t cameraPos=0xF467A691A6ACDFDFull;
inline constexpr uint64_t cameraRot=0xA7D6A859FDAD2D4Aull;
inline constexpr uint64_t cameraFov=0x311391AF095691A5ull;
inline constexpr uint64_t firstPerson=0xE391F2AC5DB3E2CBull;
inline constexpr uint64_t gameplayCamera=0xB7CB1BED799F158Eull;
inline constexpr uint64_t fadedOut=0x20D007B80AB8D37Full;
inline constexpr uint64_t switching=0xAD6886E212DF34E0ull;
inline constexpr uint64_t loading=0x6F9A64F38E2B40A7ull;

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

// Bit order in lyrics3d_telemetry's attempted result masks.
enum class TelemetryNative : uint8_t {
    gameplayCamera, fadedOut, switching, loading, inVehicle, firstPerson,
    localPlayerRadioOn, vehicle, speed, velocity, entityForward,
    cameraPos, cameraRot, cameraFov, entityCoords
};

struct TelemetryNativeResults {
    uint32_t succeeded{},failed{};
    static constexpr uint32_t bit(TelemetryNative call){return 1u<<unsigned(call);}
    bool record(TelemetryNative call,bool ok){
        (ok?succeeded:failed)|=bit(call);
        return ok;
    }
};

struct TelemetrySample {
    bool valid{},gameplayVisible{},inVehicle{},firstPerson{};
    bool localPlayerRadioOn{};
    float speedMps{};
    Vec3 velocity{},entityForward{},entityPos{};
    CameraBasis camera{};

    bool personalRadioActive() const { return inVehicle||localPlayerRadioOn; }
};

struct TelemetryNeeds {
    bool portableRadio=true,entityForward=true,entityPosition=true,requireVehicleState=false;
};

inline TelemetrySample sampleTelemetry(const vise_host_api_v1& api,lc::Handle player,TelemetryNeeds needs={},
                                       TelemetryNativeResults* results=nullptr){
    using enum TelemetryNative;
    TelemetrySample sample;
    if(!player.a)return sample;
    vise_native_ctx_v1 ctx{};
    const auto record=[&](TelemetryNative call,bool ok){return results?results->record(call,ok):ok;};
    const auto boolean=[&](TelemetryNative call,uint64_t hash,std::initializer_list<uint64_t> args,bool& value){
        if(!record(call,native::invoke(api,hash,args,ctx)&&ctx.returns[0]<=1))return false;
        value=ctx.returns[0]!=0;
        return true;
    };
    const auto vector=[&](TelemetryNative call,uint64_t hash,std::initializer_list<uint64_t> args,Vec3& value){
        if(!native::invoke(api,hash,args,ctx,2))return record(call,false);
        const auto decoded=native::vector(ctx);
        if(!record(call,decoded.valid()))return false;
        value=decoded;
        return true;
    };
    bool rendering{},faded{},playerSwitching{},isLoading{};
    if(!boolean(gameplayCamera,native::gameplayCamera,{},rendering)||
       !boolean(fadedOut,native::fadedOut,{},faded)||
       !boolean(switching,native::switching,{},playerSwitching)||
       !boolean(loading,native::loading,{},isLoading))return sample;
    sample.gameplayVisible=rendering&&!faded&&!playerSwitching&&!isLoading;
    if(!sample.gameplayVisible){sample.valid=true;return sample;}
    if(!boolean(inVehicle,native::inVehicle,{player.a,player.b,0,0,0},sample.inVehicle)&&
       (needs.portableRadio||needs.requireVehicleState))
        return sample;
    boolean(firstPerson,native::firstPerson,{1,1,1},sample.firstPerson);
    if(needs.portableRadio&&!sample.inVehicle)
        boolean(localPlayerRadioOn,native::localPlayerRadioOn,{},sample.localPlayerRadioOn);
    auto entity=player;
    if(sample.inVehicle&&record(vehicle,native::invoke(api,native::vehicle,{player.a,player.b,0},ctx,2)&&ctx.returns[0]))
        entity={ctx.returns[0],ctx.returns[1]};
    const bool hasSpeed=native::invoke(api,native::speed,{entity.a,entity.b},ctx);
    const auto speedMps=std::bit_cast<float>(uint32_t(ctx.returns[0]));
    if(record(speed,hasSpeed&&std::isfinite(speedMps)))sample.speedMps=speedMps;
    vector(velocity,native::velocity,{entity.a,entity.b,uint64_t(uint32_t(-1))},sample.velocity);
    if(needs.entityForward&&vector(entityForward,native::entityForward,{entity.a,entity.b},sample.entityForward))
        sample.entityForward=sample.entityForward.normalized();
    Vec3 pos,rot;
    if(!vector(cameraPos,native::cameraPos,{},pos)||!vector(cameraRot,native::cameraRot,{2},rot))return sample;
    const bool hasFov=native::invoke(api,native::cameraFov,{},ctx);
    const auto fov=std::bit_cast<float>(uint32_t(ctx.returns[0]));
    if(!record(cameraFov,hasFov&&std::isfinite(fov)&&fov>0&&fov<180))return sample;
    sample.camera=basisFromCamRotRad(pos,rot,fov);
    sample.entityPos=pos;
    Vec3 coords;
    if(needs.entityPosition&&vector(entityCoords,native::entityCoords,{entity.a,entity.b,1},coords)&&coords!=Vec3{})
        sample.entityPos=coords;
    sample.valid=true;
    return sample;
}

inline ScreenQuad projectQuad(const vise_host_api_v1&,const CameraBasis& cam,
                              const std::array<Vec3,4>& worldQuad,float vw,float vh){
    if(!(vw>0&&vh>0)||!std::isfinite(vw)||!std::isfinite(vh))return {};
    if(!(cam.fovDeg>0&&cam.fovDeg<180))return {};
    const float tanHalfV=std::tan(cam.fovDeg*0.5f*(std::numbers::pi_v<float>/180.0f));
    const float tanHalfH=tanHalfV*(vw/vh);
    std::array<Point2,4> points{};
    for(size_t i=0;i<worldQuad.size();++i){
        const Vec3 rel=worldQuad[i]-cam.pos;
        const float z=rel.dot(cam.forward);
        if(z<=0.35f||!std::isfinite(z))return {};
        const float sx=(0.5f+0.5f*(rel.dot(cam.right)/(z*tanHalfH)))*vw;
        const float sy=(0.5f-0.5f*(rel.dot(cam.up)/(z*tanHalfV)))*vh;
        if(!std::isfinite(sx)||!std::isfinite(sy))return {};
        points[i]={sx,sy};
    }
    return {points[0],points[1],points[2],points[3],true};
}

enum class RouteDecision { FallbackRegular, Render3D, Suppress };

inline RouteDecision decideRoute(const Config& cfg,bool personalRadioActive,bool nearReceiver,
                                 bool gameplayVisible,bool inVehicle){
    if(!cfg.enabled)return RouteDecision::FallbackRegular;
    if(!gameplayVisible)return RouteDecision::Suppress;
    if(cfg.vehicleOnly){
        if(inVehicle&&(!cfg.carRadioOnly||nearReceiver))return RouteDecision::Render3D;
        return cfg.fallbackOutsideCar?RouteDecision::FallbackRegular:RouteDecision::Suppress;
    }
    if(!cfg.carRadioOnly||(personalRadioActive&&nearReceiver))return RouteDecision::Render3D;
    return cfg.fallbackOutsideCar?RouteDecision::FallbackRegular:RouteDecision::Suppress;
}

}
