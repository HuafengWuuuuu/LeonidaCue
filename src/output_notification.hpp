#pragma once

#include "dialogue_policy.hpp"
#include "vise.h"

namespace dialogue {

struct NotificationRow {
    cue::Choice line;
    uint64_t key{},until{},missingSince{},clockProof{};
    bool preview{};
    bool sameBroadcast(const cue::Choice& n,uint64_t end)const{
        return !preview&&line.kind>=2&&line.station&&line.station==n.station&&line.track==n.track&&
            line.kind==n.kind&&line.id==n.id&&line.cue==n.cue&&line.end==n.end&&
            std::max(end,until)-std::min(end,until)<=40;
    }
    bool operator==(const NotificationRow& other)const{
        return key==other.key&&line.kind==other.line.kind&&line.text==other.line.text;
    }
};

class NotificationOutput {
    const vise_host_api_v1* host_;
    std::vector<NotificationRow> notifications_;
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
    void publishNotifications(std::vector<NotificationRow> rows,const Events& events){
        // Update timing and source identity even when the game keeps the same toast.
        if(rows==notifications_){notifications_=std::move(rows);return;}
        if(!host_||!host_->emit_event)return;
        const auto remainingMs=[now=events.now()](const NotificationRow& row){
            return row.until>now?row.until-now:0;
        };
        std::string payload=events.requestsReceipt()?"{\"receipt\":true,\"items\":[":"{\"items\":[";
        for(size_t i=0;i<rows.size();++i){
            if(i)payload+=',';
            const auto& row=rows[i];
            payload+="{\"token\":"+std::to_string(row.key)+
                ",\"kind\":"+std::to_string(row.line.kind)+
                ",\"remainingMs\":"+std::to_string(remainingMs(row))+
                ",\"text\":\""+json(row.line.text)+"\"}";
        }
        payload+="]}";
        static constexpr std::string_view event="leonida.caption.notification";
        if(host_->emit_event(host_->ctx,{event.data(),event.size()},{payload.data(),payload.size()},0)!=VISE_OK){
            events.emit("notice_error");
            return;
        }
        for(const auto& row:rows)if(std::find(notifications_.begin(),notifications_.end(),row)==notifications_.end())
            events.emit("notice_submit",row.line,uint32_t(row.key),remainingMs(row));
        for(const auto& old:notifications_)if(std::find(rows.begin(),rows.end(),old)==rows.end())
            events.emit("notice_remove",old.line,uint32_t(old.key),remainingMs(old));
        notifications_=std::move(rows);
    }

public:
    explicit NotificationOutput(const vise_host_api_v1* host) : host_(host) {}

    bool empty() const { return notifications_.empty(); }
    bool retains(unsigned kind)const{
        return std::ranges::any_of(notifications_,[kind](const auto& row){
            return !row.preview&&row.line.kind==kind;
        });
    }
    void clear(const Events& events) { publishNotifications({},events); }
    bool presenting(uint64_t token)const{
        return std::any_of(notifications_.begin(),notifications_.end(),[&](const auto& n){return n.line.token==token;});
    }

    bool continues(const Choice& line,uint64_t end,uint64_t now) const {
        return std::any_of(notifications_.begin(),notifications_.end(),[&](const auto& old){
            return old.until>now&&old.sameBroadcast(line,end);
        });
    }

    template<class Enabled>
    void syncNotifications(std::vector<NotificationRow> rows,const std::vector<Ticket*>& options,
                           const Originals& originals,const Events& events,Enabled enabled){
        // A new decoder ticket can still represent the same broadcast sentence.
        // Match its resource, station and predicted end, never its text alone.
        for(auto& old:notifications_){
            const auto& c=old.line;
            if(old.until<=events.now()||!enabled(c.kind)||originals.contains(c.plain))continue;
            auto match=std::find_if(rows.begin(),rows.end(),[&](const auto& row){
                return row.line.token==c.token||old.sameBroadcast(row.line,row.until);
            });
            if(match!=rows.end()){
                if(old.missingSince||match->line.token!=c.token)
                    events.emit("notice_resume",match->line,0,old.key);
                match->key=old.key;
                match->until=std::min(old.until,match->until);
                for(auto p:options)if(p->line.token==match->line.token)p->deadline=match->until;
                continue;
            }
            // A missing meter read or a temporary leader with no admitted line
            // must not cancel and replay a toast. Never delay a replacement.
            if(old.preview||c.kind<2||std::any_of(rows.begin(),rows.end(),[&](auto& r){return r.line.kind==c.kind;}))continue;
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
                const auto until=events.now()+(n.end-n.position);
                const bool aligned=old.sameBroadcast(n,until);
                if(n.token!=c.token&&!aligned)continue;
                // A continuing ticket has already passed the playback reset
                // checks. Its game clock may advance slower than wall time.
                // The 40 ms alignment test still applies to decoder changes.
                if(p->noticeAdvancing&&(n.token==c.token||aligned)&&n.position>c.position){
                    old.clockProof=events.now();
                    old.until=std::min(old.until,until);
                    old.line.position=n.position;
                }else if(!p->noticeGap)stop=true;
            }
            if(stop)continue;
            if(!old.missingSince)old.missingSince=events.now();
            const auto gap=events.now()-old.missingSince;
            if(gap<150||(gap<400&&old.clockProof&&events.now()-old.clockProof<=200))
                rows.push_back(old);
        }
        publishNotifications(std::move(rows),events);
    }
};

} // namespace dialogue
