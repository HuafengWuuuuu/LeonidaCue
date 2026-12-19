#pragma once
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
    if(!read(input+0x5e0,again)||again!=ring||!read(input+0x5e8,end)||cursor!=end)return {};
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
    {0xaa36930,0xa610d2d8,0x4fffc836,"ScannerPos"},
    {0xaa3692e,0x843c78a4,0x95aa46c3,"ScannerFE"},
    {0xaa36934,0x09bbf7c4,0xb66d5e88,"Speech"},
    {0xaa36936,0x6e24e5b7,0x73adb686,"Radio"},
    {0xaa36924,0xc4bd82d2,0x1218885e,"Spatial_Reverb"},
    {0xaa36932,0x80474388,0xe37b5d57,"SFX Mix"},
    {0xaa3693c,0xe1a71512,0xb63f565a,"Filtered Bandpass"}
};
// 4dcc406 / 425 / 43c use mask offsets 0 / 8 / 4. The serialized
// filters[].stage field keeps the original memory-order bits for compatibility.
// Only slots 0..5 with enabled == 1 enter the loop at 4dcc599.
inline bool alternateCandidate(const Block<0x600>& v,const Block<12>& masks){
    U mask=masks.at<U>(8);
    for(U j=0;j<6;++j)
        if((mask&(1u<<j)) && v.at<B>(j*24+21)==1)return true;
    return false;
}
// Stable coefficient snapshots only. The three masks select different paths.
// Log parameters for offline comparison, never audio samples.
inline std::string filters(const Block<0x600>& v,const Block<12>& masks){
    std::string out="[";
    for(U j=0;j<6;++j){
        U o=j*24;
        if(v.at<B>(o+21)!=1)continue;
        U stage=((masks.at<U>(0)>>j)&1)|(((masks.at<U>(4)>>j)&1)<<1)|
                (((masks.at<U>(8)>>j)&1)<<2);
        U type=v.at<B>(o+20);
        if(out.size()>1)out+=',';
        out+="["+std::to_string(j)+","+std::to_string(stage)+","+std::to_string(type);
        if(stage && type!=13 && v.at<U>(o+0xa8+20)!=1){
            for(U k=0;k<5;++k){
                float x=v.at<float>(o+0xa8+k*4);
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
    if(!read(base+0xa924088,mixer)||!mixer||!read(mixer+0x14,count)||!count||count>4096||
       !read(mixer+0x18,pool)||!pool)return {};
    std::string out;
    U examined=0;
    for(U i=0;i<count&&i<256&&examined<256;i++){
        P addr=pool+P(i)*0x820;
        Block<0x820> bus;
        if(!read(addr,bus)||bus.at<U>(0x7d4)!=i)continue;
        U hash=bus.at<U>(0x810),n=bus.at<U>(0x7cc);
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
            H edge=bus.at<H>(0x4e8+2*j);
            if(edge>=4096)continue;
            P link=base+0x9ac81c0+32*edge;
            Block<12> a,b;
            if(!read(link+20,a)||a.at<H>(4)!=i)continue;
            U dst=a.at<B>(6),flags=a.at<B>(7);
            if(dst>=count||dst==i)continue;
            Block<0x40> target;
            if(!read(pool+P(dst)*0x820+0x7d4,target)||target.at<U>(0)!=dst)continue;
            char gain[64]="null";
            H idx=a.at<H>(0);
            if(!(flags&0x38)&&idx<1024){
                Block<64> levels,again;
                P p=base+0x9ab81c0+64*idx;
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
            if(!read(link+20,b)||a!=b||!read(addr+0x4e8+2*j,check)||check!=edge)continue;
            char buf[208];
            std::snprintf(buf,sizeof buf,
                R"({"edge":%llu,"from":%u,"to":%u,"srcHash":"%08x","dstHash":"%08x","flags":%u,"coeffMax":%s})",
                now,i,dst,hash,target.at<U>(0x3c),flags,gain);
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
        if(!read(base+0x9aea944,masks))return false;
        B n{};
        if(!read(base+0xa924088,mixer)||!mixer||!read(base+0x9af29f8,pool)||
           !pool.base||pool.count>2048||pool.stride<512||pool.stride>65536||
           !read(mixer+0x14,count)||!count||count>4096||
           !read(mixer+0x18,outputs)||!outputs||!read(mixer+0x28,inputs)||!inputs||
           !read(mixer+0x1540,n)||!read(mixer+0x1548,tick))return false;
        for(U i=0;i<n;i++){
            Block<16> t;
            if(!read(inputs+i*0x600+0x5f0,t))continue;
            U idx=t.at<H>(8);
            if(idx<pool.count&&t.at<U>(4)<65535&&t.at<H>(10)<4&&!(t.at<B>(12)&1))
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
        if(!read(f.id.node,src)||src.at<P>(0)!=base+0x65f4e20||
           src.at<P>(0x60)!=f.id.decoder||src.at<P>(0x70)!=f.id.clip||
           src.at<H>(0x68)!=f.id.bank||src.at<H>(0x6a)!=f.id.ord)return result;
        for(;first!=last;++first){
            auto& e=first->second;
            P input=inputs+e.i*0x600;
            Block<0x600> v;
            if(!read(input,v)||std::memcmp(v.bytes.data()+0x5f0,e.tail.bytes.data(),16)||
               src.at<H>(8+2*e.tail.at<H>(10))!=e.tail.at<U>(4))return {};
            U state=v.at<U>(0x5b0);
            if(state==0||state==3||state==4)continue;
            U routes=v.at<U>(0x234);
            P table=v.at<P>(0x240);
            if(!routes)continue;
            if(!table||routes>32||routes>v.at<U>(0x230))return {};
            Level level=measure(input,serial,f.ms,v.at<P>(0x5e0),v.at<U>(0x5e8),meters[e.i],read);
            U fx=0;
            for(U j=0;j<7;++j)if(v.at<B>(j*24+21))fx|=1u<<j;
            for(U j=0;j<routes;++j){
                Block<144> send,again;
                P address=table+j*144;
                if(!read(address,send))return {};
                U edge=send.at<H>(128)&32767;
                if(edge>=4096)return {};
                P link=base+0x9ac81c0+edge*32+24;
                U w{},check{};
                if(!read(link,w)||(w&65535)!=e.i)return {};
                Send a{};
                a.source=level;
                a.filter=filters(v,masks);
                a.alternate=alternateCandidate(v,masks);
                a.input=e.i;a.dest=(w>>16)&255;a.channels=1+((w>>24)&63);
                a.invert=(w&0x40000000)!=0;a.fx=fx;
                if(a.dest>=count||a.channels>16)return {};
                P bus=outputs+a.dest*0x820;
                Block<0x50> info;
                if(!read(bus+0x7d0,info)||info.at<U>(4)!=a.dest||
                   info.at<U>(0)!=a.channels)return {};
                a.hash=info.at<U>(64);a.mode=info.at<U>(40);
                a.contributors=info.at<U>(12);
                a.blocked=info.at<int>(20)<0;
                a.phaseClosed=info.at<B>(50)!=0;
                a.idle=info.at<B>(58)!=0;
                for(auto& name:buses){
                    H slot{};
                    if((a.hash==name.folded||a.hash==name.exact)&&
                       read(base+name.slot,slot)&&slot==a.dest)a.label=name.label;
                }
                a.meter=!a.blocked&&info.at<B>(54)==1&&info.at<B>(60)==1&&a.mode==1;
                for(U ch=0;ch<a.channels;++ch){
                    float g=send.at<float>(4*ch),p=send.at<float>(64+4*ch);
                    if(!std::isfinite(g)||!std::isfinite(p))return {};
                    if(std::abs(g-p)>1e-5f)a.ramping=true;
                    if(g<0||p<0)a.invert=true;
                    if(std::abs(g)>a.target)a.target=std::abs(g);
                    if(std::abs(p)>a.prior)a.prior=std::abs(p);
                    if(a.meter){
                        float peak{},rms{};
                        if(!read(bus+0x2d0+ch*4,peak)||!read(bus+0x90+ch*4,rms)||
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
            if(!read(input+0x5f0,lastTail)||lastTail!=e.tail||!read(input+0x240,lastTable)||
               lastTable!=table||!read(input+0x234,lastCount)||lastCount!=routes)return {};
        }
        P m{};
        U end{};
        Block<0x80> finalNode;
        if(!read(base+0xa924088,m)||m!=mixer||!read(mixer+0x1548,end)||end!=tick||
           !read(f.id.node,finalNode)||std::memcmp(src.bytes.data()+8,finalNode.bytes.data()+8,8)||
           std::memcmp(src.bytes.data()+0x60,finalNode.bytes.data()+0x60,24))return {};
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
