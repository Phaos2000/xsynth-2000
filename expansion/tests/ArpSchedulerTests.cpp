// GPL-2.0-or-later. Host chunk-boundary decisions and exact note times.
#include "Core.h"
#include "ArpScheduler.h"
#include "Arp.h"
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>
using namespace xs;
namespace ar=xs::arp;
struct Lane {int id,offset;bool available,continuous;};
struct Event {int position,pitch;ar::Out::Kind kind; bool operator==(const Event&b)const{return position==b.position&&pitch==b.pitch&&kind==b.kind;}};
int checks=0;
static void check(bool c,const char*m){++checks;if(!c)throw std::runtime_error(m);}
template<class T> struct OptionalClockField {
  T value;
  bool readable=false;
  operator T() const {
    if(!readable)throw std::runtime_error("read of an unavailable process-context field");
    return value;
  }
};
struct TestProcessContext {
  enum {kPlaying=1,kTempoValid=2,kProjectTimeMusicValid=4,kBarPositionValid=8,kTimeSigValid=16};
  unsigned state=0;
  OptionalClockField<double> tempo{137.},projectTimeMusic{-1.25},barPositionMusic{-3.};
  OptionalClockField<int> timeSigNumerator{7},timeSigDenominator{8};
};
static void optionalProcessClock(){
  TestProcessContext c;
  for(unsigned flags=0;flags<32;++flags){
    c.state=flags;
    c.tempo.readable=(flags&c.kTempoValid)!=0;
    c.projectTimeMusic.readable=(flags&c.kProjectTimeMusicValid)!=0;
    c.barPositionMusic.readable=(flags&c.kBarPositionValid)!=0;
    c.timeSigNumerator.readable=c.timeSigDenominator.readable=(flags&c.kTimeSigValid)!=0;
    const auto clock=ar::processClock(&c,96000.);
    check(clock.valid&&clock.sampleRate==96000.&&clock.playing==bool(flags&c.kPlaying),"transport flags");
    check(clock.bpm==(c.tempo.readable?137.:0.),"optional BPM");
    check(clock.ppqValid==c.projectTimeMusic.readable&&clock.ppq==(clock.ppqValid?-1.25:0.),"optional PPQ");
    check(clock.barValid==c.barPositionMusic.readable&&clock.barPpq==(clock.barValid?-3.:0.),"optional bar");
    check(clock.sigValid==c.timeSigNumerator.readable&&clock.sigNum==(clock.sigValid?7:4)&&clock.sigDen==(clock.sigValid?8:4),"optional meter");
  }
  c.tempo.value=std::numeric_limits<double>::quiet_NaN();
  c.projectTimeMusic.value=std::numeric_limits<double>::infinity();
  c.barPositionMusic.value=-c.projectTimeMusic.value;
  c.timeSigDenominator.value=0;
  const auto malformed=ar::processClock(&c,48000.);
  check(malformed.bpm==0&&!malformed.ppqValid&&!malformed.barValid&&!malformed.sigValid,"malformed timing fallback");
  const auto absent=ar::processClock<TestProcessContext>(nullptr,0.);
  check(!absent.valid&&!absent.playing&&!absent.sigValid&&absent.sampleRate==44100.,"missing process context");
}
static std::vector<Event> replay(int hostBlock,int enableAt){
  ar::Engine arp;
  for(auto &step:arp.pattern.steps)step.on=false; // An enabled ARP should never leak a direct note.
  const int disableAt=101,panicAt=137,secondAt=138;
  std::vector<Event> notes;
  std::array<ar::Out,ar::MinOutCapacity> out{};
  for(int block=0;block<256;block+=hostBlock){
    const int end=std::min(block+hostBlock,256);
    Lane lanes[]={{ArpState,enableAt-block,enableAt>=block&&enableAt<end,false},
                   {ArpState,disableAt-block,disableAt>=block&&disableAt<end,false},
                   {AllNotesOff,panicAt-block,panicAt>=block&&panicAt<end,false}};
    for(int i=0;i<end-block;){
      // The plug-in applies all due automation before requesting the next chunk.
      const int now=block+i;
      if(now==enableAt){arp.settings.state=ar::State::On;lanes[0].available=false;}
      if(now==disableAt){arp.settings.state=ar::State::Off;lanes[1].available=false;}
      if(now==panicAt){arp.panic();lanes[2].available=false;}
      const int n=ar::chunkSamples(lanes,3,i,end-now);
      ar::Input input[2]{};int count=0;
      for(int time:{enableAt,secondAt})if(time>=now&&time<now+n)input[count++]={time-now,60,true,1.f,-1};
      ar::Clock clock;clock.playing=true;clock.ppqValid=true;clock.sampleRate=48000;clock.bpm=120;clock.ppq=double(now)/24000.;
      const int k=arp.process(clock,n,input,count,out.data(),out.size());
      for(int o=0;o<k;++o){const auto&e=out[o];if(e.kind==ar::Out::NoteOn||e.kind==ar::Out::NoteOff)notes.push_back({now+e.offset,e.pitch,e.kind});}
      i+=n;
    }
  }
  return notes;
}
// Inspect real voice gates: a generated note-off must not be caught by a pedal
// owned by the direct engine, and newly direct MIDI must inherit the held pedal.
namespace xs {struct StealProbe {
  static int gates(const Engine&e,int pitch){int count=0;for(const auto&v:e.pool)count+=v.active&&v.gate&&v.note==pitch;return count;}
  static int idGates(const Engine&e,int pitch,int id){int count=0;for(const auto&v:e.pool)count+=v.active&&v.gate&&v.note==pitch&&v.noteId==id;return count;}
  static int key(const Engine&e){return e.key;}
};}
struct PedalHost {
  std::unique_ptr<xs::Engine> synth=std::make_unique<xs::Engine>();
  ar::Engine arp;ar::SustainRouter router;int sample=0;
  explicit PedalHost(bool poly=true){
    synth->set(VoiceMode,poly?1.:0.);if(poly)synth->set(Voices,1);synth->set(Unison,0);synth->reset(48000);synth->next();
    for(auto&step:arp.pattern.steps)step.note=12;
    arp.settings.collectMs=0;
  }
  int gates(int p){return StealProbe::gates(*synth,p);}
  void run(ar::State mode,bool pedal,const ar::Input*input=nullptr,bool old=false){
    arp.settings.state=mode;
    std::array<ar::Input,2>in{};int n=0;
    const bool changed=router.physical!=pedal;router.physical=pedal;
    if(old){ // original routing: a host pedal point updates only one consumer
      if(changed&&mode==ar::State::Off)synth->set(Sustain,pedal?1.:0.);
      else if(changed&&router.arpDown!=pedal){in[n++]={0,0,pedal,0.f,-1,ar::Input::Sustain};router.arpDown=pedal;}
    } else {
      const auto route=router.prepare(mode!=ar::State::Off,arp.enteringDirect());
      if(route.arpChanged)in[n++]={0,0,route.arpValue,0.f,-1,ar::Input::Sustain};
      if((synth->state[Sustain]>=.5)!=(route.directValue&&!route.deferDirect))synth->set(Sustain,route.directValue&&!route.deferDirect?1.:0.);
    }
    if(input)in[n++]=*input;
    std::array<ar::Out,ar::MinOutCapacity>out{};
    ar::Clock clock;clock.playing=true;clock.ppqValid=true;clock.sampleRate=48000;clock.bpm=120;clock.ppq=double(sample)/24000.;
    const int count=arp.process(clock,1,in.data(),n,out.data(),out.size());
    for(int k=0;k<count;++k){
      const auto&e=out[k];
      if(e.kind==ar::Out::ToDirect&&!old)synth->set(Sustain,router.physical?1.:0.);
      if(e.kind==ar::Out::NoteOn||e.kind==ar::Out::NoteOff)synth->note(e.pitch,e.kind==ar::Out::NoteOn,e.value,e.noteId,(e.flags&ar::Out::KeepPitch)!=0);
    }
    synth->next();++sample;
  }
};
static void pedalTransition(){
  ar::Input down48{0,48,true,1.f},up48{0,48,false,0.f},down60{0,60,true,1.f},up60{0,60,false,0.f};
  {
    PedalHost h;
    h.run(ar::State::Off,true,&down48);h.run(ar::State::Off,true,&up48);
    check(h.gates(48)==1,"direct pedal did not hold released note");
    h.run(ar::State::On,true,&down60);
    check(h.synth->state[Sustain]==0&&h.gates(48)==0&&h.gates(72)==1,"held direct pedal was not transferred to ARP");
    h.run(ar::State::On,true,&up60);
    check(h.arp.heldCount()==1,"held pedal failed to hold ARP key");
    h.run(ar::State::On,false);
    check(h.arp.heldCount()==0,"pedal release failed to release ARP key");
    // The previously generated note reaches its grid gate, not infinite sustain.
    for(int i=0;i<3100;++i)h.run(ar::State::On,false);
    check(h.gates(72)==0,"generated note still sustained after its grid gate");
  }
  {
    PedalHost h;
    h.run(ar::State::On,true,&down60);
    check(h.gates(72)==1,"generated note never started");
    h.run(ar::State::Off,true,&up60); // mode switch and physical note-off on same sample
    check(h.gates(72)==0&&h.gates(60)==1&&h.synth->state[Sustain]==1,"direct handoff caught generated off or lost same-sample direct release");
    h.run(ar::State::Off,false);
    check(h.gates(60)==0,"direct pedal release left stuck gate");
  }
  // Reproduce the old routing bug with the same two actual engine transitions.
  {
    PedalHost h;
    h.run(ar::State::Off,true,&down48,true);h.run(ar::State::Off,true,&up48,true);
    h.run(ar::State::On,true,&down60,true);
    check(h.synth->state[Sustain]==1&&h.gates(48)==1,"the old route must reproduce the stranded direct gate");
    h.run(ar::State::On,false,&up60,true);
    check(h.synth->state[Sustain]==1&&h.gates(48)==1,"old ARP pedal release must reproduce the stranded direct gate");
  }
  {
    PedalHost h;
    h.run(ar::State::On,true,&down60,true);
    h.run(ar::State::Off,true,&up60,true);
    check(h.synth->state[Sustain]==0&&h.gates(60)==0,"old reverse route must reproduce lost held pedal");
  }
}
static ar::Input key(bool down,int id,int channel=0){return {0,60,down,down?1.f:0.f,id,ar::Input::Note,uint8_t(channel)};}
static void noteIdentity(){
  // Original failure: re-created voice had -1, but the real host release is 1234.
  {
    PedalHost h;h.synth->note(60,true,1.f,-1);h.synth->note(60,false,0.f,1234);
    check(h.gates(60)==1,"old missing host-ID fixture no longer reproduces stuck gate");
  }
  for(bool pedal:{false,true}){
    PedalHost h;auto down=key(true,1234,3),up=key(false,1234,3);
    h.run(ar::State::On,pedal,&down);h.run(ar::State::Off,pedal);
    check(StealProbe::idGates(*h.synth,60,1234)==1,"mode-off failed to replay original positive host ID");
    h.run(ar::State::Off,pedal,&up);
    check(h.gates(60)==(pedal?1:0),"positive note-ID release failed after mode switch");
    h.run(ar::State::Off,false);check(h.gates(60)==0,"positive note-ID pedal release left stuck gate");
  }
  for(bool pedal:{false,true}){
    PedalHost h;auto a=key(true,11,2),b=key(true,12,2),au=key(false,11,2),bu=key(false,12,2);
    h.run(ar::State::On,pedal,&a);h.run(ar::State::On,pedal,&b);
    check(h.arp.heldCount()==1,"overlapping same-pitch identities duplicated the ARP pitch pool");
    h.run(ar::State::Off,pedal);
    check(StealProbe::idGates(*h.synth,60,11)==1&&StealProbe::idGates(*h.synth,60,12)==1,"both overlapping IDs not replayed");
    h.run(ar::State::Off,pedal,&au);
    check(h.gates(60)==(pedal?2:1)&&StealProbe::idGates(*h.synth,60,12)==1,"first overlapping ID killed second");
    h.run(ar::State::Off,pedal,&bu);h.run(ar::State::Off,false);
    check(h.gates(60)==0,"both overlapping IDs not released");
  }
  for(int id:{77,-1}){
    PedalHost h;auto a=key(true,id,1),b=key(true,id,9),au=key(false,id,1),bu=key(false,id,9);
    h.run(ar::State::On,false,&a);h.run(ar::State::On,false,&b);h.run(ar::State::Off,false);
    check(h.gates(60)==2,"channel-distinct identities not replayed");
    h.run(ar::State::Off,false,&au);check(h.gates(60)==1,"release crossed MIDI channels");
    h.run(ar::State::Off,false,&bu);check(h.gates(60)==0,"channel-distinct identities not released");
  }
  for(bool pedal:{false,true}){ // Two anonymous note-ons pair with two note-offs in FIFO order.
    PedalHost h;auto down=key(true,-1,5),up=key(false,-1,5);
    h.run(ar::State::On,pedal,&down);h.run(ar::State::On,pedal,&down);h.run(ar::State::Off,pedal);
    check(h.gates(60)==2,"anonymous overlapping note-ons lost a voice");
    h.run(ar::State::Off,pedal,&up);check(h.gates(60)==(pedal?2:1),"anonymous release did not pair FIFO");
    h.run(ar::State::Off,pedal,&up);h.run(ar::State::Off,false);check(h.gates(60)==0,"anonymous pair did not fully release");
  }
  for(auto mode:{ar::State::Off,ar::State::On}){ // Duplicate explicit IDs are retriggers, not extra physical keys.
    PedalHost h;auto down=key(true,90,5),up=key(false,90,5);
    h.run(mode,false,&down);h.run(mode,false,&down);h.run(ar::State::Off,false);
    check(h.gates(60)==1,"duplicate positive ID created a double gate");
    h.run(ar::State::Off,false,&up);check(h.gates(60)==0,"duplicate positive-ID retrigger left gate");
  }
  { // Original legacy/mono engine is pitch-based; releasing one ID must keep the other pitch playing.
    PedalHost h(false);auto a=key(true,7),b=key(true,8),au=key(false,7),bu=key(false,8);
    check(h.synth->usingLegacy(),"legacy fixture did not use legacy engine");
    h.run(ar::State::On,false,&a);h.run(ar::State::On,false,&b);h.run(ar::State::Off,false);
    check(StealProbe::key(*h.synth)==60,"legacy missed held identity replay");
    h.run(ar::State::Off,false,&au);check(StealProbe::key(*h.synth)==60,"legacy dropped overlapping pitch");
    h.run(ar::State::Off,false,&bu);check(StealProbe::key(*h.synth)==0,"legacy pitch remained held");
  }
}
// Compare the host's block-level PPQ against subdivided ARP processing, including
// absent/invalid tempo and irregular meters. The incoming key is late enough
// that the first note must wait for the exact .375-beat grid of the next bar.
static std::vector<int> barGrid(int hostBlock,int num,int den,double tempo,bool missingContext,bool old=false){
  ar::Engine arp;arp.settings.state=ar::State::On;arp.settings.restart=ar::Restart::Bar;arp.settings.stepBeats=.375;
  arp.settings.collectMs=0;
  const double barLen=4.*num/den,origin=.125,base=origin+3*barLen-.05,pps=1./24000.;
  std::vector<int> notes;
  for(int block=0;block<24000;block+=hostBlock){
    const int end=std::min(block+hostBlock,24000);
    ar::Clock clock;clock.playing=true;clock.ppqValid=true;clock.sampleRate=48000;clock.bpm=tempo;clock.ppq=base+block*pps;
    clock.sigNum=num;clock.sigDen=den;clock.barValid=true;clock.barPpq=origin+std::floor((clock.ppq-origin)/barLen)*barLen;
    if(missingContext&&block<=12000&&12000<end){clock.valid=false;clock.sigValid=false;clock.ppqValid=false;clock.barValid=false;}
    for(int i=0;i<end-block;){
      const int n=std::min(64,end-block-i),now=i+block;
      ar::Input note{3600-now,60,true,1.f,99};
      const bool in=now<=3600&&3600<now+n;
      ar::Clock c=old?clock:ar::offsetClock(clock,i,arp.settings.freeBpm);
      if(old&&c.ppqValid&&c.bpm>0)c.ppq+=i*c.bpm/(60*c.sampleRate);
      std::array<ar::Out,ar::MinOutCapacity>out{};
      const int count=arp.process(c,n,in?&note:nullptr,in?1:0,out.data(),out.size());
      for(int j=0;j<count;++j)if(out[j].kind==ar::Out::NoteOn)notes.push_back(now+out[j].offset);
      i+=n;
    }
  }
  return notes;
}
static void gridContext(){
  for(auto meter:{std::array<int,2>{3,4},std::array<int,2>{7,8}}){
    const std::vector<int> expected={10200,19200};
    for(double tempo:{120.,0.,-1.,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()})
      for(int block:{7,64,127,512,4096})
        for(bool missing:{false,true})check(barGrid(block,meter[0],meter[1],tempo,missing)==expected,"BAR restart grid depends on invalid tempo, meter or host block size");
    check(barGrid(4096,meter[0],meter[1],0.,false,true)!=expected,"old zero-tempo reanchor must reproduce grid error");
  }
}
static void inputOverflow(){
  ar::HostInputs input{};int count=0;
  for(int i=0;i<ar::MaxHostInputs;++i)ar::appendHostInput(input,count,{17,80,false,0.f,i});
  ar::appendHostInput(input,count,{37,48,false,0.f,731}); // first dropped event: a necessary release
  ar::appendHostInput(input,count,{42,60,true,1.f,999}); // discarded after panic
  check(count==ar::MaxHostInputs+1&&input.back().kind==ar::Input::Panic&&input.back().offset==37,"host burst did not reserve exactly one panic at first dropped input");
  for(auto mode:{ar::State::Off,ar::State::On}){
    PedalHost h;ar::Input down{0,48,true,1.f,731};h.run(mode,true,&down);
    const int pitch=mode==ar::State::Off?48:60;
    check(h.gates(pitch)==1,"overflow fixture missing held voice");
    ar::Clock c{120,true,1./24000,true,48000};
    std::array<ar::Out,ar::MinOutCapacity>out{};
    int n=h.arp.process(c,64,input.data(),count,out.data(),out.size());
    int marker=-1;
    for(int i=0;i<n;++i){
      const auto&e=out[i];
      if(e.kind==ar::Out::Panic){marker=e.offset;h.synth->allOff();h.router.reset();}
      else if(e.kind==ar::Out::NoteOn||e.kind==ar::Out::NoteOff)h.synth->note(e.pitch,e.kind==ar::Out::NoteOn,e.value,e.noteId,(e.flags&ar::Out::KeepPitch)!=0);
    }
    check(marker==37&&h.gates(pitch)==0&&h.arp.heldCount()==0&&h.synth->state[Sustain]==0,"host overflow left stuck voice or pedal");
    h.run(ar::State::Off,false,&down);check(h.gates(48)==1,"engine failed to resume on next valid note");
  }
  { // Even a pathological full output list must retain its panic marker.
    ar::Engine arp;ar::HostInputs in{};int count=0;
    for(int i=0;i<ar::MaxHostInputs;++i)ar::appendHostInput(in,count,{0,60,true,1.f,88});
    ar::appendHostInput(in,count,{37,60,false,0.f,88});
    std::array<ar::Out,1024>out{};int n=arp.process({120,true,0,true,48000},64,in.data(),count,out.data(),out.size());
    check(n<=int(out.size())&&n>0&&out[n-1].kind==ar::Out::Panic&&out[n-1].offset==37,"saturated output list dropped emergency marker");
  }
}
static void malformedNotes(){
  const float invalid[]={std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),-.1f,1.1f};
  for(auto mode:{ar::State::Off,ar::State::On,ar::State::Latch}){
    ar::Engine arp;arp.settings.state=mode;arp.settings.velocity=ar::VelSource::Played;arp.settings.collectMs=0;
    ar::HostInputs in{};std::array<ar::Out,ar::MinOutCapacity> out{};ar::Clock c{120,true,0,true,48000};int count=0;
    auto run=[&]{int n=arp.process(c,1,in.data(),count,out.data(),out.size());c.ppq+=1./24000;count=0;
      for(int i=0;i<n;++i)check(std::isfinite(out[i].value),"malformed velocity emitted nonfinite ARP output");return n;};
    ar::appendHostNoteOn(in,count,0,60,0,.7f,7);check(count==1,"valid host note rejected");run();
    check(arp.heldCount()==1,"malformed-input fixture did not hold note");
    for(float bad:invalid)ar::appendHostNoteOn(in,count,0,60,0,bad,7);
    for(int ch:{-1,16,256}){ar::appendHostNoteOn(in,count,0,60,ch,1.f,7);ar::appendHostNoteOff(in,count,0,60,ch,7);}
    for(int pitch:{-1,128,316}){ar::appendHostNoteOn(in,count,0,pitch,0,1.f,7);ar::appendHostNoteOff(in,count,0,pitch,0,7);}
    // Invalid bursts must neither consume capacity nor trigger safety panic.
    for(int i=0;i<=ar::MaxHostInputs;++i)ar::appendHostNoteOn(in,count,0,60,0,invalid[0],7);
    check(count==0,"malformed host notes used capacity or became releases");run();
    // Direct Engine::process users may not go through the host gatherer.
    for(float bad:invalid)in[count++]={0,60,true,bad,7};
    in[count++]={0,60,false,0.f,7,ar::Input::Note,255};in[count++]={0,188,true,1.f,7};run();
    check(arp.heldCount()==1,"malformed direct input changed held state");
    ar::appendHostNoteOn(in,count,0,60,0,0.f,7);check(count==1&&!in[0].down,"valid zero did not become release");int n=run();
    if(mode==ar::State::Off){bool released=false;for(int i=0;i<n;++i)released|=out[i].kind==ar::Out::NoteOff&&out[i].pitch==60;check(released,"zero-velocity note-on did not release exact ID");}
    if(mode!=ar::State::Latch)check(arp.heldCount()==0,"valid zero-velocity release left key held");
  }
  for(int32_t id:{-1,0,std::numeric_limits<int32_t>::max()}){ar::HostInputs in{};int count=0;
    ar::appendHostNoteOn(in,count,0,127,15,1.f,id);ar::appendHostNoteOff(in,count,0,127,15,id);
    check(count==2&&in[0].noteId==id&&in[1].noteId==id,"valid host note identity or boundary pitch/channel rejected");}
}
// Compare every render-span clamp against an independent per-sample stop
// oracle. In particular a slot writeback marker can occur without any Out.
static void renderSpanBoundaries(){
  struct RenderLane {int offset,previousOffset;bool available,continuous;int id=31;};
  RenderLane pedal{37,-1,true,true,MidiExpression};
  check(ar::renderSpan(&pedal,1,0,64,64,-1,-1,16)==16&&ar::renderSpan(&pedal,1,32,32,64,-1,-1,16)==5,
        "CC11 should keep worker spans until a MORPH tick or the exact host point");
  for(int sample:{0,1,15,16,63,64,65})
    for(int remaining:{1,7,17,63,64,65,127})
      for(int chunk:{1,7,17,63,64})
        for(int output:{-1,1,7,15,16,63,64})
          for(int slot:{-1,1,7,15,16,63,64})
            for(int tick:{1,7,16,64})
              for(RenderLane lane: {RenderLane{sample+5,sample-1,false,true},
                                     RenderLane{sample+5,sample-1,true,true},
                                     RenderLane{sample+5,sample-1,true,false},
                                     RenderLane{sample+23,sample-1,true,false}}){
                int expected=1;
                while(expected<64&&expected<remaining&&expected<chunk&&expected<tick
                      &&(output<0||expected<output)&&(slot<0||expected<slot)
                      &&(!lane.available||(!lane.continuous&&sample+expected<lane.offset)))++expected;
                check(ar::renderSpan(&lane,1,sample,remaining,sample+chunk,
                    output<0?-1:sample+output,slot<0?-1:sample+slot,tick)==expected,
                    "render span crossed a sample-accurate boundary");
              }
}
int main(){try{
  optionalProcessClock();
  check(ar::chunkSamples<Lane>(nullptr,0,0,512)==64,"normal chunk changed");
  check(ar::chunkSamples<Lane>(nullptr,0,0,17)==17,"short block changed");
  Lane lanes[]={{31,7,true,true},{ArpState,17,true,false},{Sustain,63,true,false}};
  check(ar::chunkSamples(lanes,3,0,512)==17,"ignored state boundary");
  lanes[1].available=false;
  check(ar::chunkSamples(lanes,3,17,512)==46,"ignored pedal boundary");
  lanes[2].available=false;
  check(ar::chunkSamples(lanes,3,63,512)==64,"unrelated automation reduced chunk");
  lanes[2]={ArpGate,100,true,true};
  check(ar::chunkSamples(lanes,3,63,512)==1,"continuous ARP ramp not sampled");
  lanes[2]={MorphSnapshots,70,true,false};
  check(ar::chunkSamples(lanes,3,63,512)==7,"MORPH activation boundary ignored");
  for(int offset:{0,17,63}){
    const auto ref=replay(1,offset);
    const std::vector<Event> expected={{101,60,ar::Out::NoteOn},{137,60,ar::Out::NoteOff},{138,60,ar::Out::NoteOn}};
    check(ref==expected,"note leaked through muted ARP or was delayed at a boundary");
    for(int block:{7,17,64,127,256})check(replay(block,offset)==ref,"automation timing depended on host block size");
  }
  pedalTransition();noteIdentity();gridContext();inputOverflow();renderSpanBoundaries();malformedNotes();
  std::cout<<"PASS ARP scheduler "<<checks<<" checks; exact on/off/panic at samples 101/137/138, block sizes 1,7,17,64,127,256\n";
  return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
