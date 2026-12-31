#pragma once

#include "game_offsets.hpp"
#include "dialogue_policy.hpp"
#include "live_pool.hpp"
#include "native_priority.hpp"
#include "vise.h"
#include <type_traits>

#ifdef LC_TEST
struct FakeUI;
#endif

namespace dialogue {

// Game build 1.0.2.1, verified against the four VIper subtitle signatures.
// Script tick owns the game-facing state. Only handles owned by this bridge are removed.
class NativeOutput {
    static constexpr uint32_t manager_rva = game_offsets::subtitle::manager;
    static constexpr uint32_t next_id_rva = game_offsets::subtitle::next_id;
    static constexpr uint32_t init_rva = game_offsets::subtitle::init;
    static constexpr uint32_t add_rva = game_offsets::subtitle::add;
    static constexpr uint32_t remove_rva = game_offsets::subtitle::remove;
    static constexpr uint32_t max_groups = 256;
    static constexpr uint32_t max_display_categories = 5;
    static constexpr uint32_t max_display_ids = 256;
    static constexpr size_t group_size = game_offsets::subtitle::group_stride;
    static constexpr size_t row_size = game_offsets::subtitle::row_stride;
    static constexpr uint32_t max_pending = 20;
    static constexpr uint64_t retryDelayMs = 250;

    using Init = void* (*)(void*, int32_t, int32_t, const char*, uint32_t, uint32_t);
    using Add = uint32_t (*)(uintptr_t, void*, uint8_t);
    using Remove = void (*)(uintptr_t, uint32_t, uint32_t);

    struct Owner {
        uintptr_t manager{};
        uint32_t id{};
        int64_t end_us{};
        int64_t last_removal{};
        bool retiring{};
        bool seen{};
        uint64_t missing_since_us{};
        std::string text;
        uintptr_t activeTextStorage{};
    };

    struct TrackedHandle {
        uintptr_t manager{};
        uint32_t id{};
        uint64_t until{};
        std::string text;
        uintptr_t activeTextStorage{};
    };

    static constexpr size_t max_retiring = 16;

public:
    struct Snapshot {
        uintptr_t manager{};
        uint32_t pending{};
        uint32_t live{};
        uint32_t next_id{};
        uintptr_t own_active_record{};
        uintptr_t own_pending_record{};
        uint32_t own_pending_count{};
        bool own_visible{};
        bool own_text_mismatch{};
        uintptr_t own_active_text_storage{};
        bool story_unknown{};
        bool preview_visible{};
        bool preview_reused{};
        uintptr_t preview_active_text_storage{};
        bool story_visible{};
        bool remove_queue_has_room{};
        std::array<uint32_t, max_retiring> verified_retiring{};
        uint32_t verified_retiring_count{};
        std::array<uint32_t, max_retiring> reused_retiring{};
        uint32_t reused_retiring_count{};
    };

private:
    const vise_host_api_v1* host_;
    bool unavailable_{};
    uintptr_t base_{};
    std::optional<Owner> own_;
    std::optional<TrackedHandle> preview_;
    std::vector<TrackedHandle> retiring_;
    uint64_t retryAfterMs{};

    void log(std::string_view message) const {
        if (host_ && host_->log) host_->log(host_->ctx, VISE_LOG_INFO, {message.data(), message.size()});
    }

    using Bucket = lc::live_pool::Bucket;
    template <Bucket bucket = Bucket::NativeOutput>
    static bool read(uintptr_t address, void* buffer, size_t length) {
        return address && lc::live_pool::rpm<bucket>(address, buffer, length);
    }

    template <Bucket bucket = Bucket::NativeOutput, typename T>
    static bool read(uintptr_t address, T& value) {
        return read<bucket>(address, &value, sizeof(value));
    }

    struct OriginalReader {
        uintptr_t managerSlot, manager;

