#define LC_TEST
#include "subtitles_adapter.hpp"
#include "panel.hpp"
#include <set>
#include <cassert>
#include <iostream>
#include <type_traits>
using namespace lc;

namespace cue {
struct CatalogTestAccess {
    static const void* base(const Catalog& catalog){return catalog.view;}
    static size_t verifyProjections(const Catalog& catalog){
        assert(catalog.projectionReady());
        size_t count=0;
        for(cue::U i=0;i<catalog.n;++i){
            const auto& k=catalog.entries[i].key;
            if(k.layout!=2&&k.layout!=37)continue;
            assert(k.ordinal<=UINT16_MAX&&k.rate<=UINT16_MAX);
            assert(catalog.mayMatchProjection(B(k.layout),H(k.ordinal),k.samples,H(k.rate),k.extent));
            ++count;
        }
        assert(count*100<=catalog.projection.size()*65);
        return count;
    }
    static inline Catalog::MapView3 real{};
    static inline std::vector<uintptr_t> attempts;
    static inline size_t failures{};
    static inline const void* mapped{};

    static PVOID WINAPI record(HANDLE mapping,HANDLE process,PVOID base,ULONG64 offset,
                               SIZE_T size,ULONG allocation,ULONG protection,
                               MEM_EXTENDED_PARAMETER* parameter,ULONG count){
        assert(process==GetCurrentProcess()&&!base&&!offset&&!size&&!allocation);
        assert(protection==PAGE_READONLY&&count==1&&parameter);
        assert(parameter->Type==MemExtendedParameterAddressRequirements&&parameter->Pointer);
        const auto& req=*static_cast<const MEM_ADDRESS_REQUIREMENTS*>(parameter->Pointer);
        assert(!req.HighestEndingAddress&&!req.Alignment);
        attempts.push_back(reinterpret_cast<uintptr_t>(req.LowestStartingAddress));
        if(attempts.size()<=failures)return nullptr;
        auto result=real(mapping,process,base,offset,size,allocation,protection,parameter,count);
        mapped=result;
        return result;
    }
    static bool probe(){
        real=Catalog::resolveMapView3();
        return real!=nullptr;
    }
    static void inject(size_t failCount){
        failures=failCount;
        attempts.clear();
        mapped=nullptr;
        Catalog::mapView3Resolver=[]()->Catalog::MapView3{return record;};
    }
    static void unavailable(){
        Catalog::mapView3Resolver=[]()->Catalog::MapView3{return nullptr;};
    }
    static void restore(){Catalog::mapView3Resolver=Catalog::resolveMapView3;}
};

struct TraceTestAccess {
    static bool asynchronous(const Trace& t){return t.async&&t.async->worker.joinable();}
    static size_t capacity(){return Trace::Async::capacity;}
    static bool drained(const Trace& t){return t.async->head.load()==t.async->tail.load();}
    static void startWithReadOnlyFile(Trace& t,FILE* file){
        t.f=file;
        t.async=std::unique_ptr<Trace::Async>(new Trace::Async);
        t.async->worker=std::thread([&t,file]{t.writeAsync(file,*t.async);});
    }
};
}

static void lyricClockAndStaff(){
    using caption::LyricClock;
    LyricClock clock{250,100,600,1000,true};
    assert(clock.elapsedMs(1100)==250&&clock.elapsedMs(900)==150);
    clock={350,100,600,1100,false};
    assert(clock.elapsedMs(1100)==250&&clock.elapsedMs(9000)==250);
    clock={125,100,600,1200,true};
    assert(clock.elapsedMs(1200)==25&&clock.elapsedMs(UINT64_MAX)==500);
    assert(cue::shiftedLyricPosition(1,-2000)==0);
    assert(cue::shiftedLyricPosition(UINT32_MAX-1,2000)==UINT32_MAX);
    assert(cue::shiftedLyricPosition(5000,3000)==7000);

    using namespace caption;
    LyricPolicy policy{Dual,PrimaryTrack::OriginalFirst,false,true};
    for(auto text:{"♪ 作词：甲 ♪","MIXED BY: A"," // ","●●●","🎵"}){
        assert(selectLyricTracks(text,{},policy).first.text.empty());
        assert(selectLyricTracks("正文",text,policy).first.text=="正文");
    }
    for(auto text:{"九","2","歌词：唱吧","♪ 正文 ♪"})
        assert(!selectLyricTracks(text,{},policy).first.text.empty());
    policy.filterStaffLines=false;
    assert(selectLyricTracks("//",{},policy).first.text=="//");
}

