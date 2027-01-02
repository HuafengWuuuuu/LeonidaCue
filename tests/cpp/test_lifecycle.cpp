#define LC_TEST
#include "bridge.cpp"
#include "lifecycle_gate.hpp"
#include "cue.hpp"
#include <cassert>
#include <cstdio>
#include <latch>

using namespace std::chrono_literals;

namespace caption {
struct RasterWorkerTest {
    static void before(RasterWorker& worker,bool (*hook)()){worker.beforeRaster=hook;}
    static size_t queued(RasterWorker& worker){
        std::lock_guard guard(worker.mutex);
        return worker.queue.size();
    }
    static bool currentCache(RasterWorker& worker,unsigned revision){
        std::lock_guard guard(worker.mutex);
        return worker.ready.size()==1&&worker.ready.front()->key.fontRevision==revision&&
            worker.readyBytes<=worker.cacheByteLimit;
    }
};
}

struct FakeUI {
    static void render(CaptionDisplay& display,const vise_draw_api_v1& draw){display.render(draw,1000);}
    static uint64_t rasterGeneration(const CaptionDisplay& display){return display.raster.generation();}
    static void renderProfiled(CaptionDisplay& display,const vise_draw_api_v1& draw){display.renderProfiled(draw);}
};

static void rasterUntil(auto predicate){
    const auto deadline=std::chrono::steady_clock::now()+10s;
    while(!predicate()){
        assert(std::chrono::steady_clock::now()<deadline);
        Sleep(1);
    }
}

static void cancelWordRasters(){
    using namespace caption;
    static std::atomic_bool entered{},release{};
    std::atomic_bool idle{true};
    RasterWorker worker(idle);
    RasterWorkerTest::before(worker,+[]{
        entered=true;
        while(!release)Sleep(1);
        return true;
    });
    RasterWorker::Frame before{worker,worker.generation(),1};
    const Line line{.text=L"same glyphs after font reload"};
    const TypefaceBinding type{Typeface{}};
    const auto get=[&](RasterWorker::Frame& frame){
        return frame.getWarp(line,96,8192,VISE_TEXT_ALIGN_CENTER,type,{.glow=2});
    };
    rasterUntil([&]{assert(!get(before));return entered.load();});
    for(int i=0;i<160;++i)
        before.getWarp(Line{.text=std::to_wstring(i)},96,8192,VISE_TEXT_ALIGN_CENTER,type,{});
    assert(RasterWorkerTest::queued(worker)==96);
    worker.invalidate();
    assert(!RasterWorkerTest::queued(worker)&&!get(before)&&idle);
    RasterWorker::Frame after{worker,worker.generation(),2};
    assert(!get(after));
    release=true;
    rasterUntil([&]{const auto result=get(after);return result&&result->warp;});
    assert(!get(before)&&RasterWorkerTest::currentCache(worker,2)&&!idle);
    worker.stop();
    assert(!get(after)&&!worker.start());
    std::puts("PASS 3D raster queue cap 96, in-flight cancellation, font generation and shutdown");
}

struct CanvasLedger {
    std::unordered_set<uint32_t> ids;
    uint32_t nextId{};
    size_t destroyed{};

    caption::CanvasApi api(){
        return {.size=sizeof(caption::CanvasApi),.ctx=this,
            .create=[](void* ctx,uint32_t,uint32_t){
                auto& canvas=*static_cast<CanvasLedger*>(ctx);
                const auto id=++canvas.nextId;
                assert(canvas.ids.insert(id).second);
                return id;
            },
            .update=[](void* ctx,uint32_t id,const uint8_t*,size_t,uint32_t){
                assert(static_cast<CanvasLedger*>(ctx)->ids.contains(id));return 1;
            },
            .draw=[](void* ctx,uint32_t id,float,float,float,float,float,float,float,float){
                assert(static_cast<CanvasLedger*>(ctx)->ids.contains(id));return 1;
            },
            .destroy=[](void* ctx,uint32_t id){
                auto& canvas=*static_cast<CanvasLedger*>(ctx);
                assert(canvas.ids.erase(id)==1);
                ++canvas.destroyed;
            }};
    }
};

