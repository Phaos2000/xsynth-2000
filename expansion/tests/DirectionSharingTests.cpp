// GPL-2.0-or-later. Independent per-member reference versus shared transition lanes.
#include "Core.h"
#include <iostream>
#include <memory>
#include <cstdlib>
static bool rendering=false;static size_t allocations=0;
void* operator new(size_t n){if(rendering)++allocations;if(void*p=std::malloc(n))return p;throw std::bad_alloc();}
void operator delete(void*p)noexcept{std::free(p);}
void operator delete(void*p,size_t)noexcept{std::free(p);}
namespace xs{struct DspValidationProbe{
 static void independent(Engine&e){e.noteSharingEnabled=false;}
 static bool readyTransition(const Engine&e){for(int g=0;g<e.groupLimit;++g)if(e.groups[g].active&&e.groups[g].noteShared){const auto&n=e.pool[g*e.groupSize];if(n.topology.remaining&&e.fullBatchReady(g*e.groupSize,n))return true;}return false;}
 static unsigned faults(const Engine&e){return e.numericalFaults;}
 static unsigned steals(const Engine&e){return e.steals;}
};}
void check(bool b,const char*s){if(!b)throw std::runtime_error(s);}
int main(){try{_mm_setcsr(_mm_getcsr()|0x8040);xs::table::Document users;std::vector<float>samples(128*8);for(int f=0;f<8;++f)for(int i=0;i<128;++i)samples[f*128+i]=float(.5*std::sin(2*xs::Pi*i/128)+f/30.*std::sin(10*xs::Pi*i/128));users.slots[0]=xs::table::prepareUser(std::move(samples),128,8,"DIRECTION REGRESSION");int cases=0;bool transitionReady=false;
 for(int rate:{48000,96000})for(int u:{4,8})for(int source=0;source<5;++source)for(int sync:{0,1})for(int mod:{1,3,11}){
  auto a=std::make_unique<xs::Engine>(),b=std::make_unique<xs::Engine>();auto state=xs::defaults();state[xs::VoiceMode]=1;state[xs::Voices]=1;state[xs::Unison]=u==4?2/3.:1;state[xs::Width]=.8;state[xs::Detune]=.6;state[23]=.3;state[7]=.52;state[21]=.18;state[22]=cases%2?1:.6;state[28]=cases%2;state[xs::XMode]=cases%2?1:.5;state[xs::XDepth]=cases%3?.0:.7;state[27]=sync;state[24]=.4;state[25]=1;state[xs::Engine1]=state[xs::Engine2]=source==1?1:0;state[xs::RasterFirst]=state[xs::RasterFirst+1]=source==2;state[xs::Loop2]=.5;state[xs::Curve2]=0;state[15]=state[16]=state[17]=0;state[4]=.6;state[xs::lfoParam(1,0)]=.7;
  for(int o=0;o<2;++o)if(source>=3){state[xs::oscParam(o,0)]=source==4?1:.5;state[xs::oscParam(o,1)]=source==4?0:(o?9:31)/65535.;state[xs::oscParam(o,4)]=1;state[xs::oscParam(o,5)]=1;}
  state[xs::MatrixFirst]=mod<=10?mod/10.:0;state[xs::SourceExtensionFirst]=mod>10?(mod-10)/3.:0;state[xs::ExpandedDestinationFirst]=22/41.;state[xs::MatrixFirst+2]=0;state[xs::XDirection]=1;
  state[xs::MatrixFirst+3]=.1;state[xs::MatrixFirst+5]=1;state[xs::DetuneRouteFirst+1]=1;
  for(auto*e:{a.get(),b.get()}){e->setAssets(&xs::table::factoryBank(),&users);e->state=state;e->reset(rate);for(int n=0;n<4;++n)e->note(48+n*3,true,.7f,n+1);}xs::DspValidationProbe::independent(*b);
  bool exact=true;rendering=true;
  for(int i=0;i<4096;++i){for(auto*e:{a.get(),b.get()}){if(i==768)e->set(xs::ExpandedDestinationFirst,24/41.);if(i==1280)e->set(xs::ExpandedDestinationFirst,22/41.);if(i==1792)e->set(xs::Loop2,0);if(i==2048)e->set(17,.6);if(i==2304)e->set(xs::Loop2,.5);if(i==2560){e->note(51,false,0,2);e->note(56,true,.8f,20);}if(i==3072)e->set(xs::Unison,1/3.);if(i==3328)e->set(xs::Unison,u==4?2/3.:1);}
   a->next();b->next();float al=a->outputLeft(),ar=a->outputRight(),bl=b->outputLeft(),br=b->outputRight();exact&=std::memcmp(&al,&bl,4)==0&&std::memcmp(&ar,&br,4)==0;transitionReady|=xs::DspValidationProbe::readyTransition(*a);
  }
  rendering=false;check(exact,"direction-sharing output differs from independent scalar reference");check(!xs::DspValidationProbe::faults(*a)&&!xs::DspValidationProbe::faults(*b),"numerical fault");++cases;
 }
 for(int rate:{48000,96000})for(int u:{4,8})for(double loop:{.5,1.}){
  auto a=std::make_unique<xs::Engine>(),b=std::make_unique<xs::Engine>();auto s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Voices]=.8;s[xs::Unison]=u==4?2/3.:1;s[xs::Loop2]=loop;s[xs::Curve2]=0;s[15]=s[16]=s[17]=0;s[22]=1;s[23]=.3;s[27]=1;s[xs::XDirection]=1;s[xs::MatrixFirst]=.3;s[xs::MatrixFirst+2]=0;s[xs::ExpandedDestinationFirst]=22/41.;s[12]=.8;
  for(int o=0;o<2;++o){s[xs::oscParam(o,0)]=.5;s[xs::oscParam(o,1)]=(o?9:31)/65535.;s[xs::oscParam(o,4)]=1;s[xs::oscParam(o,5)]=1;}
  for(auto*e:{a.get(),b.get()}){e->setAssets(&xs::table::factoryBank());e->state=s;e->reset(rate);}xs::DspValidationProbe::independent(*b);bool exact=true;rendering=true;
  for(int i=0;i<8192;++i){for(auto*e:{a.get(),b.get()}){if(i%256==0)for(int n=0;n<4;++n)e->note(48+n*3,true,.7f,(i/256)*4+n);if(i%256==96)for(int n=0;n<4;++n)e->note(48+n*3,false,0,(i/256)*4+n);}a->next();b->next();float al=a->outputLeft(),ar=a->outputRight(),bl=b->outputLeft(),br=b->outputRight();bool same=std::memcmp(&al,&bl,4)==0&&std::memcmp(&ar,&br,4)==0;if(exact&&!same){std::cerr<<"pressure first mismatch rate="<<rate<<" u="<<u<<" loop="<<loop<<" frame="<<i<<" left="<<al<<" ref="<<bl<<'\n';}exact&=same;}
  rendering=false;check(exact,"direction-sharing capacity/retirement audio differs");check(xs::DspValidationProbe::steals(*a)>0,"pressure case never forced stealing");check(!xs::DspValidationProbe::faults(*a)&&!xs::DspValidationProbe::faults(*b),"pressure numerical fault");++cases;
 }
 check(transitionReady,"common sync transitions never reached SIMD eligibility");check(!allocations,"render/control/note event allocation");std::cout<<"PASS "<<cases<<" exact shared/independent cases; common transition lanes, invalidation/loop/Unison/steal/retirement events, zero render allocations\n";return 0;
 }catch(const std::exception&e){rendering=false;std::cerr<<e.what()<<'\n';return 1;}}
