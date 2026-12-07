// GPL-2.0-or-later. Master volume is a global, document-selected matrix target.
#include "Core.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>

using namespace xs;
namespace xs {struct DspValidationProbe {
  static float gain(const Engine& e){return e.gain;}
  static bool awake(const Engine& e){return e.ampNeedsEvaluation;}
  static bool isolated(const Engine& e,int count){
    return e.ampRouteCount==count&&!e.routeDestinations&&!e.routeCount&&!e.arpMatrixSlots()&&!e.lfoRouteCount;
  }
};}

namespace {
using Targets=std::array<uint8_t,MatrixSlots>;
int checks=0;
void check(bool value,const char* message){++checks;if(!value)throw std::runtime_error(message);}
bool exact(float a,float b){return std::memcmp(&a,&b,sizeof a)==0;}
float manualGain(double volume){
  return std::pow(float(physical(23,volume)),float(1/(2*std::log10(2.))));
}
void route(Engine& e,int slot,int source,double depth){
  writeSource([&](int id,double n){e.set(id,n);},slot,source);
  e.set(matrixId(slot,2),(depth+1)*.5);
}
std::unique_ptr<Engine> synth(double volume){
  auto engine=std::make_unique<Engine>();auto s=defaults();
  s[VoiceMode]=1;s[VoicesExtension]=1;s[Unison]=2./3.;s[Width]=.625;s[Detune]=.25;
  s[21]=.72;s[23]=volume;
  for(int l=0;l<4;++l)s[lfoParam(l,0)]=.72+l*.055;
  engine->state=s;engine->reset(48000);
  for(int n:{48,55,64})engine->note(n,true,.75f,n);
  return engine;
}
void model(){
  static_assert(UnisonWidthDestination==82&&AmpVolumeDestination==83&&DestinationCount==64&&Count==302);
  auto e=synth(.375);Targets doc{};doc[11]=AmpVolumeDestination;e->setMatrixTargets(doc);
  e->set(31,.375);e->set(Pressure,.5);e->set(30,.875);e->setArpMods(-.625f,.25f);
  for(int source=0;source<SourceCount;++source){
    const bool allowed=source==0||source==1||(source>=6&&source<=8)||source>=10;
    check(matrixSourceAllowed(AmpVolumeDestination,source)==allowed,"AMP source policy");
    route(*e,11,source,-.5);e->next();
    const bool moving=source==1||(source>=11&&source<=13);
    const double signal=source==1?e->morphLfo(0):source>=11&&source<=13?e->morphLfo(source-10):
      source==6?.375:source==7?.5:source==8?.75:source==10?1.:source==14?-.625:source==15?.25:0.;
    check(exact(DspValidationProbe::gain(*e),manualGain(std::clamp(.375-.5*signal,0.,1.))),"AMP source identity or gain law");
    check(DspValidationProbe::isolated(*e,allowed&&source?1:0),"AMP escaped global list");
    check(DspValidationProbe::awake(*e)==moving,"static AMP source kept sample evaluation active");
  }
  doc.fill(AmpVolumeDestination);e->setMatrixTargets(doc);
  for(int i=0;i<MatrixSlots;++i)route(*e,i,10,i%2?-.125:.125);
  e->next();check(DspValidationProbe::isolated(*e,MatrixSlots),"full AMP matrix lost a slot");
  check(exact(DspValidationProbe::gain(*e),manualGain(.375)),"opposite AMP routes failed to cancel");
  e->set(23,.625);e->next();check(exact(DspValidationProbe::gain(*e),manualGain(.625)),"base edit while routed");
  check(!DspValidationProbe::awake(*e),"steady AMP kept sample evaluation active");
  route(*e,11,10,1);e->next();check(exact(DspValidationProbe::gain(*e),1),"AMP upper clamp");
  e->setMatrixTargets({});e->next();
  check(exact(DspValidationProbe::gain(*e),manualGain(.625))&&!DspValidationProbe::awake(*e),"AMP last-route restore");
}
void directReference(bool scalar){
  auto e=synth(0),manual=synth(0);Targets doc{};doc[0]=doc[3]=doc[11]=AmpVolumeDestination;
  e->setMatrixTargets(doc);route(*e,0,6,.5);route(*e,3,14,-.25);route(*e,11,7,.5);
  double base=0,wheel=0,pressure=0;float arp=0;bool connected=true,woke=false;
  for(int frame=0;frame<900;++frame){
    if(frame==39)wheel=.75;
    if(frame==81){pressure=.875;arp=-1;}
    if(frame==240){base=.25;e->set(23,base);wheel=.125;pressure=0;arp=.5f;}
    if(frame==415){base=0;e->set(23,0);wheel=0;arp=1;}
    if(frame==522){base=.375;e->set(23,base);arp=-.5f;}
    if(frame==641){
      for(int slot:{0,3,11})route(*e,slot,0,0);
      e->setMatrixTargets({});connected=false;
    }
    for(auto* engine:{e.get(),manual.get()}){
      engine->set(31,wheel);engine->set(Pressure,pressure);engine->setArpMods(arp,0);
    }
    const double volume=std::clamp(base+(connected?.5*wheel-.25*arp+.5*pressure:0.),0.,1.);
    manual->set(23,volume);
    const auto authored=e->state;
    const float a=scalar?e->nextScalar():e->next(),b=scalar?manual->nextScalar():manual->next();
    check(exact(a,b)&&exact(e->outputLeft(),manual->outputLeft())&&exact(e->outputRight(),manual->outputRight()),
          "AMP stereo or mono PCM differs from direct Volume automation");
    check(e->state==authored&&e->state[23]==base,"AMP wrote into the authored state");
    if(base==0&&volume>0&&std::abs(a)>1.e-6f)woke=true;
  }
  check(woke,"positive matrix offset produced no audio from zero Volume");
}
void currentLfos(){
  for(int l=0;l<4;++l){
    auto e=synth(.5);Targets doc{};doc[7]=AmpVolumeDestination;e->setMatrixTargets(doc);
    route(*e,7,l?10+l:1,.5);
    float lowest=1,highest=0;
    for(int f=0;f<1400;++f){
      e->next();const double volume=std::clamp(.5+.5*e->morphLfo(l),0.,1.);
      const float actual=DspValidationProbe::gain(*e);
      check(exact(actual,manualGain(volume)),"AMP did not use this frame's LFO value");
      lowest=std::min(lowest,actual);highest=std::max(highest,actual);
    }
    check(highest>lowest,"constant signal failed to exercise moving AMP gain");
  }
}
void roundingMode(){
  struct RestoreMode {unsigned previous=_mm_getcsr();~RestoreMode(){_mm_setcsr(previous);}} guard;
  auto direct=synth(.375),routed=synth(.25);
  Targets doc{};doc[3]=AmpVolumeDestination;routed->setMatrixTargets(doc);route(*routed,3,6,.5);
  int edit=0;
  for(unsigned mode:{_MM_ROUND_NEAREST,_MM_ROUND_UP,_MM_ROUND_DOWN,_MM_ROUND_TOWARD_ZERO}){
    _mm_setcsr((guard.previous&~unsigned(_MM_ROUND_MASK))|mode);
    // Each write changes the normalized double while it rounds to exactly
    // .375f under this host mode. The hosted parameter and MIDI paths both run.
    double norm=.375;++edit;
    for(int i=0;i<edit;++i)norm=std::nextafter(norm,mode==_MM_ROUND_UP?0.:1.);
    direct->set(23,norm);routed->set(31,2*(norm-.25));
    direct->next();routed->next();
    volatile float knob=.375f;
    const float expected=std::pow(knob,float(1/(2*std::log10(2.))));
    check(exact(DspValidationProbe::gain(*direct),expected),"authored Volume cached a previous rounding mode");
    check(exact(DspValidationProbe::gain(*routed),expected),"routed Volume cached a previous rounding mode");
  }
}
void removedBeforeAudio(){
  auto e=std::make_unique<Engine>();e->state=defaults();e->reset(48000);
  Targets doc{};doc[3]=AmpVolumeDestination;e->setMatrixTargets(doc);route(*e,3,10,.5);
  e->note(57,true,.8f); // prepares the row before any sample uses it
  check(DspValidationProbe::awake(*e),"prepared AMP route failed to wake");
  e->set(23,.375);route(*e,3,0,0);e->setMatrixTargets({});
  e->next();
  check(e->usingLegacy()&&!DspValidationProbe::awake(*e),"removed cold AMP route stayed awake");
  check(exact(DspValidationProbe::gain(*e),manualGain(.375)),"base edit lost during cold route removal");
}
void deferredVolumeEdit(){
  auto e=synth(.375),manual=synth(.375);e->next();manual->next();
  Targets doc{};doc[3]=AmpVolumeDestination;e->setMatrixTargets(doc);route(*e,3,10,.5);
  for(auto* engine:{e.get(),manual.get()}){
    engine->set(23,.625);engine->note(69,true,.75f,69); // consumes the authored edit
  }
  route(*e,3,0,0);e->setMatrixTargets({}); // no routed sample and no second Volume edit
  for(int f=0;f<64;++f){
    check(exact(e->next(),manual->next())&&exact(e->outputLeft(),manual->outputLeft())&&exact(e->outputRight(),manual->outputRight()),
          "removing a prepared AMP route lost the deferred authored volume");
    check(exact(DspValidationProbe::gain(*e),manualGain(.625))&&!DspValidationProbe::awake(*e),
          "prepared AMP route restored a stale gain");
  }
}
void legacyNeutral(){
  auto a=std::make_unique<Engine>(),b=std::make_unique<Engine>();Targets doc{};doc.fill(AmpVolumeDestination);
  a->state=b->state=defaults();b->setMatrixTargets(doc);
  for(auto* engine:{a.get(),b.get()}){engine->reset(48000);engine->note(57,true,.8f);}
  for(int f=0;f<1024;++f){
    if(f==511){a->set(23,.331);b->set(23,.331);}
    check(a->usingLegacy()&&b->usingLegacy(),"inactive AMP tag woke the expanded renderer");
    check(exact(a->next(),b->next())&&exact(a->outputLeft(),b->outputLeft())&&exact(a->outputRight(),b->outputRight()),
          "inactive AMP tag changed legacy PCM");
    check(!DspValidationProbe::awake(*b),"legacy AMP activated a sample-rate update");
  }
}
}
int main(){try{
  _mm_setcsr(_mm_getcsr()|0x8040);
  model();directReference(true);directReference(false);currentLfos();roundingMode();removedBeforeAudio();deferredVolumeEdit();legacyNeutral();
  std::printf("PASS %d master volume matrix checks\n",checks);return 0;
}catch(const std::exception& e){std::fprintf(stderr,"FAIL %s\n",e.what());return 1;}}
