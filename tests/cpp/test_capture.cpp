#include "survey.hpp"
#include "capture_adapter.hpp"
#include "cue.hpp"
#include "calibration.hpp"
#include <cassert>
#include <iostream>
using namespace lc;
using capture_test::CaptureRuntime;
using capture_test::ScopedHost;
using capture_test::sv;
static void wait(Session& s){
 for(int i=0;i<5000&&!s.finished;i++)Sleep(1);
 assert(s.finished);
}
static void run(fs::path path,U mode){
 Session s;if(mode==1)s.limit=80;if(mode==2)s.reserve=~0ull;
 s.start(path);if(mode==2){wait(s);assert(s.error==2);return;}
 while(!s.opened&&!s.finished)Sleep(2);
 assert(s.opened);
 for(U j=0;j<125&&!s.error;j++){
  auto f=s.queue.begin();
  if(!f){Sleep(1);--j;continue;}
  f->init(j*25);f->gap=j?25:0;f->done=(1<<DomainCount)-1;
  f->put(Core,Game,0,0,{j*25,0,0,1,2,3,1,0x48548c26,0x3de641db,bits(10+j*.025f),bits(527.759f),1,1});
  f->put(Peds,Extra,0,0xa00,{0x188,51,1,3,10,11,bits(5.f),NA});
  f->put(Nodes,Node,0,0,{10,0,0x65f4e20,19,20,0xffff,0xffff});
  f->put(Nodes,Source,0,0,{10,3,1,11,2,48000,10000000,800000,j*1200,j*1200,0,1,8,2,0,12,255,0,130,112});
  f->put(Nodes,Entry,0,0,{3,1,220,37,0x1b823fb8,0,2,64});
  f->put(Radio,Station,1,0,{21,0x48548c26,12});
  f->put(Inputs,Input,0,0,{44,0,19,0,1,0,1,256,bits(.75f),bits(.3f),j});
  f->put(Inputs,SendState,0,0,{44,0,1,1,0,0,0,bits(.5f),bits(.5f)});
  f->put(Buses,Bus,1,0,{1,0x31f94f31,1,1,1,1,0,1,1,j});
  f->put(Buses,Bus,2,0,{2,0x6e24e5b7,1,1,1,1,0,1,1,j});
  f->put(Buses,Edge,1,0,{1,2,0,0,0,0,1});
  f->put(Buses,Edge,2,0,{2,1,0,0,0,0,1});
  if(j<90)f->put(Cats,Category,1,0,{0x6e24e5b7,1,65535,bits(-9),0,0,bits(-9)});
  if(j==44)f->mark(2);
  for(U k=1;k<300;k++)f->put(Nodes,Node,k,0,{k+10,42,k,1,1,1,1});
  s.queue.commit();
 }
 s.stop=true;wait(s);
 if(mode==1){assert(s.error==4);return;}
 assert(!s.error&&s.written);std::cout<<s.dir.string()<<"\n";
}
template<size_t N>struct Obj:Block<N>{
 template<class T> void set(U off,T x){assert(off+sizeof x<=N);std::memcpy(this->bytes.data()+off,&x,sizeof x);}
 P ptr(){return P(this->bytes.data());}
};
void exercise(){
 CaptureRuntime rt;assert(!rt.toggle(true,false)&&!rt.toggle(true,true));
 for(int i=0;i<4;i++)assert(!rt.toggle(false,true)&&rt.toggle(true,true)&&!rt.toggle(true,true));
 vise_target_image_info_v1 t{sizeof t};assert(!rt.supported(t));
 t.base_address=0x140000000;t.image_size=184995840;t.coff_timestamp=0x6af783d4;t.build=sv("1.0.2.1");
 assert(rt.supported(t));
 t.image_size=190074880;assert(rt.supported(t));
 t.image_size=184995839;assert(!rt.supported(t));
 t.image_size=1ull<<30;assert(rt.supported(t));
 ++t.image_size;assert(!rt.supported(t));
 t.image_size=190074880;
 t.coff_timestamp=0x6af783d5;assert(!rt.supported(t));
 t.coff_timestamp=0x6af783d4;
 t.build=sv("1.0.2.2");assert(!rt.supported(t));
 t.build=sv("1.0.2.1");t.base_address=0;assert(!rt.supported(t));
 Probe p;std::unique_ptr<FrameData> f(new FrameData);
 f->init(25);p.page=f.get();p.domain=Nodes;p.deadline=us()+500000;
 constexpr P base=0x140000000;p.base=base;
 Obj<0x200> node;Obj<0x868> bank;Obj<0x60> res;Obj<64> dir;Obj<0x140> dec;
 Ring rings[2]={{200,400,200,0},{200,400,200,0}};
 auto read=[&](U t,U s=0)->Row&{
  for(U i=0;i<f->count;i++)if(U(f->rows[i].key>>56)==t&&(f->rows[i].key&0xffffff)==s)return f->rows[i];
  throw std::runtime_error("missing row");
 };
 {
  Obj<0xb80> manager;Obj<0x228> talk;P mgr=manager.ptr();
  capture_test::ConversationProbe c(*f,P(&mgr)-0xab739c0);
  manager.set(0xb78,1u);manager.set(0xa58,talk.ptr());
  talk.set(0x188,51u);talk.set(0x19c,3u);talk.set(0x30,H(2));talk.set(0x1e4,1u);
  vise_host_api_v1 api{};
  api.invoke_native=[](void*,P hash,vise_native_ctx_v1* ctx)->vise_status_t{
    ctx->return_count=2;
    if(hash==0x76f3d6a5b7fca811ull){assert(ctx->args[0]==51);ctx->returns[0]=1;}
    else if(hash==0xd1f0e9882bd42914ull)ctx->returns[0]=1;
    else if(hash==0x6c660bb25792a0f9ull){
     ctx->returns[0]=bits(float(ctx->args[0]))|(P(bits(1.f))<<32);
    }else{
     assert(ctx->args[0]==51&&ctx->args[1]==1);
     ctx->returns[0]=hash==0x169b4bafdab4fdbeull?6:8;
    }
    return VISE_OK;
  };
  {ScopedHost host(api);c.read();}
  auto& pairRow=read(Extra,0xa00);
  assert(pairRow.x[1]==51&&pairRow.x[2]==1&&pairRow.x[4]!=pairRow.x[5]);
  assert(pairRow.x[6]==bits(5.f)&&pairRow.x[7]==bits(7.f));
  f->init(25);talk.set(0x1e4,2u);c.read();assert(f->count==1);
  f->init(25);
 }
 node.set(0,base+0x65f4e20);node.set(0x60,dec.ptr());node.set(0x6a,H(1));node.set(0x78,H(2));node.set(0x114,U(11<<17));
 dec.set(0,base+0x65f4730);dec.set(8,11);dec.set(0x10c,7936);dec.set(0x134,2);dec.set(0x138,P(rings));
 bank.set(8,res.ptr());res.set(0x30,dir.ptr());res.set(0x40,dir.ptr()+32);
 dir.set(0,0x54414441);dir.set(6,B(37));dir.set(8,2);dir.set(12,64);dir.set(36,0x1b823fb8);
 p.banks=bank.ptr();p.pool={node.ptr(),1,512};p.active.bytes[0]=1;
 p.bankCount=1;p.bank(0);assert(read(DirectoryPage).x[5]==0x1b823fb8);
 p.node(0);assert(read(Entry).x[4]==0x1b823fb8&&read(RingState,1).x[3]==200&&read(Source).x[4]==2);
 f->init(42);
 Obj<0x2f0> ret{};ret.set(0,base+0x65f4d30);ret.set(0x248,4u);ret.set(0x36,B(3));ret.set(8,H(15));
 ret.set(0x240,1u);ret.set(0x40,1u);ret.set(0x48,H(0x3c00));ret.set(0x4a,H(118));
 p.pool={ret.ptr(),1,0x2f0};p.kinds.bytes[0]=3;p.node(0);
 assert(read(Extra,0x100).x[3]==15&&read(Extra,0x200).x[2]==118&&read(Extra,0x200).x[5]==0x3c00);
 assert(read(Extra,0x100).x[5]==4);
 f->init(43);ret.set(0,base+0x1234);p.node(0);assert(read(Fault).x[1]==34);
 ret.set(0,base+0x65f4d30);
 f->init(43);p.domain=Inputs;p.selectors(ret.ptr(),2,71,true,14);assert(read(Fault).x[1]==48);
 f->init(43);p.selectors(ret.ptr(),2,71,true,15);assert(read(Extra,0x500).x[1]==71&&read(Extra,0x600).x[2]==118);
 auto engine=std::make_unique<Obj<0x3ce00>>();Obj<0xb0> vt{};
 vt.set(0xa8,base+0x279eb0);engine->set(0,vt.ptr());engine->set(8,ret.ptr());
 engine->set(0x1548,23u);engine->set(0x3cdfb,B(1));p.mixer=engine->ptr();p.mixTick=22;p.outputBranch();
 auto& outRow=read(Extra,0x400);assert(outRow.x[1]==22&&outRow.x[2]==23&&outRow.x[3]==0x279eb0&&outRow.x[5]==1&&outRow.x[6]==1);
 p.domain=Nodes;
 f->init(43);ret.set(0x240,33u);p.node(0);assert(read(Fault).x[1]==34);
 f->init(44);p.domain=Buses;
 Obj<0x820> bus{};p.outputs=bus.ptr();bus.set(0x508+35*8,vt.ptr());bus.set(0x7d0,2u);bus.set(0x670,vt.ptr());bus.set(0x628,H(0xffff));bus.set(0x802,B(1));bus.set(0x80a,B(0));
 p.bus(0);assert(read(Bus).x[6]==0&&read(Extra,0x300).x[1]==1&&read(Extra,0x300).x[7]==1&&read(Extra,0x300).x[8]==2);
 assert(read(Extra,0x801).x[3]==8&&read(Extra,0x801).x[2]==0);
 p.domain=Inputs;p.busCount=1;p.requested[0]=true;bus.set(0x7e4,3u);p.routeBuses();
 assert(read(Extra,0x700).x[4]==3&&read(Extra,0x700).x[5]==1&&read(Extra,0x700).x[3]==2);
 p.domain=Buses;
 f->init(45);bus.set(0x7e4,-1);p.bus(0);assert(read(Bus).x[6]==1);
 f->init(46);Obj<32> link{};
 p.base=link.ptr()-0x9ac81c0;bus.set(0x7cc,1u);bus.set(0x4e8,H(0));
 link.set(0,7u);link.set(8,9u);link.set(20,H(0xffff));link.set(22,H(13));link.set(26,B(1));
 p.bus(0);assert(read(Extra,0x900).x[4]==7&&read(Extra,0x900).x[6]==9);
 assert(read(Edge).x[1]==1&&read(Edge).x[3]==65535&&read(Edge).x[4]==13);
 p.base=base;
 Obj<0x600> in{};std::array<short,4608> samples{};samples[255]=8192;
 p.inputs=in.ptr();p.domain=Inputs;in.set(0x5e0,P(samples.data()));in.set(0x5f8,H(0xffff));
 p.ms=100;p.input(0);p.ms=122;f->init(122);in.set(0x5e8,256u);p.input(0);
 assert(read(Extra,0x800).x[4]==0x3f800000&&read(Extra,0x800).x[5]==0x3f800000);
 f->init(50);Obj<0x118> v;Obj<0x60> c;Obj<32> fmt;P addr=v.ptr();
 p.domain=Layers;p.layers.push_back({0,0,0,11,v.ptr(),P(&addr),999});
 c.set(0x30,fmt.ptr());fmt.set(28,B(5));fmt.set(8,H(32000));v.set(0xd0,c.ptr());v.set(0xc8,B(1));
 v.set(0xc2,B(2));v.set(0x26,H(531));v.set(0x113,B(1));v.set(0,dec.ptr());v.set(0x30,dec.ptr());
 dec.set(0,base+0x65f4fc0);dec.set(8,5);dec.set(0x1c,7936);dec.set(0x44,1);dec.set(0x48,P(rings));
 p.layer(0);U parent=read(Layer).x[0];assert(read(Slot).x[7]==531&&read(Decoder,1).x[3]==2);
 f->init(75);v.set(0xc3,B(1));v.set(0x48,114);p.layer(0);
 assert(read(Layer).x[0]==parent&&read(Slot,1).x[9]==1);
 for(U code=0;code<4;code++){
  f->init(99);dec.set(0,base+0x65f4f30);dec.set(8,code);p.decoder(0,0,dec.ptr(),code);
  assert(read(Decoder).x[3]==3&&read(RingState).x[3]==200);
 }
 f->init(100);p.domain=Nodes;U count=0;
 p.sweep(800,16,[&](U j){assert(j==count++);if(j==100)p.deadline=0;});
 assert(count==101);p.deadline=us()+500000;
 p.sweep(800,16,[&](U j){assert(j==count++);});assert(count==800);
 Queue q;for(U j=0;j<Queue::pages;j++){assert(q.begin());q.commit();}assert(!q.begin());
 std::cout<<"PASS stereo, 0x25, decoder rotation, parent generation, scan resume and backpressure\n";
}
static void simulatedHost(fs::path root){
 struct Sim{bool supported{};std::string status;U calls{};} simulation;
 vise_host_api_v1 api{};api.ctx=&simulation;
 api.target_image=[](void* p,vise_target_image_info_v1* t)->vise_status_t{
  t->base_address=0x400000000000ull;t->image_size=184995840;t->coff_timestamp=0x6af783d4;
  t->build=sv(((Sim*)p)->supported?"1.0.2.1":"1.0.2.2");return VISE_OK;};
 api.emit_event=[](void* p,vise_str_view_t,vise_str_view_t value,U)->vise_status_t{
  ((Sim*)p)->status.assign(value.data,value.len);return VISE_OK;};
 api.invoke_native=[](void* p,P,vise_native_ctx_v1* c)->vise_status_t{
  ++((Sim*)p)->calls;c->return_count=2;return VISE_OK;};
 ScopedHost host(api);CaptureRuntime r;P t=10000;
 r.configure(root);assert(!r.testMode());
 r.audio(true,true,true);r.process(t,true);r.begin(t);
 assert(!r.recording()&&!r.session()&&!r.probing()&&!r.panel()&&!simulation.calls&&simulation.status.empty());
 auto config=root/"plugins/LeonidaCue/LeonidaCue.ini";
 fs::create_directories(config.parent_path());
 for(auto value:{"true","11","0","1"}){
  std::ofstream(config)<<"[LeonidaCue]\nTestMode="<<value<<"\n";
  r.configure(root);assert(r.testMode()==(std::string_view(value)=="1"));
 }
 fs::remove(config);
 r.process(t,true);assert(!r.session()&&!simulation.calls&&simulation.status.find("unsupported")!=std::string::npos);
 simulation.supported=true;
 r.controls(true,true);assert(r.panel()&&!r.session());
 r.setLimit(-34);
 r.status(t,"ready");
 assert(simulation.status.find("\"panel\":1")!=std::string::npos);
 assert(simulation.status.find("\"threshold\":-34")!=std::string::npos);
 assert(simulation.status.find("\"npcDb\":-37")!=std::string::npos);
 assert(simulation.status.find("\"musicDb\":-40")!=std::string::npos);
 assert(simulation.status.find("\"rxDb\"")==std::string::npos);
 assert(simulation.status.find("\"meter\":0")!=std::string::npos);
 assert(!r.session());
 for(int n=0;n<2;n++){
  r.process(t+=300,true);assert(r.session());
  while(!r.session()->opened&&!r.session()->finished)Sleep(2);
  r.process(t+=300,false);assert(simulation.calls&&simulation.status.find("capturing")!=std::string::npos);
  r.process(t+=300,true);wait(*r.session());r.process(t+=300,false);
  assert(!r.session()&&simulation.status.find("saved")!=std::string::npos);
 }
 std::cout<<"PASS repeated ASI sessions, unsupported build, F11 status events\n";
}
static void testRecording(const fs::path& root){
 CaptureRuntime r;r.enableTestMode();r.audio(true,true,true);assert(!r.recording()&&!r.panel());
 r.showPanel();
 r.audio(true,false,true);assert(!r.recording());r.audio(false,true,true);
 r.audio(true,true,false);assert(!r.recording());
 auto path=root/"calibration";fs::create_directory(path);
 calibration::Recorder rec;rec.queue.reset(new calibration::Recorder::Row[rec.capacity]);
 calibration::Files out;out.open(path);
 U samples[480]{};samples[0]=0x00800080;
 calibration::Files muted;fs::create_directory(path/"silent");muted.open(path/"silent");
 U dither=0xffff0001;
 muted.packet((BYTE*)&dither,1,0,0,999999);
 assert(!muted.signal);
 auto begin=calibration::qpc();
 out.packet((BYTE*)samples,480,0,0,begin);
 out.packet(nullptr,480,AUDCLNT_BUFFERFLAGS_SILENT,480,begin+100000);
 cue::Choice c;c.kind=3;c.text="♪ 测试 ♪";c.token=42;c.id="abcdef";
 rec.push("candidate",c,0,0);rec.push("gate_pass",c,40,bits(.01f),us()/1000);
 rec.push("visible",c,12,0);rec.drain(out);
 assert(out.valid==960&&out.signal&&out.frames==960);
 out.checkpoint();assert(fs::file_size(path/"game.wav")==44+4*960);
 for(U i=0;i<=rec.capacity;i++)rec.push("screen",c,12,0);
 assert(rec.dropped==1);
 std::cout<<"PASS opt-in controls, WAV, timestamps, event queue and overflow\n";
}
static void testHotkey(const fs::path& root){
 auto file=root/"LeonidaCue.ini";
 assert(PanelHotkey::load(file).key==VK_OEM_PLUS);
 std::ofstream(file)<<"[LeonidaCue]\nTestMode=1\n";
 assert(PanelHotkey::load(file).key==VK_OEM_PLUS&&!PanelHotkey::load(file).invalid);
 std::ofstream(file)<<"\xef\xbb\xbf[Other]\nPanelHotkey=F9\n[LeonidaCue]\nPanelHotkey= ctrl + f11 \n";
 CaptureRuntime r;r.loadHotkey(file);
 assert(r.hotkey().mods==1&&r.hotkey().key==VK_F11&&r.hotkey().label==L"Ctrl+F11");
 r.controls(true,true);r.controls(true,true,1);assert(!r.panel());
 r.controls(true,false);r.controls(false,true,1);r.controls(true,true,1);assert(!r.panel());
 r.controls(true,false);r.controls(true,true,1);assert(r.panel());
 r.controls(true,true,0);r.controls(true,true,1);assert(r.panel());
 r.controls(true,false);r.controls(true,true,5);assert(r.panel());
 r.controls(true,false);r.controls(true,true,1);assert(!r.panel());
 static vise_key_fn onKey;
 static void* listener;
 vise_host_api_v1 input{};
 input.register_key=[](void*,vise_key_fn fn,void* user,vise_handle_t* token){
  onKey=fn;listener=user;*token={17,1};return VISE_OK;
 };
 input.unregister_key=[](void*,vise_handle_t token){
  assert(token.id==17);onKey=nullptr;listener=nullptr;return VISE_OK;
 };
 r.controls(true,false);
 r.listen(&input);assert(onKey);
 auto press=[&](unsigned mods=VISE_KEY_MOD_CTRL){
  onKey(listener,VK_F11,1,mods);onKey(listener,VK_F11,0,mods);
 };
 press();assert(!r.panel()); // The window thread only records the key.
 r.controls(true,false);assert(r.panel()); // Both edges between ticks.
 press(VISE_KEY_MOD_CTRL|VISE_KEY_MOD_REPEAT);
 r.controls(true,false);assert(r.panel());
 press(0);r.controls(true,false);assert(r.panel());
 press(VISE_KEY_MOD_ALT);r.controls(true,false);assert(r.panel());
 press();r.controls(false,false);r.controls(true,false);assert(r.panel());
 press();
 r.ageKeys(1000);
 r.controls(true,false);assert(r.panel());
 onKey(listener,VK_F10,1,VISE_KEY_MOD_CTRL);
 r.controls(true,false);assert(r.panel());
 onKey(listener,VK_F11,1,VISE_KEY_MOD_CTRL);
 r.controls(true,true,1);assert(!r.panel());
 r.controls(true,true,1);onKey(listener,VK_F11,0,0);
 r.controls(true,false);assert(!r.panel());
 r.controls(true,true,1);assert(r.panel());
 press();r.controls(true,false);assert(r.panel()); // Polled first.
 // Release, press and release before the next script tick.
 onKey(listener,VK_F11,1,VISE_KEY_MOD_CTRL);r.controls(true,true,1);assert(!r.panel());
 onKey(listener,VK_F11,0,0);press();r.controls(true,false);assert(r.panel());
 press();press();r.controls(true,false);assert(r.panel());
 press();press(0);r.controls(true,false);assert(!r.panel());
 press();r.controls(true,false);assert(r.panel());
 onKey(listener,VK_F11,1,VISE_KEY_MOD_CTRL);r.controls(true,true,1);assert(!r.panel());
 onKey(listener,VK_F11,0,0);onKey(listener,VK_F11,1,VISE_KEY_MOD_CTRL);
 r.controls(true,true,1);assert(r.panel());
 onKey(listener,VK_F11,1,VISE_KEY_MOD_CTRL|VISE_KEY_MOD_REPEAT);
 r.controls(true,true,1);assert(r.panel());
 onKey(listener,VK_F11,0,0);r.controls(true,false);
 press();r.unlisten(&input);assert(!onKey);
 r.controls(true,false);assert(r.panel());
 r.controls(true,true,1);assert(!r.panel()); // No callback, polling still works.
 for(auto text:{L"",L"Ctrl",L"Ctrl+Ctrl+M",L"F25",L"Alt+F4",L"Esc",L"Ctrl+",L"F11+M"}){
  auto bad=PanelHotkey::parse(text);assert(bad.invalid&&bad.key==VK_OEM_PLUS&&!bad.mods);
 }
 assert(PanelHotkey::parse(L"Alt+M").key=='M');
 assert(PanelHotkey::parse(L"Shift+Alt+Ctrl+=").label==L"Ctrl+Alt+Shift+=");
 for(int k=1;k<256;++k){
  auto key=PanelHotkey::keyName(k);
  if(!key.empty())assert(PanelHotkey::parse(key).key==k);
 }
 fs::remove(file);
 std::cout<<"PASS shortcut migration, short and repeated VISE taps, polling deduplication, chords, focus, hold and invalid keys\n";
}
int main(int argc,char** argv){
 testHotkey(argv[1]);
 assert(argc==2);exercise();fs::path root=argv[1];simulatedHost(root);testRecording(root);run(root,0);run(root,0);run(root,1);run(root,2);
 std::ofstream(root/"blocked")<<"test";Session s;s.start(root/"blocked"/"file");wait(s);assert(s.error==1);
}
