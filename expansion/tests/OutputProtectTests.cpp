// GPL-2.0-or-later. Core engineering checks; no product/default/state decision.
#include "OutputProtect.h"
#include <memory>
#include <iostream>
#include <stdexcept>
#include <cstdlib>
static bool rendering=false;static size_t allocations=0;
void* operator new(size_t n){if(rendering)++allocations;if(void*p=std::malloc(n))return p;throw std::bad_alloc();}
void operator delete(void*p)noexcept{std::free(p);}
void operator delete(void*p,size_t)noexcept{std::free(p);}
int main(){try{auto p=std::make_unique<xs::protect::Engine>();int cases=0;
 for(int sr:{44100,48000,96000,192000})for(bool linear:{false,true}){
  p->prepare(sr,1,20,-1,linear);int delay=p->latency;rendering=true;
  for(int i=0;i<sr;++i){float x=float(.1*std::sin(i*.13)),l,r;p->sample(x,-x,l,r);float expected=i>=delay?float(.1*std::sin((i-delay)*.13)):0;if(l!=expected||r!=-expected)throw std::runtime_error("quiet identity/delay");}
  rendering=false;if(allocations)throw std::runtime_error("render allocation");
  for(int mode=0;mode<3;++mode){p->reset();for(int i=0;i<sr/10;++i){float x=float((i%11-5)*.6),l,r;p->sample(x,-x,l,r,mode==1,mode!=0);if(!std::isfinite(l)||r!=-l)throw std::runtime_error("stereo/finite");if(mode==0&&l!=x)throw std::runtime_error("raw OFF");if(mode==1&&i>delay+4&&std::abs(l)>p->ceiling+1e-6)throw std::runtime_error("sample ceiling");}}
  // OFF must retain unity audio while keeping the prediction history warm.
  p->reset();auto always=std::make_unique<xs::protect::Engine>();always->prepare(sr,1,20,-1,linear);
  rendering=true;
  for(int i=0;i<sr/5;++i){float x=float(2.3*std::sin(i*.17)),l,r,a,b;bool enabled=(i/137)%2;
   p->sample(x,-x,l,r,enabled);always->sample(x,-x,a,b);
   if(p->gain!=always->gain)throw std::runtime_error("live detector not warm");
   if(enabled&&p->switchMix==1&&(l!=a||r!=b))throw std::runtime_error("settled ON not exact");
   if(!enabled&&p->switchMix==0){float expected=i>=delay?float(2.3*std::sin((i-delay)*.17)):0;if(l!=expected||r!=-expected)throw std::runtime_error("settled delayed OFF not exact");}
  }
  rendering=false;if(allocations)throw std::runtime_error("live toggle allocation");
  // Constant overload isolates the switching envelope from waveform slope.
  p->reset();float l=0,r=0;
  for(int i=0;i<sr/10;++i)p->sample(4,-4,l,r,true);
  for(bool enabled:{false,true}){double before=l,previous=l,firstStep=0,maxStep=0;int duration=p->switchSamples;
   for(int i=0;i<duration+8;++i){p->sample(4,-4,l,r,enabled);double step=std::abs(double(l)-previous);if(!i)firstStep=step;maxStep=std::max(maxStep,step);previous=l;if(r!=-l)throw std::runtime_error("toggle stereo link");}
   if(firstStep>std::abs(double(l)-before)*.002||maxStep>std::abs(double(l)-before)*1.6/duration)throw std::runtime_error("toggle discontinuity");
   if(p->switchRemaining||p->switchMix!=(enabled?1.:0.))throw std::runtime_error("toggle not settled in2ms");
  }
  // Ring indices must not narrow before subtraction in a long-running session.
  p->reset();always->reset();p->clock=int64_t(1)<<31;
  for(int i=0;i<4096;++i){float x=float(2*std::sin(i*.17)),a,b;
   p->sample(x,-x,l,r);always->sample(x,-x,a,b);
   if(l!=a||r!=b)throw std::runtime_error("long-session ring index");
  }
  ++cases;
 }
 std::cout<<"PASS "<<cases<<" rate/recovery groups; exact quiet latency, raw OFF, linked ceiling, reset, no render allocation\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
