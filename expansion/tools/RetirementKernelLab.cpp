// GPL-2.0-or-later. Paired, isolated outgoing-kernel timing; no audio device.
#define NOMINMAX
#include "Core.h"
#include "CpuAuditAffinity.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <chrono>
namespace xs {struct DspValidationProbe {
 static void run(const State&s,const table::Document&doc,const std::filesystem::path&out){
  std::ofstream csv(out/"retirement-kernel.csv");csv<<"unison,groups,round,lanes,frames_per_fade,median_fade_us,p95_fade_us,cycles_per_member_sample,lane_calls,checksum\n";
  for(int u:{2,3})for(int groups:{1,2}){auto e=std::make_unique<Engine>();e->setAssets(&table::factoryBank(),&doc);e->state=s;e->state[VoiceMode]=e->state[Voices]=e->state[Width]=1;e->state[Unison]=u/3.;e->state[12]=.98;e->reset(48000);e->transport(125,true,0,true,true);e->next();int size=UnisonCounts[u],notes=int(e->pool.size())/size;
   for(int n=0;n<notes;++n)e->note(36+n%40,true,.7,n);for(int n=0;n<8192;++n)e->next();for(int n=0;n<notes;++n)e->note(36+n%40,false,0,n);for(int n=0;n<512;++n)e->next();for(int n=0;n<groups;++n)e->note(72+n*3,true,.7,200+n);
   auto saved=e->retirePool;int frames=saved[0].total;if(!saved[0].count)throw std::runtime_error("kernel did not retire");
   for(int round=0;round<9;++round)for(int order=0;order<2;++order){bool lanes=(order+round)%2;e->retirementLanesEnabled=lanes;unsigned calls=e->retirementLaneFrames;std::vector<double>times;ULONG64 totalCycles=0;float checksum=0;
    for(int repeat=0;repeat<500;++repeat){e->retirePool=saved;ULONG64 a=0,b=0;QueryThreadCycleTime(GetCurrentThread(),&a);auto start=std::chrono::steady_clock::now();float sum=0;for(int f=0;f<frames;++f){float mono=0,left=0,right=0;e->renderRetirements(mono,left,right);sum+=mono+left+right;}double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();QueryThreadCycleTime(GetCurrentThread(),&b);totalCycles+=b-a;times.push_back(us);checksum+=sum;}
    std::sort(times.begin(),times.end());if(!std::isfinite(checksum)||e->numericalFaults)throw std::runtime_error("kernel numeric fault");if(lanes&&e->retirementLaneFrames==calls)throw std::runtime_error("kernel lanes not exercised");
    csv<<size<<','<<groups<<','<<round<<','<<lanes<<','<<frames<<','<<times[times.size()/2]<<','<<times[size_t(times.size()*.95)]<<','<<double(totalCycles)/(500*frames*size*groups)<<','<<e->retirementLaneFrames-calls<<','<<checksum<<'\n';csv.flush();
   }
  }
 }
};}
int main(int argc,char**argv){try{if(argc!=3)throw std::runtime_error("preset output");_mm_setcsr(_mm_getcsr()|0x8040);cpuAudit::pin();std::filesystem::path out=argv[2];std::filesystem::create_directories(out);std::ifstream f(argv[1],std::ios::binary);std::vector<uint8_t>b{std::istreambuf_iterator<char>(f),{}};xs::State s;xs::table::Document d;if(!xs::decodeDocument(b.data(),b.size(),s,d))throw std::runtime_error("decode");xs::DspValidationProbe::run(s,d,out);std::cout<<"PASS paired outgoing-kernel timings: U4/U8,1/2 outgoing groups,9 alternating rounds,500 fades per measurement.\n";return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
