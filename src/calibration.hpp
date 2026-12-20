#pragma once
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <wrl.h>
#include <unordered_set>
#pragma comment(lib,"mmdevapi.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"runtimeobject.lib")

namespace lc::calibration {
using Microsoft::WRL::ComPtr;
inline P qpc(){
    LARGE_INTEGER t,f;
    QueryPerformanceFrequency(&f);QueryPerformanceCounter(&t);
    return P(t.QuadPart/f.QuadPart)*10000000+P(t.QuadPart%f.QuadPart)*10000000/f.QuadPart;
}
struct Signal {
    HANDLE h=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    ~Signal(){if(h)CloseHandle(h);}
};
class Request final:public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    IActivateAudioInterfaceCompletionHandler, Microsoft::WRL::FtmBase>{
public:
    Signal done;
    AUDIOCLIENT_ACTIVATION_PARAMS params{};
    PROPVARIANT options{};
    ComPtr<IAudioClient> client;
    HRESULT hr=E_FAIL;
    STDMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation* op) override{
        ComPtr<IUnknown> object;
        HRESULT result=E_FAIL;
        hr=op->GetActivateResult(&result,&object);
        if(SUCCEEDED(hr))hr=result;
        if(SUCCEEDED(hr))hr=object.As(&client);
        SetEvent(done.h);return S_OK;
    }
};
inline HRESULT activate(ComPtr<IAudioClient>& client){
    auto req=Microsoft::WRL::Make<Request>();
    if(!req||!req->done.h)return E_OUTOFMEMORY;
    auto& p=req->params;
    p.ActivationType=AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    p.ProcessLoopbackParams.TargetProcessId=GetCurrentProcessId();
    p.ProcessLoopbackParams.ProcessLoopbackMode=PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
    req->options.vt=VT_BLOB;
    req->options.blob={sizeof(p),reinterpret_cast<BYTE*>(&p)};
    ComPtr<IActivateAudioInterfaceAsyncOperation> op;
    HRESULT hr=ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,
        __uuidof(IAudioClient),&req->options,req.Get(),&op);
    if(FAILED(hr))return hr;
    if(WaitForSingleObject(req->done.h,5000)!=WAIT_OBJECT_0)return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    if(FAILED(req->hr))return req->hr;
    client=req->client;
    WAVEFORMATEX fmt{WAVE_FORMAT_PCM,2,48000,192000,4,16,0};
    return client->Initialize(AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_LOOPBACK|AUDCLNT_STREAMFLAGS_EVENTCALLBACK|
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,0,0,&fmt,nullptr);
}
struct Files {
    std::ofstream wave,blocks,events;
    U frames{},valid{},signal{};
    std::unordered_set<P> labeled;
    void open(const fs::path& dir){
        wave.open(dir/"game.wav",std::ios::binary);
        blocks.open(dir/"packets.tsv");
        events.open(dir/"events.tsv");
        blocks<<"frame\tcount\tqpc100ns\tdevice\tflags\n";
        events<<"qpc100ns\tevent\ttoken\tkind\tasset\tcue\tpos\tstart\tend\tstation\ttrack\thandle\tvalue\tsample100ns\ttext\n";
        checkpoint();
    }
    void checkpoint(){
        const U bytes=frames*4;
        U h[]={0x46464952,36+bytes,0x45564157,0x20746d66,16,0x20001,48000,192000,0x100004,0x61746164,bytes};
        wave.seekp(0);wave.write((char*)h,sizeof(h));wave.seekp(0,std::ios::end);
        wave.flush();blocks.flush();events.flush();
        if(!wave||!blocks||!events)throw std::runtime_error("calibration write");
    }
    void packet(const BYTE* data,U n,U flags,P pos,P time){
        if(!time)flags|=AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR;
        blocks<<frames<<'\t'<<n<<'\t'<<time<<'\t'<<pos<<'\t'<<flags<<'\n';
        if(!(flags&AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR))valid+=n;
        if(flags&AUDCLNT_BUFFERFLAGS_SILENT){
            static const U zero[1024]{};
            for(U left=n;left;){U k=std::min(left,1024u);wave.write((const char*)zero,k*4);left-=k;}
        }else{
            wave.write((const char*)data,n*4);
            // Windows PCM conversion adds +/-1 LSB even to digital silence.
            for(U i=0;!signal&&i<n*4;i+=2){
                int16_t v;std::memcpy(&v,data+i,2);
                if(v>1||v<-1)signal=1;
            }
        }
        frames+=n;
    }
};
struct Recorder final:cue::EventTap {
    struct Row {
        P when,token,value;
        U kind,cue,pos,start,end,station,track,handle;
        P sample;
        char what[48],asset[192],text[1024];
    };
    static constexpr U capacity=4096;
    std::unique_ptr<Row[]> queue;
    std::atomic<U> head{},tail{},dropped{},seconds{},result{},signal{},savedFrames{};
    std::atomic<bool> stopping{},finished{},ready{};
    std::thread thread;
    ~Recorder(){stopping=true;if(thread.joinable())thread.join();}
    void push(const char* what,const cue::Choice& c,U handle,P value,P sampleMs=0)override{
        if(stopping||finished)return;
        U n=head.load();
        if(n-tail>=capacity){++dropped;return;}
        auto& r=queue[n%capacity];
        r.when=qpc();r.token=c.token;r.value=value;r.kind=c.kind;r.cue=c.cue;r.pos=c.position;
        r.start=c.start;r.end=c.end;r.station=c.station;r.track=c.track;r.handle=handle;
        auto poll=us()/1000;
        r.sample=sampleMs&&poll>=sampleMs&&poll-sampleMs<500?r.when-(poll-sampleMs)*10000:0;
        strcpy_s(r.what,what);
        if(c.id.size()>=sizeof(r.asset)||c.text.size()>=sizeof(r.text)){++dropped;return;}
        strcpy_s(r.asset,c.id.c_str());strcpy_s(r.text,c.text.c_str());
        head=n+1;
    }
    void drain(Files& out){
        auto& f=out.events;
        U end=head;
        while(tail!=end){
            auto& r=queue[tail%capacity];
            f<<r.when<<'\t'<<r.what<<'\t'<<r.token<<'\t'<<r.kind<<'\t'<<r.asset<<'\t'
             <<r.cue<<'\t'<<r.pos<<'\t'<<r.start<<'\t'<<r.end<<'\t'<<std::hex<<r.station
             <<'\t'<<r.track<<std::dec<<'\t'<<r.handle<<'\t'<<r.value<<'\t'<<r.sample<<'\t';
            if(r.token&&r.text[0]&&(out.labeled.insert(r.token).second||
               std::string_view(r.what)=="hud_submit"||std::string_view(r.what)=="submitted"))
                for(auto p=r.text;*p;p++)f<<(*p=='\t'||*p=='\n'||*p=='\r'?' ':*p);
            f<<'\n';++tail;
        }
    }
    HRESULT collect(Files& out,const fs::path& dir){
        ComPtr<IAudioClient> client;
        Signal audio;
        if(!audio.h)return E_OUTOFMEMORY;
        auto hr=activate(client);if(FAILED(hr))return hr;
        hr=client->SetEventHandle(audio.h);if(FAILED(hr))return hr;
        ComPtr<IAudioCaptureClient> reader;
        hr=client->GetService(IID_PPV_ARGS(&reader));if(FAILED(hr))return hr;
        if(stopping)return E_ABORT;
        hr=client->Start();if(FAILED(hr))return hr;
        P start=qpc(),save=start;
        ready=true;
        std::vector<BYTE> copy;
        while(!stopping){
            if(WaitForSingleObject(audio.h,50)==WAIT_FAILED){hr=E_FAIL;break;}
            for(U count=0;count<64;++count){
                BYTE* p=nullptr;UINT32 n=0;DWORD flags=0;UINT64 pos=0,t=0;
                hr=reader->GetBuffer(&p,&n,&flags,&pos,&t);
                if(FAILED(hr)||hr==AUDCLNT_S_BUFFER_EMPTY)break;
                if(!(flags&AUDCLNT_BUFFERFLAGS_SILENT))copy.assign(p,p+n*4);
                hr=reader->ReleaseBuffer(n);if(FAILED(hr))break;
                out.packet(copy.data(),n,flags,pos,t);
            }
            if(FAILED(hr))break;
            drain(out);
            P now=qpc();
            seconds=U((now-start)/10000000);signal=out.signal;
            if(seconds>=1800)break;
            if(now-save>=10000000){
                out.checkpoint();savedFrames=out.frames;save=now;
                if(fs::space(dir).available<5120ull*1024*1024){hr=HRESULT_FROM_WIN32(ERROR_DISK_FULL);break;}
            }
        }
        client->Stop();
        if(FAILED(hr))return hr;
        return out.valid&&out.signal?S_OK:HRESULT_FROM_WIN32(ERROR_NO_DATA);
    }
    void run(fs::path root){
        fs::create_directories(root);
        if(fs::space(root).available<5120ull*1024*1024){result=ERROR_DISK_FULL;return;}
        SYSTEMTIME st;GetLocalTime(&st);
        wchar_t name[96];
        swprintf_s(name,L"%04u-%02u-%02u_%02u-%02u-%02u_%03u-%lu",st.wYear,st.wMonth,st.wDay,
                   st.wHour,st.wMinute,st.wSecond,st.wMilliseconds,GetCurrentProcessId());
        auto dir=root/name;
        if(!fs::create_directory(dir)){result=ERROR_ALREADY_EXISTS;return;}
        Files out;out.open(dir);
        result=U(collect(out,dir));stopping=true;
        drain(out);out.checkpoint();savedFrames=out.frames;
        std::ofstream info(dir/"session.json");
        info<<"{\"mod\":\"0.8.32-test.2\",\"rate\":48000,\"frames\":"<<out.frames
            <<",\"valid_frames\":"<<out.valid<<",\"signal\":"<<out.signal<<",\"dropped\":"<<dropped.load()
            <<",\"error\":"<<result.load()<<"}\n";
        info.close();if(!info)result=ERROR_WRITE_FAULT;
    }
    void start(fs::path root){
        queue.reset(new Row[capacity]);
        thread=std::thread([this,root]{
            auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            if(FAILED(hr))result=U(hr);
            else{
                try{run(root);}catch(...){result=ERROR_WRITE_FAULT;}
                CoUninitialize();
            }
            finished=true;
        });
    }
};
}
