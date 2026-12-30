#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "dwrite_raster.hpp"
#include "perf_ring.hpp"
#include <vise.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <windows.h>
#pragma comment(lib,"gdi32.lib")

// DirectWrite and GDI rasterize off screen. VISE owns on-screen compositing.
namespace caption {
using lc::perf::HudStats;

// Use the same QPC-backed microsecond clock as the enclosing HUD timer.
// A null destination bypasses both the clock and the accumulator.
class HudStageTimer {
    lc::P* elapsed;
    lc::P start;
public:
    explicit HudStageTimer(lc::P* elapsed):elapsed(elapsed),start(elapsed?lc::diagnosticUs():0){}
    ~HudStageTimer(){if(elapsed)*elapsed+=lc::diagnosticUs()-start;}
    void next(lc::P* destination){
        if(!elapsed)return;
        const auto now=lc::diagnosticUs();
        *elapsed+=now-start;
        elapsed=destination;
        start=now;
    }
};

inline constexpr int weightStep(int value){
    return (std::clamp(value,400,800)+50)/100*100;
}
inline constexpr int normalizeSupersample(int value){
    return value==1||value==2||value==4?value:1;
}
struct Typeface {
    int slot{},weight=600,ink{};
    float outline=2.0f;
    std::array<wchar_t,LF_FACESIZE> family{};
    std::array<wchar_t,LF_FACESIZE> fallback{};
    int supersample=1;
    std::shared_ptr<const DWriteFonts> privateFonts;
    bool privateFontUnavailable{};
    bool operator==(const Typeface& other)const{
        return slot==other.slot&&weight==other.weight&&ink==other.ink&&outline==other.outline&&
               family==other.family&&fallback==other.fallback&&supersample==other.supersample;
    }
    bool sameRaster(const Typeface& other)const{
        return *this==other&&privateFonts==other.privateFonts&&privateFontUnavailable==other.privateFontUnavailable;
    }
};
inline constexpr std::array<uint32_t,8> palette{
    0xffffff,0xffedce,0xffd469,0xffaaa4,0xffb7dd,0xc7b6ff,0x8fdeff,0x89f4ce
};
inline int padding(float radius){return std::max(3,int(std::ceil(radius))+1);}
enum Language { Chinese, Original, Dual };
struct Anchor {
    bool custom{};
    int x=50,y=50,scale=100,align=VISE_TEXT_ALIGN_CENTER,backdrop=0;
    // A notification uses the game's own HUD notice surface. Keep this
    // separate from custom so old Display.ini files remain compatible.
    bool notification{};
    void mode(int choice){custom=choice==2;notification=choice==1;}
    Typeface type{};
    // Store manual geometry relative to the viewport. Keep sub-percent
    // precision so dragging one edge does not make the other edge jump.
    int widthBP{},xFine{};
    int opacity=100,nextScale=80,nextOpacity=65;
    int language=Chinese;
    bool rolling{};
    int overhead=0,overheadDistance=15,overheadScale=100;
    struct SubStyle {
        int scale=100,opacity=100,weight=600,ink{};
        float outline=2.f;
        bool operator==(const SubStyle&)const=default;
    };
    SubStyle originalStyle{85,85,600,0,2.f};
    SubStyle titleStyle{84,100,600,7,2.f};
    bool overheadOnly()const{return overhead==2;}
    int anchorX(float vw)const{return int(std::round(vw*(x*100+xFine)/10000.f));}
    int manualWidth(float vw)const{
        return std::clamp(int(std::round(vw*widthBP/10000.f)),48,int(vw));
    }
    int textLimit(float viewport)const{
        if(!widthBP)return std::clamp(int(viewport*.8f),100,1018);
        return manualWidth(viewport)-6-2*padding(type.outline);
    }
    void resize(float left,float right,float vw){
        widthBP=int(std::round((right-left)*10000/vw));
        int origin=int(std::round((left+(right-left)*align*.5f)*10000/vw));
        x=std::clamp((origin+50)/100,1,99);
        xFine=origin-100*x;
    }
    bool operator==(const Anchor&)const=default;
};
using Layout=std::array<Anchor,4>;
inline const Layout defaults{{{false,50,28},{false,50,45},{false,50,61},{false,50,74}}};
struct Box {float x{},y{},w{},h{};};
struct OverheadMotion {
    uint64_t token{},generation{},at{},epoch{},start{};
    uint32_t poolId{};
    float x{},y{},vx{},vy{},sampleX{},sampleY{},viewport{},screen{};

    float ax{},ay{},tvx{},tvy{},avgSampleDt{.033f},smoothDistanceCm{};
    uint64_t renderedAt{};
    float avoidOx{},avoidOy{};
    bool avoiding{};

    struct MotionStats {
        struct Series {
            uint64_t at{};
            float x{},y{},dx{},dy{},dtSum{},jerkSum{};
            unsigned intervals{},jerks{};
            bool hasDelta{};

            void record(uint64_t now,float px,float py){
                if(at&&now<=at)return;
                if(at){
                    const float nextDx=px-x,nextDy=py-y;
                    if(hasDelta){
                        jerkSum+=std::hypot(nextDx-dx,nextDy-dy);
                        ++jerks;
                    }
                    dx=nextDx;dy=nextDy;hasDelta=true;
                    dtSum+=float(now-at);
                    ++intervals;
                }
                at=now;x=px;y=py;
            }
            void breakHistory(){at=0;hasDelta=false;}
            static uint32_t mean(float sum,unsigned count){
                return count?uint32_t(std::round(std::min(sum/count,65535.f))):0;
            }
            uint32_t intervalMs()const{return mean(dtSum,intervals);}
            uint32_t jerkTenthPx()const{return mean(jerkSum*10.f,jerks);}
        };
        uint64_t since{};
        Series raw,draw;
    } stats;

    bool sameActor(const auto& slot)const{
        return token==slot.token&&generation==slot.generation&&poolId==slot.poolId;
    }
    bool continuousWith(const auto& slot,float vw,float vh)const{
        return sameActor(slot)&&epoch==slot.motionEpoch&&viewport==vw&&screen==vh&&
               slot.observedMs>=at&&slot.observedMs-at<=250&&
               std::hypot((slot.sx*vw-sampleX)/vw,(slot.sy*vh-sampleY)/vh)<=.2f;
    }

    void sample(const auto& slot,float vw,float vh,uint64_t now=0){
        const float sx=slot.sx*vw,sy=slot.sy*vh;
        if(!sameActor(slot))start=slot.observedMs;
        if(!continuousWith(slot,vw,vh)){
            x=ax=sampleX=sx;y=ay=sampleY=sy;
            vx=vy=tvx=tvy=0.f;
            avgSampleDt=.033f;
            smoothDistanceCm=float(slot.distanceCm);
            avoidOx=avoidOy=0.f;
            avoiding=false;
            renderedAt=now?now:slot.observedMs;
        }else if(slot.observedMs!=at){
            const float dt=std::max(float(slot.observedMs-at)*.001f,.004f);
            avgSampleDt=avgSampleDt*.8f+std::min(dt,.1f)*.2f;
            const float dead=std::max(2.f,3.8f*(vh/1440.f));
            const float ex=sx-ax,ey=sy-ay,ed=std::hypot(ex,ey);
            const float pull=ed>dead?(ed-dead)/ed:0.f;
            const float nax=ax+ex*pull,nay=ay+ey*pull;
            float rvx=(nax-ax)/dt,rvy=(nay-ay)/dt;
            const float cap=std::hypot(vw,vh)*1.2f,rsp=std::hypot(rvx,rvy);
            if(rsp>cap){rvx*=cap/rsp;rvy*=cap/rsp;}
            if(rsp<20.f||rvx*tvx+rvy*tvy<0.f){tvx*=.25f;tvy*=.25f;}
            const float va=1.f-std::exp(-dt/.055f);
            tvx+=(rvx-tvx)*va;tvy+=(rvy-tvy)*va;
            ax=nax;ay=nay;
            const float targetD=float(slot.distanceCm);
            const float dd=targetD-smoothDistanceCm;
            if(smoothDistanceCm<=0.f)smoothDistanceCm=targetD;
            else if(std::abs(dd)>20.f)
                smoothDistanceCm+=(dd-std::copysign(20.f,dd))*(1.f-std::exp(-dt/.18f));
            sampleX=sx;sampleY=sy;
        }
        token=slot.token;generation=slot.generation;poolId=slot.poolId;
        at=slot.observedMs;epoch=slot.motionEpoch;viewport=vw;screen=vh;
    }

    float advance(uint64_t now){
        if(!at)return 0.f;
        const auto tNow=now?now:at;
        const float rdt=renderInterval(tNow);
        renderedAt=tNow;
        if(rdt)integrate(tNow,rdt,x,y,vx,vy);
        return rdt;
    }
    bool settled()const{
        return !at||(std::hypot(vx,vy)<6.f&&std::hypot(tvx,tvy)<6.f&&std::hypot(ax-x,ay-y)<.5f);
    }
    std::pair<float,float> predict(uint64_t now,bool snapWhenStill=true)const{
        float px=x,py=y,dx=vx,dy=vy;
        const float dt=renderInterval(now);
        if(at&&dt)integrate(now,dt,px,py,dx,dy);
        if(at&&snapWhenStill&&settled()){px=std::round(px);py=std::round(py);}
        return {std::clamp(px,0.f,viewport),std::clamp(py,0.f,screen)};
    }
private:
    float renderInterval(uint64_t now)const{
        return renderedAt&&now>renderedAt?std::min(float(now-renderedAt)*.001f,.08f):0.f;
    }
    void integrate(uint64_t now,float dt,float& px,float& py,float& dx,float& dy)const{
        const float sp=std::hypot(tvx,tvy),w=std::min(10.f+.04f*sp,38.f);
        const float maxLead=std::min({.024f,avgSampleDt*.35f,.9f/w});
        const float age=now>at?std::min(float(now-at)*.001f,maxLead):0.f;
        const float lead=age*std::clamp((sp-40.f)/120.f,0.f,1.f);
        const float e=std::exp(-w*dt);
        const auto axis=[&](float anchor,float targetV,float& pos,float& vel){
            const float goal=anchor+targetV*lead;
            const float d=pos-goal,t=(vel+w*d)*dt;
            const float next=goal+(d+t)*e;
            vel=(vel-w*t)*e;
            // The newest measured anchor bounds speculative travel. Without
            // this bound, a dropped feed-forward term can pull a fast stop back.
            pos=std::clamp(next,std::min(pos,anchor),std::max(pos,anchor));
            if(pos!=next)vel=0.f;
        };
        axis(ax,tvx,px,dx);axis(ay,tvy,py,dy);
    }
};

struct OverheadPlacement {
    static constexpr float inset=6.f,gap=6.f;
    float vw,vh;
    const std::vector<Box>& occupied;

