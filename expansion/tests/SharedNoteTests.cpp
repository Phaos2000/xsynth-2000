// GPL-2.0-or-later. Direct shared-note versus independent-member audio equality.
#ifndef XSYNTH_ENGINE_HEADER
#define XSYNTH_ENGINE_HEADER "Core.h"
#endif
#include XSYNTH_ENGINE_HEADER
#define xs shared_note_reference
#include "pre-wavetable/DigitalOscillator.h"
#undef xs
#include <memory>
#include <fstream>
#include <iostream>
#include <iomanip>
namespace xs {struct DspValidationProbe {
 static void independent(Engine&e){e.unshareNotes();e.noteSharingEnabled=false;}
 static int shared(const Engine&e){int n=0;for(auto&g:e.groups)n+=g.noteShared;return n;}
 static unsigned faults(const Engine&e){return e.numericalFaults;}
 static unsigned steals(const Engine&e){return e.steals;}
 static float wrapValue(float x){return Engine::wrap(x);}
 static bool coherentModes(const Engine&e){
  for(int g=0;g<e.groupLimit;++g)if(e.groups[g].noteShared){const auto&leader=e.pool[g*e.groupSize];
   for(int m=0;m<e.groupSize;++m){const auto&v=e.pool[g*e.groupSize+m];if(!v.active||v.group!=g||v.topology.remaining||v.cross.remaining||v.mix.remaining||v.types.remaining||v.slope.remaining||v.topology.target!=leader.topology.target||v.mix.target!=leader.mix.target||v.types.target!=leader.types.target||v.slope.target!=leader.slope.target)return false;
    for(int o=0;o<2;++o){if(v.waves[o].remaining||v.engines[o].remaining||v.waves[o].target!=leader.waves[o].target||v.engines[o].target!=leader.engines[o].target)return false;
     const auto&r=v.tables[o];if(e.sourceKind[o]&&r.ready&&!r.active&&v.tableGeneration[o]==e.sourceSelectionGeneration&&r.current.selection!=e.sourceSelection[o])return false;
    }
   }
  }return true;
 }
 static void describe(const Engine&a,const Engine&b){for(int i=0;i<32;++i)if(a.pool[i].active&&b.pool[i].active){const auto&v=a.pool[i];const auto&n=v.group>=0&&a.groups[v.group].noteShared?a.pool[v.group*a.groupSize]:v;const auto&r=b.pool[i];std::cerr<<i<<" EG="<<n.eg[0].value<<'/'<<r.eg[0].value<<" EG2="<<n.eg[1].value<<'/'<<r.eg[1].value<<" Hz="<<n.hz<<'/'<<r.hz<<" G="<<n.highG<<'/'<<r.highG<<" high="<<n.highG<<'/'<<r.highG<<" ctrl="<<n.control<<'/'<<r.control<<" phase="<<v.phase[0]<<'/'<<r.phase[0]<<" mod="<<n.mod[42]<<'/'<<r.mod[42]<<'\n';}}
};}
void check(bool b,const char*t){if(!b)throw std::runtime_error(t);}
int main(int argc,char**argv){try{
 uint32_t rng=0x482619;for(int i=0;i<20000;++i){rng=rng*1664525u+1013904223u;float x;std::memcpy(&x,&rng,4);if(std::isfinite(x)){float expected=x-std::floor(x),actual=xs::DspValidationProbe::wrapValue(x);check(std::memcmp(&expected,&actual,4)==0,"phase wrap bit pattern changed");actual=xs::oscillator::wrap(x);check(std::memcmp(&expected,&actual,4)==0,"digital phase wrap bit pattern changed");}
  float phase=(rng>>8)*(1.f/16777216),increment=(int(rng%8001)-4000)/1000.f,shape=(rng%1025)/1024.f,raw=phase*2-1;
  for(int wave=0;wave<6;++wave){float old=shared_note_reference::oscillator::clean(phase,increment,wave,shape,raw),now=xs::oscillator::clean(phase,increment,wave,shape,raw);check(std::memcmp(&old,&now,4)==0,"CLEAN correction bit pattern changed");}
 }
 for(float boundary:{-2.5f,-1.5f,-.5f,.5f,1.5f,2.5f})for(float inc:{std::nextafter(boundary,-INFINITY),boundary,std::nextafter(boundary,INFINITY)})for(float phase:{0.f,.25f,.5f,.99999994f})for(int wave=0;wave<6;++wave){float old=shared_note_reference::oscillator::clean(phase,inc,wave,.5f,phase*2-1),now=xs::oscillator::clean(phase,inc,wave,.5f,phase*2-1);check(std::memcmp(&old,&now,4)==0,"CLEAN Nyquist boundary rounding changed");}
 xs::State saved=xs::defaults();xs::table::Document assets;
 if(argc>1){std::ifstream f(argv[1],std::ios::binary);std::vector<uint8_t>b{std::istreambuf_iterator<char>(f),{}};check(xs::decodeDocument(b.data(),b.size(),saved,assets),"preset decode");}
 if(!assets.slots[0]){std::vector<float>p(128*16);for(int f=0;f<16;++f)for(int i=0;i<128;++i)p[f*128+i]=float(.5*std::sin(2*xs::Pi*i/128)+f/75.*std::sin(14*xs::Pi*i/128));assets.slots[0]=xs::table::prepareUser(std::move(p),128,16,"ORIGINAL NOTE SHARING FIXTURE");}
 uint64_t frames=0,sharedFrames=0;double maxDifference=0;
 for(int scenario=0;scenario<68;++scenario){auto a=std::make_unique<xs::Engine>(),b=std::make_unique<xs::Engine>();int rate=std::array<int,4>{44100,48000,96000,192000}[scenario%4];
  for(auto*e:{a.get(),b.get()}){e->setAssets(&xs::table::factoryBank(),&assets);e->state=saved;e->state[xs::Voices]=1;e->state[xs::VoiceMode]=(scenario%3)/2.;e->state[xs::Unison]=((scenario/3)%4)/3.;e->state[xs::Curve1]=(scenario%3)/2.;e->state[xs::Curve2]=((scenario+1)%3)/2.;e->state[xs::Loop2]=(scenario%3)/2.;e->state[xs::Width]=scenario%2;e->state[xs::Keytrack]=(scenario%3)/2.;
   if(scenario>=12){for(int r=0;r<12;++r){e->state[xs::matrixId(r)]=0;e->state[xs::SourceExtensionFirst+r]=e->state[xs::PositionRouteFirst+r]=0;}
    for(int o=0;o<2;++o){e->state[xs::oscParam(o,0)]=(scenario%4==3)?1:0;e->state[xs::oscParam(o,2)]=0;e->state[xs::oscParam(o,4)]=(scenario%3)/2.;e->state[xs::oscParam(o,5)]=scenario%2;e->state[xs::Engine1+o]=scenario%4==1;e->state[xs::RasterFirst+o]=scenario%4==2;}
    if(scenario>=24){int destinations[]={0,8,1,3,4,7,9,12,14,30,34,35};if(scenario%2==0)destinations[0]=10;if(scenario%3==0)destinations[1]=11;for(int r=0;r<12;++r){int source=std::array<int,8>{1,2,3,9,11,12,13,6}[r%8];e->state[xs::matrixId(r)]=source<=10?source/10.:0;e->state[xs::SourceExtensionFirst+r]=source<=10?0:(source-10)/3.;e->state[xs::matrixId(r,2)]=r%2?.48:.53;if(r<6){e->state[xs::ExpandedDestinationFirst+r]=(destinations[r]+1)/41.;e->state[xs::DetuneRouteFirst+r]=0;}else e->state[xs::matrixId(r,1)]=destinations[r]/41.;}}
   }
   if(scenario>=48&&scenario%2==0){for(int r=0;r<12;++r)e->state[xs::matrixId(r)]=e->state[xs::SourceExtensionFirst+r]=0;for(int l=0;l<4;++l)e->state[xs::lfoParam(l,1)]=e->state[xs::lfoParam(l,2)]=0;}
   if(scenario>=36&&scenario<48)e->state[12]=0;
   if(scenario>=64)e->state=xs::defaults();
   e->reset(rate);e->transport(125,true,0,true,true);for(int k=0;k<4;++k)e->note(48+4*k,true,.7f,k);
  }xs::DspValidationProbe::independent(*b);
  for(int n=0;n<24000;++n){for(auto*e:{a.get(),b.get()}){
    if(n%128==0)e->transport(125,true,n*125./(60*rate),true,true);
    if(scenario>=48&&scenario<64&&n%17==0){int tick=n/17;e->set(21,.3+.6*(tick%5)/4.);e->set(22,.7*(tick%4)/3.);e->set(23,.3+.4*(tick%3)/2.);e->set(xs::MasterTune,.45+.1*(tick%3)/2.);e->set(xs::Velocity1,(tick%5)/4.);e->set(12,.4+.5*(tick%4)/3.);e->set(xs::Keytrack,(tick%5)/4.);}
    if(scenario>=64&&n==3072)e->set(xs::Unison,1);
    if(n==2048)e->note(48,false,0,0);
    if(n==4096)for(int k=0;k<8;++k)e->note(60+k,true,.6f,100+k);
    if(n==6000)e->set(xs::Sustain,1);
    if(n==7000)for(int k=0;k<8;++k)e->note(60+k,false,0,100+k);
    if(n==8000)e->set(xs::Sostenuto,1);
    if(n==9000)e->note(76,true,.8f,200);
    if(n==10000)e->set(xs::Unison,1./3.);
    if(n==11000)e->set(xs::Unison,1);
    if(n==12000){e->set(xs::Sustain,0);e->set(xs::Sostenuto,0);e->note(76,false,0,200);}
    if(n==13000)e->set(24,.6);
    if(n==14000)e->set(xs::XMode,1);
    if(n==15000)e->set(xs::XDirection,1);
    if(n==16000)e->set(xs::Curve1,0);
    if(n==17000)e->set(xs::Curve1,1);
    if(n==18000){e->set(xs::PositionRouteFirst,.5);e->set(xs::matrixId(0),.1);}
    if(n==19000)e->set(xs::matrixId(0,1),18./41.);
    if(n==20000)e->set(xs::matrixId(0,1),0);
    if(n==21000)e->set(xs::VoiceMode,1);
    if(n==21400&&scenario>=36&&scenario<48)e->set(xs::Curve1,(scenario%3)/2.);
    if(n==22000)e->allOff();
   }
   a->next();b->next();double diff=std::max(std::abs(double(a->outputLeft())-b->outputLeft()),std::abs(double(a->outputRight())-b->outputRight()));
   if(n%127==0)check(xs::DspValidationProbe::coherentModes(*a),"Coherent mode/table-generation invariant violated");
   if(diff!=0){std::cerr<<std::setprecision(17)<<"case="<<scenario<<" frame="<<n<<" L="<<a->outputLeft()<<'/'<<b->outputLeft()<<" R="<<a->outputRight()<<'/'<<b->outputRight()<<" shared="<<xs::DspValidationProbe::shared(*a)<<'\n';xs::DspValidationProbe::describe(*a,*b);throw std::runtime_error("shared note changed audio");}
   check(a->activeVoices()==b->activeVoices(),"voice ownership changed");check(xs::DspValidationProbe::steals(*a)==xs::DspValidationProbe::steals(*b),"stealing changed");check(xs::DspValidationProbe::faults(*a)==xs::DspValidationProbe::faults(*b),"fault behavior changed");sharedFrames+=xs::DspValidationProbe::shared(*a)>0;maxDifference=std::max(maxDifference,diff);++frames;
  }
 }
 check(sharedFrames>1000,"sharing was never exercised");std::cout<<"PASS shared/independent members: "<<frames<<" stereo frames, "<<sharedFrames<<" sharing frames,68scenarios including dense continuous automation and legacy handoff,4sample rates; max difference="<<maxDifference<<'\n';return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
