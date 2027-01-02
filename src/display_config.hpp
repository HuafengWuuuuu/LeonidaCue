#pragma once
#include "fonts.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <cmath>
#include <cwchar>
#include <filesystem>
#include <string>
#include <windows.h>

namespace caption {
struct DisplayConfig {
    Layout anchors=caption::defaults; // script thread only
    bool showSpeaker=true;
    int showTitle=1,showNotes=1;
    bool smoothMotion=true;
    int supersample=1;
    std::array<bool,4> categories{true,true,true,true};
    std::array<bool,3> labels{true,true,true};
    bool enabled(unsigned kind)const{return kind<categories.size()&&categories[kind];}
    bool speaker(unsigned kind)const{return kind==3||(kind<labels.size()&&showSpeaker&&labels[kind]);}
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
            put(L"TextOpacity",a.opacity);put(L"Language",a.language);put(L"Bilingual",a.language==Dual);
            const auto putStyle=[&](const std::wstring& part,const Anchor::SubStyle& style){
                put((part+L"Scale").c_str(),std::clamp(style.scale,50,200));
                put((part+L"Opacity").c_str(),std::clamp(style.opacity,0,100));
                put((part+L"Weight").c_str(),weightStep(style.weight));
                put((part+L"Ink").c_str(),std::clamp(style.ink,0,int(palette.size())-1));
                put((part+L"OutlineTenths").c_str(),std::isfinite(style.outline)
                    ?int(std::lround(std::clamp(style.outline,0.f,6.f)*10.f)):20);
            };
            putStyle(L"Orig",a.originalStyle);
            if(i==1){
                put(L"Overhead",a.overhead);put(L"OverheadDistance",a.overheadDistance);
                put(L"OverheadScale",a.overheadScale);
            }
            if(i==3){
                put(L"Rolling",a.rolling);put(L"NextScale",a.nextScale);put(L"NextOpacity",a.nextOpacity);
                putStyle(L"Title",a.titleStyle);
            }
            put(L"Font",a.type.slot);put(L"Weight",a.type.weight);
            put(L"Ink",a.type.ink);put(L"Outline",std::lround(a.type.outline*10.f));
            put(L"OutlineTenths",std::lround(a.type.outline*10.f));
        }
        text+=L"FontSlots=custom9\r\n";
        text+=L"MusicTitle="+std::to_wstring(showTitle)+L"\r\n";
        text+=L"MusicNotes="+std::to_wstring(showNotes)+L"\r\n";
        text+=smoothMotion?L"SmoothMotion=1\r\n":L"SmoothMotion=0\r\n";
        text+=L"Supersample="+std::to_wstring(normalizeSupersample(supersample))+L"\r\n";
        text+=L"ShowSpeaker=";
        text+=showSpeaker?L"1\r\n":L"0\r\n";
        text+=L"\r\n[Lyrics3D]\r\n";
        const auto& music=anchors[3];
        auto cfg=music.lyrics3d;
        cfg.clamp();
        const auto& style=music.lyrics3dStyle;
        const auto put=[&](const wchar_t* key,int value){text+=std::wstring(key)+L"="+std::to_wstring(value)+L"\r\n";};
        const auto fixed=[&](const wchar_t* key,float value,int factor){
            put(key,int(std::lround(value*factor)));
        };
        put(L"Enabled",cfg.enabled);put(L"CarRadioOnly",cfg.carRadioOnly);
        put(L"VehicleOnly",cfg.vehicleOnly);
        put(L"FallbackOutsideCar",cfg.fallbackOutsideCar);put(L"InitSpeedPct",cfg.initSpeedPct);
        fixed(L"SpeedDecayTenths",cfg.speedDecay,10);
        fixed(L"FadeInMs",cfg.fadeInSec,1000);fixed(L"FadeOutMs",cfg.fadeOutSec,1000);
        fixed(L"BaseDistanceM",cfg.baseDistanceM,1);fixed(L"SpeedExtraDistanceM",cfg.speedExtraDistanceM,1);
        fixed(L"SpeedMaxRefTenths",cfg.speedMaxRefMps,10);fixed(L"SpreadDeg",cfg.spreadDeg,1);
        fixed(L"YawTiltDeg",cfg.yawTiltDeg,1);
        fixed(L"HeightRandomTenths",cfg.heightRandomM,10);fixed(L"BaseHeightOffsetTenths",cfg.baseHeightOffsetM,10);
        put(L"DistanceRandomPct",cfg.distanceRandomPct);put(L"AboveGround",cfg.aboveGround);
        put(L"FollowPosition",cfg.followPosition);put(L"FollowView",cfg.followView);
        put(L"FacingMode",cfg.facingMode);put(L"BacksideMode",cfg.backsideMode);
        put(L"VisualStyle",lyrics3d::supportedVisualStyle(cfg.visualStyle));put(L"PanoramaTheme",cfg.yu7Theme);
        put(L"PanoramaSparkles",cfg.yu7Sparkles);put(L"PanoramaAmbientBar",cfg.yu7AmbientBar);
        put(L"PanoramaKaraoke",cfg.yu7Karaoke);put(L"PanoramaWingDensity",cfg.yu7WingDensity);
        put(L"PanoramaWingSpread",cfg.yu7WingSpread);put(L"PanoramaBlurStrength",cfg.yu7BlurStrength);
        put(L"PanoramaPosX",cfg.yu7PosX);put(L"PanoramaPosY",cfg.yu7PosY);
        put(L"PanoramaCenterScale",cfg.yu7CenterScale);put(L"PanoramaZhFont",cfg.yu7ZhFont);put(L"PanoramaEnFont",cfg.yu7EnFont);
        put(L"Language",std::clamp(style.language,int(Chinese),int(Dual)));
        put(L"Align",std::clamp(style.align,0,2));
        put(L"ShowTitle",style.showTitle);put(L"ShowNotes",style.showNotes);
        put(L"Font",std::clamp(style.type.slot,0,8));
        put(L"Scale",std::clamp(style.scale,50,400));put(L"Weight",weightStep(style.type.weight));
        put(L"Opacity",std::clamp(style.opacity,20,100));put(L"Backdrop",std::clamp(style.backdrop,0,100));
        put(L"Ink",std::clamp(style.type.ink,0,int(palette.size())-1));
        fixed(L"OutlineTenths",std::isnan(style.type.outline)?Anchor::Lyrics3DStyle{}.type.outline:
              std::clamp(style.type.outline,0.f,6.f),10);
        const auto& original=style.originalStyle;
        put(L"OrigScale",std::clamp(original.scale,50,200));
        put(L"OrigOpacity",std::clamp(original.opacity,20,100));
        put(L"OrigWeight",weightStep(original.weight));
        put(L"OrigInk",std::clamp(original.ink,0,int(palette.size())-1));
        fixed(L"OrigOutlineTenths",std::isnan(original.outline)?Anchor::Lyrics3DStyle{}.originalStyle.outline:
              std::clamp(original.outline,0.f,6.f),10);
        return writeConfig(path,text);
    }
    static bool writeConfig(const std::filesystem::path& path,const std::wstring& text,bool utf16=false){
        std::string data;
        if(utf16){
            data.reserve(2+text.size()*2);
            data.append("\xff\xfe",2);
            for(auto ch:text){
                data.push_back(static_cast<char>(ch&0xff));
                data.push_back(static_cast<char>(ch>>8));
            }
        }else{
            for(auto ch:text)data.push_back(static_cast<char>(ch)); // ASCII keys and numbers only
        }
        static std::atomic<unsigned long long> serial{};
        const auto prefix=path.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+
            L"."+std::to_wstring(GetTickCount64())+L".";
        std::wstring temp;
        HANDLE f=INVALID_HANDLE_VALUE;
        // CREATE_NEW reserves the name without opening or deleting a stale file.
        for(int attempt=0;attempt<16;++attempt){
            temp=prefix+std::to_wstring(serial.fetch_add(1,std::memory_order_relaxed))+L".tmp";
            f=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(f!=INVALID_HANDLE_VALUE)break;
            const auto error=GetLastError();
            if(error!=ERROR_FILE_EXISTS&&error!=ERROR_ALREADY_EXISTS&&error!=ERROR_SHARING_VIOLATION)return false;
        }
        if(f==INVALID_HANDLE_VALUE)return false;
        DWORD count{};
        bool ok=WriteFile(f,data.data(),DWORD(data.size()),&count,nullptr)&&count==data.size()&&FlushFileBuffers(f);
        CloseHandle(f);
        if(ok&&MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
        DeleteFileW(temp.c_str());return false;
    }
protected:
    std::filesystem::path path;

    void readConfig(const Fonts& fonts){
        const auto& file=path;
        const auto musicMode=[&](const wchar_t* key,unsigned max){
            auto mode=GetPrivateProfileIntW(L"Display",key,1,file.c_str());
            return mode<=max?int(mode):1;
        };
        showTitle=musicMode(L"MusicTitle",3);
        showNotes=musicMode(L"MusicNotes",3);
        smoothMotion=GetPrivateProfileIntW(L"Display",L"SmoothMotion",1,file.c_str())!=0;
        wchar_t sampling[3]{};
        GetPrivateProfileStringW(L"Display",L"Supersample",L"1",sampling,3,file.c_str());
        supersample=sampling[1]?1:normalizeSupersample(sampling[0]-L'0');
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
            int dual=0;read(L"Bilingual",dual,0,1);
            a.language=dual?Dual:Chinese;
            read(L"Language",a.language,Chinese,Dual);
            const auto readStyle=[&](const std::wstring& part,Anchor::SubStyle style){
                const auto get=[&](const wchar_t* key,int fallback,int lo,int hi){
                    wchar_t value[64]{};
                    GetPrivateProfileStringW(L"Display",(name+part+key).c_str(),L"",value,64,file.c_str());
                    wchar_t* end{};
                    const auto number=std::wcstoll(value,&end,10);
                    return end!=value&&!*end?int(std::clamp(number,static_cast<long long>(lo),
                                                            static_cast<long long>(hi))):fallback;
                };
                style.scale=get(L"Scale",style.scale,50,200);
                style.opacity=get(L"Opacity",style.opacity,0,100);
                style.weight=weightStep(get(L"Weight",style.weight,400,800));
                style.ink=get(L"Ink",style.ink,0,int(palette.size())-1);
                style.outline=get(L"OutlineTenths",int(std::lround(style.outline*10.f)),0,60)/10.f;
                return style;
            };
            a.originalStyle=readStyle(L"Orig",defaults[i].originalStyle);
            if(i==1){
                a.overhead=0;read(L"Overhead",a.overhead,0,2);
                a.overheadDistance=caption::defaults[1].overheadDistance;
                read(L"OverheadDistance",a.overheadDistance,5,40);
                a.overheadScale=caption::defaults[1].overheadScale;
                read(L"OverheadScale",a.overheadScale,50,200);
            }
            if(i==3){
                int roll=0;read(L"Rolling",roll,0,1);a.rolling=roll!=0;
                read(L"NextScale",a.nextScale,50,150);
                read(L"NextOpacity",a.nextOpacity,0,100);
                a.titleStyle=readStyle(L"Title",defaults[i].titleStyle);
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
                int legacyOutline=GetPrivateProfileIntW(L"Display",(name+L"Outline").c_str(),-1,file.c_str());
                if(legacyOutline>=0&&legacyOutline<=3)a.type.outline=float(legacyOutline);
                else if(legacyOutline>3&&legacyOutline<=60)a.type.outline=legacyOutline/10.f;
            }
        }
        showSpeaker=GetPrivateProfileIntW(L"Display",L"ShowSpeaker",1,file.c_str())!=0;
        readLyrics3D(fonts);
    }