    Box reticle()const{return {vw*.45f,vh*.44f,vw*.10f,vh*.12f};}
    Box bottom()const{return {0,vh*.86f,vw,vh*.14f};}
    bool fits(float w,float h)const{return w<=vw-2*inset&&h<=vh-2*inset;}
    Box constrained(Box box)const{
        box.x=std::clamp(box.x,inset,vw-box.w-inset);
        box.y=std::clamp(box.y,inset,vh-box.h-inset);
        return box;
    }
    bool collides(Box box,float margin=0.f)const{
        const float separation=gap+margin;
        const auto overlaps=[&](const Box& other){
            return box.x<other.x+other.w+separation&&other.x<box.x+box.w+separation&&
                   box.y<other.y+other.h+separation&&other.y<box.y+box.h+separation;
        };
        return overlaps(reticle())||overlaps(bottom())||std::any_of(occupied.begin(),occupied.end(),overlaps);
    }
    bool usable(Box box)const{
        return box.x>=inset&&box.y>=inset&&box.x+box.w<=vw-inset&&box.y+box.h<=vh-inset&&
               !collides(box);
    }
    std::optional<Box> nearest(Box ideal)const;
};

inline std::optional<Box> OverheadPlacement::nearest(Box ideal)const{
    if(usable(ideal))return ideal;
    const auto [left,top,w,h]=ideal;
    const Box reticle=this->reticle(),bottom=this->bottom();
    const float dx=std::round(std::max(std::min(w+gap,160.f),96.f));
    const float dy=std::round(std::max(h+gap,64.f));
    std::optional<Box> result;
    float best=std::numeric_limits<float>::infinity();
    const std::array xs{left,left-dx,left+dx,std::floor(reticle.x-w-gap),std::ceil(reticle.x+reticle.w+gap)};
    const std::array ys{top,top-dy,top+dy,top-2*dy,std::floor(reticle.y-h-gap),
                        std::ceil(reticle.y+reticle.h+gap),std::floor(bottom.y-h-gap)};
    const auto xAt=[&](size_t i){
        if(i<xs.size())return xs[i];
        i-=xs.size();
        const auto& other=occupied[i/2];
        return i%2?std::ceil(other.x+other.w+gap):std::floor(other.x-w-gap);
    };
    const auto yAt=[&](size_t i){
        if(i<ys.size())return ys[i];
        i-=ys.size();
        const auto& other=occupied[i/2];
        return i%2?std::ceil(other.y+other.h+gap):std::floor(other.y-h-gap);
    };
    const size_t edges=2*occupied.size();
    for(size_t yi=0;yi<ys.size()+edges;++yi){
        const float yy=yAt(yi);
        if(yy<inset||yy+h>vh-inset)continue;
        for(size_t xi=0;xi<xs.size()+edges;++xi){
            const float xx=xAt(xi);
            const Box box{xx,yy,w,h};
            if(box.x<inset||box.x+w>vw-inset)continue;
            const float ox=xx-left,oy=yy-top,cost=ox*ox+oy*oy;
            if(cost>=best)continue;
            if(collides(box))continue;
            result=box;best=cost;
        }
    }
    return result;
}
inline std::optional<Box> overheadBox(float x,float y,float w,float h,float vw,float vh,
                                      const std::vector<Box>& occupied){
    const OverheadPlacement placement{vw,vh,occupied};
    if(x<0||x>vw||y<0||y>vh||!placement.fits(w,h))return {};
    return placement.nearest(placement.constrained({x-w/2,y-h-placement.gap,w,h}));
}

inline std::optional<Box> trackOverheadBox(const OverheadPlacement& placement,Box ideal,
                                          OverheadMotion& motion,float rdt){
    constexpr float hysteresis=8.f;
    const auto offset=[&](float ox,float oy){return Box{ideal.x+ox,ideal.y+oy,ideal.w,ideal.h};};
    auto target=placement.nearest(ideal);
    if(!target)return {};
    if(motion.avoiding&&placement.collides(ideal,hysteresis)){
        const Box sticky=placement.constrained(offset(motion.avoidOx,motion.avoidOy));
        const float cost=std::hypot(sticky.x-ideal.x,sticky.y-ideal.y);
        const float nearestCost=std::hypot(target->x-ideal.x,target->y-ideal.y);
        if(cost<=nearestCost+std::max(2*hysteresis,.5f*std::min(ideal.w,ideal.h))&&placement.usable(sticky))
            target=sticky;
    }
    const float targetOx=target->x-ideal.x,targetOy=target->y-ideal.y;
    motion.avoiding=std::hypot(targetOx,targetOy)>1.f;
    if(rdt>0.f){
        const float a=1.f-std::exp(-rdt/.045f);
        const float ox=std::lerp(motion.avoidOx,targetOx,a),oy=std::lerp(motion.avoidOy,targetOy,a);
        const Box interp=offset(ox,oy);
        if(placement.usable(interp)){
            motion.avoidOx=ox;motion.avoidOy=oy;
            return interp;
        }
    }
    motion.avoidOx=targetOx;motion.avoidOy=targetOy;
    return target;
}

inline Box place(const Anchor& a,float width,float height,float w,float h){
    float shrink=std::min({1.f,width/w,height/h});
    w*=shrink;h*=shrink;
    return {std::clamp(width*a.x/100.f-w*a.align/2.f,0.f,std::max(0.f,width-w)),
            std::clamp(height*a.y/100.f-h/2,0.f,std::max(0.f,height-h)),w,h};
}

// Size-checked prefix of vise_luau_ui_bridge_v1. The canvas operations
// predate their addition to the optional tail of vise_draw_api_v1.
struct CanvasApi {
    enum class Status { Pending, Missing, Available };
    using Query=int (VISE_CALL*)(void*,uint32_t);
    uint32_t size;
    void* ctx;
    void (VISE_CALL *widgets[20])();
    uint32_t (VISE_CALL *create)(void*,uint32_t,uint32_t);
    int (VISE_CALL *update)(void*,uint32_t,const uint8_t*,size_t,uint32_t);
    int (VISE_CALL *draw)(void*,uint32_t,float,float,float,float,float,float,float,float);
    void (VISE_CALL *destroy)(void*,uint32_t);
    bool valid()const{return size>=sizeof(CanvasApi)&&create&&update&&draw&&destroy;}
    static Status probeExport(Query query,CanvasApi& out){
        out={};
        if(!query)return Status::Missing;
        if(!query(&out,sizeof out))return Status::Pending;
        return out.valid()?Status::Available:Status::Missing;
    }
    static Status probe(HMODULE module,CanvasApi& out){
        if(!module)return Status::Pending;
        return probeExport(reinterpret_cast<Query>(GetProcAddress(module,"vise_core_get_ui_bridge")),out);
    }
    static Status resolve(CanvasApi& out){
        return probe(GetModuleHandleW(L"vise_core.dll"),out);
    }
};
static_assert(offsetof(CanvasApi,create)==176 && sizeof(CanvasApi)==208);

struct Line {
    uint64_t token{};
    std::wstring text;
    size_t prefix{};
    uint32_t rgb=0xffffff;
    std::wstring next;
    int opacity=100,nextScale=80,nextOpacity=65;
    uint32_t track{},station{},cue{};
    // Offsets point past the separator, so embedded newlines within either language are preserved.
    size_t originalAt{},nextOriginalAt{};
    bool music{};
    std::optional<Anchor::SubStyle> mainStyle,originalStyle,titleStyle;
    static float nextSize(float size,int scale){return std::max(.25f,size*scale/100.f);}
    bool hasTitle()const{return prefix&&prefix<text.size()&&text[prefix]==L'\n';}
    void applyStyles(const Anchor& anchor){
        if(anchor.language==Original)mainStyle=anchor.originalStyle;
        if(originalAt||nextOriginalAt)originalStyle=anchor.originalStyle;
        if(music&&hasTitle())titleStyle=anchor.titleStyle;
    }
    float mainAlpha()const{return mainStyle||(originalAt&&originalStyle)||titleStyle?1.f:opacity*.01f;}
    float nextAlpha()const{
        return nextOpacity*.01f*(music&&originalStyle&&!mainStyle&&!nextOriginalAt?opacity*.01f:1.f);
    }
    bool samePixels(const Line& other)const{
        return text==other.text&&prefix==other.prefix&&rgb==other.rgb&&next==other.next&&
            nextScale==other.nextScale&&originalAt==other.originalAt&&nextOriginalAt==other.nextOriginalAt&&
            mainStyle==other.mainStyle&&originalStyle==other.originalStyle&&titleStyle==other.titleStyle&&
            (!(originalAt||nextOriginalAt||titleStyle)||mainStyle||opacity==other.opacity);
    }
    bool operator==(const Line&)const=default;
};
struct RasterPixels {
    std::vector<uint8_t> mask;
    std::vector<uint16_t> grid;
    int maskStride{},maskHeight{},maskPad{};
    struct Tap {int offset;unsigned opacity,distance;};
    std::vector<Tap> taps;
    int tapStride{};
    float tapRadius=-1;
    struct Span {int first,last;};
    std::vector<Span> spans;

