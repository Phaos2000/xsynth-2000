// GPL-2.0-or-later. Live editor handoff: no preset recall, grid restart or RT allocation.
#include "DocumentExchange.h"
#include <cstdlib>
#include <new>
#include <stdexcept>
#include <iostream>
static bool watch=false;static int allocations=0,frees=0;
void*operator new(std::size_t n){if(watch)++allocations;if(void*p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void*p)noexcept{if(watch&&p)++frees;std::free(p);}
void operator delete(void*p,std::size_t)noexcept{::operator delete(p);}
using namespace xs;
namespace ar=xs::arp;namespace ed=xs::arp::edit;
static int checks=0;
static void expect(bool ok,const char*m){++checks;if(!ok)throw std::runtime_error(m);}
struct Host{
  ar::Engine arp;ar::SlotSelection selection;ar::Clock clock;int sample=0;
  std::array<ar::Out,ar::MinOutCapacity>out{};std::vector<ar::Out>events;
  Host(){clock.bpm=120;clock.playing=true;clock.ppqValid=true;clock.sampleRate=48000;arp.settings.state=ar::State::On;arp.settings.restart=ar::Restart::Song;arp.settings.collectMs=0;}
  void run(int end,int block,const ar::Input*e=nullptr){
    while(sample<end){int n=std::min(block,end-sample);clock.ppq=sample/24000.;
      watch=true;int count=arp.process(clock,n,e,e?1:0,out.data(),out.size());watch=false;e=nullptr;
      for(int i=0;i<count;++i){out[i].offset+=sample;events.push_back(out[i]);}sample+=n;}
  }
};
static void engineEdits(int block){
  Host h;ar::Patch p;p.slots[0].length=4;p.slots[0].steps[0].ratch=2;
  h.arp.restorePatch(p,0);h.selection.restore(h.arp);
  ar::Input down{0,60,true,.8f,41},up{0,60,false,0,41};
  h.run(1000,block,&down);expect(h.arp.heldCount()==1&&h.arp.running(),"fixture did not run");
  const auto old=h.arp.pattern;auto edited=old;for(int k=0;k<4;++k)edited.steps[k].note=12;
  watch=true;h.arp.editSlot(0,edited);watch=false;
  expect(h.arp.editPending()&&h.arp.pattern.steps[2].note==0&&h.arp.patch().slots[0].steps[2].note==12,"queued edit snapshot/active split");
  h.run(7000,block);expect(!h.arp.editPending()&&h.arp.heldCount()==1&&h.arp.running(),"edit reset held state");
  h.run(19000,block);h.run(28000,block,&up);
  std::vector<std::pair<int,int>>ons;
  int balance=0;for(const auto&e:h.events){if(e.kind==ar::Out::NoteOn){ons.push_back({e.offset,e.pitch});++balance;}else if(e.kind==ar::Out::NoteOff)--balance;expect(balance>=0,"edit note release before start");}
  expect(ons==std::vector<std::pair<int,int>>{{0,60},{3000,60},{6000,60},{12000,72},{18000,72}}&&balance==0,"editing moved old ratchet/grid or stranded note");
  expect(h.arp.heldCount()==0&&!h.arp.running(),"note-off no longer matched");
  // Pending old slot edit must not be discarded when a switch takes priority.
  Host h2;h2.arp.restorePatch(p,0);h2.selection.restore(h2.arp);h2.run(19000,block,&down);
  h2.arp.editSlot(0,edited);h2.selection.request(h2.arp,1);h2.run(25000,block);
  expect(h2.arp.slot()==1&&h2.arp.heldCount()==1&&h2.arp.patch().slots[0].steps[0].note==12,"switch erased pending edited slot or held notes");
  // A newer edit replaces a pending edit; no old intermediate edit eventually lands.
  Host h3;h3.arp.restorePatch(p,0);h3.run(1000,block,&down);h3.arp.editSlot(0,edited);edited.steps[2].note=7;h3.arp.editSlot(0,edited);h3.run(13000,block);
  expect(h3.arp.pattern.steps[2].note==7&&!h3.arp.editPending(),"latest edit lost");
  // A new negative nudge must never pull an already-past step forward
  // to the edit callback. Old g1 and g2 remain on their old timing until
  // a following future on-grid nudge is safe.
  Host nudged;ar::Patch uneven;uneven.slots[0].length=4;
  for(int k=0;k<4;++k)uneven.slots[0].steps[k].nudge=23;
  nudged.arp.settings.swing=.75;nudged.arp.restorePatch(uneven,0);
  nudged.run(5000,block,&down);auto early=uneven.slots[0];for(int k=0;k<4;++k){early.steps[k].nudge=-23;early.steps[k].note=7;}
  nudged.arp.editSlot(0,early);nudged.run(17000,block);
  expect(!nudged.arp.editPending(),"safe nudge edit never committed");
  nudged.run(23000,block);
  std::vector<std::pair<int,int>>nudgeOn;
  for(const auto&e:nudged.events)if(e.kind==ar::Out::NoteOn)nudgeOn.push_back({e.offset,e.pitch});
  expect(nudgeOn==std::vector<std::pair<int,int>>{{4313,60},{10438,60},{16313,60},{19563,67},{19688,67}},"nudge edit fired a late or duplicate step");
  // Playing custom rate on B through KEEP is allowed only until KEEP is removed.
  Host h4;p.keepSettings=true;p.slots[1].play.valid=true;p.slots[1].play.stepBeats=.3f;h4.arp.restorePatch(p,0);h4.selection.restore(h4.arp);h4.run(1000,block,&down);
  h4.selection.request(h4.arp,1);expect(h4.arp.queued()==1,"KEEP did not queue custom rate");
  p.keepSettings=false;watch=true;ed::audioApply(h4.arp,h4.selection,p,{0,true});watch=false;
  expect(h4.arp.queued()==-1&&h4.selection.reason==ar::SlotReason::UnsupportedRate,"KEEP off left unsupported queued slot");
  h4.run(25000,block);expect(h4.arp.slot()==0&&h4.arp.settings.stepBeats==.25,"unsupported edit activation altered grid");
  p.slots[1].play.stepBeats=.5f;
  ed::audioApply(h4.arp,h4.selection,p,{2,false});
  expect(h4.selection.requested==0&&h4.selection.reason==ar::SlotReason::None&&h4.arp.queued()==-1,"resolved refusal leaves misleading requested state");
  h4.selection.request(h4.arp,1);expect(h4.arp.queued()==1,"converted slot must be explicitly selected again");
}
int main(){try{
  for(int block:{1,17,64,127,511})engineEdits(block);
  table::Document doc;auto patch=std::make_shared<ar::Patch>();patch->slots[0].steps[31].note=17;patch->slots[0].play.valid=true;patch->slots[0].play.stepBeats=.3f;patch->slots[2].length=32;doc.arp=patch;
  ed::Request r;r.kind=ed::Kind::Pattern;r.slot=0;r.pattern=patch->slots[0];r.pattern.steps[0].note=5;r.pattern.steps[31].note=0;r.pattern.play.stepBeats=.5f;
  auto bytes=ed::encode(r);ed::Request parsed;
  expect(ed::decode(bytes.data(),bytes.size(),parsed)&&parsed.slot==0&&parsed.pattern.steps[0].note==5,"edit packet roundtrip");
  for(size_t n=0;n<bytes.size();++n)expect(!ed::decode(bytes.data(),n,parsed),"truncated pattern packet accepted");
  ed::Changes changes;expect(ed::apply(doc,r,changes)&&changes.slots==1&&!changes.keep,"slot edit denied");
  expect(doc.arp->slots[0].steps[0].note==5&&doc.arp->slots[0].steps[31].note==17&&doc.arp->slots[0].play.stepBeats==.3f,"edit changed hidden cells or saved rate");
  r.slot=2;r.pattern.length=16;expect(!ed::apply(doc,r,changes)&&doc.arp->slots[2].length==32,"extended pattern truncated through forged edit");
  r.slot=1;r.pattern.length=16;r.pattern.laneLen[ar::Vel]=32;expect(!ed::apply(doc,r,changes),"forged extended lane accepted");
  r.pattern.laneLen[ar::Vel]=0;r.pattern.steps[0].vel=0;expect(!ed::apply(doc,r,changes),"invalid edited velocity accepted");
  r={ed::Kind::Name,2};expect(r.name.set("UP 32"),"name fixture");bytes=ed::encode(r);
  expect(ed::decode(bytes.data(),bytes.size(),parsed)&&ed::apply(doc,parsed,changes)&&!changes.slots&&!changes.keep&&doc.arpNames[2].text()=="UP 32","extended name edit should be metadata-only");
  r={ed::Kind::ConvertRate,0};r.rate=7;bytes=ed::encode(r);
  expect(ed::decode(bytes.data(),bytes.size(),parsed)&&ed::apply(doc,parsed,changes)&&doc.arp->slots[0].play.stepBeats==.25f&&changes.slots==1,"explicit rate conversion failed");
  r.rate=99;expect(ed::encode(r).empty()&&!ed::apply(doc,r,changes),"unsupported conversion accepted");
  // Immutable document exchange: coalesce ARP and matrix edits, never full
  // reset or stale numeric automation. Snapshot carries accepted metadata.
  DocumentExchange exchange;auto s=defaults();s[ArpSlot]=1./3.;expect(exchange.restore(s,doc),"initial restore");
  StateMessage message;const table::Document*current=nullptr;int owner=-1;
  expect(exchange.audioRestore(message,current,owner)&&message.applyParameters&&current->arp,"initial audio restore");
  int initialOwner=owner;uint64_t generation=message.generation;
  exchange.audioPublish(s,generation,1u<<initialOwner);
  r={ed::Kind::Pattern,0};r.pattern=doc.arp->slots[0];r.pattern.steps[1].note=6;
  expect(exchange.restoreArpEdit(r),"first pending edit");
  r.slot=1;r.pattern=doc.arp->slots[1];r.pattern.steps[3].note=-3;
  expect(exchange.restoreArpEdit(r),"second pending edit");
  expect(exchange.restoreMatrixTarget(0,LfoModifierDestinationFirst),"matrix edit must coalesce, not discard ARP");
  s[ArpSlot]=0.;exchange.audioPublish(s,generation,1u<<initialOwner); // newer actual audio state before edit callback
  auto pending=exchange.snapshot();expect(pending.first[ArpSlot]==0&&pending.second.arp->slots[0].steps[1].note==6&&pending.second.arp->slots[1].steps[3].note==-3,"pending edit reverted active PARM or earlier edit");
  watch=true;bool accepted=exchange.audioRestore(message,current,owner);watch=false;
  expect(accepted&&!message.applyParameters&&message.arpEditSlots==3&&!message.arpEditKeep&&current->matrixTargets[0]==LfoModifierDestinationFirst,"pending flags not merged");
  ar::Engine engine;ar::SlotSelection selection;
  watch=true;ed::audioApply(engine,selection,*current->arp,{message.arpEditSlots,message.arpEditKeep});exchange.audioPublish(s,message.generation,1u<<initialOwner);watch=false;
  expect(engine.slots[0].steps[1].note==6&&engine.slots[1].steps[3].note==-3,"coalesced edit lost on audio");
  // Full restore superseded by metadata edit still remains full restore.
  expect(exchange.restore(s,doc),"second full restore");
  r={ed::Kind::KeepSettings,0};r.keep=true;expect(exchange.restoreArpEdit(r),"KEEP after pending full restore");
  expect(exchange.audioRestore(message,current,owner)&&message.applyParameters&&current->arp->keepSettings,"asset-only edit erased pending full recall");
  expect(!allocations&&!frees,"audio edit handoff allocated or freed heap storage");
  std::cout<<"PASS "<<checks<<" live ARP edit checks; zero RT allocation/free; grid and held-note continuity\n";return 0;
}catch(const std::exception&e){watch=false;std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