static void wordCanvasLifecycle(){
    using namespace caption;
    CanvasLedger legacy,official;
    vise_host_api_v1 host{};
    host.size=sizeof host;
    host.abi_minor=10;
    host.ctx=&official;
    host.register_hud=[](void*,vise_hud_fn,void*,vise_handle_t* handle){
        handle->id=42;return VISE_OK;
    };
    host.unregister_hud=[](void* ctx,vise_handle_t handle){
        assert(handle.id==42);
        static_cast<CanvasLedger*>(ctx)->ids.clear();
        return VISE_OK;
    };
    CaptionDisplay display;
    assert(display.connect(&host,legacy.api()));
    vise_draw_api_v1 draw{};
    draw.viewport_width=640;draw.viewport_height=480;
    draw.size=offsetof(vise_draw_api_v1,create_canvas);
    auto modern=draw;
    modern.size=sizeof modern;
    const auto api=official.api();
    modern.ctx=api.ctx;modern.create_canvas=api.create;modern.update_canvas=api.update;
    modern.draw_canvas=api.draw;modern.destroy_canvas=api.destroy;
    CaptionDisplay::Lyrics3DFrame frame;
    frame.vw=640;frame.vh=480;frame.until=CaptionDisplay::clockMs()+60000;
    frame.count=frame.items.size();
    auto line=std::make_shared<Line>(Line{.text=L"word",.track=42});
    for(size_t i=0;i<frame.count;++i)
        frame.items[i]={.token=i+1,.line=line,.quad={{5,8},{65,8},{65,30},{5,30},true},
                        .alpha=1,.observedMs=1000,.wordBlock=true};
    display.publishLyrics3D(frame);
    FakeUI::render(display,draw);
    assert(legacy.ids.size()==32);
    const auto legacyRevision=FakeUI::rasterGeneration(display);
    FakeUI::renderProfiled(display,modern);
    assert(FakeUI::rasterGeneration(display)>legacyRevision);
    assert(legacy.ids.empty()&&legacy.destroyed==32&&official.ids.size()==32);
    const auto stats=display.takeHudStats();
    assert(stats.drawCalls3D==32&&stats.warpPixels3D&&stats.uploadBytes3D);
    assert(display.takeHudStats()==HudStats{});
    FakeUI::render(display,draw);
    assert(legacy.ids.size()==32&&official.ids.size()==32); // No official draw context yet.
    FakeUI::render(display,modern);
    assert(legacy.ids.empty()&&legacy.destroyed==64&&official.destroyed==32&&official.ids.size()==32);
    const auto oldFont=FakeUI::rasterGeneration(display);
    display.configure(std::filesystem::temp_directory_path()/L"leonidacue-w9-font-reload.ini");
    FakeUI::render(display,modern);
    assert(FakeUI::rasterGeneration(display)>oldFont&&official.destroyed==64&&official.ids.size()==32);
    const auto oldSong=FakeUI::rasterGeneration(display);
    auto newLine=std::make_shared<const Line>(Line{.text=L"new",.track=43});
    for(auto& item:frame.items)item.line=newLine;
    display.publishLyrics3D(frame);
    assert(FakeUI::rasterGeneration(display)>oldSong);
    display.clearLyrics3D();
    FakeUI::render(display,modern);
    assert(official.ids.empty()&&official.destroyed==96);
    display.publishLyrics3D(frame);
    FakeUI::render(display,draw);
    assert(legacy.ids.size()==32);
    FakeUI::render(display,modern);
    FakeUI::render(display,draw);
    assert(legacy.ids.size()==32&&official.ids.size()==32);
    assert(display.disconnect(&host)&&legacy.ids.empty()&&official.ids.empty());
    std::puts("PASS 32 word canvases across both backends, font reload, song change, clear and disconnect");
}

struct Owner {unsigned calls{};};
using Gate=lc::ContextGate<Owner>;
using Registration=lc::ContextRegistration<Owner,unsigned>;