    void compose(const uint32_t* src,int srcPitch,int ss,int w,int h,float radius,int pad,
                 size_t prefix,uint32_t rgb,const Typeface& type,std::vector<uint8_t>& rgba,
                 HudStageTimer& stage,HudStats* stats){
        // Coverage is grayscale, not LCD subpixels. Keep a separate color
        // tag for the speaker. Reduce to a half-pixel grid before weighting.
        const int step=(weightStep(type.weight)-400)/100;
        const int stride=w+2*pad;
        const size_t maskSize=size_t(stride)*(h+2*pad);
        if(mask.size()<maskSize)mask.resize(maskSize);
        if(stride!=maskStride||h!=maskHeight||pad!=maskPad){
            // The sampling loops overwrite the interior. Clear the guard
            // bands when a different geometry maps old ink into them.
            const int border=pad+1;
            std::fill_n(mask.data(),size_t(border)*stride,0);
            for(int y=border;y<h+pad-1;++y){
                auto* row=mask.data()+size_t(y)*stride;
                std::fill_n(row,border,0);
                std::fill_n(row+stride-border,border,0);
            }
            std::fill_n(mask.data()+size_t(h+pad-1)*stride,size_t(border)*stride,0);
            maskStride=stride;maskHeight=h;maskPad=pad;
        }
        rgba.resize(size_t(w)*h*4);
        if(ss==1){
            // Work directly in output pixels. Weight expansion uses at most
            // half of the neighboring pixel's additional coverage.
            for(int y=1;y<h-1;++y)for(int x=1;x<w-1;++x){
                const auto p=src+size_t(srcPitch)*y+x;
                const auto base=*p&0xff00ff;
                auto strongest=base;
                if(step)for(int d:{-1,1,-srcPitch,srcPitch})
                    if((p[d]&0xff0000)>(strongest&0xff0000))strongest=p[d]&0xff00ff;
                const auto ink=(base>>16)*(8-step)+(strongest>>16)*step;
                mask[(y+pad)*stride+x+pad]=uint8_t((ink+4)/8);
                rgba[4*(y*w+x)]=uint8_t(prefix&&ink&&!((base?base:strongest)&255));
            }
        }else{
            const int pitch=2*w;
            const size_t gridSize=size_t(pitch)*2*h;
            if(grid.size()<gridSize)grid.resize(gridSize);
            for(int y=0;y<2*h;++y)for(int x=0;x<pitch;++x){
                unsigned sum;
                if(ss==4){
                    auto p=src+size_t(srcPitch)*2*y+2*x;
                    sum=((p[0]&0xff00ff)+(p[1]&0xff00ff)+(p[srcPitch]&0xff00ff)+(p[srcPitch+1]&0xff00ff));
                }else sum=(src[size_t(srcPitch)*y+x]&0xff00ff)*4;
                grid[y*pitch+x]=uint16_t(((sum>>16)+2)/4+((sum&0xffff)?256:0));
            }
            // Expand Regular by up to half a pixel in the half-pixel grid.
            for(int y=1;y<h-1;++y)for(int x=1;x<w-1;++x){
                const auto samples=grid.data()+2*y*pitch+2*x;
                unsigned sum=0,bodyInk=0;
                for(int offset:{0,1,pitch,pitch+1}){
                    auto p=samples+offset;
                    int strongest=*p;
                    if(step)for(int d:{-1,1,-pitch,pitch})
                        if((p[d]&255)>(strongest&255))strongest=p[d];
                    int ink=(*p&255)*(4-step)+(strongest&255)*step;
                    sum+=ink;
                    if((*p?*p:strongest)&256)bodyInk+=ink;
                }
                mask[(y+pad)*stride+x+pad]=uint8_t((sum+8)/16);
                rgba[4*(y*w+x)]=uint8_t(prefix&&bodyInk*2<sum);
            }
        }
        if(stats)stage.next(&stats->outlineUs);
        outline(w,h,radius,pad,rgba,rgb,palette.at(type.ink));
    }

