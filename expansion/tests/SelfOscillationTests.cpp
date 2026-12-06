// GPL-2.0-or-later. Approved A production resonance, independent signal tests.
#include "FilterAuditSupport.h"
#include <iostream>
#include <cstdlib>
#include <cstring>
static bool watch=false;static unsigned allocations=0,frees=0;
void*operator new(size_t n){if(watch)++allocations;if(auto*p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void*operator new[](size_t n){return ::operator new(n);}void operator delete(void*p)noexcept{if(watch&&p)++frees;std::free(p);}
void operator delete[](void*p)noexcept{::operator delete(p);}void operator delete(void*p,size_t)noexcept{::operator delete(p);}void operator delete[](void*p,size_t)noexcept{::operator delete(p);}
using P=xs::DspValidationProbe;using V=P::Voice;using filterAudit::check;
static void tones(){
 auto e=std::make_unique<xs::Engine>();unsigned cases=0;
 for(int sr:{44100,48000,96000,192000})for(int mode=0;mode<4;++mode)for(int m:{1,2})for(float hz:{100.f,440.f,5000.f}){
  V v;P::configure(v,hz,1,float(sr),mode,m,0);double first=0,last=0,energy=0,previousEnergy=0;int crossings=0;float prior=0;
  for(int i=0;i<6*sr;++i){float y=P::sample(*e,v,i==0?.01f:0,0);check(std::isfinite(y)&&P::finite(v),"Self-oscillator nonfinite");
   if(i>=5*sr){energy+=double(y)*y;if(prior<0&&y>=0){double at=i-1-double(prior)/(y-prior);if(!crossings)first=at;last=at;++crossings;}}
   else if(i>=4*sr)previousEnergy+=double(y)*y;prior=y;
  }
  double rms=std::sqrt(energy/sr),previous=std::sqrt(previousEnergy/sr);check(std::abs(rms/previous-1)<.003,"Sustained level drifts");
  if(mode!=3){check(rms>.24&&rms<.255,"Sustained level outside approved reference");double frequency=(crossings-1)*sr/(last-first);check(std::abs(1200*std::log2(frequency/hz))<.5,"Self-oscillator detuned");}
  else check(rms<.011,"NOTCH must retain fundamental rejection");++cases;
 }
 std::cout<<"PASS "<<cases<<" production sustained-tone pitch/level/mode/rate tests\n";
}
static void parity(){
 auto e=std::make_unique<xs::Engine>();uint32_t seed=42;auto random=[&](){seed=1664525*seed+1013904223;return float(seed>>8)/16777216.f;};unsigned checks=0;
 for(int m:{1,2})for(int mode=0;mode<4;++mode)for(float res:{0.f,.5f,.9f}){
  V a,b;P::configure(a,1000,res,48000,mode,m,0);P::configure(b,1000,res,48000,mode,m,filterAudit::Tpt);
  b.highG=xs::highcut::calibrated(1000,48000,b.damping,mode,m);
  for(int i=0;i<4096;++i){float input=random()-.5f;float x=P::sample(*e,a,input,0),y=P::sample(*e,b,input,filterAudit::Tpt);
   check(x==y&&!std::memcmp(a.highFilter,b.highFilter,sizeof(a.highFilter)),"Lower-range sound changed");++checks;}
 }
 for(int n=0;n<2048;++n){V note;note.highG=.001f+31*random();note.damping=-.04f+.2f*random();note.resonanceStrength=random();note.types.reset(n%4);note.slope.reset(n%2);
  V a[4],b[4];V*ptr[4];float inputs[4],actual[4];for(int k=0;k<4;++k){a[k].types.reset(n%4);a[k].slope.reset(n%2);for(float&s:a[k].highFilter)s=2*random()-1;b[k]=a[k];ptr[k]=&b[k];inputs[k]=2*random()-1;}
  P::lanes(ptr,note,inputs,actual);
  for(int k=0;k<4;++k){float expected=P::sharedSample(*e,a[k],note,inputs[k]);check(expected==actual[k]&&!std::memcmp(a[k].highFilter,b[k].highFilter,sizeof(a[k].highFilter)),"Production scalar/SSE2 mismatch");}
 }
 std::cout<<"PASS "<<checks<<" exact lower-range samples and histories\n";
}
static void lifecycle(){
 for(int sr:{44100,48000,96000,192000}){
  auto e=std::make_unique<xs::Engine>();e->state=xs::defaults();e->state[xs::VoiceMode]=1;e->state[xs::Voices]=1;e->state[xs::Unison]=1;e->state[22]=1;e->state[21]=.02;e->state[28]=1;e->reset(sr);e->next();
  watch=true;for(int n=0;n<20;++n)e->note(36+n,true,.5f,n);
  for(int i=0;i<16384;++i){if(i%1024==0){e->set(22,(i/1024)%2?1:.9);e->set(21,(i/1024)%2?.02:.2);}
   if(i==2048)e->set(xs::Unison,0);if(i==4096)e->set(xs::Unison,1);if(i==6144)e->set(28,0);if(i==8192)e->set(xs::FilterType,3./3.);if(i==10240)e->set(xs::FilterType,0);if(i==12288)for(int n=0;n<20;++n)e->note(36+n,false,0,n);
   check(std::isfinite(e->next())&&std::isfinite(e->outputRight())&&!P::faults(*e),"Oscillation lifecycle fault");}
  watch=false;check(!allocations&&!frees,"Render allocation/free");
 }
 std::cout<<"PASS high-resonance dense stealing, live Unison, slope/type/resonance/cutoff automation and release; no render allocation/free\n";
}
int main(){try{_mm_setcsr(_mm_getcsr()|0x8040);tones();parity();lifecycle();return 0;}catch(const std::exception&e){watch=false;std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
