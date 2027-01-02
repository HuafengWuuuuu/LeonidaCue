#pragma once
#include <windows.h>
#include <filesystem>
#include <string>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <optional>
#include <vector>
#include <array>
#include <atomic>
#include <cerrno>
#include <memory>
#include <stop_token>
#include <thread>
namespace cue {
using U=uint32_t;
using P=uint64_t;
struct Key {
    unsigned char dir[40]{};
    U ordinal{},stream{},samples{},rate{},extent{},layout{};
    bool operator==(const Key&) const=default;
};
struct Entry {Key key; U first,count,kind,track;};
struct Cue {U start,end,offset,size;};
static_assert(sizeof(Entry)==80&&sizeof(Cue)==16);
inline constexpr size_t lyricContextRadius=4;
struct LyricWord {
    std::wstring text;
    U start{},end{};
    bool operator==(const LyricWord&) const = default;
};
struct LyricCue {
    U cue{},start{},end{};
    std::string chinese,original;
    std::vector<LyricWord> chineseWords,originalWords;
};
struct LyricWindow {
    std::vector<LyricCue> lines;
    size_t current{};
    U entryFirst{},trackEnd{};
    bool bilingual{};
};
struct Choice {
    P token{};
    U kind{},cue{},position{},start{},end{},station{},track{};
    std::string id,text,plain;
    std::string original,next,nextOriginal;
    U rollingUntil{}; // Keep the original sung interval intact, including in diagnostics.
    P observedMs{};
    int lyricOffsetMs{};
    bool playing{};
    std::shared_ptr<const LyricWindow> lyricWindow;
    U displayEnd()const{return rollingUntil?rollingUntil:end;}
};
inline constexpr U shiftedLyricPosition(U position,int offset){
    return U(std::clamp<int64_t>(int64_t(position)+std::clamp(offset,-2000,2000),0,UINT32_MAX));
}
struct EventTap {
    virtual void push(const char*,const Choice&,U,P,P sampleMs=0)=0;
};
struct Trace {
    EventTap* tap{};
    std::atomic<FILE*> f{};
    std::filesystem::path outputPath;
    P start{},now{},written{};
    ~Trace(){close();}
    void open(std::filesystem::path root,P t,bool syncWrite=false){
        close();
        now=start=t;
        written=closedDrops=0;
        SYSTEMTIME s;GetLocalTime(&s);
        wchar_t name[128];
        swprintf_s(name,L"LC-%04u%02u%02u-%02u%02u%02u-%lu",s.wYear,s.wMonth,s.wDay,s.wHour,s.wMinute,s.wSecond,GetCurrentProcessId());
        std::error_code ec;
        std::filesystem::create_directories(root,ec);
        if(ec)return;
        FILE* file{};
        auto path=root/(std::wstring(name)+L".tsv");
        wchar_t syncSetting[2]{};
        if(syncWrite||(GetEnvironmentVariableW(L"LC_DIAG_SYNC",syncSetting,2)==1&&syncSetting[0]==L'1')){
            if(!_wfopen_s(&file,path.c_str(),L"wb")){
                outputPath=std::move(path);
                f=file;
                fprintf(file,"%s",header);
            }
            return;
        }
        // A second session can start in the same second of the same process.
        auto error=_wfopen_s(&file,path.c_str(),L"wbx");
        for(unsigned suffix=1;error==EEXIST;++suffix){
            path=root/(std::wstring(name)+L"-"+std::to_wstring(suffix)+L".tsv");
            error=_wfopen_s(&file,path.c_str(),L"wbx");
        }
        if(error)return;
        outputPath=std::move(path);
        f=file;
        try{
            async=std::unique_ptr<Async>(new Async);
            async->worker=std::thread([this,file]{writeAsync(file,*async);});
        }catch(...){close();}
    }
    void close(){
        if(async){
            async->stopping.store(true,std::memory_order_release);
            async->wakeWriter();
            if(async->worker.joinable())async->worker.join();
            closedDrops=async->drops.load(std::memory_order_relaxed);
            async.reset();
        }
        if(auto file=f.exchange(nullptr))fclose(file);
        outputPath.clear();
    }
    P dropped()const{return async?async->drops.load(std::memory_order_relaxed):closedDrops;}
    void event(const char* what){
        if(tap||f.load(std::memory_order_relaxed))event(what,{});
    }
    void event(const char* what,const Choice& c,U handle=0,P value=0){
        if(tap)tap->push(what,c,handle,value);
        auto file=f.load(std::memory_order_relaxed);
        if(!file)return;
        if(async){
            async->enqueue(now-start,what,c,handle,value);
            return;
        }
        if(written>=fileLimit)return;
        int n=fprintf(file,rowFormat,now-start,what,c.token,c.kind,c.id.c_str(),c.cue,c.position,c.start,c.end,c.station,c.track,handle,value);
        if(n<0||fflush(file)){fclose(file);f=nullptr;}
        else written+=n;
    }
private:
    friend struct TraceTestAccess;
    static constexpr P fileLimit=16*1024*1024;
    static constexpr char header[]="ms\tevent\ttoken\tkind\tasset\tcue\tpos\tstart\tend\tstation\ttrack\thandle\tvalue\n";
    static constexpr char rowFormat[]="%llu\t%s\t%llu\t%u\t%s\t%u\t%u\t%u\t%u\t%08x\t%08x\t%u\t%llu\n";
    struct Async {
        // Tick and receipt are serialized on VISE's script thread. The writer
        // owns file I/O, and close runs once the producer has left.
        static constexpr size_t capacity=512;
        static constexpr size_t markerBytes=128;
        struct Row {
            size_t size;
            char bytes[4352]; // Catalog cue payloads are at most 4096 bytes.
        };
        std::array<Row,capacity> rows;
        std::atomic<P> head{},tail{},wake{},drops{},dropTime{};
        // Reserve space before publishing a row. An accepted row can always
        // be drained within the file cap, including when summaries interleave.
        std::atomic<P> reserved{sizeof(header)-1};
        std::atomic_bool stopping{};
        std::thread worker;

