#include "WaveResynth.h"
#include <chrono>
#include <iostream>
#include <functional>
#include <random>
using namespace xs::table;
static int failures=0,passes=0;
#define CHECK(c,msg) do{if(c)++passes;else{++failures;std::cerr<<"FAIL "<<__LINE__<<": "<<msg<<"\n";}}while(0)
const double Rate=48000,Tau=6.283185307179586;
// Band-limited saw-like tone along an arbitrary pitch curve; harmonic k has amplitude amp[k]/k? caller gives weights.
static std::vector<float> tone(double seconds,std::function<double(double)>hz,std::function<double(int)>weight,double gain=.5,double rate=Rate){
  size_t n=size_t(seconds*rate);std::vector<float>x(n);double ph=0;
  for(size_t i=0;i<n;++i){double f=hz(i/rate);int H=int(.45*rate/f);double v=0;for(int k=1;k<=H;++k)v+=weight(k)*std::sin(Tau*k*ph);x[i]=float(gain*v);ph+=f/rate;ph-=std::floor(ph);}
  return x;}
static double saw(int k){return 1.0/k;}
// Reference cycle of length M with harmonics up to H (same phase convention: sine at phase 0).
static std::vector<double> reference(int M,int H,std::function<double(int)>weight){std::vector<double>r(M);for(int i=0;i<M;++i){double v=0;for(int k=1;k<=H;++k)v+=weight(k)*std::sin(Tau*k*i/M);r[i]=v;}return r;}
// Error in dB between a frame and a reference, after best gain and best rotation (frames are aligned to sin phase only for frame 0).
static double errorDb(const float*fr,const std::vector<double>&ref,int H=0){
  int M=int(ref.size());double best=1e9;std::vector<float>lim(fr,fr+M);
  if(H>0){std::vector<xs::table::convert::Complex>X(lim.begin(),lim.end());xs::table::convert::fft(X,false);for(int k=H+1;k<=M-H-1;++k)X[k]=0;xs::table::convert::fft(X,true);for(int i=0;i<M;++i)lim[i]=float(X[i].real());}
  const float*f=lim.data();
  for(int s=-4;s<=4;++s){double num=0,den=0,dot=0,rr=0;
    for(int i=0;i<M;++i){double a=f[(i+s+M)%M];dot+=a*ref[i];rr+=ref[i]*ref[i];}
    double g=dot/rr;for(int i=0;i<M;++i){double e=f[(i+s+M)%M]-g*ref[i];num+=e*e;den+=g*g*ref[i]*ref[i];}
    best=std::min(best,10*std::log10(num/den+1e-30));}
  return best;}
static double cents(double a,double b){return 1200*std::log2(b/a);}

