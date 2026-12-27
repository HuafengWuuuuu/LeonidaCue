#pragma once

#include "capture_snapshot.hpp"
#include "dialogue_events.hpp"

#include <array>
#include <optional>
#include <unordered_set>

namespace dialogue {

using Choice = cue::Choice;
using Originals = std::unordered_set<std::string>;
enum class BarLane { native, custom, notification };

struct Ticket {
    Choice line;
    bool done{},blocked{},waiting{};
    uint64_t deadline{};
    bool resume{},quiet{},secondary{},farther{},deferred{};
    uint64_t party{},actor{};
    char letter{};
    bool named{},scannerRoute{},noticeGap{},noticeAdvancing{},noticeSent{},resumedCue{};
    BarLane barLane{};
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

// Apply the shared gates before committing to a channel. Presentation is
// queried at the original gates because each channel owns its live state.
template<class Presenting, class Rolling, class NotificationMode, class Notifying, class ContinuesNotification>
std::optional<uint64_t> eligible(Ticket& ticket, bool keep, bool enabled, bool native,
                                 bool queuedOther, bool nativeChannel, bool storyUnknown,
                                 const Originals& originals, const std::vector<Choice>& nextLines,
                                 const Events& events, Presenting presenting, Rolling canRoll,
                                 NotificationMode notification, Notifying notifying,
                                 ContinuesNotification continuesNotification) {
    const auto& c=ticket.line;
    auto titleSkip=[&](const char* event){if(c.kind==3)events.emit(event,c);};
    if(ticket.done||!enabled){titleSkip("title_skip_done");return std::nullopt;}
    if(storyUnknown&&!keep&&(nativeChannel||!presenting())){
        titleSkip("title_skip_native");return std::nullopt;
    }
    if(ticket.resume&&native){titleSkip("title_skip_resume");return std::nullopt;}
    if(!native&&!storyUnknown){
        ticket.resume=false;
        if(c.kind>=2&&nativeChannel)ticket.blocked=false;
    }
    if(native&&!keep){
        if(c.kind<2){
            if(!ticket.blocked)events.emit("native_priority",c);
            ticket.blocked=true;
            ticket.done=true;
            titleSkip("title_skip_native");return std::nullopt;
        }
        if(originals.contains(c.plain)){
            if(!ticket.blocked)events.emit("native_overlap",c);
            ticket.blocked=true;
            events.emit("native_same_text",c);
            ticket.done=true;
            titleSkip("title_skip_native");return std::nullopt;
        }
        if(nativeChannel){
            if(!ticket.blocked)events.emit("native_priority",c);
            ticket.blocked=true;
            titleSkip("title_skip_native");return std::nullopt;
        }
        if(!ticket.blocked)events.emit("native_overlap",c);
        ticket.blocked=true;
    }
    if(ticket.quiet){titleSkip("title_skip_quiet");return std::nullopt;}
    // Only the native lane shares the game's pending subtitle queue.
    // Custom HUD, notifications and overhead do not wait on unrelated native requests.
    if(nativeChannel&&queuedOther&&!keep&&!presenting()){
        if(!ticket.waiting)events.emit("queue_wait",c);
        ticket.waiting=true;titleSkip("title_skip_queue");return std::nullopt;
    }
    const bool rolling=c.rollingUntil&&canRoll();
    const auto boundary=rolling?c.rollingUntil:c.end;
    if(c.position>=boundary||(ticket.deadline&&events.now()>=ticket.deadline)){
        ticket.done=true;titleSkip("title_skip_expired");return std::nullopt;
    }
    // The next lyric is selected by the source clock, never by a
    // timer. Bound the last frame if the script stops ticking.
    auto end=events.now()+(rolling?750u:boundary-c.position);
    if(ticket.deadline)end=std::min(end,ticket.deadline);
    // Only gate a new sentence. A decoder can hand off the last few
    // frames to a new ticket while the original toast is still alive.
    const auto remaining=end-events.now();
    constexpr uint32_t minTailMs=200;
    if(ticket.resumedCue&&ticket.noticeSent&&notification()&&!notifying())return std::nullopt;
    // A cancelled broadcast returning for only its tail should not
    // pop a second toast. Original short lines still get a first show.
    if(c.kind>=2&&ticket.noticeSent&&notification()&&
       !notifying()&&remaining<400){
        ticket.done=true;events.emit("notice_tail",c,0,remaining);titleSkip("title_skip_tail");return std::nullopt;
    }
    if(!keep&&!presenting()&&remaining<minTailMs&&
       (remaining<30||(c.end>c.start&&c.end-c.start>2*minTailMs))){
        const bool continuation=notification()&&continuesNotification(end);
        if(!continuation){
            ticket.done=true;events.emit("too_late",c,0,remaining);titleSkip("title_skip_late");return std::nullopt;
        }
    }
    if(!keep&&std::any_of(nextLines.begin(),nextLines.end(),[&](auto& x){
        return x.cue==c.cue&&x.id==c.id&&(std::max(x.position,c.position)-std::min(x.position,c.position))<100;
    })){titleSkip("title_skip_duplicate");return std::nullopt;}
    return end;
}

} // namespace dialogue