        void wakeWriter(){
            wake.fetch_add(1,std::memory_order_release);
            wake.notify_one();
        }
        bool reserve(size_t bytes,size_t keep){
            auto used=reserved.load(std::memory_order_relaxed);
            do{
                if(used+bytes+keep>fileLimit)return false;
            }while(!reserved.compare_exchange_strong(used,used+bytes,std::memory_order_relaxed));
            return true;
        }
        void drop(P elapsed){
            dropTime.store(elapsed,std::memory_order_relaxed);
            drops.fetch_add(1,std::memory_order_release);
            wakeWriter();
        }
        void enqueue(P elapsed,const char* what,const Choice& c,U handle,P value){
            if(reserved.load(std::memory_order_relaxed)+markerBytes>=fileLimit)return;
            auto next=tail.load(std::memory_order_relaxed);
            if(next-head.load(std::memory_order_acquire)==capacity){drop(elapsed);return;}
            auto& row=rows[next%capacity];
            int n=snprintf(row.bytes,sizeof row.bytes,rowFormat,elapsed,what,c.token,c.kind,c.id.c_str(),
                           c.cue,c.position,c.start,c.end,c.station,c.track,handle,value);
            if(n<0||size_t(n)>=sizeof row.bytes){drop(elapsed);return;}
            if(!reserve(size_t(n),markerBytes))return;
            row.size=size_t(n);
            tail.store(next+1,std::memory_order_release);
            wakeWriter();
        }
        bool drain(FILE* file){
            if(fputs(header,file)==EOF||fflush(file))return false;
            P next=0,reported=0;
            for(;;){
                const auto signal=wake.load(std::memory_order_acquire);
                const bool done=stopping.load(std::memory_order_acquire);
                const auto end=tail.load(std::memory_order_acquire);
                bool dirty=next!=end;
                for(;next!=end;++next){
                    const auto& row=rows[next%capacity];
                    if(fwrite(row.bytes,1,row.size,file)!=row.size)return false;
                    head.store(next+1,std::memory_order_release);
                }
                const auto total=drops.load(std::memory_order_acquire);
                if(total!=reported){
                    char marker[markerBytes];
                    int n=snprintf(marker,sizeof marker,rowFormat,dropTime.load(std::memory_order_relaxed),
                                   "trace_dropped",P(0),0u,"",0u,0u,0u,0u,0u,0u,0u,total-reported);
                    if(n>0&&size_t(n)<sizeof marker&&reserve(size_t(n),done?0:markerBytes)){
                        if(fwrite(marker,1,size_t(n),file)!=size_t(n))return false;
                        reported=total;
                        dirty=true;
                    }
                }
                if(dirty&&fflush(file))return false;
                if(done)return true;
                wake.wait(signal,std::memory_order_acquire);
            }
        }
    };
    std::unique_ptr<Async> async;
    P closedDrops{};
    void writeAsync(FILE* file,Async& state){
        if(!state.drain(file)){
            f.store(nullptr,std::memory_order_relaxed);
            fclose(file);
        }
    }
};
class Catalog {
    using MapView3 = PVOID (WINAPI*)(HANDLE,HANDLE,PVOID,ULONG64,SIZE_T,ULONG,ULONG,
                                    MEM_EXTENDED_PARAMETER*,ULONG);
    static MapView3 resolveMapView3(){
        for(const auto name:{L"kernelbase.dll",L"kernel32.dll"}){
            if(auto module=GetModuleHandleW(name))
                if(auto address=GetProcAddress(module,"MapViewOfFile3"))
                    return reinterpret_cast<MapView3>(address);
        }
        return nullptr;
    }
#ifdef LC_TEST
    friend struct CatalogTestAccess;
    static inline MapView3 (*mapView3Resolver)()=resolveMapView3;
#endif
    static const unsigned char* mapCatalogView(HANDLE mapping){
        if constexpr(sizeof(void*)==8){
#ifdef LC_TEST
            auto mapView3=mapView3Resolver();
#else
            auto mapView3=resolveMapView3();
#endif
            if(mapView3){
                SYSTEM_INFO info{};
                GetSystemInfo(&info);
                const P granularity=info.dwAllocationGranularity;
                const auto maximum=reinterpret_cast<uintptr_t>(info.lpMaximumApplicationAddress);
                // Leave low virtual addresses available for the launcher and Streamline.
                for(const P minimum:{0x0000001000000000ull,0x0000000100000000ull}){
                    const P lowest=(minimum+granularity-1)/granularity*granularity;
                    if(lowest>maximum)continue;
                    MEM_ADDRESS_REQUIREMENTS req{reinterpret_cast<PVOID>(lowest),nullptr,0};
                    MEM_EXTENDED_PARAMETER parameter{};
                    parameter.Type=MemExtendedParameterAddressRequirements;
                    parameter.Pointer=&req;
                    if(auto base=mapView3(mapping,GetCurrentProcess(),nullptr,0,0,0,
                                          PAGE_READONLY,&parameter,1))
                        return static_cast<const unsigned char*>(base);
                }
            }
        }
        return static_cast<const unsigned char*>(MapViewOfFile(mapping,FILE_MAP_READ,0,0,0));
    }
    const unsigned char* view{};
    const Entry* entries{};
    const Cue* cues{};
    const char* pool{};
    P bytes{};
    U n{},rows{};
    const unsigned char* offsets{};
    const char* originals{};
    std::vector<P> projection;

