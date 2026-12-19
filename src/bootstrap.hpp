#pragma once
#include <shellapi.h>
#pragma comment(lib,"shell32.lib")
namespace lc {
// Only forward the title argument of "run <title> ...", never the full host command line.
inline std::wstring launchTitle(const wchar_t* command){
    int count{};
    auto args=CommandLineToArgvW(command,&count);
    if(!args)return {};
    std::wstring title;
    if(count>=3 && !_wcsicmp(args[1],L"run")){
        auto name=wcsrchr(args[2],L'\\');
        auto slash=wcsrchr(args[2],L'/');
        if(!name || (slash && slash>name))name=slash;
        if(name && !_wcsicmp(name+1,L"game_scarlett_master.exe") && !wcschr(args[2],L'"'))
            title=args[2];
    }
    LocalFree(args);
    return title;
}
// A single asynchronous check per launch. No waits or file hashing on the game thread.
struct CatalogSetup {
    HANDLE worker{};
    U status{1};
    ~CatalogSetup(){if(worker)CloseHandle(worker);}
    bool ready(const fs::path& root){
        if(status==1 && !worker){
            auto dir=root/L"plugins/LeonidaCue";
            auto exe=dir/L"LeonidaCatalog.exe";
            STARTUPINFOW si{sizeof si};
            PROCESS_INFORMATION process{};
            auto title=launchTitle(GetCommandLineW());
            std::wstring cmd=L"\""+exe.wstring()+L"\"";
            if(!title.empty())cmd+=L" \""+title+L"\"";
            if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                               nullptr,dir.c_str(),&si,&process)){
                status=11;return false;
            }
            CloseHandle(process.hThread);
            worker=process.hProcess;
        }
        if(worker){
            auto result=WaitForSingleObject(worker,0);
            if(result==WAIT_TIMEOUT)return false;
            DWORD code{};
            if(result!=WAIT_OBJECT_0 || !GetExitCodeProcess(worker,&code) || code==1 || code>10)
                code=10;
            CloseHandle(worker);worker=nullptr;status=code;
        }
        return status==0 || status==2 || status==4;
    }
};
}
