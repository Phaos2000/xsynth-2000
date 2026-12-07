// GPL-2.0-or-later. ARPS payload, EDT integration, and deterministic restored playback.
#include "Core.h"
#include "Morph.h"
#include "ArpState.h"
#include "ProtectState.h"
#include "PresetDocument.h"
#include <iostream>
#include <stdexcept>
using namespace xs;
namespace ar=xs::arp;

static int checks=0;
static void expect(bool ok,const char*m){++checks;if(!ok)throw std::runtime_error(m);}
static ar::Patch authored(){
  ar::Patch patch;patch.keepSettings=true;
  for(int k=0;k<4;++k){
    auto &p=patch.slots[k];p.length=uint8_t(4+k*3);
    p.play={true,ar::Order(k),uint8_t(k+1),ar::OctOrder(k),.125f*(k+1),.25f*(k+1),.5f+k*.0625f,ar::VelSource(k%3)};
    for(int lane=0;lane<ar::LaneCount;++lane){p.laneLen[lane]=uint8_t((k+lane)%ar::MaxSteps);p.laneDir[lane]=ar::Dir((k+lane)%4);}
    for(int step=0;step<ar::MaxSteps;++step){
      auto &s=p.steps[step];s.on=step%3!=1;s.tie=step%7==2;s.accent=step%5==3;s.slide=step%8==4;
      s.vel=uint8_t(1+step*3);s.gate=uint8_t(1+step*5);s.prob=uint8_t(100-step);
      s.cond=ar::Cond(step%10);s.a=1;s.b=uint8_t(1+step%8);s.ratch=uint8_t(1+step%8);
      s.ratchVel=int8_t(-100+step*6);s.ratchPitch=int8_t(step%25-12);s.ratchProb=uint8_t(100-step*2);
      s.nudge=int8_t(step-16);s.note=int8_t(k+step-12);s.modA=int8_t(100-step*6);s.modB=int8_t(step*6-100);
    }
  }
  for(int k=0;k<ar::UserChords;++k){auto&u=patch.chords[k];u.count=uint8_t(2+k%6);
    for(int i=0;i<u.count;++i)u.intervals[i]=int8_t(i*(k+2));}
  // LEARN can contain widely spaced MIDI keys; do not truncate their saved interval.
  patch.chords.back()={2,{0,127}};
  return patch;
}
static std::vector<ar::Out> play(ar::Engine &e){
  std::vector<ar::Out> events;
  ar::Clock clock;clock.sampleRate=48000;clock.playing=true;clock.ppqValid=true;clock.bpm=120;
  e.settings.state=ar::State::On;e.settings.restart=ar::Restart::Song;e.settings.stepBeats=.25;e.settings.chord=ar::chords::Count+2;
  std::array<ar::Out,ar::MinOutCapacity>out{};
  ar::Input input{0,48,true,.8f,1};
  for(int start=0;start<48000;start+=64){
    clock.ppq=double(start)*120/(60*48000);
    int n=e.process(clock,64,start==0?&input:nullptr,start==0?1:0,out.data(),out.size());
    for(int i=0;i<n;++i){auto x=out[i];x.offset+=start;events.push_back(x);}
  }
  return events;
}