    void outline(int w,int h,float radius,int pad,std::vector<uint8_t>& rgba,uint32_t rgb,uint32_t body){
        const int stride=w+2*pad;
        if(tapStride!=stride||tapRadius!=radius){
            taps.clear();
            tapStride=stride;tapRadius=radius;
            if(radius>0)for(int dy=1-pad;dy<pad;++dy)for(int dx=1-pad;dx<pad;++dx){
                if(!dx&&!dy)continue;
                float coverage=std::clamp(1+radius-std::sqrt(float(dx*dx+dy*dy)),0.f,1.f);
                if(coverage>0)
                    taps.push_back({dy*stride+dx,unsigned(std::lround(255*coverage)),unsigned(dx*dx+dy*dy)});
            }
            // Try the nearby opaque taps first to reach the saturation exit.
            std::sort(taps.begin(),taps.end(),[](Tap a,Tap b){return a.distance<b.distance;});
        }
        spans.resize(h);
        for(int y=0;y<h;++y){
            const auto* row=mask.data()+(y+pad)*stride+pad;
            const auto* first=std::find_if(row,row+w,[](uint8_t c){return c!=0;});
            int last=w;
            while(last>first-row&&!row[last-1])--last;
            spans[y]={int(first-row),last};
        }
        const int reach=taps.empty()?0:int(std::ceil(radius));
        for(int y=0;y<h;++y){
            int left=w,right=0;
            for(int ny=std::max(0,y-reach);ny<std::min(h,y+reach+1);++ny){
                const auto [first,last]=spans[ny];
                if(first==last)continue;
                left=std::min(left,std::max(0,first-reach));
                right=std::max(right,std::min(w,last+reach));
            }
            auto out=rgba.data()+size_t(y)*w*4;
            std::fill_n(out,left*4,0);
            if(left>=right)continue;
            const auto* p=mask.data()+(y+pad)*stride+pad+left;
            out+=left*4;
            for(int x=left;x<right;++x,++p,out+=4){
                const int c=*p;
                const uint32_t tint=c&&*out?rgb:body;
                if(c==255){
                    out[0]=uint8_t(tint>>16);
                    out[1]=uint8_t(tint>>8);
                    out[2]=uint8_t(tint);
                    out[3]=255;
                    continue;
                }
                unsigned shadow=0;
                for(auto tap:taps){
                    shadow=std::max(shadow,p[tap.offset]*tap.opacity);
                    if(shadow==255*255)break;
                }
                shadow=(shadow+127)/255;
                if(!c){
                    out[0]=out[1]=out[2]=0;
                    out[3]=uint8_t(shadow);
                    continue;
                }
                // Gentle S curve preserves faint diagonal pixels at both ends.
                const unsigned ink=c+(c-128)*c*(255-c)/98304;
                const unsigned alpha=ink+(255-ink)*shadow/255;
                const unsigned value=alpha?ink*255/alpha:0;
                out[0]=uint8_t(value*((tint>>16)&255)/255);
                out[1]=uint8_t(value*((tint>>8)&255)/255);
                out[2]=uint8_t(value*(tint&255)/255);
                out[3]=uint8_t(alpha);
            }
            std::fill_n(out,(w-right)*4,0);
        }
    }
};

struct Bitmap {
    static int breakAt(const wchar_t* text,int fit,int length){
        // GDI returns a count of UTF-16 code units. Never wrap inside a pair,
        // even when a closing mark moves the boundary back by one character.
        auto previous=[&](int end){
            return end-(end>=2&&IS_LOW_SURROGATE(text[end-1])&&IS_HIGH_SURROGATE(text[end-2])?2:1);
        };
        int count=std::max(1,fit);
        if(count>=length)return length;
        if(IS_HIGH_SURROGATE(text[count-1])&&IS_LOW_SURROGATE(text[count]))count+=count==1?1:-1;
        if(count==length)return count;
        auto word=[](wchar_t c){return c<128&&iswalnum(c);};
        int fallback=0;
        for(int cut=count;cut>0;cut=previous(cut)){
            if(wcschr(L"，。、！？：；”》）…】,.!?:;)]",text[cut])||wcschr(L"（《“【([",text[cut-1]))continue;
            if(!word(text[cut])||!word(text[cut-1]))return cut;
            if(!fallback)fallback=cut;
        }
        return fallback?fallback:count; // Even an unbroken word must advance.
    }
    static constexpr size_t maxFonts=16;
    static constexpr size_t maxDibBytes=rasterByteLimit;
    struct Dib {
        HBITMAP image{};
        void* bits{};
        int w{},h{},stride{}; // 32-bit pixels per row
        ~Dib(){clear();}
        void clear(){
            if(image)DeleteObject(image);
            image=nullptr;bits=nullptr;w=h=stride=0;
        }
        bool ensure(HDC dc,int width,int height){
            if(image&&w>=width&&h>=height)return true;
            const int wider=std::max(w,width),taller=std::max(h,height);
            if(size_t(wider)*taller*sizeof(uint32_t)<=maxDibBytes){
                width=wider;height=taller;
            }
            clear();
            BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth=width;bi.bmiHeader.biHeight=-height;bi.bmiHeader.biPlanes=1;
            bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
            image=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
            if(!image||!bits){clear();return false;}
            w=stride=width;h=height;
            return true;
        }
    } dib;
    bool tooWide{};
    explicit Bitmap(IDWriteFactory3* factory=DWriteFonts::factory()):dwriteFactory(factory){}
    int actualSupersample()const{return realizedSamples;}
    Bitmap(const Bitmap&)=delete;
    Bitmap& operator=(const Bitmap&)=delete;
    ~Bitmap(){clear();}
    void clear(){
        realizedSamples=0;
        // Selection guards restore the stock objects before this can run.
        dib.clear();
        for(auto& entry:fonts){
            if(entry.font)DeleteObject(entry.font);
            entry={};
        }
        if(dc)DeleteDC(dc);
        dc=nullptr;owner=0;nextFont=0;family={};fallback={};supersample=1;tooWide=false;
    }
private:
    friend struct BitmapTest;
    IDWriteFactory3* dwriteFactory;
    DWriteRaster direct;
    RasterPixels pixels;
    int realizedSamples{};
    HDC dc{};
    DWORD owner{};
    // A change in either candidate or the requested sampling clears the font cache.
    std::array<wchar_t,LF_FACESIZE> family{},fallback{};
    int supersample=1;
    struct Run { size_t at;int count,width; };
    std::vector<Run> runs;
    struct FontEntry {int height{};HFONT font{};};
    std::array<FontEntry,maxFonts> fonts{};
    size_t nextFont{};
    struct Selection {
        HDC dc;
        HGDIOBJ old;
        Selection(HDC target,HGDIOBJ object):dc(target),old(SelectObject(target,object)){}
        ~Selection(){if(old)SelectObject(dc,old);}
    };
    HFONT findFont(int height){
        for(const auto& entry:fonts)if(entry.font&&entry.height==height)return entry.font;
        // Native mode delegates text to the game. For custom positions use a
        // locally installed Chinese face, never the Latin-only HUD atlas.
        for(const wchar_t* name:{std::as_const(family).data(),std::as_const(fallback).data(),
                                 L"Microsoft YaHei UI",L"Microsoft YaHei",L"Noto Sans SC"}){
            if(!*name)continue;
            auto font=CreateFontW(-height,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                OUT_TT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,name);
            if(!font)continue;
            if(verified(font,name)){
                auto& entry=fonts[nextFont];
                if(entry.font)DeleteObject(entry.font);
                entry={height,font};
                nextFont=(nextFont+1)%fonts.size();
                return font;
            }
            DeleteObject(font);
        }
        return nullptr;
    }
    bool verified(HFONT font,const wchar_t* name)const{
        Selection selected(dc,font);
        if(!selected.old)return false;
        wchar_t actual[LF_FACESIZE]{};
        GetTextFaceW(dc,LF_FACESIZE,actual);
        // Missing fonts can silently resolve to an unrelated Chinese font.
        bool exact=!_wcsicmp(name,actual)||
            (!_wcsicmp(name,L"SimSun")&&!wcscmp(actual,L"宋体"))||
            (!_wcsicmp(name,L"Microsoft YaHei UI")&&!wcscmp(actual,L"微软雅黑 UI"))||
            (!_wcsicmp(name,L"Microsoft YaHei")&&!wcscmp(actual,L"微软雅黑"));
        WORD glyphs[2]{};
        return exact&&GetGlyphIndicesW(dc,L"路语",2,glyphs,GGI_MARK_NONEXISTING_GLYPHS)==2&&
            glyphs[0]!=0xffff&&glyphs[1]!=0xffff;
    }
public:
    bool render(const std::wstring& text,float px,int limit,int align,int& w,int& h,std::vector<uint8_t>& rgba,
                size_t prefix=0,uint32_t rgb=0xffffff,const Typeface& type={},HudStats* stats=nullptr){
        if(renderDirect(text,px,limit,align,w,h,rgba,prefix,rgb,type,stats))return true;
        w=h=0;
        return renderGdi(text,px,limit,align,w,h,rgba,prefix,rgb,type,stats);
    }
    bool renderDirect(const std::wstring& text,float px,int limit,int align,int& w,int& h,
                      std::vector<uint8_t>& rgba,size_t prefix,uint32_t rgb,const Typeface& type,
                      HudStats* stats=nullptr){
        tooWide=false;
        realizedSamples=0;
        if(!dwriteFactory||type.privateFontUnavailable||limit<=0||text.empty())return false;
        prefix=rasterPrefix(text,prefix);
        const float radius=std::clamp(type.outline,0.f,6.f)*std::min(1.f,px/12.f);
        const int pad=padding(radius);
        HudStageTimer stage{stats?&stats->layoutUs:nullptr};
        if(!direct.layout(*dwriteFactory,text,px,limit,align,prefix,type.family.data(),type.slot,
                          type.privateFonts.get(),pad,w,h,tooWide))return false;
        int ss=normalizeSupersample(type.supersample);
        while(ss>1&&size_t(w)*h*ss*ss>maxDibBytes/sizeof(uint32_t))ss/=2;
        if(h>1024||size_t(w)*h*ss*ss>maxDibBytes/sizeof(uint32_t)){
            direct.discardLayout();
            return false;
        }
        if(stats)stage.next(&stats->gdiUs);
        if(!direct.draw(*dwriteFactory,w,h,ss))return false;
        if(stats)stage.next(&stats->downsampleUs);
        realizedSamples=ss;
        pixels.compose(direct.pixels(),direct.stride(),ss,w,h,radius,pad,prefix,rgb,type,rgba,stage,stats);
        return true;
    }
    bool renderGdi(const std::wstring& text,float px,int limit,int align,int& w,int& h,std::vector<uint8_t>& rgba,
                size_t prefix=0,uint32_t rgb=0xffffff,const Typeface& type={},HudStats* stats=nullptr){
        tooWide=false;
        realizedSamples=0;
        if(limit<=0||text.empty())return false;
        prefix=rasterPrefix(text,prefix);
        const DWORD thread=GetCurrentThreadId();
        const int requested=normalizeSupersample(type.supersample);
        if(dc&&(owner!=thread||family!=type.family||fallback!=type.fallback||supersample!=requested))clear();
        if(!dc){
            dc=CreateCompatibleDC(nullptr);
            if(!dc)return false;
            owner=thread;family=type.family;fallback=type.fallback;supersample=requested;
        }
        const float radius=std::clamp(type.outline,0.f,6.f)*std::min(1.f,px/12.f);
        const int pad=padding(radius);
        HudStageTimer stage{stats?&stats->layoutUs:nullptr};
        int ss=requested,lineHeight{};
        std::optional<Selection> selectedFont;
        for(;;ss/=2){
            auto font=findFont(std::max(1,int(ss*px)));
            if(!font)return false;
            selectedFont.emplace(dc,font);
            if(!selectedFont->old)return false;
            // Measure with the actual font for each tier. Wrap the whole
            // sentence before splitting out the speaker's name.
            TEXTMETRICW metrics{};
            if(!GetTextMetricsW(dc,&metrics))return false;
            int longest=0;
            runs.clear();
            for(size_t at=0;at<text.size();){
                size_t stop=std::min(text.size(),text.find(L'\n',at));
                int count=0;SIZE extent{};
                if(stop>at){
                    if(!GetTextExtentExPointW(dc,text.data()+at,int(stop-at),ss*limit,&count,nullptr,&extent))return false;
                    count=breakAt(text.data()+at,count,int(stop-at));
                    if(!GetTextExtentPoint32W(dc,text.data()+at,count,&extent))return false;
                }
                longest=std::max(longest,int(extent.cx));
                runs.push_back({at,count,int(extent.cx)});
                at+=count;
                while(at<stop&&text[at]==L' ')++at;
                if(at==stop)++at;
            }
            w=std::max((longest+ss-1)/ss+2*pad,8);
            lineHeight=(metrics.tmHeight+ss-1)/ss;
            h=int(runs.size())*lineHeight+2*pad;
            tooWide=longest>ss*limit;
            if(size_t(ss)*w*h<=maxDibBytes/sizeof(uint32_t)/ss)break;
            if(ss==1)return false;
            selectedFont.reset();
        }
        if(h>1024||tooWide)return false;
        if(stats)stage.next(&stats->gdiUs);
        const int dibW=ss*w,dibH=ss*h;
        auto& surface=dib;
        if(!surface.ensure(dc,dibW,dibH))return false;
        Selection selectedImage(dc,surface.image);
        if(!selectedImage.old)return false;
        RECT full{0,0,dibW,dibH};FillRect(dc,&full,(HBRUSH)GetStockObject(BLACK_BRUSH));
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));
        int baseline=ss*pad;
        for(auto [at,n,advance]:runs){
            int x=ss*pad+(ss*(w-2*pad)-advance)*align/2;
            int lead=at<prefix?std::min(n,int(prefix-at)):0;
            if(lead){
                // Red marks the prefix in this private coverage mask.
                SetTextColor(dc,RGB(255,0,0));
                SIZE size{};
                if(!TextOutW(dc,x,baseline,text.data()+at,lead))return false;
                if(stats)stage.next(&stats->layoutUs);
                if(!GetTextExtentPoint32W(dc,text.data()+at,lead,&size))return false;
                if(stats)stage.next(&stats->gdiUs);
                x+=size.cx;
            }
            SetTextColor(dc,RGB(255,255,255));
            if(n>lead&&!TextOutW(dc,x,baseline,text.data()+at+lead,n-lead))return false;
            baseline+=ss*lineHeight;
        }
        GdiFlush();
        if(stats)stage.next(&stats->downsampleUs);
        realizedSamples=ss;
        pixels.compose(static_cast<const uint32_t*>(surface.bits),surface.stride,ss,w,h,
                       radius,pad,prefix,rgb,type,rgba,stage,stats);
        return true;
    }
};

