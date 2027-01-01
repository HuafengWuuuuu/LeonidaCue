#pragma once
#include "capture_io.hpp"

namespace lc::perf {
inline P counter(){
    LARGE_INTEGER value{};
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}
inline P frequency(){
    LARGE_INTEGER value{};
    QueryPerformanceFrequency(&value);
    return value.QuadPart;
}
inline P micros(P ticks,P hz){
    return ticks/hz*1000000+ticks%hz*1000000/hz;
}

struct HudStats {
    P layoutUs{},gdiUs{},downsampleUs{},outlineUs{},uploadUs{};
    P cacheHits{},cacheMisses{};
    P warpUs{};
    bool operator==(const HudStats&)const=default;
};

struct Sample {
    P sequence{},qpc{},wallUs{},cpuUs{};
    std::array<P,6> stages{};
    P rpmCalls{},rpmUs{},hudUs{};
    bool budget{};
    HudStats hud;
};

// One producer at a time through the runtime tick lease, including after
// a thread change. Read only after the final producer leaves.
struct Ring {
    static constexpr size_t capacity=1024,slowCount=16;
    std::array<Sample,capacity> samples;
    std::array<Sample,slowCount> slow;
    P count{},hz{};
    size_t ranked{};

    void push(Sample sample){
        sample.sequence=++count;
        samples[(count-1)%capacity]=sample;
        if(ranked==slowCount&&sample.wallUs<=slow[ranked-1].wallUs)return;
        if(ranked<slowCount)++ranked;
        size_t index=ranked-1;
        while(index&&sample.wallUs>slow[index-1].wallUs){
            slow[index]=slow[index-1];
            --index;
        }
        slow[index]=sample;
    }
    bool write(FILE* file)const{
        if(fputs("set,seq,qpc,qpc_hz,wall_us,cpu_us,scan_retain_us,spatial_us,selection_us,"
                 "overhead_us,ui_tick_us,native_query_us,rpm_calls,rpm_us,non_rpm_us,hud_us,budget_3ms,"
                 "layout_us,gdi_us,downsample_us,outline_us,upload_us,cache_hits,cache_misses\n",file)<0)
            return false;
        auto row=[&](const char* group,const Sample& s){
            const auto& a=s.stages;
            const auto& hud=s.hud;
            return fprintf(file,"%s,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%u"
                ",%llu,%llu,%llu,%llu,%llu,%llu,%llu\n",
                group,s.sequence,s.qpc,hz,s.wallUs,s.cpuUs,a[0],a[1],a[2],a[3],a[4],a[5],
                s.rpmCalls,s.rpmUs,s.wallUs-std::min(s.wallUs,s.rpmUs),s.hudUs,unsigned(s.budget),
                hud.layoutUs,hud.gdiUs,hud.downsampleUs,hud.outlineUs,hud.uploadUs,hud.cacheHits,hud.cacheMisses)>=0;
        };
        for(P i=count-std::min(P(capacity),count);i<count;++i)
            if(!row("recent",samples[i%capacity]))return false;
        for(size_t i=0;i<ranked;++i)if(!row("top",slow[i]))return false;
        return true;
    }
};
}
