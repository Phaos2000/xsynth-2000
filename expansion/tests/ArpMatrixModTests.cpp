// GPL-2.0-or-later. Global ARP modulation: no voice, no host-state writeback.
#include "ArpMatrixModulation.h"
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
static void model(){
  check(ArpGateDestination==73&&ArpChanceDestination==74&&ArpAccentDestination==75,"old identities shifted");
  check(DestinationCount==64&&LfoGlobalDestinationEnd==73,"voice mask or old global LFO space changed");
  for(int d=-1;d<=255;++d){
    bool valid=d==0||(d>=48&&d<=63)||(d>=73&&d<=79);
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
  check(am::limitedChunk(64,s,mask,&future,1,0)==3,"host write not isolated");
  check(am::limitedChunk(64,s,mask,&ramp,1,0)==1,"host ramp read ahead");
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
  int sample;ar::Out::Kind kind;int pitch;float value;int flags;
  bool operator==(const Event&other)const{return sample==other.sample&&kind==other.kind&&pitch==other.pitch&&value==other.value&&flags==other.flags;}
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
      for(int j=0;j<c;++j){const auto&e=out[j];trace.push_back({i+e.offset,e.kind,e.pitch,e.value,e.flags});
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
int main(){try{
  model();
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
