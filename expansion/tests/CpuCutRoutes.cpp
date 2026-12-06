// GPL-2.0-or-later. Offline CPU stress for every modulation routing, never in plugin.
// Max-unison patch (4 held notes x unison 8 = 32 members, FEEDBACK FOLD distortion),
// then one matrix route at a time: every destination from LFO 1, and every source
// into VCF Cutoff. Reports engine time per sample as % of one core at 48 kHz and
// the share of samples in which every note group used the shared-note path.
// Usage: cpu_cut_routes <out.csv> [seconds] [distortion mode 0..10]
#include "Core.h"
#include "support/CpuAuditAffinity.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <string>
#include <vector>
#include <algorithm>
#include <memory>
#include <xmmintrin.h>
#include <cstring>
#include <cmath>
namespace xs{struct LfoFeatureProbe{
 static bool&sharing(Engine&e){return e.noteSharingEnabled;}
 static double sharedFraction(Engine&e,long long&all,long long&shared){int live=0,on=0;for(auto&g:e.groups)if(g.active){++live;on+=g.noteShared;}++all;if(live&&on==live)++shared;return 0;}
};}
namespace{
xs::State baseState(int distortion){
 auto s=xs::defaults();
 s[xs::VoiceMode]=1;s[xs::VoicesExtension]=1;s[xs::Unison]=1;s[xs::Detune]=.6;s[xs::Width]=1;
 for(int o=0;o<2;++o){s[xs::oscParam(o,0)]=.5;s[xs::oscParam(o,1)]=(o?8:0)/65535.;s[xs::oscParam(o,3)]=.37;s[xs::oscParam(o,4)]=1;s[xs::oscParam(o,5)]=1;}
 s[xs::XMode]=.5;s[xs::XDepth]=.3;s[xs::MixerMode]=.4;s[7]=.5;
 s[21]=.45;s[22]=.6;s[28]=1;s[xs::VcfRoute]=.5;s[xs::VcfBCutoff]=.5;s[xs::VcfBResonance]=.5;s[xs::VcfBSlope]=1;s[xs::VcfBType]=2./3;
 s[xs::DistMode]=distortion/10.;s[xs::DistDrive]=1;s[xs::DistMix]=1;s[xs::DriveExtension]=.5;
 s[12]=.9;s[18]=.9;s[13]=.3;s[14]=.5;s[19]=.3;s[20]=.5;
 for(int l=0;l<4;++l){s[xs::lfoParam(l,0)]=.55+.1*l;s[xs::lfoParam(l,1)]=.03;s[xs::lfoParam(l,2)]=.2;s[xs::lfoFeature(l,0)]=.2;s[xs::lfoFeature(l,1)]=.3;s[xs::lfoFeature(l,2)]=.7;}
 return s;
}
void route(xs::State&s,xs::table::Document&doc,int slot,int source,int destination,double amount){
 if(source>10)s[xs::SourceExtensionFirst+slot]=(source-10)/3.;else s[xs::matrixId(slot)]=source/10.;
 if(destination>=xs::LfoModifierDestinationFirst)doc.matrixTargets[slot]=uint8_t(destination);
 else if(destination==44||destination==45)s[xs::BFilterRouteFirst+slot]=(destination-43)/2.;
 else if(slot<6)s[xs::ExpandedDestinationFirst+slot]=(destination+1)/41.;
 else s[xs::matrixId(slot,1)]=destination/41.;
 s[xs::matrixId(slot,2)]=amount;
}
struct Result{double percent,shared;};
Result run(const xs::State&s,const xs::table::Document&d,int samples){
 auto engine=std::make_unique<xs::Engine>();auto&e=*engine;xs::table::Document doc=d;
 e.setAssets(&xs::table::factoryBank(),&doc);e.reset(48000);e.transport(125,true,0,true);
 for(int i=0;i<xs::Count;++i)e.set(i,s[i]);
 const int pitches[4]={48,55,60,64};for(int n=0;n<4;++n)e.note(pitches[n],true,.6f+.1f*n,n+1);
 for(int n=0;n<12000;++n)e.next();
 long long all=0,shared=0;double best=1e30;float sink=0;
 for(int pass=0;pass<3;++pass){auto t0=std::chrono::steady_clock::now();for(int n=0;n<samples;++n){e.next();sink+=e.outputLeft();}auto t1=std::chrono::steady_clock::now();best=std::min(best,std::chrono::duration<double>(t1-t0).count());}
 for(int n=0;n<4800;++n){e.next();xs::LfoFeatureProbe::sharedFraction(e,all,shared);}
 if(sink==12345.f)std::cout<<' ';
 return {100.*best/(samples/48000.),all?double(shared)/all:0};
}
// Bit-exact check: the unshared path is the reference. Notes start, some release,
// new notes arrive, all release; every output sample is compared exactly.
struct Diff{double max;long long count;};
std::vector<float> renderEvents(const xs::State&s,const xs::table::Document&d,bool sharing){
 auto engine=std::make_unique<xs::Engine>();auto&e=*engine;xs::table::Document doc=d;
 e.setAssets(&xs::table::factoryBank(),&doc);e.reset(48000);e.transport(125,true,0,true);
 for(int i=0;i<xs::Count;++i)e.set(i,s[i]);xs::LfoFeatureProbe::sharing(e)=sharing;
 std::vector<float>out;out.reserve(2*96000);
 for(int n=0;n<96000;++n){
  if(n==0){const int p[4]={48,55,60,64};for(int k=0;k<4;++k)e.note(p[k],true,.6f+.1f*k,k+1);}
  if(n==24000){e.note(55,false,0,2);e.note(64,false,0,4);}
  if(n==33600){e.note(67,true,.9f,5);e.note(43,true,.4f,6);}
  if(n==52800){e.note(48,false,0,1);e.note(60,false,0,3);e.note(67,false,0,5);e.note(43,false,0,6);}
  e.next();out.push_back(e.outputLeft());out.push_back(e.outputRight());}
 return out;
}
Diff compare(const xs::State&s,const xs::table::Document&d){
 auto a=renderEvents(s,d,true),b=renderEvents(s,d,false);Diff r{0,0};
 for(size_t i=0;i<a.size();++i)if(std::memcmp(&a[i],&b[i],4)){++r.count;r.max=std::max(r.max,double(std::abs(a[i]-b[i])));}
 return r;
}
int check(int distortion,const std::string&only=""){
 auto wanted=[&](int d){if(only.empty())return true;std::string t=","+only+",";return t.find(","+std::to_string(d)+",")!=std::string::npos;};
 int failures=0;
 auto report=[&](const std::string&name,Diff r){if(r.count)++failures;std::cout<<std::left<<std::setw(48)<<name<<(r.count?"DIFFERS":"exact")<<"  samples "<<r.count<<"  max "<<std::scientific<<std::setprecision(2)<<r.max<<std::defaultfloat<<'\n';};
 const int sources[3]={1,3,9};const double amounts[2]={.7,-.45};
 for(int d=0;d<xs::DestinationCount;++d)if(wanted(d))for(int src:sources)for(double amount:amounts){
  xs::table::Document doc{};auto s=baseState(distortion);route(s,doc,0,src,d,amount);
  report(std::string(xs::Sources[src])+" -> "+xs::Destinations[d]+(amount<0?" (neg)":""),compare(s,doc));}
 for(int seed=0;seed<24&&(only.empty()||wanted(-1));++seed){xs::table::Document doc{};auto s=baseState(distortion);
  for(int slot=0;slot<12;++slot)route(s,doc,slot,1+(slot*7+seed*3)%13,(slot*11+seed*5)%xs::DestinationCount,((slot+seed)%5-2)*.3+.1);
  report("12 mixed routes, seed "+std::to_string(seed),compare(s,doc));}
 std::cout<<"FAILURES "<<failures<<'\n';return failures?1:0;
}
}
int main(int argc,char**argv){
 _mm_setcsr(_mm_getcsr()|0x8040);cpuAudit::pin();
 if(argc>4&&std::string(argv[4])=="check")return check(argc>3?std::atoi(argv[3]):6,argc>5?argv[5]:"");
 std::ofstream csv(argc>1?argv[1]:"routes.csv");double seconds=argc>2?std::atof(argv[2]):.5;int distortion=argc>3?std::atoi(argv[3]):6;
 int samples=int(48000*seconds);csv<<"kind,source,destination,name,percent_one_core,shared_fraction\n";
 auto line=[&](const char*kind,int src,int dst,const std::string&name,Result r){
  csv<<kind<<','<<src<<','<<dst<<",\""<<name<<"\","<<std::fixed<<std::setprecision(2)<<r.percent<<','<<std::setprecision(3)<<r.shared<<'\n';csv.flush();
  std::cout<<std::left<<std::setw(5)<<kind<<std::setw(44)<<name<<std::right<<std::fixed<<std::setprecision(1)<<std::setw(7)<<r.percent<<"%  shared "<<std::setprecision(2)<<r.shared<<'\n';};
 {xs::table::Document doc{};auto s=baseState(distortion);line("base",0,-1,"no route",run(s,doc,samples));}
 for(int d=0;d<xs::DestinationCount;++d){xs::table::Document doc{};auto s=baseState(distortion);route(s,doc,0,1,d,.7);
  line("dest",1,d,std::string("LFO 1 -> ")+xs::Destinations[d],run(s,doc,samples));}
 for(int src=1;src<xs::SourceCount;++src){xs::table::Document doc{};auto s=baseState(distortion);route(s,doc,0,src,8,.7);
  line("src",src,8,std::string(xs::Sources[src])+" -> VCF Cutoff",run(s,doc,samples));}
 {xs::table::Document doc{};auto s=baseState(distortion);for(int slot=0;slot<12;++slot)route(s,doc,slot,1+slot%13,(slot*5+3)%xs::DestinationCount,.7);
  line("all",0,-1,"12 routes spread over destinations",run(s,doc,samples));}
 return 0;
}
