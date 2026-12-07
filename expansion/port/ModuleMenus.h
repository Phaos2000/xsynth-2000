// GPL-2.0-or-later. Contents of the module menus (right-click or the module's "≡" icon).
// Command ids are the ones Editor::sectionMenu / applySetting already handle:
//   1 Copy, 2 Paste, 3 Paste to other, 4 Swap VCO1/VCO2, 5 Reset, 6 Randomize,
//   10..13 Mutate 5/10/20/40%, 110..112 Filter B follow, 130..132 Quality,
//   140..145 Output trim, 150..152 Attack shape, 160..161 Time range, 170 Clean pitch limit.
// Sound-changing options report whether they sit at their new-patch default, which
// drives the accent tint of the module's ≡ icon (menu::changed).
#pragma once
#include "ThemedMenu.h"
#include "Core.h"
#include <cmath>
namespace xs::menu {
// Panels with a module menu (context::panels indices): 0 VCO1, 2 VCO2, 8 EG1, 9 EG2, 4 VCF, 5 DIST.
inline bool hasModuleMenu(int panel){return panel==0||panel==2||panel==4||panel==5||panel==8||panel==9;}
template<class S>inline Menu moduleMenu(int panel,const S&s,bool canPaste,bool outputModulated=false){
  Menu m;
  auto group=[&](const char*title,const char*const*labels,int count,int firstCommand,int current,int defaultIndex){
    m.push_back(MenuItem::header(title));
    for(int i=0;i<count;++i)m.push_back(MenuItem::radio(labels[i],firstCommand+i,i==current).sound(current==defaultIndex));
  };
  if(panel==4){
    // The wheel no longer closes VCF A (phaos 12-06), so B follows env + LFO only.
    static const char*follow[]={"Off","Env + LFO"};
    group("FILTER B FOLLOWS A",follow,2,110,std::min(1,discrete(VcfBFollow,s[VcfBFollow])),0);
    return m;
  }
  if(panel==5){
    static const char*quality[]={"Raw","Anti-aliased (ADAA)","ADAA + 2x oversampling"};
    static const char*trim[]={"-12 dB","-6 dB","-3 dB","0 dB","+3 dB","+6 dB"};static const int trimDb[]={-12,-6,-3,0,3,6};
    int currentTrim=-1;for(int i=0;i<6;++i)if(std::abs(s[DistOutput]*24-12-trimDb[i])<.05)currentTrim=i;
    group("QUALITY",quality,3,130,discrete(DistQuality,s[DistQuality]),1);
    group(outputModulated?"OUTPUT TRIM (MODULATED)":"OUTPUT TRIM",trim,6,140,currentTrim,3);
    return m;
  }
  const bool vco=panel==0||panel==2;
  m.push_back(MenuItem::action("Copy",1,"Ctrl+C"));
  // Match the preset menus: actions which do not apply are not offered.
  if(canPaste){
    m.push_back(MenuItem::action("Paste",2,"Ctrl+V"));
    m.push_back(MenuItem::action(vco?"Paste to other oscillator":"Paste to other envelope",3));
  }
  if(vco)m.push_back(MenuItem::action("Swap VCO1 / VCO2",4));
  m.push_back(MenuItem::separator());
  m.push_back(MenuItem::action("Reset",5));
  m.push_back(MenuItem::action("Randomize",6));
  m.push_back(MenuItem::submenu("Mutate",{MenuItem::action("5 %",10),MenuItem::action("10 %",11),MenuItem::action("20 %",12),MenuItem::action("40 %",13)}));
  m.push_back(MenuItem::separator());
  if(vco){
    bool on=s[PitchLimit]>=.5;
    m.push_back(MenuItem::check("Clean pitch limit",170,on).sound(!on));
    return m;
  }
  const int e=panel==9;
  static const char*shape[]={"Follow curve","Swell","Smooth"},*range[]={"x1 (classic)","x3 (long)"};
  group("ATTACK SHAPE",shape,3,150,discrete(Eg1Shape+e,s[Eg1Shape+e]),0);
  group("TIME RANGE",range,2,160,discrete(Eg1Range+e,s[Eg1Range+e]),0);
  return m;
}
} // namespace xs::menu