int main(){
  using clock=std::chrono::steady_clock;
  // 1. Steady saw, A2.
  {auto x=tone(1.5,[](double){return 110.;},saw);ResynthOptions o;o.frames=8;
    auto t0=clock::now();auto r=resynthesize(x,Rate,o);double ms=std::chrono::duration<double,std::milli>(clock::now()-t0).count();
    CHECK(std::abs(cents(110,r.medianHz))<1,"steady median "<<r.medianHz);
    CHECK(r.note.rfind("A2 - 110.0 HZ - STABLE",0)==0,"note "<<r.note);
    CHECK(r.frames==8&&r.length==2048,"shape");
    int H=int(.45*Rate/110);auto ref=reference(2048,H,saw);double worst=-1e9;
    for(int f=0;f<8;++f)worst=std::max(worst,errorDb(&r.samples[size_t(f)*2048],ref));
    CHECK(worst<-60,"steady saw error "<<worst<<" dB");
    CHECK(r.interpolated.empty(),"no interpolated frames");
    std::cout<<"steady: "<<r.note<<", worst "<<worst<<" dB, "<<ms<<" ms; "<<r.details<<"\n";}
  // 2. Vibrato ±50 cents at 5 Hz around A3.
  {auto hz=[](double t){return 220*std::exp2(50/1200.*std::sin(Tau*5*t));};auto x=tone(2,hz,saw);ResynthOptions o;o.frames=32;
    auto r=resynthesize(x,Rate,o);double worst=-1e9;
    for(int f=0;f<32;++f){int H=std::min(1023,int(.45*Rate/hz(0)*std::exp2(-50/1200.)));int Hm=int(.45*Rate/(220*std::exp2(50/1200.)));auto ref=reference(2048,Hm,saw);worst=std::max(worst,errorDb(&r.samples[size_t(f)*2048],ref,Hm));(void)H;}
    CHECK(worst<-40,"vibrato error "<<worst<<" dB");
    CHECK(r.note.find("VARIES")!=std::string::npos,"vibrato note "<<r.note);
    // Track accuracy on voiced hops away from the ends.
    double maxErr=0;for(size_t h=10;h+10<r.track.hz.size();++h)maxErr=std::max(maxErr,std::abs(cents(hz(r.track.times[h]),r.track.hz[h])));
    CHECK(maxErr<5,"vibrato track error "<<maxErr<<" cents");
    std::cout<<"vibrato: "<<r.note<<", worst "<<worst<<" dB, track "<<maxErr<<" cents\n";}
  // 3. Glide 98 -> 147 Hz.
  {auto hz=[](double t){return 98*std::pow(147./98,t/1.5);};auto x=tone(1.5,hz,saw);ResynthOptions o;o.frames=16;
    auto r=resynthesize(x,Rate,o);double worst=-1e9;int Hm=int(.45*Rate/147);auto ref=reference(2048,Hm,saw);
    for(int f=0;f<16;++f)worst=std::max(worst,errorDb(&r.samples[size_t(f)*2048],ref,Hm));
    CHECK(worst<-40,"glide error "<<worst<<" dB");
    CHECK(r.note.find("GLIDES")!=std::string::npos,"glide note "<<r.note);
    double maxErr=0;for(size_t h=10;h+10<r.track.hz.size();++h)maxErr=std::max(maxErr,std::abs(cents(hz(r.track.times[h]),r.track.hz[h])));
    CHECK(maxErr<5,"glide track error "<<maxErr<<" cents");
    std::cout<<"glide: "<<r.note<<", worst "<<worst<<" dB, track "<<maxErr<<" cents\n";}
  // 4. Weak fundamental, strong 2nd harmonic: no octave error.
  {auto w=[](int k){return k==1?.1:k==2?1.:k==3?.5:k==4?.3:0.;};auto x=tone(1,[](double){return 150.;},w);ResynthOptions o;o.frames=4;
    auto r=resynthesize(x,Rate,o);CHECK(std::abs(cents(150,r.medianHz))<5,"weak fundamental "<<r.medianHz);
    auto ref=reference(2048,4,w);double worst=-1e9;for(int f=0;f<4;++f)worst=std::max(worst,errorDb(&r.samples[size_t(f)*2048],ref));
    CHECK(worst<-60,"weak fundamental error "<<worst);}
  // 5. Low pitch 30 Hz and high pitch 1500 Hz.
  for(double f0:{30.,1500.}){auto x=tone(1.5,[f0](double){return f0;},saw);ResynthOptions o;o.frames=4;auto r=resynthesize(x,Rate,o);
    CHECK(std::abs(cents(f0,r.medianHz))<5,"pitch "<<f0<<" -> "<<r.medianHz);
    auto ref=reference(2048,std::min(1023,int(.45*Rate/f0)),saw);double worst=-1e9;for(int f=0;f<4;++f)worst=std::max(worst,errorDb(&r.samples[size_t(f)*2048],ref));
    CHECK(worst<-50,"pitch "<<f0<<" error "<<worst);std::cout<<f0<<" Hz: "<<r.note<<" worst "<<worst<<" dB\n";}
  // 6. Noise gap in the middle: frames interpolated and reported.
  {auto x=tone(1.5,[](double){return 196.;},saw);std::mt19937 g(7);std::normal_distribution<float>n(0,.2f);
    for(size_t i=size_t(.5*Rate);i<size_t(1.0*Rate);++i)x[i]=n(g);
    ResynthOptions o;o.frames=15;o.regionStart=0;o.regionEnd=1.5;auto r=resynthesize(x,Rate,o);
    CHECK(!r.interpolated.empty()&&r.interpolated.size()<=7,"gap interpolated "<<r.interpolated.size());
    CHECK(r.details.find("interpolated")!=std::string::npos,"gap details "<<r.details);
    auto ref=reference(2048,int(.45*Rate/196),saw);double worst=-1e9;for(int f=0;f<15;++f)worst=std::max(worst,errorDb(&r.samples[size_t(f)*2048],ref));
    CHECK(worst<-40,"gap frames clean "<<worst);std::cout<<"gap: "<<r.details<<"\n";}
  // 7. Leading and trailing silence are skipped by the default region.
  {auto x=tone(1,[](double){return 110.;},saw);std::vector<float>y(size_t(.4*Rate),0.f);y.insert(y.end(),x.begin(),x.end());y.resize(y.size()+size_t(.4*Rate),0.f);
    auto r=resynthesize(y,Rate,ResynthOptions{});CHECK(r.regionStart>.38&&r.regionStart<.45&&r.regionEnd>1.35&&r.regionEnd<1.42,"region "<<r.regionStart<<".."<<r.regionEnd);}
  // 8. Alignment: weak fundamental with drifting harmonic phase (a phasey source) stays aligned frame to frame.
  {auto x=tone(2,[](double){return 130.;},[](int k){return 1.0/(k*k);});ResynthOptions o;o.frames=64;o.phase=PhaseMode::Off;
    auto off=resynthesize(x,Rate,o);o.phase=PhaseMode::Align;auto al=resynthesize(x,Rate,o);
    auto corr=[](const float*a,const float*b){double ab=0,aa=0,bb=0;for(int i=0;i<2048;++i){ab+=a[i]*b[i];aa+=a[i]*a[i];bb+=b[i]*b[i];}return ab/std::sqrt(aa*bb);};
    double worstOff=1,worstAl=1;for(int f=1;f<64;++f){worstOff=std::min(worstOff,corr(&off.samples[size_t(f-1)*2048],&off.samples[size_t(f)*2048]));worstAl=std::min(worstAl,corr(&al.samples[size_t(f-1)*2048],&al.samples[size_t(f)*2048]));}
    CHECK(worstAl>.9999,"aligned neighbours "<<worstAl);CHECK(worstAl>worstOff,"align beats off "<<worstOff);
    std::cout<<"alignment: off "<<worstOff<<", align "<<worstAl<<"\n";}
  // 9. Lock mode: median and a given frequency 5 cents off.
  {auto x=tone(1,[](double){return 110.3;},saw);ResynthOptions o;o.frames=8;o.pitch=PitchMode::Lock;
    for(double lock:{0.,110.}){o.lockHz=lock;auto r=resynthesize(x,Rate,o);auto ref=reference(2048,int(.45*Rate/110.3),saw);double worst=-1e9;
      for(int f=0;f<8;++f)worst=std::max(worst,errorDb(&r.samples[size_t(f)*2048],ref));CHECK(worst<-55,"lock "<<lock<<" error "<<worst);
      CHECK(r.note.find("LOCKED")!=std::string::npos,"lock note");}}
  // 10. Averaging 4 cycles on a noisy steady tone improves the error.
  {auto x=tone(1.5,[](double){return 220.;},saw);std::mt19937 g(3);std::normal_distribution<float>n(0,.02f);for(auto&v:x)v+=n(g);
    ResynthOptions o;o.frames=8;auto one=resynthesize(x,Rate,o);o.average=4;auto four=resynthesize(x,Rate,o);auto ref=reference(2048,int(.45*Rate/220),saw);
    double e1=0,e4=0;for(int f=0;f<8;++f){e1+=errorDb(&one.samples[size_t(f)*2048],ref)/8;e4+=errorDb(&four.samples[size_t(f)*2048],ref)/8;}
    CHECK(e4<e1-4,"averaging "<<e1<<" -> "<<e4);std::cout<<"averaging: "<<e1<<" -> "<<e4<<" dB\n";}
  // 11. Level: clipping source is fitted; Flatten equalizes a decay.
  {auto x=tone(1,[](double){return 110.;},saw,1.2);auto r=resynthesize(x,Rate,ResynthOptions{});float peak=0;for(float v:r.samples)peak=std::max(peak,std::abs(v));
    CHECK(r.peakFitted&&peak<=1.0001f,"peak fit");
    auto y=tone(1.5,[](double){return 110.;},saw);for(size_t i=0;i<y.size();++i)y[i]*=float(std::exp(-2.0*i/Rate));
    ResynthOptions o;o.frames=8;o.level=LevelMode::Flatten;auto f=resynthesize(y,Rate,o);float lo=9,hi=0;
    for(int k=0;k<8;++k){float p=0;for(int i=0;i<2048;++i)p=std::max(p,std::abs(f.samples[size_t(k)*2048+i]));lo=std::min(lo,p);hi=std::max(hi,p);}
    CHECK(hi-lo<1e-4,"flatten");
    o.level=LevelMode::Source;auto s=resynthesize(y,Rate,o);float p0=0,p7=0;for(int i=0;i<2048;++i){p0=std::max(p0,std::abs(s.samples[i]));p7=std::max(p7,std::abs(s.samples[7*2048+i]));}
    CHECK(p7<p0*.25,"source keeps the decay");}
  // 12. Unpitched and silent input are refused with a reason.
  {std::vector<float>n(48000);std::mt19937 g(1);std::normal_distribution<float>d(0,.3f);for(auto&v:n)v=d(g);
    bool threw=false;try{resynthesize(n,Rate,ResynthOptions{});}catch(const std::runtime_error&e){threw=std::string(e.what()).find("No clear pitch")!=std::string::npos;}
    CHECK(threw,"noise refused");
    threw=false;try{resynthesize(std::vector<float>(48000,0.f),Rate,ResynthOptions{});}catch(const std::runtime_error&){threw=true;}CHECK(threw,"silence refused");
    threw=false;try{resynthesize(std::vector<float>(100,0.f),Rate,ResynthOptions{});}catch(const std::runtime_error&e){threw=std::string(e.what()).find("too short")!=std::string::npos;}CHECK(threw,"short refused");}
  // 13. Cancel.
  {auto x=tone(1,[](double){return 110.;},saw);std::atomic<bool>cancel{true};ResynthControl c;c.cancel=&cancel;bool threw=false;
    try{resynthesize(x,Rate,ResynthOptions{},c);}catch(const std::runtime_error&e){threw=std::string(e.what())=="Cancelled";}CHECK(threw,"cancel");}
  // 14. 44.1 kHz and 96 kHz sources.
  for(double rate:{44100.,96000.}){auto x=tone(1,[](double){return 261.63;},saw,.5,rate);ResynthOptions o;o.frames=4;auto r=resynthesize(x,rate,o);
    CHECK(std::abs(cents(261.63,r.medianHz))<2,"rate "<<rate<<" pitch "<<r.medianHz);CHECK(r.note.rfind("C4",0)==0,"C4 note "<<r.note);
    auto ref=reference(2048,int(.45*rate/261.63),saw);double worst=-1e9;for(int f=0;f<4;++f)worst=std::max(worst,errorDb(&r.samples[size_t(f)*2048],ref));CHECK(worst<-55,"rate "<<rate<<" error "<<worst);}
  // 15. Octave buttons.
  {auto x=tone(1,[](double){return 220.;},saw);ResynthOptions o;o.frames=2;o.octave=.5;auto r=resynthesize(x,Rate,o);CHECK(std::abs(cents(110,r.medianHz))<2,"octave down "<<r.medianHz);}
  // 16. Waveform morph midpoint keeps power.
  {std::vector<xs::table::convert::Complex>a(8),b(8);a[1]=1;b[1]=std::polar(1.,3.0);auto m=resynth::morphSpectrum(a,b,.5);CHECK(std::abs(std::abs(m[1])-1)<1e-12,"morph magnitude");}
  // 17. Long recording performance (20 s at 48 kHz, 64 frames).
  {auto x=tone(20,[](double t){return 110*std::exp2(.3*std::sin(t));},[](int k){return k<=20?1.0/k:0.;});auto t0=clock::now();auto r=resynthesize(x,Rate,ResynthOptions{});
    double s=std::chrono::duration<double>(clock::now()-t0).count();CHECK(s<10,"20 s file took "<<s<<" s");std::cout<<"20 s file: "<<s<<" s, "<<r.note<<"\n";}
  std::cout<<passes<<" passed, "<<failures<<" failed\n";return failures?1:0;
}
