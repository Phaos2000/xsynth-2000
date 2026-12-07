#include "WaveKeyframes.h"
#include "NewInstanceDefaults.h"
#include <iostream>
using namespace xs;using namespace xs::table;
static int fails=0,passes=0;
#define CHECK(c,m) do{if(c)++passes;else{++fails;std::cerr<<"FAIL "<<__LINE__<<": "<<m<<"\n";}}while(0)
static double rms(const float*x,int n){double e=0;for(int i=0;i<n;++i)e+=double(x[i])*x[i];return std::sqrt(e/n);}
static double corr(const float*a,const float*b,int n){double ab=0,aa=0,bb=0;for(int i=0;i<n;++i){ab+=a[i]*b[i];aa+=a[i]*a[i];bb+=b[i]*b[i];}return ab/std::sqrt(aa*bb);}
int main(){
  auto a=newInstanceState();Document users;auto b=a;
  // B: a different (bright) oscillator wave, found as the one farthest from A.
  {double low=2;for(double w:{.2,.4,.6,.8,1.}){auto t=a;t[24]=w;KeyframeOptions q;q.frames=5;auto r=bakeKeyframes(a,t,users,q);double c=corr(&r.samples[0],&r.samples[4*2048],2048);if(c<low){low=c;b=t;}}}
  KeyframeOptions o;o.frames=17;
  auto w=bakeKeyframes(a,b,users,o);
  CHECK(w.frames==17&&w.length==2048,"shape");
  double cEnds=corr(&w.samples[0],&w.samples[16*2048],2048);CHECK(cEnds<.95,"ends differ "<<cEnds);
  // Midpoint keeps power (no crossfade dip): RMS within 0.3 dB of the ends' power mean.
  double r0=rms(&w.samples[0],2048),r1=rms(&w.samples[16*2048],2048),rm=rms(&w.samples[8*2048],2048);
  double expect=std::sqrt(.5*(r0*r0+r1*r1));double dip=20*std::log10(rm/expect);CHECK(std::abs(dip)<.3,"midpoint level "<<dip<<" dB");
  // Neighbouring frames are close (smooth sweep).
  double worst=1;for(int f=1;f<17;++f)worst=std::min(worst,corr(&w.samples[(f-1)*2048],&w.samples[f*2048],2048));CHECK(worst>.9,"smooth "<<worst);
  std::cout<<"WAVE: ends corr "<<cEnds<<", mid dip "<<dip<<" dB, worst neighbour "<<worst<<"\n";
  // PARAM: cutoff sweep A->B, the switch difference (wave) is held and reported.
  auto c=a;c[21]=.15;auto d=a;d[21]=.9;d[24]=b[24];o.method=MorphMethod::Param;o.frames=9;
  auto p=bakeKeyframes(c,d,users,o);CHECK(p.held>=1,"held switches "<<p.held);CHECK(p.details.find("at A")!=std::string::npos,"held reported");
  std::cout<<"PARAM: "<<p.details<<"\n";
  // Per-parameter domains: equal steps sound equal.
  {int h;auto A=a,B=a;A[21]=.04;B[21]=.64;auto m=keyframe::interpolate(A,B,.5,h);CHECK(std::abs(m[21]-.16)<1e-9,"cutoff octave midpoint "<<m[21]);
   A[21]=0;m=keyframe::interpolate(A,B,.5,h);CHECK(std::abs(m[21]-.32)<1e-9,"cutoff OFF end linear "<<m[21]);
   A=a;B=a;A[22]=0;B[22]=1;m=keyframe::interpolate(A,B,.5,h);double dm=2-1.995*m[22];CHECK(std::abs(dm-std::sqrt(2*(2-1.995*.98)))<1e-9,"resonance damping geometric "<<dm);
   A=a;B=a;A[1]=.5;B[1]=1;m=keyframe::interpolate(A,B,.5,h);double d0=oscillator::pulseDuty(.5f),d1=oscillator::pulseDuty(1.f),dmid=oscillator::pulseDuty(float(m[1]));
   CHECK(std::abs((1-dmid)-std::sqrt((1-d0)*(1-d1)))<1e-4,"pulse width narrow-side geometric "<<dmid);
   A=a;B=a;A[13]=0;B[13]=1;m=keyframe::interpolate(A,B,.5,h);CHECK(m[13]==0&&h==1,"pitch depth held");
   A=a;B=a;A[27]=0;B[27]=0;A[2]=.4;B[2]=.6;m=keyframe::interpolate(A,B,.5,h);CHECK(m[2]==.4&&h==1,"VCO2 tune held without sync");
   A[27]=1;B[27]=1;m=keyframe::interpolate(A,B,.5,h);CHECK(std::abs(m[2]-.5)<1e-12&&h==0,"VCO2 tune moves with sync");
   A=a;B=a;A[DistMode]=0;A[DistDrive]=.7;B[DistMode]=2./10;B[DistDrive]=.6;m=keyframe::interpolate(A,B,.5,h);
   CHECK(m[DistMode]==B[DistMode]&&std::abs(m[DistDrive]-.3)<1e-12&&h==0,"OFF end adopts B's distortion and ramps drive from 0");
   A=a;B=a;A[22]=.5;B[22]=1;m=keyframe::interpolate(A,B,1,h);CHECK(std::abs(m[22]-.98)<1e-9,"resonance clamped at .98 "<<m[22]);}
  // Keyframe list: three patches, keys land exactly on their frames, segments morph.
  {auto k0=a,k1=a,k2=a;k1[24]=.4;k2[24]=.8;KeyframeOptions q;q.frames=17;auto L=bakeKeyframeList({k0,k1,k2},users,q);
   CHECK(L.frames==17,"list shape");auto one=bakeKeyframes(k0,k1,users,q);
   double c0=corr(&L.samples[0],&one.samples[0],2048);CHECK(c0>.999,"first key = A of the A>B bake "<<c0);
   double w2=1;for(int f=1;f<17;++f)w2=std::min(w2,corr(&L.samples[size_t((f-1)*2048)],&L.samples[size_t(f*2048)],2048));CHECK(w2>.85,"list smooth "<<w2);
   bool refused=false;KeyframeOptions few;few.frames=9;try{bakeKeyframeList({k0,k1,k2,k0},users,few);}catch(const std::runtime_error&){refused=true;}CHECK(refused,"too few frames per segment refused");
   refused=false;try{bakeKeyframeList({k0},users,q);}catch(const std::runtime_error&){refused=true;}CHECK(refused,"one key refused");
   std::cout<<"LIST: "<<L.details<<" | worst neighbour "<<w2<<"\n";}
  // Sound keyframes: a recorded sine and a recorded square (different pitches) between two panels.
  {const double pi=3.14159265358979323846;KeySource sine,square;sine.panel=square.panel=false;sine.rate=square.rate=48000;
   for(int i=0;i<48000;++i){double x=i/48000.;sine.mono.push_back(float(.1*std::sin(2*pi*220*x)));double q=0;for(int k=1;k<40;k+=2)q+=std::sin(2*pi*k*150*x)/k;square.mono.push_back(float(.5*q));}
   KeySource p0;p0.state=a;KeyframeOptions q;q.frames=25;auto R=bakeKeySources({p0,sine,square},users,q);
   CHECK(R.frames==25,"sound list shape");
   double rp=0,rs=0;for(int i=0;i<2048;++i){rp+=double(R.samples[size_t(i)])*R.samples[size_t(i)];rs+=double(R.samples[size_t(12*2048+i)])*R.samples[size_t(12*2048+i)];}
   CHECK(std::abs(10*std::log10(rs/rp))<1,"recording level-matched to the panel "<<10*std::log10(rs/rp)<<" dB");
   std::vector<convert::Complex>X(R.samples.end()-2048,R.samples.end());convert::fft(X,false);CHECK(std::abs(X[3])>std::abs(X[1])/4&&std::abs(X[2])<std::abs(X[1])/50,"square key keeps odd harmonics only");
   std::cout<<"SOUNDS: "<<R.details<<"\n";}
  // Captured panel keys must never silently use a different USER asset at Bake.
  {auto panel=a;panel[oscParam(0,0)]=1.;panel[oscParam(0,2)]=0.;
   std::vector<float>samples(64);for(int i=0;i<64;++i)samples[i]=float(.5*std::sin(2*xs::Pi*i/64));
   Document x; x.slots[0]=prepareUser(samples,64,1,"A");
   auto saved=keyframe::capturePanel(panel,x);
   auto matches=[&](const keyframe::CapturedPanel&key,const Document&doc){keyframe::UserReferenceCache cache;return keyframe::matchesPanelUsers(key,doc,cache);};
   CHECK(matches(saved,x),"same USER key accepted");
   Document y=x;y.slots[0]=prepareUser(samples,64,1,"renamed",44100,0);
   CHECK(matches(saved,y),"same audio with renamed label accepted");
   y.slots[1]=prepareUser(samples,64,1,"unrelated");
   CHECK(matches(saved,y),"unselected USER slot changes accepted");
   samples[10]*=.5f;y.slots[0]=prepareUser(samples,64,1,"B");
   CHECK(!matches(saved,y),"same slot, different PCM rejected");
   CHECK(matches(keyframe::capturePanel(panel,y),y),"retaken key accepted");
   Document empty;CHECK(!matches(saved,empty),"removed USER rejected");
   auto emptyKey=keyframe::capturePanel(panel,empty);
   CHECK(matches(emptyKey,empty),"same explicitly empty USER slot accepted");
   CHECK(!matches(emptyKey,y),"formerly empty selected USER slot now populated rejected");
   auto rom=panel;rom[oscParam(0,0)]=.5;
   CHECK(matches(keyframe::capturePanel(rom,x),y),"inactive USER selection ignored");
   auto both=panel;both[oscParam(1,0)]=1;both[oscParam(1,2)]=1./15;
   auto bothKey=keyframe::capturePanel(both,y);
   Document z=y;z.slots[1].reset();CHECK(!matches(bothKey,z),"VCO2 references validated");
   Document frames;std::vector<float>f(3*64);for(int i=0;i<3*64;++i)f[i]=float(.4*std::sin(2*xs::Pi*i/64));
   frames.slots[0]=prepareUser(f,64,3,"mapped",48000,0,{0,.3f,1});
   auto mapKey=keyframe::capturePanel(panel,frames);
   frames.slots[0]=prepareUser(f,64,3,"mapped",48000,0,{0,.5f,1});
   CHECK(!matches(mapKey,frames),"same PCM different adaptive positions rejected");
   auto rootKey=keyframe::capturePanel(panel,frames);
   auto root2=std::make_shared<UserTable>(*frames.slots[0]);root2->playback.rootBin=2;frames.slots[0]=root2;
   CHECK(!matches(rootKey,frames),"same PCM and map but different root rejected");
  }
  bool threw=false;o.frames=3;try{bakeKeyframes(a,b,users,o);}catch(const std::runtime_error&){threw=true;}CHECK(threw,"too few frames");
  {std::atomic<bool> cancel{true};ResynthControl ctl;ctl.cancel=&cancel;KeyframeOptions q;q.frames=17;
   for(auto method:{MorphMethod::Wave,MorphMethod::Param}){q.method=method;bool stopped=false;
     try{bakeKeyframes(a,b,users,q,ctl);}catch(const std::runtime_error&e){stopped=std::string(e.what())=="Cancelled";}
     CHECK(stopped,"pre-cancelled A/B");}
   bool stopped=false;try{bakeKeyframeList({a,b},users,q,ctl);}catch(const std::runtime_error&e){stopped=std::string(e.what())=="Cancelled";}
   CHECK(stopped,"pre-cancelled key list");}
  std::cout<<passes<<" passed, "<<fails<<" failed\n";return fails;}
