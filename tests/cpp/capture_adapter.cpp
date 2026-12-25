// The capture fixture links this object once, without a separate bridge.obj.
#include "bridge.cpp"
#include "capture_adapter.hpp"

namespace capture_test {
vise_str_view_t sv(std::string_view text){return lc::sv(text);}

ScopedHost::ScopedHost(const vise_host_api_v1& api):previous(lc::host){lc::host=&api;}
ScopedHost::~ScopedHost(){lc::host=previous;}

ConversationProbe::ConversationProbe(lc::FrameData& page, lc::P base)
    :collector(std::make_unique<lc::Collector>()){
    collector->page=&page;
    collector->domain=lc::Peds;
    collector->deadline=lc::us()+500000;
    collector->base=base;
    collector->player={1,0};
}
ConversationProbe::~ConversationProbe()=default;
void ConversationProbe::read(){collector->conversationPairs();}

CaptureRuntime::CaptureRuntime():runtime(std::make_unique<lc::Runtime>()){}
CaptureRuntime::~CaptureRuntime()=default;
bool CaptureRuntime::toggle(bool down, bool local){return runtime->toggle(down,local);}
bool CaptureRuntime::supported(vise_target_image_info_v1 target){return lc::Runtime::supported(target);}
void CaptureRuntime::configure(const std::filesystem::path& root){
    runtime->root=root;
    runtime->configure();
}
bool CaptureRuntime::testMode() const{return runtime->testMode;}
void CaptureRuntime::enableTestMode(){runtime->testMode=true;}
void CaptureRuntime::audio(bool down, bool local, bool valid){runtime->audio(down,local,valid);}
bool CaptureRuntime::recording() const{return bool(runtime->rec);}
bool CaptureRuntime::probing() const{return bool(runtime->probe);}
void CaptureRuntime::begin(lc::P now){runtime->begin(now);}
void CaptureRuntime::process(lc::P now, bool edge){runtime->process(now,edge);}
lc::Session* CaptureRuntime::session() const{return runtime->session.get();}
void CaptureRuntime::setLimit(int db){runtime->setLimit(db);}
void CaptureRuntime::status(lc::P now, const char* state){runtime->status(now,state);}

void CaptureRuntime::loadHotkey(const std::filesystem::path& file){runtime->hotkey=lc::PanelHotkey::load(file);}
const lc::PanelHotkey& CaptureRuntime::hotkey() const{return runtime->hotkey;}
void CaptureRuntime::listen(const vise_host_api_v1* api){runtime->listen(api);}
void CaptureRuntime::unlisten(const vise_host_api_v1* api){runtime->unlisten(api);}
void CaptureRuntime::ageKeys(unsigned ms){
    std::lock_guard lock(runtime->keyMutex);
    for(unsigned i=0;i<runtime->keyCount.load();++i)runtime->keys[i].time-=ms;
}
void CaptureRuntime::controls(bool local, bool down, unsigned modifiers){runtime->controls(local,down,modifiers);}
bool CaptureRuntime::panel() const{return runtime->panel;}
void CaptureRuntime::showPanel(){runtime->panel=true;}
}
