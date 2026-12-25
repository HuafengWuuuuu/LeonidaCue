#pragma once

#include <windows.h>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "cue.hpp"
#include "display.hpp"
#include <optional>
#include <string>
#include <string_view>
#include <vector>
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
        int64_t end_us{};
        int64_t last_removal{};
        bool retiring{};
        bool seen{};
        uint64_t missing_since_us{};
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
    uint32_t outgoing{};
    uintptr_t outgoingManager{};
    uint64_t outgoingUntil{};
    uint64_t retryAfter{};

    struct NotificationRow {
        cue::Choice line;
        uint64_t key{},until{},missingSince{},clockProof{};
        bool sameBroadcast(const cue::Choice& n,uint64_t end)const{
            return line.kind>=2&&line.station&&line.station==n.station&&line.track==n.track&&
                line.kind==n.kind&&line.id==n.id&&line.cue==n.cue&&line.end==n.end&&
                std::max(end,until)-std::min(end,until)<=40;
        }
        bool operator==(const NotificationRow& other)const{
            return key==other.key&&line.kind==other.line.kind&&line.text==other.line.text;
        }
    };
    std::vector<NotificationRow> notifications_;
    bool notifying(uint64_t token)const{
        return std::any_of(notifications_.begin(),notifications_.end(),[&](const auto& n){return n.line.token==token;});
    }

    static std::string json(const std::string& value){
        std::string out;
        out.reserve(value.size()+8);
        for(unsigned char ch:value){
            switch(ch){
                case '"':out+="\\\"";break;
                case '\\':out+="\\\\";break;
                case '\n':out+="\\n";break;
                case '\r':out+="\\r";break;
                case '\t':out+="\\t";break;
                default:if(ch<0x20)out+=' ';else out+=char(ch);
            }
        }
        return out;
    }
    void publishNotifications(std::vector<NotificationRow> rows,cue::Trace& trace){
        // Update timing and source identity even when the game keeps the same toast.
        if(rows==notifications_){notifications_=std::move(rows);return;}
        if(!host_||!host_->emit_event)return;
        std::string payload=trace.f||trace.tap?"{\"receipt\":true,\"items\":[":"{\"items\":[";
        for(size_t i=0;i<rows.size();++i){
            if(i)payload+=',';
            const auto& row=rows[i];
            payload+="{\"token\":"+std::to_string(row.key)+
                ",\"kind\":"+std::to_string(row.line.kind)+
                ",\"remainingMs\":"+std::to_string(row.until-trace.now)+
                ",\"text\":\""+json(row.line.text)+"\"}";
        }
        payload+="]}";
        static constexpr std::string_view event="leonida.caption.notification";
        if(host_->emit_event(host_->ctx,{event.data(),event.size()},{payload.data(),payload.size()},0)!=VISE_OK){
            trace.event("notice_error");
            return;
        }
        for(const auto& row:rows)if(std::find(notifications_.begin(),notifications_.end(),row)==notifications_.end())
            trace.event("notice_submit",row.line,uint32_t(row.key),row.until-trace.now);
        for(const auto& old:notifications_)if(std::find(rows.begin(),rows.end(),old)==rows.end())
            trace.event("notice_remove",old.line,uint32_t(old.key),old.until>trace.now?old.until-trace.now:0);
        notifications_=std::move(rows);
    }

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
                else if(manager!=outgoingManager||displayed[i]!=outgoing) state.story_visible = true;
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
            retryAfter=0;
            char message[100]{};
            sprintf_s(message, "Leonida Cue: removed owned id=%u", own_->id);
            log(message);
        }
        else {
            retryAfter=now+250;
            log("Leonida Cue: remove fault; retrying");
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

    using Choice=cue::Choice;
    std::vector<Choice> submitted;
    uint64_t lastError{};
    bool contains(uint64_t token) const {
        return own_&&std::any_of(submitted.begin(),submitted.end(),[&](auto& c){return c.token==token;});
    }
    void record(cue::Trace& trace,const char* event){
        for(auto& c:submitted)trace.event(event,c,own_->id);
    }
public:
    struct Ticket {
        Choice line;
        bool done{},blocked{},waiting{};
        uint64_t deadline{};
        bool resume{},quiet{},secondary{},farther{},deferred{};
        uint64_t party{},actor{};
        char letter{};
        bool named{},scannerRoute{},noticeGap{},noticeAdvancing{},noticeSent{};
        capture::ObservationSnapshot observation;
        void applyRoute(Choice& copy)const{
            constexpr std::string_view generic="~警务语音:~s~";
            if(copy.kind||!scannerRoute||!copy.text.starts_with("~HC_0x"))return;
            auto pos=copy.text.find('~',1);
            if(pos!=std::string::npos&&copy.text.compare(pos,generic.size(),generic)==0)
                copy.text.replace(pos,generic.size(),"~警用无线电:~s~");
        }
    };
    // A letter belongs to a verified entity (pool index AND generation).
    // It is independent of the current conversation, voice and audio slot.
    struct SpeakerLabels {
        struct Lease {uint64_t actor{},until{},visibleUntil{};};
        std::array<Lease,26> leases{};
        char assign(uint64_t actor,uint64_t now,uint64_t end){
            if(!actor)return 0;
            size_t pick=leases.size();
            for(size_t i=0;i<leases.size();++i){
                auto& slot=leases[i];
                if(slot.until>now){
                    if(slot.actor!=actor)continue;
                    slot.until=std::max(slot.until,end+15000);
                    slot.visibleUntil=std::max(slot.visibleUntil,end);
                    return char('A'+i);
                }
                if(pick==leases.size())pick=i;
            }
            // In a dense crowd evict the oldest finished reservation only.
            if(pick==leases.size()){
                auto oldest=std::min_element(leases.begin(),leases.end(),[](auto& a,auto& b){
                    return a.visibleUntil<b.visibleUntil;
                });
                if(oldest->visibleUntil>now)return 0;
                pick=size_t(oldest-leases.begin());
            }
            leases[pick]={actor,end+15000,end};
            return char('A'+pick);
        }
        void label(Ticket& ticket,Choice& copy,uint64_t now,uint64_t end){
            if(copy.kind!=1||!copy.text.starts_with("~HC_0x"))return;
            auto pos=copy.text.find('~',1);
            if(pos==std::string::npos||copy.text.compare(pos,strlen("~路人:~s~"),"~路人:~s~"))return;
            if(!ticket.named){
                ticket.letter=assign(ticket.actor,now,end);
                ticket.named=true; // never rename an already visible sentence
            }
            if(ticket.letter)copy.text.insert(pos+strlen("~路人"),std::string(" ")+ticket.letter);
        }
    };
private:
    // Detached copies, never pointers to a disappearing or recycled audio slot.
    static constexpr size_t partyLimit=3, pedLimit=6;
    SpeakerLabels labels;
    uintptr_t labelManager{};
    std::vector<Ticket> sentPed,heldPed;
    uintptr_t heldManager{};
    bool holding(uint64_t token)const{
        return std::any_of(heldPed.begin(),heldPed.end(),[&](auto& p){return p.line.token==token;});
    }
    void confirmPed(uint64_t now,const std::vector<Ticket>& rows,uintptr_t manager,bool overlay=false){
        for(auto& p:rows){
            if(overlay&&!display.visible(p.line.token))continue;
            if(!display.enabled(1)||!p.deadline||now>=p.deadline||holding(p.line.token)||heldPed.size()>=pedLimit)continue;
            heldPed.push_back(p);
            heldManager=manager;
        }
    }
    std::vector<Ticket> customPed;
    uintptr_t customManager{};
    void syncNotifications(std::vector<NotificationRow> rows,const std::vector<Ticket*>& options,
                           const voice::Lines& originals,cue::Trace& trace){
        // A new decoder ticket can still represent the same broadcast sentence.
        // Match its resource, station and predicted end, never its text alone.
        for(auto& old:notifications_){
            const auto& c=old.line;
            if(old.until<=trace.now||!display.notification(c.kind)||originals.contains(c.plain))continue;
            auto match=std::find_if(rows.begin(),rows.end(),[&](const auto& row){
                return row.line.token==c.token||old.sameBroadcast(row.line,row.until);
            });
            if(match!=rows.end()){
                if(old.missingSince||match->line.token!=c.token)
                    trace.event("notice_resume",match->line,0,old.key);
                match->key=old.key;
                match->until=std::min(old.until,match->until);
                for(auto p:options)if(p->line.token==match->line.token)p->deadline=match->until;
                continue;
            }
            // A missing meter read or a temporary leader with no admitted line
            // must not cancel and replay a toast. Never delay a replacement.
            if(c.kind<2||std::any_of(rows.begin(),rows.end(),[&](auto& r){return r.line.kind==c.kind;}))continue;
            // A weak but advancing signal or a decoder rebind can still prove
            // continuity. This never admits a new line or extends its deadline.
            bool stop=false;
            for(auto p:options){
                const auto& n=p->line;
                if(p->done||n.position>=n.end){
                    if(n.token==c.token)stop=true;
                    continue;
                }
                if(!p->quiet)continue;
                const auto until=trace.now+(n.end-n.position);
                const bool aligned=old.sameBroadcast(n,until);
                if(n.token!=c.token&&!aligned)continue;
                // A continuing ticket has already passed the playback reset
                // checks. Its game clock may advance slower than wall time.
                // The 40 ms alignment test still applies to decoder changes.
                if(p->noticeAdvancing&&(n.token==c.token||aligned)&&n.position>c.position){
                    old.clockProof=trace.now;
                    old.until=std::min(old.until,until);
                    old.line.position=n.position;
                }else if(!p->noticeGap)stop=true;
            }
            if(stop)continue;
            if(!old.missingSince)old.missingSince=trace.now;
            const auto gap=trace.now-old.missingSince;
            if(gap<150||(gap<400&&old.clockProof&&trace.now-old.clockProof<=200))
                rows.push_back(old);
        }
        publishNotifications(std::move(rows),trace);
    }
public:
    bool storyObserved_{};
    CaptionDisplay display;
    void clearPed(cue::Trace& trace){
        sentPed.clear();heldPed.clear();customPed.clear();heldManager=0;
        display.clear();
        publishNotifications({},trace);
    }
    explicit NativeDialogue(const vise_host_api_v1* host):host_(host){}
    bool confirmed(uint64_t token) const {return (contains(token)&&own_->seen&&!own_->retiring)||
        (display.presenting(token)&&display.visible(token));}
    bool presenting(uint64_t token) const {return (contains(token)&&!own_->retiring)||display.presenting(token)||notifying(token);}
    // A single native row can carry independent timed lines. Keep order stable
    // across scans; rebuild only on membership change, never on clock updates.
    void tick(std::vector<Ticket*>& options,cue::Trace& trace,bool lyricsResolved=false){
        if(unavailable_)return;
        if(trace.now<retryAfter)return;
        bool first=!base_;
        if(!bind()){if(unavailable_)trace.event("signature_error");return;}
        if(first)trace.event("manager_bound");
        if(!own_&&options.empty()&&heldPed.empty()&&customPed.empty()&&notifications_.empty()&&!display.hasRows()){
            display.publish({},trace.now);return;
        }
        if(trace.now>outgoingUntil)outgoingManager=0;
        Snapshot s;
        if(!inspect(s)){
            if(!lastError||trace.now-lastError>=1000){trace.event("unstable_manager");lastError=trace.now;}
            return;
        }
        if(labelManager!=s.manager){labels={};labelManager=s.manager;}
        if(heldManager&&heldManager!=s.manager)clearPed(trace);
        if(own_&&s.manager!=own_->manager){record(trace,"reset");own_.reset();clearPed(trace);}
        if(customManager==s.manager)confirmPed(trace.now,customPed,s.manager,true);
        customPed.clear();
        std::erase_if(heldPed,[&](auto& p){return !display.enabled(1)||p.deadline<=trace.now;});
        if(own_&&!own_->seen&&s.own_visible&&s.own_active_record){
            auto check=record_text(s.own_active_record,own_->text);
            if(check==TextCheck::match){
                record(trace,"visible");own_->seen=true;
                if(!own_->retiring)confirmPed(trace.now,sentPed,s.manager);
            }
            if(check==TextCheck::different){record(trace,"text_mismatch");own_.reset();clearPed(trace);return;}
        }
        // Native requests can be cancelled or rejected without ever entering
        // a display vector. A queued ID must not retire an active line.
        if(trace.tap&&own_&&own_->seen&&s.own_visible&&s.own_active_record)
            for(auto& c:submitted)trace.tap->push("screen",c,own_->id,0);
        const bool native=s.story_visible;
        if(trace.f&&native!=storyObserved_){
            storyObserved_=native;
            trace.event("brief_story_visible",{},0,native);
        }
        const bool queuedOther=s.pending>unsigned(s.own_pending_record!=0);
        voice::Lines originals;
        if(native&&(display.hasRows()||!heldPed.empty()||!notifications_.empty()||std::any_of(options.begin(),options.end(),[](auto p){
            return !p->done&&p->line.kind>=2;
        }))){
            std::unordered_set<uint32_t> ours;
            if(own_)ours.insert(own_->id);
            voice::inspect(base_,[](uint64_t a,auto& v){return read(a,v);},ours,&originals);
        }
        // A confirmed line owns its row until its original deadline. A newer
        // playback sample may shorten it, but can never restart its duration.
        for(auto& p:heldPed){
            for(auto q:options)if(q->line.token==p.line.token){
                auto& c=q->line;
                if(c.position>=c.end)p.deadline=trace.now;
                else p.deadline=std::min(p.deadline,trace.now+(c.end-c.position));
                if(!p.party&&q->party)p.party=q->party;
                if(q->observation.token()==c.token)p.observation=q->observation;
            }
            if(native&&originals.contains(p.line.plain)){
                trace.event("native_same_text",p.line);p.deadline=trace.now;
            }
            if(p.deadline<=trace.now){
                for(auto q:options)if(q->line.token==p.line.token)q->done=true;
            }else p.line.position=p.line.end-uint32_t(p.deadline-trace.now);
        }
        std::erase_if(heldPed,[&](auto& p){return !display.enabled(1)||p.deadline<=trace.now;});
        std::vector<Ticket*> render;
        for(auto& p:heldPed)render.push_back(&p);
        for(auto p:options)if(!holding(p->line.token))render.push_back(p);
        // Reserve space for confirmed sentences in first-visible order. The
        // current distance vote only governs new admissions, never these tails.
        std::sort(render.begin()+heldPed.size(),render.end(),[](auto a,auto b){
            if(a->line.kind!=b->line.kind)return a->line.kind<b->line.kind;
            return a->line.token<b->line.token;
        });
        size_t bytes=0;
        std::vector<CaptionDisplay::Row> overlay;
        const unsigned hudLanes=display.available();
        auto customKind=[&](unsigned kind){
            return kind<display.anchors.size()&&(hudLanes&(1u<<kind))&&display.anchors[kind].custom;
        };
        std::vector<Choice> nextLines;
        std::vector<NotificationRow> noticeRows;
        uint32_t duration=0;
        std::vector<Ticket> nextPed;
        std::optional<uint64_t> admitting; // zero is the ungrouped pool
        for(auto p:render){
            const auto& c=p->line;
            auto titleSkip=[&](const char* event){if(c.kind==3)trace.event(event,c);};
            if(c.kind==3)
                trace.event("title_stage",c,display.titleCount(),display.showTitle?1:0);
            bool keep=holding(c.token);
            if(p->done||!display.enabled(c.kind)){titleSkip("title_skip_done");continue;}
            if(p->resume&&native){titleSkip("title_skip_resume");continue;}
            p->resume=false;
            if(native&&!keep){
                if(!p->blocked)trace.event(c.kind<2?"native_priority":"native_overlap",c);
                p->blocked=true;
                if(c.kind<2)p->done=true;
                else if(originals.contains(c.plain)){
                    trace.event("native_same_text",c);p->done=true;
                }
                if(p->done){titleSkip("title_skip_native");continue;}
            }
            if(p->quiet){titleSkip("title_skip_quiet");continue;}
            // Wait for unrelated pending requests before adding a new line.
            if(queuedOther&&!keep&&!presenting(c.token)){
                if(!p->waiting)trace.event("queue_wait",c);
                p->waiting=true;titleSkip("title_skip_queue");continue;
            }
            const bool rolling=c.rollingUntil&&customKind(c.kind)&&display.anchors[c.kind].rolling;
            const auto boundary=rolling?c.rollingUntil:c.end;
            if(c.position>=boundary||(p->deadline&&trace.now>=p->deadline)){
                p->done=true;titleSkip("title_skip_expired");continue;
            }
            // The next lyric is selected by the source clock, never by a
            // timer. Bound the last frame if the script stops ticking.
            auto end=trace.now+(rolling?750u:boundary-c.position);
            if(p->deadline)end=std::min(end,p->deadline);
            // Only gate a new sentence. A decoder can hand off the last few
            // frames to a new ticket while the original toast is still alive.
            const auto remaining=end-trace.now;
            constexpr uint32_t minTailMs=200;
            // A cancelled broadcast returning for only its tail should not
            // pop a second toast. Original short lines still get a first show.
            if(c.kind>=2&&p->noticeSent&&display.notification(c.kind)&&
               !notifying(c.token)&&remaining<400){
                p->done=true;trace.event("notice_tail",c,0,remaining);titleSkip("title_skip_tail");continue;
            }
            if(!keep&&!presenting(c.token)&&remaining<minTailMs&&
               (remaining<30||(c.end>c.start&&c.end-c.start>2*minTailMs))){
                const bool continuation=display.notification(c.kind)&&std::any_of(
                    notifications_.begin(),notifications_.end(),[&](const auto& old){
                        return old.until>trace.now&&old.sameBroadcast(c,end);
                    });
                if(!continuation){
                    p->done=true;trace.event("too_late",c,0,remaining);titleSkip("title_skip_late");continue;
                }
            }
            if(!keep&&std::any_of(nextLines.begin(),nextLines.end(),[&](auto& x){
                return x.cue==c.cue&&x.id==c.id&&(std::max(x.position,c.position)-std::min(x.position,c.position))<100;
            })){titleSkip("title_skip_duplicate");continue;}
            if(c.kind==1&&!keep){
                if(!admitting)admitting=p->party;
                if(*admitting!=p->party){titleSkip("title_skip_party");continue;}
                auto occupied=std::count_if(nextPed.begin(),nextPed.end(),
                    [&](const Ticket& q){return q.party==p->party;});
                if(nextPed.size()>=pedLimit||size_t(occupied)>=partyLimit){
                    if(!p->waiting)trace.event("npc_limit",c);
                    p->waiting=true;titleSkip("title_skip_npc_limit");continue;
                }
            }
            bool custom=customKind(c.kind);
            bool notification=display.notification(c.kind);
            auto line=c;
            labels.label(*p,line,trace.now,end);
            p->applyRoute(line);
            if(!display.speaker(line.kind))
                line.text=CaptionDisplay::bodyText(line);
            if(line.kind==3){
                const bool titleHit=display.hasSongTitle(line.track);
                trace.event("title_reached",line,display.titleTableLoaded()?1:0,titleHit?1:0);
                const auto before=line.text.size();
                line.text=display.songText(line);
                if(display.titleTableLoaded()){
                    const bool applied=line.text.size()!=before;
                    trace.event(applied?"title_applied":titleHit?"title_lookup_hit":"title_lookup_miss",
                                line,line.track,applied?1:0);
                }
            }
            size_t combined=(custom||notification)?bytes:bytes+line.text.size()+(bytes?3:0);
            if(combined>999){
                if(!p->waiting)trace.event("text_limit",c);
                p->waiting=true;continue;
            }
            bytes=combined;
            nextLines.push_back(std::move(line));
            // Never extend the original expiry when a different speaker joins.
            p->deadline=end;
            if(c.kind==1)nextPed.push_back(*p);
            if(custom){
                if(!display.presenting(c.token))trace.event("hud_submit",nextLines.back(),uint32_t(p->letter),end-trace.now);
                overlay.push_back(display.formatCurrent(nextLines.back(),p->deadline,p->letter,p->observation));
                if(c.kind==1)customPed.push_back(*p);
                continue;
            }
            if(notification){
                // Cue offsets use the audio clock. Only the ticket deadline
                // shares the monotonic clock used by trace.now.
                noticeRows.push_back({nextLines.back(),c.token,end});
                continue;
            }
            duration=std::min(duration?duration:UINT32_MAX,uint32_t(p->deadline-trace.now));
        }
        // Split only after the common priority, timing, party and duplicate checks.
        customManager=s.manager;
        // Retire only the affected notifications. A failed event keeps the
        // previous snapshot active: defer that token until the next retry.
        syncNotifications(std::move(noticeRows),options,originals,trace);
        std::erase_if(overlay,[&](const auto& row){return notifying(row.token);});
        display.publish(std::move(overlay),trace.now,&originals,lyricsResolved);
        for(auto p:options)if(p->line.kind>=2&&notifying(p->line.token))p->noticeSent=true;
        if(display.notification(1)){
            // Reserve the NPC slots for successfully dispatched toasts, even
            // if their source vanishes. Dispatch alone does not prove visibility.
            std::erase_if(nextPed,[&](const auto& p){return !notifying(p.line.token);});
            confirmPed(trace.now,nextPed,s.manager);
            nextPed.clear();
        }
        std::erase_if(nextLines,[&](auto& c){return customKind(c.kind);});
        std::erase_if(nextLines,[&](auto& c){return display.notification(c.kind)||notifying(c.token);});
        if(!customPed.empty())nextPed.clear();
        // Keep police, pedestrians, programmes and lyrics in their usual order.
        std::stable_sort(nextLines.begin(),nextLines.end(),[](auto& a,auto& b){return a.kind<b.kind;});
        std::string text;
        text.reserve(bytes);
        for(auto& c:nextLines){
            if(!text.empty())text+="~n~";
            text+=c.text;
        }
        auto now=int64_t(trace.now)*1000;
        if(own_){
            auto& o=*own_;
            bool same=text==o.text&&nextLines.size()==submitted.size()&&
                std::equal(nextLines.begin(),nextLines.end(),submitted.begin(),
                    [](auto& a,auto& b){return a.token==b.token;});
            bool present=s.own_active_record||s.own_pending_record;
            if(present)o.missing_since_us=0;
            if(present&&!o.retiring&&now<o.end_us&&
               (same||(!heldPed.empty()&&duration&&duration<30)))return;
            if(!present&&same&&!o.retiring&&o.seen&&now<o.end_us){
                if(!o.missing_since_us)o.missing_since_us=uint64_t(now);
                // A confirmed line remains valid through a native-table gap.
                // Held pedestrian copies also prove that its original deadline
                // is still active, so do not retire or re-add it here.
                if(!heldPed.empty()||uint64_t(now)-o.missing_since_us<150000)return;
            }
            if(present){
                if(!o.retiring){
                    for(const auto& old:submitted){
                        bool kept=std::any_of(nextLines.begin(),nextLines.end(),[&](auto& x){return x.token==old.token;});
                        if(!kept)trace.event(native&&old.kind<2?"end_native":
                            now>=o.end_us?"end_timer":"end_selection",old,o.id);
                    }
                }
                o.retiring=true;
                if(s.own_pending_record)return;
                remove_ours(s,now);
                if(unavailable_){record(trace,"remove_fault");return;}
                if(!o.last_removal||nextLines.empty()||s.pending)return;
                // Removal and replacement go to separate native queues in this
                // callback. Ignore only the exact outgoing ID during the swap.
                outgoing=o.id;outgoingManager=o.manager;outgoingUntil=trace.now+250;
                record(trace,"replaced");
            }else{
                if(same&&!o.retiring&&heldPed.empty()){
                    if(!o.missing_since_us)o.missing_since_us=uint64_t(now);
                    // The native manager can expose a consistent snapshot in
                    // which our record is absent for one tick while the queue
                    // is being rebuilt. Keep the existing sentence through
                    // that short gap instead of removing and re-adding it.
                    if(o.seen&&uint64_t(now)-o.missing_since_us<150000)return;
                    if(native&&std::all_of(nextLines.begin(),nextLines.end(),[](auto& c){return c.kind>=2;})){
                        // If the game evicts a background row, do not fight it.
                        // Retry on the current position after the story ends.
                        for(auto p:options)if(contains(p->line.token))p->resume=true;
                        own_.reset();return;
                    }
                    for(auto p:options)if(contains(p->line.token))p->done=true;
                    record(trace,o.seen?"retired":"not_confirmed");
                    own_.reset();return;
                }
                record(trace,o.seen?"retired":"not_confirmed");
            }
            own_.reset();
        }
        if(nextLines.empty()||s.pending||!s.remove_queue_has_room||duration<30)return;
        uint32_t next{},queued{},id{};
        uintptr_t manager{};
        if(!read(base_+next_id_rva,next)||next!=s.next_id||
           !read(base_+manager_rva,manager)||manager!=s.manager||
           !read(manager+0x114,queued)||queued)return;
#ifdef LC_TEST
        id=next;
#else
        if(!game_add(base_,manager,text.c_str(),duration,id)){
            retryAfter=trace.now+250;
            trace.event("add_fault",nextLines.front());return;
        }
#endif
        submitted=std::move(nextLines);sentPed=std::move(nextPed);
        retryAfter=0;
        own_.emplace(Owner{manager,id,now+1000LL*duration,0,false,false,0,text});
        for(auto& c:submitted)trace.event("submitted",c,id,c.end-c.position);
        if(submitted.size()>1)trace.event("multiline",{},id,submitted.size());
    }
};
