// GPL-2.0-or-later. Exact prepared-HOLD clocks/indices versus original scalar Head.
#include "Core.h"
#include "TableHoldBatch.h"
#include <iostream>
#include <stdexcept>
void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
bool same(float a,float b){return std::memcmp(&a,&b,4)==0;}
uint32_t seed=0x26102111;float unit(){seed=1664525u*seed+1013904223u;return (seed>>8)*(1.f/16777216);}
template<int N>size_t test(){
 using namespace xs;size_t comparisons=0;
 std::vector<float>pcm(128*7);for(int f=0;f<7;++f)for(int i=0;i<128;++i)pcm[f*128+i]=float(.43*std::sin(2*Pi*i/128)+f*.045*std::sin(14*Pi*i/128));
 auto owner=table::prepareUser(std::move(pcm),128,7,"ORIGINAL PREPARED HOLD FIXTURE");auto data=owner->playback;
 for(int morph=0;morph<2;++morph)for(int root:{1,3,37}){
  data.rootBin=root;table::Selection selection;selection.source=2;selection.data=&data;selection.sample=table::Sample::Hold;selection.frame=table::Frame(morph);selection.gain=.731f;
  table::Oscillator::Head vector[N],reference[N],*v[N];
  for(int lane=0;lane<N;++lane){vector[lane].assign(selection);for(double&phase:vector[lane].phase)phase=unit();reference[lane]=vector[lane];v[lane]=&vector[lane];}
  for(int run=0;run<4096;++run){
   alignas(16)float hz[4]{},vo[4]{};double sr=run%4==0?44100:run%4==1?48000:run%4==2?96000:192000;float position=run%13?unit():2*unit()-.5f;bool silent=run%17==0;
   for(int lane=0;lane<N;++lane){hz[lane]=run%2?(unit()-.5f)*240000:unit()*4000;if(run%7==0)hz[lane]=0;if(run%19==0)hz[lane]=-0.f;
    if(run%31==0){vector[lane].assign(selection);reference[lane].assign(selection);}
    if(run%11==0){const double edge[]={0,std::nextafter(1.,0.),.5,1.,-1.,-0.};for(int path=0;path<4;++path)vector[lane].phase[path]=reference[lane].phase[path]=edge[(run+lane+path)%6];}
   }
   auto vp=table::HoldBatch::prepare<N>(v,_mm_load_ps(hz),position,sr);
   for(int path:{1,3}){bool vw[N]{};_mm_store_ps(vo,table::HoldBatch::readCycle<N>(vp,path,vw,silent));
    for(int lane=0;lane<N;++lane){bool rw=false;auto expected=reference[lane].read(path,hz[lane],0,position,.5f,sr,rw,[](float,float,int,float,int){return 0.f;},silent);
     check(same(expected,vo[lane]),"HOLD batch sample differs");
     check(vw[lane]==rw,"wrapped flag differs");
     for(auto*actual:{&vector[lane]}){const auto&r=reference[lane];check(std::memcmp(actual->phase.data(),r.phase.data(),sizeof r.phase)==0,"phase history differs");check(same(actual->lastPosition,r.lastPosition),"frame position cache differs");check(actual->frames.a==r.frames.a&&actual->frames.b==r.frames.b&&same(actual->frames.blend,r.frames.blend),"frame plan differs");check(std::memcmp(&actual->cycleHz,&r.cycleHz,sizeof(double))==0&&std::memcmp(&actual->increment,&r.increment,sizeof(double))==0&&std::memcmp(&actual->lastRootHz,&r.lastRootHz,sizeof(double))==0&&std::memcmp(&actual->lastClockSr,&r.lastClockSr,sizeof(double))==0,"clock cache differs");}
     ++comparisons;
    }
   }
  }
 }
 return comparisons;
}
int main(){try{_mm_setcsr(_mm_getcsr()|0x8040);size_t count=test<3>()+test<4>();std::cout<<"PASS "<<count<<" HOLD batch lanes exact to scalar Head: samples, phases, wraps, frame/clock caches, four rates, roots1/3/37, STEP/MORPH, negative/large/zero frequencies, edge phases, reset and silent reads\n";return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
