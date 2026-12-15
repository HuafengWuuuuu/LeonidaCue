#include <windows.h>
#include <vise.h>
#include "voice_log.hpp"
#include <string_view>
#include <cstdio>
#include <bit>
#include <cmath>
#include <chrono>
using U=unsigned;
static const vise_host_api_v1* h;
static vise_handle_t token;
static vise_str_view_t sv(std::string_view s){return {s.data(),s.size()};}
template<class T> bool readAt(uint64_t addr,T& out){
 SIZE_T n=0;return ReadProcessMemory(GetCurrentProcess(),(void*)addr,&out,sizeof out,&n)&&n==sizeof out;
}
static int visible(uint64_t base){
 return voice::inspect(base,[](uint64_t p,auto& out){return readAt(p,out);}).visible;
}
static wchar_t path[MAX_PATH];
static void record(const char* line){
 voice::appendBounded(path,std::string(line)+"\n",32ull<<20);
}
static void VISE_CALL sample(void*,double){
 static bool armed=false,held=false;
 static voice::Log log;
 static ULONGLONG next=0,lastFrame=0;
 auto now=GetTickCount64();
 bool down=(GetAsyncKeyState(VK_F11)&0x8000)!=0;
 if(down&&!held){
  armed=!armed;
  if(!armed)log.finish(now);
  log=voice::Log{};next=lastFrame=0;
  record(armed?"F11":"F11 stop");
 }
 held=down;
 if(!armed)return;
 auto frameGap=lastFrame?now-lastFrame:0;lastFrame=now;
 if(now<next&&(log.full||now<log.next))return;
 auto started=std::chrono::steady_clock::now();
 auto threadUs=[]()->uint64_t {
  FILETIME a,b,k,u;
  if(!GetThreadTimes(GetCurrentThread(),&a,&b,&k,&u))return 0;
  auto val=[](FILETIME t){return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
  return (val(k)+val(u))/10;
 };
 struct Cost {
  ULONGLONG due{},wall{},peak{},cpu{},gap{},calls{},reads{},cuts{};
 };
 static Cost cost;
 if(!next)cost={};
 auto cpu=threadUs();
 U reads=0;
 struct Account {
  Cost& c;ULONGLONG now,gap,cpu;U& reads;
  decltype(started) start;decltype(threadUs)& timer;
  ~Account(){
   auto elapsed=ULONGLONG(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count());
   c.calls++;c.wall+=elapsed;auto end=timer();if(cpu&&end>=cpu)c.cpu+=end-cpu;c.reads+=reads;c.cuts+=reads>16000;
   if(elapsed>c.peak)c.peak=elapsed;
   if(gap>c.gap)c.gap=gap;
   if(now>=c.due){
    char msg[320];
    sprintf_s(msg,R"({"perf":%llu,"calls":%llu,"wallUs":%llu,"maxUs":%llu,"threadUs":%llu,"maxTickGapMs":%llu,"reads":%llu,"cuts":%llu,"full":%d})",
        now,c.calls,c.wall,c.peak,c.cpu,c.gap,c.reads,c.cuts,int(log.full));
    record(msg);c=Cost{now+2000};
   }
  }
 } account{cost,now,frameGap,cpu,reads,started,threadUs};
 vise_target_image_info_v1 t{sizeof t};
 if(h->target_image(h->ctx,&t)!=VISE_OK||!t.build.data||std::string_view(t.build.data,t.build.len)!="1.0.2.1")return;
 log.poll(t.base_address,now,path,[&](uint64_t addr,auto& value){
  if(++reads>16000)return false;
  return addr>=65536 && addr<0x0000800000000000ULL-sizeof(value) && readAt(addr,value);
 });
 if(now<next)return;
 next=now+125;
 U errors=0;
 auto call=[&](uint64_t id,U count=0,U arg=0){
 vise_native_ctx_v1 c{sizeof c,count};c.args[0]=arg;
 if(h->invoke_native(h->ctx,id,&c)!=VISE_OK||!c.return_count){errors++;return 0u;}
 return U(c.returns[0]);
 };
 U station=call(0x0329D4DB2FC4C2D5);
 U track=call(0x82C12348BE8EF532,1,station);
 U pos=call(0x9F04FC8DDB7DC4CA,1,station);
 U dur=call(0xBD161DCEA2827A85,1,station);
 U line=call(0x76F3D6A5B7FCA811,1,0);
 auto entity=[&](uint64_t id){
 vise_native_ctx_v1 c{sizeof c};
 if(h->invoke_native(h->ctx,id,&c)!=VISE_OK||c.return_count<2){errors++;c.returns[0]=0;}
 return c;
 };
 auto query=[&](uint64_t id,const vise_native_ctx_v1& e){
 if(!e.returns[0])return 0u;
 vise_native_ctx_v1 c{sizeof c,2};c.args[0]=e.returns[0];c.args[1]=e.returns[1];
 if(h->invoke_native(h->ctx,id,&c)!=VISE_OK||!c.return_count){errors++;return 0u;}
 return U(c.returns[0]);
 };
 auto ped=entity(0x6471F11FF69D8A77);
 U context=query(0x56C92433B5671DD7,ped),last=query(0x897996699400483D,ped);
  int wanted=-1,positive=-1;
 if(ped.returns[0]){
  vise_native_ctx_v1 c{sizeof c,3};
  c.args[0]=ped.returns[0];c.args[1]=ped.returns[1];c.args[2]=0;
  if(h->invoke_native(h->ctx,0xDBCDB3C91E3F52B3,&c)==VISE_OK && c.return_count) positive=int(c.returns[0]!=0);
  else ++errors;
  auto before=errors;
  U level=query(0xF6740262543ACD06,ped);
  if(before==errors && level<=5 && positive==int(level>0))wanted=int(level);
  else ++errors;
 }else ++errors;
 char buf[512];
 sprintf_s(buf,R"({"ms":%llu,"station":"%08x","track":"%08x","posBits":"%08x","durBits":"%08x","line":%d,"wanted":%d,"wantedPositive":%d,"visible":%d,"playerContext":"%08x","playerLast":"%08x","errors":%u})",now,station,track,pos,dur,int(line),wanted,positive,visible(t.base_address),context,last,errors);
 record(buf);
 h->emit_event(h->ctx,sv("leonida.bridge.status"),sv(buf),0);
}
VISE_PLUGIN_ENTRY(const vise_host_api_v1* host,vise_plugin_info_v1* info){
 if(!vise_host_compatible(host)||!host->target_image||!host->emit_event||!host->register_tick||!host->invoke_native||!host->log)return VISE_ERR_UNAVAILABLE;
 if(!GetModuleFileNameW(nullptr,path,MAX_PATH)||!wcsrchr(path,L'\\'))return VISE_ERR_INTERNAL;
 auto leaf=wcsrchr(path,L'\\')+1;
 if(wcscpy_s(leaf,MAX_PATH-(leaf-path),L"leonida.log"))return VISE_ERR_INTERNAL;
 record("Leonida 0.7.1 waiting for F11");
 h=host;*info={sizeof(*info),VISE_ABI_MAJOR,VISE_ABI_MINOR,sv("Leonida Audio Bridge"),sv("0.7.1"),sv("Leonida")};
 return h->register_tick(h->ctx,sample,nullptr,&token);
}
VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host){if(host->unregister_tick)host->unregister_tick(host->ctx,token);}

#pragma comment(lib,"user32.lib")


