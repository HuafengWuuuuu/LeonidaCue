#include "../../src/display_config.hpp"

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4244)
#endif
#include "../../src/hud_layer.hpp"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include "../../src/hud_lyrics3d.hpp"
#include "../../src/async_raster.hpp"
#include "../../src/menu.hpp"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <new>

using namespace caption;

namespace {
size_t failAllocationSize{}, allocationsUntilFailure{};
size_t* captureAllocationSize{};
}

void* operator new(size_t bytes){
    if(captureAllocationSize)*captureAllocationSize=bytes;
    if(bytes==failAllocationSize&&allocationsUntilFailure&&!--allocationsUntilFailure)
        throw std::bad_alloc{};
    if(void* p=std::malloc(bytes?bytes:1))return p;
    throw std::bad_alloc{};
}
void operator delete(void* p)noexcept{std::free(p);}
void operator delete(void* p,size_t)noexcept{std::free(p);}

namespace {

static_assert(std::wstring_view(menu::backdropLabel)==L"底板不透明度");
static_assert(std::wstring_view(menu::lyrics3dMetrics[int(menu::Lyrics3DField::Backdrop)].label)==L"底板不透明度");
static_assert(menu::lyrics3dGroupLabels[0]==std::wstring_view(L"基础"));
static_assert(menu::lyrics3dGroupLabels[1]==std::wstring_view(L"跟随"));
static_assert(menu::lyrics3dGroupLabels[2]==std::wstring_view(L"空间"));
static_assert(menu::lyrics3dGroupLabels[3]==std::wstring_view(L"外观"));
static_assert(menu::lyrics3dGroupLabels.size()==4);

struct Ini : DisplayConfig {
    explicit Ini(const std::filesystem::path& file){path=file;}
    using DisplayConfig::readConfig;
};

void persistence(const std::filesystem::path& file){
    Fonts fonts;
    fonts.faces[2]={L"Arial",L"Fixture",{}};
    Ini source{file},loaded{file};
    auto& music=source.anchors[3];
    music.mode(1);
    music.lyrics3d={.enabled=true,.carRadioOnly=false,.fallbackOutsideCar=false,.initSpeedPct=177,
                    .speedDecay=1.9f,.fadeInSec=.67f,.fadeOutSec=1.26f,.baseDistanceM=49.f,
                    .speedExtraDistanceM=31.f,.speedMaxRefMps=63.4f,.spreadDeg=57.f,.yawTiltDeg=58.f,
                    .maxPitchDeg=33.f,.maxYawFollowDeg=143.f,.rollRandomDeg=19.f,
                    .heightRandomM=9.8f,.baseHeightOffsetM=-3.7f,.distanceRandomPct=60,
                    .aboveGround=false,.followPosition=true};
    music.lyrics3d.facingMode=lyrics3d::FacingEntity;
    music.lyrics3d.backsideMode=lyrics3d::BacksideFlipReadable;
    music.lyrics3d.vehicleOnly=true;
    music.usePanorama(true);
    music.lyrics3d.styleId=Lyrics3DStyleId::Partita3D;
    music.lyrics3d.panoramaScale=50;
    music.lyrics3d.yu7Theme=lyrics3d::Yu7ThemeViceCyan;
    music.lyrics3d.yu7Sparkles=false;
    music.lyrics3d.yu7AmbientBar=false;
    music.lyrics3d.yu7Karaoke=false;
    music.lyrics3d.yu7WingDensity=10;
    music.lyrics3d.yu7WingSpread=135;
    music.lyrics3d.yu7BlurStrength=140;
    music.lyrics3d.yu7PosX=46;
    music.lyrics3d.yu7PosY=22;
    music.lyrics3d.yu7CenterScale=125;
    music.lyrics3dStyle={Typeface{},374,29,65,2,Dual,true,false};
    music.lyrics3dStyle.originalStyle={157,37,500,4,2.3f};
    music.lyrics3dStyle.revealMode=lyrics::LyricRevealMode::Char;
    music.lyrics3dStyle.allowEstimatedFallback=false;
    music.lyrics3dStyle.wordPresentation=Lyrics3DWordPresentation::Spatial;
    music.lyrics3dStyle.maxWordSlots=23;
    music.lyrics3dStyle.triState.waiting.opacity=.32f;
    music.lyrics3dStyle.triState.active.colorRgb=0x66ccff;
    music.lyrics3dStyle.triState.passed.scale=1.32f;
    auto& style=music.lyrics3dStyle.type;
    fonts.select(style,2);
    style.weight=700;style.ink=6;style.outline=3.7f;
    assert(source.save());
    const auto origKey=[&](const wchar_t* key){return GetPrivateProfileIntW(L"Lyrics3D",key,999,file.c_str());};
    assert(origKey(L"RevealMode")==1&&origKey(L"AllowEstimatedFallback")==0&&
           origKey(L"WordPresentation")==1&&origKey(L"MaxWordSlots")==23);
    assert(origKey(L"WaitingOpacity")==32&&origKey(L"ActiveColorRgb")==0x66ccff&&origKey(L"PassedScale")==132);
    assert(origKey(L"OrigScale")==157&&origKey(L"OrigOpacity")==37&&origKey(L"OrigWeight")==500&&
           origKey(L"OrigInk")==4&&origKey(L"OrigOutlineTenths")==23);
    assert(origKey(L"FacingMode")==lyrics3d::FacingEntity&&origKey(L"BacksideMode")==lyrics3d::BacksideFlipReadable);
    assert(origKey(L"MaxPitchDeg")==33&&origKey(L"MaxYawFollowDeg")==143&&origKey(L"RollRandomDeg")==19);
    assert(origKey(L"VehicleOnly")==1&&origKey(L"VisualStyle")==lyrics3d::StyleYU7Skyscreen&&
           origKey(L"PanoramaTheme")==lyrics3d::Yu7ThemeViceCyan&&origKey(L"PanoramaCenterScale")==125&&
           origKey(L"YU7Theme")==999);
    assert(origKey(L"Style2D")==int(Lyrics2DStyle::Panorama2D)&&origKey(L"Style3D")==int(Lyrics3DStyleId::Partita3D)&&
           origKey(L"PanoramaScale")==50&&origKey(L"Scale")==374&&origKey(L"SpeedMaxRefTenths")==634);
    for(const auto* legacy:{L"PanoramaZhFont",L"PanoramaEnFont",L"YU7ZhFont",L"YU7EnFont"}){
        assert(origKey(legacy)==999);
        assert(WritePrivateProfileStringW(L"Lyrics3D",legacy,L"4",file.c_str()));
    }
    loaded.readConfig(fonts);
    auto& actual=loaded.anchors[3];
    assert(actual.notification&&actual.lyrics3d==music.lyrics3d);
    assert(actual.lyrics3dStyle==music.lyrics3dStyle);
    assert(actual.lyrics3dStyle.type.sameRaster(style));
    music.lyrics3d.followPosition=false;
    music.lyrics3d.followView=true;
    assert(source.save());
    loaded.readConfig(fonts);
    assert(actual.lyrics3d==music.lyrics3d);

    assert(DisplayConfig::writeConfig(file,L"[Display]\r\nMusic=Custom\r\nMusicScale=144\r\n"
                                           L"[Lyrics3D]\r\nEnabled=0\r\n"));
    loaded.readConfig(fonts);
    Anchor defaultAnchor;
    fonts.select(defaultAnchor.lyrics3dStyle.type,0);
    assert(actual.custom&&actual.scale==144);
    assert(actual.lyrics3d==defaultAnchor.lyrics3d&&actual.lyrics3dStyle==defaultAnchor.lyrics3dStyle);
    assert(actual.lyrics3d.baseHeightOffsetM==1.f&&actual.lyrics3d.yawTiltDeg==30.f&&
           actual.lyrics3d.distanceRandomPct==15);
    assert(actual.lyrics3d.maxPitchDeg==22&&actual.lyrics3d.maxYawFollowDeg==90&&actual.lyrics3d.rollRandomDeg==0);
    assert(actual.lyrics3d.facingMode==lyrics3d::FacingFixedWorld&&actual.lyrics3d.backsideMode==lyrics3d::BacksideMirror);
    const auto& defaultStyle=actual.lyrics3dStyle;
    assert(defaultStyle.scale==100&&defaultStyle.opacity==70&&defaultStyle.backdrop==0);
    assert(defaultStyle.revealMode==lyrics::LyricRevealMode::Line&&defaultStyle.allowEstimatedFallback&&
           defaultStyle.wordPresentation==Lyrics3DWordPresentation::InLine&&defaultStyle.maxWordSlots==12);
    assert(defaultStyle.type.slot==0&&defaultStyle.type.weight==800&&defaultStyle.type.outline==0.f&&defaultStyle.type.ink==0);
    assert(defaultStyle.align==VISE_TEXT_ALIGN_CENTER&&defaultStyle.language==Dual&&
           !defaultStyle.showTitle&&!defaultStyle.showNotes);
    assert((defaultStyle.originalStyle==Anchor::SubStyle{85,70,700,0,0.f}));

    assert(DisplayConfig::writeConfig(file,
        L"[Lyrics3D]\r\nEnabled=7\r\nCarRadioOnly=-1\r\nFallbackOutsideCar=oops\r\n"
        L"InitSpeedPct=181\r\nSpeedDecayTenths=0\r\nFadeInMs=999999999999999999999\r\n"
        L"FadeOutMs=-10\r\nBaseDistanceM=3\r\nSpeedExtraDistanceM=45\r\nSpeedMaxRefTenths=1\r\n"
        L"SpreadDeg=70\r\nYawTiltDeg=61\r\nHeightRandomTenths=101\r\nBaseHeightOffsetTenths=-99\r\n"
        L"DistanceRandomPct=61\r\nAboveGround=-1\r\nCustomStyle=8\r\nFont=99\r\n"
        L"RevealMode=19\r\nAllowEstimatedFallback=-1\r\nWordPresentation=9\r\nMaxWordSlots=2\r\n"
        L"WaitingOpacity=-7\r\nActiveColorRgb=99999999\r\nPassedScale=500\r\n"
        L"FollowPosition=99\r\nFollowView=-5\r\nLanguage=10\r\nAlign=-5\r\nShowTitle=2\r\nShowNotes=-1\r\n"
        L"FacingMode=99\r\nBacksideMode=-2\r\n"
        L"Scale=999\r\nWeight=100\r\nOpacity=3\r\nBackdrop=101\r\nInk=19\r\nOutlineTenths=-1\r\n"
        L"OrigScale=999\r\nOrigOpacity=3\r\nOrigWeight=749\r\nOrigInk=-1\r\nOrigOutlineTenths=100\r\n"));
    loaded.readConfig(fonts);
    const lyrics3d::Config clamped{.enabled=true,.carRadioOnly=false,.initSpeedPct=180,.speedDecay=.1f,
        .fadeInSec=1.f,.fadeOutSec=.2f,.baseDistanceM=8.f,.speedExtraDistanceM=45.f,.speedMaxRefMps=10.f,
        .spreadDeg=65.f,.yawTiltDeg=60.f,.heightRandomM=10.f,.baseHeightOffsetM=-4.f,.distanceRandomPct=60,
        .aboveGround=false,.followPosition=true,.facingMode=lyrics3d::FacingCamera};
    assert(actual.lyrics3d==clamped);
    const auto& bounded=actual.lyrics3dStyle;
    assert(bounded.revealMode==lyrics::LyricRevealMode::Word&&!bounded.allowEstimatedFallback&&
           bounded.wordPresentation==Lyrics3DWordPresentation::Spatial&&bounded.maxWordSlots==4);
    assert(bounded.triState.waiting.opacity==0.f&&bounded.triState.active.colorRgb==0xffffff&&
           bounded.triState.passed.scale==1.5f);
    assert(bounded.scale==400&&bounded.opacity==20&&bounded.backdrop==100);
    assert(bounded.language==Dual&&bounded.align==0&&bounded.showTitle&&!bounded.showNotes);
    assert(bounded.type.slot==0&&bounded.type.weight==400&&bounded.type.ink==7&&bounded.type.outline==0.f);
    assert((bounded.originalStyle==Anchor::SubStyle{200,20,700,0,6.f}));
    assert(loaded.save());
    wchar_t legacy[16]{};
    assert(GetPrivateProfileStringW(L"Lyrics3D",L"CustomStyle",L"",legacy,16,file.c_str())==0);

    assert(DisplayConfig::writeConfig(file,
        L"[Lyrics3D]\r\nVisualStyle=2\r\nYU7Theme=3\r\nPanoramaTheme=2\r\nYU7CenterScale=130\r\n"));
    loaded.readConfig(fonts);
    assert(actual.lyrics3d.visualStyle==lyrics3d::StyleClassic);
    assert(actual.lyrics3d.yu7Theme==lyrics3d::Yu7ThemeViolet&&actual.lyrics3d.yu7CenterScale==130);
    assert(loaded.save());
    assert(origKey(L"VisualStyle")==lyrics3d::StyleClassic&&origKey(L"PanoramaTheme")==2&&
           origKey(L"PanoramaCenterScale")==130&&origKey(L"YU7CenterScale")==999);

    assert(DisplayConfig::writeConfig(file,
        L"[Display]\r\nMusic=NativeSubtitle\r\nMusicRolling=1\r\n[Lyrics3D]\r\nEnabled=1\r\nVisualStyle=1\r\nScale=172\r\n"
        L"Style3D=999999999999999999999\r\nVehicleOnly=4\r\nSpeedMaxRefTenths=99999\r\n"
        L"YU7PosX=-2\r\nYU7PosY=80\r\nYU7WingSpread=500\r\nYU7CenterScale=130\r\nPanoramaCenterScale=broken\r\n"));
    loaded.readConfig(fonts);
    assert(actual.rolling&&actual.panorama2D()&&actual.lyrics3d.enabled);
    assert(actual.lyrics3d.styleId==Lyrics3DStyleId::Classic3D&&actual.lyrics3d.vehicleOnly&&actual.lyrics3d.speedMaxRefMps==100.f);
    assert(actual.lyrics3d.yu7PosX==5&&actual.lyrics3d.yu7PosY==80&&actual.lyrics3d.yu7WingSpread==160&&
           actual.lyrics3d.yu7CenterScale==130);
    assert(actual.lyrics3d.panoramaScale==172&&actual.lyrics3dStyle.scale==172);
    const auto migrated=actual;
    assert(loaded.save());
    loaded.readConfig(fonts);
    assert(actual==migrated&&origKey(L"YU7PosX")==999&&origKey(L"PanoramaPosX")==5);

    for(const auto* keys:{L"Enabled=0\r\nVisualStyle=1\r\n",L"Enabled=1\r\nVisualStyle=1\r\nStyle2D=3\r\n"}){
        assert(DisplayConfig::writeConfig(file,std::wstring(L"[Display]\r\nMusic=NativeSubtitle\r\n[Lyrics3D]\r\n")+keys));
        loaded.readConfig(fonts);
        assert(actual.usesPanorama()&&!actual.panorama2D()&&!actual.custom);
    }
    assert(DisplayConfig::writeConfig(file,
        L"[Display]\r\nMusic=NativeSubtitle\r\n[Lyrics3D]\r\nEnabled=1\r\nVisualStyle=1\r\nStyle2D=invalid\r\n"));
    loaded.readConfig(fonts);
    assert(!actual.custom&&!actual.usesPanorama());

    assert(DisplayConfig::writeConfig(file,
        L"[Lyrics3D]\r\nVisualStyle=1\r\nStyle2D=74\r\nStyle3D=-9\r\nPanoramaScale=99999\r\n"));
    loaded.readConfig(fonts);
    assert(actual.lyrics2DStyle()==Lyrics2DStyle::Classic2D&&actual.lyrics3d.styleId==Lyrics3DStyleId::Classic3D);
    assert(actual.lyrics3d.panoramaScale==400&&actual.lyrics3dStyle.scale==100);

    assert(DisplayConfig::writeConfig(file,
        L"[Display]\r\nMusicRolling=1\r\n[Lyrics3D]\r\nStyle2D=2\r\nStyle3D=1\r\n"));
    loaded.readConfig(fonts);
    assert(actual.lyrics2DStyle()==Lyrics2DStyle::Monet2D&&actual.rolling);
    assert(actual.lyrics3d.styleId==Lyrics3DStyleId::Luminous3D);
    assert(loaded.save());
    loaded.readConfig(fonts);
    assert(actual.lyrics2DStyle()==Lyrics2DStyle::Monet2D&&actual.rolling);
}

struct Canvas {
    std::vector<uint8_t> pixels;
    size_t width{};
    float alpha{};
    CanvasApi api(){
        CanvasApi result{};
        result.ctx=this;
        result.create=[](void* ctx,uint32_t w,uint32_t){
            static_cast<Canvas*>(ctx)->width=w;
            return 1u;
        };
        result.update=[](void* ctx,uint32_t,const uint8_t* data,size_t bytes,uint32_t){
            static_cast<Canvas*>(ctx)->pixels.assign(data,data+bytes);
            return 1;
        };
        result.draw=[](void* ctx,uint32_t,float,float,float,float,float,float,float,float alpha){
            static_cast<Canvas*>(ctx)->alpha=alpha;
            return 1;
        };
        result.destroy=[](void*,uint32_t){};
        return result;
    }
    bool hasColor(uint32_t color)const{
        for(size_t i=0;i<pixels.size();i+=4){
            const auto rgb=uint32_t(pixels[i])<<16|uint32_t(pixels[i+1])<<8|pixels[i+2];
            if(pixels[i+3]&&rgb==color)return true;
        }
        return false;
    }
};

void appearance(){
    Anchor style;
    style.opacity=50;
    style.align=0;
    style.language=Dual;
    style.type.ink=6;
    style.lyrics3dStyle.opacity=40;
    style.lyrics3dStyle.type.ink=3;
    style.lyrics3dStyle.type.weight=800;
    style.lyrics3dStyle.type.outline=0.f;
    auto line=std::make_shared<const Line>(Line{.token=1,.text=L"MMMMM\nM",.music=true});
    const lyrics3d::ScreenQuad quad{{40,55},{420,45},{375,220},{65,195},true};
    const Lyrics3DItem item{1,line,quad,.75f,1000};
    Canvas canvas;
    const auto api=canvas.api();
    Lyrics3DRenderer renderer;
    const auto paint=[&]{
        const auto result=renderer.paint(api,std::span{&item,1},style,640,460,1000).sources[0];
        assert(result.drawn);
        return result;
    };
    const auto independent=paint();
    const auto centered=canvas.pixels;
    style.lyrics3d.visualStyle=37;
    assert(paint().width==independent.width&&canvas.pixels==centered);
    assert(canvas.alpha==.75f*(40*.01f)&&canvas.hasColor(palette[3])&&!canvas.hasColor(palette[6]));
    style.align=2;style.type.ink=5;style.opacity=10;style.language=Original;
    paint();
    assert(canvas.pixels==centered&&canvas.alpha==.75f*(40*.01f));
    style.lyrics3dStyle.align=2;
    paint();
    assert(canvas.pixels!=centered);
    style.lyrics3dStyle.backdrop=75;
    const auto framed=paint();
    assert(canvas.alpha==.75f&&canvas.hasColor(0x05080d));
    assert(framed.width==independent.width+6&&framed.height==independent.height+6);
    assert(canvas.pixels[3]==0); // The first warped pixel is outside the projected panel.
    const auto composite=canvas.pixels;
    style.lyrics3dStyle.opacity=80;
    paint();
    assert(canvas.pixels!=composite&&canvas.alpha==.75f);
    renderer.clear(api);
}

struct MultiCanvas {
    uint32_t nextId{1};
    int liveCount{},peakLive{},drawCalls{};
    uint32_t ambientId{},failDrawId{};
    int centerUploads{},wingDraws{};
    bool failUpdate{};
    size_t uploadedBytes{};
    float tintR{},alpha{};
    std::array<uint32_t,256> widths{};
    std::vector<uint8_t> centerPixels;
    CanvasApi api(){
        CanvasApi r{};
        r.ctx=this;
        r.create=[](void* ctx,uint32_t w,uint32_t){
            auto* s=static_cast<MultiCanvas*>(ctx);
            s->peakLive=std::max(s->peakLive,++s->liveCount);
            const auto id=s->nextId++;
            s->widths.at(id)=w;
            if(w==256)s->ambientId=id;
            return id;
        };
        r.update=[](void* ctx,uint32_t id,const uint8_t* bytes,size_t size,uint32_t){
            auto& s=*static_cast<MultiCanvas*>(ctx);
            assert(s.widths.at(id));
            s.uploadedBytes+=size;
            if(std::exchange(s.failUpdate,false))return 0;
            if(s.widths[id]==yu7::Renderer::kCenterW){
                ++s.centerUploads;
                s.centerPixels.assign(bytes,bytes+size);
            }
            return 1;
        };
        r.draw=[](void* ctx,uint32_t id,float,float,float,float,float red,float,float,float alpha){
            auto& s=*static_cast<MultiCanvas*>(ctx);
            assert(s.widths.at(id));
            if(id==s.failDrawId)return 0;
            if(s.widths[id]==yu7::Renderer::kWingW)++s.wingDraws;
            ++s.drawCalls;
            s.tintR=red;s.alpha=alpha;
            return 1;
        };
        r.destroy=[](void* ctx,uint32_t id){
            auto& s=*static_cast<MultiCanvas*>(ctx);
            assert(s.widths.at(id));
            s.widths[id]=0;
            --s.liveCount;
        };
        return r;
    }
};

void wordBlockBudget(){
    std::atomic_bool idle{true};
    RasterWorker worker(idle);
    Anchor style;
    for(const size_t count:{3,12,16,32}){
        worker.invalidate();
        std::vector<Lyrics3DItem> items;
        for(size_t i=0;i<count;++i){
            auto line=std::make_shared<const Line>(Line{.text=L"word "+std::to_wstring(i)});
            items.push_back({.token=i+1,.line=std::move(line),.alpha=1,.observedMs=1000,
                             .glowRadius=3.1f,.wordBlock=true});
        }
        MultiCanvas canvas;
        const auto api=canvas.api();
        Lyrics3DRenderer renderer;
        const auto allDrawn=[&](const Lyrics3DMetrics& metrics){
            return size_t(std::ranges::count(metrics.sources,true,&Lyrics3DMetrics::Source::drawn))==count;
        };
        const auto paint=[&](HudStats* stats,lyrics3d::RenderBudget budget={}){
            RasterWorker::Frame frame{worker,worker.generation(),1};
            return renderer.paint(api,items,style,1920,1080,1000,stats,nullptr,nullptr,&frame,budget);
        };
        const auto deadline=GetTickCount64()+10000;
        while(true){
            const auto ready=paint(nullptr);
            assert(!canvas.liveCount);
            if(size_t(std::ranges::count_if(ready.sources,[](auto s){return s.width>0;}))==count)break;
            assert(GetTickCount64()<deadline);
            Sleep(1);
        }
        for(auto& item:items)
            item.quad={{-380,70},{400,100},{350,270},{-350,230},true};
        HudStats first;
        assert(allDrawn(paint(&first)));
        assert(first.warpPixels3D>0&&first.uploadBytes3D==canvas.uploadedBytes&&first.drawCalls3D==count);
        assert(first.warpPixels3D<=512*1024&&first.uploadBytes3D<=2*1024*1024);
        for(auto& item:items){
            item.tint[0]=.6f;item.alpha=.7f;item.glowRadius=3.9f;item.ageSec=.5f;
        }
        HudStats animated;
        assert(allDrawn(paint(&animated)));
        assert(animated.cacheHits3D==2*count&&!animated.warpPixels3D&&!animated.uploadBytes3D);
        assert(canvas.tintR==.6f&&std::abs(canvas.alpha-.7f*style.lyrics3dStyle.opacity*.01f)<1e-6f);

        // A new camera sample changes perspective. Reserve one call for the
        // primary line even when it appears after the decorative blocks.
        for(auto& item:items){++item.cameraEpoch;item.quad.tr.y+=25;}
        items.back().wordBlock=false;
        HudStats limited;
        const auto degraded=paint(&limited,{.maxWarpPixels=8192,.maxUploadBytes=32768,.maxDrawCalls=1});
        assert(degraded.sources[0].drawn&&degraded.sources[0].token==count);
        assert(limited.degradations3D>=count&&limited.warpPixels3D<=8192&&limited.uploadBytes3D<=32768);
        assert(limited.drawCalls3D==1&&canvas.liveCount==count);
        HudStats restored;
        assert(allDrawn(paint(&restored))&&restored.warpPixels3D>limited.warpPixels3D);
        std::cout<<"W9 "<<count<<" blocks: warp="<<first.warpPixels3D<<", upload="<<first.uploadBytes3D
                 <<", warm hits="<<animated.cacheHits3D<<", limited warp="<<limited.warpPixels3D
                 <<", limited upload="<<limited.uploadBytes3D<<", degradations="<<limited.degradations3D<<"\n";
        renderer.clear(api);
        assert(!canvas.liveCount);
    }

    MultiCanvas canvas;
    const auto api=canvas.api();
    Lyrics3DRenderer renderer;
    auto line=std::make_shared<const Line>(Line{.text=L"upload retry"});
    const Lyrics3DItem item{1,line,{{10,10},{160,10},{160,65},{10,65},true},1,1000};
    canvas.failUpdate=true;
    HudStats failed,retried;
    assert(!renderer.paint(api,{&item,1},style,320,200,1000,&failed).sources[0].drawn&&!canvas.liveCount);
    assert(renderer.paint(api,{&item,1},style,320,200,1000,&retried).sources[0].drawn&&canvas.liveCount==1);
    assert(!retried.warpPixels3D&&retried.uploadBytes3D==failed.uploadBytes3D&&retried.uploadBytes3D);
    renderer.clear(api);
    assert(!canvas.liveCount);

    const std::array<uint8_t,16> glyph{255,255,255,255,255,255,255,255,
                                        255,255,255,255,255,255,255,255};
    lyrics3d::WarpSource source;
    source.prepare(glyph,2,2);
    lyrics3d::WarpCache warp;
    std::vector<uint8_t> pixels;
    lyrics3d::RenderBudget budget{.maxWarpPixels=600,.maxUploadBytes=2400};
    const lyrics3d::ScreenQuad large{{-100000,-100000},{20,-100000},{20,30},{-100000,30},true};
    const auto clipped=warp.warp(source,1,large,640,480,pixels,1024,128,64,&budget);
    assert(!clipped.empty&&clipped.drawW==20&&clipped.drawH==30&&clipped.bytes()==2400);
    assert(budget.warpPixels==600&&budget.degradations==1);

    auto ring=std::make_unique<lc::perf::Ring>();
    ring->push({.hud=retried});
    FILE* file{};
    assert(!tmpfile_s(&file)&&file&&ring->write(file));
    rewind(file);
    char row[1024];
    assert(fgets(row,sizeof row,file)&&std::string_view(row).ends_with(
        "warp_3d_us,warp_3d_pixels,upload_3d_bytes,cache_3d_hits,render_3d_degradations,draw_3d_calls\n"));
    assert(fgets(row,sizeof row,file)&&std::string_view(row).ends_with(
        ",0,"+std::to_string(retried.uploadBytes3D)+",2,0,1\n"));
    assert(!fclose(file));
}

void yu7Skyscreen(){
    MultiCanvas canvas;
    const auto api=canvas.api();
    Lyrics3DRenderer renderer;
    Anchor style;
    style.lyrics3d.enabled=true;
    style.lyrics3d.visualStyle=lyrics3d::StyleYU7Skyscreen;
    style.lyrics3d.yu7Theme=lyrics3d::Yu7ThemeAuto;
    style.lyrics3d.yu7AmbientBar=true;
    style.lyrics3dStyle.language=Dual;
    auto mk=[](uint64_t tok,uint32_t track,const wchar_t* text,size_t origAt,const wchar_t* next){
        auto l=std::make_shared<Line>();
        l->token=tok;l->track=track;l->station=1;l->music=true;
        l->text=text;l->originalAt=origAt;l->next=next;
        return l;
    };
    auto line1=mk(1,1001,L"霓虹映在海湾\nNeon glows across the bay",7,L"沿途微风轻吹");
    auto line2=mk(2,1001,L"沿途微风轻吹\nMidnight breeze along the shore",7,L"");
    auto line3=mk(3,2002,L"下一首歌响起\nNext song starts in Vice City",7,L"");

    const Lyrics3DItem item1{1,line1,{},1.f,1000,0.4f,3.2f,false,0.f};
    renderer.paint(api,std::span{&item1,1},style,1920,1080,1000);
    const int song1Palette=renderer.activeYu7RandomPalette();
    assert(canvas.peakLive>0&&canvas.peakLive<=4&&canvas.drawCalls>0);

    // Inter-line pause hold: empty item list must still keep held lyric & wings drawn.
    const int drawsBeforePause=canvas.drawCalls;
    renderer.paint(api,std::span<const Lyrics3DItem>{},style,1920,1080,1800);
    assert(canvas.drawCalls>drawsBeforePause);

    // Second line in same song keeps same random palette and fixed <= 4 handles.
    const Lyrics3DItem item2{2,line2,{},1.f,2200,0.6f,3.0f,false,0.f};
    renderer.paint(api,std::span{&item2,1},style,1920,1080,2200);
    assert(renderer.activeYu7RandomPalette()==song1Palette&&canvas.peakLive<=4);

    // New song picks a different non-repeating random palette.
    const Lyrics3DItem item3{3,line3,{},1.f,3000,0.3f,3.0f,false,0.f};
    renderer.paint(api,std::span{&item3,1},style,1920,1080,3000);
    assert(renderer.activeYu7RandomPalette()!=song1Palette&&canvas.peakLive<=4);

    // Switching back to Classic releases all YU7 handles with zero leaks.
    style.lyrics3d.visualStyle=lyrics3d::StyleClassic;
    renderer.paint(api,std::span<const Lyrics3DItem>{},style,1920,1080,3200);
    assert(canvas.liveCount==0);
    renderer.clear(api);
    assert(canvas.liveCount==0);
}

void panoramaChangesAndRecovery(){
    Anchor style;
    auto& cfg=style.lyrics3d;
    cfg.enabled=true;
    cfg.visualStyle=lyrics3d::StyleYU7Skyscreen;
    cfg.yu7WingDensity=0;
    cfg.yu7AmbientBar=true;
    cfg.yu7Karaoke=cfg.yu7Sparkles=false;
    auto line=std::make_shared<const Line>(Line{.token=1,.text=L"Morning\nMorning clouds pass over the harbor",
                                               .originalAt=8,.music=true});
    Lyrics3DItem item{1,line,{},1.f,1000,1.f,3.f,false};
    MultiCanvas canvas;
    const auto api=canvas.api();
    Lyrics3DRenderer renderer;
    uint64_t now=1000;
    const auto paint=[&](bool active=true){
        now+=50;
        const auto items=active?std::span<const Lyrics3DItem>{&item,1}:std::span<const Lyrics3DItem>{};
        return renderer.paint(api,items,style,360,640,now).sources[0];
    };
    assert(!paint().drawn);
    const auto dual=paint();
    assert(dual.drawn);
    const auto badBar=canvas.ambientId;
    canvas.failDrawId=badBar;
    paint();
    assert(!canvas.widths[badBar]);
    paint();
    assert(canvas.ambientId!=badBar&&canvas.widths[canvas.ambientId]==256);
    for(int i=0;i<9;++i)paint();
    const auto single=std::make_shared<const Line>(Line{.token=1,.text=L"Morning",.music=true});
    item.line=single;
    style.lyrics3dStyle.language=Chinese;
    const auto chinese=paint();
    assert(chinese.drawn&&chinese.height<dual.height);
    const int uploads=canvas.centerUploads;
    item.line=std::make_shared<const Line>(Line{.token=1,.text=L"Morning",.next=L"A cloud passes",.music=true});
    assert(paint().drawn&&canvas.centerUploads==uploads+1);
    const auto withNext=canvas.centerPixels;
    item.line=std::make_shared<const Line>(Line{.token=1,.text=L"Morning",.next=L"The hills are quiet",.music=true});
    assert(paint().drawn&&canvas.centerPixels!=withNext);
    const int uploadsBeforeFontReload=canvas.centerUploads;
    style.type.resources=std::make_shared<TypefaceResources>(TypefaceResources::Files{});
    assert(paint().drawn&&canvas.centerUploads==uploadsBeforeFontReload+1);

    // The first allocation at these dimensions holds the sharp mask, the second holds the glow.
    // Leave an established cue in the held slot and force the new cue to fail during glow allocation.
    item.line=single;
    paint();
    item.token=2;
    // Measure the allocator request including any STL alignment padding.
    captureAllocationSize=&failAllocationSize;
    std::vector<uint8_t> allocationProbe(size_t(chinese.width)*chinese.height);
    captureAllocationSize=nullptr;
    assert(failAllocationSize>=allocationProbe.size());
    allocationsUntilFailure=2;
    const auto failed=paint();
    assert(allocationsUntilFailure==0);
    assert(failed.drawn&&failed.token==1);
    assert(paint(false).token==1);
    assert(!paint().drawn);
    const auto retried=paint();
    assert(retried.drawn&&retried.token==2);

    cfg.yu7WingDensity=8;
    for(int i=0;i<6;++i)paint();
    assert(canvas.wingDraws>0&&canvas.peakLive<=4);
    for(int i=0;i<170;++i)paint(false);
    assert(!paint(false).token);
    assert(!paint().drawn);
    const auto returned=paint();
    assert(returned.drawn&&returned.token==2);
    renderer.clear(api);
    assert(canvas.liveCount==0);
}

void panoramaSmallViewports(){
    Anchor style;
    for(const auto [width,height]:{std::pair{320,200},std::pair{360,640},
                                  std::pair{40,2000},std::pair{2000,40}}){
        const auto layout=yu7::computeLayout(style,width,height);
        assert(layout.centerW>0&&layout.centerW<=width*.78f);
        assert(layout.leftW>0&&layout.leftW<=width*.44f);
        assert(layout.barW>0&&layout.barW<=width*.96f);
        assert(layout.bounds.x>=0&&layout.bounds.x+layout.bounds.w<=width);
        assert(layout.bounds.y>=0&&layout.bounds.y+layout.bounds.h<=height);
    }
    const auto normal=yu7::computeLayout(style,1920,1080);
    style.lyrics3dStyle.scale=210;
    assert(yu7::computeLayout(style,1920,1080).centerW==normal.centerW);
    style.lyrics3d.panoramaScale=150;
    assert(yu7::computeLayout(style,1920,1080).centerW>normal.centerW);
}

void panorama2DAppearance(){
    Anchor style;
    style.usePanorama(true);
    style.lyrics3d.yu7Theme=lyrics3d::Yu7ThemeRose;
    style.lyrics3d.yu7WingDensity=0;
    style.lyrics3d.yu7AmbientBar=style.lyrics3d.yu7Sparkles=style.lyrics3d.yu7Karaoke=false;
    const auto first=std::make_shared<const Line>(Line{.token=1,.text=L"First line",.music=true});
    const auto second=std::make_shared<const Line>(Line{.token=2,.text=L"Second line",.music=true});
    const Lyrics3DItem oldCue{1,first,{},1.f,1000,0.f,3.f};
    const Lyrics3DItem newCue{2,second,{},1.f,1300,0.f,3.f};

    for(int opacity:{0,10,20,100})for(bool enabled:{false,true}){
        style.opacity=opacity;
        style.lyrics3d.enabled=enabled;
        MultiCanvas canvas;
        Lyrics3DRenderer renderer;
        const auto api=canvas.api();
        const auto screen=yu7::screenStyle(style);
        assert(!renderer.paint(api,std::span(&oldCue,1),screen,1920,1080,1000).sources[0].drawn);
        const auto shown=renderer.paint(api,std::span(&oldCue,1),screen,1920,1080,1080).sources[0];
        assert(shown.drawn==(opacity>0));
        if(opacity>0)assert(std::abs(canvas.alpha-opacity*.01f)<.001f);
        else assert(!canvas.drawCalls&&!canvas.centerUploads);
        renderer.clear(api);
    }

    {
        Fonts fonts;
        fonts.faces[1]={L"Arial",L"Arial",{}};
        fonts.faces[2]={L"Consolas",L"Consolas",{}};
        fonts.select(style.type,1);
        style.opacity=100;
        style.lyrics3d.yu7WingDensity=8;
        MultiCanvas canvas;
        Lyrics3DRenderer renderer;
        const auto api=canvas.api();
        for(uint64_t now:{1000,1080,1160,1240})
            renderer.paint(api,std::span(&oldCue,1),yu7::screenStyle(style),1920,1080,now);
        const auto arial=canvas.centerPixels;
        const int uploads=canvas.centerUploads;
        fonts.select(style.type,2);
        const auto screen=yu7::screenStyle(style);
        assert(screen.type.sameRaster(style.type));
        assert(renderer.paint(api,std::span(&oldCue,1),screen,1920,1080,1320).sources[0].drawn);
        assert(canvas.centerUploads==uploads+1&&canvas.centerPixels!=arial);
        renderer.clear(api);
        style.lyrics3d.yu7WingDensity=0;
    }

    const auto transition=[&](bool enabled,float fade3D,int fade2D){
        style.opacity=100;
        style.lyrics3d.enabled=enabled;
        style.lyrics3d.fadeInSec=style.lyrics3d.fadeOutSec=fade3D;
        style.motion.fadeInMs=style.motion.fadeOutMs=fade2D;
        MultiCanvas canvas;
        Lyrics3DRenderer renderer;
        const auto api=canvas.api();
        const auto screen=yu7::screenStyle(style);
        renderer.paint(api,std::span(&oldCue,1),screen,1920,1080,1000);
        for(uint64_t now:{1100,1200,1290})
            renderer.paint(api,std::span(&oldCue,1),screen,1920,1080,now);
        const auto start=renderer.paint(api,std::span(&newCue,1),screen,1920,1080,1300).sources[0];
        assert(start.drawn==(fade2D==0));
        if(fade2D>0)assert(canvas.centerUploads>0); // Outgoing pixels cannot acknowledge the new cue.
        assert(renderer.paint(api,std::span(&newCue,1),screen,1920,1080,1380).sources[0].drawn);
        renderer.clear(api);
        return canvas.centerPixels;
    };
    const auto timed=transition(false,.2f,250);
    assert(timed==transition(true,1.f,250));
    assert(timed!=transition(true,1.f,0));
}

}

int main(){
    _set_error_mode(_OUT_TO_STDERR);
    panoramaSmallViewports();
    const auto file=std::filesystem::temp_directory_path()/
        (L"lc-lyrics3d-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L".ini");
    persistence(file);
    assert(std::filesystem::remove(file));
    appearance();
    wordBlockBudget();
    yu7Skyscreen();
    panoramaChangesAndRecovery();
    panorama2DAppearance();
    std::cout<<"lyrics3d persistence, appearance, panorama layout and recovery passed\n";
}
