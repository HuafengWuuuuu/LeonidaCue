#pragma once
#include "game_offsets.hpp"
#include "runtime_core.hpp"

namespace lc {
inline void Runtime::configure(){
 const auto config=RuntimeIni::load(root/L"plugins/LeonidaCue/LeonidaCue.ini");
 hotkey=config.hotkey;
 testMode=config.testMode;
 live.sampleStages=testMode&&config.perfSampling;
 live.ui=std::make_unique<NativeDialogue>(live.hostApi());
 callbackDisplay=&live.ui->display;
 live.ui->display.configure(root/L"plugins/LeonidaCue/Display.ini");
 presetsPath=root/L"plugins/LeonidaCue/Presets.ini";
 presets.load(presetsPath);
 live.configureLevels(root/L"plugins/LeonidaCue/Levels.ini");
}

inline bool Runtime::supported(vise_target_image_info_v1 t){
 return t.base_address&&t.image_size>=game_offsets::image::min_size&&t.image_size<=game_offsets::image::max_size&&
        t.coff_timestamp==game_offsets::image::coff_timestamp&&t.build.data&&std::string_view(t.build.data,t.build.len)==game_offsets::image::build;
}

inline void Runtime::tick(){
 if(isStopping())return;
 auto now=us()/1000;
 bool down=(GetAsyncKeyState(hotkey.key)&0x8000)!=0;
 auto foreground=GetForegroundWindow();
 DWORD pid{};GetWindowThreadProcessId(foreground,&pid);
 bool old=panel,wasOwned=mouse.owns();
 bool local=pid==GetCurrentProcessId();
 controls(local,down,local&&down&&!held?PanelHotkey::modifiers():0);
 if(isStopping())return;
 const auto* api=live.hostApi();
 if(pausePanelRequested.exchange(false)&&pauseRegistration.connected()&&!pausePanel){
  if(!panel)openPanel();
  pausePanel=true;
  if(api->set_pause_page_active)api->set_pause_page_active(api->ctx,pauseEntryHandle,1);
  if(isStopping())return;
 }
 vise_target_image_info_v1 image{sizeof image};
 bool available=api->target_image(api->ctx,&image)==VISE_OK;
 if(isStopping())return;
 // The catalog worker starts once, after a live script tick reaches the host.
 bootstrap.start(root,live.catalog);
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
  mouse.blockGame(api,local,valid,wasOwned,buttons||mouse.route.releasingLowButtons());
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
 else if(!session&&now>=notify&&(panel||rec||statusChangedWhileHidden()))status(now,hide>now?(displayError?"error":"saved"):"ready");
 if(!isStopping()&&testMode&&valid&&!(live.overheadActive&&live.lastScan==now)&&(live.trace.f||live.trace.tap))
  overheadProbe.tick(live,image.base_address,now,*api);
}
}
