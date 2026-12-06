// GPL-2.0-or-later. Outgoing lanes versus independent full-trajectory retirement.
#ifndef XSYNTH_ENGINE_HEADER
#define XSYNTH_ENGINE_HEADER "Core.h"
#endif
#include XSYNTH_ENGINE_HEADER
#include <memory>
#include <iostream>
#include <xmmintrin.h>
static void check(bool v,const char*m){if(!v)throw std::runtime_error(m);}
namespace xs {struct DspValidationProbe {
 static void run(){uint64_t frames=0,retiring=0,lanes=0;
  table::Document docs[2];for(int k=0;k<2;++k){std::vector<float>pcm(128*4);for(int f=0;f<4;++f)for(int i=0;i<128;++i)pcm[f*128+i]=float(.5*std::sin(2*Pi*i/128)+.04*f*std::sin((k?6:4)*Pi*i/128));docs[k].slots[0]=table::prepareUser(std::move(pcm),128,4,"ORIGINAL RETIREMENT FIXTURE");}
  for(int rate:{44100,48000,96000,192000})for(int u:{2,3})for(int scene=0;scene<6;++scene){auto a=std::make_unique<Engine>(),b=std::make_unique<Engine>();
   for(auto*e:{a.get(),b.get()}){e->setAssets(&table::factoryBank(),&docs[0],0);e->state=defaults();e->state[VoiceMode]=1;e->state[Voices]=(u==2?2:3)/5.;e->state[Unison]=u/3.;e->state[Width]=1;e->state[Detune]=.3;e->state[12]=.85;e->state[9]=.03;e->state[Curve1]=(scene%3)/2.;if(scene>=2)for(int o=0;o<2;++o){e->state[oscParam(o,0)]=scene%2?.5:1;e->state[oscParam(o,4)]=(scene%3)/2.;}if(scene==1)e->state[Engine1]=e->state[Engine2]=1;e->reset(rate);}
   b->retirementLanesEnabled=false;
#ifdef XSYNTH_SCAN_EXPERIMENT
   b->scanBoundsEnabled=false;
#endif
   for(int frame=0;frame<24000;++frame){for(auto*e:{a.get(),b.get()}){
    if(frame==0||frame>=2048&&frame%257==0)e->note(48+(frame/257)%20,true,.7f,frame/257);
    if(frame>=2050&&frame%257==70)e->note(48+((frame-70)/257)%20,false,0,(frame-70)/257);
    if(frame%1024==0){e->set(21,.2+.7*((frame/1024)%5)/4.);e->set(22,.6*((frame/1024)%3)/2.);e->set(Width,(frame/1024)%2);}
    if(frame==7000)e->set(24,.8);if(frame==10000)e->setAssets(&table::factoryBank(),&docs[1],1);if(frame==12000)e->set(Sustain,1);if(frame==14000)e->set(Sustain,0);
    if(frame==16000)e->set(Unison,1./3.);if(frame==19000)e->set(Unison,1);
    e->next();
   }
   check(std::memcmp(&a->preOutputLeft,&b->preOutputLeft,4)==0&&std::memcmp(&a->preOutputRight,&b->preOutputRight,4)==0,"Outgoing lanes changed audio");
   check(a->steals==b->steals&&a->retireOverflows==b->retireOverflows&&a->numericalFaults==b->numericalFaults,"Outgoing lanes changed allocator/fault policy");
   for(size_t r=0;r<a->retirePool.size();++r){const auto&x=a->retirePool[r];const auto&y=b->retirePool[r];check(x.count==y.count&&x.remaining==y.remaining,"Retirement lifetime mismatch");if(x.count)++retiring;
    for(int m=0;m<x.count;++m){const auto&v=x.voices[m];const auto&w=y.voices[m];check(v.active==w.active&&v.renderedSamples==w.renderedSamples,"Retirement member state");check(!std::memcmp(v.phase,w.phase,sizeof(v.phase))&&!std::memcmp(v.highFilter,w.highFilter,sizeof(v.highFilter)),"Retirement signal histories differ");check([&]{for(int q=0;q<2;++q)if(std::memcmp(&v.eg[q].value,&w.eg[q].value,8)||std::memcmp(&v.eg[q].start,&w.eg[q].start,8)||std::memcmp(&v.eg[q].progress,&w.eg[q].progress,8)||v.eg[q].stage!=w.eg[q].stage)return false;return true;}(),"Retirement envelope history differs");}}
   ++frames;}lanes+=a->retirementLaneFrames;
  }
  check(lanes>1000,"Outgoing lane optimization was not exercised");std::cout<<"PASS exact outgoing lanes: "<<frames<<" stereo frames; "<<retiring<<" live outgoing-bank observations; "<<lanes<<" four-lane calls; rates44100/48000/96000/192000; sources, modes, pedals, assets, WIDTH and live topology.\n";
 }
};}
int main(){try{_mm_setcsr(_mm_getcsr()|0x8040);xs::DspValidationProbe::run();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
