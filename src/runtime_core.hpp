#pragma once
#include "live.hpp"
#include "panel.hpp"
#include "presets.hpp"
#include "hotkey.hpp"
#include "bootstrap.hpp"
#include "calibration.hpp"
#include "overhead.hpp"
#include "runtime_collector.hpp"
#include "runtime_status_payload.hpp"

namespace lc {
struct Runtime {
 using Callbacks=ContextGate<Runtime>;
 enum CallbackRole {Tick,KeyCallback,Receipt,PauseEntry};
 ContextRegistration<Runtime,vise_handle_t,Tick> tickRegistration;
 ContextRegistration<Runtime,vise_handle_t,KeyCallback> keyRegistration;
 ContextRegistration<Runtime,vise_handle_t,Receipt> receiptRegistration;
 ContextRegistration<Runtime,vise_handle_t,PauseEntry> pauseRegistration;
 std::atomic_flag ticking{};
 std::atomic_bool stopping{},deferredStop{};
 const std::atomic_bool* startupCancelled{};
 bool cancelled()const noexcept{return startupCancelled&&startupCancelled->load();}
 bool isStopping()const noexcept{return stopping||cancelled();}
 Runtime()=default;
 Runtime(const vise_host_api_v1* api,const std::atomic_bool& cancellation)
  :startupCancelled(&cancellation),live(api){}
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
 void closeTrace() noexcept;
 void stopTrace() noexcept;
 overhead_probe::Probe overheadProbe;
 std::unique_ptr<calibration::Recorder> rec;
 bool audioActive{};
 U audioFrames{};
 U audioError{},audioDrops{},audioSaved{};
 void audio(bool down,bool local,bool valid);
 fs::path root;std::unique_ptr<Session> session;std::unique_ptr<Collector> probe;
 P began{},last{},lastFrame{},hide{},notify{},lostFrom{},lostTo{},wall{};
 U dropped{},errors{},lastMark{},displayError{};
 bool held{},panel{};
 std::atomic_bool pausePanelRequested{};
 vise_handle_t pauseEntryHandle{};
 bool pausePanel{};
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
 void receive(vise_str_view_t payload);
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
 void queueKey(uint32_t key,int32_t down,uint32_t mods);
 void listen(const vise_host_api_v1* api);
 bool unlisten(const vise_host_api_v1* api);
 bool disconnectCallbacks(const vise_host_api_v1* api);
 void releaseShutdownInput() noexcept;
 void stopTickWork(bool detachHost=true) noexcept;
 void leaveTick() noexcept;
 void configure();
 LayoutEditor layout;
 // Page selection survives temporary input release while waiting for the HUD.
 bool toolsOpen{},generalOpen{},appearanceOpen{};
 caption::presets::PresetStore presets{};
 std::filesystem::path presetsPath{};
 bool presetsOpen{};
 int presetPage{};
 unsigned presetRevision{};
 std::optional<menu::Lyrics3DGroup> lyrics3dPage;
 bool lyrics3dOriginalTarget{};
 std::array<std::array<int,4>,int(menu::Page::Presets)+1> panelScroll{};
 std::array<bool,menu::lyrics3dGroupLabels.size()> panelAdvanced{};
 uint64_t panelLayoutRevision{};
 int& scrollOffset(menu::Page page);
 bool advancedOpen(menu::Page page)const;
 int panelScrollLimit(menu::Page page)const;
 bool scrollTo(menu::Page page,int64_t offset);
 menu::Page panelPage()const;
 bool editingLayout()const{return layout.active&&!generalOpen;}
 template<class T>
 void setGeneralOption(T caption::DisplayConfig::*field,T LayoutEditor::Options::*draft,T value);
 void controls(bool local,bool down,unsigned modifiers=0);
 void togglePanel();
 void openPanel();
 void closePanel();
 void returnToPauseEntry();
 void begin(P now);
 MenuInput mouse;
 PanelActivity activity;
 bool recordClick{},captureClick{};
 void updatePreview();
 void beginEdit();
 void finishEdit(bool discard=false);
 caption::presets::CategoryPreset currentPresetSnapshot(int kind)const;
 bool saveContent();
 caption::Anchor resetAnchor()const;
 std::optional<decltype(live.thresholds)> levelsBefore;
 void flushLevels();
 void setLimit(int n,bool toggle=false,bool reset=false,bool dragging=false,bool toggleCategory=false);
 void pointer(const menu::Frame& f,float x,float y,bool button,P tickNow=0);
 void handleMouse(bool local,bool esc,P tickNow=0);
 menu::Model panelModel(std::string_view state);
 std::optional<BridgeStatus> lastStatus;
 bool statusChangedWhileHidden()const;
 unsigned audioState()const;
 void status(P now,const char* state);
 bool toggle(bool down,bool local);
 static bool supported(vise_target_image_info_v1 t);
 void tick();
 void process(P now,bool edge);
};
}
