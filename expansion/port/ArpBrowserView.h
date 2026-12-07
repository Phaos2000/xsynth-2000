// GPL-2.0-or-later. ARP library overlay, in the same screen coordinates and
// native theme as the preset browser. The editor owns the audio transaction.
#pragma once
#include "ArpPatternLibrary.h"
#include "PresetPainter.h"
#include <vector>
namespace xs::arpBrowser {
using namespace presets::layout;
using presets::Painter;
using presets::Palette;
using presets::Align;
using Entry=arp::library::Entry;
inline constexpr int VisibleRows=19;
inline constexpr Rect Categories=LeftCol, Patterns{MidCol.x,RegionTop,ContentRight-MidCol.x,RegionBottom-RegionTop};
inline constexpr Rect categoryRow(int row){return {Categories.x+Pad,RegionTop+Bar+2*Pad+row*Row,Categories.w-2*Pad,Row};}
inline constexpr Rect patternRow(int row){return {Patterns.x+Pad,RegionTop+Bar+2*Pad+row*Row,Patterns.w-2*Pad,Row};}
inline constexpr Rect SaveAs{ContentLeft,FooterY,HeaderButtonW,Button}, Rename{SaveAs.r()+Pad,FooterY,HeaderButtonW,Button};
inline constexpr Rect Load{ColumnBrowse,FooterY,HeaderButtonW,Button}, Cancel{ColumnSave,FooterY,HeaderButtonW,Button};
inline constexpr int NameSheetWidth=2*Pad+sheetSpan(6), NameSheetHeight=2*Pad+Bar+Button*2+Line+3*Gap;
inline constexpr Rect NameSheet{(Overlay.w-NameSheetWidth)/2,sheetTopFor(NameSheetHeight),NameSheetWidth,NameSheetHeight};
inline constexpr Rect NameField{NameSheet.x+Pad,NameSheet.y+Pad+Bar+Gap,NameSheet.w-2*Pad,Button};
inline constexpr Rect NameOK{NameField.r()-sheetSpan(2),NameSheet.b()-Pad-Button,sheetSpan(2),Button};
inline constexpr Rect NameCancel{NameOK.x-Gap-sheetSpan(2),NameOK.y,sheetSpan(2),Button};
enum class Form {None,Save,Rename};
struct View {
  arp::library::Catalog catalog;
  std::filesystem::path factoryFile,userDir;
  std::vector<std::string> groups;
  std::vector<int> filtered;
  int group=0,selected=-1,first=0,slot=0,previewed=-1;
  bool opened=false,replaceName=false,observedSlot=false;
  Form form=Form::None;
  std::string name,status,originalName;
  arp::Pattern originalPattern{};
  uint64_t revision=0;
  const Entry* entry()const {
    return selected>=0 && selected<int(filtered.size())?&catalog.entries[filtered[selected]]:nullptr;
  }
  bool matches(const Entry& e,int g)const {
    return g==0 || (g==int(groups.size())-1?e.user:!e.user&&e.category==groups[g]);
  }
  void filter(int newGroup){
    group=std::clamp(newGroup,0,int(groups.size())-1);
    filtered.clear();
    for(int i=0;i<int(catalog.entries.size());++i)
      if(matches(catalog.entries[i],group))filtered.push_back(i);
    selected=filtered.empty()?-1:0;first=0;
  }
  void refresh(){
    std::string old=group<int(groups.size())?groups[group]:"ALL";
    catalog.scan(factoryFile,userDir);
    groups={"ALL"};
    for(const auto&e:catalog.entries)
      if(!e.user&&std::find(groups.begin()+1,groups.end(),e.category)==groups.end())groups.push_back(e.category);
    std::sort(groups.begin()+1,groups.end());groups.push_back("USER");
    auto found=std::find(groups.begin(),groups.end(),old);
    filter(found==groups.end()?0:int(found-groups.begin()));
    status=catalog.error;
  }
  void reveal(int index){
    if(filtered.empty()){selected=-1;first=0;return;}
    selected=std::clamp(index,0,int(filtered.size())-1);
    first=std::clamp(first,std::max(0,selected-VisibleRows+1),selected);
  }
  void alignByName(const std::string& label){
    for(int i=0;i<int(filtered.size());++i)if(catalog.entries[filtered[i]].name==label){reveal(i);return;}
  }
  void beginName(Form target){
    if(target==Form::Rename&&(!entry()||!entry()->user))return;
    form=target;name=target==Form::Rename?entry()->name:originalName;
    replaceName=true;status.clear();
  }
  bool writeName(){
    if(form==Form::None)return false;
    Entry saved;
    const bool ok=form==Form::Save?catalog.saveAs(originalPattern,name,saved):
        entry()&&entry()->user&&catalog.rename(*entry(),name,saved);
    if(!ok){status=catalog.error;return false;}
    form=Form::None;refresh();filter(int(groups.size())-1);
    for(int i=0;i<int(filtered.size());++i)if(catalog.entries[filtered[i]].file==saved.file){reveal(i);break;}
    return true;
  }
  int rowAt(int x,int y)const {
    auto r=patternRow(0);
    if(!Rect{r.x,r.y,r.w,VisibleRows*Row}.contains(x,y))return -1;
    int index=first+(y-r.y)/Row;
    return index<int(filtered.size())?index:-1;
  }
  void draw(Painter&p,const Palette&c)const{
    using namespace presets;
    region(p,c,Overlay);region(p,c,Categories);region(p,c,Patterns);
    const std::string title="ARP PATTERNS  /  SLOT "+std::string(1,char('A'+slot));
    p.text(ContentLeft+Pad,TopY+Button/2,title,Text11,true,c.text,Align::Left);
    p.text(ContentRight-Pad,TopY+Button/2,"Hold keys to audition",Text11,false,c.dim,Align::Right);
    sectionBar(p,c,{categoryRow(0).x,RegionTop+Pad,categoryRow(0).w,Bar},"CATEGORY");
    sectionBar(p,c,{patternRow(0).x,RegionTop+Pad,patternRow(0).w,Bar},"PATTERNS");
    for(int g=0;g<int(groups.size())&&g<VisibleRows;++g){
      auto r=categoryRow(g);
      if(g==group){p.fill(r,c.selectedRow);outline(p,r,c.accent);}
      p.text(r.x+Pad,r.y+Row/2,groups[g],Text11,false,c.text,Align::Left,r.w-40);
      const auto count=std::count_if(catalog.entries.begin(),catalog.entries.end(),[&](const Entry&e){return matches(e,g);});
      p.text(r.r()-Pad,r.y+Row/2,std::to_string(count),Text9,false,c.dim,Align::Right);
    }
    for(int i=0;i<VisibleRows&&first+i<int(filtered.size());++i){
      auto r=patternRow(i);int index=filtered[first+i];const auto &e=catalog.entries[index];
      p.fill(r,first+i==selected?c.selectedRow:i%2?c.altRow:c.field);
      if(first+i==selected)outline(p,r,c.accent);
      p.text(r.x+Pad,r.y+Row/2,e.name,Text11,false,c.text,Align::Left,270);
      p.text(r.x+288,r.y+Row/2,e.user?"USER":e.category,Text9,false,c.dim,Align::Left,140);
      for(int step=0;step<16;++step) {
        const bool enabled=step<e.pattern.length&&e.pattern.steps[step%e.pattern.len(arp::Trig)].on;
        p.fill({r.r()-148+step*8,r.y+7,5,6},enabled?c.accent:c.bevelDark);
      }
    }
    if(filtered.empty()){auto r=patternRow(0);p.text(r.x+Pad,r.y+Row/2,"No patterns in this category",Text11,false,c.dim,Align::Left);}
    if(!filtered.empty()){
      const std::string range=std::to_string(first+1)+"-"+std::to_string(std::min(first+VisibleRows,int(filtered.size())))+" / "+std::to_string(filtered.size());
      p.text(Patterns.r()-Pad,Patterns.b()-12,range,Text9,false,c.dim,Align::Right);
    }
    button(p,c,SaveAs,"SAVE SLOT AS");
    if(entry()&&entry()->user)button(p,c,Rename,"RENAME");else disabledButton(p,c,Rename,"RENAME");
    if(entry())primaryButton(p,c,Load,"LOAD");else disabledButton(p,c,Load,"LOAD");
    button(p,c,Cancel,"CANCEL");
    if(form==Form::None)p.text(Rename.r()+Pad,FooterY+Button/2,status,Text11,false,c.readout,Align::Left,Load.x-Rename.r()-2*Pad);
    if(form!=Form::None){
      p.dim(Overlay,.52);region(p,c,NameSheet);
      sectionBar(p,c,{NameField.x,NameSheet.y+Pad,NameField.w,Bar},form==Form::Save?"SAVE SLOT AS":"RENAME USER PATTERN");
      textField(p,c,NameField,name,"Pattern name",true);
      if(replaceName&&!name.empty())p.fill({NameField.x+Pad,NameField.b()-4,std::min(p.textWidth(name,Text11,false),NameField.w-2*Pad),1},c.accent);
      p.text(NameField.x,NameField.b()+Gap+Line/2,status,Text9,false,c.readout,Align::Left,NameField.w);
      primaryButton(p,c,NameOK,form==Form::Save?"SAVE":"RENAME");button(p,c,NameCancel,"CANCEL");
    }
  }
};
} // namespace xs::arpBrowser
