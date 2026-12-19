#pragma once
namespace lc {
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
            if(!CreateProcessW(exe.c_str(),nullptr,nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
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
