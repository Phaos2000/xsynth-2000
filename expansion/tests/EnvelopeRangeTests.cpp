// GPL-2.0-or-later. Envelope lifecycle, sample cadence and compatibility guards.
#include "Core.h"
#include "ProductIdentity.h"
#include "HistoricalState.h"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <xmmintrin.h>
static bool watching=false;static size_t allocs=0,frees=0;
void*operator new(size_t n){if(watching)++allocs;if(void*p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void*operator new[](size_t n){return ::operator new(n);}void operator delete(void*p)noexcept{if(watching&&p)++frees;std::free(p);}void operator delete[](void*p)noexcept{::operator delete(p);}void operator delete(void*p,size_t)noexcept{::operator delete(p);}void operator delete[](void*p,size_t)noexcept{::operator delete(p);}
static void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
namespace xs {struct DspValidationProbe {
 static void compatibility(){
  static_assert(Voices==52&&hostId(Voices)==0x1034&&PreDualCount==176&&PreDistortionCount==196&&PreVoicesCount==200&&PreAuditCount==201&&PreMorphCount==235,"stable IDs");
  check(stepsFor(Voices)==5&&extraDefault(Voices)==.6,"VOICES encoding changed");
  constexpr int expected[]={1,2,4,8,16,32};
  for(int k=0;k<6;++k){check(VoiceCounts[discrete(Voices,k/5.)]==expected[k],"VOICES historical position");
   auto s=defaults();s[Voices]=k/5.;for(int id:{9,10,12,15,16,18})s[id]=(id%7)/6.;
   for(int version=1;version<=7;++version){int count=version<=3?PreviousCount:version==4?PreUnisonCount:version==5?PreFourLfoCount:PreWavetableCount;auto bytes=version==7?encode(s):historicalState(s,count,version);State restored;check(decode(bytes.data(),bytes.size(),restored),"Historic normalized state decode");check(restored[Voices]==s[Voices],"VOICES normalized meaning migrated");for(int id:{9,10,12,15,16,18})check(restored[id]==s[id],"Historical EG value changed");}
  }
  for(int id:{Curve1,Curve2,Loop2})for(int j=0;j<=10000;++j){double n=j/10000.;double steppedValue=stepped(id,n);check(steppedValue==0||steppedValue==.5||steppedValue==1,"Illegal finite EG value");check(discrete(id,steppedValue)==discrete(id,n),"Discrete value mismatch");}
  // Dense automation grid proves why a 5->7 step-count replacement is unsafe.
  int changed=0;for(int j=0;j<=10000;++j){double n=j/10000.;int old=expected[discrete(Voices,n)];constexpr int proposed[]={1,2,4,8,16,32,64,128};changed+=old!=proposed[int(std::round(n*7))];}
  check(changed>5000,"Expected automation incompatibility not detected");
  std::cout<<"PASS 42 historical/current state fixtures; finite EG controls; VOICES step-change conflict on "<<changed<<"/10001 automation points\n";
 }
 static void transitions(){
  size_t cases=0;
  for(int sr:{44100,48000,96000,192000})for(int index=0;index<2;++index)for(int curve=0;curve<3;++curve)for(int stage=0;stage<3;++stage){
   auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[index?Curve2:Curve1]=curve/2.;e->state[index?17:11]=.3;e->reset(sr);e->prepare();auto&v=e->pool[0];v.active=v.gate=true;v.note=48;v.velocity=.4f;v.eg[index].stage=stage;v.eg[index].value=v.eg[index].start=stage==0?.2:.8;v.envelopeRate[index][stage]=e->baseRates[index][stage];
   auto before=v.eg[index];float c=v.envelopeRate[index][stage];double target=stage==0?1:stage==1?double(e->p[index?17:11]):0;
   double expected=curve==1?c*target+(1-double(c))*before.value:before.start+(target-before.start)*(curve==2?(c/4.60517)*(2-c/4.60517):c/4.60517);
   e->envelope(v,index);check(v.eg[index].value==expected,"Per-sample EG recurrence changed");
   double old=v.eg[index].value;v.active=v.gate=true;e->trigger(v,50,.8f,false,11);check(v.eg[index].value==old&&v.eg[index].start==old&&v.eg[index].progress==0&&v.eg[index].stage==0,"Retrigger continuity");
   v.eg[index].stage=stage;v.eg[index].progress=.4;old=v.eg[index].value;e->trigger(v,52,.5f,true,12);check(v.eg[index].value==old&&v.eg[index].stage==stage&&v.eg[index].progress==.4,"Legato did not preserve stage");
   e->release(v);check(v.eg[index].value==old&&v.eg[index].start==old&&v.eg[index].stage==2&&v.eg[index].progress==0,"Release edge continuity");
   // Continuous time/sustain edits must not reset a running stage/value.
   v.eg[index].stage=stage;v.eg[index].progress=.2;old=v.eg[index].value;int timeId=(index?15:9)+(stage==2?3:stage);float beforeRate=e->baseRates[index][stage];e->set(timeId,.72);e->prepare();check(v.eg[index].value==old&&v.eg[index].stage==stage&&v.eg[index].progress==.2&&e->baseRates[index][stage]!=beforeRate,"Live time edit reset stage/value or missed coefficient");
   e->set(index?17:11,.61);e->prepare();check(v.eg[index].value==old&&v.eg[index].stage==stage,"Live sustain edit reset stage/value");++cases;
  }
  // Modulation sources use the prior sample's EG state, evaluated before advance.
  for(int index=0;index<2;++index)for(int dest:{0,8,12,13,14,15,16,17,30,31,34,35,37,38}){
   auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[matrixId(0)]=(index?3.:2.)/10.;e->state[matrixId(0,2)]=.6;e->state[ExpandedDestinationFirst]=(dest+1)/41.;e->reset(48000);e->prepare();Engine::Voice v;v.velocity=1;v.gate=v.active=true;v.note=48;v.hz=v.targetHz=130.8f;v.eg[index].value=.4;v.eg[1-index].value=.2;e->control(v,0);check(std::abs(v.mod[dest]-.08f)<1.e-6f,"EG route source/order");e->envelope(v,index);e->control(v,0);check(std::abs(v.mod[dest]-float(v.eg[index].value)*.2f)<1.e-6f,"Stale EG route");
  }
  std::cout<<"PASS "<<cases<<" stage/rate/curve/retrigger/legato cases and 28 EG route cadence cases\n";
 }
 // EXP follows an LFO->Sustain route once decay arrives (phaos 2026-12-06); before, a slow decay
 // filtered the route away (4 Hz LFO, 4.2 s decay: swing 0.009 instead of 0.2).
 static double sustainSwing(int curve){
  auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[Curve1]=curve/2.;e->state[9]=0;e->state[10]=.9;e->state[11]=.5;e->state[4]=.65;
  e->state[matrixId(0)]=.1;e->state[matrixId(0,2)]=.55;e->state[SustainRouteFirst]=.5;e->reset(48000);e->prepare();e->note(60,true);
  double lo=2,hi=-2;for(int n=0;n<48000*40;++n){e->next();if(n>=48000*38){double x=e->pool[0].eg[0].value;lo=std::min(lo,x);hi=std::max(hi,x);}}return hi-lo;}
 static void sustainFollow(){double linear=sustainSwing(0),exp=sustainSwing(1);std::cout<<"Sustain route swing LINEAR "<<linear<<" EXP "<<exp<<'\n';
  check(linear>.02&&exp>.9*linear,"EXP envelope does not follow the sustain route");}
 // Glide runs in log pitch (phaos 2026-12-06): a two-octave slide reaches its midpoint at the same time up and down.
 static int glideMidpoint(int from,int to){
  auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=0;e->state[GlideMode]=1./3;e->state[8]=.5;e->reset(48000);e->useExpandedPath();e->prepare();
  e->note(from,true);for(int n=0;n<48000;++n)e->next();e->note(from,false);e->note(to,true);
  double mid=440*std::exp2(((from+to)/2.-69)/12);for(int n=0;n<480000;++n){e->next();double hz=0;for(auto&v:e->pool)if(v.active&&v.gate&&v.note==to)hz=v.hz;if(!hz)continue;if(to>from?hz>=mid:hz<=mid)return n;}return -1;}
 static void glide(){int up=glideMidpoint(33,57),down=glideMidpoint(57,33);std::cout<<"Glide midpoint samples up "<<up<<" down "<<down<<'\n';
  check(up>0&&down>0&&std::abs(up-down)<=2,"Glide is not symmetric in pitch");}
 static void lifecycle(){
  size_t frames=0,cases=0;
  for(int sr:{44100,48000,96000})for(int mode=0;mode<3;++mode)for(int u:{0,3})for(int curve=0;curve<3;++curve)for(int loop=0;loop<3;++loop){
   auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=mode/2.;e->state[Voices]=1;e->state[Unison]=u/3.;e->state[Curve1]=e->state[Curve2]=curve/2.;e->state[Loop2]=loop/2.;e->state[9]=e->state[15]=.08;e->state[10]=e->state[16]=.1;e->state[12]=e->state[18]=.15;e->state[11]=.4;e->state[17]=.3;e->state[Velocity1]=e->state[Velocity2]=.8;e->state[13]=.01;e->state[20]=.05;e->state[matrixId(0)]=.3;e->state[matrixId(0,2)]=.51;e->state[ExpandedDestinationFirst]=1./41.;e->reset(sr);
   int adrReleaseFrames=0,wraps=0,previous=-1;watching=true;
   for(int f=0;f<sr/8;++f){
    if(f==0)e->note(48,true,.7f,1);if(f==sr/100)e->note(48,true,.7f,2);if(f==sr/50)e->set(Sustain,1);if(f==sr/40)e->note(48,false,0,2);if(f==sr/32)e->note(55,true,.4f,3);if(f==sr/24){e->set(9,.2);e->set(16,.3);}if(f==sr/20)e->set(Sustain,0);if(f==sr/16)e->allOff();
    float y=e->next();check(std::isfinite(y)&&std::isfinite(e->outputRight())&&!e->numericalFaults,"Lifecycle numerical fault");
    for(int g=0;g<e->renderGroups();++g)if(e->groups[g].active){int active=0;for(int m=0;m<e->groupSize;++m)active+=e->pool[g*e->groupSize+m].active;check(active==e->groupSize,"Partial EG Unison group");}
    for(auto&v:e->pool)if(v.active)for(auto&eg:v.eg)check(std::isfinite(eg.value)&&eg.value>=0&&eg.value<=1&&std::fpclassify(eg.value)!=FP_SUBNORMAL,"Envelope numerical state");
    if(e->pool[0].active){int stage=e->pool[0].eg[1].stage;adrReleaseFrames+=f<sr/100&&stage==2;if(previous>stage&&stage==0)++wraps;previous=stage;}
    ++frames;
   }watching=false;check(e->activeVoices()==0,"Short release never freed voice");check(allocs==0&&frees==0,"Realtime allocation/free");++cases;
  }
  // Explicit long-release dense capacity pressure with EG2 loop and pedal.
  auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[Voices]=1;e->state[Unison]=1;e->state[12]=1;e->state[Loop2]=1;e->reset(48000);e->next();watching=true;
  for(int n=0;n<Engine::MemberCapacity/8;++n)e->note(36+n,true,.7f,n);for(int f=0;f<2048;++f)e->next();check(e->activeVoices()==Engine::MemberCapacity&&e->steals==0,"Dense EG capacity");e->set(Sustain,1);for(int n=0;n<Engine::MemberCapacity/8;++n)e->note(36+n,false,0,n);for(int f=0;f<1024;++f)e->next();check(e->activeVoices()==Engine::MemberCapacity,"Pedal lost long notes");e->set(Sustain,0);for(int f=0;f<1024;++f)e->next();check(e->activeVoices()==Engine::MemberCapacity,"Long tail truncated");e->note(64,true,.7f,99);for(int f=0;f<256;++f)e->next();check(e->steals==1&&e->activeVoices()==Engine::MemberCapacity,"Whole-note capacity steal");watching=false;check(!allocs&&!frees,"Dense EG realtime allocation/free");
  std::cout<<"PASS "<<cases<<" lifecycle scenarios, "<<frames<<" stereo frames; dense full-pool release/pedal/steal; no render allocations/frees\n";
 }
};}
int main(){try{_mm_setcsr(_mm_getcsr()|0x8040);xs::DspValidationProbe::compatibility();xs::DspValidationProbe::transitions();xs::DspValidationProbe::lifecycle();xs::DspValidationProbe::sustainFollow();xs::DspValidationProbe::glide();return 0;}catch(const std::exception&e){watching=false;std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
