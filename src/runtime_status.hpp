#pragma once
#include "runtime_core.hpp"

namespace lc {
inline unsigned Runtime::audioState()const{
 return rec?(rec->stopping?3u:rec->ready?2u:1u):audioSaved?4u:0u;
}

inline bool Runtime::statusChangedWhileHidden()const{
 return !lastStatus||lastStatus->panel||lastStatus->target!=targetState||
        lastStatus->catalog!=bootstrap.status||lastStatus->audio!=audioState();
}

inline void Runtime::status(P now,const char* state){
 const auto* api=live.hostApi();
 bool chinese=false;
 menu::Page page=menu::Page::Hidden;
 if(live.ui){
  auto& display=live.ui->display;
  // Retry if the UI bridge wasn't available during plugin initialization.
  if(panel&&!display.connected()&&now>=nextHudAttempt){
   nextHudAttempt=now+2000;
   display.connect(api);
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
 BridgeStatus packet{U(chinese),U(panel),U(unavailable),U(testMode),
                     audioState(),rec?rec->seconds.load():0u,targetState,bootstrap.status};
 if(testMode)packet.diagnostic={state,live.thresholds[live.selected].db,
                               live.thresholds[1].db,live.thresholds[3].db,U(level::running.load())};

 notify=now+(editingLayout()?50:panel?150:250);
 if(!api||!api->emit_event)return;
 if(!panel&&!rec&&lastStatus==packet)return;

 char buf[512];
 int length=sprintf_s(buf,R"({"version":"%.*s","chinese":%u,"panel":%u,"panelUnavailable":%u,"testMode":%u,"audio":%u,"audioTime":%u,"target":"%.*s","catalog":%u)",
                      int(bridgeVersion.size()),bridgeVersion.data(),packet.chinese,packet.panel,
                      packet.panelUnavailable,packet.testMode,packet.audio,packet.audioTime,
                      int(packet.target.size()),packet.target.data(),packet.catalog);
 if(length<0)return;
 if(testMode){
  const auto& d=packet.diagnostic;
  const auto added=sprintf_s(buf+length,sizeof(buf)-length,
      R"(,"state":"%.*s","threshold":%d,"npcDb":%d,"musicDb":%d,"meter":%u)",
      int(d.state.size()),d.state.data(),d.threshold,d.npcDb,d.musicDb,d.meter);
  if(added<0)return;
  length+=added;
 }
 buf[length++]='}';
 if(api->emit_event(api->ctx,sv(bridgeStatusEvent),sv({buf,size_t(length)}),0)==VISE_OK)
  lastStatus=packet;
}
}
