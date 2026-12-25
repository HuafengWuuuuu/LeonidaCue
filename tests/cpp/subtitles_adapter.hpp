#pragma once
#ifndef LC_TEST
#error Subtitle tests require LC_TEST in both translation units
#endif
#include "live.hpp"
#include "bootstrap.hpp"

namespace lc {struct Runtime;}

namespace subtitles_test {
void setHost(const vise_host_api_v1* api) noexcept;
vise_str_view_t view(std::string_view text);

// Each scope owns one real Runtime. Keep catalog startup, ticking and
// notification receipts on that instance, with no separate test state.
class Harness {
    std::unique_ptr<lc::Runtime> runtime;
public:
    Harness();
    ~Harness();
    bool& testMode;
    const lc::fs::path& root;
    const lc::U& status;
    const bool& initialized;
    const std::string_view& targetState;
    int& npcLevel;

    void setTap(cue::EventTap* tap);
    void receipt(std::string_view message);
    void configure(const lc::fs::path& path);
    CaptionDisplay& display();
    void startCatalog();
    bool ready();
    bool loaded() const;
    std::wstring panelNote();
    void tick();
    bool hasSession() const;
    bool hasRecorder() const;
    bool hasTraceFile() const;
};
}
