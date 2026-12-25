#pragma once
#include "cue.hpp"
#include "hud.hpp"
#include "fonts.hpp"
#include "song_titles.hpp"
#include "menu.hpp"
#include "lifecycle_gate.hpp"
#include <atomic>
#include <mutex>
#include <chrono>
#include <unordered_set>

class CaptionDisplay {
public:
    using Anchor=caption::Anchor;
    using Layout=caption::Layout;
    struct Row {
        uint64_t token{},until{};
        uint32_t kind{};
        std::string text;
        size_t prefix{};
        uint32_t rgb=0xffffff;
        std::string plain,next;
        uint32_t track{},station{},cue{};
        bool operator==(const Row&)const=default;
    };
    Layout anchors=caption::defaults; // script thread only
    caption::Fonts fonts;
    bool showSpeaker=true,showTitle=true;
    caption::SongTitles titles;
    size_t titleCount()const{return titles.size();}
    bool titleTableLoaded()const{return titles.loaded;}
    bool hasSongTitle(uint32_t track)const{return titles.has(track);}
    std::string songText(const cue::Choice& c)const{
        // The cue already represents the currently admitted song.  Look up
        // its native track ID directly instead of requiring a separate
        // announcement timer, which can be reset by a brief receiver gap.
        if(c.kind!=3||!showTitle||!enabled(3))return c.text;
        auto it=titles.names.find(c.track);
        if(it==titles.names.end())return c.text;
        int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,it->second.data(),int(it->second.size()),nullptr,0,nullptr,nullptr);
        if(n<=0)return c.text;
        std::string title(n,'\0');
        if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,it->second.data(),int(it->second.size()),title.data(),n,nullptr,nullptr))return c.text;
        return (anchors[3].custom||anchors[3].notification)?title+"\n"+c.text:title+": "+c.text;
    }
    std::array<bool,4> categories{true,true,true,true};
    std::array<bool,3> labels{true,true,true};
    bool enabled(unsigned kind)const{return kind<categories.size()&&categories[kind];}
    bool speaker(unsigned kind)const{return kind==3||(kind<labels.size()&&showSpeaker&&labels[kind]);}
    static Row format(const cue::Choice& c,uint64_t until,char letter=0,bool includeSpeaker=true){
        Row row{c.token,until,c.kind,c.text};
        row.plain=c.plain;
        if(!includeSpeaker&&c.kind!=3){
            row.text=bodyText(c);
            row.prefix=0;
            row.rgb=0xffffff;
            return row;
        }
        if(c.kind==3||!c.text.starts_with("~HC_0x"))return row;
        auto marker=c.text.find('~',1),reset=c.text.find("~s~");
        if(marker==std::string::npos||reset==std::string::npos||reset<=marker+1)return row;
        row.prefix=reset-marker-1;
        row.text=c.text.substr(marker+1,row.prefix)+c.text.substr(reset+3);
        // Native color keys are palette identifiers, not RGB values.
        static constexpr uint32_t people[]{0x71ddff,0xffacde,0x94efb2,0xffd286,0xc6acff,0x82f1e7};
        if(c.kind==1)row.rgb=letter>='A'&&letter<='Z'?people[(letter-'A')%6]:0x71ddff;
        else if(c.kind==2)row.rgb=0x82f1e7;
        else if(row.text.starts_with("调度"))row.rgb=0xffd16a;
        else if(row.text.starts_with("机组警员:"))row.rgb=0xffab63;
        else if(row.text.starts_with("军方:"))row.rgb=0xc1d67d;
        else row.rgb=0xff8985;
        return row;
    }
    static std::string bodyText(const cue::Choice& c){
        if(c.kind==3)return c.text;
        if(!c.plain.empty())return c.plain;
        auto marker=c.text.find("~s~");
        return marker==std::string::npos?c.text:c.text.substr(marker+3);
    }
    Row formatCurrent(const cue::Choice& c,uint64_t until,char letter=0)const{
        auto row=format(c,until,letter,speaker(c.kind));
        // Music uses a two-line custom/notification layout.  Keep the title
        // as the label run so it follows the lane alignment and uses the
        // music speaker color, while the lyric line remains white.
        if(c.kind==3&&showTitle&&enabled(3)&&
           (anchors[3].custom||anchors[3].notification)){
            if(auto split=row.text.find('\n');split!=std::string::npos&&split){
                row.prefix=split;
                row.rgb=0x82f1e7;
            }
        }
        if(c.kind<4&&anchors[c.kind].custom){
            const auto& style=anchors[c.kind];
            if(c.kind==3){
                row.track=c.track;row.station=c.station;row.cue=c.cue;
                // Strip only LC's wrapper. Keep the title and source punctuation intact.
                auto start=row.prefix?row.prefix+1:0;
                std::string_view lyric(row.text);lyric.remove_prefix(start);
                if(lyric.starts_with("♪ ")&&lyric.ends_with(" ♪")&&lyric.size()>=8){
                    row.text.resize(row.text.size()-4);row.text.erase(start,4);
                }
                if(style.rolling&&!c.next.empty()){
                    row.next=c.next;
                    if(style.bilingual&&!c.nextOriginal.empty()&&c.nextOriginal!=c.next)row.next+="\n"+c.nextOriginal;
                }
            }
            if(style.bilingual&&!c.original.empty()&&c.original!=c.plain)row.text+="\n"+c.original;
        }
        return row;
    }
    static std::string readable(const cue::Choice& c){return format(c,0).text;}
    static caption::Line example(unsigned kind,bool includeSpeaker){
        static const caption::Line samples[]{
            {0,L"调度中心: 附近有巡逻车吗？",5,0xffd16a},
            {0,L"路人 A: 晚上一起去海边吗？",5,0x71ddff},
            {0,L"电台: 接下来请欣赏",3,0x82f1e7},
            {0,L"歌曲名称\n沿着海岸一路向南",4,0x82f1e7}};
        auto line=samples[kind];
        // Music titles are part of the lyric presentation and remain visible
        // even when the three dialogue speaker labels are hidden.
        if(!includeSpeaker&&line.prefix&&kind!=3){
            line.text.erase(0,line.prefix+1);
            line.prefix=0;
            line.rgb=0xffffff;
        }
        return line;
    }
    static uint64_t clockMs(){
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    bool ready()const{
#ifdef LC_TEST
        if(!connected())return !failed;
#endif
        const auto lastBeat=beat.load();
        return !failed&&lastBeat&&lastBeat+1000>=clockMs();
    }
    unsigned available()const{return ready()?15u&~failedLanes.load():0u;}
    bool custom(unsigned kind)const{return enabled(kind)&&anchors[kind].custom&&(available()&(1u<<kind));}
    bool notification(unsigned kind)const{return enabled(kind)&&!anchors[kind].custom&&anchors[kind].notification;}
    bool native(unsigned kind)const{return enabled(kind)&&!anchors[kind].custom&&!anchors[kind].notification;}
    bool hasRows()const{return !current.empty();}
    bool presenting(uint64_t token)const{
        return std::any_of(current.begin(),current.end(),[&](auto& r){return r.token==token;});
    }
    bool visible(uint64_t token)const{
        std::lock_guard guard(lock);
        return std::find(painted.begin(),painted.end(),token)!=painted.end();
    }
    void ensureConfigured(const std::filesystem::path& file){
        if(path!=file)configure(file);
    }
    void configure(const std::filesystem::path& file){
        path=file;anchors=caption::defaults;
        fonts.load(file.parent_path()/L"fonts");
        titles.load(file.parent_path()/L"song-titles.tsv");
        showTitle=GetPrivateProfileIntW(L"Display",L"MusicTitle",1,file.c_str())!=0;
        for(int i=0;i<4;i++){
            wchar_t value[20]{};
            std::wstring name(names[i]);
            GetPrivateProfileStringW(L"Display",name.c_str(),L"Native",value,20,file.c_str());
            auto& a=anchors[i];
            a.custom=!_wcsicmp(value,L"Custom");
            a.notification=!_wcsicmp(value,L"Notification")||!_wcsicmp(value,L"NativeNotification");
            auto read=[&](const wchar_t* suffix,int& dest,int lo,int hi){
                int n=GetPrivateProfileIntW(L"Display",(name+suffix).c_str(),dest,file.c_str());
                if(n>=lo&&n<=hi)dest=n;
            };
            categories[i]=GetPrivateProfileIntW(L"Display",(name+L"Visible").c_str(),1,file.c_str())!=0;
            if(i<3)labels[i]=GetPrivateProfileIntW(L"Display",(name+L"Speaker").c_str(),1,file.c_str())!=0;
            read(L"X",a.x,1,99);read(L"Y",a.y,1,99);read(L"Scale",a.scale,50,200);
            read(L"Align",a.align,0,2);read(L"Backdrop",a.backdrop,0,100);
            int legacy=0;
            read(L"MaxWidthPct",legacy,20,100);a.widthBP=legacy*100;
            read(L"WidthBP",a.widthBP,0,10000);
            read(L"XFine",a.xFine,-100,100);
            read(L"TextOpacity",a.opacity,0,100);
            int dual=0;read(L"Bilingual",dual,0,1);a.bilingual=dual!=0;
            if(i==3){
                int roll=0;read(L"Rolling",roll,0,1);a.rolling=roll!=0;
                read(L"NextScale",a.nextScale,50,150);
                read(L"NextOpacity",a.nextOpacity,0,100);
            }
            if(a.x*100+a.xFine<0||a.x*100+a.xFine>10000)a.xFine=0;
            int rawFont=a.type.slot;
            read(L"Font",rawFont,0,12);
            std::wstring slots;
            wchar_t slotMode[20]{};
            GetPrivateProfileStringW(L"Display",L"FontSlots",L"",slotMode,20,file.c_str());
            slots=slotMode;
            // Older files used slots 5..12 for imported fonts after five
            // bundled choices. Migrate those values once to Custom1..8.
            if(slots!=L"custom9")rawFont=rawFont>=5?rawFont-4:0;
            a.type.slot=std::clamp(rawFont,0,int(fonts.faces.size())-1);
            fonts.select(a.type,a.type.slot);
            read(L"Weight",a.type.weight,100,900);
            a.type.weight=caption::weightStep(a.type.weight);
            read(L"Ink",a.type.ink,0,int(caption::palette.size())-1);
            // New files store tenths explicitly.  Older files used the four
            // integer presets under Outline, so retain those values exactly.
            int outlineTenths=GetPrivateProfileIntW(L"Display",(name+L"OutlineTenths").c_str(),-1,file.c_str());
            if(outlineTenths>=0&&outlineTenths<=60)a.type.outline=outlineTenths/10.f;
            else {
                int legacy=GetPrivateProfileIntW(L"Display",(name+L"Outline").c_str(),-1,file.c_str());
                if(legacy>=0&&legacy<=3)a.type.outline=float(legacy);
                else if(legacy>3&&legacy<=60)a.type.outline=legacy/10.f;
            }
        }
        showSpeaker=GetPrivateProfileIntW(L"Display",L"ShowSpeaker",1,file.c_str())!=0;
        preview(-1);
    }
    bool save()const{
        if(path.empty())return false;
        std::wstring text=L"[Display]\r\n";
        for(int i=0;i<4;i++){
            auto& a=anchors[i];
            std::wstring name(names[i]);
            text+=name+(a.custom?L"=Custom\r\n":a.notification?L"=NativeNotification\r\n":L"=NativeSubtitle\r\n");
            auto put=[&](const wchar_t* key,int value){text+=name+key+L"="+std::to_wstring(value)+L"\r\n";};
            put(L"Visible",categories[i]);
            if(i<3)put(L"Speaker",labels[i]);
            put(L"X",a.x);put(L"Y",a.y);put(L"Scale",a.scale);put(L"Align",a.align);put(L"Backdrop",a.backdrop);
            put(L"WidthBP",a.widthBP);put(L"XFine",a.xFine);
            put(L"TextOpacity",a.opacity);put(L"Bilingual",a.bilingual);
            if(i==3){
                put(L"Rolling",a.rolling);put(L"NextScale",a.nextScale);put(L"NextOpacity",a.nextOpacity);
            }
            put(L"Font",a.type.slot);put(L"Weight",a.type.weight);
            put(L"Ink",a.type.ink);put(L"Outline",std::lround(a.type.outline*10.f));
            put(L"OutlineTenths",std::lround(a.type.outline*10.f));
        }
        text+=L"FontSlots=custom9\r\n";
        text+=showTitle?L"MusicTitle=1\r\n":L"MusicTitle=0\r\n";
        text+=L"ShowSpeaker=";
        text+=showSpeaker?L"1\r\n":L"0\r\n";
        return writeConfig(path,text);
    }
    static bool writeConfig(const std::filesystem::path& path,const std::wstring& text){
        std::string data;
        for(auto ch:text)data.push_back(static_cast<char>(ch)); // ASCII keys and numbers only
        auto temp=path.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
        auto f=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(f==INVALID_HANDLE_VALUE)return false;
        DWORD count{};
        bool ok=WriteFile(f,data.data(),DWORD(data.size()),&count,nullptr)&&count==data.size()&&FlushFileBuffers(f);
        CloseHandle(f);
        if(ok&&MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
        DeleteFileW(temp.c_str());return false;
    }
    void preview(int selected){
        std::lock_guard guard(lock);
        positions=anchors;editing=selected>=0&&selected<4?selected:-1;
        if(editing>=0){
            hudIdle=false;
            failedLanes.fetch_and(~(1u<<editing));
        }
    }
    bool setPanel(menu::Model model){
        std::lock_guard guard(lock);
        if(model.page!=panelModel.page){
            ++panelGeneration;
            // Only an already painted panel may bridge a page transition.
            // Repeated submissions must never extend the deadline.
            const auto hidden=menu::Page::Hidden;
            pageDeadline=panelPainted&&panelModel.page!=hidden&&model.page!=hidden?clockMs()+150:0;
            panelPainted=false;
        }
        panelModel=std::move(model);
        if(panelModel.page!=menu::Page::Hidden)hudIdle=false;
        return connected()&&ready()&&panelRetryUntil.load()<=clockMs();
    }
    menu::Frame geometry(menu::Pointer point){
        std::lock_guard guard(lock);
        pointer=point;
        return frame;
    }
    bool interactive()const{return connected()&&panelPainted.load()&&ready();}
    bool pendingPage()const{
        return connected()&&ready()&&clockMs()<pageDeadline.load();
    }
    bool connected()const{return hud.connected();}
    // Called by the script thread. The HUD thread only appends bounded
    // transitions, never writes files or calls into the recording subsystem.
    void drainHud(cue::Trace& trace){
        if(!trace.f&&!trace.tap)return;
        std::vector<Transition> events;
        unsigned lost{};
        {
            std::lock_guard guard(lock);
            tracking=true;
            if(changes.empty()&&!dropped)return;
            events.swap(changes);lost=dropped;dropped=0;
        }
        for(auto& change:events){
            cue::Choice c;c.token=change.token;c.kind=change.kind;
            trace.event(change.event,c,0,change.ms>=trace.start?change.ms-trace.start:0);
        }
        if(lost)trace.event("hud_overflow",{},0,lost);
    }
    void publish(std::vector<Row> rows,uint64_t now,const std::unordered_set<std::string>* originals=nullptr,
                 bool lyricsResolved=false){
        std::erase_if(rows,[&](const Row& row){return row.until<=now;});
        // A delayed or temporarily incomplete script snapshot must not make a
        // sentence disappear before its own deadline. An exact original
        // subtitle, a mode switch or a replacement is an explicit change.
        for(const auto& old:current){
            // A completed selection already includes any short lyric hold
            // authorized by the source clock and receiver gate.
            if(old.kind==3&&lyricsResolved)continue;
            if(originals&&!old.plain.empty()&&originals->contains(old.plain))continue;
            if(old.until<=now||!custom(old.kind)||std::any_of(rows.begin(),rows.end(),[&](const Row& row){
                // A new winner replaces only its own broadcast lane.
                return row.token==old.token||(old.kind>=2&&row.kind==old.kind);
            }))continue;
            rows.push_back(old);
        }
        if(rows==current)return;
        current=std::move(rows);
        std::lock_guard guard(lock);
        pending=current;positions=anchors;
        hudIdle=false;
#ifdef LC_TEST
        if(!connected()){
            painted.clear();for(auto& row:current)painted.push_back(row.token);
        }
#endif
    }
    void clear(){
        current.clear();
        std::lock_guard guard(lock);
        // Clearing active rows must not discard static song metadata. The
        // player can briefly become unavailable during a transition while
        // the next lyric ticket still belongs to the same configured table.
        pending.clear();
    }
    bool connect(const vise_host_api_v1* host,caption::CanvasApi api=caption::CanvasApi::resolve()){
        if(connected())return true;
        if(!host||host->size<offsetof(vise_host_api_v1,unregister_hud)+sizeof(void*)||
           !host->register_hud||!host->unregister_hud||!api.valid())return false;
        // VISE 0.9.5 also reports overlay_draw=false when frame generation
        // compatibility disables the overlay. No HUD can show a warning then.
        return hud.attach(*this,[&](void* user,vise_handle_t* handle){
            int32_t available=0;
            if(host->query_capability&&
               host->query_capability(host->ctx,{"overlay_draw",12},&available)==VISE_OK&&!available){
                if(!overlayWarned&&host->log){
                    constexpr char reason[]="Leonida Cue: overlay_draw unavailable. Check VISE overlay and frame_gen_compat. Panel input disabled.";
                    host->log(host->ctx,VISE_LOG_WARN,{reason,sizeof(reason)-1});
                    overlayWarned=true;
                }
                return false;
            }
            canvas=api;
            return host->register_hud(host->ctx,callback,user,handle)==VISE_OK;
        });
    }
    void closeCallbacks(){hud.close();}
    bool drainCallbacks(lc::ContextGate<CaptionDisplay>::Clock::time_point until){return hud.drain(until);}
    bool disconnect(const vise_host_api_v1* host){
        closeCallbacks();
        if(!hud.drain(HudGate::deadline())||!hud.detach([&](vise_handle_t handle){
            return host->unregister_hud(host->ctx,handle)==VISE_OK;
        }))return false;
        failed=true;
        for(auto& layer:layers)layer.clear(canvas);
        lyrics.clear(canvas);
        panelLayer.clear(canvas);
        return true;
    }
private:
    static constexpr const wchar_t* names[]={L"Police",L"NPC",L"Radio",L"Music"};
    std::filesystem::path path;
    std::vector<Row> current,pending;
    mutable std::mutex lock;
    std::vector<uint64_t> painted;
    struct Transition {const char* event;uint64_t token,ms;unsigned kind;};
    std::vector<Transition> changes;
    bool tracking{};
    unsigned dropped{};
    std::vector<std::pair<uint64_t,unsigned>> seenRows;
    void updatePainted(std::vector<uint64_t> shown,const std::vector<Row>& rows,uint64_t now,bool preview,unsigned faults){
        if(tracking){
            auto note=[&](const char* name,uint64_t token,unsigned kind){
                if(changes.size()<256)changes.push_back({name,token,now,kind});
                else ++dropped;
            };
            for(auto [token,kind]:seenRows)if(std::find(shown.begin(),shown.end(),token)==shown.end())
                note(preview?"hud_edit":(faults&(1u<<kind))?"hud_draw_error":"hud_hide",token,kind);
            seenRows.clear();
            for(auto& row:rows){
                if(std::find(shown.begin(),shown.end(),row.token)==shown.end()){
                    if(!preview&&(faults&(1u<<row.kind))&&std::find(painted.begin(),painted.end(),row.token)==painted.end())
                        note("hud_draw_error",row.token,row.kind);
                    continue;
                }
                if(std::find(painted.begin(),painted.end(),row.token)==painted.end())
                    note("hud_show",row.token,row.kind);
                seenRows.emplace_back(row.token,row.kind);
            }
        }
        painted=std::move(shown);
    }
    Layout positions=caption::defaults;
    int editing=-1;
    std::array<unsigned,4> misses{};
    std::atomic<unsigned> failedLanes{};
    std::atomic_bool failed{};
    std::atomic<uint64_t> panelRetryUntil{};
    // A live HUD heartbeat can come from a caption-only frame. Only a
    // successful draw of the currently requested page permits capture.
    uint64_t panelGeneration{};
    std::atomic_bool panelPainted{};
    std::atomic<uint64_t> pageDeadline{};
    std::atomic<uint64_t> drawRetryUntil{};
    std::atomic<uint64_t> beat{};
    using HudGate=lc::ContextGate<CaptionDisplay>;
    lc::ContextRegistration<CaptionDisplay,vise_handle_t> hud;
    bool overlayWarned{};
    // Writers wake the HUD under lock. Only a fully cleared frame can park it.
    std::atomic_bool hudIdle{};
    caption::CanvasApi canvas{};
    std::atomic_flag rendering{};
    std::array<caption::Layer,4> layers;
    caption::LyricGroup lyrics;

    menu::Surface panelLayer;
    menu::Model panelModel;
    menu::Frame frame;
    menu::Pointer pointer;
    static void VISE_CALL callback(void* user,const vise_draw_api_v1* draw) noexcept{
        auto lease=HudGate::enter(user);
        if(!lease)return;
        auto& self=*lease;
        if(self.rendering.test_and_set(std::memory_order_acquire))return;
        struct RenderExit {
            std::atomic_flag& flag;
            ~RenderExit(){flag.clear(std::memory_order_release);}
        } renderExit{self.rendering};
        try{
            if(self.drawRetryUntil.load()>clockMs())return;
            if(!draw||draw->size<offsetof(vise_draw_api_v1,measure_text)+sizeof(void*)||
                !std::isfinite(draw->viewport_width)||!std::isfinite(draw->viewport_height)||
                draw->viewport_width<320||draw->viewport_height<200||
               draw->viewport_width>32768||draw->viewport_height>32768){
                self.pageDeadline=0;self.panelPainted=false;return;
            }
            if(!self.failed)self.render(*draw);
            self.drawRetryUntil=0;
        }catch(...){self.pageDeadline=0;self.panelPainted=false;self.drawRetryUntil=clockMs()+250;}
    }
    // Never access game objects or retain draw pointers across HUD callbacks.
    void render(const vise_draw_api_v1& draw){
        uint64_t now=clockMs();beat=now;
        // VISE dispatches this callback even with the overlay hidden. Keep
        // the heartbeat, but skip the shared model lock and empty frame work.
        if(hudIdle.load())return;
        std::vector<Row> rows;
        Layout style;int focus;
        menu::Model model;menu::Pointer cursor;
        uint64_t generation;
        bool panelOk=false;
        menu::Frame geometry{draw.viewport_width,draw.viewport_height};
        {
            std::lock_guard guard(lock);
            generation=panelGeneration;
            if(panelRetryUntil.load()<=now)model=panelModel;
            cursor=pointer;
            if(pending.empty()&&editing<0&&model.page==menu::Page::Hidden){
                lyrics.stop();frame={};updatePainted({},rows,now,false,0);
                // A retrying panel is only temporarily hidden.
                if(panelModel.page==menu::Page::Hidden)hudIdle=true;
                return;
            }
            style=positions;focus=editing;
            // A delayed script callback is not an instruction to hide a cue.
            // Explicit clears and each cue's original deadline remain authoritative.
            for(auto& row:pending)
                if(row.kind<4&&style[row.kind].custom&&row.until>now)rows.push_back(row);
        }
        std::vector<caption::Line> lines[4];
        std::vector<uint64_t> shown;
        unsigned faults=0;
        if(focus>=0){
            // Stable editing samples never count as real displayed subtitles.
            for(int i=0;i<4;++i){
                auto line=example(i,i==3||(model.showSpeaker&&model.labels[i]));
                if(i==3&&!model.showTitle){line.text.erase(0,line.prefix+1);line.prefix=0;}
                if(style[i].bilingual){
                    static constexpr const wchar_t* sample[]={L"Any units nearby?",L"Beach tonight?",L"Coming up next",L"South along the coast"};
                    line.text+=L"\n";line.text+=sample[i];
                }
                if(i==3&&style[i].rolling)line.next=style[i].bilingual?L"沿途亮起灯光\nThe lights come on":L"沿途亮起灯光";
                lines[i].push_back(std::move(line));
            }
        }else for(auto& row:rows){
            int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,row.text.data(),int(row.text.size()),nullptr,0);
            if(n<=0)continue;
            caption::Line line{row.token,std::wstring(n,L'\0'),0,row.rgb};
            if(!MultiByteToWideChar(CP_UTF8,0,row.text.data(),int(row.text.size()),line.text.data(),n))continue;
            if(row.prefix&&row.prefix<=row.text.size())
                line.prefix=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,row.text.data(),int(row.prefix),nullptr,0);
            line.track=row.track;line.station=row.station;line.cue=row.cue;
            if(row.kind==3&&!row.next.empty()){
                int length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,row.next.data(),int(row.next.size()),nullptr,0);
                if(length){
                    line.next.resize(length);
                    MultiByteToWideChar(CP_UTF8,0,row.next.data(),int(row.next.size()),line.next.data(),length);
                }
            }
            lines[row.kind].push_back(std::move(line));
        }
        if(lines[3].size()!=1||!style[3].custom||!style[3].rolling)lyrics.stop();
        // Draw the selected lane last, without manufacturing any playback tickets.
        std::vector<caption::Box> occupied;
        for(int pass=0;pass<5;pass++){
            int i=pass==4?focus:pass;
            if(i<0||(pass<4&&i==focus)||!style[i].custom)continue;
            if(lines[i].empty()){misses[i]=0;continue;}
            caption::Box box;
            for(auto& line:lines[i]){
                line.opacity=style[i].opacity;
                if(!line.next.empty()){
                    line.nextScale=style[i].nextScale;
                    line.nextOpacity=style[i].nextOpacity;
                }
            }
            bool drawn=false;
            auto busy=focus<0?&occupied:nullptr;
            if(i==3&&style[i].rolling&&lines[i].size()==1){
                drawn=lyrics.paint(canvas,draw,style[i],lines[i].front(),i==focus,box,busy,now);
                if(!drawn)lyrics.clear(canvas);
            }
            if(!drawn&&!layers[i].paint(canvas,draw,style[i],lines[i],i==focus,box,busy)){
                // A lost texture must not disable the settings panel or other lanes.
                faults|=1u<<i;
                if(++misses[i]>=3)failedLanes.fetch_or(1u<<i);
                continue;
            }
            misses[i]=0;
            if(focus<0)for(auto& line:lines[i])shown.push_back(line.token);
            if(focus<0)occupied.push_back(box);
            geometry.captions[i]=box;
            if(focus==i&&draw.draw_rect)for(float x:{box.x,box.x+box.w}){
                for(float y:{box.y,box.y+box.h})draw.draw_rect(draw.ctx,x-5,y-5,10,10,1,1,1,1,1);
                draw.draw_rect(draw.ctx,x-4,box.y+box.h/2-6,8,12,.3f,.9f,1,1,2);
            }
        }
        if(model.page!=menu::Page::Hidden){
            try{
                panelOk=panelLayer.draw(canvas,model,cursor,geometry);
                if(!panelOk)panelRetryUntil=now+250;
                if(cursor.x>=0&&cursor.y>=0&&model.mouse){
                    auto x=cursor.x*geometry.vw,y=cursor.y*geometry.vh;
                    auto hit=geometry.hit(x,y,model.selected);
                    if(hit.action!=menu::Action::None&&hit.action!=menu::Action::Move&&draw.draw_rect_outline){
                        auto b=hit.area;draw.draw_rect_outline(draw.ctx,b.x,b.y,b.w,b.h,1,1,1,.9f,2,1);
                    }
                    if(cursor.draw&&draw.draw_rect){
                        draw.draw_rect(draw.ctx,x-6,y-6,12,12,.01f,.05f,.1f,1,6);
                        draw.draw_rect(draw.ctx,x-4,y-4,8,8,1,1,1,1,4);
                    }
                }
            }catch(...){panelOk=false;panelRetryUntil=now+250;}
        }
        std::lock_guard guard(lock);
        updatePainted(std::move(shown),rows,now,focus>=0,faults);
        if(generation==panelGeneration){
            frame=std::move(geometry);
            panelPainted=panelOk&&model.page!=menu::Page::Recording;
            pageDeadline=0;
        }
    }
};