    static bool projected(U layout)noexcept{return layout==2||layout==37;}
    static P mixProjection(P value)noexcept{
        value=(value^(value>>30))*0xbf58476d1ce4e5b9ull;
        value=(value^(value>>27))*0x94d049bb133111ebull;
        return value^(value>>31);
    }
    static P fingerprint(U layout,U ordinal,U samples,U rate,U extent)noexcept{
        const P format=(P(ordinal)<<32)|rate;
        const P dimensions=(P(samples)<<32)|extent;
        const P hash=mixProjection(dimensions+mixProjection(format+layout*0x9e3779b97f4a7c15ull));
        return hash?hash:1;
    }
    static size_t projectionSlot(const std::vector<P>& table,P hash)noexcept{
        const size_t mask=table.size()-1;
        size_t slot=size_t(hash)&mask;
        while(table[slot]&&table[slot]!=hash)slot=(slot+1)&mask;
        return slot;
    }
    void buildProjection(std::stop_token stop)noexcept{
        // Publish only after every supported row has been inserted. Equal
        // fingerprints share a slot and always reach the full-key lookup.
        P count=0;
        for(U i=0;i<n;++i){
            if(stop.stop_requested())return;
            count+=projected(entries[i].key.layout);
        }
        if(!count)return;
        P capacity=2;
        while(count*100>capacity*65)capacity*=2;
        try{
            std::vector<P> table;
            if(capacity>table.max_size())return;
            table.resize(size_t(capacity));
            for(U i=0;i<n;++i){
                if(stop.stop_requested())return;
                const auto& key=entries[i].key;
                if(!projected(key.layout))continue;
                const auto hash=fingerprint(key.layout,key.ordinal,key.samples,key.rate,key.extent);
                table[projectionSlot(table,hash)]=hash;
            }
            if(!stop.stop_requested())projection.swap(table);
        }catch(...){
            // The mapped catalog remains usable if the optional index fails.
        }
    }
    // The UTF-8 pool is variable length, so its trailing integers can be unaligned.
    static U read32(const unsigned char* p){U v;memcpy(&v,p,sizeof v);return v;}
    bool bindOriginals(){
        // Earlier catalogs end with the Chinese pool. No second file is needed.
        if(bytes<8||memcmp(pool+bytes-8,"LCORG02",8))return true;
        const P indexBytes=(P(rows)+1)*sizeof(U);
        if(bytes<=16+indexBytes)return false;
        const auto footer=reinterpret_cast<const unsigned char*>(pool+bytes-16);
        const U size=read32(footer);
        if(read32(footer+4)!=rows||bytes<=16+indexBytes+size)return false;
        const auto index=footer-indexBytes;
        if(read32(index)!=0||read32(footer-4)!=size)return false;
        U last=0;
        for(P i=1;i<=rows;++i){
            U end=read32(index+i*4);
            if(end<last||end-last>4096)return false;
            last=end;
        }
        bytes-=16+indexBytes+size;
        const auto& tail=cues[rows-1];
        if(P(tail.offset)+tail.size!=bytes)return false;
        offsets=index;originals=pool+bytes;
        return true;
    }
    std::string original(U index)const{
        if(!offsets||index>=rows)return {};
        auto slot=offsets+P(index)*4;
        auto begin=read32(slot),size=read32(slot+4)-begin;
        auto p=originals+begin;
        if(!size||memchr(p,0,size)||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,p,size,nullptr,0))return {};
        return std::string(p,size);
    }
public:
    Catalog()=default;
    bool loaded()const{return pool!=nullptr;}
    Catalog(const Catalog&)=delete;
    ~Catalog(){close();}
    bool hasOriginals()const{return offsets!=nullptr;}
    bool projectionReady()const noexcept{return !projection.empty();}
    bool mayMatchProjection(uint8_t layout,uint16_t ordinal,U samples,uint16_t rate,U extent)const noexcept{
        if(!projectionReady()||!projected(layout))return true;
        const auto hash=fingerprint(layout,ordinal,samples,rate,extent);
        return projection[projectionSlot(projection,hash)]!=0;
    }
    void close()noexcept{
        std::vector<P>{}.swap(projection);
        if(view)UnmapViewOfFile(view);
        view=nullptr;entries=nullptr;cues=nullptr;pool=nullptr;
        offsets=nullptr;originals=nullptr;bytes=n=rows=0;
    }
    bool open(const std::filesystem::path& path,std::stop_token stop={}){
        if(view)return false;
        HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        if(f==INVALID_HANDLE_VALUE)return false;
        LARGE_INTEGER size{};
        HANDLE mapping=GetFileSizeEx(f,&size)&&size.QuadPart>=16?CreateFileMappingW(f,nullptr,PAGE_READONLY,0,0,nullptr):nullptr;
        CloseHandle(f);
        if(!mapping)return false;
        std::unique_ptr<const unsigned char,decltype(&UnmapViewOfFile)> mapped(mapCatalogView(mapping),UnmapViewOfFile);
        CloseHandle(mapping);
        const auto data=mapped.get();
        if(!data||memcmp(data,"LC080v1",8))return false;
        memcpy(&n,data+8,4);memcpy(&rows,data+12,4);
        P offset=16+sizeof(Entry)*P(n)+sizeof(Cue)*P(rows);
        if(!n||!rows||offset>=P(size.QuadPart))return false;
        entries=(const Entry*)(data+16);cues=(const Cue*)(entries+n);
        pool=(const char*)data+offset;bytes=size.QuadPart-offset;
        if(!bindOriginals()){close();return false;}
        view=mapped.release();
        buildProjection(stop);
        return true;
    }
    const Entry* lookup(const Key& key)const{
        auto e=std::lower_bound(entries,entries+n,key,[](const Entry& a,const Key& b){
            return memcmp(&a.key,&b,sizeof(Key))<0;
        });
        if(e==entries+n||e->key!=key||!e->count||e->kind>3||P(e->first)+e->count>rows)return nullptr;
        // A shared resource alone cannot tell us which version or speaker to use.
        for(auto p=e+1;p!=entries+n&&p->key==key;++p)
            if(p->kind!=e->kind||p->first!=e->first)return nullptr;
        return e;
    }
    bool current(const Entry& e,const Choice& line,U pos)const{
        return line.cue>=e.first&&line.cue-e.first<e.count&&pos>=line.start&&pos<line.displayEnd()&&
            (line.cue-e.first+1==e.count||pos<cues[line.cue+1].start);
    }
    bool resolve(const Entry& e,U pos,Choice& out,bool bilingual=false,bool rolling=false,U trackEnd=0,
                 bool previewNext=false,int lyricOffsetMs=0,bool context=false)const{
        if(e.kind==3)pos=shiftedLyricPosition(pos,lyricOffsetMs);
        auto first=cues+e.first;
        auto q=std::upper_bound(first,first+e.count,pos,[](U a,const Cue& b){return a<b.start;});
        if(q==first)return false;
        --q;
        rolling=rolling&&e.kind==3;
        if((!rolling&&pos>=q->end)||(rolling&&trackEnd&&pos>=trackEnd)||
           q->end<=q->start||q->size>4096||P(q->offset)+q->size>bytes)return false;
        std::string_view data(pool+q->offset,q->size);
        auto a=data.find('\0'),b=data.find('\0',a+1);
        if(a==std::string_view::npos||b==std::string_view::npos||b+1>=data.size())return false;
        std::string role(data.substr(a+1,b-a-1)),zh(data.substr(b+1));
        if(role=="instrumental")return false;
        out.plain=zh;out.id=data.substr(0,a);out.kind=e.kind;out.cue=U(q-cues);
        out.position=pos;out.start=q->start;out.end=q->end;
        out.lyricOffsetMs=e.kind==3?std::clamp(lyricOffsetMs,-2000,2000):0;
        out.original=bilingual?original(out.cue):std::string{};
        out.next.clear();out.nextOriginal.clear();
        // Only a positive playback observation can select a lyric. Hold the
        // last started cue through an interlude, including a long outro.
        out.rollingUntil=rolling?(trackEnd?trackEnd:UINT32_MAX):0;
        if(e.kind==3&&(rolling||previewNext)&&q+1<first+e.count){
            const auto& next=q[1];
            if(!trackEnd||next.start<trackEnd){
                if(rolling)out.rollingUntil=next.start;
                Choice future;
                if(resolve(e,next.start,future,bilingual,false)&&future.cue==out.cue+1&&future.id==out.id){
                    out.next=std::move(future.plain);out.nextOriginal=std::move(future.original);
                }
            }
        }
        if(!context||e.kind!=3)out.lyricWindow.reset();
        else if(!out.lyricWindow||out.lyricWindow->current>=out.lyricWindow->lines.size()||
                out.lyricWindow->lines[out.lyricWindow->current].cue!=out.cue||
                out.lyricWindow->entryFirst!=e.first||out.lyricWindow->trackEnd!=trackEnd||
                out.lyricWindow->bilingual!=bilingual){
            auto window=std::make_shared<LyricWindow>();
            window->entryFirst=e.first;window->trackEnd=trackEnd;window->bilingual=bilingual;
            const size_t at=q-first;
            const size_t begin=at-std::min(at,lyricContextRadius);
            const size_t end=std::min(size_t(e.count),at+lyricContextRadius+1);
            for(size_t i=begin;i<end;++i){
                if(i==at){
                    window->current=window->lines.size();
                    window->lines.push_back({out.cue,out.start,out.end,out.plain,out.original});
                }else{
                    const auto start=first[i].start;
                    Choice nearby;
                    if((!trackEnd||start<trackEnd)&&resolve(e,start,nearby,bilingual)&&
                       nearby.cue==e.first+i&&nearby.id==out.id)
                        window->lines.push_back({nearby.cue,nearby.start,nearby.end,
                                                std::move(nearby.plain),std::move(nearby.original)});
                }
            }
            out.lyricWindow=std::move(window);
        }
        if(e.kind==3)out.text="♪ "+zh+" ♪";
        else {
            if(role.empty())role=e.kind==2?"电台":e.kind?"路人":"警务语音";
            // Older local catalogs use the shorter name and combine unknown
            // police roles with radio labels. Resolve the route per playback.
            if(e.kind==0&&role=="调度")role="调度中心";
            if(e.kind==0&&role=="警用无线电")role="警务语音";
            auto color=e.kind==2?"20D8288E":e.kind?"30a77f66":role.starts_with("调度")?"96085f9c":"142600a0";
            out.text=std::string("~HC_0x")+color+"~"+role+":~s~ "+zh;
        }
        std::replace(out.text.begin(),out.text.end(),'\n',' ');
        std::replace(out.text.begin(),out.text.end(),'\r',' ');
        return out.text.size()<990&&out.text.find('\0')==std::string::npos;
    }
};
}
