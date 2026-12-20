#pragma once
#include <vise.h>
#include <array>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>
#include <windows.h>
#pragma comment(lib,"gdi32.lib")

// The renderer is called only from VISE's HUD callback. GDI rasterizes Chinese
// into an off-screen bitmap; VISE owns all on-screen drawing and compositing.
namespace caption {
struct Anchor {
    bool custom{};
    int x=50,y=50,scale=100,align=VISE_TEXT_ALIGN_CENTER,backdrop=0;
    // A notification uses the game's own HUD notice surface. Keep this
    // separate from custom so old Display.ini files remain compatible.
    bool notification{};
    bool operator==(const Anchor&)const=default;
};
using Layout=std::array<Anchor,4>;
inline constexpr Layout defaults{{{false,50,28},{false,50,45},{false,50,61},{false,50,74}}};
struct Box {float x{},y{},w{},h{};};
inline Box place(const Anchor& a,float width,float height,float w,float h){
    float shrink=std::min({1.f,width/w,height/h});
    w*=shrink;h*=shrink;
    return {std::clamp(width*a.x/100.f-w*a.align/2.f,0.f,std::max(0.f,width-w)),
            std::clamp(height*a.y/100.f-h/2,0.f,std::max(0.f,height-h)),w,h};
}

// Size-checked prefix of vise_luau_ui_bridge_v1. The canvas operations
// predate their addition to the optional tail of vise_draw_api_v1.
struct CanvasApi {
    uint32_t size;
    void* ctx;
    void (VISE_CALL *widgets[20])();
    uint32_t (VISE_CALL *create)(void*,uint32_t,uint32_t);
    int (VISE_CALL *update)(void*,uint32_t,const uint8_t*,size_t,uint32_t);
    int (VISE_CALL *draw)(void*,uint32_t,float,float,float,float,float,float,float,float);
    void (VISE_CALL *destroy)(void*,uint32_t);
    bool valid()const{return size>=sizeof(CanvasApi)&&create&&update&&draw&&destroy;}
    static CanvasApi resolve(){
        CanvasApi out{};
        auto module=GetModuleHandleW(L"vise_core.dll");
        using Query=int (VISE_CALL*)(void*,uint32_t);
        auto query=module?reinterpret_cast<Query>(GetProcAddress(module,"vise_core_get_ui_bridge")):nullptr;
        return query&&query(&out,sizeof out)&&out.valid()?out:CanvasApi{};
    }
};
static_assert(offsetof(CanvasApi,create)==176 && sizeof(CanvasApi)==208);

struct Line {
    uint64_t token{};
    std::wstring text;
    size_t prefix{};
    uint32_t rgb=0xffffff;
    bool operator==(const Line&)const=default;
};
struct Bitmap {
    HDC dc=CreateCompatibleDC(nullptr);
    HFONT font{};
    HBITMAP image{};
    HGDIOBJ oldFont{},oldImage{};
    ~Bitmap(){
        if(oldImage)SelectObject(dc,oldImage);
        if(oldFont)SelectObject(dc,oldFont);
        if(image)DeleteObject(image);
        if(font)DeleteObject(font);
        if(dc)DeleteDC(dc);
    }
    bool render(const std::wstring& text,int px,int limit,int align,int& w,int& h,std::vector<uint8_t>& rgba,
                size_t prefix=0,uint32_t rgb=0xffffff){
        if(!dc)return false;
        // Native mode delegates text to the game. For custom positions use a
        // locally installed Chinese face, never the Latin-only HUD atlas.
        for(auto name:{L"Microsoft YaHei UI",L"Microsoft YaHei",L"Noto Sans SC"}){
            font=CreateFontW(-2*px,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                OUT_TT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,name);
            if(!font)continue;
            oldFont=SelectObject(dc,font);
            WORD glyphs[2]{};
            if(GetGlyphIndicesW(dc,L"路语",2,glyphs,GGI_MARK_NONEXISTING_GLYPHS)==2&&
               glyphs[0]!=0xffff&&glyphs[1]!=0xffff)break;
            SelectObject(dc,oldFont);oldFont=nullptr;DeleteObject(font);font=nullptr;
        }
        if(!font)return false;
        // Measure once, then draw both runs on exactly the same baseline.
        // Wrap the whole sentence before splitting out the speaker's name.
        TEXTMETRICW metrics{};
        if(text.empty()||!GetTextMetricsW(dc,&metrics))return false;
        struct Run { size_t at;int count,width; };
        std::vector<Run> runs;
        int longest=0;
        for(size_t at=0;at<text.size();){
            size_t stop=std::min(text.size(),text.find(L'\n',at));
            int count=0;SIZE extent{};
            if(stop>at){
                if(!GetTextExtentExPointW(dc,text.data()+at,int(stop-at),2*limit,&count,nullptr,&extent))return false;
                count=std::max(1,count);
                if(at+count<stop){
                    auto split=[&](wchar_t c){return c<128&&iswalnum(c);};
                    int cut=count;
                    while(cut>0&&split(text[at+cut])&&split(text[at+cut-1]))--cut;
                    if(cut>0)count=cut;
                    if(count>1&&wcschr(L"，。、！？：；”》）…",text[at+count]))--count;
                    if(IS_HIGH_SURROGATE(text[at+count-1])&&IS_LOW_SURROGATE(text[at+count]))count+=count==1?1:-1;
                }
                if(!GetTextExtentPoint32W(dc,text.data()+at,count,&extent))return false;
            }
            longest=std::max(longest,int(extent.cx));
            runs.push_back({at,count,int(extent.cx)});
            at+=count;
            while(at<stop&&text[at]==L' ')++at;
            if(at==stop)++at;
        }
        // Measure and rasterize at twice the output resolution. Only the
        // reduced mask goes to VISE, so the canvas and anchor stay in pixels.
        w=std::clamp((longest+1)/2+6,8,limit+6);
        int lineHeight=(metrics.tmHeight+1)/2;
        h=int(runs.size())*lineHeight+6;
        if(h>1024)return false;
        BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth=2*w;bi.bmiHeader.biHeight=-2*h;bi.bmiHeader.biPlanes=1;
        bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
        void* bits{};
        image=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!image||!bits)return false;
        oldImage=SelectObject(dc,image);
        RECT full{0,0,2*w,2*h};FillRect(dc,&full,(HBRUSH)GetStockObject(BLACK_BRUSH));
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));
        int baseline=6;
        for(auto [at,n,advance]:runs){
            int x=6+(2*(w-6)-advance)*align/2;
            int lead=at<prefix?std::min(n,int(prefix-at)):0;
            if(lead){
                // Red marks the prefix in this private coverage mask.
                SetTextColor(dc,RGB(255,0,0));
                SIZE size{};
                if(!TextOutW(dc,x,baseline,text.data()+at,lead)||
                   !GetTextExtentPoint32W(dc,text.data()+at,lead,&size))return false;
                x+=size.cx;
            }
            SetTextColor(dc,RGB(255,255,255));
            if(n>lead&&!TextOutW(dc,x,baseline,text.data()+at+lead,n-lead))return false;
            baseline+=2*lineHeight;
        }
        GdiFlush();
        // Average the four coverage samples before outlining. Keep two
        // zero rows/columns around the mask for the outline taps.
        auto src=static_cast<const uint32_t*>(bits);
        int stride=w+4;
        std::vector<uint8_t> mask(size_t(stride)*(h+4));
        rgba.resize(size_t(w)*h*4);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            auto p=src+4*w*y+2*x;
            auto coverage=(p[0]&0xff00ff)+(p[1]&0xff00ff)+
                          (p[2*w]&0xff00ff)+(p[2*w+1]&0xff00ff);
            mask[(y+2)*stride+x+2]=uint8_t(((coverage>>16)+2)/4);
            // Blue is present only in the white body run.
            rgba[4*(y*w+x)]=uint8_t(prefix&&(coverage&0xffff)==0);
        }
        // Dense inner rim on bright backgrounds and a softer outer edge.
        // Explicit taps avoid a per-pixel loop over the entire shadow area.
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            auto p=mask.data()+(y+2)*stride+x+2;
            auto nearSide=std::max(std::max(p[-1],p[1]),std::max(p[-stride],p[stride]));
            auto corner=std::max(std::max(p[-stride-1],p[-stride+1]),std::max(p[stride-1],p[stride+1]));
            auto outer=std::max(std::max(p[-2],p[2]),std::max(p[-2*stride],p[2*stride]));
            unsigned shadow=std::max({unsigned(nearSide),corner*232u/255,outer*(px>=36?148u:105u)/255});
            unsigned ink=*p;
            if(px>=22)ink=unsigned(std::clamp((int(ink)-128)*13/10+133,0,255));
            unsigned alpha=ink+(255-ink)*shadow/255;
            unsigned value=alpha?ink*255/alpha:0;
            auto out=rgba.data()+4*(y*w+x);
            uint32_t tint=*out?rgb:0xffffff;
            out[0]=uint8_t(value*((tint>>16)&255)/255);
            out[1]=uint8_t(value*((tint>>8)&255)/255);
            out[2]=uint8_t(value*(tint&255)/255);
            out[3]=uint8_t(alpha);
        }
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

