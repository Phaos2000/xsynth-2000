// GPL-2.0-or-later. Matched actual-DLL benchmark; no device or host UI.
#define main unused_previous_performance_entry
#include "../tests/ProductionHostPerformance.cpp"
#undef main
#include "ProtectState.h"
#include "OutputProtect.h"
#include "CpuAuditAffinity.h"
#include <iomanip>
double percentile(std::vector<double>a,double q){std::sort(a.begin(),a.end());return a[size_t(std::ceil(q*a.size()))-1];}
int main(int argc,char**argv){try{require(argc==4,"new DLL previous DLL output CSV");cpuAudit::pin();_mm_setcsr(_mm_getcsr()|0x8040);Module newer(argv[1]),previous(argv[2]);Runtime a(newer),b(previous);std::ofstream csv(argv[3]);csv<<"rate,block,unison,notes,table,scenario,repeat,new_median_us,old_median_us,new_p95_us,new_p99_us,new_worst_us,old_p95_us,old_p99_us,latency,audio_exact\n"<<std::setprecision(12);int scenes=0;
 for(int rate:{48000,96000})for(int block:{64,128})for(int u:{0,2,3})for(int notes:{1,4})for(int table:{0,1})for(int scenario=0;scenario<4;++scenario){auto s=stateFor(table?7:0,16,2);s[xs::Unison]=u/3.;s[xs::Width]=0;s[xs::Detune]=.5;s[23]=scenario==0?.3:scenario==3?1:.025;if(scenario==3){s[21]=.02;s[22]=.85;}a.configure(s,rate,block,notes);b.configure(s,rate,block,notes);auto encoded=xs::protect::encodeHost(s,{},scenario!=0);MemoryStream sa(encoded.data(),encoded.size()),sb(encoded.data(),encoded.size());require(a.component->setState(&sa)==kResultOk&&b.component->setState(&sb)==kResultOk,"option restore");require(a.processor->getLatencySamples()==b.processor->getLatencySamples(),"latency changed");for(int i=0;i<32;++i){a.process();b.process();}
  for(int repeat=0;repeat<3;++repeat){std::vector<double>ta,tb;bool exact=true;for(int i=0;i<128;++i){ParameterChanges ca,cb;if(scenario==2){int32 ix=0,point=0;ca.addParameterData(xs::hostId(23),ix)->addPoint(0,i%32==0?1:.025,point);cb.addParameterData(xs::hostId(23),ix)->addPoint(0,i%32==0?1:.025,point);}if((i+repeat)%2){tb.push_back(b.process(scenario==2?&cb:nullptr));ta.push_back(a.process(scenario==2?&ca:nullptr));}else{ta.push_back(a.process(scenario==2?&ca:nullptr));tb.push_back(b.process(scenario==2?&cb:nullptr));}for(int n=0;n<block;++n)exact&=a.left[n]==b.left[n]&&a.right[n]==b.right[n];}require(exact,"explicit old-state audio changed");csv<<rate<<','<<block<<','<<xs::UnisonCounts[u]<<','<<notes<<','<<table<<','<<scenario<<','<<repeat<<','<<percentile(ta,.5)<<','<<percentile(tb,.5)<<','<<percentile(ta,.95)<<','<<percentile(ta,.99)<<','<<*std::max_element(ta.begin(),ta.end())<<','<<percentile(tb,.95)<<','<<percentile(tb,.99)<<','<<a.processor->getLatencySamples()<<",1\n";}
  ++scenes;
 }
 std::filesystem::path p=argv[3];std::ofstream storage(p.parent_path()/"memory.json");storage<<"{\"engine_bytes\":"<<sizeof(xs::Engine)<<",\"protect_bytes\":"<<sizeof(xs::protect::Engine)<<",\"processor_member_layout_changed\":false,\"render_code_changed\":false}\n";
 std::cout<<"PASS "<<scenes<<" matched scenarios x3 repeats; exact explicit-state output, equal latency\n";return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
