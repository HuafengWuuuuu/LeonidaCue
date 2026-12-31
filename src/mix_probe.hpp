#pragma once
#include "game_offsets.hpp"
#include "voice_probe.hpp"
#include <string>
#include <cstdio>
namespace voice {
// Scarlett 1.0.2.1. Per-input meter. No capture, persistence or matching of samples.
// At 4dcd4e0 the engine appends 256 values scaled by 32767 to 18 blocks.
// Require two consecutive observations before assigning a block to a voice.
struct Meter {
    P voice{},ring{},ms{};
    U offset{};
};
struct Level {float peak=-1,rms=-1,first=0,second=0;};
template<class Read>
Level measure(P input,P serial,P now,P ring,U cursor,Meter& prior,Read& read,bool moments=false){
    Meter old=prior;
    prior={serial,ring,now,cursor};
    if(!ring||cursor>=4608||cursor%256||old.ring!=ring||old.voice!=serial||
       old.offset==cursor||now<=old.ms||now-old.ms>90)return {};
    std::array<std::int16_t,256> block{};
    if(!read(ring+2*(cursor?cursor-256:4352),block))return {};
    P again{};U end{};
    if(!read(input+game_offsets::input::ring,again)||again!=ring||!read(input+game_offsets::input::cursor,end)||cursor!=end)return {};
    double power=0,first=0,second=0;
    int i=0;
    int peak=0;
    for(int x:block){
        double e=double(x)*x;
        power+=e;
        // Mode 1 interpolates at (index+1)/256. No samples leave this call.
        if(moments){double t=++i/256.;first+=e*t;second+=e*t*t;}
        if(std::abs(x)>peak)peak=std::abs(x);
    }
    return {peak/32767.f,float(std::sqrt(power/256)/32767),
            power?float(first/power):0.f,power?float(second/power):0.f};
}
using Meters=std::array<Meter,256>;
struct BusName { U slot,folded,exact; const char* label; };
constexpr BusName buses[]={
    {game_offsets::mixer::scanner_pos_slot,0xa610d2d8,0x4fffc836,"ScannerPos"},
    {game_offsets::mixer::scanner_fe_slot,0x843c78a4,0x95aa46c3,"ScannerFE"},
    {game_offsets::mixer::speech_slot,0x09bbf7c4,0xb66d5e88,"Speech"},
    {game_offsets::mixer::radio_slot,0x6e24e5b7,0x73adb686,"Radio"},
    {game_offsets::mixer::spatial_reverb_slot,0xc4bd82d2,0x1218885e,"Spatial_Reverb"},
    {game_offsets::mixer::sfx_mix_slot,0x80474388,0xe37b5d57,"SFX Mix"},
    {game_offsets::mixer::filtered_bandpass_slot,0xe1a71512,0xb63f565a,"Filtered Bandpass"}
};
// 4dcc406 / 425 / 43c use mask offsets 0 / 8 / 4. The serialized
// filters[].stage field keeps the original memory-order bits for compatibility.
// Only slots 0..5 with enabled == 1 enter the loop at 4dcc599.
inline bool alternateCandidate(const Block<game_offsets::input::stride>& v,const Block<12>& masks){
    U mask=masks.at<U>(game_offsets::input::filter_mask_third);
    for(U j=0;j<6;++j)
        if((mask&(1u<<j)) && v.at<B>(j*game_offsets::input::filter_stride+game_offsets::input::filter_enabled)==1)return true;
    return false;
}
// Stable coefficient snapshots only. The three masks select different paths.
// Log parameters for offline comparison, never audio samples.
inline std::string filters(const Block<game_offsets::input::stride>& v,const Block<12>& masks){
    std::string out="[";
    for(U j=0;j<6;++j){
        U o=j*game_offsets::input::filter_stride;
        if(v.at<B>(o+game_offsets::input::filter_enabled)!=1)continue;
        U stage=((masks.at<U>(game_offsets::input::filter_mask_first)>>j)&1)|(((masks.at<U>(game_offsets::input::filter_mask_second)>>j)&1)<<1)|
                (((masks.at<U>(game_offsets::input::filter_mask_third)>>j)&1)<<2);
        U type=v.at<B>(o+game_offsets::input::filter_type);
        if(out.size()>1)out+=',';
        out+="["+std::to_string(j)+","+std::to_string(stage)+","+std::to_string(type);
        if(stage && type!=13 && v.at<U>(o+game_offsets::input::filter_alternate+game_offsets::input::filter_type)!=1){
            for(U k=0;k<5;++k){
                float x=v.at<float>(o+game_offsets::input::filter_alternate+k*4);
                char buf[32]{};
                if(std::isfinite(x))std::snprintf(buf,sizeof buf,",%.9g",x);
                out+=std::isfinite(x)?buf:",null";
            }
        }
        out+="]";
    }
    return out+"]";
}
// 7ee40 -> 1633970 -> 4eef1e0. These are configured connections, not
// proof of flow. Sample only the stable, simple gain path (7b360).
template<class Read> std::string topology(P base,P now,Read& read){
    P mixer{},pool{};U count{};
    if(!read(base+game_offsets::mixer::global,mixer)||!mixer||!read(mixer+game_offsets::mixer::bus_count,count)||!count||count>4096||
       !read(mixer+game_offsets::mixer::outputs,pool)||!pool)return {};
    std::string out;
    U examined=0;
    for(U i=0;i<count&&i<256&&examined<256;i++){
        P addr=pool+P(i)*game_offsets::bus::stride;
        Block<game_offsets::bus::stride> bus;
        if(!read(addr,bus)||bus.at<U>(game_offsets::bus::index)!=i)continue;
        U hash=bus.at<U>(game_offsets::bus::name_hash),n=bus.at<U>(game_offsets::bus::output_count);
        if(!n||n>16)continue;
        switch(hash){
        case 0x8b645b27:case 0x3d313ec2:case 0x95906f73:case 0x7fce43ef:
        case 0x789db58e:case 0x61ee8830:case 0xda69f925:case 0xccb35db8:
        case 0xdad89c8f:case 0x3919b2f4:case 0x09bbf7c4:case 0x843c78a4:
        case 0xa610d2d8:case 0x6e24e5b7:break;
        default:continue;
        }
        for(U j=0;j<n&&examined<256;j++){
            ++examined;
            H edge=bus.at<H>(game_offsets::bus::output_edges+2*j);
            if(edge>=4096)continue;
            P link=base+game_offsets::mixer::edges+game_offsets::edge::stride*edge;
            Block<12> a,b;
            if(!read(link+game_offsets::edge::gain_index,a)||a.at<H>(game_offsets::edge::tail_source)!=i)continue;
            U dst=a.at<B>(game_offsets::edge::tail_destination),flags=a.at<B>(game_offsets::edge::tail_flags);
            if(dst>=count||dst==i)continue;
            Block<0x40> target;
            if(!read(pool+P(dst)*game_offsets::bus::stride+game_offsets::bus::index,target)||target.at<U>(game_offsets::bus::target_index)!=dst)continue;
            char gain[64]="null";
            H idx=a.at<H>(game_offsets::edge::gain_index_at_tail);
            if(!(flags&0x38)&&idx<1024){
                Block<64> levels,again;
                P p=base+game_offsets::mixer::edge_gains+game_offsets::edge::gain_stride*idx;
                if(read(p,levels)&&read(p,again)&&levels==again){
                    float peak=0;bool ok=true;
                    for(U ch=0;ch<8;++ch){
                        float x=std::fabs(levels.at<float>(ch*4));
                        if(!std::isfinite(x))ok=false;
                        if(x>peak)peak=x;
                    }
                    if(ok)std::snprintf(gain,sizeof gain,"%.7g",peak);
                }
            }
            H check{};
            if(!read(link+game_offsets::edge::gain_index,b)||a!=b||!read(addr+game_offsets::bus::output_edges+2*j,check)||check!=edge)continue;
            char buf[208];
            std::snprintf(buf,sizeof buf,
                R"({"edge":%llu,"from":%u,"to":%u,"srcHash":"%08x","dstHash":"%08x","flags":%u,"coeffMax":%s})",
                now,i,dst,hash,target.at<U>(game_offsets::bus::target_hash),flags,gain);
            out+=buf;out+='\n';
        }
    }
    return out;
}
struct Send {
    std::string filter="[]";
    Level source;
    U input{},dest{},hash{},channels{},contributors{},mode{},fx{};
    const char* label="unknown";
    float target{},prior{},peak=-1,rms=-1;
    bool meter{},blocked{},phaseClosed{},idle{},invert{},alternate{},ramping{};
};
struct Mix {
    P base{},mixer{},inputs{},outputs{};
    U count{},tick{};
    Pool pool{};
    Block<12> masks{};
    struct Entry { U i; Block<16> tail; };
    std::unordered_multimap<U,Entry> byNode;
    template<class Read> bool begin(P image,Read read){
        base=image;
        byNode.clear();
        if(!read(base+game_offsets::mixer::filter_masks,masks))return false;
        B n{};
        if(!read(base+game_offsets::mixer::global,mixer)||!mixer||!read(base+game_offsets::audio::node_pool,pool)||
           !pool.base||pool.count>2048||pool.stride<512||pool.stride>65536||
           !read(mixer+game_offsets::mixer::bus_count,count)||!count||count>4096||
           !read(mixer+game_offsets::mixer::outputs,outputs)||!outputs||!read(mixer+game_offsets::mixer::inputs,inputs)||!inputs||
           !read(mixer+game_offsets::mixer::input_count,n)||!read(mixer+game_offsets::mixer::tick,tick))return false;
        for(U i=0;i<n;i++){
            Block<16> t;
            if(!read(inputs+i*game_offsets::input::stride+game_offsets::input::binding,t))continue;
            U idx=t.at<H>(game_offsets::input::binding_node);
            if(idx<pool.count&&t.at<U>(game_offsets::input::binding_buffer)<65535&&t.at<H>(game_offsets::input::binding_lane)<4&&!(t.at<B>(game_offsets::input::binding_flags)&1))
                byNode.emplace(idx,Entry{i,t});
        }
        return true;
    }
    template<class Read> std::vector<Send> sample(const Frame& f,P serial,Meters& meters,Read read) const {
        std::vector<Send> result;
        if(!f.source||!pool.stride||f.id.node<pool.base)return result;
        P diff=f.id.node-pool.base;
        if(diff%pool.stride||diff/pool.stride>=pool.count)return result;
        U node=U(diff/pool.stride);
        auto [first,last]=byNode.equal_range(node);
        if(first==last)return result;
        Block<0x80> src;
        if(!read(f.id.node,src)||src.at<P>(game_offsets::node::vptr)!=base+game_offsets::node::source_vtable||
           src.at<P>(game_offsets::node::decoder)!=f.id.decoder||src.at<P>(game_offsets::node::clip)!=f.id.clip||
           src.at<H>(game_offsets::node::bank)!=f.id.bank||src.at<H>(game_offsets::node::ordinal)!=f.id.ord)return result;
        for(;first!=last;++first){
            auto& e=first->second;
            P input=inputs+e.i*game_offsets::input::stride;
            Block<game_offsets::input::stride> v;
            if(!read(input,v)||std::memcmp(v.bytes.data()+game_offsets::input::binding,e.tail.bytes.data(),16)||
               src.at<H>(game_offsets::node::buffers+2*e.tail.at<H>(game_offsets::input::binding_lane))!=e.tail.at<U>(game_offsets::input::binding_buffer))return {};
            U state=v.at<U>(game_offsets::input::state);
            if(state==0||state==3||state==4)continue;
            U routes=v.at<U>(game_offsets::input::route_count);
            P table=v.at<P>(game_offsets::input::routes);
            if(!routes)continue;
            if(!table||routes>32||routes>v.at<U>(game_offsets::input::route_capacity))return {};
            Level level=measure(input,serial,f.ms,v.at<P>(game_offsets::input::ring),v.at<U>(game_offsets::input::cursor),meters[e.i],read);
            U fx=0;
            for(U j=0;j<7;++j)if(v.at<B>(j*game_offsets::input::filter_stride+game_offsets::input::filter_enabled))fx|=1u<<j;
            for(U j=0;j<routes;++j){
                Block<game_offsets::input::send_stride> send,again;
                P address=table+j*144;
                if(!read(address,send))return {};
                U edge=send.at<H>(game_offsets::input::send_edge)&32767;
                if(edge>=4096)return {};
                P link=base+game_offsets::mixer::edges+edge*game_offsets::edge::stride+game_offsets::edge::source;
                U w{},check{};
                if(!read(link,w)||(w&65535)!=e.i)return {};
                Send a{};
                a.source=level;
                a.filter=filters(v,masks);
                a.alternate=alternateCandidate(v,masks);
                a.input=e.i;a.dest=(w>>16)&255;a.channels=1+((w>>24)&63);
                a.invert=(w&0x40000000)!=0;a.fx=fx;
                if(a.dest>=count||a.channels>16)return {};
                P bus=outputs+a.dest*game_offsets::bus::stride;
                Block<0x50> info;
                if(!read(bus+game_offsets::bus::channels,info)||info.at<U>(game_offsets::bus::info_index)!=a.dest||
                   info.at<U>(game_offsets::bus::info_channels)!=a.channels)return {};
                a.hash=info.at<U>(game_offsets::bus::info_hash);a.mode=info.at<U>(game_offsets::bus::info_mode);
                a.contributors=info.at<U>(game_offsets::bus::info_contributors);
                a.blocked=info.at<int>(game_offsets::bus::info_status)<0;
                a.phaseClosed=info.at<B>(game_offsets::bus::info_selector)!=0;
                a.idle=info.at<B>(game_offsets::bus::info_idle)!=0;
                for(auto& name:buses){
                    H slot{};
                    if((a.hash==name.folded||a.hash==name.exact)&&
                       read(base+name.slot,slot)&&slot==a.dest)a.label=name.label;
                }
                a.meter=!a.blocked&&info.at<B>(game_offsets::bus::info_active)==1&&info.at<B>(game_offsets::bus::info_meter)==1&&a.mode==1;
                for(U ch=0;ch<a.channels;++ch){
                    float g=send.at<float>(4*ch),p=send.at<float>(game_offsets::input::send_previous+4*ch);
                    if(!std::isfinite(g)||!std::isfinite(p))return {};
                    if(std::abs(g-p)>1e-5f)a.ramping=true;
                    if(g<0||p<0)a.invert=true;
                    if(std::abs(g)>a.target)a.target=std::abs(g);
                    if(std::abs(p)>a.prior)a.prior=std::abs(p);
                    if(a.meter){
                        float peak{},rms{};
                        if(!read(bus+game_offsets::bus::peak+ch*4,peak)||!read(bus+game_offsets::bus::rms+ch*4,rms)||
                           !std::isfinite(peak)||!std::isfinite(rms)||peak<0||rms<0){
                            a.meter=false;a.peak=a.rms=-1;
                        }else{
                            if(peak>a.peak)a.peak=peak;
                            if(rms>a.rms)a.rms=rms;
                        }
                    }
                }
                if(!read(link,check)||check!=w||!read(address,again)||again!=send)return {};
                result.push_back(a);
            }
            Block<16> lastTail;
            P lastTable{};
            U lastCount{};
            if(!read(input+game_offsets::input::binding,lastTail)||lastTail!=e.tail||!read(input+game_offsets::input::routes,lastTable)||
               lastTable!=table||!read(input+game_offsets::input::route_count,lastCount)||lastCount!=routes)return {};
        }
        P m{};
        U end{};
        Block<0x80> finalNode;
        if(!read(base+game_offsets::mixer::global,m)||m!=mixer||!read(mixer+game_offsets::mixer::tick,end)||end!=tick||
           !read(f.id.node,finalNode)||std::memcmp(src.bytes.data()+game_offsets::node::buffers,finalNode.bytes.data()+game_offsets::node::buffers,8)||
           std::memcmp(src.bytes.data()+game_offsets::node::decoder,finalNode.bytes.data()+game_offsets::node::decoder,24))return {};
        return result;
    }
};
inline std::string mixLine(P ms,P serial,const std::vector<Send>& sends){
    std::string out="{\"mix\":"+std::to_string(serial)+",\"ms\":"+std::to_string(ms)+",\"sends\":[";
    bool comma=false;
    for(auto& a:sends){
        char b[560];
        int n=std::snprintf(b,sizeof b,
            R"({"input":%u,"bus":%u,"name":"%s","hash":"%08x","channels":%u,"mode":%u,"fx":%u,"inverted":%u,"blocked":%u,"target":%.8g,"prior":%.8g,"busCount":%u,"meter":%u,"busPeak":%.8g,"busRms":%.8g,"inputPeak":%.8g,"inputRms":%.8g,"alternate":%u,"ramping":%u})",
            a.input,a.dest,a.label,a.hash,a.channels,a.mode,a.fx,U(a.invert),U(a.blocked),
            a.target,a.prior,a.contributors,U(a.meter),a.peak,a.rms,a.source.peak,a.source.rms,U(a.alternate),U(a.ramping));
        if(n<=0||n>=sizeof b)continue;
        if(comma)out+=',';
        out.append(b,n-1);
        out+=",\"filters\":"+a.filter+"}";
        comma=true;
    }
    return out+"]}\n";
}
}
