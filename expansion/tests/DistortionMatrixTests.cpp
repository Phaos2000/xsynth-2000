// GPL-2.0-or-later. Output controls are global, additive and transient.
#include "Core.h"
#ifdef XSYNTH_WORKER_THREADS
#ifdef _WIN32
#include "GroupWorkers.h"
#else
#include "PortableWorkers.h"
#endif
#endif
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <stdexcept>

using namespace xs;
namespace {
int checks=0,allocations=0;
bool watching=false;
void check(bool value,const char*message){++checks;if(!value)throw std::runtime_error(message);}
}
void*operator new(size_t n){if(watching)++allocations;if(void*p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void*p)noexcept{std::free(p);}
void operator delete(void*p,size_t)noexcept{std::free(p);}

namespace xs {struct DspValidationProbe{
 static std::array<double,3> targets(const Engine&e){
   const auto&c=e.distortionControl;return {c.mix.target,c.requestedOutput,c.drive.target};
 }
 static bool matrixAwake(const Engine&e){return e.distortionNeedsEvaluation;}
 static bool isolated(const Engine&e){
   return e.routeDestinations==0&&e.routeCount==0&&e.lfoRouteCount==0&&!e.arpMatrixSlots();
 }
};}

namespace {
using Targets=std::array<uint8_t,MatrixSlots>;
std::unique_ptr<Engine> synth(int place=1){
  auto e=std::make_unique<Engine>();auto s=defaults();
  s[VoiceMode]=1;s[VoicesExtension]=1;s[Unison]=2./3.;s[Width]=.625;s[Detune]=.25;
  s[DistMode]=distortion::FeedbackFold/10.;s[DistDrive]=.75;s[DriveExtension]=.5;
  s[DistMix]=.375;s[DistOutput]=.5;s[DistPlace]=place;s[23]=.26;s[21]=.72;
  for(int l=0;l<4;++l)s[lfoParam(l,0)]=.25+l*.125;
  e->state=s;e->reset(48000);for(int n:{48,55,64})e->note(n,true,.75f);
  return e;
}
void source(Engine&e,int slot,int src,double amount){
  writeSource([&](int id,double value){e.set(id,value);},slot,src);
  e.set(matrixId(slot,2),(amount+1.)*.5);
}
void model(){
  static_assert(DestinationCount==64&&Count==302&&ArpGateDestination==73&&ArpDestinationEnd==76);
  static_assert(DistMixDestination==76&&DistOutputDestination==77&&DistDriveDestination==78);
  auto e=synth();Targets doc{};e->set(31,.375);e->set(Pressure,.625);e->set(30,.875);e->setArpMods(-.5f,.25f);
  check(!DspValidationProbe::matrixAwake(*e),"untagged DIST prepared matrix levels");
  for(int target=DistMixDestination;target<=DistDriveDestination;++target){
    doc[11]=uint8_t(target);e->setMatrixTargets(doc);
    for(int src=0;src<SourceCount;++src){
      source(*e,11,src,.25);
      const double signals[]={0.,e->morphLfo(0),0.,0.,0.,0.,.375,.625,.75,0.,1.,
                              e->morphLfo(1),e->morphLfo(2),e->morphLfo(3),-.5,.25};
      std::array<double,3> expected{.375,.5,1.25};
      expected[target-DistMixDestination]+=signals[src]*(target==DistDriveDestination?.5:.25);
      auto host=e->state;e->next();
      check(DspValidationProbe::targets(*e)==expected,"wrong global source or DIST destination range");
      check(e->state==host,"DIST matrix wrote a host parameter");
      check(DspValidationProbe::matrixAwake(*e)==(src==1||(src>=11&&src<=13)),"only a live LFO route should run again without an edit");
      check(DspValidationProbe::isolated(*e),"DIST leaked into a voice, LFO or ARP route");
    }
  }
  doc.fill(DistDriveDestination);e->setMatrixTargets(doc);
  for(double amount:{.5,-.5,0.}){
    for(int i=0;i<MatrixSlots;++i)source(*e,i,10,amount);
    e->next();check(DspValidationProbe::targets(*e)[2]==(amount>0?2.:amount<0?0.:1.25),"all-slot compound drive clamp");
  }
  for(int i=0;i<MatrixSlots;++i)source(*e,i,10,i%2?-.125:.125);
  e->next();check(DspValidationProbe::targets(*e)[2]==1.25,"opposite routes did not cancel");
  source(*e,0,10,.5);e->next();doc.fill(0);e->setMatrixTargets(doc);
  for(int i=0;i<MatrixSlots;++i)source(*e,i,0,0.);
  e->next();check(DspValidationProbe::targets(*e)[2]==1.25,"clearing the last route did not restore Drive");
  check(!DspValidationProbe::matrixAwake(*e),"last-route restore did not clear the update flag");
}
void manualDrive(Engine&e,double d){
  if(effectiveDrive(e.state)==d)return;
  e.set(DistDrive,std::min(d,1.));e.set(DriveExtension,std::max(d-1.,0.));
}
void directReference(int place,bool scalar){
  auto routed=synth(place),manual=synth(place);Targets doc{};
  doc[0]=DistMixDestination;doc[1]=DistOutputDestination;doc[2]=DistDriveDestination;doc[3]=DistMixDestination;
  routed->setMatrixTargets(doc);source(*routed,0,14,.25);source(*routed,1,12,-.25);
  source(*routed,2,6,.5);source(*routed,3,10,-.125);
  float a=0,b=0;double wheel=0,baseMix=.375,baseOutput=.5,baseDrive=1.25;
  for(int frame=0;frame<1800;++frame){
    if(frame==0||frame==129||frame==611){
      a=frame==0?.5f:frame==129?-.75f:.25f;b=frame==0?-.25f:.25f;
      wheel=frame==0?.375:frame==129?1.:.125;
      routed->setArpMods(a,b);manual->setArpMods(a,b);routed->set(31,wheel);manual->set(31,wheel);
    }
    if(frame==317){
      baseMix=.125;baseOutput=.75;baseDrive=1.125;
      routed->set(DistMix,baseMix);routed->set(DistOutput,baseOutput);routed->set(DriveExtension,.375);
    }
    if(frame==733){source(*routed,0,15,-.5);source(*routed,1,12,.125);}
    if(frame==900||frame==1011||frame==1103){
      int id=frame==900?DistLaw:frame==1011?DistQuality:DistPlace;
      double value=frame==1103?1-place:1;routed->set(id,value);manual->set(id,value);
    }
    if(frame==1200)for(int i=0;i<4;++i)source(*routed,i,0,0.);
    const double mix=frame<1200?std::clamp(baseMix+(frame<733?.25*a:-.5*b)-.125,0.,1.):baseMix;
    const double out=frame<1200?std::clamp(baseOutput+(frame<733?-.25:.125)*manual->morphLfo(2),0.,1.):baseOutput;
    const double drive=frame<1200?std::clamp(baseDrive+wheel,0.,2.):baseDrive;
    manual->set(DistMix,mix);manual->set(DistOutput,out);manualDrive(*manual,drive);
    const auto host=routed->state;
    watching=true;if(scalar){routed->nextScalar();manual->nextScalar();}else{routed->next();manual->next();}watching=false;
    check(routed->outputLeft()==manual->outputLeft(),"manual and routed left audio disagree");
    check(routed->outputRight()==manual->outputRight(),"manual and routed right audio disagree");
    check(DspValidationProbe::targets(*routed)==DspValidationProbe::targets(*manual),"manual and routed controls disagree");
    check(routed->state==host,"render changed the authoring state");
  }
}
#ifdef XSYNTH_WORKER_THREADS
void workers(int partition){
#ifdef _WIN32
  GroupWorkers pool(1,false);
#else
  PortableWorkers pool(1);
#endif
  auto serial=synth(),parallel=synth();parallel->attachWorkers(&pool);Targets doc{};
  doc[0]=DistMixDestination;doc[1]=DistOutputDestination;doc[2]=DistDriveDestination;
  auto both=[&](auto fn){fn(*serial);fn(*parallel);};
  both([&](Engine&e){e.setMatrixTargets(doc);source(e,0,14,.25);source(e,1,6,-.25);source(e,2,10,.125);e.setArpMods(.5f,.25f);e.set(31,.5);});
  auto render=[&](int frames,bool eligible){
    const auto count=parallel->parallelSampleCount();float left[64],right[64];
    int at=0;
    while(at<frames){
      const int end=std::min(at+partition,frames);
      while(at<end){
        watching=true;int n=parallel->nextBlock(left,right,std::min(end-at,64));watching=false;
        for(int i=0;i<n;++i){serial->next();check(left[i]==serial->outputLeft(),"worker differs on left");check(right[i]==serial->outputRight(),"worker differs on right");}
        at+=n;
      }
    }
    check((parallel->parallelSampleCount()!=count)==(eligible&&partition>1),"incorrect DIST worker eligibility");
  };
  render(850,true);
  both([&](Engine&e){e.setArpMods(-.5f,.5f);e.set(31,.875);});render(700,true);
  for(int slot=0;slot<3;++slot){
    both([&](Engine&e){source(e,slot,slot==0?1:slot==1?12:13,.25);});render(261,false);
    both([&](Engine&e){source(e,slot,10,-.125);});render(600,true);
  }
  both([&](Engine&e){source(e,1,11,0.);});render(600,true);
  both([&](Engine&e){e.set(DistMode,0.);source(e,0,11,.5);});render(550,true);
  both([&](Engine&e){e.set(DistMode,distortion::SoftClip/10.);});render(360,false);
  check(!parallel->blockHazardCount(),"worker group render hazard");
}
#endif
}
int main(){try{
  _mm_setcsr(_mm_getcsr()|0x8040);model();
  for(int place:{0,1})for(bool scalar:{false,true})directReference(place,scalar);
#ifdef XSYNTH_WORKER_THREADS
  for(int n:{1,17,64,127,512})workers(n);
#endif
  check(!allocations,"audio-thread allocation");
  std::printf("PASS %d DIST matrix checks; compound Drive, source scope, base preservation and sample-exact audio\n",checks);return 0;
}catch(const std::exception&e){watching=false;std::fprintf(stderr,"FAIL %s\n",e.what());return 1;}}
