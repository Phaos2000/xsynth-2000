// GPL-2.0-or-later. Global ARP modulation: no voice, no host-state writeback.
#include "ArpMatrixModulation.h"
#include "ArpScheduler.h"
#include "ArpSlotHost.h"
#include <cstdio>
#include <cstdlib>
#include <new>
#include <stdexcept>
#include <vector>
using namespace xs;
namespace ar=xs::arp;
namespace am=xs::arp::matrix;
static int checks=0,allocations=0;
static bool watching=false;
void*operator new(size_t n){if(watching)++allocations;if(void*p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void*p)noexcept{std::free(p);}
void operator delete(void*p,size_t)noexcept{std::free(p);}
static void check(bool b,const char*why){++checks;if(!b)throw std::runtime_error(why);}
using Params=std::array<double,Count>;
static Params init(){
  Params s{};for(int i=0;i<MatrixSlots;++i)s[matrixId(i,2)]=.5;
  s[ArpState]=.5;s[ArpGate]=.25;s[ArpChance]=1.;s[ArpAccent]=.25;s[30]=.5;return s;
}
static void route(Params&s,int slot,int src,double amount){
  writeSource([&](int id,double value){s[id]=value;},slot,src);
  s[matrixId(slot,2)]=(amount+1)*.5;
}
struct Lane{bool available=false,continuous=false;int offset=0,id=31;};
static void chunkDependencies(){
  auto s=init();
  const int ids[]={31,Pressure,30};
  for(int slot=0;slot<MatrixSlots;++slot){
    const unsigned mask=1u<<slot;
    auto limit=[&](int id,bool ramp){
      Lane lane{true,ramp,22,id};
      return am::limitedChunk(ar::chunkSamples(&lane,1,5,64,true),s,mask,&lane,1,5);
    };
    for(int source=0;source<SourceCount;++source){
      route(s,slot,source,0);
      const bool usable=source!=0&&arpMatrixSourceAllowed(source);
      check(limit(matrixId(slot,2),true)==(usable?1:64),"zero depth failed to track its own amount");
      for(int id:ids)check(limit(id,true)==64,"zero depth followed a controller ramp");
      check(limit(matrixId(slot),false)==17&&limit(SourceExtensionFirst+slot,false)==17&&
            limit(ArpSourceFirst+slot,false)==17,"source change could not wake a tagged slot");
      const int other=(slot+1)%MatrixSlots;
      for(int id:{matrixId(slot,1),matrixId(other),matrixId(other,2),SourceExtensionFirst+other,ArpSourceFirst+other,int(Width),MidiExpression})
        check(limit(id,true)==64,"an unrelated lane split a dormant route");
      route(s,slot,source,-.25);
      const bool lfo=source==1||(source>=11&&source<=13);
      for(int c=0;c<3;++c){
        const bool selected=source==6+c;
        check(limit(ids[c],true)==(lfo||selected?1:64),"live route followed the wrong controller ramp");
        check(limit(ids[c],false)==(lfo?1:selected?17:64),"wrong controller point boundary");
      }
      check(limit(MorphCurve,false)==(lfo?1:17),"queued slot read a future MORPH curve");
    }
  }
  route(s,0,6,0);route(s,1,8,.25);route(s,2,7,.5);
  Lane lanes[]={{true,true,99,Width},{false,true,99,Pressure},{true,false,31,30},
                {true,false,13,matrixId(0,2)},{true,false,29,Pressure}};
  check(am::limitedChunk(64,s,7,lanes,5,5)==8,"missed the earliest change among different tagged rows");
  Lane curve{true,false,22,MorphCurve};
  check(ar::chunkSamples(&curve,1,5,64,true)==17,"untagged slot recall read a future MORPH curve");
  check(ar::chunkSamples(&curve,1,5,64)==64,"unrelated curve changed the untagged MIDI gathering boundary");
}
static void denseInputBoundaries(){
  auto state=init();route(state,0,0,1.);
  auto panics=[&](Lane lane,bool preserveInputBoundaries){
    std::vector<int> times;
    ar::HostInputs inputs{};
    for(int pos=0;pos<4;){
      lane.available=lane.offset>pos;
      int n=am::limitedChunk(4-pos,state,1,&lane,1,pos,preserveInputBoundaries);
      int count=0;
      for(int j=0;j<n;++j)for(int k=0;k<257;++k)
        ar::appendHostNoteOn(inputs,count,j,60,0,.5f,k);
      if(count>ar::MaxHostInputs){
        check(inputs[ar::MaxHostInputs].kind==ar::Input::Panic,"dense gather lost its safety marker");
        times.push_back(pos+inputs[ar::MaxHostInputs].offset);
      }
      pos+=n;
    }
    return times;
  };
  Lane ramp{true,true,4,Width},point{true,false,2,FilterType};
  check(panics(ramp,true).empty(),"unrelated ramp changed the dense MIDI recovery boundary");
  check(panics(point,true)==std::vector<int>{1,3},"unrelated point moved the MIDI overflow panics");
  check(panics(ramp,false)==std::vector<int>{1},"dense input fixture never crossed the gather limit");
}
static void model(){
  check(ArpGateDestination==73&&ArpChanceDestination==74&&ArpAccentDestination==75,"old identities shifted");
  check(DestinationCount==64&&LfoGlobalDestinationEnd==73,"voice mask or old global LFO space changed");
  for(int d=-1;d<=255;++d){
    bool valid=d==0||(d>=48&&d<=63)||(d>=73&&d<=89);
    check(validDocumentMatrixTarget(d)==valid,"document target validation domain");
    check(effectiveRouteDestination(8,d)==(valid&&d!=0?d:8),"invalid override escaped");
  }
  for(int d=64;d<73;++d){check(lfoGlobalDestination(d)&&lfoTargetIndex(d)>=1&&lfoTargetIndex(d)<=3&&routeTargetParam(d)>=0,"historical LFO route identity");}
  for(int d=73;d<RouteDestinationCount;++d)check(lfoTargetIndex(d)==0&&lfoTargetBase(d)==d&&routeTargetParam(d)==-1,"document target leaked into LFO helpers");
  auto s=init();am::Targets targets{};targets[0]=ArpGateDestination;
  auto mask=am::targetMask(targets);check(mask==1,"target mask");
  std::array<double,4> lf{-.75,-.5,.5,.75};
  auto read=[&](int l){return lf.at(size_t(l));};
  s[31]=.25;s[Pressure]=.75;s[30]=.875;
  const double expect[]={0.,-.75,0.,0.,0.,0.,.25,.75,.75,0.,1.,-.5,.5,.75,0.,0.};
  for(int src=0;src<SourceCount;++src){
    route(s,0,src,.5);
    auto values=am::evaluate(s,targets,mask,read);
    check(values.amount[0]==.5*expect[src],"source polarity/membership");
    check(values.amount[1]==0&&values.amount[2]==0,"cross-target leak");
  }
  // All twelve routes accumulate; route removal/zero amount is immediately neutral.
  targets.fill(ArpChanceDestination);mask=am::targetMask(targets);
  for(int i=0;i<MatrixSlots;++i)route(s,i,10,.125);
  auto values=am::evaluate(s,targets,mask,read);
  check(values.amount[1]==1.5&&values.effective(ArpChance,.5)==1.,"positive clamp/route sum");
  for(int i=0;i<MatrixSlots;++i)route(s,i,10,-.125);
  values=am::evaluate(s,targets,mask,read);
  check(values.amount[1]==-1.5&&values.effective(ArpChance,.5)==0.,"negative clamp/route sum");
  for(int i=0;i<MatrixSlots;++i)route(s,i,10,0);
  values=am::evaluate(s,targets,mask,read);
  check(values.effective(ArpGate,.123456789)==.123456789&&values.effective(ArpChance,.123456789)==.123456789,"neutral base changed");
  check(values.effective(ArpSwing,.231)==.231&&values.effective(ArpRate,.341)==.341,"grid controls altered");
  // Explicit chunk limits only apply to configured enabled ARP modulation.
  Lane future{true,false,3}, ramp{true,true,99};
  check(am::limitedChunk(64,s,0,&ramp,1,0)==64,"untagged path lost batching");
  check(am::limitedChunk(64,s,mask,&future,1,0)==64,"dormant routes followed unrelated wheel point");
  check(am::limitedChunk(64,s,mask,&ramp,1,0)==64,"dormant routes followed unrelated wheel ramp");
  route(s,0,6,.5);
  check(am::limitedChunk(64,s,mask,&future,1,0)==3,"live wheel write not isolated");
  check(am::limitedChunk(64,s,mask,&ramp,1,0)==1,"live wheel ramp read ahead");
  Lane expression{true,true,3,MidiExpression};
  check(am::limitedChunk(64,s,mask,&expression,1,0)==64,"CC11 split a direct ARP matrix route");
  check(am::limitedChunk(64,s,mask,&future,0,0)==64,"constant route lost batching");
  route(s,0,1,.5);
  check(am::limitedChunk(64,s,mask,&future,0,0)==1,"LFO read ahead");
  s[ArpState]=0;
  check(am::limitedChunk(64,s,mask,&ramp,1,0)==64,"OFF imposed unnecessary single-sample chunks");

  // Slot recall writes the unmodulated host value, and applies the overlay only
  // after the MORPH preview. Same-sample host override retains composed value.
  ar::SlotTransition transition;ar::Pattern::Play p;p.valid=true;p.gate=.5f;
  ar::Settings before,after;am::Values gate;gate.amount[0]=.2;
  auto effective=[&](int id,double base){return gate.effective(id,id==ArpGate?base+.05:base);};
  transition.prepare(11,1,&p,0,before,after,effective);
  double base=(double(p.gate)-.01)/1.99;
  check(transition.base[4]==base&&std::abs(after.gate-arpGate(base+.25))<1.e-14,"slot writeback baked modulation or skipped MORPH precedence");
  before.gate=1.777;transition.prepare(0,1,&p,ar::slotPlayBit(ArpGate),before,after,effective);
  check(after.gate==before.gate&&(transition.changed&ar::slotPlayBit(ArpGate))==0,"same-sample automation overwritten");

  // Invalid direct or voice feedback remains inert even when persisted.
  for(int src:{2,3,4,5,9,14,15}){
    targets={};targets[1]=ArpAccentDestination;route(s,1,src,1.);
    check(am::evaluate(s,targets,am::targetMask(targets),read).effective(ArpAccent,.25)==.25,"feedback/voice-dependent route executed");
  }
}
struct Event{
  int sample;ar::Out::Kind kind;int pitch;float value;int flags;int32_t noteId=-1;uint8_t channel=0;
  bool operator==(const Event&other)const{return sample==other.sample&&kind==other.kind&&pitch==other.pitch&&value==other.value&&flags==other.flags&&noteId==other.noteId&&channel==other.channel;}
};
static std::vector<Event> trace(int hostBlock,bool dynamic,bool tagged,bool neutral,ar::Restart restart){
  constexpr int total=30000,wheelAt=6000,upAt=24000;
  auto s=init();am::Targets targets{};
  if(tagged){targets[0]=ArpGateDestination;targets[1]=ArpChanceDestination;targets[2]=ArpAccentDestination;}
  route(s,0,dynamic?1:10,neutral?0.:.25);
  route(s,1,6,neutral?0.:-.75);
  route(s,2,dynamic?12:10,neutral?0.:.25);
  unsigned mask=am::targetMask(targets);
  ar::Engine engine;
  engine.settings.state=ar::State::On;engine.settings.restart=restart;
  engine.settings.stepBeats=.125;engine.settings.collectMs=0;
  for(auto&step:engine.pattern.steps){step.accent=true;step.vel=64;step.ratch=2;}
  std::vector<Event> trace;trace.reserve(2048);
  std::array<ar::Out,ar::MinOutCapacity>out{};
  ar::Clock base;base.playing=true;base.ppqValid=true;base.bpm=120.;base.sampleRate=48000.;
  int balance[128]{},ons=0;
  for(int h=0;h<total;h+=hostBlock){
    const int end=std::min(h+hostBlock,total);base.ppq=h/24000.;
    for(int i=h;i<end;){
      s[31]=i>=wheelAt?.75:0.;
      Lane lane{wheelAt>i&&wheelAt<end,false,wheelAt-h};
      int n=am::limitedChunk(std::min(64,end-i),s,mask,&lane,1,i-h);
      // The previous rendered sample's LFO value is deterministic and independent
      // of the host chunk (simple saws to avoid any platform libm issue).
      const auto lf=[&](int l){int k=std::max(0,i-1);return ((k*(l+1))%8192-4096)/4096.;};
      watching=true;
      auto values=am::evaluate(s,targets,mask,lf);
      engine.settings.gate=arpGate(values.effective(ArpGate,s[ArpGate]));
      engine.settings.chance=values.effective(ArpChance,s[ArpChance]);
      engine.settings.accent=values.effective(ArpAccent,s[ArpAccent]);
      std::array<ar::Input,2>in{};int count=0;
      if(i==0)in[count++]={0,60,true,1.f,1};
      if(upAt>=i&&upAt<i+n)in[count++]={upAt-i,60,false,0.f,1};
      int c=engine.process(ar::offsetClock(base,i-h,120),n,in.data(),count,out.data(),int(out.size()));
      watching=false;
      for(int j=0;j<c;++j){const auto&e=out[j];trace.push_back({i+e.offset,e.kind,e.pitch,e.value,e.flags,e.noteId,e.channel});
        if(e.kind==ar::Out::NoteOn){++balance[e.pitch];++ons;}
        else if(e.kind==ar::Out::NoteOff){--balance[e.pitch];check(balance[e.pitch]>=0,"unmatched note-off");}
      }
      i+=n;
    }
  }
  for(int b:balance)check(b==0,"modulation stranded note");
  check(ons>0&&allocations==0,"no audio events or RT allocation");
  return trace;
}
struct Gesture {int sample;double value;};
struct GridScene {
  ar::Pattern pattern;
  std::vector<Gesture> gestures{{12000,1.},{12001,0.}};
  ar::Restart restart=ar::Restart::Key;
  int source=6,baseDivision=7,frames=31000,secondKey=-1,slotRequest=-1,explicitRate=-1,explicitSwing=-1,seek=-1;
  int keyUp=-1,stopAt=-1,resumeAt=-1;
  int enableRoutesAt=-1;
  double sampleRate=48000.,tempo=120.,baseSwing=.5,depth=2./11.,swingDepth=1.;
  bool tagged=true,flush=false,freeClock=false,collectInFlush=false;
  double authoredRate=.125,seekBeats=3.15,startPpq=0.;
  GridScene(){pattern.length=8;}
};
static double controlAt(const GridScene&s,int sample){
  double value=0.;
  for(const auto&point:s.gestures)if(point.sample<=sample)value=point.value;
  return value;
}
struct GridSlotBridge {
  am::Values values;
  unsigned explicitWrites=0;
  static void resolve(void*context,int off,int slot,const ar::Pattern::Play*play,
                      const ar::Settings&before,ar::Settings&after){
    auto&b=*static_cast<GridSlotBridge*>(context);
    ar::SlotTransition recalled;
    recalled.prepare(off,slot,play,off==0?b.explicitWrites:0,before,after,[](int,double base){return base;});
    b.values.setGrid(after);
  }
};
static std::vector<Event> gridTrace(const GridScene&scene,int block){
  ar::Engine arp;
  arp.pattern=scene.pattern;
  arp.settings.state=ar::State::On;arp.settings.restart=scene.restart;
  arp.settings.stepBeats=ArpRateBeats[scene.baseDivision];arp.settings.swing=scene.baseSwing;
  arp.settings.collectMs=scene.secondKey<0?0.:15.;arp.settings.freeBpm=scene.tempo;
  GridSlotBridge bridge;
  arp.setSlotHook({&bridge,GridSlotBridge::resolve});
  arp.slots[1]=scene.pattern;arp.slots[1].play.valid=true;arp.slots[1].play.stepBeats=.5f;
  auto state=init();am::Targets targets{};
  if(scene.tagged){targets[0]=ArpRateDestination;targets[1]=ArpSwingDestination;}
  auto setSource=[&](int source){route(state,0,source,scene.depth);route(state,1,source,scene.swingDepth);};
  setSource(scene.enableRoutesAt<0?scene.source:0);
  const unsigned mask=am::targetMask(targets);
  std::array<ar::Out,ar::MinOutCapacity>out{};
  std::vector<Event> result;result.reserve(1000);
  int balance[128]{};
  auto record=[&](int base,int count){
    for(int i=0;i<count;++i){
      const auto&e=out[i];result.push_back({base+e.offset,e.kind,e.pitch,e.value,e.flags,e.noteId,e.channel});
      if(e.kind==ar::Out::NoteOn)++balance[e.pitch];
      if(e.kind==ar::Out::NoteOff)check(--balance[e.pitch]>=0,"grid route emitted unmatched release");
    }
  };
  for(int host=0;host<scene.frames;){
    const int size=block?block:1+(host*17+43)%131;
    const int end=std::min(host+size,scene.frames);
    for(int pos=host;pos<end;){
      int n=std::min(64,end-pos);
      for(int boundary:{scene.slotRequest,scene.explicitRate,scene.explicitSwing,scene.seek,scene.stopAt,scene.resumeAt})if(boundary>pos)n=std::min(n,boundary-pos);
      if(pos==scene.enableRoutesAt)setSource(scene.source);
      Lane lanes[4]{};
      for(const auto&point:scene.gestures)if(point.sample>pos){lanes[0]={true,false,point.sample-host,31};break;}
      if(scene.enableRoutesAt>=0){
        lanes[1]={scene.enableRoutesAt>pos,false,scene.enableRoutesAt-host,matrixId(0)};
        lanes[2]={scene.enableRoutesAt>pos,false,scene.enableRoutesAt-host,matrixId(1)};
        lanes[3]={true,true,end-host,Width};
      }
      n=am::limitedChunk(n,state,mask,lanes,scene.enableRoutesAt<0?1:4,pos-host);
      state[31]=controlAt(scene,pos);
      // As in PerformanceRenderer, a direct LFO route can only see an already rendered sample.
      const auto lfo=[&](int){return controlAt(scene,pos-1);};
      bridge.values=am::evaluate(state,targets,mask,lfo);
      ar::Clock clock{scene.tempo,true,scene.startPpq+pos*scene.tempo/(60.*scene.sampleRate),true,scene.sampleRate};
      if(scene.seek>=0&&pos>=scene.seek)clock.ppq+=scene.seekBeats;
      if(scene.freeClock){clock.valid=false;clock.ppqValid=false;clock.playing=false;clock.bpm=0.;}
      if(scene.stopAt>=0&&pos>=scene.stopAt&&(scene.resumeAt<0||pos<scene.resumeAt))clock.playing=false;
      clock.sigNum=7;clock.sigDen=8;
      if(scene.collectInFlush&&pos==scene.secondKey){
        const ar::Input key{0,65,true,1.f,42};
        record(pos,arp.process(clock,0,&key,1,out.data(),int(out.size())));
      }
      bridge.explicitWrites=pos==scene.explicitRate?ar::slotPlayBit(ArpRate):0;
      if(bridge.explicitWrites)arp.settings.stepBeats=scene.authoredRate;
      if(pos==scene.explicitSwing)arp.settings.swing=.75;
      bridge.values.setGrid(arp.settings);
      if(pos==scene.slotRequest)arp.selectSlot(1);
      if(scene.flush)record(pos,arp.process(clock,0,nullptr,0,out.data(),int(out.size())));
      std::array<ar::Input,4>in{};int count=0;
      if(pos==0)in[count++]={0,60,true,1.f,41};
      if(!scene.collectInFlush&&scene.secondKey>=pos&&scene.secondKey<pos+n)in[count++]={scene.secondKey-pos,65,true,1.f,42};
      if(scene.keyUp>=pos&&scene.keyUp<pos+n)in[count++]={scene.keyUp-pos,60,false,0.f,41};
      if(scene.frames-1>=pos&&scene.frames-1<pos+n)in[count++]={scene.frames-1-pos,0,false,0,-1,ar::Input::Panic};
      watching=true;
      int c=arp.process(clock,n,in.data(),count,out.data(),int(out.size()));
      watching=false;record(pos,c);
      pos+=n;
    }
    host=end;
  }
  for(int b:balance)check(b==0,"grid route stranded note after panic");
  check(arp.dropped()==0&&allocations==0,"timing route overflowed or allocated on the audio thread");
  return result;
}
static std::vector<int> times(const std::vector<Event>&trace,ar::Out::Kind kind){
  std::vector<int> result;
  for(const auto&e:trace)if(e.kind==kind)result.push_back(e.sample);
  return result;
}
static void partitioned(const GridScene&scene,const std::vector<Event>&oracle){
  for(int size:{0,7,17,63,64,65,127,512})
    check(gridTrace(scene,size)==oracle,"grid event stream changed across host partitions");
}
static void gridOracles(){
  ar::Settings settings;
  am::Values mod;
  constexpr int sorted[]={0,1,3,2,4,6,5,7,8,9,10,11};
  for(int base=0;base<12;++base)for(int shift=-11;shift<=11;++shift){
    settings.stepBeats=ArpRateBeats[sorted[base]];
    mod.rateOffset=shift/11.;mod.setGrid(settings);
    const int target=sorted[std::clamp(base+shift,0,11)];
    check(ar::modulatedRate(settings.stepBeats,settings.matrixRateOffset)==ArpRateBeats[target],"rate route did not follow musical duration rank");
  }
  GridScene scene;
  const auto baseline=gridTrace(scene,1);
  check(times(baseline,ar::Out::NoteOn)==std::vector<int>{0,6000,12000,16500,18000,24000,30000},"downbeat gesture did not commit the outgoing pair");
  partitioned(scene,baseline);
  scene.gestures={{11999,1.},{12001,0.}};
  check(gridTrace(scene,127)==baseline,"control held one sample before the boundary was missed");
  scene.gestures={{12001,1.},{12002,0.}};
  auto missed=gridTrace(scene,127);
  check(times(missed,ar::Out::NoteOn)==std::vector<int>{0,6000,12000,18000,24000,30000},"control after boundary rewrote a committed pair");
  GridScene wake;
  wake.enableRoutesAt=12000;
  check(gridTrace(wake,1)==baseline,"same-sample selector/wheel writes missed the pair boundary");
  partitioned(wake,baseline);
  wake.enableRoutesAt=12001;
  check(gridTrace(wake,1)==missed,"a later selector rewrote the committed pair");
  partitioned(wake,missed);
  scene.source=1;scene.gestures={{11999,1.},{12000,0.}};
  check(gridTrace(scene,127)==baseline,"LFO did not sample the previous rendered frame");
  scene.gestures={{12000,1.},{12001,0.}};
  check(gridTrace(scene,127)==missed,"LFO read an as-yet-unrendered sample");
  scene=GridScene{};
  for(auto&step:scene.pattern.steps){step.ratch=2;step.gate=50;}
  auto ratchets=gridTrace(scene,1);
  check(times(ratchets,ar::Out::NoteOn)==std::vector<int>{0,3000,6000,9000,12000,14250,16500,17250,18000,21000,24000,27000,30000},"committed ratchet onsets moved");
  check(times(ratchets,ar::Out::NoteOff)==std::vector<int>{1500,4500,7500,10500,13125,15375,16875,17625,19500,22500,25500,28500,30999},"pending gate releases moved");
  partitioned(scene,ratchets);
  scene=GridScene{};scene.pattern.steps[2].nudge=-12;scene.pattern.steps[3].nudge=12;
  scene.gestures={{10500,1.},{10501,0.}};scene.frames=17800;
  auto nudged=gridTrace(scene,1);
  check(times(nudged,ar::Out::NoteOn)==std::vector<int>{0,6000,10500,16500,17625},"signed nudge moved the incoming trigger or backdated the odd step");
  partitioned(scene,nudged);
  scene=GridScene{};scene.baseDivision=9;scene.baseSwing=.75;scene.pattern.steps[1].nudge=23;
  scene.pattern.steps[2].nudge=-23;scene.gestures={{5219,1.},{5220,0.}};scene.frames=8800;
  auto crossed=gridTrace(scene,1);
  check(times(crossed,ar::Out::NoteOn)==std::vector<int>{0,5219,5219,8548},"crossed signed nudges did not preserve both step identities at the admitted sample");
  partitioned(scene,crossed);
  scene=GridScene{};scene.secondKey=100;scene.gestures={{100,1.},{101,0.}};scene.frames=6500;
  auto rolled=gridTrace(scene,1);
  check(times(rolled,ar::Out::NoteOn)==std::vector<int>{0,100,6000},"rolled chord relatched the already committed pair");
  partitioned(scene,rolled);
  scene=GridScene{};scene.gestures={{2000,1.},{2001,0.}};scene.explicitSwing=3000;scene.frames=10000;
  auto missedBeforeHostEdit=gridTrace(scene,1);
  check(times(missedBeforeHostEdit,ar::Out::NoteOn)==std::vector<int>{0,9000},"off-boundary pulse captured a later authored swing edit");
  partitioned(scene,missedBeforeHostEdit);
  scene=GridScene{};scene.pattern.steps[2].on=false;scene.frames=17000;
  check(times(gridTrace(scene,127),ar::Out::NoteOn)==std::vector<int>{0,6000,16500},"a silent even step failed to commit its pair");
  scene=GridScene{};scene.pattern.length=2;scene.slotRequest=11999;scene.frames=25000;
  auto recalled=gridTrace(scene,1);
  check(times(recalled,ar::Out::NoteOn)==std::vector<int>{0,6000,12000,24000},"queued slot base was not resolved before rate and swing modulation");
  partitioned(scene,recalled);
  scene.explicitRate=12000;scene.frames=14500;
  check(times(gridTrace(scene,127),ar::Out::NoteOn)==std::vector<int>{0,6000,12000,14250},"same-sample host rate lost to slot recall");
  scene=GridScene{};scene.restart=ar::Restart::Song;scene.explicitRate=15000;scene.authoredRate=.5;
  scene.gestures={{24000,1.},{24001,0.}};scene.swingDepth=0.;scene.frames=34000;
  auto renumbered=gridTrace(scene,1);
  check(times(renumbered,ar::Out::NoteOn)==std::vector<int>{0,6000,12000,24000,32000},"a regridded SONG downbeat was mistaken for a collected chord replay");
  partitioned(scene,renumbered);
  scene=GridScene{};scene.restart=ar::Restart::Song;scene.startPpq=.75;
  scene.secondKey=scene.explicitRate=100;scene.collectInFlush=true;scene.authoredRate=.5;
  scene.gestures={{6000,1.},{6001,0.}};scene.swingDepth=0.;scene.frames=14500;
  auto flushRegrid=gridTrace(scene,1);
  check(times(flushRegrid,ar::Out::NoteOn)==std::vector<int>{0,6000,14000},"discarded flush replay suppressed the new SONG pair");
  partitioned(scene,flushRegrid);
  scene=GridScene{};scene.pattern.steps[1].slide=true;scene.pattern.steps[2].note=7;scene.frames=12510;
  auto slide=gridTrace(scene,1);std::vector<int> released60;
  for(const auto&e:slide)if(e.kind==ar::Out::NoteOff&&e.pitch==60)released60.push_back(e.sample);
  check(released60==std::vector<int>{3000,12002},"the previous slide lost its promised release at the rate change");
  check(std::any_of(slide.begin(),slide.end(),[](const Event&e){return e.sample==12000&&e.kind==ar::Out::NoteOn&&e.pitch==67&&(e.flags&ar::Out::Glide);}),"incoming slide pitch or glide flag lost");
  partitioned(scene,slide);
  scene=GridScene{};scene.pattern.steps[0].tie=true;scene.gestures={{0,1.},{1,0.}};scene.keyUp=2000;scene.frames=8000;
  auto tie=gridTrace(scene,1);
  check(times(tie,ar::Out::NoteOn)==std::vector<int>{0}&&times(tie,ar::Out::NoteOff)==std::vector<int>{6000},"tie failed to release naturally at its committed deadline");
  partitioned(scene,tie);
  for(auto restart:{ar::Restart::Key,ar::Restart::Bar,ar::Restart::Song}){
    scene=GridScene{};scene.restart=restart;scene.tempo=127.3;scene.sampleRate=44100.;
    scene.source=13;scene.seek=17777;scene.pattern.length=3;scene.pattern.steps[1].slide=true;
    scene.pattern.steps[2].tie=true;scene.pattern.steps[0].ratch=3;
    scene.gestures={{0,.8},{511,-.8},{1888,1.},{7999,.25},{8981,-1.},{18443,.9},{21001,-.33}};
    auto active=gridTrace(scene,1);partitioned(scene,active);
    scene.flush=true;check(gridTrace(scene,127)==active,"zero-frame flush advanced the pair clock");
    GridScene stopped=scene;stopped.seekBeats=-.6;stopped.stopAt=11521;stopped.resumeAt=15333;
    auto looped=gridTrace(stopped,1);partitioned(stopped,looped);
    check(looped!=active,"transport stop, resume and backwards loop fixture had no effect");
    GridScene free=scene;free.freeClock=true;
    auto internal=gridTrace(free,1);partitioned(free,internal);
    scene.depth=scene.swingDepth=0.;auto neutral=gridTrace(scene,127);
    scene.tagged=false;check(gridTrace(scene,127)==neutral,"zero-depth ARP timing changed the historical event trace");
    check(neutral!=active,"partition fixture failed to exercise a timing change");
  }
}

int main(){try{
  model();chunkDependencies();denseInputBoundaries();gridOracles();
  for(auto restart:{ar::Restart::Key,ar::Restart::Song}){
    for(bool dynamic:{false,true}){
      const auto mono=trace(1,dynamic,true,false,restart);
      for(int block:{17,64,127,512})
        check(trace(block,dynamic,true,false,restart)==mono,"host block dependent modulated events");
      auto old=trace(127,dynamic,false,false,restart);
      check(old!=mono,"modulation produced no event changes");
      check(trace(127,dynamic,true,true,restart)==old,"neutral route changed existing events");
    }
  }
  std::printf("PASS %d global ARP matrix checks; normalized overlay, neutral exact events, 1/17/64/127/512 host partitions, no RT allocations\n",checks);return 0;
}catch(const std::exception&e){std::printf("FAIL after %d: %s\n",checks,e.what());return 1;}}