static void contextCallbacks(){
    static Owner owner;
    void* old{};
    {
        Registration registration;
        assert(registration.attach(owner,[&](void* user,unsigned* handle){
            old=user;
            auto lease=Gate::enter(user);
            assert(lease&&!Gate::enter(nullptr)&&!Gate::enter(user,1));
            ++lease->calls;
            *handle=42;
            return true;
        }));
        registration.close();
        assert(registration.drain(Gate::deadline()));
        assert(registration.detach([&](unsigned handle){
            assert(handle==42&&!Gate::enter(old));
            return true;
        }));
    }
    Registration next;
    void* user{};
    assert(next.attach(owner,[&](void* token,unsigned* handle){
        user=token;*handle=42;
        assert(user!=old&&!Gate::enter(old)&&Gate::enter(user));
        auto throws=[&]{
            auto lease=Gate::enter(user);
            assert(lease);
            throw 1;
        };
        try{throws();}catch(int){}
        return true;
    }));
    assert(owner.calls==1);
    next.close();
    assert(next.drain(Gate::deadline()));
    assert(!next.detach([&](unsigned handle)->bool{
        assert(handle==42&&!Gate::enter(user));
        throw 2;
    }));
    assert(!next.attach(owner,[](void*,unsigned*){assert(false);return true;}));
    assert(!next.detach([](unsigned){assert(false);return true;}));

    Registration timeout;
    assert(timeout.attach(owner,[&](void* token,unsigned* handle){user=token;*handle=42;return true;}));
    std::latch leased(1),finish(1);
    std::thread callback([&]{
        auto lease=Gate::enter(user);
        assert(lease);
        leased.count_down();
        finish.wait();
        ++lease->calls;
    });
    leased.wait();
    timeout.close();
    assert(!Gate::enter(user)&&!timeout.drain(Gate::Clock::now()+2ms));
    assert(!timeout.detach([](unsigned){assert(false);return true;}));
    finish.count_down();
    callback.join();
    assert(owner.calls==2&&timeout.drain(Gate::deadline()));
    assert(!timeout.detach([](unsigned){assert(false);return true;}));

    Registration reentrant;
    assert(!reentrant.attach(owner,[&](void* token,unsigned* handle){
        auto lease=Gate::enter(token);
        assert(lease);
        reentrant.close();
        assert(!reentrant.drain(Gate::Clock::now()));
        assert(!Gate::enter(token));
        *handle=42;
        return true;
    }));
    assert(!reentrant.detach([](unsigned){assert(false);return true;}));

    Registration failedRegistration;
    assert(!failedRegistration.attach(owner,[&](void* token,unsigned*)->bool{
        assert(Gate::enter(token));user=token;throw 3;
    }));
    assert(!Gate::enter(user));
    failedRegistration.close();
    assert(!failedRegistration.detach([](unsigned){assert(false);return true;}));
    std::puts("PASS registration identity, synchronous reentry, unwind, and retained shutdown");
}

static void decoupledCycles(){
    lc::DecoupledGate gate;
    for(unsigned i=1;i<=200;++i){
        assert(gate.start(i)&&!gate.start(i+1));
        {
            auto lease=gate.enter();
            assert(lease&&lease.current()&&lease.payload()==i&&lease.generation()==2*i-1);
            gate.close();
            assert(!lease.current()&&!gate.enter()&&!gate.drain(0ms)&&!gate.start(i+1));
        }
        assert(gate.drain(0ms));
    }
    assert(gate.start(201));
    for(unsigned i=0;i<100000;++i){
        auto lease=gate.enter();
        assert(lease.current()&&lease.payload()==201);
    }
    gate.close();
    assert(gate.drain(0ms));
    std::puts("PASS 200 gate cycles, held-lease timeout, and 100000 steady observations");
}

