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
struct Choice {
    P token{};
    U kind{},cue{},position{},start{},end{},station{},track{};
    std::string id,text,plain;
    std::string original,next,nextOriginal;
    U rollingUntil{}; // Keep the original sung interval intact, including in diagnostics.
    U displayEnd()const{return rollingUntil?rollingUntil:end;}
};
struct EventTap {
    virtual void push(const char*,const Choice&,U,P,P sampleMs=0)=0;
};
struct Trace {
    EventTap* tap{};
    FILE* f{};
    P start{},now{},written{};
    ~Trace(){if(f)fclose(f);}
    void open(std::filesystem::path root,P t){
        now=start=t;
        SYSTEMTIME s;GetLocalTime(&s);
        wchar_t name[128];
        swprintf_s(name,L"LC-%04u%02u%02u-%02u%02u%02u-%lu.tsv",s.wYear,s.wMonth,s.wDay,s.wHour,s.wMinute,s.wSecond,GetCurrentProcessId());
        std::error_code ec;
        std::filesystem::create_directories(root,ec);
        if(!ec&&!_wfopen_s(&f,(root/name).c_str(),L"wb"))
            fprintf(f,"ms\tevent\ttoken\tkind\tasset\tcue\tpos\tstart\tend\tstation\ttrack\thandle\tvalue\n");
    }
    void event(const char* what,const Choice& c={},U handle=0,P value=0){
        if(tap)tap->push(what,c,handle,value);
        if(!f||written>=16*1024*1024)return;
        int n=fprintf(f,"%llu\t%s\t%llu\t%u\t%s\t%u\t%u\t%u\t%u\t%08x\t%08x\t%u\t%llu\n",now-start,what,c.token,c.kind,c.id.c_str(),c.cue,c.position,c.start,c.end,c.station,c.track,handle,value);
        if(n<0||fflush(f)) {fclose(f);f=nullptr;}
        else written+=n;
    }
};
class Catalog {
    const unsigned char* view{};
    const Entry* entries{};
    const Cue* cues{};
    const char* pool{};
    P bytes{};
    U n{},rows{};
    const unsigned char* offsets{};
    const char* originals{};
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
    ~Catalog(){if(view)UnmapViewOfFile(view);}
    bool hasOriginals()const{return offsets!=nullptr;}
    bool open(const std::filesystem::path& path){
        if(view)return false;
        HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        if(f==INVALID_HANDLE_VALUE)return false;
        LARGE_INTEGER size{};
        HANDLE mapping=GetFileSizeEx(f,&size)&&size.QuadPart>=16?CreateFileMappingW(f,nullptr,PAGE_READONLY,0,0,nullptr):nullptr;
        CloseHandle(f);
        if(!mapping)return false;
        view=(const unsigned char*)MapViewOfFile(mapping,FILE_MAP_READ,0,0,0);
        CloseHandle(mapping);
        if(!view||memcmp(view,"LC080v1",8))return false;
        memcpy(&n,view+8,4);memcpy(&rows,view+12,4);
        P offset=16+sizeof(Entry)*P(n)+sizeof(Cue)*P(rows);
        if(!n||!rows||offset>=P(size.QuadPart))return false;
        entries=(const Entry*)(view+16);cues=(const Cue*)(entries+n);
        pool=(const char*)view+offset;bytes=size.QuadPart-offset;
        if(!bindOriginals()){pool=nullptr;return false;}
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
    bool resolve(const Entry& e,U pos,Choice& out,bool bilingual=false,bool rolling=false,U trackEnd=0)const{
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
        out.original=bilingual?original(out.cue):std::string{};
        out.next.clear();out.nextOriginal.clear();
        // Only a positive playback observation can select a lyric. Hold the
        // last started cue through an interlude, including a long outro.
        out.rollingUntil=rolling?(trackEnd?trackEnd:UINT32_MAX):0;
        if(rolling&&q+1<first+e.count){
            const auto& next=q[1];
            if(next.start<out.rollingUntil){
                out.rollingUntil=next.start;
                Choice future;
                if(resolve(e,next.start,future,bilingual,false)&&future.cue==out.cue+1&&future.id==out.id){
                    out.next=std::move(future.plain);out.nextOriginal=std::move(future.original);
                }
            }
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
