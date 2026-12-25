#define LC_TEST
#include "bridge.cpp"
#include "subtitles_adapter.hpp"

namespace subtitles_test {
void setHost(const vise_host_api_v1* api) noexcept {lc::host=api;}
vise_str_view_t view(std::string_view text){return lc::sv(text);}

Harness::Harness()
    :runtime(std::make_unique<lc::Runtime>()),testMode(runtime->testMode),
     root(runtime->root),status(runtime->bootstrap.status),initialized(runtime->live.initialized),
     targetState(runtime->targetState),npcLevel(runtime->live.levels[1]){}
Harness::~Harness()=default;

void Harness::setTap(cue::EventTap* tap){runtime->live.trace.tap=tap;}
void Harness::receipt(std::string_view message){
    using Callbacks=lc::Runtime::Callbacks;
    void* user=Callbacks::start(*runtime,lc::Runtime::Receipt);
    lc::Runtime::receipt(user,{},lc::sv(message));
    Callbacks::close(user);
    Callbacks::retire(user);
}
void Harness::configure(const lc::fs::path& path){
    runtime->root=path;
    runtime->configure();
}
CaptionDisplay& Harness::display(){return runtime->live.ui->display;}
void Harness::startCatalog(){runtime->bootstrap.start(root,runtime->live.catalog);}
bool Harness::ready(){return runtime->bootstrap.ready();}
bool Harness::loaded() const{return runtime->live.catalog.loaded();}
std::wstring Harness::panelNote(){
    runtime->panel=true;
    auto text=runtime->panelModel("ready").note;
    runtime->panel=false;
    return text;
}
void Harness::tick(){runtime->tick();}
bool Harness::hasSession() const{return bool(runtime->session);}
bool Harness::hasRecorder() const{return bool(runtime->rec);}
bool Harness::hasTraceFile() const{return bool(runtime->live.trace.f);}
}
