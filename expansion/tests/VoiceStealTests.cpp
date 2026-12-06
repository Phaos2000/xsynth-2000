// GPL-2.0-or-later. Policy and real-trajectory retirement experiments.
#define main width_test_entry
#include "WidthTests.cpp"
#undef main
#define xs preserved_xs
#include "pre-unison-architecture/Core.h"
#undef xs
#include <atomic>
#include <chrono>
#include <memory>
#include <numeric>
std::atomic<bool> allocationWatch{false};std::atomic<size_t> allocations{0},deallocations{0};
void*operator new(size_t n){if(allocationWatch)++allocations;if(auto*p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void*operator new[](size_t n){return ::operator new(n);}void operator delete(void*p)noexcept{if(allocationWatch&&p)++deallocations;std::free(p);}void operator delete[](void*p)noexcept{::operator delete(p);}void operator delete(void*p,size_t)noexcept{::operator delete(p);}void operator delete[](void*p,size_t)noexcept{::operator delete(p);}
namespace xs {struct StealProbe {
 static std::array<double,32*6> phaseState(const Engine&e){std::array<double,32*6>a{};for(int i=0;i<32;++i){const auto&v=e.pool[i];if(!v.active)continue;int j=i*6;a[j++]=v.active;a[j++]=v.phase[0];a[j++]=v.phase[1];a[j++]=v.noteId;a[j++]=v.note;a[j++]=v.gate;}return a;}
 static void configure(Engine&e,int policy,float ms=2,bool power=false,int capacity=2){e.stealPolicy=Engine::StealPolicy(policy);e.smoothSteals=ms>0;e.stealMilliseconds=ms;e.equalPowerSteals=power;e.retireCapacity=capacity;}
 static int tails(const Engine&e){int n=0;for(auto&r:e.retirePool)if(r.count)n+=r.count;return n;}
 static unsigned retireMask(const Engine&e){return e.retireOwners();}
 static unsigned steals(const Engine&e){return e.steals;}
 static unsigned overflows(const Engine&e){return e.retireOverflows;}
 static float left(const Engine&e){return e.preOutputLeft;}static float right(const Engine&e){return e.preOutputRight;}
 static size_t voiceBytes(){return sizeof(Engine::Voice);}static size_t retireBytes(){return sizeof(Engine::retirePool);}
 static int score(Engine&e,int policy){e.stealPolicy=Engine::StealPolicy(policy);return e.polyVictim();}
 static auto&voices(Engine&e){return e.pool;}
 static auto&retire(Engine&e){return e.retirePool;}
 static void features(Engine&e,int i,bool gate,bool key,float envelope,uint32_t age,uint32_t rendered){auto&v=e.pool[i];v.active=true;v.gate=gate;v.keyDown=key;v.eg[0].value=envelope;v.age=age;v.renderedSamples=rendered;}
};}
namespace preserved_xs {struct WidthProbe {
 static std::array<double,32*6> phaseState(const Engine&e){std::array<double,32*6>a{};for(int i=0;i<32;++i){const auto&v=e.pool[i];if(!v.active)continue;int j=i*6;a[j++]=v.active;a[j++]=v.phase[0];a[j++]=v.phase[1];a[j++]=v.noteId;a[j++]=v.note;a[j++]=v.gate;}return a;}
static float left(const Engine&e){return e.preOutputLeft;}static float right(const Engine&e){return e.preOutputRight;}};}
void setup(xs::Engine&e,int unison=0,int budget=1,double rate=48000){e.set(xs::VoiceMode,1);e.set(xs::Voices,budget/5.);e.set(xs::Unison,unison/3.);e.set(7,0);e.set(23,.2);e.set(21,1);e.set(24,.4);e.set(12,.9);e.reset(rate);e.next();}
void functionalTests(){using namespace xs;
 {Engine e;setup(e,0,1);StealProbe::features(e,0,true,true,.7,1,2000);StealProbe::features(e,1,false,false,.2,2,2000);require(StealProbe::score(e,0)==1,"Current release/age rank");require(StealProbe::score(e,1)==0,"Oldest rank");require(StealProbe::score(e,2)==1,"Release-first rank");require(StealProbe::score(e,3)==1,"Quietest rank");StealProbe::features(e,1,true,true,0,2,0);require(StealProbe::score(e,3)==1,"Quietest prototype should expose fresh-attack weakness");require(StealProbe::score(e,4)==0,"Hybrid immediately stole protected fresh attack");StealProbe::features(e,1,true,false,.2,2,2000);require(StealProbe::score(e,4)==1,"Hybrid ignored pedal-held/unheld preference");}
 for(double rate:{44100.,48000.,96000.})for(float ms:{1.f,2.f,3.f,5.f,8.f})for(bool power:{false,true})for(int u:{0,1,2,3}){
  Engine e;setup(e,u,u?u:0,rate);StealProbe::configure(e,4,ms,power);e.note(48,true,.7f,1);for(int n=0;n<4096;++n)e.next();require(StealProbe::tails(e)==0,"free allocation created a tail");auto reference=std::make_unique<Engine>(e);e.note(60,true,.7f,2);require(StealProbe::tails(e)==UnisonCounts[u],"whole-note retirement count");require(StealProbe::voices(e)[0].note==60,"incoming note delayed");auto expected=StealProbe::voices(*reference)[0].phase[0];e.next();reference->next();require(StealProbe::retire(e)[0].voices[0].phase[0]==StealProbe::voices(*reference)[0].phase[0]&&StealProbe::retire(e)[0].voices[0].phase[0]!=expected,"outgoing trajectory did not advance");require(StealProbe::retire(e)[0].voices[0].highFilter[0]==StealProbe::voices(*reference)[0].highFilter[0],"outgoing filter state was reset");int frames=std::max(2,int(rate*ms*.001));for(int n=1;n<frames;++n){e.next();require(std::isfinite(e.outputLeft())&&std::isfinite(e.outputRight()),"nonfinite retirement");}require(StealProbe::tails(e)==0,"retire slots not reclaimed at fade end");
 }
 for(int u=0;u<4;++u){Engine e;setup(e,u,5);StealProbe::configure(e,4);e.note(48,true,.8,1);e.set(Sustain,1);e.note(48,false,0,1);bool live=false;for(auto&v:StealProbe::voices(e))live|=v.active&&v.gate&&!v.keyDown;require(live,"sustain failed to hold released key");e.set(Sustain,0);for(auto&v:StealProbe::voices(e))require(!v.active||!v.gate,"sustain release left stuck gate");e.note(52,true,.8,2);e.set(Sostenuto,1);e.note(52,false,0,2);e.note(55,true,.8,3);e.note(55,false,0,3);bool caught=false;for(auto&v:StealProbe::voices(e))if(v.active&&v.note==52)caught|=v.gate;require(caught,"sostenuto failed to capture held note");for(auto&v:StealProbe::voices(e))if(v.active&&v.note==55)require(!v.gate,"sostenuto caught later note");e.set(Sostenuto,0);for(auto&v:StealProbe::voices(e))require(!v.active||!v.gate,"sostenuto release stuck gate");e.allOff();require(e.state[Sustain]==0&&e.state[Sostenuto]==0,"panic left pedal state");}
 {Engine e;setup(e,0,1);StealProbe::configure(e,4);e.note(60,true,.8,10);e.note(60,true,.6,11);e.note(60,false,0,10);bool second=false;for(auto&v:StealProbe::voices(e))if(v.active&&v.noteId==11)second=v.gate;require(second,"old same-note off killed new noteId");e.note(60,false,0,11);for(auto&v:StealProbe::voices(e))require(!v.active||!v.gate,"same-note off left gate");}
 for(int u=0;u<4;++u)for(double width:{0.,1.}){Engine e;setup(e,u,3);e.set(Width,width);StealProbe::configure(e,4);allocations=deallocations=0;allocationWatch=true;for(int n=0;n<12000;++n){if(n%11==0)e.note(36+(n/11)%48,true,.7f,n/11);if(n%17==0)e.note(36+(n/17)%48,false,0,n/17);e.next();require(StealProbe::tails(e)<=16,"unbounded retire pool");require(std::isfinite(e.outputLeft())&&std::isfinite(e.outputRight()),"steal storm nonfinite");}allocationWatch=false;require(!allocations&&!deallocations,"retirement allocated/freed in render");require(StealProbe::overflows(e)>0,"storm did not exercise deterministic overflow fallback");e.allOff();for(int n=0;n<1024;++n)e.next();require(StealProbe::tails(e)==0,"retire pool stuck after panic");}
 // Ownership follows actual outgoing table heads, not only the current document.
 {table::Document first,second;std::vector<float>a(64),b(64);for(int i=0;i<64;++i){a[i]=std::sin(float(2*Pi*i/64));b[i]=.4f*std::cos(float(2*Pi*i/64));}first.slots[0]=table::prepareUser(a,64,1,"retired owner");second.slots[0]=table::prepareUser(b,64,1,"current owner");auto instance=std::make_unique<Engine>();auto&e=*instance;setup(e,0,0);e.setAssets(nullptr,&first,0);e.set(oscParam(0,0),1);StealProbe::configure(e,4,2);e.note(48,true,.7,1);for(int n=0;n<512;++n)e.next();e.setAssets(nullptr,&second,1);e.note(60,true,.7,2);require(StealProbe::retireMask(e)&1,"retired table owner released prematurely");require((e.assetOwners()&3)==3,"current/retired owner mask incomplete");for(int n=0;n<128;++n)e.next();require(StealProbe::retireMask(e)==0,"retired table owner retained after handoff");}
 // Both pedals may overlap: releasing one cannot release a note held by the other.
 for(int u=0;u<4;++u){auto instance=std::make_unique<Engine>();auto&e=*instance;setup(e,u,5);e.note(48,true,.7,1);e.set(Sostenuto,1);e.set(Sustain,1);e.note(48,false,0,1);e.set(Sustain,0);bool held=false;for(auto&v:StealProbe::voices(e))held|=v.active&&v.gate;require(held,"sustain-up ignored active sostenuto latch");e.set(Sostenuto,0);for(auto&v:StealProbe::voices(e))require(!v.active||!v.gate,"overlapping pedal release stuck gate");}
 // A note stolen during its incoming handoff must not acquire an unintended gain ramp.
 {auto instance=std::make_unique<Engine>();auto&e=*instance;setup(e,0,0);StealProbe::configure(e,4,2);e.note(48,true,.7,1);for(int n=0;n<512;++n)e.next();e.note(60,true,.7,2);for(int n=0;n<10;++n)e.next();e.note(64,true,.7,3);auto&r=StealProbe::retire(e)[1];require(r.count==1&&r.scale[0]>0&&r.scale[0]<1,"incoming amplitude not captured for retirement");float scale=r.scale[0],audibility=r.voices[0].audibility;for(int n=0;n<20;++n)e.next();require(r.scale[0]==scale&&r.voices[0].audibility==audibility,"retirement reintroduced incoming gain ramp");}
 for(int u=0;u<4;++u)for(int mode:{0,1}){auto instance=std::make_unique<Engine>();auto&e=*instance;setup(e,u,5);e.note(48,true,.7,1);e.set(Sustain,1);e.note(48,false,0,1);e.set(VoiceMode,mode/2.);e.next();for(auto&v:StealProbe::voices(e))require(!v.active||!v.gate,"pedal-held note became a mono held key");e.note(52,true,.7,2);e.next();e.note(64,true,.7,3);e.next();require(StealProbe::tails(e)==0,"poly retirement applied to mono priority change");e.note(64,false,0,3);e.note(52,false,0,2);for(auto&v:StealProbe::voices(e))require(!v.active||!v.gate,"poly pedal semantics leaked into mono release");}
 // Calibrated TPT changes filtered output; non-stealing oscillator/note lifecycle stays exact.
 for(int u=0;u<4;++u){Engine now;preserved_xs::Engine old;setup(now,u,5);for(int i=0;i<preserved_xs::Count;++i)old.set(i,now.state[i]);old.reset(48000);old.next();for(int pitch:{48,52,55}){now.note(pitch,true,.7,pitch);old.note(pitch,true,.7,pitch);}for(int n=0;n<10000;++n){float a=now.next(),b=old.next();require(std::isfinite(a)&&std::isfinite(b),"Historical non-steal output nonfinite");require(StealProbe::phaseState(now)==preserved_xs::WidthProbe::phaseState(old),"Non-stealing oscillator/note lifecycle changed");}}
 std::cout<<"PASS deterministic ranks/free allocation; whole-note trajectories and fade endpoints at3rates/5durations/2curves/4counts; sustain/sostenuto/same-note bookkeeping; bounded allocation-free storms; exact frozen non-steal oscillator/note lifecycle at1/2/4/8; approved calibrated-TPT output differences. Engine="<<sizeof(Engine)<<" Voice="<<StealProbe::voiceBytes()<<" RetirePool="<<StealProbe::retireBytes()<<" bytes\n";
}
#ifndef XSYNTH_STEAL_LAB
int main(){try{functionalTests();return 0;}catch(const std::exception&e){allocationWatch=false;std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}

#endif




