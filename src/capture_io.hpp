#pragma once
#define NOMINMAX
#include <windows.h>
#include <compressapi.h>
#include <psapi.h>
#pragma comment(lib,"Cabinet.lib")
#include "mix_probe.hpp"
#include "native_priority.hpp"
#include <atomic>
#include <bit>
#include <filesystem>
#include <fstream>
#include <thread>
#include <chrono>
#include <algorithm>
#include <map>
#include <memory>
#include <sstream>
namespace lc {
using namespace voice;
namespace fs=std::filesystem;
constexpr U NA=~0u;
inline U bits(float x){return std::bit_cast<U>(x);}
inline P us(){return std::chrono::duration_cast<std::chrono::microseconds>(
 std::chrono::steady_clock::now().time_since_epoch()).count();}
#ifdef LC_TEST
inline thread_local P(*testDiagnosticClock)(){};
#endif
inline P diagnosticUs(){
#ifdef LC_TEST
 if(testDiagnosticClock)return testDiagnosticClock();
#endif
 return us();
}
inline P cpu(){
 FILETIME a,b,k,u;
 if(!GetThreadTimes(GetCurrentThread(),&a,&b,&k,&u))return 0;
 auto val=[](FILETIME t){return P(t.dwHighDateTime)<<32|t.dwLowDateTime;};
 return (val(k)+val(u))/10;
}
enum Domain:U {Core,Nodes,Layers,Inputs,Buses,Cats,Radio,Peds,Subs,Banks,DomainCount};
enum Type:U {Clock=1,Game,RadioState,PoolState,Node,Source,Group,Layer,Slot,Decoder,RingState,
 Bank,Entry,Input,Filter,SendState,Bus,Edge,Category,Station,Person,Subtitle,Control,Extra,
 Coverage,Gap,Marker,Fault,MixerState,Vehicle,Levels,TimeTag,Emitter,DirectoryPage,LastType};
enum Mark:U {Manual=1,VehicleChange=10,RadioChange,TrackChange,Loudness,Settings,Wanted,SubChange,
 TimeReset,SpeechChange,LoadChange,PauseChange,RadioOn,CallbackGap,PoolReset};
struct Row {
 P key;U domain,n;
 U x[60];
};
static_assert(sizeof(Row)==256);
constexpr P keyOf(U type,U id,U sub=0){return (P(type)<<56)|(P(id)<<24)|sub;}
constexpr U maxRows=16300;
struct FrameData {
 P ms,deltaCpu,wall,gap,dropStart,dropEnd;
 U count,done,miss,reads,errors,dropped,level,hot;
 Row rows[maxRows];
 void init(P t){ms=t;deltaCpu=wall=gap=dropStart=dropEnd=0;count=done=miss=reads=errors=dropped=level=hot=0;}
 Row& put(U mod,U type,U id,U sub,std::initializer_list<U> values){
  if(count>=maxRows||values.size()>60){++miss;static thread_local Row dummy;dummy.n=0;return dummy;}
  auto& r=rows[count++];r.key=keyOf(type,id,sub);r.domain=mod;r.n=U(values.size());
  std::copy(values.begin(),values.end(),r.x);return r;
 }
 void mark(U t,U a=0,U b=0,U c=0){put(Core,Marker,count,0,{t,a,b,c});}
 void bad(U mod,U reason,U obj=0){++errors;put(mod,Fault,count,0,{mod,reason,obj});}
};
struct Queue {
 static constexpr U pages=32;
 static_assert(sizeof(FrameData)*pages<=128ull*1024*1024);
 std::unique_ptr<FrameData[]> data{new FrameData[pages]};
 std::atomic<U> head{},tail{};
 U pending()const {auto t=tail.load();return head.load()-t;}
 FrameData* begin(){return pending()>=pages?nullptr:&data[head.load()%pages];}
 void commit(){++head;}
};
using Bytes=std::vector<B>;
template<typename T> inline void push(Bytes& v,T val){
 auto p=(B*)&val;v.insert(v.end(),p,p+sizeof(T));
}
inline U crc(const B* p,size_t n){
 static const auto table=[](){
  std::array<U,256> a{};
  for(U i=0;i<256;++i){U v=i;for(int j=0;j<8;j++)v=(v>>1)^((v&1)?0xedb88320u:0);a[i]=v;}
  return a;
 }();
 U c=~0u;while(n--)c=table[(c^*p++)&255]^(c>>8);return ~c;
}
struct State {Row row;P seen;U cycle;};
struct Delta {
 std::unordered_map<P,State> live;
 U cycles[DomainCount]{};
 static void record(Bytes& b,const Row& r,P at,P mask){
  push(b,r.key);push(b,at);push(b,mask);push(b,U((r.domain<<8)|r.n));
  for(P m=mask;m;m&=m-1)push(b,r.x[std::countr_zero(m)]);
 }
 static P all(const Row& r){return (P(1)<<r.n)-1;}
 void encode(const FrameData& f,Bytes& b,std::ofstream& markers){
  Row header{keyOf(Clock,0),Core,12,{U(f.gap),U(f.wall),U(f.deltaCpu),f.reads,f.errors,f.done,
       f.miss,f.dropped,U(f.dropStart),U(f.dropEnd),f.level,f.count}};
  record(b,header,f.ms,all(header));
  for(U i=0;i<f.count;++i){
   auto& r=f.rows[i];U type=U(r.key>>56);
   if(type==Marker||type==Fault||type==Coverage||type==Gap){
    record(b,r,f.ms,all(r));
    if(type==Marker)markers<<"{\"ms\":"<<f.ms<<",\"kind\":"<<r.x[0]<<",\"a\":"<<r.x[1]
        <<",\"b\":"<<r.x[2]<<",\"c\":"<<r.x[3]<<"}\n";
    continue;
   }
   auto& s=live[r.key];P mask=all(r);
   if(s.row.n==r.n)for(U j=0;j<r.n;++j)if(s.row.x[j]==r.x[j])mask^=P(1)<<j;
   s.seen=f.ms;s.cycle=cycles[r.domain];s.row.key=r.key;s.row.n=r.n;s.row.domain=r.domain;
   std::copy_n(r.x,r.n,s.row.x);
   record(b,r,f.ms,mask);
  }
  if(f.done){
   for(auto it=live.begin();it!=live.end();){
    auto& s=it->second;U d=s.row.domain;
    if((f.done&(1u<<d))&&s.cycle!=cycles[d]&&!f.miss){
     Row tomb{s.row.key,d,0,{}};record(b,tomb,f.ms,0);it=live.erase(it);
    }else ++it;
   }
   for(U d=0;d<DomainCount;++d)if(f.done&(1u<<d))++cycles[d];
  }
 }
 void checkpoint(Bytes& b)const{for(auto& [k,s]:live)record(b,s.row,s.seen,all(s.row));}
};
#pragma pack(push,1)
struct Header {char magic[4]={'L','C','A','D'};U version=1,seq{},flags{};P ms{};U raw{},stored{},checksum{},headerCrc{};};
#pragma pack(pop)
static_assert(sizeof(Header)==40);
struct Session {
 static constexpr P MiB=1ull<<20;
 Queue queue;
 std::atomic<bool> stop{},finished{},opened{};
 std::atomic<U> error{},lost{},lastMarker{},shortRows{};
 std::atomic<P> written{},duration{},lastDropStart{},lastDropEnd{};
 P limit=2048*MiB,reserve=5120*MiB;
 fs::path dir;
 std::thread worker;
 ~Session(){stop=true;if(worker.joinable())worker.join();}
 void start(fs::path root){
  worker=std::thread([this,root](){
   try{run(root);}catch(...){error=1;}
   finished=true;
  });
 }
 void run(fs::path root){
  SYSTEMTIME t;GetLocalTime(&t);
  wchar_t name[64];
  swprintf_s(name,L"%04d-%02d-%02d_%02d-%02d-%02d_%03d",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
  fs::create_directories(root);
  if(fs::space(root).available<reserve){error=2;return;}
  dir=root/name;if(!fs::create_directory(dir)){error=3;return;}
  std::ofstream data(dir/"capture.lcad",std::ios::binary),index(dir/"capture.index"),perf(dir/"performance.csv"),marks(dir/"markers.jsonl");
  if(!data||!index||!perf||!marks){error=1;return;}
  U seq=0;P committedMs=0;
  auto meta=[&](bool ended){
   std::ofstream info(dir/(ended?"final.tmp":"session.json"));
   info<<"{\"format\":1,\"mod\":\"0.8.78\",\"game\":\"1.0.2.1\",\"session\":\""<<dir.filename().string()
       <<"\",\"closed\":"<<ended<<",\"error\":"<<error.load()<<",\"blocks\":"<<seq<<",\"bytes\":"<<written.load()
       <<",\"last_block_ms\":"<<committedMs<<",\"queued_ticks\":"<<queue.pending()<<",\"elapsed_ms\":"<<duration.load()<<",\"dropped_ticks\":"<<lost.load()<<",\"lost_from_ms\":"<<lastDropStart.load()
       <<",\"lost_to_ms\":"<<lastDropEnd.load()<<",\"skipped_rows\":"<<shortRows.load()<<"}\n";
   info.close();if(!info)throw std::runtime_error("metadata");
   if(ended&&!MoveFileExW((dir/"final.tmp").c_str(),(dir/"session.json").c_str(),MOVEFILE_REPLACE_EXISTING))error=1;
  };
  meta(false);opened=true;
  index<<"seq,ms,offset,flags,raw,stored,crc\n";
  perf<<"ms,ticks,wall_us,max_us,tick_cpu_us,writer_cpu_us,max_gap_ms,reads,errors,miss,queue,bytes,private_bytes,working_set,peak_working_set,level\n";
  struct Codec {COMPRESSOR_HANDLE h{};~Codec(){if(h)CloseCompressor(h);}} c;
  CreateCompressor(COMPRESS_ALGORITHM_XPRESS_HUFF,nullptr,&c.h);
  Delta delta;Bytes raw,packed;
  P lastKey=0,first=0,now=0,wall=0,peak=0,maxGap=0,tcpu=0,wcpu=cpu(),nextPerf=0;
  U frames=0,reads=0,bad=0,miss=0,level=0;
  auto flush=[&](bool full){
   if(raw.empty())return;
   Header h;h.seq=seq;h.ms=first;h.flags=full?1:0;h.raw=U(raw.size());
   SIZE_T n=0;packed.resize(raw.size()+65536);
   bool zipped=c.h&&Compress(c.h,raw.data(),raw.size(),packed.data(),packed.size(),&n)&&n<raw.size();
   if(zipped)h.flags|=2;
   auto& bytes=zipped?packed:raw;h.stored=zipped?U(n):h.raw;
   h.checksum=crc(bytes.data(),h.stored);h.headerCrc=crc((B*)&h,sizeof(h)-4);
   if(written+sizeof(h)+h.stored>limit){error=4;return;}
   if(fs::space(dir).available<reserve+h.stored+sizeof(h)){error=2;return;}
   data.write((char*)&h,sizeof h);data.write((char*)bytes.data(),h.stored);data.flush();
   if(!data){error=1;return;}
   index<<seq++<<','<<first<<','<<written.load()<<','<<h.flags<<','<<h.raw<<','<<h.stored<<','<<h.checksum<<'\n';
   committedMs=first;written+=sizeof(h)+h.stored;raw.clear();index.flush();marks.flush();
   if(!index||!marks||!perf)error=1;
  };
  auto stats=[&](){
   PROCESS_MEMORY_COUNTERS_EX mem{};mem.cb=sizeof mem;
   GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&mem,sizeof mem);
   auto cc=cpu();
   perf<<now<<','<<frames<<','<<wall<<','<<peak<<','<<tcpu<<','<<cc-wcpu<<','<<maxGap<<','<<reads<<','<<bad<<','<<miss<<','<<queue.pending()<<','<<written.load()<<','<<mem.PrivateUsage<<','<<mem.WorkingSetSize<<','<<mem.PeakWorkingSetSize<<','<<level<<'\n';
   perf.flush();wcpu=cc;nextPerf=now+1000;frames=reads=bad=miss=0;wall=peak=tcpu=maxGap=0;
  };
  while(!error){
   bool ending=stop.load();
   if(!queue.pending()){if(ending)break;Sleep(3);continue;}
   const auto& f=queue.data[queue.tail.load()%Queue::pages];
   now=f.ms;
   if(!seq||now-lastKey>=2000){
    flush(false);if(error)break;
    first=lastKey=now;delta.checkpoint(raw);
    if(!raw.empty())flush(true);
   }
   if(error)break;
   if(raw.empty())first=now;
   delta.encode(f,raw,marks);
   if(!seq)flush(true);
   else if(now-first>=250||raw.size()>2*MiB)flush(false);
   ++frames;wall+=f.wall;peak=std::max(peak,f.wall);tcpu+=f.deltaCpu;reads+=f.reads;
   maxGap=std::max(maxGap,f.gap);bad+=f.errors;miss+=f.miss+f.dropped;level=f.level;
   ++queue.tail;if(now>=nextPerf)stats();
  }
  if(!error)flush(false);
  if(frames)stats();
  data.close();index.close();marks.close();perf.close();
  if(!data||!marks||!index||!perf)error=1;
  meta(true);
 }
};
}
