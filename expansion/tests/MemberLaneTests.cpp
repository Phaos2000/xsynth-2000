// GPL-2.0-or-later. Packed kernels versus the unchanged scalar calculations.
#ifndef XSYNTH_ENGINE_HEADER
#define XSYNTH_ENGINE_HEADER "Core.h"
#endif
#include XSYNTH_ENGINE_HEADER
#include <iostream>
#include <stdexcept>
#include <memory>
#include <xmmintrin.h>
static void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static bool same(float a,float b){return std::memcmp(&a,&b,4)==0;}
static uint32_t randomState=0x27ca1091;
static uint32_t randomBits(){randomState=randomState*1664525u+1013904223u;return randomState;}
static float unit(){return (randomBits()>>8)*(1.f/16777216);}
namespace xs {struct DspValidationProbe {
  static void storage(){std::cout<<"STORAGE Engine="<<sizeof(Engine)<<" Voice="<<sizeof(Engine::Voice)<<" Group="<<sizeof(Engine::Group)<<" bytes; packed scratch is fixed automatic storage\n";std::cout<<"VOICE OFFSETS phase="<<offsetof(Engine::Voice,phase)<<" filter="<<offsetof(Engine::Voice,highFilter)<<" tables="<<offsetof(Engine::Voice,tables)<<" modes="<<offsetof(Engine::Voice,topology)<<" modulation="<<offsetof(Engine::Voice,mod)<<" detune="<<offsetof(Engine::Voice,detunePosition)<<'\n';}
  static void sourceChanges(){
    std::vector<float>pcm(128*7);for(int f=0;f<7;++f)for(int i=0;i<128;++i)pcm[f*128+i]=float(.6*std::sin(2*Pi*i/128)+f*.025*std::sin(10*Pi*i/128));table::Document docs[2];docs[0].slots[0]=table::prepareUser(pcm,128,7,"ORIGINAL SOURCE A");for(float&x:pcm)x*=.7f;docs[1].slots[0]=table::prepareUser(std::move(pcm),128,7,"ORIGINAL SOURCE B");
    for(int scenario=0;scenario<6;++scenario){auto a=std::make_unique<Engine>(),b=std::make_unique<Engine>();int rate=scenario%3==0?44100:scenario%3==1?48000:96000;
      for(auto*e:{a.get(),b.get()}){e->setAssets(&table::factoryBank(),&docs[0],0);e->state=defaults();e->state[VoiceMode]=1;e->state[Voices]=1;e->state[Unison]=scenario%2?1:2./3.;e->state[Detune]=.31;e->state[Curve1]=(scenario%3)/2.;e->state[12]=.6;e->reset(rate);for(int n=0;n<4;++n)e->note(48+4*n,true,.8f,n);}b->noteSharingEnabled=false;
      for(int n=0;n<36000;++n){for(auto*e:{a.get(),b.get()}){
        if(n%2048==0){int tick=n/2048;for(int o=0;o<2;++o){e->set(oscParam(o,0),((tick+o)%3)/2.);e->set(oscParam(o,4),((tick/2+o)%3)/2.);e->set(oscParam(o,5),(tick+o)%2);e->set(Engine1+o,(tick/2+o)%2);e->set(RasterFirst+o,tick%3==0);e->set(24+o,((tick+o)%6)/5.);}e->set(XMode,(tick%3)/2.);e->set(XDirection,(tick/2)%2);e->set(27,tick%2);e->set(MixerMode,(tick%6)/5.);e->set(FilterType,(tick%4)/3.);e->set(28,tick%2);}
        if(n%1024==0){e->set(oscParam(0,3),((n/1024)%17)/16.);e->set(oscParam(1,3),((n/1024+7)%17)/16.);}
        if(n==7000||n==7040||n==7080)e->setAssets(&table::factoryBank(),&docs[(n/40)%2],(n/40)%2);
        if(n==10000)for(int o=0;o<2;++o)e->set(oscParam(o,2),1./15.);if(n==11000)for(int o=0;o<2;++o)e->set(oscParam(o,2),0);
        if(n==12000)for(int k=0;k<4;++k)e->note(48+4*k,false,0,k);
        if(n==16000)for(int k=0;k<5;++k)e->note(60+3*k,true,.7f,100+k);
        if(n==22000)e->set(Unison,1./3.);if(n==24000)e->set(Unison,1);if(n==30000)e->allOff();
      }
      a->next();b->next();check(same(a->outputLeft(),b->outputLeft())&&same(a->outputRight(),b->outputRight()),"Member lanes changed source/asset/live transition audio");check(a->numericalFaults==b->numericalFaults&&a->steals==b->steals,"Member lanes changed fault/steal policy");
      }
    }
  }
  template<int N> static void waveforms(){
    for(int run=0;run<100000;++run){
      alignas(16)float phase[4]{},delta[4]{},raw[4]{},expected[4]{},actual[4]{};int wave=run%6;float shape=unit();
      for(int lane=0;lane<N;++lane){phase[lane]=unit();uint32_t bits=randomBits();std::memcpy(&delta[lane],&bits,4);if(!std::isfinite(delta[lane]))delta[lane]=0;
        if(run%13==0){const float edges[]={0,.25f,.5f,.75f,std::nextafter(1.f,0.f)};phase[lane]=edges[(run+lane)%5];delta[lane]=std::nextafter(.5f,lane%2?0.f:1.f);}
        raw[lane]=Engine::raw(phase[lane],wave,shape);expected[lane]=oscillator::clean(phase[lane],delta[lane],wave,shape,raw[lane]);}
      auto value=Engine::memberClean<N>(_mm_load_ps(phase),_mm_load_ps(delta),wave,shape,_mm_load_ps(raw));_mm_store_ps(actual,value);
      for(int lane=0;lane<N;++lane)check(same(expected[lane],actual[lane]),"Packed CLEAN differs from scalar");
      value=Engine::memberSine<N>(_mm_load_ps(phase));_mm_store_ps(actual,value);for(int lane=0;lane<N;++lane)check(same(LegacyEngine::sineSample(phase[lane]),actual[lane]),"Packed original sine interpolation differs");
    }
  }
  template<int N> static void filters(){
    Engine engine;
    for(int run=0;run<10000;++run){Engine::Voice note,actual[N],reference[N];Engine::Voice*lanes[N];Engine::PreparedVoice prepared[N];float output[N];
      note.damping=.005f+1.995f*unit();note.highG=96*unit();note.types.reset(run%4);note.slope.reset(run%2);
      for(int lane=0;lane<N;++lane){lanes[lane]=&actual[lane];actual[lane].types=note.types;actual[lane].slope=note.slope;prepared[lane]={20*(unit()-.5f),1};
        for(int i=0;i<4;++i){actual[lane].highFilter[i]=20*(unit()-.5f);if(run%11==0)actual[lane].highFilter[i]=1.e-20f*(unit()-.5f);}
        reference[lane]=actual[lane];}
      Engine::filterBatch<N>(lanes,prepared,note,output);
      for(int lane=0;lane<N;++lane){float scalar=engine.filter(reference[lane],prepared[lane].input,&note);check(same(scalar,output[lane]),"Packed filter output differs");check(std::memcmp(reference[lane].highFilter,actual[lane].highFilter,sizeof actual[lane].highFilter)==0,"Packed filter histories differ");}
    }
  }
};}
template<int N> void tables(){
  using namespace xs;
  std::vector<float>samples(128*7);for(int f=0;f<7;++f)for(int i=0;i<128;++i)samples[f*128+i]=float(.43*std::sin(2*Pi*i/128)+f*.045*std::sin(14*Pi*i/128));
  auto owner=table::prepareUser(std::move(samples),128,7,"ORIGINAL LANE TEST");auto data=owner->playback;
  for(int mode=0;mode<3;++mode)for(int morph=0;morph<2;++morph)for(int root:{1,3,37}){
    data.rootBin=root;table::Selection selection;selection.source=2;selection.data=&data;selection.sample=table::Sample(mode);selection.frame=table::Frame(morph);selection.gain=.731f;
    table::Oscillator::Head actual[N],reference[N],*lanes[N];for(int lane=0;lane<N;++lane){actual[lane].assign(selection);for(int p=0;p<4;++p)actual[lane].phase[p]=unit();reference[lane]=actual[lane];lanes[lane]=&actual[lane];}
    for(int run=0;run<1024;++run){alignas(16)float hz[4]{},pm[4]{},output[4]{};int path=run%4;double sr=run%4==0?44100:run%4==1?48000:run%4==2?96000:192000;float position=unit();bool silent=run%17==0,wrapped[N]{};
      for(int lane=0;lane<N;++lane){hz[lane]=(unit()-.2f)*120000;pm[lane]=20*(unit()-.5f);if(run%7==0)hz[lane]=0;if(run%11==0){hz[lane]=440;pm[lane]=0;}}
      auto packed=table::MemberTableBatch::readCycle<N>(lanes,path,_mm_load_ps(hz),_mm_load_ps(pm),position,sr,wrapped,nullptr,silent);_mm_store_ps(output,packed);
      for(int lane=0;lane<N;++lane){bool scalarWrap=false;auto scalar=reference[lane].read(path,hz[lane],pm[lane],position,.5f,sr,scalarWrap,[](float,float,int,float,int){return 0.f;},silent);
        check(same(scalar,output[lane]),"Packed TABLE/BAND output differs");check(scalarWrap==wrapped[lane]&&actual[lane].phase==reference[lane].phase,"Packed TABLE phase/wrap differs");check(actual[lane].increment==reference[lane].increment&&actual[lane].cycleHz==reference[lane].cycleHz,"Packed TABLE rate differs");}
    }
  }
}
int main(){try{_mm_setcsr(_mm_getcsr()|0x8040);xs::DspValidationProbe::storage();xs::DspValidationProbe::waveforms<3>();xs::DspValidationProbe::waveforms<4>();xs::DspValidationProbe::filters<3>();xs::DspValidationProbe::filters<4>();tables<3>();tables<4>();xs::DspValidationProbe::sourceChanges();std::cout<<"PASS exact member lanes: 700000 CLEAN/sine lanes each, 70000 filter outputs/histories, 129024 TABLE/BAND lanes, 216000 source/asset/steal/live-transition stereo frames; 3/4 lanes, roots, signed FM/PM, rates, silent clocks, Nyquist/shape edges; no tolerance\n";return 0;}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
