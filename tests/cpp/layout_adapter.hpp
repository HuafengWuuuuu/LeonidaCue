#pragma once
#include "layout_stubs.hpp"
#include "live.hpp"
#include "panel.hpp"
#undef SetWindowsHookExW
#undef GetRawInputData
#undef GetClipCursor
#undef GetForegroundWindow

namespace lc {struct Runtime;}

namespace layout_test {
void setHost(const vise_host_api_v1* host) noexcept;

// Bind the fixture to the real panel state without exposing Runtime or
// taking ownership of its session, recorder or HUD callbacks.
class Panel {
    std::unique_ptr<lc::Runtime> runtime;
public:
    Panel();
    ~Panel();
    lc::MenuInput& mouse;
    const lc::LayoutEditor& layout;
    const bool &panel,&toolsOpen;
    bool &recordClick,&captureClick,&testMode;
    lc::U &audioError,&selected;
    decltype(lc::Live::thresholds)& thresholds;

    CaptionDisplay& configure(const lc::fs::path& root);
    void controls(bool local,bool down);
    void togglePanel();
    void handleMouse(bool local,bool esc);
    void pointer(const menu::Frame& frame,float x,float y,bool down);
    menu::Model panelModel(std::string_view state);
    void status(lc::P now,const char* state);
    void setTap(cue::EventTap* tap);
    bool hasRecorder() const;
    bool hasSession() const;
    void setTraceTime(lc::P now);
    void recoverReadMiss(lc::Live::Source& source,std::vector<lc::Live::Ticket*>& options);
};
}
