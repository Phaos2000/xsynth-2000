// GPL-2.0-or-later. Original global feedback averaging versus cached eligibility.
#include "Core.h"
#include <memory>
#include <iostream>
#include <stdexcept>
void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
namespace xs {struct DspValidationProbe{
 static void forceOriginalScan(Engine&e){e.lfoFeedbackMayExist=true;}
 static void forceGenerationWrap(Engine&e){e.choicesGeneration=UINT32_MAX;}
 static bool lfos(const Engine&a,const Engine&b){
  if(std::memcmp(a.lfoValues.data(),b.lfoValues.data(),sizeof a.lfoValues)!=0)return false;
  if(std::memcmp(&a.lfoPhaseAccumulator,&b.lfoPhaseAccumulator,sizeof(double))!=0)return false;
  for(int i=0;i<3;++i)if(std::memcmp(&a.extraLfos[i].lfoPhaseAccumulator,&b.extraLfos[i].lfoPhaseAccumulator,sizeof(double))!=0)return false;
  return true;
 }
 static bool pending(const Engine&e){return e.lfoFeedbackMayExist;}
 static void prepareIfChanged(Engine&e){if(e.changed)e.prepare();}
 static bool everRouted(const Engine&e){return e.lfoFeedbackEverRouted;}
};}
static void cutoffAutomation(){
 auto cached=std::make_unique<xs::Engine>(),eager=std::make_unique<xs::Engine>();
 auto start=[](xs::Engine&e){e.reset(48000);e.set(xs::VoiceMode,1);e.set(xs::Voices,1);
  for(int key=48;key<64;++key)e.note(key,true,.75f,key);};
 start(*cached);start(*eager);
 bool sawRemovedTail=false,sawClearedTail=false;
 for(int i=0;i<1024;++i){
  for(auto*engine:{cached.get(),eager.get()}){
   auto&e=*engine;
   if(i==192){ // A route to LFO2 does not write the three LFO1 destinations.
    e.set(xs::matrixId(6,1),10./41.);e.set(xs::LfoTargetFirst+6,1./3.);
    e.set(xs::matrixId(6,2),.75);e.set(xs::matrixId(6),1.);
   }
   if(i==384)e.set(xs::LfoTargetFirst+6,0.);
   if(i==576)e.set(xs::matrixId(6),0.);
   if(i==832)start(e);
   e.set(21,.2+.002*(i%97));
   xs::DspValidationProbe::prepareIfChanged(e);
  }
  const bool hadFeedback=i>=384&&i<832;
  check(xs::DspValidationProbe::everRouted(*cached)==hadFeedback,"feedback history did not follow the LFO1 route or reset");
  check(xs::DspValidationProbe::pending(*cached)==hadFeedback,"cutoff automation armed the wrong feedback scan");
  xs::DspValidationProbe::forceOriginalScan(*eager);cached->next();eager->next();
  float left=cached->outputLeft(),right=cached->outputRight(),refLeft=eager->outputLeft(),refRight=eager->outputRight();
  check(!std::memcmp(&left,&refLeft,sizeof left)&&!std::memcmp(&right,&refRight,sizeof right),"cutoff/feedback stereo mismatch");
  check(xs::DspValidationProbe::lfos(*cached,*eager),"cutoff/feedback LFO mismatch");
  if(i>=576&&i<832){sawRemovedTail|=xs::DspValidationProbe::pending(*cached);sawClearedTail|=!xs::DspValidationProbe::pending(*cached);}
 }
 check(sawRemovedTail&&sawClearedTail,"removed feedback ramp never drained");
}
int main(){try{_mm_setcsr(_mm_getcsr()|0x8040);cutoffAutomation();int cases=0;bool seenPending=false,seenClear=false;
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
