#pragma once
#include "runtime_core.hpp"

namespace lc {
inline void Runtime::queueKey(uint32_t key,int32_t down,uint32_t mods){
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

inline void Runtime::listen(const vise_host_api_v1* api){
 if(cancelled())return;
 if(api->register_key&&api->unregister_key)
  keyRegistration.attach(*this,[&](void* user,vise_handle_t* handle){
   if(cancelled())return false;
   return api->register_key(api->ctx,keyEvent,user,handle)==VISE_OK;
  });
 if(!cancelled()&&testMode&&api->subscribe_event&&api->unsubscribe_event)
  receiptRegistration.attach(*this,[&](void* user,vise_handle_t* handle){
   if(cancelled())return false;
   return api->subscribe_event(api->ctx,sv("leonida.caption.receipt"),receipt,user,handle)==VISE_OK;
  });
 if(cancelled()||!api->register_pause_entry||!api->unregister_pause_entry)return;
 if(api->query_capability){
  int32_t available{};
  if(api->query_capability(api->ctx,sv("pause_menu"),&available)!=VISE_OK||!available)return;
 }
 pauseRegistration.attach(*this,[&](void* user,vise_handle_t* handle){
  if(cancelled())return false;
  vise_pause_entry_desc_v1 entry{};
  entry.size=offsetof(vise_pause_entry_desc_v1,user)+sizeof(void*);
  entry.label=sv("Leonida Cue");
  entry.on_select=[](void* user,vise_handle_t) noexcept -> int32_t{
   auto lease=Callbacks::enter(user,PauseEntry);
   if(!lease||lease->isStopping())return 0;
   lease->pausePanelRequested=true;
   return 1;
  };
  entry.user=user;
  if(api->register_pause_entry(api->ctx,&entry,handle)!=VISE_OK)return false;
  pauseEntryHandle=*handle;
  return true;
 });
}

inline bool Runtime::unlisten(const vise_host_api_v1* api){
 keyRegistration.close();
 receiptRegistration.close();
 pauseRegistration.close();
 const auto until=Callbacks::deadline();
 if(!keyRegistration.drain(until)||!receiptRegistration.drain(until)||!pauseRegistration.drain(until))return false;
 const bool keyRemoved=keyRegistration.detach([&](vise_handle_t handle){
  return api->unregister_key(api->ctx,handle)==VISE_OK;
 });
 const bool receiptRemoved=receiptRegistration.detach([&](vise_handle_t handle){
  return api->unsubscribe_event(api->ctx,handle)==VISE_OK;
 });
 const bool pauseRemoved=pauseRegistration.detach([&](vise_handle_t handle){
  return api->unregister_pause_entry(api->ctx,handle)==VISE_OK;
 });
 keyCount=0;
 return keyRemoved&&receiptRemoved&&pauseRemoved;
}

inline bool Runtime::disconnectCallbacks(const vise_host_api_v1* api){
 stopping=true;
 tickRegistration.close();
 keyRegistration.close();
 receiptRegistration.close();
 pauseRegistration.close();
 if(callbackDisplay)callbackDisplay->closeCallbacks();
 const auto until=Callbacks::deadline();
 const bool tickIdle=tickRegistration.drain(until);
 const bool keyIdle=keyRegistration.drain(until);
 const bool receiptIdle=receiptRegistration.drain(until);
 const bool pauseIdle=pauseRegistration.drain(until);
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
 if(!keyIdle||!receiptIdle||!pauseIdle||!hudIdle)return false;
 const bool tickRemoved=tickRegistration.detach([&](vise_handle_t handle){
  return api->unregister_tick(api->ctx,handle)==VISE_OK;
 });
 const bool inputRemoved=unlisten(api);
 if(layout.suspended){layout.active=true;layout.suspended=false;}
 closePanel();
 const bool hudRemoved=!callbackDisplay||callbackDisplay->disconnect(api);
 return tickRemoved&&inputRemoved&&hudRemoved;
}

inline void Runtime::releaseShutdownInput() noexcept{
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

inline void Runtime::stopTickWork(bool detachHost) noexcept{
 releaseShutdownInput();
 live_hooks::stop(detachHost);
 if(rec)rec->stopping=true;
 if(session)session->stop=true;
 // Only the lifecycle controller or the last tick can reach this point.
 live.clearHost();
}

inline void Runtime::leaveTick() noexcept{
 ticking.clear(std::memory_order_release);
 // The host can finish shutdown before this tick exits. VISE owns cleanup
 // for those registrations, and the borrowed context may already be gone.
 if(deferredStop.exchange(false))stopTickWork(false);
}
}
