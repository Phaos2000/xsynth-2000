// GPL-2.0-or-later. Original global feedback averaging versus cached eligibility.
#define XSYNTH_LFO_CLOCK_DIAGNOSTICS
#include "Core.h"
#include <memory>
#include <iostream>
#include <stdexcept>
#include <cfenv>
#include <chrono>
#include <iomanip>
void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
namespace xs {struct DspValidationProbe{
 static void forceOriginalScan(Engine&e){e.lfoFeedbackMayExist=true;}
 static void forceOriginalFreeDivision(Engine&e){e.forceUnusedLfoDivision=true;}
 static void forceGenerationWrap(Engine&e){e.choicesGeneration=UINT32_MAX;}
 static bool lfos(const Engine&a,const Engine&b){
  if(std::memcmp(a.lfoValues.data(),b.lfoValues.data(),sizeof a.lfoValues)!=0)return false;
  if(std::memcmp(&a.lfoPhaseAccumulator,&b.lfoPhaseAccumulator,sizeof(double))!=0)return false;
  for(int i=0;i<3;++i)if(std::memcmp(&a.extraLfos[i].lfoPhaseAccumulator,&b.extraLfos[i].lfoPhaseAccumulator,sizeof(double))!=0)return false;
  return true;
 }
 static bool pending(const Engine&e){return e.lfoFeedbackMayExist;}
};}
// Compare actual production Engine paths, not a stand-alone clock formula.
static void sameAudio(xs::Engine&a,xs::Engine&b){
 a.next();b.next();float al=a.outputLeft(),ar=a.outputRight(),bl=b.outputLeft(),br=b.outputRight();
 check(std::memcmp(&al,&bl,4)==0&&std::memcmp(&ar,&br,4)==0,"FREE clock skip changed audio");
 check(xs::DspValidationProbe::lfos(a,b),"FREE clock skip changed LFOs or phase clocks");
}
static std::unique_ptr<xs::Engine> clockFixture(int scene,int sr,int unison,bool baseline){
 using namespace xs;
 auto e=std::make_unique<Engine>();auto s=defaults();
 s[VoiceMode]=1;s[VoicesExtension]=1;s[Unison]=unison==8?1:0;s[Width]=.3;
 s[23]=.3;s[21]=.04;s[14]=.08;s[12]=.3;
 for(int l=0;l<4;++l){
   s[lfoParam(l,0)]=.63+.08*l;s[lfoParam(l,1)]=.02;s[lfoParam(l,2)]=.03;
   s[lfoParam(l,3)]=stepped(lfoParam(l,3),.15*l);s[lfoParam(l,4)]=scene==0?0:((l+scene)&1);
   s[lfoParam(l,5)]=stepped(lfoParam(l,5),((scene+l)%3)/2.);s[lfoParam(l,6)]=l&1;
   s[lfoParam(l,7)]=scene==1?stepped(lfoParam(l,7),.5*(l%3)):0;
   s[lfoParam(l,8)]=((l*9+scene)%30)/29.;
   if(scene==2){s[lfoFeature(l,0)]=.1;s[lfoFeature(l,1)]=.15;s[lfoFeature(l,2)]=.7;}
   if(scene==3&&l==0){s[lfoParam(l,5)]=.5;s[lfoFeature(l,4)]=.25;}
 }
 if(scene==3){s[matrixId(6)]=.1;s[matrixId(6,1)]=10./41.;s[matrixId(6,2)]=.65;}
 e->setAssets(&table::factoryBank());e->state=s;e->reset(sr);e->transport(123,true,.75,true,true);
 if(baseline)DspValidationProbe::forceOriginalFreeDivision(*e);
 for(int n:{48,55,60,64})e->note(n,true,.7f,n);
 return e;
}
static void clockExact(){
 using namespace xs;
 const auto initialRound=std::fegetround();const auto initialCsr=_mm_getcsr();
 const int rounds[]={FE_TONEAREST,FE_DOWNWARD,FE_UPWARD,FE_TOWARDZERO};
 int cases=0;
 for(int sr:{44100,48000,96000})for(int u:{1,8})for(int scene=0;scene<4;++scene){
  std::fesetround(FE_TONEAREST);
  auto a=clockFixture(scene,sr,u,true),b=clockFixture(scene,sr,u,false);
  for(int i=0;i<8192;++i){
   if(i%2048==0)std::fesetround(rounds[i/2048]); // both real paths see each host rounding mode
   auto events=[&](Engine&e){
    if(i==127||i==513||i==1301)for(int l=0;l<4;++l)e.set(lfoParam(l,8),((i+l*9)%30)/29.);
    if(i==1023||i==5001)for(int l=0;l<4;++l)e.set(lfoParam(l,4),(l+(i==1023))&1);
    if(i==2345)e.transport(111,true,2.25,true,false);
    if(i==2601)e.transport(0,false,2.25,true,true);
    if(i==3101)e.transport(142,true,7.5,true,true);
    if(i==4001){e.note(48,false,0,48);e.note(76,true,.45f,991);}
    if(i==4401)e.set(lfoParam(2,5),1); // host phase relocation while a note sounds
    if(i==6501){e.set(matrixId(6),0);e.set(lfoParam(1,0),.23);}
   };events(*a);events(*b);sameAudio(*a,*b);
  }++cases;
 }
 std::fesetround(initialRound);_mm_setcsr(initialCsr);
 std::cout<<"PASS "<<cases<<" FREE/SYNC full-engine scenes, "<<cases*8192
          <<" exact stereo+four LFO/phase frames, sample-clock edits, host transport, finite/random/feedback and four rounding modes\n";
}
static void clockBenchmark(){
 using namespace xs;
 // Timed only when requested; use externally pinned, same-priority A/B runs.
 // Seven alternating A/B pairs; each pass starts from identical state/notes.
 auto run=[](int u,bool baseline){
  auto e=clockFixture(0,48000,u,baseline);for(int i=0;i<4096;++i)e->next();
  uint64_t hash=1469598103934665603ull;auto begin=std::chrono::steady_clock::now();
  for(int i=0;i<96000;++i){e->next();for(float x:{e->outputLeft(),e->outputRight()}){uint32_t bits;std::memcpy(&bits,&x,4);hash=(hash^bits)*1099511628211ull;}}
  double time=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();return std::pair<double,uint64_t>{time,hash};
 };
 std::cout<<"unison,pair,old_ms,new_ms,cpu_reduction_pct,exact_stereo_hash\n";
 for(int u:{1,8})for(int k=0;k<7;++k){decltype(run(u,true)) old{},fast{};
  if(k&1){fast=run(u,false);old=run(u,true);}else{old=run(u,true);fast=run(u,false);}
  check(old.second==fast.second,"FREE clock benchmark changed audio");
  std::cout<<u<<','<<k<<','<<std::fixed<<std::setprecision(4)<<old.first<<','<<fast.first<<','<<100*(old.first-fast.first)/old.first<<','<<old.second<<'\n';
 }
}
int main(int argc,char**argv){try{
 if(argc>1&&std::strcmp(argv[1],"--clock-bench")==0){_mm_setcsr(_mm_getcsr()|0x8040);clockBenchmark();return 0;}
 clockExact();
_mm_setcsr(_mm_getcsr()|0x8040);int cases=0;bool seenPending=false,seenClear=false;
 for(int destination:{10,26,27})for(int source:{1,2,10})for(int u:{1,2,4,8})for(int rate:{48000,96000}){
  xs::State s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Voices]=1;s[xs::Unison]=(u==1?0:u==2?1:u==4?2:3)/3.;s[23]=.15;s[4]=.8;s[xs::Curve1]=cases%3/2.;s[xs::LfoPhase]=.5;s[xs::LfoPolarity]=0;
  s[xs::matrixId(6)]=source/10.;s[xs::matrixId(6,1)]=destination/41.;s[xs::matrixId(6,2)]=cases%2?.8:.2;
  auto a=std::make_unique<xs::Engine>();auto b=std::make_unique<xs::Engine>();a->setAssets(&xs::table::factoryBank());b->setAssets(&xs::table::factoryBank());a->state=b->state=s;a->reset(rate);b->reset(rate);a->transport(125,true,0,true,true);b->transport(125,true,0,true,true);
  a->note(60,true,.7f,1);b->note(60,true,.7f,1);a->note(67,true,.4f,2);b->note(67,true,.4f,2);
  for(int i=0;i<8192;++i){if(i==5503)xs::DspValidationProbe::forceGenerationWrap(*b);auto events=[&](auto&e){
   if(i==1001)e.note(72,true,.9f,3);
   if(i==1501)e.set(xs::matrixId(6),0);
   if(i==1553)e.note(76,true,.5f,4);
   if(i==2049)e.set(xs::Unison,u==8?1/3.:1);
   if(i==2301)e.set(xs::matrixId(6),source/10.);
   if(i==3003){e.note(60,false,0,1);e.note(67,false,0,2);}
   if(i==4001)e.set(xs::matrixId(6,2),.5);
   if(i==4603)e.set(xs::matrixId(6,2),.9);
   if(i==5005)e.set(xs::matrixId(6),0);
   if(i==5503)e.set(xs::LfoPhase,1);
   if(i==6001)e.set(xs::matrixId(6),source/10.);
   if(i==7003)e.set(xs::matrixId(6),0);
  };events(*a);events(*b);xs::DspValidationProbe::forceOriginalScan(*a);a->next();b->next();float al=a->outputLeft(),ar=a->outputRight(),bl=b->outputLeft(),br=b->outputRight();
   check(std::memcmp(&al,&bl,4)==0&&std::memcmp(&ar,&br,4)==0,"feedback eligibility changed audio");
   check(xs::DspValidationProbe::lfos(*a,*b),"feedback eligibility changed LFO values or phase clocks");
   seenPending|=xs::DspValidationProbe::pending(*b);seenClear|=!xs::DspValidationProbe::pending(*b);
  }++cases;
 }
 check(seenPending&&seenClear,"feedback pending/clear paths not exercised");
 std::cout<<"PASS "<<cases<<" full-scan/cached feedback scenes: exact stereo/LFO samples and four double phase clocks; active and removed rate/phase/polarity routes, step tails, averaging count changes, live Unison, base-phase edits, choice-generation wrap, 48/96 kHz and U1/2/4/8\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