        template <class T> bool operator()(uintptr_t address, T& value) const {
            if constexpr (std::is_same_v<T, voice::B>) return read<Bucket::StringRead>(address, value);
            else if constexpr (std::is_same_v<T, uintptr_t>)
                return read(address, value) && (address != managerSlot || value == manager);
            else return read(address, value);
        }

        bool operator()(uintptr_t address, char* buffer, size_t length) const {
            return read<Bucket::StringRead>(address, buffer, length);
        }
    };

    template <typename T, size_t N> static T field(const std::array<uint8_t, N>& bytes, size_t offset) {
        T result{};
        std::memcpy(&result, bytes.data() + offset, sizeof(result));
        return result;
    }

#ifdef LC_TEST
    friend struct ::FakeUI;
    // Substitute only the game calls so offline faults still cross the SEH boundary.
    Add testAdd_{};
    Remove testRemove_{};
#endif
    bool bind() {
        if (base_) return true;
        if (!host_||!host_->target_image) return false;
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
        if (target.coff_timestamp != game_offsets::image::coff_timestamp || target.image_size < game_offsets::image::min_size || target.image_size > game_offsets::image::max_size ||
            !matches(game_offsets::subtitle::manager_reference, {0x48,0x8b,0x0d,0x97,0xfb,0xa0,0x09,0x8b,0x50,0x10,0xe8}) ||
            !matches(init_rva, {0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x28,
                               0x8b,0xac,0x24,0x88,0x00,0x00,0x00,0x44,0x8b,0xbc,0x24,0x80}) ||
            !matches(add_rva, {0x56,0x57,0x48,0x83,0xec,0x28,0x48,0x89,0xd6,0x45,0x84,0xc0,0x74,0x0e}) ||
            !matches(game_offsets::subtitle::next_id_reference, {0x8b,0x3d,0xf6,0x02,0x56,0x05,0x48,0x89,0xf2,0x8d,0x47,0x01}) ||
            !matches(remove_rva, {0x8b,0x41,0x6c,0x44,0x8b,0x49,0x68,0x44,0x39,0xc8,0x74,0x1c}) ||
            !matches(game_offsets::subtitle::record_check, {0x48,0x8d,0x4c,0x01,0x20,0x89,0x51,0xf0,0xc5,0xf8,0x77,0xe8}) ||
            !matches(game_offsets::subtitle::category_check, {0x48,0x8d,0x41,0x08,0x48,0x89,0xce,0x48,0x83,0xc1,0x58}) ||
            !matches(game_offsets::subtitle::queue_check, {0x8d,0x48,0x01,0x89,0xc0,0xb2,0x01,0x89,0x4b,0x04,0x4c,0x89,0xf1,0x41,0x89,0x74,0x85,0x00})) {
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
            std::array<uint8_t, game_offsets::subtitle::group_control_bytes> flags{};
            if (!read(group, flags)) return false;
            for (size_t index = 0; index < flags.size(); ++index) {
                if (flags[index] != (hash & 0x7f)) continue;
                uint32_t key{};
                const uintptr_t header = group + game_offsets::subtitle::group_control_bytes + index * row_size;
                if (!read(header, key)) return false;
                if (key == id) { record = header + game_offsets::subtitle::record_header; return true; }
            }
        }
        return true;
    }

    static bool find_pending_record(uintptr_t manager, uint32_t pending, uint32_t id, uintptr_t& record) {
        for (uint32_t i = 0; i < pending; ++i) {
            const uintptr_t queued = manager + game_offsets::subtitle::pending_rows + i * row_size;
            uint32_t queuedId{};
            if (!read(queued, queuedId)) return false;
            if (queuedId == id) { record = queued + game_offsets::subtitle::record_header; return true; }
        }
        return true;
    }

    enum class TrackedIdentity { ours, reused, unknown };