int main(){try{
  const auto patch=authored();
  const auto packed=ar::state::encode(patch);
  ar::Patch back;
  expect(packed.size()==ar::state::PayloadBytes,"wrong payload size");
  expect(ar::state::decode(packed.data(),packed.size(),ar::state::Version,back),"valid ARPS refused");
  expect(ar::state::encode(back)==packed,"ARPS did not roundtrip byte-exactly");
  for(size_t n=0;n<packed.size();++n)
    expect(!ar::state::decode(packed.data(),n,ar::state::Version,back),"truncated ARPS accepted");
  expect(ar::state::encode(back)==packed,"failed decode altered destination");
  expect(!ar::state::decode(packed.data(),packed.size(),2,back),"unknown ARPS version accepted");
  for(size_t offset:{size_t(0),size_t(1),size_t(2),size_t(2+ar::LaneCount),
      size_t(2+2*ar::LaneCount),size_t(2+2*ar::LaneCount+1),
      size_t(1+ar::state::PatternBytes-ar::MaxSteps*ar::state::StepBytes),
      size_t(1+4*ar::state::PatternBytes)}){
    auto bad=packed;bad[offset]=255;
    expect(!ar::state::decode(bad.data(),bad.size(),1,back),"invalid fields accepted");
  }
  auto invalid=patch;invalid.slots[0].play.gate=std::numeric_limits<float>::quiet_NaN();
  bool threw=false;try{ar::state::encode(invalid);}catch(const std::runtime_error&){threw=true;}
  expect(threw,"encoder accepted nonfinite data");
  for(int slot=0;slot<4;++slot){
    ar::Engine a,b;
    a.settings.stepBeats=b.settings.stepBeats=.25;
    a.restorePatch(patch,slot);b.restorePatch(back,slot);
    expect(a.slot()==slot&&b.slot()==slot&&b.queued()==-1,"active slot restore");
    expect(a.settings.stepBeats==.25&&b.settings.stepBeats==.25,"restore overwrote PARM settings");
    expect(ar::state::encode(b.patch())==packed,"engine restore lost patch fields");
    expect(b.userChord(7).iv[1]==127,"wide LEARN chord interval truncated");
    auto x=play(a),y=play(b);
    expect(x.size()==y.size()&&!x.empty(),"restored playback event count");
    bool hasNote=false;
    for(size_t i=0;i<x.size();++i){
      const auto &l=x[i],&r=y[i];
      hasNote|=l.kind==ar::Out::NoteOn;
      expect(l.offset==r.offset&&l.kind==r.kind&&l.pitch==r.pitch&&l.value==r.value&&l.noteId==r.noteId&&l.flags==r.flags,"restored playback differs");
    }
    expect(hasNote,"fixture produced no notes");
    b.pattern.steps[0].vel=17;
    expect(b.patch().slots[slot].steps[0].vel==17,"unswitched edit missing in snapshot");
    b.restorePatch({},0);
    expect(b.slot()==0&&b.userChord(7).n==0&&b.pattern.steps[0].vel==100,"default restore did not clear prior custom data");
  }
  // ARPS and MRPH share the existing EDT without changing the top-level format.
  table::Document doc;doc.arp=std::make_shared<const ar::Patch>(patch);
  auto morphData=std::make_shared<morph::Set>();morphData->overlays[0].put(21,.75);doc.morph=morphData;
  auto s=defaults();s[ArpSlot]=2./3;s[ArpState]=.5;
  auto bytes=protect::encodeHost(s,doc,true);
  State restored;table::Document assets;bool enabled=false;
  expect(decodeDocument(bytes.data(),bytes.size(),restored,assets)&&restored==s&&assets.arp&&assets.morph&&protect::readHost(bytes,enabled)&&enabled,"ARPS+MRPH document restore");
  expect(ar::state::encode(*assets.arp)==packed&&morph::encode(*assets.morph)==morph::encode(*doc.morph),"ARPS+MRPH payloads changed");
  auto reencoded=protect::encodeHost(restored,assets,enabled);
  expect(reencoded==bytes,"document reencode changed bytes");
  auto items=documentState::collectEdit(doc);
  expect(items.size()==2&&items.back().essential&&!std::memcmp(items.back().type,"ARPS",4),"ARPS is not essential");
  threw=false;try{documentState::encodeEdit(items,packed.size(),nullptr);}catch(const std::runtime_error&){threw=true;}
  expect(threw,"save silently discarded essential ARPS under budget");
  auto future=bytes;const uint8_t tag[]={'A','R','P','S'};
  auto it=std::search(future.begin(),future.end(),tag,tag+4);expect(it!=future.end(),"ARPS missing from EDT");it[4]=2;
  expect(decodeDocument(future.data(),future.size(),restored,assets)&&restored==s&&!assets.arp&&assets.morph,"unknown ARPS broke MRPH/PARM");
  // The preset manager adds META without displacing either essential
  // sound chunk. Verify canonical bytes and isolation of unknown versions.
  presets::Meta meta; meta.name="Synthetic ARP state"; meta.category=presets::Category::Lead;
  meta.id="00000000-0000-4000-8000-000000000007";
  expect(doc.arpNames[2].set("Rise and Return"),"valid slot name");
  auto preset=presets::encodePreset(s,doc,meta);
  presets::Meta decoded;
  expect(decodeDocument(preset.data(),preset.size(),restored,assets)&&restored==s&&
         assets.arp&&assets.morph&&assets.arpNames[2].text()=="Rise and Return"&&presets::getMeta(assets,decoded)&&decoded.name==meta.name,
         "ARPS + ARPN + MRPH + META preset roundtrip");
  expect(ar::state::encode(*assets.arp)==packed&&morph::encode(*assets.morph)==morph::encode(*doc.morph),
         "META changed essential audio payload");
  expect(encodeDocument(restored,assets)==preset,"combined preset changed on reencode");
  auto unknownMeta=preset;const uint8_t metaTag[]={'M','E','T','A'};
  auto metaAt=std::search(unknownMeta.begin(),unknownMeta.end(),metaTag,metaTag+4);
  expect(metaAt!=unknownMeta.end(),"META missing");metaAt[4]=2;
  expect(decodeDocument(unknownMeta.data(),unknownMeta.size(),restored,assets)&&restored==s&&
         assets.arp&&assets.morph&&!assets.meta,"unknown META broke sound-affecting chunks");
  auto unknownArp=preset;auto arpAt=std::search(unknownArp.begin(),unknownArp.end(),tag,tag+4);
  expect(arpAt!=unknownArp.end(),"combined ARPS missing");arpAt[4]=2;
  expect(decodeDocument(unknownArp.data(),unknownArp.size(),restored,assets)&&restored==s&&
         !assets.arp&&assets.morph&&presets::getMeta(assets,decoded),"unknown ARPS broke META/MRPH");
  auto unknownName=preset;const uint8_t nameTag[]={'A','R','P','N'};
  auto nameAt=std::search(unknownName.begin(),unknownName.end(),nameTag,nameTag+4);
  expect(nameAt!=unknownName.end(),"combined ARPN missing");nameAt[4]=2;
  expect(decodeDocument(unknownName.data(),unknownName.size(),restored,assets)&&
         assets.arp&&assets.morph&&assets.arpNames[2].empty()&&presets::getMeta(assets,decoded),
         "unknown ARPN broke essential chunks or META");
  auto plain=encode(s);expect(decodeDocument(plain.data(),plain.size(),restored,assets)&&restored==s&&!assets.arp,"legacy/plain document didn't clear ARPS");
  std::cout<<"PASS ARPS "<<checks<<" checks; "<<packed.size()<<" bytes; slots A-D/LEARN roundtrip and restored event equality\n";
  return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
