#define LC_TEST
#include "bridge.cpp"
#include <cassert>
#include <iostream>
using namespace lc;

static vise_hud_fn hudCallback;
static void* hudUser;
static int uploads,draws,created,destroyed;
static int rejectDraw,rejectUpload;
static bool failLeft;
static int canvasW,canvasH;
static std::vector<uint8_t> uploaded;
static caption::Box lastBox;
static void drawFrame(){
    vise_draw_api_v1 d{};
    d.size=sizeof d;d.viewport_width=1920;d.viewport_height=1080;
    hudCallback(hudUser,&d);
}
int main(){
    _set_error_mode(_OUT_TO_STDERR);
    using namespace caption;
    for(auto& a:defaults)assert(!a.custom&&!a.backdrop);
    {
        int w{},h{};std::vector<uint8_t> pixels;
        assert(Bitmap{}.render(L"路人 A: 晚上一起去海边吗？",30,960,1,w,h,pixels));
        int fill=0,outline=0,empty=0;
        for(int i=0;i<w*h;++i){
            if(!pixels[4*i+3])++empty;
            if(pixels[4*i+3]>180)(pixels[4*i]<30?outline:fill)++;
        }
        assert(fill>100&&outline>100&&empty>100);
    }
    {
        NativeDialogue::SpeakerLabels labels;
        NativeDialogue::Ticket t;
        t.actor=88;t.line.kind=1;t.line.plain="你好";
        t.line.text="~HC_0x30a77f66~路人:~s~ 你好";
        auto line=t.line;
        labels.label(t,line,100,900);
        assert(CaptionDisplay::readable(line)=="路人 A: 你好"&&line.plain=="你好");
        assert(CaptionDisplay::readable(t.line)=="路人: 你好");
        assert(labels.assign(89,200,1100)=='B'&&labels.assign(88,250,1200)=='A');
        assert(labels.assign(88+0x20000,260,1300)=='C');
        t.actor=89;line=t.line;labels.label(t,line,300,900);
        assert(CaptionDisplay::readable(line)=="路人 A: 你好");
        t.named=false;t.actor=0;line=t.line;labels.label(t,line,310,900);
        assert(line.text==t.line.text);
        t.actor=88;labels.label(t,line,320,900);assert(line.text==t.line.text);
        for(int i=3;i<26;++i)assert(labels.assign(200+i,500,1500)=='A'+i);
        assert(!labels.assign(999,800,1700));
        assert(labels.assign(999,18000,18900)=='A');
    }
    for(int align=0;align<3;++align){
        Anchor a;a.align=align;
        auto b=place(a,1920,1080,500,50);
        assert(b.x==960-250*align&&b.y==515);
        a.x=99;a.y=99;b=place(a,640,480,2000,2500);
        assert(b.x>=0&&b.y>=0&&b.x+b.w<=640&&b.y+b.h<=480);
    }
    vise_host_api_v1 host{};
    host.size=sizeof host;
    host.register_hud=[](void*,vise_hud_fn fn,void* user,vise_handle_t* out){
        hudCallback=fn;hudUser=user;*out={42,1};return VISE_OK;
    };
    host.unregister_hud=[](void*,vise_handle_t id){
        assert(id.id==42);hudCallback=nullptr;return VISE_OK;
    };
    CanvasApi api{};api.size=sizeof api;
    api.create=[](void*,uint32_t w,uint32_t h){
        assert(w&&h&&w<=1024&&h<=1024);canvasW=w;canvasH=h;return uint32_t(++created);
    };
    api.update=[](void*,uint32_t,const uint8_t* pixels,size_t bytes,uint32_t pitch){
        assert(bytes%pitch==0);
        if(rejectUpload){--rejectUpload;return 0;}
        uploaded.assign(pixels,pixels+bytes);
        size_t ink=0;
        for(size_t i=3;i<bytes;i+=4)ink+=pixels[i]!=0;
        assert(ink>20&&ink<bytes/4);++uploads;return 1;
    };
    api.draw=[](void*,uint32_t,float x,float y,float w,float h,float,float,float,float){
        ++draws;lastBox={x,y,w,h};
        if(rejectDraw){--rejectDraw;return 0;}
        return int(!failLeft||x>=200);
    };
    api.destroy=[](void*,uint32_t){++destroyed;};
    {
        caption::Layer layer;
        Anchor a{true,1,27,100,0};
        vise_draw_api_v1 hud{};hud.viewport_width=2560;hud.viewport_height=1440;
        Box box;
        for(int i=0;i<60;++i){
            auto text=(i/10)%2?L"调度中心：请附近警员前往支援。\n收到。":L"调度中心：请附近警员前往支援。";
            assert(layer.paint(api,hud,a,text,false,box));
            assert(box.x==std::round(box.x)&&box.y==std::round(box.y));
            assert(lastBox.w==canvasW&&lastBox.h==canvasH);
            assert(box.w==layer.width&&box.h==layer.height&&layer.pixels==36);
        }
        assert(created==1&&uploads==6&&destroyed==0);
        assert(layer.paint(api,hud,a,L"收到",false,box));
        for(int y=0;y<canvasH;y++)for(int x=0;x<canvasW;x++)
            if(x>=layer.width||y>=layer.height)assert(!uploaded[4*(y*canvasW+x)+3]);
        hud.viewport_width=3840;hud.viewport_height=2160;a.scale=200;
        assert(layer.paint(api,hud,a,L"中文",false,box)&&layer.pixels==108);
        assert(layer.paint(api,hud,a,std::wstring(160,L'字'),false,box));
        layer.clear(api);
        assert(created==destroyed);
        draws=0;
    }
    Runtime r;
    r.root=fs::temp_directory_path()/(L"lc-layout-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(us()));
    auto dir=r.root/L"plugins/LeonidaCue";
    assert(fs::create_directories(dir));
    r.configure();
    auto& d=r.live.ui->display;
    assert(!d.connect(&host,{}));
    assert(d.connect(&host,api)&&!d.ready());
    drawFrame();assert(d.ready()&&!draws);
    auto togglePanel=[&](){r.controls(true,true);r.controls(true,false);};
    r.live.selected=0;
    togglePanel();
    auto model=r.panelModel("ready");
    assert(!model.testing&&model.page==menu::Page::Levels);
    assert(d.setPanel(model));int count=uploads;
    drawFrame();drawFrame();assert(uploads==count+1&&lastBox.h<1080);
    using enum menu::Action;
    auto refresh=[&]{
        assert(d.setPanel(r.panelModel("ready")));drawFrame();return d.geometry(r.mouse.pos);
    };
    auto press=[&](menu::Action action,int index=0,float fraction=.5f){
        auto frame=refresh();
        auto it=std::find_if(frame.controls.begin(),frame.controls.end(),[&](auto h){return h.action==action&&h.index==index;});
        assert(it!=frame.controls.end());
        auto box=it->area;
        float x=box.x+fraction*box.w,y=box.y+box.h/2;
        r.pointer(frame,x,y,true);r.pointer(frame,x,y,false);
    };
    press(Threshold,3);assert(r.live.thresholds[3].db==-45);
    press(Reset);assert(r.live.thresholds[3].db==Live::defaults[3].db);
    press(Layout);press(Select,2);press(Mode,1);press(Align,2);press(Scale);press(Backdrop,0,.25f);
    auto& style=d.anchors[2];
    assert(style.custom&&style.align==2&&style.scale==125&&style.backdrop==25);
    auto board=refresh();auto b=board.captions[2];assert(b.w>0);
    auto drag=[&](float x,float y,float dx,float dy){
        r.pointer(board,x,y,true);r.pointer(board,x+dx,y+dy,true);r.pointer(board,x+dx,y+dy,false);
    };
    drag(b.x+b.w/2,b.y+b.h/2,192,108);assert(style.x==60&&style.y==71);
    board=refresh();b=board.captions[2];
    drag(b.x+b.w,b.y+b.h,40,10);assert(style.scale>125);
    press(Save);
    CaptionDisplay reload;reload.configure(dir/L"Display.ini");
    assert(!r.layout.active&&reload.anchors==d.anchors&&reload.anchors[2].scale>125);
    press(Layout);press(Mode,0);assert(!style.custom);
    press(Cancel);assert(!r.layout.active&&d.anchors==reload.anchors);
    press(Layout);press(Reset);togglePanel();
    assert(!r.layout.active&&!r.panel&&reload.anchors==d.anchors);
    togglePanel();
    r.testMode=true;r.audioError=12;
    press(Diagnostics);assert(r.panelModel("ready").note.find(L"录音错误 12")!=std::wstring::npos);
    press(Return);
    press(Close);assert(!r.panel);
    assert(r.panelModel("off").page==menu::Page::Hidden);
    d.setPanel({});d.anchors[0].custom=true;d.anchors[2].custom=false;
    auto now=d.clockMs();
    d.publish({{91,now+3000,0,"字幕第一句"},{92,now,1,"过期"},{93,now+3000,2,"原生"}},now);
    drawFrame();assert(d.visible(91)&&!d.visible(92)&&!d.visible(93));
    // A delayed script callback used to discard a still-current line at 300 ms.
    d.publish({{91,now+3000,0,"字幕第一句"}},now-350);
    count=uploads;drawFrame();assert(d.visible(91)&&uploads==count);
    rejectDraw=1;drawFrame();assert(d.visible(91)&&d.ready());
    rejectUpload=1;
    d.anchors[0].align=0;d.anchors[0].x=1;d.anchors[3].custom=true;
    d.publish({{91,now+3000,0,"字幕第二句"},{94,now+3000,3,"歌词"}},now);
    drawFrame();assert(d.visible(91)&&d.visible(94));
    Live::Source source;
    source.ticket.line.kind=0;source.ticket.line.token=91;source.ticket.line.end=1000;
    source.ticket.deadline=now+500;source.advanced=now;
    std::vector<Live::Ticket*> opts;
    r.live.trace.now=now+70;r.live.recoverReadMiss(source,opts);
    assert(opts.size()==1&&opts.front()->line.position==570&&source.ticket.deadline==now+500);
    opts.clear();r.live.trace.now=now+146;r.live.recoverReadMiss(source,opts);assert(opts.empty());
    source.advanced=now+146;source.ticket.done=true;r.live.recoverReadMiss(source,opts);assert(opts.empty());
    failLeft=true;drawFrame();assert(!d.visible(91)&&d.visible(94)&&d.ready()&&d.custom(0));
    drawFrame();drawFrame();assert(!d.custom(0)&&d.custom(3)&&d.ready());
    failLeft=false;d.preview(0);drawFrame();assert(d.custom(0)&&d.visible(91));
    d.preview(-1);d.publish({},now+100);drawFrame();assert(!d.visible(91)&&!d.visible(94));
    std::cout<<"PASS integer placement, 60 frames, canvas reuse, padding, stale reads, recovery and lane isolation\n";
    d.disconnect(&host);assert(!hudCallback&&created==destroyed);
    fs::remove(dir/L"Display.ini");fs::remove(dir);fs::remove(dir.parent_path());fs::remove(r.root);
    std::cout<<"PASS in-game HUD, mouse drag, resize, sliders, controls, Chinese alpha, reuse, save/cancel and fallback\n";
}