static void reentrantDrain(){
    static Owner owner;
    Registration registration;
    void* token{};
    assert(registration.attach(owner,[&](void* user,unsigned*){
        token=user;
        return true;
    }));
    {
        auto lease=Gate::enter(token);
        assert(lease);
        registration.close();
        // The held lease can only complete after this call returns.
        const auto until=Gate::Clock::now()+1s;
        assert(!registration.drain(until)&&Gate::Clock::now()<until);
        assert(!Gate::enter(token));
    }
    assert(registration.drain(Gate::deadline()));
    assert(!registration.detach([](unsigned){assert(false);return true;}));
    std::puts("PASS same-thread shutdown rejects its own drain without waiting");
}

static void concurrentCycles(){
    lc::DecoupledGate gate;
    using Word=lc::DecoupledGate::Word;
    struct Cell {
        std::atomic_flag busy{};
        Word generation{},payload{},checksum{};
    };
    std::array<Cell,4> cells{};
    std::array<std::atomic<unsigned>,4> written{};
    std::array<std::atomic<unsigned>,2> read{};
    std::atomic_bool stop{};
    std::latch ready(6);
    std::array<std::thread,6> threads;
    auto publish=[&](unsigned j){
        auto lease=gate.enter();
        if(!lease)return;
        assert(lease.payload()==lease.generation()+7);
        auto& cell=cells[j];
        if(cell.busy.test_and_set(std::memory_order_acquire))return;
        if(lease.current()){
            cell.generation=lease.generation();
            cell.payload=lease.payload();
            cell.checksum=cell.generation^cell.payload;
            ++written[j];
        }
        cell.busy.clear(std::memory_order_release);
    };
    auto inspect=[&](unsigned reader,unsigned j){
        auto lease=gate.enter();
        if(!lease)return;
        auto& cell=cells[j];
        if(cell.busy.test_and_set(std::memory_order_acquire))return;
        if(lease.current()&&cell.generation==lease.generation()){
            assert(cell.payload==lease.payload()&&cell.checksum==(cell.generation^cell.payload));
            ++read[reader];
        }
        cell.busy.clear(std::memory_order_release);
    };
    for(unsigned i=0;i<threads.size();++i)threads[i]=std::thread([&,i]{
        ready.count_down();
        while(!stop.load()){
            if(i<cells.size())publish(i);
            else for(unsigned j=0;j<cells.size();++j)inspect(i-4,j);
            // Leave space for the controller to drain unconditional entries.
            std::this_thread::yield();
        }
    });
    ready.wait();
    for(unsigned i=0;i<200;++i){
        const auto until=lc::DecoupledGate::Clock::now()+2s;
        while(!gate.restart(2*i+8))assert(lc::DecoupledGate::Clock::now()<until);
        if(i==0)while(!read[0]||!read[1]||!written[0]||!written[1]||!written[2]||!written[3]){
            assert(lc::DecoupledGate::Clock::now()<until);
            std::this_thread::yield();
        }
        std::this_thread::yield();
        gate.close();
    }
    stop=true;
    for(auto& thread:threads)thread.join();
    assert(gate.drain(0ms));
    std::puts("PASS four writers, two readers, and 200 concurrent cycles with coherent cells");
}

static void emptyTraceEvent(){
    struct Tap final : cue::EventTap {
        unsigned calls{};
        void push(const char* name,const cue::Choice& choice,cue::U handle,cue::P value,cue::P sample) override{
            assert(std::strcmp(name,"ready")==0&&choice.token==0&&choice.kind==0);
            assert(choice.id.empty()&&choice.text.empty()&&choice.original.empty());
            assert(handle==0&&value==0&&sample==0);
            ++calls;
        }
    } tap;
    cue::Trace trace;
    trace.event("ready");
    trace.tap=&tap;
    trace.event("ready");
    assert(tap.calls==1);
    trace.tap=nullptr;
    trace.event("ready");
    assert(tap.calls==1);
    std::puts("PASS empty trace event with and without an event tap");
}

