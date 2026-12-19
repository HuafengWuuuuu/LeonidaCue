#pragma once
#include "capture_io.hpp"
#include <set>
namespace lc {
struct Cursor {U next{},round=1;P due{},began{},last{},worst{};};
struct Stamp {P a{},b{},c{};U generation{},round{};};
struct Probe {
 FrameData* page{};P base{},deadline{},ms{};
 Cursor cur[DomainCount]{};
 U serial{},domain{},level{},nodes{},voices{},decs{},categories{},mixTick{},turn{};
 U nVoices{},nDecs{},nNodes{},nLayerDecs{},sourceDecs{},layerDecs{};
 Pool pool{};Block<256> active;Block<2048> kinds;
 P mixer{},inputs{},outputs{},banks{};
 U busCount{};B inCount{};Block<12> masks;Meters meters{};
 struct IdentityKey {P a,b; bool operator==(const IdentityKey&)const=default;};
 struct Hash {size_t operator()(IdentityKey x)const{return x.a^(x.b*0x9e3779b97f4a7c15ull);}};
 std::unordered_map<IdentityKey,U,Hash> ids;
 std::unordered_map<P,Stamp> stamps;
 U bankCount{};
 std::unordered_set<U> knownBanks;
 std::vector<U> bankOrder;
 std::vector<U> layerNodes,stageNodes;
 std::unordered_map<U,U> changes;
 U token(P p,P b=0){
  if(!p)return 0;
  auto [it,fresh]=ids.try_emplace({p,b},0);
  if(fresh)it->second=++serial;
  return it->second;
 }
 U generation(U type,U id,U sub,P a,P b=0,P c=0){
  auto& x=stamps[keyOf(type,id,sub)];U round=cur[domain].round;
  if(!x.generation||x.round+1<round||a!=x.a||b!=x.b||c!=x.c)x={a,b,c,++serial,round};
  x.round=round;return x.generation;
 }
 void change(U k,U v,U mark,U obj=0){
  auto [i,fresh]=changes.try_emplace(k,v);
  if(!fresh&&i->second!=v){page->mark(mark,obj,i->second,v);i->second=v;}
 }
 bool expired()const{return page->count>=maxRows-64||us()>=deadline;}
 bool bytes(P addr,void* out,size_t n){
  ++page->reads;SIZE_T actual{};
  return addr>=65536&&addr<0x800000000000ull-n&&ReadProcessMemory(GetCurrentProcess(),(void*)addr,out,n,&actual)&&actual==n;
 }
 template<class T> bool rd(P addr,T& value){return bytes(addr,&value,sizeof value);}
 auto reader(){return [this](P p,auto& v){return rd(p,v);};}
 U rva(P addr)const{return addr>=base&&addr-base<0x8000000?U(addr-base):0;}
 Row& row(U type,U id,U sub,std::initializer_list<U> v){return page->put(domain,type,id,sub,v);}
 void bad(U reason,U id=0){page->bad(domain,reason,id);}
 template<class Fn> void sweep(U total,U period,Fn fn){
  auto& c=cur[domain];
  if(!c.next)c.began=ms;
  if(c.next>total){bad(2);c.next=0;}
  U first=c.next;
  while(c.next<total&&!expired()){fn(c.next);++c.next;}
  bool complete=c.next==total;
  if(complete){page->done|=1u<<domain;c.worst=std::max(c.worst,ms-c.last);c.last=ms;}
  row(Coverage,domain,0,{domain,c.round,total,first,c.next,U(complete),U(ms-c.began),U(c.worst)});
  if(complete){c.next=0;c.due=ms+period;++c.round;}
  else row(Gap,domain,0,{domain,first,c.next,total,U(ms-c.began)});
 }
 void bankRef(H bank){
  if(bank<32768&&knownBanks.insert(bank).second)bankOrder.push_back(bank);
 }
 struct Directory {P resource{},table{};Block<16> header{};U size{},count{},flag{};};
 bool directory(U bank,Directory& d){
  Block<24> refs;
  if(!banks||bank>=32768||(bankCount&&bank>=bankCount)||!rd(banks+bank*0x868ull+8,d.resource)||!d.resource||
     !rd(d.resource+0x30,refs)||!refs.at<P>(0)||!rd(refs.at<P>(0),d.header)||
     d.header.at<U>(0)!=0x54414441)return false;
  d.table=refs.at<P>(16);d.count=d.header.at<U>(8);d.size=d.header.at<U>(12);d.flag=d.header.at<B>(6);
  return d.table&&d.count&&d.count<=32768&&d.size>=16+4*d.count&&d.size<=0x1000000;
 }
 // Only ADAT header and directory words. Payload offsets are never dereferenced.
 void entry(U object,U sub,H bank,H ord,U gen){
  bankRef(bank);Directory d;U w=0;P check{};
  if(!directory(bank,d)||ord>=d.count||!rd(d.table+4*ord,w)||
     !rd(banks+bank*0x868ull+8,check)||check!=d.resource){bad(10,object);return;}
  row(Entry,object,sub,{bank,ord,token(d.resource),d.flag,w&0x1fffffff,w>>29,d.count,d.size,gen});
 }
 // Stream words only. Never traverse an offset to a data chunk.
 std::unordered_map<U,U> resumePage;
 void bank(U index){
  U id=bankCount?index:bankOrder[index];Directory d;
  P resource{};
  if(!rd(banks+id*0x868ull+8,resource)){bad(11,id);return;}
  if(!resource)return;
  if(!directory(id,d)){bad(11,id);return;}
  U first{},last{};Block<16> desc;
  if(!rd(d.table,first)||!rd(d.table+4*(d.count-1),last)){bad(12,id);return;}
  bool known=d.flag==2||d.flag==0x21||d.flag==0x25||d.flag==0x61;
  U begin=d.flag==2?16:20+2*d.count+(d.flag==0x61?4:0);
  bool ok=known&&d.size>=begin+4*d.count+16&&rd(d.table+4*d.count,desc);
  P end{};
  if(!rd(banks+id*0x868ull+8,end)||end!=d.resource){bad(13,id);return;}
  U gen=generation(Bank,id,0,d.resource,d.table,first);
  row(Bank,id,0,{token(d.resource),gen,d.flag,d.count,d.size,first,last,
   d.header.at<U>(0),d.header.at<U>(4),U(ok),desc.at<U>(0),desc.at<U>(4),desc.at<U>(8),desc.at<U>(12)});
  if(!known){bad(32,id);return;}
  U pages=(d.count+55)/56;
  auto& cursor=resumePage[id];
  for(U k=0;k<pages;k++){
   if(expired()){bad(18,id);break;}
   U start=(cursor%pages)*56,n=std::min(56u,d.count-start);
   std::array<U,56> raw;
   cursor=(cursor+1)%pages;
   if(!bytes(d.table+4*start,raw.data(),4*n)||!rd(banks+id*0x868ull+8,end)||end!=d.resource){bad(19,id);break;}
   auto& r=row(DirectoryPage,id,start,{gen,d.flag,start,n});
   std::copy_n(raw.begin(),n,r.x+4);r.n+=n;
  }
 }
 void decoder(U parent,U slot,P p,U expected){
  if(!p)return;
  Block<16> head;
  if(!rd(p,head)){bad(14,parent);return;}
  P vt=head.at<P>(0);U fam=decoderFamily(base,vt),code=head.at<U>(8),id=token(p);
  Block<0x40> ring;
  U n=0,cap=0;P cursor=0;
  if(fam&&codecMatches(fam,code)&&rd(p+(fam==1?0x100:0x10),ring)){
   n=ring.at<U>(0x34);cap=ring.at<U>(0xc);cursor=ring.at<P>(0x38);
  }
  row(Decoder,parent,slot,{id,generation(Decoder,parent,slot,p,vt,cursor),rva(vt),fam,code,expected,n,cap,token(cursor),head.at<U>(12)});
  if(slot)++nLayerDecs;else ++nDecs;
  if(!cursor||!cap||n>16||!n){bad(15,parent);return;}
  for(U ch=0;ch<n;ch++){
   Ring a{};P check{};
   if(!rd(cursor+ch*sizeof(Ring),a)||!rd(p,check)||check!=vt){bad(16,parent);continue;}
   row(RingState,parent,slot*16+ch,{id,slot,ch,a.read,a.write,a.available,a.base,cap,
      U(a.read<cap&&a.write<cap&&a.available<=cap&&!(a.read&1))});
  }
 }
 // Bus sweeps are less frequent than input sweeps. Sample only the
 // referenced stages here, inside the interval bracketed by mixTick.
 std::array<bool,256> requested{};
 void routeBuses(){
  for(U i=0;i<requested.size()&&i<busCount;i++){
   if(!requested[i])continue;
   if(expired()){bad(59,i);break;}
   Block<0x1a4> b;
   if(!rd(outputs+P(i)*0x820+0x670,b)||b.at<U>(0x164)!=i||b.at<U>(0x160)>16){
    bad(49,i);continue;
   }
   U present=0;
   for(U c=0;c<b.at<U>(0x160);++c)if(b.at<P>(c*8))present|=1u<<c;
   row(Extra,i,0x700,{0x7e4,mixTick,b.at<U>(0x1a0),b.at<U>(0x160),
       b.at<U>(0x174),present,b.at<U>(0x188)});
  }
 }
 // For inputs, bind to the input generation and buffer read during this
 // sweep. A previous node scan may be tens of milliseconds out of date.
 void selectors(P p,U id,U gen,bool inputPass,U buffer=NA){
  Block<0x24c> a,b;
  if(pool.stride<sizeof a||!rd(p,a)||a.at<P>(0)!=base+0x65f4d30||
     a.at<B>(0x36)!=3||a.at<U>(0x240)>32||
     (inputPass&&buffer!=a.at<H>(8))||!rd(p,b)||b.at<P>(0)!=a.at<P>(0)||
     b.at<B>(0x36)!=3||a.at<U>(0x240)!=b.at<U>(0x240)||a.at<H>(8)!=b.at<H>(8)||
     a.at<U>(0x248)!=b.at<U>(0x248)||a.at<B>(0x38)!=b.at<B>(0x38)||
     std::memcmp(a.bytes.data()+0x40,b.bytes.data()+0x40,16*a.at<U>(0x240))){
    bad(inputPass?48:34,id);return;
  }
  U sub=inputPass?0x500:0x100;
  row(Extra,id,sub,{0x240,gen,a.at<U>(0x240),a.at<H>(8),a.at<B>(0x38),a.at<U>(0x248)});
  for(U slot=0;slot<a.at<U>(0x240);++slot){
   U off=0x40+16*slot;
   U upstream=a.at<H>(off+10);
   if(inputPass&&upstream<requested.size())requested[upstream]=true;
   row(Extra,id,sub+0x100+slot,{off,gen,a.at<H>(off+10),a.at<U>(off),a.at<U>(off+4),a.at<H>(off+8)});
  }
 }
 // Observe dispatch conditions, not a claim that the output call occurred.
 void outputBranch(){
  P vt{},fn{},sink{},out{},post{};U last{},tick{},count=NA;Block<2> switches;
  Block<2> conditions;U ba=NA,bb=NA;
  if(!rd(mixer,vt)||!vt||!rd(vt+0xa8,fn)||!rd(mixer+8,sink)||
     !rd(mixer+0x3cdfa,switches)||!rd(mixer+0x154c,last)||
     !rd(mixer+0x18,out)||out!=outputs||!rd(vt+0x80,post)){bad(57);return;}
  if(vt==base+0x65f48b0&&post==base+0x5267350){
   if(!rd(mixer+0x3ceba,conditions)||!rd(mixer+0x3d3fc,count)){bad(58);return;}
   ba=conditions.at<B>(0);bb=conditions.at<B>(1);
  }
  if(!rd(mixer+0x1548,tick)){bad(57);return;}
  row(Extra,0,0x400,{0x3cdfa,mixTick,tick,rva(fn),switches.at<B>(0),switches.at<B>(1),U(sink!=0),last,rva(post),ba,bb,count});
 }
 void node(U j){
  if(!(active.bytes[j/8]&(1u<<(j%8))))return;
  ++nNodes;P p=pool.base+P(j)*pool.stride;
  Block<0x200> n;
  if(!rd(p,n)){bad(20,j);return;}
  U kind=kinds.bytes[j],vt=rva(n.at<P>(0));
  bool standalone=kind==0&&vt==0x65f4e20;
  U gen=generation(Node,j,0,n.at<P>(0),standalone?P(n.at<U>(0x68))<<8:kind,standalone?n.at<P>(0x70):0);
  auto output=[&](U o)->U{return standalone?n.at<H>(o):NA;};
  row(Node,j,0,{gen,kind,vt,output(8),output(10),output(12),output(14)});
  if(kind==1&&vt==0x65f4ad0)stageNodes.push_back(j);
  if(!standalone){
   if(kind==3)selectors(p,j,gen,false);
   if(kind==0)bad(21,j);
   if(kind==1&&vt==0x65f4ad0)row(Extra,j,8,{0x108,n.at<U>(0x108),n.at<U>(0x10c),n.at<U>(0x1ec)});
   return;
  }
  H b=n.at<H>(0x68),ord=n.at<H>(0x6a);
  U code=(n.at<U>(0x114)>>17)&15;
  Block<32> fmt;
  bool formatted=n.at<P>(0x70)&&rd(n.at<P>(0x70),fmt);
  if(!formatted&&n.at<P>(0x70))bad(33,j);
  auto link=route(base,p,reader());
  Block<0x120> again;
  if(!rd(p,again)||again.at<P>(0x60)!=n.at<P>(0x60)||again.at<P>(0x70)!=n.at<P>(0x70)||
     again.at<U>(0x68)!=n.at<U>(0x68)){bad(22,j);return;}
  row(Source,j,0,{gen,b,ord,code,n.at<H>(0x78),n.at<H>(0xbc),n.at<U>(0xd8),n.at<U>(0xe0),
      n.at<U>(0xac),n.at<U>(0x40),n.at<U>(0x44),n.at<U>(0xc0),n.at<U>(0xd0),n.at<B>(0x117),
      n.at<B>(0x38),n.at<H>(0x34),n.at<B>(0x37),U(link.paused),token(n.at<P>(0x60)),token(n.at<P>(0x70)),
      n.at<U>(0xec),n.at<U>(0xdc),n.at<U>(0x114),formatted?fmt.at<B>(28):NA,
      formatted?fmt.at<B>(29):NA,formatted?fmt.at<H>(8):NA,formatted?fmt.at<U>(0):NA});
  if(b<32768&&ord<32768)entry(j,0,b,ord,gen);
  decoder(j,0,n.at<P>(0x60),code);
 }
 struct LayerRef {U node,g,v;P group,voice,ref;U tick;};
 std::vector<LayerRef> layers;
 std::vector<U> groupNodes;
 U groupNode{},groupIndex{};bool building{};
 bool groups(){
  if(!building){groupNodes=layerNodes;layers.clear();groupNode=groupIndex=0;building=true;}
  for(;groupNode<groupNodes.size();++groupNode,groupIndex=0){
   U j=groupNodes[groupNode];
   if(expired()){bad(23,j);return false;}
   if(j>=pool.count){bad(23,j);continue;}
   Block<0x200> n;
   if(!rd(pool.base+P(j)*pool.stride,n)||n.at<P>(0)!=base+0x65f4ad0){bad(24,j);continue;}
   U count=n.at<U>(0x10c);
   if(count>64||count>n.at<U>(0x108)){bad(25,j);continue;}
   for(;groupIndex<count;++groupIndex){
    if(expired()){bad(23,j);return false;}
    U k=groupIndex;
    P p{};Block<0x1b0> g;
    if(!rd(n.at<P>(0x110)+8*k,p)||!p||!rd(p,g)){bad(26,j);continue;}
    U voices=g.at<U>(0xc4);
    row(Group,j,k,{token(p),voices,g.at<B>(0x1a7),n.at<U>(0x1ec),g.at<U>(0xc0)});
    if(voices>32){bad(27,j);continue;}
    P table[32]{},addr=g.at<P>(0xc8);
    if(voices&&!bytes(addr,table,8*voices)){bad(28,j);continue;}
    for(U l=0;l<voices;l++)layers.push_back({j,k,l,p,table[l],addr+8*l,n.at<U>(0x1ec)});
   }
  }
  building=false;return true;
 }
 void layer(U idx){
  auto a=layers[idx];P p=a.voice,check{};Block<0x118> v;
  if(!p||!rd(p,v)||!rd(a.ref,check)||check!=p){bad(29,idx);return;}
  P clip=v.at<P>(0xd0);
  U id=token(p,a.group),gen=generation(Layer,id,0,p,a.group,clip);
  U count=v.at<B>(0xc2),current=v.at<B>(0xc3),init=v.at<B>(0xc8);
  U bank=NA,ord=NA,z=0,rate=0,len=0,code=NA,ch=NA;
  Block<0x60> c;Block<32> fmt;
  if(init&&clip&&rd(clip,c)){
   bank=c.at<H>(0x50);ord=c.at<H>(0x52);z=c.at<U>(0x5c);
   if(c.at<P>(0x30)&&rd(c.at<P>(0x30),fmt)){
    rate=fmt.at<H>(8);len=fmt.at<U>(0);code=fmt.at<B>(28);ch=fmt.at<B>(29);
   }
  }
  row(Layer,id,0,{gen,a.node,a.g,a.v,token(clip),bank,ord,code,ch,rate,len,z,count,current,
    v.at<B>(0xc4),init,v.at<B>(0xc9),v.at<B>(0xc6),v.at<B>(0xc7),v.at<B>(0x113),v.at<U>(0xa8),
    v.at<U>(0xac),v.at<U>(0xb0),v.at<U>(0xf4),a.tick,token(a.group)});
  if(!init)return;
  if(!clip||code==NA)bad(34,id);
  ++nVoices;
  if(bank<32768&&ord<32768)entry(id,1,H(bank),H(ord),gen);
  if(count>3){bad(30,id);return;}
  U before=page->count;
  for(U s=0;s<count;s++){
   U o=s*0x30;P d=v.at<P>(o);
   row(Slot,id,s,{gen,generation(Slot,id,s,d,clip,v.at<U>(o+0x18)),token(d),
     v.at<U>(o+0x18),v.at<U>(o+0x1c),v.at<U>(o+0x20),v.at<H>(o+0x24),v.at<H>(o+0x26),v.at<B>(o+0x28),U(current==s)});
   if(d)decoder(id,s+1,d,code);
  }
  Block<0x118> end;
  if(!rd(p,end)||end.at<P>(0xd0)!=clip||end.at<H>(0xc2)!=v.at<H>(0xc2)||
     (current<count&&end.at<P>(current*0x30)!=v.at<P>(current*0x30))){
    page->count=before;bad(31,id);
  }
 }