    static bool verify_tracked(uintptr_t manager, uint32_t pending, uint32_t live, uintptr_t table,
                               uint32_t groups, const TrackedHandle& tracked,
                               TrackedIdentity& identity, bool& inPending, bool& inActive,
                               uintptr_t& storage) {
        uintptr_t activeRec{}, pendingRec{};
        if (live && !find_own_record(table, groups, tracked.id, activeRec)) return false;
        if (pending && !find_pending_record(manager, pending, tracked.id, pendingRec)) return false;
        inActive = activeRec != 0;
        inPending = pendingRec != 0;
        const auto active = record_text(activeRec, tracked.text, &storage, tracked.activeTextStorage);
        const auto queued = record_text(pendingRec, tracked.text);
        if (active == TextCheck::different || queued == TextCheck::different)
            identity = TrackedIdentity::reused;
        else if ((activeRec || pendingRec) && (!activeRec || active == TextCheck::match) &&
                 (!pendingRec || queued == TextCheck::match))
            identity = TrackedIdentity::ours;
        else identity = TrackedIdentity::unknown;
        return true;
    }

    bool inspect(Snapshot& state, uint64_t nowMs) const {
        uintptr_t manager{};
        std::array<uint8_t, game_offsets::subtitle::header_span> header{};
        if (!read(base_ + manager_rva, manager) || !read(manager, header)) return false;
        state.manager = manager;
        state.pending = field<uint32_t>(header, game_offsets::subtitle::pending_count);
        state.live = field<uint32_t>(header, game_offsets::subtitle::live_count);
        const auto groups = field<uint32_t>(header, game_offsets::subtitle::group_count);
        const auto table = field<uintptr_t>(header, game_offsets::subtitle::groups);
        const auto remove_count = field<uint32_t>(header, game_offsets::subtitle::remove_count);
        const auto remove_limit = field<uint32_t>(header, game_offsets::subtitle::remove_limit);
        state.remove_queue_has_room = remove_count < remove_limit && remove_limit <= max_pending;
        const auto display_categories = field<uint32_t>(header, game_offsets::subtitle::display_count);
        if (state.pending > max_pending || groups > max_groups || (groups & (groups - 1)) ||
            state.live > groups * 16 || (state.live && !table) ||
            display_categories > max_display_categories ||
            !read(base_ + next_id_rva, state.next_id)) return false;

        if (own_ && manager == own_->manager) {
            if (state.pending && !find_pending_record(manager, state.pending, own_->id, state.own_pending_record))
                return false;
            if (state.live && !find_own_record(table, groups, own_->id, state.own_active_record))
                return false;
            const auto active = record_text(state.own_active_record, own_->text,
                                            &state.own_active_text_storage, own_->activeTextStorage);
            const auto pending = record_text(state.own_pending_record, own_->text);
            if (active == TextCheck::different || pending == TextCheck::different)
                state.own_text_mismatch = true;
            else if (pending == TextCheck::match)
                ++state.own_pending_count;
            if (active != TextCheck::match) state.own_active_record = 0;
        }

        const bool previewValid = preview_ && preview_->manager == manager && nowMs < preview_->until;
        TrackedIdentity previewIdentity = TrackedIdentity::unknown;
        bool previewInPending = false, previewInActive = false;
        if (previewValid) {
            if (!verify_tracked(manager, state.pending, state.live, table, groups, *preview_,
                                previewIdentity, previewInPending, previewInActive,
                                state.preview_active_text_storage)) return false;
            if (previewIdentity == TrackedIdentity::reused) state.preview_reused = true;
            else if (previewIdentity == TrackedIdentity::ours) {
                if (previewInPending && (!own_ || manager != own_->manager || own_->id != preview_->id || state.own_text_mismatch))
                    ++state.own_pending_count;
            }
        }

        auto noteReusedRetiring = [&](uint32_t id) {
            for (uint32_t i = 0; i < state.reused_retiring_count; ++i)
                if (state.reused_retiring[i] == id) return;
            if (state.reused_retiring_count < max_retiring)
                state.reused_retiring[state.reused_retiring_count++] = id;
        };

        std::array<TrackedIdentity, max_retiring> retiringIdentities{};
        std::array<bool, max_retiring> retiringActive{};
        const size_t retiringCount = std::min(retiring_.size(), max_retiring);
        for (size_t i = 0; i < retiringCount; ++i) {
            const auto& r = retiring_[i];
            if (r.manager != manager || nowMs >= r.until) {
                retiringIdentities[i] = TrackedIdentity::unknown;
                continue;
            }
            bool inPending = false;
            uintptr_t storage{};
            if (!verify_tracked(manager, state.pending, state.live, table, groups, r,
                                retiringIdentities[i], inPending, retiringActive[i], storage)) return false;
            if (retiringIdentities[i] == TrackedIdentity::reused) {
                noteReusedRetiring(r.id);
            } else if (retiringIdentities[i] == TrackedIdentity::ours) {
                state.verified_retiring[state.verified_retiring_count++] = r.id;
                const bool dupOwn = own_ && manager == own_->manager && own_->id == r.id && !state.own_text_mismatch;
                const bool dupPreview = previewValid && !state.preview_reused && preview_->id == r.id;
                if (inPending && !dupOwn && !dupPreview) ++state.own_pending_count;
            }
        }

        // The renderer builds this manager's five category vectors immediately before
        // selecting native subtitles. Hash-table entries and pending count alone do not
        // mean a story line is visible, so only IDs in these vectors have priority.
        for (uint32_t category = 0; category < display_categories; ++category) {
            // Use the first header's descriptors, all rechecked against the
            // final header below before this snapshot can be published.
            const auto offset = game_offsets::subtitle::display_arrays + category * game_offsets::subtitle::display_stride;
            const auto capacity = field<uint32_t>(header, offset);
            const auto count = field<uint32_t>(header, offset + game_offsets::subtitle::display_length);
            const auto ids = field<uintptr_t>(header, offset + game_offsets::subtitle::display_ids);
            if (count > capacity || count > max_display_ids || (count && !ids)) return false;
            std::array<uint32_t, max_display_ids> displayed{};
            if (count && !read(ids, displayed.data(), count * sizeof(uint32_t))) return false;
            for (uint32_t i = 0; i < count; ++i) {
                const uint32_t id = displayed[i];
                if (own_ && manager == own_->manager && id == own_->id) {
                    if (state.own_text_mismatch) state.story_visible = true;
                    else if (state.own_active_record) state.own_visible = true;
                    else state.story_unknown = true;
                    continue;
                }
                if (previewValid && id == preview_->id) {
                    if (previewIdentity == TrackedIdentity::ours && previewInActive) {
                        state.preview_visible = true;
                    } else {
                        if (previewIdentity == TrackedIdentity::reused) state.story_visible = true;
                        else state.story_unknown = true;
                    }
                    continue;
                }
                bool matchedRetiring = false;
                for (size_t j = 0; j < retiringCount; ++j) {
                    const auto& r = retiring_[j];
                    if (r.manager != manager || nowMs >= r.until || r.id != id) continue;
                    matchedRetiring = true;
                    if (retiringIdentities[j] == TrackedIdentity::reused) state.story_visible = true;
                    else if (retiringIdentities[j] != TrackedIdentity::ours || !retiringActive[j])
                        state.story_unknown = true;
                    break;
                }
                if (!matchedRetiring) state.story_visible = true;
            }
        }
        std::array<uint8_t, game_offsets::subtitle::header_span> checked{};
        uint32_t checked_id{};
        uintptr_t checked_manager{};
        if (!read(manager, checked) || !read(base_ + next_id_rva, checked_id) ||
            !read(base_ + manager_rva, checked_manager) || manager != checked_manager ||
            state.next_id != checked_id || state.pending != field<uint32_t>(checked, game_offsets::subtitle::pending_count) ||
            state.live != field<uint32_t>(checked, game_offsets::subtitle::live_count) || table != field<uintptr_t>(checked, game_offsets::subtitle::groups) ||
            groups != field<uint32_t>(checked, game_offsets::subtitle::group_count) ||
            display_categories != field<uint32_t>(checked, game_offsets::subtitle::display_count) ||
            std::memcmp(header.data() + game_offsets::subtitle::display_arrays, checked.data() + game_offsets::subtitle::display_arrays, display_categories * game_offsets::subtitle::display_stride) != 0) return false;
        return true;
    }

