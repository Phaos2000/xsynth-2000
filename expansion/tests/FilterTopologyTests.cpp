// GPL-2.0-or-later. Guards measured production architecture, not a new filter law.
#include "FilterAuditSupport.h"
#include "ProductIdentity.h"
#include <cstdlib>
#include <iostream>
#include <xmmintrin.h>
#include <complex>
static bool watch=false;static size_t allocs=0,frees=0;
void*operator new(size_t n){if(watch)++allocs;if(auto*p=std::malloc(n?n:1))return p;throw std::bad_alloc();}void*operator new[](size_t n){return ::operator new(n);}void operator delete(void*p)noexcept{if(watch&&p)++frees;std::free(p);}void operator delete[](void*p)noexcept{::operator delete(p);}void operator delete(void*p,size_t)noexcept{::operator delete(p);}void operator delete[](void*p,size_t)noexcept{::operator delete(p);}
using P=xs::DspValidationProbe;using V=P::Voice;using filterAudit::check;
static void endpoints(){
 static_assert(xs::hostId(21)==0x1015&&xs::hostId(22)==0x1016&&xs::PreDualCount==176&&xs::PreDistortionCount==196&&xs::PreVoicesCount==200&&xs::PreAuditCount==201&&xs::PreMorphCount==235,"filter IDs/count changed");
 auto e=std::make_unique<xs::Engine>();int cases=0;
 for(int sr:{44100,48000,96000,192000})for(int type=0;type<4;++type)for(int stages:{1,2})for(float res:{0.f,.5f,.9f})for(float f:{100.f,1000.f,float(sr)*.49f}){
  V a,b;P::configure(a,f,res,sr,type,stages,0);P::configure(b,f,res,sr,type,stages,2);
  double ratio=filterAudit::ratio(a.damping,stages);
  float base=xs::highcut::coefficient(f,float(sr));
  b.highG=type==0?base/float(ratio):type==1?base*float(ratio):base;
  for(int i=0;i<8192;++i){float input=i?0:.01f,x=P::sample(*e,a,input,0),y=P::sample(*e,b,input,2);check(std::isfinite(x)&&P::finite(a)&&std::abs(x-y)<2.e-6f,"Production/calibrated reference mismatch or nonfinite");}++cases;
 }
 for(int slope:{1,2}){V a;P::configure(a,0,0,48000,0,slope,0);for(int i=0;i<4096;++i)check(P::sample(*e,a,float(i%2?1:-1),0)==0,"LP zero cutoff leaks dry input");}
 V a,b;P::configure(a,50,0,48000,0,1,0);P::configure(b,50,0,48000,0,2,0);double ea=0,eb=0;
 for(int i=0;i<48000;++i){float input=i%4==1?1:i%4==3?-1:0;float x=P::sample(*e,a,input,0),y=P::sample(*e,b,input,0);if(i>24000){ea+=x*x;eb+=y*y;}}check(std::sqrt(ea/12000)<1.e-3&&std::sqrt(eb/12000)<1.e-5,"High-frequency LP dry leak");
 std::cout<<"PASS "<<cases<<" calibrated TPT/reference cases; zero-cutoff and 12kHz dry-leak probes\n";
}
static void cascade(){
 auto e=std::make_unique<xs::Engine>();
 for(float f:{1000.f,4800.f,15000.f}){V both,one,two;P::configure(both,f,.5,48000,0,2,0);P::configure(one,f,.5,48000,0,1,0);P::configure(two,f,.5,48000,0,1,0);one.highG=two.highG=both.highG;double difference=0;
  for(int i=0;i<4096;++i){float input=i==0?.1f:0;float a=P::sample(*e,both,input,0),b=P::sample(*e,two,P::sample(*e,one,input,0),0);difference=std::max(difference,double(std::abs(a-b)));}
  check(difference<2.e-7,"TPT cascade differs from two same-coefficient stages");
 }
 // Actual control mapping uses note-relative historical multiplier, not GUI Hz.
 for(int sr:{44100,48000,96000})for(int note:{36,48,69,93})for(float kt:{0.f,.5f,1.f}){e->reset(sr);P::mapping(*e,note,kt,.5);float hz=440*std::exp2((note-69)/12.f);float expected=std::min(.49f*sr,440*std::pow(hz/440,kt)*25);check(std::abs(P::request(*e)-expected)<.003f,"Keytrack coefficient target mismatch");}
 // Matrix log cutoff scaling and direct multiplicative LFO/additive EG depths.
 e->state=xs::defaults();e->state[xs::VoiceMode]=1;e->state[xs::Keytrack]=0;e->state[21]=.1;e->reset(48000);P::prepare(*e);V v;v.hz=v.targetHz=440;v.tracking=0;v.tune=1;v.lfoFilter=.5;v.egFilter[0]=5;v.egFilter[1]=10;std::array<float,xs::DestinationCount>d{};d[8]=.25;P::controlOnce(*e,v,.5,.2,.3,d);check(std::abs(v.cachedCutoff-9900)<.01,"Direct/matrix filter equation changed");
 std::cout<<"PASS same-coefficient TPT cascades, keytrack and depth equations\n";
}
static void calibration(){
 using C=std::complex<double>;int cases=0;
 auto response=[](double f,double sr,double g,double d,int type,int m){C z(0,std::tan(xs::Pi*f/sr)/g),den=1.+d*z+z*z;C h=type==0?1./den:type==1?z*z/den:type==2?z/den:(1.+z*z)/den;return m==2?h*h:h;};
 auto engine=std::make_unique<xs::Engine>();
 for(int sr:{44100,48000,96000,192000})for(int type=0;type<4;++type)for(int m:{1,2})for(float res:{0.f,.5f,.9f}){
  float previous=0;
  for(float f:{20.f,100.f,1000.f,float(sr)*.08f,float(sr)*.1f,float(sr)*.12f,float(sr)*.49f}){
   V v;P::configure(v,f,res,float(sr),type,m,0);check(v.highG>previous,"Nonmonotonic calibrated coefficient");previous=v.highG;
   if(type<2)check(std::abs(std::norm(response(f,sr,v.highG,v.damping,type,m))-.5)<2.e-4,"LP/HP aggregate half-power calibration");
   else {double center=sr/xs::Pi*std::atan(double(v.highG));check(std::abs(center/f-1)<2.e-5,"BP/NOTCH center mapping");auto h=response(center,sr,v.highG,v.damping,type,m);if(type==3)check(std::abs(h)<1.e-8,"NOTCH center zero");else check(std::abs(h)>=std::abs(response(center*.99,sr,v.highG,v.damping,type,m))&&std::abs(h)>=std::abs(response(std::min(sr*.49999,center*1.01),sr,v.highG,v.damping,type,m)),"BP center peak");}
   ++cases;
  }
 }
 // Prepare the REAL note controller, not only the offline coefficient helper.
 for(int type=0;type<4;++type)for(int m:{1,2})for(float res:{0.f,.5f,.9f}){
  auto&e=*engine;e.state=xs::defaults();e.state[xs::VoiceMode]=1;e.state[xs::Keytrack]=0;e.state[21]=.2;e.state[22]=res;e.reset(48000);P::prepare(e);
  V v;v.types.reset(type);v.slope.reset(m-1);v.hz=v.targetHz=440;v.tracking=0;v.tune=1;std::array<float,xs::DestinationCount>d{};P::controlOnce(e,v,0,0,0,d);
  float expected=xs::highcut::productionCoefficient(4400,48000,float(xs::physical(22,res)),type,m);
  check(std::abs(v.cachedHighCoefficient-expected)<2.e-6,"Real control target calibration");
  for(int i=0;i<8;++i)P::advanceCoefficients(v);check(std::abs(v.highG-expected)<2.e-6,"Eight-sample coefficient smoothing changed");
  // A resonance-only edit must invalidate calibration even at a fixed cutoff.
  d[9]=.4;P::controlOnce(e,v,0,0,0,d);float damping=std::clamp(float(xs::physical(22,res))-.6f,.005f,2.f);
  check(std::abs(v.cachedHighCoefficient-xs::highcut::productionCoefficient(4400,48000,damping,type,m))<2.e-6,"Resonance cache invalidation");
 }
 std::cout<<"PASS "<<cases<<" calibrated mode/slope/rate/resonance features, monotonic movement, real note targets, smoothing and cache invalidation\n";
}
static void render(){
 for(int sr:{44100,48000,96000})for(int u:{0,3}){auto e=std::make_unique<xs::Engine>();e->state=xs::defaults();e->state[xs::VoiceMode]=1;e->state[xs::Voices]=1;e->state[xs::Unison]=u/3.;e->state[xs::Keytrack]=0;e->state[21]=.2;e->state[22]=.5;e->state[6]=.2;e->state[28]=1;e->reset(sr);e->next();int notes=128/xs::UnisonCounts[u];watch=true;for(int n=0;n<notes;++n)e->note(36+n%48,true,.7f,n);
  for(int i=0;i<8192;++i){if(i==2048)e->set(21,.3);if(i==4096)e->set(xs::FilterType,1);if(i==6144)e->set(28,0);float x=e->next();check(std::isfinite(x)&&std::isfinite(e->outputRight())&&!P::faults(*e),"Dense real engine filter fault");}watch=false;check(!allocs&&!frees,"Render allocation/free");}
 std::cout<<"PASS 128-member dense U1/U8 filter/LFO/type/slope automation at three rates; zero render allocations/frees\n";
}
int main(){try{_mm_setcsr(_mm_getcsr()|0x8040);endpoints();cascade();calibration();render();return 0;}catch(const std::exception&e){watch=false;std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