static void runtimeIni(){
    const auto root=lc::fs::temp_directory_path()/(L"lc-ini-"+std::to_wstring(GetCurrentProcessId()));
    const auto folder=root/L"plugins/LeonidaCue";
    lc::fs::create_directories(folder);
    const auto path=folder/L"LeonidaCue.ini";
    const std::string text=
        "[leonidacue]\r\n;PerfSampling=0\r\n PanelHotkey = Ctrl+F11 \r\n"
        "TestMode = 1\r\nPerfSampling = 1\r\n"
        "[Other]\r\nTestMode=0\r\nPanelHotkey=F1\r\nPerfSampling=0\r\n";
    lc::Runtime runtime;
    runtime.root=root;
    auto check=[&]{
        runtime.configure();
        assert(runtime.hotkey.key==VK_F11&&runtime.hotkey.mods==1&&!runtime.hotkey.invalid);
        assert(runtime.testMode&&runtime.live.sampleStages);
    };
    for(const auto* bom:{"\xef\xbb\xbf",""}){
        std::ofstream(path,std::ios::binary)<<bom<<text;
        check();
    }
    {
        std::ofstream file(path,std::ios::binary);
        file<<"\xff\xfe";
        for(const char ch:text){file.put(ch);file.put(0);}
    }
    check();
    std::ofstream(path,std::ios::binary)<<"[LeonidaCue]\nTestMode=\"1\"\nPerfSampling=0x1 ; comment\n";
    runtime.configure();
    assert(runtime.testMode&&runtime.live.sampleStages);
    std::ofstream(path,std::ios::binary)<<"\xef\xbb\xbf[LeonidaCue]\nTestMode=0\nPerfSampling=1\n";
    runtime.configure();
    assert(!runtime.testMode&&!runtime.live.sampleStages&&runtime.hotkey.key==VK_OEM_PLUS);
    lc::fs::remove(path);
    lc::fs::remove(folder);
    lc::fs::remove(folder.parent_path());
    lc::fs::remove(root);
    std::puts("PASS shared runtime INI parsing for UTF-8 BOM, ANSI and UTF-16LE");
}

static void retryPosition(){
    lc::P token{};
    vise_host_api_v1 api{};
    api.ctx=&token;
    api.emit_event=[](void* context,vise_str_view_t event,vise_str_view_t data,uint32_t)->vise_status_t{
        assert(std::string_view(event.data,event.len)=="leonida.caption.notification");
        const std::string_view packet(data.data,data.len);
        const auto start=packet.find(R"("token":)");
        if(start!=packet.npos){
            auto& token=*static_cast<lc::P*>(context);
            assert(std::from_chars(packet.data()+start+8,packet.data()+packet.size(),token).ec==std::errc{});
        }
        return VISE_OK;
    };
    lc::Live live;
    live.ui=std::make_unique<NativeDialogue>(&api);
    live.ui->display.anchors[0].mode(1);
    live.trace.now=1000;
    assert(live.ui->previewNative(0,live.trace));
    std::vector<lc::Live::Ticket*> options;
    live.ui->tick(options,live.trace);
    assert(token&&live.ui->presenting(token));
    auto& source=live.states[0];
    source.advanced=980;
    auto& ticket=source.ticket;
    ticket.line.token=token;
    source.prev.id.length=1024;
    ticket.line.end=500;
    lc::Block<0x200> node{};
    uint32_t playing=1;
    std::memcpy(node.bytes.data()+0xc0,&playing,sizeof playing);
    ticket.deadline=live.trace.now+501;
    live.retry(0,node,options);
    assert(options.empty()&&ticket.line.position==0);
    ticket.deadline=live.trace.now+500;
    live.retry(0,node,options);
    assert(options.size()==1&&options.front()==&ticket&&ticket.line.position==0);
    options.clear();
    ticket.deadline=live.trace.now+499;
    live.retry(0,node,options);
    assert(options.size()==1&&ticket.line.position==1);
    std::puts("PASS retry rejects impossible remaining time and accepts exact and adjacent boundaries");
}

