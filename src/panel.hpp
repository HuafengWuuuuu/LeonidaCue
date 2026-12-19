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
struct LayoutKeys {
    bool toggle{},save{},left{},right{},up{},down{},align{},less{},more{},fast{};
};
struct LayoutEditor {
    bool active{};
    U message{}; // 1 saved, 2 cancelled, 3 write error, 4 HUD unavailable
    CaptionDisplay::Layout original{};
    RepeatKey held[9]{};
    bool input(CaptionDisplay* display,bool panel,bool local,P now,U selected,
               const LayoutKeys& input,const bool* hits){
        bool down[]={input.toggle,input.save,input.left,input.right,input.up,input.down,input.align,input.less,input.more};
        bool press[9]{};
        for(int i=0;i<9;i++)press[i]=held[i].hit(down[i],now,i>=2&&i!=6)&&local&&panel;
        if(!active){
            if(!panel)message=0;
            if(!press[0])return false;
            if(!display||!display->ready()){message=4;return true;}
            original=display->anchors;active=true;message=0;
        }else if(!display||!local||!panel||press[0]||!display->ready()){
            if(display){display->anchors=original;display->preview(-1);}
            active=false;message=display&&display->ready()?2:4;
            return true;
        }else if(press[1]){
            if(display->save()){active=false;message=1;display->preview(-1);}
            else message=3;
            return true;
        }else{
            auto& a=display->anchors[selected];
            int step=input.fast?5:1;
            int dx=int(press[3])-int(press[2]),dy=int(press[5])-int(press[4]);
            int scale=int(hits[0])-int(hits[1]),opacity=int(press[8])-int(press[7]);
            if(hits[2])a.custom=!a.custom;
            else if(hits[3]){bool mode=a.custom;a=caption::defaults[selected];a.custom=mode;}
            else if(dx||dy||scale||opacity||press[6]){
                a.custom=true;
                a.x=std::clamp(a.x+dx*step,1,99);a.y=std::clamp(a.y+dy*step,1,99);
                a.scale=std::clamp(a.scale+5*scale,50,200);
                a.backdrop=std::clamp(a.backdrop+5*opacity,0,100);
                if(press[6])a.align=(a.align+1)%3;
            }
        }
        display->preview(int(selected));
        return true;
    }
};
}
