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
#include "../../src/fonts.hpp"

#include <cassert>
#include <iostream>
#include <limits>

namespace lyrics3d_integration_tests {

using namespace caption;
using namespace caption::lyrics3d;
using caption::lyrics3d::State;

struct Host {
    lc::Handle player{101,102},vehicle{201,202};
    bool inVehicle=true,firstPerson=true,rendering=true,missingInVehicle{};
    bool localPlayerRadioOn{},missingLocalPlayerRadio{};
    bool faded{},switching{},loading{},missingVehicle{},brokenCamera{},missingFirstPerson{};
    bool missingForward{},nanForward{},missingCoords{},nanCoords{},zeroCoords{};
    bool cutscene{},cinematic{},cinematicIdle{};
    std::optional<float> groundZ;
    unsigned groundProbes{};
    uint64_t failingNative{};
    unsigned calls{};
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
        if(hash==host.failingNative)return VISE_ERR_UNAVAILABLE;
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
            arguments({host.player.a,host.player.b,0,0,0});
            if(host.missingInVehicle)return VISE_ERR_UNAVAILABLE;
            scalar(host.inVehicle);break;
        case 0x5B3F2FC4B516FABCull:
            arguments({});
            if(host.missingLocalPlayerRadio)return VISE_ERR_UNAVAILABLE;
            scalar(host.localPlayerRadioOn);break;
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
        case 0xA44F6468DBED263Full:
            arguments({entity.a,entity.b});
            if(host.missingForward)return VISE_ERR_UNAVAILABLE;
            if(host.nanForward)vector(0,std::numeric_limits<float>::quiet_NaN(),0);
            else if(entity==host.vehicle)vector(0,3,4);
            else vector(5,0,0);
            break;
        case 0x6C660BB25792A0F9ull:
            arguments({entity.a,entity.b,1});
            if(host.missingCoords)return VISE_ERR_UNAVAILABLE;
            if(host.nanCoords)vector(0,std::numeric_limits<float>::quiet_NaN(),0);
            else if(host.zeroCoords)vector(0,0,0);
            else if(entity==host.vehicle)vector(7,8,9);
            else vector(-3,4,5);
            break;
        case 0xF467A691A6ACDFDFull:
            arguments({});vector(1.f,2.f,3.f);break;
        case 0xA7D6A859FDAD2D4Aull:
            arguments({2});
            if(host.brokenCamera)return VISE_ERR_UNAVAILABLE;
            vector(0.f,0.f,std::numbers::pi_v<float>*.5f);break;
        case 0x311391AF095691A5ull:
            arguments({});scalar(std::bit_cast<uint32_t>(75.f));break;
        case 0xE391F2AC5DB3E2CBull:
            arguments({1,1,1});
            if(host.missingFirstPerson)return VISE_ERR_UNAVAILABLE;
            scalar(host.firstPerson);break;
        case 0xB7CB1BED799F158Eull:
            arguments({});scalar(host.rendering);break;
        case 0x20D007B80AB8D37Full:
            arguments({});scalar(host.faded);break;
        case 0xAD6886E212DF34E0ull:
            arguments({});scalar(host.switching);break;
        case 0x6F9A64F38E2B40A7ull:
            arguments({});scalar(host.loading);break;
        case 0x5729033625EDA6F2ull:
            arguments({});scalar(host.cutscene);break;
        case 0xCE552407408387F8ull:
            arguments({});scalar(host.cinematic);break;
        case 0x7A1B32DF74B52D9Aull:
            arguments({});scalar(host.cinematicIdle);break;
        case 0x13D4BE90ACAD1FDAull:
            arguments({});vector(7.f,-13.f,9.f);break;
        case 0x7A22D9359FD97A42ull:
            arguments({2});vector(0.f,.5f,0.f);break;
        case 0xE1AF7095FB508868ull:
            arguments({});scalar(std::bit_cast<uint32_t>(52.f));break;
        case native::groundZAndNormal: {
            assert(call->arg_count==4&&call->args[2]&&call->args[3]==0);
            ++host.groundProbes;
            if(host.groundZ)*reinterpret_cast<float*>(uintptr_t(call->args[2]))=*host.groundZ;
            scalar(host.groundZ.has_value());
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
    assert((sample.entityForward==Vec3{0,.6f,.8f}));
    assert((sample.entityPos==Vec3{7,8,9}));
    assert(sample.camera.fovDeg==75.f&&(sample.camera.pos==Vec3{1.f,2.f,3.f}));
    assert(std::abs(sample.camera.forward.x+1.f)<1e-5f);
    assert(std::abs(sample.camera.forward.dot(sample.camera.right))<1e-5f);
    host.missingVehicle=true;
    sample=sampleTelemetry(host.api,host.player);
    assert(sample.speedMps==1.25f&&(sample.entityForward==Vec3{1,0,0}));
    assert((sample.entityPos==Vec3{-3,4,5}));
    host.inVehicle=host.firstPerson=false;
    sample=sampleTelemetry(host.api,host.player);
    assert(sample.valid&&!sample.inVehicle&&!sample.firstPerson&&sample.speedMps==1.25f);
    assert((sample.entityPos==Vec3{-3,4,5}));
    const auto beforeMinimal=host.calls;
    const auto minimal=sampleTelemetry(host.api,host.player,{false,false,false});
    const auto minimalCalls=host.calls-beforeMinimal;
    sample=sampleTelemetry(host.api,host.player);
    assert(host.calls-beforeMinimal==2*minimalCalls+3);
    assert(minimal.valid&&minimal.gameplayVisible&&minimal.speedMps==sample.speedMps&&
           minimal.velocity==sample.velocity&&minimal.camera.pos==sample.camera.pos);
    for(auto flag:{&Host::missingCoords,&Host::nanCoords,&Host::zeroCoords}){
        host.*flag=true;
        sample=sampleTelemetry(host.api,host.player);
        assert(sample.valid&&!sample.hasEntityPos&&!sample.entityPosition());
        host.*flag=false;
    }
    for(auto flag:{&Host::missingForward,&Host::nanForward}){
        host.*flag=true;
        sample=sampleTelemetry(host.api,host.player);
        assert(sample.valid&&sample.entityForward==Vec3{});
        host.*flag=false;
    }
    for(auto flag:{&Host::faded,&Host::switching,&Host::loading,&Host::cutscene}){
        host.*flag=true;
        sample=sampleTelemetry(host.api,host.player);
        assert(sample.valid&&!sample.gameplayVisible&&sample.protectedView());
        host.*flag=false;
    }
    TelemetryNativeResults masks;
    host.missingFirstPerson=true;
    sample=sampleTelemetry(host.api,host.player,{},&masks);
    assert(sample.valid&&sample.gameplayVisible&&!sample.firstPerson);
    assert(masks.failed==TelemetryNativeResults::bit(TelemetryNative::firstPerson));
    assert(masks.succeeded&TelemetryNativeResults::bit(TelemetryNative::cameraFov));
    masks={};
    host.brokenCamera=true;
    assert(!sampleTelemetry(host.api,host.player,{},&masks).valid);
    assert(masks.failed&TelemetryNativeResults::bit(TelemetryNative::cameraRot));
    assert(!(masks.succeeded&TelemetryNativeResults::bit(TelemetryNative::cameraFov)));
}

void cinematicRoutes(){
    using enum RouteDecision;
    using enum TelemetryNative;
    constexpr auto bit=TelemetryNativeResults::bit;
    constexpr auto gameplay=bit(cameraPos)|bit(cameraRot)|bit(cameraFov);
    constexpr auto final=bit(finalCameraPos)|bit(finalCameraRot)|bit(finalCameraFov);
    Host host;
    Config cfg{.enabled=true};
    auto scope=MusicAudioScope::All;
    TelemetryNativeResults masks;
    TelemetrySample sample;
    const auto route=[&]{
        masks={};
        sample=sampleTelemetry(host.api,host.player,{
            .portableRadio=false,.entityForward=false,.entityPosition=false,.cinematicMode=cfg.cinematicMode
        },&masks);
        return decideRoute(cfg,scope,sample);
    };

    host.rendering=false;
    for(auto flag:{&Host::cinematic,&Host::cinematicIdle}){
        host.*flag=true;
        assert(route()==Render3D&&sample.cameraSource==CameraSource::CinematicFinal);
        assert((sample.camera.pos==Vec3{7,-13,9})&&sample.camera.fovDeg==52.f);
        assert((sample.camera.forward==Vec3{0,1,0})&&sample.camera.up.x>.4f);
        assert(sample.hasEntityPos&&sample.cinematicAnchor()&&(sample.entityForward==Vec3{0,.6f,.8f}));
        assert((masks.succeeded&final)==final&&!(masks.succeeded&gameplay));
        host.*flag=false;
        assert(route()==Suppress);
    }

    host.cinematic=true;
    for(auto flag:{&Host::missingCoords,&Host::nanCoords,&Host::zeroCoords,&Host::missingForward,&Host::nanForward}){
        host.*flag=true;
        assert(route()==Suppress&&sample.cameraSource==CameraSource::None&&!sample.cinematicAnchor());
        host.*flag=false;
    }
    scope=MusicAudioScope::Personal;
    host.inVehicle=false;
    assert(route()==FallbackRegular);
    cfg.fallbackOutsideCar=false;
    assert(route()==Suppress);
    cfg.cinematicMode=CinematicFallback2D;
    host.failingNative=native::finalCameraRot;
    host.brokenCamera=true;
    assert(route()==FallbackRegular&&!(masks.succeeded&(gameplay|final))&&!masks.failed);
    cfg.cinematicMode=CinematicHide;
    assert(route()==Suppress&&!(masks.succeeded&(gameplay|final)));
    for(auto protection:{&Host::faded,&Host::switching,&Host::loading,&Host::cutscene}){
        host.*protection=true;
        for(auto mode:{CinematicContinue3D,CinematicFallback2D,CinematicHide}){
            cfg.cinematicMode=mode;
            assert(route()==Suppress&&sample.protectedView()&&!(masks.succeeded&(gameplay|final)));
        }
        host.*protection=false;
    }

    cfg.cinematicMode=CinematicContinue3D;
    scope=MusicAudioScope::All;
    host.brokenCamera=false;
    for(auto hash:{native::cutscenePlaying,native::cinematicRendering,native::cinematicIdleRendering,
                   native::finalCameraPos,native::finalCameraRot,native::finalCameraFov}){
        host.failingNative=hash;
        assert(route()==Suppress&&masks.failed&&!(masks.succeeded&gameplay));
        host.rendering=true;
        assert(route()==Render3D&&masks.failed&&sample.cameraSource==CameraSource::Gameplay);
        assert((sample.camera.pos==Vec3{1,2,3})&&sample.camera.fovDeg==75.f);
        assert((masks.succeeded&gameplay)==gameplay);
        host.rendering=false;
    }
    host.failingNative=0;
    host.cinematic=false;
    host.rendering=true;
    assert(route()==Render3D&&sample.cameraSource==CameraSource::Gameplay&&!(masks.succeeded&final));
}

#ifdef LC_LAYOUT_LYRICS3D_TESTS
void glowClockSampling(){
    struct Clock {unsigned calls{},hour=22;} clock;
    vise_host_api_v1 api{};
    api.ctx=&clock;
    api.invoke_native=[](void* ctx,uint64_t hash,vise_native_ctx_v1* query)->vise_status_t{
        assert(hash==0x3D4E6E6637D30DF7ull&&query->arg_count==0);
        auto& clock=*static_cast<Clock*>(ctx);
        ++clock.calls;
        query->return_count=1;query->returns[0]=clock.hour;
        return VISE_OK;
    };
    CaptionDisplay display;
    auto& type=display.anchors[3].lyrics3dStyle.type;
    type.glowStrength=65;
    display.sampleGlowClock(&api,1000);
    assert(clock.calls==0);
    type.glowNightOnly=true;
    display.sampleGlowClock(&api,1050);
    display.sampleGlowClock(&api,2000);
    assert(clock.calls==1);
    clock.hour=13;
    display.sampleGlowClock(&api,2050);
    assert(clock.calls==2);
    type.glowNightOnly=false;
    display.sampleGlowClock(&api,4000);
    assert(clock.calls==2);
}

void liveSampling(){
    Host host;
    host.api.emit_event=[](void*,vise_str_view_t,vise_str_view_t,uint32_t)->vise_status_t{return VISE_OK;};
    // The layout test already uses most of the default Windows test stack.
    const auto runtime=std::make_unique<lc::Live>(&host.api);
    auto& live=*runtime;
    live.ui=std::make_unique<NativeDialogue>(&host.api);
    auto& anchor=live.ui->display.anchors[3];
    anchor.lyrics3d.enabled=true;
    anchor.lyrics3DAudioScope=MusicAudioScope::Personal;
    anchor.lyrics3d.fallbackOutsideCar=true;
    anchor.mode(1);
    std::vector<NativeDialogue::Ticket*> options;
    live.playback.update(host.player,1,1);
    live.trace.now=lc::us()/1000;
    const auto tick=[&]{
        live.trace.now+=20;
        live.tickDialogue(options,live.trace.now);
    };
    tick();
    assert(host.calls==0);

    live.lyrics3d=std::make_unique<lc::Live::Lyrics3DLive>();
    live.lyrics3d->player=host.player;
    live.lyrics3d->nearReceiver=true;
    live.lyrics3d->refreshed=lc::us()/1000;
    live.lyrics3d->world.spawn(41,5,CameraBasis{},Vec3{},anchor.lyrics3d);
    tick();
    assert(host.calls>0&&live.lyrics3d);
    live.clearLyrics3D();

    auto* image=static_cast<uint8_t*>(VirtualAlloc(nullptr,0xb000000,MEM_RESERVE,PAGE_READWRITE));
    assert(image);
    uint8_t manager[0x118]{};
    FakeUI::prepareNative(*live.ui,image,manager);
    host.cinematic=true;
    host.rendering=false;
    host.failingNative=native::finalCameraRot;
    anchor.lyrics3d.cinematicMode=CinematicFallback2D;
    NativeDialogue::Ticket ticket;
    ticket.line={.token=42,.kind=3,.position=100,.end=3100,.text="A test lyric",.plain="A test lyric"};
    options.push_back(&ticket);
    const auto beforeCandidate=host.calls;
    tick();
    assert(host.calls>beforeCandidate&&live.ui->notified(42)&&!live.lyrics3d);
    options.clear();
    const auto beforeTail=host.calls;
    tick();
    assert(host.calls>beforeTail&&live.ui->notified(42));
    host.faded=true;
    tick();
    assert(!live.ui->notified(42));
    const auto afterTail=host.calls;
    tick();
    assert(host.calls==afterTail);
    assert(VirtualFree(image,0,MEM_RELEASE));
}
#endif

void projection(){
    Host host;
    constexpr CameraBasis camera{.fovDeg=90};
    std::array<Vec3,4> edge{{{9,5,1},{11,5,1},{11,5,-1},{9,5,-1}}};
    const auto quad=projectQuad(host.api,camera,edge,800,400);
    assert(quad.valid&&host.calls==0);
    assert(std::abs(quad.tl.x-760)<1e-4f&&std::abs(quad.tr.x-840)<1e-4f);
    assert(std::abs(quad.tl.y-160)<1e-4f&&std::abs(quad.bl.y-240)<1e-4f);
    WarpCache cache;
    const std::vector<uint8_t> solid(8*8*4,255);
    WarpSource source;
    source.prepare(solid,8,8);
    std::vector<uint8_t> pixels;
    const auto clipped=cache.warp(source,1,quad,800,400,pixels);
    assert(!clipped.empty&&std::abs(clipped.drawX-760)<1e-4f);
    assert(std::abs(clipped.drawX+clipped.drawW-800)<1e-4f&&clipped.texW<=41);
    const auto alphaAt=[&](int x,int y){return pixels[(size_t(y)*clipped.texW+x)*4+3];};
    assert(alphaAt(0,0)>0&&alphaAt(0,0)<255);
    assert(alphaAt(0,clipped.texH/2)<255&&alphaAt(clipped.texW-1,clipped.texH/2)==255);
    auto moved=quad;
    moved.tl.x+=.1f;
    assert(cache.warp(source,1,moved,800,400,pixels).reused);
    for(float depth:{-1.f,.35f,std::numeric_limits<float>::infinity(),
                    std::numeric_limits<float>::quiet_NaN()}){
        edge[2].y=depth;
        assert(!projectQuad(host.api,camera,edge,800,400).valid);
    }
    for(auto& vertex:edge){vertex.x+=100;vertex.y=5;}
    assert(!projectQuad(host.api,camera,edge,800,400).valid);
    assert(host.calls==0);

    Config cfg{.baseDistanceM=10,.spreadDeg=0,.heightRandomM=0,.baseHeightOffsetM=0,
                     .distanceRandomPct=0};
    State state;
    auto line=state.spawn(1,0,camera,{},cfg);
    const auto nearQuad=projectQuad(host.api,camera,quadWorld(line,300,100,1),800,400);
    line.pos.y=line.spawnDistance=20;
    const auto farQuad=projectQuad(host.api,camera,quadWorld(line,300,100,1),800,400);
    assert(nearQuad.valid&&farQuad.valid);
    assert(std::abs((nearQuad.tr.x-nearQuad.tl.x)-2*(farQuad.tr.x-farQuad.tl.x))<1e-4f);
    assert(std::abs((nearQuad.bl.y-nearQuad.tl.y)-2*(farQuad.bl.y-farQuad.tl.y))<1e-4f);
    const auto behind=basisFromCamRotRad({0,30,0},{0,0,std::numbers::pi_v<float>},90);
    const auto view=[&]{
        state.step(.016f,behind,0,{},cfg);
        return visibleQuadWorld(state.lines().front(),300,100,1,cfg);
    };
    const auto mirror=projectQuad(host.api,behind,*view(),800,400);
    assert(mirror.valid&&mirror.tl.x>mirror.tr.x);
    cfg.backsideMode=BacksideFlipReadable;
    const auto readable=projectQuad(host.api,behind,*view(),800,400);
    assert(readable.valid&&readable.tl.x==mirror.tr.x&&readable.tr.x==mirror.tl.x);
    cfg.backsideMode=BacksideHide;
    assert(!view());
}

TelemetrySample gameplaySample(bool radio,bool inVehicle,bool visible){
    return {.valid=true,.gameplayVisible=visible,.inVehicle=inVehicle,.localPlayerRadioOn=radio,
            .cameraSource=visible?CameraSource::Gameplay:CameraSource::None};
}

void independentAudioScopes(){
    using enum MusicAudioScope;
    using enum RouteDecision;
    const std::array scopes{All,Personal,VehicleOnly,HeadphonesOnly};
    const Config cfg{.enabled=true,.fallbackOutsideCar=true};
    Host host;
    for(int source=0;source<3;++source){
        host.inVehicle=source==0;
        host.localPlayerRadioOn=source==1;
        const std::array matches{true,source!=2,source==0,source==1};
        for(size_t i=0;i<scopes.size();++i)for(size_t j=0;j<scopes.size();++j){
            const auto sample=gameplaySample(host.localPlayerRadioOn,host.inVehicle,true);
            assert(decideRoute(cfg,scopes[j],sample)==(matches[j]?Render3D:FallbackRegular));
            host.calls=0;
            assert(allowsMusic2D(scopes[i],&host.api,host.player)==matches[i]);
            const unsigned expectedCalls=i==0?0u:(!host.inVehicle&&needsHeadphoneState(scopes[i])?2u:1u);
            assert(host.calls==expectedCalls);
        }
    }
    host.inVehicle=false;host.localPlayerRadioOn=true;
    auto sample=sampleTelemetry(host.api,host.player);
    host.calls=0;
    assert(allowsMusic2D(HeadphonesOnly,&host.api,host.player,&sample)&&host.calls==0);
}

void routes(){
    using enum RouteDecision;
    using enum MusicAudioScope;
    Host host;
    Config cfg;
    host.inVehicle=false;
    host.localPlayerRadioOn=host.missingLocalPlayerRadio=true;
    auto sample=sampleTelemetry(host.api,host.player);
    assert(sample.valid&&!sample.localPlayerRadioOn);
    assert(decideRoute(cfg,Personal,sample)==FallbackRegular);
    cfg.enabled=true;
    assert(decideRoute(cfg,Personal,sample)==FallbackRegular);
    cfg.fallbackOutsideCar=false;
    assert(decideRoute(cfg,HeadphonesOnly,sample)==Suppress);
    assert(decideRoute(cfg,All,sample)==Render3D);
    host.inVehicle=true;
    sample=sampleTelemetry(host.api,host.player);
    assert(sample.valid&&!sample.localPlayerRadioOn);
    assert(decideRoute(cfg,VehicleOnly,sample)==Render3D);
    assert(decideRoute(cfg,HeadphonesOnly,sample)==Suppress);
    assert(decideRoute(cfg,VehicleOnly,gameplaySample(true,true,false))==Suppress);
}

struct Canvas {
    unsigned creates{},updates{},draws{},destroys{};
    unsigned panoramaDraws{};
    uint32_t width{},height{};
    float alpha{},drawX{},drawWidth{};
    std::vector<uint8_t> pixels;
    std::vector<bool> allocated{false};
    std::vector<std::pair<uint32_t,uint32_t>> dimensions{{}};
    std::vector<float> drawAlphas;
    std::vector<uint32_t> drawIds;
    std::vector<std::vector<uint8_t>> texturePixels{{}};
    std::vector<std::string> bottomTexts;
    bool captureTextures{};
    bool failUpload{},failNextDraw{};

