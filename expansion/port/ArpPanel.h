// GPL-2.0-or-later. ARP rev-7 panel paint and hit model, shared with native UI.
// Compact shows status; expanded edits authored slots.
#pragma once
#include "Core.h"
#include "ArpChordMenu.h"
#include "Theme.h"
namespace xs::arpUi {
using presets::Painter;using presets::Palette;using presets::Align;using presets::Rect;
inline Rect screen(Bounds b){return {b.x,b.y+faceGrid::HeaderHeight,b.w,b.h};}
inline uint32_t blend(uint32_t a,uint32_t b,double f){return theme::pack(theme::blend(theme::unpack(a),theme::unpack(b),f));}
inline Palette palette(const theme::Style&s){
  // Same palette roles as the preset browser; ARP uses the synth's accent.
  return {s.panelTop,s.panelBottom,s.headerTop,s.headerBottom,s.fieldFace,s.selectorTop,s.selectorBottom,s.bevelHighlight,s.bevelShadow,
    s.primaryText,s.secondaryText,s.headerText,s.readoutText,s.activePrimary,s.activeSecondary,blend(s.fieldFace,s.activeSecondary,.3),blend(s.fieldFace,s.panelBottom,.5),0xE8C460};
}
inline constexpr const char* LaneNames[]={"STEPS","VEL","GATE","PROB","COND","RATCH","NOTE","MOD A","MOD B"};
inline const char* laneName(arp::Lane lane){return LaneNames[int(lane)];}
inline std::string signedValue(int value){return value>0?"+"+std::to_string(value):std::to_string(value);}
inline std::string conditionText(const arp::Step&s){
  switch(s.cond){
    case arp::Cond::Always:return "-";
    case arp::Cond::Ratio:return std::to_string(s.a)+":"+std::to_string(s.b);
    case arp::Cond::First:return "1ST";case arp::Cond::NotFirst:return "!1ST";
    case arp::Cond::Pre:return "PRE";case arp::Cond::NotPre:return "!PRE";
    case arp::Cond::Fill:return "FILL";case arp::Cond::NotFill:return "!FILL";
    case arp::Cond::Held:return "HELD "+std::to_string(s.a);case arp::Cond::Hard:return "HARD";
  }
  return "-";
}
inline std::string laneText(arp::Lane lane,const arp::Step&s){
  switch(lane){case arp::Note:return signedValue(s.note);case arp::Vel:return std::to_string(s.vel);
    case arp::Gate:return s.tie?"TIE":std::to_string(s.gate)+"%";case arp::Prob:return std::to_string(s.prob)+"%";
    case arp::CondLane:return conditionText(s);case arp::Ratch:return "x"+std::to_string(s.ratch);
    case arp::ModA:return signedValue(s.modA);case arp::ModB:return signedValue(s.modB);default:return "";}
}
struct PanelView {
  State values{};table::Document assets;arp::MonitorSnapshot monitor;
  std::string learnStatus;
  arp::Pattern authored;int slot=0,detail=0;bool editing=false,canEdit=false,connected=false,libraryArrows=false;
  PanelView(const State&s,const table::Document&doc,arp::MonitorSnapshot m,bool expanded,int detailLane,bool connected=true)
    :values(s),assets(doc),monitor(m),slot(m.available?m.slot.active:discrete(ArpSlot,s[ArpSlot])),
    detail(std::clamp(detailLane,0,int(CompactDetails.size())-1)),editing(expanded),connected(connected){
    if(assets.arp)authored=assets.arp->slots[slot];
    canEdit=connected&&m.available&&editablePattern(authored);
  }
  bool ghost(arp::Lane lane,int step)const{return step>=authored.len(lane);}
  bool drawLive(int step)const{return monitor.available&&monitor.running&&monitor.step==step;}
  const arp::Step& value(arp::Lane lane,int step)const{return authored.steps[step%authored.len(lane)];}
  std::string status()const{
    if(!monitor.available)return "UNCONFIRMED - WAITING FOR AUDIO";
    if(monitor.slot.reason==arp::SlotReason::UnsupportedRate)return std::string("SLOT ")+char('A'+monitor.slot.requested)+" NOT ACTIVATED - SAVED RATE";
    if(monitor.slot.reason==arp::SlotReason::RecalledWithHostRate)return "CUSTOM RATE RETAINED - HOST RATE PLAYING";
    if(!editablePattern(authored))return "OVER 16 STEPS - READ ONLY, PLAYING UNCHANGED";
    if(!connected)return "READ ONLY - EDIT CONNECTION UNAVAILABLE";
    if(monitor.slot.queued>=0)return std::string("SLOT ")+char('A'+slot)+" ACTIVE / "+char('A'+monitor.slot.queued)+" QUEUED";
    if(monitor.running&&monitor.step>=0)return "STEP "+std::to_string(monitor.step+1);
    return "STOPPED";
  }
  std::string patternHeading()const{
    if(!learnStatus.empty())return learnStatus;
    if(!monitor.available)return "UNCONFIRMED";
    if(!editablePattern(authored)||!connected)return "READ ONLY";
    if(monitor.slot.reason==arp::SlotReason::UnsupportedRate)return "RATE REFUSED";
    if(monitor.slot.reason==arp::SlotReason::RecalledWithHostRate)return "HOST RATE";
    if(monitor.slot.queued>=0)return "QUEUED";
    return "PATTERN";
  }
};
inline void paintText(Painter&p,Bounds b,const std::string&t,uint32_t color,bool bold=false,int width=-1){
  auto r=screen(b);p.text(r.x+r.w/2,r.y+r.h/2,t,11,bold,color,Align::Center,width<0?r.w-4:width);
}
inline void border(Painter&p,Bounds b,uint32_t color){auto r=screen(b);p.fill({r.x,r.y,r.w,1},color);p.fill({r.x,r.b()-1,r.w,1},color);p.fill({r.x,r.y,1,r.h},color);p.fill({r.r()-1,r.y,1,r.h},color);}
inline void well(Painter&p,const Palette&c,Bounds b,bool ghost=false){auto r=screen(b);p.fill(r,ghost?c.altRow:c.field);p.bevel(r,false);}
inline void button(Painter&p,const Palette&c,Bounds b,const std::string&t,bool pushed=false,bool enabled=true){
  auto r=screen(b);
  if(enabled){p.gradient(r,c.buttonTop,c.buttonBottom);p.bevel(r,!pushed);}
  else p.fill(r,c.field);
  paintText(p,b,t,!enabled?c.dim:pushed?c.readout:c.accent);
}
inline void selector(Painter&p,const Palette&c,Bounds b,const std::string&t,bool enabled=true){
  well(p,c,b);auto label=b;label.w-=SelectorGutter;paintText(p,label,t,enabled?c.readout:c.dim);
  const auto r=screen(b);const int x=r.r()-SelectorGutter/2,y=r.y+r.h/2;
  for(int j=0;j<3;++j)p.fill({x-3+j,y-1+j,7-2*j,1},enabled?c.accent:c.dim);
}
inline void cue(Painter&p,const Palette&c,int x,int top,bool enabled=true){
  const int y=top+faceGrid::HeaderHeight+3;
  for(int j=0;j<3;++j)p.fill({x,y+2*j,7,1},enabled?c.accent:c.dim);
}
inline void groupLabel(Painter&p,const Palette&c,Bounds b,const std::string&t,bool menu=false,bool gutter=true){
  auto label=b;if(gutter)label.w-=SelectorGutter;paintText(p,label,t,c.dim);
  if(menu)cue(p,c,menuCueX(b),b.y);
}
inline void arrowButton(Painter&p,const Palette&c,Bounds b,bool left,bool enabled){
  button(p,c,b,"",false,enabled);auto r=screen(b);
  const int cx=r.x+r.w/2,cy=r.y+r.h/2;
  for(int j=0;j<5;++j){int x=left?cx+2-j:cx-2+j;p.fill({x,cy-4+j,1,9-2*j},enabled?c.accent:c.dim);}
}
inline std::string paramText(int id,double n){char t[96]{};extraText(id,n,t,sizeof t);return t;}
inline std::string scaleText(const State&s){
  if(discrete(ArpScale,s[ArpScale])==0)return "CHROMATIC";
  return paramText(ArpScaleRoot,s[ArpScaleRoot])+" "+paramText(ArpScale,s[ArpScale]);
}
inline void bar(Painter&p,const Palette&c,Bounds b,double value,bool live){
  auto r=screen(b);int h=int(std::lround(std::clamp(value,0.,1.)*(r.h-2)));
  if(!h)return;const auto color=live?c.accent:blend(c.dim,c.accent,.4);
  p.fill({r.x,r.b()-1-h,r.w,h},live?c.accentFill:blend(c.altRow,c.accentFill,.35));
  p.fill({r.x,r.b()-1-h,r.w,std::min(2,h)},color);
}
inline void compactBar(Painter&p,const Palette&c,Bounds b,double value,bool live){
  auto r=screen(b);int w=int(std::lround(std::clamp(value,0.,1.)*(r.w-2)));
  if(w)p.fill({r.x+1,r.b()-4,w,3},live?c.accent:blend(c.dim,c.accent,.4));
}
inline double laneFraction(arp::Lane l,const arp::Step&s){
  switch(l){case arp::Vel:return s.vel/127.;case arp::Gate:return s.tie?1.:s.gate/100.;case arp::Prob:return s.prob/100.;
  case arp::Ratch:return s.ratch/8.;case arp::ModA:return (s.modA+100)/200.;case arp::ModB:return (s.modB+100)/200.;default:return 0.;}
}
inline void noteGlyphs(Painter&p,const Palette&c,Bounds b,const arp::Step&s){
  auto r=screen(b);
  if(s.accent)for(int j=0;j<6;++j)p.fill({r.x+2,r.y+2+j,6-j,1},c.star);
  if(s.slide){p.fill({r.r()-11,r.y+3,7,1},c.star);p.fill({r.r()-12,r.y+4,1,3},c.star);p.fill({r.r()-4,r.y+4,1,3},c.star);}
}
inline void paintStep(Painter&p,const Palette&c,const PanelView&v,int i,Bounds b){
  const auto&s=v.value(arp::Trig,i);bool ghost=v.ghost(arp::Trig,i);
  if(s.on&&!ghost)button(p,c,b,std::to_string(i+1),true);else {well(p,c,b,ghost);paintText(p,b,std::to_string(i+1),c.dim);}
  if(v.drawLive(i))border(p,b,0xffffff);
  if(v.editing&&s.nudge){auto r=screen(b);int x=r.x+r.w/2+int(std::lround(s.nudge/24.*(r.w/2-GraphicInset)));p.fill({x,r.y+NudgeY,NudgeW,NudgeH},blend(c.dim,c.accent,.4));}
}
inline void paintLane(Painter&p,const Palette&c,const PanelView&v,int k,int i){
  const auto l=Lanes[k];auto s=v.value(l,i);const auto&t=v.value(arp::Trig,i);if(l==arp::Gate)s.tie=t.tie;
  auto b=editCell(k,i),g=graphic(k,i),top=b;top.h=RowH;
  bool ghost=v.ghost(l,i),live=t.on&&!ghost&&!v.ghost(arp::Trig,i);well(p,c,b,ghost);
  if(i==v.authored.len(l))p.fill(screen({b.x-CellGap,b.y,CellGap,b.h}),blend(c.dim,c.accent,.4));
  bool neutral=l==arp::Note?s.note==0:l==arp::Prob?s.prob==100:l==arp::CondLane?s.cond==arp::Cond::Always:l==arp::Ratch?s.ratch==1:l==arp::ModA?s.modA==0:l==arp::ModB?s.modB==0:false;
  paintText(p,top,laneText(l,s),live&&!neutral?c.readout:c.dim);
  if(l==arp::Note){
    // These are authored offsets or SEQ indices, not actual sounding pitches.
    // No invented root note when the host hasn't provided a held pitch.
    paintText(p,{b.x,b.y+RowStep,b.w,RowH},discrete(ArpOrder,v.values[ArpOrder])==int(arp::Order::Seq)?"INDEX":v.values[ArpNoteMode]>=.5?"DEG":"ST",c.dim);
    noteGlyphs(p,c,b,t);
  }else if(l==arp::Vel||l==arp::Gate||l==arp::Prob)bar(p,c,g,laneFraction(l,s),live);
  else if(l==arp::Ratch||l==arp::CondLane){
    for(int j=0;j<SegmentCount;++j){
      auto r=screen(segment(k,i,j));bool on=false,known=true;int h=r.h;
      if(l==arp::Ratch){on=j<s.ratch;if(on&&s.ratch>1&&s.ratchVel){double ramp=1+s.ratchVel/100.*j/(s.ratch-1.);h=std::clamp(int(std::lround(h*std::min(1.,ramp))),1,r.h);}}
      else {switch(s.cond){case arp::Cond::Always:on=true;break;case arp::Cond::Ratio:on=j%s.b==s.a-1;break;case arp::Cond::First:on=j==0;break;case arp::Cond::NotFirst:on=j!=0;break;default:on=true;known=false;h/=2;break;}}
      auto color=!on?SegmentOff:live&&known&&!neutral?c.accent:c.dim;
      p.fill({r.x,r.b()-h,r.w,h},color);
    }
  }else{
    auto r=screen(g);const int mid=r.y+r.h/2,n=l==arp::ModA?s.modA:s.modB,extent=int(std::lround(std::abs(n)/100.*(r.h/2-2)));
    p.fill({r.x,mid,r.w,1},c.dim);
    if(extent){int y=n>0?mid-extent:mid+1;p.fill({r.x,y,r.w,extent},live?c.accentFill:blend(c.altRow,c.accentFill,.35));p.fill({r.x,n>0?y:y+extent-1,r.w,1},live?c.accent:blend(c.dim,c.accent,.4));}
  }
}
inline void routeMark(Painter&p,const Palette&c,const PanelView&v,int id,Bounds field,int gutter=0){
  if(!modulated(v.values,id,v.assets.matrixTargets))return;
  const auto r=screen(field);p.fill({r.r()-gutter-6,r.y+3,3,3},c.accent);
}
inline void paintPanel(Painter&p,const Palette&c,const PanelView&v){
  for(auto f:MainFields){
    const auto b=settings(f.row,v.editing);selector(p,c,b,paramText(f.id,v.values[f.id]));
    if(f.id==ArpRate)routeMark(p,c,v,f.id,b,SelectorGutter);
  }
  // Slots indicate only the confirmed active state; queued/requested is explicit
  // in the status text, never an optimistically lit button.
  for(int i=0;i<4;++i)button(p,c,slot(i,v.editing),std::string(1,char('A'+i)),v.monitor.available&&v.slot==i);
  auto pb=pattern(v.editing);selector(p,c,pb,table::arpSlotLabel(v.assets.arpNames,v.slot));
  arrowButton(p,c,arrow(0,v.editing),true,v.libraryArrows);
  arrowButton(p,c,arrow(1,v.editing),false,v.libraryArrows);
  if(v.editing){
    groupLabel(p,c,{ColX,editRow(4)+3,ColW,12},v.patternHeading(),true);
    button(p,c,keep(),"KEEP",v.assets.arp&&v.assets.arp->keepSettings);
    groupLabel(p,c,{ColX,editRow(8)+3,ColW,12},"SCALE");
    selector(p,c,settings(9,true),scaleText(v.values));selector(p,c,settings(10,true),paramText(ArpNoteMode,v.values[ArpNoteMode]));
    groupLabel(p,c,{ColX,editRow(11)+3,ColW,12},"FEEL",false,false);
    const char*names[]={"GATE ","SWING ","CHANCE ","ACCENT "};
    for(int i=0;i<4;++i){
      auto f=FeelFields[i];auto b=settings(f.row,true);
      well(p,c,b);paintText(p,b,std::string(names[i])+paramText(f.id,v.values[f.id]),c.readout);compactBar(p,c,b,v.values[f.id],true);
      routeMark(p,c,v,f.id,b);
    }
    button(p,c,settings(16,true),"FILL",v.values[ArpFill]>=.5);
    groupLabel(p,c,{LaneX,editRow(0)+3,LaneW,12},"STEPS",true);
    for(int i=0;i<Steps;++i)paintStep(p,c,v,i,editStep(i));
    for(int k=0;k<int(Lanes.size());++k){
      groupLabel(p,c,{LaneX,laneRow(k)+3,LaneW,12},laneName(Lanes[k]),true);
      selector(p,c,laneLength(k),"LEN "+std::to_string(v.authored.len(Lanes[k])),v.canEdit);
      for(int i=0;i<Steps;++i)paintLane(p,c,v,k,i);
    }
    // Tie spans only one declared next-cell inset, never beyond the grid.
    for(int i=0;i<Steps-1;++i)if(v.value(arp::Trig,i).tie&&!v.ghost(arp::Trig,i)){
      auto b=graphic(2,i);auto r=screen(b);p.fill({r.x,r.y+1,CellPitch,r.h-2},c.accentFill);p.fill({r.x,r.y+1,CellPitch,2},c.accent);
    }
  }else{
    groupLabel(p,c,{ColX,CompactLabelY,ColW,12},"ARP",true);
    button(p,c,settings(5,false),"EDIT");
    groupLabel(p,c,{pb.x,CompactLabelY,pb.w,12},"PATTERN",true);
    groupLabel(p,c,{now().x,CompactLabelY,now().w,12},"NOW",false,false);
    well(p,c,now());paintText(p,now(),v.status(),v.monitor.available?c.readout:c.dim);
    const std::array<arp::Lane,4> lanes={arp::Note,arp::Vel,arp::Gate,CompactDetails[v.detail]};
    groupLabel(p,c,{LaneX,compactRow(1)+3,LaneW,12},"STEPS",false,false);
    for(int i=0;i<Steps;++i)paintStep(p,c,v,i,compactCell(1,i));
    for(int row=0;row<4;++row){
      auto l=lanes[row];if(row==3)selector(p,c,{LaneX,compactRow(5),LaneW,RowH},laneName(l));
      else groupLabel(p,c,{LaneX,compactRow(2+row)+3,LaneW,12},laneName(l),false,false);
      for(int i=0;i<Steps;++i){auto b=compactCell(row+2,i);auto s=v.value(l,i);if(l==arp::Gate)s.tie=v.value(arp::Trig,i).tie;bool ghost=v.ghost(l,i),live=v.value(arp::Trig,i).on&&!ghost&&!v.ghost(arp::Trig,i);
        well(p,c,b,ghost);paintText(p,b,laneText(l,s),live?c.readout:c.dim);
        if(l==arp::Note)noteGlyphs(p,c,b,v.value(arp::Trig,i));else if(l!=arp::CondLane)compactBar(p,c,b,laneFraction(l,s),live);
        if(i==v.authored.len(l))p.fill(screen({b.x-CellGap,b.y,CellGap,b.h}),blend(c.dim,c.accent,.4));
      }
    }
  }
}
// Pointer locations share exact paint rulers. All ghost/long/stale cell
// mutations are refused by the model and again by the processor command.
enum class TargetKind{None,Blocked,Tab,Done,Edit,Host,Slot,Keep,LibraryArrow,PatternMenu,TitleMenu,Detail,Length,LaneMenu,Cell};
struct Target{TargetKind kind=TargetKind::None;int id=-1,step=-1;};
inline Target hit(const PanelView&v,int x,int y,int titleRight=0,int titleCenterY=0){
  if(v.editing){if(inside(done(),x,y))return{TargetKind::Done};
    auto i=chordMenuIcon(titleRight,titleCenterY);if(titleRight>0&&i.contains(x,y+faceGrid::HeaderHeight))return{TargetKind::TitleMenu};
  }else{
    for(int k=0;k<TabCount;++k)if(inside(tabHit(k),x,y))return{TargetKind::Tab,k};
    if(inside(settings(5,false),x,y))return{TargetKind::Edit};
    if(inside({ColX,CompactLabelY,ColW,12},x,y))return{TargetKind::TitleMenu};
    if(inside({LaneX,compactRow(5),LaneW,RowH},x,y))return{TargetKind::Detail};
  }
  for(auto f:MainFields)if(inside(settings(f.row,v.editing),x,y))return{TargetKind::Host,f.id};
  for(int k=0;k<4;++k)if(inside(slot(k,v.editing),x,y))return{TargetKind::Slot,k};
  for(int k=0;k<2;++k)if(inside(arrow(k,v.editing),x,y))return{v.libraryArrows?TargetKind::LibraryArrow:TargetKind::Blocked,k};
  auto pb=pattern(v.editing);
  if(inside(pb,x,y)||inside({pb.x,v.editing?editRow(4)+3:CompactLabelY,pb.w,12},x,y))return{TargetKind::PatternMenu};
  if(v.editing){
    if(inside(keep(),x,y))return{TargetKind::Keep};
    if(inside(settings(9,true),x,y))return{TargetKind::Host,ArpScale};
    if(inside(settings(10,true),x,y))return{TargetKind::Host,ArpNoteMode};
    if(inside(settings(16,true),x,y))return{TargetKind::Host,ArpFill};
    for(auto f:FeelFields)if(inside(settings(f.row,true),x,y))return{TargetKind::Host,f.id};
    if(inside({LaneX,editRow(0),LaneW,RowH},x,y))return{v.canEdit?TargetKind::LaneMenu:TargetKind::Blocked,arp::Trig};
    for(int i=0;i<Steps;++i)if(inside(editStep(i),x,y))return{v.canEdit&&!v.ghost(arp::Trig,i)?TargetKind::Cell:TargetKind::Blocked,arp::Trig,i};
    for(int k=0;k<int(Lanes.size());++k){
      if(inside(laneLength(k),x,y))return{v.canEdit?TargetKind::Length:TargetKind::Blocked,Lanes[k]};
      if(inside({LaneX,laneRow(k),LaneW,RowH},x,y))return{v.canEdit?TargetKind::LaneMenu:TargetKind::Blocked,Lanes[k]};
      for(int i=0;i<Steps;++i)if(inside(editCell(k,i),x,y))return{v.canEdit&&!v.ghost(Lanes[k],i)?TargetKind::Cell:TargetKind::Blocked,Lanes[k],i};
    }
  }
  const auto bounds=v.editing?overlayShell():faceGrid::shell(panels[11]);
  return inside(bounds,x,y)?Target{TargetKind::Blocked}:Target{};
}
inline bool editValue(arp::Pattern&p,arp::Lane lane,int step,int delta,bool reset=false){
  if(!editablePattern(p)||step<0||step>=p.len(lane))return false;
  auto&s=p.steps[step];const arp::Step init;
  auto adjust=[&](auto&value,auto original,int lo,int hi){using V=std::remove_reference_t<decltype(value)>;value=reset?original:V(std::clamp(int(value)+delta,lo,hi));};
  switch(lane){
    case arp::Trig:s.on=reset?init.on:!s.on;break;
    case arp::Note:adjust(s.note,init.note,-24,24);break;
    case arp::Vel:adjust(s.vel,init.vel,1,127);break;
    case arp::Gate:
      if(reset){s.gate=init.gate;if(step<p.len(arp::Trig))s.tie=false;}
      else if(s.gate>100&&!s.tie)s.gate=uint8_t(std::clamp(int(s.gate)+delta,1,200)); // imported overlap stays expressible
      else if(step<p.len(arp::Trig)){int g=std::clamp((s.tie?101:int(s.gate))+delta,1,101);s.tie=g>100;s.gate=uint8_t(std::min(g,100));}
      else s.gate=uint8_t(std::clamp(int(s.gate)+delta,1,100));break;
    case arp::Prob:adjust(s.prob,init.prob,0,100);break;
    case arp::CondLane:if(reset){s.cond=init.cond;s.a=s.b=1;}else{s.cond=arp::Cond(std::clamp(int(s.cond)+delta,0,int(arp::Cond::Hard)));s.a=s.b=1;}break;
    case arp::Ratch:adjust(s.ratch,init.ratch,1,8);break;
    case arp::ModA:adjust(s.modA,init.modA,-100,100);break;
    case arp::ModB:adjust(s.modB,init.modB,-100,100);break;
    default:return false;
  }
  return true;
}
}
