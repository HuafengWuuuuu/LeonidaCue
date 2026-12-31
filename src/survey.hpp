#pragma once
#include "game_offsets.hpp"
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
  if(!banks||bank>=32768||(bankCount&&bank>=bankCount)||!rd(banks+bank*static_cast<unsigned long long>(game_offsets::bank::stride)+game_offsets::bank::resource,d.resource)||!d.resource||
     !rd(d.resource+game_offsets::bank::directory_refs,refs)||!refs.at<P>(game_offsets::bank::header_ptr)||!rd(refs.at<P>(game_offsets::bank::header_ptr),d.header)||
     d.header.at<U>(game_offsets::bank::magic)!=0x54414441)return false;
  d.table=refs.at<P>(game_offsets::bank::stream_words);d.count=d.header.at<U>(game_offsets::bank::stream_count);d.size=d.header.at<U>(game_offsets::bank::directory_bytes);d.flag=d.header.at<B>(game_offsets::bank::layout);
  return d.table&&d.count&&d.count<=32768&&d.size>=16+4*d.count&&d.size<=0x1000000;
 }
 // Only ADAT header and directory words. Payload offsets are never dereferenced.
 void entry(U object,U sub,H bank,H ord,U gen){
  bankRef(bank);Directory d;U w=0;P check{};
  if(!directory(bank,d)||ord>=d.count||!rd(d.table+4*ord,w)||
     !rd(banks+bank*static_cast<unsigned long long>(game_offsets::bank::stride)+game_offsets::bank::resource,check)||check!=d.resource){bad(10,object);return;}
  row(Entry,object,sub,{bank,ord,token(d.resource),d.flag,w&0x1fffffff,w>>29,d.count,d.size,gen});
 }
 // Stream words only. Never traverse an offset to a data chunk.
 std::unordered_map<U,U> resumePage;
 void bank(U index){
  U id=bankCount?index:bankOrder[index];Directory d;
  P resource{};
  if(!rd(banks+id*static_cast<unsigned long long>(game_offsets::bank::stride)+game_offsets::bank::resource,resource)){bad(11,id);return;}
  if(!resource)return;
  if(!directory(id,d)){bad(11,id);return;}
  U first{},last{};Block<16> desc;
  if(!rd(d.table,first)||!rd(d.table+4*(d.count-1),last)){bad(12,id);return;}
  bool known=d.flag==2||d.flag==0x21||d.flag==0x25||d.flag==0x61;
  U begin=d.flag==2?16:20+2*d.count+(d.flag==0x61?4:0);
  bool ok=known&&d.size>=begin+4*d.count+16&&rd(d.table+4*d.count,desc);
  P end{};
  if(!rd(banks+id*static_cast<unsigned long long>(game_offsets::bank::stride)+game_offsets::bank::resource,end)||end!=d.resource){bad(13,id);return;}
  U gen=generation(Bank,id,0,d.resource,d.table,first);
  row(Bank,id,0,{token(d.resource),gen,d.flag,d.count,d.size,first,last,
   d.header.at<U>(game_offsets::bank::magic),d.header.at<U>(game_offsets::bank::header_field_4),U(ok),desc.at<U>(0),desc.at<U>(4),desc.at<U>(8),desc.at<U>(12)});
  if(!known){bad(32,id);return;}
  U pages=(d.count+55)/56;
  auto& cursor=resumePage[id];
  for(U k=0;k<pages;k++){
   if(expired()){bad(18,id);break;}
   U start=(cursor%pages)*56,n=std::min(56u,d.count-start);
   std::array<U,56> raw;
   cursor=(cursor+1)%pages;
   if(!bytes(d.table+4*start,raw.data(),4*n)||!rd(banks+id*static_cast<unsigned long long>(game_offsets::bank::stride)+game_offsets::bank::resource,end)||end!=d.resource){bad(19,id);break;}
   auto& r=row(DirectoryPage,id,start,{gen,d.flag,start,n});
   std::copy_n(raw.begin(),n,r.x+4);r.n+=n;
  }
 }
 void decoder(U parent,U slot,P p,U expected){
  if(!p)return;
  Block<16> head;
  if(!rd(p,head)){bad(14,parent);return;}
  P vt=head.at<P>(game_offsets::decoder::vptr);U fam=decoderFamily(base,vt),code=head.at<U>(game_offsets::decoder::codec),id=token(p);
  Block<0x40> ring;
  U n=0,cap=0;P cursor=0;
  if(fam&&codecMatches(fam,code)&&rd(p+(fam==1?game_offsets::decoder::opus_ring:game_offsets::decoder::other_ring),ring)){
   n=ring.at<U>(game_offsets::decoder::ring_count);cap=ring.at<U>(game_offsets::decoder::ring_capacity);cursor=ring.at<P>(game_offsets::decoder::ring_cursor);
  }
  row(Decoder,parent,slot,{id,generation(Decoder,parent,slot,p,vt,cursor),rva(vt),fam,code,expected,n,cap,token(cursor),head.at<U>(game_offsets::decoder::field_c)});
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
   if(!rd(outputs+P(i)*game_offsets::bus::stride+game_offsets::bus::channel_pointers,b)||b.at<U>(game_offsets::bus::output_index)!=i||b.at<U>(game_offsets::bus::output_channels)>16){
    bad(49,i);continue;
   }
   U present=0;
   for(U c=0;c<b.at<U>(game_offsets::bus::output_channels);++c)if(b.at<P>(c*8))present|=1u<<c;
   row(Extra,i,0x700,{game_offsets::bus::status,mixTick,b.at<U>(game_offsets::bus::output_hash),b.at<U>(game_offsets::bus::output_channels),
       b.at<U>(game_offsets::bus::output_status),present,b.at<U>(game_offsets::bus::output_mode)});
  }
 }
 // For inputs, bind to the input generation and buffer read during this
 // sweep. A previous node scan may be tens of milliseconds out of date.
 void selectors(P p,U id,U gen,bool inputPass,U buffer=NA){
  Block<0x24c> a,b;
  if(pool.stride<sizeof a||!rd(p,a)||a.at<P>(game_offsets::node::vptr)!=base+game_offsets::node::dsp_vtable||
     a.at<B>(game_offsets::node::kind)!=3||a.at<U>(game_offsets::dsp::route_count)>32||
     (inputPass&&buffer!=a.at<H>(game_offsets::node::buffers))||!rd(p,b)||b.at<P>(game_offsets::node::vptr)!=a.at<P>(game_offsets::node::vptr)||
     b.at<B>(game_offsets::node::kind)!=3||a.at<U>(game_offsets::dsp::route_count)!=b.at<U>(game_offsets::dsp::route_count)||a.at<H>(game_offsets::node::buffers)!=b.at<H>(game_offsets::node::buffers)||
     a.at<U>(game_offsets::dsp::field_248)!=b.at<U>(game_offsets::dsp::field_248)||a.at<B>(game_offsets::node::flags)!=b.at<B>(game_offsets::node::flags)||
     std::memcmp(a.bytes.data()+game_offsets::dsp::routes,b.bytes.data()+game_offsets::dsp::routes,game_offsets::dsp::route_stride*a.at<U>(game_offsets::dsp::route_count))){
    bad(inputPass?48:34,id);return;
  }
  U sub=inputPass?0x500:0x100;
  row(Extra,id,sub,{game_offsets::dsp::route_count,gen,a.at<U>(game_offsets::dsp::route_count),a.at<H>(game_offsets::node::buffers),a.at<B>(game_offsets::node::flags),a.at<U>(game_offsets::dsp::field_248)});
  for(U slot=0;slot<a.at<U>(game_offsets::dsp::route_count);++slot){
   U off=game_offsets::dsp::routes+game_offsets::dsp::route_stride*slot;
   U upstream=a.at<H>(off+game_offsets::dsp::route_source_in_entry);
   if(inputPass&&upstream<requested.size())requested[upstream]=true;
   row(Extra,id,sub+0x100+slot,{off,gen,a.at<H>(off+game_offsets::dsp::route_source_in_entry),a.at<U>(off),a.at<U>(off+game_offsets::dsp::route_value_b),a.at<H>(off+game_offsets::dsp::route_value_c)});
  }
 }
 // Observe dispatch conditions, not a claim that the output call occurred.
 void outputBranch(){
  P vt{},fn{},sink{},out{},post{};U last{},tick{},count=NA;Block<2> switches;
  Block<2> conditions;U ba=NA,bb=NA;
  if(!rd(mixer,vt)||!vt||!rd(vt+game_offsets::mixer::render_vslot,fn)||!rd(mixer+game_offsets::mixer::sink,sink)||
     !rd(mixer+game_offsets::mixer::switches,switches)||!rd(mixer+game_offsets::mixer::last_tick,last)||
     !rd(mixer+game_offsets::mixer::outputs,out)||out!=outputs||!rd(vt+game_offsets::mixer::post_vslot,post)){bad(57);return;}
  if(vt==base+game_offsets::mixer::vtable&&post==base+game_offsets::mixer::post_process){
   if(!rd(mixer+game_offsets::mixer::conditions,conditions)||!rd(mixer+game_offsets::mixer::condition_count,count)){bad(58);return;}
   ba=conditions.at<B>(0);bb=conditions.at<B>(1);
  }
  if(!rd(mixer+game_offsets::mixer::tick,tick)){bad(57);return;}
  row(Extra,0,0x400,{game_offsets::mixer::switches,mixTick,tick,rva(fn),switches.at<B>(0),switches.at<B>(1),U(sink!=0),last,rva(post),ba,bb,count});
 }
 void node(U j){
  if(!(active.bytes[j/8]&(1u<<(j%8))))return;
  ++nNodes;P p=pool.base+P(j)*pool.stride;
  Block<game_offsets::node::snapshot_span> n;
  if(!rd(p,n)){bad(20,j);return;}
  U kind=kinds.bytes[j],vt=rva(n.at<P>(game_offsets::node::vptr));
  bool standalone=kind==0&&vt==game_offsets::node::source_vtable;
  U gen=generation(Node,j,0,n.at<P>(game_offsets::node::vptr),standalone?P(n.at<U>(game_offsets::node::bank))<<8:kind,standalone?n.at<P>(game_offsets::node::clip):0);
  auto output=[&](U o)->U{return standalone?n.at<H>(o):NA;};
  row(Node,j,0,{gen,kind,vt,output(8),output(10),output(12),output(14)});
  if(kind==1&&vt==game_offsets::node::grouped_vtable)stageNodes.push_back(j);
  if(!standalone){
   if(kind==3)selectors(p,j,gen,false);
   if(kind==0)bad(21,j);
   if(kind==1&&vt==game_offsets::node::grouped_vtable)row(Extra,j,8,{game_offsets::node::group_capacity,n.at<U>(game_offsets::node::group_capacity),n.at<U>(game_offsets::node::group_count),n.at<U>(game_offsets::node::mix_tick)});
   return;
  }
  H b=n.at<H>(game_offsets::node::bank),ord=n.at<H>(game_offsets::node::ordinal);
  U code=(n.at<U>(game_offsets::node::codec_flags)>>17)&15;
  Block<32> fmt;
  bool formatted=n.at<P>(game_offsets::node::clip)&&rd(n.at<P>(game_offsets::node::clip),fmt);
  if(!formatted&&n.at<P>(game_offsets::node::clip))bad(33,j);
  auto link=route(base,p,reader());
  Block<0x120> again;
  if(!rd(p,again)||again.at<P>(game_offsets::node::decoder)!=n.at<P>(game_offsets::node::decoder)||again.at<P>(game_offsets::node::clip)!=n.at<P>(game_offsets::node::clip)||
     again.at<U>(game_offsets::node::bank)!=n.at<U>(game_offsets::node::bank)){bad(22,j);return;}
  row(Source,j,0,{gen,b,ord,code,n.at<H>(game_offsets::node::channels),n.at<H>(game_offsets::node::rate),n.at<U>(game_offsets::node::length),n.at<U>(game_offsets::node::data_bytes),
      n.at<U>(game_offsets::node::sample),n.at<U>(game_offsets::node::total_samples),n.at<U>(game_offsets::node::total_samples_high),n.at<U>(game_offsets::node::enabled),n.at<U>(game_offsets::node::state),n.at<B>(game_offsets::node::decoder_flags),
      n.at<B>(game_offsets::node::flags),n.at<H>(game_offsets::node::control),n.at<B>(game_offsets::node::channel),U(link.paused),token(n.at<P>(game_offsets::node::decoder)),token(n.at<P>(game_offsets::node::clip)),
      n.at<U>(game_offsets::node::field_ec),n.at<U>(game_offsets::node::field_dc),n.at<U>(game_offsets::node::codec_flags),formatted?fmt.at<B>(game_offsets::clip::format_codec):NA,
      formatted?fmt.at<B>(game_offsets::clip::format_channels):NA,formatted?fmt.at<H>(game_offsets::clip::format_rate):NA,formatted?fmt.at<U>(game_offsets::clip::format_samples):NA});
  if(b<32768&&ord<32768)entry(j,0,b,ord,gen);
  decoder(j,0,n.at<P>(game_offsets::node::decoder),code);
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
   Block<game_offsets::node::snapshot_span> n;
   if(!rd(pool.base+P(j)*pool.stride,n)||n.at<P>(game_offsets::node::vptr)!=base+game_offsets::node::grouped_vtable){bad(24,j);continue;}
   U count=n.at<U>(game_offsets::node::group_count);
   if(count>64||count>n.at<U>(game_offsets::node::group_capacity)){bad(25,j);continue;}
   for(;groupIndex<count;++groupIndex){
    if(expired()){bad(23,j);return false;}
    U k=groupIndex;
    P p{};Block<game_offsets::voice_group::read_span> g;
    if(!rd(n.at<P>(game_offsets::node::groups)+8*k,p)||!p||!rd(p,g)){bad(26,j);continue;}
    U voices=g.at<U>(game_offsets::voice_group::count);
    row(Group,j,k,{token(p),voices,g.at<B>(game_offsets::voice_group::flags),n.at<U>(game_offsets::node::mix_tick),g.at<U>(game_offsets::voice_group::field_c0)});
    if(voices>32){bad(27,j);continue;}
    P table[32]{},addr=g.at<P>(game_offsets::voice_group::table);
    if(voices&&!bytes(addr,table,8*voices)){bad(28,j);continue;}
    for(U l=0;l<voices;l++)layers.push_back({j,k,l,p,table[l],addr+8*l,n.at<U>(game_offsets::node::mix_tick)});
   }
  }
  building=false;return true;
 }
 void layer(U idx){
  auto a=layers[idx];P p=a.voice,check{};Block<game_offsets::voice::read_span> v;
  if(!p||!rd(p,v)||!rd(a.ref,check)||check!=p){bad(29,idx);return;}
  P clip=v.at<P>(game_offsets::voice::clip);
  U id=token(p,a.group),gen=generation(Layer,id,0,p,a.group,clip);
  U count=v.at<B>(game_offsets::voice::slot_count),current=v.at<B>(game_offsets::voice::current_slot),init=v.at<B>(game_offsets::voice::initialized);
  U bank=NA,ord=NA,z=0,rate=0,len=0,code=NA,ch=NA;
  Block<0x60> c;Block<32> fmt;
  if(init&&clip&&rd(clip,c)){
   bank=c.at<H>(game_offsets::clip::bank);ord=c.at<H>(game_offsets::clip::ordinal);z=c.at<U>(game_offsets::clip::data_bytes);
   if(c.at<P>(game_offsets::clip::format)&&rd(c.at<P>(game_offsets::clip::format),fmt)){
    rate=fmt.at<H>(game_offsets::clip::format_rate);len=fmt.at<U>(game_offsets::clip::format_samples);code=fmt.at<B>(game_offsets::clip::format_codec);ch=fmt.at<B>(game_offsets::clip::format_channels);
   }
  }
  row(Layer,id,0,{gen,a.node,a.g,a.v,token(clip),bank,ord,code,ch,rate,len,z,count,current,
    v.at<B>(game_offsets::voice::field_c4),init,v.at<B>(game_offsets::voice::initial),v.at<B>(game_offsets::voice::paused),v.at<B>(game_offsets::voice::enabled),v.at<B>(game_offsets::voice::decoder_ready),v.at<U>(game_offsets::voice::gain),
    v.at<U>(game_offsets::voice::field_ac),v.at<U>(game_offsets::voice::field_b0),v.at<U>(game_offsets::voice::field_f4),a.tick,token(a.group)});
  if(!init)return;
  if(!clip||code==NA)bad(34,id);
  ++nVoices;
  if(bank<32768&&ord<32768)entry(id,1,H(bank),H(ord),gen);
  if(count>3){bad(30,id);return;}
  U before=page->count;
  for(U s=0;s<count;s++){
   U o=s*game_offsets::voice::slot_stride;P d=v.at<P>(o);
   row(Slot,id,s,{gen,generation(Slot,id,s,d,clip,v.at<U>(o+game_offsets::voice::slot_origin)),token(d),
     v.at<U>(o+game_offsets::voice::slot_origin),v.at<U>(o+game_offsets::voice::slot_sample),v.at<U>(o+game_offsets::voice::slot_field_20),v.at<H>(o+game_offsets::voice::slot_field_24),v.at<H>(o+game_offsets::voice::slot_rate),v.at<B>(o+game_offsets::voice::slot_field_28),U(current==s)});
   if(d)decoder(id,s+1,d,code);
  }
  Block<game_offsets::voice::read_span> end;
  if(!rd(p,end)||end.at<P>(game_offsets::voice::clip)!=clip||end.at<H>(game_offsets::voice::slot_count)!=v.at<H>(game_offsets::voice::slot_count)||
     (current<count&&end.at<P>(current*game_offsets::voice::slot_stride)!=v.at<P>(current*game_offsets::voice::slot_stride))){
    page->count=before;bad(31,id);
  }
 }

 void input(U i){
  P addr=inputs+P(i)*game_offsets::input::stride;
  Block<game_offsets::input::stride> v;
  if(!rd(addr,v)){bad(40,i);return;}
  P table=v.at<P>(game_offsets::input::routes);
  U n=v.at<U>(game_offsets::input::route_count),node=v.at<H>(game_offsets::input::node_index),buffer=v.at<U>(game_offsets::input::buffer),ch=v.at<H>(game_offsets::input::lane);
  U gen=generation(Input,i,0,node,buffer,ch);
  auto read=reader();
  auto l=measure(addr,gen,ms,v.at<P>(game_offsets::input::ring),v.at<U>(game_offsets::input::cursor),meters[i],read,true);
  U before=page->count;
  row(Input,i,0,{gen,node,buffer,ch,v.at<U>(game_offsets::input::state),v.at<B>(game_offsets::input::flags),n,v.at<U>(game_offsets::input::cursor),bits(l.peak),bits(l.rms),mixTick,
    masks.at<U>(game_offsets::input::filter_mask_first),masks.at<U>(game_offsets::input::filter_mask_second),masks.at<U>(game_offsets::input::filter_mask_third)});
  if(l.rms>=0)row(Extra,i,0x800,{game_offsets::input::cursor,gen,mixTick,v.at<U>(game_offsets::input::cursor),bits(l.first),bits(l.second)});
  for(U j=0;j<7;j++){
   U o=j*game_offsets::input::filter_stride;
   if(!v.at<B>(o+game_offsets::input::filter_enabled))continue;
   auto& r=row(Filter,i,j,{gen,v.at<B>(o+game_offsets::input::filter_type),v.at<B>(o+game_offsets::input::filter_enabled),v.at<B>(o+game_offsets::input::filter_alternate+game_offsets::input::filter_type)});
   for(U k=0;k<5;k++)r.x[r.n++]=v.at<U>(o+game_offsets::input::filter_alternate+4*k);
  }
  if(n>256||n>v.at<U>(game_offsets::input::route_capacity)||(n&&!table)){bad(41,i);return;}
  for(U j=0;j<n;++j){
   if(expired()){bad(42,i);break;}
   Block<game_offsets::input::send_stride> s;
   if(!rd(table+game_offsets::input::send_stride*j,s)){bad(43,i);continue;}
   U id=s.at<H>(game_offsets::input::send_edge)&32767,w{};
   if(id>=4096||!rd(base+game_offsets::mixer::edges+id*game_offsets::edge::stride+game_offsets::edge::source,w)||(w&65535)!=i){bad(44,i);continue;}
   U dst=w>>16&255,channels=1+(w>>24&63);
   if(channels>16||dst>=busCount){bad(45,i);continue;}
   requested[dst]=true;
   U ramp=0,inv=w>>30&1;
   for(U c=0;c<channels;c++){
    float a=s.at<float>(4*c),b=s.at<float>(game_offsets::input::send_previous+4*c);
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
  if(!rd(addr+game_offsets::input::routes,again)||again!=table||!rd(addr+game_offsets::input::binding,tail)||std::memcmp(tail.bytes.data(),v.bytes.data()+game_offsets::input::binding,16)){
   page->count=before;bad(47,i);
  }
 }
 void bus(U i){
  P addr=outputs+P(i)*game_offsets::bus::stride;
  Block<game_offsets::bus::stride> b;
  if(!rd(addr,b)){bad(50,i);return;}
  U n=b.at<U>(game_offsets::bus::output_count),ch=b.at<U>(game_offsets::bus::channels),id=b.at<U>(game_offsets::bus::index);
  auto& r=row(Bus,i,0,{id,b.at<U>(game_offsets::bus::name_hash),ch,n,b.at<U>(game_offsets::bus::contributors),b.at<U>(game_offsets::bus::mode),
   U(b.at<int>(game_offsets::bus::status)<0),b.at<B>(game_offsets::bus::flag_806),b.at<B>(game_offsets::bus::flag_80c),mixTick});
  if(id!=i||ch>16||n>16){bad(51,i);return;}
  for(U o:{game_offsets::bus::rms_unsigned,game_offsets::bus::peak_unsigned})for(U c=0;c<ch;c++)r.x[r.n++]=b.at<U>(o+4*c);
  U present=0,valid=0;
  for(U c=0;c<ch;++c){
   if(b.at<P>(game_offsets::bus::channel_pointers+8*c))present|=1u<<c;
   if(b.at<H>(game_offsets::bus::channel_indices+2*c)!=0xffff)valid|=1u<<c;
  }
  row(Extra,i,0x300,{game_offsets::bus::source_selector,b.at<B>(game_offsets::bus::source_selector),b.at<B>(game_offsets::bus::flag_80a),b.at<U>(game_offsets::bus::status),mixTick,b.at<B>(game_offsets::bus::flag_808),b.at<B>(game_offsets::bus::flag_809),present,valid});
  // The 36 processor slots belong to the shared bus. Record presence
  // only. A populated slot is not proof of an enabled effect.
  P processors=0;
  for(U j=0;j<36;++j)if(b.at<P>(game_offsets::bus::processors+8*j))processors|=P(1)<<j;
  row(Extra,i,0x801,{game_offsets::bus::processors,mixTick,U(processors),U(processors>>32),U(b.at<P>(game_offsets::bus::field_7b0)!=0),
      b.at<B>(game_offsets::bus::flag_807),b.at<B>(game_offsets::bus::flag_804),b.at<B>(game_offsets::bus::flag_805),b.at<U>(game_offsets::bus::field_7fc)});
  for(U j=0;j<n;j++){
   U edge=b.at<H>(game_offsets::bus::output_edges+2*j);Block<32> a,check;
   P link=base+game_offsets::mixer::edges+game_offsets::edge::stride*edge;
   if(edge>=4096||!rd(link,a)||a.at<H>(game_offsets::edge::source)!=i){bad(52,i);continue;}
   U dst=a.at<B>(game_offsets::edge::destination),flags=a.at<B>(game_offsets::edge::flags),idx=a.at<H>(game_offsets::edge::gain_index);
   Block<64> gains,again;
   P p=base+game_offsets::mixer::edge_gains+game_offsets::edge::gain_stride*idx;
   bool simple=!(flags&0x38)&&idx<1024&&rd(p,gains)&&rd(p,again)&&gains==again;
   H edgeNow{};
   if(!rd(link,check)||a!=check||!rd(addr+game_offsets::bus::output_edges+2*j,edgeNow)||edgeNow!=edge){bad(53,i);continue;}
   row(Extra,i,0x900+j,{game_offsets::bus::output_edges+2*j,mixTick,edge,dst,a.at<U>(game_offsets::edge::field_0),a.at<U>(game_offsets::edge::field_4),a.at<U>(game_offsets::edge::field_8),a.at<U>(game_offsets::edge::field_c)});
   auto& e=row(Edge,i,j,{edge,dst,flags,idx,a.at<H>(game_offsets::edge::field_22),U(simple),U(dst<busCount)});
   if(simple)for(U k=0;k<16;k++)e.x[e.n++]=gains.at<U>(4*k);
  }
 }
 P tableCat{},resolved{},stations{};U countCat{};
 void category(U i){
  Block<game_offsets::mixer::category_ref_stride> ref;Block<0x140> a;Block<game_offsets::mixer::resolved_category_stride> b;
  if(!rd(tableCat+i*game_offsets::mixer::category_ref_stride,ref)||!ref.at<P>(game_offsets::mixer::category_ref_pointer)||!rd(ref.at<P>(game_offsets::mixer::category_ref_pointer),a)){bad(60,i);return;}
  U own=a.at<H>(game_offsets::mixer::category_index);P again{};
  bool valid=resolved&&own<countCat&&rd(resolved+game_offsets::mixer::resolved_category_stride*own,b);
  if(!rd(tableCat+i*game_offsets::mixer::category_ref_stride,again)||again!=ref.at<P>(game_offsets::mixer::category_ref_pointer)){bad(61,i);return;}
  auto& r=row(Category,i,0,{ref.at<U>(game_offsets::mixer::category_ref_flags),own,a.at<H>(game_offsets::mixer::category_parent),a.at<U>(game_offsets::mixer::category_first_field),a.at<U>(game_offsets::mixer::category_gain),a.at<B>(game_offsets::mixer::category_flags),
    valid?b.at<U>(game_offsets::mixer::resolved_category_first_field):NA,a.at<U>(game_offsets::mixer::category_field_b8),a.at<U>(game_offsets::mixer::category_field_bc),valid?b.at<U>(game_offsets::mixer::resolved_category_field_48):NA,valid?b.at<U>(game_offsets::mixer::resolved_category_field_4c):NA});
  // Offsets in the numeric category parameter bank, never follow untyped words.
  if(level<3||cur[Cats].round%4==1)for(U o=game_offsets::mixer::category_first_parameter;o<=game_offsets::mixer::category_last_parameter;o+=4)r.x[r.n++]=a.at<U>(o);
 }
 void control(U i){
  Block<4> state;
  if(!rd(mixer+game_offsets::mixer::control_region+game_offsets::mixer::controls+game_offsets::mixer::control_stride*i+game_offsets::mixer::control_state,state)){bad(55,i);return;}
  row(Control,i,0,{state.at<B>(game_offsets::mixer::control_active),state.at<B>(game_offsets::mixer::control_field_1),state.at<B>(game_offsets::mixer::control_paused),state.at<B>(game_offsets::mixer::control_field_3)});
 }
 void station(U i){
  P st{},again{};Block<0x660> r;
  if(!rd(stations+game_offsets::radio::station_table+i*8,st)||!st||!rd(st,r)||!rd(stations+game_offsets::radio::station_table+i*8,again)||again!=st){bad(63,i);return;}
  U name{};P asset=r.at<P>(game_offsets::radio::station_asset);
  if(!asset||!rd(asset+game_offsets::radio::asset_id,name))name=NA;
  row(Station,i,0,{token(st),name,r.at<H>(game_offsets::radio::station_control),r.at<U>(game_offsets::radio::station_634),r.at<U>(game_offsets::radio::station_gain),r.at<U>(game_offsets::radio::station_63c),r.at<B>(game_offsets::radio::station_64e),r.at<B>(game_offsets::radio::station_658)});
 }
 struct Line {U handle,which,category;Lines text;};
 std::unordered_set<U> currentLines;
 void subtitles(){
  P m{},again{};Block<game_offsets::subtitle::header_span> h,end;
  if(!rd(base+game_offsets::subtitle::manager,m)||!m||!rd(m,h)||h.at<U>(game_offsets::subtitle::display_count)>5||h.at<U>(game_offsets::subtitle::pending_count)>20){bad(64);return;}
  auto read=reader();std::vector<Line> lines;
  for(U i=0;i<h.at<U>(game_offsets::subtitle::display_count);i++){
   U off=game_offsets::subtitle::display_arrays+game_offsets::subtitle::display_stride*i,n=h.at<U>(off+game_offsets::subtitle::display_length);
   if(n>256||n>h.at<U>(off)){bad(65,i);return;}
   for(U j=0;j<n;j++){
    U id{};
    if(expired()||!rd(h.at<P>(off+game_offsets::subtitle::display_ids)+4*j,id)){bad(66,i);return;}
    Line l{id,1,i,{}};activeLine(h,id,read,l.text);lines.push_back(std::move(l));
   }
  }
  for(U j=0;j<h.at<U>(game_offsets::subtitle::pending_count);j++){
   U id{};if(!rd(m+game_offsets::subtitle::pending_rows+j*game_offsets::subtitle::row_stride,id)){bad(67,j);return;}
   Line l{id,0,j,{}};lineAt(m+(game_offsets::subtitle::pending_text)+j*game_offsets::subtitle::row_stride,read,l.text);lines.push_back(std::move(l));
  }
  if(!rd(base+game_offsets::subtitle::manager,again)||m!=again||!rd(m,end)||end.at<U>(game_offsets::subtitle::pending_count)!=h.at<U>(game_offsets::subtitle::pending_count)||
      std::memcmp(h.bytes.data()+game_offsets::subtitle::display_count,end.bytes.data()+game_offsets::subtitle::display_count,game_offsets::subtitle::display_check_span)){bad(68);return;}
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
   if(!rd(base+game_offsets::audio::node_pool,p)||!p.base||!p.count||p.count>2048||p.stride<512||p.stride>65536||
    !rd(base+game_offsets::audio::active_nodes,active)||!rd(base+game_offsets::audio::active_nodes+game_offsets::audio::node_kinds_delta,kinds)){bad(1);break;}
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
   if(!rd(base+game_offsets::mixer::global,mixer)||!mixer||!rd(mixer+game_offsets::mixer::bus_count,busCount)||!busCount||busCount>4096||
    !rd(mixer+game_offsets::mixer::outputs,outputs)||!outputs||!rd(mixer+game_offsets::mixer::inputs,inputs)||!inputs||
    !rd(mixer+game_offsets::mixer::input_count,inCount)||!rd(mixer+game_offsets::mixer::tick,mixTick)){bad(54);break;}
   if(mod==Inputs){
    if(!rd(base+game_offsets::mixer::filter_masks,masks)){masks={};bad(56);}
    requested.fill(false);requested[0]=true;
    row(MixerState,0,0,{inCount,busCount,mixTick});
    sweep(U(inCount)+205,level>=5?50:25,[&](U i){if(i<inCount)input(i);else control(i-inCount);});
    routeBuses();
    outputBranch();
   }else sweep(busCount,level>=4?150:50,[&](U i){bus(i);});
   break;
  case Cats:
   if(!rd(base+game_offsets::mixer::category_count,countCat)||!countCat||countCat>8192||
      !rd(base+game_offsets::mixer::category_table,tableCat)||!tableCat||!rd(base+game_offsets::mixer::resolved_categories,resolved)){bad(62);break;}
   categories=countCat;
   sweep(countCat,level>=4?100:50,[&](U i){category(i);});
   break;
  case Radio:{
   U n{};P vt{},st{},veh{};B driving{},on{};
   if(!rd(base+game_offsets::radio::manager,stations)||!stations||!rd(stations,vt)||vt!=base+game_offsets::radio::manager_vtable||
      !rd(stations+game_offsets::radio::station_count,n)||n>256){bad(69);break;}
   if(!rd(stations+game_offsets::radio::manager_f60,st)||!rd(stations+game_offsets::radio::manager_f90,veh)||!rd(stations+game_offsets::radio::manager_fff,driving)||!rd(stations+game_offsets::radio::manager_1000,on))bad(76);
   row(RadioState,0,0,{n,token(st),token(veh),driving,on});
   sweep(n,level>=4?200:50,[&](U i){station(i);});
   break;}
  case Subs:subtitles();break;
  case Banks:
   if(!banks){bad(11);break;}
   if(!cur[Banks].next){
    if(!rd(base+game_offsets::audio::bank_count,bankCount)||bankCount>32768||!bankCount){bankCount=0;bad(17);}
   }
   sweep(bankCount?bankCount:U(bankOrder.size()),level?1500:500,[&](U i){bank(i);});break;
  }
 }
};
}
