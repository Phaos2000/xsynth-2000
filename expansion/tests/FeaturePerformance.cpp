// GPL-2.0-or-later. Bounded incremental feature-cost measurements, actual DLL.
#define main unused_performance_entry
#include "ProductionHostPerformance.cpp"
#undef main
#include "pluginterfaces/vst/ivstprocesscontext.h"
struct Measurement{std::vector<double>us,cycles;};
void measure(Runtime&r,Measurement&m){ULONG64 before=0,after=0;QueryThreadCycleTime(GetCurrentThread(),&before);m.us.push_back(r.process());QueryThreadCycleTime(GetCurrentThread(),&after);m.cycles.push_back(double(after-before));}
int main(int argc,char**argv){try{require(argc==4,"current DLL,accepted DLL,CSV required");DWORD_PTR available=0,system=0;require(GetProcessAffinityMask(GetCurrentProcess(),&available,&system),"affinity query");SetThreadAffinityMask(GetCurrentThread(),available&(~available+1));Module current(argv[1]),accepted(argv[2]);Runtime a(current),b(current),old(accepted);ProcessContext context{};context.state=ProcessContext::kTempoValid|ProcessContext::kPlaying;context.tempo=125;a.data.processContext=b.data.processContext=old.data.processContext=&context;
 std::ofstream csv(argv[3]);csv<<"category,sample_rate,block,unison,logical_notes,source,resonance,route,policy,baseline_median_us,feature_median_us,delta_percent,feature_p95_us,feature_worst_us,feature_median_cycles,feature_overruns,callbacks\n";
 auto report=[&](const char*category,int sr,int block,int u,int notes,int source,double res,int route,int policy,const Measurement&base,const Measurement&feature){auto x=stats(base.us),y=stats(feature.us);int overruns=0;for(double t:feature.us)overruns+=t>block*1e6/sr;csv<<category<<','<<sr<<','<<block<<','<<u<<','<<notes<<','<<source<<','<<res<<','<<route<<','<<policy<<','<<x.median<<','<<y.median<<','<<100*(y.median/x.median-1)<<','<<y.p95<<','<<y.worst<<','<<stats(feature.cycles).median<<','<<overruns<<','<<feature.us.size()<<'\n';};
 int rows=0;
 for(int sr:{48000,96000})for(int block:{64,512})for(int u:{1,4,8})for(int notes:{1,4,16})for(int source:{0,3,7})for(double resonance:{0.,.95,1.}){
  auto s=stateFor(source,16,2);s[xs::Voices]=1;s[xs::Unison]=(u==1?0:u==4?2:3)/3.;s[22]=resonance;s[21]=.15;s[23]=.03;s[xs::VcfBCutoff]=.2;s[xs::VcfBResonance]=resonance;
  for(int route=0;route<5;++route){a.configure(s,sr,block,notes);auto dual=s;dual[xs::VcfRoute]=route/4.;b.configure(dual,sr,block,notes);Measurement base,feature;for(int i=0;i<33;++i){if(i&1){measure(b,feature);measure(a,base);}else{measure(a,base);measure(b,feature);}}report("dual",sr,block,u,notes,source,resonance,route,0,base,feature);++rows;}
  // Only compare the accepted DLL at bypass; this is not a new CPU optimization pass.
  if(resonance==0&&notes==4){a.configure(s,sr,block,notes);old.configure(s,sr,block,notes);Measurement base,feature;for(int i=0;i<65;++i){if(i&1){measure(a,feature);measure(old,base);}else{measure(old,base);measure(a,feature);}}report("legacy_bypass",sr,block,u,notes,source,resonance,0,0,base,feature);++rows;}
  if(resonance==0&&notes==4){for(int policy=1;policy<4;++policy){auto free=s;free[xs::Loop2]=1;auto sync=free;sync[xs::Eg2Sync]=policy/3.;a.configure(free,sr,block,notes);b.configure(sync,sr,block,notes);Measurement base,feature;for(int i=0;i<33;++i){if(i&1){measure(b,feature);measure(a,base);}else{measure(a,base);measure(b,feature);}}report("eg2",sr,block,u,notes,source,resonance,0,policy,base,feature);++rows;}}
  if(rows%100==0){csv.flush();std::cout<<rows<<" incremental feature rows\n";}
 }
 require(bool(csv),"CSV write");std::cout<<"PASS complete-DLL incremental feature measurements rows="<<rows<<'\n';return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
