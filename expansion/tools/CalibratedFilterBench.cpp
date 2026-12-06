// GPL-2.0-or-later. Matched production before/after engine benchmark.
#ifndef XSYNTH_ENGINE_HEADER
#define XSYNTH_ENGINE_HEADER "Core.h"
#endif
#include XSYNTH_ENGINE_HEADER
#include "CpuAuditAffinity.h"
#include <chrono>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <iomanip>
#include <memory>
#include <xmmintrin.h>
namespace xs {struct DspValidationProbe {
 static unsigned faults(const Engine&e){return e.numericalFaults;}static size_t voiceBytes(){return sizeof(Engine::Voice);}static size_t engineBytes(){return sizeof(Engine);}static size_t groupBytes(){return sizeof(Engine::Group);}
 static void kernels(const std::filesystem::path&out){
  std::ofstream csv(out/"filter-kernel.csv");csv<<"type,stages,requested_hz,lanes,repeat,ns_per_member_sample,cycles_per_member_sample\n"<<std::setprecision(12);auto engine=std::make_unique<Engine>();volatile float sink=0;
  for(int type=0;type<4;++type)for(int stages:{1,2})for(float cut:{1000.f,4800.f,15000.f})for(int count:{1,8,128})for(int repeat=0;repeat<5;++repeat){
   std::vector<Engine::Voice>v(count);for(auto&voice:v){voice.types.reset(type);voice.slope.reset(stages-1);voice.damping=float(physical(22,.9));
#if defined(XSYNTH_FILTER_BASELINE)
    voice.g=std::min(.825f,float(2*Pi)*cut/48000);voice.highG=highcut::coefficient(cut,48000);voice.highBlend=highcut::weight(cut,48000);
#else
    voice.highG=highcut::calibrated(cut,48000,voice.damping,type,stages);
#endif
   }
   float inputs[1024];for(int i=0;i<1024;++i)inputs[i]=float(.001*std::sin(i*.017));
   auto render=[&](int frame){if(count==1)sink=engine->filter(v[0],inputs[frame&1023]);else for(int k=0;k<count;k+=4){Engine::Voice*lanes[4]={&v[k],&v[k+1],&v[k+2],&v[k+3]};Engine::PreparedVoice p[4];for(int j=0;j<4;++j)p[j]={inputs[(frame+j)&1023],1};float output[4];Engine::filterBatch<4>(lanes,p,v[0],output);sink=output[0]+output[1]+output[2]+output[3];}};
   for(int i=0;i<1024;++i)render(i);ULONG64 c0=0,c1=0;QueryThreadCycleTime(GetCurrentThread(),&c0);auto at=std::chrono::steady_clock::now();for(int i=0;i<32768;++i)render(i);double ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-at).count();QueryThreadCycleTime(GetCurrentThread(),&c1);
   csv<<type<<','<<stages<<','<<cut<<','<<count<<','<<repeat<<','<<ns/(32768*count)<<','<<double(c1-c0)/(32768*count)<<'\n';
  }
  std::cout<<"Completed 360 isolated production filter-kernel cases\n";
 }
};}

int main(int argc,char**argv){if(argc!=2&&argc!=3)return 2;_mm_setcsr(_mm_getcsr()|0x8040);cpuAudit::pin();std::filesystem::path out=argv[1];std::filesystem::create_directories(out);if(argc==3){xs::DspValidationProbe::kernels(out);return 0;}
 std::ofstream memory(out/"memory.csv");memory<<"engine_bytes,voice_bytes,group_bytes\n"<<xs::DspValidationProbe::engineBytes()<<','<<xs::DspValidationProbe::voiceBytes()<<','<<xs::DspValidationProbe::groupBytes()<<'\n';
 std::ofstream csv(out/"engine-cpu.csv");csv<<"sample_rate,block,unison,notes,modulated,table,repeat,median_us,p95_us,worst_us,cycles_per_block,active,faults\n"<<std::setprecision(12);
 for(int sr:{48000,96000})for(int block:{64,128})for(auto c:{std::pair<int,int>{0,1},{3,1},{3,16},{0,128}})for(int mod:{0,1})for(int table:{0,1})for(int repeat=0;repeat<3;++repeat){
 auto e=std::make_unique<xs::Engine>();e->setAssets(&xs::table::factoryBank());e->state=xs::defaults();e->state[xs::VoiceMode]=1;e->state[xs::Voices]=1;e->state[xs::Unison]=c.first/3.;e->state[xs::Keytrack]=0;e->state[21]=4800./22000;e->state[22]=.9;e->state[28]=1;e->state[6]=mod?.8:0;e->state[4]=xs::normalized(4,3);
 if(table){e->state[xs::XMode]=1;e->state[xs::XDepth]=.35;}
 if(table)for(int o=0;o<2;++o){e->state[xs::oscParam(o,0)]=.5;e->state[xs::oscParam(o,1)]=0;e->state[xs::oscParam(o,4)]=1;}
 e->reset(sr);for(int n=0;n<c.second;++n)e->note(36+n%36,true,.7f,n);for(int i=0;i<4096;++i)e->next();std::vector<double>times;ULONG64 cycles=0;volatile float sink=0;
 for(int frame=0;frame<8192;frame+=block){ULONG64 c0=0,c1=0;QueryThreadCycleTime(GetCurrentThread(),&c0);auto at=std::chrono::steady_clock::now();for(int i=0;i<block;++i)sink=e->next();times.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-at).count());QueryThreadCycleTime(GetCurrentThread(),&c1);cycles+=c1-c0;}
 std::sort(times.begin(),times.end());csv<<sr<<','<<block<<','<<xs::UnisonCounts[c.first]<<','<<c.second<<','<<mod<<','<<table<<','<<repeat<<','<<times[times.size()/2]<<','<<times[size_t(.95*times.size())]<<','<<times.back()<<','<<double(cycles)/times.size()<<','<<e->activeVoices()<<','<<xs::DspValidationProbe::faults(*e)<<'\n';}
 std::cout<<"Completed 192 matched analytic/TABLE engine cases\n";
}
