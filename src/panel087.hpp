#pragma once
namespace lc {
struct RepeatKey {
    P next{},began{};
    bool pressed{};
    bool hit(bool down,P now,bool repeat=true){
        if(!down){pressed=false;return false;}
        if(!pressed){pressed=true;began=now;next=now+420;return true;}
        if(!repeat||now<next)return false;
        next=now+(now-began>=1400?80:145);return true;
    }
};
}
