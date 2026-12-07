// GPL-2.0-or-later. Reversible ARP title menu model using existing host ids.
// No new ruler row, no direct DSP writes, no host id changes. LEARN sends
// a validated held-note capture to the processor for native ARPS storage.
#pragma once
#include "Arp.h"
#include "ArpUi.h"
#include "ThemedMenu.h"
namespace xs::arpUi {
using menu::Menu;using menu::MenuItem;
inline constexpr int ChordCommandBase=5000,ChordCommandStride=128;
inline constexpr int LearnCommandBase=5900;
static_assert(LearnCommandBase>=ChordCommandBase+5*ChordCommandStride);
static_assert(arp::chords::Count+arp::chords::UserSlots<ChordCommandStride);
inline constexpr int chordCommand(int id,int choice){return ChordCommandBase+(id-ArpChord)*ChordCommandStride+choice;}
inline bool chordParameterCommand(int command,int&id,double&value){
  if(command<ChordCommandBase||command>=ChordCommandBase+5*ChordCommandStride)return false;
  int code=command-ChordCommandBase;
  int parameter=ArpChord+code/ChordCommandStride,choice=code%ChordCommandStride;
  if(choice>stepsFor(parameter))return false;
  id=parameter;value=double(choice)/stepsFor(parameter);return true;
}
inline std::string chordText(int id,int choice){char text[96]{};extraText(id,double(choice)/stepsFor(id),text,sizeof(text));return text;}
template<class S>MenuItem chordRadio(int id,int choice,const S&s){
  const int current=discrete(id,s[id]);
  return MenuItem::radio(chordText(id,choice),chordCommand(id,choice),choice==current)
    .sound(current==discrete(id,extraDefault(id)));
}
template<class S>MenuItem chordField(const char*label,int id,Menu items,const S&s,bool enabled=true){
  auto field=MenuItem::submenu(label,std::move(items));field.hint=chordText(id,discrete(id,s[id]));field.enabled=enabled;
  return field;
}
// This model is drawn and hit-tested via the ordinary themed module-menu
// primitive. Its icon is always adjacent to the existing centred title;
// coordinates are logical window coordinates (not device pixels).
inline menu::Rect chordMenuIcon(int titleRight,int titleCenterY){return menu::iconBox(titleRight,titleCenterY);}
template<class S>Menu chordTitleMenu(const S&s,const arp::Patch*patch,bool allowLearn=false){
  namespace ch=arp::chords;
  const int chord=discrete(ArpChord,s[ArpChord]),mode=discrete(ArpChordMode,s[ArpChordMode]);
  const bool on=chord>0,scale=mode==int(ch::Mode::Scale);
  auto radios=[&](int id){Menu m;for(int k=0;k<=stepsFor(id);++k)m.push_back(chordRadio(id,k,s));return m;};
  Menu rows;
  rows.push_back(chordField("MODE",ArpChordMode,radios(ArpChordMode),s));
  // Scale mode uses the existing ArpChord value only as on/off. Do not
  // pretend a named fixed chord affects scale voicing. Keep its stored index
  // if already enabled; explicitly enabling from OFF uses index 1.
  Menu choices{chordRadio(ArpChord,0,s)};
  int notes=1;
  if(scale){
    auto enable=MenuItem::radio("ON (scale shape)",chordCommand(ArpChord,on?chord:1),on).sound(!on);
    choices.push_back(std::move(enable));
    auto field=chordField("CHORD",ArpChord,std::move(choices),s);field.hint=on?"ON":"OFF";rows.push_back(std::move(field));
    rows.push_back(chordField("SHAPE",ArpChordShape,radios(ArpChordShape),s,on));
    notes=ch::Shapes[discrete(ArpChordShape,s[ArpChordShape])].n;
  }else{
    for(int group=0;group<int(ch::Group::Count);++group){
      Menu members;
      for(int k=0;k<ch::Count;++k)if(ch::Table[k].group==ch::Group(group))members.push_back(chordRadio(ArpChord,k+1,s));
      auto field=MenuItem::submenu(ch::GroupNames[group],std::move(members));
      if(on&&chord<=ch::Count&&ch::Table[chord-1].group==ch::Group(group))field.hint=chordText(ArpChord,chord);
      choices.push_back(std::move(field));
    }
    Menu user;
    for(int k=0;k<ch::UserSlots;++k){
      auto item=chordRadio(ArpChord,ch::Count+1+k,s);
      if(!patch||!patch->chords[k].count){item.hint="Empty";item.disabled();}
      user.push_back(std::move(item));
    }
    choices.push_back(MenuItem::submenu("USER",std::move(user)));
    if(allowLearn){Menu targets;for(int k=0;k<ch::UserSlots;++k)targets.push_back(MenuItem::action("USER "+std::to_string(k+1),LearnCommandBase+k,patch&&patch->chords[k].count?"Replace":"Empty"));
      auto learn=MenuItem::submenu("LEARN",std::move(targets));learn.hint="Hold 2-7 keys";choices.push_back(std::move(learn));}
    rows.push_back(chordField("CHORD",ArpChord,std::move(choices),s));
    if(on)notes=chord<=ch::Count?ch::Table[chord-1].n:patch?std::max(1,int(patch->chords[chord-ch::Count-1].count)):1;
  }
  auto voice=radios(ArpChordVoice);
  if(notes<3){voice[int(ch::Voicing::Drop2)].hint="Requires 3 notes";voice[int(ch::Voicing::Drop2)].disabled();}
  if(notes<4){voice[int(ch::Voicing::Drop3)].hint="Requires 4 notes";voice[int(ch::Voicing::Drop3)].disabled();}
  rows.push_back(chordField("VOICE",ArpChordVoice,std::move(voice),s,on));
  auto inv=radios(ArpChordInv);
  for(int k=notes;k<int(inv.size());++k){inv[k].disabled();inv[k].hint="Not available for this chord";}
  auto inversion=chordField("INV",ArpChordInv,std::move(inv),s,on);
  const int stored=discrete(ArpChordInv,s[ArpChordInv]);
  if(on&&stored>=notes)inversion.hint+=" (plays "+chordText(ArpChordInv,notes-1)+")";
  rows.push_back(std::move(inversion));
  return {MenuItem::submenu("CHORD",std::move(rows))};
}
template<class S>void drawChordMenuIcon(menu::Painter&p,const menu::Palette&palette,int titleRight,int titleCenterY,bool hot,const S&s,const arp::Patch*patch){
  menu::drawIcon(p,palette,chordMenuIcon(titleRight,titleCenterY),menu::changed(chordTitleMenu(s,patch)),hot);
}
}
