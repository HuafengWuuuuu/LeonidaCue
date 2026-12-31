#include "survey.hpp"
#include "host.hpp"
#include <string_view>
#pragma comment(lib,"user32.lib")
namespace lc {
// New SDKs append optional host functions. The default SDK check requires
// the entire build-time table, but we only consume the ABI 1.5 prefix.
static_assert(VISE_ABI_MAJOR==1 && VISE_ABI_MINOR>=5);
static constexpr uint16_t requiredMinor=5;
static bool compatibleHost(const vise_host_api_v1* api){
 constexpr size_t prefix=offsetof(vise_host_api_v1,return_to_pause_entry)+sizeof(void*);
 return api&&api->size>=prefix&&api->abi_major==VISE_ABI_MAJOR&&api->abi_minor>=requiredMinor;
}
static const vise_host_api_v1* host;
static std::atomic_bool shutdownRequested;
static vise_str_view_t sv(std::string_view s){return {s.data(),s.size()};}
const vise_host_api_v1* liveHost() noexcept{return host;}
}
#include "live.hpp"
#include "panel.hpp"
#include "hotkey.hpp"
#include "bootstrap.hpp"
#include "calibration.hpp"
#include "overhead.hpp"
namespace lc {
struct Collector:Probe {
 Handle player{},car{},previousCar{};
 std::unordered_set<U> seenCars;
 struct Subject {Handle ped;U id;};
 std::vector<Subject> people;
 std::vector<Handle> vehicles;
 std::unordered_map<U,U> speaking;
 std::unordered_set<U> nearby;
 U stationId{},track{},wanted=NA,loudness=NA,lastTimer{},lastLoad{},nativeCalls{};
 U marker{};
 bool invoke(P name,std::initializer_list<P> args,U n,Handle& h){
  vise_native_ctx_v1 c{sizeof c,U(args.size())};
  std::copy(args.begin(),args.end(),c.args);++nativeCalls;
  if(host->invoke_native(host->ctx,name,&c)!=VISE_OK||c.return_count<n){
   page->put(domain,Fault,page->count,0,{domain,70,U(name),U(name>>32),n,c.return_count});++page->errors;return false;
  }
  h={c.returns[0],c.returns[1]};return true;
 }
 U one(P name,std::initializer_list<P> args={}){
  Handle h;return invoke(name,args,1,h)?U(h.a):NA;
 }
 Handle pair(P name,std::initializer_list<P> args={}){
  Handle h;invoke(name,args,2,h);return h;
 }
 bool exists(Handle p){return p.a&&one(0xd1f0e9882bd42914ull,{p.a,p.b})==1;}
 U entityId(Handle p){return token(p.a,p.b);}
 void nearbyList(bool cars){
  alignas(16) P result[8]{};Handle h;
  if(cars){
   if(!invoke(0x05def27d30079634ull,{player.a,player.b,P(result)},0,h))return;
  }else if(!invoke(0x8173b594dc070a03ull,{player.a,player.b,P(result),0xffffffff},0,h))return;
  P n{},check{};std::array<Handle,512> list;
  if(!result[0]||!rd(result[0]+16,n)||n>512||
     (n&&!bytes(result[0]+40,list.data(),16*n))||!rd(result[0]+16,check)||check!=n){bad(71);return;}
  for(U j=0;j<n;j++){
   auto ped=list[j];U id=entityId(ped);
   if(cars){if(id)vehicles.push_back(ped);continue;}
   if(id&&nearby.insert(id).second)people.push_back({ped,id});
  }
 }
 void neighbors(){
  people.clear();nearby.clear();vehicles.clear();seenCars.clear();
  if(!player.a)return;
  people.push_back({player,entityId(player)});nearby.insert(entityId(player));
  nearbyList(false);nearbyList(true);
 }
 void observeCar(Handle v){
  if(!v.a||!seenCars.insert(entityId(v)).second||!exists(v))return;
  if(one(0xa03313b33c26950bull,{v.a,v.b})!=1){bad(75,entityId(v));return;}
  auto xyz=pair(0x6c660bb25792a0f9ull,{v.a,v.b,1});
  row(Emitter,entityId(v),0,{U(v==car),U(v==previousCar),
    one(0x93d7d93c96518e53ull,{v.a,v.b}),one(0x2d6c7d8a73506b74ull,{v.a,v.b,0}),
    one(0x383462bd52ad0e50ull,{v.a,v.b}),one(0x54a9d57abe784094ull,{v.a,v.b}),
    U(xyz.a),U(xyz.a>>32),U(xyz.b)});
 }
 void person(const Subject& sub){
  auto [p,id]=sub;
  if(!exists(p)||one(0xd225b15a307e896eull,{p.a,p.b})!=1){bad(72,id);return;}
  auto query=[&](P name){return one(name,{p.a,p.b});};
  U context=query(0x56c92433b5671dd7ull),last=query(0x897996699400483dull);
  if(context!=NA){
   auto& old=speaking[id];
   if(context!=old)page->mark(SpeechChange,id,old,context);
   old=context;
  }
  auto xyz=pair(0x6c660bb25792a0f9ull,{p.a,p.b,1});
  auto veh=pair(0xe5d157829f6b52feull,{p.a,p.b,0});
  observeCar(veh);
  Handle voice{};
  invoke(0xab0564c417f0a05full,{p.a,p.b},1,voice);
  row(Person,id,0,{generation(Person,id,0,p.a,p.b),U(player==p),query(0x6def2c9a2589560cull),
    query(0x9d26a0fb82422fb7ull),query(0xcc532654bf7ae433ull),token(voice.a),context,last,
    query(0x66f840526f8d374bull),query(0x338f7b0b33655e72ull),
    U(xyz.a),U(xyz.a>>32),U(xyz.b),query(0x91d0aaf83dcf226aull),entityId(veh)});
 }
 // Diagnostic only. The native conversation handle indexes a row in
 // the script manager. Never map ambient voices from proximity alone.
 void conversationPairs(){
  P mgr{};U count{};
  if(!rd(base+0xab739c0,mgr)||!mgr||!rd(mgr+0xb78,count)||count>36){bad(81);return;}
  row(Extra,0,0xa01,{0xb78,count});
  Handle origin{};
  for(U i=0;i<count;i++){
   if(expired()){bad(82,i);break;}
   P object{},check{};U id{},line{},state{},again{};H lines{};
   P slot=mgr+0xa58+P(i)*8;
   if(!rd(slot,object)||!object||!rd(object+0x188,id)||!rd(object+0x19c,state)||
      !rd(object+0x30,lines)||!rd(object+0x1e4,line)){bad(83,i);continue;}
   if(!id||id==NA||(state&~1u)==8||line>=lines||
      one(0x76f3d6a5b7fca811ull,{id})!=line)continue;
   auto speaker=pair(0x169b4bafdab4fdbeull,{id,line});
   auto listener=pair(0x9170e0afead12e4aull,{id,line});
   if(!origin.a&&!origin.b)origin=pair(0x6c660bb25792a0f9ull,{player.a,player.b,1});
   auto distance=[&](Handle p)->U{
    if((!origin.a&&!origin.b)||!exists(p))return NA;
    auto q=pair(0x6c660bb25792a0f9ull,{p.a,p.b,1});
    if(!q.a&&!q.b)return NA;
    auto diff=[](P a,P b){return std::bit_cast<float>(U(a))-std::bit_cast<float>(U(b));};
    float d=std::hypot(diff(q.a,origin.a),diff(q.a>>32,origin.a>>32),diff(q.b,origin.b));
    return std::isfinite(d)?bits(d):NA;
   };
   U a=distance(speaker),b=distance(listener);
   if(!rd(base+0xab739c0,check)||check!=mgr||!rd(slot,check)||check!=object||
      !rd(object+0x188,again)||again!=id||!rd(object+0x1e4,again)||again!=line||
      one(0x76f3d6a5b7fca811ull,{id})!=line){bad(84,i);continue;}
   row(Extra,i,0xa00,{0x188,id,line,state,entityId(speaker),entityId(listener),a,b});
  }
 }
 void pedestrians(){
  domain=Peds;
  if(!player.a){people.clear();vehicles.clear();nearby.clear();speaking.clear();cur[Peds].next=0;
   sweep(0,100,[](U){});return;}
  if(ms>=cur[Peds].due){
   if(!cur[Peds].next){neighbors();observeCar(previousCar);observeCar(car);conversationPairs();}
   sweep(U(people.size()+vehicles.size()),level>=4?400:level>=2?250:100,[&](U j){
    if(j<people.size())person(people[j]);else observeCar(vehicles[j-people.size()]);
   });
   if(!cur[Peds].next){
    for(auto i=speaking.begin();i!=speaking.end();)if(!nearby.contains(i->first))i=speaking.erase(i);else ++i;
   }
  }else{
   for(auto& s:people){
    if(expired()){bad(73);break;}
    if(speaking[s.id]||s.ped==player)person(s);
   }
  }
 }
 void game(){
  domain=Core;nativeCalls=0;
  U timer=one(0x582c0998b0981713ull),loading=one(0x6f9a64f38e2b40a7ull);
  U clockPaused=one(0xe140157f368c1995ull);
  if(timer!=NA&&timer<lastTimer)page->mark(TimeReset,0,lastTimer,timer);
  if(timer!=NA)lastTimer=timer;
  change(1,loading,LoadChange);change(2,clockPaused,PauseChange);
  player=pair(0x6471f11ff69d8a77ull);
  if(!exists(player)||loading==1)player={};
  auto prior=car;
  car=player.a?pair(0xe5d157829f6b52feull,{player.a,player.b,0}):Handle{};
  if(!exists(car))car={};
  if(prior.a&&prior!=car)previousCar=prior;
  if(!player.a)previousCar={};
  U positive=NA;wanted=NA;
  if(player.a){
   positive=one(0xdbcdb3c91e3f52b3ull,{player.a,player.b,0});
   U w=one(0xf6740262543acd06ull,{player.a,player.b});
   if(w<=5&&positive==U(w>0))wanted=w;
  }
  stationId=one(0x0329d4db2fc4c2d5ull);
  auto stationQuery=[&](P hash){return stationId==NA?NA:one(hash,{stationId});};
  track=stationQuery(0x82c12348be8ef532ull);
  auto cam=pair(0xf467a691a6acdfdfull);
  U on=one(0x5b3f2fc4b516fabCull),started=one(0x53342055dcf38688ull,{0});
  row(Game,0,0,{timer,loading,clockPaused,entityId(player),entityId(car),wanted,positive,stationId,track,
      stationQuery(0x9f04fc8ddb7dc4caull),stationQuery(0xbd161dcea2827a85ull),on,started,
      U(cam.a),U(cam.a>>32),U(cam.b),one(0x76f3d6a5b7fca811ull,{0})});
  change(3,entityId(car),VehicleChange);change(4,wanted,Wanted);change(5,stationId,RadioChange);
  change(6,track,TrackChange);change(7,on,RadioOn);
  loudness=NA;
  if(car.a){
   auto driver=pair(0x8f49ac9944bf22ddull,{car.a,car.b,0xffffffff});
   loudness=one(0x93d7d93c96518e53ull,{car.a,car.b});
   U carOn=one(0x2d6c7d8a73506b74ull,{car.a,car.b,0});
   U st=one(0x383462bd52ad0e50ull,{car.a,car.b}),tuned=one(0x54a9d57abe784094ull,{car.a,car.b});
   row(Vehicle,entityId(car),0,{entityId(driver),U(driver==player),loudness,carOn,st,tuned});
   change(8,loudness,Loudness,entityId(car));change(9,carOn,RadioOn,entityId(car));
  }
  Block<28> sliders;
  if(rd(base+0x9f15e94,sliders)){
   row(Levels,0,0,{sliders.at<U>(4),sliders.at<U>(24),sliders.at<U>(0),sliders.at<U>(8),
      sliders.at<U>(12),sliders.at<U>(16),sliders.at<U>(20)});
   for(U i=0;i<7;i++)change(10+i,sliders.at<U>(4*i),Settings,i);
  }else bad(74);
  if(!rd(base+0xa9246e8,banks))banks=0;
  if(page->gap>250)page->mark(CallbackGap,U(page->gap));
  if(marker){page->mark(marker);page->hot=marker;marker=0;}
  page->done|=1u<<Core;++cur[Core].round;
 }
 U strain{},cool{};
 void collect(FrameData& f,P image,P start,U depth){
  base=image;page=&f;ms=f.ms;deadline=start+16000;
  game();
  // Rotate first access even on repeated budget cuts.
  for(U j=0;j<DomainCount-1;j++){
   U d=1+(j+turn)%(DomainCount-1);
   if(ms<cur[d].due&&d!=Peds)continue;
   if(expired()){page->put(d,Gap,d,0,{d,cur[d].next,cur[d].next,NA,U(ms-cur[d].last)});continue;}
   if(d==Peds)pedestrians();else audio(d);
  }
  ++turn;f.level=level;
  auto cost=us()-start;
  if(depth>=24||cost>=16000||(++strain>=4&&cost>8000)){
   if(level<5)++level;cool=strain=0;
  }else if(cost<=8000&&depth<8){
   strain=0;if(++cool>=60){if(level)--level;cool=0;}
  }else cool=0;
 }
};
struct Runtime {
 using Callbacks=ContextGate<Runtime>;
 enum CallbackRole {Tick,KeyCallback,Receipt};
 ContextRegistration<Runtime,vise_handle_t,Tick> tickRegistration;
 ContextRegistration<Runtime,vise_handle_t,KeyCallback> keyRegistration;
 ContextRegistration<Runtime,vise_handle_t,Receipt> receiptRegistration;
 std::atomic_flag ticking{};
 std::atomic_bool stopping{},deferredStop{};
 bool isStopping()const noexcept{return stopping||shutdownRequested;}
 CaptionDisplay* callbackDisplay{};
 Live live;
 // The callback owner can be retained when unregister or drain fails.
 // Close the diagnostic writer as soon as its last producer leaves.
 static constexpr unsigned TraceStopping=1u<<31;
 std::atomic<unsigned> traceUsers{};
 struct TraceUse {
  Runtime& runtime;
  bool active{},allowed=true;
  explicit TraceUse(Runtime& r):runtime(r){
   if(!r.testMode)return;
   auto users=r.traceUsers.load();
   do{
    if(users&TraceStopping){allowed=false;return;}
   }while(!r.traceUsers.compare_exchange_weak(users,users+1));
   active=true;
  }
  ~TraceUse(){
   if(active&&runtime.traceUsers.fetch_sub(1)==(TraceStopping|1))
    runtime.closeTrace();
  }
  TraceUse(const TraceUse&)=delete;
 };
 void closeTrace() noexcept{
  if(live.ui)live.ui->display.setHudProfiling(false);
  try{live.writeSamples();}catch(...){}
  try{live.trace.close();}catch(...){}
 }
 void stopTrace() noexcept{
  if(testMode&&!traceUsers.fetch_or(TraceStopping))closeTrace();
 }
 overhead_probe::Probe overheadProbe;
 std::unique_ptr<calibration::Recorder> rec;
 bool audioActive{};
 U audioFrames{};
 U audioError{},audioDrops{},audioSaved{};
 void audio(bool down,bool local,bool valid){
  if(!testMode)return;
  bool edge=down&&local&&panel;
  if(rec&&rec->ready&&!audioActive){
   audioActive=true;live.trace.event("audio_ready");
  }
  if(rec&&rec->finished){
   live.trace.tap=nullptr;audioError=rec->result;audioDrops=rec->dropped;
   audioFrames=rec->savedFrames;
   live.trace.event(audioError?"audio_error":"audio_saved",{},audioError,audioFrames);
   audioSaved=audioError?0:1;rec.reset();notify=0;
   if(audioError)panel=true;
  }else if(rec&&(!valid||edge||rec->stopping)){
   live.trace.tap=nullptr;rec->stopping=true;
   if(edge){notify=0;panel=true;live.trace.event("audio_stop");}
  }else if(!rec&&edge&&valid&&panel){
   audioError=audioSaved=audioDrops=audioFrames=0;audioActive=false;notify=0;
   live.trace.event("audio_start");
   try{
    auto next=std::make_unique<calibration::Recorder>();
    next->start(root/L"leonida-recordings");rec=std::move(next);
    live.trace.tap=rec.get();
    for(U i=0;i<4;i++){
     cue::Choice c;c.kind=i;
     rec->push("level_setting",c,live.thresholds[i].enabled,U(-live.thresholds[i].db));
    }
   }catch(...){audioError=ERROR_NOT_ENOUGH_MEMORY;live.trace.event("audio_error",{},audioError);}
  }
 }
 fs::path root;std::unique_ptr<Session> session;std::unique_ptr<Collector> probe;
 P began{},last{},lastFrame{},hide{},notify{},lostFrom{},lostTo{},wall{};
 U dropped{},errors{},lastMark{},displayError{};
 bool held{},panel{};
 std::string_view targetState="waiting";
 P nextMouseReport{},nextHudAttempt{},panelPendingSince{};
 menu::Page statusPage{};
 // Must be destroyed before live, which owns the worker's output catalog.
 CatalogSetup bootstrap;
 PanelHotkey hotkey;
 bool testMode{};
 // VISE delivers this on the script thread. The payload is a JSON string
 // "stableKey:kind:gameHandle". Zero means the UI call returned no handle.
 static void VISE_CALL receipt(void* user,vise_str_view_t,vise_str_view_t payload) noexcept try{
  auto lease=Callbacks::enter(user,Receipt);
  if(!lease||lease->isStopping())return;
  TraceUse traceUse(*lease);
  if(!traceUse.allowed)return;
  lease->receive(payload);
 }catch(...){}
 void receive(vise_str_view_t payload){
  auto& self=*this;
  auto& trace=self.live.trace;
  if(!self.testMode||(!trace.f&&!trace.tap)||!payload.data||payload.len<7||payload.len>36)return;
  std::string_view s(payload.data,payload.len);
  if(s.front()!='"'||s.back()!='"')return;
  auto p=s.data()+1,end=s.data()+s.size()-1;
  auto number=[&](auto& v){
   auto r=std::from_chars(p,end,v);p=r.ptr;
   return r.ec==std::errc{};
  };
  cue::Choice c;U id{};
  if(!number(c.token)||!c.token||p==end||*p++!=':'||
     !number(c.kind)||c.kind>3||p==end||*p++!=':'||!number(id)||p!=end)return;
  auto ms=us()/1000;
  trace.event(id?"notice_accepted":"notice_rejected",c,id,ms>=trace.start?ms-trace.start:0);
 }
 // Only record transitions on the window thread. The script thread drains
 // them in order, then applies panel changes without holding the queue lock.
 struct KeyTransition {ULONGLONG time;unsigned chord;bool down;};
 std::array<KeyTransition,64> keys{};
 std::mutex keyMutex;
 std::atomic<unsigned> keyCount{};
 static void VISE_CALL keyEvent(void* user,uint32_t key,int32_t down,uint32_t mods) noexcept try{
  auto lease=Callbacks::enter(user,KeyCallback);
  if(!lease||lease->isStopping())return;
  lease->queueKey(key,down,mods);
 }catch(...){}
 void queueKey(uint32_t key,int32_t down,uint32_t mods){
  auto& r=*this;
  if(key!=uint32_t(r.hotkey.key)||(down&&(mods&VISE_KEY_MOD_REPEAT)))return;
  unsigned chord=(mods&VISE_KEY_MOD_CTRL?1u:0u)|(mods&VISE_KEY_MOD_ALT?2u:0u)|
                 (mods&VISE_KEY_MOD_SHIFT?4u:0u);
  if(down&&((GetKeyState(VK_LWIN)|GetKeyState(VK_RWIN))&0x8000))chord=8;
  std::lock_guard lock(r.keyMutex);
  auto count=r.keyCount.load();
  // Discard a flood as a unit instead of replaying stale presses on resume.
  if(count==r.keys.size())count=0;
  r.keys[count]={GetTickCount64(),chord,down!=0};
  r.keyCount.store(count+1);
 }
 void listen(const vise_host_api_v1* api){
  if(shutdownRequested)return;
  if(api->register_key&&api->unregister_key)
   keyRegistration.attach(*this,[&](void* user,vise_handle_t* handle){
    if(shutdownRequested)return false;
    return api->register_key(api->ctx,keyEvent,user,handle)==VISE_OK;
   });
  if(!shutdownRequested&&testMode&&api->subscribe_event&&api->unsubscribe_event)
   receiptRegistration.attach(*this,[&](void* user,vise_handle_t* handle){
    if(shutdownRequested)return false;
    return api->subscribe_event(api->ctx,sv("leonida.caption.receipt"),receipt,user,handle)==VISE_OK;
   });
 }
 bool unlisten(const vise_host_api_v1* api){
  keyRegistration.close();
  receiptRegistration.close();
  const auto until=Callbacks::deadline();
  if(!keyRegistration.drain(until)||!receiptRegistration.drain(until))return false;
  const bool keyRemoved=keyRegistration.detach([&](vise_handle_t handle){
   return api->unregister_key(api->ctx,handle)==VISE_OK;
  });
  const bool receiptRemoved=receiptRegistration.detach([&](vise_handle_t handle){
   return api->unsubscribe_event(api->ctx,handle)==VISE_OK;
  });
  keyCount=0;
  return keyRemoved&&receiptRemoved;
 }
 bool disconnectCallbacks(const vise_host_api_v1* api){
  stopping=true;
  tickRegistration.close();
  keyRegistration.close();
  receiptRegistration.close();
  if(callbackDisplay)callbackDisplay->closeCallbacks();
  const auto until=Callbacks::deadline();
  const bool tickIdle=tickRegistration.drain(until);
  const bool keyIdle=keyRegistration.drain(until);
  const bool receiptIdle=receiptRegistration.drain(until);
  const bool hudIdle=!callbackDisplay||callbackDisplay->drainCallbacks(until);
  // A shutdown reentered from a leased callback may be running on the
  // very thread the host's unregister would wait for.
  if(!tickIdle){
   // Finish tick-owned cleanup once a timed-out tick leaves its body.
   // It may be the thread that is currently calling shutdown.
   deferredStop=true;
   if(!ticking.test_and_set(std::memory_order_acquire))leaveTick();
   return false;
  }
  stopTickWork();
  if(!keyIdle||!receiptIdle||!hudIdle)return false;
  const bool tickRemoved=tickRegistration.detach([&](vise_handle_t handle){
   return api->unregister_tick(api->ctx,handle)==VISE_OK;
  });
  const bool inputRemoved=unlisten(api);
  if(layout.suspended){layout.active=true;layout.suspended=false;}
  closePanel();
  const bool hudRemoved=!callbackDisplay||callbackDisplay->disconnect(api);
  return tickRemoved&&inputRemoved&&hudRemoved;
 }
 void releaseShutdownInput() noexcept{
  // The hooks use pinned code and static state. Release them even if the
  // VISE core that granted input capture is already unavailable.
  try{mouse.route.stop();}catch(...){}
  HMODULE core{};
  if(mouse.owns()&&GetModuleHandleExW(0,L"vise_core.dll",&core)){
   auto clear=[&](const char* name,MenuInput::Set owned){
    auto fn=reinterpret_cast<MenuInput::Set>(GetProcAddress(core,name));
    try{if(fn&&fn==owned)fn(0);}catch(...){}
   };
   clear("vise_core_set_input_capture",mouse.capture);
   clear("vise_core_set_menu_open",mouse.menuOpen);
   FreeLibrary(core);
  }
  mouse.state=MenuInput::State::Idle;
  mouse.pressed=false;mouse.drag={};mouse.retryAt=0;
  mouse.draining=false;mouse.drainUntil=0;
 }
 void stopTickWork() noexcept{
  releaseShutdownInput();
  pedpos::stop();receiver::stop();level::stop();
  if(rec)rec->stopping=true;
  if(session)session->stop=true;
  // Only the lifecycle controller or the last tick can reach this point.
  host=nullptr;
 }
 void leaveTick() noexcept{
  ticking.clear(std::memory_order_release);
  if(deferredStop.exchange(false))stopTickWork();
 }
 void configure(){
  wchar_t setting[16]{};
  auto file=root/L"plugins/LeonidaCue/LeonidaCue.ini";
  hotkey=PanelHotkey::load(file);
  GetPrivateProfileStringW(L"LeonidaCue",L"TestMode",L"0",setting,16,file.c_str());
  testMode=std::wstring_view(setting)==L"1";
  if(testMode)live.sampleStages=GetPrivateProfileIntW(L"LeonidaCue",L"PerfSampling",0,file.c_str())==1;
  live.ui=std::make_unique<NativeDialogue>(host);
  callbackDisplay=&live.ui->display;
  live.ui->display.configure(root/L"plugins/LeonidaCue/Display.ini");
  live.configureLevels(root/L"plugins/LeonidaCue/Levels.ini");
 }
 LayoutEditor layout;
 // Page selection survives temporary input release while waiting for the HUD.
 bool toolsOpen{},generalOpen{},appearanceOpen{};
 menu::Page panelPage()const{
  if(toolsOpen&&testMode)return menu::Page::Tools;
  if(generalOpen)return menu::Page::General;
  return appearanceOpen?menu::Page::Editor:menu::Page::Levels;
 }
 void controls(bool local,bool down,unsigned modifiers=0){
  unsigned presses=0;
  bool received=false;
  if(keyCount.load()){
   std::lock_guard lock(keyMutex);
   const auto now=GetTickCount64();
   const unsigned count=keyCount.exchange(0);
   for(unsigned i=0;local&&i<count;++i){
    const auto& key=keys[i];
    if(now-key.time>500)continue;
    received=true;
    if(toggle(key.down,true)&&key.chord==hotkey.mods)++presses;
   }
  }
  // A queued transition can be newer than the physical sample. Do not
  // synthesize a second edge from that sample. Poll when events are absent.
  if(!received&&toggle(down,local)&&modifiers==hotkey.mods)++presses;
  for(unsigned i=0;i<presses;++i)togglePanel();
 }
 void togglePanel(){
  if(panel){closePanel();return;}
  mouse.focus={};
  activity={};
  panel=true;notify=0;
  if(layout.suspended){
   layout.active=true;layout.suspended=false;
  }
  updatePreview();
 }
 void closePanel(){
  panel=false;toolsOpen=false;generalOpen=false;notify=0;
  mouse.release();
  flushLevels();
  if(layout.active)finishEdit();
  if(!layout.suspended)appearanceOpen=false;
 }
 void begin(P now){
  if(!testMode)return;
  probe=std::make_unique<Collector>();session=std::make_unique<Session>();
  began=now;session->start(root/L"leonida-diagnostics");
 }
 MenuInput mouse;
 PanelActivity activity;
 bool recordClick{},captureClick{};
 void updatePreview(){
  if(!live.ui)return;
  auto& d=live.ui->display;
  const auto& a=d.anchors[live.selected];
  if(layout.active)
   layout.styleTarget=menu::availableStyle(layout.styleTarget,live.selected,a,layout.options.showTitle);
  d.preview(panel&&panelPage()==menu::Page::Editor&&a.custom?int(live.selected):-1,
            layout.active?std::optional{layout.options.supersample}:std::nullopt);
 }
 void beginEdit(){
  if(layout.active)return;
  auto& d=live.ui->display;
  layout={};layout.original=d.anchors;
  layout.options={d.showNotes,d.showTitle,d.smoothMotion,d.supersample};layout.active=true;
 }
 void finishEdit(bool discard=false){
  if(!layout.active)return;
  auto& d=live.ui->display;
  layout.active=false;appearanceOpen=false;notify=0;
  if(discard){
   d.anchors=layout.original;layout.undo.clear();layout.redo.clear();
   updatePreview();layout.message=2;return;
  }
  const int savedNotes=d.showNotes,savedTitle=d.showTitle;
  const bool savedMotion=d.smoothMotion;
  const int savedSupersample=d.supersample;
  d.showNotes=layout.options.showNotes;d.showTitle=layout.options.showTitle;d.smoothMotion=layout.options.smoothMotion;
  d.supersample=layout.options.supersample;
  if(d.save()){
   layout.undo.clear();layout.redo.clear();updatePreview();layout.message=1;return;
  }
  d.showNotes=savedNotes;d.showTitle=savedTitle;
  d.smoothMotion=savedMotion;
  d.supersample=savedSupersample;
  // Retain the original file state and the in-memory draft for explicit reopen.
  layout.message=3;layout.suspended=true;panel=false;appearanceOpen=true;mouse.release();
  updatePreview();
 }
 bool saveContent(){
  const auto& d=live.ui->display;
  if(!layout.active)return d.save();
  auto committed=static_cast<const caption::DisplayConfig&>(d);
  committed.anchors=layout.original;
  return committed.save();
 }
 caption::Anchor resetAnchor()const{
  const auto& d=live.ui->display;
  auto a=caption::defaults[live.selected];
  a.mode(menu::mode(d.anchors[live.selected]));
  d.fonts.select(a.type,0);
  return a;
 }
 std::optional<decltype(live.thresholds)> levelsBefore;
 void flushLevels(){
  if(!levelsBefore)return;
  if(!live.saveLevels()){
   for(unsigned i=0;i<live.thresholds.size();++i){
    auto revision=live.thresholds[i].revision;
    live.thresholds[i]=(*levelsBefore)[i];live.thresholds[i].revision=revision+1;
   }
   layout.message=4;live.trace.event("level_save_failed");
  }else layout.message=0;
  levelsBefore.reset();notify=0;
 }
 void setLimit(int n,bool toggle=false,bool reset=false,bool dragging=false,bool toggleCategory=false){
  if(live.selected>=live.thresholds.size())return;
  if(!levelsBefore)levelsBefore=live.thresholds;
  const bool enable=!std::all_of(live.thresholds.begin(),live.thresholds.end(),[](auto& s){return s.enabled;});
  for(unsigned i=0;i<live.thresholds.size();++i){
   auto& setting=live.thresholds[i];
   if(toggle)setting.enabled=enable;
   else if(i!=live.selected)continue;
   else if(toggleCategory)setting.enabled=!setting.enabled;
   else setting.db=reset?Live::defaults[i].db:std::clamp(n,-90,0);
   ++setting.revision;
   cue::Choice id;id.kind=i;
   live.trace.event("level_setting",id,setting.enabled,U(-setting.db));
  }
  if(!dragging)flushLevels();
  notify=0;
 }
 void pointer(const menu::Frame& f,float x,float y,bool button,P tickNow=0){
  using enum menu::Action;
  auto& d=live.ui->display;
  bool edge=button&&!mouse.pressed;
  mouse.pressed=button;
  if(!button){flushLevels();mouse.drag={};return;}
  const auto page=panelPage();
  if(!panel||!f.vw||!f.vh||f.page!=page||f.selection!=int(live.selected))return;
  if(edge){
   const auto& current=d.anchors[live.selected];
   if(f.modeIndex!=menu::mode(current)||
      (page==menu::Page::Editor&&current.custom&&f.styleTarget!=layout.styleTarget))return;
   mouse.drag=f.hit(x,y,live.selected);mouse.start={x,y};
   auto i=mouse.drag.index;
   auto action=mouse.drag.action;
   if(action==None)return;
   notify=0;
   if(action==Select||action==Text||action==Corner)live.selected=i;
   auto& a=d.anchors[live.selected];mouse.original=a;layout.changed=false;
   switch(action){
    case Close:closePanel();return;
    case Move:mouse.drag.area=f.panel;break;
    case Select:toolsOpen=false;generalOpen=false;break;
    case Content:appearanceOpen=false;break;
    case Layout:appearanceOpen=true;beginEdit();break;
    case SelectStyle:{
     const auto target=static_cast<menu::StyleTarget>(i);
     if(menu::styleAvailable(target,live.selected,a,layout.options.showTitle))
      layout.styleTarget=target;
     break;
    }
    case Save:finishEdit();return;
    case Cancel:finishEdit(true);return;
    case Undo:case Redo:
     if(layout.active)layout.restore(action==Undo,d.anchors,live.selected);
     break;
    case NativePreview:
     if((page==menu::Page::Levels||page==menu::Page::Editor)&&!a.custom){
      live.trace.now=us()/1000;
      const bool available=targetState=="ready"&&live.initialized&&!live.disabled&&
                           !(tickNow?live.previewPaused(tickNow):live.previewPaused());
      layout.message=live.ui->previewNative(live.selected,live.trace,available,
                                           layout.active?layout.options.showNotes:d.showNotes,
                                           layout.active?layout.options.showTitle:d.showTitle)?5:6;
     }
     return;
    case FilterCategory:setLimit(0,false,false,false,true);break;
    case Filter:setLimit(0,true);break;
    case General:generalOpen=true;toolsOpen=false;break;
    case Diagnostics:if(testMode){toolsOpen=true;generalOpen=false;}break;
    case Record:recordClick=testMode;break;
    case Capture:captureClick=testMode;break;
    case Marker:if(testMode&&probe)probe->marker=i+1;break;
    case Mode:case Align:case Bilingual:case Rolling:case Overhead:
    case MusicNotes:case SongTitle:case SmoothMotion:case Supersample:case CenterX:case AutoWidth:
    case FaceStep:case InkColor:case ApplyType:case Reset:case ResetStyle:{
     if(action==Reset&&page==menu::Page::Levels){
      setLimit(0,false,true);
      break;
     }
     if(action==Mode&&menu::mode(a)==i)break;
     if(action==Overhead&&a.overhead==i)break;
     if(action==SmoothMotion&&!layout.active){
      d.smoothMotion=!d.smoothMotion;
      if(d.save()){layout.message=0;updatePreview();}
      else{d.smoothMotion=!d.smoothMotion;layout.message=3;}
      return;
     }
     if(action==Supersample&&!layout.active){
      const int previous=d.supersample;
      d.supersample=caption::normalizeSupersample(i);
      if(d.supersample==previous)break;
      if(d.save()){layout.message=0;updatePreview();}
      else{d.supersample=previous;layout.message=3;}
      return;
     }
     beginEdit();
     const auto previousOptions=layout.options;
     switch(action){
      case Mode:a.mode(i);break;
      case Align:a.align=i;break;
      case Bilingual:a.language=i;break;
      case Rolling:a.rolling=!a.rolling;break;
      case Overhead:a.overhead=i;break;
      case MusicNotes:layout.options.showNotes=i;break;
      case SongTitle:layout.options.showTitle=a.custom?!layout.options.showTitle:i;break;
      case SmoothMotion:layout.options.smoothMotion=!layout.options.smoothMotion;break;
      case Supersample:layout.options.supersample=caption::normalizeSupersample(i);break;
      case CenterX:a.x=50;a.xFine=0;a.align=1;break;
      case AutoWidth:
       if(a.widthBP)a.widthBP=0;
       else a.widthBP=std::clamp(int(std::round(10000*std::max(48.f,f.captions[live.selected].w+6)/f.vw)),
                                 menu::minWidthBP,menu::maxWidthBP);
       break;
      case FaceStep:d.fonts.cycle(a.type,i);break;
      case InkColor:{
       auto style=menu::subStyle(a,layout.styleTarget);
       style.ink=i;
       menu::setSubStyle(a,layout.styleTarget,style);
       break;
      }
      case ResetStyle:{
       const auto& defaults=caption::defaults[live.selected];
       switch(layout.styleTarget){
        case menu::StyleTarget::Next:a.nextScale=defaults.nextScale;a.nextOpacity=defaults.nextOpacity;break;
        case menu::StyleTarget::Overhead:a.overheadScale=defaults.overheadScale;break;
        default:menu::setSubStyle(a,layout.styleTarget,menu::subStyle(defaults,layout.styleTarget));break;
       }
       break;
      }
      case ApplyType:layout.applyFont(d.anchors,live.selected,d.fonts);break;
      case Reset:
       a=resetAnchor();
       if(a.custom)layout.options.smoothMotion=true;
       if(live.selected==3){layout.options.showNotes=1;layout.options.showTitle=1;}
       break;
      default:break;
     }
     if(action!=ApplyType)layout.remember(live.selected,mouse.original,a,previousOptions);
     break;
    }
    case Speaker:case Category:case Label:{
     auto oldLabels=d.labels;auto oldCategories=d.categories;bool old=d.showSpeaker;
     if(action==Category)d.categories[i]=!d.categories[i];
     else if(action==Label&&i>=0&&i<3){
      if(!d.showSpeaker){d.labels.fill(false);d.showSpeaker=true;}
      d.labels[i]=!d.labels[i];
     }else{
      d.showSpeaker=!d.showSpeaker;
      if(d.showSpeaker&&std::none_of(d.labels.begin(),d.labels.end(),[](bool on){return on;}))d.labels.fill(true);
     }
     if(!saveContent()){
      d.labels=oldLabels;d.categories=oldCategories;d.showSpeaker=old;layout.message=3;
     }else layout.message=0;
     break;
    }
    default:break;
   }
   updatePreview();
  }
  auto area=mouse.drag.area;
  if(!area.w)return;
  float fraction=std::clamp((x-area.x)/area.w,0.f,1.f);
  auto& a=d.anchors[live.selected];
  float dx=x-mouse.start.x,dy=y-mouse.start.y;
  if(mouse.drag.action==Move){
   mouse.pos.dx=std::clamp((x-(mouse.start.x-mouse.drag.area.x))/f.vw,0.f,1-f.panel.w/f.vw);
   mouse.pos.dy=std::clamp((y-(mouse.start.y-mouse.drag.area.y))/f.vh,0.f,1-f.panel.h/f.vh);
  }else if(mouse.drag.action==Threshold){
   int db=int(std::round(fraction*90))-90;
   if(edge||live.thresholds[live.selected].db!=db)setLimit(db,false,false,true);
  }else{
   switch(mouse.drag.action){
    case Text:case Corner:case Scale:case Backdrop:case Opacity:case NextScale:case NextOpacity:
    case OverheadDistance:case OverheadScale:case WidthLeft:case WidthRight:case WidthSlider:
    case Weight:case Outline:break;
    default:return;
   }
   beginEdit();
   auto before=a;
   switch(mouse.drag.action){
    case Text:
     a.x=std::clamp(mouse.original.x+int(std::round(dx*100/f.vw)),1,99);
     a.y=std::clamp(mouse.original.y+int(std::round(dy*100/f.vh)),1,99);
     break;
    case Corner:{
     float cx=area.x+area.w/2,cy=area.y+area.h/2;
     float dist=std::max(1.f,std::hypot(mouse.start.x-cx,mouse.start.y-cy));
     a.scale=std::clamp(int(std::round(mouse.original.scale*std::hypot(x-cx,y-cy)/dist)),50,200);
     break;
    }
    case Scale:case Opacity:case Weight:case Outline:{
     auto style=menu::subStyle(a,layout.styleTarget);
     switch(mouse.drag.action){
      case Scale:style.scale=50+int(std::round(fraction*150));break;
      case Opacity:style.opacity=int(std::round(fraction*100));break;
      case Weight:style.weight=400+100*int(std::round(fraction*4));break;
      case Outline:style.outline=std::round(fraction*60.f)/10.f;break;
      default:break;
     }
     menu::setSubStyle(a,layout.styleTarget,style);
     break;
    }
    case Backdrop:a.backdrop=int(std::round(fraction*100));break;
    case NextScale:a.nextScale=50+int(std::round(fraction*100));break;
    case NextOpacity:a.nextOpacity=int(std::round(fraction*100));break;
    case OverheadDistance:
     if(live.selected==1&&a.overhead)a.overheadDistance=5+int(std::round(fraction*35));
     break;
    case OverheadScale:
     if(live.selected==1&&a.overhead)a.overheadScale=50+int(std::round(fraction*150));
     break;
    case WidthLeft:case WidthRight:{
     if(!dx){a=mouse.original;break;}
     float left=area.x,right=left+area.w;
     if(mouse.drag.action==WidthLeft){
      right=std::max(right,48.f);
      left=std::clamp(left+dx,0.f,right-48);
     }else{
      left=std::min(left,f.vw-48);
      right=std::clamp(right+dx,left+48,f.vw);
     }
     a.resize(left,right,f.vw);
     break;
    }
    case WidthSlider:
     a.widthBP=menu::minWidthBP+int(std::round(fraction*(menu::maxWidthBP-menu::minWidthBP)));
     break;
    default:return;
   }
   if(a!=before){layout.remember(live.selected,mouse.original,a);updatePreview();notify=0;}
  }
 }
 void handleMouse(bool local,bool esc,P tickNow=0){
  bool escapeEdge=esc&&!mouse.escape;mouse.escape=esc;
  if(!live.ui){mouse.release();return;}
  auto& d=live.ui->display;
  if(!panel||!local){
   if(panel||mouse.owns()||layout.active||levelsBefore)closePanel();
   return;
  }
  auto window=GetForegroundWindow();
  RECT client{};DWORD owner{};GetWindowThreadProcessId(window,&owner);
  bool valid=owner==GetCurrentProcessId()&&GetClientRect(window,&client)&&client.right&&client.bottom;
  bool pinned=valid&&MenuInput::Focus::centerClip(window,client);
  if(testMode&&valid)activity.flags|=PanelActivity::Valid|(pinned?PanelActivity::Locked:0);
  if(!mouse.followHost(window,pinned)){
   if(testMode)activity.flags|=PanelActivity::Yielded;
   flushLevels();return;
  }
  if(escapeEdge){closePanel();return;}
  if(!valid){mouse.release();return;}
  // Read the deadline first. A successful draw publishes the new frame
  // before clearing it, so a first paint between reads cannot cause release.
  bool waiting=d.pendingPage();
  if(!d.interactive()){
   if(testMode)activity.flags|=PanelActivity::Waiting;
   mouse.waitForPaint(window,waiting);
   flushLevels();
   if(layout.active&&!d.ready())finishEdit();
   return;
  }
  bool retry=mouse.canRetry(GetTickCount64());
  mouse.acquire(host,window,pinned);
  if(!mouse.owns()){
   if(testMode){
    activity.flags|=PanelActivity::Busy;
    if(retry&&mouse.state==MenuInput::State::Unavailable)
     live.trace.event("panel_unavailable",{},mouse.failedRoute,pinned);
   }
   return;
  }
  POINT point{};
  if(!GetCursorPos(&point)||!ScreenToClient(window,&point)){
   if(testMode)activity.flags|=PanelActivity::ReadFailed;
   mouse.release();return;
  }
  auto& pos=mouse.pos;
  auto before=pos;
  CURSORINFO info{sizeof info};
  bool visible=GetCursorInfo(&info)&&(info.flags&CURSOR_SHOWING);
  bool clicked=mouse.route.sample(window,pos,point,client.right,client.bottom,visible,pinned);
  if(!mouse.route.usable(pinned)){
   if(testMode){
    mouse.route.report(live.trace);
    live.trace.event("panel_unavailable",{},mouse.route.routeError,pinned);
   }
   mouse.unavailable(GetTickCount64());notify=0;return;
  }
  auto f=d.geometry(pos);
  if(testMode)activity.sample(point,visible,before,pos,f,live.selected);
  // The scoped route already pairs both button edges. Polling the same
  // press before the queued message arrives can submit it twice.
  bool down=clicked||(!mouse.route.scoped&&(GetAsyncKeyState(VK_LBUTTON)&0x8000)!=0);
  if(mouse.resume(down))pointer(f,pos.x*f.vw,pos.y*f.vh,down,tickNow);
  if(!panel)mouse.release();
 }
 menu::Model panelModel(std::string_view state){
  menu::Model m;
  if(!panel&&!(testMode&&rec))return m;
  m.selected=live.selected;m.testing=testMode;m.mouse=mouse.owns();m.hotkey=hotkey.label;
  m.showSpeaker=live.ui->display.showSpeaker;
  m.showTitle=layout.active?layout.options.showTitle:live.ui->display.showTitle;
  m.showNotes=layout.active?layout.options.showNotes:live.ui->display.showNotes;
  m.smoothMotion=layout.active?layout.options.smoothMotion:live.ui->display.smoothMotion;
  m.supersample=layout.active?layout.options.supersample:live.ui->display.supersample;
  m.categories=live.ui->display.categories;
  for(unsigned i=0;i<3;++i)m.labels[i]=live.ui->display.speaker(i);
  const auto& d=live.ui->display;
  for(int i=0;i<4;++i){
   m.filtered[i]=live.thresholds[i].enabled;
   m.level[i]=live.levels[i];m.threshold[i]=live.thresholds[i].db;
  }
  m.style=d.anchors[live.selected];
  m.hasOriginals=bootstrap.status==0&&live.catalog.hasOriginals();
  m.page=panelPage();
  if(m.page==menu::Page::Editor&&m.style.custom){
   m.styleTarget=menu::availableStyle(layout.styleTarget,m.selected,m.style,m.showTitle);
   m.fontLabel=d.fonts.faces[m.style.type.slot].label;
   if(m.fontLabel.empty())m.fontLabel=L"未导入字体";
  }
  m.editing=layout.active;
  m.dirty=layout.active&&layout.dirty(d);
  m.canUndo=layout.active&&!layout.undo.empty();m.canRedo=layout.active&&!layout.redo.empty();
  m.canReset=m.page==menu::Page::Levels?m.threshold[live.selected]!=Live::defaults[live.selected].db:
             m.page==menu::Page::Editor&&(m.style!=resetAnchor()||(live.selected==3&&(m.showNotes!=1||m.showTitle!=1))||
                                          (m.style.custom&&!m.smoothMotion));
  if(targetState=="unsupported")m.note=L"游戏版本不兼容，当前仅支持 1.0.2.1";
  else if(targetState=="waiting")m.note=L"正在等待 VISE 提供游戏版本信息…";
  else m.note=catalogMessage(bootstrap.status);
  if(hotkey.invalid&&m.note.empty())m.note=L"PanelHotkey 无效，已使用默认键 =，请在安装器中重新设置";
  if(m.note.empty()&&!layout.active&&m.filterCount()&&!level::running.load())
   m.note=live.initialized?L"暂时无法读取音量，已跳过轻声过滤":L"正在准备轻声过滤";
  if(!m.mouse&&m.note.empty())m.note=L"鼠标不可用，请关闭其他菜单或检查 VISE";
  if(layout.message==1)m.note=L"已保存所有字幕布局";
  if(layout.message==2)m.note=L"已取消布局修改";
  if(layout.message==4)m.note=L"轻声过滤设置保存失败，请检查 Levels.ini 写入权限";
  if(layout.message==3)m.note=L"保存失败，请检查 Display.ini 写入权限";
  if(layout.message==5)m.note=L"已请求单次预览";
  if(layout.message==6)m.note=L"当前无法预览，请稍后重试";
  if(mouse.owns()&&mouse.blockFailed)m.note=L"游戏输入拦截失败，请先关闭面板";
  if(mouse.state==MenuInput::State::Unavailable)m.note=L"鼠标连接中断，已恢复游戏操作，正在重试";
  if(mouse.focus.yielded)m.note=L"已让出鼠标，恢复游戏捕获后可继续，按 "+hotkey.label+L" 关闭";
  if(!testMode)return m;
  auto s=session.get();auto p=probe.get();
  m.recording=bool(rec);m.capturing=bool(s);
  std::wstring audio;
  if(rec){
   if(rec->stopping)audio=L"录音正在保存…";
   else if(!rec->ready)audio=L"录音准备中…";
   else audio=std::format(L"录音 {} 秒　{:.1f} MiB　{} 查看{}",rec->seconds.load(),
       rec->savedFrames.load()/262144.,hotkey.label,rec->signal.load()?L"":L"　等待声音");
  }else if(audioError)audio=std::format(L"录音错误 {}，请重试",audioError);
  else audio=audioSaved?L"录音已保存":L"仅录制本机游戏声音";
  if(!panel){m.page=menu::Page::Recording;m.note=audio;return m;}
  bool inputWarning=mouse.focus.yielded||mouse.state==MenuInput::State::Unavailable;
  if(!toolsOpen){
   if(inputWarning)return m;
   if(rec||audioError)m.note=audio;
   else if(s)m.note=L"正在采集诊断数据，可在测试工具中停止";
   return m;
  }
  m.page=menu::Page::Tools;if(!inputWarning)m.note=audio;

  auto label=state=="saving"?L"保存中":state=="capturing"?L"采集中":state=="saved"?L"已保存":
      state=="unsupported"?L"版本不兼容":state=="starting"?L"准备中":state=="error"?L"异常":L"待机";
  auto& text=m.diagnostics; text=std::format(L"数据采集　{}",label);
  U lost=rec?rec->dropped.load():audioDrops;
  if(lost)text+=std::format(L"\n录音时间事件丢失 {}",lost);
  if(level::faults.load())text+=std::format(L"\n响度读数异常 {}",level::faults.load());
  if(s&&p){
   text+=std::format(L"\n节目 {}　过滤 {}　无读数 {}\n采集 {} 秒　{:.1f} MiB　漏采 {}",
     live.programs,live.suppressed,live.unknown,s->duration.load()/1000,s->written.load()/1048576.,level::skipped.load());
   auto v=std::bit_cast<float>(p->loudness);
   text+=std::format(L"\n电台 {:08x}　曲目 {:08x}　通缉 {}\n车载音量 {}　上次标记 {}",
     p->stationId,p->track,int(p->wanted),std::isfinite(v)?std::format(L"{:.4g}",v):L"暂无",lastMark);
   text+=std::format(L"\n节点 {}　分层 {}　解码 {}　分类 {}\n{:.2f} ms　队列 {}/32　等级 {}\n丢弃 {}　读取错误 {}",
     p->nodes,p->voices,p->decs,p->categories,wall/1000.,s->queue.pending(),p->level,s->lost.load()+s->shortRows.load(),errors);
  }
  if(U error=s?s->error.load():displayError)text+=std::format(L"\n诊断状态 {}",error);
  return m;
 }
 void status(P now,const char* state){
  auto p=probe.get();auto s=session.get();
  char buf[2048];
  auto row=live.ui?live.ui->display.anchors[live.selected]:caption::defaults[live.selected];
  bool chinese=false;
  menu::Page page=menu::Page::Hidden;
  if(live.ui){
   auto& display=live.ui->display;
   // Retry if the UI bridge wasn't available during plugin initialization.
   if(panel&&!display.connected()&&now>=nextHudAttempt){
    nextHudAttempt=now+2000;
    display.connect(host);
    if(isStopping())return;
   }
   auto model=panelModel(state);
   page=model.page;
   chinese=display.setPanel(std::move(model));
   if(panel)chinese=display.interactive();
  }
  // A page may be drawn and clicked between two status updates. Give
  // each new page its own grace period, independent of input capture.
  if(page!=statusPage){
   statusPage=page;panelPendingSince=now;
   if(testMode&&page==menu::Page::Tools)live.trace.event("tools_open");
  }
  if(testMode&&page==menu::Page::Tools&&chinese&&panelPendingSince)
   live.trace.event("tools_ready",{},0,now-panelPendingSince);
  if(!panel||chinese)panelPendingSince=0;
  else if(!panelPendingSince)panelPendingSince=now;
  const bool unavailable=panelPendingSince&&now-panelPendingSince>=600;
  const char* probeStatus=R"(0,"voices":0,"decoders":0,"categories":0,"station":"00000000","track":"00000000","volume":"n/a","wanted":-1)";
  char probeFields[256];
  if(p){
   char vol[32]="n/a";
   if(p->loudness!=NA&&std::isfinite(std::bit_cast<float>(p->loudness)))sprintf_s(vol,"%.4g",std::bit_cast<float>(p->loudness));
   sprintf_s(probeFields,R"(%u,"voices":%u,"decoders":%u,"categories":%u,"station":"%08x","track":"%08x","volume":"%s","wanted":%d)",
    p->nodes,p->voices,p->decs,p->categories,p->stationId,p->track,vol,int(p->wanted));
   probeStatus=probeFields;
  }
  const int length=sprintf_s(buf,R"({"version":"0.8.78","state":"%s","seconds":%llu,"mib":%.2f,"nodes":%s,"cost":%.2f,"queue":%u,"drops":%u,"errors":%u,"mark":%u,"error":%u,"level":%u,"panel":%u,"threshold":%d,"selected":%u,"testMode":%u,"catalog":%u,"target":"%s","policeDb":%d,"npcDb":%d,"radioDb":%d,"musicDb":%d,"enabled":%u,"meter":%u,"hook":%u,"programs":%u,"measured":%u,"quiet":%u,"unknown":%u,"police":%d,"npc":%d,"radio":%d,"music":%d,"faults":%u,"missed":%u,"audio":%u,"audioTime":%u,"audioError":%u,"audioDrops":%u,"signal":%u,"audioFrames":%u,"editing":%u,"layoutMsg":%u,"custom":%u,"posX":%d,"posY":%d,"fontPct":%d,"align":%d,"backdrop":%d,"hudReady":%u,"chinese":%u,"panelUnavailable":%u})",
   state,s?s->duration.load()/1000:0,s?s->written.load()/1048576.:0.,probeStatus,wall/1000.,s?s->queue.pending():0,
   s?s->lost.load()+s->shortRows.load():0,errors,lastMark,s?s->error.load():displayError,p?p->level:0,
   U(panel),live.thresholds[live.selected].db,live.selected,U(testMode),bootstrap.status,targetState.data(),
   live.thresholds[0].db,live.thresholds[1].db,live.thresholds[2].db,live.thresholds[3].db,
   U(std::all_of(live.thresholds.begin(),live.thresholds.end(),[](auto& v){return v.enabled;})),U(level::running.load()),live.hookStatus,
   live.programs,live.measured,live.suppressed,live.unknown,live.levels[0],live.levels[1],live.levels[2],live.levels[3],
   level::faults.load(),level::skipped.load(),
   rec?(rec->stopping?3u:rec->ready?2u:1u):audioSaved?4u:0u,
   rec?rec->seconds.load():0u,audioError,rec?rec->dropped.load():audioDrops,rec?rec->signal.load():0u,rec?rec->savedFrames.load():audioFrames,
   U(layout.active),layout.message,U(row.custom),row.x,row.y,row.scale,row.align,row.backdrop,U(live.ui&&live.ui->display.ready()),U(chinese),U(unavailable));
  host->emit_event(host->ctx,sv("leonida.bridge.status"),sv(std::string_view(buf,std::max(0,length))),0);
  notify=now+(layout.active?50:panel?150:250);
 }
 bool toggle(bool down,bool local){
  bool edge=down&&!held&&local;held=down;return edge;
 }
 static bool supported(vise_target_image_info_v1 t){
  return t.base_address&&t.image_size>=184995840&&t.image_size<=(1ull<<30)&&
         t.coff_timestamp==0x6af783d4&&t.build.data&&std::string_view(t.build.data,t.build.len)=="1.0.2.1";
 }
 void tick(){
  auto now=us()/1000;
  bool down=(GetAsyncKeyState(hotkey.key)&0x8000)!=0;
  auto foreground=GetForegroundWindow();
  DWORD pid{};GetWindowThreadProcessId(foreground,&pid);
  bool old=panel,wasOwned=mouse.owns();
  bool local=pid==GetCurrentProcessId();
  controls(local,down,local&&down&&!held?PanelHotkey::modifiers():0);
  vise_target_image_info_v1 image{sizeof image};
  bool available=host->target_image(host->ctx,&image)==VISE_OK;
  if(isStopping())return;
  bool valid=available&&supported(image)&&(!live.initialized||live.base==image.base_address);
  const auto previousTarget=targetState;
  targetState=valid?"ready":available?"unsupported":"waiting";
  if(previousTarget!=targetState&&live.initialized){
   if(!valid){
    std::fill_n(live.levels,4,-121);
    if(available)live.invalidatePlayback(now);
    else live.unavailablePlayback(now);
   }
   if(testMode&&live.trace.f){
    live.trace.now=now;
    live.trace.event(valid?"target_restored":available?"target_unsupported":"target_waiting");
   }
  }
  // Sample playback before dispatching a preview from this same script tick.
  if(bootstrap.ready()&&valid){
   try{live.tick(root,image.base_address,now,testMode);if(live.disabled)bootstrap.status=10;}
   catch(...){bootstrap.status=10;live.disabled=true;live.trace.event("live_exception");}
  }
  if(isStopping())return;
  handleMouse(local,(GetAsyncKeyState(VK_ESCAPE)&0x8000)!=0,now);
  if(isStopping())return;
  unsigned buttons=0;
  if(mouse.route.window||mouse.owns()||wasOwned||mouse.draining){
   buttons=PanelMotion::physicalButtons();
   mouse.route.reap(foreground,GetTickCount64(),buttons);
  }
  bool capture=captureClick;captureClick=false;
  if(mouse.owns()||wasOwned||mouse.draining){
   mouse.blockGame(host,local,valid,wasOwned,buttons||mouse.route.releasingLowButtons());
   if(isStopping())return;
  }
  if(testMode&&(panel||old)&&(panel!=old||mouse.owns()!=wasOwned||now>=nextMouseReport)){
   if(mouse.owns())mouse.route.report(live.trace);
   activity.report(live.trace);
   nextMouseReport=now+1000;
  }
  if(testMode)audio(recordClick,local,valid);
  recordClick=false;
  if(isStopping())return;
  process(now,capture);
  if(isStopping())return;
  if(panel!=old&&!panel)status(now,"off");
  else if((panel||rec)&&!session&&now>=notify)status(now,hide>now?(displayError?"error":"saved"):"ready");
  if(!isStopping()&&testMode&&valid&&!(live.overheadActive&&live.lastScan==now)&&(live.trace.f||live.trace.tap))
   overheadProbe.tick(live,image.base_address,now,*host);
 }
 void process(P now,bool edge){
  if(!testMode)return;
  if(!session&&!edge){if(hide&&now>=hide){status(now,"off");hide=0;}return;}
  vise_target_image_info_v1 t{sizeof t};
  const auto result=host->target_image(host->ctx,&t);
  if(isStopping())return;
  if(result!=VISE_OK||!supported(t)){
   if(session){session->stop=true;if(session->finished){session.reset();probe.reset();}}
   if(edge||now>=notify){displayError=5;status(now,"unsupported");hide=now+5000;}return;
  }
  if(!session){begin(now);edge=false;}
  auto& s=*session;
  if(s.finished){
   displayError=s.error.load();status(now,s.error?"error":"saved");hide=now+6000;session.reset();probe.reset();return;
  }
  if(edge||now-began>=1800000)s.stop=true;
  if(s.stop||!s.opened){if(edge||now>=notify)status(now,s.stop?"saving":"starting");return;}
  if(last&&now-last<16)return;
  auto start=us(),tc=cpu();
  auto f=s.queue.begin();
  s.duration=now-began;
  if(!f){
   if(!dropped)lostFrom=now-began;
   lostTo=now-began;s.lastDropStart=lostFrom;s.lastDropEnd=lostTo;
   ++dropped;++s.lost;
  }else{
   f->init(now-began);f->gap=lastFrame?now-lastFrame:0;
   f->dropped=dropped;f->dropStart=lostFrom;f->dropEnd=lostTo;dropped=0;
   probe->collect(*f,t.base_address,start,s.queue.pending());
   f->wall=wall=us()-start;auto end=cpu();f->deltaCpu=end>=tc?end-tc:0;
   if(f->hot)lastMark=f->hot;
   errors+=f->errors;s.shortRows+=f->miss;
   s.queue.commit();lastFrame=now;
  }
  last=now;if(now>=notify)status(now,"capturing");
 }
};
static Runtime* rt;
static void VISE_CALL sample(void* user,double) noexcept try{
 auto lease=Runtime::Callbacks::enter(user,Runtime::Tick);
 if(!lease||lease->ticking.test_and_set(std::memory_order_acquire))return;
 struct TickExit {
  Runtime& owner;
  ~TickExit(){owner.leaveTick();}
 } tickExit{*lease};
 if(lease->isStopping())return;
 Runtime::TraceUse traceUse(*lease);
 if(!traceUse.allowed)return;
 try{lease->tick();}
 catch(...){if(lease->session){lease->session->error=6;lease->session->stop=true;}}
}catch(...){}
enum class PluginState {Idle,Starting,Running,Stopping,Retained};
static std::mutex lifecycleMutex;
static PluginState pluginState=PluginState::Idle;
// Identity for the lifecycle protocol, guarded by lifecycleMutex. Runtime
// callbacks borrow host separately, and a retained Runtime never owns the API.
static const vise_host_api_v1* lifecycleHost;
static void finishShutdown(const vise_host_api_v1* api){
 bool safe=false;
 try{safe=!rt||rt->disconnectCallbacks(api);}catch(...){}
 if(rt)rt->stopTrace();
 if(safe){delete rt;rt=nullptr;}
 std::lock_guard lock(lifecycleMutex);
 lifecycleHost=nullptr;
 pluginState=safe?PluginState::Idle:PluginState::Retained;
}
}
VISE_PLUGIN_ENTRY(const vise_host_api_v1* api,vise_plugin_info_v1* info) try{
 using namespace lc;
 if(!info||!compatibleHost(api)||!api->target_image||!api->emit_event||!api->register_tick||!api->unregister_tick||!api->invoke_native)return VISE_ERR_UNAVAILABLE;
 // Match the installer's VISE root even if the game executable lives elsewhere.
 wchar_t name[32768];auto n=GetModuleFileNameW(GetModuleHandleW(L"vise_core.dll"),name,32768);
 if(!n||n>=32768)return VISE_ERR_INTERNAL;
 {
  std::lock_guard lock(lifecycleMutex);
  if(pluginState!=PluginState::Idle)return VISE_ERR_UNAVAILABLE;
  pluginState=PluginState::Starting;
  lifecycleHost=api;
  shutdownRequested=false;
 }
 auto result=VISE_ERR_INTERNAL;
 try{
  // A host callback can be paused before its first instruction, even if
  // the slot later drains. Keep callback code and its registry mapped.
  HMODULE pinned{};
  if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
       reinterpret_cast<LPCWSTR>(&sample),&pinned)){
   rt=new Runtime;host=api;rt->root=fs::path(name).parent_path();rt->configure();
   *info={sizeof(*info),VISE_ABI_MAJOR,requiredMinor,sv("Leonida Audio Bridge"),sv("0.8.78"),sv("Leonida")};
   if(!shutdownRequested)rt->bootstrap.start(rt->root,rt->live.catalog);
   if(!shutdownRequested)rt->callbackDisplay->connect(api);
   if(!shutdownRequested&&rt->tickRegistration.attach(*rt,[&](void* user,vise_handle_t* handle){
    if(shutdownRequested)return false;
    result=api->register_tick(api->ctx,sample,user,handle);
    return result==VISE_OK;
   }))rt->listen(api);
   else if(result==VISE_OK)result=VISE_ERR_INTERNAL;
  }
 }catch(...){result=VISE_ERR_INTERNAL;}
 bool cancelled;
 {
  std::lock_guard lock(lifecycleMutex);
  cancelled=shutdownRequested;
  if(result==VISE_OK&&!cancelled){pluginState=PluginState::Running;return result;}
  pluginState=PluginState::Stopping;
 }
 finishShutdown(api);
 return cancelled?VISE_ERR_UNAVAILABLE:result;
}catch(...){return VISE_ERR_INTERNAL;}
VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* api) try{
 using namespace lc;
 {
  std::lock_guard lock(lifecycleMutex);
  if(api!=lifecycleHost)return;
  if(pluginState==PluginState::Starting){shutdownRequested=true;return;}
  if(pluginState!=PluginState::Running)return;
  pluginState=PluginState::Stopping;
 }
 finishShutdown(api);
}catch(...){}
