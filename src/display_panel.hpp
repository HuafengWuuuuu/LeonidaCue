#pragma once
#include "hud.hpp"
#include "menu.hpp"
#include <atomic>
#include <cstdint>
#include <utility>

namespace caption {
struct EditPreview {
    Layout style=defaults;
    int selected=-1;

    void setSupersample(int value){
        for(auto& anchor:style)anchor.type.supersample=value;
    }
    bool sameRendering(const EditPreview& other)const{
        return selected==other.selected&&std::equal(style.begin(),style.end(),other.style.begin(),
            [](const auto& a,const auto& b){return a==b&&a.type.sameRaster(b.type);});
    }
};

template<class Value>
struct PreviewCommand {
    uint64_t generation;
    Value value;
};

struct PreviewSnapshot {
    uint64_t generation;
    EditPreview edit;
    menu::Model model;
    menu::Pointer pointer;
};

// Commands, snapshots and geometry share the display's frame mutex with
// caption rows. Timing and paint flags can also be read without that mutex.
class DisplayPanel {
public:
    uint64_t nextGeneration()const{return generation+1;}
    int selected()const{return edit.selected;}
    const EditPreview& editPreview()const{return edit;}
    bool hidden()const{return model.page==menu::Page::Hidden;}
    bool painted()const{return panelPainted.load();}
    uint64_t deadline()const{return pageDeadline.load();}
    uint64_t retryAt()const{return retryUntil.load();}
    void retryAfter(uint64_t now){retryUntil=now+250;}

    void submit(const PreviewCommand<EditPreview>& command){
        if(!accept(command.generation))return;
        edit=command.value;
        if(edit.selected<0||edit.selected>=4)edit.selected=-1;
    }
    void submit(PreviewCommand<menu::Model> command,uint64_t (*clockMs)()){
        if(!accept(command.generation))return;
        if(command.value.layoutKey()!=model.layoutKey())layoutGeneration=command.generation;
        if(command.value.page!=model.page){
            // Only an already painted panel can bridge a change of page.
            const auto hidden=menu::Page::Hidden;
            pageDeadline=panelPainted&&model.page!=hidden&&command.value.page!=hidden?clockMs()+150:0;
            panelPainted=false;
        }
        model=std::move(command.value);
    }
    void submit(const PreviewCommand<menu::Pointer>& command){
        if(!accept(command.generation))return;
        pointer=command.value;
    }
    PreviewSnapshot snapshot(uint64_t now)const{
        return {generation,edit,retryAt()<=now?model:menu::Model{},pointer};
    }
    menu::Frame geometry()const{
        auto result=frame;
        if(frameGeneration<layoutGeneration&&result.page==model.page){
            result.controls.clear();
            result.captionHandles=false;
            result.yu7Box={};
        }
        return result;
    }
    void clearGeometry(){frame={};}
    void completeFrame(uint64_t paintedGeneration,menu::Frame geometry,bool ok,menu::Page page){
        // Pointer and cosmetic updates can arrive during an otherwise valid
        // paint. Geometry-changing updates require a frame of their own.
        if(paintedGeneration<layoutGeneration)return;
        frame=std::move(geometry);
        frameGeneration=paintedGeneration;
        panelPainted=ok&&page!=menu::Page::Recording;
        pageDeadline=0;
    }
    void invalidatePaint(){
        pageDeadline=0;
        panelPainted=false;
    }

private:
    bool accept(uint64_t next){
        if(next<=generation)return false;
        generation=next;
        return true;
    }
    uint64_t generation{},layoutGeneration{},frameGeneration{};
    EditPreview edit;
    menu::Model model;
    menu::Pointer pointer;
    menu::Frame frame;
    std::atomic_bool panelPainted{};
    std::atomic<uint64_t> pageDeadline{},retryUntil{};
};
}
