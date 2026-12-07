// GPL-2.0-or-later. Optional ARPN and safe access to imported extended patterns.
#include "Core.h"
#include "Morph.h"
#include "ArpState.h"
#include "ArpUi.h"
#include "ProtectState.h"
#include <iostream>
#include <stdexcept>
using namespace xs;
namespace ar=xs::arp;
namespace ds=xs::documentState;
static int checks=0;
static void expect(bool ok,const char*message){++checks;if(!ok)throw std::runtime_error(message);}
static std::vector<ar::Out> play(const ar::Patch&patch,int slot){
  ar::Engine engine;engine.restorePatch(patch,slot);engine.settings.state=ar::State::On;
  engine.settings.restart=ar::Restart::Song;engine.settings.stepBeats=.25;
  ar::Clock clock;clock.bpm=120;clock.playing=true;clock.ppqValid=true;clock.sampleRate=48000;
  ar::Input down{0,60,true,.8f,5};
  std::array<ar::Out,ar::MinOutCapacity>out{};std::vector<ar::Out>events;
  for(int start=0;start<32*6000;){
    int n=std::min(127,32*6000-start);clock.ppq=start/24000.;
    int count=engine.process(clock,n,start==0?&down:nullptr,start==0?1:0,out.data(),out.size());
    for(int k=0;k<count;++k){out[k].offset+=start;events.push_back(out[k]);}
    start+=n;
  }
  return events;
}
int main(){try{
  table::Document doc;
  expect(table::arpSlotLabel(doc.arpNames,0)=="SLOT A"&&table::arpSlotLabel(doc.arpNames,3)=="SLOT D","truthful unnamed fallback");
  expect(ds::encodeArpNames(doc.arpNames).empty(),"empty names produce a new chunk");
  expect(doc.arpNames[0].set("Rising Steps"),"ASCII label");
  std::string unicode;for(int i=0;i<24;++i)unicode+="\xf0\x9f\x8e\xb5";
  expect(doc.arpNames[1].set(unicode)&&doc.arpNames[1].text()==unicode,"UTF-8 24 codepoint limit");
  expect(doc.arpNames[3].set(""),"empty slot label accepted");
  for(auto bad:{std::string(25,'x'),unicode+"x",std::string("x\0y",3),std::string("\xc0\xaf"),std::string("\xed\xa0\x80"),std::string("\xf4\x90\x80\x80"),std::string("\xc2"),std::string("line\n"),std::string("\x7f"),std::string("\xc2\x85")}){
    expect(!doc.arpNames[1].set(bad)&&doc.arpNames[1].text()==unicode,"invalid name accepted or damaged prior value");
  }
  expect(table::arpSlotLabel(doc.arpNames,0)=="Rising Steps","author label");
  auto names=ds::encodeArpNames(doc.arpNames);
  table::ArpNames decoded;
  expect(ds::decodeArpNames(names.data(),names.size(),1,decoded)&&ds::encodeArpNames(decoded)==names,"name payload byte roundtrip");
  for(size_t n=0;n<names.size();++n)expect(!ds::decodeArpNames(names.data(),n,1,decoded)&&ds::encodeArpNames(decoded)==names,"truncation changed names");
  expect(!ds::decodeArpNames(names.data(),names.size(),2,decoded),"future name version accepted");
  auto corrupt=names;corrupt[1]=0;
  expect(!ds::decodeArpNames(corrupt.data(),corrupt.size(),1,decoded),"control byte accepted");
  corrupt=names;corrupt[0]=97;
  expect(!ds::decodeArpNames(corrupt.data(),corrupt.size(),1,decoded),"excess byte length accepted");
  corrupt=names;corrupt.push_back(0);
  expect(!ds::decodeArpNames(corrupt.data(),corrupt.size(),1,decoded),"trailing name bytes accepted");
  auto authored=std::make_shared<ar::Patch>();auto &p=authored->slots[0];p.length=32;
  for(int i=0;i<32;++i)p.steps[i].note=int8_t(i%12);
  auto &q=authored->slots[1];q.length=16;q.laneLen[ar::Note]=32;
  for(int i=0;i<32;++i)q.steps[i].note=int8_t(i%12);
  doc.arp=authored;
  const auto originalArps=ar::state::encode(*doc.arp);
  expect(!arpUi::editablePattern(p)&&!arpUi::editablePattern(q),"extended patterns not protected");
  expect(arpUi::editablePattern(authored->slots[2]),"standard pattern wrongly read-only");
  for(int lane=0;lane<ar::LaneCount;++lane){ar::Pattern x;x.laneLen[lane]=17;expect(!arpUi::editablePattern(x),"extended lane left editable");x.laneLen[lane]=16;expect(arpUi::editablePattern(x),"16-step lane rejected");}
  auto state=defaults();state[ArpState]=.5;
  auto bytes=protect::encodeHost(state,doc,false);
  table::Document assets;State restored;bool enabled=true;
  expect(decodeDocument(bytes.data(),bytes.size(),restored,assets)&&restored==state&&assets.arp&&protect::readHost(bytes,enabled)&&!enabled,"named document restore");
  expect(ar::state::encode(*assets.arp)==originalArps&&ds::encodeArpNames(assets.arpNames)==names,"name changed ARPS or name lost");
  expect(protect::encodeHost(restored,assets,enabled)==bytes,"named document roundtrip not exact");
  for(int slot:{0,1}){
    expect(!arpUi::editablePattern(assets.arp->slots[slot]),"extended pattern protection lost on restore");
    auto a=play(*doc.arp,slot),b=play(*assets.arp,slot);expect(a.size()==b.size(),"restored event count");
    int on=0;
    for(size_t i=0;i<a.size();++i){
      expect(a[i].kind==b[i].kind&&a[i].offset==b[i].offset&&a[i].pitch==b[i].pitch&&a[i].value==b[i].value&&a[i].noteId==b[i].noteId&&a[i].flags==b[i].flags,"names altered playback");
      if(b[i].kind==ar::Out::NoteOn){expect(b[i].offset==on*6000&&b[i].pitch==60+on%12,"extended pattern lost an exact-grid note");++on;}
    }
    expect(on==32,"extended pattern not playing all 32 notes");
  }
  auto items=ds::collectEdit(doc);
  expect(items.size()==2&&!items.back().essential&&!std::memcmp(items.back().type,"ARPN",4),"names not optional");
  ds::EncodeNotes notes;auto budget=ds::encodeEdit(items,8+12+((originalArps.size()+3)&~size_t(3)),&notes);
  table::Document budgetDocument;
  expect(ds::decodeEdit(budget.data(),budget.size(),budgetDocument)&&budgetDocument.arp&&ar::state::encode(*budgetDocument.arp)==originalArps&&ds::encodeArpNames(budgetDocument.arpNames).empty()&&notes.dropped==std::vector<std::string>{"ARPN"},"name budget displaced ARPS or didn't report omission");
  for(int wrong:{1,2}){
    auto bad=bytes;const uint8_t tag[]={'A','R','P','N'};auto at=std::search(bad.begin(),bad.end(),tag,tag+4);
    expect(at!=bad.end(),"ARPN missing");
    if(wrong==1)at[4]=2;else at[12]=255;
    expect(decodeDocument(bad.data(),bad.size(),restored,assets)&&assets.arp&&restored==state&&ar::state::encode(*assets.arp)==originalArps&&ds::encodeArpNames(assets.arpNames).empty(),"invalid ARPN damaged essential state");
  }
  doc.arpNames={};bytes=encodeDocument(state,doc);
  expect(decodeDocument(bytes.data(),bytes.size(),restored,assets)&&assets.arp&&ds::encodeArpNames(assets.arpNames).empty(),"old ARPS without names");
  expect(ar::state::encode(*assets.arp)==originalArps,"old ARPS changed");
  bytes=encode(state);
  expect(decodeDocument(bytes.data(),bytes.size(),restored,assets)&&!assets.arp&&ds::encodeArpNames(assets.arpNames).empty(),"legacy document retained name metadata");
  std::cout<<"PASS ARPN "<<checks<<" checks; 32-step imported playback unchanged (both pattern and lane length)\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
