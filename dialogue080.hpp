#pragma once

#include <windows.h>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "cue080.hpp"
#include <optional>
#include <string>
#include <string_view>
#include "vise.h"

// Game build 1.0.2.1, verified against the four VIper subtitle signatures.
// Script tick owns the game-facing state. Only handles owned by this bridge are removed.
class NativeDialogue {
    static constexpr uint32_t manager_rva = 0x0ab7eca0;
    static constexpr uint32_t next_id_rva = 0x06979778;
    static constexpr uint32_t init_rva = 0x02a91b50;
    static constexpr uint32_t add_rva = 0x01419460;
    static constexpr uint32_t remove_rva = 0x0116f130;
    static constexpr uint32_t max_groups = 256;
    static constexpr uint32_t max_display_categories = 5;
    static constexpr uint32_t max_display_ids = 256;
    static constexpr size_t group_size = 0x710;
    static constexpr size_t row_size = 0x70;
    static constexpr uint32_t max_pending = 20;

    using Init = void* (*)(void*, int32_t, int32_t, const char*, uint32_t, uint32_t);
    using Add = uint32_t (*)(uintptr_t, void*, uint8_t);
    using Remove = void (*)(uintptr_t, uint32_t, uint32_t);

    struct Owner {
        uintptr_t manager{};
        uint32_t id{};
        uint32_t next_id{};
        unsigned slot{};
        uint64_t token{};
        int64_t end_us{};
        int64_t last_removal{};
        bool retiring{};
        bool seen{};
        std::string text;
    };

    struct Snapshot {
        uintptr_t manager{};
        uint32_t pending{};
        uint32_t live{};
        uint32_t next_id{};
        uintptr_t own_active_record{};
        uintptr_t own_pending_record{};
        bool own_visible{};
        bool story_visible{};
        bool remove_queue_has_room{};
    };

    const vise_host_api_v1* host_;
    bool unavailable_{};
    uintptr_t base_{};
    std::optional<Owner> own_;

    void log(std::string_view message) const {
        host_->log(host_->ctx, VISE_LOG_INFO, {message.data(), message.size()});
    }

    static bool read(uintptr_t address, void* buffer, size_t length) {
        SIZE_T actual{};
        return address && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                                            buffer, length, &actual) && actual == length;
    }

    template <typename T> static bool read(uintptr_t address, T& value) {
        return read(address, &value, sizeof(value));
    }

    template <typename T, size_t N> static T field(const std::array<uint8_t, N>& bytes, size_t offset) {
        T result{};
        std::memcpy(&result, bytes.data() + offset, sizeof(result));
        return result;
    }

#ifdef LC_TEST
    friend struct FakeUI;
