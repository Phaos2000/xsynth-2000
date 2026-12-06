// GPL-2.0-or-later. Complete VST3 callback engineering-variant comparisons.
#define main unused_host_entry
#include "../tests/ProductionHostPerformance.cpp"
#undef main
#include "CpuAuditAffinity.h"
#include "ProtectState.h"
#include <iomanip>
int main(int argc,char**argv){try{
 require(argc==5||argc==6,"raw DLL,ON DLL,OFF DLL,output CSV,[production]");cpuAudit::pin();_mm_setcsr(_mm_getcsr()|0x8040);Module ma(argv[1]),mb(argv[2]),mc(argv[3]);Runtime raw(ma),on(mb),off(mc);std::ofstream csv(argv[4]);csv<<"rate,block,unison,notes,table,scenario,repeat,raw_median_us,on_median_us,delayed_off_median_us,on_p95_us,on_worst_us,reported_latency,quiet_exact,delayed_off_exact\n"<<std::setprecision(12);
 for(int sr:{44100,48000,96000,192000})for(int block:{64,128})for(int u:{0,3})for(int count:{1,16})for(int table:{0,1})for(int scenario=0;scenario<3;++scenario)for(int rep=0;rep<2;++rep){
  auto s=stateFor(table?7:0,16,2);s[xs::VoiceMode]=1;s[xs::Voices]=1;s[xs::Unison]=u/3.;s[23]=scenario==0?.025:scenario==1?.15:1;s[22]=scenario==0?.5:1;s[21]=.02;
  raw.configure(s,sr,block,count);on.configure(s,sr,block,count);off.configure(s,sr,block,count);
  if(argc==6){auto bytes=xs::protect::encodeHost(s,{},true);MemoryStream stream(bytes.data(),bytes.size());require(on.component->setState(&stream)==kResultOk,"production ON state");}
  // Finish the intentional2ms control crossfade before steady-state peak checks.
  for(int n=0;n<int(std::round(sr*.002))+block;n+=block){raw.process();on.process();off.process();}
  int latency=on.processor->getLatencySamples();require(latency==32+int(std::round(sr*.001)),"reported causal latency");require(off.processor->getLatencySamples()==latency&&raw.processor->getLatencySamples()==0,"OFF latency policies");
  std::vector<float>reference,protectedAudio,delayed;for(int n=0;n<2048;n+=block){raw.process();on.process();off.process();reference.insert(reference.end(),raw.left.begin(),raw.left.begin()+block);protectedAudio.insert(protectedAudio.end(),on.left.begin(),on.left.begin()+block);delayed.insert(delayed.end(),off.left.begin(),off.left.begin()+block);}
  for(float value:protectedAudio)require(std::abs(value)<=std::pow(10.,-1./20)+1e-6,"actual DLL sample ceiling");
  bool quietExact=true,offExact=true;for(int i=latency;i<int(reference.size());++i){offExact&=reference[i-latency]==delayed[i];if(scenario==0)quietExact&=reference[i-latency]==protectedAudio[i];}require(offExact,"DLL delayed-OFF raw mismatch");if(scenario==0)require(quietExact,"DLL quiet delayed identity");
  Stats a{},b{},c{};auto run=[&](Runtime&r){std::vector<double>time;for(int n=0;n<128;++n){ParameterChanges changes;if(scenario==1){int32 ix=0,point=0;auto*q=changes.addParameterData(xs::hostId(23),ix);q->addPoint(0,n%32==0?1:.025,point);}time.push_back(r.process(scenario==1?&changes:nullptr));if(&r==&on)for(int i=0;i<block;++i)require(std::abs(r.left[i])<=std::pow(10.,-1./20)+1e-6,"timed DLL sample ceiling");}return stats(time);};
  if(argc==6){
   // Interleave matched callbacks to reduce clock/load drift between128-call runs.
   std::vector<double>times[3];for(auto&t:times)t.reserve(128);
   Runtime*runtime[]={&raw,&on,&off};
   for(int n=0;n<128;++n){ParameterChanges changes;if(scenario==1){int32 ix=0,point=0;changes.addParameterData(xs::hostId(23),ix)->addPoint(0,n%32==0?1:.025,point);}
    for(int position=0;position<3;++position){int index=rep?2-position:position;times[index].push_back(runtime[index]->process(scenario==1?&changes:nullptr));}
    for(int i=0;i<block;++i)require(std::abs(on.left[i])<=std::pow(10.,-1./20)+1e-6,"interleaved DLL sample ceiling");
   }
   a=stats(times[0]);b=stats(times[1]);c=stats(times[2]);
  }else if(rep){c=run(off);b=run(on);a=run(raw);}else{a=run(raw);b=run(on);c=run(off);}
  csv<<sr<<','<<block<<','<<(u?8:1)<<','<<count<<','<<table<<','<<scenario<<','<<rep<<','<<a.median<<','<<b.median<<','<<c.median<<','<<b.p95<<','<<b.worst<<','<<latency<<','<<quietExact<<','<<offExact<<'\n';
 }
 std::cout<<"PASS complete-DLL latency/OFF/quiet checks and384 paired workload observations\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
