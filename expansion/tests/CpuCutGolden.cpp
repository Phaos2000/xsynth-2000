// GPL-2.0-or-later. Integration-tree variant. Offline exactness oracle, never in plugin (cloud work 2026-12-06).
// Renders every audio destination x 3 sources x 2 signed amounts (LFO 1/EG2/Note Random),
// 15 sources -> VCF Cutoff, and 24 mixed 12-route patches through the same note script
// as CpuCutRoutes, and prints one 64-bit FNV hash of the stereo output per case.
// Two builds are bit-identical on a case when their hashes match.
// Usage: cpu_cut_golden <distortion 0..10> [shard] [shards]
#include "Core.h"
#ifdef XSYNTH_WORKER_THREADS
#ifdef _WIN32
#include "GroupWorkers.h"
#else
#include "PortableWorkers.h"
#endif
#endif
#include <iostream>
#include <iomanip>
#include <string>
#include <vector>
#include <memory>
#include <cstring>
#include <cstdlib>
#include <stdexcept>
#include <xmmintrin.h>
namespace{
xs::State baseState(int distortion){
 auto s=xs::defaults();
 s[xs::VoiceMode]=1;s[xs::VoicesExtension]=1;s[xs::Unison]=1;s[xs::Detune]=.6;s[xs::Width]=1;
 for(int o=0;o<2;++o){s[xs::oscParam(o,0)]=.5;s[xs::oscParam(o,1)]=(o?8:0)/65535.;s[xs::oscParam(o,3)]=.37;s[xs::oscParam(o,4)]=1;s[xs::oscParam(o,5)]=1;}
 s[xs::XMode]=.5;s[xs::XDepth]=.3;s[xs::MixerMode]=.4;s[7]=.5;
 s[21]=.45;s[22]=.6;s[28]=1;s[xs::VcfRoute]=.5;s[xs::VcfBCutoff]=.5;s[xs::VcfBResonance]=.5;s[xs::VcfBSlope]=1;s[xs::VcfBType]=2./3;
 s[xs::DistMode]=distortion/10.;s[xs::DistDrive]=1;s[xs::DistMix]=1;
 s[12]=.9;s[18]=.9;s[13]=.3;s[14]=.5;s[19]=.3;s[20]=.5;
 for(int l=0;l<4;++l){s[xs::lfoParam(l,0)]=.55+.1*l;s[xs::lfoParam(l,1)]=.03;s[xs::lfoParam(l,2)]=.2;}
 return s;
}
struct Case{
 std::string name;xs::State s;xs::table::Document doc{};
 std::array<int,xs::MatrixSlots> sources{},destinations{};
 bool requiresSerial=false;
};
// Integration route encoding: document-owned LFO modifiers, extra LFO
// targets, sustain, B filter, position, detune, expanded/new-matrix routes.
void route(Case&k,int slot,int source,int destination,double amount){
 auto&s=k.s;
 k.sources[slot]=source;k.destinations[slot]=destination;
 k.requiresSerial|=destination==10||destination==26||destination==27||destination>=xs::LfoModifierDestinationFirst;
 xs::writeSource([&](int id,double value){s[id]=value;},slot,source);
 int d=destination;
 if(d>=xs::DestinationCount){s[xs::LfoTargetFirst+slot]=xs::lfoTargetIndex(d)/3.;d=xs::lfoTargetBase(d);}
 if(d>=xs::LfoModifierDestinationFirst)k.doc.matrixTargets[slot]=uint8_t(d);
 else if(d==46||d==47)s[xs::SustainRouteFirst+slot]=(d-45)/2.;
 else if(d==44||d==45)s[xs::BFilterRouteFirst+slot]=(d-43)/2.;
 else if(d==42||d==43)s[xs::PositionRouteFirst+slot]=(d-41)/2.;
 else if(slot<6){if(d==41)s[xs::DetuneRouteFirst+slot]=1;else s[xs::ExpandedDestinationFirst+slot]=(d+1)/41.;}
 else s[xs::matrixId(slot,1)]=d/41.;
 // Matrix amounts are normalized host values; a negative signed amount
 // cannot be passed directly to Engine::set (it rejects invalid values).
 s[xs::matrixId(slot,2)]=(amount+1.)*.5;
}
std::string destName(int d){return d<xs::DestinationCount?std::string(xs::Destinations[d]):"LFO"+std::to_string(xs::lfoTargetIndex(d)+1)+" target "+std::to_string(d);}
std::vector<Case> cases(int distortion){
 // Keep the direct-note audio fixtures and their indices stable. ARP Gate,
 // Chance, and Accent only affect the scheduler, which this harness bypasses.
 std::vector<Case> c;const int sources[3]={1,3,9};const double amounts[2]={.7,-.45};
 for(int d=0;d<xs::LfoGlobalDestinationEnd;++d)for(int src:sources)for(double amount:amounts){
  Case k{std::string(xs::Sources[src])+" -> "+destName(d)+(amount<0?" (neg)":""),baseState(distortion)};route(k,0,src,d,amount);c.push_back(std::move(k));}
 for(int src=1;src<xs::SourceCount;++src){Case k{std::string(xs::Sources[src])+" -> VCF Cutoff",baseState(distortion)};route(k,0,src,8,.7);c.push_back(std::move(k));}
 for(int seed=0;seed<24;++seed){Case k{"12 mixed routes, seed "+std::to_string(seed),baseState(distortion)};
  for(int slot=0;slot<12;++slot)route(k,slot,1+(slot*7+seed*3)%(xs::SourceCount-1),(slot*11+seed*5)%xs::LfoGlobalDestinationEnd,((slot+seed)%5-2)*.3+.1);c.push_back(std::move(k));}
 {Case k{"no route",baseState(distortion)};c.push_back(std::move(k));}
 return c;
}
// Notes start, some release, new notes arrive (6 notes x unison 8 > 32 members,
// so voices are stolen), all release. Same script as CpuCutRoutes/CpuThreadsCheck.
uint64_t render(const Case&k,void*workers,unsigned&parallel){
 auto engine=std::make_unique<xs::Engine>();auto&e=*engine;e.setAssets(&xs::table::factoryBank(),&k.doc);e.reset(48000);e.transport(125,true,0,true);
 for(int i=0;i<xs::Count;++i)e.set(i,k.s[i]);
 // Assert that each label really corresponds to its requested, nonzero route
 // after the production setter's normalization and document target override.
 for(int slot=0;slot<xs::MatrixSlots;++slot)if(k.sources[slot]){
  const int destination=xs::effectiveRouteDestination(xs::routeDestination(e.state,slot),k.doc.matrixTargets[slot]);
  if(xs::effectiveSource(e.state,slot)!=k.sources[slot]||destination!=k.destinations[slot]||e.state[xs::matrixId(slot,2)]!=k.s[xs::matrixId(slot,2)]||e.state[xs::matrixId(slot,2)]==.5)
   throw std::runtime_error("Golden route not applied: "+k.name);
 }
#ifdef XSYNTH_WORKER_THREADS
 e.attachWorkers(static_cast<xs::GroupRunner*>(workers));
#else
 (void)workers;
#endif
 uint64_t h=1469598103934665603ull;auto mix=[&](float f){uint32_t b;std::memcpy(&b,&f,4);h=(h^b)*1099511628211ull;};
 const int events[4]={0,24000,33600,52800};
 const bool arpMod=std::any_of(k.sources.begin(),k.sources.end(),[](int source){return source>=14;});
 const int modEvents[]={0,63,65,7123,24000,32007,52800,68765};
 const float modA[]={-.8f,.25f,1.f,-.45f,0.f,.6f,-1.f,.4f},modB[]={.35f,-1.f,0.f,.8f,-.7f,1.f,.25f,-.3f};
 int n=0;std::vector<float>L(64),R(64);
 while(n<96000){
  if(n==0){const int p[4]={48,55,60,64};for(int q=0;q<4;++q)e.note(p[q],true,.6f+.1f*q,q+1);}
  if(n==24000){e.note(55,false,0,2);e.note(64,false,0,4);}
  if(n==33600){e.note(67,true,.9f,5);e.note(43,true,.4f,6);}
  if(n==52800){e.note(48,false,0,1);e.note(60,false,0,3);e.note(67,false,0,5);e.note(43,false,0,6);}
  int next=96000;for(int t:events)if(t>n&&t<next)next=t;
  if(arpMod)for(int j=0;j<int(sizeof modEvents/sizeof *modEvents);++j){
    if(modEvents[j]==n)e.setArpMods(modA[j],modB[j]);
    if(modEvents[j]>n&&modEvents[j]<next)next=modEvents[j];
  }
#ifdef XSYNTH_SUBBLOCK
  // Sub-block API: render up to 64 samples per call, never across an event.
  int count=std::min(64,next-n);count=e.nextBlock(L.data(),R.data(),count);
  for(int q=0;q<count;++q){mix(L[q]);mix(R[q]);}n+=count;
#else
  for(;n<next;++n){e.next();mix(e.outputLeft());mix(e.outputRight());}
#endif
 }
#ifdef XSYNTH_WORKER_THREADS
 parallel=e.parallelSampleCount();
 if(k.requiresSerial&&parallel)throw std::runtime_error("Feedback-coupled route used the parallel engine: "+k.name);
 if(e.blockHazardCount())throw std::runtime_error("Unexpected shared-group dependency inside a parallel block: "+k.name);
#else
 parallel=0;
#endif
 return h;
}
}
int main(int argc,char**argv){
 _mm_setcsr(_mm_getcsr()|0x8040);
 int distortion=argc>1?std::atoi(argv[1]):6,shard=argc>2?std::atoi(argv[2]):0,shards=argc>3?std::atoi(argv[3]):1;
 void*workers=nullptr;
#ifdef XSYNTH_WORKER_THREADS
 int helpers=std::getenv("XSYNTH_WORKERS")?std::atoi(std::getenv("XSYNTH_WORKERS")):1;
 std::unique_ptr<xs::GroupRunner> pool;
 if(helpers>0){
 #ifdef _WIN32
  // Exercise the actual WaitOnAddress worker pool in Windows CI, without
  // elevating the test thread priority.
  pool=std::make_unique<xs::GroupWorkers>(helpers,false);
 #else
  pool=std::make_unique<xs::PortableWorkers>(helpers);
 #endif
  workers=pool.get();
 }
#endif
 auto list=cases(distortion);
 for(size_t i=0;i<list.size();++i)if(int(i%shards)==shard){unsigned parallel=0;uint64_t h=render(list[i],workers,parallel);
  std::cout<<std::setw(4)<<i<<' '<<std::hex<<std::setw(16)<<std::setfill('0')<<h<<std::dec<<std::setfill(' ')<<' '<<std::setw(6)<<parallel<<' '<<list[i].name<<std::endl;}
 return 0;
}