static void dragText(){
    lc::Runtime runtime;
    runtime.configure();
    runtime.panel=true;
    runtime.appearanceOpen=true;
    runtime.live.selected=0;
    auto& anchor=runtime.live.ui->display.anchors[0];
    anchor.mode(2);anchor.x=50;anchor.y=50;anchor.xFine=237;
    runtime.beginEdit();
    runtime.updatePreview();
    menu::Frame frame;
    frame.page=menu::Page::Editor;frame.selection=0;frame.modeIndex=2;
    frame.vw=1000;frame.vh=1000;frame.captionHandles=true;
    frame.styleTarget=runtime.layout.styleTarget;
    frame.captions[0]={340,440,300,100};
    runtime.pointer(frame,490,490,true);
    runtime.pointer(frame,520,530,true);
    runtime.pointer(frame,520,530,false);
    assert(anchor.x==53&&anchor.y==54&&anchor.xFine==0);
    runtime.finishEdit(true);
    assert(anchor.x==50&&anchor.y==50&&anchor.xFine==237);
    std::puts("PASS text drag clears fine X and cancellation restores the original anchor");
}

static void statusPayload(bool print){
    struct Events {unsigned count{};std::string json;} events;
    vise_host_api_v1 api{};
    api.ctx=&events;
    api.emit_event=[](void* context,vise_str_view_t event,vise_str_view_t data,uint32_t)->vise_status_t{
        assert(std::string_view(event.data,event.len)=="leonida.bridge.status");
        auto& events=*static_cast<Events*>(context);
        ++events.count;
        events.json.assign(data.data,data.len);
        return VISE_OK;
    };
    lc::host=&api;
    lc::Runtime runtime;
    runtime.status(1000,"ready");
    if(print)std::puts(events.json.c_str());
    runtime.status(1250,"ready");
    assert(events.count==1);
    runtime.targetState="unsupported";
    runtime.status(1500,"ready");
    assert(events.count==2&&events.json.find(R"("target":"unsupported")")!=std::string::npos);
    runtime.testMode=true;
    runtime.rec=std::make_unique<lc::calibration::Recorder>();
    runtime.rec->ready=true;runtime.rec->seconds=42;
    runtime.status(1750,"ready");
    assert(events.count==3);
    if(print)std::puts(events.json.c_str());
    lc::host=nullptr;
    if(!print)std::puts("PASS bridge status deduplicates idle emissions and preserves state changes");
}

