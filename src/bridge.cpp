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

}
#include "runtime_callbacks.hpp"
#include "runtime_diagnostics.hpp"
#include "runtime_panel.hpp"
#include "runtime_status.hpp"
#include "runtime_tick.hpp"
namespace lc {
enum class PluginState {Idle,Starting,Running,Stopping,Retained};
struct PluginLifecycle {
 std::mutex mutex;
 std::atomic<PluginState> state{PluginState::Idle};
 // Identity checked by shutdown under mutex. The runtime borrows the table.
 const vise_host_api_v1* identity{};
 std::atomic_bool startupCancelled{};
 // A retained runtime may still have callbacks unwinding after shutdown.
 Runtime* runtime{};
};
static PluginLifecycle plugin;
#ifdef LC_TEST
[[maybe_unused]] static Runtime*& rt=plugin.runtime; // Existing probe adapters.
#endif
// Existing offline adapters include this TU and supply a fixture host.
[[maybe_unused]] static const vise_host_api_v1* host;
const vise_host_api_v1* liveHost() noexcept{
 return plugin.runtime?plugin.runtime->live.hostApi():host;
}
static void VISE_CALL sample(void* user,double) noexcept try{
 // Some hosts call back during registration, before startup has committed.
 if(plugin.state!=PluginState::Running)return;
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
static void finishShutdown(const vise_host_api_v1* api){
 bool safe=false;
 try{safe=!plugin.runtime||plugin.runtime->disconnectCallbacks(api);}catch(...){}
 if(plugin.runtime)plugin.runtime->stopTrace();
 if(safe){delete plugin.runtime;plugin.runtime=nullptr;}
 std::lock_guard lock(plugin.mutex);
 plugin.identity=nullptr;
 plugin.state=safe?PluginState::Idle:PluginState::Retained;
}
}
VISE_PLUGIN_ENTRY(const vise_host_api_v1* api,vise_plugin_info_v1* info) try{
 using namespace lc;
 if(!info||!compatibleHost(api)||!api->target_image||!api->emit_event||!api->register_tick||!api->unregister_tick||!api->invoke_native)return VISE_ERR_UNAVAILABLE;
 // Match the installer's VISE root even if the game executable lives elsewhere.
 wchar_t name[32768];auto n=GetModuleFileNameW(GetModuleHandleW(L"vise_core.dll"),name,32768);
 if(!n||n>=32768)return VISE_ERR_INTERNAL;
 {
  std::lock_guard lock(plugin.mutex);
  if(plugin.state!=PluginState::Idle)return VISE_ERR_UNAVAILABLE;
  plugin.state=PluginState::Starting;
  plugin.identity=api;
  plugin.startupCancelled=false;
 }
 auto result=VISE_ERR_INTERNAL;
 try{
  // A host callback can be paused before its first instruction, even if
  // the slot later drains. Keep callback code and its registry mapped.
  HMODULE pinned{};
  if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
       reinterpret_cast<LPCWSTR>(&sample),&pinned)){
   plugin.runtime=new Runtime(api,plugin.startupCancelled);
   plugin.runtime->root=fs::path(name).parent_path();
   auto length=GetModuleFileNameW(pinned,name,32768);
   if(length&&length<32768)plugin.runtime->bootstrap.packageDirectory=packageDataDirectory(fs::path(name));
   plugin.runtime->configure();
   *info={sizeof(*info),VISE_ABI_MAJOR,requiredMinor,sv("Leonida Audio Bridge"),sv(bridgeVersion),sv("Leonida")};
   if(!plugin.startupCancelled)plugin.runtime->callbackDisplay->connect(api);
   if(!plugin.startupCancelled&&plugin.runtime->tickRegistration.attach(*plugin.runtime,[&](void* user,vise_handle_t* handle){
    if(plugin.startupCancelled)return false;
    result=api->register_tick(api->ctx,sample,user,handle);
    return result==VISE_OK;
   }))plugin.runtime->listen(api);
   else if(result==VISE_OK)result=VISE_ERR_INTERNAL;
  }
 }catch(...){result=VISE_ERR_INTERNAL;}
 bool cancelled;
 {
  std::lock_guard lock(plugin.mutex);
  cancelled=plugin.startupCancelled;
  if(result==VISE_OK&&!cancelled){plugin.state=PluginState::Running;return result;}
  plugin.state=PluginState::Stopping;
 }
 finishShutdown(api);
 return cancelled?VISE_ERR_UNAVAILABLE:result;
}catch(...){return VISE_ERR_INTERNAL;}
VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* api) try{
 using namespace lc;
 {
  std::lock_guard lock(plugin.mutex);
  if(api!=plugin.identity)return;
  if(plugin.state==PluginState::Starting){plugin.startupCancelled=true;return;}
  if(plugin.state!=PluginState::Running)return;
  plugin.state=PluginState::Stopping;
 }
 finishShutdown(api);
}catch(...){}
