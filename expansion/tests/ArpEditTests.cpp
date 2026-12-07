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
static void browserGrid(int block,bool keep){
  Host h;ar::Patch original;original.keepSettings=keep;
  original.slots[0].length=4;
  auto candidate=original.slots[0];candidate.length=32;
  candidate.play.valid=true;candidate.play.stepBeats=float(1./3);candidate.play.gate=.5f;
  for(auto& step:candidate.steps)step.note=12;
  h.arp.restorePatch(original,0);
  ar::Input down{0,60,true,.8f,123};
  h.run(3100,block,&down);
  h.arp.previewSlot(0,&candidate);
  h.run(17000,block);
  expect(h.arp.patch().slots[0].length==4&&h.arp.heldCount()==1&&h.arp.settings.stepBeats==.25,
         "hover entered saved slot, changed host rate or lost key");
  h.arp.previewSlot(0,nullptr);
  h.run(24000,block);
  // A continuous PPQ clock across a 120 -> 90 BPM tempo change.
  while(h.sample<41000){
    int n=std::min(block,41000-h.sample);h.clock.bpm=90;h.clock.ppq=1+(h.sample-24000)/32000.;
    int count=h.arp.process(h.clock,n,nullptr,0,h.out.data(),int(h.out.size()));
    for(int i=0;i<count;++i){h.out[i].offset+=h.sample;h.events.push_back(h.out[i]);}
    h.sample+=n;
  }
  std::vector<std::pair<int,int>> actual;
  for(const auto&e:h.events)if(e.kind==ar::Out::NoteOn)actual.emplace_back(e.offset,e.pitch);
  const std::vector<std::pair<int,int>> expected={{0,60},{keep?6000:8000,72},{keep?12000:16000,72},
      {18000,60},{24000,60},{32000,60},{40000,60}};
  expect(actual==expected,"audition/cancel dropped, duplicated or moved a note across the host grid");
}
static void queuedBrowserGrid(int block){
  Host h;
  ar::Patch saved;saved.keepSettings=true;
  auto& authored=saved.slots[0];authored.length=8;
  for(auto& step:saved.slots[1].steps)step.note=19;
  h.arp.restorePatch(saved,0);h.selection.restore(h.arp);
  ar::Input down{0,60,true,.8f,42};
  h.run(1301,block,&down);
  h.selection.request(h.arp,1);
  expect(h.arp.queued()==1,"queued-browser fixture needs pending slot B");
  auto candidate=authored;
  for(auto& step:candidate.steps)step.note=7;
  candidate.play.valid=true;
  candidate.play.stepBeats=.5f;
  candidate.length=4;
  expect(!h.arp.previewSlot(0,&candidate),"shorter audition advanced a queued loop boundary");
  h.run(7500,block);
  candidate.length=32;
  expect(!h.arp.previewSlot(0,&candidate),"longer audition delayed a queued loop boundary");
  candidate.length=8;candidate.steps[0].nudge=-8;
  expect(!h.arp.previewSlot(0,&candidate),"different nudge admitted during queued transition");
  candidate.steps[0].nudge=0;
  expect(h.arp.previewSlot(0,&candidate),"matching trigger grid should still audition with KEEP");
  h.run(16000,block);
  expect(h.arp.pattern.steps[0].note==7&&h.arp.patch().slots[0].steps[0].note==0,
         "same-grid audition should sound while retaining original slot");
  h.arp.previewSlot(0,nullptr);
  h.arp.keepSettings=false;
  expect(!h.arp.previewSlot(0,&candidate),"transient rate could displace queued switch with KEEP off");
  candidate.play.valid=false;
  expect(h.arp.previewSlot(0,&candidate),"no saved settings means same-grid audition may proceed");
  h.run(22000,block);
  h.arp.previewSlot(0,nullptr);
  h.run(48000,block);
  expect(h.arp.slot()==0&&h.arp.queued()==1,"browser altered audible slot before original deadline");
  h.run(48001,block);
  expect(h.arp.slot()==1&&h.arp.queued()<0,"browser missed original queue deadline");
  std::vector<std::pair<int,int>> ons;
  for(const auto&e:h.events)if(e.kind==ar::Out::NoteOn)ons.emplace_back(e.offset,e.pitch);
  expect(ons==std::vector<std::pair<int,int>>{{0,60},{6000,60},{12000,67},{18000,67},
         {24000,60},{30000,60},{36000,60},{42000,60},{48000,79}},
         "queued slot changed on wrong sample, patterned events missing or duplicated");
}

