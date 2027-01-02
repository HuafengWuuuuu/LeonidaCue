#include "layout_adapter.hpp"
#include "presets.hpp"
#include "display_panel.hpp"
#include "live_sources.hpp"
#include <cassert>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <semaphore>
#include <set>
#include <thread>
using namespace lc;

namespace caption {
struct RasterWorkerTest {
    static void before(RasterWorker& worker,bool (*callback)()){worker.beforeRaster=callback;}
    static bool joined(const RasterWorker& worker){return !worker.thread.joinable();}
    static bool stopping(RasterWorker& worker){
        std::lock_guard guard(worker.mutex);
        return worker.stopped;
    }
    static size_t queued(RasterWorker& worker){
        std::lock_guard guard(worker.mutex);
        return worker.queue.size();
    }
    static bool drained(RasterWorker& worker){
        std::lock_guard guard(worker.mutex);
        return worker.queue.empty()&&!worker.active;
    }
    static bool cached(RasterWorker& worker,const std::wstring& text){
        std::lock_guard guard(worker.mutex);
        return std::any_of(worker.ready.begin(),worker.ready.end(),[&](const auto& entry){
            return entry->key.line.text==text;
        });
    }
};
struct BitmapTest {
    static bool usedGdi(const Bitmap& bitmap){return bitmap.dc!=nullptr;}
    static int cachedFontReferences(const Bitmap& bitmap){
        return int(bool(bitmap.direct.format))+int(bool(bitmap.direct.formatCollection))+
            int(bool(bitmap.direct.layout_));
    }
    static bool face(Bitmap& bitmap,int height,wchar_t (&actual)[LF_FACESIZE]){
        for(const auto& entry:bitmap.fonts)if(entry.font&&entry.height==height){
            Bitmap::Selection selected(bitmap.dc,entry.font);
            return selected.old&&GetTextFaceW(bitmap.dc,LF_FACESIZE,actual)!=0;
        }
        return false;
    }
};
}

static vise_hud_fn hudCallback;
static void* hudUser;
static int uploads,draws,created,destroyed;
static int rejectDraw,rejectUpload;
static bool failLeft,reenterDraw;
static int canvasW,canvasH;
static std::vector<uint8_t> uploaded;
static caption::Box lastBox;
static std::vector<float> drawnAlpha;
struct FakeUI {
    static void render(CaptionDisplay& display,const vise_draw_api_v1& draw,uint64_t now){
        display.render(draw,now);
    }
    static void renderPending(CaptionDisplay& display,const vise_draw_api_v1& draw,uint64_t now){
        display.render(draw,now,nullptr,true);
    }
    static uint64_t laneRetry(const CaptionDisplay& display,unsigned lane){
        return display.laneRetryAt[lane].load();
    }
    static bool connectAt(CaptionDisplay& display,const vise_host_api_v1& host,uint64_t now,
                          CaptionDisplay::CanvasProbe probe){
        display.hudHost=&host;
        return display.serviceConnection(now,nullptr,probe);
    }
    static bool disabled(const CaptionDisplay& display){
        return display.connection==CaptionDisplay::Connection::Disabled;
    }
    static bool missing(const CaptionDisplay& display){
        return display.connection==CaptionDisplay::Connection::Missing;
    }
    static unsigned canvasFailures(const CaptionDisplay& display){
        return display.failedCanvasFrames;
    }
    static void bindNative(NativeDialogue& ui,uintptr_t base){ui.native_.base_=base;}
    static void prepareNative(NativeDialogue& ui,uint8_t* image,uint8_t* manager){
        auto put=[&](auto address,auto value){std::memcpy(address,&value,sizeof value);};
        assert(VirtualAlloc(image+ui.native_.manager_rva,8,MEM_COMMIT,PAGE_READWRITE));
        assert(VirtualAlloc(image+ui.native_.next_id_rva,8,MEM_COMMIT,PAGE_READWRITE));
        put(image+ui.native_.manager_rva,uintptr_t(manager));
        put(image+ui.native_.next_id_rva,123u);
        put(manager+0x68,20u);
        bindNative(ui,uintptr_t(image));
    }
    static const caption::Layer* overheadLayer(const CaptionDisplay& display,uint32_t id){
        for(const auto& layer:display.overheadLayers)if(layer.id==id)return &layer;
        return nullptr;
    }
    static const caption::Layer& barLayer(const CaptionDisplay& display,unsigned lane){
        return display.layers[lane];
    }
    static caption::RasterWorker& worker(CaptionDisplay& display){return display.raster;}
    static auto supersampleLayers(const CaptionDisplay& display){
        return std::array{&display.layers[0],&display.overheadLayers[0],&display.lyrics.title,
                          &display.lyrics.current,&display.lyrics.upcoming};
    }
    static const auto& lyricEffects(const CaptionDisplay& display){return *display.lyrics.effects;}
};
static void drawFrame(float vw=1920,float vh=1080){
    vise_draw_api_v1 d{};
    d.size=sizeof d;d.viewport_width=vw;d.viewport_height=vh;
    hudCallback(hudUser,&d);
}
static void testPendingRaster(const caption::CanvasApi& api){
    struct Source final : caption::Layer::RasterSource {
        bool pending{};
        caption::Bitmap bitmap;
        std::optional<caption::Layer::RasterResult> get(const caption::Line& line,float px,int limit,int align,
                                                       const caption::TypefaceBinding& type)override{
            if(pending&&line.text.find(L"Replacement")!=std::wstring::npos)return {};
            return caption::Layer::rasterize(bitmap,line,px,limit,align,type,nullptr);
        }
    } source;
    vise_draw_api_v1 hud{};
    hud.viewport_width=1920;hud.viewport_height=1080;
    caption::Anchor style;
    style.language=caption::Dual;
    style.opacity=62;
    style.originalStyle={85,73,700,2,3.f};
    style.titleStyle={75,90,400,7,1.f};
    auto lineFor=[&](uint64_t token,const std::wstring& text){
        caption::Line line{token,L"Title\n"+text+L"\nOriginal",5,0xffffff,L"Next\nUpcoming"};
        line.originalAt=7+text.size();line.nextOriginalAt=5;
        line.music=true;line.opacity=style.opacity;
        line.applyStyles(style);
        return line;
    };
    const auto old=lineFor(1,L"Committed"),next=lineFor(2,L"Replacement");
    caption::Box box;
    caption::Layer layer;
    caption::LyricGroup lyrics;
    bool continued=true;
    for(bool rolling:{false,true}){
        bool waiting=false;
        std::vector<uint64_t> shown;
        auto paint=[&](const caption::Line& line){
            return rolling?lyrics.paint(api,hud,style,line,false,box,nullptr,1000,nullptr,&source,&waiting):
                layer.paint(api,hud,style,{line},false,box,nullptr,{},1000,nullptr,&source,&waiting,&shown);
        };
        assert(paint(old)&&!waiting);
        const auto before=box;
        const int priorUploads=uploads,priorDraws=draws;
        shown.clear();
        source.pending=true;
        const bool drawn=paint(next);
        std::cerr<<(rolling?"LyricGroup":"Layer")<<" pending: drawn="<<drawn
                 <<" waiting="<<waiting<<" draws="<<draws-priorDraws<<" uploads="<<uploads-priorUploads<<'\n';
        continued&=drawn&&waiting&&uploads==priorUploads&&draws==priorDraws+(rolling?3:2)&&
            box.x==before.x&&box.y==before.y;
        if(!rolling)assert(shown.empty());
        source.pending=waiting=false;
        assert(paint(next)&&!waiting&&uploads==priorUploads+(rolling?1:2));
        if(!rolling)assert(shown==std::vector<uint64_t>{2});
    }
    lyrics.clear(api);layer.clear(api);
    assert(continued&&"Pending rasters must draw the committed texture");
    std::cout<<"PASS pending layer and rolling lyric rasters draw the committed texture until replacement\n";
}
static void forceGdi(caption::TypefaceBinding& type){
    caption::TypefaceResources::Files files;
    files[0]=L"*.otf";
    type.resources=std::make_shared<caption::TypefaceResources>(std::move(files));
}

static void testIndependentStyles(const caption::CanvasApi& api,const caption::Fonts& fonts){
    using namespace caption;
    vise_draw_api_v1 hud{};
    hud.viewport_width=1920;hud.viewport_height=1600;
    Anchor style;style.custom=true;style.language=Dual;
    fonts.select(style.type,0);
    style.opacity=58;
    style.type.weight=400;style.type.ink=1;style.type.outline=1.3f;
    style.originalStyle={70,82,800,5,4.5f};
    style.titleStyle={120,94,500,7,2.7f};
    style.nextScale=75;style.nextOpacity=42;
    const std::wstring title=L"曲名",chinese=L"海岸\n灯光",original=L"Coast";
    const std::wstring nextChinese=L"向南",nextOriginal=L"South";
    auto makeLine=[&]{
        Line line{1,title+L"\n"+chinese+L"\n"+original,title.size(),0x82f1e7,nextChinese+L"\n"+nextOriginal};
        line.music=true;line.originalAt=title.size()+chinese.size()+2;line.nextOriginalAt=nextChinese.size()+1;
        line.opacity=style.opacity;line.nextScale=style.nextScale;line.nextOpacity=style.nextOpacity;
        line.applyStyles(style);
        return line;
    };
    constexpr float px=40.f;
    Box box;
    for(bool gdi:{false,true}){
        if(gdi)forceGdi(style.type);
        const int limit=style.textLimit(hud.viewport_width);
        Bitmap reference;
        auto band=[&](const std::wstring& text,float base,const Anchor::SubStyle& sub){
            auto face=style.type;
            face.weight=sub.weight;face.ink=sub.ink;face.outline=sub.outline;
            const int wrap=limit-2*std::max(0,padding(sub.outline)-padding(style.type.outline));
            caption::Layer::Image result;
            const float size=base*sub.scale/100.f;
            auto render=gdi?&Bitmap::renderGdi:&Bitmap::renderDirect;
            assert((reference.*render)(text,size,wrap,style.align,result.w,result.h,result.data,0,
                                      0xffffff,face,nullptr));
            for(size_t i=3;i<result.data.size();i+=4)
                result.data[i]=uint8_t((result.data[i]*sub.opacity+50)/100);
            return result;
        };
        auto sameBand=[&](const caption::Layer::Image& image,int top,const caption::Layer::Image& expected){
            int left=(image.w-expected.w)*style.align/2;
            assert(left>=0&&top+expected.h<=image.h);
            for(int y=0;y<expected.h;y++){
                auto row=expected.data.begin()+size_t(y)*expected.w*4;
                assert(std::equal(row,row+expected.w*4,image.data.begin()+(size_t(top+y)*image.w+left)*4));
            }
        };
        const Anchor::SubStyle base{100,style.opacity,style.type.weight,style.type.ink,style.type.outline};
        auto heading=band(title,px,style.titleStyle),zh=band(chinese,px,base),orig=band(original,px,style.originalStyle);
        const float nextPx=px*style.nextScale/100.f;
        auto nextZh=band(nextChinese,nextPx,base),nextOrig=band(nextOriginal,nextPx,style.originalStyle);
        auto line=makeLine();
        LyricGroup rolling;
        assert(rolling.paint(api,hud,style,line,false,box,nullptr,1000));
        sameBand(*rolling.title.rasters.front(),0,heading);
        sameBand(*rolling.current.rasters.front(),0,zh);
        sameBand(*rolling.current.rasters.front(),zh.h,orig);
        sameBand(*rolling.upcoming.rasters.front(),0,nextZh);
        sameBand(*rolling.upcoming.rasters.front(),nextZh.h,nextOrig);
        assert(rolling.lastLine.y>=box.y+heading.h&&rolling.lastNext.y>=rolling.lastLine.y+zh.h+orig.h);
        assert(rolling.current.rendered.slot==style.type.slot&&rolling.current.rendered.family==style.type.family&&
               rolling.current.rendered.fallback==style.type.fallback);
        assert(std::abs(drawnAlpha.back()-style.nextOpacity*.01f)<.0001f);
        rolling.clear(api);

        caption::Layer compact;
        assert(compact.paint(api,hud,style,{line},false,box));
        auto mainHeight=heading.h+zh.h+orig.h;
        const auto& image=*compact.rasters.front();
        assert(image.mainHeight==mainHeight&&image.h==mainHeight+nextZh.h+nextOrig.h);
        sameBand(image,0,heading);
        sameBand(image,heading.h,zh);
        sameBand(image,heading.h+zh.h,orig);
        sameBand(image,mainHeight,nextZh);
        sameBand(image,mainHeight+nextZh.h,nextOrig);
        compact.clear(api);
        line.next.clear();line.nextOriginalAt=0;
        assert(compact.paint(api,hud,style,{line},false,box)&&compact.rasters.front()->h==mainHeight);
        sameBand(*compact.rasters.front(),0,heading);
        sameBand(*compact.rasters.front(),heading.h+zh.h,orig);

        style.language=Original;
        Line only{2,original,0,0xffffff,nextOriginal};only.music=true;only.nextScale=style.nextScale;
        only.nextOpacity=style.nextOpacity;
        only.firstOriginal=only.nextFirstOriginal=true;
        only.applyStyles(style);
        assert(compact.paint(api,hud,style,{only},false,box));
        assert(compact.rasters.front()->mainHeight==orig.h&&compact.rasters.front()->h==orig.h+nextOrig.h);
        sameBand(*compact.rasters.front(),0,orig);
        sameBand(*compact.rasters.front(),orig.h,nextOrig);
        compact.clear(api);
        assert(rolling.paint(api,hud,style,only,false,box,nullptr,1000));
        sameBand(*rolling.upcoming.rasters.front(),0,nextOrig);
        assert(std::abs(drawnAlpha.back()-style.nextOpacity*.01f)<.0001f);
        rolling.clear(api);
        style.language=Dual;
    }
    std::cout<<"PASS DirectWrite and GDI independent title, Chinese, original and upcoming pixels\n";

    fonts.select(style.type,0);
    std::atomic_bool idle{};
    RasterWorker worker(idle);
    assert(worker.start());
    caption::Layer compact;
    LyricGroup rolling;
    auto render=[&]{
        const auto line=makeLine();
        const auto deadline=GetTickCount64()+5000;
        bool compactReady=false,rollingReady=false;
        do {
            RasterWorker::Frame source(worker,worker.generation(),1);
            bool waiting=false;
            compactReady=compact.paint(api,hud,style,{line},false,box,nullptr,{},1000,nullptr,&source,&waiting)&&!waiting;
            waiting=false;
            rollingReady=rolling.paint(api,hud,style,line,false,box,nullptr,1000,nullptr,&source,&waiting)&&
                !waiting&&!rolling.partial;
            if(compactReady&&rollingReady)return;
            Sleep(1);
        }while(GetTickCount64()<deadline);
        assert(compactReady&&rollingReady);
    };
    render();
    for(bool titleEdit:{false,true}){
        auto& sub=titleEdit?style.titleStyle:style.originalStyle;
        for(int field=0;field<5;++field){
            const auto before=compact.rasters.front(),current=rolling.current.rasters.front(),
                       heading=rolling.title.rasters.front(),upcoming=rolling.upcoming.rasters.front();
            switch(field){
                case 0: sub.scale+=5;break;
                case 1: sub.opacity-=10;break;
                case 2: sub.weight=600;break;
                case 3: sub.ink=2;break;
                case 4: sub.outline+=.5f;break;
            }
            render();
            assert(before!=compact.rasters.front()&&before->data!=compact.rasters.front()->data);
            assert((heading!=rolling.title.rasters.front())==titleEdit);
            assert((current!=rolling.current.rasters.front())==!titleEdit);
            assert((upcoming!=rolling.upcoming.rasters.front())==!titleEdit);
        }
    }
    worker.stop();rolling.clear(api);compact.clear(api);
    std::cout<<"PASS async compact and rolling caches invalidate all five attributes independently\n";
}
static void testRasterRetry(){
    using namespace caption;
    using namespace std::chrono_literals;
    static std::atomic_int attempts{};
    std::atomic_bool idle{};
    RasterWorker worker(idle);
    RasterWorkerTest::before(worker,+[]{return ++attempts!=1;});
    assert(RasterWorkerTest::joined(worker));
    const Line line{1,L"Retry the same raster"};
    RasterWorker::Frame frame(worker,worker.generation(),0);
    auto waitFor=[&](auto done){
        const auto deadline=std::chrono::steady_clock::now()+5s;
        do{
            if(done())return;
            std::this_thread::sleep_for(1ms);
        }while(std::chrono::steady_clock::now()<deadline);
        assert(false&&"Raster retry did not run");
    };
    auto get=[&]{return frame.get(line,24,300,0,Typeface{});};
    waitFor([&]{
        if(attempts==0)assert(!get());
        return attempts==1&&RasterWorkerTest::drained(worker);
    });
    assert(!RasterWorkerTest::cached(worker,line.text));
    waitFor([&]{auto result=get();return result&&result->image;});
    assert(attempts==2&&RasterWorkerTest::cached(worker,line.text));
    worker.invalidate();
    assert(!RasterWorkerTest::cached(worker,line.text)&&!get());
    worker.stop();
    assert(RasterWorkerTest::joined(worker)&&!get()&&!worker.start());
    std::cout<<"PASS first raster starts the worker, transient failure retries, invalidation expires images, and stop joins\n";
}

static void testAsyncRaster(const vise_host_api_v1& host,const caption::CanvasApi& api){
    using namespace std::chrono_literals;
    using caption::RasterWorkerTest;
    static std::binary_semaphore entered{0},release{0};
    static std::atomic_bool pause{};
    static std::atomic<DWORD> workerThread{};
    const auto hudThread=GetCurrentThreadId();
    auto hook=+[]{
        workerThread=GetCurrentThreadId();
        if(pause.exchange(false)){
            entered.release();
            assert(release.try_acquire_for(5s));
        }
        return true;
    };
    for(int cycle=0;cycle<3;++cycle){
        CaptionDisplay display;
        display.anchors[0].mode(2);
        display.anchors[1].overhead=1;
        display.anchors[2].mode(2);
        display.anchors[3].mode(2);
        display.anchors[3].rolling=true;
        display.smoothMotion=false;
        display.setHudProfiling(true);
        auto& worker=FakeUI::worker(display);
        RasterWorkerTest::before(worker,hook);
        assert(display.connect(&host,api,true)&&display.connect(&host,api,true));
        assert(RasterWorkerTest::joined(worker));
        const auto now=CaptionDisplay::clockMs(),end=now+30000;
        const caption::CaptionRow first{1,end,0,"Continuing caption"};
        const caption::CaptionRow previous{2,end,2,"Obsolete caption"};
        const caption::CaptionRow extra{3,end,0,"Ready beside a pending row"};
        const caption::CaptionRow latest{4,end,2,"Host: Latest caption",5,0x82f1e7};
        auto until=[&](const char* phase,auto predicate){
            const auto deadline=std::chrono::steady_clock::now()+5s;
            do {
                drawFrame();
                if(predicate())return;
                std::this_thread::sleep_for(1ms);
            }while(std::chrono::steady_clock::now()<deadline);
            std::cerr<<"Async raster test timed out in cycle "<<cycle<<" while waiting for "<<phase<<'\n';
            assert(false&&"Raster worker did not publish the expected image");
        };
        pause=true;
        display.publish({first},now);
        const int before=uploads;
        until("first raster start",[&]{return entered.try_acquire();});
        assert(workerThread!=hudThread);
        for(int i=0;i<4;++i)drawFrame();
        assert(uploads==before&&!display.visible(first.token)&&!FakeUI::laneRetry(display,0));
        assert(!FakeUI::barLayer(display,0).bitmap);
        const auto pendingStats=display.takeHudStats();
        assert(pendingStats.cacheMisses&&!pendingStats.uploadUs&&!pendingStats.layoutUs);
        release.release();
        until("first raster upload",[&]{return display.visible(first.token);});
        const auto readyStats=display.takeHudStats();
        assert(readyStats.cacheHits&&display.takeHudElapsed()>0);

        pause=true;
        display.publish({first,previous},now);
        until("obsolete raster start",[&]{return entered.try_acquire();});
        display.publish({first,latest,extra},now);
        for(int i=0;i<4;++i)drawFrame();
        assert(display.visible(first.token)&&!display.visible(extra.token)&&
               !display.visible(previous.token)&&!display.visible(latest.token));
        assert(!FakeUI::laneRetry(display,0)&&!FakeUI::laneRetry(display,2));
        assert(RasterWorkerTest::queued(worker)>0);
        display.supersample=2;
        display.preview(-1);
        assert(RasterWorkerTest::queued(worker)==0);
        drawFrame();
        assert(RasterWorkerTest::queued(worker)>0);
        display.supersample=4;
        display.preview(-1);
        assert(RasterWorkerTest::queued(worker)==0);
        release.release();
        until("4x replacement rows",[&]{
            return display.visible(first.token)&&display.visible(latest.token)&&display.visible(extra.token);
        });
        assert(!RasterWorkerTest::cached(worker,L"Obsolete caption"));
        const auto& layer=FakeUI::barLayer(display,2);
        assert(!layer.bitmap&&layer.rendered.supersample==4&&layer.cached.front().token==latest.token);
        caption::Layer sync;
        assert(sync.upload(api,layer.cached,layer.rasterSize,layer.wrap,layer.align,layer.center,layer.screen,
                           layer.anchorX,layer.viewport,layer.rendered));
        assert(layer.rasters.front()->data==sync.rasters.front()->data);
        sync.clear(api);
        display.supersample=1;
        wcscpy_s(display.anchors[2].type.family.data(),LF_FACESIZE,L"Arial");
        display.preview(-1);
        const caption::CaptionRow song{5,end,3,"Station\nNew verse",7,0xffffff,{},"Next verse"};
        const caption::OverheadRow head{{6,end,1,"Overhead caption"},{6,1,now,0,7,.2f,.4f,200,true}};
        display.publish({first,latest,extra,song},now,nullptr,false,{head});
        const auto supersampleLayers=FakeUI::supersampleLayers(display);
        until("1x bar, overhead and lyric textures",[&]{return display.visible(song.token)&&display.headVisible(head.row.token)&&
                         layer.rendered.supersample==1&&std::ranges::all_of(supersampleLayers,[](auto* layer){
                             return layer->hasTexture()&&layer->rendered.supersample==1;
                         });});
        assert(std::wstring_view(layer.rendered.family.data())==L"Arial");
        for(auto* rasterLayer:supersampleLayers)assert(!rasterLayer->bitmap);

        pause=true;
        auto revisedSong=song;
        revisedSong.next="Different next verse";
        display.publish({first,latest,extra,revisedSong},now,nullptr,true,{head});
        until("new upcoming lyric raster start",[&]{return entered.try_acquire();});
        assert(display.visible(song.token)&&!FakeUI::laneRetry(display,3));
        release.release();
        until("new upcoming lyric upload",[&]{
            const auto& cached=supersampleLayers.back()->cached;
            return !cached.empty()&&cached.front().text==L"Different next verse";
        });

        auto newRadio=latest,newSong=revisedSong;
        newRadio.token=7;newRadio.text="Host: New radio line";
        newSong.token=8;newSong.text="Station\nNew current verse";
        const int priorDraws=draws;
        drawFrame();
        const int drawsPerFrame=draws-priorDraws;
        pause=true;
        display.publish({first,newRadio,extra,newSong},now,nullptr,true,{head});
        until("replacement raster start",[&]{return entered.try_acquire();});
        for(int i=0;i<4;++i){
            const int beforeDraw=draws,beforeUpload=uploads;
            drawFrame();
            assert(draws-beforeDraw==drawsPerFrame&&uploads==beforeUpload);
            assert(!display.visible(newRadio.token)&&!display.visible(newSong.token));
        }
        release.release();
        until("replacement subtitles displayed",[&]{
            return display.visible(newRadio.token)&&display.visible(newSong.token);
        });

        pause=true;
        display.publish({first,previous},now);
        until("raster in flight at disconnect",[&]{return entered.try_acquire();});
        std::thread releaseOnStop([&]{
            const auto deadline=std::chrono::steady_clock::now()+5s;
            while(!RasterWorkerTest::stopping(worker)){
                assert(std::chrono::steady_clock::now()<deadline);
                std::this_thread::sleep_for(1ms);
            }
            release.release();
        });
        assert(display.disconnect(&host)&&display.disconnect(&host)&&RasterWorkerTest::joined(worker));
        releaseOnStop.join();
    }
    // Destruction also joins a worker which was started without a host callback.
    {
        CaptionDisplay display;
        assert(FakeUI::worker(display).start());
    }
    std::cout<<"PASS async HUD submits without waiting, preserves ready rows, rejects stale work, matches synchronous pixels, and joins\n";
}
static void testSupersampleCaches(const vise_host_api_v1& host,const caption::CanvasApi& api){
    CaptionDisplay display;
    display.anchors[0].mode(2);
    display.anchors[1].overhead=1; // The overhead renderer also supports native bar mode.
    display.anchors[3].mode(2);
    display.anchors[3].rolling=true;
    display.smoothMotion=false;
    assert(display.connect(&host,api));
    const auto now=display.clockMs(),end=now+10000;
    const caption::CaptionRow bar{1,end,0,"电台: 海岸大道\nRadio: Coast road",strlen("电台:"),0x82f1e7};
    const caption::CaptionRow song{2,end,3,"标题\n当前歌词",strlen("标题"),0xffffff,{},"下一句"};
    const caption::OverheadRow head{{3,end,1,"路人：你好"},{3,1,now,0,7,.2f,.4f,200,true}};
    auto layers=FakeUI::supersampleLayers(display);
    std::array<std::shared_ptr<caption::Layer::Image>,5> previous{},first{};
    display.publish({bar,song},now,nullptr,false,{head});
    for(int samples:{4,2,1,4}){
        display.supersample=samples;
        display.preview(-1);
        const int before=uploads;
        drawFrame();
        assert(display.visible(1)&&display.visible(2)&&display.headVisible(3));
        assert(uploads==before+int(layers.size()));
        for(size_t i=0;i<layers.size();++i){
            const auto& layer=*layers[i];
            const auto raster=layer.rasters.at(0);
            assert(layer.rasters.size()==1&&raster!=previous[i]&&layer.rendered.supersample==samples);
            assert(layer.bitmap->actualSupersample()==samples&&!layer.bitmap->dib.image);
            if(!first[i])first[i]=raster;
            else if(samples==4)assert(raster->data==first[i]->data);
            else if(samples==1)assert(raster->data!=first[i]->data);
            previous[i]=raster;
        }
        drawFrame();
        assert(uploads==before+int(layers.size()));
    }
    // The departing lyric can be swapped into the current slot when an
    // upcoming line repeats. The invalidated texture must then be replaced.
    auto repeated=song;
    repeated.token=4;repeated.cue=1;
    repeated.text="标题\n下一句";repeated.next="当前歌词";
    display.publish({bar,repeated},now,nullptr,true,{head});
    drawFrame();
    display.supersample=1;
    display.preview(-1);
    drawFrame();
    repeated.token=5;repeated.cue=2;
    repeated.text=song.text;repeated.next=song.next;
    display.publish({bar,repeated},now,nullptr,true,{head});
    drawFrame();
    const auto& lyric=*layers[3];
    assert(display.visible(5)&&lyric.rendered.supersample==1&&lyric.rasters.size()==1);

    auto& music=display.anchors[3];
    music.language=caption::Dual;
    music.originalStyle={120,67,700,3,1.f};
    music.titleStyle={75,72,500,7,3.f};
    display.preview(3);
    drawFrame();
    const auto& effects=FakeUI::lyricEffects(display);
    const auto& current=effects.windowLayers[2];
    const auto& upcoming=effects.windowLayers[3];
    assert(effects.effectTitle.cached.front().mainStyle==music.titleStyle);
    assert(current.cached.front().text.starts_with(L"South along the coast"));
    assert(effects.companion.cached.front().text.find(L"沿着海岸一路向南")!=std::wstring::npos);
    assert(upcoming.cached.front().originalAt&&upcoming.rendered.weight==music.originalStyle.weight);
    auto oldTitle=effects.effectTitle.rasters.front(),oldUpcoming=upcoming.rasters.front();
    music.originalStyle.weight=800;
    display.preview(3);
    drawFrame();
    assert(upcoming.rasters.front()!=oldUpcoming&&effects.effectTitle.rasters.front()==oldTitle);
    music.rolling=false;
    display.preview(3);
    drawFrame();
    assert(effects.effectStyle==caption::Lyrics2DStyle::Classic2D&&
           effects.effectTitle.rasters.front()==oldTitle&&
           effects.companion.cached.front().text.find(L"沿着海岸一路向南")!=std::wstring::npos);
    assert(display.disconnect(&host));
    std::cout<<"PASS supersample 4x/2x/1x/4x rerasterizes and uploads bar, overhead and three lyric textures\n";
    std::cout<<"PASS edit preview updates bilingual lyrics and preserves independent title with rolling off\n";
}
static void testHudProfiling(const vise_host_api_v1& host,const caption::CanvasApi& api){
    static P clockCalls;
    clockCalls=0;
    testDiagnosticClock=+[]()->P{return 17*++clockCalls;};
    const auto render=[&](bool enabled,bool stages){
        CaptionDisplay display;
        display.anchors[2].mode(2);
        display.smoothMotion=false;
        display.setHudProfiling(enabled,stages);
        assert(display.connect(&host,api));
        const auto now=CaptionDisplay::clockMs();
        caption::CaptionRow row{1,now+10000,2,"电台: 今晚去海边吗？\nBeach tonight?",6,0x82f1e7};
        display.publish({row},now);
        drawFrame();
        assert(display.visible(row.token));
        const auto cold=display.takeHudStats();
        assert(display.takeHudStats()==perf::HudStats{});
        const auto firstPixels=uploaded;
        assert(!firstPixels.empty());
        // Both viewport widths retain the same wrap limit and font size.
        // A viewport change still repacks the canvas from the cached raster.
        const int before=uploads;
        drawFrame(1600,1080);
        assert(uploads==before+1&&uploaded==firstPixels);
        const auto warm=display.takeHudStats();
        drawFrame(1600,1080);
        assert(uploads==before+1&&display.takeHudStats()==perf::HudStats{});
        assert(display.disconnect(&host));
        if(enabled&&stages){
            assert(cold.cacheMisses==1&&cold.cacheHits==0);
            assert(cold.layoutUs&&cold.gdiUs&&cold.downsampleUs&&cold.outlineUs&&cold.uploadUs);
            assert(warm.cacheHits==1&&warm.cacheMisses==0&&warm.uploadUs);
            assert(!warm.layoutUs&&!warm.gdiUs&&!warm.downsampleUs&&!warm.outlineUs);

            // Keep the profiling samples off the stack of the full layout suite.
            auto ring=std::make_unique<perf::Ring>();
            ring->hz=10'000'000;
            perf::Sample sample{};
            sample.hud=cold;
            ring->push(sample);
            sample.hud=warm;
            ring->push(sample);
            FILE* file{};
            assert(!tmpfile_s(&file)&&file&&ring->write(file));
            rewind(file);
            char line[512];
            assert(fgets(line,sizeof line,file)&&std::string_view(line)==
                "set,seq,qpc,qpc_hz,wall_us,cpu_us,scan_retain_us,spatial_us,selection_us,"
                "overhead_us,ui_tick_us,native_query_us,rpm_calls,rpm_us,non_rpm_us,hud_us,budget_3ms,"
                "layout_us,gdi_us,downsample_us,outline_us,upload_us,cache_hits,cache_misses\n");
            for(const auto stats:{cold,warm,cold,warm}){
                std::string suffix;
                for(auto value:{stats.layoutUs,stats.gdiUs,stats.downsampleUs,stats.outlineUs,stats.uploadUs,
                                stats.cacheHits,stats.cacheMisses})suffix+=","+std::to_string(value);
                assert(fgets(line,sizeof line,file)&&std::string_view(line).ends_with(suffix+"\n"));
            }
            assert(!fgets(line,sizeof line,file)&&!fclose(file));
        }else assert(cold==perf::HudStats{}&&warm==perf::HudStats{});
        if(enabled)assert(display.takeHudElapsed()>0);
        else assert(!display.takeHudElapsed());
        return firstPixels;
    };
    const auto baseline=render(false,false);
    assert(!clockCalls);
    assert(render(true,false)==baseline&&clockCalls==6);
    assert(render(true,true)==baseline&&clockCalls>12);
    testDiagnosticClock=nullptr;
    std::cout<<"PASS HUD profiling clocks, cache reuse, atomic reset, CSV columns and identical texture bytes\n";
}
static void testBarSnapshot(const vise_host_api_v1& host,caption::CanvasApi api){
    CaptionDisplay display;
    display.anchors[2].mode(2);
    display.smoothMotion=false;
    struct DrawContext {
        CaptionDisplay& display;
        caption::CaptionRow* replacement{};
    } context{display};
    api.ctx=&context;
    api.draw=[](void* ctx,uint32_t,float,float,float,float,float,float,float,float){
        auto& state=*static_cast<DrawContext*>(ctx);
        if(auto* row=std::exchange(state.replacement,nullptr)){
            state.display.publish({*row},CaptionDisplay::clockMs());
        }
        return 1;
    };
    assert(display.connect(&host,api));
    const auto now=CaptionDisplay::clockMs(),until=now+10000;
    constexpr uint64_t token=802;
    caption::CaptionRow original{token,until,2,"台🎵: 沿着海岸\nAlong the coast",8,0x82f1e7};
    auto replacement=original;
    replacement.text="台🎵: 下一站\nComing up next";
    auto line=[&]() -> const caption::Line& {
        return FakeUI::barLayer(display,2).cached.at(0);
    };
    display.publish({original},now);
    context.replacement=&replacement;
    drawFrame();
    assert(!context.replacement&&display.visible(token)&&line().text==L"台🎵: 沿着海岸\nAlong the coast");
    assert(line().prefix==4&&line().rgb==original.rgb);
    drawFrame();
    assert(display.visible(token)&&line().text==L"台🎵: 下一站\nComing up next");
    const auto pixels=uploaded;
    int before=uploads;
    replacement.observation={now+1,token,3};
    display.publish({replacement},now+1);
    drawFrame();
    assert(uploads==before&&uploaded==pixels);
    drawFrame(1280,720);
    assert(uploads==before+1&&display.visible(token)&&line().prefix==4&&uploaded!=pixels);

    // A cached failed conversion must not hide valid text from a later publication.
    auto invalid=replacement;
    invalid.text="\xff";
    display.publish({invalid},now+2);
    drawFrame();drawFrame();
    assert(!display.visible(token));
    display.publish({replacement},now+3);
    drawFrame();
    assert(display.visible(token)&&line().text==L"台🎵: 下一站\nComing up next");
    display.clear();
    drawFrame();
    assert(!display.visible(token));
    assert(display.disconnect(&host));
    std::cout<<"PASS bar snapshot survives publication during draw, preserves UTF-16 styling, and refreshes text and viewport\n";
}
static void testOverheadPublication(const vise_host_api_v1& host,const caption::CanvasApi& api){
    CaptionDisplay display;
    display.anchors[1].custom=true;
    display.anchors[1].overhead=1;
    dialogue::CustomOutput output(display);
    overhead::Tracker tracker;
    vise_host_api_v1 spatialHost{};
    spatialHost.invoke_native=[](void*,P hash,vise_native_ctx_v1* call)->vise_status_t{
        using namespace overhead_probe;
        call->return_count=3;
        call->returns[0]=1;
        if(hash==camera){
            call->returns[0]=xy(0,0);
            call->returns[1]=0;
        }else if(hash==screen){
            *reinterpret_cast<float*>(call->args[2])=.5f;
            *reinterpret_cast<float*>(call->args[3])=.35f;
        }else assert(hash==playerId||hash==exists||hash==losCoord);
        return VISE_OK;
    };

    struct DrawLog {
        CaptionDisplay& display;
        std::vector<P> tokens;
        std::vector<caption::Box> boxes;
    } log{display};
    auto canvas=api;
    canvas.ctx=&log;
    canvas.draw=[](void* ctx,U id,float x,float y,float,float,float,float,float,float){
        auto& log=*static_cast<DrawLog*>(ctx);
        const auto* layer=FakeUI::overheadLayer(log.display,id);
        assert(layer&&layer->cached.size()==1);
        log.tokens.push_back(layer->cached.front().token);
        log.boxes.push_back({x,y,float(layer->width),float(layer->height)});
        return 1;
    };
    assert(display.connect(&host,canvas));
    constexpr float vw=1280,vh=720;
    vise_draw_api_v1 draw{};
    draw.size=sizeof draw;draw.viewport_width=vw;draw.viewport_height=vh;
    cue::Trace trace;
    dialogue::Events events(trace);
    auto now=CaptionDisplay::clockMs();
    const auto end=now+10000;
    std::vector<overhead::CandidateInput> lines{{501,1,end,1,1,1,{}},{502,1,end,2,2,2,{}}};
    std::array<U,3> distances{250,251,290};
    auto world=[&](U pool){return std::optional{spatial::Point{distances.at(pool-1)/100.f,0,0}};};
    auto track=[&]{
        now+=20;
        tracker.update({true},now,1,lines,{},spatialHost,[&](const auto& line){return world(line.poolId);});
    };
    auto publish=[&]{
        trace.now=now;
        const auto slots=tracker.snapshots();
        std::vector<caption::OverheadRow> rows;
        // Stage in reverse order to exercise publication independently of ticket order.
        for(auto it=slots.rbegin();it!=slots.rend();++it){
            if(!it->visible)continue;
            cue::Choice line;
            line.kind=1;line.token=it->token;line.text=line.plain="Speaker "+std::to_string(line.token);
            dialogue::Ticket ticket;
            ticket.deadline=end;
            output.stageOverhead(rows,line,ticket,events,*it);
        }
        output.publish({},now,{},false,[](P){return false;},std::move(rows));
    };
    auto check=[&](const char* scenario,std::initializer_list<P> expected,bool settle=false){
        const auto frame=[&](P at){
            log.tokens.clear();log.boxes.clear();
            FakeUI::render(display,draw,at);
            if(!std::ranges::equal(log.tokens,expected)){
                std::cerr<<scenario<<" expected canvas:";
                for(P token:expected)std::cerr<<' '<<token;
                std::cerr<<" actual:";
                for(P token:log.tokens)std::cerr<<' '<<token;
                std::cerr<<'\n';
            }
            assert(std::ranges::equal(log.tokens,expected));
            for(size_t i=0;i<log.boxes.size();++i)for(size_t j=0;j<i;++j){
                const auto& box=log.boxes[i];
                const auto& before=log.boxes[j];
                assert(box.x>=before.x+before.w||before.x>=box.x+box.w||
                       box.y>=before.y+before.h||before.y>=box.y+box.h);
            }
        };
        frame(now);
        // A newly promoted head may still be returning from its former offset.
        if(settle)for(int ms=20;ms<=400;ms+=20)frame(now+ms);
        for(size_t i=0;i<log.boxes.size();++i){
            const auto& box=log.boxes[i];
            const auto ideal=caption::overheadBox(vw*.5f,vh*.35f,box.w,box.h,vw,vh,{});
            assert(ideal);
            const float shift=std::hypot(box.x-ideal->x,box.y-ideal->y);
            assert(i==0?shift<=1.f:shift>1.f);
        }
        if(settle)now+=400;
    };

    track();track();publish();check("seed",{501,502});
    distances={251,250,290};
    track();publish();check("M0: 501 at 251 cm vs 502 at 250 cm",{501,502});
    for(U jitter:{1u,10u}){
        distances={260-jitter,260+jitter,290};
        for(int i=0;i<4;++i){
            std::swap(distances[0],distances[1]);
            track();publish();check(jitter==1?"+/-1 cm jitter":"+/-10 cm jitter",{501,502});
        }
    }
    distances={274,250,290};
    track();publish();check("24 cm boundary",{501,502});
    distances={275,250,290};
    track();publish();check("25 cm crossing",{502,501},true);
    distances={250,251,290};
    now+=4;
    assert(tracker.refreshPositions(now,spatialHost,world));
    display.updateOverheadPositions(tracker.snapshots());
    check("position-only refresh",{502,501});
    track();publish();check("farther, numerically larger token keeps priority inside the band",{502,501});

    lines.push_back({503,1,end,3,3,3,{}});
    distances={270,292,252};
    for(int i=0;i<3;++i)track();
    publish();check("three adjacent distances with separate bands",{501,503,502},true);
    lines[2]={504,1,end,4,3,4,{}};
    track();publish();
    assert(!display.headVisible(503)&&display.headVisible(501)&&display.headVisible(502));
    // After the render-only interval, the two continuing rows can use the
    // first LOS turns to renew their samples. The replacement then gets its turn.
    track();track();publish();check("speaker replacement in reused pool slot",{501,504,502});
    assert(!display.headVisible(503)&&display.headVisible(504));
    assert(display.disconnect(&host));
    std::cout<<"PASS Tracker to canvas order and overlap priority: M0 251/250 cm, +/-1 cm, +/-10 cm, "
                "24/25 cm boundary, position refresh, adjacent bands and reused pool slot\n";
}
static void testNativePreviews(){
    struct Journal : cue::EventTap {
        unsigned requests{},subtitles{};
        void push(const char* name,const cue::Choice&,U,P,P)override{
            if(std::string_view(name)=="panel_preview_request")++requests;
            if(std::string_view(name)=="panel_subtitle_preview")++subtitles;
        }
    } journal;
    struct Notices {unsigned adds{},clears{}; bool reject{};} notices;
    vise_host_api_v1 host{};
    host.ctx=&notices;
    host.emit_event=[](void* ctx,vise_str_view_t key,vise_str_view_t data,U)->vise_status_t{
        assert(std::string_view(key.data,key.len)=="leonida.caption.notification");
        auto& states=*static_cast<Notices*>(ctx);
        const auto payload=std::string_view(data.data,data.len);
        if(payload.find("\"kind\":2")!=std::string_view::npos){
            ++states.adds;
            assert(payload.find("字幕预览：接下来是天气预报。~n~Coming up next: the weather forecast.")!=std::string_view::npos);
            assert(std::none_of(payload.begin(),payload.end(),[](unsigned char ch){return ch<0x20||ch==0x7f;}));
        }else{
            ++states.clears;
            assert(payload.find("\"items\":[]")!=std::string_view::npos);
        }
        return states.reject?VISE_ERR_UNAVAILABLE:VISE_OK;
    };
    NativeDialogue unavailable(nullptr),ui(&host);
    cue::Trace trace;trace.tap=&journal;trace.now=CaptionDisplay::clockMs();
    assert(!unavailable.previewNative(0,trace)&&journal.requests==1&&!journal.subtitles);
    auto image=static_cast<uint8_t*>(VirtualAlloc(nullptr,0xb000000,MEM_RESERVE,PAGE_READWRITE));
    assert(image);
    uint8_t manager[0x118]{};
    FakeUI::prepareNative(ui,image,manager);
    assert(ui.previewNative(0,trace)&&journal.requests==2&&journal.subtitles==1);
    std::vector<NativeDialogue::Ticket*> options;
    ui.tick(options,trace);ui.tick(options,trace);
    assert(journal.subtitles==1&&!notices.adds);

    ui.display.anchors[2].mode(1);
    ui.display.anchors[2].language=caption::Dual;
    assert(ui.previewNative(2,trace)&&journal.requests==3);
    ui.tick(options,trace);++trace.now;ui.tick(options,trace);
    assert(notices.adds==1&&!notices.clears);
    trace.now+=3001;ui.tick(options,trace);
    assert(notices.adds==1&&notices.clears==1);
    notices.reject=true;trace.now=CaptionDisplay::clockMs();
    assert(ui.previewNative(2,trace));
    ui.tick(options,trace);++trace.now;ui.tick(options,trace);
    assert(notices.adds==2&&notices.clears==1);
    assert(VirtualFree(image,0,MEM_RELEASE));
    std::cout<<"PASS native preview requests, simulated subtitle send, notification expiry and no retry\n";
}
static void testSongTitleCache(const std::filesystem::path& dir){
    caption::SongTitles titles;
    const auto first=dir/L"song-titles.tsv";
    const auto second=dir/L"song-titles-next.tsv";
    const auto empty=dir/L"song-titles-empty.tsv";
    const auto invalid=dir/L"song-titles-invalid.tsv";
    std::ofstream(second,std::ios::binary)<<"00000065\t新歌名 🎵\n";
    std::ofstream(empty,std::ios::binary).close();
    std::ofstream(invalid,std::ios::binary)<<"00000065\tUncommitted\n000000ca\t\xff\n";

    titles.load(first);
    assert(titles.loaded&&titles.size()==2&&titles.has(101)&&titles.has(202));
    assert(titles.withTitle(101,"first",true)=="歌曲一\nfirst");
    assert(titles.withTitle(101,"second",false)=="歌曲一: second");
    assert(titles.withTitle(303,"lyric",true)=="lyric");
    assert(titles.withTitle(0,"lyric",false)=="lyric");
    assert(titles.withTitle(202,"lyric",false)=="Track B: lyric");
    assert(titles.withTitle(101,"lyric",false)=="歌曲一: lyric");

    const auto formatted=dir/L"song-titles-formatted.tsv";
    for(std::string prefix:{"","\xef\xbb\xbf"}){
        for(const char* ending:{"\n","\r\n"}){
            std::ofstream(formatted,std::ios::binary)<<prefix<<"00000065\t歌曲一"<<ending
                <<"000000ca\tTrack B"<<ending;
            titles.load(formatted);
            assert(titles.loaded&&titles.size()==2);
            assert(titles.withTitle(101,"lyric",false)=="歌曲一: lyric");
            assert(titles.withTitle(202,"lyric",false)=="Track B: lyric");
        }
    }
    for(std::string row:{
        std::string("00000065\tDuplicate\r\n"),std::string("\xef\xbb\xbf""000000ca\tLate BOM\n"),
        std::string("000000ca\tEmbedded\rCR\n"),std::string("000000ca\tBare CR\r"),
        std::string("000000ca\tTab\tinside\n"),std::string("000000ca\t")+std::string(129,'x')+"\n",
        std::string("000000ca\t")+std::string(504,'x')+"\r\n"}){
        std::ofstream(formatted,std::ios::binary)<<"\xef\xbb\xbf""00000065\tUncommitted\r\n"<<row;
        titles.load(formatted);
        assert(!titles.loaded&&titles.size()==0&&titles.withTitle(101,"lyric",false)=="lyric");
    }
    {
        std::ofstream oversized(formatted,std::ios::binary);
        for(int id=1;id<=2048;++id)oversized<<std::format("{:08x}\t",id)<<std::string(128,'x')<<'\n';
    }
    titles.load(formatted);
    assert(!titles.loaded&&titles.size()==0);
    assert(std::filesystem::remove(formatted));

    titles.load(second);
    assert(titles.loaded&&titles.size()==1&&!titles.has(202));
    assert(titles.withTitle(101,"lyric",true)=="新歌名 🎵\nlyric");
    titles.load(empty);
    assert(titles.loaded&&titles.size()==0&&titles.withTitle(101,"lyric",false)=="lyric");
    titles.load(second);
    assert(titles.withTitle(101,"lyric",false)=="新歌名 🎵: lyric");
    titles.load(invalid);
    assert(!titles.loaded&&titles.size()==0&&titles.withTitle(101,"lyric",false)=="lyric");
    titles.load(second);
    assert(titles.withTitle(101,"lyric",false)=="新歌名 🎵: lyric");
    titles.load(dir/L"song-titles-missing.tsv");
    assert(!titles.loaded&&titles.size()==0&&titles.withTitle(101,"lyric",false)=="lyric");

    caption::SongTitles manual;
    manual.names={{101,L"手动 🎵"}};
    assert(manual.withTitle(101,"lyric",false)=="手动 🎵: lyric");
    manual.names.at(101)=L"新版 🎵";
    assert(manual.withTitle(101,"lyric",true)=="新版 🎵\nlyric");
    manual.names.at(101)=std::wstring(1,static_cast<wchar_t>(0xd800));
    assert(manual.withTitle(101,"lyric",false)=="lyric");
    manual.names.clear();
    assert(manual.withTitle(101,"lyric",true)=="lyric");
    assert(std::filesystem::remove(second));
    assert(std::filesystem::remove(empty));
    assert(std::filesystem::remove(invalid));
    std::cout<<"PASS song title formats, reload invalidation and public names fallback\n";
}
static void testMenuHitBoundaries(){
    using namespace menu;
    menu::Frame frame;
    frame.page=Page::Editor;
    frame.captionHandles=true;
    frame.panel={0,0,50,50};
    frame.controls.push_back({{10,10,20,20},Action::Select,3});
    frame.captions[0]=frame.captions[3]={100,100,120,40};
    frame.captions[1]={30,30,30,30};
    const auto check=[&](float x,float y,int selected,Action action,int index){
        const auto hit=frame.hit(x,y,selected);
        assert(hit.action==action&&hit.index==index);
    };
    check(29,29,-1,Action::Select,3);
    check(30,30,-1,Action::None,0);
    check(45,45,1,Action::None,0);
    check(220,140,0,Action::Corner,0);
    check(90,120,0,Action::WidthLeft,0);
    check(230,120,3,Action::WidthRight,3);
    check(160,120,0,Action::Text,0);
    check(160,120,3,Action::Text,3);
    check(160,120,2,Action::Text,3); // Selected box is empty.
    for(int selected:{-1,4,100}){
        check(160,120,selected,Action::Text,3);
        check(90,120,selected,Action::None,0);
    }
    frame.captionHandles=false;
    check(160,120,3,Action::None,0);
    std::cout<<"PASS menu caption hit bounds, panel precedence and selection priority\n";
}
template<class Refresh>
static menu::Frame revealPanelControl(layout_test::Panel& runtime,const Refresh& refresh,
                                     menu::Action action,int index){
    const auto contains=[&](const menu::Frame& f){
        return std::ranges::any_of(f.controls,[&](const auto& hit){
            return hit.action==action&&hit.index==index&&(!hit.track.h||hit.track.h==hit.area.h);
        });
    };
    auto frame=refresh();
    const auto scroll=[&](int delta){
        {
            std::lock_guard lock(lc::PanelMouseRoute::guard);
            lc::PanelMouseRoute::motion.addWheel(static_cast<WORD>(delta));
        }
        runtime.pointer(frame,frame.body.x+8,frame.body.y+80,false);
        frame=refresh();
    };
    if(contains(frame)||!frame.maxScroll)return frame;
    if(frame.scroll)scroll(12000);
    while(!contains(frame)&&frame.scroll<frame.maxScroll){
        const auto before=frame.scroll;
        scroll(-360);
        if(frame.scroll==before)break;
    }
    return frame;
}

static void testPanelGeometry(){
    using enum menu::Action;
    using Page=menu::Page;
    using Target=menu::StyleTarget;
    menu::Surface surface;
    std::vector<uint8_t> pixels;
    menu::Model model;
    model.testing=model.editing=model.dirty=model.canReset=model.canUndo=model.canRedo=true;
    model.capturing=true;
    for(auto page:{Page::Levels,Page::Editor,Page::General,Page::Tools})
      for(int mode:{0,1,2})for(int category=0;category<4;++category)
        for(int requested=0;requested<=int(Target::Overhead);++requested)
          for(bool enabled:{false,true}){
            model.page=page;model.selected=category;model.style.mode(mode);
            model.style.language=enabled?caption::Dual:requested%2;
            model.style.overhead=enabled?2:0;
            model.style.rolling=enabled;
            model.showTitle=enabled?3:0;
            model.styleTarget=static_cast<Target>(requested);
            assert(surface.raster(model,pixels));
            assert(pixels.size()==1024*691*4);
            const auto& hits=surface.controls;
            const auto count=[&](menu::Action action){
                return std::count_if(hits.begin(),hits.end(),[&](const auto& hit){return hit.action==action;});
            };
            const auto expect=[&](menu::Action action,int index,float x,float y,float w,float h){
                const auto hit=std::find_if(hits.begin(),hits.end(),[&](const auto& hit){
                    return hit.action==action&&hit.index==index;
                });
                assert(hit!=hits.end());
                const auto b=hit->area;
                assert(b.x==x&&b.y==y&&b.w==w&&b.h==h);
            };
            assert(count(Category)==4&&count(Select)==4);
            for(int i=0;i<4;++i){
                expect(Select,i,8,56+38.f*i,70,32);
                expect(Category,i,78,56+38.f*i,40,32);
            }
            expect(Close,0,816,8,28,28);
            expect(Undo,0,12,542,54,28);expect(Redo,0,72,542,54,28);
            expect(Cancel,0,694,542,58,28);expect(Save,0,760,542,64,28);
            if(page==Page::Levels||page==Page::Editor){
                expect(Content,0,142,88,114,28);expect(Layout,0,264,88,114,28);
                expect(PresetsTab,0,category==3?508.f:386.f,88,114,28);
                if(category==3)expect(Lyrics3DTab,0,386,88,114,28);
                else assert(count(Lyrics3DTab)==0);
                expect(Reset,0,132,542,80,28);
            }
            if(page==Page::Levels){
                assert(count(Bilingual)==3&&count(NativePreview)==(mode!=2));
                assert(count(SongTitle)==(category==3?(mode==2?1:4):0));
                assert(count(MusicNotes)==(category==3?4:0));
                assert(count(OverheadDistance)==(category==1&&enabled));
                assert(count(OverheadScale)==0&&count(NextScale)==0&&count(NextOpacity)==0);
                assert(count(Scale)==0&&count(Backdrop)==0&&count(ColorStrip)==0);
                if(category!=3)expect(Label,category,780,166,44,24);
                else if(mode==2)expect(SongTitle,0,780,302,44,24);
                expect(FilterCategory,category,780,category==3?175.f:214.f,44,24);
                assert(count(LyricsStyle)==0&&count(Lyrics2DReveal)==0&&count(Lyrics3DYu7Theme)==0);
            }
            if(page==Page::Editor){
                assert(count(Bilingual)==0&&count(MusicNotes)==0&&count(SongTitle)==0);
                assert(count(LyricsStyle)==(category==3?4:0));
                if(mode==2){
                    const float y=menu::appearanceLayoutTop(category,model.style);
                    expect(CenterX,0,264,y,52,28);
                    expect(AutoWidth,0,430,y+2,44,24);
                    expect(WidthSlider,0,496,y+15,324,14);
                    expect(FaceStep,-1,178,y+44,24,24);expect(FaceStep,1,326,y+44,24,24);
                    expect(ApplyType,0,358,y+42,116,28);expect(ResetStyle,0,742,y+86,82,28);
                    const auto target=menu::availableStyle(model.styleTarget,category,model.style,model.showTitle);
                    assert(count(SelectStyle)==(enabled?2+(category==3?2:category==1):1));
                    assert(count(NextScale)==(target==Target::Next)&&count(NextOpacity)==(target==Target::Next));
                    assert(count(OverheadScale)==(target==Target::Overhead));
                    if(category!=3&&target!=Target::Next&&target!=Target::Overhead)
                        expect(ColorStrip,int(menu::HudColor::Ink),146,y+233,674,18);
                }else{
                    expect(NativePreview,0,142,category==3?200.f:170.f,140,28);
                    assert(count(Scale)==0&&count(SelectStyle)==0);
                }
            }
            if(page==Page::General){
                expect(Speaker,0,780,199,44,24);expect(SmoothMotion,0,780,261,44,24);
                assert(count(Supersample)==3);
            }
            if(page==Page::Tools)assert(count(Record)==1&&count(Capture)==1&&count(Marker)==9);
            for(size_t i=0;i<hits.size();++i){
                const auto b=hits[i].area;
                assert(b.w>0&&b.h>0&&b.x>=0&&b.y>=0&&b.x+b.w<=860&&b.y+b.h<=580);
                for(size_t j=0;j<i;++j){
                    const auto o=hits[j].area;
                    assert(b.x+b.w<=o.x||o.x+o.w<=b.x||b.y+b.h<=o.y||o.y+o.h<=b.y);
                    const float x=std::max(b.x,o.x),y=std::max(b.y,o.y);
                    assert(!(hits[i].contains(x,y)&&hits[j].contains(x,y)));
                }
            }
        }
    surface.clear({});
    std::cout<<"PASS 480 panel geometry combinations, exact control positions and zero hit overlap\n";
}
static void testPresetPanel(const fs::path& root,const fs::path& resources){
    using namespace caption::presets;
    using namespace menu;
    using enum Action;
    const auto dir=root/L"plugins/LeonidaCue";
    assert(fs::create_directories(dir));
    const auto file=dir/L"Presets.ini";
    PresetStore fixtures;
    const auto fontFile=resources/L"NotoSansSC-Regular.otf";
    assert(fs::create_directory(dir/L"fonts"));
    assert(fs::copy_file(fontFile,dir/L"fonts/Custom2.ttf"));
    assert(fs::copy_file(fontFile,dir/L"fonts/NotoSansSC-Regular.otf"));
    for(int kind=0;kind<4;++kind){
        auto preset=builtins(kind).front();
        preset.anchor.type.slot=2;
        preset.anchor.lyrics3dStyle.type.slot=2;
        preset.anchor.y=25;
        preset.speaker=false;
        preset.showTitle=2;preset.showNotes=0;
        if(kind==3){
            preset.anchor.usePanorama(true);
            auto& cfg=preset.anchor.lyrics3d;
            cfg.vehicleOnly=true;cfg.carRadioOnly=false;cfg.speedMaxRefMps=83.2f;
            cfg.yu7PosX=71;cfg.yu7PosY=22;cfg.yu7CenterScale=121;cfg.yu7WingSpread=153;
            cfg.panoramaScale=167;
            preset.anchor.lyrics3dStyle.scale=246;
        }
        assert(fixtures.add(kind,preset,L"手动命名"));
    }
    assert(fixtures.save(file));
    layout_test::Panel runtime;
    auto& display=runtime.configure(root);
    assert(!display.fonts.faces[2].label.empty());
    runtime.togglePanel();
    Surface surface;
    std::vector<uint8_t> pixels;
    const auto model=[&]{return runtime.panelModel("ready");};
    const auto render=[&]{
        const auto m=model();
        assert(surface.raster(m,pixels));
        menu::Frame frame{.vw=860,.vh=580};
        surface.setGeometry(m,frame,{0,0,860,580});
        for(size_t i=0;i<frame.controls.size();++i){
            const auto& h=frame.controls[i];
            const auto [x,y,w,height]=h.area;
            if(h.action>PresetsTab&&h.action<=PresetPageStep)
                assert(x>=142&&x+w<=824&&y>=124&&y+height<=406);
            const auto hit=frame.hit(x+w/2,y+height/2,m.selected);
            assert(hit.action==h.action&&hit.index==h.index);
            for(size_t j=0;j<i;++j){
                const auto b=frame.controls[j].area;
                assert(x+w<=b.x||b.x+b.w<=x||y+height<=b.y||b.y+b.h<=y);
            }
        }
        return frame;
    };
    const auto press=[&](const menu::Frame& frame,Action action,int index){
        const auto hit=std::ranges::find_if(frame.controls,[&](const Hit& h){return h.action==action&&h.index==index;});
        assert(hit!=frame.controls.end());
        const auto [x,y,w,h]=hit->area;
        runtime.pointer(frame,x+w/2,y+h/2,true);
        runtime.pointer(frame,x+w/2,y+h/2,false);
    };
    const auto click=[&](Action action,int index=0){press(render(),action,index);};
    const auto count=[&](Action action){return std::ranges::count(render().controls,action,&Hit::action);};
    const auto checkFonts=[&](const caption::Anchor& anchor,int slot,int kind){
        caption::TypefaceBinding expected{caption::Typeface{}};
        const auto check=[&](const auto& type){
            expected=type;
            display.fonts.select(expected,slot);
            assert(type.slot==slot&&type.resources&&type.sameRaster(expected));
        };
        check(anchor.type);
        if(kind==3)check(anchor.lyrics3dStyle.type);
    };
    for(int kind=0;kind<4;++kind){
        click(Select,kind);
        const auto original=display.anchors[kind];
        click(PresetsTab);
        auto m=model();
        assert(m.page==Page::Presets&&m.presetPage==0&&!m.editing);
        assert(std::ranges::count(render().controls,Lyrics3DTab,&Hit::action)==(kind==3));
        const auto official=builtins(kind);
        assert(m.builtinPresets.size()==official.size()&&m.userPresetCount==1);
        assert(m.builtinPresets[0].summary==summarize(kind,official[0]));
        assert(m.userPresets[0].name==L"手动命名"&&
               m.userPresets[0].summary==summarize(kind,fixtures.user[kind][0]));
        click(PresetApplyBuiltin);
        m=model();
        assert(m.editing&&m.canUndo&&m.dirty&&m.builtinPresets[0].applied);
        checkFonts(m.style,0,kind);
        click(PresetApplyUser);
        m=model();
        assert(m.style.y==25&&m.userPresets[0].applied);
        checkFonts(m.style,2,kind);
        if(kind<3)assert(!m.labels[kind]&&display.labels[kind]);
        else assert(m.showTitle==2&&m.showNotes==0&&display.showTitle==1&&display.showNotes==1);
        click(Undo);
        assert(model().builtinPresets[0].applied&&model().canRedo);
        if(kind<3)assert(model().labels[kind]);
        else{
            assert(model().showTitle==1&&model().showNotes==3);
            assert(model().style.lyrics3d.panoramaScale==100&&model().style.lyrics3dStyle.scale==100);
        }
        click(Redo);
        assert(model().userPresets[0].applied);
        if(kind==3){
            const auto& anchor=display.anchors[3];
            assert(anchor.lyrics3d==fixtures.user[3][0].anchor.lyrics3d&&anchor.lyrics3dStyle.scale==246);
        }
        click(PresetSaveNew);
        const auto autoName=fixtures.nextAutoName(kind);
        assert(model().userPresets[1].name==autoName&&model().userPresets[1].applied);
        PresetStore persisted;
        persisted.load(file);
        assert(sameSettings(kind,persisted.user[kind][0],persisted.user[kind][1]));
        click(PresetApplyBuiltin);
        click(PresetOverwrite);
        persisted.load(file);
        assert(persisted.user[kind][0].name==L"手动命名"&&
               sameSettings(kind,persisted.user[kind][0],official[0]));
        click(Cancel);
        assert(model().page==Page::Presets&&!model().editing&&display.anchors[kind]==original);
        assert(display.showTitle==1&&display.showNotes==1);
        for(int n=2;n<8;++n)click(PresetSaveNew);
        const int last=kind==3?3:2;
        assert(model().userPresetCount==8&&model().presetPage==last&&model().presetPageCount==last+1);
        assert(count(PresetSaveNew)==0&&count(PresetPageStep)==1&&count(PresetDelete)==2);
        click(PresetPageStep,-1);
        assert(model().presetPage==last-1&&count(PresetPageStep)==2);
        click(PresetPageStep,1);
        const auto stale=render();
        click(PresetDelete,7);
        press(stale,PresetDelete,6);
        assert(model().userPresetCount==7);
        click(PresetDelete,6);
        assert(model().userPresetCount==6&&model().presetPage==last-1&&model().presetPageCount==last);
        click(PresetPageStep,-1);
        if(kind==3)click(PresetPageStep,-1);
        const auto committed=display.anchors;
        CaptionDisplay reopened;
        click(PresetApplyUser,1);
        if(kind==3){
            const auto draft=display.anchors;
            const auto displayFile=dir/L"Display.ini";
            const HANDLE lock=CreateFileW(displayFile.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
            assert(lock!=INVALID_HANDLE_VALUE);
            click(Save);
            assert(display.anchors==committed&&display.showTitle==1&&display.showNotes==1);
            reopened.configure(displayFile);
            assert(reopened.anchors==committed&&!model().editing);
            assert(CloseHandle(lock));
            runtime.togglePanel();
            assert(display.anchors==draft&&model().editing&&model().showTitle==2&&model().showNotes==0);
            click(Undo);assert(display.anchors==committed);
            click(Redo);assert(display.anchors==draft);
        }
        click(Save);
        assert(!model().editing&&model().userPresets[1].applied);
        reopened.configure(dir/L"Display.ini");
        if(kind<3)assert(!reopened.labels[kind]);
        else assert(reopened.showTitle==2&&reopened.showNotes==0&&reopened.anchors[3]==display.anchors[3]);
    }
    click(Select,0);
    assert(model().page==Page::Levels);
    click(PresetsTab);
    click(PresetPageStep,1);
    click(PresetsTab);
    assert(model().presetPage==0);
    const HANDLE locked=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    assert(locked!=INVALID_HANDLE_VALUE);
    click(PresetDelete);
    assert(model().userPresetCount==6&&model().note.find(L"Presets.ini")!=std::wstring::npos);
    CloseHandle(locked);
    for(int n=6;n>0;--n){
        click(PresetDelete);
        assert(model().userPresetCount==n-1);
    }
    assert(model().userPresets.empty()&&count(PresetPageStep)==0&&count(PresetSaveNew)==1);
    surface.clear({});
    display.fonts.clear();
    assert(fs::remove_all(root)>0);
    std::cout<<"PASS preset controls and geometry for all categories, font rebinding, drafts and persistence\n";
}
static void testLyrics3DPanel(const fs::path& root){
    using namespace menu;
    using enum Action;
    static_assert(std::wstring_view(lyrics3dRadioRangeLabel)==L"车内和耳机");
    static_assert(std::wstring_view(lyrics3dFallbackLabel)==L"范围外回退 2D");
    const auto dir=root/L"plugins/LeonidaCue";
    assert(fs::create_directories(dir));
    layout_test::Panel runtime;
    auto& display=runtime.configure(root);
    auto& music=display.anchors[3];
    runtime.selected=3;
    runtime.togglePanel();
    Surface surface;
    std::vector<uint8_t> pixels;
    const auto model=[&]{return runtime.panelModel("ready");};
    const auto render=[&]{
        const auto m=model();
        assert(surface.raster(m,pixels));
        menu::Frame frame{.vw=860,.vh=580};
        surface.setGeometry(m,frame,{0,0,860,580});
        for(size_t i=0;i<frame.controls.size();++i){
            const auto& h=frame.controls[i];
            const auto [x,y,w,height]=h.area;
            assert(x>=0&&y>=0&&w>0&&height>0&&x+w<=860&&y+height<=580);
            if(h.action>=Lyrics3DGroup&&h.action<=Lyrics3DYu7ResetPos)
                assert(x>=142&&y>=120&&x+w<=824&&y+height<=footerTop);
            const auto hit=frame.hit(x+w/2,y+height/2,m.selected);
            assert(hit.action==h.action&&hit.index==h.index);
            for(size_t j=0;j<i;++j){
                const auto b=frame.controls[j].area;
                assert(x+w<=b.x||b.x+b.w<=x||y+height<=b.y||b.y+b.h<=y);
            }
        }
        return frame;
    };
    const auto count=[&](Action action){
        const auto frame=render();
        return std::ranges::count(frame.controls,action,&Hit::action);
    };
    const auto locate=[](const menu::Frame& frame,Action action,int index){
        const auto hit=std::ranges::find_if(frame.controls,[&](const auto& h){return h.action==action&&h.index==index;});
        assert(hit!=frame.controls.end());
        return hit->area;
    };
    const auto click=[&](Action action,int index=0,float fraction=.5f){
        const auto frame=revealPanelControl(runtime,render,action,index);
        const auto [x,y,w,h]=locate(frame,action,index);
        runtime.pointer(frame,x+w*fraction,y+h/2,true);
        runtime.pointer(frame,x+w*fraction,y+h/2,false);
    };
    const auto wheel=[&](int delta){
        const auto frame=render();
        {
            std::lock_guard lock(lc::PanelMouseRoute::guard);
            lc::PanelMouseRoute::motion.addWheel(static_cast<WORD>(delta));
        }
        runtime.pointer(frame,frame.body.x+8,frame.body.y+80,false);
        return render().scroll;
    };
    for(int regularMode:{0,1,2}){
        music.mode(regularMode);
        const auto original=music;
        click(Lyrics3DTab);
        assert(model().page==Page::Lyrics3D&&count(Mode)==3);
        assert(count(Lyrics3DGroup)==4&&count(Lyrics3DYu7Theme)==0);
        assert(count(Lyrics3DSlider)==0&&count(Lyrics3DEnabled)==1);
        assert(!model().canResetLyrics3D);
        click(Lyrics3DEnabled);
        music.musicAudioScope=caption::MusicAudioScope::HeadphonesOnly;
        music.lyrics3d.yu7PosX=95;
        auto beforeScopeChange=music;
        beforeScopeChange.lyrics3d.enabled=false;
        click(Lyrics3DRange,int(caption::MusicAudioScope::HeadphonesOnly));
        click(Lyrics3DEnabled);
        assert(model().canResetLyrics3D);
        click(Lyrics3DReset);
        assert(music==beforeScopeChange&&!model().canResetLyrics3D);
        music=original;

        click(Lyrics3DEnabled);
        click(Lyrics3DLanguage,caption::Chinese);
        for(int style:{1,2}){
            click(Lyrics3DSongStyle,style);
            click(Action::Lyrics3DGroup,int(menu::Lyrics3DGroup::Style));
            assert(count(Lyrics3DStyleTarget)==2);
            click(Lyrics3DStyleTarget,1);
            assert(model().lyrics3dOriginalTarget&&music.lyrics3dStyle.language==caption::Chinese);
            click(Lyrics3DStyleTarget,0);
            click(Action::Lyrics3DGroup,int(menu::Lyrics3DGroup::Basic));
        }
        click(Lyrics3DReset);
        assert(music==original);

        click(Lyrics3DEnabled);
        assert(model().lyrics3dGroup==menu::Lyrics3DGroup::Basic);
        assert(wheel(2400)==0);
        using enum caption::MusicAudioScope;
        assert(count(Lyrics3DRange)==4&&count(Lyrics3DFallback)==1);
        click(Lyrics3DCinematic,caption::lyrics3d::CinematicFallback2D);
        assert(music.lyrics3d.cinematicMode==caption::lyrics3d::CinematicFallback2D);
        click(Lyrics3DRange,int(VehicleOnly));
        assert(music.lyrics3DAudioScope==VehicleOnly&&count(Lyrics3DFallback)==1);
        click(Lyrics3DRange,int(HeadphonesOnly));
        assert(music.lyrics3DAudioScope==HeadphonesOnly&&music.musicAudioScope==All);
        click(Lyrics3DRange,int(All));
        assert(count(Lyrics3DFallback)==0&&music.lyrics3DAudioScope==All);
        click(Undo);
        assert(count(Lyrics3DFallback)==1&&music.lyrics3DAudioScope==HeadphonesOnly);
        click(Redo);
        assert(music.lyrics3DAudioScope==All);

        click(Action::Lyrics3DGroup,int(menu::Lyrics3DGroup::Motion));
        if(!model().advanced){
            assert(count(Lyrics3DSlider)==2);
            click(Advanced);
        }
        assert(count(Lyrics3DSlider)==4&&count(Lyrics3DRange)==0);
        assert(wheel(-240)==model().maxScroll());
        click(Lyrics3DCutFade);
        assert(!music.lyrics3d.cinematicCutFade);
        assert(wheel(240)==0);
        click(Lyrics3DSlider,int(Lyrics3DField::InitialSpeed),1.f);
        assert(music.lyrics3d.initSpeedPct==180);
        click(Lyrics3DStayOnScreen);
        click(Lyrics3DAvoidEntity);
        click(Lyrics3DTransition,caption::lyrics3d::TransitionScale);
        click(Lyrics3DSlider,int(Lyrics3DField::Roll),1.f);
        assert(music.lyrics3d.stayOnScreen&&!music.lyrics3d.avoidEntityOverlap&&
               music.lyrics3d.transitionStyle==caption::lyrics3d::TransitionScale&&music.lyrics3d.rollRandomDeg==30.f);
        click(Lyrics3DFollowView);
        assert(music.lyrics3d.followView&&!music.lyrics3d.followPosition&&count(Lyrics3DSlider)==4);
        click(Lyrics3DFollowPos);
        assert(music.lyrics3d.followPosition&&count(Lyrics3DSlider)==2);
        click(Undo);
        assert(!music.lyrics3d.followPosition&&music.lyrics3d.followView&&count(Lyrics3DSlider)==4);
        click(Redo);
        assert(music.lyrics3d.followPosition&&count(Lyrics3DSlider)==2);
        click(Lyrics3DSlider,int(Lyrics3DField::YawTilt),0.f);
        assert(music.lyrics3d.yawTiltDeg==0.f);
        click(Undo);
        assert(music.lyrics3d.yawTiltDeg==30.f);
        click(Redo);
        assert(music.lyrics3d.yawTiltDeg==0.f);
        click(Lyrics3DSlider,int(Lyrics3DField::YawTilt),1.f);
        assert(music.lyrics3d.yawTiltDeg==60.f);
        using namespace caption::lyrics3d;
        assert(count(Lyrics3DFacing)==3&&count(Lyrics3DBackside)==3);
        assert(locate(render(),Lyrics3DFacing,FacingFixedWorld).h==28.f);
        assert(locate(render(),Lyrics3DBackside,BacksideMirror).y==248.f);
        click(Lyrics3DBackside,BacksideFlipReadable);
        assert(music.lyrics3d.backsideMode==BacksideFlipReadable);
        click(Undo);
        assert(music.lyrics3d.backsideMode==BacksideMirror);
        click(Redo);
        assert(music.lyrics3d.backsideMode==BacksideFlipReadable);
        click(Lyrics3DFacing,FacingEntity);
        assert(music.lyrics3d.facingMode==FacingEntity&&count(Lyrics3DSlider)==3&&count(Lyrics3DBackside)==3);
        click(Lyrics3DSlider,int(Lyrics3DField::YawTilt),0.f);
        assert(music.lyrics3d.yawTiltDeg==0.f);
        click(Lyrics3DSlider,int(Lyrics3DField::MaxYawFollow),1.f);
        assert(music.lyrics3d.maxYawFollowDeg==180.f);
        const auto staleMotion=render();
        click(Lyrics3DFacing,FacingCamera);
        assert(music.lyrics3d.facingMode==FacingCamera&&count(Lyrics3DSlider)==4&&count(Lyrics3DBackside)==0);
        const auto [bx,by,bw,bh]=locate(staleMotion,Lyrics3DBackside,BacksideHide);
        runtime.pointer(staleMotion,bx+bw/2,by+bh/2,true);
        runtime.pointer(staleMotion,bx+bw/2,by+bh/2,false);
        assert(music.lyrics3d.backsideMode==BacksideFlipReadable);
        click(Undo);
        assert(music.lyrics3d.facingMode==FacingEntity&&count(Lyrics3DBackside)==3);
        click(Redo);
        assert(music.lyrics3d.facingMode==FacingCamera&&count(Lyrics3DBackside)==0);
        click(Lyrics3DSlider,int(Lyrics3DField::YawTilt),1.f);
        click(Lyrics3DSlider,int(Lyrics3DField::MaxPitch),1.f);
        assert(music.lyrics3d.yawTiltDeg==60.f&&music.lyrics3d.maxPitchDeg==60.f);


        click(Action::Lyrics3DGroup,int(menu::Lyrics3DGroup::Space));
        if(!model().advanced){
            assert(count(Lyrics3DSlider)==10);
            click(Advanced);
        }
        assert(count(Lyrics3DSlider)==12&&count(Lyrics3DGround)==1&&count(Lyrics3DFacing)==0);
        click(Lyrics3DSlider,int(Lyrics3DField::MaxLines),1.f);
        click(Lyrics3DSlider,int(Lyrics3DField::MaxDistance),1.f);
        click(Lyrics3DSlider,int(Lyrics3DField::LineSpacing),1.f);
        click(Lyrics3DSlider,int(Lyrics3DField::FarFadeStart),1.f);
        assert(music.lyrics3d.maxVisibleLines==6&&music.lyrics3d.maxVisibleDistanceM==250.f&&
               music.lyrics3d.minLineSpacingM==3.5f&&music.lyrics3d.farFadeStartPct==95);
        click(Lyrics3DSlider,int(Lyrics3DField::SpeedMaxRef),1.f);
        assert(music.lyrics3d.speedMaxRefMps==100.f);
        click(Lyrics3DSlider,int(Lyrics3DField::Distance),0.f);
        assert(music.lyrics3d.baseDistanceM==8.f);
        click(Lyrics3DSlider,int(Lyrics3DField::Distance),1.f);
        assert(music.lyrics3d.baseDistanceM==50.f);
        assert(wheel(-120)==48);
        assert(music.lyrics3d.distanceRandomPct==15);
        click(Lyrics3DSlider,int(Lyrics3DField::DistanceRandom),0.f);
        assert(music.lyrics3d.distanceRandomPct==0);
        click(Lyrics3DSlider,int(Lyrics3DField::DistanceRandom),1.f);
        assert(music.lyrics3d.distanceRandomPct==60);
        click(Lyrics3DSlider,int(Lyrics3DField::Height),1.f);
        assert(music.lyrics3d.heightRandomM==10.f);
        click(Lyrics3DSlider,int(Lyrics3DField::Spread),1.f);
        assert(music.lyrics3d.spreadDeg==65.f);
        assert(wheel(-2400)==model().maxScroll()&&wheel(-120)==model().maxScroll());
        click(Lyrics3DSlider,int(Lyrics3DField::GroundClearance),1.f);
        click(Lyrics3DSlider,int(Lyrics3DField::CenterAvoidRatio),0.f);
        click(Lyrics3DSlider,int(Lyrics3DField::SpeedFilter),1.f);
        click(Lyrics3DSlider,int(Lyrics3DField::SpeedDeadzone),1.f);
        assert(music.lyrics3d.groundClearanceM==5.f&&music.lyrics3d.centerAvoidRatioPct==0&&
               music.lyrics3d.speedFilterMs==1000&&music.lyrics3d.speedDeadzoneMps()==1.f);
        assert(wheel(2400)==0);
        click(Lyrics3DSlider,int(Lyrics3DField::HeightOffset),0.f);
        assert(music.lyrics3d.baseHeightOffsetM==-4.f);
        click(Lyrics3DSlider,int(Lyrics3DField::HeightOffset),1.f);
        assert(music.lyrics3d.baseHeightOffsetM==10.f);
        click(Lyrics3DGround);
        assert(!music.lyrics3d.aboveGround);

        click(Lyrics3DSlider,int(Lyrics3DField::FadeIn),1.f);
        click(Lyrics3DSlider,int(Lyrics3DField::FadeOut),1.f);
        assert(music.lyrics3d.fadeInSec==1.f&&music.lyrics3d.fadeOutSec==1.5f);

        click(Action::Lyrics3DGroup,int(menu::Lyrics3DGroup::Basic));
        assert(count(Lyrics3DSlider)==0&&count(ColorStrip)==0);
        assert(count(Lyrics3DLanguage)==3&&count(Lyrics3DAlign)==3);
        const auto beforeContent=render();
        click(Lyrics3DLanguage,caption::Chinese);
        const auto staleNotes=std::ranges::find(beforeContent.controls,Lyrics3DShowNotes,&Hit::action);
        assert(staleNotes!=beforeContent.controls.end());
        const auto [nx,ny,nw,nh]=staleNotes->area;
        runtime.pointer(beforeContent,nx+nw/2,ny+nh/2,true);
        runtime.pointer(beforeContent,nx+nw/2,ny+nh/2,false);
        assert(!music.lyrics3dStyle.showNotes);
        click(Lyrics3DLanguage,caption::Dual);
        click(Lyrics3DAlign,2);
        click(Lyrics3DShowTitle);
        click(Lyrics3DShowNotes);
        assert(music.lyrics3dStyle.language==caption::Dual&&music.lyrics3dStyle.align==2);
        assert(music.lyrics3dStyle.showTitle&&music.lyrics3dStyle.showNotes);
        click(Undo);
        assert(music.lyrics3dStyle.showTitle&&!music.lyrics3dStyle.showNotes);
        click(Redo);
        assert(music.lyrics3dStyle.showNotes);
        click(Lyrics3DSongStyle,1);
        assert(music.lyrics3d.styleId==caption::Lyrics3DStyleId::Luminous3D&&count(Lyrics3DLanguage)==0);
        assert(wheel(-2400)==model().maxScroll());
        click(Lyrics3DReveal,2);
        click(Lyrics3DEstimate);
        click(Lyrics3DWordPresentation,1);
        click(Lyrics3DWordSlots,0,1.f);
        assert(music.lyrics3dStyle.revealMode==caption::lyrics::LyricRevealMode::Word&&
               !music.lyrics3dStyle.allowEstimatedFallback&&
               music.lyrics3dStyle.wordPresentation==caption::Lyrics3DWordPresentation::Spatial&&
               music.lyrics3dStyle.maxWordSlots==32);
        click(Undo);
        assert(music.lyrics3dStyle.maxWordSlots==12);
        click(Redo);
        assert(music.lyrics3dStyle.maxWordSlots==32);
        click(Action::Lyrics3DGroup,3);
        assert(wheel(-2400)==model().maxScroll());
        click(Lyrics3DState,1);
        const auto initialStyles=music.lyrics3dStyle.triState;
        {
            const auto frame=render();
            const auto [x,y,w,h]=locate(frame,Lyrics3DStateColor,1);
            runtime.pointer(frame,x+w*.24f,y+h/2,true);
            runtime.pointer(frame,x+w*.64f,y+h/2,true);
            runtime.pointer(frame,x+w*.64f,y+h/2,false);
        }
        assert(music.lyrics3dStyle.triState.active.colorRgb==stripFractionToRgb(.64f));
        click(Undo);
        assert(music.lyrics3dStyle.triState.active==initialStyles.active);
        click(Redo);
        assert(music.lyrics3dStyle.triState.active.colorRgb==stripFractionToRgb(.64f));
        click(Lyrics3DStateReset,1);
        assert(music.lyrics3dStyle.triState==initialStyles);
        click(Undo);
        click(Lyrics3DStateValue,1,1.f);
        click(Lyrics3DStateValue,2,0.f);
        assert(music.lyrics3dStyle.triState.active.colorRgb==stripFractionToRgb(.64f)&&
               music.lyrics3dStyle.triState.active.scale==1.5f&&music.lyrics3dStyle.triState.active.glowStrength==0.f);
        assert(music.lyrics3dStyle.triState.waiting==initialStyles.waiting&&
               music.lyrics3dStyle.triState.passed==initialStyles.passed);
        click(Undo);
        assert(music.lyrics3dStyle.triState.active.glowStrength==initialStyles.active.glowStrength);
        click(Redo);
        assert(music.lyrics3dStyle.triState.active.glowStrength==0.f);
        click(Lyrics3DState,2);
        click(Lyrics3DStateValue,0,0.f);
        click(Lyrics3DStateColor,2,0.f);
        assert(music.lyrics3dStyle.triState.passed.opacity==0.f&&
               music.lyrics3dStyle.triState.passed.colorRgb==0xffffff);
        assert(wheel(2400)==0);
        click(Action::Lyrics3DGroup,int(menu::Lyrics3DGroup::Basic));
        assert(wheel(2400)==0);
        click(Lyrics3DSongStyle,2);
        assert(music.lyrics3d.styleId==caption::Lyrics3DStyleId::Partita3D);
        click(Lyrics3DSongStyle,0);
        assert(count(Lyrics3DLanguage)==3);
        click(Lyrics3DReset);
        assert(music==original);
        click(Undo);
        assert(music.lyrics3dStyle.showTitle&&music.lyrics3dStyle.showNotes);
        assert(music.lyrics3d.facingMode==FacingCamera&&music.lyrics3d.backsideMode==BacksideFlipReadable);

        click(Action::Lyrics3DGroup,3);
        assert(count(Lyrics3DSlider)==5&&count(ColorStrip)==1&&count(Lyrics3DFont)==2);
        assert(count(Lyrics3DStyleTarget)==2&&!model().lyrics3dOriginalTarget);
        click(Lyrics3DSlider,int(Lyrics3DField::Scale),0.f);
        assert(music.lyrics3dStyle.scale==50);
        click(Lyrics3DSlider,int(Lyrics3DField::Scale),1.f);
        click(ColorStrip,int(HudColor::Ink),.72f);
        assert(music.lyrics3dStyle.scale==400&&music.lyrics3dStyle.type.customInkRgb==int(stripFractionToRgb(.72f)));
        const auto chineseStyle=music.lyrics3dStyle;
        const auto staleChinese=render();
        click(Lyrics3DStyleTarget,1);
        assert(model().lyrics3dOriginalTarget);
        const auto staleInk=locate(staleChinese,ColorStrip,int(HudColor::Ink));
        const auto staleX=staleInk.x+staleInk.w/2,staleY=staleInk.y+staleInk.h/2;
        runtime.pointer(staleChinese,staleX,staleY,true);
        runtime.pointer(staleChinese,staleX,staleY,false);
        assert(music.lyrics3dStyle==chineseStyle);

        const auto scaleFrame=render();
        const auto scaleTrack=locate(scaleFrame,Lyrics3DSlider,int(Lyrics3DField::Scale));
        const float scaleY=scaleTrack.y+scaleTrack.h/2;
        runtime.pointer(scaleFrame,scaleTrack.x,scaleY,true);
        assert(music.lyrics3dStyle.originalStyle.scale==50);
        runtime.pointer(render(),scaleTrack.x+scaleTrack.w,scaleY,true);
        runtime.pointer(render(),scaleTrack.x+scaleTrack.w,scaleY,false);
        click(Lyrics3DSlider,int(Lyrics3DField::Weight),0.f);
        click(Lyrics3DSlider,int(Lyrics3DField::Opacity),0.f);
        click(Lyrics3DSlider,int(Lyrics3DField::Outline),1.f);
        click(ColorStrip,int(HudColor::Ink),.8f);
        const auto edited=music.lyrics3dStyle;
        auto expectedOriginal=original.lyrics3dStyle.originalStyle;
        expectedOriginal.scale=200;expectedOriginal.opacity=20;expectedOriginal.weight=400;
        expectedOriginal.outline=6.f;expectedOriginal.customInkRgb=int(stripFractionToRgb(.8f));
        assert(edited.originalStyle==expectedOriginal);
        auto expected=chineseStyle;
        expected.originalStyle=edited.originalStyle;
        assert(edited==expected&&music.originalStyle==original.originalStyle);

        for(int language:{caption::Chinese,caption::Original,caption::Dual}){
            click(Action::Lyrics3DGroup,int(menu::Lyrics3DGroup::Basic));
            click(Lyrics3DLanguage,language);
            click(Action::Lyrics3DGroup,3);
            const auto frame=render();
            assert(frame.lyrics3dOriginalTarget==(language!=caption::Chinese));
            assert(std::ranges::count(frame.controls,Lyrics3DStyleTarget,&Hit::action)==(language==caption::Dual?2:1));
            locate(frame,Lyrics3DStyleTarget,language==caption::Chinese?0:1);
        }
        click(Lyrics3DStyleTarget,0);
        assert(!model().lyrics3dOriginalTarget&&music.lyrics3dStyle==edited);
        click(Lyrics3DReset);
        assert(music==original);
        click(Undo);
        assert(music.lyrics3dStyle==edited);
        click(Reset);
        assert(music==original);
        click(Undo);
        click(Select,1);
        assert(model().page==Page::Levels&&count(Lyrics3DTab)==0);
        click(Select,3);
        assert(model().page==Page::Levels);
        click(Lyrics3DTab);
        if(regularMode!=2){
            click(Cancel);
            assert(music==original);
        }else{
            click(Save);
            CaptionDisplay loaded;
            loaded.configure(dir/L"Display.ini");
            assert(loaded.anchors[3]==music&&music.lyrics3dStyle.scale==400);
        }
    }
    surface.clear({});
    runtime.togglePanel();
    assert(fs::remove(dir/L"Display.ini")&&fs::remove(dir)&&fs::remove(dir.parent_path())&&fs::remove(root));
    std::cout<<"PASS 3D lyrics navigation, hit geometry and draft transitions in all three regular modes\n";
}
static void testLyrics3DContent(){
    NativeDialogue dialogue(nullptr);
    auto& display=dialogue.display;
    auto& music=display.anchors[3];
    display.titles.names.emplace(1,L"测试歌名");
    display.showTitle=1;
    display.showNotes=3;
    music.align=0;
    music.language=caption::Dual;
    music.rolling=true;
    cue::Choice lyric;
    lyric.kind=3;lyric.token=1;lyric.track=1;lyric.end=2000;
    lyric.text="♪ 测试歌词 ♪";lyric.original="Original line";lyric.next="下一行";
    const auto regular=display.formatCurrent(lyric,1234);
    assert(regular.text=="测试歌名\n♪ Original line ♪\n♪ 测试歌词 ♪"&&regular.next=="♪ 下一行 ♪");
    const auto floating=display.formatLyrics3D(lyric,1234);
    assert(floating.text=="Original line\n测试歌词"&&floating.until==1234&&floating.token==1&&floating.track==1);
    assert(!floating.prefix&&floating.originalAt==std::string_view("Original line\n").size()&&
           floating.next.empty()&&music.lyrics3dStyle.align==1);
    auto& style=music.lyrics3dStyle;
    style.language=caption::Original;
    style.showTitle=true;
    style.showNotes=true;
    assert(display.formatLyrics3D(lyric,1234).text=="测试歌名\n♪ Original line ♪");
    assert(display.formatCurrent(lyric,1234)==regular);

    using enum caption::lyrics3d::RouteDecision;
    cue::Trace trace;
    trace.now=100;
    NativeDialogue::Ticket ticket{.line=lyric};
    std::vector options{&ticket};
    const auto selected=[&]{
        NativeDialogue::Lyrics3DSelection selection{Render3D,&ticket};
        dialogue.tick(options,trace,true,nullptr,&selection);
        return selection.selected;
    };
    assert(selected()==&ticket);
    ticket.line.original.clear();
    assert(!selected()&&display.formatLyrics3D(ticket.line,1234).text.empty());
    style.language=caption::Chinese;
    music.language=caption::Original;
    assert(selected()==&ticket);
    style.language=caption::Dual;
    ticket.line.text.clear();
    ticket.line.original=lyric.original;
    assert(selected()==&ticket&&display.formatLyrics3D(ticket.line,1234).text=="测试歌名\n♪ Original line ♪");

    using enum caption::PrimaryTrack;
    auto primary=caption::toLine(regular);
    primary->applyStyles(music);
    assert(primary->firstOriginal&&primary->mainStyle==music.originalStyle&&
           primary->titleStyle==music.titleStyle&&!primary->nextMainStyle);
    music.language=caption::Dual;
    music.primaryTrack=ChineseFirst;
    auto secondary=caption::toLine(display.formatCurrent(lyric,1234));
    secondary->applyStyles(music);
    assert(!secondary->firstOriginal&&!secondary->mainStyle&&secondary->originalStyle==music.originalStyle);
    assert(secondary->text.substr(secondary->originalAt)==L"♪ Original line ♪");
    auto shifted=*primary;
    shifted.clock={385,100,1000,1230,true};
    assert(shifted.samePixels(*primary)&&shifted==*primary);

    display.showNotes=2;
    music.language=caption::Chinese;
    music.custom=true;
    music.monet2D=true;
    const auto monet=display.formatCurrent(lyric,1234);
    assert(monet.text=="测试歌名\n♪ Original line ♪"&&monet.overlayTranslation=="测试歌词"&&
           !monet.originalAt);
    auto same=lyric;
    same.original="测试歌词";
    assert(display.formatCurrent(same,1234).text=="测试歌名\n♪ 测试歌词 ♪");
    same.original.clear();
    assert(display.formatCurrent(same,1234).text=="测试歌名\n测试歌词");
    music.monet2D=false;
    assert(display.formatCurrent(lyric,1234).text=="测试歌名\n测试歌词");
    music.language=caption::Dual;
    music.rolling=false;
    music.fallbackNextWhenNoTranslation=true;
    assert(display.formatCurrent(lyric,1234).next.empty());
    assert(display.formatCurrent(same,1234).next=="下一行");
    assert(display.formatCurrent(same,1234).until==1234);

    style.language=caption::Original;
    style.primaryTrack=ChineseFirst;
    for(auto id:{caption::Lyrics3DStyleId::Luminous3D,caption::Lyrics3DStyleId::Partita3D}){
        music.lyrics3d.styleId=id;
        const auto folia=display.formatLyrics3D(lyric,1234);
        assert(folia.text=="测试歌名\n♪ Original line ♪"&&folia.bottomTranslation=="测试歌词"&&!folia.originalAt);
        assert(display.formatLyrics3D(same,1234).text=="测试歌名\n♪ 测试歌词 ♪");
        assert(style.language==caption::Original&&style.primaryTrack==ChineseFirst);
    }
    music.lyrics3d.styleId=caption::Lyrics3DStyleId::Classic3D;
    assert(display.formatLyrics3D(same,1234).text.empty());
}

static void testLyrics2DEffects(){
    using namespace caption;
    using namespace caption::lyrics;
    CaptionDisplay display;
    display.showTitle=display.showNotes=0;
    auto& anchor=display.anchors[3];
    anchor.custom=true;anchor.y=50;
    anchor.language=Dual;anchor.primaryTrack=PrimaryTrack::ChineseFirst;
    anchor.setLyrics2DStyle(Lyrics2DStyle::Rolling2D);
    auto context=std::make_shared<cue::LyricWindow>();
    context->current=4;
    for(uint32_t i=0;i<9;++i)
        context->lines.push_back({i,1000*i,1000*(i+1),"第 "+std::to_string(i)+" 句","Line "+std::to_string(i)});
    auto& active=context->lines[4];
    active.original="Evening light";
    active.originalWords={{L"Evening",4000,4200},{L"light",4200,5000}};
    cue::Choice choice{.token=9,.kind=3,.cue=4,.position=4150,.start=4000,.end=5000,
                       .station=12,.track=42,.text=active.chinese,.original=active.original,
                       .observedMs=1000,.lyricOffsetMs=150,.playing=true,.lyricWindow=context};
    auto makeLine=[&]{
        auto line=toLine(display.formatCurrent(choice,2000));
        assert(line);
        applyTextStyle(*line,anchor);
        return *line;
    };
    LyricGroup group;
    int draws=0;
    CanvasApi api{.size=sizeof(CanvasApi),.ctx=&draws};
    api.create=[](void*,uint32_t,uint32_t){return 1u;};
    api.update=[](void*,uint32_t,const uint8_t*,size_t,uint32_t){return 1;};
    api.destroy=[](void*,uint32_t){};
    api.draw=[](void* ctx,uint32_t,float,float,float,float,float,float,float,float){
        ++*static_cast<int*>(ctx);return 1;
    };
    vise_draw_api_v1 hud{.viewport_width=1920,.viewport_height=1080};
    Box box;
    auto line=makeLine();
    assert(line.lyricPresentation->lines.size()==9&&line.lyricPresentation->current==4);
    assert(group.paintEffects(api,hud,anchor,line,false,box,nullptr,1050,nullptr,nullptr,nullptr));
    assert(draws==6&&box.y>=0&&box.y+box.h<=1080);  // Five rows and the current companion.
    draws=0;
    anchor.rollingPrevLines=anchor.rollingNextLines=4;
    assert(group.paintEffects(api,hud,anchor,line,false,box,nullptr,1050,nullptr,nullptr,nullptr)&&draws==10);
    auto micro=line;
    micro.clock={4050,4000,4090,1000,false};
    draws=0;
    assert(group.paintEffects(api,hud,anchor,micro,false,box,nullptr,1050,nullptr,nullptr,nullptr)&&draws==2);

    anchor.setLyrics2DStyle(Lyrics2DStyle::Monet2D);
    anchor.lyrics2DRevealMode=LyricRevealMode::Word;
    anchor.lyrics2DAllowEstimatedFallback=false;
    line=makeLine();
    assert(line.text==L"Evening light"&&!line.originalAt&&line.next.empty());
    const auto plan=makeLyricPlan(line,anchor);
    assert(plan.revealMode()==LyricRevealMode::Word&&!plan.estimatedWordTiming());
    assert(line.clock.timelineMs(1050)==4200);
    const auto progress=evaluateLyricProgress(plan,line.clock.timelineMs(1050));
    assert(progress.size()>=2&&progress.front().state==LyricProgressState::Passed&&
           progress.back().state==LyricProgressState::Active);
    assert(yu7::panoramaProgress(plan,line.clock,1050)>0.5f);
    auto paused=line.clock;paused.playing=false;
    assert(yu7::panoramaProgress(plan,paused,1100)<yu7::panoramaProgress(plan,line.clock,1100));
    group.updateTranslation(anchor,&line,1000);
    const auto& overlay=group.effects->overlay;
    assert(overlay.snapshot(1000).suppressOrdinaryTranslation()&&!overlay.snapshot(1000).visible());
    assert(overlay.snapshot(1085).opacity==.5f);
    draws=0;
    assert(group.paintEffects(api,hud,anchor,line,false,box,nullptr,1085,nullptr,nullptr,nullptr)&&draws==9);
    assert(group.effects->sweep.mask&&!group.effects->sweep.regions.empty());
    const auto mask=group.effects->sweep.mask;
    assert(group.paintEffects(api,hud,anchor,line,false,box,nullptr,1110,nullptr,nullptr,nullptr)&&
           group.effects->sweep.mask==mask);
    anchor.originalStyle.weight=800;
    line=makeLine();
    assert(group.paintEffects(api,hud,anchor,line,false,box,nullptr,1130,nullptr,nullptr,nullptr)&&
           group.effects->sweep.mask!=mask);
    group.updateTranslation(anchor,nullptr,1200);
    assert(overlay.snapshot(1310).opacity==.5f&&!group.translationPending(1420));
    group.updateTranslation(anchor,&line,1430);
    assert(overlay.snapshot(1515).opacity==.5f);
    group.updateTranslation(anchor,&line,1515,true);
    assert(!group.translationPending(1515));
    group.updateTranslation(anchor,&line,1525);
    assert(overlay.snapshot(1610).opacity==.5f);

    auto only=choice;only.original.clear();only.lyricWindow.reset();
    assert(display.formatCurrent(only,2000).text==active.chinese);
    only.original=only.text;
    assert(display.formatCurrent(only,2000).text==active.chinese);
    anchor.setLyrics2DStyle(Lyrics2DStyle::Classic2D);
    assert(anchor.primaryTrack==PrimaryTrack::ChineseFirst&&anchor.language==Dual&&
           makeLine().text==L"第 4 句\nEvening light");
    auto fallback=makeLine();
    assert(makeLyricPlan(fallback,anchor).revealMode()==LyricRevealMode::Line);
    anchor.lyrics2DAllowEstimatedFallback=true;
    assert(makeLyricPlan(fallback,anchor).estimatedWordTiming());
    const std::wstring multilingual=L"海岸、日本語。 안녕! สวัสดี! don't stop.";
    std::vector<std::wstring> latin,native;
    yu7::collectTokens(multilingual,latin,native);
    assert(std::ranges::find(latin,L"don't")!=latin.end()&&std::ranges::find(latin,L"stop.")!=latin.end());
    assert(std::ranges::any_of(native,[](const auto& word){return word.find(L'岸')!=word.npos;}));
    assert(std::ranges::any_of(native,[](const auto& word){return word.ends_with(L"。");}));
    assert(std::ranges::any_of(native,[](const auto& word){return word.find(L'안')!=word.npos;}));
    assert(std::ranges::any_of(native,[](const auto& word){return word.find(L'ส')!=word.npos;}));
    group.clear(api);
    std::cout<<"PASS 2D lyric window rendering, short cue, precise reveal, Monet overlay and Panorama segmentation\n";
}

static void testScrollableLyrics(const fs::path& root){
    using namespace menu;
    using enum Action;
    using enum caption::Lyrics2DStyle;
    const auto dir=root/L"plugins/LeonidaCue";
    assert(fs::create_directories(dir));
    layout_test::Panel runtime;
    auto& display=runtime.configure(root);
    auto& music=display.anchors[3];
    runtime.selected=3;
    runtime.togglePanel();
    Surface surface;
    std::vector<uint8_t> pixels;
    const auto render=[&]{
        const auto model=runtime.panelModel("ready");
        assert(surface.raster(model,pixels));
        menu::Frame frame{.vw=860,.vh=580};
        surface.setGeometry(model,frame,{0,0,860,580});
        for(size_t i=0;i<frame.controls.size();++i){
            const auto& hit=frame.controls[i];
            const auto [x,y,w,h]=hit.area;
            assert(x>=0&&y>=0&&w>0&&h>0&&x+w<=860&&y+h<=580);
            for(size_t j=0;j<i;++j){
                const auto b=frame.controls[j].area;
                assert(x+w<=b.x||b.x+b.w<=x||y+h<=b.y||b.y+b.h<=y);
            }
        }
        return frame;
    };
    const auto lookup=[](const menu::Frame& f,Action action,int index=0){
        return std::ranges::find_if(f.controls,[&](const auto& h){return h.action==action&&h.index==index;});
    };
    const auto control=[&](const menu::Frame& f,Action action,int index=0){
        const auto hit=lookup(f,action,index);
        if(hit==f.controls.end())
            std::cerr<<"Missing scrollable control "<<int(action)<<" index "<<index<<" at scroll "<<f.scroll<<"\n";
        assert(hit!=f.controls.end());
        return *hit;
    };
    const auto press=[&](const menu::Frame& f,Hit hit,float fraction=.5f){
        const auto [x,y,w,h]=hit.area;
        runtime.pointer(f,x+w*fraction,y+h/2,true);
        runtime.pointer(f,x+w*fraction,y+h/2,false);
    };
    const auto click=[&](Action action,int index=0,float fraction=.5f){
        const auto f=render();
        press(f,control(f,action,index),fraction);
    };
    const auto queueWheel=[](int delta){
        std::lock_guard lock(lc::PanelMouseRoute::guard);
        lc::PanelMouseRoute::motion.addWheel(static_cast<WORD>(delta));
    };
    const auto wheel=[&](int delta){
        const auto f=render();
        queueWheel(delta);
        runtime.pointer(f,f.body.x+8,f.body.y+80,false);
        return render().scroll;
    };
    const auto classic=render();
    assert(!classic.panorama&&lookup(classic,Lyrics3DYu7Theme)==classic.controls.end());
    click(MusicScope,int(caption::MusicAudioScope::HeadphonesOnly));
    assert(music.musicAudioScope==caption::MusicAudioScope::HeadphonesOnly&&
           music.lyrics3DAudioScope==caption::MusicAudioScope::Personal);
    click(Bilingual,caption::Dual);
    click(PrimaryTrack,int(caption::PrimaryTrack::ChineseFirst));
    click(FilterStaffLines);
    click(FallbackNextLine);
    click(LyricOffset,0,1.f);
    assert(music.primaryTrack==caption::PrimaryTrack::ChineseFirst&&music.filterStaffLines&&
           music.fallbackNextWhenNoTranslation&&music.lyricOffsetMs==2000);
    assert(!music.lyrics3d.enabled);
    click(Layout);
    click(LyricsStyle,int(Panorama2D));
    const auto top=render();
    const auto topPixels=pixels;
    assert(top.panorama&&top.maxScroll>0&&music.usesPanorama()&&!music.lyrics3d.enabled);
    assert(!music.custom&&runtime.panelModel("ready").panoramaPreviewOnly());
    assert(lookup(top,Lyrics3DYu7Theme,caption::lyrics3d::Yu7ThemeViolet)!=top.controls.end());
    assert(wheel(-60)==0&&wheel(-60)==48);
    const auto offset=render();
    assert(offset.layoutRevision>top.layoutRevision&&offset.panel.h==top.panel.h);
    press(top,control(top,Lyrics3DYu7Theme,caption::lyrics3d::Yu7ThemeViolet));
    assert(music.lyrics3d.yu7Theme==caption::lyrics3d::Yu7ThemeAuto);
    assert(wheel(120)==0&&wheel(120)==0);
    queueWheel(-120);
    press(top,control(top,LyricsStyle,int(Classic2D)));
    assert(render().scroll==48&&music.usesPanorama());
    assert(wheel(-2400)==top.maxScroll);
    const auto bottom=render();
    const size_t stride=Surface::textureWidth*4;
    assert(std::equal(topPixels.begin(),topPixels.begin()+stride*130,pixels.begin()));
    assert(std::equal(topPixels.begin()+stride*640,topPixels.end(),pixels.begin()+stride*640));
    assert(!std::equal(topPixels.begin()+stride*200,topPixels.begin()+stride*600,pixels.begin()+stride*200));
    assert(wheel(-120)==top.maxScroll);
    for(auto action:{Close,Content,Layout,Lyrics3DTab,Cancel,Save}){
        const auto a=control(top,action).area,b=control(bottom,action).area;
        assert(a.x==b.x&&a.y==b.y&&a.w==b.w&&a.h==b.h);
    }
    assert(top.hit(bodyLeft+300,footerTop,3).action==None);
    assert(lookup(bottom,Bilingual)==bottom.controls.end());

    const auto thumb=control(bottom,ScrollThumb).area;
    const float x=thumb.x+thumb.w/2,y=thumb.y+thumb.h/2;
    runtime.pointer(bottom,x,y,true);
    runtime.pointer(bottom,x,y-bottom.scrollTravel-100,true);
    assert(render().scroll==0);
    runtime.pointer(bottom,x,y,true);
    runtime.pointer(bottom,x,y,false);
    assert(render().scroll==top.maxScroll);

    const auto dragFrame=revealPanelControl(runtime,render,Lyrics3DSlider,int(Lyrics3DField::Yu7Scale));
    const auto scale=control(dragFrame,Lyrics3DSlider,int(Lyrics3DField::Yu7Scale));
    const auto track=scale.track;
    assert(track.w==scale.area.w&&track.h==scale.area.h);
    runtime.pointer(dragFrame,track.x,track.y+track.h/2,true);
    assert(music.lyrics3d.panoramaScale==50);
    queueWheel(180);
    runtime.pointer(dragFrame,track.x+track.w,track.y+track.h/2,true);
    runtime.pointer(dragFrame,track.x+track.w,track.y+track.h/2,false);
    assert(render().scroll==dragFrame.scroll&&wheel(60)==dragFrame.scroll);
    assert(music.lyrics3d.panoramaScale==220&&music.lyrics3dStyle.scale==100);

    // Preview shapes are outside the panel in the painted frame.
    auto board=render();
    board.panel={0,0,860,190};
    board.yu7Box={200,230,100,100};
    board.yu7Center={250,280};
    runtime.pointer(board,250,280,true);
    queueWheel(120);
    runtime.pointer(board,336,338,true);
    runtime.pointer(board,336,338,false);
    assert(music.lyrics3d.yu7PosX==60&&music.lyrics3d.yu7PosY==26&&render().scroll==dragFrame.scroll);
    runtime.pointer(board,300,330,true);
    runtime.pointer(board,275,305,true);
    runtime.pointer(board,275,305,false);
    assert(music.lyrics3d.panoramaScale==110&&music.lyrics3dStyle.scale==100);
    {
        const auto resetFrame=revealPanelControl(runtime,render,Lyrics3DYu7ResetPos,0);
        press(resetFrame,control(resetFrame,Lyrics3DYu7ResetPos));
    }
    assert(music.lyrics3d.yu7PosX==50&&music.lyrics3d.yu7PosY==16);

    // Exercise the same viewport-clipped layout and center used by the HUD.
    for(int width:{1920,3440})for(int pos:{5,95})for(int scale:{100,220}){
        music.lyrics3d.yu7PosX=music.lyrics3d.yu7PosY=pos;
        music.lyrics3d.panoramaScale=scale;
        const auto g=caption::yu7::computeLayout(music,width,1080);
        auto edge=render();
        edge.vw=float(width);edge.vh=1080;edge.panel={};
        edge.yu7Box=g.bounds;
        edge.yu7Center={g.cx,g.cy};
        const float left=std::max(0.f,g.leftX);
        const float right=std::min(float(width),g.rightX+g.rightW);
        const float cornerX=pos==5?right:left;
        const float cornerY=pos==5?g.bounds.y+g.bounds.h:g.bounds.y;
        assert(g.bounds.x==left&&g.bounds.x+g.bounds.w==right);
        assert(edge.hit(g.cx,g.cy,3).action==Yu7Drag);
        const auto corner=edge.hit(cornerX,cornerY,3);
        assert(corner.action==Yu7Corner&&corner.scaleCenter.x==g.cx&&corner.scaleCenter.y==g.cy);
        assert(edge.hit(cornerX+(pos==5?20:-20),g.cy,3).action==None);
        runtime.pointer(edge,cornerX,cornerY,true);
        const float x=std::lerp(cornerX,g.cx,.5f),y=std::lerp(cornerY,g.cy,.5f);
        runtime.pointer(edge,x,y,true);
        runtime.pointer(edge,x,y,false);
        assert(music.lyrics3d.panoramaScale==scale/2);
    }
    {
        const auto resetFrame=revealPanelControl(runtime,render,Lyrics3DYu7ResetPos,0);
        press(resetFrame,control(resetFrame,Lyrics3DYu7ResetPos));
    }

    click(Lyrics3DTab);
    click(Lyrics3DEnabled);
    click(Action::Lyrics3DGroup,int(menu::Lyrics3DGroup::Basic));
    assert(wheel(-2400)==render().maxScroll);
    click(Lyrics3DPrimaryTrack,int(caption::PrimaryTrack::ChineseFirst));
    click(LyricOffset,0,0.f);
    assert(music.lyrics3dStyle.primaryTrack==caption::PrimaryTrack::ChineseFirst&&
           music.primaryTrack==caption::PrimaryTrack::ChineseFirst&&music.lyricOffsetMs==-2000);
    click(Action::Lyrics3DGroup,int(menu::Lyrics3DGroup::Space));
    const auto collapsed=render();
    assert(!collapsed.maxScroll&&lookup(collapsed,Lyrics3DSlider,int(Lyrics3DField::SpeedMaxRef))!=collapsed.controls.end());
    click(Advanced);
    const auto expanded=render();
    assert(expanded.maxScroll&&expanded.layoutRevision>collapsed.layoutRevision);
    const auto clipped=control(expanded,Lyrics3DSlider,int(Lyrics3DField::Spread));
    assert(clipped.track.h>clipped.area.h&&clipped.track.w==clipped.area.w);
    assert(wheel(-2400)==expanded.maxScroll);
    click(Action::Lyrics3DGroup,int(menu::Lyrics3DGroup::Motion));
    assert(render().scroll==0);
    click(Action::Lyrics3DGroup,int(menu::Lyrics3DGroup::Space));
    const auto expandedBottom=render();
    assert(expandedBottom.scroll==expanded.maxScroll);
    click(Advanced);
    const auto collapsedAgain=render();
    assert(!collapsedAgain.maxScroll&&!collapsedAgain.scroll);
    const auto spread=music.lyrics3d.spreadDeg;
    press(expandedBottom,control(expandedBottom,Lyrics3DSlider,int(Lyrics3DField::Spread)),1.f);
    assert(music.lyrics3d.spreadDeg==spread);
    assert(lookup(collapsedAgain,Lyrics3DYu7Theme)==collapsedAgain.controls.end());
    click(Content);
    assert(!render().scroll&&!render().panorama);
    const auto content=render();
    assert(lookup(content,LyricsStyle)==content.controls.end());
    click(Layout);
    if(render().scroll)assert(wheel(2400)==0);
    click(LyricsStyle,int(Rolling2D));
    const auto rolling=render();
    assert(!rolling.panorama&&!rolling.scroll&&music.lyrics2DStyle()==Rolling2D);
    assert(lookup(rolling,Lyrics3DYu7Theme)==rolling.controls.end());
    click(Undo);
    assert(render().panorama&&!render().scroll);

    click(Content);click(Bilingual,caption::Chinese);click(Layout);
    click(LyricsStyle,int(Monet2D));
    click(Mode,2);
    assert(music.monet2D&&!music.rolling&&music.language==caption::Chinese&&
           music.lyricPolicy(false).primary==caption::PrimaryTrack::OriginalFirst);
    click(Lyrics2DReveal,2);
    click(Lyrics2DEstimate);
    click(RollingCounts,0,.98f);
    assert(music.lyrics2DRevealMode==caption::lyrics::LyricRevealMode::Word&&
           !music.lyrics2DAllowEstimatedFallback&&music.rollingPrevLines==4);
    const auto choose=[&](Action action,int index=0,float fraction=.5f){
        const auto frame=revealPanelControl(runtime,render,action,index);
        press(frame,control(frame,action,index),fraction);
    };
    choose(LyricAppearanceBand,1);
    choose(LyricAppearanceValue,int(LyricAppearanceField::Count)+int(LyricAppearanceField::Opacity),.36f);
    assert(music.lyrics2DTriState.active.opacity==.36f);
    click(Undo);
    assert(music.lyrics2DTriState.active.opacity==1.f);
    click(Redo);
    assert(music.lyrics2DTriState.active.opacity==.36f);
    choose(LyricAppearanceReset,1);
    assert(music.lyrics2DTriState.active==caption::lyrics::TriStateStyle{}.active);
    click(Undo);
    assert(music.lyrics2DTriState.active.opacity==.36f);

    const auto previousBand=music.lyrics2DTriState.active;
    {
        const auto frame=revealPanelControl(runtime,render,LyricAppearanceColor,1);
        const auto [x,y,w,h]=control(frame,LyricAppearanceColor,1).track;
        runtime.pointer(frame,x+w*.33f,y+h/2,true);
        runtime.pointer(frame,x+w*.63f,y+h/2,true);
        runtime.pointer(frame,x+w*.63f,y+h/2,false);
    }
    const auto editedBand=music.lyrics2DTriState.active;
    assert(editedBand.colorRgb==stripFractionToRgb(.63f));
    click(Undo);assert(music.lyrics2DTriState.active==previousBand);
    click(Redo);assert(music.lyrics2DTriState.active==editedBand);

    choose(SelectStyle,int(StyleTarget::Next));
    assert(render().styleTarget==StyleTarget::Next);
    choose(SelectStyle,int(StyleTarget::Original));
    assert(render().styleTarget==StyleTarget::Original&&music.language==caption::Chinese);
    choose(ColorStrip,int(HudColor::Ink),.85f);
    const auto staleColor=render();
    const auto staleStrip=control(staleColor,ColorStrip,int(HudColor::Ink));
    choose(ResetStyle);
    press(staleColor,staleStrip,1.f);
    assert(music.originalStyle.customInkRgb==-1&&music.type.customInkRgb==-1);
    click(Undo);
    assert(music.originalStyle.customInkRgb==int(stripFractionToRgb(.85f)));

    if(!runtime.panelModel("ready").advanced)choose(Advanced);
    const auto beforeOutline=music.type.outlineRgb;
    const int outline=int(HudColor::Outline);
    auto colorFrame=revealPanelControl(runtime,render,ColorStrip,outline);
    const auto strip=control(colorFrame,ColorStrip,outline);
    const auto [sx,sy,sw,sh]=strip.track;
    runtime.pointer(colorFrame,sx+sw*.23f,sy+sh/2,true);
    runtime.pointer(colorFrame,sx+sw*.38f,sy+sh/2,true);
    runtime.pointer(colorFrame,sx+sw*.38f,sy+sh/2,false);
    assert(music.type.outlineRgb==int(stripFractionToRgb(.38f)));
    click(Undo);assert(music.type.outlineRgb==beforeOutline);
    click(Redo);assert(music.type.outlineRgb==int(stripFractionToRgb(.38f)));
    const auto saved=music;
    click(Reset);assert(music.type.outlineRgb==caption::defaults[3].type.outlineRgb);
    click(Undo);assert(music==saved);
    click(Save);
    CaptionDisplay loaded;
    loaded.configure(dir/L"Display.ini");
    assert(loaded.anchors[3]==saved);
    click(PresetsTab);
    click(PresetSaveNew);
    caption::presets::PresetStore savedPresets;
    savedPresets.load(dir/L"Presets.ini");
    assert(savedPresets.user[3].size()==1);
    const auto& presetAnchor=savedPresets.user[3].front().anchor;
    assert(presetAnchor.type.outlineRgb==saved.type.outlineRgb&&
           presetAnchor.originalStyle.customInkRgb==saved.originalStyle.customInkRgb&&
           presetAnchor.lyrics2DTriState==saved.lyrics2DTriState);
    assert(fs::remove(dir/L"Display.ini")&&fs::remove(dir/L"Presets.ini"));
    runtime.togglePanel();
    surface.clear({});
    assert(fs::remove(dir)&&fs::remove(dir.parent_path())&&fs::remove(root));
    std::cout<<"PASS scroll geometry, wheel ordering and clamping, drag, advanced and 2D panorama navigation\n";
}
static void testAdvancedStyleGeometry(){
    using namespace menu;
    Surface surface;
    std::vector<uint8_t> pixels;
    for(int category=0;category<4;++category)for(int mode=0;mode<3;++mode)
        for(auto page:{Page::Hidden,Page::Levels,Page::Editor,Page::Lyrics3D,Page::Presets,
                       Page::Recording,Page::General,Page::Tools})
            for(auto group:{Lyrics3DGroup::Basic,Lyrics3DGroup::Motion,Lyrics3DGroup::Space,Lyrics3DGroup::Style})
                for(bool advanced:{false,true})for(int styleId=0;styleId<4;++styleId){
                    auto style=caption::defaults[category];
                    style.mode(mode);
                    style.setLyrics2DStyle(caption::display_fields::style2D(styleId));
                    style.lyrics3d.styleId=caption::display_fields::style3D(styleId);
                    assert(scrollLimit(page,category,style,group,advanced)>=0);
                }
    for(float fraction:{0.f,.03f,.09f,.12f,.18f,.36f,.6f,.9f})
        assert(std::abs(colorToStripFraction(stripFractionToRgb(fraction))-fraction)<.002f);
    for(int category=0;category<4;++category)for(auto page:{Page::Editor,Page::Levels,Page::Lyrics3D}){
        if(page==Page::Lyrics3D&&category!=3)continue;
        Model model;
        model.selected=category;
        model.page=page;
        model.style=caption::defaults[category];
        model.style.mode(2);
        model.style.overhead=category==1;
        model.style.lyrics3d.enabled=true;
        model.lyrics3dGroup=Lyrics3DGroup::Style;
        model.advanced=true;
        for(int offset=0;;offset=std::min(offset+49,model.maxScroll())){
            model.scroll=offset;
            assert(surface.raster(model,pixels));
            menu::Frame frame{.vw=860,.vh=580};
            surface.setGeometry(model,frame,{0,0,860,580});
            for(size_t i=0;i<frame.controls.size();++i){
                const auto [x,y,w,h]=frame.controls[i].area;
                assert(x>=0&&y>=0&&x+w<=860&&y+h<=580&&w>0&&h>0);
                for(size_t j=0;j<i;++j){
                    const auto other=frame.controls[j].area;
                    assert(x+w<=other.x||other.x+other.w<=x||y+h<=other.y||other.y+other.h<=y);
                }
            }
            if(offset==model.maxScroll())break;
        }
    }
}

static void testStyleRasterKeys(){
    using namespace caption;
    Bitmap bitmap;
    Line line{1,L"Speaker: A caption"};
    line.prefix=8;
    TypefaceBinding type{Typeface{}};
    const auto raster=[&](const Line& text,const TypefaceBinding& face){
        auto result=Layer::rasterize(bitmap,text,34.f,580,1,face,nullptr);
        assert(result.image&&!result.image->data.empty());
        return result.image->data;
    };
    const auto baseline=raster(line,type);
    auto changed=type;
    changed.customInkRgb=0x66cc55;
    assert(!type.sameRaster(changed)&&raster(line,changed)!=baseline);
    changed=type;changed.outlineRgb=0xff0011;
    assert(!type.sameRaster(changed)&&raster(line,changed)!=baseline);
    changed=type;changed.shadowOpacity=75;changed.shadowX=5;changed.shadowY=-3;
    assert(!type.sameRaster(changed)&&raster(line,changed)!=baseline);
    changed=type;changed.glowStrength=85;changed.glowRadius=8;changed.glowRgb=0x1050ff;
    assert(!type.sameRaster(changed)&&raster(line,changed)!=baseline);
    auto styled=line;
    styled.rgb=0x55aacc;
    assert(!line.samePixels(styled)&&raster(styled,type)!=baseline);
    styled=line;styled.radialOpacity=70;styled.background.radial=true;
    const auto backdrop=raster(styled,type);
    assert(!line.samePixels(styled)&&backdrop!=baseline);
    auto recolored=styled;
    recolored.background.rgb=0x713046;
    assert(!styled.samePixels(recolored)&&raster(recolored,type)!=backdrop);
    line.text+=L"\nAnother line";
    changed=type;changed.lineSpacing=1.5f;
    assert(!type.sameRaster(changed)&&raster(line,changed)!=raster(line,type));
}

static void testPanelTextureCache(){
    using namespace menu;
    struct Canvas {
        int creates{},updates{},draws{};
        std::vector<uint8_t> pixels;
        caption::CanvasApi api(){
            caption::CanvasApi out{};
            out.ctx=this;
            out.create=[](void* ctx,uint32_t w,uint32_t h){
                assert(w==1024&&h<=1024);
                assert(h==691||h==65);
                ++static_cast<Canvas*>(ctx)->creates;return 1u;
            };
            out.update=[](void* ctx,uint32_t,const uint8_t* data,size_t bytes,uint32_t){
                auto& c=*static_cast<Canvas*>(ctx);
                ++c.updates;
                c.pixels.assign(data,data+bytes);
                return 1;
            };
            out.draw=[](void* ctx,uint32_t,float,float,float,float,float,float,float,float){
                ++static_cast<Canvas*>(ctx)->draws;
                return 1;
            };
            out.destroy=[](void*,uint32_t){};
            return out;
        }
    } canvas,reference;
    Surface surface,fresh;
    Model model;
    model.page=Page::Levels;
    model.threshold.fill(-40);
    model.filtered={false,true,true,true};
    model.level={-120,-130,-60,-30};
    Pointer cursor;
    float vw=1920,vh=1080;
    auto draw=[&](Surface& layer,Canvas& target){
        menu::Frame frame{.vw=vw,.vh=vh};
        assert(layer.draw(target.api(),model,cursor,frame));
        return frame;
    };
    auto box=[](caption::Box b){return std::array{b.x,b.y,b.w,b.h};};
    auto match=[&](const menu::Frame& actual,const menu::Frame& expected){
        assert(actual.page==expected.page&&box(actual.panel)==box(expected.panel));
        assert(actual.controls.size()==expected.controls.size());
        for(size_t i=0;i<actual.controls.size();++i){
            const auto& a=actual.controls[i];
            const auto& b=expected.controls[i];
            assert(a.action==b.action&&a.index==b.index&&box(a.area)==box(b.area));
        }
        assert(canvas.pixels==reference.pixels);
    };
    auto fullDraw=[&]{
        fresh.clear(reference.api());
        return draw(fresh,reference);
    };
    auto repaint=[&](int newTextures){
        const int creates=canvas.creates,updates=canvas.updates,draws=canvas.draws;
        auto frame=draw(surface,canvas);
        assert(canvas.creates==creates+newTextures&&canvas.updates==updates+1&&canvas.draws==draws+1);
        match(frame,fullDraw());
    };

    repaint(1);
    const auto warmModel=model;
    for(int i=0;i<60;++i){
        const int d=i%2+1;
        model.level={-120+d,-130+d,-60+d,-30+d};
        assert(model!=warmModel);
        vw=i%2?1280.f:1920.f;
        vh=i%2?720.f:1080.f;
        cursor.dx=i%2?.12f:.035f;
        const auto frame=draw(surface,canvas);
        assert(canvas.creates==1&&canvas.updates==1&&canvas.draws==i+2);
        const auto threshold=std::find_if(frame.controls.begin(),frame.controls.end(),[](const Hit& h){
            return h.action==Action::Threshold&&h.index==0;
        });
        assert(threshold==frame.controls.end());
        if(i<2)match(frame,fullDraw());
    }
    model.selected=3;repaint(0);
    model.level[3]=-41;repaint(0);
    model.level[3]=-40;repaint(0);
    model.selected=2;repaint(0);
    model.level[2]=-120;repaint(0);
    model.level[2]=-119;repaint(0);
    model.selected=1;repaint(0);
    model.level[1]=-120;repaint(0);
    model.level[1]=-121;repaint(0);
    model.selected=0;repaint(0);
    ++model.threshold[0];repaint(0);
    model.filtered[0]=true;repaint(0);
    model.note=L"Levels";repaint(0);
    model.selected=3;repaint(0);
    model.testing=true;repaint(0);
    model.categories[0]=true;repaint(0);
    model.labels[0]=true;repaint(0);
    model.showTitle=false;repaint(0);
    model.page=Page::General;repaint(0);
    model.showSpeaker=false;repaint(0);
    model.supersample=2;repaint(0);

    model.page=Page::Editor;repaint(0);
    model.style.custom=true;repaint(0);
    model.style.language=caption::Dual;repaint(0);
    model.fontLabel=L"Font";repaint(0);
    model.canUndo=true;repaint(0);
    model.canRedo=true;repaint(0);
    model.note.clear();repaint(0);
    model.hasOriginals=true;repaint(0);
    model.page=Page::Tools;repaint(0);
    model.diagnostics=L"Diagnostics";repaint(0);
    model.capturing=true;repaint(0);
    model.recording=true;repaint(0);
    model.note=L"Tools";repaint(0);
    model.page=Page::Editor;
    model.style.usePanorama(true);
    repaint(0);
    model.scroll=48;
    repaint(0);
    ++model.layoutRevision;
    cursor.x=.58f;cursor.y=.41f;
    const int priorUploads=canvas.updates;
    for(auto [width,height]:{std::pair{1280.f,720.f},std::pair{3440.f,1440.f}}){
        vw=width;vh=height;
        const auto f=draw(surface,canvas);
        assert(canvas.updates==priorUploads&&f.layoutRevision==model.layoutRevision);
        assert(f.panel.x>=0&&f.panel.y>=0&&f.panel.x+f.panel.w<=vw&&f.panel.y+f.panel.h<=vh);
        assert(std::abs(f.panel.w/860-f.panel.h/580)<.00001f&&f.panel.w>700);
        assert(f.scroll==48&&f.scrollTravel>0);
    }
    model.page=Page::Lyrics3D;
    model.lyrics3dGroup=Lyrics3DGroup::Space;
    model.scroll=0;
    repaint(0);
    model.advanced=true;
    repaint(0);
    model.page=Page::Recording;repaint(1);
    model.note=L"Recording";repaint(0);
    surface.clear(canvas.api());
    fresh.clear(reference.api());
    std::cout<<"PASS panel cache keeps 60 same-band frames upload-free and matches fresh pixels and hits on repaint\n";
}
static void testRasterResources(){
    using caption::Bitmap;
    using caption::Typeface;
    struct Sample {
        std::wstring text;
        float px;
        int limit,align;
        size_t prefix{};
        Typeface type{.supersample=4};
    };
    auto compare=[](Bitmap& reused,const Sample& sample){
        int w{},h{},freshW{},freshH{};
        std::vector<uint8_t> pixels,fresh;
        auto render=[&](Bitmap& bitmap,int& width,int& height,std::vector<uint8_t>& data){
            return bitmap.renderGdi(sample.text,sample.px,sample.limit,sample.align,width,height,data,
                                 sample.prefix,0x71ddff,sample.type);
        };
        assert(render(reused,w,h,pixels));
        Bitmap reference;
        assert(render(reference,freshW,freshH,fresh));
        assert(w==freshW&&h==freshH&&pixels==fresh);
        assert(reference.dib.w/w==reference.dib.h/h);
        return std::tuple{w,h,reference.dib.w/w};
    };
    auto gdiCount=[] {return GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);};
    const DWORD baseline=gdiCount();
    {
        Bitmap bitmap;
        Sample large{L"路人 A: 今晚要一起去海边看落日吗？\nShould we go to the beach to watch the sunset?",42,1018,1,5};
        Sample shortLine{L"Hello",22,1018,0};
        compare(bitmap,shortLine);
        auto [largeW,largeH,largeSS]=compare(bitmap,large);
        auto retained=bitmap.dib.image;
        auto [smallW,smallH,smallSS]=compare(bitmap,shortLine);
        assert(largeW>smallW&&largeH>smallH&&bitmap.dib.image==retained);
        assert(largeSS==4&&smallSS==4&&bitmap.dib.w==largeW*4&&bitmap.dib.h==largeH*4&&bitmap.dib.stride==largeW*4);
        assert(std::get<2>(compare(bitmap,{L"你好，路人！",64,500,2,0,
                                            {.weight=800,.ink=3,.outline=4,.supersample=4}}))==4);
        compare(bitmap,{L"Dispatch: unit on the way\n调度：请前往海边",32,250,1,9,
                       {.weight=400,.outline=0,.supersample=4}});
        compare(bitmap,{L"今晚去海边看看吗？长句换行测试。",24,88,2,0,
                       {.weight=700,.outline=1.25f,.supersample=4}});

        // Font cache must saturate across more distinct realized heights than
        // it retains. Every comparison also checks stray pixels from older rows.
        DWORD maximum=0;
        for(int i=0;i<128;++i){
            Sample next{L"路语 " + std::to_wstring(i),12.f+i%32,500,i%3,2};
            compare(bitmap,next);
            const auto count=gdiCount();
            maximum=std::max(maximum,count);
            assert(count<=baseline+Bitmap::maxFonts+2);
            assert(size_t(bitmap.dib.w)*bitmap.dib.h*4<=Bitmap::maxDibBytes);
        }
        assert(maximum==baseline+Bitmap::maxFonts+2);

        Sample giant{L"",32,1018,1,0,{.weight=400,.outline=0,.supersample=4}};
        for(int i=0;i<17;++i)giant.text+=L"海边的灯光照亮了整条公路直到天亮\n";
        auto [giantW,giantH,giantSS]=compare(bitmap,giant);
        assert(size_t(giantW)*giantH*4*4*4>Bitmap::maxDibBytes&&giantSS==2);
        assert(size_t(bitmap.dib.w)*bitmap.dib.h*4<=Bitmap::maxDibBytes);
        giant.limit=4500;
        giant.text.clear();
        for(int i=0;i<18;++i)giant.text+=std::wstring(128,L'路')+L'\n';
        auto [wideW,wideH,wideSS]=compare(bitmap,giant);
        assert(size_t(wideW)*wideH*2*2*4>Bitmap::maxDibBytes&&wideSS==1);
        assert(size_t(bitmap.dib.w)*bitmap.dib.h*4<=Bitmap::maxDibBytes);
        compare(bitmap,shortLine);

        // Change the requested family (including the missing-face fallback)
        // and force the same size to be resolved again with an empty context.
        wcscpy_s(shortLine.type.family.data(),shortLine.type.family.size(),L"Missing LC Test Face");
        compare(bitmap,shortLine);
        assert(gdiCount()==baseline+3);
        bitmap.clear();
        assert(gdiCount()==baseline);
        compare(bitmap,shortLine);
        assert(gdiCount()==baseline+3);
    }
    assert(gdiCount()==baseline);

    caption::CanvasApi api{};
    api.create=[](void*,uint32_t,uint32_t){return 1u;};
    api.update=[](void*,uint32_t,const uint8_t*,size_t,uint32_t){return 1;};
    api.destroy=[](void*,uint32_t){};
    {
        caption::Layer layer;
        auto narrow=[&](uint64_t token){
            if(!layer.bitmap)layer.bitmap=std::make_unique<Bitmap>(nullptr);
            return layer.upload(api,{{token,L"路语 "+std::to_wstring(token)}},48.f,18,1,100,240,160,320);
        };
        assert(narrow(1)&&layer.rasterSize<48);
        const auto kept=gdiCount();
        assert(kept>baseline+3&&kept<=baseline+Bitmap::maxFonts+2);
        assert(narrow(2)&&gdiCount()==kept);
        layer.clear(api);
        assert(gdiCount()==baseline);
        assert(narrow(3)&&gdiCount()==kept);
    }
    assert(gdiCount()==baseline);
    {
        caption::LyricGroup group;
        vise_draw_api_v1 draw{};
        draw.viewport_width=640;draw.viewport_height=480;
        api.draw=[](void*,uint32_t,float,float,float,float,float,float,float,float){return 1;};
        caption::Anchor style;
        caption::Box box;
        caption::Line line{1,L"节目\n海边的灯光",2,0xffffff,L"下一句"};
        assert(group.paint(api,draw,style,line,false,box,nullptr,100));
        assert(gdiCount()==baseline);
        for(auto* layer:{&group.title,&group.current,&group.upcoming})
            assert(layer->bitmap&&layer->bitmap->actualSupersample()==1);
        group.clear(api);
        assert(gdiCount()==baseline);
        assert(group.paint(api,draw,style,line,false,box,nullptr,500));
    }
    assert(gdiCount()==baseline);
    std::cout<<"PASS fresh and reused GDI pixels match, 128 rows stay bounded, clear and destruction restore GDI baseline\n";
}
static void testSupersamplePixels(){
    using namespace caption;
    const std::wstring text=L"调度中心: 嫌犯驶入市区。\nDispatch: Suspect downtown.";
    Bitmap bitmap;
    for(int samples:{1,2,4}){
        Typeface type{.weight=400,.outline=2.f,.supersample=samples};
        int w{},h{};
        std::vector<uint8_t> regular,bold;
        assert(bitmap.renderGdi(text,64,1018,1,w,h,regular,5,0xffd16a,type));
        assert(bitmap.dib.w==samples*w&&bitmap.dib.h==samples*h);
        assert(regular.size()==size_t(w)*h*4);
        int outline=0,body=0,prefix=0;
        for(size_t i=0;i<regular.size();i+=4){
            auto r=regular[i],g=regular[i+1],b=regular[i+2],a=regular[i+3];
            if(!a)assert(!(r||g||b));
            outline+=a>180&&r<20;
            body+=a>215&&r>200&&r==g&&g==b;
            prefix+=a>215&&r>200&&b<140&&g>b;
        }
        assert(outline&&body&&prefix);
        int previous=0;
        for(int weight:{400,500,600,700,800}){
            type.weight=weight;
            assert(bitmap.renderGdi(text,64,1018,1,w,h,bold,5,0xffd16a,type));
            int ink=0;
            for(size_t i=0;i<bold.size();i+=4)ink+=bold[i]*bold[i+3]/255;
            assert(ink>previous);
            previous=ink;
        }
    }
    std::cout<<"PASS supersample 1x/2x/4x bilingual pixels, prefix tint, outline and all five weight steps at 64px\n";
}
static void testOutlineEquivalence(){
    using namespace caption;
    RasterPixels pixels;
    uint32_t random=71;
    auto next=[&]{
        random=random*1664525+1013904223;
        return random>>24;
    };
    for(float radius:{0.f,.125f,.5f,1.f,1.25f,2.f,4.8f,6.f})for(int w:{8,37,37,81}){
        const int h=37,pad=padding(radius),stride=w+2*pad;
        pixels.mask.assign(size_t(stride)*(h+2*pad),0);
        std::vector<uint8_t> actual(size_t(w)*h*4),expected;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            if(y>=4&&y<=22&&y!=10&&x>=2&&x<w-2)
                pixels.mask[(y+pad)*stride+x+pad]=next()>100?uint8_t(next()):255;
            actual[4*(y*w+x)]=uint8_t(next()&1);
        }
        constexpr uint32_t rgb=0xffd169,body=0x8fdeff;
        expected=actual;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            const auto* center=pixels.mask.data()+(y+pad)*stride+x+pad;
            unsigned shadow=0;
            if(radius>0)for(int dy=1-pad;dy<pad;++dy)for(int dx=1-pad;dx<pad;++dx){
                if(!dx&&!dy)continue;
                const float coverage=std::clamp(1+radius-std::sqrt(float(dx*dx+dy*dy)),0.f,1.f);
                const unsigned opacity=unsigned(std::lround(255*coverage));
                shadow=std::max(shadow,center[dy*stride+dx]*opacity);
            }
            shadow=(shadow+127)/255;
            const int c=*center;
            const unsigned ink=c+(c-128)*c*(255-c)/98304;
            const unsigned alpha=ink+(255-ink)*shadow/255;
            const unsigned value=alpha?ink*255/alpha:0;
            auto* out=expected.data()+4*(y*w+x);
            const uint32_t tint=*out?rgb:body;
            out[0]=uint8_t(value*((tint>>16)&255)/255);
            out[1]=uint8_t(value*((tint>>8)&255)/255);
            out[2]=uint8_t(value*(tint&255)/255);
            out[3]=uint8_t(alpha);
        }
        pixels.outline(w,h,radius,pad,actual,rgb,body);
        assert(actual==expected);
    }
    std::cout<<"PASS outline matches the original loop byte for byte across 32 sparse and saturated masks\n";
}

static void testLazyDirectWrite(const fs::path& resources,const fs::path& root){
    using namespace caption;
    assert(!GetModuleHandleW(L"dwrite.dll"));
    const auto dir=root/L"lazy-fonts";
    assert(fs::create_directory(dir));
    assert(fs::copy_file(resources/L"NotoSansSC-Regular.otf",dir/L"NotoSansSC-Regular.otf"));
    wchar_t windows[MAX_PATH]{};
    assert(GetWindowsDirectoryW(windows,MAX_PATH));
    const auto systemFonts=fs::path(windows)/L"Fonts";
    assert(fs::copy_file(systemFonts/L"arial.ttf",dir/L"Custom1.ttf"));
    assert(fs::copy_file(systemFonts/L"arial.ttf",dir/L"Custom8.ttf"));
    const auto collection=systemFonts/L"msyh.ttc";
    // The installer stores both TTF and TTC under the same numbered filename.
    const bool hasCollection=fs::is_regular_file(collection)&&fs::file_size(collection)<=24*1024*1024;
    if(hasCollection)assert(fs::copy_file(collection,dir/L"Custom3.ttf"));
    const unsigned char corrupt[]{0,1,0,0,0xff,0xff,0,0,0,0,0,0};
    std::ofstream(dir/L"Custom2.ttf",std::ios::binary)
        .write(reinterpret_cast<const char*>(corrupt),sizeof corrupt);
    Fonts fonts;
    fonts.load(dir);
    TypefaceBinding type{Typeface{}};
    fonts.select(type,1);
    assert(type.slot==1&&std::wstring_view(type.family.data())==L"Arial");
    fonts.select(type,2);
    assert(type.slot==0&&fonts.faces[2].file.empty());
    if(hasCollection){
        fonts.select(type,3);
        assert(type.slot==3&&type.family[0]);
    }
    fonts.select(type,0);
    fonts.cycle(type,-1);
    assert(type.slot==8&&std::wstring_view(type.family.data())==L"Arial");
    fonts.cycle(type,1);
    assert(type.slot==0);
    fonts.select(type,0);
    assert(!fonts.faces[0].file.empty()&&type.resources&&!GetModuleHandleW(L"dwrite.dll"));
    Bitmap bitmap;
    std::vector<uint8_t> pixels;
    int w{},h{};
    assert(!bitmap.renderDirect(L"",40,275,0,w,h,pixels,0,0xffffff,type));
    assert(!GetModuleHandleW(L"dwrite.dll"));
    assert(bitmap.renderDirect(L"海边公路 ♪",40,275,0,w,h,pixels,0,0xffffff,type));
    const auto* loaded=type.privateFonts();
    assert(GetModuleHandleW(L"dwrite.dll")&&loaded&&loaded->faces[0].collection);
    assert(!loaded->faces[0].hasNativeBold);
    const auto factory=DWriteFonts::createFactory();
    assert(factory&&factory==DWriteFonts::createFactory());
    assert(std::ranges::any_of(pixels,[](uint8_t pixel){return pixel!=0;}));

    const auto renderWeight=[&](int weight){
        type.weight=weight;
        assert(bitmap.renderDirect(L"Wide roads",40,300,0,w,h,pixels,0,0xffffff,type));
        return pixels;
    };
    assert(renderWeight(700)!=renderWeight(800)); // Older installs retain synthetic weights.
    assert(fs::copy_file(resources/L"NotoSansSC-Bold.otf",dir/L"NotoSansSC-Bold.otf"));
    fonts.load(dir);
    fonts.select(type,0);
    loaded=type.privateFonts();
    assert(loaded&&loaded->faces[0].hasNativeBold);
    Microsoft::WRL::ComPtr<IDWriteFontFamily> family;
    assert(SUCCEEDED(loaded->faces[0].collection->GetFontFamily(0,&family))&&family->GetFontCount()>=2);
    Microsoft::WRL::ComPtr<IDWriteFont> bold;
    assert(SUCCEEDED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_BOLD,DWRITE_FONT_STRETCH_NORMAL,
                                                DWRITE_FONT_STYLE_NORMAL,&bold)));
    assert(bold->GetWeight()==DWRITE_FONT_WEIGHT_BOLD&&bold->GetSimulations()==DWRITE_FONT_SIMULATIONS_NONE);
    const auto nativeBold=renderWeight(700);
    assert(renderWeight(800)==nativeBold); // Both select the real face with no extra weight filter.
    assert(renderWeight(400)!=nativeBold);
    assert(renderWeight(700)==nativeBold); // Switching weights invalidates the cached format.
    fonts.select(type,1);
    assert(type.slot==1&&!type.privateFonts()->faces[1].hasNativeBold);
    assert(renderWeight(700)!=renderWeight(800));
    std::cout<<"PASS private font slots, TTC selection, malformed font rejection and first-raster DirectWrite loading\n";
}

static void testDirectWrite(const caption::Fonts& fonts,const fs::path& fixtures){
    using namespace caption;
    TypefaceBinding type{Typeface{}};
    fonts.select(type,0);
    assert(type.privateFonts()&&type.privateFonts()->faces[0].collection);
    assert(type.privateFonts()->faces[0].family==L"Noto Sans SC");
    for(size_t i=1;i<fonts.faces.size();++i)
        if(!fonts.faces[i].file.empty())assert(type.privateFonts()->faces[i].collection);
    const std::wstring mixed=L"调度: 海边公路 ♪\nDispatch: The suspect is taking the long road downtown. "
                             L"请继续沿公路向东并在路口转弯。";
    constexpr uint32_t prefixRgb=0xffd169;
    Bitmap bitmap;
    std::vector<uint8_t> pixels;
    int w{},h{};
    {
        auto reset=type;
        reset.weight=800;
        reset={};
        assert(reset.weight==600&&reset.resources==type.resources);
        assert(reset.privateFonts()->faces[0].collection==type.privateFonts()->faces[0].collection);
        Bitmap overflow;
        assert(!overflow.render(L"路",40,8,0,w,h,pixels,0,prefixRgb,type));
        assert(overflow.tooWide&&!BitmapTest::usedGdi(overflow));
        std::wstring tall;
        for(int i=0;i<40;++i)tall+=L"路\n";
        assert(!overflow.render(tall,40,275,0,w,h,pixels,0,prefixRgb,type));
        assert(overflow.tooWide&&!BitmapTest::usedGdi(overflow));
        assert(overflow.renderDirect(L"路",40,275,0,w,h,pixels,0,prefixRgb,reset));
        assert(BitmapTest::cachedFontReferences(overflow)==2);
        overflow.clear();
        assert(!BitmapTest::cachedFontReferences(overflow));
    }
    auto render=[&](const std::wstring& text,int limit,int align,size_t prefix,const TypefaceBinding& face){
        assert(bitmap.renderDirect(text,40,limit,align,w,h,pixels,prefix,prefixRgb,face));
        assert(pixels.size()==size_t(w)*h*4);
        assert(w<=limit+2*padding(face.outline));
    };
    for(int ss:{1,2,4}){
        type.supersample=ss;
        for(int align:{0,1,2})for(float outline:{0.f,2.f,6.f}){
            type.outline=outline;
            uint64_t previousInk=0;
            for(int weight:{400,500,600,700,800}){
                type.weight=weight;
                render(mixed,275,align,3,type);
                assert(bitmap.actualSupersample()==ss&&h>120&&!bitmap.tooWide);
                unsigned colored=0,white=0,black=0;
                uint64_t ink=0;
                for(size_t i=0;i<pixels.size();i+=4){
                    const auto r=pixels[i],g=pixels[i+1],b=pixels[i+2],a=pixels[i+3];
                    const int x=int(i/4%w),y=int(i/4/w);
                    if(x==0||x==w-1||y==0||y==h-1)assert(!a);
                    colored+=r>180&&g>b&&a>180;
                    white+=r>180&&r==g&&g==b&&a>180;
                    black+=r<10&&a>160;
                    ink+=unsigned(r)*a;
                }
                assert(colored&&white&&(outline==0||black)&&ink>previousInk);
                previousInk=ink;
            }
        }
        type.outline=0;
        std::array<int,3> lefts{};
        for(int align:{0,1,2}){
            render(L"A\n这是用来验证每行排版位置的长句",780,align,0,type);
            int left=w;
            for(int y=0;y<40;++y)for(int x=0;x<w;++x)
                if(pixels[4*(y*w+x)+3])left=std::min(left,x);
            lefts[align]=left;
        }
        assert(lefts[0]<lefts[1]&&lefts[1]<lefts[2]);
        render(L"♪",120,0,0,type);
        assert(std::any_of(pixels.begin(),pixels.end(),[](uint8_t c){return c!=0;}));
        render(L"京",120,0,0,type);
        const auto chinese=pixels;
        render(L"国",120,0,0,type);
        assert(chinese!=pixels);
        render(L"A\U0001F642中文，mixed words",88,0,2,type); // Prefix boundary is inside the pair.
    }
    assert(!bitmap.renderDirect(L"路",40,8,0,w,h,pixels,0,prefixRgb,type)&&bitmap.tooWide);
    auto shortLine=type;
    shortLine.outline=2;
    shortLine.supersample=4;
    std::wstring large;
    for(int i=0;i<15;++i)large+=std::wstring(22,L'路')+L'\n';
    render(large,1018,0,0,shortLine);
    assert(bitmap.actualSupersample()==2);
    large.clear();
    for(int i=0;i<15;++i)large+=std::wstring(85,L'路')+L'\n';
    render(large,4000,0,0,shortLine);
    assert(bitmap.actualSupersample()==1);
    render(mixed,275,1,3,shortLine);
    const auto reused=pixels;
    int otherW{},otherH{};
    std::vector<uint8_t> other;
    std::thread worker([&]{
        Bitmap fresh;
        assert(fresh.renderDirect(mixed,40,275,1,otherW,otherH,other,3,prefixRgb,shortLine));
    });
    worker.join();
    assert(w==otherW&&h==otherH&&other==reused);

    // A Latin-only private TTF still needs Chinese and symbol fallback.
    const auto importDir=fixtures/L"dwrite-custom";
    assert(fs::create_directory(importDir));
    wchar_t windows[MAX_PATH]{};
    assert(GetWindowsDirectoryW(windows,MAX_PATH));
    const auto arial=fs::path(windows)/L"Fonts/arial.ttf";
    if(fs::is_regular_file(arial)){
        assert(fs::copy_file(arial,importDir/L"Custom1.ttf"));
        assert(fs::copy_file(arial,importDir/L"Custom8.ttf"));
        assert(fs::copy_file(fonts.faces[0].file,importDir/L"NotoSansSC-Regular.otf"));
        Fonts imports;
        imports.load(importDir);
        for(int slot:{1,8}){
            TypefaceBinding imported{Typeface{}};
            imports.select(imported,slot);
            assert(imported.slot==slot&&imported.privateFonts()&&imported.privateFonts()->faces[slot].collection);
            render(L"Arial font，中文 ♪",430,0,0,imported);
            assert(std::any_of(pixels.begin(),pixels.end(),[](uint8_t c){return c!=0;}));
        }
    }

    Bitmap unavailable(nullptr),gdi(nullptr);
    HudStats fallbackStats{};
    assert(unavailable.render(mixed,40,275,1,w,h,pixels,3,prefixRgb,type,&fallbackStats));
    assert(unavailable.dib.image&&fallbackStats.layoutUs&&fallbackStats.gdiUs&&
           fallbackStats.downsampleUs&&fallbackStats.outlineUs);
    assert(gdi.renderGdi(mixed,40,275,1,otherW,otherH,other,3,prefixRgb,type));
    assert(w==otherW&&h==otherH&&other==pixels);
    auto brokenCollection=type;
    forceGdi(brokenCollection);
    Bitmap privateFallback;
    assert(privateFallback.render(mixed,40,275,1,w,h,pixels,3,prefixRgb,brokenCollection));
    assert(privateFallback.dib.image&&w==otherW&&h==otherH&&pixels==other);
    std::cout<<"PASS DirectWrite private Noto, CJK/Latin/music/UTF-16, all styles and tiers, budget, reuse, and GDI fallback\n";
}

static void testPreviewCommands(){
    using namespace caption;
    using enum menu::Page;
    DisplayPanel panel;
    static uint64_t now=1000;
    auto clock=+[](){return now;};
    menu::Model model;
    model.page=Levels;
    panel.submit(PreviewCommand{panel.nextGeneration(),model},clock);
    auto first=panel.snapshot(now);
    assert(first.generation==1&&!panel.painted()&&!panel.deadline());
    menu::Frame frame;
    frame.page=Levels;
    panel.completeFrame(first.generation,frame,true,first.model.page);
    assert(panel.painted()&&panel.geometry().page==Levels);

    model.page=Editor;
    panel.submit(PreviewCommand{panel.nextGeneration(),model},clock);
    assert(!panel.painted()&&panel.deadline()==1150);
    EditPreview edit{defaults,2};
    edit.style[2].x=25;
    panel.submit(PreviewCommand{panel.nextGeneration(),edit});
    auto preview=panel.snapshot(now);
    assert(preview.generation==3&&preview.edit.selected==2&&preview.edit.style[2].x==25);
    panel.completeFrame(first.generation,frame,true,first.model.page);
    assert(!panel.painted()&&panel.deadline()==1150&&panel.geometry().page==Levels);

    now=1100;
    ++model.threshold[2];
    panel.submit(PreviewCommand{panel.nextGeneration(),model},clock);
    panel.submit(PreviewCommand{panel.nextGeneration(),menu::Pointer{.5f,.25f}});
    panel.submit(PreviewCommand{preview.generation,EditPreview{}});
    auto updated=panel.snapshot(now);
    assert(updated.generation==5&&updated.edit.style==edit.style&&updated.edit.selected==2);
    assert(updated.pointer.x==.5f&&updated.model.threshold[2]==1&&panel.deadline()==1150);
    frame.page=Editor;
    panel.completeFrame(preview.generation,frame,true,preview.model.page);
    assert(panel.painted()&&!panel.deadline()&&panel.geometry().page==Editor);

    panel.submit(PreviewCommand{panel.nextGeneration(),EditPreview{defaults,-1}});
    auto restored=panel.snapshot(now);
    assert(restored.generation==6&&restored.edit.selected==-1&&restored.edit.style==defaults);
    model.page=Hidden;
    panel.submit(PreviewCommand{panel.nextGeneration(),model},clock);
    model.page=Editor;
    panel.submit(PreviewCommand{panel.nextGeneration(),model},clock);
    panel.completeFrame(restored.generation,frame,true,restored.model.page);
    assert(!panel.painted()&&!panel.deadline()); // Same page reopened at a new generation.

    model.page=Levels;model.selected=3;model.style.usePanorama(true);
    panel.submit(PreviewCommand{panel.nextGeneration(),model},clock);
    const auto beforeScroll=panel.snapshot(now);
    frame.page=Levels;
    frame.controls={{{0,0,20,20},menu::Action::Lyrics3DYu7Theme}};
    panel.completeFrame(beforeScroll.generation,frame,true,Levels);
    assert(panel.geometry().controls.size()==1);
    model.scroll=48;
    panel.submit(PreviewCommand{panel.nextGeneration(),model},clock);
    assert(panel.painted()&&panel.geometry().controls.empty());
    panel.completeFrame(beforeScroll.generation,frame,true,Levels);
    assert(panel.geometry().controls.empty());
    const auto afterScroll=panel.snapshot(now);
    frame.scroll=48;
    panel.completeFrame(afterScroll.generation,frame,true,Levels);
    assert(panel.geometry().scroll==48&&panel.geometry().controls.size()==1);
    model.page=Lyrics3D;model.scroll=0;model.lyrics3dGroup=menu::Lyrics3DGroup::Space;
    panel.submit(PreviewCommand{panel.nextGeneration(),model},clock);
    const auto beforeExpand=panel.snapshot(now);
    frame.page=Lyrics3D;
    panel.completeFrame(beforeExpand.generation,frame,true,Lyrics3D);
    model.advanced=true;
    panel.submit(PreviewCommand{panel.nextGeneration(),model},clock);
    panel.completeFrame(beforeExpand.generation,frame,true,Lyrics3D);
    assert(panel.geometry().controls.empty());
    panel.completeFrame(panel.snapshot(now).generation,frame,true,Lyrics3D);
    assert(panel.geometry().controls.size()==1);

    model.page=Editor;
    model.style.mode(2);
    model.style.language=caption::Dual;
    model.styleTarget=menu::StyleTarget::Original;
    frame.page=Editor;
    frame.panel={0,0,100,100};
    for(auto color:{menu::HudColor::Ink,menu::HudColor::Speaker}){
        auto& rgb=menu::hudColor(model.style,color,false,model.styleTarget);
        rgb=0x123456;
        panel.submit(PreviewCommand{panel.nextGeneration(),model},clock);
        const auto painted=panel.snapshot(now).generation;
        frame.controls={{{20,20,20,20},menu::Action::ColorStrip,int(color)}};
        panel.completeFrame(painted,frame,true,Editor);
        assert(panel.geometry().hit(30,30,3).action==menu::Action::ColorStrip);
        rgb=-1;
        panel.submit(PreviewCommand{panel.nextGeneration(),model},clock);
        panel.completeFrame(painted,frame,true,Editor);
        assert(panel.geometry().hit(30,30,3).action==menu::Action::None);
    }
    std::cout<<"PASS ordered preview snapshots, page deadline and same-page stale paint rejection\n";
}
#define LC_LAYOUT_LYRICS3D_TESTS
#include "test_lyrics3d.cpp"
#include "test_lyrics3d_integration.cpp"
#undef LC_LAYOUT_LYRICS3D_TESTS
#include "test_lyric_plan.cpp"

static void test2DSweepHitRegions(){
    using namespace caption;
    using namespace caption::lyrics;
    Anchor style;
    TriStateStyle colors;
    colors.waiting.opacity=0.f;
    colors.active.opacity=colors.passed.opacity=1.f;
    struct Sample {const wchar_t* text;LyricRevealMode mode;size_t minUnits;bool wraps{},rtl{};};
    for(const auto& sample:{
        Sample{L"每一个字都应该显示",LyricRevealMode::Char,9},
        Sample{L"Evening light",LyricRevealMode::Char,13},
        Sample{L"♪ Evening light ♪",LyricRevealMode::Char,13},
        Sample{L"Evening light",LyricRevealMode::Word,2},
        Sample{L"Evening\nlight",LyricRevealMode::Word,2,true},
        Sample{L"שלום עולם",LyricRevealMode::Char,8,false,true}
    }){
        style.lyrics2DRevealMode=sample.mode;
        style.lyrics2DAllowEstimatedFallback=true;
        Line line{.text=sample.text,.clock={100,100,3300,500,true}};
        LyricSweep sweep;
        assert(sweep.prepare(line,style,32,960,nullptr,nullptr,nullptr));
        std::set<size_t> hits;
        std::set<int> rows;
        bool rtl=false;
        for(const auto& region:sweep.regions){hits.insert(region.unit);rows.insert(region.y);rtl|=region.rtl;}
        assert(hits.size()>=sample.minUnits&&hits.contains(0)&&hits.contains(sweep.plan->units().size()-1));
        if(sample.wraps)assert(rows.size()>1);
        if(sample.rtl)assert(rtl);
        const auto area=[&](auto ms){
            sweep.render(evaluateLyricProgress(*sweep.plan,ms),colors);
            size_t pixels=0;
            for(size_t i=3;i<sweep.rgba.size();i+=4)pixels+=sweep.rgba[i]!=0;
            return pixels;
        };
        const auto waiting=area(0),partial=area(1700),complete=area(3300);
        assert(waiting==0&&partial>0&&complete>partial);
    }
}

int main(){
    _set_error_mode(_OUT_TO_STDERR);
    using namespace caption;
    auto resources=fs::path(__FILE__).parent_path().parent_path().parent_path()/L"third_party/fonts";
    wchar_t configured[4096]{};
    auto size=GetEnvironmentVariableW(L"LEONIDA_TEST_FONTS",configured,4096);
    if(size&&size<4096)resources=configured;
    auto root=fs::temp_directory_path()/(L"lc-layout-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(us()));
    auto dir=root/L"plugins/LeonidaCue";
    assert(fs::create_directories(dir));
    testLazyDirectWrite(resources,root);
    testPreviewCommands();
    testRasterResources();
    testSupersamplePixels();
    testOutlineEquivalence();
    testPanelTextureCache();
    testMenuHitBoundaries();
    testPanelGeometry();
    testAdvancedStyleGeometry();
    testStyleRasterKeys();
    testPresetPanel(root/L"presets-panel",resources);
    testLyrics3DPanel(root/L"lyrics3d-panel");
    testLyrics3DContent();
    testLyrics2DEffects();
    test2DSweepHitRegions();
    testScrollableLyrics(root/L"scrollable-lyrics");
    lyrics3d_tests::run();
    lyrics3d_integration_tests::run();
    lyric_plan_tests::run();
    testNativePreviews();
    {
        // An up event must follow the owner of its down event, including
        // buttons that were held when the settings panel opened.
        auto game=HWND(1);
        for(bool scoped:{false,true}){
            MenuInput input;
            auto& route=input.route;
            input.capture=[](int state){assert(!state);};
            input.menuOpen=[](int state){assert(!state);};
            testForeground=game;
            for(unsigned i=0;i<std::size(PanelMotion::buttons);++i){
                const auto& b=PanelMotion::buttons[i];
                const WORD side=i>=3?WORD(i-2):0;
                const auto now=GetTickCount64();
                route.window=game;route.nextCheck=now+1000;
                route.motion.start(game,game,now);
                route.scoped=route.motion.localButtons=scoped;
                route.suppressRaw=!scoped;route.lastSample=now;
                route.motion.gameHeld=route.motion.gameRawHeld=1u<<i;
                MSLLHOOKSTRUCT packet{};
                packet.mouseData=DWORD(side)<<16;
                auto event=[&](UINT message){
                    if(scoped)return route.routeButton(game,testForeground,GetTickCount64(),message,side);
                    return route.lowMessage(HC_ACTION,message,reinterpret_cast<LPARAM>(&packet))==1;
                };
                auto rawEvent=[&](USHORT flags){
                    RAWINPUT raw{};raw.header.dwType=RIM_TYPEMOUSE;raw.data.mouse.usButtonFlags=flags;
                    return route.routeRaw(game,testForeground,GetTickCount64(),raw);
                };
                assert(!event(b.down)&&!event(b.up));
                assert(!rawEvent(b.rawDown)&&!rawEvent(b.rawUp));
                assert(event(b.down)&&rawEvent(b.rawDown));
                if(scoped&&i==0){
                    menu::Pointer pos;
                    assert(route.sample(game,pos,{500,400},1000,800,true,false,1));
                    // Released outside the window, so its queue got no up.
                    assert(!route.sample(game,pos,{-20,400},1000,800,true,false,0));
                    assert(!route.sample(game,pos,{500,400},1000,800,true,false,0));
                }
                input.state=MenuInput::State::Active;input.pressed=true;
                input.drag.action=menu::Action::Move;
                input.release();
                assert(!input.owns()&&!input.pressed&&input.drag.action==menu::Action::None);
                assert(route.releaseOnly&&!event(WM_MOUSEMOVE)&&!event(WM_MOUSEWHEEL));
                assert(event(b.up)&&rawEvent(b.rawUp));
                assert(!event(b.up)&&!rawEvent(b.rawUp));
                assert(!event(b.down)&&!event(b.up));
                route.reap(game,GetTickCount64(),0);
                assert(!route.window&&!route.releaseOnly);
            }
            testForeground=nullptr;
        }
        MenuInput input;
        auto& route=input.route;
        input.capture=[](int){};input.menuOpen=[](int){};
        for(bool blur:{false,true}){
            const auto now=GetTickCount64();
            route.window=game;route.scoped=true;
            route.motion.start(game,game,now);route.motion.localButtons=true;route.lastSample=now;
            input.claim(game,false,false);
            assert(route.routeButton(game,game,now,WM_LBUTTONDOWN));
            input.release();
            if(blur){
                assert(!route.routeButton(game,HWND(2),now,WM_LBUTTONUP));
                route.reap(HWND(2),now,0);
            }else{
                route.reap(game,now,0);
                assert(route.releaseOnly);
                route.reap(game,now+250,0);
            }
            assert(!route.window&&!route.releaseOnly&&!input.pressed);
        }
        std::cout<<"PASS five mouse buttons, window-exterior release, drag close and repeated handoff\n";
    }
    {
        // The low-level hook may consume the down event before the async key
        // state changes. A drag must survive ticks without a second down.
        PanelMouseRoute route;
        auto game=HWND(1);
        auto now=GetTickCount64();
        route.window=game;route.nextCheck=now+10000;
        route.motion.start(game,game,now);route.lastSample=now;
        MSLLHOOKSTRUCT packet{};
        menu::Pointer pos;
        auto sample=[&]{return route.sample(game,pos,{500,400},1000,800,false);};
        assert(!route.motion.interceptLow(WM_LBUTTONUP));
        assert(route.motion.acceptLow(game,now,WM_LBUTTONDOWN,packet));
        assert(route.motion.interceptLow(WM_LBUTTONUP));
        assert(sample());
        assert(sample());
        route.motion.acceptLow(game,now,WM_LBUTTONUP,packet);
        assert(!sample());
        route.motion.acceptLow(game,now,WM_LBUTTONDOWN,packet);
        route.lastSample=now-501;
        assert(!sample()&&!route.motion.leftHeld);
        route.stop();
        route.motion.start(game,HWND(2),now);
        route.lastSample=now;route.suppressRaw=true;
        RAWINPUT raw{};
        raw.header.dwType=RIM_TYPEMOUSE;
        raw.data.mouse.lLastX=50;
        assert(!route.routeRaw(HWND(3),game,now,raw));
        assert(!route.routeRaw(HWND(2),HWND(3),now,raw));
        assert(!route.routeRaw(HWND(2),game,now+501,raw));
        assert(route.routeRaw(game,game,now,raw)); // consume duplicate without counting it
        assert(route.routeRaw(HWND(2),game,now,raw));
        assert(route.motion.acceptLow(game,now,WM_MOUSEMOVE,packet));
        packet.pt.x=40;
        assert(route.motion.acceptLow(game,now,WM_MOUSEMOVE,packet));
        route.motion.frame(pos,{500,400},1000,800,false);
        assert(pos.draw&&pos.x==.55f&&route.motion.packets==1);
        packet.pt.x=65;
        assert(route.motion.acceptLow(game,now,WM_MOUSEMOVE,packet));
        route.motion.frame(pos,{500,400},1000,800,false);
        assert(std::abs(pos.x-.575f)<.0001f);
        route.stop();
        std::cout<<"PASS raw deltas with low filter, fallback, sustained drag and release\n";
    }
    {
        // Removing WM_INPUT must leave its type and HRAWINPUT intact so
        // Windows can retire the packet. Only detach the camera destination.
        PanelMouseRoute route;
        HWND sink=HWND(2);
        testForeground=HWND(1);
        route.motion.start(testForeground,sink,GetTickCount64());
        route.lastSample=GetTickCount64();
        auto handle=reinterpret_cast<LPARAM>(&fixturePacket);
        fixturePacket.header.dwType=RIM_TYPEMOUSE;
        fixturePacket.data.mouse.lLastX=3;
        MSG msg{sink,WM_INPUT,RIM_INPUTSINK,handle};
        auto process=[&](WPARAM how){route.message(HC_ACTION,how,reinterpret_cast<LPARAM>(&msg));};
        process(PM_NOREMOVE);
        assert(msg.hwnd==sink&&!route.motion.packets);
        process(PM_REMOVE);
        assert(!msg.hwnd&&msg.message==WM_INPUT&&msg.lParam==handle&&msg.wParam==RIM_INPUTSINK);
        assert(route.motion.packets==1&&route.motion.dx==3);
        msg.hwnd=sink;
        fixturePacket.header.dwType=RIM_TYPEKEYBOARD;
        process(PM_REMOVE);
        assert(msg.hwnd==sink&&msg.message==WM_INPUT&&msg.lParam==handle);
        fixturePacket.header.dwType=RIM_TYPEMOUSE;
        testForeground=HWND(3);
        process(PM_REMOVE);
        assert(msg.hwnd==sink&&route.motion.packets==1);
        route.stop();testForeground=nullptr;
        std::cout<<"PASS raw packet lifetime and target isolation\n";
    }
    {
        // The pointer remains owned across a short redraw, but controls on
        // either page must not see a press carried through the transition.
        MenuInput m;
        HWND game=HWND(1);
        m.capture=[](int){};m.menuOpen=[](int){};
        m.claim(game,true,false);
        m.drag.action=menu::Action::Move;
        assert(m.waitForPaint(game,true));
        assert(m.owns()&&m.paused()&&m.drag.action==menu::Action::None);
        assert(!m.resume(true)&&m.pressed);
        assert(m.resume(false));
        assert(m.waitForPaint(game,true));
        assert(!m.followHost(game,false)&&!m.owns()&&m.focus.yielded);
        assert(!m.waitForPaint(game,true));
        m.claim(game,false,false);
        assert(!m.waitForPaint(game,false)&&!m.owns());
        m.claim(game,true,false);
        m.unavailable(1000);
        assert(!m.owns()&&!m.canRetry(1249)&&m.canRetry(1250));
        assert(!m.route.usable(true));
        m.release();
        assert(m.canRetry(1001));
        std::cout<<"PASS input state, repaint, held click, yield, failure and bounded retry\n";
    }
    {
        // A free system cursor needs WM_MOUSEMOVE to update the absolute
        // coordinates sampled next tick. Buttons still belong to the panel.
        PanelMotion m;
        m.start(HWND(1),HWND(2),100);
        menu::Pointer p;
        m.frame(p,{130,130},1000,800,true);
        assert(!m.interceptLow(WM_MOUSEMOVE));
        assert(m.interceptLow(WM_LBUTTONDOWN));
        m.frame(p,{300,230},1000,800,true);
        assert(!p.draw&&p.x==.30f&&p.y==230.f/800);
        // A transient hidden cursor must not strand a relative pointer once
        // unlocked client coordinates resume without a new raw delta.
        m.pinned=true;
        m.frame(p,{500,400},1000,800,false);
        assert(m.relative&&p.draw);
        m.pinned=false;
        m.frame(p,{500,400},1000,800,false);
        assert(p.x==.30f);
        m.frame(p,{350,200},1000,800,false);
        assert(!m.relative&&p.draw&&p.x==.35f&&p.y==.25f);
        assert(m.interceptLow(WM_MOUSEMOVE));
        m.pinned=true;
        m.frame(p,{500,400},1000,800,true);
        assert(m.relative&&!m.interceptLow(WM_MOUSEMOVE));
        std::cout<<"PASS free cursor motion, button ownership and relock\n";
    }
    {
        PanelActivity a;
        menu::Frame f;
        f.vw=1000;f.vh=800;f.panel={0,0,600,400};
        f.controls.push_back({{150,100,90,40},menu::Action::Close});
        menu::Pointer start{.05f,.1f},end{.20f,.15f};
        a.sample({50,80},true,start,start,f,0);
        assert(a.flags==(PanelActivity::Sampled|PanelActivity::Showing));
        cue::Trace trace;
        a.report(trace);
        assert(!a.flags);
        a.sample({200,120},true,start,end,f,0);
        assert(a.flags==(PanelActivity::Sampled|PanelActivity::Showing|PanelActivity::Hit|
                        PanelActivity::SystemMove|PanelActivity::PanelMove));
        a.report(trace);
        a.sample({300,120},false,end,end,f,0);
        assert((a.flags&PanelActivity::SystemMove)&&!(a.flags&PanelActivity::PanelMove));
    }
    {
        // LARP locks the OS pointer to the centre even during a drag.
        menu::Pointer pos;
        auto game=HWND(1),sink=HWND(2);
        PanelMotion motion;
        motion.start(game,sink,10);
        MSLLHOOKSTRUCT first{};first.pt={640,380};
        assert(motion.acceptLow(game,11,WM_LBUTTONDOWN,first));
        assert(motion.clicked&&!motion.dx&&!motion.dy);
        motion.start(game,game,100);
        RAWINPUT packet{};
        packet.header.dwType=RIM_TYPEMOUSE;
        packet.data.mouse.lLastX=-250;packet.data.mouse.lLastY=100;
        assert(motion.accept(game,game,101,packet));
        motion.frame(pos,{500,400},1000,800,true);
        assert(pos.draw&&pos.x==.25f&&pos.y==.625f);
        motion.frame(pos,{500,400},1000,800,true);
        assert(pos.x==.25f&&pos.y==.625f);
        assert(motion.accept(game,game,103,packet));
        assert(motion.accept(game,game,104,packet));
        motion.frame(pos,{500,400},1000,800,true);
        assert(pos.x==0&&pos.y==.875f);
        // VODKA can use a dedicated message-only mouse receiver.
        motion.start(game,sink,110);
        assert(!motion.accept(game,game,111,packet));
        assert(!motion.accept(sink,sink,111,packet));
        packet.header.dwType=RIM_TYPEKEYBOARD;
        assert(!motion.accept(sink,game,111,packet));
        packet.header.dwType=RIM_TYPEMOUSE;
        packet.data.mouse.usButtonFlags=RI_MOUSE_LEFT_BUTTON_DOWN;
        assert(motion.accept(sink,game,111,packet));
        motion.frame(pos,{640,300},1000,800,true);
        assert(!pos.draw&&pos.x==.64f&&pos.y==.375f&&motion.clicked);
        assert(!motion.accept(sink,game,3000,packet));
        motion={};
        assert(!motion.accept(sink,game,112,packet));
        std::cout<<"PASS locked cursor, consecutive deltas, independent camera window, focus and timeout\n";
    }
    {
        // Exercise actual Windows raw-mouse registration in this isolated test
        // process. Neither window is visible or accepts background input.
        auto window=[](){return CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);};
        auto game=window();
        assert(game);
        std::atomic<HWND> sink{};
        std::thread worker([&]{
            auto target=window();assert(target);sink=target;
            MSG msg{};
            while(GetMessageW(&msg,nullptr,0,0)>0)DispatchMessageW(&msg);
            DestroyWindow(target);
        });
        while(!sink.load())Sleep(1);
        RAWINPUTDEVICE device{1,2,0,game};
        assert(RegisterRawInputDevices(&device,1,sizeof device));
        PanelMouseRoute route;
        route.refresh(game,100);
        assert(route.filter&&route.receiver==game);
        device.hwndTarget=sink.load();
        assert(RegisterRawInputDevices(&device,1,sizeof device));
        route.refresh(game,400);
        assert(route.filter&&route.receiver==sink.load());
        {
            std::lock_guard lock(route.guard);
            assert(route.active(game,400)&&!route.active(sink.load(),400));
            assert(!route.active(game,901)); // no sample from the panel for >500ms
        }
        // LMB owns a dedicated raw receiver and a separate game window.
        // Exercise thread-scoped routing with a real local message queue.
        route.stop();
        WNDCLASSW cls{};
        cls.lpfnWndProc=DefWindowProcW;
        cls.hInstance=GetModuleHandleW(nullptr);
        cls.lpszClassName=L"LarpRawMouseSink";
        assert(RegisterClassW(&cls));
        auto localSink=CreateWindowW(cls.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,cls.hInstance,nullptr);
        assert(localSink);
        device.hwndTarget=localSink;
        assert(RegisterRawInputDevices(&device,1,sizeof device));
        auto stamp=GetTickCount64();
        route.refresh(game,stamp);
        assert(route.filter&&route.scoped&&!route.lowFilter&&route.usable(true));
        auto button=[&](HWND target,UINT msg){return route.routeButton(target,game,stamp,msg);};
        assert(!button(localSink,WM_LBUTTONDOWN)&&!button(game,WM_LBUTTONUP));
        assert(!button(game,WM_MOUSEMOVE)&&!button(game,WM_KEYDOWN));
        assert(button(game,WM_LBUTTONDOWN)&&route.motion.leftHeld);
        assert(button(game,WM_LBUTTONUP)&&!route.motion.leftHeld&&route.motion.clicked);
        assert(!button(game,WM_LBUTTONUP));
        assert(button(game,WM_LBUTTONDBLCLK)&&button(game,WM_LBUTTONUP));
        assert(!button(game,WM_RBUTTONUP)&&button(game,WM_RBUTTONDOWN)&&button(game,WM_RBUTTONUP));
        assert(button(game,WM_MOUSEWHEEL));
        assert(!route.routeButton(game,localSink,stamp,WM_LBUTTONDOWN));
        assert(!route.routeButton(game,game,stamp+501,WM_LBUTTONDOWN));
        RAWINPUT raw{};raw.header.dwType=RIM_TYPEMOUSE;
        raw.data.mouse.usButtonFlags=RI_MOUSE_WHEEL;
        raw.data.mouse.usButtonData=static_cast<USHORT>(-70);
        assert(route.routeButton(game,game,stamp,WM_MOUSEWHEEL,raw.data.mouse.usButtonData));
        assert(route.motion.wheelDelta==0);
        assert(route.routeRaw(localSink,game,stamp,raw));
        assert(route.takeWheel(false)==0&&route.motion.wheelDelta==-70);
        assert(route.routeRaw(localSink,game,stamp,raw));
        assert(route.takeWheel(false)==-1&&route.motion.wheelDelta==-20);
        raw.data.mouse.usButtonData=30;
        assert(route.routeRaw(localSink,game,stamp,raw)&&route.motion.wheelDelta==10);
        assert(!route.routeRaw(localSink,localSink,stamp,raw)&&route.motion.wheelDelta==0);
        raw.data.mouse.usButtonFlags=RI_MOUSE_HWHEEL;
        assert(route.routeRaw(localSink,game,stamp,raw)&&route.motion.wheelDelta==0);
        raw.data.mouse.usButtonFlags=RI_MOUSE_WHEEL;
        assert(route.routeRaw(localSink,game,stamp,raw)&&route.motion.wheelDelta==30);
        route.release();
        assert(route.motion.wheelDelta==0);
        route.refresh(game,stamp);
        raw.data.mouse.usButtonFlags=RI_MOUSE_LEFT_BUTTON_DOWN;
        raw.data.mouse.lLastX=70;
        route.motion.clicked=false;
        assert(route.routeRaw(localSink,game,stamp,raw));
        assert(!route.motion.clicked&&route.motion.dx==70);
        menu::Pointer cursor;
        route.motion.pinned=true;
        route.motion.frame(cursor,{500,400},1000,800,false);
        assert(cursor.draw&&cursor.x==.57f);
        route.motion.pinned=false;
        assert(route.routeRaw(localSink,game,stamp,raw));
        route.motion.frame(cursor,{300,240},1000,800,true);
        assert(!cursor.draw&&cursor.x==.30f&&cursor.y==.30f);
        route.stop();
        assert(!route.scoped&&!button(game,WM_LBUTTONDOWN));
        device.hwndTarget=sink.load();
        assert(RegisterRawInputDevices(&device,1,sizeof device));
        std::atomic<HWND> threaded{};
        std::thread separate([&]{
            auto hwnd=CreateWindowW(cls.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,cls.hInstance,nullptr);
            assert(hwnd);threaded=hwnd;
            MSG msg{};
            while(GetMessageW(&msg,nullptr,0,0)>0)DispatchMessageW(&msg);
            DestroyWindow(hwnd);
        });
        while(!threaded.load())Sleep(1);
        device.hwndTarget=threaded.load();
        assert(RegisterRawInputDevices(&device,1,sizeof device));
        testForeground=game;
        auto initialUsers=GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS);
        auto queued=[&](UINT kind){
            assert(PostMessageW(game,kind,0,0));
            MSG msg{};
            assert(PeekMessageW(&msg,game,kind,kind,PM_REMOVE));
            return msg.message;
        };
        for(int i=0;i<120;++i){
            route.refresh(game,GetTickCount64());
            assert(route.scoped&&route.buttonFilter&&route.filter&&!route.lowFilter);
            {
                // The queued edges below describe a synthetic, initially released button.
                std::lock_guard lock(route.guard);
                route.motion.gameHeld&=~1u;
            }
            assert(queued(WM_LBUTTONDOWN)==WM_NULL);
            assert(queued(WM_LBUTTONUP)==WM_NULL);
            assert(queued(WM_LBUTTONUP)==WM_LBUTTONUP);
            assert(queued(WM_KEYDOWN)==WM_KEYDOWN);
            route.stop();
            assert(queued(WM_LBUTTONDOWN)==WM_LBUTTONDOWN);
            assert(queued(WM_LBUTTONUP)==WM_LBUTTONUP);
        }
        assert(GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS)<=initialUsers+1);
        testForeground=nullptr;
        device.hwndTarget=sink.load();
        assert(RegisterRawInputDevices(&device,1,sizeof device));
        PostThreadMessageW(GetWindowThreadProcessId(threaded.load(),nullptr),WM_QUIT,0,0);
        separate.join();
        DestroyWindow(localSink);
        assert(UnregisterClassW(cls.lpszClassName,cls.hInstance));
        std::cout<<"PASS scoped sink, raw motion, paired buttons, timeout, focus and shutdown\n";
        // Same receiver throughout. Retrying the missing hook must not
        // reset raw deltas, relative pointer position or the active drag.
        route.stop();
        failLowAttempts=2;
        route.refresh(game,1000);
        assert(route.filter&&!route.lowFilter&&!route.suppressRaw&&failedLowCalls==1);
        assert(route.lowFailures==1&&route.lastLowError==ERROR_NOT_ENOUGH_MEMORY);
        assert(!route.usable(true)&&!route.usable(false));
        const auto rawHook=route.filter;
        {
            std::lock_guard lock(route.guard);
            route.motion.initialized=route.motion.relative=route.motion.leftHeld=true;
            route.motion.packets=17;
        }
        route.refresh(game,1249);
        assert(failedLowCalls==1);
        route.refresh(game,1250);
        assert(failedLowCalls==2&&!route.lowFilter&&route.filter==rawHook);
        route.refresh(game,1500);
        assert(route.filter==rawHook&&route.lowFilter&&route.suppressRaw);
        assert(route.usable(true)&&route.usable(false));
        {
            std::lock_guard lock(route.guard);
            assert(route.motion.packets==17&&route.motion.initialized&&route.motion.leftHeld);
        }
        assert(route.lowFailures==2&&route.lastLowError==ERROR_NOT_ENOUGH_MEMORY);
        auto restored=route.lowFilter;
        route.refresh(game,1750);
        assert(route.lowFilter==restored);
        route.stop();
        assert(!route.lowFilter&&!route.suppressRaw&&!route.filter);
        assert(!route.lastLowError&&!route.lowFailures);
        std::cout<<"PASS same receiver recovers low mouse input without resetting pointer or drag\n";
        {
            std::lock_guard lock(route.guard);
            assert(!route.suppressRaw&&!route.active(game,401)&&!route.active(nullptr,401));
        }
        route.stop();
        assert(!route.filter&&!route.receiver&&route.registeredMouse(game)==sink.load());
        device.dwFlags=RIDEV_REMOVE;device.hwndTarget=nullptr;
        assert(RegisterRawInputDevices(&device,1,sizeof device));
        route.refresh(game,700);assert(!route.filter);
        route.stop();
        PostThreadMessageW(GetWindowThreadProcessId(sink.load(),nullptr),WM_QUIT,0,0);
        worker.join();DestroyWindow(game);
        std::cout<<"PASS Windows in-process mouse routing, worker thread handoff and registration preservation\n";
    }
    for(auto& a:defaults)assert(!a.custom&&!a.backdrop&&!a.widthBP);
    {
        auto split=[](std::wstring_view s,int fit,int expected){
            assert(Bitmap::breakAt(s.data(),fit,int(s.size()))==expected);
        };
        split(L"你好，世界",2,1);
        split(L"读《海岸》",2,1);
        split(L"one two!",6,4);
        split(L"one two!",7,4);
        split(L"hello,",5,4);
        split(L"abcdefghij",4,4);
        split(L"甲\U00020000乙",2,1);
        split(L"甲\U00020000，乙",3,1);
        split(L"\U00020000乙",1,2);
        split(L"\U00020000乙",0,2);
    }
    {
        int w{},h{};std::vector<uint8_t> pixels;
        assert(Bitmap{}.render(L"路人 A: 晚上一起去海边吗？",30,960,1,w,h,pixels));
        int fill=0,outline=0,empty=0;
        for(int i=0;i<w*h;++i){
            if(!pixels[4*i+3])++empty;
            if(pixels[4*i+3]>180)(pixels[4*i]<30?outline:fill)++;
        }
        assert(fill>100&&outline>100&&empty>100);
    }
    {
        for(float px:{12.f,18.f,27.f,36.f,54.f,108.f}){
            int w{},h{};std::vector<uint8_t> pixels;
            Bitmap bitmap;
            assert(bitmap.renderGdi(L"调度中心: 嫌犯驶入市区。",px,1018,1,w,h,pixels,5,0xffd16a,
                                    Typeface{.supersample=4}));
            BITMAP info{};
            assert(GetObjectW(bitmap.dib.image,sizeof info,&info));
            assert(info.bmWidth==4*w&&info.bmHeight==4*h);
            assert(pixels.size()==size_t(w)*h*4&&w<=1024&&h<=1024);
            int soft=0,outline=0,body=0,head=0;
            for(size_t p=0;p<pixels.size();p+=4){
                auto a=pixels[p+3],r=pixels[p],g=pixels[p+1],b=pixels[p+2];
                if(!a)assert(!(r||g||b));
                if(a>0&&a<255)++soft;
                if(a>180&&r<20)++outline;
                if(a>215&&r>200&&r==g&&g==b)++body;
                if(a>215&&r>200&&b<140&&g>b)++head;
            }
            assert(soft&&outline&&body&&head);
        }
        std::cout<<"PASS supersampled speaker and body masks at 12 to 108 px, transparent edges and outline\n";
    }
    {
        NativeDialogue::SpeakerLabels labels;
        NativeDialogue::Ticket t;
        t.actor=88;t.line.kind=1;t.line.plain="你好";
        t.line.text="~HC_0x30a77f66~路人:~s~ 你好";
        auto line=t.line;
        labels.label(t,line,100,900);
        assert(CaptionDisplay::readable(line)=="路人 A: 你好"&&line.plain=="你好");
        assert(CaptionDisplay::readable(t.line)=="路人: 你好");
        assert(labels.assign(89,200,1100)=='B'&&labels.assign(88,250,1200)=='A');
        assert(labels.assign(88+0x20000,260,1300)=='C');
        t.actor=89;line=t.line;labels.label(t,line,300,900);
        assert(CaptionDisplay::readable(line)=="路人 A: 你好");
        t.named=false;t.actor=0;line=t.line;labels.label(t,line,310,900);
        assert(line.text==t.line.text);
        t.actor=88;labels.label(t,line,320,900);assert(line.text==t.line.text);
        for(int i=3;i<26;++i)assert(labels.assign(200+i,500,1500)=='A'+i);
        assert(!labels.assign(999,800,1700));
        assert(labels.assign(1000,1150,2300)=='B'); // only B has finished
        assert(labels.assign(88,1150,2300)=='A');
        auto styled=CaptionDisplay::format(t.line,5600,'A');
        assert(styled.text=="路人: 你好"&&styled.prefix==strlen("路人:"));
        assert(styled.rgb!=CaptionDisplay::format(t.line,5600,'B').rgb);
        CaptionDisplay hidden;hidden.showSpeaker=false;
        auto without=hidden.formatCurrent(t.line,5600,'A');
        assert(without.text=="你好"&&!without.prefix&&without.rgb==0xffffff);
        t.line.kind=3;t.line.text="♪ 晚安 ♪";
        assert(!CaptionDisplay::format(t.line,1000).prefix);
        assert(labels.assign(999,18000,18900)=='A');
    }
    {
        for(int align=0;align<3;++align){
            int w{},h{};std::vector<uint8_t> pixels;
            assert(Bitmap{}.render(L"路人 A: 今晚去海边看看吗？",30,150,align,w,h,pixels,5,0x71ddff));
            int blue=0,white=0;
            for(int i=0;i<w*h;i++)if(pixels[4*i+3]>225){
                auto r=pixels[4*i],b=pixels[4*i+2];
                if(b>220&&r<130){++blue;assert(i/w<48);}
                if(r>220&&b>220)++white;
            }
            assert(blue>50&&white>150&&h>80);
        }
        std::cout<<"PASS prefix tint, white body and wrapped CJK on all alignments\n";
    }
    {
        MenuInput input;
        vise_host_api_v1 game{};
        std::vector<uint64_t> calls;
        game.ctx=&calls;
        game.invoke_native=[](void* ctx,uint64_t hash,vise_native_ctx_v1* c)->vise_status_t{
            assert(hash==0xf863094301664992ull&&c->arg_count==3&&!c->args[0]&&!c->args[2]);
            static_cast<std::vector<uint64_t>*>(ctx)->push_back(c->args[1]);return VISE_OK;
        };
        input.blockGame(&game,true,true,false,true);
        assert(calls.empty());
        input.state=MenuInput::State::Active;
        input.blockGame(&game,true,true,false,false);
        size_t n=calls.size();
        assert(std::count(calls.begin(),calls.end(),0x4d8fb4c1u)==1);
        assert(std::count(calls.begin(),calls.end(),0xfda83190u)==1);
        assert(n==26);
        for(auto code:{0xa987235fu,0xd2047988u,0x07ce1e61u,0xf84fa74fu,0xf4330038u})
            assert(std::count(calls.begin(),calls.end(),code)==1);
        input.blockGame(&game,true,true,true,true);
        // A second shortcut press while a mouse button is still reported
        // down must never keep suppressing the camera.
        input.state=MenuInput::State::Idle;
        calls.clear();
        input.blockGame(&game,true,true,true,true,100);assert(input.draining);
        input.blockGame(&game,true,true,false,true,116);
        assert(std::count(calls.begin(),calls.end(),0x07ce1e61u)==2);
        for(auto look:{0x4d8fb4c1u,0xfda83190u,0xa987235fu,0xd2047988u,0xc0651d40u,0x8ed92e16u,0x08f8bc6du,0xa1eb1353u,
                       0x9959a6f0u,0x39ccabd5u})
            assert(std::find(calls.begin(),calls.end(),look)==calls.end());
        input.blockGame(&game,true,true,false,false,132);assert(!input.draining);
        assert(std::count(calls.begin(),calls.end(),0x07ce1e61u)==3);
        auto released=calls.size();
        input.blockGame(&game,true,true,false,false);
        input.blockGame(&game,false,true,true,true);
        input.blockGame(&game,true,false,true,true);
        assert(!input.draining&&calls.size()==released);
        // Exercise the actual toggle path. A stale down bit cannot extend
        // the deadline. A later open/close gets an independent guard.
        layout_test::Panel rt;
        static int captures,menus;
        rt.mouse.capture=[](int state){assert(!state);++captures;};
        rt.mouse.menuOpen=[](int state){assert(!state);++menus;};
        for(int i=1;i<=3;++i){
            rt.controls(true,true);rt.controls(true,false);assert(rt.panel);
            rt.mouse.state=MenuInput::State::Active;
            rt.mouse.blockGame(&game,true,true,false,true,1000);
            rt.controls(true,true);rt.controls(true,false);
            rt.mouse.release(); // duplicate release from handleMouse
            assert(!rt.panel&&!rt.mouse.owns()&&captures==i&&menus==i);
            calls.clear();
            rt.mouse.blockGame(&game,true,true,true,true,1010);
            rt.mouse.blockGame(&game,true,true,false,true,1259);
            assert(rt.mouse.draining&&calls.size()==2*(n-10));
            assert(std::find(calls.begin(),calls.end(),0xa987235fu)==calls.end());
            calls.clear();
            rt.mouse.blockGame(&game,true,true,false,true,1260);
            rt.mouse.blockGame(&game,true,true,false,true,1400);
            assert(!rt.mouse.draining&&calls.empty());
        }
        rt.mouse.blockGame(&game,true,true,true,true,2000);
        rt.mouse.blockGame(&game,false,true,false,true,2001);
        assert(!rt.mouse.draining&&!rt.mouse.drainUntil);
        std::cout<<"PASS keyboard close restores look immediately, bounds held clicks and releases VISE once\n";
        // Model the host's clip transitions. Only the host can actually
        // recapture, and the first click need not qualify.
        auto window=HWND(1);
        auto& m=rt.mouse;
        static int claimed,opened,queries;
        m.capture=[](int state){if(state)++claimed;else ++captures;};
        m.menuOpen=[](int state){if(state)++opened;else ++menus;};
        game.is_menu_open=[](void*,int32_t* busy){++queries;*busy=1;return VISE_OK;};
        calls.clear();
        for(bool pinned:{false,true}){ // host alone
            rt.handleMouse(true,false);
            m.blockGame(&game,true,true,false,pinned);
            assert(!rt.panel&&!m.owns()&&calls.empty());
        }
        for(bool hostFirst:{true,false}){
            int before=captures;
            rt.togglePanel();
            m.claim(window,true,false);
            assert(m.followHost(window,true));
            m.drag.action=menu::Action::Move;m.pressed=true;
            assert(!m.followHost(window,false)); // same HWND, clip released
            assert(!m.owns()&&!m.pressed&&m.drag.action==menu::Action::None);
            m.blockGame(&game,true,true,true,true);
            assert(calls.empty()&&!m.draining&&captures==before+1&&menus==captures);
            if(hostFirst){
                assert(!m.followHost(window,false)); // immediately after close
                assert(!m.followHost(HWND(2),true)); // another foreground window
                assert(m.followHost(window,true)); // first qualifying left click
                assert(rt.panel&&!m.owns()); // still needs VISE and successful drawing
                m.acquire(&game,window,true);
                assert(!m.owns()&&queries==1);
                m.claim(window,true,true);
                assert(m.pressed&&m.drag.action==menu::Action::None);
            }
            rt.togglePanel();
            assert(!rt.panel&&!m.owns()&&captures==before+1+int(hostFirst)&&menus==captures);
            for(bool down:{false,true}){
                m.blockGame(&game,true,true,false,down);
                assert(calls.empty());
            }
        }
        rt.togglePanel();m.claim(window,false,false);
        assert(m.followHost(window,false)&&m.followHost(window,false)); // initially free
        assert(!m.followHost(HWND(2),false)&&m.followHost(window,false));
        rt.togglePanel();
        assert(claimed==4&&opened==claimed&&captures==claimed+3&&menus==captures);
        std::cout<<"PASS host alone, both close orders, same-process focus, re-lock and reopen\n";
        input.state=MenuInput::State::Active;game.invoke_native=[](void*,uint64_t,vise_native_ctx_v1*){return VISE_ERR_UNAVAILABLE;};
        input.blockGame(&game,true,true,false,false);assert(input.blockFailed);
        std::cout<<"PASS gameplay input suppression, close while held, release, focus loss, unsupported build\n";
    }
    for(int align=0;align<3;++align){
        Anchor a;a.align=align;
        auto b=place(a,1920,1080,500,50);
        assert(b.x==960-250*align&&b.y==515);
        a.x=99;a.y=99;b=place(a,640,480,2000,2500);
        assert(b.x>=0&&b.y>=0&&b.x+b.w<=640&&b.y+b.h<=480);
    }
    vise_host_api_v1 host{};
    host.size=sizeof host;
    host.register_hud=[](void*,vise_hud_fn fn,void* user,vise_handle_t* out){
        hudCallback=fn;hudUser=user;*out={42,1};return VISE_OK;
    };
    host.unregister_hud=[](void*,vise_handle_t id){
        assert(id.id==42);
        const int before=draws;
        drawFrame();
        assert(draws==before);
        hudCallback=nullptr;
        return VISE_OK;
    };
    CanvasApi api{};api.size=sizeof api;
    static bool panoramaPreview,panoramaCenterPainted;
    static uint32_t panoramaAmbient;
    api.create=[](void*,uint32_t w,uint32_t h){
        assert(w&&h&&w<=1024&&h<=1024);canvasW=w;canvasH=h;
        const auto id=uint32_t(++created);
        if(panoramaPreview&&w==256&&h==32)panoramaAmbient=id;
        return id;
    };
    api.update=[](void*,uint32_t,const uint8_t* pixels,size_t bytes,uint32_t pitch){
        assert(bytes%pitch==0);
        if(rejectUpload){--rejectUpload;return 0;}
        uploaded.assign(pixels,pixels+bytes);
        size_t ink=0;
        for(size_t i=3;i<bytes;i+=4)ink+=pixels[i]!=0;
        const bool panelSurface=pitch==menu::Surface::textureWidth*4&&
            (bytes/pitch==size_t(menu::Surface::textureHeight(menu::height(menu::Page::Levels)))||
             bytes/pitch==size_t(menu::Surface::textureHeight(menu::height(menu::Page::Recording))));
        using PanoramaRenderer=caption::yu7::Renderer;
        const bool panoramaCenter=panoramaPreview&&pitch==PanoramaRenderer::kCenterW*4&&
                                  bytes/pitch==PanoramaRenderer::kCenterH;
        if(panoramaCenter&&ink>20)panoramaCenterPainted=true;
        // The panorama preview starts with a transparent center as the lyric fades in.
        assert((ink>20||panoramaCenter)&&(panelSurface?ink==bytes/4:ink<bytes/4));++uploads;return 1;
    };
    api.draw=[](void*,uint32_t id,float x,float y,float w,float h,float r,float g,float b,float alpha){
        assert((panoramaPreview&&id==panoramaAmbient)||(r==1&&g==1&&b==1));
        drawnAlpha.push_back(alpha);
        ++draws;lastBox={x,y,w,h};
        if(std::exchange(reenterDraw,false)){
            const int before=draws;
            drawFrame();
            assert(draws==before);
        }
        if(rejectDraw){--rejectDraw;return 0;}
        return int(!failLeft||x>=200);
    };
    api.destroy=[](void*,uint32_t){++destroyed;};
    {
        using Status=CanvasApi::Status;
        struct OfficialCanvas {
            bool inCallback=false;
            unsigned creates{},updates{},draws{},destroys{};
            vise_draw_api_v1 frame(){
                vise_draw_api_v1 out{};
                out.size=offsetof(vise_draw_api_v1,destroy_canvas)+sizeof(void*);
                out.ctx=this;
                out.viewport_width=1920;out.viewport_height=1080;
                out.create_canvas=[](void* ctx,uint32_t w,uint32_t h){
                    auto& self=*static_cast<OfficialCanvas*>(ctx);
                    assert(self.inCallback&&w&&h);
                    ++self.creates;
                    return 100u;
                };
                out.update_canvas=[](void* ctx,uint32_t id,const uint8_t*,size_t bytes,uint32_t pitch){
                    auto& self=*static_cast<OfficialCanvas*>(ctx);
                    assert(self.inCallback&&id==100&&bytes%pitch==0);
                    ++self.updates;
                    return 1;
                };
                out.draw_canvas=[](void* ctx,uint32_t id,float,float,float,float,float,float,float,float){
                    auto& self=*static_cast<OfficialCanvas*>(ctx);
                    assert(self.inCallback&&id==100);
                    ++self.draws;
                    return 1;
                };
                out.destroy_canvas=[](void* ctx,uint32_t id){
                    auto& self=*static_cast<OfficialCanvas*>(ctx);
                    assert(self.inCallback&&id==100);
                    ++self.destroys;
                };
                return out;
            }
            void paint(const vise_draw_api_v1& draw){
                inCallback=true;
                hudCallback(hudUser,&draw);
                inCallback=false;
            }
        };
        auto modern=host;
        modern.abi_minor=10;
        modern.query_capability=[](void*,vise_str_view_t name,int32_t* available){
            assert(std::string_view(name.data,name.len)=="overlay_draw");
            *available=1;
            return VISE_OK;
        };
        auto noExport=[](CanvasApi&){return Status::Missing;};
        menu::Model model;model.page=menu::Page::General;
        OfficialCanvas first,second;
        auto official=first.frame(),next=second.frame(),shortDraw=official;
        shortDraw.size=offsetof(vise_draw_api_v1,create_canvas);
        {
            CaptionDisplay display;
            assert(FakeUI::connectAt(display,modern,1000,noExport));
            display.setPanel(model);
            first.paint(official);
            assert(first.creates==1&&first.updates==1&&first.draws==1&&display.interactive());
            second.paint(next);
            assert(first.draws==1&&second.creates==0&&second.updates==0&&second.draws==1);
            auto recording=model;
            recording.page=menu::Page::Recording;
            display.setPanel(recording);
            second.paint(next);
            assert(first.destroys==0&&second.destroys==1&&second.creates==1&&second.draws==2);
            assert(display.disconnect(&modern)&&first.destroys==0&&second.destroys==1);
        }
        {
            first={};second={};
            CaptionDisplay display;
            assert(display.connect(&modern,api));
            display.setPanel(model);
            first.paint(shortDraw);
            assert(created==1&&uploads==1&&draws==1&&first.creates==0&&display.interactive());
            first.paint(official);
            assert(destroyed==1&&first.creates==1&&first.updates==1&&first.draws==1);
            auto incomplete=next;
            incomplete.destroy_canvas=nullptr;
            second.paint(incomplete);
            assert(first.destroys==0&&second.destroys==0&&created==2&&draws==2);
            second.paint(next);
            assert(second.destroys==1&&second.creates==1&&second.draws==1&&destroyed==2);
            assert(display.disconnect(&modern)&&second.destroys==1);
        }
        uploads=draws=created=destroyed=0;
        {
            unsigned warnings=0;
            modern.ctx=&warnings;
            modern.log=[](void* ctx,vise_log_level_t level,vise_str_view_t message){
                const std::string_view text(message.data,message.len);
                assert(level==VISE_LOG_WARN&&text.find("dynamic Canvas")!=text.npos&&
                       text.find("ABI 1.10 Canvas unavailable")!=text.npos&&
                       text.find("vise_core_get_ui_bridge")!=text.npos);
                ++*static_cast<unsigned*>(ctx);
            };
            CaptionDisplay display;
            assert(FakeUI::connectAt(display,modern,1000,noExport));
            struct Notice{int rect{},px{},legacy{},measurePx{},measureLegacy{};} notice;
            vise_draw_api_v1 fallback=shortDraw;
            fallback.ctx=&notice;
            fallback.draw_rect=[](void* ctx,float x,float y,float w,float h,float,float,float,float a,float){
                assert(x>0&&y>0&&w>0&&h>0&&a>0&&a<1);
                ++static_cast<Notice*>(ctx)->rect;
            };
            fallback.draw_text_px=[](void* ctx,float x,float y,vise_str_view_t text,float px,int32_t,
                                     float,float,float,float,int32_t align){
                assert(x==960&&y>0&&px>0&&align==VISE_TEXT_ALIGN_CENTER);
                assert(std::string_view(text.data,text.len).find("NativeSubtitle")!=std::string_view::npos);
                ++static_cast<Notice*>(ctx)->px;
            };
            fallback.measure_text_px=[](void* ctx,vise_str_view_t,float,int32_t,float* w,float* h){
                *w=640;*h=24;
                ++static_cast<Notice*>(ctx)->measurePx;
            };
            fallback.draw_text=[](void* ctx,float x,float y,vise_str_view_t,float scale,
                                  float,float,float,float,int32_t align){
                assert(x==960&&y>0&&scale>0&&align==VISE_TEXT_ALIGN_CENTER);
                ++static_cast<Notice*>(ctx)->legacy;
            };
            fallback.measure_text=[](void* ctx,vise_str_view_t,float,float* w,float* h){
                *w=640;*h=24;
                ++static_cast<Notice*>(ctx)->measureLegacy;
            };
            auto legacy=fallback;
            legacy.size=offsetof(vise_draw_api_v1,draw_text_px);
            FakeUI::render(display,fallback,1000);
            assert(!notice.rect&&!notice.px);
            auto recording=model;
            recording.page=menu::Page::Recording;
            display.setPanel(recording);
            FakeUI::render(display,fallback,1000);
            assert(!notice.rect&&!notice.px);
            display.setPanel(model);
            const auto now=CaptionDisplay::clockMs();
            for(unsigned i=0;i<4;++i)FakeUI::render(display,fallback,now+250*i);
            assert(notice.rect==4&&notice.px==4&&notice.measurePx==4&&!notice.legacy);
            FakeUI::render(display,legacy,now+751); // Panel Canvas is still in its retry interval.
            assert(notice.rect==5&&notice.px==4&&notice.legacy==1&&notice.measureLegacy==1);
            fallback.measure_text_px=nullptr;
            FakeUI::render(display,fallback,now+752);
            assert(notice.rect==6&&notice.px==4&&notice.legacy==2&&notice.measureLegacy==2);
            assert(display.ready()&&!display.interactive()&&FakeUI::canvasFailures(display)==3&&warnings==1);
            assert(!created&&!destroyed);
            assert(display.disconnect(&modern));
        }
        std::cout<<"PASS official Canvas, per-frame context, legacy fallback, backend switching and missing diagnostics\n";
    }
    {
        static unsigned warnings{};
        auto tracedHost=host;
        tracedHost.log=[](void*,vise_log_level_t level,vise_str_view_t message){
            assert(level==VISE_LOG_WARN);
            const std::string_view text(message.data,message.len);
            assert(text.find("dynamic Canvas")!=text.npos&&text.find("Display.ini")!=text.npos&&
                   text.find("NativeSubtitle")!=text.npos);
            ++warnings;
        };
        static bool unavailable=true;
        auto external=api;
        external.create=[](void*,uint32_t w,uint32_t h){
            if(unavailable)return 0u;
            canvasW=w;canvasH=h;return uint32_t(++created);
        };
        CaptionDisplay display;
        assert(display.connect(&tracedHost,external));
        menu::Model model;model.page=menu::Page::General;
        assert(!display.setPanel(model));
        unsigned notices{};
        vise_draw_api_v1 draw{};
        draw.size=offsetof(vise_draw_api_v1,draw_text_px);
        draw.viewport_width=1920;draw.viewport_height=1080;
        draw.ctx=&notices;
        draw.draw_rect=[](void*,float,float,float,float,float,float,float,float,float){};
        draw.draw_text=[](void* ctx,float,float,vise_str_view_t,float,float,float,float,float,int32_t){
            ++*static_cast<unsigned*>(ctx);
        };
        draw.measure_text=[](void*,vise_str_view_t,float,float* w,float* h){*w=640;*h=24;};
        const auto now=CaptionDisplay::clockMs();
        FakeUI::render(display,draw,now);
        FakeUI::render(display,draw,now+250);
        assert(warnings==0&&notices==0&&display.ready());
        for(uint64_t offset=500;offset<=2000;offset+=250)
            FakeUI::render(display,draw,now+offset);
        assert(warnings==1&&notices==7);
        unavailable=false;
        FakeUI::render(display,draw,now+2250);
        assert(display.interactive()&&warnings==1&&notices==7);
        unavailable=true;
        rejectDraw=1; // Simulate loss of the old texture before create starts failing again.
        for(uint64_t offset=2500;offset<=4500;offset+=250)
            FakeUI::render(display,draw,now+offset);
        assert(warnings==2&&display.disconnect(&tracedHost));
        uploads=draws=created=destroyed=0;
    }
    for(bool rolling:{false,true}){
        CaptionDisplay display;
        assert(display.connect(&host,api));
        display.anchors[3].mode(2);
        display.anchors[3].rolling=rolling;
        const auto now=CaptionDisplay::clockMs();
        vise_draw_api_v1 draw{};draw.viewport_width=1920;draw.viewport_height=1080;
        display.preview(3);
        const int beforePreview=draws;
        FakeUI::render(display,draw,now);
        assert(draws>beforePreview);
        display.preview(-1);
        display.publish({{1,now+1000,3,"Live lyric"}},now+1);
        const int beforeLive=draws;
        FakeUI::renderPending(display,draw,now+1);
        assert(draws==beforeLive&&!display.visible(1));
        FakeUI::render(display,draw,now+2);
        assert(draws>beforeLive&&display.visible(1));
        assert(display.disconnect(&host));
        uploads=draws=created=destroyed=0;
    }
    {
        caption::Layer layer;
        Anchor a{true,1,27,100,0};
        vise_draw_api_v1 hud{};hud.viewport_width=2560;hud.viewport_height=1440;
        Box box;
        for(int i=0;i<60;++i){
            auto text=(i/10)%2?L"调度中心：请附近警员前往支援。\n收到。":L"调度中心：请附近警员前往支援。";
            assert(layer.paint(api,hud,a,text,false,box));
            assert(box.x==std::round(box.x)&&box.y==std::round(box.y));
            assert(lastBox.w==canvasW&&lastBox.h==canvasH);
            assert(box.w==layer.width&&box.h==layer.height&&layer.pixels==36);
        }
        assert(created==1&&uploads==6&&destroyed==0);
        assert(layer.paint(api,hud,a,L"收到",false,box));
        for(int y=0;y<canvasH;y++)for(int x=0;x<canvasW;x++)
            if(x>=layer.width||y>=layer.height)assert(!uploaded[4*(y*canvasW+x)+3]);
        hud.viewport_width=3840;hud.viewport_height=2160;a.scale=200;
        assert(layer.paint(api,hud,a,L"中文",false,box)&&layer.pixels==108);
        assert(layer.paint(api,hud,a,std::wstring(160,L'字'),false,box));
        layer.clear(api);
        assert(created==destroyed);
        draws=0;
    }
    {
        caption::Layer layer;
        vise_draw_api_v1 hud{};hud.viewport_width=1920;hud.viewport_height=1080;
        Box b;
        for(int align=0;align<3;++align){
            Anchor a{true,98,90,100,align};
            std::vector<caption::Line> lines{{101,L"路人 A: 在吗？",5,0x71ddff},
                {102,L"路人 B: 你们准备去哪里？",5,0xffacde},{103,L"路人 C: 好。",5,0x94efb2}};
            assert(layer.paint(api,hud,a,lines,false,b));
            auto old=layer.seats;
            auto first=layer.rasters.front(),third=layer.rasters.back();
            lines.erase(lines.begin()+1);
            std::reverse(lines.begin(),lines.end());
            assert(layer.paint(api,hud,a,lines,false,b));
            assert(layer.rasters.front()==third&&layer.rasters.back()==first);
            assert(layer.seats[0].top==old[2].top&&layer.seats[0].left==old[2].left);
            assert(layer.seats[1].top==old[0].top&&layer.seats[1].left==old[0].left);
            lines.push_back({104,L"路人 D: 出发！"});
            assert(layer.paint(api,hud,a,lines,false,b));
            assert(layer.seats[2].top==old[1].top);
            for(int n=0;n<3;++n)lines.push_back({uint64_t(105+n),std::wstring(46,L'字')});
            assert(layer.paint(api,hud,a,lines,false,b));
            for(auto& u:layer.seats){
                assert(u.top>=0&&u.top+u.height<=1080&&u.left>=0&&u.left+u.width<=1920);
                for(auto& v:layer.seats)if(u.token!=v.token)
                    assert(u.top+u.height<=v.top||v.top+v.height<=u.top);
            }
        }
        layer.clear(api);draws=0;
        std::cout<<"PASS stable seats through departure, order changes, slot reuse and six NPCs\n";
    }
    {
        caption::Layer layer;
        vise_draw_api_v1 hud{};hud.viewport_width=1920;hud.viewport_height=1080;
        Anchor a;Box box;
        std::vector<Line> lines{{120,L"Speaker\nFirst line",7,0x71ddff,L"Next line"}};
        auto paint=[&](const std::vector<Box>* occupied=nullptr){
            const int previousDraws=draws;
            assert(layer.paint(api,hud,a,lines,false,box,occupied));
            assert(draws==previousDraws+(lines.front().next.empty()?1:2));
            assert(layer.cached==lines&&layer.seats.size()==lines.size());
            for(size_t i=0;i<lines.size();++i)assert(layer.seats[i].token==lines[i].token);
        };
        auto geometry=[](Box b){return std::array{b.x,b.y,b.w,b.h};};
        paint();
        const int warmCreates=created,warmUploads=uploads;
        const auto warmRaster=layer.rasters.front();
        const auto warmPixels=uploaded;
        for(int frame=0;frame<12;++frame){
            switch(frame%4){
            case 0: ++lines[0].token;break;
            case 1: ++lines[0].cue;break;
            case 2: ++lines[0].track;break;
            case 3: ++lines[0].station;break;
            }
            paint();
            assert(created==warmCreates&&uploads==warmUploads);
            assert(layer.rasters.front()==warmRaster&&uploaded==warmPixels);
        }
        const auto oldBox=box;
        ++a.x;++a.y;++lines[0].token;
        paint();assert(box.x>oldBox.x&&box.y>oldBox.y&&uploads==warmUploads&&created==warmCreates);
        const auto rest=box;
        std::vector<Box> occupied{rest};
        paint(&occupied);
        const int displaced=layer.shift;
        assert(displaced&&box.y!=rest.y);
        occupied.clear();
        ++lines[0].cue;
        paint(&occupied);assert(layer.shift==displaced);
        ++lines[0].token;
        paint(&occupied);assert(!layer.shift&&geometry(box)==geometry(rest)&&uploads==warmUploads);
        paint(&occupied);assert(!layer.shift&&created==warmCreates);

        auto repaint=[&](int expectedUploads=2){
            const int previousUploads=uploads;
            paint();assert(uploads==previousUploads+expectedUploads);
            const auto pixels=uploaded;
            caption::Layer fresh;
            // Match the existing texture capacity so the whole padded canvas is comparable.
            fresh.capacityW=layer.capacityW;fresh.capacityH=layer.capacityH;
            Box rebuilt;
            assert(fresh.paint(api,hud,a,lines,false,rebuilt));
            if(lines.front().next.empty())assert(uploaded==pixels);
            else assert(fresh.rasters.front()->data==layer.rasters.front()->data);
            assert(geometry(rebuilt)==geometry(box));
            fresh.clear(api);
        };
        lines[0].text+=L" extended";repaint();
        --lines[0].prefix;repaint();
        lines[0].rgb=0xffaa77;repaint();
        lines[0].next=L"Different upcoming line";repaint();
        const int opacityUploads=uploads;
        const auto unmodifiedRaster=layer.rasters.front();
        for(int value:{100,60,0}){
            lines[0].opacity=value;paint();
            assert(uploads==opacityUploads&&layer.rasters.front()==unmodifiedRaster);
            assert(std::abs(drawnAlpha[drawnAlpha.size()-2]-value/100.f)<.0001f);
            assert(std::abs(drawnAlpha.back()-.65f)<.0001f);
        }
        lines[0].opacity=75;
        lines[0].nextScale=95;repaint();
        const int nextUploads=uploads;
        lines[0].nextOpacity=40;paint();
        assert(uploads==nextUploads&&std::abs(drawnAlpha.back()-.4f)<.0001f);
        std::copy_n(L"Arial",6,a.type.family.begin());repaint();
        a.scale=140;repaint();
        a.widthBP=1600;repaint();
        a.align=VISE_TEXT_ALIGN_LEFT;repaint();
        const int fixedWrap=layer.wrap;
        const float fixedSize=layer.pixels;
        --hud.viewport_width;
        assert(a.textLimit(hud.viewport_width)==fixedWrap);
        repaint(0);
        --hud.viewport_height;repaint(0);assert(layer.pixels==fixedSize);
        layer.clear(api);

        a=Anchor{};
        lines={{201,L"First row"},{202,L"Second row"}};
        paint();
        const auto firstRaster=layer.rasters.front(),secondRaster=layer.rasters.back();
        const int top0=layer.seats[0].top,top1=layer.seats[1].top;
        const int multiCreates=created,multiUploads=uploads;
        ++lines[0].cue;++lines[1].station;
        paint();assert(created==multiCreates&&uploads==multiUploads);
        lines[0].token=203;lines[1].token=204;
        paint();assert(created==multiCreates&&uploads==multiUploads);
        assert(layer.seats[0].top==top0&&layer.seats[1].top==top1);
        std::swap(lines[0].token,lines[1].token);
        paint();assert(created==multiCreates&&uploads==multiUploads+1);
        assert(layer.seats[0].top==top1&&layer.seats[1].top==top0);
        assert(layer.rasters[0]==firstRaster&&layer.rasters[1]==secondRaster);
        paint();assert(uploads==multiUploads+1);
        layer.clear(api);
        std::cout<<"PASS caption pixel reuse, invalidation, seat locks and token-only overlap continuity\n";
    }
    {
        CaptionDisplay display;
        display.anchors[0].custom=true;
        assert(display.connect(&host,api));
        vise_draw_api_v1 draw{};
        draw.viewport_width=1920;draw.viewport_height=1080;
        const auto start=display.clockMs();
        auto close=[](float a,float b){assert(std::abs(a-b)<.0001f);};
        auto frame=[&](uint64_t when,int count){
            drawnAlpha.clear();
            FakeUI::render(display,draw,start+when);
            assert(drawnAlpha.size()==size_t(count));
        };
        auto row=[&](uint64_t token,uint64_t until,const char* text){
            CaptionDisplay::Row item{token,start+until,0,text};
            item.plain=text;
            return item;
        };
        display.anchors[0].opacity=60;
        display.publish({row(1,500,"First line")},start);
        frame(0,1);close(drawnAlpha.back(),.39f);assert(display.visible(1));
        const int warm=uploads;
        frame(35,1);close(drawnAlpha.back(),.495f);
        frame(70,1);close(drawnAlpha.back(),.6f);
        frame(400,1);close(drawnAlpha.back(),.6f);
        frame(450,1);close(drawnAlpha.back(),.3f);
        frame(499,1);close(drawnAlpha.back(),.006f);
        frame(500,0);assert(!display.visible(1)&&uploads==warm);

        display.anchors[0].opacity=100;
        display.publish({row(2,999,"Short line")},start+600);
        frame(600,1);close(drawnAlpha.back(),1);
        frame(998,1);close(drawnAlpha.back(),1);
        frame(999,0);
        display.publish({row(3,1500,"Clear me")},start+1000);
        frame(1100,1);close(drawnAlpha.back(),1);
        display.clear();
        frame(1101,0);assert(!display.visible(3));

        auto top=row(4,1700,"First unit"),bottom=row(5,2200,"Next unit");
        display.publish({top,bottom},start+1200);
        frame(1200,2);
        frame(1650,2);
        close(drawnAlpha[0],.5f);close(drawnAlpha[1],1);
        const float priorY=lastBox.y;
        frame(1700,1);close(lastBox.y,priorY);assert(!display.visible(4)&&display.visible(5));
        const int moveUploads=uploads;
        frame(1790,1);const float halfway=lastBox.y;assert(halfway<priorY);
        frame(1880,1);const float targetY=lastBox.y;assert(targetY<halfway);
        frame(1881,1);close(lastBox.y,targetY);assert(uploads==moveUploads);
        display.clear();frame(1882,0);

        top=row(6,2300,"First unit");bottom=row(7,2400,"Next unit");
        display.publish({top,bottom},start+1900);
        frame(2000,2);
        const float locked=lastBox.y;
        std::unordered_set<std::string> originals{top.plain};
        display.publish({bottom},start+2001,&originals);
        frame(2001,1);close(lastBox.y,locked);assert(!display.visible(6));
        frame(2181,1);close(lastBox.y,locked);
        display.anchors[0].mode(0);
        display.preview(-1);frame(2182,0);assert(!display.visible(7));
        display.clear();frame(2183,0);

        display.smoothMotion=false;
        display.anchors[0].mode(2);
        display.publish({row(8,2700,"Immediate")},start+2200);
        display.preview(-1);
        frame(2200,1);close(drawnAlpha.back(),1);
        frame(2699,1);close(drawnAlpha.back(),1);
        frame(2700,0);
        top=row(9,3200,"First unit");bottom=row(10,3600,"Next unit");
        display.publish({top,bottom},start+2800);
        frame(3100,1);
        const auto seatsY=lastBox.y;
        frame(3200,1);const auto bottomY=lastBox.y;assert(bottomY>seatsY);
        frame(3380,1);close(lastBox.y,bottomY);
        frame(3600,0);

        display.smoothMotion=true;
        auto replaced=row(11,4300,"Old broadcast");
        replaced.kind=2;display.anchors[2].custom=true;
        display.publish({replaced},start+3700);display.preview(-1);
        frame(3790,1);close(drawnAlpha.back(),1);
        auto replacement=row(12,4500,"New broadcast");
        replacement.kind=2;
        display.publish({replacement},start+3800);
        frame(3800,1);close(drawnAlpha.back(),.65f);
        assert(!display.visible(11)&&display.visible(12));
        frame(4500,0);
        display.publish({row(13,5000,"Late first frame")},start+4510);
        frame(4998,1);close(drawnAlpha.back(),.65f);
        frame(4999,1);close(drawnAlpha.back(),.01f);
        frame(5000,0);
        assert(display.disconnect(&host));
        std::cout<<"PASS HUD timing, independent row alpha, natural seat motion, immediate clear and motion off\n";
    }
    testOverheadPublication(host,api);
    testHudProfiling(host,api);
    testSupersampleCaches(host,api);
    testPendingRaster(api);
    testRasterRetry();
    testAsyncRaster(host,api);
    testBarSnapshot(host,api);
    {
        NativeDialogue::Ticket t;
        cue::Choice generic;generic.text="~HC_0x142600a0~警务语音:~s~ 收到。";
        auto copy=generic;t.applyRoute(copy);
        assert(CaptionDisplay::readable(copy)=="警务语音: 收到。");
        t.scannerRoute=true;t.applyRoute(copy);
        assert(CaptionDisplay::readable(copy)=="警用无线电: 收到。");
        copy.text="~HC_0x96085f9c~调度中心:~s~ 收到。";
        t.applyRoute(copy);
        assert(CaptionDisplay::readable(copy)=="调度中心: 收到。");
        assert(CaptionDisplay::format(copy,100).rgb==0xffd16a);
    }
    {
        std::vector<Box> placed;
        for(int h:{60,270,60,60}){
            Box b{300,540.f-h/2,900,float(h)};
            int shift=avoidOverlap(b,1080,placed,0);
            assert(avoidOverlap(b,1080,{},shift)==shift);
            b.y+=shift;
            assert(b.y>=0&&b.y+b.h<=1080);
            for(auto old:placed)assert(old.y+old.h<=b.y||b.y+b.h<=old.y);
            placed.push_back(b);
        }
    }
    layout_test::Panel r;
    fs::create_directories(dir/L"fonts");
    const wchar_t* fontFiles[]={L"NotoSansSC-Regular.otf",
        L"Custom1.ttf",L"Custom2.ttf",L"Custom3.ttf",L"Custom4.ttf",
        L"Custom5.ttf",L"Custom6.ttf",L"Custom7.ttf",L"Custom8.ttf"};
    for(auto name:fontFiles)if(fs::is_regular_file(resources/name))
        fs::copy_file(resources/name,dir/L"fonts"/name);
    std::ofstream(dir/L"song-titles.tsv",std::ios::binary)<<"00000065\t歌曲一\n000000ca\tTrack B\n";
    testSongTitleCache(dir);
    auto& d=r.configure(root);
    testDirectWrite(d.fonts,root);
    const auto importedFonts=root/L"dwrite-custom";
    for(int mode:{0,1}){
        Fonts bundledWithImports;
        bundledWithImports.load(importedFonts);
        CaptionDisplay display;
        assert(display.connect(&host,api));
        auto& anchor=display.anchors[1];
        anchor.mode(mode);
        anchor.overhead=1;
        anchor.language=caption::Original;
        bundledWithImports.select(anchor.type,1);
        assert(anchor.type.slot==1);
        const auto now=CaptionDisplay::clockMs();
        cue::Choice cue;cue.kind=1;cue.token=1;cue.text="~HC_0x142600a0~路人:~s~ 收到。";cue.plain="收到。";
        assert(caption::dialogueLines(cue,caption::Original,true).first==cue.text);
        assert(display.formatCurrent(cue,now+1000).text=="路人: 收到。");
        const auto head=display.formatOverhead(cue,now+1000,{});
        assert(head.text=="收到。");
        auto unlabelled=cue;
        unlabelled.text="同语种保留的原始文本";
        assert(display.formatOverhead(unlabelled,now+1000,{}).text==unlabelled.text);
        display.publish({},now,nullptr,false,{{head,{1,1,now,0,7,.5f,.5f,500,true}}});
        drawFrame();
        assert(display.headVisible(1));
        const auto* layer=FakeUI::overheadLayer(display,uint32_t(created));
        assert(layer&&layer->rendered.slot==0&&layer->rendered.resources==anchor.type.resources);
        assert(layer->rendered.privateFonts()&&layer->rendered.privateFonts()->faces[0].collection);
        assert(std::wstring_view(layer->rendered.family.data())==L"Noto Sans SC");
        assert(display.disconnect(&host));
    }
    testIndependentStyles(api,d.fonts);
    for(auto name:{L"Custom1.ttf",L"Custom8.ttf",L"NotoSansSC-Regular.otf"})fs::remove(importedFonts/name);
    assert(fs::remove(importedFonts));
    {
        auto ini=dir/L"language.ini";
        assert(DisplayConfig::writeConfig(ini,L"[Display]\r\nPoliceBilingual=1\r\nNPCBilingual=0\r\n"
                                              "RadioBilingual=1\r\nMusicLanguage=1\r\nMusicBilingual=1\r\n"
                                              "MusicTitle=2\r\nMusicNotes=3\r\n"));
        CaptionDisplay loaded;
        loaded.configure(ini);
        assert(loaded.anchors[0].language==caption::Dual&&loaded.anchors[1].language==caption::Chinese&&
               loaded.anchors[2].language==caption::Dual&&loaded.anchors[3].language==caption::Original);
        assert(loaded.showTitle==2&&loaded.showNotes==3);
        for(const auto& anchor:loaded.anchors)
            assert((anchor.originalStyle==Anchor::SubStyle{85,85,600,0,2.f}));
        assert((loaded.anchors[3].titleStyle==Anchor::SubStyle{84,100,600,7,2.f}));
        loaded.anchors[0].language=caption::Original;
        loaded.anchors[1].language=caption::Dual;
        loaded.anchors[2].language=caption::Chinese;
        assert(loaded.save());
        assert(GetPrivateProfileIntW(L"Display",L"PoliceOrigScale",0,ini.c_str())==85);
        assert(GetPrivateProfileIntW(L"Display",L"MusicTitleScale",0,ini.c_str())==84);
        for(int i=0;i<4;i++)loaded.anchors[i].originalStyle={90+i,65-i,400+i*100,i,(23+i)/10.f};
        loaded.anchors[3].titleStyle={115,72,800,6,3.9f};
        const auto saved=loaded.anchors;
        assert(loaded.save());
        loaded.configure(ini);
        assert(loaded.anchors==saved&&loaded.showTitle==2&&loaded.showNotes==3);
        for(const auto* key:{L"PoliceBilingual",L"RadioBilingual",L"MusicBilingual"})
            assert(GetPrivateProfileIntW(L"Display",key,99,ini.c_str())==0);
        assert(GetPrivateProfileIntW(L"Display",L"NPCBilingual",99,ini.c_str())==1);
        assert(DisplayConfig::writeConfig(ini,L"[Display]\r\nPoliceOrigScale=-1\r\nPoliceOrigOpacity=1000\r\n"
            L"PoliceOrigWeight=749\r\nPoliceOrigInk=-1\r\nPoliceOrigOutlineTenths=66\r\n"
            L"MusicTitleScale=999999999999999999999\r\nMusicTitleOpacity=-1\r\nMusicTitleWeight=999\r\n"
            L"MusicTitleInk=999\r\nMusicTitleOutlineTenths=-1\r\nNPCOrigScale=bad\r\n"));
        loaded.configure(ini);
        assert((loaded.anchors[0].originalStyle==Anchor::SubStyle{50,100,700,0,6.f}));
        assert((loaded.anchors[1].originalStyle==Anchor::SubStyle{85,85,600,0,2.f}));
        assert((loaded.anchors[3].titleStyle==Anchor::SubStyle{200,0,800,int(palette.size())-1,0.f}));
        assert(fs::remove(ini));
        std::cout<<"PASS independent language and style settings, legacy defaults, round trip and clamping\n";
    }
    {
        auto ini=dir/L"roundtrip.ini";
        assert(DisplayConfig::writeConfig(ini,L"[Display]\r\nPolice=Notification\r\nNPCFont=12\r\nNPCScale=201\r\nRadioMaxWidthPct=65\r\nRadioOutline=3\r\nMusicOutline=60\r\nMusicOutlineTenths=17\r\nMusicTitle=0\r\n"));
        CaptionDisplay saved;
        saved.configure(ini);
        assert(saved.anchors[0].notification&&!saved.anchors[0].custom&&!saved.showTitle&&saved.showNotes);
        assert(saved.anchors[1].scale==200);
        assert(saved.anchors[1].type.slot==(saved.fonts.faces[8].label.empty()?0:8));
        assert(saved.anchors[2].widthBP==6500&&saved.anchors[2].type.outline==3.f);
        assert(saved.anchors[3].type.outline==1.7f);
        saved.labels[0]=saved.categories[2]=false;
        assert(saved.save());
        auto bytes=[&]{
            std::ifstream stream(ini,std::ios::binary);
            assert(stream);
            return std::string(std::istreambuf_iterator<char>{stream},std::istreambuf_iterator<char>{});
        };
        const auto previous=bytes();
        assert(previous.starts_with("[Display]\r\nPolice=NativeNotification\r\n"));
        assert(previous.find("RadioWidthBP=6500\r\n")!=std::string::npos);
        assert(previous.find("MusicOutline=17\r\nMusicOutlineTenths=17\r\n")!=std::string::npos);
        assert(previous.find("FontSlots=custom9\r\nMusicTitle=0\r\nMusicNotes=1\r\nSmoothMotion=1\r\n"
                             "Supersample=1\r\nShowSpeaker=1\r\n\r\n[Lyrics3D]\r\n")!=std::string::npos);
        assert(SetFileAttributesW(ini.c_str(),FILE_ATTRIBUTE_READONLY));
        saved.showTitle=true;saved.showNotes=false;
        auto noTemps=[&]{
            const auto prefix=ini.filename().wstring()+L".";
            for(const auto& entry:fs::directory_iterator(dir))
                assert(!entry.path().filename().wstring().starts_with(prefix));
        };
        assert(!saved.save()&&bytes()==previous&&saved.showTitle&&!saved.showNotes);
        noTemps();
        assert(SetFileAttributesW(ini.c_str(),FILE_ATTRIBUTE_NORMAL));
        auto lockedTarget=CreateFileW(ini.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        assert(lockedTarget!=INVALID_HANDLE_VALUE);
        assert(!saved.save()&&bytes()==previous&&saved.showTitle&&!saved.showNotes);
        assert(CloseHandle(lockedTarget));
        noTemps();
        CaptionDisplay reopened;
        reopened.configure(ini);
        assert(reopened.anchors==saved.anchors&&!reopened.showTitle&&reopened.showNotes);
        assert(reopened.labels==saved.labels&&reopened.categories==saved.categories);
        const auto leftover=ini.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
        std::ofstream(leftover,std::ios::binary)<<"leftover";
        assert(saved.save()&&bytes().find("MusicTitle=1\r\nMusicNotes=0\r\nSmoothMotion=1\r\n"
                                         "Supersample=1\r\nShowSpeaker=1\r\n\r\n[Lyrics3D]\r\n")!=std::string::npos);
        auto lockedTemp=CreateFileW(leftover.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);
        assert(lockedTemp!=INVALID_HANDLE_VALUE);
        for(int i=0;i<16;++i){
            saved.showTitle=i%2!=0;
            assert(saved.save());
            assert(bytes().find(saved.showTitle?"MusicTitle=1\r\n":"MusicTitle=0\r\n")!=std::string::npos);
        }
        assert(CloseHandle(lockedTemp));
        {
            std::ifstream residue(leftover,std::ios::binary);
            assert(std::string(std::istreambuf_iterator<char>{residue},std::istreambuf_iterator<char>{})=="leftover");
        }
        assert(fs::remove(leftover));
        noTemps();
        reopened.configure(ini);assert(reopened.showTitle&&!reopened.showNotes);
        assert(fs::remove(ini));
        std::cout<<"PASS Display.ini round trip, locked target, stale and locked temp, and rapid saves\n";
    }
    {
        auto legacy=dir/L"old.ini";
        assert(CaptionDisplay::writeConfig(legacy,L"[Display]\r\nPolice=Custom\r\nNPCMaxWidthPct=19\r\nRadioMaxWidthPct=101\r\nMusicMaxWidthPct=0\r\n"));
        CaptionDisplay old;old.configure(legacy);
        assert(old.anchors[0].custom);
        for(auto& a:old.anchors)assert(!a.widthBP&&a.textLimit(320)==256&&a.textLimit(1920)==1018);
        fs::remove(legacy);
    }
    {
        caption::Layer layer;
        Anchor a=d.anchors[0];a.mode(2);a.widthBP=2000;a.type.outline=6;a.backdrop=100;
        Box b,bg;
        vise_draw_api_v1 hud{};hud.ctx=&bg;
        hud.draw_rect=[](void* ctx,float x,float y,float w,float h,float,float,float,float alpha,float){
            assert(alpha==1);*static_cast<Box*>(ctx)={x,y,w,h};
        };
        std::wstring sentence=L"调度中心: 转向海岸，注意行人！ Please keep moving. \U00020000"+std::wstring(100,L'W');
        for(auto [vw,vh]:{std::pair{320,200},{320,2160},{1280,720},{1920,1080},{3840,2160}}){
            hud.viewport_width=float(vw);hud.viewport_height=float(vh);
            for(int align=0;align<=2;++align){
                a.align=align;a.x=align==0?1:align==1?50:99;a.scale=200;
                assert(layer.paint(api,hud,a,sentence,false,b));
                assert(layer.cached[0].text==sentence&&layer.wrap==vw/5-20);
                assert(b.x>=0&&b.x+b.w<=vw&&b.y>=0&&b.y+b.h<=vh);
                assert(bg.x>=0&&bg.x+bg.w<=vw&&bg.w<=vw/5&&bg.h>=b.h&&bg.h<=b.h+6);
                int x=int(std::round(vw*a.x/100.f));
                assert(b.x==x-int(b.w)*align/2);
                auto first=layer.rasters.front();
                assert(layer.paint(api,hud,a,sentence,false,b)&&layer.rasters.front()==first);
            }
        }
        a.widthBP=10000;
        assert(layer.paint(api,hud,a,sentence,false,b)&&layer.wrap==3820&&b.w>1024&&b.w<=3840&&!layer.tiles.empty());
        a.scale=50;a.widthBP=2000;
        assert(layer.paint(api,hud,a,L"短句",false,b));
        auto shortBox=b;
        a.widthBP=0;
        assert(layer.paint(api,hud,a,L"短句",false,b)&&b.h==shortBox.h&&b.w==shortBox.w);
        hud.viewport_width=320;hud.viewport_height=200;a.widthBP=2000;
        auto longLine=std::wstring(300,L'字')+L"尾";
        assert(layer.paint(api,hud,a,longLine,false,b)&&b.h<=200&&layer.rasterSize<12);
        auto pixels=uploaded;longLine.back()=L'终';
        assert(layer.paint(api,hud,a,longLine,false,b)&&pixels!=uploaded);
        std::vector<Line> group;
        for(int i=1;i<=6;++i)group.push_back({uint64_t(i),std::wstring(80,L'字')});
        assert(layer.paint(api,hud,a,group,false,b)&&layer.seats.size()==6&&b.h<=200&&bg.w<=64);
        for(auto& line:group)line.text=std::wstring(960,L'W');
        assert(layer.paint(api,hud,a,group,false,b)&&layer.cached==group&&layer.seats.size()==6&&b.h<=200);
        layer.clear(api);draws=0;
        std::cout<<"PASS automatic and explicit widths, anchors, resize, long words, UTF-16, outline, background and narrow six-row fit\n";
    }
    {
        std::vector<uint8_t> prior,pixels;
        for(int slot=0;slot<9;++slot){
            if(slot>=1&&!fs::is_regular_file(resources/fontFiles[slot]))continue;
            TypefaceBinding style{Typeface{}};d.fonts.select(style,slot);
            assert(style.slot==slot);
            Bitmap bitmap;int w,h;
            assert(bitmap.renderGdi(L"路人：欢迎来到海边！",32,940,1,w,h,pixels,0,0xffffff,style));
            if(!d.fonts.faces[slot].file.empty()){
                wchar_t actual[LF_FACESIZE]{};
                assert(BitmapTest::face(bitmap,32,actual));
                assert(!_wcsicmp(actual,style.family.data()));
            }
            if(slot&&!d.fonts.faces[slot].file.empty()&&!d.fonts.faces[slot-1].file.empty())assert(pixels!=prior);
            prior=pixels;
            if(slot>=1)continue;
            int prev=0;
            for(int weight:{400,500,600,700,800}){
                style.weight=weight;
                assert(Bitmap{}.render(L"街边的对话",32,940,1,w,h,pixels,0,0xffffff,style));
                int ink=0;
                for(size_t j=0;j<pixels.size();j+=4)ink+=pixels[j]*pixels[j+3]/255;
                assert(ink>prev);prev=ink;
            }
        }
        TypefaceBinding style{Typeface{.weight=400,.ink=2,.outline=0.f}};
        int w,h;
        assert(Bitmap{}.render(L"路人：你好",32,940,1,w,h,pixels,3,0x00ffff,style));
        bool cyan=false,gold=false;
        for(size_t i=0;i<pixels.size();i+=4)if(pixels[i+3]>200){
            cyan|=pixels[i]==0&&pixels[i+1]==255&&pixels[i+2]==255;
            gold|=pixels[i]==255&&pixels[i+1]==212&&pixels[i+2]==105;
        }
        assert(cyan&&gold);
        d.fonts.select(style,0);
        wcscpy_s(style.family.data(),style.family.size(),L"LC missing Chinese face");
        Bitmap fallback;
        assert(fallback.renderGdi(L"路人：你好",32,940,1,w,h,pixels,0,0xffffff,style));
        wchar_t actual[LF_FACESIZE]{};
        assert(BitmapTest::face(fallback,32,actual)&&
               !_wcsicmp(actual,d.fonts.faces[0].name.c_str()));
        std::cout<<"PASS bundled Noto font, private face selection, separate body and label colors\n";
    }
    assert(!d.fonts.faces[0].file.empty()&&d.fonts.faces[0].file.filename()==L"NotoSansSC-Regular.otf");
    std::cout<<"PASS private Noto Sans SC font registration in isolated fixture\n";
    {
        using Status=CanvasApi::Status;
        static CanvasApi supplied;
        static unsigned probes,registrations,notices;
        static Status probeStatus;
        supplied=api;
        auto probe=[](CanvasApi& result){
            ++probes;
            if(probeStatus==Status::Available)result=supplied;
            return probeStatus;
        };
        auto unsupported=host;
        unsupported.size=offsetof(vise_host_api_v1,unregister_hud);
        CaptionDisplay shortHost;
        assert(!FakeUI::connectAt(shortHost,unsupported,1000,probe)&&FakeUI::missing(shortHost)&&!probes);
        assert(!FakeUI::connectAt(shortHost,unsupported,9000,probe)&&!probes);

        CanvasApi blank{};
        assert(CanvasApi::probe(nullptr,blank)==Status::Pending);
        assert(CanvasApi::probe(GetModuleHandleW(nullptr),blank)==Status::Missing);
        auto oldBridge=[](void* out,uint32_t size){
            assert(size==sizeof(CanvasApi));
            auto& result=*static_cast<CanvasApi*>(out);
            result=supplied;
            result.size=offsetof(CanvasApi,destroy);
            return 1;
        };
        assert(CanvasApi::probeExport(oldBridge,blank)==Status::Missing);
        assert(CanvasApi::probeExport([](void*,uint32_t){return 0;},blank)==Status::Pending);
        CaptionDisplay unsupportedCanvas;
        probeStatus=Status::Missing;
        assert(!FakeUI::connectAt(unsupportedCanvas,host,1000,probe)&&FakeUI::missing(unsupportedCanvas));
        assert(!FakeUI::connectAt(unsupportedCanvas,host,9000,probe)&&probes==1&&!hudCallback);

        auto disabledHost=host;
        disabledHost.log=[](void*,vise_log_level_t level,vise_str_view_t text){
            assert(level==VISE_LOG_WARN&&std::string_view(text.data,text.len).find("overlay_draw")!=std::string_view::npos);
            ++notices;
        };
        disabledHost.query_capability=[](void*,vise_str_view_t name,int32_t* out){
            assert(std::string_view(name.data,name.len)=="overlay_draw");
            *out=0;return VISE_OK;
        };
        CaptionDisplay disabled;
        assert(!FakeUI::connectAt(disabled,disabledHost,1000,probe)&&FakeUI::disabled(disabled));
        assert(!FakeUI::connectAt(disabled,disabledHost,9000,probe)&&notices==1&&probes==1&&!hudCallback);

        CaptionDisplay pending;
        auto reconnecting=host;
        reconnecting.register_hud=[](void*,vise_hud_fn fn,void* user,vise_handle_t* out){
            if(++registrations==1){
                vise_draw_api_v1 frame{};
                frame.size=sizeof frame;frame.viewport_width=1920;frame.viewport_height=1080;
                fn(user,&frame);
                return VISE_ERR_UNAVAILABLE;
            }
            hudCallback=fn;hudUser=user;*out={42,1};return VISE_OK;
        };
        probeStatus=Status::Pending;
        assert(!FakeUI::connectAt(pending,reconnecting,1000,probe)&&probes==2&&!registrations);
        probeStatus=Status::Available;
        assert(!FakeUI::connectAt(pending,reconnecting,2999,probe)&&probes==2&&!registrations);
        assert(!FakeUI::connectAt(pending,reconnecting,3000,probe)&&probes==3&&registrations==1&&!pending.ready());
        assert(!FakeUI::connectAt(pending,reconnecting,4999,probe)&&probes==3&&registrations==1);
        assert(FakeUI::connectAt(pending,reconnecting,5000,probe)&&probes==4&&registrations==2);
        assert(FakeUI::connectAt(pending,reconnecting,9000,probe)&&registrations==2&&!pending.ready());
        auto verifyFrame=[&](uint32_t size){
            vise_draw_api_v1 frame{};
            frame.size=size;frame.viewport_width=1920;frame.viewport_height=1080;
            hudCallback(hudUser,&frame);
        };
        verifyFrame(sizeof(vise_draw_api_v1));assert(pending.ready());
        verifyFrame(offsetof(vise_draw_api_v1,measure_text));assert(!pending.ready());
        verifyFrame(sizeof(vise_draw_api_v1));assert(pending.ready()&&!pending.interactive());
        assert(pending.disconnect(&reconnecting)&&!hudCallback);
        std::cout<<"PASS delayed HUD registration, rate limits, capability states and short draw table recovery\n";
    }
    assert(d.connect(&host,api)&&!d.ready()&&!d.interactive());
    assert(d.connect(&host,api)); // already registered, no duplicate subscription
    for(int i=0;i<120;++i)drawFrame();
    assert(d.ready()&&!draws);
    reenterDraw=true;
    {
        assert(d.showTitle&&d.showNotes&&d.titleTableLoaded()&&d.titleCount()==2&&d.titles.names.at(101)==L"歌曲一");
        cue::Choice song{};song.kind=3;song.track=101;song.text="♪ lyric ♪";
        d.anchors[3].custom=true;
        assert(d.songText(song)=="歌曲一\n♪ lyric ♪");
        auto titledSong=song;
        auto titled=d.formatCurrent(titledSong,5600);
        assert(titled.text=="歌曲一\n♪ lyric ♪"&&titled.prefix==std::string("歌曲一").size()&&
               titled.rgb==0x82f1e7);
        titledSong.original="one";titledSong.next="下一句";titledSong.nextOriginal="two";
        d.anchors[3].rolling=true;d.anchors[3].language=caption::Dual;
        auto pair=d.formatCurrent(titledSong,5600);
        assert(pair.text=="歌曲一\none\n♪ lyric ♪"&&pair.next=="two\n♪ 下一句 ♪");
        auto wide=caption::toLine(pair);
        assert(wide&&wide->firstOriginal&&wide->nextFirstOriginal&&wide->text.substr(wide->originalAt)==L"♪ lyric ♪"&&
               wide->next.substr(wide->nextOriginalAt)==L"♪ 下一句 ♪");
        d.showNotes=false;
        pair=d.formatCurrent(titledSong,5600);
        assert(pair.text=="歌曲一\none\nlyric"&&pair.next=="two\n下一句");
        d.showNotes=true;titledSong.next="♪ 下一句 ♪";
        assert(d.formatCurrent(titledSong,5600).next=="two\n♪ 下一句 ♪");
        d.anchors[3].language=caption::Original;
        titledSong.nextOriginal.clear();
        pair=d.formatCurrent(titledSong,5600);
        assert(pair.text=="歌曲一\none"&&pair.next=="♪ 下一句 ♪");
        titledSong.original.clear();
        auto missing=d.formatCurrent(titledSong,5600);
        assert(missing.text=="歌曲一\n♪ lyric ♪"&&caption::toLine(missing));
        d.anchors[3].rolling=false;d.anchors[3].language=caption::Chinese;
        d.anchors[3].custom=false;d.anchors[3].notification=true;
        assert(d.songText(song)=="歌曲一: ♪ lyric ♪");
        d.anchors[3].notification=false;
        assert(d.songText(song)=="歌曲一: ♪ lyric ♪");
        d.showTitle=false;assert(d.songText(song)==song.text);
        d.showTitle=true; song.track=303;
        assert(d.songText(song)==song.text);
        song.track=101;
        d.anchors[3].notification=true;
        assert(d.songText(song)=="歌曲一: ♪ lyric ♪");
        assert(d.songText(song)=="歌曲一: ♪ lyric ♪");
    }
    {
        LyricGroup group;
        auto recording=api;
        struct FramePart {uint32_t id;float x,y,w,alpha;};
        static std::vector<FramePart> seen;
        recording.draw=[](void*,uint32_t id,float x,float y,float w,float,float,float,float,float a){
            seen.push_back({id,x,y,w,a});return 1;
        };
        Anchor style;style.custom=style.rolling=true;style.opacity=92;style.nextOpacity=45;
        vise_draw_api_v1 draw{};draw.viewport_width=1920;draw.viewport_height=1080;
        Box box;std::vector<Box> other;
        Line line{50,L"歌名\n第一句\nOne",2,0x82f1e7};
        line.music=true;
        line.next=L"第二句\nTwo";line.track=100;line.station=1;line.cue=2;
        auto frame=[&](uint64_t when){
            seen.clear();assert(group.paint(recording,draw,style,line,false,box,&other,when));
        };
        frame(1000);assert(seen.size()==3);
        auto title=seen[0],first=seen[1],from=seen[2];
        assert(std::abs(from.alpha-style.opacity*style.nextOpacity*.0001f)<.0001f);
        auto previousUpcoming=group.upcoming.rasters.front();
        line.text=L"歌名\n第二句\nTwo";line.next=L"第三句\nThree";++line.token;++line.cue;
        frame(1100);assert(group.started==1100&&seen.size()==3);
        assert(group.current.pixels>group.upcoming.pixels&&group.current.rasters.front()!=previousUpcoming);
        assert(seen[0].id==title.id&&seen[0].y==title.y&&seen[1].id==first.id&&seen[2].y==from.y);
        auto count=uploads;
        frame(1270);assert(seen.size()==4&&seen[2].y<from.y&&seen[2].y>first.y);
        assert(seen[1].alpha<first.alpha&&seen[2].alpha>from.alpha&&seen[2].alpha<first.alpha);
        frame(1440);assert(!group.started&&seen.size()==3&&seen[1].y==first.y&&uploads==count);
        line.text=L"歌名\n第三句\nThree";line.next=L"结尾";++line.track;++line.token;++line.cue;
        frame(1500);assert(!group.started&&seen.size()==3);
        line.text=L"歌名\n结尾";line.next=L"最后";++line.token;++line.cue;
        frame(1510);assert(group.started==1510);
        line.text=L"歌名\n最后";line.next.clear();++line.station;++line.token;++line.cue;
        frame(1550);assert(!group.started&&seen.size()==2);
        group.clear(recording);seen.clear();
        std::cout<<"PASS rolling lyric handoff, fixed title, fading and no per-frame upload\n";

        caption::Layer compact;
        draw.viewport_width=320;
        style.widthBP=1500;style.scale=200;style.nextScale=100;
        Line narrow{1,L".",0,0xffffff,L"WW"};
        narrow.nextScale=style.nextScale;
        assert(compact.paint(api,draw,style,{narrow},false,box));
        const float nextFit=compact.rasterSize;
        compact.clear(api);
        std::swap(narrow.text,narrow.next);
        assert(compact.paint(api,draw,style,{narrow},false,box));
        assert(nextFit<54&&nextFit==compact.rasterSize);
        compact.clear(api);

        narrow={1,L"T\n.",1,0xffffff,L"WW"};
        narrow.nextScale=100;
        auto paintNarrow=[&](uint64_t when){
            return group.paint(api,draw,style,narrow,false,box,nullptr,when);
        };
        assert(!paintNarrow(1600)&&group.compactLayout);
        assert(compact.paint(api,draw,style,{narrow},false,box));
        int warmCreates=created,warmUploads=uploads;
        for(uint64_t when=1601;when<1661;++when){
            assert(!paintNarrow(when));
            assert(compact.paint(api,draw,style,{narrow},false,box));
        }
        assert(created==warmCreates&&uploads==warmUploads);
        auto verifyInvalidation=[&]{
            const int before=created;
            assert(!paintNarrow(1670)&&group.compactLayout&&created>before);
        };
        narrow.next+=L'W';verifyInvalidation();
        --style.nextScale;verifyInvalidation();
        ++style.type.weight;verifyInvalidation();
        group.invalidateFont();verifyInvalidation();
        ++draw.viewport_width;verifyInvalidation();
        draw.viewport_width=1920;
        rejectUpload=1;
        assert(!paintNarrow(1710)&&!group.compactLayout&&!rejectUpload);
        assert(paintNarrow(1720));
        warmCreates=created;warmUploads=uploads;
        assert(paintNarrow(1730)&&created==warmCreates&&uploads==warmUploads);
        rejectDraw=1;
        assert(!paintNarrow(1740)&&!group.compactLayout&&!rejectDraw);
        assert(paintNarrow(1750));
        group.clear(api);
        compact.clear(api);
        std::cout<<"PASS equal lyric width fitting, stable narrow fallback, invalidation and device retry\n";
    }
    // Resume the simulated host heartbeat after the standalone lyric tests.
    drawFrame();
    auto togglePanel=[&](){r.controls(true,true);r.controls(true,false);};
    r.selected=0;
    togglePanel();
    auto model=r.panelModel("ready");
    assert(!model.testing&&model.page==menu::Page::Levels);
    assert(d.setPanel(model)&&!d.interactive());int count=uploads;
    drawFrame();drawFrame();assert(uploads==count+1&&lastBox.h<1080);
    assert(d.interactive());
    d.setPanel({});assert(!d.interactive());
    assert(d.setPanel(model)&&!d.interactive());
    rejectDraw=1;drawFrame();assert(!d.interactive()&&d.ready());
    Sleep(270);assert(!d.interactive());
    drawFrame();assert(d.interactive());
    hudCallback(hudUser,nullptr);assert(!d.interactive());
    drawFrame();assert(d.interactive());
    ++model.threshold[0];assert(d.setPanel(model));
    rejectUpload=1;drawFrame();assert(!d.interactive());
    Sleep(270);drawFrame();assert(d.interactive());
    {
        auto changed=model;
        changed.page=menu::Page::Tools;
        assert(d.setPanel(changed)&&d.pendingPage()&&!d.interactive());
        Sleep(170);
        assert(d.setPanel(changed)&&!d.pendingPage()&&!d.interactive());
        drawFrame();assert(d.interactive()&&!d.pendingPage());
        assert(d.setPanel(model)&&d.pendingPage());
        rejectDraw=1;drawFrame();
        assert(!d.pendingPage()&&!d.interactive());
        Sleep(270);drawFrame();assert(d.interactive());
    }
    std::cout<<"PASS panel capture waits for successful drawing and recovers after failure\n";
    using enum menu::Action;
    auto refresh=[&]{
        assert(d.setPanel(r.panelModel("ready")));drawFrame();return d.geometry(r.mouse.pos);
    };
    {
        auto f=refresh();
        auto move=std::find_if(f.controls.begin(),f.controls.end(),[](auto& h){return h.action==Move;});
        assert(move!=f.controls.end());
        auto game=HWND(1);
        auto& route=r.mouse.route;
        auto& pos=r.mouse.pos;
        auto original=pos;
        auto now=GetTickCount64();
        route.window=game;route.nextCheck=now+10000;
        route.motion.start(game,HWND(2),now);
        route.lastSample=now;route.suppressRaw=true;
        auto tick=[&]{
            bool down=route.sample(game,pos,{960,540},1920,1080,true,true);
            r.pointer(f,pos.x*f.vw,pos.y*f.vh,down);
        };
        RAWINPUT raw{};raw.header.dwType=RIM_TYPEMOUSE;
        raw.data.mouse.lLastX=LONG(move->area.x+move->area.w/2)-960;
        raw.data.mouse.lLastY=LONG(move->area.y+move->area.h/2)-540;
        assert(route.routeRaw(HWND(2),game,now,raw));
        MSLLHOOKSTRUCT packet{};
        assert(route.motion.acceptLow(game,now,WM_LBUTTONDOWN,packet));
        tick();assert(r.mouse.drag.action==Move&&!route.motion.interceptLow(WM_MOUSEMOVE));
        raw.data.mouse.lLastX=100;raw.data.mouse.lLastY=50;
        assert(route.routeRaw(HWND(2),game,GetTickCount64(),raw));
        tick();assert(pos.dx>original.dx&&pos.dy>original.dy);
        route.motion.acceptLow(game,GetTickCount64(),WM_LBUTTONUP,packet);
        tick();assert(!r.mouse.pressed&&r.mouse.drag.action==None);
        route.stop();pos=original;
        const auto right=std::find_if(f.controls.begin(),f.controls.end(),[&](const auto& hit){
            return hit.action==Move&&hit.area.x>f.panel.x+f.panel.w/2;
        });
        assert(right!=f.controls.end());
        const float x=right->area.x+right->area.w/2,y=right->area.y+right->area.h/2;
        r.pointer(f,x,y,true);
        assert(std::abs(pos.dx-original.dx)<.0001f&&std::abs(pos.dy-original.dy)<.0001f);
        r.pointer(f,x+20,y+10,true);
        assert(std::abs(pos.dx-original.dx-20/f.vw)<.0001f&&std::abs(pos.dy-original.dy-10/f.vh)<.0001f);
        r.pointer(f,x+20,y+10,false);
        pos=original;
        std::cout<<"PASS center-locked title drag through actual HUD hit testing\n";
    }
    for(bool testing:{true,false}){
        r.testMode=testing;
        auto f=refresh();
        int count=0;
        for(const auto& hit:f.controls){
            if(hit.action!=Select&&hit.action!=General&&hit.action!=Diagnostics)continue;
            const auto b=hit.area;
            assert(b.x>=f.panel.x&&b.x+b.w<f.panel.x+f.panel.w*126/menu::panelWidth);
            assert(f.hit(b.x+b.w/2,b.y+b.h/2,0).action==hit.action);
            ++count;
        }
        assert(count==(testing?6:5));
    }
    auto press=[&](menu::Action action,int index=0,float fraction=.5f,bool hold=false){
        auto frame=hold?refresh():revealPanelControl(r,refresh,action,index);
        auto it=std::find_if(frame.controls.begin(),frame.controls.end(),[&](auto h){return h.action==action&&h.index==index;});
        assert(it!=frame.controls.end());
        auto box=it->area;
        float x=box.x+fraction*box.w,y=box.y+box.h/2;
        r.pointer(frame,x,y,true);
        if(!hold)r.pointer(frame,x,y,false);
    };
    {
        using enum menu::Page;
        r.testMode=true;
        testForeground=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,1920,1080,nullptr,nullptr,nullptr,nullptr);
        assert(testForeground&&!IsWindowVisible(testForeground));
        static int releases,acquireAttempts;
        // Observe capture attempts without acquiring the actual desktop mouse.
        host.is_menu_open=[](void*,int32_t* busy)->vise_status_t{
            ++acquireAttempts;*busy=1;return VISE_OK;
        };
        layout_test::setHost(&host);
        r.mouse.capture=[](int on){assert(!on);++releases;};
        r.mouse.menuOpen=[](int on){assert(!on);};
        // A user can click before the next periodic status acknowledges the
        // home page. Its pending time must not count against the tools page.
        struct PageEvents : cue::EventTap {
            std::vector<std::string> events;
            void push(const char* name,const cue::Choice&,U,P,P)override{
                events.push_back(name);
            }
        } pageEvents;
        r.setTap(&pageEvents);
        static std::string payload;
        host.emit_event=[](void*,vise_str_view_t,vise_str_view_t value,U)->vise_status_t{
            payload.assign(value.data,value.len);return VISE_OK;
        };
        auto status=[&](P now,bool painted,bool timeout){
            r.status(now,"ready");
            std::cout<<"TRACE "<<now<<" "<<payload<<"\n";
            assert(d.interactive()==painted);
            assert(payload.find(painted?"\"chinese\":1":"\"chinese\":0")!=std::string::npos);
            assert(payload.find(timeout?"\"panelUnavailable\":1":"\"panelUnavailable\":0")!=std::string::npos);
        };
        d.setPanel({});
        status(1000,false,false);
        drawFrame();
        assert(d.interactive());
        press(Diagnostics);
        status(1550,false,false);
        r.handleMouse(true,false);
        rejectDraw=1;drawFrame();assert(!rejectDraw);
        status(1600,false,false);
        status(2149,false,false);
        status(2150,false,true);
        assert(!r.mouse.owns()&&!r.recordClick&&!r.captureClick);
        Sleep(270);drawFrame();
        status(2450,true,false);
        assert(d.geometry({}).page==Tools);
        press(Select,0);
        status(2500,false,false);
        drawFrame();
        status(2650,true,false);
        r.setTap(nullptr);
        assert((pageEvents.events==std::vector<std::string>{"tools_open","tools_ready"}));
        host.emit_event=nullptr;
        std::cout<<"PASS tools page timeout starts at selection, rejected draw, retry and status recovery\n";
        auto enter=[&](bool hold=false){
            press(Diagnostics,0,.5f,hold);
            auto tools=r.panelModel("ready");
            assert(tools.page==Tools&&!tools.recording&&!tools.capturing);
            assert(!r.recordClick&&!r.captureClick&&!r.hasRecorder()&&!r.hasSession());
            assert(d.setPanel(tools)&&!d.interactive());
        };
        enter(true);
        drawFrame();
        r.handleMouse(true,false);
        assert(acquireAttempts==1&&d.interactive()&&d.geometry({}).page==Tools);
        // Dragging the original press over either button is not a new click.
        press(Record,0,.5f,true);press(Capture);
        assert(!r.recordClick&&!r.captureClick);
        press(Record);assert(r.recordClick);r.recordClick=false;
        press(Select,0);
        assert(refresh().page==Levels);
        for(bool reject:{false,true}){
            r.mouse.state=MenuInput::State::Active;
            enter(true);
            if(reject){rejectDraw=1;drawFrame();assert(!rejectDraw);}
            auto attempts=acquireAttempts,prior=releases;
            r.handleMouse(true,false);
            r.handleMouse(true,false);
            if(!reject){
                assert(r.mouse.paused()&&r.mouse.owns()&&r.mouse.pressed&&r.mouse.drag.action==None);
                assert(releases==prior&&acquireAttempts==attempts&&!d.interactive());
                drawFrame();
                assert(d.interactive()&&!r.mouse.resume(true));
                press(Record,0,.5f,true);press(Capture);
                assert(!r.recordClick&&!r.captureClick);
                press(Select,0);
                assert(d.setPanel(r.panelModel("ready"))&&d.pendingPage());
                r.handleMouse(true,false);
                assert(r.mouse.paused()&&releases==prior);
                drawFrame();
                assert(d.interactive()&&r.mouse.resume(false));
                assert(d.geometry({}).page==Levels&&r.mouse.owns());
                r.mouse.release();
                assert(releases==prior+1);
                continue;
            }
            assert(!r.mouse.owns()&&!r.mouse.pressed&&r.mouse.drag.action==None);
            assert(releases==prior+1&&acquireAttempts==attempts&&!d.interactive());
            assert(r.panelModel("ready").page==Tools);
            if(reject)Sleep(270);
            assert(refresh().page==Tools&&d.interactive());
            r.handleMouse(true,false);
            assert(acquireAttempts==attempts+1&&!r.recordClick&&!r.captureClick);
            r.handleMouse(true,true);
            r.handleMouse(true,false);
            assert(!r.panel);togglePanel();assert(refresh().page==Levels);
        }
        for(bool loseFocus:{false,true}){
            enter();
            drawFrame();
            r.mouse.state=MenuInput::State::Active;
            if(loseFocus)r.handleMouse(false,false);
            else press(Close);
            assert(!r.panel&&!r.mouse.owns()&&!r.recordClick&&!r.captureClick);
            d.setPanel(r.panelModel("off"));
            togglePanel();
            assert(refresh().page==Levels);
        }
        static int grants,returns,menusOn,menusOff;
        r.mouse.capture=[](int on){if(on)++grants;else ++returns;};
        r.mouse.menuOpen=[](int on){if(on)++menusOn;else ++menusOff;};
        for(bool beforeFirstPaint:{true,false}){
            auto& m=r.mouse;
            testPinned=true;
            m.claim(testForeground,true,false);
            enter(true);
            if(!beforeFirstPaint)drawFrame();
            int prior=returns,queries=acquireAttempts;
            testPinned=false;
            r.handleMouse(true,false);
            assert(m.focus.yielded&&!m.owns()&&!m.pressed&&m.drag.action==None);
            assert(r.panel&&r.toolsOpen&&r.panelModel("ready").page==Tools);
            assert(returns==prior+1&&menusOff==returns&&acquireAttempts==queries);
            if(beforeFirstPaint){
                testPinned=true;
                r.handleMouse(true,false);
                assert(!d.interactive()&&!m.owns()&&acquireAttempts==queries);
                testPinned=false;
            }
            assert(refresh().page==Tools&&d.interactive());
            r.handleMouse(true,true); // Esc belongs to the foreground host
            assert(m.focus.yielded&&r.toolsOpen&&!m.owns()&&acquireAttempts==queries);
            testPinned=true;
            r.handleMouse(true,false);
            assert(!m.focus.yielded&&!m.owns()&&acquireAttempts==queries+1);
            assert(returns==prior+1&&r.toolsOpen);
            // The mocked busy callback above denies capture. Now model a
            // successful grant with the recapture click still held.
            m.claim(testForeground,true,true);
            press(Record,0,.5f,true);press(Capture);
            assert(!r.recordClick&&!r.captureClick&&!m.pressed&&m.drag.action==None);
            press(Capture);assert(r.captureClick);r.captureClick=false;
            assert(refresh().page==Tools);
            if(beforeFirstPaint)togglePanel();
            else r.handleMouse(false,false);
            assert(!r.panel&&!r.toolsOpen&&!m.owns()&&returns==grants&&menusOn==menusOff);
            d.setPanel(r.panelModel("off"));togglePanel();
            assert(refresh().page==Levels&&!m.focus.yielded);
        }
        assert(grants==4&&returns==4&&menusOn==4&&menusOff==4);
        // Same-process window handoff even when the launcher never pins.
        // A free cursor in the original window by itself must not yield.
        auto real=testForeground;
        auto other=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,1600,900,nullptr,nullptr,nullptr,nullptr);
        assert(other&&!IsWindowVisible(other));
        P clock=3000;
        host.emit_event=[](void*,vise_str_view_t,vise_str_view_t value,U)->vise_status_t{
            payload.assign(value.data,value.len);return VISE_OK;
        };
        for(bool pinned:{false,true})for(bool hostClosesFirst:{false,true}){
            auto& m=r.mouse;
            testForeground=real;testPinned=pinned;
            RECT client{};
            assert(GetClientRect(real,&client)&&MenuInput::Focus::centerClip(real,client)==pinned);
            status(clock,true,false);
            m.claim(real,pinned,false);
            assert(m.followHost(real,pinned)&&!m.focus.yielded);
            enter(true);
            status(clock+10,false,false);
            int before=returns,queries=acquireAttempts;
            if(pinned)testPinned=false;else testForeground=other;
            r.handleMouse(true,false);
            assert(m.focus.yielded&&r.toolsOpen&&!m.owns()&&!m.pressed&&m.drag.action==None);
            assert(returns==before+1&&menusOff==returns&&acquireAttempts==queries);
            rejectDraw=1;drawFrame();assert(!rejectDraw&&!d.interactive());
            status(clock+609,false,false);
            status(clock+610,false,true);
            r.handleMouse(true,false);
            assert(m.focus.yielded&&r.toolsOpen&&!m.owns()&&acquireAttempts==queries);
            Sleep(270);drawFrame();status(clock+900,true,false);
            assert(d.geometry({}).page==Tools&&r.toolsOpen&&!m.owns());
            if(!hostClosesFirst){
                togglePanel();
                assert(!r.panel&&!r.toolsOpen&&!m.owns());
            }
            r.handleMouse(true,false);
            assert(!m.owns()&&acquireAttempts==queries&&returns==before+1);
            testForeground=real;testPinned=pinned;
            r.handleMouse(true,false);
            if(hostClosesFirst){
                assert(r.toolsOpen&&!m.focus.yielded&&!m.owns()&&acquireAttempts==queries+1);
                m.claim(real,pinned,true);
                press(Record,0,.5f,true);press(Capture);
                assert(!r.recordClick&&!r.captureClick&&!m.pressed&&m.drag.action==None);
                press(Record);assert(r.recordClick);r.recordClick=false;
                togglePanel();
            }else assert(!m.owns()&&!r.panel&&acquireAttempts==queries);
            assert(!r.panel&&!r.toolsOpen&&!m.owns()&&grants==returns&&menusOn==menusOff);
            d.setPanel(r.panelModel("off"));togglePanel();
            assert(!m.focus.yielded&&refresh().page==Levels);
            clock+=1500;
        }
        assert(grants==10&&returns==10&&menusOn==10&&menusOff==10);
        host.emit_event=nullptr;
        assert(DestroyWindow(other));
        std::cout<<"PASS initially free and center-locked, both close orders, rejected frame during handoff, 599/600ms, retry and held recapture\n";
        assert(DestroyWindow(testForeground));testForeground=nullptr;
        std::cout<<"PASS combined Tools handoff before/after paint, busy host, held resume, fresh click, close, blur and reopen\n";
        layout_test::setHost(nullptr);
        host.is_menu_open=nullptr;
        r.testMode=false;
        std::cout<<"PASS tools page draw order, held click, rejected frame retry, return, close and focus loss\n";
    }
    assert(weightStep(100)==400&&weightStep(445)==400&&weightStep(647)==600&&weightStep(900)==800);
    r.thresholds[2].enabled=false;
    auto mixed=r.panelModel("ready");
    assert(mixed.filterCount()==3&&!mixed.filtered[2]&&mixed.filtered[0]);
    assert(std::wstring_view(mixed.filterLabel())==L"部分开启");
    mixed.level={-121,-120,-33,0};
    assert(mixed.reading(0)==menu::Model::Reading::Missing&&mixed.reading(1)==menu::Model::Reading::Silent);
    assert(mixed.reading(2)==menu::Model::Reading::Off&&mixed.reading(3)==menu::Model::Reading::Audible);
    mixed.filtered[2]=true;
    mixed.threshold[2]=-32;assert(mixed.reading(2)==menu::Model::Reading::Quiet);
    mixed.threshold[2]=-33;assert(mixed.reading(2)==menu::Model::Reading::Audible);
    press(General);
    press(Filter);assert(r.panelModel("ready").filterCount()==4);
    press(Filter);assert(r.panelModel("ready").filterCount()==0);
    press(Select,3);
    press(FilterCategory,3);
    press(Threshold,3,0.01f);assert(r.thresholds[3].db==-89);
    press(Threshold,3,0.99f);assert(r.thresholds[3].db==-1);
    press(Threshold,3);assert(r.thresholds[3].db==-45);
    press(Reset);assert(r.thresholds[3].db==Live::defaults[3].db);
    press(FilterCategory,3);
    for(auto& value:r.thresholds)assert(!value.enabled);
    press(Select,1);
    press(FilterCategory,1);
    press(Threshold,1,0.6f);
    {
        const auto check=std::make_unique<Live>();
        check->configureLevels(dir/L"Levels.ini");
        assert(check->thresholds[1].db==-36);
        for(size_t i=0;i<check->thresholds.size();++i)assert(check->thresholds[i].enabled==(i==1));
    }
    assert(r.thresholds[1].enabled&&!r.thresholds[0].enabled);
    press(General);press(Filter);
    press(Select,0);press(Category,1);assert(r.selected==0&&!d.enabled(1));
    press(Select,2);press(Label,2);
    {
        // The layout executable shares one stack frame across many display fixtures.
        const auto settings=std::make_unique<CaptionDisplay>();
        settings->configure(dir/L"Display.ini");
        assert(settings->showTitle==1);
        assert(!settings->enabled(1)&&settings->enabled(0)&&!settings->speaker(2)&&settings->speaker(1)&&settings->speaker(3));
        settings->fonts.clear();
    }
    press(General);press(Category,1);assert(r.panelModel("ready").page==menu::Page::General&&d.enabled(1));
    press(Select,2);press(Label,2);
    auto lockFile=[&](const wchar_t* file){
        HANDLE h=CreateFileW((dir/file).c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        assert(h!=INVALID_HANDLE_VALUE);return h;
    };
    auto locked=lockFile(L"Display.ini");
    press(General);press(Speaker);assert(d.showSpeaker&&r.layout.message==3);
    press(Select,1);press(Label,1);assert(d.speaker(1)&&r.layout.message==3);
    press(Select,2);press(Category,2);assert(d.enabled(2)&&r.layout.message==3);
    CloseHandle(locked);
    locked=lockFile(L"Levels.ini");
    press(Select,1);press(Threshold,1);assert(r.thresholds[1].db==-36&&r.layout.message==4);
    CloseHandle(locked);
    press(General);press(Speaker);assert(!d.showSpeaker);
    press(Select,0);
    for(unsigned i=0;i<4;++i){
        auto withLabel=CaptionDisplay::example(i,true);
        auto hidden=CaptionDisplay::example(i,false);
        if(i==3){
            assert(withLabel.prefix==4&&withLabel.rgb==0x82f1e7&&hidden==withLabel);
            assert(withLabel.text==L"歌曲名称\n♪ 沿着海岸一路向南 ♪");
            assert(CaptionDisplay::example(i,true,false).text==L"歌曲名称\n沿着海岸一路向南");
        }
        else assert(withLabel.prefix&&hidden.prefix==0&&hidden.text==withLabel.text.substr(withLabel.prefix+1));
    }
    {
        CaptionDisplay lanes;
        lanes.anchors[2].custom=lanes.anchors[3].custom=true;
        lanes.publish({{11,3000,2,"news"},{12,5000,3,"old song"}},100);
        lanes.publish({},190);
        assert(lanes.presenting(11)&&lanes.presenting(12));
        lanes.publish({{13,4500,3,"new song"}},200);
        assert(lanes.presenting(11)&&lanes.presenting(13)&&!lanes.presenting(12));
        cue::Choice a;a.token=14;a.kind=2;a.plain="新闻";a.text="电台: 新闻";
        lanes.publish({lanes.formatCurrent(a,5000)},300);
        voice::Lines originals{"新闻"};
        lanes.publish({},400,&originals);
        assert(!lanes.presenting(14)&&lanes.presenting(13));
        lanes.anchors[3].custom=false;
        lanes.publish({},500);
        assert(!lanes.hasRows());
    }
    {
        const auto catalogPath=dir/L"sample.bin";
        auto write=[](std::ofstream& f,auto& value){f.write(reinterpret_cast<const char*>(&value),sizeof value);};
        cue::Entry e{};e.kind=3;e.count=3;
        Frame decoder;
        decoder.id.rate=48000;
        decoder.id.length=480000;
        decoder.channels=2;
        e.key=live_radio::key(decoder,true);
        {
            std::ofstream f(catalogPath,std::ios::binary);
            uint32_t total=1;
            f.write("LC080v1",8);write(f,total);write(f,e.count);write(f,e);
            cue::Cue rows[]={{100,300,0,4},{310,500,4,4},{5100,6500,8,4}};
            write(f,rows);f.write("s\0\0A" "s\0\0B" "s\0\0C",12);
        }
        {
            cue::Catalog old;cue::Choice line;
            assert(old.open(catalogPath)&&!old.hasOriginals());
            assert(old.resolve(e,100,line,true,true)&&line.original.empty()&&line.next=="B");
        }
        auto zhSize=fs::file_size(catalogPath);
        auto append=[&](uint32_t end,uint32_t count,uint32_t size){
            fs::resize_file(catalogPath,zhSize);
            std::ofstream f(catalogPath,std::ios::binary|std::ios::app);
            f<<"onetwo";
            uint32_t offsets[]={0,end,6,6};write(f,offsets);write(f,size);write(f,count);f.write("LCORG02",8);
        };
        for(auto bad:{0,1,2,3}){
            append(bad==0?7:3,bad==1?2:3,bad==2?0xffffffffu:bad==3?5:6);
            cue::Catalog invalid;
            assert(!invalid.open(catalogPath)&&!invalid.loaded()&&!invalid.hasOriginals());
        }
        append(3,3,6);
        {
            cue::Catalog catalog;cue::Choice line;
            assert(catalog.open(catalogPath)&&catalog.hasOriginals());
            assert(catalog.resolve(e,100,line,true,true)&&line.original=="one"&&line.nextOriginal=="two");
            assert(catalog.resolve(e,90,line,true,false,0,true,10)&&line.position==100&&
                   line.nextOriginal=="two"&&line.rollingUntil==0&&line.displayEnd()==300);
            assert(!catalog.resolve(e,296,line,true,false,0,true,9));
            assert(catalog.resolve(e,314,line,true,false,0,true,-16)&&line.cue==0&&line.position==298);
            assert(!catalog.resolve(e,1,line,true,false,0,true,-2000));
            assert(!catalog.resolve(e,UINT32_MAX-1,line,true,false,0,true,2000));
            assert(!catalog.resolve(e,99,line,true,true));
            assert(!catalog.resolve(e,305,line,true,false));
            assert(catalog.resolve(e,305,line,true,true)&&line.plain=="A"&&line.next=="B"&&line.end==300&&line.displayEnd()==310);
            assert(catalog.resolve(e,310,line,true,true)&&line.original=="two"&&line.next=="C");
            assert(catalog.resolve(e,5099,line,true,true)&&line.plain=="B"&&line.next=="C");
            assert(catalog.resolve(e,5100,line,true,true)&&line.plain=="C"&&line.next.empty());
            assert(catalog.resolve(e,7000,line,true,true,9000)&&line.plain=="C"&&line.displayEnd()==9000);
            assert(!catalog.resolve(e,9000,line,true,true,9000));
            assert(!catalog.resolve(e,510,line,true,false));
            assert(catalog.resolve(e,210,line,true,true)&&line.original=="one");
            assert(catalog.resolve(e,5200,line,true,true)&&line.original.empty()&&line.next.empty());
            assert(catalog.resolve(e,100,line,false,false)&&line.original.empty()&&line.next.empty());
            for(unsigned i=0;i<3;++i){
                e.kind=i;assert(catalog.resolve(e,100,line,true,true)&&line.original=="one"&&line.next.empty());
            }
        }
        {
            const auto fixture=std::make_unique<Live>();
            auto& live=*fixture;
            assert(live.catalog.open(catalogPath));
            live.ui=std::make_unique<NativeDialogue>(nullptr);
            auto& display=live.ui->display;
            auto& music=display.anchors[3];
            music.language=caption::Chinese;
            Live::Radio radio{};
            radio.station=1;
            radio.control=13;
            std::vector<Live::Ticket*> options;
            unsigned position=100;
            const auto observe=[&]{
                options.clear();
                decoder.ms=900+position;
                decoder.sample=position*96;
                decoder.total=decoder.sample;
                live.observe(0,decoder,true,radio.control,radio,options);
                position+=20;
            };
            observe();observe();
            assert(options.size()==1&&options.front()->line.original.empty());
            const auto token=options.front()->line.token;
            music.lyrics3d.enabled=true;
            for(int language:{caption::Dual,caption::Original,caption::Chinese,caption::Dual}){
                music.lyrics3dStyle.language=language;
                observe();
                assert(options.size()==1&&options.front()->line.token==token);
                const auto& line=options.front()->line;
                assert((line.original=="one")==(language!=caption::Chinese));
                assert(live.states.at(0).cueStyle==(language==caption::Chinese?0u:1u));
                const auto row=display.formatLyrics3D(line,2000);
                assert(row.text==(language==caption::Dual?"one\nA":language==caption::Original?"one":"A"));
            }
            music.lyrics3d.enabled=false;
            observe();
            assert(options.size()==1&&options.front()->line.token==token&&options.front()->line.original.empty());
            music.custom=true;
            music.usePanorama(true);
            music.lyricOffsetMs=100;
            observe();
            assert(options.size()==1&&options.front()->line.cue==1&&options.front()->line.token!=token&&
                   options.front()->line.rollingUntil==0&&options.front()->line.next=="C");
            const auto playing=display.formatCurrent(options.front()->line,2000);
            assert(playing.clock.sourcePositionMs==position-20+100&&playing.clock.lineStartMs==310&&
                   playing.clock.lineEndMs==500&&playing.clock.playing);
            display.publish({playing},decoder.ms,nullptr,true);
            options.clear();
            decoder.ms+=10;
            live.observe(0,decoder,true,radio.control,radio,options);
            assert(options.size()==1);
            const auto paused=display.formatCurrent(options.front()->line,2000);
            assert(!paused.clock.playing&&paused.clock.elapsedMs(5000)==playing.clock.elapsedMs(playing.clock.observedMs));
            // Re-establish decoder motion after seeking backward in the same track.
            music.lyricOffsetMs=-20;
            decoder.ms+=20;
            decoder.sample=140*96;
            decoder.total=decoder.sample;
            options.clear();
            live.observe(0,decoder,true,radio.control,radio,options);
            assert(options.empty());
            decoder.ms+=20;
            decoder.sample=160*96;
            decoder.total=decoder.sample;
            live.observe(0,decoder,true,radio.control,radio,options);
            assert(options.size()==1&&options.front()->line.position==140&&options.front()->line.cue==0&&
                   options.front()->line.playing);
        }
        fs::remove(catalogPath);
        std::cout<<"PASS single catalog, legacy Chinese, invalid offsets, bilingual timing, next lyrics and gaps\n";
    }
    press(General);press(Speaker);assert(d.showSpeaker);press(Select,0);
    {
        const auto original=d.anchors;
        const auto config=dir/L"Display.ini";
        const auto legacy=dir/L"overhead-legacy.ini";
        auto iniValue=[](const fs::path& file,const wchar_t* key,int missing=-1){
            return GetPrivateProfileIntW(L"Display",key,missing,file.c_str());
        };
        CaptionDisplay loaded;
        assert(DisplayConfig::writeConfig(legacy,L"[Display]\r\nNPC=Custom\r\nNPCScale=110\r\n"));
        loaded.configure(legacy);
        assert(loaded.anchors[1].custom&&loaded.anchors[1].scale==110);
        assert(!loaded.anchors[1].overhead&&loaded.anchors[1].overheadDistance==15&&loaded.anchors[1].overheadScale==100);
        for(int mode:{0,1,2,3}){
            assert(DisplayConfig::writeConfig(legacy,L"[Display]\r\nNPCOverhead="+std::to_wstring(mode)+
                L"\r\nNPCOverheadDistance=41\r\nNPCOverheadScale="+std::to_wstring(mode%2?201:49)+L"\r\n"));
            loaded.configure(legacy);
            assert(loaded.anchors[1].overhead==std::min(mode,2)&&loaded.anchors[1].overheadDistance==40&&
                   loaded.anchors[1].overheadScale==(mode%2?200:50));
        }
        fs::remove(legacy);

        auto control=[](const menu::Frame& frame,menu::Action action){
            return std::find_if(frame.controls.begin(),frame.controls.end(),[&](auto hit){return hit.action==action;});
        };
        auto has=[&](menu::Action action){
            const auto frame=refresh();return control(frame,action)!=frame.controls.end();
        };
        press(Layout);press(Content);
        for(int i:{0,2,3}){
            press(Select,i);press(Mode,2);
            assert(!has(Overhead)&&!has(OverheadDistance)&&!has(OverheadScale));
        }
        press(Select,1);
        for(int mode:{0,1}){
            press(Mode,mode);
            assert(has(Overhead)&&!has(OverheadDistance)&&!has(OverheadScale));
            press(Overhead,1);assert(has(OverheadDistance)&&!has(OverheadScale));
            press(OverheadDistance,0,.75f);
            assert(d.anchors[1].overheadDistance==31&&d.anchors[1].overheadScale==100);
            press(Undo);
            press(Overhead,2);assert(d.anchors[1].overheadOnly());
            press(Overhead);assert(!has(OverheadScale));
        }
        press(Mode,2);
        assert(has(Overhead)&&!has(OverheadDistance)&&!has(OverheadScale));
        const auto off=r.panelModel("ready");
        press(Overhead,1);
        const auto on=r.panelModel("ready");
        assert(d.anchors[1].overhead==1&&has(OverheadDistance)&&!has(OverheadScale)&&!on.sameVisual(off));
        auto otherDistance=on;++otherDistance.style.overheadDistance;
        assert(!on.sameVisual(otherDistance));
        press(Undo);assert(!d.anchors[1].overhead&&!has(OverheadDistance));
        press(Redo);assert(d.anchors[1].overhead==1&&has(OverheadDistance));
        press(Overhead,2);assert(d.anchors[1].overhead==2&&has(OverheadDistance));
        press(Overhead);assert(d.anchors[1].overhead==0&&!has(OverheadDistance));
        press(Undo);assert(d.anchors[1].overhead==2);
        press(Layout);press(SelectStyle,int(menu::StyleTarget::Overhead));
        assert(has(OverheadScale)&&!has(OverheadDistance));
        press(OverheadScale,0,0.f);assert(d.anchors[1].overheadScale==50);
        press(OverheadScale,0,1.f);assert(d.anchors[1].overheadScale==200);
        press(Undo);assert(d.anchors[1].overheadScale==50);
        press(Redo);assert(d.anchors[1].overheadScale==200);
        press(ResetStyle);assert(d.anchors[1].overheadScale==100&&d.anchors[1].overhead==2);
        press(Undo);assert(d.anchors[1].overheadScale==200);
        press(Content);press(Overhead);press(Layout);
        assert(r.panelModel("ready").styleTarget==menu::StyleTarget::Chinese&&!has(OverheadScale));
        press(Undo);assert(d.anchors[1].overhead==2);
        press(Content);
        press(OverheadDistance,0,0.f);assert(d.anchors[1].overheadDistance==5);
        press(OverheadDistance,0,1.f);assert(d.anchors[1].overheadDistance==40);
        press(Undo);assert(d.anchors[1].overheadDistance==5);
        press(Redo);assert(d.anchors[1].overheadDistance==40);

        const auto frame=refresh();
        const auto slider=control(frame,OverheadDistance);
        assert(slider!=frame.controls.end());
        const auto box=slider->area;
        for(const auto& hit:frame.controls)if(&hit!=&*slider){
            const auto o=hit.area;
            assert(box.x+box.w<=o.x||o.x+o.w<=box.x||box.y+box.h<=o.y||o.y+o.h<=box.y);
        }
        const float y=box.y+box.h/2;
        assert(frame.hit(box.x+box.w/2,y,1).action==OverheadDistance);
        r.pointer(frame,box.x+box.w*.25f,y,true);
        assert(d.anchors[1].overheadDistance==14);
        r.pointer(frame,box.x+box.w*.75f,y,true);
        r.pointer(frame,box.x+box.w*.75f,y,false);
        assert(d.anchors[1].overheadDistance==31);
        press(Undo);assert(d.anchors[1].overheadDistance==40);
        press(Redo);assert(d.anchors[1].overheadDistance==31);

        press(Cancel);assert(d.anchors==original);
        press(Select,1);press(Content);press(Mode,2);press(Overhead,2);
        press(OverheadDistance,0,.75f);
        press(Layout);press(SelectStyle,int(menu::StyleTarget::Overhead));
        press(OverheadScale,0,.5f);press(Save);
        const auto saved=d.anchors[1];
        assert(iniValue(config,L"NPCOverhead")==2&&iniValue(config,L"NPCOverheadDistance")==31&&
               iniValue(config,L"NPCOverheadScale")==125);
        for(auto key:{L"PoliceOverhead",L"PoliceOverheadDistance",L"RadioOverhead",L"RadioOverheadDistance",
                      L"MusicOverhead",L"MusicOverheadDistance",L"PoliceOverheadScale",L"RadioOverheadScale",
                      L"MusicOverheadScale"})assert(iniValue(config,key)==UINT(-1));
        loaded.configure(config);assert(loaded.anchors[1]==saved);
        press(Layout);press(Select,1);press(Reset);
        assert(!d.anchors[1].overhead&&d.anchors[1].overheadDistance==15&&d.anchors[1].overheadScale==100&&d.anchors[1].custom);
        press(Undo);assert(d.anchors[1]==saved);
        press(Redo);assert(!d.anchors[1].overhead&&d.anchors[1].overheadDistance==15&&d.anchors[1].overheadScale==100);
        press(Cancel);assert(d.anchors[1]==saved);
        d.anchors=original;d.preview(-1);assert(d.save());
        std::cout<<"PASS NPC overhead config defaults, scoped controls, distance drag, history, reset and persistence\n";
    }
    {
        auto original=d.anchors;
        press(Select,3);press(Layout);
        panoramaPreview=true;
        press(LyricsStyle,int(caption::Lyrics2DStyle::Panorama2D));
        const auto panorama=refresh();
        assert(panorama.panorama&&panorama.yu7Box.w>0&&panorama.yu7Box.h>0);
        const vise_draw_api_v1 previewViewport{.size=sizeof(vise_draw_api_v1),.viewport_width=1920,.viewport_height=1080};
        const auto previewStart=(CaptionDisplay::clockMs()/3200+1)*3200;
        for(uint64_t elapsed=0;elapsed<=320;elapsed+=80)FakeUI::render(d,previewViewport,previewStart+elapsed);
        assert(panoramaCenterPainted);
        press(Lyrics3DTab);
        const auto world=refresh();
        assert(!world.panorama&&world.yu7Box.w==0);
        panoramaPreview=false;
        press(Cancel);
        assert(d.anchors==original);
        press(Layout);press(Select,3);press(Mode,2);
        press(Opacity,0,.35f);press(Backdrop,0,.8f);
        press(Content);press(Bilingual,caption::Original);press(Layout);press(LyricsStyle,int(caption::Lyrics2DStyle::Rolling2D));
        press(Layout);press(SelectStyle,int(menu::StyleTarget::Next));
        press(NextScale,0,.25f);press(NextOpacity,0,.55f);
        auto style=d.anchors[3];
        assert(style.opacity==35&&style.backdrop==80&&style.nextScale==75&&style.nextOpacity==55);
        assert(style.language==caption::Original&&style.rolling&&d.anchors[0]==original[0]);
        press(Undo);assert(d.anchors[3].nextOpacity==65);press(Redo);
        press(ResetStyle);
        assert(d.anchors[3].nextScale==80&&d.anchors[3].nextOpacity==65&&d.anchors[3].rolling);
        press(Undo);assert(d.anchors[3]==style);
        press(LyricsStyle,int(caption::Lyrics2DStyle::Classic2D));
        assert(r.panelModel("ready").styleTarget==menu::StyleTarget::Original);
        press(Undo);assert(d.anchors[3]==style);
        press(Save);
        CaptionDisplay savedStyle;savedStyle.configure(dir/L"Display.ini");
        assert(savedStyle.anchors[3]==style);
        press(Layout);press(Select,3);press(Reset);assert(d.anchors[3].opacity==100&&!d.anchors[3].rolling);
        press(Cancel);assert(d.anchors[3]==style);
        d.anchors=original;d.preview(-1);assert(d.save());
        press(Layout);
        for(int i=0;i<4;++i){
            press(Select,i);press(Mode,2);
            press(AutoWidth);
            assert(d.anchors[i].widthBP);
            d.anchors[i].widthBP=2000*(i+1);d.preview(i);
        }
        press(Save);
        CaptionDisplay saved;saved.configure(dir/L"Display.ini");
        assert(saved.anchors==d.anchors);
        press(Layout);press(Select,0);
        for(auto [vw,vh]:{std::pair{320,200},{1280,720},{1920,1080},{3840,2160}}){
            d.setPanel(r.panelModel("ready"));drawFrame(float(vw),float(vh));
            auto f=d.geometry(r.mouse.pos);
            assert(f.panel.w>0&&f.panel.x+f.panel.w<=vw&&f.panel.y+f.panel.h<=vh);
            int found=0;
            for(auto& hit:f.controls)if(hit.action==CenterX||hit.action==AutoWidth||hit.action==WidthSlider){
                auto box=hit.area;
                assert(box.x>=f.panel.x&&box.y>=f.panel.y&&box.x+box.w<=f.panel.x+f.panel.w&&box.y+box.h<=f.panel.y+f.panel.h);
                assert(f.hit(box.x+.5f*box.w,box.y+.5f*box.h,0).action==hit.action);
                for(auto& other:f.controls)if(&other!=&hit){
                    auto o=other.area;
                    assert(box.x+box.w<=o.x||o.x+o.w<=box.x||box.y+box.h<=o.y||o.y+o.h<=box.y);
                }
                ++found;
            }
            assert(found==3);
        }
        const auto savedWidth=d.anchors[0].widthBP;
        auto widthDrag=refresh();
        const auto widthHit=std::find_if(widthDrag.controls.begin(),widthDrag.controls.end(),
            [](const auto& hit){return hit.action==WidthSlider;});
        assert(widthHit!=widthDrag.controls.end());
        const auto width=widthHit->area;
        const auto midY=width.y+width.h/2;
        r.pointer(widthDrag,width.x,midY,true);
        assert(d.anchors[0].widthBP==2000);
        r.pointer(widthDrag,width.x+width.w*.25f,midY,true);
        assert(d.anchors[0].widthBP==3875);
        r.pointer(widthDrag,width.x+width.w,midY,true);
        r.pointer(widthDrag,width.x+width.w,midY,false);
        assert(d.anchors[0].widthBP==9500);
        press(Undo);assert(d.anchors[0].widthBP==savedWidth);
        press(Redo);assert(d.anchors[0].widthBP==9500);
        press(AutoWidth);assert(d.anchors[0].widthBP==0);
        press(WidthSlider,0,0.f);assert(d.anchors[0].widthBP==2000);
        press(Undo);assert(d.anchors[0].widthBP==0);
        press(Redo);assert(d.anchors[0].widthBP==2000);
        press(Scale,0,1.f);
        auto narrow=refresh().captions[0];
        press(AutoWidth);assert(!d.anchors[0].widthBP);
        auto wide=refresh().captions[0];
        assert(narrow.w<=384&&wide.w>narrow.w&&wide.h<narrow.h);
        press(Undo);assert(d.anchors[0].widthBP==2000);
        press(Redo);assert(!d.anchors[0].widthBP);
        auto f=refresh();
        auto originalPos=r.mouse.pos;
        r.mouse.pos.dx=0;r.mouse.pos.dy=.49f;
        auto edgeDrag=[&](bool left,float target){
            auto start=refresh();auto rect=start.captions[0];
            float x=left?rect.x:rect.x+rect.w,y=rect.y+rect.h/2;
            assert(start.hit(x,y,0).action==(left?WidthLeft:WidthRight));
            r.pointer(start,x,y,true);
            r.pointer(start,target,y,true);
            auto end=refresh();
            r.pointer(end,target,y,false);
            return end.captions[0];
        };
        auto first=edgeDrag(false,1820);
        assert(std::abs(first.x-wide.x)<=1&&std::abs(first.x+first.w-1820)<=1);
        auto second=edgeDrag(true,120);
        assert(std::abs(second.w-1700)<=1&&std::abs(second.x-120)<=1);
        auto custom=d.anchors[0];
        assert(custom.widthBP&&custom.scale==200);
        press(CenterX);
        assert(d.anchors[0].y==custom.y&&d.anchors[0].widthBP==custom.widthBP);
        auto centered=refresh().captions[0];
        assert(std::abs(centered.x+centered.w/2-960)<=1);
        press(Undo);assert(d.anchors[0]==custom);
        press(Undo);assert(std::abs(refresh().captions[0].w-first.w)<=1);
        press(Redo);press(Reset);assert(!d.anchors[0].widthBP);
        press(Undo);assert(d.anchors[0]==custom);
        r.mouse.pos=originalPos;
        press(Cancel);assert(d.anchors==saved.anchors);
        auto now=d.clockMs();
        d.publish({{77,now+15000,0,"调度中心，请附近警员立即前往海岸大道查看现场。不要靠近！"}},now);
        auto active=refresh().captions[0];assert(active.w>0&&active.w<=384);
        press(Layout);press(AutoWidth);press(Cancel);
        auto restored=refresh().captions[0];
        assert(restored.w==active.w&&restored.h==active.h&&d.visible(77));
        d.clear();d.anchors=original;d.preview(-1);assert(d.save());
        std::cout<<"PASS four width settings, scaled control bounds, preview, reset, undo, redo, save, reload and live cancellation\n";
    }
    {
        const auto original=d.anchors;
        auto notes=[&]{return r.panelModel("ready").showNotes;};
        auto title=[&]{return r.panelModel("ready").showTitle;};
        auto stored=[&](const wchar_t* key){return GetPrivateProfileIntW(L"Display",key,99,(dir/L"Display.ini").c_str());};
        assert(d.showNotes==1&&stored(L"MusicNotes")==1&&stored(L"MusicTitle")==1);
        press(Select,3);press(Content);
        for(int mode:{0,1,2}){
            press(Mode,mode);
            auto frame=refresh();
            const auto count=std::count_if(frame.controls.begin(),frame.controls.end(),[&](auto& hit){
                auto b=hit.area;
                return hit.action==MusicNotes&&frame.hit(b.x+b.w/2,b.y+b.h/2,3).action==MusicNotes;
            });
            assert(count==4);
            press(MusicNotes,2);assert(notes()==2&&r.layout.dirty(d)&&stored(L"MusicNotes")==1);
            press(Undo);assert(notes()==1);
            press(Redo);assert(notes()==2);
            for(int next:{3,0,1}){press(MusicNotes,next);assert(notes()==next);}
            const int nextTitle=mode==2?0:2;
            press(SongTitle,nextTitle);assert(title()==nextTitle&&r.layout.dirty(d)&&stored(L"MusicTitle")==1);
            press(Undo);assert(title()==1);
            press(Redo);assert(title()==nextTitle);
            if(mode!=2)for(int next:{3,0}){press(SongTitle,next);assert(title()==next);}
            press(SongTitle,mode==2?0:1);assert(title()==1);
        }
        press(MusicNotes,2);press(SongTitle);press(Layout);press(Scale,0,.75f);
        const auto changed=d.anchors[3];
        press(Reset);assert(notes()==1&&title()==1&&d.anchors[3].scale==defaults[3].scale);
        press(Undo);assert(notes()==2&&title()==0&&d.anchors[3]==changed);
        press(Undo);assert(notes()==2&&title()==0&&d.anchors[3].scale==defaults[3].scale);
        press(Undo);assert(notes()==2&&title()==1);
        press(Redo);assert(notes()==2&&title()==0);
        press(Select,2);press(Content);
        for(auto& hit:refresh().controls)assert(hit.action!=MusicNotes);
        press(Cancel);assert(d.showNotes==1&&d.showTitle==1&&d.anchors==original&&stored(L"MusicNotes")==1);

        press(Select,3);press(MusicNotes,2);press(SongTitle,2);
        const auto changedTitle=title();
        auto lock=lockFile(L"Display.ini");
        press(Save);assert(!r.panel&&r.layout.suspended&&d.showNotes==1&&stored(L"MusicTitle")==1);
        CloseHandle(lock);togglePanel();
        assert(notes()==2&&title()==changedTitle&&d.showTitle==1);
        press(Undo);assert(title()==1);
        press(Redo);press(Save);
        assert(d.showNotes==2&&stored(L"MusicNotes")==2&&d.showTitle==changedTitle&&stored(L"MusicTitle")==changedTitle);
        press(Layout);press(Reset);assert(notes()==1&&title()==1&&d.showNotes==2);
        press(Cancel);assert(d.showNotes==2&&stored(L"MusicNotes")==2);
        press(Layout);press(Reset);press(Save);
        assert(d.showNotes==1&&d.showTitle==1&&d.anchors==original&&stored(L"MusicNotes")==1&&stored(L"MusicTitle")==1);
        std::cout<<"PASS music notes and title segments, mixed history, reset, cancel, failed save retry and persistence\n";
    }
    {
        using Target=menu::StyleTarget;
        const auto original=d.anchors;
        auto target=[&]{return r.panelModel("ready").styleTarget;};
        auto tabAvailable=[&](Target t){
            const auto frame=refresh();
            return std::any_of(frame.controls.begin(),frame.controls.end(),[&](const auto& hit){
                return hit.action==SelectStyle&&hit.index==int(t);
            });
        };
        press(Select,3);press(Mode,2);press(Bilingual,caption::Dual);press(Layout);
        const auto chinese=r.panelModel("ready");
        const auto steps=r.layout.undo.size();
        press(SelectStyle,int(Target::Original));
        assert(target()==Target::Original&&!chinese.sameVisual(r.panelModel("ready"))&&r.layout.undo.size()==steps);
        press(Content);press(Bilingual,caption::Chinese);press(Layout);
        assert(target()==Target::Chinese&&!tabAvailable(Target::Original));
        press(Content);press(Bilingual,caption::Original);press(Layout);
        assert(target()==Target::Original&&!tabAvailable(Target::Chinese));
        press(Content);press(Bilingual,caption::Dual);press(Layout);press(SelectStyle,int(Target::Title));
        press(Content);press(SongTitle);press(Layout);
        assert(target()==Target::Chinese&&!tabAvailable(Target::Title));
        press(Undo);assert(tabAvailable(Target::Title));
        press(SelectStyle,int(Target::Title));press(Select,2);
        assert(r.layout.styleTarget==Target::Chinese);
        press(Select,3);press(Save);

        auto dragMetric=[&](menu::Action action){
            const auto f=revealPanelControl(r,refresh,action,0);
            const auto hit=std::find_if(f.controls.begin(),f.controls.end(),
                [&](const auto& hit){return hit.action==action;});
            assert(hit!=f.controls.end());
            const auto b=hit->area;
            r.pointer(f,b.x+.2f*b.w,b.y+b.h/2,true);
            r.pointer(f,b.x+.8f*b.w,b.y+b.h/2,true);
            r.pointer(f,b.x+.8f*b.w,b.y+b.h/2,false);
        };
        for(auto t:{Target::Chinese,Target::Original,Target::Title}){
            press(Layout);press(SelectStyle,int(t));assert(!r.layout.dirty(d));
            const auto before=d.anchors;
            const auto oldPreview=refresh().captions[3];
            dragMetric(Scale);
            const auto newPreview=refresh().captions[3];
            assert(oldPreview.h>0&&newPreview.h>0&&oldPreview.h!=newPreview.h);
            dragMetric(Weight);dragMetric(Opacity);dragMetric(Outline);dragMetric(ColorStrip);
            auto expected=before;
            auto edited=menu::subStyle(before[3],t);
            edited.scale=170;edited.opacity=80;edited.weight=700;edited.outline=4.8f;
            edited.customInkRgb=int(menu::stripFractionToRgb(.8f));
            auto& a=expected[3];
            switch(t){
                case Target::Chinese:
                    a.scale=edited.scale;a.opacity=edited.opacity;a.type.weight=edited.weight;
                    a.type.customInkRgb=edited.customInkRgb;a.type.outline=edited.outline;
                    break;
                case Target::Original:a.originalStyle=edited;break;
                case Target::Title:a.titleStyle=edited;break;
            }
            assert(d.anchors==expected&&r.layout.dirty(d));
            for(int i=0;i<5;++i)press(Undo);
            assert(d.anchors==before&&!r.layout.dirty(d));
            for(int i=0;i<5;++i)press(Redo);
            assert(d.anchors==expected);
            press(ResetStyle);assert(d.anchors==before);
            press(Undo);assert(d.anchors==expected);
            press(Redo);assert(d.anchors==before);
            press(Undo);assert(d.anchors==expected);
            press(Save);
        }
        const auto draft=d.anchors;
        const auto config=dir/L"Display.ini";
        CaptionDisplay loaded;loaded.configure(config);
        assert(loaded.anchors==draft);
        press(Layout);press(SelectStyle,int(Target::Title));press(ResetStyle);
        assert(d.anchors[3].titleStyle==defaults[3].titleStyle&&r.layout.dirty(d));
        press(Cancel);assert(d.anchors==draft);
        loaded.configure(config);assert(loaded.anchors==draft);
        d.anchors=original;d.preview(-1);assert(d.save());
        std::cout<<"PASS style tabs, automatic fallback, isolated drag and color edits, live preview, reset and history\n";
    }
    {
        auto config=dir/L"Display.ini";
        auto stored=[&]{return GetPrivateProfileIntW(L"Display",L"SmoothMotion",2,config.c_str());};
        CaptionDisplay loaded;
        const auto legacy=dir/L"LegacyDisplay.ini";
        assert(DisplayConfig::writeConfig(legacy,L"[Display]\r\nPolice=Custom\r\n"));
        loaded.smoothMotion=false;
        loaded.configure(legacy);
        assert(loaded.smoothMotion);
        fs::remove(legacy);
        assert(d.smoothMotion&&stored()==1);
        press(General);press(SmoothMotion);assert(!d.smoothMotion&&stored()==0);
        loaded.configure(config);assert(!loaded.smoothMotion);
        press(SmoothMotion);assert(d.smoothMotion&&stored()==1);

        press(Select,3);press(Layout);press(Mode,2);press(WidthSlider,0,0.f);
        press(General);
        assert(!r.panelModel("ready").editing);
        press(SmoothMotion);
        assert(!r.panelModel("ready").smoothMotion&&!d.smoothMotion&&stored()==0);
        press(Speaker);
        loaded.configure(config);
        assert(loaded.anchors[3].widthBP!=2000&&!loaded.showSpeaker&&!loaded.smoothMotion);
        press(Speaker);press(Select,3);
        assert(r.panelModel("ready").editing&&d.anchors[3].widthBP==2000);
        press(Undo);
        assert(!r.panelModel("ready").smoothMotion&&d.anchors[3].widthBP!=2000);
        press(Redo);
        assert(!r.panelModel("ready").smoothMotion&&d.anchors[3].widthBP==2000);
        press(Cancel);
        assert(!d.smoothMotion&&d.showSpeaker&&stored()==0&&d.anchors[3].widthBP!=2000);
        press(General);press(SmoothMotion);
        assert(d.smoothMotion&&stored()==1);
        std::cout<<"PASS general motion saves immediately and survives layout undo, redo and cancel\n";
    }
    {
        const auto config=dir/L"Display.ini";
        const auto legacy=dir/L"LegacyDisplay.ini";
        CaptionDisplay loaded;
        for(const auto* value:{L"",L"0",L"3",L"8",L"-2",L"2garbage"}){
            std::wstring text=L"[Display]\r\n";
            if(*value)text+=std::wstring(L"Supersample=")+value+L"\r\n";
            assert(DisplayConfig::writeConfig(legacy,text));
            loaded.supersample=4;
            loaded.configure(legacy);
            assert(loaded.supersample==1);
        }
        fs::remove(legacy);
        auto stored=[&]{return GetPrivateProfileIntW(L"Display",L"Supersample",0,config.c_str());};
        auto selected=[&]{return r.panelModel("ready").supersample;};
        assert(d.supersample==1);
        press(General);
        const auto frame=refresh();
        std::vector<menu::Hit> buttons;
        for(const auto& hit:frame.controls)if(hit.action==Supersample)buttons.push_back(hit);
        assert(buttons.size()==3);
        for(size_t i=0;i<buttons.size();++i){
            const auto& hit=buttons[i];
            assert(hit.index==(1<<i));
            const auto [x,y,w,h]=hit.area;
            assert(frame.hit(x+w/2,y+h/2,r.selected).index==hit.index);
            if(i)assert(buttons[i-1].area.x+buttons[i-1].area.w<=x);
        }
        for(int samples:{1,2,4}){
            press(Supersample,samples);
            loaded.configure(config);
            assert(!r.layout.active&&selected()==samples&&loaded.supersample==samples&&stored()==samples);
        }
        auto lockedConfig=lockFile(L"Display.ini");
        press(Supersample,1);
        assert(d.supersample==4&&selected()==4&&stored()==4&&r.layout.message==3);
        CloseHandle(lockedConfig);

        press(Select,3);press(Layout);press(Mode,2);press(WidthSlider,0,0.f);
        press(General);press(Supersample,2);
        assert(!r.panelModel("ready").editing&&selected()==2&&d.supersample==2&&stored()==2);
        lockedConfig=lockFile(L"Display.ini");
        press(Supersample,1);
        assert(selected()==2&&d.supersample==2&&stored()==2&&r.layout.message==3);
        CloseHandle(lockedConfig);

        press(Select,3);press(Undo);
        assert(selected()==2&&d.anchors[3].widthBP!=2000);
        press(Redo);
        assert(selected()==2&&d.anchors[3].widthBP==2000);
        press(General);press(Supersample,1);press(Select,3);press(Cancel);
        assert(!r.layout.active&&selected()==1&&d.supersample==1&&stored()==1&&d.anchors[3].widthBP!=2000);

        press(Layout);press(General);press(Supersample,2);press(Select,3);press(Save);
        assert(!r.layout.active&&selected()==2&&d.supersample==2&&stored()==2);
        press(General);press(Supersample,4);press(Select,3);
        std::cout<<"PASS supersample INI defaults, three hit targets, immediate save and rollback, and layout isolation\n";
    }
    press(Layout);press(Select,1);press(Mode,1);
    assert(d.anchors[1].notification&&!d.anchors[1].custom);
    struct PreviewClicks : cue::EventTap {
        std::vector<U> modes;
        void push(const char* name,const cue::Choice&,U mode,P,P)override{
            if(std::string_view(name)=="panel_preview_request")modes.push_back(mode);
        }
    } clicks;
    r.setTap(&clicks);
    r.setTraceTime(CaptionDisplay::clockMs());
    press(Mode,2);assert(refresh().captionHandles);
    for(int mode:{0,1}){
        press(Mode,mode);
        const auto frame=refresh();
        assert(!frame.captionHandles);
        for(const auto& hit:frame.controls)
            assert(hit.action!=CenterX&&hit.action!=AutoWidth&&hit.action!=WidthSlider&&hit.action!=FaceStep);
        assert(clicks.modes.size()==size_t(mode));
        press(NativePreview,0,.5f,true);
        press(NativePreview,0,.5f,true);
        press(NativePreview);
        assert(clicks.modes.size()==size_t(mode+1)&&clicks.modes.back()==U(mode));
        assert(r.panelModel("ready").note==L"当前无法预览，请稍后重试");
    }
    press(Content);press(NativePreview);
    assert(clicks.modes.size()==3&&clicks.modes.back()==1);
    r.setTap(nullptr);
    press(Cancel);
    {
        const auto original=d.anchors;
        const auto config=dir/L"Display.ini";
        CaptionDisplay loaded;
        for(int mode:{0,1}){
            press(Select,1);press(Mode,mode);
            const auto frame=refresh();
            const auto preview=std::find_if(frame.controls.begin(),frame.controls.end(),
                [](const auto& hit){return hit.action==NativePreview;});
            const auto bilingual=std::find_if(frame.controls.begin(),frame.controls.end(),
                [](const auto& hit){return hit.action==Bilingual;});
            assert(preview!=frame.controls.end()&&bilingual!=frame.controls.end());
            const auto b=bilingual->area,p=preview->area;
            assert(b.y+b.h<p.y&&frame.hit(b.x+b.w/2,b.y+b.h/2,1).action==Bilingual);
            const int before=d.anchors[1].language;
            const int next=mode==0?caption::Dual:caption::Original;
            press(Bilingual,next);assert(d.anchors[1].language==next&&r.layout.dirty(d));
            press(Undo);assert(d.anchors[1].language==before);
            press(Redo);assert(d.anchors[1].language==next);
            press(Layout);press(Reset);assert(d.anchors[1].language==caption::Chinese);
            press(Undo);assert(d.anchors[1].language==next);
            press(Save);
            loaded.configure(config);
            assert(!loaded.anchors[1].custom&&loaded.anchors[1].notification==(mode==1)&&
                   loaded.anchors[1].language==next);
        }
        press(Select,3);
        for(int mode:{0,1}){
            press(Mode,mode);
            press(Bilingual,caption::Dual);
            press(Bilingual,caption::Original);
            press(Bilingual,caption::Chinese);
            assert(d.anchors[3].language==caption::Chinese);
            for(int t:{2,0,1,2,3}){
                press(SongTitle,t);
                assert(r.panelModel("ready").showTitle==t);
            }
            press(Undo);assert(r.panelModel("ready").showTitle==2);
            press(Redo);assert(r.panelModel("ready").showTitle==3);
            for(int n:{3,0,2,1,3}){
                press(MusicNotes,n);
                assert(r.panelModel("ready").showNotes==n);
            }
            press(Undo);assert(r.panelModel("ready").showNotes==1);
            press(Redo);assert(r.panelModel("ready").showNotes==3);
            assert(d.showTitle==1&&d.showNotes==1&&r.layout.dirty(d));
        }
        press(Cancel);assert(d.showTitle==1&&d.showNotes==1&&d.anchors[3]==original[3]);
        press(Mode,1);press(SongTitle,3);press(MusicNotes,3);press(Save);
        loaded.configure(config);assert(loaded.showTitle==3&&loaded.showNotes==3);
        d.showTitle=1;d.showNotes=1;
        d.anchors=original;d.preview(-1);assert(d.save());
        std::cout<<"PASS native language and four-state music title controls, undo, redo, reset and persistence\n";
    }
    press(Layout);press(Select,2);press(Mode,2);press(Align,2);press(Scale);press(Backdrop,0,.25f);
    auto& style=d.anchors[2];
    assert(style.custom&&style.align==2&&style.scale==125&&style.backdrop==25);
    const auto originalPanelPosition=r.mouse.pos;
    // Keep the radio preview exposed beside the wider settings panel.
    r.mouse.pos.dx=1;r.mouse.pos.dy=0;
    d.geometry(r.mouse.pos);
    auto board=refresh();auto b=board.captions[2];assert(b.w>0);
    auto drag=[&](float x,float y,float dx,float dy){
        r.pointer(board,x,y,true);r.pointer(board,x+dx,y+dy,true);r.pointer(board,x+dx,y+dy,false);
    };
    assert(board.hit(b.x+b.w/2,b.y+b.h/2,2).action==Text);
    drag(b.x+b.w/2,b.y+b.h/2,192,108);assert(style.x==60&&style.y==71);
    board=refresh();b=board.captions[2];
    assert(board.hit(b.x+b.w,b.y+b.h,2).action==Corner);
    drag(b.x+b.w,b.y+b.h,40,10);assert(style.scale>125);
    auto enlarged=style;
    press(Undo);assert(style.scale==125&&style.x==60);
    press(Undo);assert(style.x==50&&style.y==61);
    press(Redo);press(Redo);assert(style==enlarged);
    press(Select,0);press(Undo);assert(r.selected==2&&style.scale==125);
    press(Redo);assert(style==enlarged);
    std::vector<int> slots{0};
    for(int slot=1;slot<9;++slot)
        if(fs::is_regular_file(resources/fontFiles[slot]))slots.push_back(slot);
    press(FaceStep,1);assert(style.type.slot==slots[1%slots.size()]);
    press(FaceStep,1);press(Weight,0,.75f);press(Outline,0,.75f);press(ColorStrip,int(menu::HudColor::Ink),.65f);
    press(AutoWidth);
    int applied=slots[2%slots.size()];
    assert(style.type.slot==applied&&style.type.weight==700&&style.type.customInkRgb==int(menu::stripFractionToRgb(.65f))&&style.type.outline==4.5f);
    auto before=d.anchors;
    press(ApplyType);
    for(int i=0;i<4;++i){
        auto expected=before[i];
        d.fonts.select(expected.type,applied);
        assert(d.anchors[i]==expected);
    }
    if(d.anchors!=before){
        const auto synchronized=d.anchors;
        press(Undo);assert(d.anchors==before);
        press(Redo);assert(d.anchors==synchronized);
    }
    press(FaceStep,1);assert(style.type.slot==slots[3%slots.size()]&&d.anchors[1].type.slot==applied);
    press(Save);
    const auto reloadedDisplay=std::make_unique<CaptionDisplay>();
    auto& reload=*reloadedDisplay;
    reload.configure(dir/L"Display.ini");
    assert(!r.layout.active&&reload.anchors==d.anchors&&reload.anchors[2].scale>125);
    press(Layout);press(Mode,0);assert(!style.custom&&!style.notification);
    press(Undo);assert(style.custom);
    press(Align,1);assert(!r.panelModel("ready").canRedo);
    press(Cancel);assert(!r.layout.active&&d.anchors==reload.anchors);
    press(Layout);press(Align,2);press(Reset);
    board=refresh();b=board.captions[r.selected];
    r.pointer(board,b.x+b.w/2,b.y+b.h/2,true);
    assert(r.mouse.drag.action==Text&&r.mouse.pressed);
    r.pointer(board,b.x+b.w/2+48,b.y+b.h/2+24,true);
    locked=lockFile(L"Display.ini");
    static int released,cleared;
    r.mouse.capture=[](int state){assert(!state);++released;};
    r.mouse.menuOpen=[](int state){assert(!state);++cleared;};
    auto draft=d.anchors;
    for(int i=1;i<=5;++i){
        r.mouse.state=MenuInput::State::Active;
        if(i==1)togglePanel();
        if(i==2)press(Close);
        if(i==3)r.handleMouse(false,false);
        if(i==4)r.handleMouse(true,true);
        if(i==5)press(Save);
        assert(!r.panel&&!r.mouse.owns()&&!r.layout.active&&r.layout.message==3);
        assert(!r.mouse.pressed&&r.mouse.drag.action==None);
        assert(released==i&&cleared==i&&d.anchors==reload.anchors);
        r.handleMouse(true,false);
        assert(!r.panel&&!r.mouse.owns()&&released==i&&cleared==i);
        togglePanel();assert(r.panel&&r.layout.active&&d.anchors==draft);
        refresh();
    }
    CloseHandle(locked);togglePanel();
    reload.configure(dir/L"Display.ini");
    assert(!r.layout.active&&!r.panel&&reload.anchors==draft);
    togglePanel();press(Layout);press(Align,2);
    locked=lockFile(L"Display.ini");togglePanel();CloseHandle(locked);
    togglePanel();press(Cancel);assert(d.anchors==draft&&!r.layout.active);
    for(bool blur:{false,true}){
        press(Layout);press(Align,(d.anchors[r.selected].align+1)%3);
        auto expected=d.anchors;
        if(blur)r.handleMouse(false,false);
        else r.handleMouse(true,true);
        reload.configure(dir/L"Display.ini");
        assert(!r.panel&&!r.layout.active&&r.layout.message==1&&reload.anchors==expected);
        r.handleMouse(true,false);togglePanel();refresh();
    }
    std::cout<<"PASS locked layout releases input on hotkey, close, blur, escape and save; draft retry and discard\n";
    r.mouse.pos=originalPanelPosition;
    d.geometry(r.mouse.pos);
    r.testMode=true;r.audioError=12;
    press(Diagnostics);assert(r.panelModel("ready").note.find(L"录音错误 12")!=std::wstring::npos);
    press(Select,0);
    press(Close);assert(!r.panel);
    assert(r.panelModel("off").page==menu::Page::Hidden);
    d.setPanel({});d.anchors[0].custom=true;d.anchors[2].custom=false;
    struct Journal : cue::EventTap {
        std::vector<std::string> events;
        void push(const char* name,const cue::Choice& c,U,P,P)override{
            if(c.token==91)events.push_back(name);
        }
    } journal;
    cue::Trace hudTrace;hudTrace.tap=&journal;
    d.drainHud(hudTrace);
    auto now=d.clockMs();
    d.publish({{91,now+3000,0,"字幕第一句"},{92,now,1,"过期"},{93,now+3000,2,"原生"}},now);
    drawFrame();assert(d.visible(91)&&!d.visible(92)&&!d.visible(93));
    // An empty intermediate snapshot does not clear an active sentence.
    d.publish({},now+100);drawFrame();assert(d.visible(91));
    // A delayed script callback used to discard a still-current line at 300 ms.
    d.publish({{91,now+3000,0,"字幕第一句"}},now-350);
    count=uploads;drawFrame();assert(d.visible(91)&&uploads==count);
    rejectDraw=1;drawFrame();assert(d.visible(91)&&d.ready());
    rejectUpload=1;
    d.anchors[0].align=0;d.anchors[0].x=1;d.anchors[3].custom=true;
    d.publish({{91,now+3000,0,"字幕第二句"},{94,now+3000,3,"歌词"}},now);
    drawFrame();assert(d.visible(91)&&d.visible(94));
    Live::Source source;
    source.ticket.line.kind=0;source.ticket.line.token=91;source.ticket.line.end=1000;
    source.ticket.deadline=now+500;source.advanced=now;
    std::vector<Live::Ticket*> opts;
    r.setTraceTime(now+70);r.recoverReadMiss(source,opts);
    assert(opts.size()==1&&opts.front()->line.position==570&&source.ticket.deadline==now+500);
    opts.clear();r.setTraceTime(now+146);r.recoverReadMiss(source,opts);assert(opts.empty());
    source.advanced=now+146;source.ticket.done=true;r.recoverReadMiss(source,opts);assert(opts.empty());
    failLeft=true;drawFrame();assert(!d.visible(91)&&d.visible(94)&&d.ready()&&d.custom(0));
    drawFrame();drawFrame();assert(!d.custom(0)&&d.custom(3)&&d.ready());
    d.drainHud(hudTrace);
    assert((journal.events==std::vector<std::string>{"hud_show","hud_draw_error","hud_draw_error","hud_draw_error"}));
    vise_draw_api_v1 laneFrame{};
    laneFrame.size=sizeof laneFrame;laneFrame.viewport_width=1920;laneFrame.viewport_height=1080;
    const auto retry=FakeUI::laneRetry(d,0);
    const auto beforeProbe=draws;
    FakeUI::render(d,laneFrame,retry-1);
    assert(!d.visible(91)&&d.visible(94)&&draws==beforeProbe+1);
    FakeUI::render(d,laneFrame,retry);
    assert(!d.visible(91)&&d.visible(94)&&FakeUI::laneRetry(d,0)>retry);
    failLeft=false;
    FakeUI::render(d,laneFrame,FakeUI::laneRetry(d,0));
    assert(d.custom(0)&&d.visible(91)&&d.visible(94));
    d.drainHud(hudTrace);
    assert(journal.events.size()==6&&journal.events.back()=="hud_show");
    d.clear();drawFrame();assert(!d.visible(91)&&!d.visible(94)&&d.titleTableLoaded()&&d.titleCount()==2);
    std::cout<<"PASS integer placement, 60 frames, canvas reuse, padding, stale reads, recovery and lane isolation\n";
    d.drainHud(hudTrace);assert(journal.events.size()==7&&journal.events.back()=="hud_hide");
    for(int i=0;i<120;++i)drawFrame();
    const auto beforeWake=draws;
    d.preview(0);drawFrame();assert(draws>beforeWake);
    d.preview(-1);drawFrame();drawFrame();
    auto wake=CaptionDisplay::clockMs();
    d.publish({{99,wake+3000,0,"唤醒字幕"}},wake);drawFrame();
    assert(d.visible(99));
    d.clear();drawFrame();assert(!d.visible(99));
    {
        struct IdentityJournal : cue::EventTap {
            std::vector<std::pair<std::string,uint64_t>> events;
            void push(const char* name,const cue::Choice& c,U,P,P)override{
                if(c.token==301||c.token==302)events.emplace_back(name,c.token);
            }
        } identity;
        hudTrace.tap=&identity;
        d.anchors[2].mode(2);
        CaptionDisplay::Row row{301,d.clockMs()+10000,2,"同一行字幕"};
        d.publish({row},d.clockMs());drawFrame();
        assert(d.visible(301));
        const int warmCreates=created,warmUploads=uploads,warmDraws=draws;
        row.token=302;
        for(int frame=0;frame<4;++frame){
            ++row.cue;
            d.publish({row},d.clockMs());drawFrame();
            assert(!d.visible(301)&&d.visible(302));
        }
        assert(created==warmCreates&&uploads==warmUploads&&draws==warmDraws+4);
        d.drainHud(hudTrace);
        assert((identity.events==std::vector<std::pair<std::string,uint64_t>>{
            {"hud_show",301},{"hud_hide",301},{"hud_show",302}}));
        d.clear();drawFrame();
        hudTrace.tap=&journal;
        std::cout<<"PASS same-pixel playback replacement reports distinct hud_hide and hud_show tokens\n";
    }
    {
        for(auto& a:d.anchors){
            a.mode(2);a.widthBP=2000;a.x=a.y=50;a.backdrop=70;
        }
        auto end=d.clockMs()+10000;
        d.publish({{201,end,0,"调度中心: 附近巡逻车请前往海岸大道。"},
                   {202,end,1,"路人 A: 你知道最近的地铁站在哪儿吗？"},
                   {203,end,2,"电台: 接下来请欣赏今天的最后一首歌曲。"},
                   {204,end,3,"歌曲名称\n♪ 沿着海岸一路向南，一直走到天亮 ♪"}},d.clockMs());
        for(auto [vw,vh]:{std::pair{1280,720},{1920,1080},{1280,720}}){
            drawFrame(float(vw),float(vh));auto f=d.geometry({});
            for(int i=0;i<4;++i){
                auto b=f.captions[i];
                assert(d.visible(201+i)&&b.w>0&&b.w<=vw/5&&b.h>vh/30&&b.y>=0&&b.y+b.h<=vh);
                for(int j=0;j<i;++j){
                    auto prev=f.captions[j];
                    assert(prev.y+prev.h+4<=b.y||b.y+b.h+4<=prev.y);
                }
            }
        }
        d.clear();drawFrame();
        std::cout<<"PASS four overlapping anchors separated using wrapped heights, including song title and lyrics\n";
    }
    const auto lateHud=hudCallback;
    const auto lateUser=hudUser;
    assert(!reenterDraw&&d.disconnect(&host)&&!hudCallback&&created==destroyed);
    lateHud(lateUser,nullptr);
    {
        CaptionDisplay display;
        struct ClearOnDraw {
            CaptionDisplay& display;
            decltype(api.draw) draw;
            bool armed=true;
            unsigned calls{};
        } context{display,api.draw};
        auto clearingApi=api;
        clearingApi.ctx=&context;
        clearingApi.draw=[](void* ctx,uint32_t id,float x,float y,float w,float h,float red,float green,float blue,float alpha){
            auto& state=*static_cast<ClearOnDraw*>(ctx);
            ++state.calls;
            if(std::exchange(state.armed,false))state.display.clear();
            return state.draw(nullptr,id,x,y,w,h,red,green,blue,alpha);
        };
        assert(display.connect(&host,clearingApi));
        display.anchors[0].mode(2);
        const auto traceDirectory=dir/L"bar-clear-during-draw";
        constexpr uint64_t now=1000;
        cue::Trace trace;
        trace.open(traceDirectory,now);
        assert(trace.f&&!trace.tap);
        trace.event("bar_clear_fixture");
        display.drainHud(trace);
        vise_draw_api_v1 draw{};
        draw.size=sizeof draw;draw.viewport_width=1920;draw.viewport_height=1080;
        display.publish({{601,now+5000,0,"旧字幕"}},now);
        FakeUI::render(display,draw,now+20);
        assert(!context.armed&&context.calls>0&&!display.presentingBar(601)&&display.visible(601));
        const auto paintedCalls=context.calls;
        FakeUI::render(display,draw,now+40);
        assert(context.calls==paintedCalls&&!display.visible(601));
        display.publish({{602,now+5000,0,"新字幕"}},now+40);
        assert(display.presentingBar(602)&&!display.visible(602));
        FakeUI::render(display,draw,now+60);
        assert(context.calls>paintedCalls&&!display.visible(601)&&display.visible(602));
        display.drainHud(trace);
        trace.close();
        assert(!trace.dropped());
        const auto file=std::filesystem::directory_iterator(traceDirectory)->path();
        std::ifstream events(file);
        std::vector<std::string> rows;
        for(std::string row;std::getline(events,row);)rows.push_back(row);
        const std::vector<std::string> expected{
            "ms\tevent\ttoken\tkind\tasset\tcue\tpos\tstart\tend\tstation\ttrack\thandle\tvalue",
            "0\tbar_clear_fixture\t0\t0\t\t0\t0\t0\t0\t00000000\t00000000\t0\t0",
            "0\thud_show\t601\t0\t\t0\t0\t0\t0\t00000000\t00000000\t0\t20",
            "0\thud_hide\t601\t0\t\t0\t0\t0\t0\t00000000\t00000000\t0\t40",
            "0\thud_show\t602\t0\t\t0\t0\t0\t0\t00000000\t00000000\t0\t60",
        };
        assert(rows==expected);
        events.close();
        assert(std::filesystem::remove(file)&&std::filesystem::remove(traceDirectory));
        assert(display.disconnect(&host)&&!hudCallback&&created==destroyed);
        std::cout<<"PASS in-flight bar clear, next-frame withdrawal and file-only ticket diagnostics\n";
    }
    {
        auto countGdi=[] {return GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);};
        const DWORD baseline=countGdi();
        CaptionDisplay reloaded;
        const auto ini=dir/L"font-reload.ini";
        reloaded.configure(ini);
        assert(reloaded.connect(&host,api));
        constexpr uint64_t token=401;
        auto deadline=reloaded.clockMs()+10000;
        auto publish=[&]{
            reloaded.anchors[0].mode(2);
            reloaded.publish({{token,++deadline,0,"路语：重载"}},reloaded.clockMs());
        };
        publish();
        drawFrame(1920,1080);
        drawFrame(1280,720);
        assert(reloaded.visible(token)&&countGdi()==baseline);
        const auto expected=uploaded;
        int before=uploads;
        reloaded.configure(ini);
        publish();
        drawFrame(1280,720);
        assert(reloaded.visible(token)&&uploads==before+1&&uploaded==expected&&countGdi()==baseline);
        before=uploads;
        rejectDraw=1;
        drawFrame(1280,720);
        assert(reloaded.visible(token)&&uploads==before+1&&uploaded==expected&&countGdi()==baseline);
        assert(reloaded.disconnect(&host)&&!hudCallback&&created==destroyed&&countGdi()==baseline);
        std::cout<<"PASS font directory reload and lost canvas rerasterize identical pixels, disconnect restores GDI baseline\n";
    }
    {
        const auto countGdi=[] {return GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);};
        const DWORD baseline=countGdi();
        CaptionDisplay display;
        const auto ini=dir/L"head-font.ini";
        display.configure(ini);
        std::vector<caption::Box> boxes;
        struct FrameContext {
            CaptionDisplay& display;
            decltype(api.draw) drawText;
            std::vector<caption::Box>& boxes;
            std::vector<float> backdrops;
            CaptionDisplay* clearDuringDraw{};
            std::function<void()> publishDuringDraw;
            const DWriteFonts* renderedFonts{};
        } frameContext{display,api.draw,boxes};
        auto headApi=api;
        headApi.ctx=&frameContext;
        headApi.draw=[](void* ctx,uint32_t id,float x,float y,float w,float h,float r,float g,float b,float alpha){
            auto& frame=*static_cast<FrameContext*>(ctx);
            if(const auto* layer=FakeUI::overheadLayer(frame.display,id)){
                // Exclude transparent canvas padding when checking placement.
                frame.boxes.push_back({x,y,w/layer->capacityW*layer->width,h/layer->capacityH*layer->height});
                frame.renderedFonts=layer->rendered.privateFonts();
                if(auto* display=std::exchange(frame.clearDuringDraw,nullptr))display->clearOverhead();
                if(auto publish=std::exchange(frame.publishDuringDraw,{}))publish();
            }
            return frame.drawText(nullptr,id,x,y,w,h,r,g,b,alpha);
        };
        assert(display.connect(&host,headApi));
        auto configure=[](CaptionDisplay& d){
            auto& a=d.anchors[1];a.custom=true;a.language=caption::Dual;a.overhead=1;a.backdrop=50;a.y=50;
        };
        configure(display);
        const auto now=CaptionDisplay::clockMs();
        constexpr float vw=1280,vh=720;
        auto frame=[&](float width=1280.f,float height=720.f){
            boxes.clear();
            frameContext.backdrops.clear();
            vise_draw_api_v1 draw{};
            draw.size=sizeof draw;draw.viewport_width=width;draw.viewport_height=height;draw.ctx=&frameContext;
            draw.draw_rect=[](void* ctx,float,float,float,float,float,float,float,float alpha,float){
                static_cast<FrameContext*>(ctx)->backdrops.push_back(alpha);
            };
            hudCallback(hudUser,&draw);
        };
        auto row=[&](uint64_t token){
            cue::Choice line{};
            line.token=token;line.kind=1;line.text=line.plain="字幕";line.original="Caption";
            auto text=display.formatCurrent(line,now+10000);
            assert(text.text=="字幕\nCaption");
            return text;
        };
        auto head=[&](uint64_t token,uint32_t pool,uint32_t distance){
            return caption::OverheadRow{row(token),{token,1,now,1,pool,.5f,.54f,distance,true}};
        };
        auto nearest=head(501,10,100),middle=head(502,11,200),third=head(503,12,300),farthest=head(505,13,400);
        middle.row.text="文字\nCaption";third.row.text="对白\nCaption";farthest.row.text="交谈\nCaption";
        display.publish({row(500)},now,nullptr,false,{nearest,middle,third,farthest});
        frame();
        assert(frameContext.backdrops.size()==1&&frameContext.backdrops[0]>0&&frameContext.backdrops[0]<=.5f);
        assert(display.anchors[1].backdrop==50);
        assert(boxes.size()==4&&display.visible(500)&&display.visible(501)&&display.visible(502)&&
               display.visible(503)&&display.visible(505));
        const auto bar=display.geometry({}).captions[1];
        auto overlap=[](Box a,Box b){
            return a.x<b.x+b.w&&b.x<a.x+a.w&&a.y<b.y+b.h&&b.y<a.y+a.h;
        };
        bool movedHorizontally=false;
        for(size_t i=0;i<boxes.size();++i){
            const auto box=boxes[i];
            assert(box.x>=6&&box.y>=6&&box.x+box.w<=vw-6&&box.y+box.h<=vh-6);
            assert(!overlap(box,{vw*.45f,vh*.44f,vw*.10f,vh*.12f})&&box.y+box.h<=vh*.86f);
            assert(!overlap(box,{bar.x-3,bar.y,bar.w+6,bar.h}));
            movedHorizontally|=box.x!=boxes.front().x;
            for(size_t j=0;j<i;++j)assert(!overlap(box,boxes[j]));
        }
        assert(movedHorizontally);
        nearest.slot.sx=.25f;middle.slot.sx=.5f;third.slot.sx=.75f;farthest.slot.sx=.85f;
        nearest.slot.sy=middle.slot.sy=third.slot.sy=.33f;farthest.slot.sy=.98f;
        display.publish({row(500)},now,nullptr,false,{nearest,middle,third,farthest});
        frame();
        assert(boxes.size()==4&&boxes.back().y+boxes.back().h<=vh*.86f);
        const int rankedCreates=created,rankedUploads=uploads;
        nearest.slot.distanceCm=1400;
        display.publish({row(500)},now,nullptr,false,{middle,third,farthest,nearest});
        frame();
        assert(boxes.size()==4&&created==rankedCreates&&uploads==rankedUploads);
        assert(!overheadBox(640,360,80,40,vw,vh,{{0,0,vw,vh}}));
        assert(!overheadBox(-1,360,80,40,vw,vh,{}));
        // Four bar boxes and three earlier heads can contribute edges.
        std::vector<Box> fullObstacles(6,{10,10,10,10});
        fullObstacles.push_back({250,6,500,675});
        const auto beside=overheadBox(500,350,100,40,1000,800,fullObstacles);
        assert(beside&&beside->x==144.f&&beside->y==304.f);
        {
            std::vector<Box> occupied{{1050,1420,1750,330}};
            for(unsigned person=0;person<4;++person){
                const auto box=overheadBox(1900.f+person*24.f,1500.f,1200.f,290.f,3840.f,2160.f,occupied);
                assert(box&&std::none_of(occupied.begin(),occupied.end(),[&](auto other){return overlap(*box,other);}));
                occupied.push_back(*box);
            }
            auto heads=std::vector{nearest,middle,third,farthest};
            for(size_t i=0;i<heads.size();++i){
                heads[i].row.text+="\n双语字幕换行\nA second caption line";
                heads[i].slot.sx=.49f+.01f*float(i);
                heads[i].slot.sy=.67f;
            }
            display.publish({row(500)},now,nullptr,false,std::move(heads));
            frame(3840.f,2160.f);
            assert(boxes.size()==4&&display.visible(500));
            const auto bar4k=display.geometry({}).captions[1];
            for(size_t i=0;i<boxes.size();++i){
                assert(!overlap(boxes[i],bar4k)&&boxes[i].y+boxes[i].h<=2160*.86f);
                for(size_t j=0;j<i;++j)assert(!overlap(boxes[i],boxes[j]));
            }
            display.publish({row(500)},now,nullptr,false,{nearest,middle,third,farthest});
            frame();
        }
        display.preview(1);frame();
        assert(!display.visible(500)&&!display.visible(501)&&display.geometry({}).captions[1].w>0);
        display.preview(-1);frame();
        const auto restoredBar=display.geometry({}).captions[1];
        assert(display.visible(501)&&restoredBar.x==bar.x&&restoredBar.y==bar.y);
        display.clear();frame();
        assert(!display.hasRows()&&!display.visible(501));
        const DWORD afterBar=countGdi();

        nearest.slot.sx=.5f;nearest.slot.sy=.3f;
        nearest.slot.distanceCm=100;
        auto publishHead=[&]{
            display.publish({},now,nullptr,false,{nearest});
            boxes.clear();
            frameContext.backdrops.clear();
            vise_draw_api_v1 draw{};
            draw.size=sizeof draw;draw.viewport_width=vw;draw.viewport_height=vh;
            FakeUI::render(display,draw,nearest.slot.observedMs);
            assert(boxes.size()==1&&frameContext.backdrops.empty());
        };
        publishHead();
        const auto initial=boxes.front();
        const int warm=uploads;
        nearest.slot.sx+=1/vw;nearest.slot.observedMs+=20;publishHead();
        assert(boxes.front().x==initial.x&&uploads==warm);
        nearest.slot.sx=.55f;nearest.slot.observedMs+=20;publishHead();
        assert(boxes.front().x>initial.x&&boxes.front().x<initial.x+.05f*vw&&uploads==warm);
        nearest.slot.sx=.9f;nearest.slot.observedMs+=20;publishHead();
        assert(boxes.front().x==std::round(vw*.9f-initial.w/2)&&uploads==warm);
        nearest.slot.sx=.85f;nearest.slot.observedMs+=251;publishHead();
        assert(boxes.front().x==std::round(vw*.85f-initial.w/2));
        nearest.slot.sx=.75f;++nearest.slot.poolId;nearest.slot.observedMs+=20;publishHead();
        assert(boxes.front().x==std::round(vw*.75f-initial.w/2));
        nearest.slot.sx=.7f;++nearest.slot.generation;nearest.slot.observedMs+=20;publishHead();
        assert(boxes.front().x==std::round(vw*.7f-initial.w/2));
        nearest.slot.sx=.65f;nearest.slot.token=nearest.row.token=504;nearest.slot.observedMs+=20;
        nearest.slot.distanceCm=600;publishHead();
        assert(boxes.front().x==std::round(vw*.65f-initial.w/2)&&boxes.front().h==initial.h&&uploads==warm);
        assert(display.visible(504)&&!display.visible(501)&&countGdi()==afterBar);
        const auto nearBox=boxes.front();
        const auto nearDraw=lastBox;
        const int warmCreates=created;
        auto close=[](float a,float b){return std::abs(a-b)<.001f;};
        for(auto [distance,scale]:{std::pair{601u,1.f-.35f/900}, {1050u,.825f}, {1500u,.65f}, {2000u,.65f}}){
            nearest.slot.distanceCm=distance;
            ++nearest.slot.motionEpoch;nearest.slot.observedMs+=20;publishHead();
            const auto box=boxes.front();
            assert(close(lastBox.w,nearDraw.w*scale)&&close(lastBox.h,nearDraw.h*scale));
            assert(close(box.w,nearBox.w*scale)&&close(box.h,nearBox.h*scale));
            assert(std::abs(box.x+box.w/2-vw*.65f)<=.5f&&std::abs(box.y+box.h-vh*.3f+6)<=.5f);
            assert(uploads==warm&&created==warmCreates);
        }
        display.configure(ini);configure(display);
        // Publish a new observation to submit the restored style draft.
        nearest.slot.observedMs+=20;publishHead();
        assert(display.visible(504)&&uploads==warm+1&&countGdi()==baseline);
        int beforeDestroy=destroyed;
        display.clear();
        assert(!display.visible(504)&&destroyed==beforeDestroy&&countGdi()==baseline);
        frame();
        assert(boxes.empty()&&!display.visible(504)&&countGdi()==baseline);

        publishHead();
        beforeDestroy=destroyed;
        struct HeadJournal : cue::EventTap {
            unsigned hides{};
            void push(const char* name,const cue::Choice& c,U,P,P)override{
                if(c.token==504&&std::string_view(name)=="hud_hide")++hides;
            }
        } headJournal;
        cue::Trace headTrace;headTrace.tap=&headJournal;
        display.drainHud(headTrace);
        frame();
        frameContext.publishDuringDraw=[&]{
            nearest.slot.sx+=.01f;
            ++nearest.slot.observedMs;
            display.publish({},now,nullptr,false,{nearest});
        };
        frame();
        display.drainHud(headTrace);
        assert(!frameContext.publishDuringDraw&&display.visible(504)&&display.headVisible(504)&&!headJournal.hides);
        frameContext.clearDuringDraw=&display;
        frame();
        assert(!frameContext.clearDuringDraw&&!display.presenting(504)&&!display.visible(504));
        assert(destroyed==beforeDestroy&&countGdi()==baseline);
        frame();
        assert(boxes.empty()&&destroyed==beforeDestroy+1&&countGdi()==baseline);

        auto wide=nearest;
        wide.row.text=std::string(70,'W')+"\n双语字幕";
        display.anchors[1].widthBP=1500;
        display.publish({},now,nullptr,false,{wide});
        frame();
        assert(display.visible(504)&&boxes.size()==1&&boxes.front().w<=vw*.15f+20);
        display.clear();frame();
        display.anchors[1].widthBP=0;

        for(int mode:{0,1}){
            auto& style=display.anchors[1];
            style.mode(mode);style.backdrop=50;style.opacity=0;
            drawnAlpha.clear();
            publishHead();
            assert(display.visible(504)&&boxes.front().w>0&&style.backdrop==50);
            assert(drawnAlpha.size()==1&&drawnAlpha.back()>0&&style.opacity==0);
            assert(style.type.privateFonts()&&frameContext.renderedFonts==style.type.privateFonts());
            display.clear();frame();
        }
        auto& style=display.anchors[1];
        style.mode(2);style.opacity=100;style.x=1;style.align=VISE_TEXT_ALIGN_LEFT;
        failLeft=true;
        display.publish({row(500)},now,nullptr,false,{nearest});
        for(int i=0;i<3;++i)frame();
        assert(!display.custom(1)&&!display.visible(500)&&display.headVisible(504));
        failLeft=false;
        beforeDestroy=destroyed;
        display.publish({},now);
        assert(!display.visible(504)&&destroyed==beforeDestroy);
        assert(display.disconnect(&host)&&!hudCallback&&created==destroyed&&countGdi()==baseline);
        std::cout<<"PASS T05 pending clear, reentrant host draw, stale confirmation and drained disconnect\n";
        std::cout<<"PASS T05 four independent HUD layers, fixed HUD avoidance, preview, smoothing and GDI cleanup\n";
    }
    {
        caption::Layer layer;
        caption::Anchor style;
        style.scale=50;style.overheadScale=150;style.overheadDistance=10;style.widthBP=6000;
        vise_draw_api_v1 hud{};hud.viewport_width=3840;hud.viewport_height=2160;
        OverheadMotion motion;motion.x=1920;motion.y=700;motion.viewport=3840;motion.screen=2160;
        caption::Line text{1,std::wstring(24,L'字')};
        std::vector<Box> drawn,occupied;
        auto tiled=api;tiled.ctx=&drawn;
        tiled.draw=[](void* ctx,uint32_t,float x,float y,float w,float h,float r,float g,float b,float alpha){
            assert(r==1&&g==1&&b==1);
            drawnAlpha.push_back(alpha);
            static_cast<std::vector<Box>*>(ctx)->push_back({x,y,w,h});return 1;
        };
        auto paint=[&](uint32_t distance,float alpha=1.f){
            drawn.clear();occupied.clear();drawnAlpha.clear();
            assert(layer.paintOverhead(tiled,hud,style,text,motion,distance,occupied,alpha));
            assert(drawn.size()==2&&occupied.size()==1);
        };
        paint(600);
        assert(layer.pixels==81);
        const auto nearTiles=drawn;
        const auto nearBox=occupied.front();
        const int warmCreates=created,warmUploads=uploads;
        style.scale=200;
        paint(1000);
        assert(layer.pixels==81&&created==warmCreates&&uploads==warmUploads);
        for(size_t i=0;i<nearTiles.size();++i){
            assert(std::abs(drawn[i].w-nearTiles[i].w*.65f)<.001f&&std::abs(drawn[i].h-nearTiles[i].h*.65f)<.001f);
            assert(std::abs((drawn[i].x-drawn[0].x)-(nearTiles[i].x-nearTiles[0].x)*.65f)<.001f);
        }
        assert(std::abs(occupied.front().w-nearBox.w*.65f)<.001f);
        const caption::Timing timing{1,1000,2000};
        assert(timing.overheadAlpha(1000)==.65f&&timing.overheadAlpha(1070)>.65f&&
               timing.overheadAlpha(1140)==1.f&&timing.overheadAlpha(1900)==1.f&&
               timing.overheadAlpha(1950)==.5f&&timing.overheadAlpha(2000)==0.f);
        text.opacity=80;
        for(auto [distance,alpha]:{std::pair{750u,1.f},{875u,.725f},{1000u,.45f}}){
            paint(distance,timing.overheadAlpha(1950));
            for(float applied:drawnAlpha)assert(std::abs(applied-alpha*.8f*.5f)<.0001f);
            assert(created==warmCreates&&uploads==warmUploads);
        }
        style.overheadDistance=6;
        paint(601);
        assert(drawn[0].w==nearTiles[0].w&&drawn[0].h==nearTiles[0].h);
        assert(created==warmCreates&&uploads==warmUploads);
        for(int opacity:{60,0,100}){
            text.opacity=opacity;paint(450);
            assert(created==warmCreates&&uploads==warmUploads);
            for(float alpha:drawnAlpha)assert(std::abs(alpha-opacity/100.f)<.0001f);
        }
        style.overheadScale=125;
        paint(600);
        assert(layer.pixels==68&&uploads>warmUploads);
        float backdropAlpha=0.f;
        hud.ctx=&backdropAlpha;
        hud.draw_rect=[](void* ctx,float,float,float,float,float r,float g,float b,float alpha,float radius){
            assert(r==.2f&&g==.4f&&b==.6f&&radius==7.f);
            *static_cast<float*>(ctx)=alpha;
        };
        style.backdrop=60;
        style.overheadDistance=10;
        style.background={0x336699,7,6,false};
        paint(600);
        assert(std::abs(backdropAlpha-.60f)<.0001f);
        layer.clear(tiled);
        assert(created==destroyed);
        std::cout<<"PASS T05 independent base size and proportional tiled GPU draws without texture uploads\n";
    }
    {
        const std::vector<Box> occupied{{800,250,100,40}};
        const OverheadPlacement placement{1000,800,occupied};
        for(const auto& obstacle:{placement.reticle(),occupied.front(),placement.bottom()}){
            OverheadMotion motion;
            const float edge=obstacle.y-30-placement.gap;
            Box ideal{obstacle.x+10,edge+4,70,30};
            const auto displaced=trackOverheadBox(placement,ideal,motion,0.f);
            assert(displaced&&motion.avoiding&&placement.usable(*displaced));
            for(int i=0;i<8;++i){
                ideal.y=edge+(i%2?4.f:-4.f);
                const auto box=trackOverheadBox(placement,ideal,motion,.026f);
                assert(box&&motion.avoiding&&placement.usable(*box)&&box->y<ideal.y);
            }
            ideal.y=edge-25;
            const float prior=motion.avoidOy;
            const auto returning=trackOverheadBox(placement,ideal,motion,.026f);
            assert(returning&&!motion.avoiding&&placement.usable(*returning));
            assert(motion.avoidOy>prior&&motion.avoidOy<0.f);
        }
        std::cout<<"PASS overhead avoidance hysteresis and collision-safe return\n";
    }
    {
        struct Journal : cue::EventTap {
            struct Event {std::string name;P handle,value;};
            std::vector<Event> events;
            void push(const char* name,const cue::Choice& choice,U handle,P value,P)override{
                if(choice.token==901)events.push_back({name,handle,value});
            }
        };
        for(bool testMode:{false,true}){
            CaptionDisplay display;
            assert(display.connect(&host,api));
            display.anchors[1].overhead=1;
            cue::Trace trace;
            Journal journal;
            trace.start=1000;
            if(testMode)trace.tap=&journal;
            display.drainHud(trace);
            cue::Choice choice{};
            choice.token=901;choice.kind=1;choice.text=choice.plain="Motion";
            caption::OverheadRow head{display.formatCurrent(choice,5000),{901,1,1100,1,7,.2f,.3f,800,true}};
            display.publish({},1100,nullptr,false,{head});
            vise_draw_api_v1 draw{};
            draw.size=sizeof draw;draw.viewport_width=2560;draw.viewport_height=1440;
            for(unsigned frame=0;frame<=44;++frame){
                const auto now=1100+frame*26;
                if(frame&&frame%2==0){
                    head.slot.observedMs=now;
                    head.slot.sx+=frame%4==0?.003f:.004f;
                    display.updateOverheadPositions(std::span(&head.slot,1));
                }
                FakeUI::render(display,draw,now);
            }
            display.clearOverhead();
            FakeUI::render(display,draw,2270);
            trace.tap=&journal;
            display.drainHud(trace);
            if(!testMode)assert(journal.events.empty());
            else{
                assert(journal.events.size()==4);
                assert(journal.events[0].name=="hud_show"&&journal.events[0].handle==0&&journal.events[0].value==100);
                const auto& summary=journal.events[1];
                assert(summary.name=="overhead_motion"&&summary.handle==(52u<<16|26u));
                assert((summary.value>>16)>0&&(summary.value&65535)>0);
                assert(journal.events[2].name=="hud_hide"&&journal.events[2].handle==0&&journal.events[2].value==1270);
                assert(journal.events[3].name=="overhead_motion");
            }
            assert(display.disconnect(&host));
        }
        std::cout<<"PASS overhead_motion packing, timer, withdrawal and TestMode gating\n";
    }
    {
        // Real cadence: 52 ms samples and a synthesized frame halfway between.
        for(float speed:{0.f,55.f,135.f,1200.f}){
            OverheadMotion motion;
            lc::overhead::SlotSnapshot slot{1,1,1000,1,1,498.2f/2560,300.f/1440,800,true};
            motion.sample(slot,2560,1440,1000);
            const auto first=motion.predict(1000,false);
            float last=first.first,lastDelta=0.f,jerk=0.f;
            bool fractional=false;
            for(unsigned frame=1;frame<=160;++frame){
                const auto now=1000+frame*26;
                if(frame%2==0){
                    slot.observedMs=now;
                    slot.sx=(500+speed*std::min(frame*.026f,1.04f)+(frame%4==2?1.8f:-1.8f))/2560;
                    slot.distanceCm=frame%4==2?815:785;
                    motion.sample(slot,2560,1440,now);
                }
                motion.advance(now);
                const auto [x,y]=motion.predict(now,false);
                assert(x>=last&&y==first.second&&motion.smoothDistanceCm==800.f);
                const float delta=x-last;
                jerk+=std::abs(delta-lastDelta);
                last=x;lastDelta=delta;
                fractional|=x!=std::round(x);
            }
            if(speed==0)assert(last==first.first&&motion.settled());
            else assert(last>first.first+speed*.9f&&fractional);
            if(speed<=135)assert(jerk/160<.8f);
            if(speed==0||speed==1200)assert(motion.predict(5160).first==std::round(last));
        }
        for(unsigned step:{8u,11u,17u,26u}){
            OverheadMotion motion;
            lc::overhead::SlotSnapshot slot{1,1,1000,1,1,400.f/2560,300.f/1440,800,true};
            motion.sample(slot,2560,1440,1000);
            float last=motion.x;
            for(unsigned ms=step;ms<=1500;ms+=step){
                if(step!=26||ms%52==0){
                    slot.observedMs=1000+ms;
                    const float t=std::clamp(ms*.001f-.15f,0.f,1.f);
                    slot.sx=(400+400*t*t*(3-2*t))/2560;
                    motion.sample(slot,2560,1440,1000+ms);
                }
                const auto predicted=motion.predict(1000+ms,false);
                motion.advance(1000+ms);
                assert(predicted==motion.predict(1000+ms,false)&&motion.x>=last);
                last=motion.x;
            }
            assert(last>790.f);
            slot.observedMs+=step;++slot.motionEpoch;slot.sx=.37f;
            motion.sample(slot,2560,1440,slot.observedMs);
            assert(!motion.vx&&!motion.tvx&&motion.x==slot.sx*2560);
            slot.observedMs+=step;slot.sx=.9f;
            motion.sample(slot,2560,1440,slot.observedMs);
            assert(!motion.vx&&!motion.tvx&&motion.x==slot.sx*2560);
        }
        for(const auto [sx,sy]:{std::pair{-.16f,.4f},{1.16f,.4f},{.3f,-.10f},{.3f,1.14f}}){
            OverheadMotion edge;
            const lc::overhead::SlotSnapshot slot{1,1,1250,1,1,sx,sy,800,true};
            edge.sample(slot,1000,800);
            const auto [x,y]=edge.predict(slot.observedMs);
            const auto box=overheadBox(x,y,100,40,1000,800,{});
            assert(box);
            if(sx<0)assert(box->x==6.f);
            if(sx>1)assert(box->x+box->w==994.f);
            if(sy<0)assert(box->y==6.f);
            if(sy>1)assert(box->y==std::floor(800.f*.86f-40.f-6.f));
        }
        std::cout<<"PASS overhead spring, noisy slow motion and hard stops, subpixel output, scale hold, and reset\n";
    }
    assert(foregroundHits&&clipHits&&packetHits&&failedLowCalls>=2);
    std::cout<<"PASS foreground, clip, raw packet and low hook substitutes reached\n";
    d.fonts.clear();reload.fonts.clear();
    for(auto name:fontFiles)fs::remove(dir/L"fonts"/name);
    assert(fs::remove_all(root/L"lazy-fonts")>0);
    fs::remove(dir/L"song-titles.tsv");fs::remove(dir/L"fonts");fs::remove(dir/L"Levels.ini");fs::remove(dir/L"Display.ini");fs::remove(dir);fs::remove(dir.parent_path());fs::remove(root);
    std::cout<<"PASS in-game HUD, mouse drag, resize, sliders, controls, Chinese alpha, reuse, save/cancel and fallback\n";
}
