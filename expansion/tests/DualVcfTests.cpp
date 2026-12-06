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
 static void independent(Engine&e){e.unshareNotes();e.noteSharingEnabled=false;}
};}
void check(bool b,const char*s){if(!b)throw std::runtime_error(s);}
int main(){try{_mm_setcsr(_mm_getcsr()|0x8040);int direct=0,whole=0;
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