#endif
    bool bind() {
        if (base_) return true;
        if (unavailable_) return false;
        vise_target_image_info_v1 target{};
        target.size = sizeof(target);
        if (host_->target_image(host_->ctx, &target) == VISE_ERR_UNAVAILABLE) return false;
        if (!target.base_address) return false;
        const auto base = static_cast<uintptr_t>(target.base_address);
        const auto matches = [base](uint32_t rva, std::initializer_list<uint8_t> expected) {
            std::array<uint8_t, 32> bytes{};
            return read(base + rva, bytes.data(), expected.size()) &&
                std::memcmp(bytes.data(), expected.begin(), expected.size()) == 0;
        };
        if (target.coff_timestamp != 0x6af783d4 || target.image_size != 184995840 ||
            !matches(0x0116f102, {0x48,0x8b,0x0d,0x97,0xfb,0xa0,0x09,0x8b,0x50,0x10,0xe8}) ||
            !matches(init_rva, {0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x28,
                               0x8b,0xac,0x24,0x88,0x00,0x00,0x00,0x44,0x8b,0xbc,0x24,0x80}) ||
            !matches(add_rva, {0x56,0x57,0x48,0x83,0xec,0x28,0x48,0x89,0xd6,0x45,0x84,0xc0,0x74,0x0e}) ||
            !matches(0x0141947c, {0x8b,0x3d,0xf6,0x02,0x56,0x05,0x48,0x89,0xf2,0x8d,0x47,0x01}) ||
            !matches(remove_rva, {0x8b,0x41,0x6c,0x44,0x8b,0x49,0x68,0x44,0x39,0xc8,0x74,0x1c}) ||
            !matches(0x02aac54a, {0x48,0x8d,0x4c,0x01,0x20,0x89,0x51,0xf0,0xc5,0xf8,0x77,0xe8}) ||
            !matches(0x02aac930, {0x48,0x8d,0x41,0x08,0x48,0x89,0xce,0x48,0x83,0xc1,0x58}) ||
            !matches(0x02aac84a, {0x8d,0x48,0x01,0x89,0xc0,0xb2,0x01,0x89,0x4b,0x04,0x4c,0x89,0xf1,0x41,0x89,0x74,0x85,0x00})) {
            unavailable_ = true;
            log("Leonida Cue: unsupported subtitle manager signatures; disabled");
            return false;
        }
        base_ = base;
        log("Leonida Cue: dialogue manager signatures verified; native coexistence enabled");
        return true;
    }

    // Active subtitles are in a 16-entry-per-group hash table. Used control bytes contain a
    // seven-bit hash, and the ID is the first word of the 16-byte header in front of a record.
    static bool find_own_record(uintptr_t table, uint32_t groups, uint32_t id, uintptr_t& record) {
        uint32_t hash = id;
        hash = (hash ^ (hash >> 16)) * 0x85ebca6b;
        hash = (hash ^ (hash >> 13)) * 0xc2b2ae35;
        hash ^= hash >> 16;
        // Checking all groups also covers a moved or growing table without guessing its probe order.
        const uint32_t home = (hash >> 7) & (groups - 1);
        for (uint32_t offset = 0; offset < groups; ++offset) {
            const uintptr_t group = table + ((home + offset) & (groups - 1)) * group_size;
            std::array<uint8_t, 16> flags{};
            if (!read(group, flags)) return false;
            for (size_t index = 0; index < flags.size(); ++index) {
                if (flags[index] != (hash & 0x7f)) continue;
                uint32_t key{};
                const uintptr_t header = group + 0x10 + index * row_size;
                if (!read(header, key)) return false;
                if (key == id) { record = header + 0x10; return true; }
            }
        }
        return true;
    }

    bool inspect(Snapshot& state) const {
        uintptr_t manager{};
        std::array<uint8_t, 0x118> header{};
        if (!read(base_ + manager_rva, manager) || !read(manager, header)) return false;
        state.manager = manager;
        state.pending = field<uint32_t>(header, 0x114);
        state.live = field<uint32_t>(header, 0x5c);
        const auto groups = field<uint32_t>(header, 0x58);
        const auto table = field<uintptr_t>(header, 0x60);
        const auto remove_count = field<uint32_t>(header, 0x6c);
        const auto remove_limit = field<uint32_t>(header, 0x68);
        state.remove_queue_has_room = remove_count < remove_limit && remove_limit <= max_pending;
        const auto display_categories = field<uint32_t>(header, 0x4);
        if (state.pending > max_pending || groups > max_groups || (groups & (groups - 1)) ||
            state.live > groups * 16 || (state.live && !table) ||
            display_categories > max_display_categories ||
            !read(base_ + next_id_rva, state.next_id)) return false;

        // The renderer builds this manager's five category vectors immediately before
        // selecting native subtitles. Hash-table entries and pending count alone do not
        // mean a story line is visible, so only IDs in these vectors have priority.
        for (uint32_t category = 0; category < display_categories; ++category) {
            const uintptr_t vector = manager + 0x08 + category * 0x10;
            uint32_t capacity{}, count{};
            uintptr_t ids{};
            if (!read(vector, capacity) || !read(vector + 4, count) || !read(vector + 8, ids) ||
                count > capacity || count > max_display_ids || (count && !ids)) return false;
            std::array<uint32_t, max_display_ids> displayed{};
            if (count && !read(ids, displayed.data(), count * sizeof(uint32_t))) return false;
            for (uint32_t i = 0; i < count; ++i) {
                if (own_ && manager == own_->manager && displayed[i] == own_->id)
                    state.own_visible = true;
                else state.story_visible = true;
            }
        }
        if (own_ && manager == own_->manager) {
            for (uint32_t i = 0; i < state.pending; ++i) {
                const uintptr_t queued = manager + 0x120 + i * row_size;
                uint32_t id{};
                if (!read(queued, id)) return false;
                if (id == own_->id) { state.own_pending_record = queued + 0x10; break; }
            }
            if (state.live && !find_own_record(table, groups, own_->id, state.own_active_record)) return false;
        }
        std::array<uint8_t, 0x118> checked{};
        uint32_t checked_id{};
        uintptr_t checked_manager{};
        if (!read(manager, checked) || !read(base_ + next_id_rva, checked_id) ||
            !read(base_ + manager_rva, checked_manager) || manager != checked_manager ||
            state.next_id != checked_id || state.pending != field<uint32_t>(checked, 0x114) ||
            state.live != field<uint32_t>(checked, 0x5c) || table != field<uintptr_t>(checked, 0x60) ||
            groups != field<uint32_t>(checked, 0x58) ||
            display_categories != field<uint32_t>(checked, 0x4) ||
            std::memcmp(header.data() + 8, checked.data() + 8, display_categories * 0x10) != 0) return false;
        return true;
    }

    static bool game_add(uintptr_t base, uintptr_t manager, const char* text, int32_t ms, uint32_t& id) {
        // The constructor allocates the record's text; Add takes ownership even if it declines a line.
        alignas(16) uint8_t record[96]{};
        __try {
            reinterpret_cast<Init>(base + init_rva)(record, 7, ms, text, 0, 0xb5ee7624);
            const uint32_t mode = 1;
            const uint32_t flags = 0x4200;
            std::memcpy(record + 0x3c, &mode, sizeof(mode));
            std::memcpy(record + 0x4c, &flags, sizeof(flags));
            id = reinterpret_cast<Add>(base + add_rva)(manager, record, 1);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    static bool game_remove(uintptr_t base, uintptr_t manager, uint32_t id) {
        __try {
            reinterpret_cast<Remove>(base + remove_rva)(manager, id, 0);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    void remove_ours(const Snapshot& state, int64_t now) {
        if (!own_ || state.manager != own_->manager || !state.remove_queue_has_room ||
            (own_->last_removal && now - own_->last_removal < 60000)) return;
        const auto record = state.own_active_record ? state.own_active_record : state.own_pending_record;
        if (record_text(record, own_->text) != TextCheck::match) return;
        #ifdef LC_TEST
        own_->last_removal=now;
        return;
#endif
        if (game_remove(base_, state.manager, own_->id)) {
            own_->last_removal = now;
            char message[100]{};
            sprintf_s(message, "Leonida Cue: removed owned id=%u", own_->id);
            log(message);
        }
        else {
            unavailable_ = true;
            log("Leonida Cue: remove fault; disabled");
        }
    }

    enum class TextCheck { unknown, match, different };

    static TextCheck record_text(uintptr_t record, std::string_view expected) {
        // The native queue stores the decoded UTF-8 in the game's own string object.
        std::array<uint8_t, 16> string{};
        std::array<char, 1000> bytes{};
        if (!record || !read(record + 0x10, string)) return TextCheck::unknown;
        if (string[15] & 0x80) {
            const size_t size = string[15] & 0x7f;
            if (size > 14) return TextCheck::unknown;
            return std::string_view(reinterpret_cast<const char*>(string.data()), size) == expected
                ? TextCheck::match : TextCheck::different;
        }
        const auto size = field<uint16_t>(string, 8);
        const auto data = field<uintptr_t>(string, 0);
        if (!size || size >= bytes.size() || !read(data, bytes.data(), size)) return TextCheck::unknown;
        return std::string_view(bytes.data(), size) == expected ? TextCheck::match : TextCheck::different;
    }

    cue080::Choice submitted;
    uint64_t lastError{};
public:
    struct Ticket {
        cue080::Choice line;
        bool done{},blocked{},waiting{};
    };
    explicit NativeDialogue(const vise_host_api_v1* host):host_(host){}
    void tick(std::vector<Ticket*>& options,cue080::Trace& trace){
        if(unavailable_)return;
        bool first=!base_;
        if(!bind()){if(unavailable_)trace.event("signature_error");return;}
        if(first)trace.event("manager_bound");
        if(!own_&&options.empty())return;
        Snapshot s;
        if(!inspect(s)){
            if(!lastError||trace.now-lastError>=1000){trace.event("unstable_manager");lastError=trace.now;}
            return;
        }
        if(own_&&s.manager!=own_->manager){trace.event("reset",submitted,own_->id);own_.reset();}
        bool native=s.story_visible||s.pending>unsigned(s.own_pending_record!=0);
        voice::Lines originals;
        if(native&&std::any_of(options.begin(),options.end(),[](auto p){
            return !p->done&&p->line.kind>=2;
        })){
            std::unordered_set<uint32_t> ours;
            if(own_)ours.insert(own_->id);
            voice::inspect(base_,[](uint64_t a,auto& v){return read(a,v);},ours,&originals);
        }
        Ticket* best=nullptr;
        for(auto p:options){
            auto& c=p->line;
            if(native){
                if(!p->blocked)trace.event("native_priority",c);
                p->blocked=true;
                if(c.kind<2)p->done=true;
                else if(!p->done&&originals.contains(c.plain)){
                    trace.event("native_same_text",c);p->done=true;
                }
                continue;
            }
            if(!p->done&&(!best||c.kind<best->line.kind||
                 (c.kind==best->line.kind&&c.token<best->line.token)))best=p;
        }
        for(auto p:options)if(!native&&p!=best&&!p->done&&!p->waiting){
            trace.event("other_cue_priority",p->line);p->waiting=true;
        }
        auto now=int64_t(trace.now)*1000;
        if(own_){
            auto& o=*own_;
            bool same=best&&best->line.token==o.token;
            if(!o.seen&&s.own_visible&&s.own_active_record){
                auto check=record_text(s.own_active_record,o.text);
                if(check==TextCheck::match){
                    trace.event("visible",submitted,o.id);o.seen=true;
                }else if(check==TextCheck::different){
                    trace.event("text_mismatch",submitted,o.id);own_.reset();return;
                }
            }
            if(!same||now>=o.end_us)o.retiring=true;
            if(!same&&o.slot<2){
                for(auto p:options)if(p->line.token==o.token)p->done=true;
            }
            if(same&&now>=o.end_us)best->done=true;
            if(s.own_active_record||s.own_pending_record){
                if(o.retiring){
                    remove_ours(s,now);
                    if(unavailable_)trace.event("remove_fault",submitted,o.id);
                }
                return;
            }
            trace.event(o.seen?"retired":"not_confirmed",submitted,o.id);
            if(same&&!o.retiring)best->done=true;
            own_.reset();
        }
        if(!best||best->done||s.pending||!s.remove_queue_has_room)return;
        auto& c=best->line;
        uint32_t next{},queued{},id{};
        uintptr_t manager{};
        if(!read(base_+next_id_rva,next)||next!=s.next_id||
           !read(base_+manager_rva,manager)||manager!=s.manager||
           !read(manager+0x114,queued)||queued)return;
        auto ms=c.end-c.position;
        if(ms<30){best->done=true;trace.event("too_late",c);return;}
#ifdef LC_TEST
        id=next;
#else
        if(!game_add(base_,manager,c.text.c_str(),ms,id)){
            unavailable_=true;trace.event("add_fault",c);return;
        }
#endif
        submitted=c;
        own_.emplace(Owner{manager,id,id+1u,c.kind,c.token,now+1000LL*ms,0,false,false,c.text});
        trace.event("submitted",c,id,ms);
    }
};