private:
    void readLyrics3D(const Fonts& fonts){
        auto& music=anchors[3];
        auto& cfg=music.lyrics3d;
        auto& style=music.lyrics3dStyle;
        cfg={};
        style={};
        const auto get=[&](const wchar_t* key,int fallback,int lo,int hi){
            wchar_t value[64]{};
            GetPrivateProfileStringW(L"Lyrics3D",key,L"",value,64,path.c_str());
            wchar_t* end{};
            const auto number=std::wcstoll(value,&end,10);
            return end!=value&&!*end?int(std::clamp(number,static_cast<long long>(lo),
                                                    static_cast<long long>(hi))):fallback;
        };
        const auto fixed=[&](const wchar_t* key,float fallback,int factor){
            return get(key,int(std::lround(fallback*factor)),INT_MIN,INT_MAX)/float(factor);
        };
        const auto panorama=[&](const wchar_t* key,const wchar_t* legacy,int fallback,int lo,int hi){
            const int value=get(key,-1,lo,hi);
            return value==-1?get(legacy,fallback,lo,hi):value;
        };
        cfg.enabled=get(L"Enabled",cfg.enabled,0,1)!=0;
        cfg.carRadioOnly=get(L"CarRadioOnly",cfg.carRadioOnly,0,1)!=0;
        cfg.vehicleOnly=get(L"VehicleOnly",cfg.vehicleOnly,0,1)!=0;
        cfg.fallbackOutsideCar=get(L"FallbackOutsideCar",cfg.fallbackOutsideCar,0,1)!=0;
        cfg.initSpeedPct=get(L"InitSpeedPct",cfg.initSpeedPct,0,180);
        cfg.speedDecay=fixed(L"SpeedDecayTenths",cfg.speedDecay,10);
        cfg.fadeInSec=fixed(L"FadeInMs",cfg.fadeInSec,1000);
        cfg.fadeOutSec=fixed(L"FadeOutMs",cfg.fadeOutSec,1000);
        cfg.baseDistanceM=fixed(L"BaseDistanceM",cfg.baseDistanceM,1);
        cfg.speedExtraDistanceM=fixed(L"SpeedExtraDistanceM",cfg.speedExtraDistanceM,1);
        cfg.speedMaxRefMps=fixed(L"SpeedMaxRefTenths",cfg.speedMaxRefMps,10);
        cfg.spreadDeg=fixed(L"SpreadDeg",cfg.spreadDeg,1);
        cfg.yawTiltDeg=fixed(L"YawTiltDeg",cfg.yawTiltDeg,1);
        cfg.heightRandomM=fixed(L"HeightRandomTenths",cfg.heightRandomM,10);
        cfg.baseHeightOffsetM=fixed(L"BaseHeightOffsetTenths",cfg.baseHeightOffsetM,10);
        cfg.distanceRandomPct=get(L"DistanceRandomPct",cfg.distanceRandomPct,0,60);
        cfg.aboveGround=get(L"AboveGround",cfg.aboveGround,0,1)!=0;
        cfg.followPosition=get(L"FollowPosition",cfg.followPosition,0,1)!=0;
        cfg.followView=get(L"FollowView",cfg.followView,0,1)!=0;
        cfg.facingMode=get(L"FacingMode",cfg.facingMode,lyrics3d::FacingFixedWorld,lyrics3d::FacingCamera);
        cfg.backsideMode=get(L"BacksideMode",cfg.backsideMode,lyrics3d::BacksideMirror,lyrics3d::BacksideHide);
        cfg.visualStyle=get(L"VisualStyle",cfg.visualStyle,INT_MIN,INT_MAX);
        cfg.yu7Theme=panorama(L"PanoramaTheme",L"YU7Theme",cfg.yu7Theme,lyrics3d::Yu7ThemeAuto,lyrics3d::Yu7ThemeAmber);
        cfg.yu7Sparkles=panorama(L"PanoramaSparkles",L"YU7Sparkles",cfg.yu7Sparkles,0,1)!=0;
        cfg.yu7AmbientBar=panorama(L"PanoramaAmbientBar",L"YU7AmbientBar",cfg.yu7AmbientBar,0,1)!=0;
        cfg.yu7Karaoke=panorama(L"PanoramaKaraoke",L"YU7Karaoke",cfg.yu7Karaoke,0,1)!=0;
        cfg.yu7WingDensity=panorama(L"PanoramaWingDensity",L"YU7WingDensity",cfg.yu7WingDensity,0,12);
        cfg.yu7WingSpread=panorama(L"PanoramaWingSpread",L"YU7WingSpread",cfg.yu7WingSpread,50,160);
        cfg.yu7BlurStrength=panorama(L"PanoramaBlurStrength",L"YU7BlurStrength",cfg.yu7BlurStrength,0,160);
        cfg.yu7PosX=panorama(L"PanoramaPosX",L"YU7PosX",cfg.yu7PosX,5,95);
        cfg.yu7PosY=panorama(L"PanoramaPosY",L"YU7PosY",cfg.yu7PosY,5,95);
        cfg.yu7CenterScale=panorama(L"PanoramaCenterScale",L"YU7CenterScale",cfg.yu7CenterScale,60,180);
        cfg.yu7ZhFont=panorama(L"PanoramaZhFont",L"YU7ZhFont",cfg.yu7ZhFont,lyrics3d::Yu7ZhDefault,lyrics3d::Yu7ZhWenKai);
        cfg.yu7EnFont=panorama(L"PanoramaEnFont",L"YU7EnFont",cfg.yu7EnFont,lyrics3d::Yu7FontDefault,lyrics3d::Yu7FontParisienne);
        cfg.clamp();
        style.language=get(L"Language",style.language,Chinese,Dual);
        style.align=get(L"Align",style.align,0,2);
        style.showTitle=get(L"ShowTitle",style.showTitle,0,1)!=0;
        style.showNotes=get(L"ShowNotes",style.showNotes,0,1)!=0;
        fonts.select(style.type,get(L"Font",style.type.slot,0,int(fonts.faces.size())-1));
        style.scale=get(L"Scale",style.scale,50,400);
        style.type.weight=weightStep(get(L"Weight",style.type.weight,400,800));
        style.opacity=get(L"Opacity",style.opacity,20,100);
        style.type.outline=get(L"OutlineTenths",int(style.type.outline*10),0,60)/10.f;
        style.backdrop=get(L"Backdrop",style.backdrop,0,100);
        style.type.ink=get(L"Ink",style.type.ink,0,int(palette.size())-1);
        auto& original=style.originalStyle;
        original.scale=get(L"OrigScale",original.scale,50,200);
        original.opacity=get(L"OrigOpacity",original.opacity,20,100);
        original.weight=weightStep(get(L"OrigWeight",original.weight,400,800));
        original.ink=get(L"OrigInk",original.ink,0,int(palette.size())-1);
        original.outline=get(L"OrigOutlineTenths",int(std::lround(original.outline*10.f)),0,60)/10.f;
    }
    static constexpr const wchar_t* names[]={L"Police",L"NPC",L"Radio",L"Music"};
};
}
