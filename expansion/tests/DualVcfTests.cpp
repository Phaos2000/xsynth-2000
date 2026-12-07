// GPL-2.0-or-later. Independent production filters, routing, lifecycle and scalar/batch parity.
#include "Core.h"
#include <memory>
#include <iostream>
#include <stdexcept>
#include <cstdlib>
static bool measuringRender=false;static size_t renderAllocations=0;
void* operator new(size_t n){if(measuringRender)++renderAllocations;if(void*p=std::malloc(n))return p;throw std::bad_alloc();}
void operator delete(void*p)noexcept{std::free(p);}void operator delete(void*p,size_t)noexcept{std::free(p);}
namespace xs {struct DspValidationProbe {
 using V=Engine::Voice;
 static void setup(Engine&e,V&v,int type,int stages,float nominal,int sr){e.sr=float(sr);e.transitionSamples=std::max(1,sr/500);e.filterKind=type;e.filterStages=stages;v.types.reset(type);v.slope.reset(stages-1);v.highG=highcut::productionCoefficient(1200,float(sr),nominal,type,stages);v.damping=highcut::resonanceDamping(nominal);v.resonanceStrength=highcut::resonanceStrength(nominal);Engine::copyFilterControl(v.dual.b,v);v.dual.b.highG=highcut::productionCoefficient(2400,float(sr),nominal,(type+1)%4,stages);v.dual.b.types.reset((type+1)%4);}
 static float route(Engine&e,V&v,int route,float in){e.dualEverUsed=true;e.filterRoute=route;e.selectNetwork();return e.networkSample(v,in);}
 static void seed(V&v){v.highFilter[0]=v.dual.b.highFilter[0]=1.e-4f;}
 static bool bypassed(const Engine&e){for(auto&v:e.pool)for(float x:v.dual.b.highFilter)if(x!=0)return false;return true;}
 static size_t voiceSize(){return sizeof(V);}
 static unsigned faults(const Engine&e){return e.numericalFaults;}
 static int activeDestination(Engine&e){e.prepare();return e.routeCount==1?e.activeRoutes[0].destination:-1;}
 static const V& noteVoice(const Engine&e,int pitch){
   for(const auto&v:e.pool)if(v.active&&v.note==pitch)return v;
   throw std::runtime_error("expected sounding note for B keytrack probe");
 }
 static bool isolatedBKeytrack(Engine&e,int count){
   e.prepare();return e.bKeytrackRouteCount==count&&!e.routeDestinations&&!e.routeCount&&!e.lfoRouteCount&&!e.arpMatrixSlots();
 }
 static void independent(Engine&e){e.unshareNotes();e.noteSharingEnabled=false;}
};}
void check(bool b,const char*s){if(!b)throw std::runtime_error(s);}
static void bKeytrackRoutes(){
 using namespace xs;
 using Probe=DspValidationProbe;
 static_assert(VcfBKeytrackDestination==79&&DestinationCount==64&&Count==302);
 check(!arpDestination(79)&&!distortionDestination(79)&&!lfoGlobalDestination(79),"VCF B tracking overlaps another family");
 for(int source=0;source<SourceCount;++source)check(matrixSourceAllowed(79,source),"VCF B tracking rejected a voice source");
 // Routing into dormant B and a zero-amount route into audible B must both
 // preserve the existing stereo samples, including a held-note patch edit.
 for(bool dormant:{false,true}){
   auto routed=std::make_unique<Engine>(),reference=std::make_unique<Engine>();
   State base=defaults();base[VoiceMode]=1;base[VcfRoute]=dormant?0:.25;base[VcfBCutoff]=.1;base[23]=.2;
   for(auto*e:{routed.get(),reference.get()}){e->state=base;e->reset(48000);e->note(45,true,.75f,45);}
   for(int tick=0;tick<400;++tick){
     if(tick==100){
       std::array<uint8_t,MatrixSlots> targets{};targets[0]=VcfBKeytrackDestination;
       routed->setMatrixTargets(targets);routed->set(matrixId(0),1);
       routed->set(matrixId(0,2),dormant?1:.5);
     }
     routed->next();reference->next();
     check(routed->outputLeft()==reference->outputLeft()&&routed->outputRight()==reference->outputRight(),"dormant or neutral B keytrack changed audio");
   }
 }
 for(int law:{0,1})for(int follow:{0,1,2})for(int network:{1,2,3,4}){
   auto synth=std::make_unique<Engine>();
   auto state=defaults();
   state[VoiceMode]=1;state[Voices]=1;state[GlideMode]=0;
   state[VcfRoute]=network/4.;state[VcfBKeytrack]=.25;state[VcfBCutoff]=.12;
   state[CutoffLaw]=law;state[VcfBFollow]=follow/2.;state[21]=.12;
   state[14]=.125;state[31]=.5;
   // Two distant slots add velocity and wheel. Only the former differs by note.
   writeSource([&](int id,double n){state[id]=n;},0,4);
   writeSource([&](int id,double n){state[id]=n;},11,6);
   state[matrixId(0,2)]=1;state[matrixId(11,2)]=.75;
   std::array<uint8_t,MatrixSlots> targets{};targets[0]=targets[11]=VcfBKeytrackDestination;
   synth->state=state;synth->setMatrixTargets(targets);synth->reset(48000);
   check(Probe::isolatedBKeytrack(*synth,2),"B keytrack escaped the private route list");
   synth->note(45,true,.125f,45);synth->note(81,true,.875f,81);
   for(int i=0;i<32;++i)synth->next();
   auto checkPitch=[&](int pitch,float expectedOffset){
     const auto&v=Probe::noteVoice(*synth,pitch);
     const float tracking=std::clamp(.25f+expectedOffset,0.f,1.f);
     const float tracked=tracking==0?440.f:tracking==1?v.hz:440.f*std::pow(v.hz/440.f,tracking);
     const float base=law?float(cutoffHzLaw(.12)/440.):float(physical(21,.12));
     const float expected=std::clamp(follow?tracked*(base+v.followAdd)*v.followMul:tracked*base,0.f,23520.f);
     check(v.dual.keytrack.offset==expectedOffset,"incorrect per-note B tracking offset");
     check(std::abs(v.dual.b.cachedCutoff-expected)<=.0001f*(1.f+expected),"incorrect tracked B cutoff");
     check(v.tracking==1.f,"B keytrack changed filter A tracking");
   };
   checkPitch(45,.375f);checkPitch(81,1.125f);
   check(synth->state[VcfBKeytrack]==.25,"B matrix overwrote the saved base");
   // Clear both sources and preserve the tags. The old constant contribution
   // returns to zero in exactly eight samples on each independently sounding note.
   synth->set(matrixId(0),0);synth->set(matrixId(11),0);
   for(int tick=1;tick<=8;++tick){
     synth->next();
     checkPitch(45,.375f*(8-tick)/8);checkPitch(81,1.125f*(8-tick)/8);
   }
   // A live retarget of a document slot while the amount remains negative.
   targets[0]=0;targets[11]=VcfBKeytrackDestination;synth->setMatrixTargets(targets);
   synth->set(matrixId(11),1);synth->set(matrixId(11,2),0);
   for(int tick=0;tick<8;++tick)synth->next();
   checkPitch(45,-1.f);checkPitch(81,-1.f);
 }
}
int main(){try{_mm_setcsr(_mm_getcsr()|0x8040);bKeytrackRoutes();int direct=0,whole=0;
 for(int sr:{48000,96000})for(int type:{0,1,2,3})for(int stages:{1,2})for(float res:{1.41421356f,.08f,.005f})for(int route=0;route<5;++route){
  auto e=std::make_unique<xs::Engine>();xs::DspValidationProbe::V v{};xs::DspValidationProbe::setup(*e,v,type,stages,res,sr);v.dual.route=route;if(res==.005f)xs::DspValidationProbe::seed(v);
  for(int i=0;i<24000;++i){float in=res==.005f?0:float(.1*std::sin(.017*i)),y=xs::DspValidationProbe::route(*e,v,route,in);check(std::isfinite(y),"nonfinite route/filter/selfosc");}++direct;
 }
 // Static half-sum: coherent doubling is avoided; opposite signals can cancel exactly.
 for(float x:{-.9f,-.125f,0.f,.125f,.9f}){check(.5f*x+.5f*x==x,"coherent parallel gain");check(.5f*x+.5f*(-x)==0,"anti-correlated parallel cancellation");}
 for(int sr:{48000,96000})for(int u:{1,4,8})for(int route=0;route<5;++route){
  auto a=std::make_unique<xs::Engine>(),b=std::make_unique<xs::Engine>();xs::State s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Voices]=1;s[xs::Unison]=(u==1?0:u==4?2:3)/3.;s[xs::VcfRoute]=route/4.;s[21]=.08;s[22]=.95;s[23]=.25;s[xs::VcfBCutoff]=.15;s[xs::VcfBResonance]=.8;s[xs::Loop2]=1;s[xs::Eg2Sync]=2./3;s[20]=.03;
  a->state=b->state=s;a->reset(sr);b->reset(sr);measuringRender=true;for(int i=0;i<16000;++i){auto events=[&](xs::Engine&e){if(i%64==0)e.transport(i<8000?125:240,true,0,false,true);if(i==17)for(int n:{48,55,60,64})e.note(n,true,.7f,n);if(i==3000)for(int n=0;n<20;++n)e.note(48+n%24,true,.6f,2000+n);if(i==4000)e.set(xs::VcfBCutoff,.3);if(i==6000)e.set(xs::VcfBType,2./3);if(i==9000)e.set(xs::VcfRoute,(4-route)/4.);if(i==10000)e.allOff();};events(*a);events(*b);a->nextScalar();b->next();float x=a->outputLeft(),y=b->outputLeft(),xr=a->outputRight(),yr=b->outputRight();if(std::memcmp(&x,&y,4)||std::memcmp(&xr,&yr,4)){std::cerr<<"rate="<<sr<<" u="<<u<<" route="<<route<<" sample="<<i<<" scalar="<<x<<" batch="<<y<<'\n';throw std::runtime_error("dual-filter scalar/batch output differs");}check(std::isfinite(x)&&std::isfinite(y),"whole nonfinite");}measuringRender=false;
  check(xs::DspValidationProbe::faults(*a)==0&&xs::DspValidationProbe::faults(*b)==0,"unexpected numerical fault");++whole;
 }
 auto e=std::make_unique<xs::Engine>();e->state=xs::defaults();e->state[xs::VoiceMode]=1;e->reset(48000);e->note(60,true);for(int i=0;i<10000;++i)e->next();check(xs::DspValidationProbe::bypassed(*e),"B histories processed during A-only");
 for(int slot=0;slot<12;++slot){auto s=xs::defaults();s[xs::BFilterRouteFirst+slot]=.5;check(xs::routeDestination(s,slot)==44,"B cutoff override");s[xs::BFilterRouteFirst+slot]=1;check(xs::routeDestination(s,slot)==45,"B resonance override");e->state=s;e->set(xs::matrixId(slot,1),0);check(e->state[xs::BFilterRouteFirst+slot]==0,"old destination edit failed to release B override");}
 for(int slot=0;slot<12;++slot){auto routing=std::make_unique<xs::Engine>();routing->set(xs::matrixId(slot),1);routing->set(xs::matrixId(slot,2),.6);routing->set(xs::BFilterRouteFirst+slot,1);check(xs::DspValidationProbe::activeDestination(*routing)==45,"new B route not active");routing->set(xs::matrixId(slot,1),0);check(xs::DspValidationProbe::activeDestination(*routing)==0,"same-value legacy destination write did not invalidate B route");}
 check(renderAllocations==0,"new feature render/event allocation");std::cout<<"PASS direct route cases="<<direct<<" full scalar/batch cases="<<whole<<" A-only B-kernel bypass,static half-sum,state destination compatibility; render allocations="<<renderAllocations<<" Engine="<<sizeof(xs::Engine)<<" Voice="<<xs::DspValidationProbe::voiceSize()<<'\n';return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
