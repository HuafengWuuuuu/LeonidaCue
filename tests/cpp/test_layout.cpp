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
    {
        // LARP locks the OS pointer to the centre even during a drag.
        menu::Pointer pos;
        auto game=HWND(1),sink=HWND(2);
        PanelMotion motion;
        motion.start(game,sink,10);
        MSLLHOOKSTRUCT first{};first.pt={640,380};
        assert(motion.acceptLow(game,11,WM_LBUTTONDOWN,first));
        assert(motion.clicked&&!motion.dx&&!motion.dy);
        motion.start(game,game,100);
        RAWINPUT packet{};
        packet.header.dwType=RIM_TYPEMOUSE;
        packet.data.mouse.lLastX=-250;packet.data.mouse.lLastY=100;
        assert(motion.accept(game,game,101,packet));
        motion.frame(pos,{500,400},1000,800,true);
        assert(pos.draw&&pos.x==.25f&&pos.y==.625f);
        motion.frame(pos,{500,400},1000,800,true);
        assert(pos.x==.25f&&pos.y==.625f);
        assert(motion.accept(game,game,103,packet));
        assert(motion.accept(game,game,104,packet));
        motion.frame(pos,{500,400},1000,800,true);
        assert(pos.x==0&&pos.y==.875f);
        // VODKA can use a dedicated message-only mouse receiver.
        motion.start(game,sink,110);
        assert(!motion.accept(game,game,111,packet));
        assert(!motion.accept(sink,sink,111,packet));
        packet.header.dwType=RIM_TYPEKEYBOARD;
        assert(!motion.accept(sink,game,111,packet));
        packet.header.dwType=RIM_TYPEMOUSE;
        packet.data.mouse.usButtonFlags=RI_MOUSE_LEFT_BUTTON_DOWN;
        assert(motion.accept(sink,game,111,packet));
        motion.frame(pos,{640,300},1000,800,true);
        assert(!pos.draw&&pos.x==.64f&&pos.y==.375f&&motion.clicked);
        assert(!motion.accept(sink,game,3000,packet));
        motion={};
        assert(!motion.accept(sink,game,112,packet));
        std::cout<<"PASS locked cursor, consecutive deltas, independent camera window, focus and timeout\n";
    }
    {
        // Exercise actual Windows raw-mouse registration in this isolated test
        // process. Neither window is visible or accepts background input.
        auto window=[](){return CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);};
        auto game=window();
        assert(game);
        std::atomic<HWND> sink{};
        std::thread worker([&]{
            auto target=window();assert(target);sink=target;
            MSG msg{};
            while(GetMessageW(&msg,nullptr,0,0)>0)DispatchMessageW(&msg);
            DestroyWindow(target);
        });
        while(!sink.load())Sleep(1);
        RAWINPUTDEVICE device{1,2,0,game};
        assert(RegisterRawInputDevices(&device,1,sizeof device));
        PanelMouseRoute route;
        route.refresh(game,100);
        assert(route.filter&&route.receiver==game);
        device.hwndTarget=sink.load();
        assert(RegisterRawInputDevices(&device,1,sizeof device));
        route.refresh(game,400);
        assert(route.filter&&route.receiver==sink.load());
        {
            std::lock_guard lock(route.guard);
            assert(route.active(game,400)&&!route.active(sink.load(),400));
            assert(!route.active(game,901)); // no sample from the panel for >500ms
        }
        route.stop();
        {
            std::lock_guard lock(route.guard);
            assert(!route.suppressRaw&&!route.active(game,401)&&!route.active(nullptr,401));
        }
        route.stop();
        assert(!route.filter&&!route.receiver&&route.registeredMouse(game)==sink.load());
        device.dwFlags=RIDEV_REMOVE;device.hwndTarget=nullptr;
        assert(RegisterRawInputDevices(&device,1,sizeof device));
        route.refresh(game,700);assert(!route.filter);
        route.stop();
        PostThreadMessageW(GetWindowThreadProcessId(sink.load(),nullptr),WM_QUIT,0,0);
        worker.join();DestroyWindow(game);
        std::cout<<"PASS Windows in-process mouse routing, worker thread handoff and registration preservation\n";
    }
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
        for(int px:{12,18,27,36,54,108}){
            int w{},h{};std::vector<uint8_t> pixels;
            Bitmap bitmap;
            assert(bitmap.render(L"调度中心: 嫌犯驶入市区。",px,1018,1,w,h,pixels,5,0xffd16a));
            BITMAP info{};
            assert(GetObjectW(bitmap.image,sizeof info,&info));
            assert(info.bmWidth==Bitmap::samples(px)*w&&info.bmHeight==Bitmap::samples(px)*h);
            assert(pixels.size()==size_t(w)*h*4&&w<=1024&&h<=1024);
            int soft=0,outline=0,body=0,head=0;
            for(size_t p=0;p<pixels.size();p+=4){
                auto a=pixels[p+3],r=pixels[p],g=pixels[p+1],b=pixels[p+2];
                if(!a)assert(!(r||g||b));
                if(a>0&&a<255)++soft;
                if(a>180&&r<20)++outline;
                if(a>215&&r>200&&r==g&&g==b)++body;
                if(a>215&&r>200&&b<140&&g>b)++head;
            }
            assert(soft&&outline&&body&&head);
        }
        std::cout<<"PASS supersampled speaker and body masks at 12 to 108 px, transparent edges and outline\n";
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
        assert(labels.assign(1000,1150,2300)=='B'); // only B has finished
        assert(labels.assign(88,1150,2300)=='A');
        auto styled=CaptionDisplay::format(t.line,5600,'A');
        assert(styled.text=="路人: 你好"&&styled.prefix==strlen("路人:"));
        assert(styled.rgb!=CaptionDisplay::format(t.line,5600,'B').rgb);
        CaptionDisplay hidden;hidden.showSpeaker=false;
        auto without=hidden.formatCurrent(t.line,5600,'A');
        assert(without.text=="你好"&&!without.prefix&&without.rgb==0xffffff);
        t.line.kind=3;t.line.text="♪ 晚安 ♪";
        assert(!CaptionDisplay::format(t.line,1000).prefix);
        assert(labels.assign(999,18000,18900)=='A');
    }
    {
        for(int align=0;align<3;++align){
            int w{},h{};std::vector<uint8_t> pixels;
            assert(Bitmap{}.render(L"路人 A: 今晚去海边看看吗？",30,150,align,w,h,pixels,5,0x71ddff));
            int blue=0,white=0;
            for(int i=0;i<w*h;i++)if(pixels[4*i+3]>225){
                auto r=pixels[4*i],b=pixels[4*i+2];
                if(b>220&&r<130){++blue;assert(i/w<48);}
                if(r>220&&b>220)++white;
            }
            assert(blue>50&&white>150&&h>80);
        }
        std::cout<<"PASS prefix tint, white body and wrapped CJK on all alignments\n";
    }
    {
        MenuInput input;
        vise_host_api_v1 game{};
        std::vector<uint64_t> calls;
        game.ctx=&calls;
        game.invoke_native=[](void* ctx,uint64_t hash,vise_native_ctx_v1* c)->vise_status_t{
            assert(hash==0xf863094301664992ull&&c->arg_count==3&&!c->args[0]&&!c->args[2]);
            static_cast<std::vector<uint64_t>*>(ctx)->push_back(c->args[1]);return VISE_OK;
        };
        input.blockGame(&game,true,true,false,true);
        assert(calls.empty());
        input.owns=true;
        input.blockGame(&game,true,true,false,false);
        size_t n=calls.size();
        assert(n==24);
        for(auto code:{0xa987235fu,0xd2047988u,0x07ce1e61u,0xf84fa74fu,0xf4330038u})
            assert(std::count(calls.begin(),calls.end(),code)==1);
        input.blockGame(&game,true,true,true,true);
        // A second shortcut press while a mouse button is still reported
        // down must never keep suppressing the camera.
        input.owns=false;
        calls.clear();
        input.blockGame(&game,true,true,true,true,100);assert(input.draining);
        input.blockGame(&game,true,true,false,true,116);
        assert(std::count(calls.begin(),calls.end(),0x07ce1e61u)==2);
        for(auto look:{0xa987235fu,0xd2047988u,0xc0651d40u,0x8ed92e16u,0x08f8bc6du,0xa1eb1353u,
                       0x9959a6f0u,0x39ccabd5u})
            assert(std::find(calls.begin(),calls.end(),look)==calls.end());
        input.blockGame(&game,true,true,false,false,132);assert(!input.draining);
        assert(std::count(calls.begin(),calls.end(),0x07ce1e61u)==3);
        auto released=calls.size();
        input.blockGame(&game,true,true,false,false);
        input.blockGame(&game,false,true,true,true);
        input.blockGame(&game,true,false,true,true);
        assert(!input.draining&&calls.size()==released);
        // Exercise the actual toggle path. A stale down bit cannot extend
        // the deadline. A later open/close gets an independent guard.
        Runtime rt;
        static int captures,menus;
        rt.mouse.capture=[](int state){assert(!state);++captures;};
        rt.mouse.menuOpen=[](int state){assert(!state);++menus;};
        for(int i=1;i<=3;++i){
            rt.controls(true,true);rt.controls(true,false);assert(rt.panel);
            rt.mouse.owns=true;
            rt.mouse.blockGame(&game,true,true,false,true,1000);
            rt.controls(true,true);rt.controls(true,false);
            rt.mouse.release(); // duplicate release from handleMouse
            assert(!rt.panel&&!rt.mouse.owns&&captures==i&&menus==i);
            calls.clear();
            rt.mouse.blockGame(&game,true,true,true,true,1010);
            rt.mouse.blockGame(&game,true,true,false,true,1259);
            assert(rt.mouse.draining&&calls.size()==2*(n-8));
            assert(std::find(calls.begin(),calls.end(),0xa987235fu)==calls.end());
            calls.clear();
            rt.mouse.blockGame(&game,true,true,false,true,1260);
            rt.mouse.blockGame(&game,true,true,false,true,1400);
            assert(!rt.mouse.draining&&calls.empty());
        }
        rt.mouse.blockGame(&game,true,true,true,true,2000);
        rt.mouse.blockGame(&game,false,true,false,true,2001);
        assert(!rt.mouse.draining&&!rt.mouse.drainUntil);
        std::cout<<"PASS keyboard close restores look immediately, bounds held clicks and releases VISE once\n";
        input.owns=true;game.invoke_native=[](void*,uint64_t,vise_native_ctx_v1*){return VISE_ERR_UNAVAILABLE;};
        input.blockGame(&game,true,true,false,false);assert(input.blockFailed);
        std::cout<<"PASS gameplay input suppression, close while held, release, focus loss, unsupported build\n";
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
    {
        caption::Layer layer;
        vise_draw_api_v1 hud{};hud.viewport_width=1920;hud.viewport_height=1080;
        Box b;
        for(int align=0;align<3;++align){
            Anchor a{true,98,90,100,align};
            std::vector<caption::Line> lines{{101,L"路人 A: 在吗？",5,0x71ddff},
                {102,L"路人 B: 你们准备去哪里？",5,0xffacde},{103,L"路人 C: 好。",5,0x94efb2}};
            assert(layer.paint(api,hud,a,lines,false,b));
            auto old=layer.seats;
            auto first=layer.rasters.front(),third=layer.rasters.back();
            lines.erase(lines.begin()+1);
            std::reverse(lines.begin(),lines.end());
            assert(layer.paint(api,hud,a,lines,false,b));
            assert(layer.rasters.front()==third&&layer.rasters.back()==first);
            assert(layer.seats[0].top==old[2].top&&layer.seats[0].left==old[2].left);
            assert(layer.seats[1].top==old[0].top&&layer.seats[1].left==old[0].left);
            lines.push_back({104,L"路人 D: 出发！"});
            assert(layer.paint(api,hud,a,lines,false,b));
            assert(layer.seats[2].top==old[1].top);
            for(int n=0;n<3;++n)lines.push_back({uint64_t(105+n),std::wstring(46,L'字')});
            assert(layer.paint(api,hud,a,lines,false,b));
            for(auto& u:layer.seats){
                assert(u.top>=0&&u.top+u.height<=1080&&u.left>=0&&u.left+u.width<=1920);
                for(auto& v:layer.seats)if(u.token!=v.token)
                    assert(u.top+u.height<=v.top||v.top+v.height<=u.top);
            }
        }
        layer.clear(api);draws=0;
        std::cout<<"PASS stable seats through departure, order changes, slot reuse and six NPCs\n";
    }
    {
        NativeDialogue::Ticket t;
        cue::Choice generic;generic.text="~HC_0x142600a0~警务语音:~s~ 收到。";
        auto copy=generic;t.applyRoute(copy);
        assert(CaptionDisplay::readable(copy)=="警务语音: 收到。");
        t.scannerRoute=true;t.applyRoute(copy);
        assert(CaptionDisplay::readable(copy)=="警用无线电: 收到。");
        copy.text="~HC_0x96085f9c~调度中心:~s~ 收到。";
        t.applyRoute(copy);
        assert(CaptionDisplay::readable(copy)=="调度中心: 收到。");
        assert(CaptionDisplay::format(copy,100).rgb==0xffd16a);
    }
    {
        std::vector<Box> placed;
        for(int h:{60,270,60,60}){
            Box b{300,540.f-h/2,900,float(h)};
            int shift=avoidOverlap(b,1080,placed,0);
            assert(avoidOverlap(b,1080,{},shift)==shift);
            b.y+=shift;
            assert(b.y>=0&&b.y+b.h<=1080);
            for(auto old:placed)assert(old.y+old.h<=b.y||b.y+b.h<=old.y);
            placed.push_back(b);
        }
    }
    Runtime r;
    r.root=fs::temp_directory_path()/(L"lc-layout-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(us()));
    auto dir=r.root/L"plugins/LeonidaCue";
    assert(fs::create_directories(dir));
    auto resources=fs::path(__FILE__).parent_path().parent_path().parent_path()/L"third_party/fonts";
    wchar_t configured[4096]{};
    auto size=GetEnvironmentVariableW(L"LEONIDA_TEST_FONTS",configured,4096);
    if(size&&size<4096)resources=configured;
    fs::create_directories(dir/L"fonts");
    const wchar_t* fontFiles[]={L"NotoSansSC-Regular.otf",
        L"Custom1.ttf",L"Custom2.ttf",L"Custom3.ttf",L"Custom4.ttf",
        L"Custom5.ttf",L"Custom6.ttf",L"Custom7.ttf",L"Custom8.ttf"};
    for(auto name:fontFiles)if(fs::is_regular_file(resources/name))
        fs::copy_file(resources/name,dir/L"fonts"/name);
    std::ofstream(dir/L"song-titles.tsv",std::ios::binary)<<"00000065\t歌曲一\n000000ca\tTrack B\n";
    r.configure();
    auto& d=r.live.ui->display;
    {
        std::vector<uint8_t> prior,pixels;
        for(int slot=0;slot<9;++slot){
            if(slot>=1&&!fs::is_regular_file(resources/fontFiles[slot]))continue;
            Typeface style;d.fonts.select(style,slot);
            assert(style.slot==slot);
            Bitmap bitmap;int w,h;
            assert(bitmap.render(L"路人：欢迎来到海边！",32,940,1,w,h,pixels,0,0xffffff,style));
            if(!d.fonts.faces[slot].file.empty()){
                wchar_t actual[LF_FACESIZE]{};
                assert(GetTextFaceW(bitmap.dc,LF_FACESIZE,actual));
                assert(!_wcsicmp(actual,style.family.data()));
            }
            if(slot&&!d.fonts.faces[slot].file.empty()&&!d.fonts.faces[slot-1].file.empty())assert(pixels!=prior);
            prior=pixels;
            if(slot>=1)continue;
            int prev=0;
            for(int weight:{400,500,600,700,800}){
                style.weight=weight;
                assert(Bitmap{}.render(L"街边的对话",32,940,1,w,h,pixels,0,0xffffff,style));
                int ink=0;
                for(size_t j=0;j<pixels.size();j+=4)ink+=pixels[j]*pixels[j+3]/255;
                assert(ink>prev);prev=ink;
            }
        }
        Typeface style;style.outline=0;style.ink=2;style.weight=400;
        int w,h;
        assert(Bitmap{}.render(L"路人：你好",32,940,1,w,h,pixels,3,0x00ffff,style));
        bool cyan=false,gold=false;
        for(size_t i=0;i<pixels.size();i+=4)if(pixels[i+3]>200){
            cyan|=pixels[i]==0&&pixels[i+1]==255&&pixels[i+2]==255;
            gold|=pixels[i]==255&&pixels[i+1]==212&&pixels[i+2]==105;
        }
        assert(cyan&&gold);
        std::cout<<"PASS bundled Noto font, private face selection, separate body and label colors\n";
    }
    assert(!d.connect(&host,{}));
    static int notices;
    host.log=[](void*,vise_log_level_t level,vise_str_view_t text){
        assert(level==VISE_LOG_WARN&&std::string_view(text.data,text.len).find("overlay_draw")!=std::string_view::npos);
        ++notices;
    };
    host.query_capability=[](void*,vise_str_view_t name,int32_t* out){
        assert(std::string_view(name.data,name.len)=="overlay_draw");
        *out=0;return VISE_OK;
    };
    assert(!d.connect(&host,api)&&!hudCallback);
    assert(!d.connect(&host,api)&&!hudCallback&&notices==1);
    host.query_capability=[](void*,vise_str_view_t,int32_t* out){*out=1;return VISE_OK;};
    assert(d.connect(&host,api)&&!d.ready()&&!d.interactive());
    assert(d.connect(&host,api)); // already registered, no duplicate subscription
    for(int i=0;i<120;++i)drawFrame();
    assert(d.ready()&&!draws);
    {
        assert(d.showTitle&&d.titleTableLoaded()&&d.titleCount()==2&&d.titles.names.at(101)==L"歌曲一");
        cue::Choice song{};song.kind=3;song.track=101;song.text="♪ lyric ♪";
        d.anchors[3].custom=true;
        assert(d.songText(song)=="歌曲一\n♪ lyric ♪");
        auto titledSong=song;
        titledSong.text=d.songText(titledSong);
        auto titled=d.formatCurrent(titledSong,5600);
        assert(titled.text=="歌曲一\n♪ lyric ♪"&&titled.prefix==std::string("歌曲一").size()&&
               titled.rgb==0x82f1e7);
        d.anchors[3].custom=false;d.anchors[3].notification=true;
        assert(d.songText(song)=="歌曲一\n♪ lyric ♪");
        d.anchors[3].notification=false;
        assert(d.songText(song)=="歌曲一: ♪ lyric ♪");
        d.showTitle=false;assert(d.songText(song)==song.text);
        d.showTitle=true; song.track=303;
        assert(d.songText(song)==song.text);
        song.track=101;
        d.anchors[3].notification=true;
        assert(d.songText(song)=="歌曲一\n♪ lyric ♪");
        assert(d.songText(song)=="歌曲一\n♪ lyric ♪");
    }
    auto togglePanel=[&](){r.controls(true,true);r.controls(true,false);};
    r.live.selected=0;
    togglePanel();
    auto model=r.panelModel("ready");
    assert(!model.testing&&model.page==menu::Page::Levels);
    assert(d.setPanel(model)&&!d.interactive());int count=uploads;
    drawFrame();drawFrame();assert(uploads==count+1&&lastBox.h<1080);
    assert(d.interactive());
    d.setPanel({});assert(!d.interactive());
    assert(d.setPanel(model)&&!d.interactive());
    rejectDraw=1;drawFrame();assert(!d.interactive()&&d.ready());
    Sleep(270);assert(!d.interactive());
    drawFrame();assert(d.interactive());
    hudCallback(hudUser,nullptr);assert(!d.interactive());
    drawFrame();assert(d.interactive());
    ++model.threshold[0];assert(d.setPanel(model));
    rejectUpload=1;drawFrame();assert(!d.interactive());
    Sleep(270);drawFrame();assert(d.interactive());
    std::cout<<"PASS panel capture waits for successful drawing and recovers after failure\n";
    using enum menu::Action;
    auto refresh=[&]{
        assert(d.setPanel(r.panelModel("ready")));drawFrame();return d.geometry(r.mouse.pos);
    };
    for(bool testing:{true,false}){
        r.testMode=testing;
        auto f=refresh();
        float width=0,right=f.panel.x;
        int n=0;
        for(auto& hit:f.controls){
            if(hit.action!=Speaker&&hit.action!=Reset&&hit.action!=Diagnostics&&hit.action!=Layout)continue;
            auto b=hit.area;
            if(!n)width=b.w;
            assert(b.w==width&&b.x>right&&b.x+b.w<f.panel.x+f.panel.w);
            assert(f.hit(b.x+b.w/2,b.y+b.h/2,0).action==hit.action);
            right=b.x+b.w;++n;
        }
        assert(n==(testing?4:3));
    }
    auto press=[&](menu::Action action,int index=0,float fraction=.5f){
        auto frame=refresh();
        auto it=std::find_if(frame.controls.begin(),frame.controls.end(),[&](auto h){return h.action==action&&h.index==index;});
        assert(it!=frame.controls.end());
        auto box=it->area;
        float x=box.x+fraction*box.w,y=box.y+box.h/2;
        r.pointer(frame,x,y,true);r.pointer(frame,x,y,false);
    };
    assert(weightStep(100)==400&&weightStep(445)==400&&weightStep(647)==600&&weightStep(900)==800);
    press(Filter);
    press(Threshold,3);assert(r.live.thresholds[3].db==-45);
    press(Reset);assert(r.live.thresholds[3].db==Live::defaults[3].db);
    for(auto& value:r.live.thresholds)assert(!value.enabled);
    press(Threshold,1,0.6f);
    Live check;check.configureLevels(dir/L"Levels.ini");
    assert(check.thresholds[1].db==-36);
    for(auto& value:check.thresholds)assert(!value.enabled);
    press(Filter);
    press(Category,1);press(Label,2);
    press(SongTitle,3);assert(!d.showTitle);
    CaptionDisplay settings;settings.configure(dir/L"Display.ini");assert(!settings.showTitle);
    press(SongTitle,3);assert(d.showTitle);
    assert(!settings.enabled(1)&&settings.enabled(0)&&!settings.speaker(2)&&settings.speaker(1)&&settings.speaker(3));
    settings.fonts.clear();
    press(Category,1);press(Label,2);
    auto lockFile=[&](const wchar_t* file){
        HANDLE h=CreateFileW((dir/file).c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        assert(h!=INVALID_HANDLE_VALUE);return h;
    };
    auto locked=lockFile(L"Display.ini");
    press(SongTitle,3);assert(d.showTitle&&r.layout.message==3);
    press(Speaker);assert(d.showSpeaker&&r.layout.message==3);
    press(Label,1);assert(d.speaker(1)&&r.layout.message==3);
    press(Category,2);assert(d.enabled(2)&&r.layout.message==3);
    CloseHandle(locked);
    locked=lockFile(L"Levels.ini");
    press(Threshold,1);assert(r.live.thresholds[1].db==-36&&r.layout.message==4);
    CloseHandle(locked);
    press(Speaker);assert(!d.showSpeaker);
    for(unsigned i=0;i<4;++i){
        auto withLabel=CaptionDisplay::example(i,true);
        auto hidden=CaptionDisplay::example(i,false);
        if(i==3)assert(withLabel.prefix==4&&withLabel.rgb==0x82f1e7&&
                       withLabel.text.starts_with(L"歌曲名称\n")&&hidden==withLabel);
        else assert(withLabel.prefix&&hidden.prefix==0&&hidden.text==withLabel.text.substr(withLabel.prefix+1));
    }
    {
        CaptionDisplay lanes;
        lanes.anchors[2].custom=lanes.anchors[3].custom=true;
        lanes.publish({{11,3000,2,"news"},{12,5000,3,"old song"}},100);
        lanes.publish({},190);
        assert(lanes.presenting(11)&&lanes.presenting(12));
        lanes.publish({{13,4500,3,"new song"}},200);
        assert(lanes.presenting(11)&&lanes.presenting(13)&&!lanes.presenting(12));
        cue::Choice a;a.token=14;a.kind=2;a.plain="新闻";a.text="电台: 新闻";
        lanes.publish({lanes.formatCurrent(a,5000)},300);
        voice::Lines originals{"新闻"};
        lanes.publish({},400,&originals);
        assert(!lanes.presenting(14)&&lanes.presenting(13));
        lanes.anchors[3].custom=false;
        lanes.publish({},500);
        assert(!lanes.hasRows());
    }
    press(Speaker);assert(d.showSpeaker);
    press(Layout);press(Select,1);press(Mode,1);
    assert(d.anchors[1].notification&&!d.anchors[1].custom);
    press(Cancel);
    press(Layout);press(Select,2);press(Mode,2);press(Align,2);press(Scale);press(Backdrop,0,.25f);
    auto& style=d.anchors[2];
    assert(style.custom&&style.align==2&&style.scale==125&&style.backdrop==25);
    auto board=refresh();auto b=board.captions[2];assert(b.w>0);
    auto drag=[&](float x,float y,float dx,float dy){
        r.pointer(board,x,y,true);r.pointer(board,x+dx,y+dy,true);r.pointer(board,x+dx,y+dy,false);
    };
    drag(b.x+b.w/2,b.y+b.h/2,192,108);assert(style.x==60&&style.y==71);
    board=refresh();b=board.captions[2];
    drag(b.x+b.w,b.y+b.h,40,10);assert(style.scale>125);
    auto enlarged=style;
    press(Undo);assert(style.scale==125&&style.x==60);
    press(Undo);assert(style.x==50&&style.y==61);
    press(Redo);press(Redo);assert(style==enlarged);
    press(Select,0);press(Undo);assert(r.live.selected==2&&style.scale==125);
    press(Redo);assert(style==enlarged);
    std::vector<int> slots{0};
    for(int slot=1;slot<9;++slot)
        if(fs::is_regular_file(resources/fontFiles[slot]))slots.push_back(slot);
    press(FaceStep,1);assert(style.type.slot==slots[1%slots.size()]);
    press(FaceStep,1);press(Weight,0,.75f);press(Outline,0,.75f);press(InkColor,5);
    int applied=slots[2%slots.size()];
    assert(style.type.slot==applied&&style.type.weight==700&&style.type.ink==5&&style.type.outline==4.5f);
    auto before=d.anchors;
    press(ApplyType);
    for(int i=0;i<4;++i){
        assert(d.anchors[i].type==style.type&&d.anchors[i].custom==before[i].custom);
        assert(d.anchors[i].scale==before[i].scale&&d.anchors[i].x==before[i].x);
    }
    press(Undo);assert(d.anchors==before);
    press(Redo);assert(d.anchors[1].type.slot==applied);
    press(FaceStep,1);assert(style.type.slot==slots[3%slots.size()]&&d.anchors[1].type.slot==applied);
    press(Save);
    CaptionDisplay reload;reload.configure(dir/L"Display.ini");
    assert(!r.layout.active&&reload.anchors==d.anchors&&reload.anchors[2].scale>125);
    press(Layout);press(Mode,0);assert(!style.custom&&!style.notification);
    press(Undo);assert(style.custom);
    press(Align,1);assert(!r.panelModel("ready").canRedo);
    press(Cancel);assert(!r.layout.active&&d.anchors==reload.anchors);
    press(Layout);press(Reset);locked=lockFile(L"Display.ini");
    static int released,cleared;
    r.mouse.capture=[](int state){assert(!state);++released;};
    r.mouse.menuOpen=[](int state){assert(!state);++cleared;};
    auto draft=d.anchors;
    for(int i=1;i<=5;++i){
        r.mouse.owns=true;
        if(i==1)togglePanel();
        if(i==2)press(Close);
        if(i==3)r.handleMouse(false,false);
        if(i==4)r.handleMouse(true,true);
        if(i==5)press(Save);
        assert(!r.panel&&!r.mouse.owns&&!r.layout.active&&r.layout.message==3);
        assert(released==i&&cleared==i&&d.anchors==draft);
        r.handleMouse(true,false);
        assert(!r.panel&&!r.mouse.owns&&released==i&&cleared==i);
        togglePanel();assert(r.panel&&r.layout.active&&d.anchors==draft);
        refresh();
    }
    CloseHandle(locked);togglePanel();
    reload.configure(dir/L"Display.ini");
    assert(!r.layout.active&&!r.panel&&reload.anchors==draft);
    togglePanel();press(Layout);press(Align,2);
    locked=lockFile(L"Display.ini");togglePanel();CloseHandle(locked);
    togglePanel();press(Cancel);assert(d.anchors==draft&&!r.layout.active);
    std::cout<<"PASS locked layout releases input on hotkey, close, blur, escape and save; draft retry and discard\n";
    r.testMode=true;r.audioError=12;
    press(Diagnostics);assert(r.panelModel("ready").note.find(L"录音错误 12")!=std::wstring::npos);
    press(Return);
    press(Close);assert(!r.panel);
    assert(r.panelModel("off").page==menu::Page::Hidden);
    d.setPanel({});d.anchors[0].custom=true;d.anchors[2].custom=false;
    struct Journal : cue::EventTap {
        std::vector<std::string> events;
        void push(const char* name,const cue::Choice& c,U,P,P)override{
            if(c.token==91)events.push_back(name);
        }
    } journal;
    cue::Trace hudTrace;hudTrace.tap=&journal;
    d.drainHud(hudTrace);
    auto now=d.clockMs();
    d.publish({{91,now+3000,0,"字幕第一句"},{92,now,1,"过期"},{93,now+3000,2,"原生"}},now);
    drawFrame();assert(d.visible(91)&&!d.visible(92)&&!d.visible(93));
    // An empty intermediate snapshot does not clear an active sentence.
    d.publish({},now+100);drawFrame();assert(d.visible(91));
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
    d.drainHud(hudTrace);
    assert((journal.events==std::vector<std::string>{"hud_show","hud_draw_error","hud_draw_error","hud_draw_error"}));
    failLeft=false;d.preview(0);drawFrame();assert(d.custom(0)&&!d.visible(91));
    d.preview(-1);drawFrame();drawFrame();d.drainHud(hudTrace);
    assert(journal.events.size()==5&&journal.events.back()=="hud_show");
    d.clear();drawFrame();assert(!d.visible(91)&&!d.visible(94)&&d.titleTableLoaded()&&d.titleCount()==2);
    std::cout<<"PASS integer placement, 60 frames, canvas reuse, padding, stale reads, recovery and lane isolation\n";
    d.drainHud(hudTrace);assert(journal.events.size()==6&&journal.events.back()=="hud_hide");
    for(int i=0;i<120;++i)drawFrame();
    const auto beforeWake=draws;
    d.preview(0);drawFrame();assert(draws>beforeWake);
    d.preview(-1);drawFrame();drawFrame();
    auto wake=CaptionDisplay::clockMs();
    d.publish({{99,wake+3000,0,"唤醒字幕"}},wake);drawFrame();
    assert(d.visible(99));
    d.clear();drawFrame();assert(!d.visible(99));
    d.disconnect(&host);assert(!hudCallback&&created==destroyed);
    d.fonts.clear();reload.fonts.clear();
    for(auto name:fontFiles)fs::remove(dir/L"fonts"/name);
    fs::remove(dir/L"song-titles.tsv");fs::remove(dir/L"fonts");fs::remove(dir/L"Levels.ini");fs::remove(dir/L"Display.ini");fs::remove(dir);fs::remove(dir.parent_path());fs::remove(r.root);
    std::cout<<"PASS in-game HUD, mouse drag, resize, sliders, controls, Chinese alpha, reuse, save/cancel and fallback\n";
}
