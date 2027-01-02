#pragma once
#include "display_fields.hpp"
#include "fonts.hpp"
#include <array>
#include <atomic>
#include <cmath>
#include <cwchar>
#include <filesystem>
#include <optional>
#include <string>
#include <type_traits>
#include <windows.h>

namespace caption {
namespace display_fields {

struct IniWriter {
    static constexpr bool reading = false;
    std::wstring& text;
    std::wstring prefix{};

    IniWriter prefixed(const wchar_t* part) const { return {text, prefix + part}; }
    void put(const wchar_t* key, const std::wstring& value) const {
        text += prefix + key + L"=" + value + L"\r\n";
    }
    template<class T>
    void operator()(Number field, T value) const {
        if constexpr (std::is_floating_point_v<T>) {
            if (std::isnan(value)) return;
        }
        put(field.key, std::to_wstring(field.encode(value)));
    }
};

struct IniReader {
    static constexpr bool reading = true;
    const std::filesystem::path& file;
    const wchar_t* section;
    std::wstring prefix{};

    IniReader prefixed(const wchar_t* part) const { return {file, section, prefix + part}; }
    std::wstring string(const wchar_t* key) const {
        wchar_t value[128]{};
        const auto length = GetPrivateProfileStringW(section, (prefix + key).c_str(), L"",
                                                     value, DWORD(std::size(value)), file.c_str());
        return length < std::size(value) - 1 ? std::wstring(value, length) : std::wstring{};
    }
    static bool equal(const std::wstring& text, const wchar_t* value) {
        return _wcsicmp(text.c_str(), value) == 0;
    }
    std::optional<long long> integer(const wchar_t* key) const {
        const auto value = string(key);
        wchar_t* end{};
        const auto parsed = std::wcstoll(value.c_str(), &end, 10);
        if (end == value.c_str() || *end) return std::nullopt;
        return parsed;
    }
    template<class T>
    void operator()(Number field, T& value) const {
        if (const auto current = integer(field.key)) value = field.decode<T>(*current);
    }
};

} // namespace display_fields

struct DisplayConfig {
    Layout anchors=caption::defaults; // script thread only
    bool showSpeaker=true;
    int showTitle=display_fields::musicModeDefault,showNotes=display_fields::musicModeDefault;
    bool smoothMotion=true;
    int supersample=1;
    std::array<bool,4> categories{true,true,true,true};
    std::array<bool,3> labels{true,true,true};
    bool enabled(unsigned kind)const{return kind<categories.size()&&categories[kind];}
    bool speaker(unsigned kind)const{return kind==3||(kind<labels.size()&&showSpeaker&&labels[kind]);}

    bool save() const {
        if(path.empty())return false;
        std::wstring text = std::wstring(L"[") + display_fields::displaySection + L"]\r\n";
        displayFields(display_fields::IniWriter{text}, *this);
        text += std::wstring(L"\r\n[") + display_fields::lyricsSection + L"]\r\n";
        const display_fields::IniWriter lyrics{text};
        display_fields::lyrics(lyrics, lyrics, anchors[3]);
        return writeConfig(path,text);
    }

    static bool writeConfig(const std::filesystem::path& path,const std::wstring& text,bool utf16=false){
        std::string data;
        if(utf16){
            data.reserve(2+text.size()*2);
            data.append("\xff\xfe",2);
            for(auto ch:text){
                data.push_back(static_cast<char>(ch&0xff));
                data.push_back(static_cast<char>(ch>>8));
            }
        }else{
            for(auto ch:text)data.push_back(static_cast<char>(ch)); // ASCII keys and numbers only
        }
        static std::atomic<unsigned long long> serial{};
        const auto prefix=path.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+
            L"."+std::to_wstring(GetTickCount64())+L".";
        std::wstring temp;
        HANDLE f=INVALID_HANDLE_VALUE;
        // CREATE_NEW reserves the name without opening or deleting a stale file.
        for(int attempt=0;attempt<16;++attempt){
            temp=prefix+std::to_wstring(serial.fetch_add(1,std::memory_order_relaxed))+L".tmp";
            f=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(f!=INVALID_HANDLE_VALUE)break;
            const auto error=GetLastError();
            if(error!=ERROR_FILE_EXISTS&&error!=ERROR_ALREADY_EXISTS&&error!=ERROR_SHARING_VIOLATION)return false;
        }
        if(f==INVALID_HANDLE_VALUE)return false;
        DWORD count{};
        bool ok=WriteFile(f,data.data(),DWORD(data.size()),&count,nullptr)&&count==data.size()&&FlushFileBuffers(f);
        CloseHandle(f);
        if(ok&&MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
        DeleteFileW(temp.c_str());return false;
    }
protected:
    std::filesystem::path path;

    void readConfig(const Fonts& fonts) {
        // Re-read from model defaults so removed keys do not retain old values.
        anchors = caption::defaults;
        categories = {true, true, true, true};
        labels = {true, true, true};
        showTitle = showNotes = display_fields::musicModeDefault;
        supersample = 1;
        showSpeaker = smoothMotion = true;
        displayFields(display_fields::IniReader{path, display_fields::displaySection}, *this);
        const display_fields::IniReader lyrics{path, display_fields::lyricsSection};
        display_fields::lyrics(lyrics, lyrics, anchors[3]);
        for (auto& anchor : anchors) fonts.select(anchor.type, anchor.type.slot);
        auto& type = anchors[3].lyrics3dStyle.type;
        fonts.select(type, type.slot);
    }

private:
    template<class IO, class Config>
    static void displayFields(const IO& io, Config& cfg) {
        using namespace display_fields;
        bool oldFontSlots = false;
        if constexpr (IO::reading) oldFontSlots = !IO::equal(io.string(fontSlotsKey), currentFontSlots);
        for (int i = 0; i < int(display_fields::categories.size()); ++i) {
            const auto* name = display_fields::categories[i];
            const auto fields = io.prefixed(name);
            category(io, name, fields, i, cfg.anchors[i], true, oldFontSlots);
            fields(visible, cfg.categories[i]);
            if (i < 3) fields(display_fields::speaker, cfg.labels[i]);
        }
        if constexpr (!IO::reading) io.put(fontSlotsKey, currentFontSlots);
        io(display_fields::showTitle.named(L"MusicTitle"), cfg.showTitle);
        io(display_fields::showNotes.named(L"MusicNotes"), cfg.showNotes);
        io(display_fields::smoothMotion, cfg.smoothMotion);
        io(display_fields::supersample, cfg.supersample);
        io(display_fields::showSpeaker, cfg.showSpeaker);
    }
};
}
