// GPL-2.0-or-later. Differential test for the distortion coefficient update schedule.
#include "Distortion.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string_view>

namespace {
using namespace xs::distortion;

// Pre-optimization Control::advance. Each member and both physical banks use
// the released kernels, ramps, fades and coefficient formulas.
struct EagerControl : Control {
  void advance(){
    const double d=drive.advance();mix.advance();trim.advance();
    if(placementPhase==0&&requestedPlace!=place){placementPhase=1;placementGain.set(0,rampSamples);}
    placementGain.advance();
    if(placementPhase==1&&!placementGain.remaining){
      place=requestedPlace;for(auto&g:generation)if(!++g)++g;
      placementPhase=2;placementGain.set(1,rampSamples);
    }else if(placementPhase==2&&!placementGain.remaining)placementPhase=0;
    if(!fadeRemaining&&(pending!=mode[active]||pendingLaw!=law[active]||pendingQuality!=quality[active])){
      const int next=1-active;
      mode[next]=pending;law[next]=pendingLaw;quality[next]=pendingQuality;
      if(!++generation[next])++generation[next];fadeRemaining=fadeTotal=fadeSamples;
    }
    weight=fadeRemaining?double(fadeTotal-fadeRemaining+1)/fadeTotal:0;
    for(int i=0;i<2;++i)config[i].prepare(mode[i],d,sr,law[i],quality[i]);
    effectiveMix=mix.value*placementGain.value;
  }
};

int checks=0;
void check(bool ok,const char*message){++checks;if(!ok)throw std::runtime_error(message);}
bool exact(double a,double b){return std::memcmp(&a,&b,sizeof a)==0;}
double input(int n,int voice=0){return (int((unsigned(n)*193u+unsigned(voice)*137u)%1021)-510)/512.;}

void compare(const Configuration&a,const Configuration&b){
  check(a.mode==b.mode&&a.law==b.law&&a.quality==b.quality,"audible mode or quality differs");
  // prepare() retains fields unused by the current shaper. Compare the
  // coefficients it can read, along with the shared sample-rate constants.
  check(exact(a.drive,b.drive)&&exact(a.level,b.level),"audible Drive or level differs");
  check(exact(a.delay,b.delay)&&exact(a.delay2,b.delay2)&&exact(a.dcPole,b.dcPole)&&
        exact(a.combPole,b.combPole)&&exact(a.combPole2,b.combPole2)&&exact(a.subRelease,b.subRelease),
        "sample-rate coefficient differs");
  if(a.mode==SoftClip||a.mode==Wrap)check(exact(a.pre,b.pre),"pre-gain differs");
  if(a.mode==SineFold||a.mode==FeedbackFold)check(exact(a.k,b.k),"fold k differs");
  if(a.mode==Rate)check(exact(a.hold,b.hold),"hold differs");
  if(a.mode==SoftClip&&a.law==NewLaw)check(exact(a.soft,b.soft)&&exact(a.softNorm,b.softNorm),"new soft-clip coefficients differ");
  if((a.mode==SineFold||a.mode==FeedbackFold)&&a.law==NewLaw)
    check(exact(a.fold,b.fold)&&exact(a.foldNorm,b.foldNorm),"new fold coefficients differ");
}
void lifecycle(double sr,int initial){
  Control optimized;EagerControl eager;
  optimized.reset(sr,initial,.1875,.625,0);
  eager.reset(sr,initial,.1875,.625,0);
  std::array<VoiceState,3> a{},b{};
  for(int i=0;i<1800;++i){
    auto change=[&](Control&c){
      if(i==1)c.requestLevels(1.9375,.875,.75);
      if(i==23)c.requestMode((initial+1)%ModeCount,1,NewLaw,AdaaOversampled);
      if(i==39)c.requestMode((initial+2)%ModeCount,0,LegacyLaw,Adaa);
      if(i==87)c.requestMode(initial,1,NewLaw,AdaaOversampled);
      if(i>=100&&i<640)c.requestLevels((i*29%257)/128.,.75,.5625);
      if(i==700)c.requestLevels(0.,.25,.5);
      if(i==810)c.requestMode(Off,0,LegacyLaw,Raw);
      if(i==1100)c.requestMode((initial+3)%ModeCount,1,NewLaw,AdaaOversampled);
      if(i==1200)c.requestLevels(1.5,.5,1.);
      if(i==1213)c.requestMode(initial,0,LegacyLaw,Raw);
    };
    change(optimized);change(eager);optimized.advance();eager.advance();
    check(optimized.active==eager.active&&optimized.fadeRemaining==eager.fadeRemaining&&
          optimized.generation[0]==eager.generation[0]&&optimized.generation[1]==eager.generation[1]&&
          optimized.place==eager.place&&optimized.placementPhase==eager.placementPhase,"control transition differs");
    check(exact(optimized.weight,eager.weight)&&exact(optimized.effectiveMix,eager.effectiveMix)&&
          exact(optimized.trim.value,eager.trim.value)&&exact(optimized.drive.value,eager.drive.value),"ramp differs");
    compare(optimized.config[optimized.active],eager.config[eager.active]);
    if(optimized.fadeRemaining)compare(optimized.config[1-optimized.active],eager.config[1-eager.active]);
    for(int voice=0;voice<3;++voice){
      const double x=input(i,voice);
      check(exact(a[voice].sample(x,optimized),b[voice].sample(x,eager)),"voice audio differs from eager control");
    }
    optimized.finish();eager.finish();
  }
}
void bankRefresh(){
  Control c;c.reset(48000,SoftClip,.25,.5,0,NewLaw);
  c.requestLevels(1.25,.5,.5);
  for(int f=0;f<c.rampSamples;++f){c.advance();c.finish();}
  check(c.config[c.active].preparedDrive==1.25&&c.config[1-c.active].preparedDrive==.25,
        "inaudible bank still follows Drive");
  c.requestMode(Wrap,0,NewLaw,Adaa);c.advance();
  check(c.fadeRemaining&&c.config[1-c.active].preparedDrive==1.25&&c.config[1-c.active].mode==Wrap,
        "incoming bank lost the first crossfade sample");
}

#if defined(_MSC_VER)
#define XS_NOINLINE __declspec(noinline)
#else
#define XS_NOINLINE __attribute__((noinline))
#endif
template<class C>XS_NOINLINE double tick(C&c,VoiceState&voice,double x){
  c.advance();const double y=voice.sample(x,c);c.finish();return y;
}
struct Trial{double nanos,checksum;};
template<class C> Trial trial(bool moving){
  constexpr int frames=65536;
  C c;VoiceState voice;
  c.reset(48000,SoftClip,.5,.75,0,NewLaw);
  c.requestMode(FeedbackFold,0,NewLaw,Raw);
  for(int i=0;i<512;++i)tick(c,voice,input(i));
  double hash=0;const auto t0=std::chrono::steady_clock::now();
  for(int i=0;i<frames;++i){
    if(moving)c.requestLevels((i*29%257)/128.,.75,.5);
    hash+=tick(c,voice,input(i));
  }
  const auto t1=std::chrono::steady_clock::now();
  return {std::chrono::duration<double,std::nano>(t1-t0).count()/frames,hash};
}
void benchmark(bool moving){
  constexpr int runs=9;std::array<double,runs> eager{},optimized{},paired{};
  for(int i=-1;i<runs;++i){
    Trial a{},b{};
    if(i%2==0){a=trial<EagerControl>(moving);b=trial<Control>(moving);}
    else {b=trial<Control>(moving);a=trial<EagerControl>(moving);}
    check(exact(a.checksum,b.checksum),"benchmark checksum differs");
    if(i>=0){eager[i]=a.nanos;optimized[i]=b.nanos;paired[i]=a.nanos/b.nanos;}
  }
  for(auto* values:{&eager,&optimized,&paired})std::sort(values->begin(),values->end());
  std::printf("%s 48000 Hz, 1 voice, 65536 frames, 9 alternating pairs: eager %.2f ns/frame, optimized %.2f ns/frame, median paired ratio %.3fx\n",
              moving?"moving Drive":"stable Drive",eager[runs/2],optimized[runs/2],paired[runs/2]);
}
}
int main(int argc,char**argv){try{
  _mm_setcsr(_mm_getcsr()|0x8040);
  for(double sr:{44100.,48000.,96000.})for(int mode=Off;mode<ModeCount;++mode)lifecycle(sr,mode);
  bankRefresh();
  if(argc==2&&std::string_view(argv[1])=="--bench"){benchmark(false);benchmark(true);}
  std::printf("PASS %d distortion coefficient checks\n",checks);return 0;
}catch(const std::exception&e){std::fprintf(stderr,"FAIL %s\n",e.what());return 1;}}
