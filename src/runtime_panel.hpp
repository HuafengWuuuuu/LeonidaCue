#pragma once
#include "runtime_core.hpp"

namespace lc {
inline const auto& builtinPresetsFor(int kind){
 static const std::array entries{caption::presets::builtins(0),caption::presets::builtins(1),
                                 caption::presets::builtins(2),caption::presets::builtins(3)};
 return entries[kind];
}

inline void bindPresetFonts(caption::Anchor& anchor,int kind,const caption::Fonts& fonts){
 fonts.select(anchor.type,anchor.type.slot);
 if(kind==3)fonts.select(anchor.lyrics3dStyle.type,anchor.lyrics3dStyle.type.slot);
}

inline menu::Page Runtime::panelPage()const{
 if(toolsOpen&&testMode)return menu::Page::Tools;
 if(generalOpen)return menu::Page::General;
 if(presetsOpen)return menu::Page::Presets;
 if(live.selected==3&&lyrics3dPage)return menu::Page::Lyrics3D;
 return appearanceOpen?menu::Page::Editor:menu::Page::Levels;
}

inline int& Runtime::scrollOffset(menu::Page page){
 const int subpage=page==menu::Page::Lyrics3D?int(menu::lyrics3DTabGroup(*lyrics3dPage)):int(live.selected);
 return panelScroll[int(page)][subpage];
}

inline bool Runtime::advancedOpen(menu::Page page)const{
 if(page==menu::Page::Lyrics3D)return panelAdvanced[int(menu::lyrics3DTabGroup(*lyrics3dPage))];
 return (page==menu::Page::Levels||page==menu::Page::Editor)&&panelAdvanced[int(menu::Lyrics3DGroup::Basic)];
}

inline int Runtime::panelScrollLimit(menu::Page page)const{
 return menu::scrollLimit(page,int(live.selected),live.ui->display.anchors[live.selected],
                          lyrics3dPage.value_or(menu::Lyrics3DGroup::Basic),advancedOpen(page));
}

inline bool Runtime::scrollTo(menu::Page page,int64_t offset){
 const int next=int(std::clamp<int64_t>(offset,0,panelScrollLimit(page)));
 auto& current=scrollOffset(page);
 if(next==current)return false;
 current=next;
 ++panelLayoutRevision;
 notify=0;
 return true;
}

inline void Runtime::controls(bool local,bool down,unsigned modifiers){
 unsigned presses=0;
 bool received=false;
 if(keyCount.load()){
  std::lock_guard lock(keyMutex);
  const auto now=GetTickCount64();
  const unsigned count=keyCount.exchange(0);
  for(unsigned i=0;local&&i<count;++i){
   const auto& key=keys[i];
   if(now-key.time>500)continue;
   received=true;
   if(toggle(key.down,true)&&key.chord==hotkey.mods)++presses;
  }
 }
 // A queued transition can be newer than the physical sample. Do not
 // synthesize a second edge from that sample. Poll when events are absent.
 if(!received&&toggle(down,local)&&modifiers==hotkey.mods)++presses;
 for(unsigned i=0;i<presses;++i)togglePanel();
}

inline void Runtime::togglePanel(){
 if(panel){closePanel();return;}
 openPanel();
}

inline void Runtime::openPanel(){
 mouse.focus={};
 activity={};
 panel=true;notify=0;
 if(layout.suspended){
  layout.active=true;layout.suspended=false;
  layout.restoreDraft(live.ui->display.anchors);
 }
 updatePreview();
}

inline void Runtime::closePanel(){
 panel=false;toolsOpen=false;generalOpen=false;notify=0;
 mouse.release();
 flushLevels();
 if(layout.active)finishEdit();
 if(!layout.suspended){appearanceOpen=false;lyrics3dPage.reset();presetsOpen=false;presetPage=0;}
 returnToPauseEntry();
}

inline void Runtime::returnToPauseEntry(){
 if(!std::exchange(pausePanel,false)||isStopping())return;
 const auto* api=live.hostApi();
 // Returning also closes the native page. Release ownership explicitly
 // if this host cannot restore focus to the entry.
 if(api->return_to_pause_entry&&api->return_to_pause_entry(api->ctx,pauseEntryHandle)==VISE_OK)return;
 if(!isStopping()&&api->set_pause_page_active)api->set_pause_page_active(api->ctx,pauseEntryHandle,0);
}

inline void Runtime::updatePreview(){
 if(!live.ui)return;
 auto& d=live.ui->display;
 const auto& a=d.anchors[live.selected];
 if(editingLayout())
  layout.styleTarget=menu::availableStyle(layout.styleTarget,live.selected,a,layout.options.showTitle);
 const auto page=panelPage();
 if(panel)scrollTo(page,scrollOffset(page));
 const bool previewPreset=page==menu::Page::Presets&&editingLayout()&&
                          (live.selected!=3||!a.lyrics3d.enabled);
 d.preview(panel&&a.custom&&(page==menu::Page::Editor||previewPreset)?int(live.selected):-1,
           editingLayout()?std::optional{layout.options.supersample}:std::nullopt);
}

inline void Runtime::beginEdit(){
 if(layout.active)return;
 auto& d=live.ui->display;
 layout={};layout.original=d.anchors;
 layout.options=LayoutEditor::Options::capture(d);layout.active=true;
}

inline caption::presets::CategoryPreset Runtime::currentPresetSnapshot(int kind)const{
 const auto& d=live.ui->display;
 const auto options=layout.active?layout.options:LayoutEditor::Options::capture(d);
 caption::presets::CategoryPreset snapshot{.anchor=d.anchors[kind]};
 if(kind<3)snapshot.speaker=options.labels[kind];
 else{snapshot.showTitle=options.showTitle;snapshot.showNotes=options.showNotes;}
 return snapshot;
}

inline void Runtime::finishEdit(bool discard){
 if(!layout.active)return;
 auto& d=live.ui->display;
 layout.restoreDraft(d.anchors);
 const auto previousLyrics3DPage=std::exchange(lyrics3dPage,std::nullopt);
 layout.active=false;appearanceOpen=false;notify=0;
 if(discard){
  d.anchors=layout.original;layout.undo.clear();layout.redo.clear();
  updatePreview();layout.message=2;return;
 }
 auto candidate=static_cast<const caption::DisplayConfig&>(d);
 layout.options.apply(candidate);
 if(candidate.save()){
  layout.options.apply(d);
  layout.undo.clear();layout.redo.clear();updatePreview();layout.message=1;return;
 }
 // Restore the live configuration and retain the draft for explicit reopen.
 layout.park(d.anchors);
 layout.message=3;layout.suspended=true;panel=false;appearanceOpen=!previousLyrics3DPage&&!presetsOpen;mouse.release();
 lyrics3dPage=previousLyrics3DPage;
 updatePreview();
 returnToPauseEntry();
}

inline bool Runtime::saveContent(){
 const auto& d=live.ui->display;
 if(!layout.active)return d.save();
 auto committed=static_cast<const caption::DisplayConfig&>(d);
 committed.anchors=layout.original;
 return committed.save();
}

// A General-page edit writes the committed display config even with an
// appearance draft parked in memory. Update both history stacks after saving
// so restoring a layout can never bring back the previous General setting.
template<class T>
inline void Runtime::setGeneralOption(T caption::DisplayConfig::*field,T LayoutEditor::Options::*draft,T value){
 auto& display=live.ui->display;
 const auto previous=display.*field;
 if(previous==value)return;
 display.*field=value;
 if(!saveContent()){
  display.*field=previous;
  layout.message=3;
  return;
 }
 if(layout.active){
  layout.options.*draft=value;
  for(auto* history:{&layout.undo,&layout.redo})
   for(auto& step:*history)if(step.options)(*step.options).*draft=value;
 }
 layout.message=0;
 updatePreview();
}

inline caption::Anchor Runtime::resetAnchor()const{
 const auto& d=live.ui->display;
 auto a=caption::defaults[live.selected];
 a.mode(menu::mode(d.anchors[live.selected]));
 d.fonts.select(a.type,0);
 if(live.selected==3)d.fonts.select(a.lyrics3dStyle.type,0);
 return a;
}

inline caption::Anchor resetLyrics3DSettings(caption::Anchor current,const caption::Anchor& defaults){
 const caption::lyrics3d::PanoramaConfig panorama=current.lyrics3d;
 const auto visualStyle=current.lyrics3d.visualStyle;
 current.lyrics3d=defaults.lyrics3d;
 static_cast<caption::lyrics3d::PanoramaConfig&>(current.lyrics3d)=panorama;
 current.lyrics3d.visualStyle=visualStyle;
 current.lyrics3dStyle=defaults.lyrics3dStyle;
 current.lyrics3DAudioScope=defaults.lyrics3DAudioScope;
 return current;
}

inline void Runtime::flushLevels(){
 if(!levelsBefore)return;
 if(!live.saveLevels()){
  for(unsigned i=0;i<live.thresholds.size();++i){
   auto revision=live.thresholds[i].revision;
   live.thresholds[i]=(*levelsBefore)[i];live.thresholds[i].revision=revision+1;
  }
  layout.message=4;live.trace.event("level_save_failed");
 }else layout.message=0;
 levelsBefore.reset();notify=0;
}

inline void Runtime::setLimit(int n,bool toggle,bool reset,bool dragging,bool toggleCategory){
 if(live.selected>=live.thresholds.size())return;
 if(!levelsBefore)levelsBefore=live.thresholds;
 const bool enable=!std::all_of(live.thresholds.begin(),live.thresholds.end(),[](auto& s){return s.enabled;});
 for(unsigned i=0;i<live.thresholds.size();++i){
  auto& setting=live.thresholds[i];
  if(toggle)setting.enabled=enable;
  else if(i!=live.selected)continue;
  else if(toggleCategory)setting.enabled=!setting.enabled;
  else setting.db=reset?Live::defaults[i].db:std::clamp(n,-90,0);
  ++setting.revision;
  cue::Choice id;id.kind=i;
  live.trace.event("level_setting",id,setting.enabled,U(-setting.db));
 }
 if(!dragging)flushLevels();
 notify=0;
}

inline void Runtime::pointer(const menu::Frame& f,float x,float y,bool button,P tickNow){
 using enum menu::Action;
 auto& d=live.ui->display;
 bool edge=button&&!mouse.pressed;
 mouse.pressed=button;
 const auto drag=mouse.drag.action;
 const bool wheelBlocked=mouse.drag.track.w||drag==ScrollThumb||drag==Move||drag==Text||drag==Corner||
                         drag==WidthLeft||drag==WidthRight||drag==Yu7Drag||drag==Yu7Corner;
 const int64_t wheel=mouse.route.takeWheel(wheelBlocked||!panel);
 if(!button){flushLevels();mouse.drag={};}
 const auto page=panelPage();
 if(!panel||!f.vw||!f.vh||f.page!=page||f.selection!=int(live.selected))return;
 const menu::Hit scrollTarget{{f.body.x,f.body.y,f.panel.x+f.panel.w-f.body.x,f.body.h}};
 if(wheel&&scrollTarget.contains(x,y)&&scrollTo(page,scrollOffset(page)-wheel*48))return;
 if(!button)return;
 if(edge){
  const auto& current=d.anchors[live.selected];
  if(f.layoutRevision!=panelLayoutRevision||
     f.panorama!=menu::panoramaControls(page,int(live.selected),current))return;
  if(f.modeIndex!=menu::mode(current)||
     (page==menu::Page::Editor&&current.custom&&f.styleTarget!=
      menu::availableStyle(layout.styleTarget,live.selected,current,layout.options.showTitle)))return;
  if(page==menu::Page::Levels&&live.selected==3&&f.lyricAppearanceBand!=d.lyricAppearanceBand)return;
  if(page==menu::Page::Lyrics3D&&
     (f.lyrics3dGroup!=*lyrics3dPage||f.lyrics3dEnabled!=current.lyrics3d.enabled||
      f.lyrics3dStyle!=current.lyrics3dStyle||f.lyrics3dAudioScope!=current.lyrics3DAudioScope||
      f.lyrics3dOriginalTarget!=menu::effectiveLyrics3DOriginalTarget(current,lyrics3dOriginalTarget)||
      f.lyrics3dFollowPos!=current.lyrics3d.followPosition||f.lyrics3dFollowView!=current.lyrics3d.followView||
      f.lyrics3dGround!=current.lyrics3d.aboveGround||
      f.lyrics3dFacing!=current.lyrics3d.facingMode||f.lyrics3dVisualStyle!=current.lyrics3d.visualStyle||
      f.lyrics3dStyleId!=current.lyrics3d.styleId))return;
  if(page==menu::Page::Presets&&(f.presetPage!=presetPage||f.presetRevision!=presetRevision))return;
  mouse.drag=f.hit(x,y,live.selected);mouse.start={x,y};
  auto i=mouse.drag.index;
  auto action=mouse.drag.action;
  if(action==None)return;
  notify=0;
  if(action==Select||action==Text||action==Corner)live.selected=i;
  auto& a=d.anchors[live.selected];mouse.original=a;layout.changed=false;
  switch(action){
   case Close:closePanel();return;
   case Move:mouse.drag.area=f.panel;break;
   case ScrollThumb:
    mouse.scrollAtPress=scrollOffset(page);mouse.scrollTravel=f.scrollTravel;
    break;
   case Advanced:
    if(page==menu::Page::Lyrics3D||page==menu::Page::Levels||page==menu::Page::Editor){
     auto& expanded=panelAdvanced[page==menu::Page::Lyrics3D?int(menu::lyrics3DTabGroup(*lyrics3dPage)):
                                                          int(menu::Lyrics3DGroup::Basic)];
     expanded=!expanded;
     scrollTo(page,scrollOffset(page));
     ++panelLayoutRevision;
    }
    break;
   case Select:
    toolsOpen=false;generalOpen=false;
    if(live.selected!=U(f.selection)){presetsOpen=false;presetPage=0;}
    if(live.selected!=3)lyrics3dPage.reset();
    break;
   case Content:appearanceOpen=false;lyrics3dPage.reset();presetsOpen=false;break;
   case Layout:appearanceOpen=true;lyrics3dPage.reset();presetsOpen=false;beginEdit();break;
   case Lyrics3DTab:
    appearanceOpen=false;presetsOpen=false;
    if(!lyrics3dPage)lyrics3dPage=menu::Lyrics3DGroup::Basic;
    break;
   case PresetsTab:
    appearanceOpen=false;lyrics3dPage.reset();presetsOpen=true;presetPage=0;
    break;
   case PresetApplyBuiltin:case PresetApplyUser:{
    if(page!=menu::Page::Presets)break;
    const int kind=int(live.selected);
    const auto& list=action==PresetApplyBuiltin?builtinPresetsFor(kind):presets.user[kind];
    if(i<0||i>=int(list.size()))break;
    const auto& preset=list[i];
    beginEdit();
    const auto previousOptions=layout.options;
    a=preset.anchor;
    bindPresetFonts(a,kind,d.fonts);
    if(kind<3)layout.options.labels[kind]=preset.speaker;
    else{layout.options.showTitle=preset.showTitle;layout.options.showNotes=preset.showNotes;}
    layout.remember(live.selected,mouse.original,a,previousOptions);
    layout.message=0;
    break;
   }
   case PresetPageStep:
    if(page==menu::Page::Presets)
     presetPage=std::clamp(presetPage+i,0,menu::presetPages(int(live.selected),int(presets.user[live.selected].size()))-1);
    break;
   case PresetSaveNew:case PresetOverwrite:case PresetDelete:{
    if(page!=menu::Page::Presets)break;
    const int kind=int(live.selected);
    auto updated=presets;
    const bool changed=action==PresetSaveNew?updated.add(kind,currentPresetSnapshot(kind)):
                       action==PresetOverwrite?updated.overwrite(kind,i,currentPresetSnapshot(kind)):
                       updated.remove(kind,i);
    if(!changed)break;
    if(!updated.save(presetsPath)){layout.message=7;break;}
    presets=std::move(updated);
    ++presetRevision;
    const int last=menu::presetPages(kind,int(presets.user[kind].size()))-1;
    presetPage=action==PresetSaveNew?last:std::min(presetPage,last);
    layout.message=0;
    break;
   }
   case Lyrics3DGroup:*lyrics3dPage=static_cast<menu::Lyrics3DGroup>(i);break;
   case Lyrics3DState:*lyrics3dPage=menu::Lyrics3DGroup(int(menu::Lyrics3DGroup::Style)+i);break;
   case Lyrics3DStyleTarget:
    if(current.lyricPolicy(true).language==caption::Dual)lyrics3dOriginalTarget=i==1;
    break;
   case LyricAppearanceBand:
    d.lyricAppearanceBand=std::clamp(i,0,2);
    break;
   case SelectStyle:{
    const auto target=static_cast<menu::StyleTarget>(i);
    if(menu::styleAvailable(target,live.selected,a,layout.options.showTitle))
     layout.styleTarget=target;
    break;
   }
   case Save:if(editingLayout())finishEdit();return;
   case Cancel:if(editingLayout())finishEdit(true);return;
   case Undo:case Redo:
    if(editingLayout())layout.restore(action==Undo,d.anchors,live.selected);
    if(live.selected!=U(f.selection))presetPage=0;
    if(live.selected!=3)lyrics3dPage.reset();
    break;
   case NativePreview:
    if((page==menu::Page::Levels||page==menu::Page::Editor)&&!a.custom){
     live.trace.now=us()/1000;
     const bool available=targetState=="ready"&&live.initialized&&!live.disabled&&
                          !(tickNow?live.previewPaused(tickNow):live.previewPaused());
     layout.message=live.ui->previewNative(live.selected,live.trace,available,
                                          layout.active?layout.options.showNotes:d.showNotes,
                                          layout.active?layout.options.showTitle:d.showTitle)?5:6;
    }
    return;
   case FilterCategory:setLimit(0,false,false,false,true);break;
   case Filter:setLimit(0,true);break;
   case General:generalOpen=true;toolsOpen=false;break;
   case Diagnostics:if(testMode){toolsOpen=true;generalOpen=false;}break;
   case Record:recordClick=testMode;break;
   case Capture:captureClick=testMode;break;
   case Marker:if(testMode&&probe)probe->marker=i+1;break;
   case Mode:case Align:case Bilingual:case LyricsStyle:case Overhead:case MusicScope:
   case Lyrics2DReveal:case Lyrics2DEstimate:case RollingEasing:case LyricAppearanceReset:
   case CustomColor:case GlowNight:case RadialBackdrop:
   case PrimaryTrack:case Lyrics3DPrimaryTrack:case FilterStaffLines:case FallbackNextLine:
   case MusicNotes:case SongTitle:case SmoothMotion:case Supersample:case CenterX:case AutoWidth:
   case FaceStep:case InkColor:case ApplyType:case Reset:case ResetStyle:
   case Lyrics3DEnabled:case Lyrics3DRange:case Lyrics3DFallback:case Lyrics3DGround:
   case Lyrics3DFollowPos:case Lyrics3DFollowView:case Lyrics3DFacing:case Lyrics3DBackside:
   case Lyrics3DCinematic:case Lyrics3DAvoidEntity:
   case Lyrics3DTransition:case Lyrics3DStayOnScreen:case Lyrics3DCutFade:
   case Lyrics3DLanguage:case Lyrics3DAlign:case Lyrics3DShowTitle:case Lyrics3DShowNotes:
   case Lyrics3DReset:case Lyrics3DFont:case Lyrics3DInk:
   case Lyrics3DSongStyle:case Lyrics3DReveal:case Lyrics3DEstimate:case Lyrics3DWordPresentation:
   case Lyrics3DStateColor:
   case Lyrics3DYu7Theme:case Lyrics3DYu7ZhFont:
   case Lyrics3DYu7EnFont:case Lyrics3DYu7Sparkles:case Lyrics3DYu7AmbientBar:case Lyrics3DYu7Karaoke:
   case Lyrics3DYu7ResetPos:{
    if(action==Reset&&page==menu::Page::Levels){
     setLimit(0,false,true);
     break;
    }
    if(action==Mode&&menu::mode(a)==i)break;
    if(action==LyricsStyle&&int(a.lyrics2DStyle())==i)break;
    if(action==Overhead&&a.overhead==i)break;
    if(action==SmoothMotion){
     setGeneralOption(&caption::DisplayConfig::smoothMotion,&LayoutEditor::Options::smoothMotion,!d.smoothMotion);
     return;
    }
    if(action==Supersample){
     setGeneralOption(&caption::DisplayConfig::supersample,&LayoutEditor::Options::supersample,
                      caption::normalizeSupersample(i));
     return;
    }
    beginEdit();
    const auto previousOptions=layout.options;
    switch(action){
     case Mode:a.mode(i);break;
     case Align:a.align=i;break;
     case Bilingual:a.language=i;break;
     case PrimaryTrack:a.primaryTrack=caption::display_fields::primaryTrack.decode<caption::PrimaryTrack>(i);break;
     case Lyrics3DPrimaryTrack:
      a.lyrics3dStyle.primaryTrack=caption::display_fields::primaryTrack.decode<caption::PrimaryTrack>(i);break;
     case FilterStaffLines:a.filterStaffLines=!a.filterStaffLines;break;
     case FallbackNextLine:a.fallbackNextWhenNoTranslation=!a.fallbackNextWhenNoTranslation;break;
     case LyricsStyle:{
      a.setLyrics2DStyle(caption::display_fields::style2D(i));
      break;
     }
     case Lyrics2DReveal:
      a.lyrics2DRevealMode=caption::display_fields::reveal2D.decode<caption::lyrics::LyricRevealMode>(i);break;
     case Lyrics2DEstimate:a.lyrics2DAllowEstimatedFallback=!a.lyrics2DAllowEstimatedFallback;break;
     case RollingEasing:
      a.rollingEasing=caption::display_fields::rollingEasing.decode<caption::lyrics::RollingEasing>(i);break;
     case LyricAppearanceReset:
      a.lyrics2DTriState.band(i)=caption::defaults[3].lyrics2DTriState.band(i);break;
     case Overhead:a.overhead=i;break;
     case MusicNotes:layout.options.showNotes=i;break;
     case SongTitle:layout.options.showTitle=a.custom?!layout.options.showTitle:i;break;
     case CenterX:a.x=50;a.xFine=0;a.align=1;break;
     case AutoWidth:
      if(a.widthBP)a.widthBP=0;
      else a.widthBP=std::clamp(int(std::round(10000*std::max(48.f,f.captions[live.selected].w+6)/f.vw)),
                                menu::minWidthBP,menu::maxWidthBP);
      break;
     case FaceStep:d.fonts.cycle(a.type,i);break;
     case InkColor:{
      auto style=menu::subStyle(a,layout.styleTarget);
      style.ink=i;style.customInkRgb=-1;
      menu::setSubStyle(a,layout.styleTarget,style);
      break;
     }
     case ResetStyle:{
      const auto& defaults=caption::defaults[live.selected];
      switch(layout.styleTarget){
       case menu::StyleTarget::Next:a.nextScale=defaults.nextScale;a.nextOpacity=defaults.nextOpacity;break;
       case menu::StyleTarget::Overhead:a.overheadScale=defaults.overheadScale;a.overheadBackdrop=defaults.overheadBackdrop;break;
       default:menu::setSubStyle(a,layout.styleTarget,menu::subStyle(defaults,layout.styleTarget));break;
      }
      break;
     }
     case ApplyType:layout.applyFont(d.anchors,live.selected,d.fonts);break;
     case Lyrics3DEnabled:a.lyrics3d.enabled=!a.lyrics3d.enabled;break;
     case MusicScope:a.musicAudioScope=caption::display_fields::audioScope.decode<caption::MusicAudioScope>(i);break;
     case Lyrics3DRange:a.lyrics3DAudioScope=caption::display_fields::audioScope.decode<caption::MusicAudioScope>(i);break;
     case CustomColor:{
      const auto color=menu::HudColor(i);
      const bool floating=page==menu::Page::Lyrics3D;
      const auto target=floating?(f.lyrics3dOriginalTarget?menu::StyleTarget::Original:menu::StyleTarget::Chinese):
          (layout.styleTarget==menu::StyleTarget::Title||layout.styleTarget==menu::StyleTarget::Original?
           layout.styleTarget:menu::StyleTarget::Chinese);
      auto& rgb=menu::hudColor(a,color,floating,target);
      rgb=rgb<0?menu::colorDefault(a,color,floating,target):-1;
      break;
     }
     case GlowNight:{
      auto& type=page==menu::Page::Lyrics3D?a.lyrics3dStyle.type:a.type;
      type.glowNightOnly=!type.glowNightOnly;
      break;
     }
     case RadialBackdrop:{
      auto& background=page==menu::Page::Lyrics3D?a.lyrics3dStyle.background:a.background;
      background.radial=!background.radial;
      break;
     }
     case Lyrics3DFallback:a.lyrics3d.fallbackOutsideCar=!a.lyrics3d.fallbackOutsideCar;break;
     case Lyrics3DFollowPos:a.lyrics3d.followPosition=!a.lyrics3d.followPosition;break;
     case Lyrics3DFollowView:a.lyrics3d.followView=!a.lyrics3d.followView;break;
     case Lyrics3DGround:a.lyrics3d.aboveGround=!a.lyrics3d.aboveGround;break;
     case Lyrics3DFacing:a.lyrics3d.facingMode=i;break;
     case Lyrics3DBackside:a.lyrics3d.backsideMode=i;break;
     case Lyrics3DCinematic:a.lyrics3d.cinematicMode=static_cast<caption::lyrics3d::CinematicMode>(i);break;
     case Lyrics3DAvoidEntity:a.lyrics3d.avoidEntityOverlap=!a.lyrics3d.avoidEntityOverlap;break;
     case Lyrics3DTransition:a.lyrics3d.transitionStyle=i;break;
     case Lyrics3DStayOnScreen:a.lyrics3d.stayOnScreen=!a.lyrics3d.stayOnScreen;break;
     case Lyrics3DCutFade:a.lyrics3d.cinematicCutFade=!a.lyrics3d.cinematicCutFade;break;
     case Lyrics3DYu7Theme:a.lyrics3d.yu7Theme=i;break;
     case Lyrics3DYu7ZhFont:a.lyrics3d.yu7ZhFont=i;break;
     case Lyrics3DYu7EnFont:a.lyrics3d.yu7EnFont=i;break;
     case Lyrics3DYu7Sparkles:a.lyrics3d.yu7Sparkles=!a.lyrics3d.yu7Sparkles;break;
     case Lyrics3DYu7AmbientBar:a.lyrics3d.yu7AmbientBar=!a.lyrics3d.yu7AmbientBar;break;
     case Lyrics3DYu7Karaoke:a.lyrics3d.yu7Karaoke=!a.lyrics3d.yu7Karaoke;break;
     case Lyrics3DYu7ResetPos:{
      constexpr caption::lyrics3d::PanoramaConfig defaults;
      a.lyrics3d.yu7PosX=defaults.yu7PosX;a.lyrics3d.yu7PosY=defaults.yu7PosY;
      break;
     }
     case Lyrics3DLanguage:a.lyrics3dStyle.language=i;break;
     case Lyrics3DSongStyle:a.lyrics3d.styleId=caption::display_fields::style3D(i);break;
     case Lyrics3DReveal:a.lyrics3dStyle.revealMode=caption::lyrics::LyricRevealMode(i);break;
     case Lyrics3DEstimate:a.lyrics3dStyle.allowEstimatedFallback=!a.lyrics3dStyle.allowEstimatedFallback;break;
     case Lyrics3DWordPresentation:a.lyrics3dStyle.wordPresentation=caption::Lyrics3DWordPresentation(i);break;
     case Lyrics3DStateColor:
      a.lyrics3dStyle.triState.band(menu::lyrics3DStateIndex(f.lyrics3dGroup)).colorRgb=caption::palette[i];
      break;
     case Lyrics3DAlign:a.lyrics3dStyle.align=i;break;
     case Lyrics3DShowTitle:a.lyrics3dStyle.showTitle=!a.lyrics3dStyle.showTitle;break;
     case Lyrics3DShowNotes:a.lyrics3dStyle.showNotes=!a.lyrics3dStyle.showNotes;break;
     case Lyrics3DFont:d.fonts.cycle(a.lyrics3dStyle.type,i);break;
     case Lyrics3DInk:
      if(f.lyrics3dOriginalTarget){
       a.lyrics3dStyle.originalStyle.ink=i;a.lyrics3dStyle.originalStyle.customInkRgb=-1;
      }else{
       a.lyrics3dStyle.type.ink=i;a.lyrics3dStyle.type.customInkRgb=-1;
      }
      break;
     case Lyrics3DReset:
      a=resetLyrics3DSettings(a,resetAnchor());
      break;
     case Reset:
      a=resetAnchor();
      if(a.custom)layout.options.smoothMotion=true;
      if(live.selected==3){layout.options.showNotes=1;layout.options.showTitle=1;}
      break;
     default:break;
    }
    if(action!=ApplyType)layout.remember(live.selected,mouse.original,a,previousOptions);
    break;
   }
   case Speaker:case Category:case Label:{
    auto oldLabels=d.labels;auto oldCategories=d.categories;bool old=d.showSpeaker;
    if(action==Category)d.categories[i]=!d.categories[i];
    else if(action==Label&&i>=0&&i<3){
     if(layout.active&&d.showSpeaker&&layout.options.labels[i]!=d.labels[i]){
      const auto previousOptions=layout.options;
      layout.options.labels[i]=!layout.options.labels[i];
      layout.remember(live.selected,a,a,previousOptions);
      break;
     }
     if(!d.showSpeaker){d.labels.fill(false);d.showSpeaker=true;}
     d.labels[i]=!d.labels[i];
    }else{
     d.showSpeaker=!d.showSpeaker;
     if(d.showSpeaker&&std::none_of(d.labels.begin(),d.labels.end(),[](bool on){return on;}))d.labels.fill(true);
    }
    if(!saveContent()){
     d.labels=oldLabels;d.categories=oldCategories;d.showSpeaker=old;layout.message=3;
    }else{
     if(layout.active)
      for(size_t slot=0;slot<d.labels.size();++slot){
       const bool replaceAll=action==Label&&!old;
       if(!replaceAll&&oldLabels[slot]==d.labels[slot])continue;
       layout.options.labels[slot]=d.labels[slot];
       for(auto* history:{&layout.undo,&layout.redo})
        for(auto& step:*history)if(step.options)step.options->labels[slot]=d.labels[slot];
      }
     layout.message=0;
    }
    break;
   }
   default:break;
  }
  updatePreview();
 }
 auto area=mouse.drag.area;
 if(!area.w)return;
 const auto track=mouse.drag.track;
 const auto& range=track.w?track:area;
 float fraction=std::clamp((x-range.x)/range.w,0.f,1.f);
 auto& a=d.anchors[live.selected];
 float dx=x-mouse.start.x,dy=y-mouse.start.y;
 if(mouse.drag.action==ScrollThumb){
  if(mouse.scrollTravel>0)
   scrollTo(page,mouse.scrollAtPress+std::lround(dy*panelScrollLimit(page)/mouse.scrollTravel));
 }else if(mouse.drag.action==Move){
  mouse.pos.dx=std::clamp((x-(mouse.start.x-mouse.drag.area.x))/f.vw,0.f,1-f.panel.w/f.vw);
  mouse.pos.dy=std::clamp((y-(mouse.start.y-mouse.drag.area.y))/f.vh,0.f,1-f.panel.h/f.vh);
 }else if(mouse.drag.action==Threshold){
  int db=int(std::round(fraction*90))-90;
  if(edge||live.thresholds[live.selected].db!=db)setLimit(db,false,false,true);
 }else{
  switch(mouse.drag.action){
   case Text:case Corner:case Scale:case Backdrop:case Opacity:case NextScale:case NextOpacity:
   case OverheadDistance:case OverheadScale:case WidthLeft:case WidthRight:case WidthSlider:
   case Weight:case Outline:case Lyrics3DSlider:case Yu7Drag:case Yu7Corner:case LyricOffset:case HudValue:
   case ColorChannel:case Lyrics3DWordSlots:case Lyrics3DStateValue:
   case RollingCounts:case LyricAppearanceValue:case LyricAppearanceColor:break;
   default:return;
  }
  beginEdit();
  auto before=a;
  switch(mouse.drag.action){
   case Text:
    a.x=std::clamp(mouse.original.x+int(std::round(dx*100/f.vw)),1,99);
    a.y=std::clamp(mouse.original.y+int(std::round(dy*100/f.vh)),1,99);
    if(dx||dy)a.xFine=0;
    break;
   case Corner:{
    float cx=area.x+area.w/2,cy=area.y+area.h/2;
    float dist=std::max(1.f,std::hypot(mouse.start.x-cx,mouse.start.y-cy));
    a.scale=std::clamp(int(std::round(mouse.original.scale*std::hypot(x-cx,y-cy)/dist)),50,200);
    break;
   }
   case Scale:case Opacity:case Weight:case Outline:{
    auto style=menu::subStyle(a,layout.styleTarget);
    switch(mouse.drag.action){
     case Scale:style.scale=50+int(std::round(fraction*150));break;
     case Opacity:style.opacity=int(std::round(fraction*100));break;
     case Weight:style.weight=400+100*int(std::round(fraction*4));break;
     case Outline:style.outline=std::round(fraction*60.f)/10.f;break;
     default:break;
    }
    menu::setSubStyle(a,layout.styleTarget,style);
    break;
   }
   case Backdrop:a.backdrop=int(std::round(fraction*100));break;
   case HudValue:{
    const auto field=menu::HudField(mouse.drag.index);
    menu::withHudValue(a,field,page==menu::Page::Lyrics3D,[&](const wchar_t*,caption::display_fields::Number spec,auto& value){
     using Value=std::remove_reference_t<decltype(value)>;
     value=spec.decode<Value>(spec.min+std::lround(fraction*(spec.max-spec.min)));
    });
    using enum menu::HudField;
    if(field==NpcTotal)a.overheadSlots=int(a.headSlots());
    if(field==HeadShrinkStart&&a.overheadShrinkEnd)
     a.overheadShrinkEnd=std::max(a.overheadShrinkStart,a.overheadShrinkEnd);
    if(field==HeadShrinkEnd&&a.overheadShrinkEnd)
     a.overheadShrinkStart=std::min(a.overheadShrinkStart,a.overheadShrinkEnd);
    if(field==HeadFadeStart)a.overheadFadeEnd=std::max(a.overheadFadeStart,a.overheadFadeEnd);
    if(field==HeadFadeEnd)a.overheadFadeStart=std::min(a.overheadFadeStart,a.overheadFadeEnd);
    break;
   }
   case ColorChannel:{
    const bool floating=page==menu::Page::Lyrics3D;
    const auto target=floating?(f.lyrics3dOriginalTarget?menu::StyleTarget::Original:menu::StyleTarget::Chinese):
        (layout.styleTarget==menu::StyleTarget::Title||layout.styleTarget==menu::StyleTarget::Original?
         layout.styleTarget:menu::StyleTarget::Chinese);
    auto& rgb=menu::hudColor(a,menu::HudColor(mouse.drag.index/3),floating,target);
    if(rgb<0)break;
    const int shift=16-8*(mouse.drag.index%3);
    rgb=(rgb&~(255<<shift))|(int(std::lround(fraction*255))<<shift);
    break;
   }
   case LyricOffset:{
    constexpr auto offset=caption::display_fields::lyricOffsetMs;
    a.lyricOffsetMs=offset.min+int(std::round(fraction*(offset.max-offset.min)));
    break;
   }
   case RollingCounts:{
    auto& value=mouse.drag.index?a.rollingNextLines:a.rollingPrevLines;
    value=int(std::lround(fraction*caption::display_fields::rollingNextLines.max));
    break;
   }
   case LyricAppearanceValue:{
    using Field=menu::LyricAppearanceField;
    constexpr int count=int(Field::Count);
    const auto index=mouse.drag.index;
    menu::withLyricAppearance(a.lyrics2DTriState.band(index/count),Field(index%count),
      [&](const wchar_t*,caption::display_fields::Number spec,float& value){
        value=spec.decode<float>(spec.min+std::lround(fraction*(spec.max-spec.min)));
      });
    break;
   }
   case LyricAppearanceColor:{
    const int index=mouse.drag.index,shift=16-8*(index%3);
    auto& color=a.lyrics2DTriState.band(index/3).colorRgb;
    color=(color&~(255u<<shift))|(uint32_t(std::lround(fraction*255))<<shift);
    break;
   }
   case Lyrics3DSlider:menu::setLyrics3DValue(a,mouse.drag.index,fraction,f.lyrics3dOriginalTarget);break;
   case Lyrics3DWordSlots:{
    constexpr auto slots=caption::display_fields::lyrics3DMaxWordSlots;
    a.lyrics3dStyle.maxWordSlots=slots.min+int(std::lround(fraction*(slots.max-slots.min)));
    break;
   }
   case Lyrics3DStateValue:{
    const int index=mouse.drag.index;
    auto& look=a.lyrics3dStyle.triState.band(menu::lyrics3DStateIndex(f.lyrics3dGroup));
    if(index<int(menu::lyrics3DStateFields.size())){
     const auto field=menu::lyrics3DStateFields[index];
     look.*menu::lyrics3DStateValues[index]=field.decode<float>(field.min+std::lround(fraction*(field.max-field.min)));
    }else{
     const int shift=16-8*(index-int(menu::lyrics3DStateFields.size()));
     look.colorRgb=(look.colorRgb&~(255u<<shift))|(uint32_t(std::lround(fraction*255))<<shift);
    }
    break;
   }
   case Yu7Drag:
    a.lyrics3d.yu7PosX=caption::display_fields::panoramaPosX.normalized(
        mouse.original.lyrics3d.yu7PosX+int(std::round(dx*100/f.vw)));
    a.lyrics3d.yu7PosY=caption::display_fields::panoramaPosY.normalized(
        mouse.original.lyrics3d.yu7PosY+int(std::round(dy*100/f.vh)));
    break;
   case Yu7Corner:{
    const auto [cx,cy]=mouse.drag.scaleCenter;
    float dist=std::max(1.f,std::hypot(mouse.start.x-cx,mouse.start.y-cy));
    a.lyrics3d.panoramaScale=std::clamp(
        int(std::round(mouse.original.lyrics3d.panoramaScale*std::hypot(x-cx,y-cy)/dist)),
        caption::display_fields::panoramaScale.min,caption::display_fields::panoramaDragMax);
    break;
   }
   case NextScale:a.nextScale=50+int(std::round(fraction*100));break;
   case NextOpacity:a.nextOpacity=int(std::round(fraction*100));break;
   case OverheadDistance:
    if(live.selected==1&&a.overhead)a.overheadDistance=5+int(std::round(fraction*35));
    break;
   case OverheadScale:
    if(live.selected==1&&a.overhead)a.overheadScale=50+int(std::round(fraction*150));
    break;
   case WidthLeft:case WidthRight:{
    if(!dx){a=mouse.original;break;}
    float left=area.x,right=left+area.w;
    if(mouse.drag.action==WidthLeft){
     right=std::max(right,48.f);
     left=std::clamp(left+dx,0.f,right-48);
    }else{
     left=std::min(left,f.vw-48);
     right=std::clamp(right+dx,left+48,f.vw);
    }
    a.resize(left,right,f.vw);
    break;
   }
   case WidthSlider:
    a.widthBP=menu::minWidthBP+int(std::round(fraction*(menu::maxWidthBP-menu::minWidthBP)));
    break;
   default:return;
  }
  if(a!=before){layout.remember(live.selected,mouse.original,a);updatePreview();notify=0;}
 }
}

inline void Runtime::handleMouse(bool local,bool esc,P tickNow){
 bool escapeEdge=esc&&!mouse.escape;mouse.escape=esc;
 if(!live.ui){mouse.release();return;}
 auto& d=live.ui->display;
 if(!panel||!local){
  if(panel||mouse.owns()||layout.active||levelsBefore)closePanel();
  return;
 }
 if(escapeEdge&&pausePanel){closePanel();return;}
 auto window=GetForegroundWindow();
 RECT client{};DWORD owner{};GetWindowThreadProcessId(window,&owner);
 bool valid=owner==GetCurrentProcessId()&&GetClientRect(window,&client)&&client.right&&client.bottom;
 bool pinned=valid&&MenuInput::Focus::centerClip(window,client);
 if(testMode&&valid)activity.flags|=PanelActivity::Valid|(pinned?PanelActivity::Locked:0);
 if(!mouse.followHost(window,pinned)){
  if(testMode)activity.flags|=PanelActivity::Yielded;
  flushLevels();return;
 }
 if(escapeEdge){closePanel();return;}
 if(!valid){mouse.release();return;}
 // Read the deadline first. A successful draw publishes the new frame
 // before clearing it, so a first paint between reads cannot cause release.
 bool waiting=d.pendingPage();
 if(!d.interactive()){
  if(testMode)activity.flags|=PanelActivity::Waiting;
  mouse.waitForPaint(window,waiting);
  flushLevels();
  if(editingLayout()&&!d.ready())finishEdit();
  return;
 }
 bool retry=mouse.canRetry(GetTickCount64());
 mouse.acquire(live.hostApi(),window,pinned);
 if(!mouse.owns()){
  if(testMode){
   activity.flags|=PanelActivity::Busy;
   if(retry&&mouse.state==MenuInput::State::Unavailable)
    live.trace.event("panel_unavailable",{},mouse.failedRoute,pinned);
  }
  return;
 }
 POINT point{};
 if(!GetCursorPos(&point)||!ScreenToClient(window,&point)){
  if(testMode)activity.flags|=PanelActivity::ReadFailed;
  mouse.release();return;
 }
 auto& pos=mouse.pos;
 auto before=pos;
 CURSORINFO info{sizeof info};
 bool visible=GetCursorInfo(&info)&&(info.flags&CURSOR_SHOWING);
 bool clicked=mouse.route.sample(window,pos,point,client.right,client.bottom,visible,pinned);
 if(!mouse.route.usable(pinned)){
  if(testMode){
   mouse.route.report(live.trace);
   live.trace.event("panel_unavailable",{},mouse.route.routeError,pinned);
  }
  mouse.unavailable(GetTickCount64());notify=0;return;
 }
 auto f=d.geometry(pos);
 if(testMode)activity.sample(point,visible,before,pos,f,live.selected);
 // The scoped route already pairs both button edges. Polling the same
 // press before the queued message arrives can submit it twice.
 bool down=clicked||(!mouse.route.scoped&&(GetAsyncKeyState(VK_LBUTTON)&0x8000)!=0);
 if(mouse.resume(down))pointer(f,pos.x*f.vw,pos.y*f.vh,down,tickNow);
 if(!panel)mouse.release();
}

inline menu::Model Runtime::panelModel(std::string_view state){
 menu::Model m;
 if(!panel&&!(testMode&&rec))return m;
 m.selected=live.selected;m.testing=testMode;m.mouse=mouse.owns();m.hotkey=hotkey.label;
 m.showSpeaker=live.ui->display.showSpeaker;
 m.showTitle=editingLayout()?layout.options.showTitle:live.ui->display.showTitle;
 m.showNotes=editingLayout()?layout.options.showNotes:live.ui->display.showNotes;
 m.smoothMotion=editingLayout()?layout.options.smoothMotion:live.ui->display.smoothMotion;
 m.supersample=editingLayout()?layout.options.supersample:live.ui->display.supersample;
 m.categories=live.ui->display.categories;
 const auto& d=live.ui->display;
 for(size_t i=0;i<m.labels.size();++i)
  m.labels[i]=d.showSpeaker&&(editingLayout()?layout.options.labels[i]:d.labels[i]);
 for(int i=0;i<4;++i){
  m.filtered[i]=live.thresholds[i].enabled;
  m.level[i]=live.levels[i];m.threshold[i]=live.thresholds[i].db;
 }
 m.style=d.anchors[live.selected];
 m.lyricAppearanceBand=d.lyricAppearanceBand;
 m.hasOriginals=bootstrap.status==0&&live.catalog.hasOriginals();
 m.page=panelPage();
 scrollTo(m.page,scrollOffset(m.page));
 m.scroll=scrollOffset(m.page);m.advanced=advancedOpen(m.page);m.layoutRevision=panelLayoutRevision;
 if(m.page==menu::Page::Editor&&m.style.custom){
  m.styleTarget=menu::availableStyle(layout.styleTarget,m.selected,m.style,m.showTitle);
  m.fontLabel=d.fonts.faces[m.style.type.slot].label;
  if(m.fontLabel.empty())m.fontLabel=L"未导入字体";
 }
 if(m.page==menu::Page::Lyrics3D){
  m.lyrics3dGroup=*lyrics3dPage;
  m.lyrics3dOriginalTarget=menu::effectiveLyrics3DOriginalTarget(m.style,lyrics3dOriginalTarget);
  m.fontLabel=d.fonts.faces[m.style.lyrics3dStyle.type.slot].label;
  if(m.fontLabel.empty())m.fontLabel=L"未导入字体";
  m.canResetLyrics3D=m.style!=resetLyrics3DSettings(m.style,resetAnchor());
 }
 if(m.page==menu::Page::Presets){
  const int kind=m.selected;
  const auto current=currentPresetSnapshot(kind);
  const auto item=[&](const auto& preset,int index){
   auto local=preset;
   bindPresetFonts(local.anchor,kind,d.fonts);
   return menu::PresetItem{preset.name,caption::presets::summarize(kind,preset),
                           caption::presets::sameSettings(kind,current,local),index};
  };
  const auto& builtins=builtinPresetsFor(kind);
  for(int i=0;i<int(builtins.size());++i)m.builtinPresets.push_back(item(builtins[i],i));
  const auto& users=presets.user[kind];
  m.userPresetCount=int(users.size());
  m.maxUserPresets=int(caption::presets::PresetStore::maxUserPresets);
  m.presetPage=presetPage;
  m.presetRevision=presetRevision;
  m.presetPageCount=menu::presetPages(kind,m.userPresetCount);
  const int first=presetPage*menu::presetRows(kind);
  const int end=std::min(first+menu::presetRows(kind),m.userPresetCount);
  for(int i=first;i<end;++i)m.userPresets.push_back(item(users[i],i));
 }
 m.editing=editingLayout();
 m.dirty=editingLayout()&&layout.dirty(d);
 m.canUndo=editingLayout()&&!layout.undo.empty();m.canRedo=editingLayout()&&!layout.redo.empty();
 m.canReset=m.page==menu::Page::Levels?m.threshold[live.selected]!=Live::defaults[live.selected].db:
            (m.page==menu::Page::Editor||m.page==menu::Page::Lyrics3D)&&
            (m.style!=resetAnchor()||(live.selected==3&&(m.showNotes!=1||m.showTitle!=1))||
             (m.style.custom&&!m.smoothMotion));
 if(targetState=="unsupported")m.note=L"游戏版本不兼容，当前仅支持 1.0.2.1";
 else if(targetState=="waiting")m.note=L"正在等待 VISE 提供游戏版本信息…";
 else m.note=catalogMessage(bootstrap.status);
 if(hotkey.invalid&&m.note.empty())m.note=L"PanelHotkey 无效，已使用默认键 =，请在安装器中重新设置";
 if(m.note.empty()&&!editingLayout()&&m.filterCount()&&!level::running.load())
  m.note=live.initialized?L"暂时无法读取音量，已跳过轻声过滤":L"正在准备轻声过滤";
 if(!m.mouse&&m.note.empty())m.note=L"鼠标不可用，请关闭其他菜单或检查 VISE";
 if(layout.message==1)m.note=L"已保存所有字幕布局";
 if(layout.message==2)m.note=L"已取消布局修改";
 if(layout.message==4)m.note=L"轻声过滤设置保存失败，请检查 Levels.ini 写入权限";
 if(layout.message==3)m.note=L"保存失败，请检查 Display.ini 写入权限";
 if(layout.message==5)m.note=L"已请求单次预览";
 if(layout.message==6)m.note=L"当前无法预览，请稍后重试";
 if(layout.message==7)m.note=L"预设保存失败，请检查 Presets.ini 写入权限";
 if(mouse.owns()&&mouse.blockFailed)m.note=L"游戏输入拦截失败，请先关闭面板";
 if(mouse.state==MenuInput::State::Unavailable)m.note=L"鼠标连接中断，已恢复游戏操作，正在重试";
 if(mouse.focus.yielded)m.note=L"已让出鼠标，恢复游戏捕获后可继续，按 "+hotkey.label+L" 关闭";
 if(!testMode)return m;
 auto s=session.get();auto p=probe.get();
 m.recording=bool(rec);m.capturing=bool(s);
 std::wstring audio;
 if(rec){
  if(rec->stopping)audio=L"录音正在保存…";
  else if(!rec->ready)audio=L"录音准备中…";
  else audio=std::format(L"录音 {} 秒　{:.1f} MiB　{} 查看{}",rec->seconds.load(),
      rec->savedFrames.load()/262144.,hotkey.label,rec->signal.load()?L"":L"　等待声音");
 }else if(audioError)audio=std::format(L"录音错误 {}，请重试",audioError);
 else audio=audioSaved?L"录音已保存":L"仅录制本机游戏声音";
 if(!panel){m.page=menu::Page::Recording;m.note=audio;return m;}
 bool inputWarning=mouse.focus.yielded||mouse.state==MenuInput::State::Unavailable;
 if(!toolsOpen){
  if(inputWarning)return m;
  if(rec||audioError)m.note=audio;
  else if(s)m.note=L"正在采集诊断数据，可在测试工具中停止";
  return m;
 }
 m.page=menu::Page::Tools;if(!inputWarning)m.note=audio;

 auto label=state=="saving"?L"保存中":state=="capturing"?L"采集中":state=="saved"?L"已保存":
     state=="unsupported"?L"版本不兼容":state=="starting"?L"准备中":state=="error"?L"异常":L"待机";
 auto& text=m.diagnostics; text=std::format(L"数据采集　{}",label);
 U lost=rec?rec->dropped.load():audioDrops;
 if(lost)text+=std::format(L"\n录音时间事件丢失 {}",lost);
 if(level::faults.load())text+=std::format(L"\n响度读数异常 {}",level::faults.load());
 if(s&&p){
  text+=std::format(L"\n节目 {}　过滤 {}　无读数 {}\n采集 {} 秒　{:.1f} MiB　漏采 {}",
    live.programs,live.suppressed,live.unknown,s->duration.load()/1000,s->written.load()/1048576.,level::skipped.load());
  auto v=std::bit_cast<float>(p->loudness);
  text+=std::format(L"\n电台 {:08x}　曲目 {:08x}　通缉 {}\n车载音量 {}　上次标记 {}",
    p->stationId,p->track,int(p->wanted),std::isfinite(v)?std::format(L"{:.4g}",v):L"暂无",lastMark);
  text+=std::format(L"\n节点 {}　分层 {}　解码 {}　分类 {}\n{:.2f} ms　队列 {}/32　等级 {}\n丢弃 {}　读取错误 {}",
    p->nodes,p->voices,p->decs,p->categories,wall/1000.,s->queue.pending(),p->level,s->lost.load()+s->shortRows.load(),errors);
 }
 if(U error=s?s->error.load():displayError)text+=std::format(L"\n诊断状态 {}",error);
 return m;
}

inline bool Runtime::toggle(bool down,bool local){
 bool edge=down&&!held&&local;held=down;return edge;
}
}
