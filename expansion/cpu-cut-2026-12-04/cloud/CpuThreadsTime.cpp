// GPL-2.0-or-later. Offline timing of the sub-block worker-thread candidate (cloud work 2026-12-06).
// Max-unison patch from CpuCutRoutes (4 held notes x unison 8 = 32 members), rendered
// through nextBlock in 64-sample sub-blocks. Prints, per case, the busiest-core figure
// (wall time) and the total CPU of all threads, both as % of real time at 48 kHz:
// serial (no workers) against 1 helper (2 threads) and 3 helpers (4 threads).
// Usage: cpu_threads_time [seconds] [distortion] [block] [columns, default s,1,3]
#include "Core.h"
#include "PortableWorkers.h"
#include <chrono>
#include <ctime>
#include <iostream>
#include <iomanip>
#include <string>
#include <vector>
#include <memory>
#include <algorithm>
#include <cstdlib>
#include <xmmintrin.h>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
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
// CPU time of every thread of this process (std::clock is wall time on Windows).
#ifdef _WIN32
double processSeconds(){FILETIME c,x,k,u;GetProcessTimes(GetCurrentProcess(),&c,&x,&k,&u);auto v=[](FILETIME f){return (double(f.dwHighDateTime)*4294967296.+f.dwLowDateTime)*1e-7;};return v(k)+v(u);}
#else
double processSeconds(){return double(std::clock())/CLOCKS_PER_SEC;}
#endif
struct Timing{double wall,total,parallel;};
Timing timeOne(const xs::State&s,const xs::table::Document&d,xs::GroupRunner*w,int samples,int block){
 auto engine=std::make_unique<xs::Engine>();auto&e=*engine;xs::table::Document doc=d;
 e.setAssets(&xs::table::factoryBank(),&doc);e.reset(48000);e.transport(125,true,0,true);
 for(int i=0;i<xs::Count;++i)e.set(i,s[i]);e.attachWorkers(w);
 const int pitches[4]={48,55,60,64};for(int n=0;n<4;++n)e.note(pitches[n],true,.6f+.1f*n,n+1);
 std::vector<float>L(64),R(64);
 for(int n=0;n<12000;)n+=e.nextBlock(L.data(),R.data(),block);
 Timing best{1e30,1e30,0};float sink=0;
 for(int pass=0;pass<3;++pass){auto p0=e.parallelSampleCount();double c0=processSeconds();auto t0=std::chrono::steady_clock::now();
  for(int n=0;n<samples;){int k=e.nextBlock(L.data(),R.data(),std::min(block,samples-n));sink+=L[0];n+=k;}
  auto t1=std::chrono::steady_clock::now();double c1=processSeconds();
  best.wall=std::min(best.wall,std::chrono::duration<double>(t1-t0).count());best.total=std::min(best.total,c1-c0);best.parallel=double(e.parallelSampleCount()-p0)/samples;}
 if(sink==12345.f)std::cout<<' ';
 const double real=samples/48000.;return {100*best.wall/real,100*best.total/real,best.parallel};
}
}
int main(int argc,char**argv){
 _mm_setcsr(_mm_getcsr()|0x8040);
 double seconds=argc>1?std::atof(argv[1]):1;int distortion=argc>2?std::atoi(argv[2]):6;int block=argc>3?std::atoi(argv[3]):64;int samples=int(48000*seconds);
 // Columns: "s" = serial next() path (no workers); a number h = nextBlock with h helpers
 // (h+1 threads; 0 = the parallel path's group-by-group order on one thread).
 std::string columns=argc>4?argv[4]:"s,1,3";std::vector<std::string> cols;
 for(size_t p=0;p<=columns.size();){size_t q=columns.find(',',p);if(q==std::string::npos)q=columns.size();cols.push_back(columns.substr(p,q-p));p=q+1;}
 std::vector<std::unique_ptr<xs::PortableWorkers>> pools;for(auto&c:cols)pools.push_back(c=="s"?nullptr:std::make_unique<xs::PortableWorkers>(std::atoi(c.c_str())));
 std::cout<<"distortion "<<distortion<<", sub-block "<<block<<" samples, "<<seconds<<" s per pass, best of 3; busiest core (total CPU), % of real time\n";
 auto line=[&](const std::string&name,const xs::State&s,const xs::table::Document&doc){
  std::cout<<std::left<<std::setw(36)<<name<<std::right<<std::fixed<<std::setprecision(1);double share=0;
  for(size_t c=0;c<cols.size();++c){auto t=timeOne(s,doc,pools[c].get(),samples,block);if(pools[c])share=t.parallel;
   std::cout<<"  "<<(cols[c]=="s"?std::string("serial"):std::to_string(std::atoi(cols[c].c_str())+1)+"T")<<' '<<std::setw(5)<<t.wall<<" ("<<std::setw(5)<<t.total<<")";}
  std::cout<<"  parallel share "<<std::setprecision(2)<<share<<std::endl;};
 {xs::table::Document doc{};auto s=baseState(distortion);line("worst case, no route",s,doc);}
 for(int d:{0,8,20,30,40}){if(d>=xs::DestinationCount)continue;xs::table::Document doc{};auto s=baseState(distortion);route(s,doc,0,1,d,.7);line(std::string("LFO 1 -> ")+xs::Destinations[d],s,doc);}
 {xs::table::Document doc{};auto s=baseState(distortion);for(int slot=0;slot<12;++slot)route(s,doc,slot,1+slot%13,(slot*5+3)%xs::DestinationCount,.7);line("12 routes spread over destinations",s,doc);}
 return 0;
}
