// GPL-2.0-or-later. Worker-thread prototype check (candidate only, never in plugin).
// check: every route of the cpu_cut_routes matrix, rendered serially and with
// helper threads; every output sample must match bit for bit, and the parallel
// path must actually have run. time: busiest-core (wall) and total process CPU
// per sample as % of real time at 48 kHz, serial against 1 and 3 helpers.
// Usage: cpu_threads_check check [distortion] | time [seconds] [distortion]
#include "Core.h"
#include "GroupWorkers.h"
#include "support/CpuAuditAffinity.h"
#include <chrono>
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
};}
namespace{
// Same patch and route helper as tests/CpuCutRoutes.cpp.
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
struct Rendered{std::vector<float> out;unsigned parallel=0,serial=0;};
// Notes start, some release, new notes arrive (6 notes x unison 8 > 32 members,
// so voices are stolen), all release.
Rendered renderEvents(const xs::State&s,const xs::table::Document&d,bool sharing,xs::GroupWorkers*w){
 auto engine=std::make_unique<xs::Engine>();auto&e=*engine;xs::table::Document doc=d;
 e.setAssets(&xs::table::factoryBank(),&doc);e.reset(48000);e.transport(125,true,0,true);
 for(int i=0;i<xs::Count;++i)e.set(i,s[i]);xs::LfoFeatureProbe::sharing(e)=sharing;e.attachWorkers(w);
 Rendered r;r.out.reserve(2*96000);
 for(int n=0;n<96000;++n){
  if(n==0){const int p[4]={48,55,60,64};for(int k=0;k<4;++k)e.note(p[k],true,.6f+.1f*k,k+1);}
  if(n==24000){e.note(55,false,0,2);e.note(64,false,0,4);}
  if(n==33600){e.note(67,true,.9f,5);e.note(43,true,.4f,6);}
  if(n==52800){e.note(48,false,0,1);e.note(60,false,0,3);e.note(67,false,0,5);e.note(43,false,0,6);}
  e.next();r.out.push_back(e.outputLeft());r.out.push_back(e.outputRight());}
 r.parallel=e.parallelSampleCount();r.serial=e.serialSampleCount();return r;
}
int check(int distortion,xs::GroupWorkers&w){
 int failures=0;long long cases=0;unsigned long long parallel=0,serial=0;
 auto compare=[&](const std::string&name,const xs::State&s,const xs::table::Document&doc,bool sharing){
  auto a=renderEvents(s,doc,sharing,nullptr),b=renderEvents(s,doc,sharing,&w);long long count=0;double max=0;
  for(size_t i=0;i<a.out.size();++i)if(std::memcmp(&a.out[i],&b.out[i],4)){++count;max=std::max(max,double(std::abs(a.out[i]-b.out[i])));}
  ++cases;parallel+=b.parallel;serial+=b.serial;const bool bad=count||!b.parallel;failures+=bad;
  if(bad)std::cout<<std::left<<std::setw(56)<<name<<(count?"DIFFERS":"NO PARALLEL SAMPLES")<<"  samples "<<count<<"  max "<<max<<"  parallel "<<b.parallel<<'\n';};
 const int sources[3]={1,3,9};const double amounts[2]={.7,-.45};
 for(int d=0;d<xs::DestinationCount;++d)for(int src:sources)for(double amount:amounts){
  xs::table::Document doc{};auto s=baseState(distortion);route(s,doc,0,src,d,amount);
  compare(std::string(xs::Sources[src])+" -> "+xs::Destinations[d]+(amount<0?" (neg)":""),s,doc,true);}
 for(int src=1;src<xs::SourceCount;++src){xs::table::Document doc{};auto s=baseState(distortion);route(s,doc,0,src,8,.7);
  compare(std::string(xs::Sources[src])+" -> VCF Cutoff",s,doc,true);}
 for(int seed=0;seed<24;++seed)for(bool sharing:{true,false}){xs::table::Document doc{};auto s=baseState(distortion);
  for(int slot=0;slot<12;++slot)route(s,doc,slot,1+(slot*7+seed*3)%13,(slot*11+seed*5)%xs::DestinationCount,((slot+seed)%5-2)*.3+.1);
  compare("12 mixed routes, seed "+std::to_string(seed)+(sharing?"":" (sharing off)"),s,doc,sharing);}
 std::cout<<"distortion "<<distortion<<" helpers "<<w.shares()-1<<" cases "<<cases<<" parallel samples "<<parallel<<" serial samples "<<serial<<" FAILURES "<<failures<<std::endl;
 return failures;
}
double processSeconds(){FILETIME c,x,k,u;GetProcessTimes(GetCurrentProcess(),&c,&x,&k,&u);auto v=[](FILETIME f){return (double(f.dwHighDateTime)*4294967296.+f.dwLowDateTime)*1e-7;};return v(k)+v(u);}
struct Timing{double wall,total;};
Timing timeOne(const xs::State&s,const xs::table::Document&d,xs::GroupWorkers*w,int samples){
 auto engine=std::make_unique<xs::Engine>();auto&e=*engine;xs::table::Document doc=d;
 e.setAssets(&xs::table::factoryBank(),&doc);e.reset(48000);e.transport(125,true,0,true);
 for(int i=0;i<xs::Count;++i)e.set(i,s[i]);e.attachWorkers(w);
 const int pitches[4]={48,55,60,64};for(int n=0;n<4;++n)e.note(pitches[n],true,.6f+.1f*n,n+1);
 for(int n=0;n<12000;++n)e.next();
 Timing best{1e30,1e30};float sink=0;
 for(int pass=0;pass<3;++pass){double c0=processSeconds();auto t0=std::chrono::steady_clock::now();
  for(int n=0;n<samples;++n){e.next();sink+=e.outputLeft();}
  auto t1=std::chrono::steady_clock::now();double c1=processSeconds();
  best.wall=std::min(best.wall,std::chrono::duration<double>(t1-t0).count());best.total=std::min(best.total,c1-c0);}
 if(sink==12345.f)std::cout<<' ';
 const double real=samples/48000.;return {100*best.wall/real,100*best.total/real};
}
}
int main(int argc,char**argv){
 _mm_setcsr(_mm_getcsr()|0x8040);cpuAudit::pin();
 const std::string mode=argc>1?argv[1]:"check";
 if(mode=="check"){int distortion=argc>2?std::atoi(argv[2]):6;int failures=0;
  for(int helpers:{1,3}){xs::GroupWorkers w(helpers);failures+=check(distortion,w);}
  std::cout<<"TOTAL FAILURES "<<failures<<std::endl;return failures?1:0;}
 double seconds=argc>2?std::atof(argv[2]):1;int distortion=argc>3?std::atoi(argv[3]):6;int samples=int(48000*seconds);
 xs::GroupWorkers one(1),three(3);
 auto line=[&](const std::string&name,const xs::State&s,const xs::table::Document&doc){
  auto a=timeOne(s,doc,nullptr,samples),b=timeOne(s,doc,&one,samples),c=timeOne(s,doc,&three,samples);
  std::cout<<std::left<<std::setw(44)<<name<<std::right<<std::fixed<<std::setprecision(1)
   <<" serial "<<std::setw(5)<<a.wall<<"% (total "<<std::setw(5)<<a.total<<"%)"
   <<"  2 threads "<<std::setw(5)<<b.wall<<"% (total "<<std::setw(5)<<b.total<<"%)"
   <<"  4 threads "<<std::setw(5)<<c.wall<<"% (total "<<std::setw(5)<<c.total<<"%)"<<std::endl;};
 {xs::table::Document doc{};auto s=baseState(distortion);line("worst case, no route",s,doc);}
 for(int d:{0,8,20,30,40}){if(d>=xs::DestinationCount)continue;xs::table::Document doc{};auto s=baseState(distortion);route(s,doc,0,1,d,.7);line(std::string("LFO 1 -> ")+xs::Destinations[d],s,doc);}
 {xs::table::Document doc{};auto s=baseState(distortion);for(int slot=0;slot<12;++slot)route(s,doc,slot,1+slot%13,(slot*5+3)%xs::DestinationCount,.7);line("12 routes spread over destinations",s,doc);}
 return 0;
}