struct Layer {
    uint32_t id{};
    int width{},height{},pixels{},wrap{},align{};
    int capacityW{},capacityH{},center{},screen{},anchorX{},viewport{};
    std::vector<Line> cached;
    std::vector<Seat> seats;
    void clear(const CanvasApi& api){
        if(id)api.destroy(api.ctx,id);
        id=0;capacityW=capacityH=0;cached.clear();
    }
    bool upload(const CanvasApi& api,const std::vector<Line>& lines,int px,int limit,int justify,int cy,int vh,int cx,int vw){
        struct Image {int w{},h{};std::vector<uint8_t> data;};
        std::vector<Image> images(lines.size());
        std::vector<Seat> next;
        int w=0,h=0;
        // Keep one VISE canvas per category, even for six simultaneous NPCs.
        for(int size=px;;){
            next.clear();w=h=0;
            for(size_t i=0;i<lines.size();++i){
                auto& line=lines[i];auto& im=images[i];im.h=0;
                if(!Bitmap{}.render(line.text,size,limit,justify,im.w,im.h,im.data,line.prefix,line.rgb)&&im.h<=1024)return false;
                next.push_back({line.token,-1,im.h,std::clamp(cx-im.w*justify/2,0,vw-im.w),im.w});
                h+=im.h;
            }
            if(h<=std::min(vh,1024))break;
            if(size<=12)return false;
            size=std::max(12,std::min(size-1,int(size*std::sqrt(double(std::min(vh,1024))/h))));
        }
        bool retain=cy==center&&screen==vh&&px==pixels&&wrap==limit&&align==justify;
        if(!arrange(next,retain?seats:std::vector<Seat>{},cy,vh))return false;
        int top=vh,bottom=0,leftmost=vw,rightmost=0;
        for(auto& seat:next){
            top=std::min(top,seat.top);bottom=std::max(bottom,seat.top+seat.height);
            leftmost=std::min(leftmost,seat.left);rightmost=std::max(rightmost,seat.left+seat.width);
        }
        h=bottom-top;w=rightmost-leftmost;
        // Grow in blocks. A line break or a shorter sentence normally only
        // changes pixels in the same texture. Clear the entire unused tail.
        int cw=std::max(capacityW,(w+255)/256*256);
        int ch=std::max(capacityH,(h+127)/128*128);
        bool grow=!id||cw!=capacityW||ch!=capacityH;
        std::vector<uint8_t> padded(size_t(cw)*ch*4,0);
        for(size_t i=0;i<images.size();++i){
            auto& im=images[i];
            int left=next[i].left-leftmost;
            for(int y=0;y<im.h;++y)
                std::copy_n(im.data.data()+y*im.w*4,im.w*4,padded.data()+((y+next[i].top-top)*cw+left)*4);
        }
        auto target=grow?api.create(api.ctx,cw,ch):id;
        if(!target)return false;
        if(!api.update(api.ctx,target,padded.data(),padded.size(),cw*4)){
            if(grow)api.destroy(api.ctx,target);
            else clear(api);
            return false;
        }
        if(grow&&id)api.destroy(api.ctx,id);
        id=target;capacityW=cw;capacityH=ch;
        cached=lines;seats=std::move(next);center=cy;screen=vh;anchorX=cx;viewport=vw;
        width=w;height=h;pixels=px;wrap=limit;align=justify;
        return true;
    }
    bool paint(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,
               const std::wstring& text,bool selected,Box& box){
        return paint(api,hud,a,std::vector<Line>{{1,text}},selected,box);
    }
    bool paint(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,
               const std::vector<Line>& lines,bool selected,Box& box){
        if(lines.empty())return false;
        const float vw=hud.viewport_width,vh=hud.viewport_height;
        int cy=int(std::round(vh*a.y/100.f)),cx=int(std::round(vw*a.x/100.f));
        // Rasterize at the physical pixel size. A fractional shift alone can
        // soften every stroke when a canvas is sampled with linear filtering.
        int px=std::clamp(int(std::round(vh*a.scale/4000.f)),12,108);
        int limit=std::clamp(int(vw*.8f),100,1018);
        auto refresh=[&]{return upload(api,lines,px,limit,a.align,cy,int(vh),cx,int(vw));};
        if(!id||lines!=cached||px!=pixels||limit!=wrap||align!=a.align||
           screen!=int(vh)||viewport!=int(vw)||((center!=cy||anchorX!=cx)&&lines.size()>1)){
            if(!refresh()&&!refresh())return false;
        }
        if(lines.size()==1&&(center!=cy||anchorX!=cx)){
            anchorX=cx;seats.front().left=std::clamp(cx-width*a.align/2,0,int(vw)-width);
            center=cy;seats.front().top=std::clamp(cy-height/2,0,int(vh)-height);
        }
        int left=int(vw),top=int(vh);
        for(auto& seat:seats){
            left=std::min(left,seat.left);top=std::min(top,seat.top);
        }
        box={float(left),float(top),float(width),float(height)};
        auto [x,y,w,h]=box;
        if(hud.draw_rect&&a.backdrop)for(auto& seat:seats)
            hud.draw_rect(hud.ctx,float(seat.left)-3,float(seat.top),float(seat.width)+6,float(seat.height),
                          0.02f,0.03f,0.05f,a.backdrop*.01f,4);
        // Anchor the content, not the transparent padding. Retry a lost
        // canvas once in this frame without resubmitting the subtitle.
        auto draw=[&]{return api.draw(api.ctx,id,x,y,capacityW*(w/width),capacityH*(h/height),1,1,1,1);};
        if(!draw()){
            clear(api);
            if(!refresh()||!draw()){clear(api);return false;}
        }
        if(selected&&hud.draw_rect_outline)hud.draw_rect_outline(hud.ctx,x-3,y,w+6,h,1,1,1,1,2,2);
        return true;
    }
};
}
