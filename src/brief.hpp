#pragma once
#include "game_offsets.hpp"
#include <array>
#include <cstdint>

namespace lc {
// Read-only observation of the verified native message ring. Raw kinds are
// deliberately kept opaque and never converted to Mod subtitle categories.
struct BriefProbe {
    using Address=uint64_t;
    struct Ring {
        uint32_t write{},start{},count{};
        bool operator==(const Ring&)const=default;
    };
    struct Stats {
        Ring ring{};
        uint32_t kind{};
        bool operator==(const Stats&)const=default;
        bool valid()const{return ring.write<100&&ring.start<100&&ring.count<=100&&kind<=13;}
    };
    bool checked{},supported{},seen{},missing{};
    Address next{};
    Stats prev{};
    template<class Reader,class Trace>
    void poll(Address image,Address now,Reader read,Trace& trace){
        if(now<next)return;
        next=now+100;
        if(!checked){
            checked=true;
            std::array<uint8_t,7> a{},b{};
            supported=read(image+game_offsets::brief::first_reference,a)&&read(image+game_offsets::brief::second_reference,b)&&
                a==std::array<uint8_t,7>{0x48,0x8b,0x0d,0x17,0x31,0x29,0x08}&&
                b==std::array<uint8_t,7>{0x48,0x8b,0x0d,0xbf,0xfe,0x92,0x05};
            if(!supported)trace.event("brief_unsupported");
        }
        if(!supported)return;
        Address p{},check{};
        Stats s{}; Ring r{};
        if(!read(image+game_offsets::brief::manager,p)||p<=0xffff||p>=0x800000000000ull-game_offsets::brief::checked_span||
           !read(p+game_offsets::brief::ring,s.ring)||!s.valid()||
           (s.ring.count&&!read(p+game_offsets::brief::entries+game_offsets::brief::entry_stride*s.ring.write+game_offsets::brief::entry_kind,s.kind))||
           !s.valid()||!read(p+game_offsets::brief::ring,r)||r!=s.ring||
           !read(image+game_offsets::brief::manager,check)||check!=p){
            if(!missing)trace.event("brief_unavailable");
            missing=true;return;
        }
        if(!seen||missing||s!=prev){
            trace.event("brief_ring",{},s.ring.write,s.ring.count);
            trace.event("brief_state",{},s.kind,s.ring.start);
            prev=s;seen=true;missing=false;
        }
    }
};
}
