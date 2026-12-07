// GPL-2.0-or-later. Candidate themed chord menu model and command coverage.
#include "Core.h"
#include "ArpChordMenu.h"
#include <iostream>
#include <set>
#include <stdexcept>
using namespace xs;
using namespace xs::menu;
using namespace xs::arpUi;
namespace ch=xs::arp::chords;
static int checks=0;
static void expect(bool ok,const char*message){++checks;if(!ok)throw std::runtime_error(message);}
struct Measure final:Painter{
  std::vector<std::pair<Rect,uint32_t>>fills;
  void fill(Rect r,uint32_t color)override{fills.push_back({r,color});}
  void gradient(Rect,uint32_t,uint32_t)override{}
  void bevel(Rect,bool)override{}
  void text(int,int,const std::string&,int,bool,uint32_t,Align,int)override{}
  int textWidth(const std::string&s,int px,bool)override{return int(s.size())*(px>=11?8:6);}
  void star(int,int,int,bool,uint32_t)override{}
  void dim(Rect,double)override{}
};
static const MenuItem&field(const Menu&menu,const char*label){
  for(const auto&m:menu)if(m.label==label)return m;
  throw std::runtime_error("missing field");
}
static void checkMenu(const Menu&items,Measure&p,std::set<int>&commands){
  expect(menuWidth(p,items)%Module==0&&menuWidth(p,items)<=WindowW&&menuHeight(items)<=WindowH,"menu exceeds viewport grid");
  for(const auto&it:items){
    expect(it.label!="LEARN","unwired learn command leaked");
    if(it.kind==MenuItem::Kind::Submenu){checkMenu(it.children,p,commands);continue;}
    if(it.kind==MenuItem::Kind::Radio){
      int id=-1;double v=-1;
      expect(chordParameterCommand(it.command,id,v)&&id>=ArpChord&&id<=ArpChordInv&&v>=0&&v<=1,"bad host id or value");
      expect(discrete(id,v)==(it.command-ChordCommandBase)%ChordCommandStride,"command maps to wrong choice");
      expect(commands.insert(it.command).second,"duplicate command");
    }
  }
}
int main(){try{
  Measure painter;State s=defaults();arp::Patch patch;
  auto off=chordTitleMenu(s,&patch);expect(off.size()==1&&off[0].label=="CHORD","title CHORD submenu");
  auto wired=chordTitleMenu(s,&patch,true);
  const auto&targets=field(field(field(wired,"CHORD").children,"CHORD").children,"LEARN").children;
  expect(targets.size()==ch::UserSlots,"LEARN missing user slots");
  for(int k=0;k<ch::UserSlots;++k){int id;double val;expect(targets[k].command==LearnCommandBase+k&&targets[k].enabled&&!chordParameterCommand(targets[k].command,id,val),"LEARN command aliases host parameter");}
  const auto&rows=off[0].children;
  expect(rows.size()==4&&field(rows,"MODE").hint=="FIXED"&&field(rows,"CHORD").hint=="OFF","fixed off status");
  expect(!field(rows,"VOICE").enabled&&!field(rows,"INV").enabled&&!changed(off),"inactive settings or default tint");
  const auto&choices=field(rows,"CHORD").children;
  expect(choices.size()==size_t(ch::Group::Count)+2,"chord grouping and off/user");
  int all=0;
  for(int group=0;group<int(ch::Group::Count);++group){
    const auto&members=field(choices,ch::GroupNames[group]).children;
    for(const auto&it:members){int id=-1;double value;expect(chordParameterCommand(it.command,id,value)&&id==ArpChord,"factory command");int n=discrete(id,value)-1;expect(n>=0&&n<ch::Count&&ch::Table[n].group==ch::Group(group)&&it.label==ch::Table[n].name,"factory chord label or group");++all;}
  }
  expect(all==ch::Count,"lost factory chords");
  for(const auto&it:field(choices,"USER").children)expect(!it.enabled&&it.hint=="Empty","empty user memory not identified");
  for(int selected=0;selected<=stepsFor(ArpChord);++selected){
    s[ArpChord]=double(selected)/stepsFor(ArpChord);
    for(int mode=0;mode<2;++mode){
      s[ArpChordMode]=mode;s[ArpChordShape]=0;
      for(int inv=0;inv<=stepsFor(ArpChordInv);++inv){
        s[ArpChordInv]=double(inv)/stepsFor(ArpChordInv);
        auto m=chordTitleMenu(s,&patch);std::set<int>commands;checkMenu(m,painter,commands);
        const auto&r=m[0].children;
        expect(field(r,"VOICE").enabled==(selected>0)&&field(r,"INV").enabled==(selected>0),"chord off dependent rows");
        if(mode){const auto&c=field(r,"CHORD");expect(c.hint==(selected?"ON":"OFF")&&c.children.size()==2,"scale enable status");expect(field(r,"SHAPE").enabled==(selected>0),"scale shape inactive status");
          int id;double value;expect(chordParameterCommand(c.children[1].command,id,value)&&id==ArpChord&&discrete(id,value)==std::max(1,selected),"scale enable silently changed stored chord");
          expect(c.children[1].checked==(selected>0),"scale enable check");
        }
      }
    }
  }
  s=defaults();s[ArpChord]=1./stepsFor(ArpChord);s[ArpChordInv]=1;
  auto power=chordTitleMenu(s,&patch);const auto&r=power[0].children;
  expect(!field(r,"VOICE").children[int(ch::Voicing::Drop2)].enabled&&!field(r,"INV").children[2].enabled&&field(r,"INV").hint=="INV 6 (plays INV 1)","two-note chord applicability");
  patch.chords[0]={4,{0,3,7,10}};s[ArpChord]=double(ch::Count+1)/stepsFor(ArpChord);s[ArpChordInv]=0;
  auto user=chordTitleMenu(s,&patch);const auto&u=field(field(user[0].children,"CHORD").children,"USER").children;
  expect(u[0].enabled&&u[0].checked&&!u[1].enabled,"stored chord memory menu");
  expect(field(user[0].children,"INV").children[3].enabled&&!field(user[0].children,"INV").children[4].enabled,"stored chord inversion count");
  auto icon=chordMenuIcon(528,198);expect(icon.x==532&&icon.y==190&&icon.w==16&&icon.h==16,"same module menu cue geometry");
  Palette palette;
  drawChordMenuIcon(painter,palette,528,198,false,defaults(),&patch);
  expect(painter.fills.size()==3,"standard three-bar cue paint");
  for(const auto&bar:painter.fills)expect(icon.contains(bar.first.x,bar.first.y)&&icon.contains(bar.first.r()-1,bar.first.b()-1)&&bar.second==palette.barText,"cue paint exceeds hit box");
  painter.fills.clear();drawChordMenuIcon(painter,palette,528,198,false,s,&patch);
  for(const auto&bar:painter.fills)expect(bar.second==palette.accent,"active sound-setting cue tint");
  MenuState popup;popup.open(painter,chordTitleMenu(defaults(),&patch),icon.x,icon.b());
  expect(popup.key(painter,MenuKey::Down).kind==MenuResult::Redraw&&popup.key(painter,MenuKey::Right).kind==MenuResult::Redraw&&popup.depth()==2,"keyboard opens CHORD");
  expect(popup.key(painter,MenuKey::Right).kind==MenuResult::Redraw&&popup.depth()==3,"keyboard opens MODE");
  popup.key(painter,MenuKey::Down);auto pick=popup.key(painter,MenuKey::Enter);int id;double v;
  expect(pick.kind==MenuResult::Picked&&chordParameterCommand(pick.command,id,v)&&id==ArpChordMode&&v==1,"keyboard picks scale host parameter");
  for(int bad:{ChordCommandBase-1,ChordCommandBase+127,ChordCommandBase+5*ChordCommandStride,std::numeric_limits<int>::min()})expect(!chordParameterCommand(bad,id,v),"invalid command accepted");
  std::cout<<"PASS "<<checks<<" ARP themed chord menu model checks (not yet wired/visual)\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
