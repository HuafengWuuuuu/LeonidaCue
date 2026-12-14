#include <windows.h>
#include <vise.h>
#include "voice_log.hpp"
#include <string_view>
#include <cstdio>
#include <bit>
#include <cmath>
using U=unsigned;
static const vise_host_api_v1* h;
static vise_handle_t token;
static vise_str_view_t sv(std::string_view s){return {s.data(),s.size()};}
template<class T> bool readAt(uint64_t addr,T& out){
 SIZE_T n=0;return ReadProcessMemory(GetCurrentProcess(),(void*)addr,&out,sizeof out,&n)&&n==sizeof out;
}
static int visible(uint64_t base){
 uint64_t m=0; U n=0;
 if(!readAt(base+0xab7eca0,m)||!m||!readAt(m+4,n)||n>5)return -1;
 int total=0;
 for(U i=0;i<n;i++){
 U size=0;if(!readAt(m+12+16*i,size)||size>256)return -1;
 total+=size;
 }
 return total;
}
static wchar_t path[MAX_PATH];
static void record(const char* line){
 FILE* fp=nullptr;
 if(!_wfopen_s(&fp,path,L"a")){fprintf(fp,"%s\n",line);fclose(fp);}
}
static void VISE_CALL sample(void*,double){
 static bool armed=false;
 if(!armed){
  if(!(GetAsyncKeyState(VK_F11)&0x8000))return;
  armed=true;record("F11");
 }
 static ULONGLONG next=0;auto now=GetTickCount64();
 vise_target_image_info_v1 t{sizeof t};
 if(h->target_image(h->ctx,&t)!=VISE_OK||!t.build.data||std::string_view(t.build.data,t.build.len)!="1.0.2.1")return;
 static voice::Log log;
 log.poll(t.base_address,now,path,[](uint64_t addr,auto& value){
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
 record("Leonida 0.5 waiting for F11");
 h=host;*info={sizeof(*info),VISE_ABI_MAJOR,VISE_ABI_MINOR,sv("Leonida Audio Bridge"),sv("0.5"),sv("Leonida")};
 return h->register_tick(h->ctx,sample,nullptr,&token);
}
VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host){if(host->unregister_tick)host->unregister_tick(host->ctx,token);}

#pragma comment(lib,"user32.lib")