// Absolute coordinates let a continuing sentence keep its place even when
// another sentence above it expires. Only new arrivals compete for free space.
struct Seat {uint64_t token;int top,height,left{},width{};};
inline bool arrange(std::vector<Seat>& seats,const std::vector<Seat>& old,int center,int screen){
    std::vector<Seat> used;
    for(auto& seat:seats){
        for(auto& prev:old)if(prev.token==seat.token&&prev.height==seat.height){
            seat.top=prev.top;used.push_back(seat);break;
        }
    }
    int total=0;
    for(auto& seat:seats)total+=seat.height;
    int room=std::min(screen,1024);
    if(total>room)return false;
    for(auto& seat:seats)if(seat.top<0){
        std::sort(used.begin(),used.end(),[](auto& a,auto& b){return a.top<b.top;});
        int low=0,high=screen;
        if(!used.empty()){
            low=std::max(low,used.back().top+used.back().height-room);
            high=std::min(high,used.front().top+room);
        }
        int preferred=center-seat.height/2;
        auto consider=[&](int end){
            if(end-low<seat.height)return;
            int y=std::clamp(preferred,low,end-seat.height);
            if(seat.top<0||std::abs(y-preferred)<=std::abs(seat.top-preferred))seat.top=y;
        };
        for(auto& busy:used){consider(busy.top);low=busy.top+busy.height;}
        consider(high);
        if(seat.top<0){
            // Fragmented space or a screen edge: compact only when unavoidable.
            int y=std::clamp(center-total/2,0,screen-total);
            for(auto& item:seats){item.top=y;y+=item.height;}
            break;
        }
        used.push_back(seat);
    }
    return true;
}

// Only custom lanes participate. Keep a displaced line at the same offset
// until it finishes; editing always shows the player's original anchors.
inline int avoidOverlap(Box box,int screen,const std::vector<Box>& occupied,int preferred){
    int best=0,cost=INT_MAX;
    auto tryTop=[&](int top){
        if(top<0||top+box.h>screen)return;
        for(auto b:occupied)if(box.x<b.x+b.w+6&&box.x+box.w+6>b.x&&
            top<b.y+b.h+4&&top+box.h+4>b.y)return;
        int d=std::abs(top-int(box.y)-preferred);
        if(d<cost){best=top-int(box.y);cost=d;}
    };
    tryTop(int(box.y)+preferred);tryTop(int(box.y));
    for(auto b:occupied){
        tryTop(int(b.y-box.h)-4);
        tryTop(int(b.y+b.h)+4);
    }
    return best;
}
struct CanvasPacking {
    std::vector<uint8_t> padded,tile;
    struct Region {int x,y,w,h;};
    std::vector<Region> written;
    int width{},height{};

    void prepare(int w,int h){
        if(w!=width||h!=height){
            padded.assign(size_t(w)*h*4,0);
            width=w;height=h;
        }else for(auto [x,y,rw,rh]:written){
            for(int row=y;row<y+rh;++row)
                std::fill_n(padded.data()+(size_t(row)*width+x)*4,rw*4,0);
        }
        written.clear();
    }

    void copy(const uint8_t* source,int x,int y,int w,int h){
        for(int row=0;row<h;++row)
            std::copy_n(source+size_t(row)*w*4,w*4,padded.data()+(size_t(y+row)*width+x)*4);
        written.push_back({x,y,w,h});
    }
};

struct Texture {
    uint32_t id{};
    std::vector<uint32_t> tiles; // Additional horizontal canvases for wide rows.
    int capacityW{},capacityH{};

    void clear(const CanvasApi& api){
        if(id)api.destroy(api.ctx,id);
        for(auto tile:tiles)api.destroy(api.ctx,tile);
        tiles.clear();
        id=0;capacityW=capacityH=0;
    }
    std::pair<int,int> capacity(int w,int h)const{
        int cw=std::max(capacityW,(w+255)/256*256);
        if(capacityW>1024&&w<=capacityW-1024)cw=(w+255)/256*256;
        return {cw,std::max(capacityH,(h+127)/128*128)};
    }
    bool upload(const CanvasApi& api,CanvasPacking& packing,int cw,int ch){
        // VISE accepts up to 1024 px per texture. Split after shaping and wrapping.
        const bool grow=!id||cw!=capacityW||ch!=capacityH;
        if(grow)clear(api);
        for(int start=0;start<cw;start+=1024){
            const int span=std::min(1024,cw-start);
            uint32_t target=grow?api.create(api.ctx,span,ch):(start?tiles[start/1024-1]:id);
            if(!target){clear(api);return false;}
            if(grow){
                if(start)tiles.push_back(target);
                else id=target;
            }
            const uint8_t* data=packing.padded.data();
            if(cw>1024){
                auto& tile=packing.tile;
                const size_t bytes=size_t(span)*ch*4;
                if(tile.size()<bytes)tile.resize(bytes);
                for(int y=0;y<ch;++y)
                    std::copy_n(data+(y*cw+start)*4,span*4,tile.data()+y*span*4);
                data=tile.data();
            }
            if(!api.update(api.ctx,target,data,size_t(span)*ch*4,span*4)){
                clear(api);return false;
            }
        }
        capacityW=cw;capacityH=ch;
        return true;
    }
    bool draw(const CanvasApi& api,int width,float x,float y,float alpha,float sx=1,float sy=1)const{
        for(int start=0;start<width;start+=1024){
            auto target=start?tiles[start/1024-1]:id;
            if(!api.draw(api.ctx,target,x+start*sx,y,std::min(1024,capacityW-start)*sx,
                         capacityH*sy,1,1,1,alpha))return false;
        }
        return true;
    }
};

struct Timing {
    static constexpr uint64_t fadeInMs=70,fadeOutMs=100,minFadeMs=400,moveMs=180;
    uint64_t token{},start{},until{};
    bool firstFrame{};
    float alpha(uint64_t now)const{
        if(now>=until)return 0;
        if(until<=start||until-start<minFadeMs)return 1;
        // Start at readable contrast, even on the first HUD frame.
        constexpr float readable=.65f;
        const auto age=now>start?now-start:0;
        if(age<fadeInMs)return std::lerp(readable,1.f,float(age)/fadeInMs);
        return std::clamp(float(until-now)/fadeOutMs,firstFrame?readable:0.f,1.f);
    }
    float overheadAlpha(uint64_t now)const{
        if(now>=until)return 0;
        const auto duration=until>start?until-start:1;
        const auto age=now>start?now-start:0;
        const auto ease=[](float t){t=std::min(t,1.f);return t*t*(3-2*t);};
        const auto half=std::max(uint64_t{1},duration/2);
        return std::lerp(.65f,1.f,ease(float(age)/std::min(half,uint64_t{140})))*
               ease(float(until-now)/std::min(half,fadeOutMs));
    }
};

struct Layer : Texture {
    int shift{};
    int width{},height{},wrap{},align{};
    float pixels{};
    int center{},screen{},anchorX{},viewport{};
    std::vector<Line> cached;
    struct Image {int w{},h{};std::vector<uint8_t> data;int mainHeight{};};
    struct RasterResult {
        std::shared_ptr<Image> image;
        bool tooWide{};
    };
    struct RasterSource {
        virtual std::optional<RasterResult> get(const Line&,float,int,int,const Typeface&)=0;
        virtual ~RasterSource()=default;
    };
    struct RowTexture {
        Texture main,next;
        std::shared_ptr<Image> raster;
        void clear(const CanvasApi& api){main.clear(api);next.clear(api);raster.reset();}
        bool upload(const CanvasApi& api,const std::shared_ptr<Image>& image,CanvasPacking& packing,HudStats* stats){
            if(raster==image)return true;
            HudStageTimer timer{stats?&stats->uploadUs:nullptr};
            auto write=[&](Texture& texture,int top,int h){
                if(!h){texture.clear(api);return true;}
                auto [cw,ch]=texture.capacity(image->w,h);
                packing.prepare(cw,ch);
                packing.copy(image->data.data()+size_t(top)*image->w*4,0,0,image->w,h);
                return texture.upload(api,packing,cw,ch);
            };
            if(!write(main,0,image->mainHeight)||!write(next,image->mainHeight,image->h-image->mainHeight)){
                clear(api);return false;
            }
            raster=image;
            return true;
        }
    };
    std::vector<RowTexture> parts;
    std::vector<Timing> priorTiming;
    std::vector<int> moveFrom;
    uint64_t moveStarted{},moveUntil{};
    std::optional<int> presentedLanguage;
    uint64_t presentedAt{};