static void pauseEntry(){
    struct Host {
        int32_t available=1;
        unsigned registrations{},returns{},unregistrations{};
        bool active{};
        lc::Runtime* runtime{};
        vise_pause_entry_desc_v1 entry{};
    } fake;
    vise_host_api_v1 api{};
    api.ctx=&fake;
    api.query_capability=[](void* ctx,vise_str_view_t name,int32_t* available){
        assert(std::string_view(name.data,name.len)=="pause_menu");
        *available=static_cast<Host*>(ctx)->available;
        return VISE_OK;
    };
    api.register_pause_entry=[](void* ctx,const vise_pause_entry_desc_v1* desc,vise_handle_t* handle){
        auto& host=*static_cast<Host*>(ctx);
        ++host.registrations;
        assert(desc->size==VISE_PAUSE_ENTRY_DESC_V15_SIZE&&desc->flags==0);
        assert(std::string_view(desc->label.data,desc->label.len)=="Leonida Cue");
        std::memcpy(&host.entry,desc,desc->size);
        *handle={42,1};
        return VISE_OK;
    };
    api.set_pause_page_active=[](void* ctx,vise_handle_t handle,int32_t active){
        assert(handle.id==42&&handle.generation==1);
        static_cast<Host*>(ctx)->active=active!=0;
        return VISE_OK;
    };
    api.return_to_pause_entry=[](void* ctx,vise_handle_t handle){
        auto& host=*static_cast<Host*>(ctx);
        assert(handle.id==42&&handle.generation==1&&host.active);
        ++host.returns;
        host.active=false;
        return VISE_OK;
    };
    api.unregister_pause_entry=[](void* ctx,vise_handle_t handle){
        auto& host=*static_cast<Host*>(ctx);
        assert(handle.id==42&&handle.generation==1&&!host.entry.on_select(host.entry.user,handle));
        host.active=false;
        ++host.unregistrations;
        return VISE_OK;
    };
    api.target_image=[](void* ctx,vise_target_image_info_v1*){
        auto& host=*static_cast<Host*>(ctx);
        assert(host.runtime->panel&&host.active);
        // Exit before desktop input handling and catalog startup.
        host.runtime->stopping=true;
        return VISE_ERR_UNAVAILABLE;
    };
    std::atomic_bool cancelled{};
    lc::Runtime runtime(&api,cancelled);
    fake.runtime=&runtime;
    runtime.listen(&api);
    assert(fake.registrations==1&&fake.entry.on_select);
    assert(fake.entry.on_select(fake.entry.user,{42,1})&&!runtime.panel&&!fake.active);
    runtime.tick();
    runtime.stopping=false;
    runtime.closePanel();
    assert(!runtime.panel&&!fake.active&&fake.returns==1);
    runtime.togglePanel();
    assert(runtime.panel&&!fake.active);
    runtime.togglePanel();
    assert(!runtime.panel&&fake.returns==1);
    assert(runtime.disconnectCallbacks(&api)&&fake.unregistrations==1);
    assert(!fake.entry.on_select(fake.entry.user,{42,1}));
    fake.available=0;
    lc::Runtime disabled(&api,cancelled);
    disabled.listen(&api);
    assert(disabled.disconnectCallbacks(&api));
    assert(fake.registrations==1&&fake.unregistrations==1);
    api.query_capability=nullptr;
    lc::Runtime legacy(&api,cancelled);
    legacy.listen(&api);
    assert(legacy.unlisten(&api)&&fake.registrations==2&&fake.unregistrations==2);
    api.unregister_pause_entry=nullptr;
    lc::Runtime incomplete(&api,cancelled);
    incomplete.listen(&api);
    assert(incomplete.unlisten(&api)&&fake.registrations==2);
    std::puts("PASS pause entry registration, script tick handoff, return and callback teardown");
}

static void packagePaths(){
    const auto root=lc::fs::temp_directory_path()/(L"lc-package-"+std::to_wstring(GetCurrentProcessId()));
    const auto package=root/L"VISE 测试/packages/leonidacue";
    const auto module=package/L"plugins/LeonidaAudioBridge.asi";
    const auto data=package/L"LeonidaCue";
    lc::fs::create_directories(data);
    assert(lc::packageDataDirectory(module).empty());
    std::ofstream(package/L"vise.mod.json")<<"{}";
    std::ofstream(data/L"LeonidaCue.ini")<<"[LeonidaCue]\nPanelHotkey=F10\n";
    assert(lc::packageDataDirectory(module)==data);
    assert(lc::packageDataDirectory(package/L"LeonidaAudioBridge.asi").empty());
    assert(lc::packageDataDirectory(package/L"plugins/Other.asi").empty());
    {
        lc::Runtime runtime;
        runtime.root=package.parent_path().parent_path();
        assert(runtime.bootstrap.dataDirectory(runtime.root)==runtime.root/L"plugins/LeonidaCue");
        runtime.bootstrap.packageDirectory=lc::packageDataDirectory(module);
        runtime.configure();
        assert(runtime.hotkey.key==VK_F10);
        assert(runtime.presetsPath==data/L"Presets.ini");
        assert(runtime.live.levelsPath==data/L"Levels.ini");
        assert(runtime.root==package.parent_path().parent_path());
    }
    lc::fs::remove_all(root);
    std::puts("PASS package paths select bundled data and preserve the VISE root");
}

int main(int argc,char** argv){
    if(argc==2&&std::string_view(argv[1])=="--status-json"){statusPayload(true);return 0;}
    _set_error_mode(_OUT_TO_STDERR);
    runtimeIni();
    cancelWordRasters();
    wordCanvasLifecycle();
    packagePaths();
    retryPosition();
    dragText();
    statusPayload(false);
    contextCallbacks();
    pauseEntry();
    reentrantDrain();
    decoupledCycles();
    concurrentCycles();
    emptyTraceEvent();
}
