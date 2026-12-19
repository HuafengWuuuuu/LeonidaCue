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
    bool render(const std::wstring& text,int px,int limit,int align,int& w,int& h,std::vector<uint8_t>& rgba){
        if(!dc)return false;
        // Native mode delegates text to the game. For custom positions use a
        // locally installed Chinese face, never the Latin-only HUD atlas.
        for(auto name:{L"Microsoft YaHei UI",L"Microsoft YaHei",L"Noto Sans SC"}){
            font=CreateFontW(-px,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                OUT_TT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,name);
            if(!font)continue;
            oldFont=SelectObject(dc,font);
            WORD glyphs[2]{};
            if(GetGlyphIndicesW(dc,L"路语",2,glyphs,GGI_MARK_NONEXISTING_GLYPHS)==2&&
               glyphs[0]!=0xffff&&glyphs[1]!=0xffff)break;
            SelectObject(dc,oldFont);oldFont=nullptr;DeleteObject(font);font=nullptr;
        }
        if(!font)return false;
        constexpr UINT flags=DT_WORDBREAK|DT_NOPREFIX|DT_EDITCONTROL;
        RECT box{0,0,limit,0};
        if(!DrawTextW(dc,text.c_str(),-1,&box,flags|DT_CALCRECT))return false;
        w=std::clamp<int>(box.right+6,8,limit+6);
        // Recompute wrapped height using the actual output width.
        RECT bounds{0,0,w-6,0};
        if(!DrawTextW(dc,text.c_str(),-1,&bounds,flags|DT_CALCRECT))return false;
        h=std::max<int>(bounds.bottom+6,8);
        if(h>1024)return false;
        BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=-h;bi.bmiHeader.biPlanes=1;
        bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
        void* bits{};
        image=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!image||!bits)return false;
        oldImage=SelectObject(dc,image);
        RECT full{0,0,w,h};FillRect(dc,&full,(HBRUSH)GetStockObject(BLACK_BRUSH));
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));
        RECT inner{3,3,w-3,h-3};
        UINT justify=align==VISE_TEXT_ALIGN_LEFT?DT_LEFT:align==VISE_TEXT_ALIGN_RIGHT?DT_RIGHT:DT_CENTER;
        if(!DrawTextW(dc,text.c_str(),-1,&inner,flags|justify))return false;
        GdiFlush();
        auto gray=static_cast<const uint32_t*>(bits);
        rgba.resize(size_t(w)*h*4);
        // A small circular shadow follows the native subtitle treatment. It
        // is deliberately lighter than a full black border so the glyphs do
        // not become jagged when the texture is reduced to screen size.
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            int i=y*w+x;
            unsigned white=gray[i]&255u, shadow=0;
            for(int dy=-2;dy<=3;++dy)for(int dx=-2;dx<=2;++dx){
                if(dx*dx+dy*dy>10)continue;
                int sx=x-dx,sy=y-dy;
                if(sx<0||sx>=w||sy<0||sy>=h)continue;
                unsigned coverage=gray[sy*w+sx]&255u;
                unsigned weight=(dy==3)?60u:(dx*dx+dy*dy>3?70u:211u);
                shadow=std::max(shadow,coverage*weight/255u);
            }
            auto alpha=white+(255-white)*shadow/255;
            auto color=uint8_t(alpha?white*255/alpha:0);
            rgba[4*i]=rgba[4*i+1]=rgba[4*i+2]=color;
            rgba[4*i+3]=uint8_t(alpha);
        }
        return true;
    }
};

struct Layer {
    uint32_t id{};
    int width{},height{},pixels{},wrap{},align{};
    int capacityW{},capacityH{};
    std::wstring cached;
    void clear(const CanvasApi& api){
        if(id)api.destroy(api.ctx,id);
        id=0;capacityW=capacityH=0;cached.clear();
    }
    bool upload(const CanvasApi& api,const std::wstring& text,int px,int limit,int justify){
        int w{},h{};std::vector<uint8_t> rgba;
        // Only unusually tall multi-speaker blocks need a smaller font.
        for(int size=px;;){
            h=0;
            if(Bitmap{}.render(text,size,limit,justify,w,h,rgba))break;
            if(h<=1024||size<=12)return false;
            size=std::max(12,std::min(size-1,int(size*std::sqrt(1018.0/h))));
        }
        // Grow in blocks. A line break or a shorter sentence normally only
        // changes pixels in the same texture. Clear the entire unused tail.
        int cw=std::max(capacityW,(w+255)/256*256);
        int ch=std::max(capacityH,(h+127)/128*128);
        bool grow=!id||cw!=capacityW||ch!=capacityH;
        std::vector<uint8_t> padded(size_t(cw)*ch*4,0);
        for(int y=0;y<h;++y)
            std::copy_n(rgba.data()+y*w*4,w*4,padded.data()+y*cw*4);
        auto target=grow?api.create(api.ctx,cw,ch):id;
        if(!target)return false;
        if(!api.update(api.ctx,target,padded.data(),padded.size(),cw*4)){
            if(grow)api.destroy(api.ctx,target);
            else clear(api);
            return false;
        }
        if(grow&&id)api.destroy(api.ctx,id);
        id=target;capacityW=cw;capacityH=ch;
        cached=text;width=w;height=h;pixels=px;wrap=limit;align=justify;
        return true;
    }
    bool paint(const CanvasApi& api,const vise_draw_api_v1& hud,const Anchor& a,
               const std::wstring& text,bool selected,Box& box){
        const float vw=hud.viewport_width,vh=hud.viewport_height;
        // Rasterize at the physical pixel size. A fractional shift alone can
        // soften every stroke when a canvas is sampled with linear filtering.
        int px=std::clamp(int(std::round(vh*a.scale/4000.f)),12,108);
        int limit=std::clamp(int(vw*.8f),100,1018);
        if(!id||text!=cached||px!=pixels||limit!=wrap||align!=a.align){
            if(!upload(api,text,px,limit,a.align)&&!upload(api,text,px,limit,a.align))return false;
        }
        box=place(a,vw,vh,float(width),float(height));
        box.x=std::round(box.x);box.y=std::round(box.y);
        auto [x,y,w,h]=box;
        if(hud.draw_rect&&a.backdrop)hud.draw_rect(hud.ctx,x-3,y,w+6,h,0.02f,0.03f,0.05f,a.backdrop*.01f,4);
        // Anchor the content, not the transparent padding. Retry a lost
        // canvas once in this frame without resubmitting the subtitle.
        auto draw=[&]{return api.draw(api.ctx,id,x,y,capacityW*(w/width),capacityH*(h/height),1,1,1,1);};
        if(!draw()){
            clear(api);
            if(!upload(api,text,px,limit,a.align)||!draw()){clear(api);return false;}
        }
        if(selected&&hud.draw_rect_outline)hud.draw_rect_outline(hud.ctx,x-3,y,w+6,h,1,1,1,1,2,2);
        return true;
    }
};
}