 void input(U i){
  P addr=inputs+P(i)*0x600;
  Block<0x600> v;
  if(!rd(addr,v)){bad(40,i);return;}
  P table=v.at<P>(0x240);
  U n=v.at<U>(0x234),node=v.at<H>(0x5f8),buffer=v.at<U>(0x5f4),ch=v.at<H>(0x5fa);
  U gen=generation(Input,i,0,node,buffer,ch);
  auto read=reader();
  auto l=measure(addr,gen,ms,v.at<P>(0x5e0),v.at<U>(0x5e8),meters[i],read,true);
  U before=page->count;
  row(Input,i,0,{gen,node,buffer,ch,v.at<U>(0x5b0),v.at<B>(0x5fc),n,v.at<U>(0x5e8),bits(l.peak),bits(l.rms),mixTick,
    masks.at<U>(0),masks.at<U>(4),masks.at<U>(8)});
  if(l.rms>=0)row(Extra,i,0x800,{0x5e8,gen,mixTick,v.at<U>(0x5e8),bits(l.first),bits(l.second)});
  for(U j=0;j<7;j++){
   U o=j*24;
   if(!v.at<B>(o+21))continue;
   auto& r=row(Filter,i,j,{gen,v.at<B>(o+20),v.at<B>(o+21),v.at<B>(o+0xa8+20)});
   for(U k=0;k<5;k++)r.x[r.n++]=v.at<U>(o+0xa8+4*k);
  }
  if(n>256||n>v.at<U>(0x230)||(n&&!table)){bad(41,i);return;}
  for(U j=0;j<n;++j){
   if(expired()){bad(42,i);break;}
   Block<144> s;
   if(!rd(table+144*j,s)){bad(43,i);continue;}
   U id=s.at<H>(128)&32767,w{};
   if(id>=4096||!rd(base+0x9ac81c0+id*32+24,w)||(w&65535)!=i){bad(44,i);continue;}
   U dst=w>>16&255,channels=1+(w>>24&63);
   if(channels>16||dst>=busCount){bad(45,i);continue;}
   requested[dst]=true;
   U ramp=0,inv=w>>30&1;
   for(U c=0;c<channels;c++){
    float a=s.at<float>(4*c),b=s.at<float>(64+4*c);
    if(!std::isfinite(a)||!std::isfinite(b)){bad(46,i);inv=2;}
    if(a<0||b<0)inv|=1;
    if(std::abs(a-b)>1e-5f)ramp=1;
   }
   auto& r=row(SendState,i,j,{gen,id,dst,channels,w,inv,ramp});
   for(U o:{0u,64u})for(U c=0;c<channels;c++)r.x[r.n++]=s.at<U>(o+c*4);
  }
  if(buffer<65535&&node<pool.count&&node<kinds.bytes.size()&&kinds.bytes[node]==3)
   selectors(pool.base+P(node)*pool.stride,i,gen,true,buffer);
  P again{};Block<16> tail;
  if(!rd(addr+0x240,again)||again!=table||!rd(addr+0x5f0,tail)||std::memcmp(tail.bytes.data(),v.bytes.data()+0x5f0,16)){
   page->count=before;bad(47,i);
  }
 }
 void bus(U i){
  P addr=outputs+P(i)*0x820;
  Block<0x820> b;
  if(!rd(addr,b)){bad(50,i);return;}
  U n=b.at<U>(0x7cc),ch=b.at<U>(0x7d0),id=b.at<U>(0x7d4);
  auto& r=row(Bus,i,0,{id,b.at<U>(0x810),ch,n,b.at<U>(0x7dc),b.at<U>(0x7f8),
   U(b.at<int>(0x7e4)<0),b.at<B>(0x806),b.at<B>(0x80c),mixTick});
  if(id!=i||ch>16||n>16){bad(51,i);return;}
  for(U o:{0x90u,0x2d0u})for(U c=0;c<ch;c++)r.x[r.n++]=b.at<U>(o+4*c);
  U present=0,valid=0;
  for(U c=0;c<ch;++c){
   if(b.at<P>(0x670+8*c))present|=1u<<c;
   if(b.at<H>(0x628+2*c)!=0xffff)valid|=1u<<c;
  }
  row(Extra,i,0x300,{0x802,b.at<B>(0x802),b.at<B>(0x80a),b.at<U>(0x7e4),mixTick,b.at<B>(0x808),b.at<B>(0x809),present,valid});
  // The 36 processor slots belong to the shared bus. Record presence
  // only. A populated slot is not proof of an enabled effect.
  P processors=0;
  for(U j=0;j<36;++j)if(b.at<P>(0x508+8*j))processors|=P(1)<<j;
  row(Extra,i,0x801,{0x508,mixTick,U(processors),U(processors>>32),U(b.at<P>(0x7b0)!=0),
      b.at<B>(0x807),b.at<B>(0x804),b.at<B>(0x805),b.at<U>(0x7fc)});
  for(U j=0;j<n;j++){
   U edge=b.at<H>(0x4e8+2*j);Block<32> a,check;
   P link=base+0x9ac81c0+32*edge;
   if(edge>=4096||!rd(link,a)||a.at<H>(24)!=i){bad(52,i);continue;}
   U dst=a.at<B>(26),flags=a.at<B>(27),idx=a.at<H>(20);
   Block<64> gains,again;
   P p=base+0x9ab81c0+64*idx;
   bool simple=!(flags&0x38)&&idx<1024&&rd(p,gains)&&rd(p,again)&&gains==again;
   H edgeNow{};
   if(!rd(link,check)||a!=check||!rd(addr+0x4e8+2*j,edgeNow)||edgeNow!=edge){bad(53,i);continue;}
   row(Extra,i,0x900+j,{0x4e8+2*j,mixTick,edge,dst,a.at<U>(0),a.at<U>(4),a.at<U>(8),a.at<U>(12)});
   auto& e=row(Edge,i,j,{edge,dst,flags,idx,a.at<H>(22),U(simple),U(dst<busCount)});
   if(simple)for(U k=0;k<16;k++)e.x[e.n++]=gains.at<U>(4*k);
  }
 }
 P tableCat{},resolved{},stations{};U countCat{};
 void category(U i){
  Block<16> ref;Block<0x140> a;Block<0x70> b;
  if(!rd(tableCat+i*16,ref)||!ref.at<P>(0)||!rd(ref.at<P>(0),a)){bad(60,i);return;}
  U own=a.at<H>(0x10a);P again{};
  bool valid=resolved&&own<countCat&&rd(resolved+0x70*own,b);
  if(!rd(tableCat+i*16,again)||again!=ref.at<P>(0)){bad(61,i);return;}
  auto& r=row(Category,i,0,{ref.at<U>(8),own,a.at<H>(0x108),a.at<U>(0),a.at<U>(0x70),a.at<B>(0x13c),
    valid?b.at<U>(0):NA,a.at<U>(0xb8),a.at<U>(0xbc),valid?b.at<U>(0x48):NA,valid?b.at<U>(0x4c):NA});
  // Offsets in the numeric category parameter bank, never follow untyped words.
  if(level<3||cur[Cats].round%4==1)for(U o=4;o<=0x20;o+=4)r.x[r.n++]=a.at<U>(o);
 }
 void control(U i){
  Block<4> state;
  if(!rd(mixer+0x1660+0x3030+0x468*i+0x460,state)){bad(55,i);return;}
  row(Control,i,0,{state.at<B>(0),state.at<B>(1),state.at<B>(2),state.at<B>(3)});
 }
 void station(U i){
  P st{},again{};Block<0x660> r;
  if(!rd(stations+0x40+i*8,st)||!st||!rd(st,r)||!rd(stations+0x40+i*8,again)||again!=st){bad(63,i);return;}
  U name{};P asset=r.at<P>(0x360);
  if(!asset||!rd(asset+8,name))name=NA;
  row(Station,i,0,{token(st),name,r.at<H>(8),r.at<U>(0x634),r.at<U>(0x638),r.at<U>(0x63c),r.at<B>(0x64e),r.at<B>(0x658)});
 }
 struct Line {U handle,which,category;Lines text;};
 std::unordered_set<U> currentLines;
 void subtitles(){
  P m{},again{};Block<0x118> h,end;
  if(!rd(base+0xab7eca0,m)||!m||!rd(m,h)||h.at<U>(4)>5||h.at<U>(0x114)>20){bad(64);return;}
  auto read=reader();std::vector<Line> lines;
  for(U i=0;i<h.at<U>(4);i++){
   U off=8+16*i,n=h.at<U>(off+4);
   if(n>256||n>h.at<U>(off)){bad(65,i);return;}
   for(U j=0;j<n;j++){
    U id{};
    if(expired()||!rd(h.at<P>(off+8)+4*j,id)){bad(66,i);return;}
    Line l{id,1,i,{}};activeLine(h,id,read,l.text);lines.push_back(std::move(l));
   }
  }
  for(U j=0;j<h.at<U>(0x114);j++){
   U id{};if(!rd(m+0x120+j*0x70,id)){bad(67,j);return;}
   Line l{id,0,j,{}};lineAt(m+0x130+j*0x70,read,l.text);lines.push_back(std::move(l));
  }
  if(!rd(base+0xab7eca0,again)||m!=again||!rd(m,end)||end.at<U>(0x114)!=h.at<U>(0x114)||
      std::memcmp(h.bytes.data()+4,end.bytes.data()+4,84)){bad(68);return;}
  std::unordered_set<U> visible;
  for(auto& l:lines){
   if(l.which)visible.insert(l.handle);
   P digest=14695981039346656037ull;U tagCount=0;
   U gen=generation(Subtitle,l.handle,0,m);
   for(auto& text:l.text){
    for(unsigned char c:text)if(c!='\r')digest=(digest^c)*1099511628211ull;
    size_t pos=0;
    while((pos=text.find("~sl:",pos))!=std::string::npos){
     unsigned delay{},length{};
     if(sscanf_s(text.c_str()+pos,"~sl:%u:%u~",&delay,&length)>=2)
      row(TimeTag,l.handle,tagCount++,{gen,delay,length});
     pos+=4;
    }
   }
   row(Subtitle,l.handle,l.which*65536+l.category,{gen,l.which,l.category,U(!l.text.empty()),U(digest),U(digest>>32),tagCount});
  }
  for(U id:visible)if(!currentLines.contains(id))page->mark(SubChange,id,0,1);
  for(U id:currentLines)if(!visible.contains(id))page->mark(SubChange,id,1,0);
  currentLines=std::move(visible);
  page->done|=1u<<Subs;cur[Subs].round++;cur[Subs].due=ms+25;
 }
 void audio(U mod){
  domain=mod;
  switch(mod){
  case Nodes:{
   Pool p{};
   if(!rd(base+0x9af29f8,p)||!p.base||!p.count||p.count>2048||p.stride<512||p.stride>65536||
    !rd(base+0x9aeb630,active)||!rd(base+0x9aeb630+0xaa8,kinds)){bad(1);break;}
   if(p!=pool){pool=p;page->mark(PoolReset,p.count,p.stride);cur[Nodes].next=0;cur[Layers].next=0;building=false;layers.clear();layerNodes.clear();}
   if(!cur[Nodes].next){stageNodes.clear();nNodes=nDecs=0;}
   row(PoolState,0,0,{token(p.base),p.count,p.stride});
   for(U j=0;j<8;j++){
    auto& r=row(Extra,0,j,{j*32});
    for(U i=0;i<8;i++)r.x[r.n++]=active.at<U>(j*32+i*4);
   }
   sweep(pool.count,level>=5?50:16,[&](U j){node(j);});
   if(!cur[Nodes].next){layerNodes=stageNodes;nodes=nNodes;sourceDecs=nDecs;decs=sourceDecs+layerDecs;}
   break;}
  case Layers:
   if(!cur[Layers].next){nVoices=nLayerDecs=0;if(!groups()){row(Gap,domain,0,{domain,groupNode,groupIndex,U(groupNodes.size()),U(ms-cur[domain].last)});break;}}
   sweep(U(layers.size()),level>=5?50:25,[&](U i){layer(i);});
   if(!cur[Layers].next){voices=nVoices;layerDecs=nLayerDecs;decs=sourceDecs+layerDecs;}
   break;
  case Inputs:case Buses:
   if(!rd(base+0xa924088,mixer)||!mixer||!rd(mixer+0x14,busCount)||!busCount||busCount>4096||
    !rd(mixer+0x18,outputs)||!outputs||!rd(mixer+0x28,inputs)||!inputs||
    !rd(mixer+0x1540,inCount)||!rd(mixer+0x1548,mixTick)){bad(54);break;}
   if(mod==Inputs){
    if(!rd(base+0x9aea944,masks)){masks={};bad(56);}
    requested.fill(false);requested[0]=true;
    row(MixerState,0,0,{inCount,busCount,mixTick});
    sweep(U(inCount)+205,level>=5?50:25,[&](U i){if(i<inCount)input(i);else control(i-inCount);});
    routeBuses();
    outputBranch();
   }else sweep(busCount,level>=4?150:50,[&](U i){bus(i);});
   break;
  case Cats:
   if(!rd(base+0xaa282ec,countCat)||!countCat||countCat>8192||
      !rd(base+0xaa282f8,tableCat)||!tableCat||!rd(base+0x9f148e8,resolved)){bad(62);break;}
   categories=countCat;
   sweep(countCat,level>=4?100:50,[&](U i){category(i);});
   break;
  case Radio:{
   U n{};P vt{},st{},veh{};B driving{},on{};
   if(!rd(base+0xab5cdf8,stations)||!stations||!rd(stations,vt)||vt!=base+0x61da110||
      !rd(stations+0x840,n)||n>256){bad(69);break;}
   if(!rd(stations+0xf60,st)||!rd(stations+0xf90,veh)||!rd(stations+0xfff,driving)||!rd(stations+0x1000,on))bad(76);
   row(RadioState,0,0,{n,token(st),token(veh),driving,on});
   sweep(n,level>=4?200:50,[&](U i){station(i);});
   break;}
  case Subs:subtitles();break;
  case Banks:
   if(!banks){bad(11);break;}
   if(!cur[Banks].next){
    if(!rd(base+0x9ab806c,bankCount)||bankCount>32768||!bankCount){bankCount=0;bad(17);}
   }
   sweep(bankCount?bankCount:U(bankOrder.size()),level?1500:500,[&](U i){bank(i);});break;
  }
 }
};
}