    bool game_add(uintptr_t base, uintptr_t manager, const char* text, int32_t ms, uint32_t& id) {
        // The constructor allocates the record's text; Add takes ownership even if it declines a line.
        alignas(16) uint8_t record[96]{};
        __try {
#ifdef LC_TEST
            if (testAdd_) id = testAdd_(manager, record, 1);
            return true;
#else
            reinterpret_cast<Init>(base + init_rva)(record, 7, ms, text, 0, 0xb5ee7624);
            const uint32_t mode = 1;
            const uint32_t flags = 0x4200;
            std::memcpy(record + game_offsets::subtitle::record_mode, &mode, sizeof(mode));
            std::memcpy(record + game_offsets::subtitle::record_flags, &flags, sizeof(flags));
            id = reinterpret_cast<Add>(base + add_rva)(manager, record, 1);
            return true;
#endif
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    bool game_remove(uintptr_t base, uintptr_t manager, uint32_t id) {
        __try {
#ifdef LC_TEST
            if (testRemove_) testRemove_(manager, id, 0);
#else
            reinterpret_cast<Remove>(base + remove_rva)(manager, id, 0);
#endif
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    void remove_ours(const Snapshot& state, const Events& events) {
        const auto nowMs=events.now();
        if (nowMs < retryAfterMs) return;
        const auto nowUs = int64_t(nowMs) * 1000;
        if (!own_ || state.manager != own_->manager || !state.remove_queue_has_room ||
            (own_->last_removal && nowUs - own_->last_removal < 60000)) return;
        const auto ownedRecord = state.own_active_record ? state.own_active_record : state.own_pending_record;
        uintptr_t manager{};
        uint32_t nextId{};
        if (!read(base_ + manager_rva, manager) || manager != state.manager ||
            !read(base_ + next_id_rva, nextId) || nextId != state.next_id ||
            record_text(ownedRecord, own_->text, nullptr, own_->activeTextStorage) != TextCheck::match) return;
        if (game_remove(base_, state.manager, own_->id)) {
            own_->last_removal = nowUs;
            retryAfterMs = 0;
            char message[100]{};
            sprintf_s(message, "Leonida Cue: removed owned id=%u", own_->id);
            log(message);
        }
        else {
            retryAfterMs = nowMs + retryDelayMs;
            record(events,"remove_fault");
            log("Leonida Cue: remove fault; retrying");
        }
    }

    enum class TextCheck { unknown, match, different };

    static TextCheck record_text(uintptr_t record, std::string_view expected,
                                 uintptr_t* storage = nullptr, uintptr_t previousStorage = 0) {
        // The native queue stores the decoded UTF-8 in the game's own string object.
        std::array<uint8_t, game_offsets::subtitle::string_span> string{};
        std::array<char, 1000> bytes{};
        if (!record || !read<Bucket::StringRead>(record + game_offsets::subtitle::record_text, string)) return TextCheck::unknown;
        if (string[game_offsets::subtitle::text_flags] & 0x80) {
            const size_t size = string[game_offsets::subtitle::text_flags] & 0x7f;
            if (size > 14 || string[size]) return TextCheck::unknown;
            if (previousStorage) return TextCheck::different;
            return std::string_view(reinterpret_cast<const char*>(string.data()), size) == expected
                ? TextCheck::match : TextCheck::different;
        }
        const auto size = field<uint16_t>(string, game_offsets::subtitle::text_size);
        const auto data = field<uintptr_t>(string, game_offsets::subtitle::text_data);
        if (!size || size >= bytes.size() ||
            !read<Bucket::StringRead>(data, bytes.data(), size + 1) || bytes[size]) return TextCheck::unknown;
        if (previousStorage && data != previousStorage) return TextCheck::different;
        if (storage) *storage = data;
        return std::string_view(bytes.data(), size) == expected ? TextCheck::match : TextCheck::different;
    }

    std::vector<Choice> submitted;
    uint64_t lastError{};
    bool contains(uint64_t token) const {
        return own_&&std::any_of(submitted.begin(),submitted.end(),[&](auto& c){return c.token==token;});
    }
    void record(const Events& events,const char* event){
        for(auto& c:submitted)events.emit(event,c,own_->id);
    }

    std::vector<Ticket> sentPed_;

    void pushRetiring(TrackedHandle entry) {
        std::erase_if(retiring_, [&](const TrackedHandle& existing) {
            return existing.manager == entry.manager && existing.id == entry.id;
        });
        retiring_.push_back(std::move(entry));
    }

public:
    explicit NativeOutput(const vise_host_api_v1* host) : host_(host) {}

    bool confirmed(uint64_t token) const { return contains(token)&&own_->seen&&!own_->retiring; }
    bool presenting(uint64_t token) const { return contains(token)&&!own_->retiring; }
    bool hasOwner() const { return own_.has_value(); }
    bool hasTracked() const { return own_.has_value() || preview_.has_value() || !retiring_.empty(); }
    bool holdingPedestrian(const std::vector<Ticket>& held,const std::vector<Ticket>& next) const {
        return own_ && !own_->retiring && own_->seen && std::any_of(held.begin(), held.end(), [&](const Ticket& p) {
            return p.barLane==BarLane::native && contains(p.line.token) &&
                std::any_of(next.begin(),next.end(),[&](const Ticket& q){return q.line.token==p.line.token;});
        });
    }
    void clearPedestrians() { sentPed_.clear(); }

    bool bound(const Events& events) {
        if(unavailable_)return false;
        const bool first=!base_;
        if(!bind()){
            if(unavailable_)events.emit("signature_error");
            return false;
        }
        if(first)events.emit("manager_bound");
        return true;
    }

    bool ready(const Events& events) {
        if(events.now()<retryAfterMs)return false;
        return bound(events);
    }

    bool snapshot(Snapshot& state,const Events& events) {
        const auto nowMs=events.now();
        if(preview_&&nowMs>=preview_->until)preview_.reset();
        std::erase_if(retiring_,[&](const TrackedHandle& r){return nowMs>=r.until;});
        if(inspect(state,nowMs)){
            if(preview_&&(preview_->manager!=state.manager||state.preview_reused)){
                preview_.reset();
            }else if(preview_&&state.preview_visible){
                preview_->activeTextStorage=state.preview_active_text_storage;
            }
            std::erase_if(retiring_,[&](const TrackedHandle& r){
                if(r.manager!=state.manager)return true;
                for(uint32_t i=0;i<state.reused_retiring_count;++i)
                    if(state.reused_retiring[i]==r.id)return true;
                return false;
            });
            return true;
        }
        if(!lastError||nowMs-lastError>=1000){
            events.emit("unstable_manager");
            lastError=nowMs;
        }
        return false;
    }

    bool resetForManager(uintptr_t manager,const Events& events) {
        if(preview_&&preview_->manager!=manager)preview_.reset();
        std::erase_if(retiring_,[&](const TrackedHandle& r){return r.manager!=manager;});
        if(!own_||manager==own_->manager)return false;
        record(events,"reset");
        own_.reset();
        submitted.clear();
        sentPed_.clear();
        return true;
    }

    // Return false when a reused presentation ID invalidates our active row.
    template<class Confirm>
    bool observe(const Snapshot& s,const Events& events,Confirm confirm) {
        if(own_&&s.own_text_mismatch){
            record(events,"text_mismatch");
            own_.reset();
            submitted.clear();
            sentPed_.clear();
            return false;
        }
        if(own_&&s.own_visible){
            own_->activeTextStorage=s.own_active_text_storage;
            if(!own_->seen){
                record(events,"visible");own_->seen=true;
                if(!own_->retiring)confirm(sentPed_);
            }
        }
        // Native requests can be cancelled or rejected without ever entering
        // a display vector. A queued ID must not retire an active line.
        if(events.watchingScreen()&&own_&&own_->seen&&s.own_visible&&s.own_active_record)
            for(auto& c:submitted)events.screen(c,own_->id);
        return true;
    }

    void readOriginals(Originals& originals, const Snapshot& state) const {
        std::unordered_set<uint32_t> ours;
        if(own_&&state.own_visible)ours.insert(own_->id);
        if(preview_&&state.preview_visible)ours.insert(preview_->id);
        ours.insert(state.verified_retiring.begin(),state.verified_retiring.begin()+state.verified_retiring_count);
        voice::inspect(base_,OriginalReader{base_+manager_rva,state.manager},ours,&originals);
    }

    bool preview(const char* text,int32_t duration,const Events& events){
        Snapshot state;
        if(hasOwner()||!ready(events)||!snapshot(state,events)||state.story_visible||state.story_unknown||
           state.pending||!state.remove_queue_has_room||
           (preview_&&retiring_.size()>=max_retiring))return false;
        uint32_t next{},queued{},id{};
        uintptr_t manager{};
        if(!read(base_+next_id_rva,next)||next!=state.next_id||
           !read(base_+manager_rva,manager)||manager!=state.manager||
           !read(manager+game_offsets::subtitle::pending_count,queued)||queued)return false;
        id=next;
        const auto nowMs=events.now();
        if(!game_add(base_,manager,text,duration,id)){
            retryAfterMs=nowMs+retryDelayMs;
            return false;
        }
        if(preview_&&preview_->manager==manager&&nowMs<preview_->until)
            pushRetiring(*preview_);
        preview_=TrackedHandle{manager,id,nowMs+uint64_t(duration),text};
        retryAfterMs=0;
        events.emit("panel_subtitle_preview",{},id,duration);
        return true;
    }

    // A single native row can carry independent timed lines. Keep order stable
    // across scans and rebuild only on membership change.
    void publish(const Snapshot& s,std::vector<Choice> nextLines,std::vector<Ticket> nextPed,
                 const std::vector<Ticket*>& options,size_t bytes,uint32_t duration,
                 bool holdingPedestrians,const Events& events) {
        const bool native=s.story_visible;
        // Keep police, pedestrians, programmes and lyrics in their usual order.
        std::stable_sort(nextLines.begin(),nextLines.end(),[](auto& a,auto& b){return a.kind<b.kind;});
        std::string text;
        text.reserve(bytes);
        for(auto& c:nextLines){
            if(!text.empty())text+="~n~";
            text+=c.text;
        }
        const auto nowMs=events.now();
        const auto now=int64_t(nowMs)*1000;
        if(own_){
            auto& o=*own_;
            bool same=text==o.text&&nextLines.size()==submitted.size()&&
                std::equal(nextLines.begin(),nextLines.end(),submitted.begin(),
                    [](auto& a,auto& b){return a.token==b.token;});
            bool present=s.own_active_record||s.own_pending_record;
            if(present)o.missing_since_us=0;
            const bool yieldBroadcast=(native||s.story_unknown)&&
                std::any_of(submitted.begin(),submitted.end(),[](const auto& c){return c.kind>=2;});
            if(present&&!o.retiring&&now<o.end_us&&
               (same||(holdingPedestrians&&!yieldBroadcast&&duration&&duration<30)))return;
            if(!present&&same&&!o.retiring&&o.seen&&now<o.end_us){
                if(!o.missing_since_us)o.missing_since_us=uint64_t(now);
                // A confirmed line remains valid through a short native-table gap.
                // Beyond 150 ms, treat it as genuinely evicted so native recovery
                // or story yield can proceed instead of wedging until expiry.
                if(uint64_t(now)-o.missing_since_us<150000)return;
            }
            if(present){
                if(!o.retiring){
                    for(const auto& old:submitted){
                        bool kept=std::any_of(nextLines.begin(),nextLines.end(),[&](auto& x){return x.token==old.token;});
                        if(!kept)events.emit(native?"end_native":
                            now>=o.end_us?"end_timer":"end_selection",old,o.id);
                    }
                }
                o.retiring=true;
                if(s.own_pending_record)return;
                remove_ours(s,events);
                if(nowMs<retryAfterMs||!o.last_removal||nextLines.empty()||s.pending||
                   s.story_unknown||retiring_.size()>=max_retiring)return;
                // Removal and replacement go to separate native queues in this
                // callback. Track every retiring ID with its manager, text and TTL.
                pushRetiring({o.manager,o.id,nowMs+250,o.text,o.activeTextStorage});
                record(events,"replaced");
            }else{
                if(same&&!o.retiring){
                    if(native&&std::all_of(nextLines.begin(),nextLines.end(),[](auto& c){return c.kind>=2;})){
                        // If the game evicts a background row, do not fight it.
                        // Retry on the current position after the story ends.
                        for(auto p:options)if(contains(p->line.token))p->resume=true;
                        own_.reset();submitted.clear();sentPed_.clear();return;
                    }
                    if(holdingPedestrians||std::all_of(nextLines.begin(),nextLines.end(),
                                                       [](const auto& c){return c.kind>=2;})){
                        record(events,"retired");
                        own_.reset();submitted.clear();sentPed_.clear();
                        if(native)return;
                    }else{
                        for(auto p:options)if(contains(p->line.token))p->done=true;
                        record(events,o.seen?"retired":"not_confirmed");
                        own_.reset();submitted.clear();sentPed_.clear();return;
                    }
                }else{
                    // Removal can temporarily hide a row before the renderer
                    // releases it. Keep its identity even at tracker capacity.
                    const auto until=uint64_t(o.last_removal/1000)+250;
                    if(o.last_removal&&nowMs<until){
                        if(retiring_.size()>=max_retiring)return;
                        pushRetiring({o.manager,o.id,until,o.text,o.activeTextStorage});
                    }
                    record(events,o.seen?"retired":"not_confirmed");
                }
            }
            own_.reset();submitted.clear();sentPed_.clear();
        }
        // A held ticket preserves timing, but only a visible owned row
        // permits replacing that row while the story is already displayed.
        if(nowMs<retryAfterMs||s.story_unknown||(native&&!s.own_visible)||nextLines.empty()||s.pending||
           !s.remove_queue_has_room||duration<30)return;
        uint32_t next{},queued{},id{};
        uintptr_t manager{};
        if(!read(base_+next_id_rva,next)||next!=s.next_id||
           !read(base_+manager_rva,manager)||manager!=s.manager||
           !read(manager+game_offsets::subtitle::pending_count,queued)||queued)return;
        id=next;
        if(!game_add(base_,manager,text.c_str(),duration,id)){
            retryAfterMs=nowMs+retryDelayMs;
            events.emit("add_fault",nextLines.front());return;
        }
        submitted=std::move(nextLines);sentPed_=std::move(nextPed);
        retryAfterMs=0;
        own_.emplace(Owner{manager,id,now+1000LL*duration,0,false,false,0,text});
        for(auto& c:submitted)events.emit("submitted",c,id,c.end-c.position);
        if(submitted.size()>1)events.emit("multiline",{},id,submitted.size());
    }
};

} // namespace dialogue
