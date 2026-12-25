#include "layout_stubs.hpp"
#include "bridge.cpp"
#include "layout_adapter.hpp" // Ends the Win32 substitutions after the bridge.

namespace layout_test {
void setHost(const vise_host_api_v1* host) noexcept {lc::host=host;}

Panel::Panel()
    :runtime(std::make_unique<lc::Runtime>()),
     mouse(runtime->mouse),layout(runtime->layout),
     panel(runtime->panel),toolsOpen(runtime->toolsOpen),
     recordClick(runtime->recordClick),captureClick(runtime->captureClick),testMode(runtime->testMode),
     audioError(runtime->audioError),selected(runtime->live.selected),thresholds(runtime->live.thresholds){}
Panel::~Panel()=default;

CaptionDisplay& Panel::configure(const lc::fs::path& root){
    runtime->root=root;
    runtime->configure();
    return runtime->live.ui->display;
}
void Panel::controls(bool local,bool down){runtime->controls(local,down);}
void Panel::togglePanel(){runtime->togglePanel();}
void Panel::handleMouse(bool local,bool esc){runtime->handleMouse(local,esc);}
void Panel::pointer(const menu::Frame& frame,float x,float y,bool down){runtime->pointer(frame,x,y,down);}
menu::Model Panel::panelModel(std::string_view state){return runtime->panelModel(state);}
void Panel::status(lc::P now,const char* state){runtime->status(now,state);}
void Panel::setTap(cue::EventTap* tap){runtime->live.trace.tap=tap;}
bool Panel::hasRecorder() const{return bool(runtime->rec);}
bool Panel::hasSession() const{return bool(runtime->session);}
void Panel::setTraceTime(lc::P now){runtime->live.trace.now=now;}
void Panel::recoverReadMiss(lc::Live::Source& source,std::vector<lc::Live::Ticket*>& options){
    runtime->live.recoverReadMiss(source,options);
}
}
