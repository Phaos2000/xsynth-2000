// GPL-2.0-or-later. Test the same logical paint/hit model as the native window.
#include "ArpPanel.h"
#include "ArpLaneEdit.h"
#include "ArpLaneDraw.h"
#include <iostream>
#include <stdexcept>
using namespace xs;
using namespace xs::arpUi;
int checks=0;
void check(bool ok,const char*what){++checks;if(!ok)throw std::runtime_error(what);}
struct Record:Painter {
  std::vector<std::string> textSeen;
  int fills=0,white=0;
  struct Dot{int x,y;uint32_t color;};std::vector<Dot> dots;
  bool marked(Bounds b,uint32_t color,int gutter=0)const{
    const auto r=screen(b);
    return std::any_of(dots.begin(),dots.end(),[&](auto d){return d.x==r.r()-gutter-6&&d.y==r.y+3&&d.color==color;});
  }
  void rect(Rect r){check(r.x>=0&&r.y>=0&&r.r()<=NativeWidth&&r.b()<=NativeHeight&&r.w>0&&r.h>0,"paint outside logical window or zero size");}
  void fill(Rect r,uint32_t c)override{rect(r);++fills;if(c==0xffffff)++white;if(r.w==3&&r.h==3)dots.push_back({r.x,r.y,c});}
  void gradient(Rect r,uint32_t,uint32_t)override{rect(r);}
  void bevel(Rect r,bool)override{rect(r);}
  void text(int x,int y,const std::string&s,int px,bool,uint32_t,Align,int w)override{
    check(x>=0&&x<NativeWidth&&y>=0&&y<NativeHeight&&px==11&&w>0,"text bounds");textSeen.push_back(s);
  }
  int textWidth(const std::string&s,int,bool)override{return int(s.size())*6;}
  void star(int,int,int,bool,uint32_t)override{}
  void dim(Rect r,double)override{rect(r);}
  bool saw(std::string s)const{return std::find(textSeen.begin(),textSeen.end(),s)!=textSeen.end();}
};
static std::array<int,5> laneValues(const arp::Step& s,arp::Lane lane){
  switch(lane){
    case arp::Trig:return {s.on,s.tie,s.accent,s.slide,s.nudge};
    case arp::Note:return {s.note};
    case arp::Vel:return {s.vel};
    case arp::Gate:return {s.gate};
    case arp::Prob:return {s.prob};
    case arp::CondLane:return {int(s.cond),s.a,s.b};
    case arp::Ratch:return {s.ratch,s.ratchVel,s.ratchPitch,s.ratchProb};
    case arp::ModA:return {s.modA};
    case arp::ModB:return {s.modB};
    default:throw std::runtime_error("unknown lane");
  }
}

