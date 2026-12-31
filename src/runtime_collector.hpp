#pragma once
#include "game_offsets.hpp"
#include "host.hpp"
#include "survey.hpp"

namespace lc {
struct Collector:Probe {
 explicit Collector()=default;
 explicit Collector(const vise_host_api_v1* api):host(api){}
 HostBinding host;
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
  const auto* api=host.get();
  if(!api||api->invoke_native(api->ctx,name,&c)!=VISE_OK||c.return_count<n){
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
  if(!result[0]||!rd(result[0]+game_offsets::ped::nearby_count,n)||n>512||
     (n&&!bytes(result[0]+game_offsets::ped::nearby_items,list.data(),16*n))||!rd(result[0]+game_offsets::ped::nearby_count,check)||check!=n){bad(71);return;}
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
  if(!rd(base+game_offsets::conversation::manager,mgr)||!mgr||!rd(mgr+game_offsets::conversation::count,count)||count>36){bad(81);return;}
  row(Extra,0,0xa01,{game_offsets::conversation::count,count});
  Handle origin{};
  for(U i=0;i<count;i++){
   if(expired()){bad(82,i);break;}
   P object{},check{};U id{},line{},state{},again{};H lines{};
   P slot=mgr+game_offsets::conversation::slots+P(i)*8;
   if(!rd(slot,object)||!object||!rd(object+game_offsets::conversation::id,id)||!rd(object+game_offsets::conversation::state,state)||
      !rd(object+game_offsets::conversation::lines,lines)||!rd(object+game_offsets::conversation::current_line,line)){bad(83,i);continue;}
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
   if(!rd(base+game_offsets::conversation::manager,check)||check!=mgr||!rd(slot,check)||check!=object||
      !rd(object+game_offsets::conversation::id,again)||again!=id||!rd(object+game_offsets::conversation::current_line,again)||again!=line||
      one(0x76f3d6a5b7fca811ull,{id})!=line){bad(84,i);continue;}
   row(Extra,i,0xa00,{game_offsets::conversation::id,id,line,state,entityId(speaker),entityId(listener),a,b});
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
  if(rd(base+game_offsets::mixer::volume_sliders,sliders)){
   row(Levels,0,0,{sliders.at<U>(4),sliders.at<U>(24),sliders.at<U>(0),sliders.at<U>(8),
      sliders.at<U>(12),sliders.at<U>(16),sliders.at<U>(20)});
   for(U i=0;i<7;i++)change(10+i,sliders.at<U>(4*i),Settings,i);
  }else bad(74);
  if(!rd(base+game_offsets::audio::bank_table,banks))banks=0;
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
}
