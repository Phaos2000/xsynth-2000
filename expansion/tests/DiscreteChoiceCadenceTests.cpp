// GPL-2.0-or-later. Per-sample old/new selector state, including removed-route tails.
#include "Core.h"
#include <iostream>
#include <memory>
#include <stdexcept>
void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
namespace xs{struct DspValidationProbe{
 static void independent(Engine&e){e.noteSharingEnabled=false;}
 static void snapshot(const Engine&e,std::array<std::array<int,23>,128>&prior){for(int i=0;i<Engine::MemberCapacity;++i)std::copy(e.pool[i].selection.begin(),e.pool[i].selection.end(),prior[i].begin());}
 static bool fullChoiceOracle(const Engine&e,const std::array<std::array<int,23>,128>&prior){
  for(int voice=0;voice<Engine::MemberCapacity;++voice)if(e.pool[voice].active){const auto&v=e.pool[voice];
   for(int i=0;i<23;++i){int id=DestinationParams[18+i],steps=stepsFor(id);if(!steps)continue;
    float input=std::clamp(float(e.state[id])+v.mod[18+i],0.f,1.f);
    if(v.selection[i]!=stableChoice(input,steps,prior[voice][i])){std::cerr<<"voice="<<voice<<" choice="<<i<<" id="<<id<<" input="<<input<<" mod="<<v.mod[18+i]<<" prior="<<prior[voice][i]<<" actual="<<int(v.selection[i])<<" expected="<<stableChoice(input,steps,prior[voice][i])<<"\n";return false;}
   }
  }return true;
 }
 static bool fullCadence(const Engine&e){return e.sampleControl&&!e.globalPositionOnly&&!e.globalXmodOnly&&!e.noteSharingEnabled;}
 static bool selections(const Engine&a,const Engine&b){for(int i=0;i<Engine::MemberCapacity;++i)if(a.pool[i].active!=b.pool[i].active||a.pool[i].selection!=b.pool[i].selection)return false;return true;}
};}
int main(){try{_mm_setcsr(_mm_getcsr()|0x8040);int cases=0;
 for(int destination=18;destination<41;++destination){int parameter=xs::DestinationParams[destination];if(!xs::stepsFor(parameter))continue;
  for(int rate:{48000,96000})for(int u:{1,4,8})for(int source:{1,10}){
   xs::State state=xs::defaults();state[xs::VoiceMode]=1;state[xs::Voices]=1;state[xs::Unison]=u==1?0:u==4?2/3.:1;state[23]=.15;state[4]=1;state[xs::Loop2]=.5;state[15]=state[16]=state[17]=0;state[parameter]=.2+.3*(cases%3);
   // This continuous shape route keeps the existing full sample-control path
   // active. The oracle below evaluates every original discrete choice;
   // with sharing disabled, the normal render/control cadence remains untouched.
   state[xs::matrixId(0)]=.1;state[xs::matrixId(0,1)]=1/17.;state[xs::matrixId(0,2)]=.65;
   state[xs::matrixId(6)]=source/10.;state[xs::matrixId(6,1)]=destination/41.;state[xs::matrixId(6,2)]=cases%2?0:1;
   auto a=std::make_unique<xs::Engine>();auto b=std::make_unique<xs::Engine>();
   a->setAssets(&xs::table::factoryBank());b->setAssets(&xs::table::factoryBank());a->state=b->state=state;a->reset(rate);b->reset(rate);xs::DspValidationProbe::independent(*a);xs::DspValidationProbe::independent(*b);
   for(int n=0;n<2;++n){a->note(60+7*n,true,.7f,n+1);b->note(60+7*n,true,.7f,n+1);}
   for(int i=0;i<4096;++i){
    auto events=[&](auto&e){
     if(i==501)e.set(xs::PositionRouteFirst+6,.5); // Move to the real Position extension; exercise position-only fast entry.
     if(i==509)e.set(xs::matrixId(6,1),1/41.);
     if(i==701)e.set(xs::matrixId(6),0);
     if(i==997){e.set(xs::matrixId(6,1),destination/41.);e.set(xs::matrixId(6),source/10.);}
     if(i==1501)e.set(xs::matrixId(6),0); // final eight-sample tail is off the regular control tick
     if(i==2003)e.set(parameter,.777777);
     if(i==2507){e.set(xs::matrixId(6),source/10.);e.set(xs::matrixId(6,2),.1);}
     if(i==3001)e.set(xs::matrixId(6,1),8/41.);
     if(i==3503)e.set(xs::matrixId(6,1),destination/41.);
    };events(*a);events(*b);std::array<std::array<int,23>,128> prior;xs::DspValidationProbe::snapshot(*a,prior);a->next();b->next();check(xs::DspValidationProbe::fullChoiceOracle(*a,prior),"all-choice selector oracle differs");check(xs::DspValidationProbe::fullCadence(*a)&&xs::DspValidationProbe::fullCadence(*b),"full-choice oracle cadence invariant");
    float al=a->outputLeft(),ar=a->outputRight(),bl=b->outputLeft(),br=b->outputRight();
    check(std::memcmp(&al,&bl,4)==0&&std::memcmp(&ar,&br,4)==0,"choice cadence changed audio");
    check(xs::DspValidationProbe::selections(*a,*b),"choice cadence changed per-sample selector state");
   }++cases;
  }
 }
 std::cout<<"PASS "<<cases<<" discrete-choice scenes against independent all-choice state oracle, exact selector state and stereo samples every frame; active modulation, route moves/removal/final tails, base edits, two rates and U1/U4/U8\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