static void laneTransforms(){
  using namespace arp::laneEdit;
  arp::Pattern original;original.length=7;
  for(int i=0;i<arp::MaxSteps;++i){
    auto& s=original.steps[i];
    s.on=i%2==0;s.tie=i%3==0;s.accent=i%4==0;s.slide=i%5==0;s.nudge=int8_t((i%24)-8);
    s.note=int8_t(i-9);s.vel=uint8_t(30+i);s.gate=uint8_t(60+i);s.prob=uint8_t(90-i);
    s.cond=i%2?arp::Cond::Ratio:arp::Cond::Held;s.a=uint8_t(1+i%3);s.b=uint8_t(4+i%4);
    s.ratch=uint8_t(1+i%7);s.ratchVel=int8_t(i);s.ratchPitch=int8_t(i%9);s.ratchProb=uint8_t(80-i);
    s.modA=int8_t(40+i);s.modB=int8_t(-20-i);
  }
  for(int l=0;l<arp::LaneCount;++l){
    const auto lane=arp::Lane(l);
    auto start=original;start.laneLen[l]=5;start.laneDir[l]=arp::Dir::Pendulum;
    auto p=start;Clipboard clip;
    check(!apply(p,lane,Action::Paste,clip),"empty lane clipboard");
    check(!apply(p,lane,Action::Copy,clip)&&clip.accepts(lane,5),"copy is local, compatible lane");
    auto verify=[&](std::array<int,5> expected,bool cleared=false){
      arp::Step neutral;neutral.on=false;
      check(p.length==start.length&&p.laneLen==start.laneLen&&p.laneDir==start.laneDir,"transform changed lane structure");
      for(int i=0;i<arp::MaxSteps;++i){
        for(int k=0;k<arp::LaneCount;++k){
          const bool moved=k==l&&i<5;
          const auto& from=moved?(cleared?neutral:start.steps[expected[i]]):start.steps[i];
          check(laneValues(p.steps[i],arp::Lane(k))==laneValues(from,arp::Lane(k)),"incorrect step, adjacent lane or hidden cell changed");
        }
      }
    };
    check(apply(p,lane,Action::Left,clip),"shift left");verify({1,2,3,4,0});
    check(apply(p,lane,Action::Right,clip),"shift right");verify({0,1,2,3,4});
    check(apply(p,lane,Action::Reverse,clip),"reverse lane");verify({4,3,2,1,0});
    check(apply(p,lane,Action::Clear,clip),"clear lane");verify({},true);
    check(!apply(p,lane,Action::Clear,clip),"repeated clear is a no-op");
    check(apply(p,lane,Action::Paste,clip),"paste lane");verify({0,1,2,3,4});
    check(!apply(p,lane,Action::Paste,clip),"identical paste is a no-op");
    check(!clip.accepts(lane,4)&&!clip.accepts(lane==arp::Gate?arp::Vel:arp::Gate,5),"incompatible length or lane");
    p.laneLen[l]=4;check(!apply(p,lane,Action::Paste,clip),"different lengths cannot paste");
    p.laneLen[l]=32;check(!apply(p,lane,Action::Left,clip)&&!apply(p,lane,Action::Copy,clip)&&clip.length==5,"long pattern stays read-only");
  }
  Clipboard clip;auto p=original;
  apply(p,arp::ModA,Action::Copy,clip);
  check(apply(p,arp::ModB,Action::Paste,clip),"compatible modulation lanes");
  for(int i=0;i<arp::MaxSteps;++i){
    const auto b=i<p.length?original.steps[i].modA:original.steps[i].modB;
    check(p.steps[i].modA==original.steps[i].modA&&p.steps[i].modB==b,"modulation paste misrouted");
  }
}
int main(){try{
  laneTransforms();
  State values{};table::Document doc;arp::Patch p;
  p.slots[0].length=12;p.slots[0].laneLen[arp::Gate]=8;p.slots[0].laneLen[arp::Note]=16;
  p.slots[0].steps[0].tie=true;p.slots[0].steps[1].gate=150;p.slots[0].steps[1].note=-12;
  p.slots[0].steps[1].cond=arp::Cond::Ratio;p.slots[0].steps[1].a=2;p.slots[0].steps[1].b=3;
  doc.arp=std::make_shared<arp::Patch>(p);doc.arpNames[0].set("Pulse");
  arp::MonitorSnapshot m;m.available=true;m.running=true;m.step=2;
  PanelView v(values,doc,m,true,0);check(v.canEdit&&v.slot==0,"editable active slot");
  for(int t=0;t<int(theme::Count);++t){auto c=palette(theme::style(theme::Id(t)));Record r;paintPanel(r,c,v);check(r.saw("Pulse")&&r.saw("NOTE")&&r.saw("VEL")&&r.saw("TIE")&&r.saw("150%")&&r.saw("2:3"),"expanded authored labels");check(r.white==4,"confirmed playhead outline");
    for(int detail=0;detail<int(CompactDetails.size());++detail){Record compact;PanelView cv(values,doc,m,false,detail);paintPanel(compact,c,cv);check(compact.saw("STEP 3")&&compact.saw(laneName(CompactDetails[detail])),"compact status and lane");}
  }
  {auto marked=v;const auto c=palette(theme::style(theme::Id::Steel));
   for(int i=0;i<3;++i){marked.assets.matrixTargets[i]=uint8_t(ArpGateDestination+i);marked.values[matrixId(i)]=1.;marked.values[matrixId(i,2)]=.75;}
   marked.assets.matrixTargets[3]=ArpRateDestination;marked.assets.matrixTargets[4]=ArpSwingDestination;
   for(int i:{3,4}){marked.values[matrixId(i)]=.6;marked.values[matrixId(i,2)]=.75;}
   Record active;paintPanel(active,c,marked);
   for(const auto&f:FeelFields)check(active.marked(settings(f.row,true),c.accent),"global ARP route marker missing");
   for(bool editing:{false,true}){
     marked.editing=editing;Record rate;paintPanel(rate,c,marked);
     check(rate.marked(settings(1,editing),c.accent,SelectorGutter),"rate marker missing beside selector gutter");
   }
   marked.values[matrixId(3,2)]=.5;marked.values[matrixId(4)]=.3;
   marked.values[matrixId(0,2)]=.5;marked.values[matrixId(1)]=.2;marked.values[ArpSourceFirst+2]=.5;
   Record inactive;paintPanel(inactive,c,marked);
   check(!inactive.marked(settings(1,true),c.accent,SelectorGutter),"disabled rate matrix route still marked");
   for(const auto&f:FeelFields)check(!inactive.marked(settings(f.row,true),c.accent),"neutral, voice or ARP-feedback route has a marker");
  }
  auto at=[&](PanelView&view,Bounds b){return hit(view,b.x+b.w/2,b.y+b.h/2);};
  for(bool expanded:{false,true}){
    auto browser=v;browser.editing=expanded;
    check(at(browser,pattern(expanded)).kind==TargetKind::PatternMenu,"pattern field opens library or status");
    for(int i=0;i<2;++i){
      const auto b=arrow(i,expanded);
      browser.libraryArrows=false;
      check(at(browser,b).kind==TargetKind::Blocked,"empty category disables library arrows");
      browser.libraryArrows=true;
      const auto available=at(browser,b);
      check(available.kind==TargetKind::LibraryArrow&&available.id==i,"library arrow matches category direction");
    }
  }
  check(at(v,done()).kind==TargetKind::Done,"done hit");
  for(int k=0;k<int(Lanes.size());++k)for(int i=0;i<Steps;++i){auto x=at(v,editCell(k,i));
    if(i<v.authored.len(Lanes[k]))check(x.kind==TargetKind::Cell&&x.id==Lanes[k]&&x.step==i,"paint/hit lane match");
    else check(x.kind==TargetKind::Blocked,"ghost lane blocked");
  }
  check(at(v,editStep(12)).kind==TargetKind::Blocked,"ghost trigger blocked");
  auto q=v.authored;check(!editValue(q,arp::Trig,12,0),"ghost trigger cannot edit");
  check(editValue(q,arp::Gate,0,-1)&&!q.steps[0].tie&&q.steps[0].gate==100,"tie drag below 101");
  check(editValue(q,arp::Gate,0,1)&&q.steps[0].tie,"gate past 100 ties");
  check(editValue(q,arp::Gate,1,1)&&q.steps[1].gate==151&&!q.steps[1].tie,"legacy overlap retained");
  check(editValue(q,arp::Note,1,999)&&q.steps[1].note==24,"note range");
  {
    arp::Pattern limits;
    auto line=[&](arp::Lane lane){
      const int row=int(std::find(Lanes.begin(),Lanes.end(),lane)-Lanes.begin());
      const auto box=editCell(row,0);
      strokeSegment(limits,lane,0,2,box.y+box.h+99,box.y,false);
    };
    for(auto lane:{arp::Note,arp::Vel,arp::Gate,arp::Prob,arp::Ratch,arp::ModA,arp::ModB})line(lane);
    auto &lo=limits.steps[0], &hi=limits.steps[2];
    check(lo.note==-24&&hi.note==24&&lo.vel==1&&hi.vel==127,"pitch and velocity draw ranges");
    check(lo.gate==1&&hi.gate==100&&!hi.tie&&lo.prob==0&&hi.prob==100,"gate and probability draw ranges");
    check(lo.ratch==1&&hi.ratch==8&&lo.modA==-100&&hi.modA==100&&lo.modB==-100&&hi.modB==100,"ratchet and bipolar draw ranges");
    const int above=editCell(2,0).y-1;
    strokeSegment(limits,arp::Gate,0,0,above,above,false);
    check(lo.tie&&lo.gate==100,"drawing gate past the top ties a trigger");
    limits.length=1;limits.laneLen[arp::Gate]=4;
    strokeSegment(limits,arp::Gate,0,3,above,above,false);
    check(!hi.tie,"gate drawing never writes a tie outside the trigger lane");
  }
  m.unavailable();PanelView stale(values,doc,m,true,0);check(!stale.canEdit&&!stale.drawLive(2)&&at(stale,editStep(0)).kind==TargetKind::Blocked,"stale monitor no edit/live");
  m.available=true;p.slots[0].laneLen[arp::Note]=32;doc.arp=std::make_shared<arp::Patch>(p);
  PanelView large(values,doc,m,true,0);check(!large.canEdit&&large.status().find("READ ONLY")!=std::string::npos,"imported long slot read only");
  check(at(large,laneLength(0)).kind==TargetKind::Blocked&&at(large,editStep(0)).kind==TargetKind::Blocked&&!editValue(large.authored,arp::Note,0,1),"long slot all edit paths blocked");
  std::cout<<"PASS ARP panel "<<checks<<" paint/hit/edit checks\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}}
