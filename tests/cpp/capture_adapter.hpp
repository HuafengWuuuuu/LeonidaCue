#pragma once
#include "capture_io.hpp"
#include "hotkey.hpp"
#include <vise.h>
#include <memory>

namespace lc {
struct Collector;
struct Runtime;
}

namespace capture_test {
vise_str_view_t sv(std::string_view text);

class ScopedHost {
    const vise_host_api_v1* previous;
public:
    explicit ScopedHost(const vise_host_api_v1& api);
    ~ScopedHost();
    ScopedHost(const ScopedHost&)=delete;
    ScopedHost& operator=(const ScopedHost&)=delete;
};

class ConversationProbe {
    std::unique_ptr<lc::Collector> collector;
public:
    ConversationProbe(lc::FrameData& page, lc::P base);
    ~ConversationProbe();
    void read();
};

// Keep the bridge's private state in the adapter translation unit.
class CaptureRuntime {
    std::unique_ptr<lc::Runtime> runtime;
public:
    CaptureRuntime();
    ~CaptureRuntime();
    bool toggle(bool down, bool local);
    static bool supported(vise_target_image_info_v1 target);
    void configure(const std::filesystem::path& root);
    bool testMode() const;
    void enableTestMode();
    void audio(bool down, bool local, bool valid);
    bool recording() const;
    bool probing() const;
    void begin(lc::P now);
    void process(lc::P now, bool edge);
    lc::Session* session() const;
    void setLimit(int db);
    void status(lc::P now, const char* state);

    void loadHotkey(const std::filesystem::path& file);
    const lc::PanelHotkey& hotkey() const;
    void listen(const vise_host_api_v1* api);
    void unlisten(const vise_host_api_v1* api);
    void ageKeys(unsigned ms);
    void controls(bool local, bool down, unsigned modifiers=0);
    bool panel() const;
    void showPanel();
};
}
