#pragma once
#include "runtime_core.hpp"

namespace lc {
inline void Runtime::closeTrace() noexcept{
 if(live.ui)live.ui->display.setHudProfiling(false);
 try{live.writeSamples();}catch(...){}
 try{live.trace.close();}catch(...){}
}

inline void Runtime::stopTrace() noexcept{
 if(testMode&&!traceUsers.fetch_or(TraceStopping))closeTrace();
}

inline void Runtime::audio(bool down,bool local,bool valid){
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

inline void Runtime::receive(vise_str_view_t payload){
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

inline void Runtime::begin(P now){
 if(!testMode)return;
 probe=std::make_unique<Collector>(live.hostApi());session=std::make_unique<Session>();
 began=now;session->start(root/L"leonida-diagnostics");
}

inline void Runtime::process(P now,bool edge){
 if(!testMode)return;
 if(!session&&!edge){if(hide&&now>=hide){status(now,"off");hide=0;}return;}
 vise_target_image_info_v1 t{sizeof t};
 const auto* api=live.hostApi();
 const auto result=api->target_image(api->ctx,&t);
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
}
