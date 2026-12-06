// GPL-2.0-or-later. Offline scaling and sampled-frame exclusive-cycle profiler.
#define NOMINMAX
#include "EngineCycleProfile.h"
#ifndef XSYNTH_ENGINE_HEADER
#define XSYNTH_ENGINE_HEADER "Core.h"
#endif
#include XSYNTH_ENGINE_HEADER
#include <windows.h>
#include "CpuAuditAffinity.h"
#include <chrono>
#include <memory>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <numeric>
#include <iomanip>
#include <xmmintrin.h>
#include <cstdlib>
#include <cstdio>
namespace xs {struct DspValidationProbe {
 static int logical(const Engine&e){int n=0;if(e.groupLive){for(auto&g:e.groups)n+=g.active;}else n=e.activeVoices();return n;}
 static int tails(const Engine&e){int n=0;for(auto&r:e.retirePool)n+=r.count;return n;}
 static int extra(const Engine&e){return e.topologyExtraRenders;}
};}
void check(bool b,const char*s){if(!b)throw std::runtime_error(s);}
constexpr int Rate=48000;
int Block=128,MeasurementFrames=4096;
const char*scenes[]={"EXACT","STATIC","CLASSIC","CLEAN","RASTER","ROM_HOLD","ROM_LINEAR","ROM_BAND","USER_HOLD","USER_LINEAR","USER_BAND","FM","PM","SYNC","WIDTH","MOD12","CONTROLLERS"};
void setup(xs::Engine&e,xs::State state,const xs::table::Document&doc,int scene,int unison,int notes){
 e.setAssets(&xs::table::factoryBank(),&doc);state[xs::Unison]=unison/3.;state[xs::Voices]=1;state[xs::VoiceMode]=1;
 if(scene){for(int l=0;l<4;++l)state[xs::lfoParam(l,1)]=state[xs::lfoParam(l,2)]=0;for(int i=0;i<xs::MatrixSlots;++i){state[xs::matrixId(i)]=state[xs::SourceExtensionFirst+i]=state[xs::PositionRouteFirst+i]=0;}state[xs::XMode]=0;state[27]=0;state[xs::Width]=0;}
 if(scene>=2){state[24]=.4;state[25]=.6;state[7]=.5;state[xs::Keytrack]=0;state[21]=.7;
  for(int o=0;o<2;++o){state[xs::oscParam(o,0)]=0;state[xs::Engine1+o]=scene==3?1:0;state[xs::RasterFirst+o]=scene==4?1:0;
   if(scene>=5&&scene<=10){state[xs::oscParam(o,0)]=scene<=7?.5:1;state[xs::oscParam(o,1)]=(o?8:0)/65535.;state[xs::oscParam(o,2)]=0;state[xs::oscParam(o,3)]=.37;state[xs::oscParam(o,4)]=((scene-5)%3)/2.;state[xs::oscParam(o,5)]=1;}}
  if(scene==11||scene==12){state[xs::XMode]=(scene-10)/2.;state[xs::XDepth]=.35;}
  if(scene==13)state[27]=1;
  if(scene==14)state[xs::Width]=1;
  if(scene==16)for(int o=0;o<2;++o){state[xs::oscParam(o,0)]=o?.5:1;state[xs::oscParam(o,2)]=0;state[xs::oscParam(o,1)]=0;state[xs::oscParam(o,3)]=.37;state[xs::oscParam(o,4)]=0;state[xs::oscParam(o,5)]=1;}
  if(scene==15){for(int l=0;l<4;++l){state[xs::lfoParam(l,1)]=.01;state[xs::lfoParam(l,2)]=.02;}for(int r=0;r<12;++r){state[xs::matrixId(r)]=.1;state[xs::SourceExtensionFirst+r]=(r%4)/3.;state[xs::matrixId(r,2)]=.55;if(r<6)state[xs::ExpandedDestinationFirst+r]=((r%2?8:0)+1)/41.;else state[xs::matrixId(r,1)]=(r%2?8:0)/41.;}}
 }
 e.state=state;e.reset(Rate);e.transport(125,true,0,true,true);for(int n=0;n<notes;++n)e.note(48+n*3,true,.7f,n);for(int n=0;n<4096;++n)e.next();
}
uint64_t hash(uint64_t h,float x){check(std::isfinite(x),"nonfinite");uint32_t bits;std::memcpy(&bits,&x,4);return (h^bits)*1099511628211ull;}
int main(int argc,char**argv){try{check(argc>=4&&argc<=6,"scale|profile preset output [64|128] [measured frames]");if(argc>=5)Block=std::stoi(argv[4]);if(argc>=6)MeasurementFrames=std::stoi(argv[5]);check((Block==64||Block==128)&&MeasurementFrames>=4096&&MeasurementFrames<=262144&&MeasurementFrames%Block==0,"measurement geometry");_mm_setcsr(_mm_getcsr()|0x8040);auto affinity=cpuAudit::pin();
 std::filesystem::path out=argv[3];std::filesystem::create_directories(out);std::ifstream f(argv[2],std::ios::binary);std::vector<uint8_t>bytes{std::istreambuf_iterator<char>(f),{}};xs::State saved;xs::table::Document doc;check(xs::decodeDocument(bytes.data(),bytes.size(),saved,doc),"preset");
 std::ofstream environment(out/"timing-environment.txt");environment<<"Benchmark affinity mask="<<affinity<<"; block="<<Block<<"; measured frames="<<MeasurementFrames<<"; 48k/125BPM; above-normal benchmark thread. Shared desktop background remains possible.\n";
 if(!doc.slots[0]){std::vector<float>a(2048*16);for(int k=0;k<16;++k)for(int i=0;i<2048;++i)a[k*2048+i]=float(.5*std::sin(2*xs::Pi*i/2048)+k/75.*std::sin(14*xs::Pi*i/2048));doc.slots[0]=xs::table::prepareUser(std::move(a),2048,16,"ORIGINAL SYNTHETIC AUDIT TABLE");}
 bool profile=std::string(argv[1])=="profile";std::ofstream timing(out/"scaling.csv"),parts(out/"subsystems.csv");timing<<"scene,unison,requested_notes,physical_voices,sounding_notes,repeat,median_block_us,p95_block_us,mean_thread_cycles,cycles_per_physical_frame,audio_hash\n";parts<<"scene,phase,subsystem,sampled_calls,inclusive_cycles,exclusive_cycles\n";
 int selectedScene=-1,selectedUnison=-1,selectedNotes=-1;const char*caseFilter=std::getenv("XSYNTH_AUDIT_CASE");
 if(caseFilter)check(std::sscanf(caseFilter,"%d,%d,%d",&selectedScene,&selectedUnison,&selectedNotes)==3,"audit case: scene-index,unison-count,requested-notes");
 for(int scene=0;scene<int(std::size(scenes));++scene)for(int u=0;u<4;++u)for(int notes:{1,2,4,8}){
  if(caseFilter&&(scene!=selectedScene||xs::UnisonCounts[u]!=selectedUnison||notes!=selectedNotes))continue;
  if(profile&&(u!=3||notes!=4))continue;
  int repeats=profile?1:3;for(int repeat=0;repeat<repeats;++repeat){auto e=std::make_unique<xs::Engine>();setup(*e,saved,doc,scene,u,notes);int voices=e->activeVoices(),logical=xs::DspValidationProbe::logical(*e);std::vector<double>times;ULONG64 totalCycles=0;uint64_t audio=1469598103934665603ull;engineProfile::counters={};uint32_t rng=0x29109;int frames=profile?65536:MeasurementFrames;
   for(int start=0;start<frames;start+=Block){e->transport(125,true,(start+4096)*125./(60*Rate),true,true);if(scene==16){int tick=start/Block;e->set(21,.3+.6*(tick%5)/4.);e->set(22,.7*(tick%4)/3.);e->set(23,.3+.4*(tick%3)/2.);}ULONG64 c0=0,c1=0;QueryThreadCycleTime(GetCurrentThread(),&c0);auto at=std::chrono::steady_clock::now();
    for(int i=0;i<Block;++i){rng=rng*1664525u+1013904223u;engineProfile::enabled=profile&&((rng>>24)&63)==0;e->next();audio=hash(hash(audio,e->outputLeft()),e->outputRight());}engineProfile::enabled=false;
    double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-at).count();QueryThreadCycleTime(GetCurrentThread(),&c1);totalCycles+=c1-c0;times.push_back(us);
   }
   std::sort(times.begin(),times.end());timing<<scenes[scene]<<','<<xs::UnisonCounts[u]<<','<<notes<<','<<voices<<','<<logical<<','<<repeat<<','<<times[times.size()/2]<<','<<times[size_t(.95*(times.size()-1))]<<','<<double(totalCycles)/times.size()<<','<<double(totalCycles)/frames/std::max(1,voices)<<','<<audio<<'\n';timing.flush();
   if(profile){for(int id=0;id<engineProfile::Count;++id){auto c=engineProfile::counters[id];parts<<scenes[scene]<<",settled,"<<engineProfile::Names[id]<<','<<c.calls<<','<<c.inclusive<<','<<c.exclusive<<'\n';}engineProfile::counters={};
    for(int n=0;n<16384;++n){rng=rng*1664525u+1013904223u;engineProfile::enabled=((rng>>24)&63)==0||n==2048||n==4096||n==8192;if(n==2048)for(int k=0;k<8;++k)e->note(60+k,true,.7f,100+k);if(n==4096)e->set(xs::Unison,1./3.);if(n==8192)e->set(xs::Unison,1);e->next();}engineProfile::enabled=false;
    for(int id=0;id<engineProfile::Count;++id){auto c=engineProfile::counters[id];parts<<scenes[scene]<<",steal_and_live_unison,"<<engineProfile::Names[id]<<','<<c.calls<<','<<c.inclusive<<','<<c.exclusive<<'\n';}parts.flush();
   }
  }
  if(u==3&&notes==4)std::cout<<scenes[scene]<<" done\n";
 }
 std::cout<<"PASS Engine bytes="<<sizeof(xs::Engine)<<" profile="<<profile<<"; physical capacity always reported, no device I/O\n";return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