static void pendingLibraryLoad(){
  DocumentExchange exchange;auto values=defaults();values[ArpRate]=7./11;
  table::Document doc;expect(exchange.restore(values,doc),"initial library fixture restore");
  ed::Request first{ed::Kind::LoadPattern,0};
  first.name.set("FIRST");first.pattern.length=32;first.pattern.play.valid=true;first.pattern.play.stepBeats=.125f;
  expect(exchange.restoreArpEdit(first),"first bulk load");
  ed::Request keep{ed::Kind::KeepSettings,0};keep.keep=true;
  expect(exchange.restoreArpEdit(keep),"coalesced KEEP");
  ed::Request second=first;second.name.set("SECOND");second.pattern.play.stepBeats=.5f;
  auto bytes=ed::encode(second);ed::Request parsed;
  expect(ed::decode(bytes.data(),bytes.size(),parsed)&&exchange.restoreArpEdit(parsed),"named bulk load wire");
  auto immediate=exchange.snapshot();
  expect(immediate.first[ArpRate]==9./11&&immediate.second.arpNames[0].text()=="SECOND"&&
    immediate.second.arp->slots[0].play.stepBeats==.5f&&immediate.second.arp->slots[0].length==32,"pending KEEP/load immediate recall");
  StateMessage message;const table::Document* assets=nullptr;int owner=-1;
  expect(exchange.audioRestore(message,assets,owner),"missing coalesced browser state");
  auto received=values;
  ed::loadedPlay(exchange.loadedPlayValues(owner),message.arpLoadPlay,0,[&](int id,double n){received[id]=n;});
  expect(received[ArpRate]==9./11&&assets->arpNames[0].text()=="SECOND","callback reapplied play from KEEP load");
}
static void learnChords(){
  Host h;h.arp.settings.state=ar::State::Off;
  ar::Input c{0,60,true,.8f,41},e{0,64,true,.8f,42},g{0,67,true,.8f,43},dup{0,64,true,.8f,44};
  h.run(17,17,&c);expect(!h.arp.heldChord().count,"single key became chord");
  h.run(34,17,&e);h.run(51,17,&g);
  auto rev=h.arp.heldChordRevision();auto chord=h.arp.heldChord();expect(chord.count==3&&chord.intervals[1]==4&&chord.intervals[2]==7,"physical capture incorrect");
  h.run(68,17,&dup);expect(h.arp.heldChordRevision()==rev,"duplicate key changed chord revision");
  dup.down=false;h.run(85,17,&dup);expect(h.arp.heldChordRevision()==rev,"duplicate release changed chord");
  { Host held;held.arp.settings.state=ar::State::Latch;
    held.run(17,17,&c);held.run(34,17,&e);
    ar::Input cUp=c,eUp=e;cUp.down=eUp.down=false;
    held.run(51,17,&cUp);held.run(68,17,&eUp);
    expect(held.arp.heldCount()==2&&!held.arp.heldChord().count,"latched tones treated as held keys");
    Host pedal;pedal.run(17,17,&c);pedal.run(34,17,&e);
    ar::Input sustain{0,0,true,0,-1,ar::Input::Sustain};
    pedal.run(51,17,&sustain);pedal.run(68,17,&cUp);pedal.run(85,17,&eUp);
    expect(pedal.arp.heldCount()==2&&!pedal.arp.heldChord().count,"sustained tones treated as held keys");
  }
  ar::UserChordMemory widest{7,{0,1,2,3,4,5,127}},round;
  expect(ar::learn::unpack(ar::learn::pack(widest),round)&&round.intervals==widest.intervals,"7-note full MIDI interval range");
  widest.intervals[6]=5;expect(!ar::learn::pack(widest),"duplicate interval accepted");
  ar::learn::Capture capture;watch=true;capture.publish(99,chord);auto shot=capture.read();watch=false;
  ar::UserChordMemory decoded;expect(shot.generation==99&&ar::learn::unpack(shot.bits,decoded)&&decoded.intervals==chord.intervals,"coherent capture failed");
  expect(!ar::learn::unpack(shot.bits|(uint64_t(1)<<52),decoded),"noncanonical high bits accepted");
  for(int i=0;i<5;++i){ar::Input note{0,uint8_t(70+i),true,.8f,50+i};h.run(102+17*i,17,&note);}
  expect(!h.arp.heldChord().count,"overfull chord truncated");
  h.arp.panic();h.run(187,17);expect(!h.arp.heldChord().count,"panic left stale capture");
  ed::Request r{ed::Kind::LearnedChord,7};r.chord=chord;
  auto wire=ed::encode(r);ed::Request parsed;expect(wire.size()==10&&ed::decode(wire.data(),wire.size(),parsed)&&parsed.slot==7&&parsed.chord.intervals==chord.intervals,"LEARN wire failed");
  for(size_t n=0;n<wire.size();++n)expect(!ed::decode(wire.data(),n,parsed),"truncated LEARN accepted");
  wire[9]|=0x80;expect(!ed::decode(wire.data(),wire.size(),parsed),"LEARN high bits accepted");
  table::Document doc;DocumentExchange exchange;auto s=defaults();
  expect(exchange.restore(s,doc),"learn init");StateMessage m;const table::Document*d=nullptr;int owner=-1;
  expect(exchange.audioRestore(m,d,owner),"learn audio init");exchange.audioPublish(s,m.generation,1u<<owner);
  expect(!exchange.restoreArpEdit(r)&&!exchange.restoreLearnedChord(r,m.generation+1),"unverified or stale learning accepted");
  expect(exchange.restoreLearnedChord(r,m.generation),"valid learning refused");
  expect(!exchange.restoreLearnedChord(r,m.generation),"duplicate stale generation accepted");
  auto saved=exchange.snapshot().second;expect(saved.arp&&saved.arp->chords[7].intervals==chord.intervals,"saved patch missing chord");
  auto arpBytes=ar::state::encode(*saved.arp);ar::Patch restored;expect(ar::state::decode(arpBytes.data(),arpBytes.size(),ar::state::Version,restored)&&restored.chords[7].intervals==chord.intervals,"ARPS lost chord");
  expect(exchange.audioRestore(m,d,owner)&&!m.applyParameters&&m.arpEditChords==128&&!m.arpEditSlots&&!m.arpEditKeep,"LEARN reset or incorrect mask");
  ar::Engine engine;ar::SlotSelection selection;watch=true;ed::audioApply(engine,selection,*d->arp,{m.arpEditSlots,m.arpEditKeep,m.arpEditChords});exchange.audioPublish(s,m.generation,1u<<owner);watch=false;
  expect(engine.userChord(7).n==3&&engine.userChord(7).iv[2]==7,"DSP lost learned chord");
  expect(exchange.restore(s,doc)&&!exchange.restoreLearnedChord(r,m.generation),"learning applied to pending preset recall");
  expect(!allocations&&!frees,"LEARN allocated on audio thread");
}
int main(){try{
  learnChords();pendingLibraryLoad();
  for(int block:{17,33,64,127,511})queuedBrowserGrid(block);
  for(int block:{17,33,64,127,511})for(bool keep:{false,true})browserGrid(block,keep);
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
