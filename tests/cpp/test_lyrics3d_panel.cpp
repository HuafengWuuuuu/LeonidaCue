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
#include "../../src/menu.hpp"
#include <cassert>
#include <iostream>

using namespace caption;

namespace {

static_assert(std::wstring_view(menu::backdropLabel)==L"背景不透明度");
static_assert(std::wstring_view(menu::lyrics3dMetrics[int(menu::Lyrics3DField::Backdrop)].label)==L"背景不透明度");
static_assert(menu::lyrics3dGroupLabels[0]==std::wstring_view(L"基础"));
static_assert(menu::lyrics3dGroupLabels[1]==std::wstring_view(L"跟随"));
static_assert(menu::lyrics3dGroupLabels[2]==std::wstring_view(L"空间"));
static_assert(menu::lyrics3dGroupLabels[3]==std::wstring_view(L"外观"));
static_assert(menu::lyrics3dGroupLabels[4]==std::wstring_view(L"天际屏"));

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
    music.lyrics3d={true,false,false,177,1.9f,.67f,1.26f,49.f,31.f,63.4f,57.f,58.f,9.8f,-3.7f,60,false,true,false};
    music.lyrics3d.facingMode=lyrics3d::FacingEntity;
    music.lyrics3d.backsideMode=lyrics3d::BacksideFlipReadable;
    music.lyrics3d.vehicleOnly=true;
    music.lyrics3d.visualStyle=lyrics3d::StyleYU7Skyscreen;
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
    music.lyrics3d.yu7ZhFont=lyrics3d::Yu7ZhXiaoWei;
    music.lyrics3d.yu7EnFont=lyrics3d::Yu7FontDancing;
    music.lyrics3dStyle={Typeface{},374,29,65,2,Dual,true,false};
    music.lyrics3dStyle.originalStyle={157,37,500,4,2.3f};
    auto& style=music.lyrics3dStyle.type;
    fonts.select(style,2);
    style.weight=700;style.ink=6;style.outline=3.7f;
    assert(source.save());
    const auto origKey=[&](const wchar_t* key){return GetPrivateProfileIntW(L"Lyrics3D",key,999,file.c_str());};
    assert(origKey(L"OrigScale")==157&&origKey(L"OrigOpacity")==37&&origKey(L"OrigWeight")==500&&
           origKey(L"OrigInk")==4&&origKey(L"OrigOutlineTenths")==23);
    assert(origKey(L"FacingMode")==lyrics3d::FacingEntity&&origKey(L"BacksideMode")==lyrics3d::BacksideFlipReadable);
    assert(origKey(L"VehicleOnly")==1&&origKey(L"VisualStyle")==lyrics3d::StyleYU7Skyscreen&&
           origKey(L"YU7Theme")==lyrics3d::Yu7ThemeViceCyan&&origKey(L"YU7CenterScale")==125&&
           origKey(L"YU7ZhFont")==lyrics3d::Yu7ZhXiaoWei&&origKey(L"YU7EnFont")==lyrics3d::Yu7FontDancing);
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
    assert(actual.lyrics3d.facingMode==lyrics3d::FacingFixedWorld&&actual.lyrics3d.backsideMode==lyrics3d::BacksideMirror);
    const auto& defaultStyle=actual.lyrics3dStyle;
    assert(defaultStyle.scale==100&&defaultStyle.opacity==70&&defaultStyle.backdrop==0);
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
        L"FollowPosition=99\r\nFollowView=-5\r\nLanguage=10\r\nAlign=-5\r\nShowTitle=2\r\nShowNotes=-1\r\n"
        L"FacingMode=99\r\nBacksideMode=-2\r\n"
        L"Scale=999\r\nWeight=100\r\nOpacity=3\r\nBackdrop=101\r\nInk=19\r\nOutlineTenths=-1\r\n"
        L"OrigScale=999\r\nOrigOpacity=3\r\nOrigWeight=749\r\nOrigInk=-1\r\nOrigOutlineTenths=100\r\n"));
    loaded.readConfig(fonts);
    const lyrics3d::Config clamped{true,false,true,180,.1f,1.f,.2f,8.f,45.f,10.f,65.f,60.f,10.f,-4.f,60,false,
                                  true,false,lyrics3d::FacingCamera,lyrics3d::BacksideMirror};
    assert(actual.lyrics3d==clamped);
    const auto& bounded=actual.lyrics3dStyle;
    assert(bounded.scale==400&&bounded.opacity==20&&bounded.backdrop==100);
    assert(bounded.language==Dual&&bounded.align==0&&bounded.showTitle&&!bounded.showNotes);
    assert(bounded.type.slot==0&&bounded.type.weight==400&&bounded.type.ink==7&&bounded.type.outline==0.f);
    assert((bounded.originalStyle==Anchor::SubStyle{200,20,700,0,6.f}));
    assert(loaded.save());
    wchar_t legacy[16]{};
    assert(GetPrivateProfileStringW(L"Lyrics3D",L"CustomStyle",L"",legacy,16,file.c_str())==0);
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

void yu7Skyscreen(){
    struct MultiCanvas {
        uint32_t nextId{1};
        int liveCount{},peakLive{},drawCalls{};
        CanvasApi api(){
            CanvasApi r{};
            r.ctx=this;
            r.create=[](void* ctx,uint32_t,uint32_t){
                auto* s=static_cast<MultiCanvas*>(ctx);
                s->peakLive=std::max(s->peakLive,++s->liveCount);
                return s->nextId++;
            };
            r.update=[](void*,uint32_t,const uint8_t*,size_t,uint32_t){ return 1; };
            r.draw=[](void* ctx,uint32_t,float,float,float,float,float,float,float,float){
                ++static_cast<MultiCanvas*>(ctx)->drawCalls;
                return 1;
            };
            r.destroy=[](void* ctx,uint32_t){ --static_cast<MultiCanvas*>(ctx)->liveCount; };
            return r;
        }
    };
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

}

int main(){
    _set_error_mode(_OUT_TO_STDERR);
    const auto file=std::filesystem::temp_directory_path()/
        (L"lc-lyrics3d-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L".ini");
    persistence(file);
    assert(std::filesystem::remove(file));
    appearance();
    yu7Skyscreen();
    std::cout<<"lyrics3d persistence, appearance, and yu7 skyscreen passed\n";
}
