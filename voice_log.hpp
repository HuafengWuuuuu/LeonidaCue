#pragma once
#include "voice_probe.hpp"
#include <cstdio>
#include <string>
namespace voice {
struct Trace {
    Frame last;
    const char* state{};
    P logged{},serial{};
};
struct Log {
    std::unordered_map<P,Trace> history;
    P next{},summary{},serial{};
    std::wstring path;
    template<class Reader> void poll(P base,P now,const wchar_t* status,Reader read) {
        if(now<next)return;
        next=now+25;
        if(path.empty()){
            path=status;
            path.resize(path.find_last_of(L"\\/")+1);
            path+=L"leonida-voices.log";
        }
        std::string out;
        if(!summary)out="{\"session\":"+std::to_string(now)+"}\n";
        auto stats=scan(base,now,read,[&](const Frame& f){
            auto& t=history[f.id.voice];
            if(t.last.ms==now)return;
            const char* state=classify(t.serial?&t.last:nullptr,f);
            bool changed=!t.serial||t.last.id!=f.id||t.last.sample>f.sample;
            if(changed)t.serial=++serial;
            t.last=f;
            if(!changed && t.state && !std::strcmp(state,t.state) && now-t.logged<250)return;
            t.state=state;t.logged=now;
            char dir[81]{},buf[640]{};
            constexpr char hex[]="0123456789abcdef";
            for(unsigned i=0;i<40;i++){
                B x=f.id.dir.bytes[i];dir[2*i]=hex[x>>4];dir[2*i+1]=hex[x&15];
            }
            char gain[36]{};
            std::snprintf(gain,sizeof gain,"%.7g",std::isfinite(f.gain)?f.gain:0.0f);
            int n=std::snprintf(buf,sizeof buf,
                R"({"voice":%llu,"ms":%llu,"state":"%s","dir":"%s","ord":%u,"stream":%u,"size":%u,"length":%u,"rate":%u,"slotRate":%u,"sample":%u,"origin":%u,"head":%u,"queued":%u,"cap":%u,"tick":%u,"total":%llu,"source":%u,"gain":%s})",
                t.serial,now,state,dir,U(f.id.ord),f.id.stream,f.id.size,f.id.length,U(f.id.rate),
                U(f.slotRate),f.sample,f.id.origin,f.head,f.queued,f.id.capacity,f.mixTick,
                f.total,U(f.source),f.source?"null":gain);
            if(n>0 && n<sizeof buf){out.append(buf,n);out+='\n';}
        });
        for(auto i=history.begin();i!=history.end();){
            if(i->second.last.ms==now){++i;continue;}
            out+="{\"lost\":"+std::to_string(i->second.serial)+",\"ms\":"+std::to_string(now)+"}\n";
            i=history.erase(i);
        }
        if(now>=summary){
            char b[360]{};
            std::snprintf(b,sizeof b,R"({"scan":%llu,"sources":%u,"active":%u,"nodes":%u,"groups":%u,"voices":%u,"compressed":%u,"opus":%u,"rings":%u,"banks":%u,"frames":%u,"invalid":%u})",
                now,stats.sources,stats.active,stats.nodes,stats.groups,stats.voices,stats.compressed,stats.opus,stats.rings,stats.banks,stats.frames,stats.invalid);
            out+=b;out+='\n';summary=now+2000;
        }
        if(!out.empty()){
            FILE* fp=nullptr;
            if(!_wfopen_s(&fp,path.c_str(),L"ab")){
                std::fwrite(out.data(),1,out.size(),fp);std::fclose(fp);
            }
        }
    }
};
}