static void catalogMapping(){
    using Access=cue::CatalogTestAccess;
    constexpr uintptr_t high=sizeof(void*)==8?0x0000001000000000ull:0;
    constexpr uintptr_t low=sizeof(void*)==8?0x0000000100000000ull:0;
    const bool highSupported=sizeof(void*)==8&&Access::probe();
    const auto dir=fs::path("build")/
        ("catalog-mapping-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    assert(fs::create_directory(dir));
    const auto path=dir/"catalog.bin";
    const cue::Entry entry{.count=1};
    {
        std::ofstream file(path,std::ios::binary);
        auto write=[&](const auto& value){file.write(reinterpret_cast<const char*>(&value),sizeof value);};
        const cue::U one=1;
        const cue::Cue row{100,200,0,4};
        const cue::U originalIndex[]{0,3},originalSize=3;
        file.write("LC080v1",8);
        write(one);write(one);write(entry);write(row);
        file.write("s\0\0A" "one",7);
        write(originalIndex);write(originalSize);write(one);
        file.write("LCORG02",8);
        assert(file);
    }
    auto handleCount=[]{
        DWORD count{};
        assert(GetProcessHandleCount(GetCurrentProcess(),&count));
        return count;
    };
    auto assertUnmapped=[](const void* base){
        MEMORY_BASIC_INFORMATION info{};
        assert(VirtualQuery(base,&info,sizeof info)==sizeof info&&info.State==MEM_FREE);
    };
    auto verifyFixture=[&](const char* label,uintptr_t minimum){
        const auto handles=handleCount();
        const void* base{};
        {
            cue::Catalog catalog;
            assert(catalog.open(path)&&catalog.loaded()&&catalog.hasOriginals());
            assert(handleCount()==handles);
            base=Access::base(catalog);
            if(Access::mapped)assert(base==Access::mapped);
            assert(reinterpret_cast<uintptr_t>(base)>=minimum);
            MEMORY_BASIC_INFORMATION info{};
            assert(VirtualQuery(base,&info,sizeof info)==sizeof info);
            assert(info.Type==MEM_MAPPED&&info.Protect==PAGE_READONLY);
            const auto found=catalog.lookup(entry.key);
            cue::Choice line;
            assert(found&&catalog.resolve(*found,100,line,true));
            assert(line.id=="s"&&line.plain=="A"&&line.original=="one");
            std::cout<<"PASS catalog "<<label<<" at "<<base<<"\n";
        }
        assertUnmapped(base);
        assert(handleCount()==handles);
    };
    if(highSupported){
        verifyFixture("64 GiB minimum",high);
        {
            cue::Catalog real;
            assert(real.open("build/catalog.bin")&&real.hasOriginals());
            const auto base=Access::base(real);
            assert(reinterpret_cast<uintptr_t>(base)>=high);
            std::cout<<"PASS real catalog 64 GiB minimum at "<<base<<"\n";
        }
        Access::inject(1);
        verifyFixture("4 GiB minimum after first failure",low);
        assert((Access::attempts==std::vector<uintptr_t>{high,low}));
        assert(Access::mapped);
        Access::inject(2);
        verifyFixture("legacy mapping after both failures",0);
        assert((Access::attempts==std::vector<uintptr_t>{high,low}));
        assert(!Access::mapped);
    }else{
        std::cout<<"SKIP constrained catalog mapping without 64-bit MapViewOfFile3\n";
    }
    Access::unavailable();
    verifyFixture("legacy mapping without MapViewOfFile3",0);
    for(auto contents:{std::string_view("BAD080v1\0\0\0\0\0\0\0",16),
                      std::string_view("LC080v1\0\1\0\0\0\1\0\0",16),
                      std::string_view("LC080v1",7)}){
        // An illegal signature and a truncated entry table both reach the view;
        // a file shorter than the header is rejected before mapping.
        {
            std::ofstream file(path,std::ios::binary|std::ios::trunc);
            file.write(contents.data(),contents.size());
            assert(file);
        }
        if(highSupported)Access::inject(0);
        const auto handles=handleCount();
        cue::Catalog invalid;
        assert(!invalid.open(path)&&!invalid.loaded()&&!invalid.hasOriginals());
        assert(!Access::base(invalid)&&"Rejected catalog must release its mapped view immediately");
        assert(handleCount()==handles);
        if(highSupported){
            assert(bool(Access::mapped)==(contents.size()>=16));
            if(Access::mapped)assertUnmapped(Access::mapped);
        }
    }
    Access::restore();
    std::cout<<"PASS catalog rejects illegal and truncated files and releases views and handles\n";
    assert(fs::remove(path));
    assert(fs::remove(dir));
}

static void openTemporaryTrace(cue::Trace& trace){
    FILE* file{};
    assert(!tmpfile_s(&file));
    trace.f=file;
}

static void traceWriter(){
    using Access=cue::TraceTestAccess;
    const auto root=fs::path("build/trace_writer")/
                    (std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    auto paths=[](const fs::path& dir){
        std::vector<fs::path> files;
        for(const auto& file:fs::directory_iterator(dir))files.push_back(file.path());
        return files;
    };
    auto bytes=[](const fs::path& file){
        std::ifstream stream(file,std::ios::binary);
        assert(stream);
        return std::string(std::istreambuf_iterator<char>(stream),{});
    };
    auto only=[&](const fs::path& dir){
        auto files=paths(dir);
        assert(files.size()==1);
        return bytes(files.front());
    };
    auto waitFor=[](auto ready){
        const auto until=GetTickCount64()+5000;
        while(!ready()&&GetTickCount64()<until)Sleep(1);
        return ready();
    };
    auto rows=[](cue::Trace& trace){
        cue::Choice c;
        c.kind=3;c.id="试听-asset";c.cue=12;c.position=14;c.start=10;c.end=20;
        c.station=0x1a;c.track=0xfe2b;
        for(U i=0;i<64;++i){
            trace.now=1000+i;
            c.token=0x1'0000'0000+i;
            const auto what="event_"+std::to_string(i);
            trace.event(what.c_str(),c,11,0x2'0000'0000+i);
        }
    };
    // Keep the test deterministic when launched from a synchronous session.
    const auto length=GetEnvironmentVariableW(L"LC_DIAG_SYNC",nullptr,0);
    std::wstring saved(length,L'\0');
    if(length){
        assert(GetEnvironmentVariableW(L"LC_DIAG_SYNC",saved.data(),length)<length);
        assert(SetEnvironmentVariableW(L"LC_DIAG_SYNC",nullptr));
    }
    cue::Trace trace;
    trace.event("disabled");
    assert(!trace.f&&!Access::asynchronous(trace)&&!trace.dropped());
    trace.open(root/"sync",1000,true);
    assert(trace.f&&!Access::asynchronous(trace));
    rows(trace);
    assert(ftell(trace.f)>0&&!trace.dropped());
    trace.close();
    const auto expected=only(root/"sync");
    assert(expected.find("0\tevent_0\t4294967296\t3\t试听-asset\t12\t14\t10\t20\t0000001a\t0000fe2b\t11\t8589934592\n")
           !=std::string::npos);

    trace.open(root/"async",1000);
    assert(trace.f&&Access::asynchronous(trace));
    rows(trace);
    trace.close();
    trace.close();
    assert(!trace.f&&!Access::asynchronous(trace));
    assert(only(root/"async")==expected);
    {
        cue::Trace reload;
        reload.open(root/"reload",1000);
        rows(reload);
        reload.open(root/"reload",1000); // Drain the previous session before opening.
        assert(reload.f&&Access::asynchronous(reload));
        rows(reload);
    }
    const auto reloaded=paths(root/"reload");
    assert(reloaded.size()==2);
    for(const auto& file:reloaded)assert(bytes(file)==expected);

    trace.open(root/"pressure",1000);
    FILE* file=trace.f;
    assert(file&&Access::asynchronous(trace));
    const auto capacity=Access::capacity();
    _lock_file(file);
    std::atomic_bool produced{};
    std::thread producer([&]{
        for(P i=0;i<capacity+17;++i)trace.event("burst",{},0,i);
        produced=true;
    });
    const auto nonblocking=waitFor([&]{return produced.load();});
    const auto dropped=trace.dropped();
    _unlock_file(file);
    producer.join();
    assert(nonblocking&&dropped==17);
    assert(waitFor([&]{return Access::drained(trace);}));
    const std::string burstPrefix="0\tburst\t0\t0\t\t0\t0\t0\t0\t00000000\t00000000\t0\t";
    size_t burstSize=expected.find('\n')+1;
    for(P i=0;i<capacity;++i)burstSize+=burstPrefix.size()+std::to_string(i).size()+1;
    assert(waitFor([&]{const long offset=ftell(file);return offset>=0&&size_t(offset)>burstSize;}));
    trace.event("recovered",{},0,999);
    trace.close();
    assert(trace.dropped()==17);
    std::istringstream stream(only(root/"pressure"));
    std::string row;
    assert(std::getline(stream,row)&&row.starts_with("ms\tevent"));
    P burst=0,reported=0,recovered=0;
    while(std::getline(stream,row)){
        const auto value=std::stoull(row.substr(row.rfind('\t')+1));
        assert(std::count(row.begin(),row.end(),'\t')==12);
        if(row.starts_with("0\tburst\t"))assert(value==burst++);
        else if(row.starts_with("0\ttrace_dropped\t"))reported+=value;
        else {
            assert(row.starts_with("0\trecovered\t")&&value==999&&burst==capacity);
            ++recovered;
        }
    }
    assert(burst==capacity&&reported==17&&recovered==1);

    assert(SetEnvironmentVariableW(L"LC_DIAG_SYNC",L"1"));
    trace.open(root/"fallback",1000);
    assert(trace.f&&!Access::asynchronous(trace)&&!trace.dropped());
    rows(trace);
    trace.close();
    assert(only(root/"fallback")==expected);
    assert(SetEnvironmentVariableW(L"LC_DIAG_SYNC",length?saved.c_str():nullptr));

    FILE* readOnly{};
    assert(!_wfopen_s(&readOnly,paths(root/"sync").front().c_str(),L"rb"));
    Access::startWithReadOnlyFile(trace,readOnly);
    assert(waitFor([&]{return !trace.f;}));
    trace.close();
    assert(!Access::asynchronous(trace));
    fs::remove_all(root);
    std::cout<<"PASS Trace FIFO, TSV parity, drain, re-open, nonblocking overload, sync modes and write failure\n";
}
struct FakeUI {
    using Ticket=NativeDialogue::Ticket;
    static void lyrics(B* mem);
    static void expireHud(CaptionDisplay& display,P now){
        assert(display.pending.size()==1&&display.pending.front().until<=now);
        display.updatePainted({}, {}, now, false, 0);
    }
    struct NativeFixture {
        B* image=static_cast<B*>(VirtualAlloc(nullptr,0xb000000,MEM_RESERVE,PAGE_READWRITE));
        alignas(16) B manager[0x1000]{}, replacement[0x1000]{}, table[0x710]{};
        std::array<U,16> ids{};
        P base()const{return P(image);}
        static void put(B* p,auto value){std::memcpy(p,&value,sizeof value);}
        NativeFixture(){
            assert(image);
            for(auto rva:{dialogue::NativeOutput::manager_rva,dialogue::NativeOutput::next_id_rva})
                assert(VirtualAlloc(image+rva,8,MEM_COMMIT,PAGE_READWRITE));
            use(manager);
            next(123);
        }
        ~NativeFixture(){assert(VirtualFree(image,0,MEM_RELEASE));}
        void use(B* m){
            put(image+dialogue::NativeOutput::manager_rva,P(m));
            put(m+0x68,20u);
        }
        void next(U id){put(image+dialogue::NativeOutput::next_id_rva,id);}
        void show(std::initializer_list<std::pair<U,const std::string*>> rows,B* m=nullptr){
            if(!m)m=manager;
            put(m+4,1u);put(m+8,U(ids.size()));put(m+12,U(rows.size()));put(m+16,P(ids.data()));
            put(m+0x58,1u);put(m+0x60,P(table));
            std::memset(table,0xff,16);
            U index=0,records=0;
            for(const auto& [id,text]:rows){
                ids[index++]=id;
                if(!text)continue;
                U h=id;h=(h^(h>>16))*0x85ebca6b;h=(h^(h>>13))*0xc2b2ae35;h^=h>>16;
                auto* entry=table+16+records*0x70;
                table[records++]=h&127;
                put(entry,id);put(entry+32,P(text->data()));
                put(entry+40,H(text->size()));put(entry+42,H(text->size()+1));
                entry[47]=0;
            }
            put(m+0x5c,records);
        }
    };
    static Ticket makeTicket(U kind,P token,const char* text){
        Ticket t{};
        t.line.kind=kind;t.line.token=token;t.line.cue=U(token);
        t.line.id=t.line.text=t.line.plain=text;t.line.end=1000;
        return t;
    }
    static void bindHud(NativeDialogue& ui,const NativeFixture& fixture){
        ui.native_.base_=fixture.base();
    }
    static void nativeBilingualSubtitles(){
        cue::Trace trace;trace.now=1000;
        auto check=[&](std::vector<Ticket*> options,const std::string& expected,int language=caption::Dual,
                       caption::PrimaryTrack primary=caption::PrimaryTrack::OriginalFirst){
            NativeFixture fixture;
            NativeDialogue ui(nullptr);
            bindHud(ui,fixture);
            ui.display.showNotes=0;
            for(auto& anchor:ui.display.anchors){
                anchor.mode(0);
                anchor.language=language;
                anchor.primaryTrack=primary;
            }
            ui.tick(options,trace);
            if(expected.empty())assert(!ui.native_.hasOwner());
            else assert(ui.native_.own_&&ui.native_.own_->text==expected);
        };
        auto police=makeTicket(0,1,"警频");
        police.line.original="Dispatch";
        auto ped=makeTicket(1,2,"路人");
        ped.line.original="Pedestrian";
        auto lyrics=makeTicket(3,3,"歌词");
        lyrics.line.original="Lyrics";
        check({&police},"警频~n~Dispatch");
        check({&lyrics,&ped,&police},"警频~n~Dispatch~n~路人~n~Pedestrian~n~Lyrics~n~歌词");
        ped.line.original.clear();
        lyrics.line.original=lyrics.line.plain;
        check({&lyrics,&ped},"路人~n~歌词");
        auto radio=makeTicket(2,7,"天气");
        radio.line.original="Weather";
        radio.line.text="~HC_0x20D8288E~电台:~s~ 天气";
        check({&radio,&ped,&police},"Dispatch~n~路人~n~~HC_0x20D8288E~电台:~s~ Weather",caption::Original);
        lyrics.line.original.clear();
        check({&lyrics},"歌词",caption::Original);

        auto longLine=makeTicket(3,4,"长字幕");
        for(int i=0;i<329;++i)longLine.line.text+="长"; // 996 UTF-8 bytes
        longLine.line.plain=longLine.line.text;
        longLine.line.original="English";
        check({&longLine},"English");
        const auto chineseFirst=caption::PrimaryTrack::ChineseFirst;
        check({&longLine},longLine.line.text,caption::Dual,chineseFirst);
        assert(!longLine.waiting);
        longLine.line.text+="长";
        check({&longLine},longLine.line.text,caption::Dual,chineseFirst);
        longLine.line.text+="长";
        check({&longLine},"",caption::Dual,chineseFirst);
        assert(longLine.waiting&&!longLine.done);

        // The same line fits bilingually alone, but only its translation fits
        // behind the police row and its native separator.
        longLine=makeTicket(3,5,"");
        longLine.line.text=longLine.line.plain=std::string(975,'x');
        longLine.line.original="English lyrics";
        check({&longLine},longLine.line.text+"~n~English lyrics",caption::Dual,chineseFirst);
        check({&longLine,&police},"警频~n~Dispatch~n~"+longLine.line.text,caption::Dual,chineseFirst);
        assert(!longLine.waiting);
        std::cout<<"PASS native bilingual subtitle groups, duplicate originals and 999 byte fallback\n";
    }
    static void nativeBilingualNotifications(){
        NativeFixture fixture;
        std::vector<std::string> packets;
        vise_host_api_v1 api{};
        api.ctx=&packets;
        api.emit_event=[](void* ctx,vise_str_view_t,vise_str_view_t payload,U){
            static_cast<std::vector<std::string>*>(ctx)->emplace_back(payload.data,payload.len);
            return VISE_OK;
        };
        NativeDialogue ui(&api);
        bindHud(ui,fixture);
        ui.display.showNotes=0;
        for(auto& anchor:ui.display.anchors){
            anchor.mode(1);
            anchor.language=caption::Dual;
        }
        cue::Trace trace;trace.now=1000;
        auto police=makeTicket(0,1,"警频");
        police.line.original="Dispatch";
        auto radio=makeTicket(2,2,"天气");
        radio.line.original="Weather";
        radio.line.station=1;radio.line.track=7;
        auto check=[&](std::vector<Ticket*> options,const std::string& items){
            const auto count=packets.size();
            ui.tick(options,trace);
            assert(packets.size()==count+1&&packets.back()=="{\"items\":["+items+"]}");
        };
        const std::string policeItem=R"({"token":1,"kind":0,"remainingMs":1000,"text":"警频~n~Dispatch"})";
        check({&police},policeItem);
        const std::string radioItem=R"({"token":2,"kind":2,"remainingMs":1000,"text":"天气~n~Weather"})";
        check({&radio,&police},policeItem+","+radioItem);

        auto rebound=radio;
        rebound.line.token=3;rebound.line.position=100;
        trace.now+=100;
        std::vector<Ticket*> options{&police,&rebound};
        ui.tick(options,trace);
        assert(packets.size()==2&&ui.notified(3)&&!ui.notified(2)&&rebound.deadline==2000);
        rebound.line.original="Weather report";
        check(options,R"({"token":1,"kind":0,"remainingMs":900,"text":"警频~n~Dispatch"},)"
                      R"({"token":2,"kind":2,"remainingMs":900,"text":"天气~n~Weather report"})");

        auto replacement=makeTicket(2,4,"交通");
        replacement.line.original="Traffic";
        replacement.line.station=1;replacement.line.track=7;
        police.line.position=police.line.end;
        check({&police,&replacement},R"({"token":4,"kind":2,"remainingMs":1000,"text":"交通~n~Traffic"})");
        trace.now+=1000;
        check({&replacement},"");
        auto song=makeTicket(3,5,"歌名\r\n歌词\n下一句\t尾声");
        check({&song},R"({"token":5,"kind":3,"remainingMs":1000,"text":"歌名~n~歌词~n~下一句 尾声"})");
        auto longLine=makeTicket(0,6,"x");
        for(int i=0;i<86;++i)longLine.line.text+="长";
        longLine.line.plain=longLine.line.text;
        longLine.line.original="English";
        song.line.position=song.line.end;
        check({&song,&longLine},R"({"token":6,"kind":0,"remainingMs":1000,"text":")"+
              longLine.line.text.substr(0,253)+R"("})");
        auto colored=makeTicket(0,7,"~HC_0x142600a0~警频~s~");
        colored.line.original=std::string(246,'E');
        check({&colored},R"({"token":7,"kind":0,"remainingMs":1000,"text":"警频~n~)"+
              colored.line.original+R"("})");
        trace.now+=1000;
        ui.display.anchors[0].language=caption::Original;
        auto original=makeTicket(0,8,"调度");
        original.line.text="~HC_0x96085f9c~调度中心:~s~ 调度";
        original.line.original="Dispatch";
        check({&original},R"({"token":8,"kind":0,"remainingMs":1000,"text":"调度中心: Dispatch"})");
        original.line.original.clear();
        check({&original},R"({"token":8,"kind":0,"remainingMs":1000,"text":"调度中心: 调度"})");
        std::cout<<"PASS native bilingual notification groups, broadcast reuse, replacement, expiry and safe text\n";
    }
    static void outputBounds(){
        NativeFixture fixture;
        NativeDialogue ui(nullptr);
        bindHud(ui,fixture);
        cue::Trace trace;
        trace.now=1000;
        auto police=makeTicket(0,1,"dispatch");
        std::vector<Ticket*> options{&police};
        ui.tick(options,trace);
        const std::string text=ui.native_.own_->text;
        fixture.show({{123,&text}});
        ++trace.now;
        ui.tick(options,trace);
        assert(ui.native_.confirmed(1));
        fixture.show({});
        const auto deadline=ui.native_.own_->end_us/1000;
        auto publish=[&]{
            dialogue::Events events(trace);
            dialogue::NativeOutput::Snapshot state{};
            assert(ui.native_.snapshot(state,events)&&!state.own_active_record&&!state.own_pending_record);
            ui.native_.publish(state,{police.line},{},options,text.size(),0,false,events);
        };
        trace.now=deadline-1;
        publish();
        assert(ui.native_.confirmed(1));
        trace.now=deadline;
        publish();
        assert(!ui.native_.hasOwner());

        struct Capture final : cue::EventTap {
            std::string payload;
            std::vector<uint64_t> remaining;
            void push(const char* event,const cue::Choice&,U,P value,P) override {
                if(std::string_view(event)=="notice_submit")remaining.push_back(value);
            }
        } capture;
        vise_host_api_v1 api{};
        api.ctx=&capture;
        api.emit_event=[](void* ctx,vise_str_view_t,vise_str_view_t payload,U){
            static_cast<Capture*>(ctx)->payload.assign(payload.data,payload.len);
            return VISE_OK;
        };
        dialogue::NotificationOutput output(&api);
        trace.tap=&capture;
        const auto now=trace.now;
        output.syncNotifications({{police.line,1,now-1},{police.line,2,now},{police.line,3,now+1}},
                                 {},{},dialogue::Events(trace),[](unsigned){return true;});
        assert(capture.payload==
               R"({"receipt":true,"items":[{"token":1,"kind":0,"remainingMs":0,"text":"dispatch"},)"
               R"({"token":2,"kind":0,"remainingMs":0,"text":"dispatch"},)"
               R"({"token":3,"kind":0,"remainingMs":1,"text":"dispatch"}]})");
        assert((capture.remaining==std::vector<uint64_t>{0,0,1}));
        std::cout<<"PASS expired native owner and saturated notification expiry\n";
    }
    static void dialogueBounds(){
        assert(NativeDialogue::formatNotification({std::string(256,'\x80'),{}}).empty());
        assert(NativeDialogue::formatNotification({std::string(255,'\x80')+"长",{}})==
               std::string(255,'\x80'));
        NativeFixture fixture;
        NativeDialogue ui(nullptr);
        bindHud(ui,fixture);
        cue::Trace trace;
        trace.now=1000;
        auto ped=makeTicket(1,1,"short");
        ped.line.end=100;
        ped.line.position=20;
        ped.deadline=trace.now+101;
        ui.heldPed.push_back(ped);
        std::vector<Ticket*> options;
        ui.tick(options,trace);
        assert(ui.heldPed.size()==1&&ui.heldPed.front().line.position==20);
        assert(ui.native_.presenting(1));

        NativeDialogue heads(nullptr);
        bindHud(heads,fixture);
        heads.display.anchors[1].language=caption::Original;
        heads.headTickets_.push_back({ped,true});
        overhead::Routing routing;
        routing.slots[0]={1,1,trace.now,1,1,0.5f,0.5f,500,true};
        routing.heldHeads.push_back(1);
        heads.tick(options,trace,false,&routing);
        assert(heads.headTickets_.size()==1&&heads.headTickets_.front().ticket.line.position==20);
        assert(heads.headTickets_.front().ticket.line.original.empty());
        assert(heads.display.pendingOverhead.size()==1&&heads.display.pendingOverhead.front().row.text=="short");
        std::cout<<"PASS held bar and overhead timing and malformed UTF-8 truncation\n";
    }
    static void liveNativeBilingual(Frame police){
        police.ms=1000;police.sample=8000;police.total=8000;
        police.id.capacity=65536;
        const auto path=fs::path("build")/
            ("native-bilingual-"+std::to_string(GetCurrentProcessId())+".bin");
        const std::string translation="警频";
        const std::string original(255-translation.size()-3,'E');
        {
            std::ofstream file(path,std::ios::binary);
            auto write=[&](const auto& value){file.write(reinterpret_cast<const char*>(&value),sizeof value);};
            const cue::Entry entry{.key=live_radio::key(police,false),.count=1};
            const std::string row=std::string("id\0\0",4)+translation;
            const cue::Cue timing{100,2000,0,U(row.size())};
            const U one=1,originalSize=U(original.size()),offsets[]{0,originalSize};
            file.write("LC080v1",8);
            write(one);write(one);write(entry);write(timing);
            file.write(row.data(),row.size());
            file.write(original.data(),original.size());
            write(offsets);write(originalSize);write(one);
            file.write("LCORG02",8);
            assert(file);
        }
        auto check=[&](int mode,int language,bool speaker){
            NativeFixture fixture;
            std::string packet;
            vise_host_api_v1 api{};
            api.ctx=&packet;
            api.emit_event=[](void* ctx,vise_str_view_t,vise_str_view_t data,U){
                static_cast<std::string*>(ctx)->assign(data.data,data.len);
                return VISE_OK;
            };
            Live live;
            assert(live.catalog.open(path));
            live.ui=std::make_unique<NativeDialogue>(&api);
            auto& ui=*live.ui;
            bindHud(ui,fixture);
            ui.display.showSpeaker=speaker;
            auto& anchor=ui.display.anchors[0];
            anchor.mode(mode);anchor.language=language;
            std::vector<Ticket*> options;
            auto frame=police;
            live.observe(0,frame,false,1,{},options);
            assert(options.empty());
            frame.ms+=40;frame.sample+=128;frame.total+=128;frame.head+=256;
            live.observe(0,frame,false,1,{},options);
            assert(options.size()==1&&options.front()->line.plain==translation);
            assert(options.front()->line.original==(language==caption::Chinese?std::string{}:original));
            live.trace.now=frame.ms;
            ui.tick(options,live.trace);
            if(mode==0){
                const auto expected=language==caption::Original?original:translation+"~n~"+original;
                assert(ui.native_.own_&&ui.native_.own_->text==expected);
            }else{
                std::string expected=(speaker?"警务语音: ":"")+
                    (language==caption::Original?original:translation+
                     (language==caption::Dual&&!speaker?"~n~"+original:std::string{}));
                if(expected.size()>255)expected.resize(255); // The truncated tail is ASCII.
                assert(ui.notified(options.front()->line.token));
                assert(packet.find("\"text\":\""+expected+"\"")!=std::string::npos);
            }
        };
        check(0,caption::Dual,false);
        check(0,caption::Original,false);
        check(1,caption::Dual,false); // Exactly 255 bytes.
        check(1,caption::Dual,true);  // The visible speaker label exceeds the bilingual budget.
        check(1,caption::Original,true);
        check(1,caption::Chinese,false);
        assert(fs::remove(path));
        std::cout<<"PASS Live native subtitle and notification language selection, catalog originals and 255-byte fallback\n";
    }
    static void nativeStoryReads(){
        NativeFixture fixture;
        dialogue::NativeOutput output(nullptr);
        output.base_=fixture.base();
        const std::string text(96,'s');
        fixture.show({{900,&text}});
        auto* pages=static_cast<B*>(VirtualAlloc(nullptr,8192,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        assert(pages);
        dialogue::NativeOutput::Snapshot snapshot;
        assert(output.inspect(snapshot,0)&&snapshot.story_visible&&!snapshot.story_unknown);
        dialogue::Originals lines;
        for(size_t offset : {3999u,4050u}){
            std::memcpy(pages+offset,text.c_str(),text.size()+1);
            NativeFixture::put(fixture.table+0x30,P(pages+offset));
            output.readOriginals(lines,snapshot);
            assert(lines==dialogue::Originals{text});
        }
        DWORD previous{};
        assert(VirtualProtect(pages+4096,4096,PAGE_NOACCESS,&previous));
        output.readOriginals(lines,snapshot);
        assert(lines.empty()&&snapshot.story_visible);
        pages[4052]=0; // An early terminator still rejects an invalid declared length.
        output.readOriginals(lines,snapshot);
        assert(lines.empty());
        std::memcpy(pages+3999,text.c_str(),text.size()+1);
        NativeFixture::put(fixture.table+0x30,P(pages+3999));
        output.readOriginals(lines,snapshot);
        assert(lines==dialogue::Originals{text});
        fixture.use(fixture.replacement);
        output.readOriginals(lines,snapshot);
        assert(lines.empty());
        assert(VirtualFree(pages,0,MEM_RELEASE));

        // Change a display vector after the first full header read.
        fixture.use(fixture.manager);
        static B* descriptor{};
        static unsigned ticks{};
        descriptor=fixture.manager+16;
        ticks=0;
        lc::live_pool::ReadProfile profile;
        {
            lc::live_pool::ReadScope scope(&profile);
            lc::testDiagnosticClock=+[]()->P{
                if(++ticks==5)NativeFixture::put(descriptor,P(0));
                return ticks;
            };
            snapshot={};
            const bool valid=output.inspect(snapshot,0);
            lc::testDiagnosticClock=nullptr;
            assert(!valid&&ticks>=5);
        }
        std::cout<<"PASS native story text across page boundaries and display header recheck\n";
    }
    static void nativePreviewIdentity(){
        NativeFixture fixture;
        std::vector<std::string> packets;
        vise_host_api_v1 api{};
        api.ctx=&packets;
        api.emit_event=[](void* ctx,vise_str_view_t,vise_str_view_t payload,U){
            static_cast<std::vector<std::string>*>(ctx)->emplace_back(payload.data,payload.len);
            return VISE_OK;
        };
        NativeDialogue ui(&api);
        ui.native_.base_=fixture.base();
        cue::Trace trace;trace.now=86'400'000;
        auto state=[&]{
            dialogue::NativeOutput::Snapshot snapshot{};
            assert(ui.native_.snapshot(snapshot,dialogue::Events(trace)));
            return snapshot;
        };
        ui.setPaused(true);assert(!ui.previewNative(0,trace));
        ui.setPaused(false);
        ui.native_.testAdd_=[](uintptr_t,void*,uint8_t)->U{
            RaiseException(0xe04c0001,0,0,nullptr);return 0;
        };
        assert(!ui.previewNative(0,trace)&&!ui.native_.hasTracked());
        ui.native_.testAdd_=nullptr;
        trace.now+=249;assert(!ui.previewNative(0,trace));
        ui.display.anchors[0].language=caption::Dual;
        ++trace.now;assert(ui.previewNative(0,trace));
        const std::string first=ui.native_.preview_->text;
        assert(first=="字幕预览：调度中心，收到。~n~Dispatch, copy that.");
        fixture.show({{123,&first}});
        assert(state().preview_visible&&!state().story_visible);
        fixture.next(124);++trace.now;assert(ui.previewNative(1,trace));
        const std::string second=ui.native_.preview_->text;
        fixture.show({{123,&first},{124,&second}});
        assert(state().preview_visible&&!state().story_visible);
        fixture.next(125);++trace.now;assert(ui.previewNative(2,trace));
        const std::string third=ui.native_.preview_->text, story="real story";
        fixture.show({{123,&first},{124,&second},{125,&third}});
        assert(state().preview_visible&&!state().story_visible);
        const std::string reused=third; // New storage, same handle and bytes.
        fixture.show({{123,&story},{124,&second},{125,&reused}});
        auto reusedState=state();
        assert(reusedState.story_visible&&!reusedState.preview_visible&&!ui.previewNative(0,trace));
        fixture.show({{124,&second}});
        trace.now+=3000;assert(state().story_visible&&!ui.native_.hasTracked());
        fixture.show({});fixture.next(124);
        assert(ui.previewNative(1,trace));
        fixture.use(fixture.replacement);
        fixture.show({{124,&second}},fixture.replacement);
        assert(state().story_visible&&!ui.native_.hasTracked());

        ui.display.anchors[0].mode(1);
        std::vector<Ticket*> empty;
        assert(ui.previewNative(0,trace));
        ui.setPaused(true);ui.tick(empty,trace);
        assert(packets.empty()&&!ui.previewNative(0,trace));
        ui.setPaused(false);assert(ui.previewNative(0,trace));
        trace.now+=3000;ui.tick(empty,trace);assert(packets.empty());
        assert(ui.previewNative(0,trace));ui.tick(empty,trace);assert(packets.size()==1);
        trace.now+=3000;ui.tick(empty,trace);assert(packets.size()==2&&packets.back()=="{\"items\":[]}");
        auto& music=ui.display.anchors[3];
        music.language=caption::Dual;
        fixture.use(fixture.manager);fixture.show({});fixture.next(126);
        assert(ui.previewNative(3,trace,true,0,3));
        const std::string prefix="~HC_0x20D8288E~歌曲名称:~s~ ";
        assert(ui.native_.preview_->text==prefix+"Heading south along the coast.~n~"+
                                         prefix+"字幕预览：沿着海岸一路向南。");
        music.mode(1);
        assert(ui.previewNative(3,trace,true,0,3));
        ui.tick(empty,trace);
        assert(packets.back().find("\"text\":\"歌曲名称: Heading south along the coast.~n~"
                                   "歌曲名称: 字幕预览：沿着海岸一路向南。\"")!=std::string::npos);
        std::cout<<"PASS M4 preview pause, expiry, retry, identity reuse and manager change\n";
    }

    static void nativeBroadcastYield(U kind){
        NativeFixture fixture;
        NativeDialogue ui(nullptr);
        ui.native_.base_=fixture.base();
        ui.display.showNotes=0;
        auto current=makeTicket(kind,501,"broadcast cue");
        auto replacement=makeTicket(kind,502,"replacement track");
        const std::string text=current.line.text, replacementText=replacement.line.text, story="real story";
        std::vector<Ticket*> options{&current};
        cue::Trace trace;
        constexpr P start=86'400'000;
        auto tick=[&](U elapsed){
            trace.now=start+elapsed;current.line.position=elapsed;ui.tick(options,trace);
        };
        tick(0);assert(ui.native_.presenting(501));
        fixture.show({{123,&text}});
        tick(20);assert(ui.native_.confirmed(501));
        fixture.show({{123,&text},{900,&story}});
        tick(100);assert(!ui.native_.presenting(501)&&!current.done&&ui.native_.own_->retiring);
        fixture.show({{900,&story}});
        options={&replacement};fixture.next(124);
        tick(200);assert(!ui.native_.hasOwner()&&!replacement.done);
        fixture.show({});replacement.line.position=380;
        tick(300);assert(ui.native_.presenting(502)&&!ui.native_.presenting(501));
        assert(ui.native_.own_->end_us==int64_t(start+920)*1000);
        fixture.show({{124,&replacementText}});
        tick(320);assert(ui.native_.confirmed(502));
        fixture.show({{124,&story}});
        tick(340);assert(!ui.native_.hasOwner()&&!replacement.done);
        fixture.show({{900,&story}});replacement.line.position=1000;
        tick(940);assert(!ui.native_.hasOwner());
        fixture.show({});tick(960);assert(replacement.done&&!ui.native_.hasOwner());

        auto duplicate=makeTicket(kind,503,"real story");
        ui.display.anchors[kind].mode(2);
        fixture.show({{900,&story}});
        options={&duplicate};tick(970);
        assert(duplicate.done&&!ui.display.presenting(503));
        std::cout<<"PASS M4 broadcast yield, current position, replacement, reuse, expiry and duplicate kind "<<kind<<'\n';
    }

    static void nativeLaneTransitions(){
        NativeFixture fixture;
        NativeDialogue ui(nullptr);
        ui.native_.base_=fixture.base();
        auto ped=makeTicket(1,501,"pedestrian");
        auto program=makeTicket(2,502,"programme");
        auto newcomer=makeTicket(0,503,"dispatch");
        std::vector<Ticket*> options{&ped,&program};
        cue::Trace trace;
        auto tick=[&](U elapsed,const overhead::Routing* routing=nullptr){
            trace.now=1000+elapsed;ped.line.position=program.line.position=elapsed;ui.tick(options,trace,false,routing);
        };
        ui.display.anchors[1].mode(2);
        ui.display.anchors[2].mode(2);
        tick(0);tick(20);
        assert(ui.heldPed.size()==1&&ui.heldPed.front().barLane==dialogue::BarLane::custom);
        NativeFixture::put(fixture.image+dialogue::NativeOutput::manager_rva,P(0));
        options.push_back(&newcomer);tick(40);
        assert(ui.display.presenting(501)&&ui.display.presenting(502)&&!ui.presenting(503));
        fixture.use(fixture.manager);
        ui.display.anchors[0].mode(2);
        NativeFixture::put(fixture.manager+0x114,1u);
        overhead::Routing routing;
        routing.slots[0]={501,1,1060,501,1,0.5f,0.5f,500,true};
        tick(60,&routing);
        assert(ui.display.headVisible(501)&&!ui.display.presentingBar(501)&&ui.display.presenting(503));
        NativeFixture::put(fixture.manager+0x114,0u);
        ui.display.anchors[1].mode(0);
        tick(80);assert(ui.native_.presenting(501)&&ui.headTickets_.empty());
        const std::string pedText=ped.line.text;
        fixture.show({{123,&pedText}});
        tick(100);assert(ui.native_.confirmed(501));
        fixture.show({});fixture.next(124);
        tick(120);tick(269);assert(ui.native_.own_->id==123);
        tick(270);assert(ui.native_.own_->id==124&&ui.native_.presenting(501));
        ui.display.categories[1]=false;
        tick(290);assert(!ui.native_.presenting(501)&&ui.display.presenting(502));
        std::cout<<"PASS M4 isolated channel failure, custom-to-head-to-native and native eviction recovery\n";
    }
    static void nativeStoryEviction(bool expires){
        NativeFixture fixture;
        NativeDialogue ui(nullptr);
        ui.native_.base_=fixture.base();
        auto ped=makeTicket(1,501,"pedestrian");
        auto programme=makeTicket(2,502,"programme");
        ui.display.anchors[2].mode(2);
        std::vector<Ticket*> options{&ped,&programme};
        const std::string text=ped.line.text, story="different story";
        static unsigned adds, removes;
        adds=removes=0;
        ui.native_.testAdd_=[](uintptr_t,void*,uint8_t)->U{return 122+ ++adds;};
        ui.native_.testRemove_=[](uintptr_t,U,U){++removes;};
        cue::Trace trace;
        auto tick=[&](U elapsed){
            trace.now=1000+elapsed;
            ped.line.position=programme.line.position=elapsed;
            ui.tick(options,trace);
        };
        tick(0);
        fixture.show({{123,&text}});
        tick(20);assert(ui.native_.confirmed(501)&&ped.deadline==2000);
        fixture.show({{900,&story}});
        fixture.next(124);
        tick(40);tick(189);assert(ui.native_.confirmed(501)&&adds==1);
        tick(190);assert(!ui.native_.hasOwner()&&adds==1);
        for(U elapsed:{210u,230u,300u}){
            tick(elapsed);
            if(adds!=1)std::cerr<<"M4 story eviction: unexpected Add at "<<elapsed<<" ms\n";
            assert(adds==1&&removes==0&&ui.display.presenting(502));
        }
        if(expires)tick(1000);
        fixture.show({});
        tick(expires?1020:320);
        if(expires)assert(adds==1&&!ui.native_.hasOwner());
        else {
            assert(adds==2&&ui.native_.presenting(501));
            assert(ui.native_.own_->end_us==2000000);
        }
        assert(removes==0);
        std::cout<<"PASS M4 story eviction, repeated story frames and "<<(expires?"expiry":"bounded recovery")<<'\n';
    }
    static void retiringCapacity(){
        NativeFixture fixture;
        NativeDialogue ui(nullptr);
        ui.native_.base_=fixture.base();
        std::array<Ticket,18> rows;
        std::array<std::string,18> texts;
        static unsigned adds,removes;
        adds=removes=0;
        ui.native_.testAdd_=[](uintptr_t,void*,uint8_t)->U{return 122+ ++adds;};
        ui.native_.testRemove_=[](uintptr_t,U id,U){++removes;assert(id==122+removes);};
        std::vector<Ticket*> options;
        cue::Trace trace;
        for(U i=0;i<rows.size();++i){
            texts[i]="dispatch "+std::to_string(i);
            rows[i]=makeTicket(0,501+i,texts[i].c_str());
        }
        auto tick=[&](U time,U index){
            trace.now=time;
            options={&rows[index]};
            ui.tick(options,trace);
        };
        tick(1000,0);
        for(U i=0;i<16;++i){
            fixture.show({{123+i,&texts[i]}});
            fixture.next(124+i);
            tick(1001+i,i+1);
        }
        assert(adds==17&&removes==16&&ui.native_.retiring_.size()==16);
        fixture.show({{139,&texts[16]}});
        fixture.next(140);
        tick(1017,17);
        assert(removes==17&&adds==17&&ui.native_.own_->retiring);
        fixture.show({});
        tick(1018,17);
        assert(adds==17&&ui.native_.own_&&ui.native_.own_->id==139);
        tick(1251,17);
        assert(adds==18&&removes==17&&ui.native_.own_->id==140);
        fixture.show({{139,&texts[16]},{140,&texts[17]}});
        dialogue::NativeOutput::Snapshot state{};
        assert(ui.native_.snapshot(state,dialogue::Events(trace)));
        assert(state.own_visible&&!state.story_visible&&!state.story_unknown);
        std::cout<<"PASS M4 saturated retirement, removal, one-frame absence and tracked replacement\n";
    }
    static void broadcastPreviewCancellation(){
        NativeFixture fixture;
        std::vector<std::string> packets;
        vise_host_api_v1 api{};
        api.ctx=&packets;
        api.emit_event=[](void* ctx,vise_str_view_t,vise_str_view_t payload,U){
            static_cast<std::vector<std::string>*>(ctx)->emplace_back(payload.data,payload.len);
            return VISE_OK;
        };
        NativeDialogue ui(&api);
        ui.native_.base_=fixture.base();
        cue::Trace trace;
        trace.now=1000;
        std::vector<Ticket*> empty;
        for(U kind:{2u,3u}){
            ui.display.anchors[kind].mode(1);
            assert(ui.previewNative(kind,trace));
            ui.tick(empty,trace);
            const auto token=ui.previewSent;
            assert(ui.notifications_.presenting(token));
            ui.setPaused(true);
            ++trace.now;ui.tick(empty,trace);
            assert(!ui.notifications_.presenting(token)&&packets.back()=="{\"items\":[]}");
            ui.setPaused(false);
            const auto count=packets.size();
            ++trace.now;ui.tick(empty,trace);
            assert(packets.size()==count);
            assert(ui.previewNative(kind,trace));
            ui.tick(empty,trace);
            const auto expiryToken=ui.previewSent;
            trace.now+=2999;ui.tick(empty,trace);
            assert(ui.notifications_.presenting(expiryToken));
            ++trace.now;ui.tick(empty,trace);
            assert(!ui.notifications_.presenting(expiryToken)&&packets.back()=="{\"items\":[]}");
        }
        std::cout<<"PASS M4 programme and lyrics preview pause cancellation and exact expiry\n";
    }
    static void resumedNotification(){
        NativeFixture fixture;
        std::vector<std::string> packets;
        vise_host_api_v1 api{};
        api.ctx=&packets;
        api.emit_event=[](void* ctx,vise_str_view_t,vise_str_view_t payload,U){
            static_cast<std::vector<std::string>*>(ctx)->emplace_back(payload.data,payload.len);
            return VISE_OK;
        };
        NativeDialogue ui(&api);
        ui.native_.base_=fixture.base();
        ui.display.anchors[2].mode(1);
        cue::Trace trace;
        trace.now=1000;
        auto ticket=makeTicket(2,301,"programme");
        std::vector<Ticket*> options{&ticket};
        ui.tick(options,trace);
        assert(ui.notified(301)&&ticket.noticeSent&&packets.size()==1);
        ui.setPaused(true);
        ui.clearPed(trace);
        assert(!ui.notified(301)&&packets.size()==2&&packets.back()=="{\"items\":[]}");
        ui.setPaused(false);
        ticket.resumedCue=true;
        trace.now+=100;ticket.line.position+=50;
        ui.tick(options,trace);
        assert(!ui.notified(301)&&packets.size()==2);
        auto expired=makeTicket(2,302,"expired request");
        expired.deadline=trace.now-1;
        expired.resumedCue=true;
        options={&expired};
        ui.tick(options,trace);
        assert(!ui.notified(302)&&packets.size()==2);
        auto current=makeTicket(2,303,"new cue");
        options={&current};
        ui.tick(options,trace);
        assert(ui.notified(303)&&packets.size()==3);
        std::cout<<"PASS resume does not resend a toast or an expired request and admits the new cue\n";
    }
    static void unreadableNativeSnapshot(){
        NativeFixture fixture;
        vise_host_api_v1 api{};
        api.emit_event=[](void*,vise_str_view_t,vise_str_view_t,U){return VISE_OK;};
        NativeDialogue ui(&api);
        ui.native_.base_=fixture.base();
        ui.display.anchors[0].mode(2);
        ui.display.anchors[2].mode(1);
        const char* texts[]={"dispatch", "pedestrian", "programme", "lyrics"};
        std::array<Ticket,8> rows;
        std::vector<Ticket*> options;
        for(U i=0;i<rows.size();++i){
            rows[i]=makeTicket(i%4,501+i,texts[i%4]);
            if(i<4)options.push_back(&rows[i]);
        }
        overhead::Routing routing;
        routing.slots[0]={502,1,1000,502,1,.5f,.5f,500,true};
        cue::Trace trace;
        auto tick=[&](U now){
            trace.now=now;
            for(auto& row:rows)row.line.position=now-1000;
            ui.tick(options,trace,true,&routing);
        };
        tick(1000);
        const std::string lyrics="♪ lyrics ♪";
        fixture.show({{123,&lyrics}});
        tick(1020);
        assert(ui.native_.confirmed(504));
        NativeFixture::put(fixture.image+dialogue::NativeOutput::manager_rva,P(0));
        routing.slots[1]={506,2,1040,506,1,.4f,.4f,600,true};
        for(U i=4;i<rows.size();++i)options.push_back(&rows[i]);
        tick(1040);
        assert(ui.display.presentingBar(501)&&ui.display.headVisible(502)&&ui.notifications_.presenting(503));
        assert(!ui.display.presentingBar(505)&&!ui.display.headVisible(506)&&!ui.notifications_.presenting(507));
        assert(ui.native_.confirmed(504)&&!ui.native_.presenting(508)&&ui.native_.own_->id==123);
        fixture.use(fixture.manager);
        tick(1060);
        assert(ui.display.presentingBar(505)&&ui.display.headVisible(506)&&ui.notifications_.presenting(507));
        std::cout<<"PASS M4 unknown snapshot retains current lanes and defers new admission\n";
    }
    static void nativeRetry(P start,bool withLog){
        auto* image=static_cast<B*>(VirtualAlloc(nullptr,0xb000000,MEM_RESERVE,PAGE_READWRITE));
        assert(image);
        auto put=[](B* p,auto value){std::memcpy(p,&value,sizeof value);};
        auto map=[&](U rva){assert(VirtualAlloc(image+rva,8,MEM_COMMIT,PAGE_READWRITE));};
        alignas(16) B manager[0x118]{},table[0x710]{};
        constexpr U id=123;
        map(dialogue::NativeOutput::manager_rva);
        map(dialogue::NativeOutput::next_id_rva);
        put(image+dialogue::NativeOutput::manager_rva,P(manager));
        put(image+dialogue::NativeOutput::next_id_rva,id);
        put(manager+0x68,20u);

        static unsigned adds,removes;
        adds=removes=0;
        struct Host {
            unsigned logs{};
            std::string notice;
        } host;
        vise_host_api_v1 api{};
        api.ctx=&host;
        if(withLog)api.log=[](void* ctx,vise_log_level_t,vise_str_view_t){
            ++static_cast<Host*>(ctx)->logs;
        };
        api.emit_event=[](void* ctx,vise_str_view_t,vise_str_view_t payload,U){
            static_cast<Host*>(ctx)->notice.assign(payload.data,payload.len);
            return VISE_OK;
        };
        NativeDialogue ui(&api);
        ui.native_.base_=P(image);
        ui.native_.testAdd_=[](uintptr_t,void*,uint8_t)->uint32_t{
            if(++adds<=2)RaiseException(0xe04c0001,0,0,nullptr);
            return id;
        };
        ui.native_.testRemove_=[](uintptr_t,uint32_t owned,uint32_t){
            assert(owned==id);
            if(++removes!=3)RaiseException(0xe04c0001,0,0,nullptr);
        };
        ui.display.anchors[2].mode(2);
        ui.display.anchors[3].notification=true;
        struct RemovalTrace final : cue::EventTap {
            unsigned faults{};
            void push(const char* event,const cue::Choice&,U id,P,P) override {
                if(std::string_view(event)=="remove_fault"){
                    assert(id==123);
                    ++faults;
                }
            }
        } removalTrace;
        cue::Trace trace;
        if(withLog)trace.tap=&removalTrace;
        dialogue::Events events(trace);
        NativeDialogue::Ticket police{},npc{},radio{},lyrics{};
        auto setup=[](NativeDialogue::Ticket& ticket,U kind,P token,const char* text){
            ticket={};
            ticket.line.kind=kind;
            ticket.line.token=token;
            ticket.line.end=1000;
            ticket.line.id=ticket.line.text=ticket.line.plain=text;
        };
        setup(police,0,901,"dispatch");
        setup(npc,1,902,"pedestrian");
        setup(radio,2,903,"programme");
        setup(lyrics,3,904,"lyrics");
        std::vector<NativeDialogue::Ticket*> options{&police};
        auto scan=[&](P elapsed,const overhead::Routing* routing=nullptr){
            trace.now=start+elapsed;
            ui.tick(options,trace,false,routing);
        };
        scan(0);assert(adds==1&&!ui.native_.hasOwner());
        scan(249);assert(adds==1&&!ui.native_.hasOwner());
        scan(250);assert(adds==2&&!ui.native_.hasOwner());
        scan(499);assert(adds==2&&!ui.native_.hasOwner());
        scan(500);assert(adds==3&&ui.native_.presenting(901));

        auto showOwned=[&]{
            const auto& text=ui.native_.own_->text;
            U hash=id;
            hash=(hash^(hash>>16))*0x85ebca6b;
            hash=(hash^(hash>>13))*0xc2b2ae35;
            hash^=hash>>16;
            table[0]=hash&127;
            put(table+16,id);put(table+48,P(text.data()));put(table+56,H(text.size()));
            put(manager+0x58,1u);put(manager+0x5c,1u);put(manager+0x60,P(table));
            put(manager+4,1u);put(manager+8,1u);put(manager+12,1u);put(manager+16,P(&id));
        };
        showOwned();
        scan(501);assert(ui.native_.confirmed(901));
        options.clear();
        scan(600);assert(removes==1&&!ui.native_.own_->last_removal);
        scan(849);assert(removes==1&&!ui.native_.ready(events));
        scan(850);
        if(removes!=2)std::cerr<<"Remove retry missed 250 ms at uptime "<<start<<" ms\n";
        assert(removes==2&&!ui.native_.own_->last_removal);
        scan(1099);assert(removes==2&&!ui.native_.ready(events));
        scan(1100);assert(removes==3&&ui.native_.ready(events));
        assert(ui.native_.own_->last_removal==int64_t(start+1100)*1000);
        scan(1159);assert(removes==3);
        // A fresh fault must take precedence over the earlier successful removal.
        setup(police,0,905,"replacement");
        options={&police};
        scan(1160);assert(removes==4&&adds==3&&!ui.native_.ready(events));
        scan(1409);assert(removes==4&&adds==3&&!ui.native_.ready(events));
        assert(host.logs==(withLog?4u:0u));
        assert(removalTrace.faults==(withLog?3u:0u));

        // The manager retires the original row. All four routes must admit fresh lines.
        put(manager+12,0u);put(manager+0x5c,0u);
        options={&police,&npc,&radio,&lyrics};
        overhead::Routing routing;
        routing.slots[0]={902,1,start+1410,1,1,0.5f,0.5f,500,true};
        scan(1410,&routing);
        assert(adds==4&&ui.native_.presenting(905)&&!ui.native_.presenting(901));
        assert(ui.display.current.size()==1&&ui.display.current.front().token==903);
        assert(ui.headTickets().size()==1&&ui.headTickets().front().ticket.line.token==902);
        assert(ui.display.headVisible(902)&&ui.notifications_.presenting(904));
        assert(host.notice.find("\"token\":904")!=std::string::npos);
        showOwned();
        scan(1411,&routing);assert(ui.native_.confirmed(905)&&adds==4&&removes==4);
        assert(VirtualFree(image,0,MEM_RELEASE));
    }

    static void nativeRetry(){
        for(P ms:{1000ULL,86400000ULL,1ULL<<40}){
            nativeRetry(ms,true);
            nativeRetry(ms,false);
        }
        std::cout<<"PASS native add/remove SEH retries at 249/250 ms, removal throttling and four-route recovery with optional logging\n";
    }

    static void nativeImageBinding(){
        auto* mem=static_cast<B*>(VirtualAlloc(nullptr,0x02aad000,MEM_RESERVE,PAGE_READWRITE));
        assert(mem);
        auto signature=[&](U rva,std::initializer_list<B> bytes){
            assert(VirtualAlloc(mem+rva,bytes.size(),MEM_COMMIT,PAGE_READWRITE));
            std::copy(bytes.begin(),bytes.end(),mem+rva);
        };
        signature(0x0116f102,{0x48,0x8b,0x0d,0x97,0xfb,0xa0,0x09,0x8b,0x50,0x10,0xe8});
        signature(0x02a91b50,{0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x28,
                              0x8b,0xac,0x24,0x88,0x00,0x00,0x00,0x44,0x8b,0xbc,0x24,0x80});
        signature(0x01419460,{0x56,0x57,0x48,0x83,0xec,0x28,0x48,0x89,0xd6,0x45,0x84,0xc0,0x74,0x0e});
        signature(0x0141947c,{0x8b,0x3d,0xf6,0x02,0x56,0x05,0x48,0x89,0xf2,0x8d,0x47,0x01});
        signature(0x0116f130,{0x8b,0x41,0x6c,0x44,0x8b,0x49,0x68,0x44,0x39,0xc8,0x74,0x1c});
        signature(0x02aac54a,{0x48,0x8d,0x4c,0x01,0x20,0x89,0x51,0xf0,0xc5,0xf8,0x77,0xe8});
        signature(0x02aac930,{0x48,0x8d,0x41,0x08,0x48,0x89,0xce,0x48,0x83,0xc1,0x58});
        signature(0x02aac84a,{0x8d,0x48,0x01,0x89,0xc0,0xb2,0x01,0x89,0x4b,0x04,0x4c,0x89,0xf1,0x41,0x89,0x74,0x85,0x00});

        vise_target_image_info_v1 image{sizeof image};
        image.base_address=P(mem);
        image.coff_timestamp=0x6af783d4;
        vise_host_api_v1 api{};
        api.ctx=&image;
        api.target_image=[](void* ctx,vise_target_image_info_v1* target){
            *target=*static_cast<vise_target_image_info_v1*>(ctx);
            return VISE_OK;
        };
        api.log=[](void*,vise_log_level_t,vise_str_view_t){};
        auto binds=[&](uint64_t size){
            image.image_size=size;
            return dialogue::NativeOutput(&api).bind();
        };
        assert(binds(184995840));
        assert(binds(190074880));
        assert(!binds(184995839));
        assert(binds(1ull<<30));
        assert(!binds((1ull<<30)+1));
        api.log=nullptr;
        assert(binds(190074880)); // Both bind diagnostics support an absent host logger.
        ++image.coff_timestamp;
        assert(!binds(190074880));
        --image.coff_timestamp;
        mem[0x02aac84a]^=1;
        assert(!binds(190074880));
        assert(VirtualFree(mem,0,MEM_RELEASE));
        std::cout<<"PASS native image size bounds, timestamp and subtitle signatures\n";
    }
    static void channels(B* mem,B* manager){
        struct Tap : cue::EventTap {
            std::vector<std::pair<std::string,uint64_t>> events;
            std::vector<bool> hudAtNativeSubmit;
            const CaptionDisplay* display{};
            void push(const char* what,const cue::Choice& line,U,P,P) override {
                events.emplace_back(what,line.token);
                if(std::string_view(what)=="submitted")hudAtNativeSubmit.push_back(display->presenting(902));
            }
        } tap;
        struct Host {
            std::vector<std::string> packets;
            std::vector<bool> hudAtDispatch;
            const CaptionDisplay* display{};
            bool reject{};
        } host;
        vise_host_api_v1 api{};
        api.ctx=&host;
        api.emit_event=[](void* ctx,vise_str_view_t,vise_str_view_t payload,U){
            auto& host=*static_cast<Host*>(ctx);
            host.packets.emplace_back(payload.data,payload.len);
            host.hudAtDispatch.push_back(host.display->presenting(902));
            return host.reject?VISE_ERR_UNAVAILABLE:VISE_OK;
        };
        NativeDialogue ui(&api);
        ui.native_.base_=P(mem);
        ui.display.anchors[1].mode(2);
        ui.display.anchors[2].notification=true;
        ui.display.anchors[3].mode(2);
        host.display=tap.display=&ui.display;
        cue::Trace trace;
        trace.now=1000;
        trace.tap=&tap;
        NativeDialogue::Ticket police{},npc{},radio{},expired{};
        auto setup=[](NativeDialogue::Ticket& ticket,U kind,P token,const char* name){
            ticket.line.kind=kind;
            ticket.line.token=token;
            ticket.line.end=1000;
            ticket.line.id=ticket.line.text=ticket.line.plain=name;
        };
        setup(police,0,901,"police");
        setup(npc,1,902,"npc");
        setup(radio,2,903,"radio");
        setup(expired,3,904,"expired");
        expired.line.position=expired.line.end;
        auto duplicate=npc;
        duplicate.line.token=905;
        std::vector<NativeDialogue::Ticket*> options{&expired,&duplicate,&radio,&npc,&police};

        auto setPending=[&](U pending){memcpy(manager+0x114,&pending,sizeof pending);};
        setPending(1);
        ui.tick(options,trace);
        const std::vector<std::pair<std::string,uint64_t>> queued{
            {"queue_wait",901},{"hud_submit",902},{"title_stage",904},
            {"title_skip_expired",904},{"notice_submit",903},
        };
        assert(tap.events==queued&&expired.done&&!ui.native_.hasOwner());
        assert(ui.confirmed(902)&&!ui.presenting(905)&&ui.presenting(903));
        tap.events.clear();
        ui.tick(options,trace);
        assert(tap.events.size()==2); // repeat title diagnostics, no second queue_wait

        setPending(0);
        tap.events.clear();
        ui.tick(options,trace);
        const std::vector<std::pair<std::string,uint64_t>> admitted{
            {"title_stage",904},{"title_skip_done",904},{"submitted",901},
        };
        assert(tap.events==admitted&&expired.done);
        assert(host.packets.size()==1&&host.packets.front().starts_with("{\"receipt\":true,"));
        assert(host.hudAtDispatch==std::vector<bool>{false}&&tap.hudAtNativeSubmit==std::vector<bool>{true});
        assert(ui.confirmed(902)&&!ui.presenting(905)&&ui.presenting(903)&&!ui.confirmed(903));
        assert(ui.native_.submitted.size()==1&&ui.native_.presenting(901)&&!ui.confirmed(901));

        // Failed notification retirement still owns the token until its next
        // successful dispatch. The HUD preserves its existing independent row.
        ui.display.anchors[2].mode(2);
        host.reject=true;
        options={&npc,&radio};
        ++trace.now;
        ui.tick(options,trace);
        assert(ui.notifications_.presenting(903)&&!ui.display.presenting(903)&&ui.confirmed(902));
        assert(!ui.native_.hasOwner());
        host.reject=false;
        ++trace.now;
        ui.tick(options,trace);
        assert(!ui.notifications_.presenting(903)&&ui.confirmed(903)&&ui.confirmed(902));
        assert(host.packets.size()==3&&host.packets[1]==host.packets[2]);
        ui.clearPed(trace);
        assert(!ui.presenting(901)&&!ui.presenting(902)&&!ui.presenting(903)&&ui.heldPed.empty());
        assert(host.packets.size()==3);
        std::cout<<"PASS channel gates, dispatch order, observation and retry cleanup\n";
    }
    static void observation(Live::Ticket ticket,P base){
        using capture::LocationSnapshot;
        using capture::ObservationSnapshot;
        static_assert(!std::is_aggregate_v<ObservationSnapshot>);
        static_assert(!std::is_aggregate_v<LocationSnapshot>);
        static_assert(!std::is_constructible_v<LocationSnapshot,uint64_t,void*,uint32_t>);
        static_assert(std::is_same_v<decltype(LocationSnapshot{0,0,0}.entityHandle()),uint32_t>);
        static_assert(std::is_same_v<decltype(ticket.observation.location()),std::optional<LocationSnapshot>>);
        const auto first=ticket.observation;
        assert(first.token()==ticket.line.token&&first.generation()==7&&!first.location());

        NativeDialogue ui(nullptr);
        ui.native_.base_=base;
        ui.display.anchors[1].mode(2);
        cue::Trace trace;
        trace.now=first.observedMs();
        std::vector<Live::Ticket*> options{&ticket};
        ui.tick(options,trace);
        auto& display=ui.display;
        assert(display.current.size()==1&&display.pending.size()==1);
        assert(display.current.front().observation==first&&display.pending.front().observation==first);
        const auto panelGeneration=display.panel.nextGeneration();
        const auto copiedRow=display.pending.front();

        const LocationSnapshot located{trace.now+1,0x60000,425};
        const ObservationSnapshot second{trace.now+1,first.token(),first.generation(),located};
        ticket.observation=second;
        ++trace.now;
        ui.tick(options,trace);
        assert(copiedRow.observation==first&&copiedRow.samePresentation(display.pending.front()));
        assert(display.current.front().observation==second&&display.pending.front().observation==second);
        assert(display.pending.front().observation.location()->entityGeneration()==3);
        assert(display.panel.nextGeneration()==panelGeneration&&display.visible(first.token()));
        std::cout<<"PASS immutable capture identity through ticket, current row and HUD snapshot\n";
    }
    // Only fake creation/removal. Inspect the same native queue, ID table and text as production.
    static void check(Live& live,std::vector<Live::Ticket*>& options){
        auto line=options.front()->line;
        {
            struct Tap:cue::EventTap{
                std::vector<std::string> events;
                void push(const char* what,const cue::Choice& c,U handle,P,P)override{
                    assert(c.token==31&&c.kind==2&&handle==(events.empty()?123:0));
                    events.emplace_back(what);
                }
            } tap;
            subtitles_test::Harness r;r.setTap(&tap);
            auto send=[&](std::string_view message){r.receipt(message);};
            send("\"31:2:123\"");assert(tap.events.empty());
            r.testMode=true;
            for(auto bad:{"","null","31:2:99","\"0:2:123\"","\"31:5:123\"","\"31:2:123x\"","\"31:2:4294967296\""})send(bad);
            assert(tap.events.empty());
            send("\"31:2:123\"");send("\"31:2:0\"");
            assert((tap.events==std::vector<std::string>{"notice_accepted","notice_rejected"}));
            std::cout<<"PASS test-only notice receipt, refusal and invalid data\n";
        }
        auto mem=(B*)VirtualAlloc(nullptr,0xb000000,MEM_RESERVE,PAGE_READWRITE);
        assert(mem);
        NativeDialogue ui(nullptr);ui.native_.base_=P(mem);
        auto map=[&](U at){assert(VirtualAlloc(mem+at,8,MEM_COMMIT,PAGE_READWRITE));};
        map(ui.native_.manager_rva);map(ui.native_.next_id_rva);
        alignas(16) B m[0x1000]{},table[0x710]{};
        auto put=[](B* p,auto v){memcpy(p,&v,sizeof v);};
        put(mem+ui.native_.manager_rva,P(m));put(mem+ui.native_.next_id_rva,123u);
        U id=99;
        put(m+4,1u);put(m+8,1u);put(m+12,1u);put(m+16,P(&id));put(m+0x68,20u);
        cue::Trace log;log.open("build/subtitle_trace",100);assert(log.f);log.event("candidate",line);
        // Keep the observed NPC token through the meter and both manager states.
        put(m+12,0u);
        channels(mem,m);
        observation(*options.front(),P(mem));
        level::running=true;
        live.trace.now=live.states.at(5).last;
        live.applyLevels(options);
        auto& meter=level::watches[5];
        assert(meter.token==line.token);
        assert(live.levels[1]==-121&&!live.measured&&live.unknown==1);
        auto sample=[&](float power){
            live.trace.now+=20;
            meter.batch.add(power,level::hash("speech"),live.trace.now);
            live.applyLevels(options);
            assert(live.measured==1&&options.front()->line.token==line.token);
        };
        sample(1e-6f);
        assert(options.front()->quiet&&live.suppressed==1);
        ui.tick(options,log);assert(!ui.presenting(line.token));
        sample(1e-2f);
        assert(!options.front()->quiet&&!live.suppressed);
        live.trace.now+=20;live.applyLevels(options);
        assert(live.levels[1]==-121&&live.unknown==1&&!options.front()->quiet);
        sample(0);assert(live.levels[1]==-120);
        sample(1e-2f);assert(live.levels[1]==-20&&!options.front()->quiet);
        std::cout<<"PASS NPC readout distinguishes no sample, silence and recovery\n";
        level::running=false;
        put(m+12,1u);
        auto t=*options.front();std::vector<NativeDialogue::Ticket*> v{&t};
        ui.tick(v,log);assert(t.blocked&&t.done&&!ui.native_.own_);
        put(m+12,0u);ui.tick(v,log);assert(!ui.native_.own_);
        lyrics(mem);
        t=*options.front();ui.tick(v,log);assert(ui.native_.own_&&ui.native_.own_->id==123&&!ui.native_.own_->seen);
        put(m+0x114,1u);put(m+0x120,123u);
        ui.tick(v,log);assert(!ui.native_.own_->seen&&!t.blocked);
        id=123;put(m+0x114,0u);put(m+12,1u);put(m+0x58,1u);put(m+0x5c,1u);put(m+0x60,P(table));
        U h=id;h=(h^(h>>16))*0x85ebca6b;h=(h^(h>>13))*0xc2b2ae35;h^=h>>16;
        table[0]=h&127;put(table+16,id);put(table+48,P(line.text.data()));put(table+56,H(line.text.size()));
        ui.tick(v,log);assert(ui.native_.own_->seen&&ui.confirmed(line.token));
        std::cout<<"PASS mapped NPC meter rejection, native priority and confirmed display\n";
        // A consistent native snapshot can briefly omit the owned record while
        // the game's subtitle table is rebuilt. The existing line must survive
        // that gap instead of being removed and re-added.
        put(m+0x5c,0u);log.now+=20;ui.tick(v,log);
        assert(ui.native_.own_&&!ui.native_.own_->retiring&&ui.native_.own_->seen);
        put(m+0x5c,1u);put(table+48,P(line.text.data()));put(table+56,H(line.text.size()));
        log.now+=20;ui.tick(v,log);assert(ui.native_.own_&&!ui.native_.own_->retiring);
        log.now+=line.end-line.position;v.clear();ui.tick(v,log);
        assert(ui.native_.own_->retiring&&ui.native_.own_->last_removal);
        put(m+12,0u);put(m+0x5c,0u);ui.tick(v,log);assert(!ui.native_.own_);
        {
            std::vector<std::string> packets;
            vise_host_api_v1 api{};
            api.ctx=&packets;
            api.emit_event=[](void* ctx,vise_str_view_t name,vise_str_view_t payload,U){
                assert(std::string_view(name.data,name.len)=="leonida.caption.notification");
                static_cast<std::vector<std::string>*>(ctx)->emplace_back(payload.data,payload.len);
                return VISE_OK;
            };
            {
                NativeDialogue titled(&api);titled.native_.base_=P(mem);
                titled.display.anchors[3].notification=true;
                const auto titlesPath=std::filesystem::path("build")/"subtitle_trace"/"notice-song-titles.tsv";
                std::ofstream(titlesPath,std::ios::binary)<<"00000065\t歌名\n";
                titled.display.titles.load(titlesPath);
                std::filesystem::remove(titlesPath);
                assert(titled.display.titleTableLoaded()&&titled.display.hasSongTitle(101));

                cue::Trace clock;clock.now=1000;
                NativeDialogue::Ticket song{};
                song.line.kind=3;song.line.token=151;song.line.track=101;song.line.end=1000;
                song.line.text="♪ 歌词 ♪";song.line.plain="歌词";
                song.line.original="♪ current ♪";song.line.next="下一句";song.line.nextOriginal="♪ next ♪";
                titled.display.anchors[3].primaryTrack=caption::PrimaryTrack::ChineseFirst;
                for(int mode:{0,1,2})for(int language:{caption::Chinese,caption::Original,caption::Dual})
                for(int title:{0,1,2,3})for(int notes:{0,1,2,3}){
                    NativeDialogue view(&api);view.native_.base_=P(mem);
                    view.display.titles=titled.display.titles;
                    auto& anchor=view.display.anchors[3];
                    anchor.mode(mode);anchor.language=language;anchor.rolling=true;
                    anchor.primaryTrack=caption::PrimaryTrack::ChineseFirst;
                    view.display.showTitle=title;view.display.showNotes=notes;
                    auto current=song;
                    std::vector<NativeDialogue::Ticket*> currentOptions{&current};
                    packets.clear();
                    view.tick(currentOptions,clock);

                    const std::string chinese=notes&1?"♪ 歌词 ♪":"歌词";
                    const std::string original=notes&2?"♪ current ♪":"current";
                    const std::string chineseNext=notes&1?"♪ 下一句 ♪":"下一句";
                    const std::string originalNext=notes&2?"♪ next ♪":"next";
                    std::string first=language==caption::Original?original:chinese;
                    std::string second=language==caption::Dual?original:"";
                    if(mode==2){
                        assert(packets.empty()&&view.display.current.size()==1);
                        const auto& row=view.display.current.front();
                        if(title)first="歌名\n"+first;
                        assert(row.token==151&&row.text==first+(second.empty()?"":"\n"+second));
                        assert(row.prefix==(title?std::string("歌名").size():0));
                        const auto expectedNext=language==caption::Original?originalNext:
                            chineseNext+(language==caption::Dual?"\n"+originalNext:"");
                        assert(row.next==expectedNext);
                    }else{
                        const std::string prefix=mode==0?"~HC_0x20D8288E~歌名:~s~ ":"歌名: ";
                        if(language==caption::Dual){
                            if(title&1)first=prefix+first;
                            if(title&2)second=prefix+second;
                        }else if(title)first=prefix+first;
                        const auto expected=first+(second.empty()?"":"~n~"+second);
                        if(mode==0)assert(view.native_.own_&&view.native_.own_->text==expected);
                        else{
                            assert(packets.size()==1&&view.notifications_.presenting(151));
                            assert(packets.back().find("\"text\":\""+expected+"\"")!=std::string::npos);
                            assert(packets.back().find("~HC_0x")==std::string::npos);
                        }
                    }
                }
                for(const std::string& original:{std::string{},song.line.text}){
                    auto missing=song.line;
                    missing.original=original;
                    titled.display.anchors[3].language=caption::Dual;
                    titled.display.showNotes=3;
                    for(int title:{2,3}){
                        titled.display.showTitle=title;
                        bool applied=false;
                        const auto lines=titled.display.songLines(missing,false,true,nullptr,&applied);
                        assert(lines.first=="~HC_0x20D8288E~歌名:~s~ "+missing.text&&lines.second.empty()&&applied);
                    }
                }
                for(int mode:{0,1,2}){
                    NativeDialogue view(&api);view.native_.base_=P(mem);
                    auto& anchor=view.display.anchors[3];
                    anchor.mode(mode);anchor.language=caption::Original;anchor.rolling=true;
                    view.display.showNotes=0;
                    auto missing=song;
                    missing.line.original.clear();
                    missing.line.nextOriginal.clear();
                    packets.clear();
                    std::vector<NativeDialogue::Ticket*> missingOptions{&missing};
                    view.tick(missingOptions,clock);
                    if(mode==0)assert(view.native_.own_&&view.native_.own_->text=="歌词");
                    if(mode==1)assert(packets.size()==1&&packets.back().find("\"text\":\"歌词\"")!=std::string::npos);
                    if(mode==2){
                        assert(view.display.current.size()==1);
                        assert(view.display.current.front().text=="歌词"&&view.display.current.front().next=="下一句");
                    }
                }
                {
                    NativeDialogue view(&api);view.native_.base_=P(mem);
                    view.display.anchors[3].mode(1);view.display.anchors[3].language=caption::Original;
                    view.display.titles=titled.display.titles;
                    view.display.showTitle=2;view.display.showNotes=2;
                    auto longSong=song;
                    longSong.line.original.clear();
                    for(int i=0;i<100;++i)longSong.line.original+="长";
                    packets.clear();
                    std::vector<NativeDialogue::Ticket*> longOptions{&longSong};
                    view.tick(longOptions,clock);
                    auto expected=std::string("歌名: ♪ ");
                    for(int i=0;i<81;++i)expected+="长";
                    assert(expected.size()==255&&packets.size()==1);
                    assert(packets.back().find("\"text\":\""+expected+"\"")!=std::string::npos);
                }
                {
                    titled.display.anchors[3].language=caption::Dual;
                    titled.display.showTitle=3;titled.display.showNotes=0;
                    auto bounded=song.line;
                    bounded.text="歌词";
                    const std::string first="歌名: 歌词",second="歌名: ";
                    bounded.original=std::string(255-first.size()-3-second.size(),'x');
                    const auto check=[&]{return NativeDialogue::formatNotification(
                        titled.display.songLines(bounded,false,true));};
                    assert(check()==first+"~n~"+second+bounded.original);
                    bounded.original+='x';
                    assert(check()==first);
                    const auto head=std::string(254-second.size(),'x');
                    bounded.text=head+"长";
                    assert(check()==second+head);
                    bounded.text=head+"~n~尾";
                    assert(check()==second+head);
                }
                packets.clear();
                std::cout<<"PASS 144 music mode combinations, missing and duplicate originals, title color and 255-byte notifications\n";
            }
            NativeDialogue notices(&api);notices.native_.base_=P(mem);
            notices.display.anchors[2].notification=notices.display.anchors[3].notification=true;
            notices.display.anchors[3].widthBP=2000;
            cue::Trace clock;clock.now=123456789;
            NativeDialogue::Ticket song{line},radio{line};
            song.line.kind=3;song.line.token=150;song.line.position=69443;song.line.end=72580;
            song.line.text="♪ "+std::string(160,'W')+" ♪";
            radio.line.kind=2;radio.line.token=126;radio.line.position=202;radio.line.end=2280;
            std::vector<NativeDialogue::Ticket*> opts{&song};
            notices.tick(opts,clock);
            assert(!notices.native_.own_&&notices.presenting(150)&&packets.size()==1);
            assert(packets.back().starts_with("{\"items\":["));
            assert(packets.back().find(song.line.text)!=std::string::npos);
            assert(packets.back().find("\"remainingMs\":3137")!=std::string::npos);
            clock.now+=100;notices.tick(opts,clock);
            assert(packets.size()==1); // same line, no countdown resubmission
            radio.deadline=clock.now+375;
            opts.push_back(&radio);notices.tick(opts,clock);
            assert(packets.size()==2&&packets.back().find("\"remainingMs\":375")!=std::string::npos);
            assert(packets.back().find("\"remainingMs\":3037")!=std::string::npos);
            auto until=song.deadline;
            notices.display.anchors[3].mode(2);
            auto emit=api.emit_event;api.emit_event=nullptr;
            notices.tick(opts,clock);
            assert(notices.notifications_.presenting(150)&&!notices.display.presenting(150));
            api.emit_event=emit;notices.tick(opts,clock);
            assert(!notices.notifications_.presenting(150)&&notices.display.presenting(150)&&
                   notices.notifications_.presenting(126));
            assert(!notices.native_.own_&&song.deadline==until&&packets.size()==3);
            notices.display.anchors[3].mode(1);notices.tick(opts,clock);
            assert(!notices.display.presenting(150)&&notices.notifications_.presenting(150)&&
                   notices.notifications_.presenting(126));
            assert(song.deadline==until&&packets.size()==4);
            clock.now+=375;notices.tick(opts,clock);
            assert(packets.size()==5&&!notices.presenting(126)&&notices.presenting(150));
            clock.now+=2662;notices.tick(opts,clock);
            assert(packets.size()==6&&packets.back()=="{\"items\":[]}"&&!notices.presenting(150));
            std::cout<<"PASS native notification timeline, overlap, deadline and cancellation\n";
            // Observed on VODKA: meter loss, then a new decoder ticket for
            // the final 171 ms of the very same lyric.
            packets.clear();
            auto sample=[&](P time,U token,U station,U cue,U pos,U end,bool gap=false){
                if(token!=song.line.token)song={line};
                auto& s=song.line;
                s.token=token;s.station=station;s.kind=3;s.cue=cue;s.position=pos;s.end=end;
                song.quiet=song.noticeGap=gap;
                opts={&song};clock.now=123456789+time;notices.tick(opts,clock);
            };
            sample(59868,16,1,10,10360,12835);
            sample(60132,16,1,10,10621,12835,true);
            sample(60185,16,1,10,10675,12835);
            opts.clear();clock.now=123456789+62065;notices.tick(opts,clock);
            sample(62120,17,1,10,12611,12835,true);
            sample(62174,17,1,10,12664,12835);
            assert(packets.size()==1&&notices.presenting(17)&&song.deadline==123456789+62343);
            sample(62343,17,1,10,12833,12835);
            assert(packets.size()==2&&!notices.presenting(17));
            sample(149440,60,2,11,72061,75100);
            sample(149793,60,2,11,72418,75100,true);
            sample(149910,60,2,11,72536,75100);
            assert(packets.size()==3&&notices.presenting(60));
            sample(150000,61,3,11,72626,75100);
            assert(packets.size()==4&&packets.back().find("\"token\":61")!=std::string::npos);
            sample(150050,61,3,11,72676,75100,true);
            sample(150200,61,3,11,72826,75100,true);
            assert(packets.size()==5&&!notices.presenting(61));
            sample(150250,62,3,11,72876,75100);
            notices.clearPed(clock);
            assert(packets.size()==7&&!notices.presenting(62));
            std::cout<<"PASS native toast meter loss, decoder rollover, station vote, replacement and reset\n";
            // At 247.604s the audio clock had fallen behind wall time by
            // 163 ms. A weak but advancing poll and recovery 377 ms later
            // must not issue another toast, or move its original deadline.
            packets.clear();
            sample(246375,172,7,1261221,99486,101482);
            sample(247550,172,7,1261221,100510,101482);
            auto weakLyric=[&](P time,U pos){
                song.line.position=pos;song.quiet=song.noticeAdvancing=true;
                clock.now=123456789+time;notices.tick(opts,clock);
            };
            weakLyric(247604,100553);
            weakLyric(247760,100700);
            weakLyric(247920,100825);
            sample(247981,172,7,1261221,100899,101482);
            assert(packets.size()==1&&notices.presenting(172)&&song.deadline==123456789+248371);
            sample(248380,172,7,1261221,101219,101482);
            assert(packets.size()==2&&!notices.presenting(172));
            sample(249000,173,7,1261222,101500,102500);
            song.quiet=true;song.noticeAdvancing=false;clock.now+=450;notices.tick(opts,clock);
            assert(packets.size()==4&&!notices.presenting(173));
            sample(249650,173,7,1261222,102150,102500);
            assert(song.done&&packets.size()==4);
            std::cout<<"PASS one lyric toast through weak signal with game-clock drift\n";
            packets.clear();
            auto broadcast=[&](P time,U token,U cue,U pos,U end,bool weak=false,bool rebind=false){
                if(token!=radio.line.token)radio={line};
                auto& c=radio.line;
                c.kind=2;c.station=0x48548c26;c.track=0x07a2e422;
                c.token=token;c.cue=cue;c.position=pos;c.end=end;
                radio.noticeGap=rebind;radio.quiet=radio.noticeAdvancing=weak||rebind;
                clock.now=123456789+time;opts={&radio};notices.tick(opts,clock);
            };
            auto absent=[&](P time){
                clock.now=123456789+time;opts.clear();notices.tick(opts,clock);
            };
            broadcast(172954,110,1211644,194874,201100);
            absent(175026);
            broadcast(175101,111,1211644,196997,201100,false,true);
            absent(175255);
            broadcast(175335,112,1211644,197226,201100,false,true);
            broadcast(175431,112,1211644,197328,201100);
            assert(packets.size()==1&&notices.presenting(112)&&radio.deadline==123456789+179180);
            absent(179180);assert(packets.size()==2);
            broadcast(252975,171,1211664,274629,278060);
            broadcast(253248,171,1211664,274906,278060,true);
            broadcast(253382,171,1211664,275040,278060,true);
            broadcast(253452,171,1211664,275109,278060);
            assert(packets.size()==3&&notices.presenting(171)&&radio.deadline<=123456789+256406);
            // The grace period is bounded even under steady low signal.
            broadcast(253500,171,1211664,275157,278060,true);
            broadcast(253800,171,1211664,275457,278060,true);
            assert(packets.size()==3);
            broadcast(253900,171,1211664,275557,278060,true);
            assert(packets.size()==4&&!notices.presenting(171));
            broadcast(254000,171,1211664,275657,278060,true);
            assert(packets.size()==4); // no new admission from weak audio
            broadcast(254050,171,1211664,275707,278060);
            radio.quiet=true;clock.now+=50;notices.tick(opts,clock);
            assert(packets.size()==6&&!notices.presenting(171)); // measured mute
            std::cout<<"PASS advancing radio clock during double rebind, brief dip and sustained mute\n";
            // Real late start at 59.392 s. A fresh ticket for the next
            // sentence must remain eligible, including very short originals.
            packets.clear();
            radio={line};radio.line.token=31;radio.line.start=9640;
            broadcast(300000,31,1217928,10367,10520);
            assert(radio.done&&packets.empty()&&!radio.deadline);
            radio={line};radio.line.token=33;radio.line.start=10520;
            broadcast(300172,33,1217929,10532,14280);
            assert(packets.size()==1&&notices.presenting(33));
            broadcast(303800,33,1217929,14160,14280);
            assert(!radio.done&&packets.size()==1);
            notices.clearPed(clock);packets.clear();
            NativeDialogue::Ticket shortLine{line};
            auto& brief=shortLine.line;
            brief.start=700;brief.position=725;brief.end=850;
            brief.kind=1;brief.token=910;
            notices.display.anchors[1].notification=true;
            opts={&shortLine};notices.tick(opts,clock);
            assert(notices.presenting(910)&&packets.size()==1);
            absent(303850);
            assert(notices.presenting(910)&&packets.size()==1);
            absent(303925);
            assert(!notices.presenting(910)&&packets.size()==2);
            std::cout<<"PASS late notification gate, existing sentence and detached short NPC notice\n";
        }
        {
            NativeDialogue split(nullptr);split.native_.base_=P(mem);
            for(auto& a:split.display.anchors)a.widthBP=2000;
            split.display.anchors[1].custom=true;
            split.display.anchors[3].custom=true;
            NativeDialogue::Ticket npc{line},song{line},radio{line},copy{line};
            npc.line.kind=1;npc.line.token=801;npc.line.id="guest";npc.line.text="~HC_0x30a77f66~路人:~s~ 你好";
            npc.line.end=npc.line.position+400;
            assert(CaptionDisplay::readable(npc.line)=="路人: 你好");
            song.line.kind=3;song.line.token=802;song.line.id="song";song.line.text="♪ 晚安 ♪";
            song.line.end=song.line.position+200;
            radio.line.kind=2;radio.line.token=803;radio.line.id="radio";radio.line.text="广播"+std::string(160,'X');
            radio.line.end=radio.line.position+900;
            copy=npc;copy.line.token=804;
            std::vector<NativeDialogue::Ticket*> opts{&npc,&song,&radio,&copy};
            auto start=log.now;
            split.tick(opts,log);
            assert(split.confirmed(801)&&split.confirmed(802)&&!split.presenting(804));
            assert(split.native_.own_&&split.native_.own_->text==radio.line.text&&split.native_.own_->end_us==int64_t(start+900)*1000);
            assert(split.native_.submitted.size()==1&&!split.display.presenting(803));
            log.now+=40;opts.clear();split.tick(opts,log);
            // A missing intermediate option does not hide an active custom
            // line. It expires on its original timeline instead.
            assert(split.confirmed(801)&&split.presenting(802));
            log.now=start+400;split.tick(opts,log);assert(!split.presenting(801));
            NativeDialogue only(nullptr);only.native_.base_=P(mem);only.display.anchors[3].custom=true;
            song.deadline=0;opts={&song};only.tick(opts,log);
            assert(!only.native_.own_&&only.confirmed(802));
            log.now+=200;only.tick(opts,log);assert(!only.presenting(802)&&song.done);
            NativeDialogue rolling(nullptr);rolling.native_.base_=P(mem);
            auto& style=rolling.display.anchors[3];style.custom=style.rolling=true;
            NativeDialogue::Ticket gap{};
            gap.line=song.line;gap.line.end=200;gap.line.rollingUntil=10000;gap.line.position=8200;
            gap.line.next="早安";gap.line.token=805;
            opts={&gap};rolling.tick(opts,log,true);
            assert(rolling.confirmed(805)&&gap.deadline==log.now+750);
            log.now+=35;opts.clear();rolling.tick(opts,log,true);
            assert(!rolling.presenting(805));
            style.rolling=false;gap.deadline=0;opts={&gap};rolling.tick(opts,log,true);
            assert(!rolling.presenting(805));
            std::cout<<"PASS rolling interlude stops on source loss and single mode keeps original expiry\n";
            std::cout<<"PASS mixed native/custom routing, duplicate rejection, CJK, detached NPC and expiry\n";
        }
        // Suppressed lines never acquire a ticket in the game queue.
        // Reopening at a later position can only use the remaining time.
        {
            NativeDialogue filtered(nullptr);filtered.native_.base_=P(mem);
            NativeDialogue::Ticket quiet{line},heard{line};
            quiet.quiet=true;quiet.line.token=500;quiet.line.id="quiet";
            heard.line.id="heard";heard.line.token=501;heard.line.text="loud";
            std::vector<NativeDialogue::Ticket*> choices{&quiet};
            filtered.tick(choices,log);
            assert(!filtered.native_.own_&&!quiet.deadline&&!quiet.done);
            choices.push_back(&heard);
            filtered.tick(choices,log);
            assert(filtered.native_.own_&&filtered.native_.own_->text=="loud"&&!quiet.deadline);
            NativeDialogue restored(nullptr);restored.native_.base_=P(mem);
            quiet.quiet=false;quiet.line.position=quiet.line.end-130;
            choices={&quiet};restored.tick(choices,log);
            assert(!restored.native_.own_&&quiet.done&&!quiet.deadline);
            for(auto mode:{0,1}){
                NativeDialogue ui(nullptr);ui.native_.base_=P(mem);
                ui.display.anchors[1].custom=mode==1;
                auto check=[&](U token,U start,U pos,U end,bool skip){
                    NativeDialogue::Ticket test{line};auto& c=test.line;
                    c.start=start;c.position=pos;c.end=end;c.token=token;
                    choices={&test};ui.tick(choices,log);
                    assert(test.done==skip&&ui.presenting(token)!=skip);
                };
                check(71,1000,2801,3000,true);
                check(72,1000,2800,3000,false);
                check(73,2000,2070,2200,false);
            }
            std::cout<<"PASS native and custom admission boundaries and original short cues\n";
        }
        {
            NativeDialogue cap(nullptr);cap.native_.base_=P(mem);
            NativeDialogue::Ticket rows[6]{};
            std::vector<NativeDialogue::Ticket*> choices;
            for(U i=0;i<6;i++){
                auto& c=rows[i].line;c=line;c.kind=i<4?1:i-2;
                c.token=900+i;c.id=c.text=std::to_string(i);
                choices.push_back(&rows[i]);
            }
            cap.tick(choices,log);
            assert(cap.native_.own_&&cap.native_.own_->text=="0~n~1~n~2~n~4~n~♪ 5 ♪"&&rows[3].waiting&&!rows[3].done);
            NativeDialogue vacancy(nullptr);vacancy.native_.base_=P(mem);
            rows[0].quiet=true;vacancy.tick(choices,log);
            assert(vacancy.native_.own_&&vacancy.native_.own_->text=="1~n~2~n~3~n~4~n~♪ 5 ♪");
        }
        // Confirmed NPCs outlive source detachment, station changes and
        // competition. Their copies never outlive the original cue deadlines.
        {
            NativeDialogue keep(nullptr);keep.native_.base_=P(mem);
            NativeDialogue::Ticket lanes[5]{};
            std::vector<NativeDialogue::Ticket*> opts;
            for(U i=0;i<5;i++){
                auto& q=lanes[i];auto& c=q.line;
                c=line;c.token=1100+i;c.cue=200+i;c.id=c.text=std::to_string(i);
                c.end=c.position+1000+i*500;
                if(i<3)opts.push_back(&q);
            }
            auto began=log.now;
            keep.tick(opts,log);
            assert(keep.heldPed.empty()&&keep.native_.own_->text=="0~n~1~n~2");
            auto render=[&](U n){
                id=n;put(m+12,1u);put(m+0x5c,1u);put(table+16,id);
                U x=id;x=(x^(x>>16))*0x85ebca6b;x=(x^(x>>13))*0xc2b2ae35;x^=x>>16;table[0]=x&127;
                put(table+48,P(keep.native_.own_->text.data()));put(table+56,H(keep.native_.own_->text.size()));
                put(mem+keep.native_.next_id_rva,n+1);
            };
            render(123);log.now+=55;keep.tick(opts,log);
            assert(keep.heldPed.size()==3&&keep.heldPed.front().party==0);
            lanes[0].quiet=true;lanes[1].done=true;
            lanes[4].party=8;lanes[4].quiet=true;opts={&lanes[0],&lanes[1],&lanes[3],&lanes[4]};
            log.now+=170;keep.tick(opts,log);
            assert(keep.native_.own_->id==123&&!keep.native_.own_->retiring&&keep.heldPed.size()==3);
            assert(keep.heldPed[0].deadline==began+1000);
            opts.clear();log.now=began+999;keep.tick(opts,log);
            assert(keep.native_.own_->id==123&&!keep.native_.own_->retiring);
            log.now++;keep.tick(opts,log);
            assert(keep.native_.own_->id==124&&keep.native_.own_->text=="1~n~2");
            assert(keep.native_.own_->end_us==int64_t(began+1500)*1000);
            render(124);log.now+=60;opts={&lanes[4]};keep.tick(opts,log);
            assert(keep.heldPed.size()==2&&keep.native_.own_->text=="1~n~2");
            opts.clear();log.now=began+1500;keep.tick(opts,log);
            assert(keep.native_.own_->text=="2"&&keep.native_.own_->end_us==int64_t(began+2000)*1000);
            render(125);log.now+=60;keep.tick(opts,log);
            log.now=began+2000;keep.tick(opts,log);
            assert(keep.heldPed.empty()&&keep.native_.own_->retiring);
            put(m+12,0u);put(m+0x5c,0u);put(mem+ui.native_.next_id_rva,123u);
            // Two trios share a single native record. Only the current winner
            // can start a sentence. No new sentence displaces a confirmed one.
            for(uint64_t second:{0ULL,19ULL}){
                keep.native_.own_.reset();keep.clearPed(log);
                NativeDialogue::Ticket crowd[10]{};
                for(U i=0;i<10;i++){
                    auto& q=crowd[i];auto& c=q.line;
                    c=line;c.token=1210-i;c.cue=300+i;c.id=c.text=std::to_string(i);
                    c.end=c.position+1200+100*i;
                    q.party=i<3?7:i<7?second:24;
                }
                began=log.now;opts={&crowd[0],&crowd[1],&crowd[2]};
                keep.tick(opts,log);render(123);log.now+=50;keep.tick(opts,log);
                assert(keep.heldPed.size()==3&&keep.native_.own_->text=="2~n~1~n~0");
                opts={&crowd[3],&crowd[4],&crowd[5]};
                log.now+=90;keep.tick(opts,log);
                const std::string six="2~n~1~n~0~n~5~n~4~n~3";
                assert(keep.native_.own_->id==124&&keep.native_.own_->text==six);
                render(124);log.now+=60;keep.tick(opts,log);
                assert(keep.heldPed.size()==6&&keep.native_.own_->end_us==int64_t(began+1200)*1000);
                opts={&crowd[6]};keep.tick(opts,log);
                assert(crowd[6].waiting&&keep.native_.own_->id==124);
                crowd[8].line.kind=0;crowd[8].line.text=std::string(980,'p');
                opts={&crowd[7],&crowd[8]};log.now+=100;keep.tick(opts,log);
                assert(crowd[7].waiting&&crowd[8].waiting&&keep.native_.own_->text==six&&!keep.native_.own_->retiring);
                crowd[8].line.text="P";crowd[9].line.kind=3;
                opts.push_back(&crowd[9]);keep.tick(opts,log);
                assert(keep.native_.own_->id==125&&keep.native_.own_->text=="P~n~"+six+"~n~♪ 9 ♪");
                render(125);log.now+=60;keep.tick(opts,log);
                assert(keep.heldPed.size()==6&&!keep.native_.own_->retiring);
                log.now=began+1200;crowd[7].line.position=crowd[7].line.end-375;
                keep.tick(opts,log);
                assert(keep.native_.own_->text=="P~n~2~n~1~n~5~n~4~n~3~n~7~n~♪ 9 ♪");
                assert(crowd[7].deadline==began+1575);
                render(126);log.now+=60;keep.tick(opts,log);
                assert(keep.heldPed.size()==6&&keep.confirmed(crowd[7].line.token));
                log.now=began+1575;opts.clear();keep.tick(opts,log);
                assert(keep.native_.own_->text=="5~n~4~n~3");
                put(m+12,0u);put(m+0x5c,0u);put(mem+ui.native_.next_id_rva,123u);
            }
            std::cout<<"PASS two NPC trios, overflow, expiry, ungrouped transition and text budget\n";
            // 0.8.17 recording, token 298. Already visible by +58 ms.
            // Detach at +228, return at +340 with the old ticket marked done.
            keep.native_.own_.reset();keep.clearPed(log);
            NativeDialogue::Ticket actual{line};actual.party=79;
            actual.line.token=298;actual.line.position=4669;actual.line.end=8080;
            opts={&actual};began=log.now;keep.tick(opts,log);render(123);
            log.now=began+58;keep.tick(opts,log);
            assert(keep.heldPed.size()==1&&keep.heldPed.front().party==79&&actual.deadline==began+3411);
            log.now=began+228;opts.clear();keep.tick(opts,log);
            assert(keep.confirmed(298)&&!keep.native_.own_->retiring);
            actual.done=true;opts={&actual,&lanes[4]};
            log.now=began+340;keep.tick(opts,log);
            assert(keep.native_.own_->text==line.text&&keep.confirmed(298));
            // New native speech does not cut off the already visible NPC.
            U parallel[]={123,501};
            put(m+8,2u);put(m+12,2u);put(m+16,P(parallel));
            log.now=began+400;keep.tick(opts,log);
            assert(keep.confirmed(298)&&keep.native_.own_->id==123);
            put(m+8,1u);put(m+12,1u);put(m+16,P(&id));
            opts.clear();log.now=began+3410;keep.tick(opts,log);
            assert(keep.confirmed(298));
            log.now++;keep.tick(opts,log);
            assert(keep.heldPed.empty()&&keep.native_.own_->retiring);
            put(m+12,0u);put(m+0x5c,0u);put(mem+ui.native_.next_id_rva,123u);
            std::cout<<"PASS three independent NPC deadlines, group exclusion and 298 detach/return\n";
        }
        // Two separate NPCs and a song use three independently timed lines.
        NativeDialogue::Ticket a{line},b{line},song{line};
        a.line.token=701;b.line.token=702;song.line.token=703;
        b.line.text="乙";b.line.id="npc_B";b.line.end=line.position+900;
        song.line.text="♪ 音乐 ♪";song.line.id="song";song.line.kind=3;
        id=130;put(mem+ui.native_.next_id_rva,id);put(table+16,id);
        h=id;h=(h^(h>>16))*0x85ebca6b;h=(h^(h>>13))*0xc2b2ae35;h^=h>>16;table[0]=h&127;
        v={&song,&b,&a};
        for(auto q:v)log.event("candidate",q->line);
        ui.tick(v,log);
        assert(ui.native_.own_&&ui.native_.submitted.size()==3);
        auto combined=ui.native_.own_->text;
        assert(combined==line.text+"~n~乙~n~♪ 音乐 ♪");
        put(m+12,1u);put(m+0x5c,1u);put(table+48,P(combined.data()));put(table+56,H(combined.size()));
        log.now+=50;ui.tick(v,log);
        assert(ui.native_.own_->seen&&!ui.native_.own_->retiring);
        // An unrelated request may be cancelled before the next draw.
        put(m+0x114,1u);put(m+0x120,901u);
        ui.tick(v,log);assert(!a.done&&!song.done&&!ui.native_.own_->retiring);
        put(m+0x114,0u);
        auto due=a.deadline;
        Live::Source src{};src.ticket=a;src.advanced=log.now;
        assert(Live::mayHold(src,{},log.now+100)&&!Live::mayHold(src,{},log.now+146));
        log.now+=50;ui.tick(v,log);
        assert(a.deadline==due&&ui.native_.own_->id==130&&!ui.native_.own_->retiring);
        log.now+=800;put(mem+ui.native_.next_id_rva,124u);ui.tick(v,log);
        assert(ui.native_.own_&&ui.native_.own_->id==124&&b.done&&ui.native_.own_->text==line.text+"~n~♪ 音乐 ♪");
        assert(a.deadline==due&&!a.done&&!song.done);
        log.now+=30;put(m+0x114,1u);put(m+0x120,124u);
        put(m+0x140,P(ui.native_.own_->text.data()));put(m+0x148,H(ui.native_.own_->text.size()));
        ui.tick(v,log);assert(ui.native_.own_&&!ui.native_.own_->retiring&&!a.done);
        // A reset discards held speech. Genuine story dialogue blocks new speech.
        ui.clearPed(log);
        put(m+0x114,0u);put(m+0x5c,0u);put(m+12,0u);id=500;put(mem+ui.native_.next_id_rva,501u);
        v={&song};log.now+=50;ui.tick(v,log);
        assert(ui.native_.own_&&ui.native_.own_->text==song.line.text&&!song.done);
        U displayed[2]={500,501};put(m+8,2u);put(m+12,2u);put(m+16,P(displayed));
        put(m+0x5c,1u);id=501;put(table+16,id);
        h=id;h=(h^(h>>16))*0x85ebca6b;h=(h^(h>>13))*0xc2b2ae35;h^=h>>16;table[0]=h&127;
        put(table+48,P(song.line.text.data()));put(table+56,H(song.line.text.size()));
        log.now+=40;ui.tick(v,log);
        assert(ui.native_.own_&&ui.native_.own_->seen&&ui.native_.own_->retiring&&!song.done);
        VirtualFree(mem,0,MEM_RELEASE);
    }
};
void FakeUI::lyrics(B* mem){
    // One stereo source in the simulated image. Use the real scan, pause,
    // catalog, selection and display paths. Supply station and meter snapshots.
    Live live;live.base=P(mem);
    assert(live.catalog.open("build/catalog.bin"));
    live.ui=std::make_unique<NativeDialogue>(nullptr);
    auto& ui=*live.ui;ui.native_.base_=live.base;
    ui.display.anchors[3].custom=ui.display.anchors[2].custom=true;
    auto map=[&](U at,U size){assert(VirtualAlloc(mem+at,size,MEM_COMMIT,PAGE_READWRITE));};
    auto put=[](B* p,auto v){memcpy(p,&v,sizeof v);};
    B node[512]{},banks[16]{},resource[80]{},fmt[32]{},header[16]{},stream[8]{};
    constexpr U control=13,length=28911370;
    constexpr U status=0x1660+0x3030+0x468*control+0x460;
    B mixer[status+4]{};mixer[status]=1;
    map(0x9af29f8,sizeof(Pool));put(mem+0x9af29f8,Pool{P(node),1,sizeof node});
    map(0x9aeb630,0xaa8+2048);B& active=mem[0x9aeb630];
    map(0xa924088,8);put(mem+0xa924088,P(mixer));
    map(0xa9246e8,8);put(mem+0xa9246e8,P(banks));
    put(node,live.base+0x65f4e20);put(node+0x34,H(control));node[0x37]=255;
    put(node+0x60,P(123));put(node+0x6a,H(1));put(node+0x70,P(fmt));
    put(node+0x78,H(2));put(node+0xbc,H(48000));put(node+0xd8,length);
    put(fmt,length);put(fmt+8,H(48000));fmt[28]=11;fmt[29]=2;
    put(banks+8,P(resource));put(resource+0x30,P(header));put(resource+0x40,P(stream));
    put(header,0x54414441u);header[6]=0x25;put(header+8,2u);put(stream+4,49522517u);
    auto& slot=live.radio.slots[control];
    slot.queried=true;
    auto& r=slot.data;
    level::running=true;
    std::vector<Live::Ticket*> options;
    P now=1000;
    auto step=[&](U dt,float power=.01f,bool consume=true,U distance=100){
        now+=dt;live.trace.now=now;r.ms+=dt;
        if(consume)put(node+0xac,r.ms*96);
        options.clear();live.scan(options);live.retainProgram(options);
        auto& s=live.states.at(0);
        s.range={distance,1,0,1};s.rangeAt=now;s.rangeControl=control;s.rangeStation=s.station;
        live.nextRange=now+100;
        if(power>=0)level::watches[0].batch.add(power,1,now);
        live.applyLevels(options,{1,0});
        ui.tick(options,live.trace,/*lyricsResolved=*/true);
        assert(!live.failures);
    };
    auto start=[&](U pos=46000){
        live.states.clear();live.focus={};live.leaders={NA,NA};
        ui.display.clear();active=1;mixer[status+2]=0;
        slot.object=1;r={4086899508u,476030366,control,pos-100,301160};
        step(50);step(50);step(50);
        auto& t=live.states.at(0).ticket;
        assert(t.line.position==pos+50&&t.line.kind==3&&ui.confirmed(t.line.token));
        return t.line.token;
    };
    auto token=start();
    ui.display.publish({{99999,now+5000,2,"news"}},now);
    slot.object=0;step(50);
    assert(options.empty()&&ui.presenting(99999));
    assert(!ui.presenting(token));
    for(int i=0;i<310;++i){step(50);assert(options.empty());}
    assert(!ui.display.hasRows());
    token=start();++r.station;step(50);
    assert(options.empty()&&!ui.presenting(token));
    token=start();++r.track;step(50);
    assert(options.empty()&&!ui.presenting(token));
    token=start();mixer[status+2]=1;step(50);
    assert(!live.states.at(0).advanced&&options.empty()&&!ui.presenting(token));
    mixer[status+2]=0;step(50);assert(ui.presenting(token));

    token=start();active=0;step(100);step(45);
    assert(options.size()==1&&ui.presenting(token)&&options.front()->line.position==r.ms);
    step(20);assert(options.empty()&&!ui.presenting(token));
    step(50);assert(options.empty()&&!ui.presenting(token));
    token=start(300500);
    const U lastLineEnd=std::min(r.duration,live.states.at(0).ticket.line.end);
    assert(lastLineEnd>r.ms&&lastLineEnd<=301160);
    while(r.ms+50<lastLineEnd){step(50);assert(ui.presenting(token));}
    step(50);
    assert(r.ms>=lastLineEnd&&options.empty()&&!ui.presenting(token));

    // The gap between the first two sung lines must keep one ticket.
    ui.display.anchors[3].rolling=true;
    token=start(49000);
    const auto firstLine=live.states.at(0).ticket.line;
    const U nextCue=firstLine.rollingUntil;
    assert(!firstLine.next.empty()&&nextCue>firstLine.end+500);
    while(r.ms+50<nextCue){
        step(50);
        assert(ui.confirmed(token)&&live.states.at(0).ticket.line.token==token);
    }
    step(50);
    auto advanced=live.states.at(0).ticket.line;
    assert(r.ms>=nextCue&&advanced.start==nextCue&&advanced.plain==firstLine.next&&advanced.token!=token);
    assert(ui.confirmed(advanced.token)&&!ui.presenting(token));
    const U midGap=firstLine.end+(nextCue-firstLine.end)/2;
    token=start(midGap);slot.object=0;step(50);
    assert(options.empty()&&!ui.presenting(token));
    token=start(midGap);++r.track;step(50);
    assert(options.empty()&&!ui.presenting(token));
    token=start(300500);
    while(r.ms+50<r.duration){step(50);assert(ui.confirmed(token));}
    step(50);assert(!ui.presenting(token));
    ui.display.anchors[3].rolling=false;
    token=start(49000);
    while(r.ms<firstLine.end)step(50);
    assert(!ui.presenting(token));
    std::cout<<"PASS rolling song gap, transition, retune, outro, actual end and single-line expiry\n";

    // Same station outside the car. Keep audible lyrics across a text gap,
    // then lose the receiver send, recover and fall below the distance limit.
    token=start();
    while(r.ms<nextCue+50)step(50,.01f,true,500);
    auto next=live.states.at(0).ticket.line.token;
    assert(next!=token&&ui.confirmed(next)&&!ui.presenting(token));
    step(60,-1);step(60,-1);assert(ui.presenting(next));
    step(20,-1);assert(!ui.presenting(next));
    step(50,.01f,false);assert(options.empty()&&!ui.presenting(next));
    step(50);assert(ui.presenting(next));
    for(int i=0;i<20;++i)step(50,.000001f,true,1000);
    assert(ui.presenting(next));
    step(50,.000001f,true,1000);assert(!ui.presenting(next));

    // With a silent receiver the station and samples may still be advancing.
    token=start();
    for(int i=0;i<21;++i)step(50,0);
    assert(!ui.presenting(token));
    while(r.ms<nextCue+50)step(50,0);
    assert(options.size()==1&&options.front()->quiet&&options.front()->line.token!=token);
    assert(!ui.display.hasRows());

    // Station time alone must not start a lyric when the decoder stalls.
    start();
    while(r.ms+50<nextCue)step(50);
    auto before=live.serial;
    step(50,.01f,false);
    assert(options.empty()&&live.serial==before&&!ui.display.hasRows());
    step(50);assert(live.serial>before&&ui.confirmed(live.serial));
    level::running=false;
    std::cout<<"PASS lyric stop, replacement, pause, end, receiver gaps and outdoor playback\n";
}
static Frame frame(const char* hex,U i,U h,U n,U r,U z){
    Frame f{};auto& id=f.id;
    for(U k=0;k<40;++k)id.dir.bytes[k]=B(std::stoi(std::string(hex+k*2,2),nullptr,16));
    id.ord=H(i);id.stream=h;id.length=n;id.rate=H(r);id.size=z;
    id.capacity=65536;f.ms=1000;f.source=f.enabled=true;
    return f;
}
struct CountedMix : Mix {
    static inline U begins{},samples{};
    bool begin(P image,auto read){
        ++begins;
        return Mix::begin(image,read);
    }
    std::vector<voice::Send> sample(const Frame& f,P token,Meters& meters,auto read)const{
        ++samples;
        return Mix::sample(f,token,meters,read);
    }
};
struct PoliceMixTap : cue::EventTap {
    using Event=std::tuple<std::string,P,U,P>;
    std::vector<Event> events;
    static bool diagnostic(std::string_view event){
        return event.starts_with("route_")||event.starts_with("bus_")||event=="input_rms";
    }
    void push(const char* event,const cue::Choice& line,U handle,P value,P)override{
        if(diagnostic(event))events.emplace_back(event,line.token,handle,value);
    }
};
static auto policeChoice(const cue::Choice& line){
    return std::tie(line.token,line.kind,line.cue,line.position,line.start,line.end,line.station,line.track,
                    line.id,line.text,line.plain,line.original,line.next,line.nextOriginal,line.rollingUntil);
}
static std::vector<cue::Choice> policeMix(const Frame& police,U mode,bool switching=false){
    Live live;
    assert(live.catalog.open("build/catalog.bin"));
    auto mem=static_cast<B*>(VirtualAlloc(nullptr,0xb000000,MEM_RESERVE,PAGE_READWRITE));
    assert(mem);live.base=P(mem);
    auto map=[&](U at,U size){assert(VirtualAlloc(mem+at,size,MEM_COMMIT,PAGE_READWRITE));};
    auto put=[](B* p,auto value){memcpy(p,&value,sizeof value);};
    auto& id=police.id;
    B node[0x200]{},dec[0x140]{},banks[16]{},resource[80]{},fmt[32]{},header[16]{};
    Ring ring{};
    U num=id.dir.at<U>(8);
    assert(id.ord&&id.ord<num-1);
    std::vector<U> streams(num+4);
    streams[0]=id.dir.at<U>(16);streams[id.ord]=id.stream;
    memcpy(streams.data()+num-1,id.dir.bytes.data()+20,20);
    memcpy(header,id.dir.bytes.data(),sizeof header);
    put(banks+8,P(resource));put(resource+0x30,P(header));put(resource+0x40,P(streams.data()));
    put(fmt,id.length);put(fmt+8,id.rate);fmt[28]=11;
    put(node,live.base+0x65f4e20);put(node+8,H(7));put(node+0x34,H(1));node[0x37]=255;
    put(node+0x60,P(dec));put(node+0x6a,id.ord);put(node+0x70,P(fmt));
    put(node+0x78,H(1));put(node+0xbc,id.rate);put(node+0xc0,1u);
    put(node+0xd8,id.length);put(node+0xe0,id.size);node[0x117]=2;
    put(dec,live.base+0x65f4730);put(dec+8,11u);put(dec+0x10c,id.capacity);
    put(dec+0x134,1u);put(dec+0x138,P(&ring));
    map(0x9af29f8,sizeof(Pool));put(mem+0x9af29f8,Pool{P(node),1,sizeof node});
    map(0x9aeb630,0xaa8+2048);mem[0x9aeb630]=1;
    map(0xa9246e8,8);put(mem+0xa9246e8,P(banks));
    map(0x9aea944,12);

    constexpr U status=0x1660+0x3030+0x468+0x460;
    B mixer[status+4]{},input[0x600]{},outputs[2][0x820]{},sends[2][144]{};
    std::array<std::int16_t,4608> meter{};
    mixer[status]=1;mixer[0x1540]=1;put(mixer+0x1548,77u);
    put(mixer+0x14,2u);put(mixer+0x18,P(outputs));put(mixer+0x28,P(input));
    map(0xa924088,8);put(mem+0xa924088,P(mixer));
    put(input+0x230,2u);put(input+0x234,2u);put(input+0x240,P(sends));
    put(input+0x5b0,1u);put(input+0x5e0,P(meter.data()));put(input+0x5f4,7u);
    map(0x9ac81c0,64);
    for(U i=0;i<2;++i){
        auto bus=outputs[i]+0x7d0;
        put(bus,1u);put(bus+4,i);put(bus+20,-int(i));bus[50]=1;bus[58]=B(i);
        put(bus+64,0x1234u+i);
        put(mem+0x9ac81c0+32*i+24,i<<16);
        put(sends[i],i?.25f:.5f);put(sends[i]+128,H(i));
    }

    PoliceMixTap tap;
    auto consumers=[&](U mask){
        if((mask&1)&&!live.trace.f)openTemporaryTrace(live.trace);
        if(!(mask&1)&&live.trace.f){fclose(live.trace.f);live.trace.f=nullptr;}
        live.trace.tap=(mask&2)?&tap:nullptr;
    };
    consumers(mode);
    std::vector<cue::Choice> choices;
    std::vector<Live::Ticket*> options;
    live.trace.now=1000;
    U position=8000,cursor=0;
    auto step=[&](U dt,bool candidate,bool sampled,bool rms=false,bool unknown=false){
        live.trace.now+=dt;position+=128;cursor+=256;ring.read+=256;
        put(node+0xac,position);put(node+0x40,P(position));put(input+0x5e8,cursor);
        const long fileStart=live.trace.f?ftell(live.trace.f):0;
        tap.events.clear();options.clear();CountedMix::begins=CountedMix::samples=0;
        live_pool::ReadProfile attributed;
        const bool diagnose=live.profiling();
        {
            Live::ProfileScope profile(diagnose?&live.profile:nullptr);
            live_pool::ReadScope reads(diagnose?&attributed:nullptr);
            live.scan<CountedMix>(options);
        }
        if(diagnose){
            using enum live_pool::ReadProfile::Decoder;
            assert(attributed.decoder[Standalone].calls==1&&attributed.decoder[Route].calls==1);
            assert(attributed.decoder[BeforeObserve].calls==bool(mixer[status+2]));
            assert(attributed.nodes.headers==1&&!attributed.nodes.unknownVtable&&attributed.nodes.runs[0]==1);
        }
        assert(!live.failures&&options.size()==size_t(candidate));
        assert(CountedMix::begins==U(sampled)&&CountedMix::samples==U(sampled));
        cue::Choice line=candidate?options.front()->line:cue::Choice{};
        if(candidate)assert(line.kind==0&&line.token);
        choices.push_back(line);
        std::vector<PoliceMixTap::Event> expected;
        if(sampled){
            if(unknown)expected.emplace_back("route_unknown",line.token,0,0);
            else for(U i=0;i<2;++i){
                expected.emplace_back(i?"route_blocked":"route_gain",line.token,0x1234+i,
                                      std::bit_cast<U>(i?.25f:.5f));
                expected.emplace_back(i?"bus_idle":"bus_closed",line.token,0x1234+i,77);
                if(rms)expected.emplace_back("input_rms",line.token,0,0);
            }
        }
        if(live.trace.tap)assert(tap.events==expected);
        if(live.trace.f){
            char row[1024];
            size_t n=0;
            assert(fileStart>=0&&!fseek(live.trace.f,fileStart,SEEK_SET));
            while(fgets(row,sizeof row,live.trace.f)){
                std::string_view data(row);
                auto start=data.find('\t')+1,end=data.find('\t',start);
                auto event=data.substr(start,end-start);
                if(!PoliceMixTap::diagnostic(event))continue;
                assert(n<expected.size());
                const auto& [name,token,handle,value]=expected[n++];
                assert(event==name&&data.substr(end).starts_with("\t"+std::to_string(token)+"\t"));
                assert(data.ends_with("\t"+std::to_string(handle)+"\t"+std::to_string(value)+"\n"));
            }
            assert(n==expected.size()&&!fseek(live.trace.f,0,SEEK_END));
        }
    };
    step(20,false,false);
    if(switching){
        step(20,true,false); // Candidate already exists with diagnostics off.
        assert(!live.states.at(0).mixed&&!live.states.at(0).measuredToken);
        consumers(2);step(10,true,true);
        consumers(0);step(10,true,false);
        assert(live.states.at(0).mixed==1050&&live.states.at(0).measuredToken==choices.back().token);
        consumers(1);step(10,true,true,true); // Same token, 20 ms after its last sample.
        consumers(3);step(10,true,false);
        consumers(0);step(40,true,false); // Due even without a token change.
    }else{
        step(20,true,mode!=0);
        step(20,true,false);
        step(20,true,mode!=0,mode!=0);
        live.states.at(0).ticket.line={}; // Reissue the same cue with a fresh ticket inside 40 ms.
        step(20,true,mode!=0);
        assert(choices[4].token!=choices[3].token);
        step(20,true,false);
        mixer[0x1540]=0;step(20,true,mode!=0,false,true);
        mixer[status+2]=1;step(20,false,false);
        mixer[status+2]=0;step(20,true,mode!=0,false,true);
    }
    assert(VirtualFree(mem,0,MEM_RELEASE));
    return choices;
}
static void checkPoliceMix(const Frame& police){
    std::array<std::vector<cue::Choice>,4> choices;
    // Exercise each enabled sink before testing the disabled regression.
    for(U mode:{1u,2u,3u,0u})choices[mode]=policeMix(police,mode);
    for(U mode=1;mode<4;++mode)
        assert(std::equal(choices[0].begin(),choices[0].end(),choices[mode].begin(),choices[mode].end(),
                         [](const auto& a,const auto& b){return policeChoice(a)==policeChoice(b);}));
    policeMix(police,0,true);
    std::cout<<"PASS police mix consumers, exact events, 40 ms and ticket cadence, pause and live switches\n";
}
static void checkRejectedSpeech(Live& live,Frame npc){
    auto reject=[&](Frame f){
        assert(!live.catalog.lookup(live_radio::key(f,false)));
        std::vector<Live::Ticket*> opts;
        live.states.erase(5);
        live.observe(5,f,false,18,{},opts);
        auto old=f;
        f.ms+=40;f.sample+=1000;f.total+=1000;f.head+=2000;
        assert(!strcmp(classify(&old,f),"read"));
        live.observe(5,f,false,18,{},opts);
        assert(opts.empty()&&!live.states.at(5).match&&!live.states.at(5).ticket.line.token);
    };
    ++npc.id.size;
    reject(npc);
    // Locate a real shared key without embedding any catalog rows.
    std::ifstream file("build/catalog.bin",std::ios::binary);
    U count{};
    file.seekg(8);file.read(reinterpret_cast<char*>(&count),sizeof count);
    file.seekg(16);
    cue::Entry prev{},entry{};
    for(U i=0;i<count;++i,prev=entry){
        assert(file.read(reinterpret_cast<char*>(&entry),sizeof entry));
        auto& k=entry.key;
        if(!i||prev.key!=k||prev.kind+entry.kind!=1||k.layout!=2||k.samples<=1000)continue;
        auto& id=npc.id;
        memcpy(id.dir.bytes.data(),k.dir,sizeof k.dir);
        id.ord=H(k.ordinal);id.stream=k.stream;id.length=k.samples;id.rate=H(k.rate);id.size=k.extent;
        assert(live_radio::key(npc,false)==k);
        reject(npc);
        std::cout<<"PASS advancing speech with unknown and shared police/NPC keys\n";
        return;
    }
    assert(false&&"Expected a shared police/NPC key in the test catalog");
}
// 0.8.1 session, node 152 generation 8453. These are control values only.
static void outputReturn(Live& live,bool previouslyVisible){
    auto f=frame("41444154010002ff83020000c496000025ee0be05c88f9ffe4d7002001000036c496000000020055",
                 442,378399725,392321,48000,59392);
    f.id.capacity=11520;f.id.clip=8454;f.id.decoder=416;
    std::vector<Live::Ticket*> opts;
    live.states.erase(152);
    auto step=[&](U t,U sample,U head){
        opts.clear();live.trace.now=f.ms=t;f.sample=sample;f.total=sample;f.head=head;
        live.observe(152,f,false,65535,{},opts);
    };
    step(22048,52208,736);step(22092,54000,4320);step(22139,56816,9952);
    assert(opts.size()==1&&opts.front()->line.end==1920);
    auto first=opts.front()->line.token;
    opts.front()->deadline=f.ms+1920-opts.front()->line.position;
    Block<0x200> gap{};
    auto set=[&](U o,auto v){std::memcpy(gap.bytes.data()+o,&v,sizeof v);};
    set(8,H(0xffff));set(0x70,f.id.clip);set(0x68,f.id.bank);set(0x6a,f.id.ord);
    set(0x34,H(65535));set(0xbc,f.id.rate);set(0xd8,f.id.length);set(0xc0,1u);
    const U silent[][2]={{22188,58864},{22240,61168},{22289,63216},{22329,65008},
        {22383,67824},{22431,70128},{22478,72432},{22525,74480},{22569,77296},
        {22618,79088},{22665,81648},{22708,83440},{22752,85744}};
    for(auto& pair:silent){
        live.trace.now=pair[0];set(0x40,P(pair[1]));set(0xac,pair[1]);
        if(pair[0]==22188){
            set(8,H(1));assert(!live.noteSilent(152,gap,true));set(8,H(0xffff));
            set(0x40,P(pair[1]+1));assert(!live.noteSilent(152,gap,true));set(0x40,P(pair[1]));
        }
        assert(live.noteSilent(152,gap,pair[0]==22188&&previouslyVisible)==previouslyVisible);
    }
    f.id.decoder=223;
    step(22802,87024,0);assert(opts.empty());
    step(22851,89328,4608);
    assert(opts.size()==1&&opts[0]->line.position==1861&&opts[0]->done==previouslyVisible);
    assert((opts[0]->line.token==first)==previouslyVisible);
    step(22884,90864,7680);assert(opts[0]->done==previouslyVisible);
    step(22917,92400,10752);
    assert(opts.size()==1&&!opts[0]->done&&opts[0]->line.token!=first&&opts[0]->line.start==1920);
    live.states.erase(152);
}
static void replay(Live& live,const char* path){
    std::ifstream in(path);assert(in);
    U frameNpc=0,frameMusic=0,twoNpc=0,combined=0;
    std::string d;
    U j,gen,ord,h,n,r,z,ch,ctrl,layout;
    P ms,prevMs=0;Live::Radio car;Frame f{};
    std::vector<NativeDialogue::Ticket*> opts;
    std::set<U> cues[4];
    std::set<std::string> assets[4];
    while(in>>ms>>j>>gen>>d>>ord>>h>>n>>r>>z>>ch>>f.sample>>f.total>>f.id.capacity>>f.head
         >>ctrl>>car.station>>car.track>>car.control>>car.ms>>layout){
        auto x=frame(d.c_str(),ord,h,n,r,z);
        x.ms=ms;x.channels=ch;x.sample=f.sample;x.total=f.total;x.id.capacity=f.id.capacity;
        x.head=f.head;x.id.clip=gen;opts.clear();
        live.trace.now=ms;
        if(ms!=prevMs){
            twoNpc+=frameNpc>1;combined+=frameNpc&&frameMusic;
            frameNpc=frameMusic=0;
            prevMs=ms;
        }
        live.observe(j,x,layout==37,ctrl,car,opts);
        if(!opts.empty()){
            auto& v=opts.front()->line;
            assert(v.start<=v.position&&v.position<v.end);
            frameNpc+=v.kind==1;frameMusic+=v.kind>=2;
            cues[v.kind].insert(v.cue);assets[v.kind].insert(v.id);
        }
    }
    std::cout<<"concurrent frames npc/npc "<<twoNpc<<" npc/radio "<<combined<<std::endl;
    for(int k=0;k<4;++k)std::cout<<"replay kind "<<k<<" assets "<<assets[k].size()<<" cues "<<cues[k].size()<<std::endl;
}
static void radioReplay(Live& live,const char* file){
    std::ifstream in(file);assert(in);
    constexpr bool layered=true; // Radio captures contain interleaved ADAT stems.
    Live::Radio r{};
    Frame f{};U node{},gen{},oldTuned{};P oldCar{};
    f.id.ord=1;
    std::map<U,std::set<U>> seen;
    while(in>>f.ms>>node>>gen>>f.id.stream>>f.id.length>>f.id.rate>>f.channels>>f.sample>>
          r.control>>r.station>>oldTuned>>r.track>>r.ms>>r.duration>>oldCar){
        f.id.clip=gen;
        live.trace.now=f.ms;
        std::vector<NativeDialogue::Ticket*> opts;
        live.observe(node,f,layered,r.control,r,opts);
        for(auto t:opts){
            auto& v=t->line;
            const auto entry=live.states.at(node).match;
            assert(entry&&r.station);
            assert(!entry->track||!r.track||entry->track==r.track);
            if(layered&&entry->track&&entry->track==r.track&&r.ms!=NA){
                assert(v.position==r.ms);
            }else{
                assert(f.id.rate&&f.channels);
                const auto sourceMs=P(f.sample)*1000/(P(f.id.rate)*f.channels);
                assert(v.position==sourceMs);
            }
            seen[r.track].insert(v.cue);
        }
    }
    for(auto& [track,lines]:seen)std::cout<<std::hex<<track<<std::dec<<" "<<lines.size()<<" cues"<<std::endl;
}
static void checkNodeReads(){
    alignas(4096) Block<8192> poolData;
    Pool pool{P(&poolData),8,768};
    Block<256> bits;
    Block<2048> types;
    bits.bytes[0]=255;
    for(U i=0;i<8;++i)poolData.bytes[i*pool.stride+511]=B(i+1);
    unsigned calls=0;
    bool failBatch=false;
    auto reader=[&](P addr,void* out,size_t size){
        ++calls;
        if(size>512){
            assert(size<=4096&&addr/4096==(addr+size-1)/4096);
            if(failBatch)return false;
        }
        return live_pool::readBytes(addr,out,size);
    };
    auto sample=[&](live_pool::NodeWindow& w,U index){
        Block<512> node;
        assert(w.get(pool,bits,types,index,node,reader)&&node.bytes[511]==index+1);
    };
    live_pool::NodeWindow first;
    for(U j=0;j<8;j++)sample(first,j);
    assert(calls<8);
    live_pool::NodeWindow fallback;failBatch=true;calls=0;
    sample(fallback,0);assert(calls==2);
    live_pool::NodeWindow boundary;failBatch=false;types.bytes[1]=2;calls=0;
    sample(boundary,0);assert(calls==1&&boundary.end==1);
    types.bytes[1]=0;bits.bytes[0]=1;
    live_pool::NodeWindow sparse;sample(sparse,0);assert(sparse.end==1);
    bits.bytes[0]=255;poolData.bytes[511]=99;
    live_pool::NodeWindow next;
    Block<512> node;
    assert(next.get(pool,bits,types,0,node,reader)&&node.bytes[511]==99);
    std::cout<<"PASS adjacent source reads, page limits, sparse masks, fallback and fresh snapshots\n";
}
static void checkStations(){
    P mgrPtr{};
    Live test;test.base=P(&mgrPtr)-0xab5cdf8;
    Block<0x850> mgr{};
    Block<0x640> a{},b{};
    Block<16> assetA{},assetB{};
    mgrPtr=P(&mgr);
    auto put=[](auto& obj,U offset,auto value){memcpy(obj.bytes.data()+offset,&value,sizeof(value));};
    put(mgr,0,test.base+0x61da110);put(mgr,0x840,2u);
    put(mgr,0x40,P(&a));put(mgr,0x48,P(&b));
    put(a,8,H(26));put(b,8,H(13));
    put(a,0x360,P(&assetA));put(b,0x360,P(&assetB));
    put(assetA,8,U(0x2d31ab60));put(assetB,8,U(0xf3992334));
    put(a,0x638,.05f);put(b,0x638,.14f);
    vise_host_api_v1 api{};U calls{};api.ctx=&calls;
    api.invoke_native=[](void* data,P hash,vise_native_ctx_v1* c)->vise_status_t{
        ++*(U*)data;c->return_count=1;
        if(hash==0x82c12348be8ef532ull)c->returns[0]=c->args[0]==0x2d31ab60?0xb339be6c:0x586b12c3;
        else if(hash==0x9f04fc8ddb7dc4caull)c->returns[0]=bits(2.5f);
        else {assert(hash==0xbd161dcea2827a85ull);c->returns[0]=bits(100.f);}
        return VISE_OK;
    };
    subtitles_test::setHost(&api);
    mgrPtr=0;
    test.radio.stations();
    assert(!test.failures&&!test.resolveStation(65535).station&&!test.failures);
    assert(!test.resolveStation(26).station&&test.failures==1);
    mgrPtr=P(&mgr);
    assert(!test.resolveStation(26).station&&test.failures==1);
    test.radio.stations();
    assert(!test.radio.manager);
    assert(test.resolveStation(26).track==0xb339be6c&&test.resolveStation(26).ms==2500);
    assert(test.resolveStation(13).track==0x586b12c3&&calls==6);
    assert(!test.resolveStation(65535).station);
    put(b,8,H(26));test.radio.stations();
    assert(!test.radio.manager&&!test.resolveStation(26).station&&calls==6);
    assert(test.radio.manager==mgrPtr);
    std::cout<<"PASS deferred station table, first request, failed snapshot and next scan invalidation\n";
    put(b,8,H(13));put(a,0x638,0.f);test.radio.stations();assert(!test.resolveStation(26).station);
    put(b,8,H(27));assert(!test.resolveStation(13).station&&calls==6);
    put(mgr,0x840,257u);test.radio.stations();assert(!test.resolveStation(27).station);
    subtitles_test::setHost(nullptr);
    std::cout<<"PASS simultaneous independent station clocks, no car calls, zero activity, ambiguity and reuse\n";
}
static void checkStationBatches(){
    using live_radio::StationTable;
    using namespace game_offsets::radio;
    constexpr size_t page=4096;
    alignas(page) Block<5*page> objects;
    Block<0x850> mgr;
    const P mgrPtr=P(&mgr);
    const P base=P(&mgrPtr)-manager;
    const auto put=[](P address,auto value){std::memcpy((void*)address,&value,sizeof value);};
    const auto object=[&](size_t offset,H id){
        const P address=P(objects.bytes.data()+offset);
        put(address+station_control,id);
        return address;
    };
    const P same=object(0x100,26),cross=object(page+0xe00,27);
    const P duplicate=object(page+0x100,11);
    // The first page spans exactly 2048 bytes; the second exceeds the limit.
    const std::array<P,7> first{
        duplicate,object(0x8fe,13),cross,0,object(2*page+0x800,11),same,object(page+0x900,205)
    };
    const P table=mgrPtr+station_table;
    put(mgrPtr,base+manager_vtable);
    put(mgrPtr+station_count,142u);
    for(size_t i=0;i<first.size();++i)put(table+8*i,first[i]);
    for(size_t i=0;i<135;++i){
        const size_t offset=(3+i%2)*page+14*((i*29)%135);
        put(table+8*(first.size()+i),object(offset,0xffff));
    }
    Block<16> asset,alternate;
    put(P(&asset)+asset_id,1u);put(P(&alternate)+asset_id,1u);
    for(P address:{same,cross}){
        put(address+station_gain,1.f);
        put(address+station_asset,P(&asset));
    }
    const auto radioFields=[](const live_radio::Radio& r){
        return std::tie(r.station,r.track,r.control,r.ms,r.duration,r.trackKnown,r.object,r.asset);
    };
    const auto bucket=static_cast<size_t>(live_pool::Bucket::RadioTable);
    StationTable off,on;
    off.batchControlReads=false;
    std::array<P,2> calls{};
    U failures{};
    const auto noTrack=[](P,std::initializer_list<P>){return NA;};
    for(auto* t:{&off,&on}){
        live_pool::ReadProfile profile;
        {
            live_pool::ReadScope scope(&profile);
            t->stations();
            for(U ctrl:{26u,27u}){
                const auto r=t->resolveStation<true>(base,failures,ctrl,noTrack);
                assert(r.station==1&&r.control==ctrl&&!r.trackKnown&&r.asset==P(&asset));
            }
            assert(t->resolveStation<true>(base,failures,26,noTrack).station==1);
            assert(!t->resolveStation<true>(base,failures,11,noTrack).station);
            assert(!t->resolveStation<true>(base,failures,205,noTrack).station);
        }
        assert(!failures&&!profile.buckets[bucket].failures);
        calls[t->batchControlReads]=profile.buckets[bucket].calls;
    }
    assert(off.manager==on.manager&&off.pendingStations==on.pendingStations);
    for(size_t id=0;id<off.slots.size();++id){
        const auto& a=off.slots[id];const auto& b=on.slots[id];
        assert(std::tie(a.object,a.address,a.duplicate,a.queried)==std::tie(b.object,b.address,b.duplicate,b.queried));
        assert(radioFields(a.data)==radioFields(b.data));
    }
    assert(on.slots[11].object==duplicate&&on.slots[11].address==table&&on.slots[11].duplicate);
    assert(on.stats.firstIdReads==141&&on.stats.activeIdReads==2&&on.stats.slotsFilled==4);
    assert(!off.stats.batchCalls&&!off.stats.batchFallback&&on.stats.batchCalls==4&&!on.stats.batchFallback);
    off.stats.tableUs=off.stats.resolveUs=on.stats.tableUs=on.stats.resolveUs=0;
    on.stats.batchCalls=0;
    assert(off.stats==on.stats);
    assert(calls[0]==159&&calls[1]==24);
    std::cout<<"PASS RadioTable RPM off/on "<<calls[0]<<'/'<<calls[1]
             <<" with 2048-byte batch limit, equal slots and duplicate detection\n";

    for(auto* t:{&off,&on})for(P address:{same,cross}){
        const H ctrl=address==same?26:27;
        for(bool changeAsset:{false,true}){
            t->stations();t->stats={};
            const auto mutate=[&](P,std::initializer_list<P>){
                if(changeAsset)put(address+station_asset,P(&alternate));
                else put(address+station_control,H(11));
                return NA;
            };
            const auto r=t->resolveStation<true>(base,failures,ctrl,mutate);
            assert(!r.station&&t->slots[ctrl].queried&&!t->slots[ctrl].data.station);
            assert(t->stats.invalid==1&&t->stats.activeIdReads==1);
            assert(t->stats.batchCalls==(t->batchControlReads?3u+(address==same):0u));
            put(address+station_asset,P(&asset));put(address+station_control,ctrl);
        }
        t->stations();t->ensureStations<true>(base,failures);
        put(address+station_control,H(11));
        assert(!t->resolveStation<true>(base,failures,ctrl,noTrack).station);
        t->stations();t->ensureStations<true>(base,failures);
        assert(t->slots[11].duplicate&&!t->slots[ctrl].object);
        put(address+station_control,ctrl);
    }
    assert(!failures);
    std::cout<<"PASS station control/asset mutations, same-address ID changes and cross-page revalidation\n";

    const P memory=P(VirtualAlloc(nullptr,2*page,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    assert(memory);
    DWORD previous{};
    assert(VirtualProtect((void*)(memory+page),page,PAGE_NOACCESS,&previous));
    const P high=memory+page-2,low=memory,bad=memory+32,straddling=memory+page-1;
    put(high,H(13));put(low,H(26));
    Block<0x800> entries;
    const std::array<P,5> addresses{high,bad,0,straddling,low};
    for(size_t i=0;i<addresses.size();++i)
        if(addresses[i])put(P(entries.bytes.data()+8*i),addresses[i]-station_control);
    std::vector<std::pair<P,size_t>> reads;
    std::array<H,256> ids;
    on.stats={};
    const auto reader=[&](P address,void* out,size_t size){
        reads.emplace_back(address,size);
        // Windows protection is page-granular. Inject a partial same-page read
        // and one bad field, and use real RPM for the protected page boundary.
        if(size>sizeof(H)||address==bad){std::memset(out,0,size);return false;}
        return live_pool::readBytes<live_pool::Bucket::RadioTable>(address,out,size);
    };
    on.readControls<true>(entries,U(addresses.size()),ids,reader);
    assert((reads==decltype(reads){{high,2},{bad,2},{straddling,2},{low,2}}));
    assert(!on.stats.batchCalls&&!on.stats.batchFallback);
    const auto narrowIds=ids;

    on.maxBatchSpan=page;
    reads.clear();
    on.readControls<true>(entries,U(addresses.size()),ids,reader);
    assert((reads==decltype(reads){{low,page},{high,2},{bad,2},{straddling,2},{low,2}}));
    assert(ids==narrowIds);
    assert((std::array<H,5>{ids[0],ids[1],ids[2],ids[3],ids[4]}==std::array<H,5>{13,0xffff,0xffff,0xffff,26}));
    assert(on.stats.batchCalls==1&&on.stats.batchFallback==1);
    assert(VirtualFree((void*)memory,0,MEM_RELEASE));
    std::cout<<"PASS over-limit small reads, configurable span, ordered partial-failure fallback and protected page boundary\n";
}
static void checkStationStats(){
    using Stats=live_radio::StationTable::Stats;
    using Event=std::tuple<std::string,U,P>;
    struct Tap : cue::EventTap {
        std::vector<Event> events;
        void push(const char* name,const cue::Choice&,U handle,P value,P) override {
            if(std::string_view(name).starts_with("radio_"))events.emplace_back(name,handle,value);
        }
    };
    constexpr P track=0x82c12348be8ef532ull;
    constexpr P clock=0x9f04fc8ddb7dc4caull;
    constexpr P duration=0xbd161dcea2827a85ull;
    struct Host {
        std::vector<std::pair<P,P>> calls;
        P* manager{};
        bool invalidate{};
    };
    using Result=std::tuple<U,U,U,U,U>;
    for(U mode:{0u,1u,2u}){
        Tap tap;
        P mgrPtr{};
        Block<0x850> mgr{};
        alignas(4096) std::array<Block<0x640>,2> stations{};
        auto& [a,b]=stations;
        Block<16> assetA{},assetB{};
        Live live;
        live.base=P(&mgrPtr)-0xab5cdf8;
        if(mode==1)openTemporaryTrace(live.trace);
        if(mode==2)live.trace.tap=&tap;
        auto put=[](auto& obj,U offset,auto value){
            memcpy(obj.bytes.data()+offset,&value,sizeof value);
        };
        put(mgr,0,live.base+0x61da110);put(mgr,0x840,2u);
        put(mgr,0x40,P(&a));put(mgr,0x48,P(&b));
        put(a,8,H(26));put(b,8,H(13));
        put(a,0x360,P(&assetA));put(b,0x360,P(&assetB));
        put(a,0x638,1.f);put(b,0x638,1.f);
        put(assetA,8,1u);put(assetB,8,2u);
        Host host{{},&mgrPtr};
        vise_host_api_v1 api{};
        api.ctx=&host;
        api.invoke_native=[](void* ctx,P hash,vise_native_ctx_v1* c)->vise_status_t{
            c->return_count=1;
            if(hash==0x6f9a64f38e2b40a7ull){c->returns[0]=1;return VISE_OK;}
            auto& host=*static_cast<Host*>(ctx);
            assert(c->arg_count==1);
            host.calls.emplace_back(hash,c->args[0]);
            if(hash==track){
                if(host.invalidate)*host.manager=0;
                c->returns[0]=c->args[0]==1?3:NA;
            }else if(hash==clock)c->returns[0]=bits(2.5f);
            else {assert(hash==duration);c->returns[0]=bits(100.f);}
            return VISE_OK;
        };
        api.target_image=[](void*,vise_target_image_info_v1*){return VISE_ERR_UNAVAILABLE;};
        subtitles_test::setHost(&api);
        live.initialized=true;
        live.ui=std::make_unique<NativeDialogue>(&api);
        std::vector<Result> results;
        auto resolve=[&](U control){
            const auto r=live.resolveStation(control);
            results.emplace_back(r.station,r.track,r.control,r.ms,r.duration);
        };
        live.radio.stations();
        resolve(65535);resolve(26); // Bounds check leaves the snapshot pending.
        mgrPtr=P(&mgr);resolve(26); // A failed snapshot is retried next scan.
        live.radio.stations();
        resolve(26);resolve(26);
        resolve(13);resolve(13);
        put(b,8,H(26));
        live.radio.stations();
        resolve(26);
        put(b,8,H(13));put(a,0x638,0.f);
        live.radio.stations();
        resolve(26);resolve(26);
        host.invalidate=true;
        resolve(13);resolve(13); // Revalidation fails after the native call.
        host.invalidate=false;
        mgrPtr=P(&mgr);put(a,0x638,1.f);put(a,0x360,P(1));
        live.radio.stations();
        resolve(26);
        const std::vector<std::pair<P,P>> nativeCalls{
            {track,1},{clock,1},{duration,1},{track,2},{track,2}
        };
        assert(host.calls==nativeCalls&&live.failures==1);
        const Result absent{0,0,NA,NA,0},playing{1,3,26,2500,100000},unknown{2,0,13,NA,0};
        const std::vector<Result> expected{
            absent,absent,absent,playing,playing,unknown,unknown,
            absent,absent,absent,absent,absent,absent
        };
        assert(results==expected);
        const auto s=live.radio.stats;
        std::vector<Event> rows{
            {"radio_table_builds",5,4},{"radio_table_stats",7,s.tableUs},
            {"radio_resolve_stats",13,s.resolveUs},{"radio_resolve_cache",4,5},
            {"radio_resolve_native_0_1",10,2},{"radio_resolve_native_3",1,0},
            {"radio_resolve_range_empty",1,2},{"radio_resolve_duplicate_inactive",1,1},
            {"radio_resolve_invalid",2,0},
            {"radio_table_first_id_reads",0,8},{"radio_table_active_id_reads",0,2}
        };
        for(U i=0;i<s.idGaps.size();++i)rows.emplace_back("radio_table_id_gap",i,s.idGaps[i]);
        if(mode)rows.emplace_back("radio_table_batch_reads",6,0);
        if(mode){
            assert(s==(Stats{5,4,7,13,4,5,10,2,1,1,2,1,1,2,8,2,s.idGaps,s.tableUs,s.resolveUs,6,0}));
            P gaps{};
            for(P n:s.idGaps)gaps+=n;
            assert(gaps==4);
            assert(s.tableUs>0&&s.resolveUs>=s.tableUs);
        }else assert(s==Stats{});
        auto fileRows=[&](){
            std::vector<std::string> lines;
            rewind(live.trace.f);
            char row[512];
            while(fgets(row,sizeof row,live.trace.f)){
                std::string_view data(row);
                if(data.substr(data.find('\t')+1).starts_with("radio_"))lines.emplace_back(row);
            }
            assert(!fseek(live.trace.f,0,SEEK_END));
            return lines;
        };
        live.tick("build",0,4980);
        assert(tap.events.empty()&&live.radio.stats==s);
        if(live.trace.f)assert(fileRows().empty());
        live.tick("build",0,5000);
        assert(live.summary==5000&&live.radio.stats==Stats{});
        live.tick("build",0,10000);
        assert(live.summary==10000&&live.radio.stats==Stats{});
        if(mode==2)assert(tap.events==rows);
        if(live.trace.f){
            const auto actual=fileRows();
            assert(actual.size()==rows.size());
            for(size_t i=0;i<rows.size();++i){
                const auto& [name,handle,value]=rows[i];
                assert(actual[i].starts_with("5000\t"+name+"\t"));
                assert(actual[i].ends_with("\t"+std::to_string(handle)+"\t"+std::to_string(value)+"\n"));
            }
        }
        assert(host.calls==nativeCalls);
        subtitles_test::setHost(nullptr);
    }
    std::cout<<"PASS radio table and resolver window counts, native order and output with file, tap and no diagnostics\n";
}
static void checkReadAndTickProfile(){
    using Bucket=live_pool::Bucket;
    using Event=std::tuple<std::string,U,P>;
    static P clock;
    testDiagnosticClock=[](){return clock+=7;};
    P source=9,copy{};
    auto* reserved=VirtualAlloc(nullptr,4096,MEM_RESERVE,PAGE_NOACCESS);
    assert(reserved);
    auto checkRead=[&]<size_t i>(live_pool::ReadProfile* profile){
        constexpr auto bucket=static_cast<Bucket>(i);
        assert(live_pool::read<bucket>(P(&source),copy)&&copy==source);
        assert(!live_pool::read<bucket>(P(reserved),copy));
        assert(!live_pool::read<bucket>(1,copy)); // Rejected before calling RPM.
        if(profile){
            const auto& total=profile->buckets[i];
            assert(total.calls==2&&total.failures==1&&total.bytes==sizeof source&&total.elapsedUs==14);
            assert(total.logicalReads==3&&total.logicalFailed==2&&total.requestedBytes==3*sizeof source);
        }
    };
    auto checkBuckets=[&]<size_t... i>(live_pool::ReadProfile* profile,std::index_sequence<i...>){
        live_pool::ReadScope scope(profile);
        (checkRead.template operator()<i>(profile),...);
    };
    live_pool::ReadProfile reads;
    constexpr auto buckets=std::make_index_sequence<static_cast<size_t>(Bucket::Count)>{};
    checkBuckets(nullptr,buckets);
    assert(clock==0);
    checkBuckets(&reads,buckets);
    assert(!live_pool::activeProfile&&VirtualFree(reserved,0,MEM_RELEASE));

    struct Tap : cue::EventTap {
        std::vector<Event> events;
        void push(const char* name,const cue::Choice&,U handle,P value,P) override {
            const std::string_view event=name;
            if(event.starts_with("rpm_")||event.starts_with("tick_"))events.emplace_back(name,handle,value);
        }
    };
    vise_host_api_v1 api{};
    U gameTime=20;
    api.ctx=&gameTime;
    api.invoke_native=[](void* ctx,P hash,vise_native_ctx_v1* c)->vise_status_t{
        c->return_count=2;
        c->returns[0]=hash==0x6471f11ff69d8a77ull||hash==0xd1f0e9882bd42914ull;
        if(hash==0x030eff3e882056a7ull||hash==0x582c0998b0981713ull)
            c->returns[0]=*static_cast<U*>(ctx);
        return VISE_OK;
    };
    api.target_image=[](void*,vise_target_image_info_v1*){return VISE_ERR_UNAVAILABLE;};
    subtitles_test::setHost(&api);
    Live::TickProfile nested;
    {
        Live::ProfileScope scope(&nested);
        Live::StageTimer scan(Live::ScanRetain);
        assert(Live::query(0,{},3).a==0); // Return-count failure still calls the host.
    }
    assert(nested.nativeCalls==1&&nested.stageUs[Live::NativeQuery]==7&&nested.stageUs[Live::ScanRetain]==14);
    for(U mode:{0u,1u,2u}){
        Tap tap;
        Pool empty{};
        Live live;
        live.sampleStages=true; // A sampling request alone must leave blackbox clocks dormant.
        live.base=P(&empty)-0x9af29f8;
        live.initialized=true;
        live.ui=std::make_unique<NativeDialogue>(&api);
        live.overheadActive=true;
        live.playback.update({1,0},0,0);
        gameTime=20;
        if(mode==1)openTemporaryTrace(live.trace);
        if(mode==2)live.trace.tap=&tap;
        const P before=clock;
        live.tick("build",0,4980);
        assert(live.samples.count==bool(mode));
        if(mode){
            const auto& sample=live.samples.samples[0];
            assert(sample.sequence==1&&sample.qpc&&live.samples.hz&&sample.rpmCalls==1);
        }
        auto& total=live.profile.reads.buckets[static_cast<size_t>(Bucket::PoolSnapshot)];
        assert(tap.events.empty()&&total.calls==(mode?1:0)&&live.profile.nativeCalls==(mode?5:0));
        assert((clock!=before)==bool(mode)&&!live_pool::activeProfile&&!Live::activeTickProfile);
        live.refreshOverhead(4984,api);
        const P auxBefore=clock;
        {
            Live::AuxiliaryScope probe(mode?&live.probeProfile:nullptr);
            P copy{};
            assert(live_pool::read<Bucket::OverheadWorld>(P(&source),copy)&&copy==source);
        }
        assert((clock!=auxBefore)==bool(mode));
        assert(live.refreshProfile.count==bool(mode)&&live.probeProfile.count==bool(mode));
        assert(live.probeProfile.reads.buckets[static_cast<size_t>(Bucket::OverheadWorld)].calls==bool(mode));
        assert(live.profile.reads.buckets[static_cast<size_t>(Bucket::OverheadWorld)].calls==0);
        gameTime=40;
        live.tick("build",0,5000);
        assert(!total.calls&&!live.profile.nativeCalls);
        assert(!live.refreshProfile.count&&!live.probeProfile.count);
        for(P elapsed:live.profile.stageUs)assert(!elapsed);
        const U pool=static_cast<U>(Bucket::PoolSnapshot);
        const std::vector<Event> expected{
            {"rpm_calls",pool,2},{"rpm_bytes",pool,2*sizeof empty},{"rpm_us",pool,14},
            {"tick_stage_us",1,42},{"tick_stage_us",2,14},{"tick_stage_us",3,28},
            {"tick_stage_us",4,7},{"tick_stage_us",5,14},{"tick_stage_us",6,70},
            {"tick_native_calls",0,10},
        };
        if(mode==1){
            rewind(live.trace.f);
            char line[512];
            while(fgets(line,sizeof line,live.trace.f)){
                std::istringstream row(line);
                std::string field,name;
                std::getline(row,field,'\t');
                std::getline(row,name,'\t');
                if(!name.starts_with("rpm_")&&!name.starts_with("tick_"))continue;
                for(U column=2;column<11;++column)std::getline(row,field,'\t');
                U handle;
                P value;
                assert(row>>handle>>value);
                tap.events.emplace_back(name,handle,value);
            }
        }
        assert(mode?tap.events==expected:tap.events.empty());
    }
    // Separate 64-bit columns retain values larger than the packed 32-bit limit.
    Tap tap;
    cue::Trace trace;
    trace.tap=&tap;
    Live::TickProfile wide;
    const P large=P(1)<<33;
    wide.reads.buckets[0]={large+1,large+2,large+3,large+4};
    wide.report(trace);
    assert(tap.events[0]==Event("rpm_calls",0,large+1)&&tap.events[1]==Event("rpm_bytes",0,large+3)&&
           tap.events[2]==Event("rpm_us",0,large+4)&&tap.events[3]==Event("rpm_fails",0,large+2));
    subtitles_test::setHost(nullptr);
    testDiagnosticClock=nullptr;
    std::cout<<"PASS RPM buckets, exclusive tick stages and diagnostic window reset\n";
}
static void checkSampleRing(){
    perf::Ring ring;
    ring.hz=10'000'000;
    for(P i=1;i<=perf::Ring::capacity+3;++i){
        perf::Sample sample{};
        sample.qpc=i*2;
        sample.wallUs=i==1?50'000:i;
        sample.rpmUs=i/2;
        sample.budget=i==1;
        ring.push(sample);
    }
    assert(ring.samples[3].sequence==4&&ring.samples[2].sequence==ring.count);
    assert(ring.slow[0].sequence==1&&ring.slow[1].sequence==ring.count&&ring.ranked==16);
    assert(perf::micros(1500,ring.hz)==150);
    FILE* f{};
    assert(!tmpfile_s(&f)&&f&&ring.write(f));
    rewind(f);
    char line[512];
    assert(fgets(line,sizeof line,f)&&std::string_view(line).starts_with("set,seq,qpc,qpc_hz,wall_us,cpu_us"));
    assert(fgets(line,sizeof line,f)&&std::string_view(line).starts_with("recent,4,8,10000000,4,0,"));
    for(size_t i=1;i<perf::Ring::capacity;++i)assert(fgets(line,sizeof line,f));
    assert(fgets(line,sizeof line,f)&&std::string_view(line).starts_with("top,1,2,10000000,50000,0,"));
    assert(std::string_view(line).ends_with(",1,0,0,0,0,0,0,0\n"));
    assert(!fclose(f));
    std::cout<<"PASS ring wrap, session slowest samples and raw QPC CSV\n";
}
static void checkLiveHost(){
    static_assert(sizeof(Handle)==16&&alignof(Handle)==8&&offsetof(Handle,b)==8);
    struct Calls {
        DWORD thread=GetCurrentThreadId();
        std::string order;
    } first,second;
    vise_host_api_v1 api{};
    api.ctx=&first;
    api.invoke_native=[](void* ctx,P hash,vise_native_ctx_v1* c)->vise_status_t{
        auto& calls=*static_cast<Calls*>(ctx);
        assert(calls.thread==GetCurrentThreadId()&&c->size==sizeof(*c)&&!c->return_count);
        if(hash==0x6f9a64f38e2b40a7ull){
            assert(!c->arg_count);
            calls.order+='Q';
            return VISE_ERR_UNAVAILABLE;
        }
        assert(c->arg_count==2&&c->args[0]==0x100000001ull&&c->args[1]==7);
        calls.order+=char('0'+hash);
        c->returns[0]=0x200000003ull;
        c->returns[1]=0x400000005ull;
        c->return_count=hash==1?1:2;
        return hash==3?VISE_ERR_UNAVAILABLE:VISE_OK;
    };
    api.target_image=[](void* ctx,vise_target_image_info_v1* image){
        auto& calls=*static_cast<Calls*>(ctx);
        assert(calls.thread==GetCurrentThreadId()&&image->size==sizeof(*image));
        calls.order+='I';
        return VISE_ERR_UNAVAILABLE;
    };
    auto other=api;
    other.ctx=&second;
    auto saved=liveHost();
    subtitles_test::setHost(&api);
    const Handle pair{0x200000003ull,0x400000005ull},missing{NA,0};
    std::initializer_list<P> args{0x100000001ull,7};
    assert(Live::query(2,args,2)==pair&&Live::one(1,args)==3);
    assert(Live::query(1,args,2)==Handle{});
    assert(Live::query(3,args)==missing&&Live::query(3,args,2)==Handle{});
    Live live;
    assert(live.catalog.open("build/catalog.bin"));
    live.tick("build",0,100);
    assert(live.ui&&first.order=="21133QI");
    // Queries read the current API. An existing dialogue keeps its original API.
    subtitles_test::setHost(&other);
    live.tick("build",0,119);
    assert(first.order=="21133QI"&&second.order.empty());
    live.tick("build",0,120);
    assert(first.order=="21133QII"&&second.order=="Q");
    const auto secondOrder=second.order;
    Live next;
    assert(next.catalog.open("build/catalog.bin"));
    next.tick("build",0,120);
    assert(live.sessionGeneration&&next.sessionGeneration==live.sessionGeneration+1);
    subtitles_test::setHost(saved);
    std::cout<<"PASS live host calls "<<first.order<<" / "<<secondOrder<<"\n";
}
static void checkPlaybackResume(const Frame& police){
    using enum PlaybackGate::State;
    PlaybackGate gate;
    const Handle ped{7,9};
    assert(gate.update(ped,UINT32_MAX-1,UINT32_MAX-20)==waiting);
    assert(gate.update(ped,UINT32_MAX,UINT32_MAX-20)==repeated);
    assert(gate.update(ped,UINT32_MAX,4)==advancing&&gate.elapsed()==25);
    assert(gate.update(ped,0,20)==advancing&&gate.elapsed()==41);
    assert(gate.update(ped,0,20)==repeated);
    assert(gate.update(ped,0,20)==suspended);
    gate.unavailable();
    assert(gate.update(ped,0,20)==suspended);
    assert(gate.update(ped,1,60)==advancing);
    assert(gate.update(ped,0,0)==boundary&&gate.elapsed()==0);

    Live live;
    assert(live.catalog.open("build/catalog.bin"));
    Frame a=police,b=police;
    a.id.node=100;b.id.node=200;
    a.id.capacity=b.id.capacity=65536;
    a.ms=b.ms=1000;a.sample=b.sample=8000;a.total=b.total=8000;
    std::vector<Live::Ticket*> options;
    auto progress=[](Frame& f,P now){
        f.ms=now;f.sample+=128;f.total+=128;f.head+=256;
    };
    live.observe(0,a,false,1,{},options);
    live.observe(1,b,false,1,{},options);
    progress(a,1040);progress(b,1040);
    live.observe(0,a,false,1,{},options);
    live.observe(1,b,false,1,{},options);
    assert(options.size()==2);
    const auto original=options.front()->line;
    options.front()->deadline=2000;
    options.front()->noticeSent=true;
    live.lastActiveScan=1040;
    live.playback.update(ped,10,100);
    live.suspendSources(false);
    assert(live.states.size()==2&&live.states.at(0).resumePending);
    live.playback.update(ped,11,140);
    options.clear();
    a.ms=5000;
    live.observe(0,a,false,1,{},options);
    assert(options.empty()&&live.states.at(0).resumePending);
    const auto lookups=live.resumeLookups,resolves=live.resumeResolves;
    progress(a,5040);progress(b,5040);
    ++b.id.decoder;
    live.playback.update(ped,12,180);
    live.observe(0,a,false,1,{},options);
    live.observe(1,b,false,1,{},options);
    assert(live.resumeLookups==lookups+1&&live.resumeResolves==resolves);
    assert(options.size()==1&&options.front()->line.token==original.token&&
           options.front()->line.text==original.text&&options.front()->line.position>original.position);
    assert(options.front()->done&&options.front()->resumedCue&&options.front()->noticeSent);
    const P observation=live.states.at(0).observationToken();
    assert(observation&&observation!=original.token);
    assert(!live.states.at(1).ticket.line.token);
    Frame fresh=a;
    fresh.id.node=300;
    live.observe(2,fresh,false,1,{},options);
    assert(live.states.size()==3&&!live.states.at(2).ticket.line.token);
    live.lastActiveScan=5040;live.lastGameScan=live.playback.elapsed();
    live.sourcesSuspended=false;
    live.suspendSources(false);live.suspendSources(false);
    assert(live.states.size()==1&&live.states.at(0).resumePending);
    live.playback.update(ped,13,220);
    progress(a,10040);options.clear();
    live.observe(0,a,false,1,{},options);
    assert(options.size()==1&&options.front()->line.token==original.token&&
           options.front()->done&&live.states.size()==1);
    assert(live.states.at(0).observationToken()!=observation);
    live.invalidatePlayback(5080);
    assert(live.states.empty()&&live.previewPaused());
    std::cout<<"PASS playback wrap, repeat, reset, long resume, stationary cursor, unchanged cue and reused slot\n";
}

static void checkPauseCallbacks(){
    struct Input {
        U frame{},timer{},load{};
        bool shortPed{},missingTimer{},hasPed=true;
    } sample;
    vise_host_api_v1 api{};
    api.ctx=&sample;
    api.invoke_native=[](void* ctx,P hash,vise_native_ctx_v1* call)->vise_status_t{
        auto& in=*static_cast<Input*>(ctx);
        call->return_count=1;
        switch(hash){
        case 0x6f9a64f38e2b40a7ull: call->returns[0]=in.load;break;
        case 0x6471f11ff69d8a77ull:
            call->return_count=in.shortPed?1:2;
            call->returns[0]=7;break;
        case 0xd1f0e9882bd42914ull: call->returns[0]=in.hasPed;break;
        case 0x030eff3e882056a7ull: call->returns[0]=in.frame;break;
        case 0x582c0998b0981713ull:
            if(in.missingTimer)return VISE_ERR_UNAVAILABLE;
            call->returns[0]=in.timer;break;
        default:assert(false);
        }
        return VISE_OK;
    };
    auto saved=liveHost();
    subtitles_test::setHost(&api);
    Live live;
    live.initialized=true;
    live.ui=std::make_unique<NativeDialogue>(&api);
    auto step=[&](P now,bool scans){
        const auto failures=live.failures;
        live.summary=now;
        live.tick("build",0,now);
        assert(live.failures==failures+U(scans));
        assert(live.previewPaused()!=scans);
    };
    step(1000,false);
    ++sample.frame;sample.timer=20;step(1020,true);
    step(1040,false);assert(!live.sourcesSuspended);
    ++sample.frame;sample.timer=40;step(1060,true);
    // No callback for several seconds. The next tick sees current game time.
    ++sample.frame;sample.timer=60;step(8040,true);
    step(8060,false);step(8080,false);step(16000,false);
    assert(live.sourcesSuspended);
    ++sample.frame;sample.timer=80;step(16020,true);
    sample.shortPed=true;step(16040,false);assert(live.playback.player().a==7);
    sample.shortPed=false;sample.missingTimer=true;step(16060,false);
    assert(live.playback.player().a==7);
    sample.missingTimer=false;sample.hasPed=false;step(16080,false);
    assert(!live.playback.player().a);
    sample.hasPed=true;sample.load=1;step(16100,false);
    sample.load=0;sample.frame=sample.timer=0;step(16120,false);
    ++sample.frame;sample.timer=20;step(16620,true);
    subtitles_test::setHost(saved);
    std::cout<<"PASS script playback gate with stalled callbacks, no callbacks, load, short return and read failure\n";
}

static void checkResumeStation(){
    for(U scenario=0;scenario<11;++scenario){
        Live live;
        assert(live.catalog.open("build/catalog.bin"));
        Frame f{};
        f.id.node=1;f.id.decoder=2;f.id.resource=3;f.id.clip=4;
        f.id.ord=1;f.id.stream=49522517;f.id.length=28911370;f.id.rate=48000;
        f.channels=2;f.enabled=f.source=true;
        Live::Radio radio{4086899508u,476030366,13,46000,301160,true,5,6};
        const bool transition=scenario==6||scenario==7;
        if(transition){
            f.id.stream=190744320;f.id.length=25256810;
            radio.track=3905124391u;radio.duration=263091;
        }
        if(scenario>=8){
            live.ui=std::make_unique<NativeDialogue>(nullptr);
            live.ui->display.anchors[3].custom=true;
            live.ui->display.anchors[3].rolling=true;
        }
        std::vector<Live::Ticket*> options;
        const Handle ped{7,9};
        live.playback.update(ped,1,20);
        auto observe=[&](P now,U pos){
            f.ms=now;f.sample=pos*96;f.total=f.sample;radio.ms=pos;
            options.clear();
            live.observe(0,f,true,13,radio,options,255);
        };
        const U start=transition?31930:46000;
        observe(1000,start);observe(1040,start+40);
        assert(options.size()==1);
        auto token=options.front()->line.token;
        auto position=options.front()->line.position;
        if(scenario==8){
            assert(options.front()->line.rollingUntil);
            options.front()->deadline=10070;
        }
        live.lastActiveScan=1040;
        P resumedAt=10000;
        U resumedPosition=start+80;
        if(scenario>=9){
            auto& display=live.ui->display;
            options.front()->deadline=1790;
            if(scenario==9){
                display.publish({{token,1790,3,"hud"}},1040);
                assert(display.visible(token));
            }
            live.playback.update(ped,2,60);
            observe(1080,start+80);
            assert(options.size()==1&&options.front()->line.token==token);
            live.lastGameScan=live.playback.elapsed();
            live.lastActiveScan=1080;
            resumedAt=3369;
            resumedPosition=start+114;
            if(scenario==9)FakeUI::expireHud(display,resumedAt);
            assert(!display.visible(token));
        }
        live.suspendSources(false);
        if(scenario>=9)live.playback.update(ped,3,94);
        else live.playback.update(ped,2,60);
        U lookups=live.resumeLookups,resolves=live.resumeResolves;
        if(scenario==1)++radio.track;
        if(scenario==2)++radio.station;
        if(scenario==3)++radio.asset;
        if(scenario==4)++f.id.resource;
        observe(resumedAt,scenario==5?90000:scenario==7?28000:resumedPosition);
        if(scenario==0||scenario>=8){
            assert(options.size()==1&&options.front()->line.token==token);
            assert(options.front()->line.position>position);
        }else if(scenario==6){
            assert(options.size()==1&&options.front()->line.token!=token);
            assert(options.front()->line.start==32000&&options.front()->line.position==32010);
        }else{
            assert(options.empty()&&!live.states.at(0).ticket.line.token);
        }
        assert(live.resumeLookups==lookups+U(scenario>=1&&scenario<=4));
        assert(live.resumeResolves==resolves+U(scenario==6));
        if(scenario==7){
            observe(10040,28040);
            assert(options.size()==1&&options.front()->line.token!=token);
            assert(options.front()->line.start==28000&&options.front()->line.position==28040);
        }
        if(scenario==8){
            assert(options.front()->deadline==10070);
            observe(10040,start+120);
            assert(options.size()==1&&options.front()->line.token==token&&
                   !options.front()->deadline&&!options.front()->done);
        }
        if(scenario>=9){
            assert(options.front()->done==(scenario==10));
            assert(options.front()->deadline==(scenario==9?0:1790));
            FakeUI::NativeFixture fixture;
            fixture.show({});
            FakeUI::bindHud(*live.ui,fixture);
            live.trace.now=resumedAt;
            live.ui->setPaused(false);
            live.ui->tick(options,live.trace,true);
            assert(live.ui->display.visible(token)==(scenario==9));
            std::cout<<"HUD gap 2289 ms, game +34 ms, previously painted "<<(scenario==9)
                     <<", token "<<token<<", visible "<<live.ui->display.visible(token)
                     <<", matched without lookup or resolve\n";
            observe(resumedAt+40,resumedPosition+40);
            assert(options.size()==1&&options.front()->line.token==token&&
                   options.front()->done==(scenario==10));
            live.trace.now=resumedAt+40;
            live.ui->tick(options,live.trace,true);
            assert(live.ui->display.visible(token)==(scenario==9));
        }
    }
    std::cout<<"PASS station resume, retune, same-station track change, reused resource, next cue, seek and loop\n";
}
static void checkNpcPause(Frame f,Frame other){
    const P base=P(VirtualAlloc(nullptr,0xac00000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    assert(base);
    const P pool=base+0x10000,entity=base+0x20000,flags=base+0x30000,table=base+0x40000;
    const P desc=base+0x50000,items=base+0x60000,vt=base+0x70000,store=base+0x80000;
    const P sounds=base+0x90000,voice=base+0xa0000,node=base+0xb0000,obj=base+0xc0000;
    const P manager=base+0xe0000;
    auto put=[](P p,U offset,auto v){memcpy(reinterpret_cast<void*>(p+offset),&v,sizeof v);};
    put(base,0x9dc5c30,manager);put(base,0xabb6918,pool);put(pool,0,entity);
    put(pool,8,0x200u);put(pool,0x28,flags);put(pool,0x30,1u);
    put(base,0xabbeecc,32u);put(base,0xabbeed8,table);put(base,0xabbeee8,desc);
    put(desc,0x90,items);put(desc,0x98,P(256));put(vt,0x160,base+0x504c120);
    put(base,0x758fc30,store);put(store,0,store+0x1000);put(store,8,8u);
    put(store,0x28,store+0x2000);put(store,0x30,1u);
    put(base,0xab73aa0,sounds);put(base,0xab73a88,0x200u);put(sounds,0x8ab8,voice);
    put(base,0x9af29f8,Pool{node,2,0x200});
    put(entity,0x9c,0x60000u);put(entity,0x70,spatial::Packed{{2,0,0},1,0});
    put(table,18,H(0));put(items,0x60,obj);put(obj,0,vt);
    put(obj,0x148,obj+0x200);put(obj,0x150,H(1));put(obj,0x176,B(8));
    put(obj,0x200,0xe41402cau);put(store,0x2000,1u);
    put(store,0x1000,obj+0x300);put(obj,0x378,obj+0x400);
    put(obj,0x380,H(1));put(obj,0x400,obj+0x500);
    put(obj,0x7ac,B(2));put(obj,0x6c8,obj+0x900);
    put(obj,0xac8,P(100));put(sounds,0x6208,100u);
    put(voice,0x18,obj+0x1000);put(obj,0x1000,B(4));put(voice,0x126,H(0));
    f.id.node=node;f.id.decoder=42;f.id.clip=43;
    const U bankOrd=U(f.id.bank)|(U(f.id.ord)<<16);
    put(voice,0x108,bankOrd);put(node,0x68,bankOrd);
    put(node,0x60,f.id.decoder);put(node,0x70,f.id.clip);
    put(manager,0x14d8,3u);
    put(manager,0x1540,0x40000u);put(manager,0x154c,0x1ffffu);put(manager,0x1558,0x1ffffu);
    for(U scenario=0;scenario<3;++scenario){
        put(flags,0,0x40001u);
        put(manager,0x1540,0x40000u);
        Live live;live.base=base;live.sessionGeneration=11;
        assert(live.catalog.open("build/catalog.bin"));
        auto npc=f,police=other;
        npc.id.capacity=police.id.capacity=65536;
        npc.sample=9600;npc.total=npc.sample;
        police.sample=8000;police.total=police.sample;
        std::vector<Live::Ticket*> options;
        auto observe=[&](P now){
            options.clear();
            for(auto* source:{&npc,&police}){
                source->ms=now;source->sample+=128;source->total+=128;source->head+=256;
            }
            live.observe(0,npc,false,1,{},options);
            live.observe(1,police,false,1,{},options);
        };
        const Handle ped{7,9};
        live.playback.update(ped,1,20);
        observe(1000);observe(1040);
        assert(options.size()==2);
        auto read=[](P p,auto& value){return live_pool::read(p,value);};
        spatial::Snapshot<decltype(read)> snapshot{base,read,{0,0,0}};
        snapshot.scan();
        const auto match=snapshot.match(0,f.id);
        assert(match.person==0x40000u&&match.personal!=NA);
        auto& source=live.states.at(0);
        Live::setLocation(source.ticket,capture::LocationSnapshot{1040,match.person,match.personal});
        const P oldNpc=source.ticket.line.token,oldPolice=live.states.at(1).ticket.line.token;
        level::Batch audible;
        audible.add(.1f,1,1040);
        source.volume.allow(oldNpc,1040,audible,Live::defaults[1]);
        assert(source.volume.known&&source.volume.visible);
        live.lastActiveScan=1040;
        live.suspendSources(false);
        if(scenario)put(flags,0,scenario==1?0u:0x60001u);
        if(scenario==2){
            put(manager,0x1540,0x60000u);
            spatial::Snapshot<decltype(read)> replacement{base,read,{0,0,0}};
            replacement.scan();
            assert(replacement.match(0,f.id).person==0x60000u);
        }
        live.playback.update(ped,2,60);
        const auto lookups=live.resumeLookups,resolves=live.resumeResolves;
        observe(3329);
        assert(live.states.at(1).ticket.line.token==oldPolice);
        assert(live.resumeLookups==lookups&&live.resumeResolves==resolves);
        assert(options.size()==(scenario?1:2));
        auto& resumed=live.states.at(0);
        assert(resumed.ticket.line.token==(scenario?0:oldNpc));
        assert(!resumed.ticket.observation.location()&&!resumed.volume.known&&!resumed.volume.visible);
        if(!scenario)assert(resumed.observationToken()!=oldNpc);
        std::cout<<"NPC pause case "<<scenario<<" token "<<oldNpc<<" -> "<<resumed.ticket.line.token
                 <<", stable police "<<oldPolice<<", no old location or volume\n";
    }
    assert(VirtualFree(reinterpret_cast<void*>(base),0,MEM_RELEASE));
}
static void worldReplay(Live& live,const char* file){
    std::ifstream in(file);assert(in);
    Frame f{};f.id.ord=1;
    U node{},gen{},ctrl{},station{},activity{};
    std::set<U> cues;
    U active=0,inactive=0;
    while(in>>f.ms>>node>>gen>>f.id.stream>>f.id.length>>f.id.rate>>f.channels>>f.sample>>
          ctrl>>station>>activity){
        f.id.clip=gen;live.trace.now=f.ms;
        Live::Radio r{};
        if(live_radio::receiverActive(std::bit_cast<float>(activity))){
            r={station,0,ctrl};++active;
        }else ++inactive;
        std::vector<NativeDialogue::Ticket*> opts;
        live.observe(node,f,true,ctrl,r,opts);
        for(auto t:opts){
            auto& v=t->line;
            assert(r.station&&v.station==station&&v.position==P(f.sample)*1000/(P(f.id.rate)*f.channels));
            assert(v.position>=v.start&&v.position<v.end);
            cues.insert(v.cue);
            std::cout<<f.ms<<" "<<node<<" "<<std::hex<<station<<std::dec<<" "<<v.id<<" "<<v.cue<<" "<<v.position<<" "<<v.start<<" "<<v.end<<"\n";
        }
    }
    assert(in.eof()&&active);
    std::cerr<<"active rows "<<active<<" inactive rows "<<inactive<<" unique candidates "<<cues.size()<<"\n";
}
static void checkDecoderReads(){
    P mem=P(VirtualAlloc(nullptr,0x4000,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    assert(mem);
    const P node=mem,clip=mem+0x200,dec=mem+0x300,ring=mem+0x480,banks=mem+0x500;
    const P resource=mem+0x600,header=mem+0x700,table=mem+0x800;
    constexpr P image=0x140000000;
    auto put=[](P address,auto value){std::memcpy(reinterpret_cast<void*>(address),&value,sizeof value);};
    put(node,image+0x65f4e20);put(node+0x60,dec);put(node+0x6a,H(1));put(node+0x70,clip);
    put(node+0x78,H(1));put(node+0xbc,H(48000));put(node+0xd8,10000u);put(node+0xe0,500u);
    put(node+0xac,100u);put(node+0x40,P(100));put(node+0xc0,1u);put(node+0x117,B(2));
    put(clip,10000u);put(clip+8,H(48000));put(clip+28,B(11));put(clip+29,B(1));
    put(dec,image+0x65f4730);put(dec+8,11u);put(dec+0x10c,4096u);put(dec+0x134,1u);put(dec+0x138,ring);
    put(ring,Ring{200,400,200,0});
    put(banks+8,resource);put(resource+0x30,header);put(resource+0x40,table);
    put(header,0x54414441u);put(header+8,2u);put(header+12,64u);
    put(table,10u);put(table+4,20u);
    Block<0x200> n;
    auto snapshot=[&]{
        assert(live_pool::read(node,n));
    };
    P failAt{};size_t failSize{};P mutateAt{};P replaceBank{};
    auto read=[&](P p,auto& v){
        if(p==failAt&&sizeof v==failSize)return false;
        const bool ok=live_pool::read<live_pool::Bucket::DecoderMeta>(p,v);
        if(p==mutateAt)put(banks+8,replaceBank);
        return ok;
    };
    auto independent=[&](Frame& f){return standalone(image,banks,node,1000,n,read,f);};
    auto stem=[&](Frame& f){return live_radio::stem(banks,node,1000,n,read,f);};
    auto measure=[&](auto decode,P failAddress,size_t size,Frame& f){
        failAt=failAddress;failSize=size;
        live_pool::ReadProfile reads;live_pool::ReadScope scope(&reads);
        assert(decode(f));
        const auto totals=reads.buckets[size_t(live_pool::Bucket::DecoderMeta)];
        assert(!totals.failures);
        failAt=0;
        return totals.calls;
    };
    snapshot();
    put(header+6,B(2));
    Frame soloBefore{},soloAfter{};
    const P scalarSolo=measure(independent,table,24,soloBefore);
    const P batchSolo=measure(independent,0,0,soloAfter);
    assert(scalarSolo==11&&batchSolo==9&&soloBefore.id==soloAfter.id&&
           soloBefore.head==soloAfter.head&&soloBefore.sample==soloAfter.sample);
    assert(ready(soloAfter)&&soloAfter.id.stream==20&&soloAfter.queued==200);

    put(ring,Ring{240,460,220,0});put(node+0xac,120u);put(node+0x40,P(120));snapshot();
    Frame advancing{};
    assert(standalone(image,banks,node,1040,n,read,advancing)&&
           !strcmp(classify(&soloAfter,advancing),"read"));
    put(node+0xac,121u);assert(!independent(advancing));put(node+0xac,120u);
    put(node+0x117,B(0));assert(!independent(advancing));
    put(node+0x117,B(2));
    put(node+0x60,dec+8);assert(!independent(advancing));
    put(node+0x60,dec);
    put(node+0x70,clip+8);assert(!independent(advancing));
    put(node+0x70,clip);
    put(node+0x68,H(1));assert(!independent(advancing));
    put(node+0x68,H(0));
    put(clip+28,B(0));assert(!independent(advancing));put(clip+28,B(11));
    mutateAt=table;replaceBank=resource+8;
    assert(!independent(advancing));mutateAt=0;put(banks+8,resource);
    put(header+6,B(7));assert(!independent(advancing));put(header+6,B(2));
    put(table+4,21u);assert(independent(advancing)&&advancing.id.stream==21&&advancing.id!=soloAfter.id);

    const P nextClip=mem+0x900,nextDec=mem+0xa00,nextResource=mem+0xc00;
    Block<32> nextFmt;assert(live_pool::read(clip,nextFmt));put(nextClip,nextFmt);
    Block<0x140> nextDecoder;assert(live_pool::read(dec,nextDecoder));put(nextDec,nextDecoder);
    put(nextResource+0x30,header);put(nextResource+0x40,table);
    put(node+0x70,nextClip);snapshot();assert(independent(advancing)&&advancing.id.clip==nextClip);
    put(node+0x60,nextDec);snapshot();assert(independent(advancing)&&advancing.id.decoder==nextDec);
    put(banks+8,nextResource);assert(independent(advancing)&&advancing.id.resource==nextResource);
    put(banks+0x868+8,resource);put(node+0x68,H(1));snapshot();
    assert(independent(advancing)&&advancing.id.bank==1&&advancing.id.resource==resource);
    put(banks+8,resource);put(node+0x68,H(0));put(node+0x60,dec);put(node+0x70,clip);snapshot();

    put(header+6,B(0x25));
    Frame stemBefore{},stemAfter{};
    const P scalarStem=measure(stem,node+0x68,16,stemBefore);
    const P batchStem=measure(stem,0,0,stemAfter);
    assert(scalarStem==8&&batchStem==7&&stemBefore.id==stemAfter.id&&stemBefore.sample==stemAfter.sample);
    put(header,0u);assert(!stem(advancing));put(header,0x54414441u);
    put(table+4,22u);assert(stem(advancing)&&advancing.id.stream==22);
    put(node+0x68,H(1));assert(!stem(advancing));put(node+0x68,H(0));
    put(node+0x70,clip+8);assert(!stem(advancing));put(node+0x70,clip);
    mutateAt=table+4;assert(!stem(advancing));mutateAt=0;put(banks+8,resource);

    const P boundary=mem+0x1000-0x70;
    put(boundary,n);
    assert(measure([&](Frame& f){return live_radio::stem(banks,boundary,1000,n,read,f);},
                   0,0,advancing)==scalarStem);
    VirtualFree(reinterpret_cast<void*>(mem),0,MEM_RELEASE);
    std::cout<<"PASS DecoderMeta RPM calls, independent "<<scalarSolo<<" -> "<<batchSolo
             <<", stem "<<scalarStem<<" -> "<<batchStem<<", live mutations and cross-page fallback\n";
}

static void checkProjectionFilter(){
    namespace node=game_offsets::node;
    namespace audio=game_offsets::audio;
    namespace mixer=game_offsets::mixer;
    constexpr auto meta=size_t(live_pool::Bucket::DecoderMeta);
    constexpr U length=20000,stream=20;
    constexpr H rate=48000;
    const auto dir=fs::path("build")/("catalog-projection-"+std::to_string(GetCurrentProcessId()));
    assert(fs::create_directory(dir));
    const auto path=dir/"catalog.bin", replacement=dir/"replacement.bin";
    alignas(4096) Block<0x200> nodes[4]{};
    alignas(4096) Block<0x140> decoder{};
    const P base=P(VirtualAlloc(nullptr,0xb000000,MEM_RESERVE,PAGE_READWRITE));
    assert(base);
    auto put=[](P address,auto value){memcpy(reinterpret_cast<void*>(address),&value,sizeof value);};
    auto map=[&](P offset,size_t size){
        assert(VirtualAlloc(reinterpret_cast<void*>(base+offset),size,MEM_COMMIT,PAGE_READWRITE));
    };
    constexpr U controls=mixer::control_region+mixer::controls+mixer::control_state;
    Block<controls+4> mixerData{};
    mixerData.bytes[controls+mixer::control_active]=1;
    map(audio::node_pool,sizeof(Pool));
    map(audio::active_nodes,audio::node_kinds_delta+2048);
    map(audio::bank_table,sizeof(P));
    map(mixer::global,sizeof(P));
    put(base+audio::node_pool,Pool{P(nodes),4,sizeof nodes[0]});
    put(base+mixer::global,P(&mixerData));
    put(P(&decoder)+game_offsets::decoder::vptr,base+game_offsets::decoder::opus_vtable);
    put(P(&decoder)+game_offsets::decoder::codec,11u);
    put(P(&decoder)+game_offsets::decoder::opus_count,1u);
    put(P(&decoder)+game_offsets::decoder::opus_capacity,4096u);
    Ring ring{0,1024,1024,0};
    put(P(&decoder)+game_offsets::decoder::opus_cursor,P(&ring));

    alignas(4096) Block<32> clips[4]{};
    Block<80> resources[4]{};
    Block<16> headers[4]{};
    alignas(4096) U words[6]{10,stream};
    Block<game_offsets::bank::stride*4> banks{};
    put(base+audio::bank_table,P(&banks));
    for(U i=0;i<4;++i){
        const bool stem=i==1||i==2;
        const H channels=i==1?2:1;
        const U samples=i==0?length+1:length;
        const P n=P(&nodes[i]),clip=P(&clips[i]),resource=P(&resources[i]),header=P(&headers[i]);
        put(n+node::vptr,base+node::source_vtable);
        put(n+node::control,H(stem?0:0xffff));
        put(n+node::channel,B(255));
        put(n+node::decoder,P(&decoder));
        put(n+node::clip,clip);
        put(n+node::bank,H(i));put(n+node::ordinal,H(1));
        put(n+node::channels,channels);put(n+node::rate,rate);
        put(n+node::enabled,1u);put(n+node::decoder_flags,B(2));
        put(n+node::length,samples);put(n+node::data_bytes,500u);
        put(clip,samples);put(clip+8,rate);put(clip+28,B(11));put(clip+29,B(channels));
        put(P(&banks)+i*game_offsets::bank::stride+game_offsets::bank::resource,resource);
        put(resource+0x30,header);put(resource+0x40,P(words));
        put(header,0x54414441u);put(header+6,B(stem?37:2));put(header+8,2u);put(header+12,64u);
    }
    cue::Key standaloneKey{.ordinal=1,.stream=stream,.samples=length,.rate=rate,.extent=500,.layout=2};
    memcpy(standaloneKey.dir,&headers[3],16);
    memcpy(standaloneKey.dir+16,words,24);
    const cue::Key stemKey{.ordinal=1,.stream=stream,.samples=length,.rate=rate,.extent=2,.layout=37};
    const cue::Key unknownKey{.layout=255};
    auto writeCatalog=[](const fs::path& dest,std::vector<cue::Entry> entries){
        std::sort(entries.begin(),entries.end(),[](const auto& a,const auto& b){
            return memcmp(&a.key,&b.key,sizeof(cue::Key))<0;
        });
        std::ofstream out(dest,std::ios::binary);
        auto write=[&](const auto& value){out.write(reinterpret_cast<const char*>(&value),sizeof value);};
        out.write("LC080v1",8);write(U(entries.size()));write(2u);
        for(const auto& entry:entries)write(entry);
        write(cue::Cue{0,500,0,8});write(cue::Cue{0,500,8,8});
        out.write("solo\0\0S!" "stem\0\0L!",16);
        assert(out);
    };
    writeCatalog(path,{{standaloneKey,0,1,1,0},{standaloneKey,0,1,1,0},{stemKey,1,1,1,0},
                       {unknownKey,0,1,1,0}});
    writeCatalog(replacement,{{unknownKey,0,1,1,0}});
    {
        cue::Catalog catalog;
        std::stop_source stopped;
        stopped.request_stop();
        assert(catalog.open(path,stopped.get_token())&&catalog.lookup(stemKey));
        assert(!catalog.projectionReady()&&catalog.mayMatchProjection(2,1,length+1,rate,500));
        catalog.close();
        assert(!catalog.loaded()&&!catalog.projectionReady());
        assert(catalog.open(replacement)&&!catalog.projectionReady()&&catalog.lookup(unknownKey));
        catalog.close();
        assert(catalog.open(path)&&cue::CatalogTestAccess::verifyProjections(catalog)==3);
        assert(catalog.mayMatchProjection(255,1,length,rate,500));
        assert(catalog.mayMatchProjection(99,1,length,rate,500));
        assert(!catalog.mayMatchProjection(2,1,length+1,rate,500));
        assert(!catalog.mayMatchProjection(37,1,length,rate,1));
        catalog.close();
        writeCatalog(replacement,{});
        assert(!catalog.open(replacement)&&!catalog.projectionReady());
        assert(catalog.mayMatchProjection(2,1,length+1,rate,500));
    }
    cue::Catalog real;
    assert(real.open("build/catalog.bin"));
    std::cout<<"PASS catalog projection, 0 misses across "<<cue::CatalogTestAccess::verifyProjections(real)
             <<" real catalog entries and 3 fixture entries\n";

    struct Tap : cue::EventTap {
        using Event=std::tuple<std::string,P,U,P,std::string,std::string>;
        std::vector<Event> events;
        void push(const char* event,const cue::Choice& line,U handle,P value,P)override{
            events.emplace_back(event,line.token,handle,value,line.id,line.text);
        }
    };
    struct Replay {
        Tap tap;
        std::vector<std::vector<cue::Choice>> choices;
        P total{},miss{},filtered{};
        U reads{};
    };
    auto scan=[&](Live& live,U j,U step,std::vector<Live::Ticket*>& options){
        const U sample=480+step*480;
        ring.read=step*960;
        put(base+audio::active_nodes,B(1<<j));
        put(P(&nodes[j])+node::sample,sample);
        put(P(&nodes[j])+node::total_samples,P(sample));
        live.trace.now=1000+step*20+j;
        live_pool::ReadProfile stats;
        live_pool::ReadScope scope(&stats);
        options.clear();
        assert(live.scan(options)&&!live.failures);
        return stats;
    };
    auto run=[&](bool enabled){
        Replay result;
        Live live;
        live.base=base;live.projectionFilterEnabled=enabled;live.trace.tap=&result.tap;
        assert(live.catalog.open(path));
        std::vector<Live::Ticket*> options;
        for(U step=0;step<4;++step){
            const U samples=step<2?length+1:length;
            put(P(&nodes[0])+node::length,samples);put(P(&clips[0]),samples);
            for(U j=0;j<4;++j){
                const auto readsBefore=live.reads;
                const auto stats=scan(live,j,step,options);
                assert(stats.nodes.headers==1&&!stats.buckets[meta].failures);
                const bool miss=j==0&&step<2;
                assert(stats.nodes.filtered==P(enabled&&miss));
                assert(live.reads-readsBefore==U(!(enabled&&miss)));
                if(miss){
                    result.miss+=stats.buckets[meta].calls;
                    assert(options.empty()&&(live.states.find(j)==live.states.end())==enabled);
                }
                if(j==2){
                    assert(stats.decoder[live_pool::ReadProfile::Stem].calls==1);
                    assert(!stats.decoder[live_pool::ReadProfile::Standalone].calls);
                    assert(!live.states.at(j).match&&options.empty());
                }
                result.total+=stats.buckets[meta].calls;
                result.filtered+=stats.nodes.filtered;
                auto& lines=result.choices.emplace_back();
                for(auto* option:options)lines.push_back(option->line);
            }
        }
        assert(result.choices[5].size()==1&&result.choices[5].front().id=="stem");
        assert(result.choices[7].size()==1&&result.choices[7].front().id=="solo");
        assert(result.choices[12].size()==1&&result.choices[12].front().id=="solo");
        result.reads=live.reads;
        return result;
    };
    const auto off=run(false),on=run(true);
    assert(off.tap.events==on.tap.events&&off.choices.size()==on.choices.size());
    for(size_t i=0;i<off.choices.size();++i){
        assert(off.choices[i].size()==on.choices[i].size());
        for(size_t j=0;j<off.choices[i].size();++j)
            assert(policeChoice(off.choices[i][j])==policeChoice(on.choices[i][j]));
    }
    assert(!off.filtered&&on.filtered==2&&off.miss>0&&!on.miss);
    assert(off.total-on.total==off.miss&&off.reads-on.reads==on.filtered);
    std::cout<<"PASS projection replay "<<on.tap.events.size()<<" equal events, DecoderMeta RPM "
             <<off.total<<" -> "<<on.total<<", misses "<<off.miss<<" -> "<<on.miss
             <<", filtered "<<off.filtered<<" -> "<<on.filtered<<", reads "<<off.reads<<" -> "<<on.reads<<"\n";

    put(P(&nodes[0])+node::length,length+1);put(P(&clips[0]),length+1);
    for(U mode=0;mode<4;++mode){
        Live live;
        live.base=base;
        assert(live.catalog.open(path));
        auto& prior=live.states[0];
        prior.resumePending=mode==1;prior.silentRun=mode==2;prior.overheadDetached=mode==3;
        if(mode==3)put(P(&clips[0])+28,B(0)); // Trigger the original retry fallback.
        std::vector<Live::Ticket*> options;
        const auto stats=scan(live,0,0,options);
        assert(!stats.nodes.filtered&&stats.buckets[meta].calls>0);
        assert(stats.decoder[live_pool::ReadProfile::RetryFallback].calls==U(mode==3));
        assert(live.reads==U(mode!=3)&&options.empty());
    }
    assert(VirtualFree(reinterpret_cast<void*>(base),0,MEM_RELEASE));
    assert(fs::remove(path)&&fs::remove(replacement)&&fs::remove(dir));
    std::cout<<"PASS projection preserves existing Source, resumePending, silentRun and retry\n";
}

static void checkTailSetting(){
    cue::Trace trace;
    trace.now=1000;
    auto admit=[&](uint32_t threshold){
        NativeDialogue::Ticket ticket{.line={.token=1,.kind=2,.position=850,.end=1000}};
        const auto no=[] {return false;};
        return dialogue::eligible(ticket,false,true,false,false,false,false,{}, {},
                                  dialogue::Events(trace),no,no,no,no,[](uint64_t){return false;},nullptr,threshold);
    };
    assert(!admit(200));
    assert(admit(100)==1150);
    assert(admit(0)==1150);
}

static void lyricCatalogWindow(){
    const auto path=fs::temp_directory_path()/(L"lc-window-"+std::to_wstring(GetCurrentProcessId())+L".bin");
    {
        std::ofstream file(path,std::ios::binary);
        const auto write=[&](const auto& item){file.write(reinterpret_cast<const char*>(&item),sizeof item);};
        constexpr cue::U entries=1,count=12,rowSize=5;
        file.write("LC080v1",8);
        write(entries);write(count);
        write(cue::Entry{.count=count,.kind=3,.track=42});
        for(cue::U i=0;i<count;++i)write(cue::Cue{i*100,(i+1)*100,i*rowSize,rowSize});
        for(cue::U i=0;i<count;++i){
            // Two neighboring lyric IDs sharing a catalog entry must not mix.
            const char row[]{i==10?'x':'s',0,0,'L',char('a'+i)};
            file.write(row,sizeof row);
        }
        assert(file);
    }
    {
        cue::Catalog catalog;
        assert(catalog.open(path));
        const auto* entry=catalog.lookup({});
        assert(entry);
        cue::Choice line;
        assert(catalog.resolve(*entry,575,line,false,true,1100,true,25,true));
        assert(line.position==600&&line.cue==6&&line.rollingUntil==700&&line.next=="Lh");
        const auto window=line.lyricWindow;
        assert(window&&window->current==4&&window->lines.size()==8);
        assert(window->lines.front().cue==2&&window->lines.back().cue==9);
        assert(window->lines[window->current].chinese=="Lg"&&window->lines[window->current].start==600);
        assert(catalog.resolve(*entry,600,line,false,true,1100,true,25,true)&&line.lyricWindow==window);
        assert(catalog.resolve(*entry,675,line,false,true,1100,true,25,true)&&line.lyricWindow!=window);
        assert(catalog.resolve(*entry,25,line,false,false,0,false,0,true)&&line.lyricWindow->current==0&&
               line.lyricWindow->lines.size()==5);
    }
    assert(fs::remove(path));
    std::cout<<"PASS bounded lyric catalog context, offset boundary, track separation and reuse\n";
}

int main(int argc,char** argv){
    lyricClockAndStaff();
    checkTailSetting();
    _set_error_mode(_OUT_TO_STDERR);
    if(argc==1||(argc==2&&std::string_view(argv[1])=="projection-filter")){
        checkProjectionFilter();
        if(argc==2)return 0;
    }
    if(argc==1||(argc==2&&std::string_view(argv[1])=="catalog-mapping")){
        catalogMapping();
        lyricCatalogWindow();
        if(argc==2)return 0;
    }
    if(argc==1||(argc==2&&std::string_view(argv[1])=="m4a-repair")){
        FakeUI::outputBounds();
        FakeUI::dialogueBounds();
        FakeUI::nativeStoryEviction(false);
        FakeUI::nativeStoryEviction(true);
        FakeUI::retiringCapacity();
        FakeUI::broadcastPreviewCancellation();
        FakeUI::nativeBilingualSubtitles();
        FakeUI::nativeBilingualNotifications();
        FakeUI::unreadableNativeSnapshot();
        if(argc==2)return 0;
    }
    if(argc==1||(argc==2&&std::string_view(argv[1])=="m4a")){
        FakeUI::nativeStoryReads();
        FakeUI::nativePreviewIdentity();
        FakeUI::nativeBroadcastYield(2);
        FakeUI::nativeBroadcastYield(3);
        FakeUI::nativeLaneTransitions();
        if(argc==2)return 0;
    }
    if(argc==2&&std::string_view(argv[1])=="native-retry"){
        FakeUI::nativeRetry();
        return 0;
    }
    if(argc==1)FakeUI::nativeRetry();
    if(argc==2&&std::string_view(argv[1])=="trace-writer"){
        traceWriter();
        return 0;
    }
    if(argc==1)traceWriter();
    if((argc==3 && std::string_view(argv[1])=="setup") || (argc==4 && std::string_view(argv[1])=="run")){
        struct Target {bool available=true,supported=false;} target;
        vise_host_api_v1 api{};
        api.ctx=&target;
        api.target_image=[](void* p,vise_target_image_info_v1* t)->vise_status_t{
            auto& target=*static_cast<Target*>(p);
            if(!target.available)return VISE_ERR_UNAVAILABLE;
            t->base_address=0x140000000;t->image_size=184995840;t->coff_timestamp=0x6af783d4;
            t->build=subtitles_test::view(target.supported?"1.0.2.1":"1.0.2.2");
            return VISE_OK;
        };
        api.invoke_native=[](void*,uint64_t,vise_native_ctx_v1*){return VISE_ERR_UNAVAILABLE;};
        subtitles_test::setHost(&api);
        api.log=[](void*,vise_log_level_t,vise_str_view_t){};
        subtitles_test::Harness r;r.configure(fs::absolute(argv[argc-1]));
        assert(!r.testMode);
        auto path=r.root/L"plugins/LeonidaCue/Display.ini";
        auto& display=r.display();
        display.anchors[0].x=123;
        display.ensureConfigured(path);
        assert(display.anchors[0].x==123); // keep draft; no second font load
        CaptionDisplay replacement;
        replacement.anchors[0].x=123;
        replacement.ensureConfigured(path);
        assert(replacement.anchors[0].x!=123);
        // Shutdown during the first read must cancel and join before the
        // catalog dies, including when a second session starts immediately.
        {
            cue::Catalog interrupted;
            CatalogSetup early;
            early.start(r.root,interrupted);
        }
        assert(!r.ready());
        r.startCatalog();
        assert(r.status==1);
        r.startCatalog(); // no second worker
        auto note=[&](){return r.panelNote();};
        r.tick();
        assert(note().find(L"1.0.2.1")!=std::wstring::npos);
        auto start=GetTickCount64();
        do {
            r.tick();
            if(r.status!=1)break;
            Sleep(10);
        }while(GetTickCount64()-start<180000);
        assert(r.status!=1&&!r.initialized);
        bool ready=r.status==0;
        assert(ready==r.ready());
        assert(ready==r.loaded());
        target.available=false;r.tick();
        assert(note().find(L"等待")!=std::wstring::npos&&!r.initialized);
        target.available=target.supported=true;r.tick();
        assert(r.initialized==ready);
        if(!ready)assert(note()==catalogMessage(r.status));
        else assert(note().find(L"1.0.2.1")==std::wstring::npos);
        if(ready){
            assert(note().find(L"跳过轻声过滤")!=std::wstring::npos);
            r.npcLevel=-20;
            target.available=false;r.tick();
            assert(r.npcLevel==-121&&note().find(L"等待")!=std::wstring::npos);
            target.available=true;r.tick();
            assert(r.loaded()&&r.targetState=="ready");
        }
        target.supported=false;r.tick();
        assert(note().find(L"1.0.2.1")!=std::wstring::npos);
        subtitles_test::setHost(nullptr);
        assert(!r.hasSession()&&!r.hasRecorder()&&!r.hasTraceFile());
        std::cout<<"setup status "<<r.status<<" ready "<<ready<<std::endl;
        return int(r.status);
    }

    if(argc==1)FakeUI::nativeImageBinding();
    Live live;assert(live.catalog.open("build/catalog.bin"));
    if(argc>2&&std::string_view(argv[1])=="world"){worldReplay(live,argv[2]);return 0;}
    if(argc>2&&std::string_view(argv[1])=="radio"){radioReplay(live,argv[2]);return 0;}
    if(argc>1){replay(live,argc>2?argv[2]:"build/replay.txt");return 0;}
    checkDecoderReads();checkNodeReads();checkStations();checkStationBatches();checkStationStats();checkReadAndTickProfile();checkSampleRing();checkLiveHost();
    outputReturn(live,true);outputReturn(live,false);
    auto npc=frame("41444154010002ff6c06000060810100506107e07e76f9ffd04603800e0000366081010000140055",957,318735329,493671,48000,86016);
    auto police=frame("41444154010002ffa8070000b01301004b6f0080cf10fd9fb023012003000036b013010000010055",307,83184639,29641,32000,2048);
    FakeUI::liveNativeBilingual(police);
    checkPoliceMix(police);
    checkPlaybackResume(police);
    checkPauseCallbacks();
    checkResumeStation();
    checkNpcPause(npc,police);
    FakeUI::resumedNotification();
    auto radio=frame("41444154010002ff2a010000f8290000e0ce2680acc6fa9ff8f901e013000036f8290000001d0055",104,187868480,219133,48000,40960);
    std::vector<NativeDialogue::Ticket*> opts;
    checkRejectedSpeech(live,npc);
    live.sessionGeneration=7;
    for(auto f:{npc,police,radio}){
        Live::Radio r{101,201,18};opts.clear();
        auto e=live.catalog.lookup(live_radio::key(f,false));assert(e);
        auto key=live_radio::key(f,false);key.extent++;assert(!live.catalog.lookup(key));
        f.sample=f.id.rate/5;f.total=f.sample;
        live.observe(5,f,false,18,r,opts);assert(opts.empty());
        f.ms+=40;f.sample+=1000;f.total+=1000;
        live.observe(5,f,false,18,r,opts);assert(opts.empty());
        f.ms+=40;f.sample+=1000;f.total+=1000;f.head=2000;
        live.observe(5,f,false,18,r,opts);assert(opts.size()==1);
        auto& line=opts.front()->line;
        assert(opts.front()->observation.observedMs()==f.ms);
        std::cout<<line.id<<" "<<line.text<<std::endl;
        assert(line.kind==(f.id.ord==957?1:f.id.ord==307?0:2));
        if(line.kind==1){
            cue::Choice boundary;
            assert(live.catalog.resolve(*e,line.start,boundary)&&boundary.cue==line.cue);
            assert(live.catalog.resolve(*e,line.end-1,boundary)&&boundary.cue==line.cue);
            assert(!live.catalog.resolve(*e,line.end,boundary)||boundary.cue!=line.cue);
            FakeUI::check(live,opts);
            auto token=line.token;
            f.id.decoder=123;
            opts.clear();f.ms+=55;f.sample+=2400;f.total+=2400;f.head+=4800;
            live.observe(5,f,false,18,r,opts);
            assert(live.states[5].ticket.line.token==token);
            opts.clear();f.ms+=45;f.sample+=2160;f.total+=2160;f.head+=4320;
            live.observe(5,f,false,18,r,opts);
            assert(opts.size()==1&&opts[0]->line.token==token);
            f.id.clip=12345;f.ms+=40;opts.clear();live.observe(5,f,false,18,r,opts);
            assert(!live.states[5].ticket.line.token&&opts.empty());
            assert(!live.states[5].ticket.observation.token());
        }
        cue::Choice ignored;
        if(e->kind==0){
            assert(CaptionDisplay::readable(line).starts_with("调度中心:"));
            assert(!live.catalog.resolve(*e,line.end,ignored));
        }
    }
    Frame f{};f.id.ord=1;f.id.stream=49522517;f.id.length=28911370;f.id.rate=48000;f.channels=2;
    f.ms=4995;f.sample=12687480;
    Live::Radio r{4086899508u,476030366,13,46000,301160};
    auto run=[&](U ctrl){
        opts.clear();live.observe(242,f,true,ctrl,r,opts);
        f.ms+=40;f.sample+=1920;if(r.ms!=NA)r.ms+=40;
    };
    run(12);run(12);assert(opts.empty());run(13);run(13);assert(opts.size()==1);
    assert(opts.front()->line.text.starts_with("♪ ")&&opts.front()->line.id=="1c5fa59e");
    auto songToken=opts.front()->line.token;
    {
        const auto saved=live.states.at(242);
        auto& s=live.states.at(242);
        live.ui=std::make_unique<NativeDialogue>(nullptr);
        live.ui->display.anchors[3].custom=true;
        for(U gap:{127u,145u,211u,279u,294u,359u}){
            s=saved;live.leaders[1]=242;
            auto& t=s.ticket;
            t.deadline=s.last+t.line.end-t.line.position;
            assert(t.deadline>s.last+gap);
            live.ui->display.publish({{songToken,t.deadline,3,t.line.text}},s.last);
            s.lineToken=s.admitted=songToken;s.volume.visible=true;
            s.gateAt=live.previousScan=s.last;
            auto next=s.prev;next.ms+=gap;next.sample+=gap*96;
            auto clock=s.clock;clock.ms+=gap;
            live.trace.now=next.ms;
            assert(s.continuousCue(next,clock,13,s.match));
            auto other=clock;++other.station;assert(!s.continuousCue(next,other,13,s.match));
            other=clock;++other.track;assert(!s.continuousCue(next,other,13,s.match));
            other=clock;other.ms+=1000;assert(!s.continuousCue(next,other,13,s.match));
            t.quiet=true;assert(!s.continuousCue(next,clock,13,s.match));t.quiet=false;
            assert(live.ui->confirmed(songToken));
            opts.clear();live.observe(242,next,true,13,clock,opts);
            assert(opts.size()==1&&opts.front()->line.token==songToken&&s.bridgeAt==next.ms);
            level::running=true;
            live.applyLevels(opts);
            assert(!t.quiet&&t.deadline==saved.last+saved.ticket.line.end-saved.ticket.line.position);
            live.trace.now+=50;
            live.applyLevels(opts);assert(t.quiet); // never bridge two consecutive misses
            level::running=false;
        }
        s=saved;live.ui.reset();live.leaders[1]=NA;
        std::cout<<"PASS same broadcast cue across delayed callbacks, no repeat on missing data\n";
    }
    f.id.decoder=123456;run(13);
    assert(opts.size()==1&&opts.front()->line.token==songToken);
    ++r.track;run(13);assert(opts.empty());
    f.id.stream=0x110a98de;f.id.length=58002944;f.sample=23624640;
    r={3419052712u,0xabe3d7fd,29,246218,604197};
    run(29);run(29);assert(opts.size()==1&&opts.front()->line.position==246258);
    run(29);assert(opts.size()==1);
    f.id.stream=0x105a2f88;f.id.length=31953966;f.sample=480000;f.ms+=100;
    r={0x48548c26,0xe7eeafb7,153,5100,332853};
    run(153);run(153);assert(opts.size()==1&&opts.front()->line.position==5140);
    ++r.track;run(153);assert(opts.empty());--r.track;
    run(153);assert(opts.empty());r.station=44;
    run(153);assert(opts.empty());
    assert(!live_radio::receiverActive(0)&&!live_radio::receiverActive(-1)&&live_radio::receiverActive(.05f));
    r={0x48548c26,0,153};run(153);
    f.sample-=1920; // No track and no sample advance since the clock switch.
    run(153);assert(opts.empty());
    run(153);
    assert(opts.size()==1&&opts[0]->line.position==(f.sample-1920)/96);
    r.station=0;run(153);assert(opts.empty());
    std::cout<<"PASS real keys, consumption, background exclusion, lyrics, native priority and visibility\n";
}
