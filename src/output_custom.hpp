#pragma once

#include "dialogue_policy.hpp"
#include "display.hpp"

namespace dialogue {

class CustomOutput {
    CaptionDisplay& display_;
    std::vector<Ticket> pedestrians_;
    uintptr_t manager_{};

public:
    explicit CustomOutput(CaptionDisplay& display) : display_(display) {}

    bool hasRows() const { return display_.hasRows(); }
    bool hasPedestrians() const { return !pedestrians_.empty(); }
    bool presenting(uint64_t token) const { return display_.presenting(token); }
    bool confirmed(uint64_t token) const { return presenting(token)&&display_.visible(token); }

    unsigned available() const { return display_.available(); }

    bool uses(unsigned kind,unsigned lanes) const {
        return kind<display_.anchors.size()&&(lanes&(1u<<kind))&&display_.anchors[kind].custom;
    }

    template<class Confirm>
    void observe(uintptr_t manager,Confirm confirm) {
        if(manager_==manager){
            for(const auto& ticket:pedestrians_)
                if(display_.visible(ticket.line.token))confirm(ticket);
        }
        pedestrians_.clear();
    }

    void stage(std::vector<CaptionDisplay::Row>& rows,const Choice& line,const Ticket& ticket,
               const Events& events) {
        if(!presenting(line.token))events.emit("hud_submit",line,uint32_t(ticket.letter),ticket.deadline-events.now());
        rows.push_back(display_.formatCurrent(line,ticket.deadline,ticket.letter,ticket.observation));
        if(line.kind==1)pedestrians_.push_back(ticket);
    }
    void stageOverhead(std::vector<caption::OverheadRow>& rows,const Choice& line,const Ticket& ticket,
                       const Events& events,const lc::overhead::SlotSnapshot& slot){
        if(!presenting(line.token))events.emit("hud_submit",line,uint32_t(ticket.letter),ticket.deadline-events.now());
        rows.push_back({display_.formatCurrent(line,ticket.deadline,ticket.letter,ticket.observation),slot});
    }

    void setManager(uintptr_t manager) { manager_=manager; }

    template<class Suppressed>
    void publish(std::vector<CaptionDisplay::Row> rows,uint64_t now,const Originals& originals,
                 bool lyricsResolved,Suppressed suppressed,std::vector<caption::OverheadRow> overhead={},
                 const lc::overhead::Routing* routing=nullptr) {
        std::erase_if(rows,[&](const auto& row){return suppressed(row.token);});
        std::erase_if(overhead,[&](const auto& entry){return suppressed(entry.row.token);});
        std::sort(overhead.begin(),overhead.end(),[](const auto& a,const auto& b){
            return std::tie(a.slot.distanceCm,a.slot.token)<std::tie(b.slot.distanceCm,b.slot.token);
        });
        display_.publish(std::move(rows),now,&originals,lyricsResolved,std::move(overhead),routing);
    }

    void publishIdle(uint64_t now) { display_.publish({},now); }

    void clear() {
        pedestrians_.clear();
        display_.clear();
    }
};

} // namespace dialogue
