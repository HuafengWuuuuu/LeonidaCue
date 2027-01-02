#pragma once
#include "capture_io.hpp"
#include <vector>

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
    P warpPixels3D{},uploadBytes3D{},cacheHits3D{},degradations3D{},drawCalls3D{};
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
    // Allocate the fixed sample capacity once so the profiling buffer does
    // not enlarge the stack frame of every Live instance.
    std::vector<Sample> samples=std::vector<Sample>(capacity);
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
        const P first=count-std::min(P(capacity),count);
        const auto has3D=[](const Sample& s){
            const auto& h=s.hud;
            return h.warpUs||h.warpPixels3D||h.uploadBytes3D||h.cacheHits3D||h.degradations3D||h.drawCalls3D;
        };
        bool extended=false;
        for(P i=first;i<count&&!extended;++i)extended=has3D(samples[i%capacity]);
        for(size_t i=0;i<ranked&&!extended;++i)extended=has3D(slow[i]);
        if(fputs("set,seq,qpc,qpc_hz,wall_us,cpu_us,scan_retain_us,spatial_us,selection_us,"
                 "overhead_us,ui_tick_us,native_query_us,rpm_calls,rpm_us,non_rpm_us,hud_us,budget_3ms,"
                 "layout_us,gdi_us,downsample_us,outline_us,upload_us,cache_hits,cache_misses",file)<0||
           (extended&&fputs(",warp_3d_us,warp_3d_pixels,upload_3d_bytes,cache_3d_hits,render_3d_degradations,draw_3d_calls",file)<0)||
           fputc('\n',file)==EOF)
            return false;
        auto row=[&](const char* group,const Sample& s){
            const auto& a=s.stages;
            const auto& hud=s.hud;
            if(fprintf(file,"%s,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%u"
                ",%llu,%llu,%llu,%llu,%llu,%llu,%llu",
                group,s.sequence,s.qpc,hz,s.wallUs,s.cpuUs,a[0],a[1],a[2],a[3],a[4],a[5],
                s.rpmCalls,s.rpmUs,s.wallUs-std::min(s.wallUs,s.rpmUs),s.hudUs,unsigned(s.budget),
                hud.layoutUs,hud.gdiUs,hud.downsampleUs,hud.outlineUs,hud.uploadUs,hud.cacheHits,hud.cacheMisses)<0)
                return false;
            if(extended&&fprintf(file,",%llu,%llu,%llu,%llu,%llu,%llu",hud.warpUs,hud.warpPixels3D,
                                 hud.uploadBytes3D,hud.cacheHits3D,hud.degradations3D,hud.drawCalls3D)<0)
                return false;
            return fputc('\n',file)!=EOF;
        };
        for(P i=first;i<count;++i)
            if(!row("recent",samples[i%capacity]))return false;
        for(size_t i=0;i<ranked;++i)if(!row("top",slow[i]))return false;
        return true;
    }
};
}