    bool hasTexture()const{return id||!parts.empty();}
    void stopMotion(){priorTiming.clear();moveFrom.clear();}
    void forgetPresentation(){stopMotion();presentedLanguage.reset();}
    int topAt(size_t i,uint64_t now)const{
        if(i>=moveFrom.size()||now>=moveUntil)return seats[i].top;
        if(now<=moveStarted)return moveFrom[i];
        float t=float(now-moveStarted)/float(moveUntil-moveStarted);
        t=t*t*(3-2*t);
        return int(std::lround(std::lerp(float(moveFrom[i]),float(seats[i].top),t)));
    }
    static RasterResult rasterize(Bitmap& bitmap,const Line& line,float size,int limit,int justify,
                                  const Typeface& type,HudStats* stats){
        std::array<Image,5> bands;
        int count=0;
        auto band=[&](const std::wstring& text,float px,size_t prefix,uint32_t rgb,
                      const std::optional<Anchor::SubStyle>& style,int opacity){
            auto& dest=bands[count++];
            std::optional<Typeface> font;
            int width=limit;
            if(style){
                px=Line::nextSize(px,style->scale);
                font=type;
                font->weight=style->weight;font->ink=style->ink;font->outline=style->outline;
                width-=2*std::max(0,padding(font->outline)-padding(type.outline));
                opacity=style->opacity;
            }
            if(!bitmap.render(text,px,width,justify,dest.w,dest.h,dest.data,prefix,rgb,font?*font:type,stats))
                return !bitmap.tooWide&&dest.h>1024;
            // The fill and outline already share a straight-alpha pixel.
            if(opacity!=100)for(size_t i=3;i<dest.data.size();i+=4)
                dest.data[i]=uint8_t((dest.data[i]*opacity+50)/100);
            return true;
        };
        auto body=[&](const std::wstring& text,float px,size_t prefix,uint32_t rgb,
                      size_t originalAt,bool bakeOpacity){
            if(line.originalStyle&&originalAt&&originalAt<text.size()){
                if(originalAt>1&&!band(text.substr(0,originalAt-1),px,prefix,rgb,line.mainStyle,line.opacity))
                    return false;
                return band(text.substr(originalAt),px,0,0xffffff,line.originalStyle,100);
            }
            return band(text,px,prefix,rgb,line.mainStyle,bakeOpacity?line.opacity:100);
        };
        if(line.titleStyle){
            if(!band(line.text.substr(0,line.prefix),size,0,0xffffff,line.titleStyle,100))
                return {{},bitmap.tooWide};
            const size_t start=line.prefix+1;
            if(!body(line.text.substr(start),size,0,0xffffff,
                     line.originalAt>start?line.originalAt-start:0,true))return {{},bitmap.tooWide};
        }else if(!body(line.text,size,line.prefix,line.rgb,line.originalAt,false))
            return {{},bitmap.tooWide};
        const int mainCount=count;
        if(!line.next.empty()&&!body(line.next,Line::nextSize(size,line.nextScale),0,0xffffff,line.nextOriginalAt,false))
            return {{},bitmap.tooWide};
        auto image=std::make_shared<Image>();
        auto& fresh=*image;
        if(count==1){
            fresh=std::move(bands.front());
            fresh.mainHeight=fresh.h;
            return {std::move(image)};
        }
        for(int i=0;i<count;i++){
            fresh.w=std::max(fresh.w,bands[i].w);
            fresh.h+=bands[i].h;
            if(i<mainCount)fresh.mainHeight+=bands[i].h;
        }
        if(fresh.h<=1024){
            fresh.data.resize(size_t(fresh.w)*fresh.h*4);
            int top=0;
            for(int i=0;i<count;i++){
                const auto& part=bands[i];
                int left=(fresh.w-part.w)*justify/2;
                for(int y=0;y<part.h;y++)
                    std::copy_n(part.data.data()+size_t(y)*part.w*4,part.w*4,
                                fresh.data.data()+(size_t(top+y)*fresh.w+left)*4);
                top+=part.h;
            }
        }
        return {std::move(image)};
    }
    // Only retain active rows of the last successful upload. A new NPC or
    // a layout drag can reuse unchanged glyphs without rerasterizing them.
    std::vector<std::shared_ptr<Image>> rasters;
    float rasterSize{};
    Typeface rendered;
    std::vector<Seat> seats;
    std::unique_ptr<Bitmap> bitmap;
    CanvasPacking packing;
    void invalidateFont(){
        bitmap.reset();
        rasters.clear();
        for(auto& part:parts)part.raster.reset();
        rasterSize=0;
    }
    void clearTexture(const CanvasApi& api){
        Texture::clear(api);
        for(auto& part:parts)part.clear(api);
        parts.clear();cached.clear();rasters.clear();
    }
    void clear(const CanvasApi& api){
        clearTexture(api);
        invalidateFont();
        packing={};
        forgetPresentation();
    }
    bool upload(const CanvasApi& api,const std::vector<Line>& lines,float px,int limit,int justify,int cy,int vh,int cx,int vw,
                const Typeface& type={},bool separate=false,bool compact=false,bool* exactLayoutFailed=nullptr,
                HudStats* stats=nullptr,RasterSource* source=nullptr,bool* waiting=nullptr,
                std::vector<size_t>* readyRows=nullptr){
        std::vector<std::shared_ptr<Image>> images(lines.size());
        std::vector<Seat> next;
        int w=0,h=0;
        int room=std::min(vh,1024);
        float size=px;
        for(;;){
            next.clear();w=h=0;
            if(readyRows)readyRows->clear();
            bool tooWide=false,pending=false,failed=false;
            for(size_t i=0;i<lines.size();++i){
                const auto& line=lines[i];
                images[i].reset();
                if(size==rasterSize&&type.sameRaster(rendered)&&wrap==limit&&align==justify){
                    auto match=std::find_if(cached.begin(),cached.end(),[&](const Line& old){
                        return line.samePixels(old);
                    });
                    if(match!=cached.end())images[i]=rasters[match-cached.begin()];
                }
                const bool local=bool(images[i]);
                if(!images[i]){
                    std::optional<RasterResult> result;
                    if(source)result=source->get(line,size,limit,justify,type);
                    else {
                        if(!bitmap)bitmap=std::make_unique<Bitmap>();
                        result=rasterize(*bitmap,line,size,limit,justify,type,stats);
                    }
                    if(!result)pending=true;
                    else if(result->tooWide){if(!failed)tooWide=true;}
                    else if(!result->image){if(!tooWide)failed=true;}
                    else images[i]=std::move(result->image);
                }
                if(stats){
                    if(local||(source&&images[i]))++stats->cacheHits;
                    else ++stats->cacheMisses;
                }
                if(!source&&(tooWide||failed))break;
                if(!images[i])continue;
                const auto& im=*images[i];
                h+=im.h;
                if(im.h>room)continue;
                if(readyRows)readyRows->push_back(i);
                next.push_back({line.token,-1,im.h,std::clamp(cx-im.w*justify/2,0,vw-im.w),im.w});
            }
            if(pending){if(waiting)*waiting=true;return false;}
            if(failed)return false;
            if(!tooWide&&h<=room)break;
            if(exactLayoutFailed){
                *exactLayoutFailed=true;
                return false;
            }
            // Preserve the usual 12px floor if possible. In a very narrow
            // column fit all rows together instead of dropping the lane.
            if(size<=.25f)return false;
            float fit=tooWide?size/2:size*std::sqrt(float(room)/h);
            // Below 12px the existing 4x coverage mask supports quarter-pixel steps.
            float step=size>12?1.f:.25f;
            size=std::clamp(std::floor(fit/step)*step,size>12?12.f:step,size-step);
        }
        bool retain=cy==center&&screen==vh&&px==pixels&&wrap==limit&&align==justify;
        if(!arrange(next,retain?seats:std::vector<Seat>{},cy,vh))return false;
        if(compact&&retain&&size==rasterSize){
            // The retained seats supply visual order. Pack the survivors
            // together without letting one continuing sentence cross another.
            std::vector<Seat*> ordered;
            for(auto& seat:next)ordered.push_back(&seat);
            std::sort(ordered.begin(),ordered.end(),[](auto a,auto b){return a->top<b->top;});
            int top=std::clamp(cy-h/2,0,vh-h);
            for(auto seat:ordered){seat->top=top;top+=seat->height;}
        }
        int top=vh,bottom=0,leftmost=vw,rightmost=0;
        for(auto& seat:next){
            top=std::min(top,seat.top);bottom=std::max(bottom,seat.top+seat.height);
            leftmost=std::min(leftmost,seat.left);rightmost=std::max(rightmost,seat.left+seat.width);
        }
        h=bottom-top;w=rightmost-leftmost;
        if(separate){
            Texture::clear(api);
            parts.resize(std::max(parts.size(),images.size()));
            // Keep the GPU copy when a row stays, including after reordering.
            for(size_t i=0;i<images.size();++i){
                auto match=std::find_if(parts.begin()+i,parts.end(),[&](const RowTexture& part){
                    return part.raster==images[i];
                });
                if(match!=parts.end())std::swap(parts[i],*match);
            }
            for(size_t i=0;i<images.size();++i)
                if(!parts[i].upload(api,images[i],packing,stats)){clearTexture(api);return false;}
            for(size_t i=images.size();i<parts.size();++i)parts[i].clear(api);
            parts.resize(images.size());
        }else{
            for(auto& part:parts)part.clear(api);
            parts.clear();
            HudStageTimer timer{stats?&stats->uploadUs:nullptr};
            auto [cw,ch]=capacity(w,h);
            packing.prepare(cw,ch);
            for(size_t i=0;i<images.size();++i){
                const auto& im=*images[i];
                packing.copy(im.data.data(),next[i].left-leftmost,next[i].top-top,im.w,im.h);
            }
            if(!Texture::upload(api,packing,cw,ch)){clearTexture(api);return false;}
        }
        cached=lines;rasters=std::move(images);rasterSize=size;seats=std::move(next);center=cy;screen=vh;anchorX=cx;viewport=vw;
        width=w;height=h;pixels=px;wrap=limit;align=justify;rendered=type;
        return true;
    }
    bool paintOverhead(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,
                       const Line& line,OverheadMotion& motion,uint32_t distanceCm,
                       std::vector<Box>& occupied,float motionAlpha=1,uint64_t now=0,float rdt=0,
                       HudStats* stats=nullptr,RasterSource* source=nullptr){
        const int vw=int(hud.viewport_width),vh=int(hud.viewport_height);
        const int px=std::clamp(int(std::round(vh*a.overheadScale/4000.f)),12,108);
        const int limit=a.textLimit(float(vw)),justify=VISE_TEXT_ALIGN_CENTER;
        bool waiting=false;
        auto refresh=[&]{return upload(api,{line},float(px),limit,justify,vh/2,vh,vw/2,vw,a.type,
                                       false,false,nullptr,stats,source,&waiting);};
        if(!id||!rasterSize||!rendered.sameRaster(a.type)||px!=pixels||limit!=wrap||screen!=vh||viewport!=vw||
           !line.samePixels(cached.front())){
            if(!refresh()){if(!waiting)clear(api);return false;}
        }
        const int pad=a.backdrop?3:0;
        const int maxDistanceM=std::clamp(a.overheadDistance,5,40);
        const float effDistanceCm=motion.smoothDistanceCm>0.f?motion.smoothDistanceCm:float(distanceCm);
        const float t=effDistanceCm>600&&maxDistanceM>6
            ?std::clamp((effDistanceCm-600)/(maxDistanceM*100-600),0.f,1.f):0.f;
        const float distScale=std::lerp(1.f,.65f,t);
        const float distanceRatio=effDistanceCm/(maxDistanceM*100);
        const float alpha=motionAlpha*std::lerp(1.f,.45f,std::clamp((distanceRatio-.75f)*4,0.f,1.f));
        const auto [x,y]=motion.predict(now,false);
        const float w=(width+2*pad)*distScale,h=height*distScale;
        const OverheadPlacement placement{float(vw),float(vh),occupied};
        if(!placement.fits(w,h))return false;
        auto ideal=placement.constrained({x-w/2,y-h-placement.gap,w,h});
        if(motion.settled()&&distScale==1.f){
            ideal.x=std::round(ideal.x);ideal.y=std::round(ideal.y);
            ideal=placement.constrained(ideal);
        }
        const auto box=trackOverheadBox(placement,ideal,motion,rdt);
        if(!box)return false;
        if(hud.draw_rect&&pad)
            hud.draw_rect(hud.ctx,box->x,box->y,box->w,box->h,.02f,.03f,.05f,a.backdrop*.01f*alpha,4*distScale);
        auto draw=[&]{
            return Texture::draw(api,width,box->x+pad*distScale,box->y,line.mainAlpha()*alpha,
                                 distScale,distScale);
        };
        if(!draw()){
            clear(api);
            if(!refresh()||!draw()){clear(api);return false;}
        }
        occupied.push_back(*box);
        return true;
    }
    bool paintOverhead(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,
                       const Line& line,const OverheadMotion& motion,uint32_t distanceCm,
                       std::vector<Box>& occupied,float motionAlpha=1,uint64_t now=0){
        auto state=motion;
        return paintOverhead(api,hud,a,line,state,distanceCm,occupied,motionAlpha,now);
    }
    bool keepsSeatPositions(const std::vector<Line>& lines)const{
        // Matching rasters and anchors already fix seat sizes and left edges.
        // Check whether the new tokens would keep the same tops under the seat locks.
        auto next=seats;
        for(size_t i=0;i<lines.size();++i){
            next[i].token=lines[i].token;
            next[i].top=-1;
        }
        return arrange(next,seats,center,screen)&&
            std::equal(next.begin(),next.end(),seats.begin(),[](const Seat& a,const Seat& b){return a.top==b.top;});
    }
    bool paint(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,
               const std::wstring& text,bool selected,Box& box){
        Line line{1,text};line.opacity=a.opacity;
        return paint(api,hud,a,std::vector<Line>{std::move(line)},selected,box);
    }
    bool paint(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,
               const std::vector<Line>& lines,bool selected,Box& box,const std::vector<Box>* occupied=nullptr,
               const std::vector<Timing>& timing={},uint64_t now=0,HudStats* stats=nullptr,
               RasterSource* source=nullptr,bool* waiting=nullptr,std::vector<uint64_t>* shown=nullptr){
        if(lines.empty())return false;
        const float vw=hud.viewport_width,vh=hud.viewport_height;
        int cy=int(std::round(vh*a.y/100.f)),cx=a.anchorX(vw);
        // Rasterize at the physical pixel size. A fractional shift alone can
        // soften every stroke when a canvas is sampled with linear filtering.
        int px=std::clamp(int(std::round(vh*a.scale/4000.f)),12,108);
        int limit=a.textLimit(vw);
        bool continuing=occupied&&center==cy&&anchorX==cx&&screen==int(vh)&&viewport==int(vw)&&
            std::any_of(lines.begin(),lines.end(),[&](auto& line){
                return std::any_of(cached.begin(),cached.end(),[&](auto& old){return line.token==old.token;});
            });
        const bool multiple=lines.size()>1;
        const bool separate=(multiple&&!timing.empty())||std::any_of(lines.begin(),lines.end(),[&](const Line& line){
            return !line.next.empty()||line.mainAlpha()!=lines.front().mainAlpha();
        });
        bool needsUpload=!hasTexture()||!rasterSize||!rendered.sameRaster(a.type)||px!=pixels||limit!=wrap||align!=a.align||
            screen!=int(vh)||viewport!=int(vw)||(multiple&&(center!=cy||anchorX!=cx));
        const bool seatGeometryChanged=needsUpload||center!=cy||anchorX!=cx;
        needsUpload|=separate!=!parts.empty();
        const bool sameTokens=lines.size()==cached.size()&&std::equal(lines.begin(),lines.end(),cached.begin(),
            [](const Line& line,const Line& old){return line.token==old.token;});
        auto oldPosition=[&](uint64_t token){
            return std::find_if(seats.begin(),seats.end(),[&](const Seat& seat){return seat.token==token;});
        };
        // Only a naturally expired predecessor may release a seat lock.
        bool compact=!timing.empty()&&!seatGeometryChanged&&priorTiming.size()==seats.size()&&
            timing.size()<seats.size();
        if(compact){
            int lastTop=-1;
            for(const auto& time:timing){
                const auto old=oldPosition(time.token);
                if(old==seats.end()){compact=false;break;}
                lastTop=std::max(lastTop,old->top);
            }
            bool predecessor=false;
            for(size_t i=0;compact&&i<priorTiming.size();++i){
                const auto& old=priorTiming[i];
                if(std::any_of(timing.begin(),timing.end(),[&](const Timing& time){return time.token==old.token;}))
                    continue;
                if(old.until>now){compact=false;break;}
                predecessor|=seats[i].top<lastTop;
            }
            compact&=predecessor;
        }
        std::vector<int> from;
        if(compact)for(const auto& time:timing)
            from.push_back(topAt(oldPosition(time.token)-seats.begin(),now));
        const auto priorRasterSize=rasterSize;
        bool pending=false,holding=false;
        std::vector<size_t> readyRows;
        auto refresh=[&]{
            return upload(api,lines,float(px),limit,a.align,cy,int(vh),cx,int(vw),a.type,separate,compact,
                          nullptr,stats,source,&pending,source&&multiple&&shown?&readyRows:nullptr);
        };
        if(!needsUpload&&lines!=cached){
            needsUpload=!std::equal(lines.begin(),lines.end(),cached.begin(),cached.end(),
                [](const Line& line,const Line& old){return line.samePixels(old);})||
                (multiple&&!keepsSeatPositions(lines));
            if(!needsUpload){
                cached=lines;
                for(size_t i=0;i<lines.size();++i)seats[i].token=lines[i].token;
            }
        }
        if(needsUpload){
            if(!refresh()){
                if(!pending){
                    if(!refresh()&&!pending)return false;
                }
                if(pending){
                    if(waiting)*waiting=true;
                    if(!readyRows.empty()&&readyRows.size()<lines.size()){
                        std::vector<Line> ready;
                        std::vector<Timing> readyTiming;
                        for(auto i:readyRows){
                            ready.push_back(lines[i]);
                            if(!timing.empty())readyTiming.push_back(timing[i]);
                        }
                        if(!paint(api,hud,a,ready,selected,box,occupied,readyTiming,now,stats,source))return false;
                        for(const auto& line:ready)shown->push_back(line.token);
                        return true;
                    }
                    // A language change must not bring back the previous language.
                    if(presentedLanguage!=a.language||!hasTexture()||viewport!=int(vw)||screen!=int(vh))return false;
                    holding=true;
                }
            }
        }
        if(!holding){
            if(compact&&rasterSize==priorRasterSize){
                moveFrom=std::move(from);moveStarted=now;moveUntil=now+Timing::moveMs;
                for(const auto& time:timing)moveUntil=std::min(moveUntil,time.until);
            }else if(timing.empty()||!sameTokens||seatGeometryChanged||needsUpload||now>=moveUntil){
                moveFrom.clear();
            }
            priorTiming=timing;
            if(lines.size()==1&&(center!=cy||anchorX!=cx)){
                anchorX=cx;seats.front().left=std::clamp(cx-width*a.align/2,0,int(vw)-width);
                center=cy;seats.front().top=std::clamp(cy-height/2,0,int(vh)-height);
            }
        }
        int left=int(vw),top=int(vh),bottom=0;
        for(size_t i=0;i<seats.size();++i){
            const int y=topAt(i,now);
            left=std::min(left,seats[i].left);top=std::min(top,y);
            bottom=std::max(bottom,y+seats[i].height);
        }
        box={float(left),float(top),float(width),float(bottom-top)};
        shift=occupied?avoidOverlap(box,int(vh),*occupied,continuing||holding?shift:0):0;
        box.y+=shift;
        auto [x,y,w,h]=box;
        const auto& drawnLines=holding?cached:lines;
        const auto& drawnTiming=holding?priorTiming:timing;
        const auto motionAlpha=[&](size_t i){
            return drawnTiming.empty()?1.f:drawnTiming[i].alpha(holding?presentedAt:now);
        };
        if(hud.draw_rect&&a.backdrop)for(size_t i=0;i<seats.size();++i){
            const auto& seat=seats[i];
            int x0=std::max(0,seat.left-3),x1=std::min(int(vw),seat.left+seat.width+3);
            hud.draw_rect(hud.ctx,float(x0),float(topAt(i,now)+shift),float(x1-x0),float(seat.height),
                          0.02f,0.03f,0.05f,a.backdrop*.01f*motionAlpha(i),4);
        }
        // Anchor the content, not the transparent padding. Retry a lost
        // canvas once in this frame without resubmitting the subtitle.
        auto draw=[&]{
            if(parts.empty())return Texture::draw(api,width,x,y,drawnLines.front().mainAlpha()*motionAlpha(0));
            for(size_t i=0;i<parts.size();++i){
                const auto& part=parts[i];
                const auto& seat=seats[i];
                const float rowY=float(topAt(i,now)+shift),alpha=motionAlpha(i);
                if(!part.main.draw(api,seat.width,float(seat.left),rowY,drawnLines[i].mainAlpha()*alpha))return false;
                if(part.next.id&&!part.next.draw(api,seat.width,float(seat.left),rowY+part.raster->mainHeight,
                                                 drawnLines[i].nextAlpha()*alpha))return false;
            }
            return true;
        };
        if(!draw()){
            clearTexture(api);
            if(holding||!refresh()||!draw()){
                if(pending&&waiting)*waiting=true;
                clear(api);return false;
            }
        }
        if(selected){
            if(a.widthBP){
                box.w=float(a.manualWidth(vw));
                box.x=std::clamp(float(cx)-std::round(box.w*a.align*.5f),0.f,vw-box.w);
            }
            if(hud.draw_rect_outline)hud.draw_rect_outline(hud.ctx,box.x,y,box.w,h,1,1,1,1,2,2);
        }
        if(!holding){
            presentedLanguage=a.language;presentedAt=now;
            if(shown)for(const auto& line:lines)shown->push_back(line.token);
        }
        return true;
    }
};

