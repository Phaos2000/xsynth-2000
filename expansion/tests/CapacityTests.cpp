// GPL-2.0-or-later. Fixed member capacity, exact bounded scans and note identity.
#ifndef XSYNTH_ENGINE_HEADER
#define XSYNTH_ENGINE_HEADER "Core.h"
#endif
#include XSYNTH_ENGINE_HEADER
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <iomanip>
#include <memory>
#include <stdexcept>
static bool watching=false;static size_t allocations=0,deallocations=0;
void*operator new(size_t n){if(watching)++allocations;if(auto*p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void*operator new[](size_t n){return ::operator new(n);}void operator delete(void*p)noexcept{if(watching&&p)++deallocations;std::free(p);}void operator delete[](void*p)noexcept{::operator delete(p);}void operator delete(void*p,size_t)noexcept{::operator delete(p);}void operator delete[](void*p,size_t)noexcept{::operator delete(p);}
static void check(bool x,const char*s){if(!x)throw std::runtime_error(s);}
namespace xs {struct DspValidationProbe {
 static void verify(const Engine&e){
  check(!e.numericalFaults,"numerical fault or uninitialized scratch reached output");
  check(e.poolEnd>=0&&e.poolEnd<=Engine::MemberCapacity,"scan bound outside storage");
  for(int i=0;i<Engine::MemberCapacity;++i)if(e.pool[i].active)check(i<e.poolEnd,"active member outside scan bound");
  if(e.groupLive)for(int g=0;g<e.groupLimit;++g)if(e.groups[g].active){check(g<e.renderGroups(),"active note outside scan bound");int active=0;for(int m=0;m<e.groupSize;++m)active+=e.pool[g*e.groupSize+m].active;check(active==e.groupSize,"partial Unison stack");}
 }
 static bool idGate(const Engine&e,int id){for(const auto&v:e.pool)if(v.active&&v.noteId==id)return v.gate;return false;}
 static void run(){
  static_assert(Width==173&&Sustain==174&&Sostenuto==175&&PreDualCount==176&&PreDistortionCount==196&&PreVoicesCount==200&&PreAuditCount==201&&PreMorphCount==235,"parameter IDs changed");
  static_assert(VoiceCounts[5]==32&&extraSpecs[Voices-Engine1].steps==5,"capacity metadata");
  static_assert(sizeof(Engine)<768*1024,"persistent Engine budget");
  for(int old=0;old<6;++old){auto s=defaults();s[Voices]=old/5.;check(voiceCount(s)==VoiceCounts[old],"historical voice encoding changed");}
  for(int capacity:{32})for(int u=0;u<4;++u){
   auto e=std::make_unique<Engine>();auto s=defaults();s[VoiceMode]=1;s[Voices]=1;s[VoicesExtension]=0;s[Unison]=u/3.;e->state=s;e->reset(48000);e->next();
   check(e->voiceLimit==capacity,"new physical-member budget");
   for(int n=0;n<capacity/UnisonCounts[u];++n)e->note(36+n%40,true,.7f,n);e->next();
   check(e->activeVoices()==capacity&&e->steals==0,"new complete-stack capacity");verify(*e);
   e->note(82,true,.7f,200);check(e->activeVoices()==capacity&&e->steals==1,"new capacity steal boundary");verify(*e);
   auto bytes=encode(s);State restored;check(decode(bytes.data(),bytes.size(),restored)&&restored==s,"new voice budget state round trip");
   e->set(Voices,.6);check(e->state[VoicesExtension]==0,"repeated legacy automation did not release voice override");
   // The established bounded topology handoff can defer a live capacity edit.
   for(int n=0;n<2*e->transitionSamples+2;++n)e->next();
   check(e->voiceLimit==8,"legacy voice budget did not settle after bounded transition");verify(*e);
  }
  {auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoicesExtension]=1;e->reset(48000);e->note(60,true);e->next();check(e->activeVoices()==1,"mono capacity allocated extra sounding members");}
  for(int u=0;u<4;++u){auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[Voices]=1;e->state[Unison]=u/3.;e->state[12]=.98;e->reset(48000);e->next();int notes=Engine::MemberCapacity/UnisonCounts[u];
   for(int n=0;n<notes;++n)e->note(36+n%40,true,.7f,n);e->next();check(e->activeVoices()==Engine::MemberCapacity&&e->steals==0,"maximum musical capacity not available");verify(*e);
   e->note(82,true,.7f,200);check(e->steals==1&&e->activeVoices()==Engine::MemberCapacity,"capacity steal count");verify(*e);
   for(int n=0;n<notes;++n)e->note(36+n%40,false,0,n);check(idGate(*e,200),"old note-off killed replacement");e->allOff();for(int n=0;n<Engine::MemberCapacity;++n)e->next();verify(*e);
  }
  uint64_t frames=0;for(double rate:{44100.,48000.,96000.})for(int u=0;u<4;++u){
   auto a=std::make_unique<Engine>(),b=std::make_unique<Engine>();for(auto*e:{a.get(),b.get()}){e->state=defaults();e->state[VoiceMode]=1;e->state[Voices]=1;e->state[Unison]=u/3.;e->state[12]=.98;e->state[Width]=1;e->state[Detune]=.4;e->reset(rate);e->next();for(int n=0;n<Engine::MemberCapacity/UnisonCounts[u];++n)e->note(36+n%40,true,.7f,n);}
   b->scanBoundsEnabled=false;b->retirementLanesEnabled=false;allocations=deallocations=0;watching=true;
#ifdef XSYNTH_COMPARE_INDEPENDENT_NOTES
   b->noteSharingEnabled=false;
#endif
   for(int n=0;n<18000;++n){for(auto*e:{a.get(),b.get()}){
    if(n%173==0)e->note(48+(n/173)%24,true,.6f,1000+n/173);
    if(n%173==90)e->note(48+(n/173)%24,false,0,1000+n/173);
    if(n==2048)e->set(Sustain,1);if(n==4096)e->set(Sostenuto,1);if(n==6000)e->set(Sustain,0);if(n==7000)e->set(Sostenuto,0);
    if(n==8000)e->set(Unison,1./3.);if(n==9000)e->set(Unison,2./3.);if(n==10000)e->set(Unison,1);if(n==11000)e->set(Unison,0);if(n==12000)e->set(Unison,1);
    if(n==13000)e->allOff();if(n==15000)e->set(Voices,.6);if(n==16000)e->set(Voices,1);
    e->next();verify(*e);
   }
   if(std::memcmp(&a->preOutputLeft,&b->preOutputLeft,4)||std::memcmp(&a->preOutputRight,&b->preOutputRight,4)){
    std::cerr<<std::setprecision(17)<<"rate="<<rate<<" startU="<<u<<" frame="<<n<<" L="<<a->preOutputLeft<<'/'<<b->preOutputLeft<<" R="<<a->preOutputRight<<'/'<<b->preOutputRight<<" topology="<<a->topologyTailRemaining<<" lanes="<<a->retirementLaneFrames<<'\n';
    for(int i=0,k=0;i<Engine::MemberCapacity&&k<4;++i){const auto&v=a->pool[i];const auto&w=b->pool[i];if(std::memcmp(v.phase,w.phase,sizeof(v.phase))||std::memcmp(v.highFilter,w.highFilter,sizeof(v.highFilter))){std::cerr<<"main "<<i<<" phase "<<v.phase[0]<<'/'<<w.phase[0]<<" filter "<<v.highFilter[0]<<'/'<<w.highFilter[0]<<" EG "<<v.eg[0].value<<'/'<<w.eg[0].value<<'\n';++k;}}
    for(int i=0,k=0;i<Engine::MemberCapacity&&k<4;++i){const auto&v=a->topologyVoices[i];const auto&w=b->topologyVoices[i];if(std::memcmp(v.phase,w.phase,sizeof(v.phase))||std::memcmp(v.highFilter,w.highFilter,sizeof(v.highFilter))){std::cerr<<"old "<<i<<" phase "<<v.phase[0]<<'/'<<w.phase[0]<<" filter "<<v.highFilter[0]<<'/'<<w.highFilter[0]<<" EG "<<v.eg[0].value<<'/'<<w.eg[0].value<<'\n';++k;}}
    throw std::runtime_error("bounded/retirement optimization changed audio");
   }
   check(a->assetOwners()==b->assetOwners(),"bounded ownership scan lost an asset owner");check(a->steals==b->steals&&a->retireOverflows==b->retireOverflows,"allocator changed under scan optimization");++frames;}
   watching=false;check(!allocations&&!deallocations,"render/event path allocated or freed");
  }
  // Same pitch overlaps with free capacity. Old note IDs and pedals remain independent.
  for(int u=0;u<4;++u)for(int pedal:{Sustain,Sostenuto}){auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[Voices]=1;e->state[Unison]=u/3.;e->reset(48000);e->note(60,true,.7,10);for(int n=0;n<1000;++n)e->next();e->set(pedal,1);e->note(60,true,.7,11);check(e->steals==0&&e->activeVoices()==2*UnisonCounts[u],"same-pitch overlap policy changed");e->note(60,false,0,10);check(idGate(*e,11),"old same-pitch note ID released new note");e->set(pedal,0);check(!idGate(*e,10)&&idGate(*e,11),"pedal release confused note identities");e->note(60,false,0,11);check(!idGate(*e,11),"same-pitch gate stuck");}
  std::cout<<"PASS capacity32: U1/U2/U4/U8=32/16/8/4 musical notes; "<<frames<<" exact stereo frames at3 rates; full-capacity lane masks, transitions, release tails, pedals, note IDs, bounded scans; zero allocations/frees. Engine="<<sizeof(Engine)<<" bytes\n";
 }
};}
int main(){try{_mm_setcsr(_mm_getcsr()|0x8040);xs::DspValidationProbe::run();return 0;}catch(const std::exception&e){watching=false;std::cerr<<e.what()<<'\n';return 1;}}