    CanvasApi api(){
        CanvasApi out{};
        out.size=sizeof(out);
        out.ctx=this;
        out.create=[](void* ctx,uint32_t w,uint32_t h){
            auto& canvas=*static_cast<Canvas*>(ctx);
            canvas.width=w;canvas.height=h;
            canvas.allocated.push_back(true);
            canvas.dimensions.emplace_back(w,h);
            if(canvas.captureTextures)canvas.texturePixels.emplace_back();
            return ++canvas.creates;
        };
        out.update=[](void* ctx,uint32_t id,const uint8_t* pixels,size_t count,uint32_t pitch){
            auto& canvas=*static_cast<Canvas*>(ctx);
            const auto [w,h]=canvas.dimensions[id];
            assert(canvas.allocated[id]&&pitch==w*4&&count==size_t(pitch)*h);
            canvas.width=w;canvas.height=h;
            ++canvas.updates;
            Sleep(1);
            canvas.pixels.assign(pixels,pixels+count);
            if(canvas.captureTextures)canvas.texturePixels[id]=canvas.pixels;
            return int(!canvas.failUpload);
        };
        out.draw=[](void* ctx,uint32_t id,float x,float,float w,float h,float,float,float,float alpha){
            auto& canvas=*static_cast<Canvas*>(ctx);
            assert(canvas.allocated[id]&&w>0&&h>0);
            if(std::exchange(canvas.failNextDraw,false))return 0;
            ++canvas.draws;
            if(canvas.dimensions[id]==std::pair<uint32_t,uint32_t>{1024,256})++canvas.panoramaDraws;
            canvas.drawAlphas.push_back(alpha);
            if(canvas.captureTextures)canvas.drawIds.push_back(id);
            canvas.alpha=alpha;
            canvas.drawX=x;
            canvas.drawWidth=w;
            return 1;
        };
        out.destroy=[](void* ctx,uint32_t id){
            auto& canvas=*static_cast<Canvas*>(ctx);
            assert(canvas.allocated[id]);
            canvas.allocated[id]=false;
            if(canvas.captureTextures)canvas.texturePixels[id].clear();
            ++canvas.destroys;
        };
        return out;
    }
};

#ifdef LC_LAYOUT_LYRICS3D_TESTS
void revealAndFolia(){
    using lyrics::LyricRevealMode;
    CaptionDisplay display;
    auto& anchor=display.anchors[3];
    auto& look=anchor.lyrics3dStyle;
    look.primaryTrack=PrimaryTrack::ChineseFirst;
    look.opacity=100;
    look.originalStyle.opacity=100;
    look.originalStyle.ink=2;
    look.triState.waiting.opacity=0.f;
    look.triState.active.opacity=1.f;
    look.triState.passed.opacity=1.f;
    cue::Choice cue{.token=451,.kind=3,.start=100,.end=3100,.text="Alpha bravo charlie delta echo",
                    .original="One two three four five",.observedMs=1000,.playing=true};
    const auto formatted=[&]{return display.formatLyrics3D(cue,5000);};
    const auto classic=formatted();
    assert(classic.originalAt&&classic.bottomTranslation.empty()&&!classic.firstOriginal);

    const CameraBasis camera{{0,0,0},{0,1,0},{1,0,0},{0,0,1},70.f};
    const ScreenQuad quad{{120,180},{680,180},{680,335},{120,335},true};
    Lyrics3DItem item{cue.token,std::make_shared<const Line>(*toLine(classic)),quad,1.f,1000};
    item.worldPos={0,9,0};
    item.hasBasis=true;
    item.lockedPlane=LineInstance{.token=cue.token,.pos=item.worldPos,.planeRight=item.planeRight,
        .planeUp=item.planeUp,.planeNormal=item.planeNormal,.placementLocked=true};
    Canvas canvas;
    const auto api=canvas.api();
    Lyrics3DRenderer renderer;
    const auto paint=[&](uint64_t now,RenderBudget budget=RenderBudget{},const vise_draw_api_v1* hud=nullptr){
        item.observedMs=now;
        canvas.drawAlphas.clear();
        HudStats stats;
        const auto metrics=renderer.paint(api,std::span(&item,1),anchor,800,600,now,&stats,&camera,nullptr,nullptr,budget,hud);
        assert(stats.drawCalls3D<=budget.maxDrawCalls&&stats.warpPixels3D<=budget.maxWarpPixels&&
               stats.uploadBytes3D<=budget.maxUploadBytes);
        return metrics;
    };
    const auto plain=paint(1000).sources[0];
    auto regular=canvas.pixels;
    for(auto mode:{LyricRevealMode::Char,LyricRevealMode::Word}){
        look.revealMode=mode;
        const auto waiting=paint(1000).sources[0];
        assert(waiting.token==cue.token&&waiting.drawn&&canvas.pixels!=regular);
        const auto first=canvas.pixels;
        const auto progressing=paint(1800).sources[0];
        assert(progressing.drawn&&canvas.pixels!=first&&waiting.width==progressing.width&&waiting.height==progressing.height);
        look.allowEstimatedFallback=false;
        const auto fallback=paint(1800).sources[0];
        assert(fallback.drawn&&fallback.height==plain.height&&canvas.pixels==regular);
        look.allowEstimatedFallback=true;
    }
    struct Bottom {
        float y{},opacity{};
        std::string text;
        int draws{};
    } bottom;
    vise_draw_api_v1 hud{};
    hud.size=sizeof(hud);
    hud.viewport_width=800;hud.viewport_height=600;
    hud.ctx=&bottom;
    hud.measure_text_px=[](void*,vise_str_view_t,float,int32_t,float* w,float* h){*w=220;*h=20;};
    hud.draw_text_px=[](void* ctx,float x,float y,vise_str_view_t text,float,int32_t,float,float,float,float alpha,int32_t align){
        auto& bottom=*static_cast<Bottom*>(ctx);
        assert(x==400.f&&align==VISE_TEXT_ALIGN_CENTER);
        bottom.text.assign(text.data,text.len);bottom.y=y;bottom.opacity=alpha;++bottom.draws;
    };
    look.triState.waiting.opacity=.56f;
    for(auto style:{Lyrics3DStyleId::Luminous3D,Lyrics3DStyleId::Partita3D}){
        renderer.clear(api);
        anchor.lyrics3d.styleId=style;
        look.wordPresentation=Lyrics3DWordPresentation::Spatial;
        assert(anchor.lyricPolicy(true).primary==PrimaryTrack::OriginalFirst);
        const auto row=formatted();
        assert(row.firstOriginal&&!row.originalAt&&row.text==cue.original&&row.bottomTranslation==cue.text);
        item.line=std::make_shared<const Line>(*toLine(row));
        const int before=bottom.draws;
        auto metrics=paint(1100,{},&hud);
        assert(metrics.sources[0].drawn&&bottom.draws==before);
        for(uint64_t now:{1150,1200,1250,1300})metrics=paint(now,{},&hud);
        assert(canvas.drawAlphas.size()==5&&bottom.draws>before&&bottom.y>500.f&&bottom.opacity>.9f&&bottom.text==cue.text);
        assert(metrics.sources[0].drawn&&metrics.sources[1].drawn);
        RenderBudget reduced{.maxDrawCalls=3};
        metrics=paint(1350,reduced,&hud);
        assert(metrics.sources[0].drawn&&canvas.drawAlphas.size()==3);
        const float mix=canvas.drawAlphas[0];
        for(uint64_t now:{1400,1450,1500})metrics=paint(now,reduced,&hud);
        assert(canvas.drawAlphas.size()==1&&canvas.drawAlphas[0]>mix&&metrics.sources[0].drawn);
        item.fading=true;
        paint(1550,reduced,&hud);
        paint(1650,reduced,&hud);
        assert(bottom.opacity>0&&bottom.opacity<.9f);
        const int faded=bottom.draws;
        paint(1800,reduced,&hud);
        assert(bottom.draws==faded);
        item.fading=false;
        look.maxWordSlots=4;
        paint(1850,{},&hud);
        paint(1900,{},&hud);
        assert(canvas.drawAlphas.size()==1);
        look.maxWordSlots=12;
    }
    cue.original.clear();
    assert(formatted().text==cue.text&&formatted().bottomTranslation.empty());
    cue.original=cue.text;
    assert(formatted().text==cue.text&&formatted().bottomTranslation.empty());
    cue.original="Different source";
    anchor.lyrics3d.styleId=Lyrics3DStyleId::Classic3D;
    assert(anchor.lyricPolicy(true).primary==PrimaryTrack::ChineseFirst&&formatted().originalAt);
    assert(look.primaryTrack==PrimaryTrack::ChineseFirst&&anchor.primaryTrack==PrimaryTrack::OriginalFirst);
    renderer.clear(api);
}

void spatialRevealAndBands(){
    using lyrics::LyricRevealMode;
    struct Raster : Layer::RasterSource {
        Bitmap bitmap;
        bool originalWord{};
        std::optional<Layer::RasterResult> get(const Line&,float,int,int,const TypefaceBinding&)override{return {};}
        std::optional<Layer::RasterResult> getWarp(const Line& line,float px,int limit,int align,
                const TypefaceBinding& font,Layer::WarpStyle style)override{
            if(line.text==L"One"){
                assert(line.firstOriginal&&line.mainStyle&&line.mainStyle->scale==125&&
                       line.mainStyle->weight==800&&line.mainStyle->outline==4);
                originalWord=true;
            }
            return Layer::rasterizeWarp(bitmap,line,px,limit,align,font,style,nullptr);
        }
    } raster;
    Anchor anchor;
    anchor.titleStyle.customInkRgb=0xff00ff;
    auto& look=anchor.lyrics3dStyle;
    look.opacity=100;
    look.backdrop=0;
    look.originalStyle={125,100,800,2,4,0x00ff00};
    look.wordPresentation=Lyrics3DWordPresentation::Spatial;
    look.triState.waiting.colorRgb=0x0000ff;
    look.triState.waiting.opacity=.56f;
    look.triState.active.colorRgb=look.triState.passed.colorRgb=0xff0000;
    auto text=std::make_shared<Line>(Line{
        .token=55,.text=L"Song title\nOne two three four five",.prefix=10,.next=L"Next verse",
        .music=true,.firstOriginal=true,.nextFirstOriginal=true,.clock={100,100,3300,1000,true}});
    const CameraBasis camera{{0,0,0},{0,1,0},{1,0,0},{0,0,1},70.f};
    const ScreenQuad quad{{100,100},{700,100},{700,350},{100,350},true};
    Lyrics3DItem item{text->token,text,quad,1.f,1000};
    item.worldPos={0,9,0};
    item.hasBasis=true;
    item.lockedPlane=LineInstance{.token=item.token,.pos=item.worldPos,.planeRight=item.planeRight,
        .planeUp=item.planeUp,.planeNormal=item.planeNormal,.placementLocked=true};
    Canvas canvas;
    canvas.captureTextures=true;
    const auto api=canvas.api();
    Lyrics3DRenderer renderer;
    const auto paint=[&](uint64_t now,RenderBudget budget=RenderBudget{}){
        item.observedMs=now;
        canvas.drawIds.clear();
        HudStats stats;
        const auto metrics=renderer.paint(api,std::span(&item,1),anchor,800,600,now,&stats,&camera,nullptr,&raster,budget);
        assert(metrics.sources[0].token==item.token&&metrics.sources[0].drawn);
        assert(stats.drawCalls3D<=budget.maxDrawCalls&&stats.warpPixels3D<=budget.maxWarpPixels&&
               stats.uploadBytes3D<=budget.maxUploadBytes);
    };
    const auto hasColor=[&](uint32_t id,bool r,bool g,bool b){
        const auto& pixels=canvas.texturePixels[id];
        for(size_t i=0;i<pixels.size();i+=4){
            if(pixels[i+3]>40&&(r?pixels[i]>150:pixels[i]<45)&&
               (g?pixels[i+1]>150:pixels[i+1]<45)&&(b?pixels[i+2]>150:pixels[i+2]<45))return true;
        }
        return false;
    };
    const auto assertAccessories=[&](uint32_t id){
        assert(hasColor(id,true,false,true)&&hasColor(id,false,true,false));
    };
    for(auto style:{Lyrics3DStyleId::Luminous3D,Lyrics3DStyleId::Partita3D}){
        anchor.lyrics3d.styleId=style;
        for(auto mode:{LyricRevealMode::Word,LyricRevealMode::Char}){
            look.revealMode=mode;
            raster.originalWord=false;
            unsigned mixedFrames=0;
            for(uint64_t now=1000;now<=1880;now+=80){
                paint(now);
                if(now<1320)continue;
                assert(canvas.drawIds.size()==6&&raster.originalWord);
                assertAccessories(canvas.drawIds.front());
                const bool mixed=std::any_of(canvas.drawIds.begin()+1,canvas.drawIds.end(),[&](uint32_t id){
                    return hasColor(id,true,false,false)&&hasColor(id,false,false,true);
                });
                mixedFrames+=mixed;
            }
            assert(mode==LyricRevealMode::Char?mixedFrames>=2:mixedFrames==0);
            for(uint64_t now:{1960,2040,2120,2200})paint(now,RenderBudget{.maxDrawCalls=1});
            assert(canvas.drawIds.size()==1);
            assertAccessories(canvas.drawIds.front());
            renderer.clear(api);
        }
    }
}

void panoramaWithoutFloatingLyrics(){
    Host host;
    host.inVehicle=false;
    host.brokenCamera=true;
    Canvas canvas;
    const auto api=canvas.api();
    vise_draw_api_v1 draw{};
    draw.size=sizeof draw;
    draw.ctx=api.ctx;
    draw.viewport_width=800;
    draw.viewport_height=600;
    draw.create_canvas=api.create;
    draw.update_canvas=api.update;
    draw.draw_canvas=api.draw;
    draw.destroy_canvas=api.destroy;

    const auto runtime=std::make_unique<lc::Live>(&host.api);
    auto& live=*runtime;
    live.ui=std::make_unique<NativeDialogue>(&host.api);
    auto& display=live.ui->display;
    auto image=static_cast<uint8_t*>(VirtualAlloc(nullptr,0xb000000,MEM_RESERVE,PAGE_READWRITE));
    assert(image);
    uint8_t manager[0x118]{};
    FakeUI::prepareNative(*live.ui,image,manager);
    display.enableLyrics3DDiagnostics();
    auto& music=display.anchors[3];
    music.mode(2);
    music.language=Dual;
    music.usePanorama(true);
    music.lyrics3DAudioScope=MusicAudioScope::VehicleOnly;
    music.lyrics3d.yu7WingDensity=0;
    music.lyrics3d.yu7Sparkles=false;
    music.lyrics3d.yu7AmbientBar=false;
    music.lyrics3d.yu7Karaoke=false;
    music.lyrics3d.yu7Theme=lyrics3d::Yu7ThemeRose;
    display.showTitle=display.showNotes=0;

    const auto now=(CaptionDisplay::clockMs()/3200+1)*3200+500;
    menu::Model preview{.page=menu::Page::Levels,.selected=3,.style=music};
    display.preview(-1);
    display.setPanel(preview);
    FakeUI::render(display,draw,now);
    FakeUI::render(display,draw,now+80);
    assert(canvas.panoramaDraws>0);
    const auto demoDraws=canvas.panoramaDraws;
    live.trace.now=now;
    NativeDialogue::Ticket first{.line={.token=51,.kind=3,.position=300,.start=100,.end=1500,.station=1,.track=1,
        .text="云朵",.original="A cloud",.next="晴天",.nextOriginal="Clear skies",.observedMs=now,.playing=true}};
    std::vector<NativeDialogue::Ticket*> options{&first};
    live.tickDialogue(options,now);
    assert(display.presentingBar(51)&&!live.lyrics3d&&host.calls==0);
    FakeUI::render(display,draw,now+100);
    assert(canvas.panoramaDraws==demoDraws&&!display.visible(51));
    FakeUI::render(display,draw,now+180);
    assert(canvas.panoramaDraws>demoDraws&&display.visible(51));

    auto second=first;
    second.line.token=52;
    second.line.station=2;
    second.line.track=2;
    second.deadline=0;
    music.lyrics3d.enabled=true;
    options={&second};
    live.trace.now=now+190;
    live.tickDialogue(options,live.trace.now);
    assert(!display.presentingBar(51)&&display.presentingBar(52)&&!live.lyrics3d&&host.calls==0);
    FakeUI::render(display,draw,now+200);
    assert(!display.visible(52));
    FakeUI::render(display,draw,now+280);
    assert(display.visible(52)&&!display.visible(51));

    music.musicAudioScope=MusicAudioScope::HeadphonesOnly;
    live.playback.update(host.player,1,1);
    live.trace.now=now+290;
    live.tickDialogue(options,live.trace.now);
    assert(!display.presentingBar(52)&&!live.lyrics3d&&host.calls==2);
    host.localPlayerRadioOn=true;
    live.trace.now=now+300;
    live.tickDialogue(options,live.trace.now);
    assert(display.presentingBar(52)&&!live.lyrics3d&&host.calls==4);
    FakeUI::render(display,draw,now+310);

    const auto realDraws=canvas.panoramaDraws;
    display.publish({},now+320,nullptr,true);
    FakeUI::render(display,draw,now+320);
    assert(canvas.panoramaDraws==realDraws&&!display.visible(52));
    FakeUI::render(display,draw,now+400);
    assert(canvas.panoramaDraws>realDraws&&!display.visible(52));

    const auto draws=canvas.draws;
    display.setPanel({});
    options.clear();
    live.trace.now=now+410;
    live.tickDialogue(options,live.trace.now);
    FakeUI::render(display,draw,now+410);
    assert(!display.hasRows()&&!display.visible(52)&&canvas.draws==draws);
    assert(display.lyrics3DHudStatus().parked);
    for(size_t id=1;id<canvas.allocated.size();++id){
        const auto [width,height]=canvas.dimensions[id];
        if(width==1024&&height==256)assert(!canvas.allocated[id]);
    }
    assert(VirtualFree(image,0,MEM_RELEASE));
}

void liveRecovery(){
    struct Journal : cue::EventTap {
        struct Entry {std::string_view event; uint64_t token; uint32_t flags; uint64_t value;};
        std::vector<Entry> entries;
        void push(const char* event,const cue::Choice& id,uint32_t flags,uint64_t value,uint64_t)override{
            entries.push_back({event,id.token,flags,value});
        }
        size_t count(std::string_view event)const{return std::ranges::count(entries,event,&Entry::event);}
        const Entry& last(std::string_view event)const{
            const auto row=std::find_if(entries.rbegin(),entries.rend(),[&](const auto& e){return e.event==event;});
            assert(row!=entries.rend());
            return *row;
        }
    } journal;
    Host host;
    Canvas canvas;
    const auto api=canvas.api();
    vise_draw_api_v1 draw{};
    draw.size=sizeof draw;
    draw.ctx=api.ctx;
    draw.viewport_width=800;draw.viewport_height=600;
    draw.create_canvas=api.create;
    draw.update_canvas=api.update;
    draw.draw_canvas=api.draw;
    draw.destroy_canvas=api.destroy;
    const auto runtime=std::make_unique<lc::Live>(&host.api);
    auto& live=*runtime;
    live.ui=std::make_unique<NativeDialogue>(&host.api);
    auto& display=live.ui->display;
    display.anchors[0].mode(2);
    auto& cfg=display.anchors[3].lyrics3d;
    cfg.enabled=true;
    display.anchors[3].lyrics3DAudioScope=MusicAudioScope::All;
    cfg.facingMode=FacingCamera;
    cfg.spreadDeg=cfg.heightRandomM=cfg.baseHeightOffsetM=0;
    live.trace.tap=&journal;
    live.trace.now=lc::us()/1000;
    live.enableLyrics3DDiagnostics();
    const auto paint=[&]{
        const auto now=live.lyrics3d?live.lyrics3d->refreshed:lc::us()/1000;
        FakeUI::render(display,draw,now);
        live.logLyrics3DHud();
    };
    using Playback=lc::PlaybackGate::State;
    assert(live.playback.update(host.player,1,100)==Playback::waiting);
    assert(live.playback.update(host.player,2,120)==Playback::advancing);
    const auto makeTicket=[](uint64_t token,uint32_t position=100){
        NativeDialogue::Ticket ticket;
        ticket.line={.token=token,.kind=3,.position=position,.end=3100,.text="Test lyric",.plain="Test lyric"};
        return ticket;
    };
    auto first=makeTicket(42);
    auto next=makeTicket(43);
    std::vector<NativeDialogue::Ticket*> options{&first};
    const auto tick=[&]{live.trace.now+=20;live.tickDialogue(options,live.trace.now);};
    const auto refresh=[&]{
        const auto now=lc::us()/1000;
        live.lyrics3d->refreshed=now-100;
        live.refreshLyrics3D(now);
    };
    const auto assertActive=[&](uint64_t token){
        assert(live.lyrics3d&&live.lyrics3d->token==token);
        const auto& slot=live.lyrics3d->world.lines().back();
        assert(slot.token==token&&!slot.fading);
    };
    const auto assertDrawn=[&](uint64_t token){
        const auto metrics=display.lyrics3DFeedback();
        const auto item=std::ranges::find(metrics.sources,token,&Lyrics3DMetrics::Source::token);
        assert(item!=metrics.sources.end()&&item->drawn);
    };

    paint();
    assert(display.lyrics3DHudStatus().parked);
    tick();
    assertActive(42);
    assert(!live.lyrics3d->world.lines().front().placementLocked);
    assert(display.lyrics3DFeedback().vw==0);
    paint();
    const auto prepared=display.lyrics3DFeedback();
    assert(prepared.vw==800&&prepared.vh==600&&prepared.sources[0].token==42&&prepared.sources[0].width>0);
    assert(!prepared.sources[0].drawn);
    assert(!live.lyrics3d->world.lines().front().placementLocked);
    assert(display.lyrics3DHudStatus().stages.prepared==1&&display.lyrics3DHudStatus().stages.quad==0);
    assert(journal.count("lyrics3d_wake_hud")==1);
    const auto prepareGeneration=display.lyrics3DHudStatus().renderedGeneration;
    assert(prepareGeneration>0);
    assert(host.groundProbes==0);
    host.groundZ=10.0f;
    refresh();
    assert(live.lyrics3d->world.lines().front().placementLocked);
    assert(live.lyrics3d->world.lines().front().pos.z>=12.0f&&host.groundProbes==1);
    paint();
    assertDrawn(42);
    assert(display.lyrics3DHudStatus().renderedGeneration>prepareGeneration);
    const auto terminal=first.deadline;
    const auto gameplayEpoch=live.lyrics3d->world.cameraEpoch();
    host.groundZ.reset();

    host.rendering=false;
    host.cinematicIdle=true;
    refresh();
    paint();
    assertActive(42);
    assertDrawn(42);
    assert(host.groundProbes==1);
    assert(live.lyrics3d->world.cameraEpoch()==gameplayEpoch+1&&first.deadline==terminal);
    host.cinematicIdle=false;
    host.rendering=true;
    tick();
    refresh();
    paint();
    assertActive(42);
    assertDrawn(42);
    assert(live.lyrics3d->world.cameraEpoch()==gameplayEpoch+2&&first.deadline==terminal);

    host.rendering=false;
    tick();
    paint();
    assert(!live.lyrics3d&&!first.done&&first.deadline==terminal&&!display.visible(42));
    assert(display.lyrics3DHudStatus().parked&&display.lyrics3DFeedback().vw==0);
    assert((journal.last("lyrics3d_telemetry").value&3)==1);
    assert((journal.last("lyrics3d_route").flags&3)==unsigned(RouteDecision::Suppress));
    host.rendering=true;
    tick();
    assertActive(42);
    paint();
    refresh();
    paint();
    assertDrawn(42);
    assert(first.deadline==terminal);

    host.rendering=false;
    refresh();
    paint();
    assert(!live.lyrics3d&&!display.visible(42));
    host.rendering=true;
    options={&next};
    tick();
    assertActive(43);
    paint();
    refresh();
    paint();
    assertDrawn(43);
    const auto nextDeadline=next.deadline;

    assert(live.playback.update(host.player,2,120)==Playback::repeated);
    assert(live.playback.update(host.player,2,120)==Playback::suspended);
    live.suspendSources(false);
    assert(live.lyrics3d&&!live.lyrics3d->token&&live.lyrics3d->world.lines().back().fading);
    assert(live.playback.update(host.player,3,140)==Playback::advancing);
    live.ui->setPaused(false);
    tick();
    assertActive(43);
    refresh();
    paint();
    assertDrawn(43);
    assert(next.deadline==nextDeadline);

    options.clear();
    host.cinematic=true;
    host.rendering=false;
    tick();
    assert(live.lyrics3d&&!live.lyrics3d->token);
    assert(live.lyrics3d->world.lines().back().detached);
    host.cinematic=false;
    host.rendering=true;
    options={&next};
    tick();
    assertActive(43);
    refresh();
    paint();
    assertDrawn(43);
    assert(next.deadline==nextDeadline);

    next.quiet=true;
    tick();
    assert(live.lyrics3d&&!live.lyrics3d->token);
    assert(journal.last("lyrics3d_route").token==43&&(journal.last("lyrics3d_route").flags&(1u<<7)));
    next.quiet=false;
    tick();
    assertActive(43);
    refresh();
    paint();
    assertDrawn(43);

    cue::Choice regular{.token=77,.kind=0,.text="Regular subtitle"};
    const auto frameTime=live.lyrics3d->refreshed;
    display.publish({CaptionDisplay::format(regular,frameTime+3000)},frameTime);
    paint();
    assert(display.visible(77));
    assertDrawn(43);
    canvas.failNextDraw=true; // 3D is drawn first, then the regular subtitle.
    paint();
    assert(display.visible(77));
    assert(!display.visible(43));
    assert(display.lyrics3DHudStatus().failureCount==1);
    assert(journal.last("lyrics3d_draw_failure").value==1);
    canvas.failNextDraw=true;
    paint();
    assert(display.visible(77)&&display.lyrics3DHudStatus().failureCount==2);
    assert(journal.count("lyrics3d_draw_failure")==1);
    paint();
    assertDrawn(43);
    assert(journal.last("lyrics3d_hud").flags&(1u<<8));
    live.trace.now+=1000;
    live.logLyrics3DHud();
    assert(journal.count("lyrics3d_draw_failure")==2&&journal.last("lyrics3d_draw_failure").value==2);

    display.anchors[3].lyrics3DAudioScope=MusicAudioScope::VehicleOnly;
    refresh();
    paint();
    host.inVehicle=false;
    refresh();
    assert(!live.lyrics3d);
    assert(((journal.last("lyrics3d_refresh_telemetry").value>>4)&3)!=unsigned(RouteDecision::Render3D));
    host.inVehicle=true;
    host.missingInVehicle=true;
    tick();
    assert(!live.lyrics3d);
    assert((journal.last("lyrics3d_route").flags&3)==unsigned(RouteDecision::Suppress));
    host.missingInVehicle=false;
    auto expired=makeTicket(44);
    expired.deadline=live.trace.now;
    options={&expired};
    tick();
    assert(expired.done&&!live.lyrics3d);
    assert(journal.last("lyrics3d_dialogue").flags==unsigned(dialogue::Admission::Expired));
    auto tail=makeTicket(45,3000);
    options={&tail};
    tick();
    assert(tail.done&&!live.lyrics3d);
    assert(journal.last("lyrics3d_dialogue").flags==unsigned(dialogue::Admission::Late));
    options={&expired,&tail};
    tick();
    assert(expired.done&&tail.done&&!live.lyrics3d);
    display.anchors[0].mode(0);
    display.publish({},live.trace.now);
    paint();
}

void livePauseAndTranslationPolicy(){
    using Playback=lc::PlaybackGate::State;
    enum class Resume { Painted, Unpainted, Notified, Suppressed, Tail };
    for(auto [mode,scenario]:{std::pair{0,Resume::Painted},{1,Resume::Painted},{2,Resume::Painted},
                              {2,Resume::Unpainted},{2,Resume::Notified},{2,Resume::Suppressed},{0,Resume::Tail}}){
        Host host;
        Canvas canvas;
        const auto api=canvas.api();
        vise_draw_api_v1 draw{.size=sizeof(draw),.ctx=api.ctx,.viewport_width=800,.viewport_height=600};
        draw.create_canvas=api.create;
        draw.update_canvas=api.update;
        draw.draw_canvas=api.draw;
        draw.destroy_canvas=api.destroy;
        draw.measure_text_px=[](void*,vise_str_view_t,float,int32_t,float* w,float* h){*w=180;*h=20;};
        draw.draw_text_px=[](void* ctx,float,float,vise_str_view_t text,float,int32_t,float,float,float,float,int32_t){
            static_cast<Canvas*>(ctx)->bottomTexts.emplace_back(text.data,text.len);
        };
        auto runtime=std::make_unique<lc::Live>(&host.api);
        auto& live=*runtime;
        assert(live.catalog.open("build/catalog.bin"));
        live.ui=std::make_unique<NativeDialogue>(&host.api);
        auto& display=live.ui->display;
        auto& anchor=display.anchors[3];
        anchor.mode(mode);
        assert(display.native(3)==(mode==0)&&display.notification(3)==(mode==1)&&display.custom(3)==(mode==2));
        anchor.lyrics3d.enabled=true;
        anchor.lyrics3d.facingMode=FacingCamera;
        anchor.lyrics3DAudioScope=MusicAudioScope::All;
        lc::Frame frame{};
        frame.id.node=1;frame.id.decoder=2;frame.id.resource=3;frame.id.clip=4;
        frame.id.ord=1;frame.id.stream=49522517;frame.id.length=28911370;frame.id.rate=48000;
        frame.channels=2;frame.enabled=frame.source=true;
        lc::Live::Radio radio{4086899508u,476030366,13,46000,301160,true,5,6};
        std::vector<NativeDialogue::Ticket*> options;
        const auto observe=[&](uint64_t now,uint32_t position){
            frame.ms=now;frame.sample=position*96;frame.total=frame.sample;radio.ms=position;
            options.clear();
            live.trace.now=now;
            live.observe(0,frame,true,13,radio,options,255);
        };
        assert(live.playback.update(host.player,1,100)==Playback::waiting);
        const bool tail=scenario==Resume::Tail;
        const uint32_t start=tail?53450:46000;
        observe(1000,start);
        assert(live.playback.update(host.player,2,140)==Playback::advancing);
        observe(1040,start+40);
        assert(options.size()==1);
        live.tickDialogue(options,live.trace.now);
        const auto token=options.front()->line.token;
        const auto oldDeadline=options.front()->deadline;
        assert(live.lyrics3d&&live.lyrics3d->token==token&&oldDeadline>1040&&oldDeadline<20000);
        const auto paint=[&](uint64_t offset=0){
            canvas.bottomTexts.clear();
            FakeUI::render(display,draw,live.lyrics3d->refreshed+offset);
        };
        if(scenario!=Resume::Unpainted){
            paint();
            const auto now=lc::us()/1000;
            live.lyrics3d->refreshed=now-200;
            live.refreshLyrics3D(now);
            paint();
            assert(display.visible(token)&&!display.visible2D(token));
        }
        options.front()->noticeSent=scenario==Resume::Notified;
        live.lastActiveScan=1040;
        live.lastGameScan=live.playback.elapsed();
        live.suspendSources(false);
        const uint32_t elapsed=tail?135:34;
        assert(live.playback.update(host.player,3,140+elapsed)==Playback::advancing);
        live.ui->setPaused(false);
        observe(20000,start+40+elapsed);
        assert(options.size()==1&&options.front()->line.token==token&&options.front()->resumedCue);
        host.rendering=scenario!=Resume::Suppressed;
        live.tickDialogue(options,live.trace.now);
        const auto& ticket=*options.front();
        if(scenario!=Resume::Painted&&!tail){
            assert(ticket.done&&ticket.deadline==oldDeadline);
            continue;
        }
        assert(!ticket.done&&ticket.deadline==live.trace.now+ticket.line.end-ticket.line.position);
        assert(live.lyrics3d&&live.lyrics3d->token==token);
        if(tail){assert(ticket.deadline-live.trace.now<uint64_t(anchor.tailMs));continue;}
        if(mode!=0)continue;

        anchor.lyrics3dStyle.language=Dual;
        anchor.lyrics3dStyle.wordPresentation=Lyrics3DWordPresentation::InLine;
        const auto enter=[&](NativeDialogue::Ticket& lyric,uint64_t candidate,Lyrics3DStyleId style){
            anchor.lyrics3d.styleId=style;
            lyric.line={.token=candidate,.kind=3,.position=100,.start=100,.end=3100,.track=42,
                        .text="Translation",.original="Original lyric",.observedMs=live.trace.now,.playing=true};
            options={&lyric};
            live.trace.now+=20;
            live.tickDialogue(options,live.trace.now);
            assert(live.lyrics3d&&live.lyrics3d->token==candidate);
        };
        NativeDialogue::Ticket classic,classicNext,folia,returning;
        enter(classic,101,Lyrics3DStyleId::Classic3D);
        enter(classicNext,102,Lyrics3DStyleId::Classic3D);
        assert(std::ranges::any_of(live.lyrics3d->world.lines(),[](const auto& line){return line.token==101&&line.fading;}));
        enter(folia,103,Lyrics3DStyleId::Luminous3D);
        assert(live.lyrics3d->world.lines().size()==1);
        assert(std::ranges::none_of(live.lyrics3d->text,[](const auto& line){return line&&line->originalAt;}));
        paint();paint(140);
        assert(canvas.bottomTexts==std::vector<std::string>{"Translation"});
        enter(returning,104,Lyrics3DStyleId::Classic3D);
        assert(live.lyrics3d->world.lines().size()==1);
        assert(std::ranges::any_of(live.lyrics3d->text,[](const auto& line){return line&&line->originalAt;}));
        paint();paint(140);
        assert(canvas.bottomTexts.empty());
    }
}
#endif

void renderer(){
    Canvas canvas;
    const auto api=canvas.api();
    Lyrics3DRenderer renderer;
    Anchor style;
    style.language=Dual;
    auto line=std::make_shared<const Line>(Line{.token=1,.text=L"F.\nAnother line",.originalAt=3,.music=true});
    const ScreenQuad front{{20,30},{140,30},{140,110},{20,110},true};
    Lyrics3DItem item{1,line,{},0.f};
    const std::span items{&item,size_t{1}};
    HudStats stats;
    uint64_t now=1000;
    auto metrics=renderer.paint(api,items,style,800,600,now+=4,&stats);
    assert(metrics.sources[0].token==1&&metrics.sources[0].width>0&&!metrics.sources[0].drawn);
    assert(canvas.creates==0&&stats.cacheMisses==1);
    item={1,line,front,.75f,now+4};
    metrics=renderer.paint(api,items,style,800,600,now+=4,&stats);
    assert(metrics.sources[0].token==1&&metrics.sources[0].drawn&&metrics.sources[0].height>192);
    assert(canvas.creates==1&&canvas.updates==1&&canvas.draws==1&&canvas.alpha==.75f);
    assert(stats.cacheMisses==1&&stats.warpUs>0&&stats.uploadUs>0);
    const auto first=canvas.pixels;
    const auto uploadUs=stats.uploadUs;
    item.quad.tl.x+=.1f;
    item.observedMs=now+4;
    renderer.paint(api,items,style,800,600,now+=4,&stats);
    assert(canvas.updates==1&&canvas.draws==2&&stats.cacheMisses==1&&stats.uploadUs==uploadUs);
    item.quad={front.tr,front.tl,front.bl,front.br,true};
    ++item.windingRevision;
    item.observedMs=now+4;
    renderer.paint(api,items,style,800,600,now+=4,&stats);
    assert(canvas.updates==2&&canvas.draws==3&&stats.cacheMisses==1&&canvas.pixels!=first);
    for(size_t y=0;y<canvas.height;++y)for(size_t x=0;x<canvas.width;++x){
        const auto original=(y*canvas.width+x)*4;
        if(x<120&&y<80){
            const auto mirror=(y*canvas.width+119-x)*4;
            for(size_t c=0;c<4;++c)assert(std::abs(int(first[original+c])-canvas.pixels[mirror+c])<=1);
        }else{
            assert(first[original+3]==0&&canvas.pixels[original+3]==0);
        }
    }
    style.lyrics3dStyle.type.weight=600;
    canvas.failUpload=true;
    renderer.paint(api,items,style,800,600,now+=4,&stats);
    assert(stats.cacheMisses==2&&canvas.destroys==1&&canvas.draws==3);
    canvas.failUpload=false;
    renderer.paint(api,items,style,800,600,now+=4,&stats);
    assert(canvas.creates==2&&canvas.updates==4&&canvas.draws==4&&stats.cacheMisses==2);
    std::array extra{item,item,item};
    extra[1].token=2;extra[2].token=3;
    renderer.paint(api,extra,style,800,600,now+=4);
    assert(canvas.creates==4&&canvas.destroys==1);
    item.quad.valid=false;
    renderer.paint(api,items,style,800,600,now+=4);
    assert(canvas.destroys==3&&canvas.draws==7);
    renderer.paint(api,{},style,800,600,now+=4);
    assert(canvas.destroys==4);
}

void rendererMotion(){
    Canvas canvas;
    const auto api=canvas.api();
    Lyrics3DRenderer renderer;
    Anchor style;
    auto line=std::make_shared<const Line>(Line{.token=1,.text=L"Lyric",.music=true});
    Lyrics3DItem item{1,line,{},1};
    const auto paint=[&](float x,uint64_t now){
        item.quad={{x,40},{x+80.5f,40},{x+80.5f,80},{x,80},true};
        item.observedMs=now;
        const auto result=renderer.paint(api,std::span{&item,1},style,640,460,now);
        assert(result.sources[0].drawn);
        return canvas.drawX;
    };
    assert(paint(40,1000)==40);
    const auto uploads=canvas.updates;
    for(uint64_t frame=1;frame<=64;++frame){
        assert(paint(frame%2?41.f:39.f,1000+frame*4)==40);
    }
    assert(canvas.updates==uploads);
    const float tracked=paint(90,1272);
    assert(tracked>40.f&&tracked<90.f);
    const auto textures=canvas.creates;
    ++item.cameraEpoch;
    assert(paint(110,1272)==110); // Same timestamp and too small for the motion snap threshold.
    assert(paint(110,1276)==110&&canvas.creates==textures);
    assert(paint(290,1280)==290);
    item.quad.valid=false;
    assert(!renderer.paint(api,std::span{&item,1},style,640,460,1284).sources[0].drawn);
    assert(paint(280,1288)==280);
    renderer.clear(api);
    item.token=2;
    assert(paint(290,1292)==290);
    renderer.clear(api);
}

void rendererSampleCadence(){
    Canvas canvas;
    const auto api=canvas.api();
    Lyrics3DRenderer renderer;
    Anchor style;
    auto line=std::make_shared<const Line>(Line{.token=1,.text=L"Lyric",.music=true});
    Lyrics3DItem item{1,line,{},1};
    const auto publish=[&](uint64_t elapsed,float x){
        item.quad={{x,40},{x+80,40},{x+80,80},{x,80},true};
        item.observedMs=1000+elapsed;
    };
    const auto paint=[&](uint64_t elapsed){
        const auto result=renderer.paint(api,std::span{&item,1},style,640,460,1000+elapsed);
        assert(result.sources[0].drawn);
        return canvas.drawX;
    };
    publish(0,40.f);
    float previous=paint(0);
    for(uint64_t elapsed=8;elapsed<=160;elapsed+=8){
        const uint64_t observed=elapsed/20*20;
        if(item.observedMs<1000+observed)publish(observed,40.f+float(observed));
        const float x=paint(elapsed);
        if(elapsed>=24)assert(x>previous);
        previous=x;
    }
    for(uint64_t elapsed=168;elapsed<=800;elapsed+=8){
        publish(elapsed,200.f);
        const float x=paint(elapsed);
        assert(x>=previous&&x<=200.f);
        previous=x;
    }
    assert(previous>198.f);
    assert(canvas.updates==1); // Rigid translation moves the existing texture.
    publish(820,420.f);
    assert(paint(824)==420.f);
    assert(paint(832)==420.f);
    publish(810,410.f);
    assert(paint(840)==410.f);
    assert(paint(1088)==410.f);
    publish(1140,430.f);
    assert(paint(1144)==430.f);
    publish(1148,440.f);
    assert(paint(1140)==440.f);
    renderer.clear(api);
}

void rendererCanvasBuckets(){
    Canvas canvas;
    const auto api=canvas.api();
    Lyrics3DRenderer renderer;
    Anchor style;
    auto line=std::make_shared<const Line>(Line{.token=1,.text=L"Lyric",.music=true});
    Lyrics3DItem item{1,line,{},1};
    HudStats stats;
    uint64_t now=1000;
    for(const float variation:{0.f,1.f,-1.f,10.f,-10.f,3.f,-3.f}){
        const float width=190.f+variation,height=90.f+variation;
        item.quad={{20,30},{20+width,30},{20+width,30+height},{20,30+height},true};
        item.observedMs=now;
        const auto source=renderer.paint(api,std::span{&item,1},style,640,460,now,&stats).sources[0];
        assert(source.drawn);
        if(variation==0.f){
            const auto pixels=canvas.pixels;
            style.type.supersample=style.lyrics3dStyle.type.supersample=4;
            const auto reused=renderer.paint(api,std::span{&item,1},style,640,460,now,&stats).sources[0];
            assert(reused.drawn&&reused.width==source.width&&reused.height==source.height);
            assert(canvas.pixels==pixels&&canvas.updates==1);
        }
        assert(canvas.creates==1&&canvas.destroys==0);
        assert(canvas.width==256&&canvas.height==128&&canvas.drawWidth==256.f);
        for(size_t y=0;y<canvas.height;++y)for(size_t x=0;x<canvas.width;++x){
            if(x>=size_t(width)||y>=size_t(height)){
                const auto offset=(y*canvas.width+x)*4;
                for(size_t c=0;c<4;++c)assert(canvas.pixels[offset+c]==0);
            }
        }
        now+=251; // Isolate canvas handling by snapping to each new size.
    }
    assert(canvas.updates==7&&stats.cacheMisses==1);
    renderer.clear(api);
    assert(canvas.destroys==1);
}

void longLine(){
    Fonts fonts;
    const auto resources=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/
        L"third_party/fonts";
    fonts.load(resources);
    Anchor style;
    auto& type=style.lyrics3dStyle.type;
    fonts.select(type,0);
    assert(type.privateFonts()&&type.privateFonts()->faces[0].hasNativeBold);
    const std::wstring text(42,L'路');
    Bitmap bitmap;
    int width{},height{},singleWidth{},singleHeight{};
    std::vector<uint8_t> rgba;
    assert(bitmap.renderDirect(L"路",96,8192,1,singleWidth,singleHeight,rgba,0,0xffffff,type));
    assert(bitmap.renderDirect(text,96,8192,1,width,height,rgba,0,0xffffff,type));
    assert(width>3900&&height==singleHeight&&!bitmap.tooWide);

    Canvas canvas;
    const auto api=canvas.api();
    Lyrics3DRenderer renderer;
    auto line=std::make_shared<const Line>(Line{.token=1,.text=text,.music=true});
    constexpr CameraBasis camera{.fovDeg=90};
    LineInstance pose{.pos={0,6,0},.planeRight=camera.right,.planeUp=camera.up};
    const auto quad=projectQuad({},camera,quadWorld(pose,float(width),float(height),1),1200,600);
    assert(quad.valid&&quad.tl.x<0&&quad.tr.x>1200);
    const std::array items{Lyrics3DItem{1,line,quad,1,1000}};
    const auto metrics=renderer.paint(api,items,style,1200,600,1000);
    const auto& source=metrics.sources[0];
    assert(source.drawn&&source.width==width&&source.height==height);
    assert(canvas.width==1024&&canvas.draws==1&&canvas.drawX==0&&canvas.drawWidth==1200);
    for(size_t i=3;i<canvas.pixels.size();i+=4){
        if(canvas.pixels[i]!=0){
            renderer.clear(api);
            return;
        }
    }
    assert(false);
}

void originalAppearance(){
    Canvas canvas;
    const auto api=canvas.api();
    Lyrics3DRenderer renderer;
    Anchor anchor;
    auto& style=anchor.lyrics3dStyle;
    style.type.ink=3;
    style.opacity=40;
    style.originalStyle.ink=5;
    constexpr std::wstring_view chinese=L"MMMM";
    constexpr std::wstring_view original=L"Original";
    const ScreenQuad quad{{40,55},{410,55},{410,245},{40,245},true};
    const auto maxAlpha=[&](uint32_t color){
        int alpha=0;
        for(size_t i=0;i<canvas.pixels.size();i+=4){
            const auto rgb=uint32_t(canvas.pixels[i])<<16|uint32_t(canvas.pixels[i+1])<<8|canvas.pixels[i+2];
            if(rgb==color)alpha=std::max(alpha,int(canvas.pixels[i+3]));
        }
        return alpha;
    };
    for(const auto [dual,originalFirst]:{std::pair{true,false},std::pair{true,true},std::pair{false,true}}){
        style.language=dual?Dual:Original;
        const auto primary=originalFirst?original:chinese;
        const auto secondary=originalFirst?chinese:original;
        const auto text=dual?std::wstring(primary)+L"\n"+std::wstring(secondary):std::wstring(primary);
        const auto line=std::make_shared<const Line>(Line{.token=1,.text=text,
            .originalAt=dual?primary.size()+1:0,.music=true,.firstOriginal=originalFirst});
        const Lyrics3DItem item{1,line,quad,.75f,1000};
        HudStats stats;
        const auto paint=[&]{
            auto metrics=renderer.paint(api,std::span{&item,1},anchor,640,460,1000,&stats);
            assert(metrics.sources[0].drawn&&canvas.alpha==.75f);
        };
        const auto regular=anchor.originalStyle;
        const auto originalBaseline=style.originalStyle;
        paint();
        const auto baseline=canvas.pixels;
        assert(maxAlpha(palette[3])==(dual?102:0)&&maxAlpha(palette[5])==179);
        const auto uploads=canvas.updates;
        const auto misses=stats.cacheMisses;
        paint();
        assert(canvas.updates==uploads&&stats.cacheMisses==misses);
        const auto changed=[&](auto member,auto value){
            style.originalStyle.*member=value;
            const auto beforeUpload=canvas.updates;
            const auto beforeMiss=stats.cacheMisses;
            paint();
            assert(canvas.updates==beforeUpload+1&&stats.cacheMisses==beforeMiss+1&&canvas.pixels!=baseline);
            assert(anchor.originalStyle==regular);
            style.originalStyle=originalBaseline;
        };
        changed(&Anchor::SubStyle::scale,142);
        changed(&Anchor::SubStyle::opacity,25);
        assert(maxAlpha(palette[5])==64);
        changed(&Anchor::SubStyle::weight,400);
        changed(&Anchor::SubStyle::ink,6);
        assert(maxAlpha(palette[5])==0&&maxAlpha(palette[6])==179);
        changed(&Anchor::SubStyle::outline,4.f);
        paint();
        assert(canvas.pixels==baseline);
        anchor.originalStyle.ink=7;
        paint();
        assert(canvas.pixels==baseline);
        anchor.originalStyle=regular;
    }
    renderer.clear(api);
}

void run(){
    _set_error_mode(_OUT_TO_STDERR);
    rendererCanvasBuckets();
    telemetry();
    cinematicRoutes();
#ifdef LC_LAYOUT_LYRICS3D_TESTS
    revealAndFolia();
    spatialRevealAndBands();
    glowClockSampling();
    liveSampling();
    panoramaWithoutFloatingLyrics();
    liveRecovery();
    livePauseAndTranslationPolicy();
#endif
    projection();
    routes();
    independentAudioScopes();
    renderer();
    rendererMotion();
    rendererSampleCadence();
    longLine();
    originalAppearance();
    std::cout<<"lyrics3d integration passed\n";
}

} // namespace lyrics3d_integration_tests

#ifndef LC_LAYOUT_LYRICS3D_TESTS
int main(){lyrics3d_integration_tests::run();}
#endif