// Keep the title and both lyric groups in independent textures. During a
// transition only draw transforms change. Wrapped and bilingual lines move
// as a unit, and another track can never inherit the departing caption.
struct LyricGroup {
    Layer title,current,upcoming,departing;
    Line previous;
    bool compactLayout{},partial{};
    Anchor style;
    Box last{},from{},priorLine{},priorNext{},lastLine{},lastNext{};
    float priorNextAlpha=1.f;
    int viewport{},screen{};
    uint64_t started{};
    static constexpr int duration=340;
    void stop(){started=0;previous={};compactLayout=partial=false;}
    void invalidateFont(){
        for(auto layer:{&title,&current,&upcoming,&departing})layer->invalidateFont();
        viewport=0;
    }
    void clear(const CanvasApi& api){
        for(auto layer:{&title,&current,&upcoming,&departing})layer->clear(api);
        stop();
    }
    static float ease(float t){
        t=std::clamp(t,0.f,1.f);
        return t*t*(3.f-2.f*t);
    }
    static Box blend(Box a,Box b,float t){
        return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.w+(b.w-a.w)*t,a.h+(b.h-a.h)*t};
    }
    static bool draw(const CanvasApi& api,const Layer& layer,Box rect,float opacity){
        if(opacity<=0||!rect.w||!rect.h)return true;
        if(!layer.id||!layer.width||!layer.height)return false;
        float sx=rect.w/layer.width,sy=rect.h/layer.height;
        return layer.Texture::draw(api,layer.width,rect.x,rect.y,opacity,sx,sy);
    }
    bool paint(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,const Line& line,
               bool selected,Box& box,const std::vector<Box>* busy,uint64_t now,HudStats* stats=nullptr,
               Layer::RasterSource* source=nullptr,bool* waiting=nullptr){
        int vw=int(hud.viewport_width),vh=int(hud.viewport_height);
        int cx=a.anchorX(float(vw)),cy=int(std::round(vh*a.y/100.f));
        int px=std::clamp(int(std::round(vh*a.scale/4000.f)),12,108);
        int limit=a.textLimit(float(vw));
        if(style.type.family!=a.type.family||style.type.fallback!=a.type.fallback)invalidateFont();
        bool same=a==style&&a.type.sameRaster(style.type)&&viewport==vw&&screen==vh;
        // A measured overflow can reuse the compact layout. A failed device
        // operation leaves the next frame free to try the rolling layout again.
        if(compactLayout&&same&&previous.samePixels(line))return false;
        auto fail=[&](bool layoutFailure){
            clear(api);
            if(layoutFailure){
                compactLayout=true;
                previous=line;style=a;viewport=vw;screen=vh;
            }
            return false;
        };
        bool showTitle=title.id!=0,showNext=upcoming.id!=0;
        const bool changed=!same||previous!=line;
        if(changed||partial){
            const bool named=line.hasTitle();
            const size_t start=named?line.prefix+1:0;
            Line body{0,line.text.substr(start)};
            if(body.text.empty())return false;
            body.opacity=a.opacity;
            body.mainStyle=line.mainStyle;
            body.originalAt=line.originalAt>start?line.originalAt-start:0;
            if(body.originalAt)body.originalStyle=line.originalStyle;
            Line name{0,named?line.text.substr(0,line.prefix):std::wstring{}};
            name.mainStyle=a.titleStyle;
            Line next{0,line.next};
            next.opacity=line.music&&line.originalStyle?a.opacity:100;
            next.mainStyle=line.mainStyle;
            next.originalAt=line.nextOriginalAt;
            if(next.originalAt)next.originalStyle=line.originalStyle;
            bool advance=!compactLayout&&same&&busy&&lastNext.w>0&&previous.token&&line.token!=previous.token&&
                line.track==previous.track&&line.station==previous.station&&line.cue==previous.cue+1&&
                previous.next==body.text&&previous.nextOriginalAt==body.originalAt&&
                line.prefix==previous.prefix&&previous.text.compare(0,line.prefix,name.text)==0;
            const float nextSize=Line::nextSize(float(px),a.nextScale);
            auto reusable=[&](const Layer& layer,const Line& item,float size){
                return layer.id&&layer.rasterSize==size&&layer.cached.size()==1&&layer.cached[0].samePixels(item)&&
                    layer.wrap==limit&&layer.align==a.align&&layer.screen==vh&&layer.viewport==vw&&
                    layer.rendered.sameRaster(a.type);
            };
            auto ready=[&](const Layer& layer,const Line& item,float size){
                if(!source||item.text.empty()||reusable(layer,item,size)||
                   source->get(item,size,limit,a.align,a.type))return true;
                if(stats)++stats->cacheMisses;
                return false;
            };
            const bool currentReady=ready(advance?departing:current,body,float(px));
            const bool titleReady=ready(title,name,float(px));
            const bool nextReady=ready(upcoming,next,nextSize);
            const bool restyling=!same&&previous.token==line.token&&previous.text==line.text&&
                previous.next==line.next&&style.language==a.language&&viewport==vw&&screen==vh;
            if(!currentReady||(restyling&&(!titleReady||!nextReady))){
                if(waiting)*waiting=true;
                // Continue the committed animation without moving any textures into the new cue.
                if(compactLayout||(!same&&!restyling)||previous.text.empty()||!current.id)return false;
            }else{
                compactLayout=false;
                if(changed)started=advance?now:0;
                if(advance){
                    std::swap(current,departing);
                    priorLine=lastLine;priorNext=lastNext;from=last;
                    priorNextAlpha=upcoming.cached.front().mainAlpha();
                }
                bool layoutFailure=false;
                auto prepare=[&](Layer& layer,const Line& item,float size){
                    if(item.text.empty()){if(layer.id)layer.clear(api);return true;}
                    if(reusable(layer,item,size)){layer.cached.front()=item;return true;}
                    return layer.upload(api,{item},size,limit,a.align,cy,vh,cx,vw,a.type,
                                        false,false,&layoutFailure,stats,source,waiting);
                };
                if((titleReady&&!prepare(title,name,float(px)))||
                   !prepare(current,body,float(px))||
                   (nextReady&&!prepare(upcoming,next,nextSize)))return fail(layoutFailure);
                if(changed&&!titleReady)title.clear(api);
                if(changed&&!nextReady)upcoming.clear(api);
                partial=!titleReady||!nextReady;
                showTitle=titleReady&&title.id;
                showNext=nextReady&&upcoming.id;
                previous=line;style=a;viewport=vw;screen=vh;
            }
        }
        if(!busy||now<started||now-started>=duration)started=0;
        const float t=started?float(now-started)/duration:1.f;
        const float move=ease(t);
        int gap=std::max(2,px/7);
        int header=showTitle?title.height+gap:0;
        int next=showNext?upcoming.height+gap:0;
        int width=std::max({showTitle?title.width:0,current.width,showNext?upcoming.width:0});
        int height=header+current.height+next;
        // The compact painter fits exceptionally tall, narrow columns.
        if(height>vh||width>vw)return fail(true);
        int left=std::clamp(cx-width*a.align/2,0,vw-width);
        int top=std::clamp(cy-height/2,0,vh-height);
        Box target{float(left),float(top),float(width),float(height)};
        box=started?blend(from,target,move):target;
        if(busy)box.y+=avoidOverlap(box,vh,*busy,0);
        auto place=[&](const Layer& layer,int dy){
            return Box{std::round(box.x+(box.w-layer.width)*a.align*.5f),box.y+dy,
                       float(layer.width),float(layer.height)};
        };
        if(hud.draw_rect&&a.backdrop)
            hud.draw_rect(hud.ctx,box.x-3,box.y,box.w+6,box.h,.02f,.03f,.05f,a.backdrop*.01f,4);
        const float alpha=current.cached.front().mainAlpha(),dim=style.nextOpacity*.01f;
        if(showTitle&&!draw(api,title,place(title,0),title.cached.front().mainAlpha()))return fail(false);
        auto active=place(current,header);
        auto below=showNext?place(upcoming,header+current.height+gap):Box{};
        if(started){
            // Fade the outgoing line before it touches the stationary title.
            float out=ease(t/.53f);
            auto old=priorLine;old.y-=out*gap;
            if(!draw(api,departing,old,departing.cached.front().mainAlpha()*(1-out)))return fail(false);
            auto rising=blend(priorNext,active,move);
            if(!draw(api,current,rising,std::lerp(priorNextAlpha*dim,alpha,move)))return fail(false);
        }else if(!draw(api,current,active,alpha))return fail(false);
        if(showNext){
            float enter=ease((t-.38f)/.62f);
            auto pos=below;
            pos.y+=std::min(px*.32f*(1-enter),std::max(0.f,vh-pos.y-pos.h));
            if(!draw(api,upcoming,pos,upcoming.cached.front().mainAlpha()*dim*enter))return fail(false);
        }
        lastLine=active;lastNext=below;last=box;
        if(selected){
            if(a.widthBP){
                box.w=float(a.manualWidth(float(vw)));
                box.x=std::clamp(float(cx)-std::round(box.w*a.align*.5f),0.f,vw-box.w);
            }
            if(hud.draw_rect_outline)hud.draw_rect_outline(hud.ctx,box.x,box.y,box.w,box.h,1,1,1,1,2,2);
        }
        return true;
    }
};
}
