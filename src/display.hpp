#pragma once
#include "cue.hpp"
#include <array>
#include <atomic>
#include <thread>
#include <mutex>
#pragma comment(lib,"gdi32.lib")

// Custom rows are opt-in. Windows text rendering supplies Chinese glyphs even
// with a VISE build whose debug font only covers Latin characters.
class CaptionDisplay {
public:
    struct Anchor {bool custom{};int x=50,y=50;};
    struct Row {
        uint64_t token{},until{};
        uint32_t kind{};
        std::string text;
        bool operator==(const Row&)const=default;
    };
    std::array<Anchor,4> anchors{};
    static std::string readable(const cue::Choice& c){
        std::string text=c.text;
        if(text.starts_with("~HC_0x")){
            size_t end=text.find('~',1);
            if(end!=std::string::npos)text.erase(0,end+1);
            auto reset=text.find("~s~");
            if(reset!=std::string::npos)text.erase(reset,3);
        }
        return text;
    }
    bool custom(unsigned kind)const{return kind<4&&anchors[kind].custom&&!failed.load();}
    bool presenting(uint64_t token)const{
        return std::any_of(current.begin(),current.end(),[&](auto& r){return r.token==token;});
    }
    bool visible(uint64_t token)const{
        std::lock_guard guard(lock);
        return std::find(painted.begin(),painted.end(),token)!=painted.end();
    }
    void configure(const std::filesystem::path& file){
        if(!std::filesystem::exists(file))return;
        const wchar_t* names[]={L"Police",L"NPC",L"Radio",L"Music"};
        constexpr int defaults[]={28,45,61,74};
        bool enabled=false;
        for(int i=0;i<4;i++){
            wchar_t value[20]{};
            GetPrivateProfileStringW(L"Display",names[i],L"Native",value,20,file.c_str());
            auto coord=[&](const wchar_t* suffix,int fallback){
                auto key=std::wstring(names[i])+suffix;
                auto n=GetPrivateProfileIntW(L"Display",key.c_str(),fallback,file.c_str());
                return n>=1&&n<=99?int(n):fallback;
            };
            anchors[i]={!_wcsicmp(value,L"Custom"),coord(L"X",50),coord(L"Y",defaults[i])};
            enabled|=anchors[i].custom;
        }
#ifndef LC_TEST
        if(enabled)try{worker=std::thread([this]{run();});}catch(...){failed=true;}
#endif
    }
    void publish(std::vector<Row> rows,uint64_t now){
        if(rows.empty()&&current.empty())return;
        current=std::move(rows);
        std::lock_guard guard(lock);
        pending=current;last=now;
#ifdef LC_TEST
        painted.clear();for(auto& row:current)painted.push_back(row.token);
#endif
    }
    ~CaptionDisplay(){stop=true;if(worker.joinable())worker.join();}
private:
    std::vector<Row> current,pending;
    mutable std::mutex lock;
    std::vector<uint64_t> painted;
    uint64_t last{};
    std::atomic_bool stop{},failed{};
    std::thread worker;
    struct Surface {
        HWND window{};
        std::wstring text;
        RECT area{};
        ~Surface(){if(window)DestroyWindow(window);}
        void hide(){if(window&&IsWindowVisible(window))ShowWindow(window,SW_HIDE);text.clear();}
        bool show(const RECT& client,const Anchor& anchor,const std::wstring& caption){
            if(caption.empty()){hide();return true;}
            if(text==caption&&EqualRect(&client,&area)&&IsWindowVisible(window))return true;
            if(!window)window=CreateWindowExW(WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW,
                L"STATIC",L"",WS_POPUP,0,0,0,0,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
            if(!window)return false;
            int width=client.right-client.left,height=client.bottom-client.top;
            int px=std::clamp(height/40,15,64),pad=px/3;
            HDC dc=CreateCompatibleDC(nullptr);
            if(!dc)return false;
            auto font=CreateFontW(-px,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
            auto oldFont=SelectObject(dc,font);
            constexpr UINT flags=DT_CENTER|DT_NOPREFIX|DT_WORDBREAK|DT_EDITCONTROL;
            RECT box{0,0,width*4/5,0};
            DrawTextW(dc,caption.c_str(),-1,&box,flags|DT_CALCRECT);
            SIZE sz{std::min<LONG>(width,box.right+2*pad),std::min<LONG>(height,box.bottom+2*pad)};
            POINT origin{client.left+std::clamp(width*anchor.x/100-sz.cx/2,0L,width-sz.cx),
                         client.top+std::clamp(height*anchor.y/100-sz.cy/2,0L,height-sz.cy)};
            BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth=sz.cx;bi.bmiHeader.biHeight=-sz.cy;bi.bmiHeader.biPlanes=1;
            bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
            void* bits{};
            auto bmp=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
            bool ok=false;
            if(bmp&&font){
                auto old=SelectObject(dc,bmp);
                RECT bg{0,0,sz.cx,sz.cy};FillRect(dc,&bg,(HBRUSH)GetStockObject(BLACK_BRUSH));
                SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));
                RECT inner{pad,pad,sz.cx-pad,sz.cy-pad};
                int drawn=DrawTextW(dc,caption.c_str(),-1,&inner,flags);
                GdiFlush();
                // White text on a translucent dark strip, premultiplied BGRA.
                auto p=static_cast<uint32_t*>(bits);
                for(size_t i=0;i<size_t(sz.cx)*sz.cy;i++){
                    auto intensity=p[i]&255u;
                    p[i]=(p[i]&0xffffffu)|((155u+100u*intensity/255u)<<24);
                }
                POINT zero{};BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
                ok=drawn && UpdateLayeredWindow(window,nullptr,&origin,&sz,dc,&zero,0,&blend,ULW_ALPHA)
                    &&SetWindowPos(window,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW);
                SelectObject(dc,old);
            }
            if(bmp)DeleteObject(bmp);
            SelectObject(dc,oldFont);if(font)DeleteObject(font);DeleteDC(dc);
            if(ok){text=caption;area=client;}
            return ok;
        }
    };
    void run() noexcept {
        try{
            SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            std::array<Surface,4> surfaces;
            std::vector<Row> rows,previous;
            RECT old{};
            while(!stop){
                MSG msg;
                while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
                auto hwnd=GetForegroundWindow();
                DWORD pid{};GetWindowThreadProcessId(hwnd,&pid);
                RECT area{};
                auto now=uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count());
                rows.clear();
                if(pid==GetCurrentProcessId()&&!IsIconic(hwnd)&&GetClientRect(hwnd,&area)&&area.right>=320&&area.bottom>=200){
                    MapWindowPoints(hwnd,nullptr,reinterpret_cast<POINT*>(&area),2);
                    std::lock_guard guard(lock);
                    if(now<=last+300)for(auto& row:pending)if(row.until>now)rows.push_back(row);
                }
                if(previous!=rows||(!rows.empty()&&!EqualRect(&area,&old))){
                    std::wstring text[4];
                    std::vector<uint64_t> shown;
                    for(auto& row:rows){
                        auto& str=text[row.kind];
                        int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,row.text.data(),int(row.text.size()),nullptr,0);
                        if(n<=0)continue;
                        if(!str.empty())str+=L'\n';
                        size_t begin=str.size();str.resize(begin+n);
                        MultiByteToWideChar(CP_UTF8,0,row.text.data(),int(row.text.size()),str.data()+begin,n);
                        shown.push_back(row.token);
                    }
                    for(int i=0;i<4;i++)if(!surfaces[i].show(area,anchors[i],text[i])){failed=true;return;}
                    previous=rows;old=area;
                    std::lock_guard guard(lock);painted=std::move(shown);
                }
                Sleep(16);
            }
        }catch(...){failed=true;}
    }
};
