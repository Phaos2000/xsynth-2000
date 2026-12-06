// GPL-2.0-or-later. Offline upper-bound measurement for worker threads, never in plugin.
// Same max-unison patch as cpu_cut_routes (4 held notes x 8 members = 32).
// A: one engine renders all 4 notes on one thread (today's plugin).
// B: four engines with one note each, rendered one after another on one thread
//    (same work split by note; checks the split itself costs nothing).
// C: four engines with one note each on 1..4 threads, in lock-step per
//    256-sample block with a spin barrier and a final sum per block (the best
//    a per-note worker-thread design inside the plugin could do).
// Reports wall time per block as % of the block's real-time duration at 48 kHz.
// Usage: cpu_thread_ceiling [seconds] [distortion mode 0..10]
#include "Core.h"
#include "support/CpuAuditAffinity.h"
#include <atomic>
#include <chrono>
#include <iostream>
#include <iomanip>
#include <memory>
#include <thread>
#include <vector>
#include <algorithm>
#include <xmmintrin.h>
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
const int Pitches[4]={48,55,60,64};
const int Block=256;
struct Synth{std::unique_ptr<xs::Engine>e;xs::table::Document doc{};};
Synth make(const xs::State&s,int first,int count){
 Synth r;r.e=std::make_unique<xs::Engine>();auto&e=*r.e;e.setAssets(&xs::table::factoryBank(),&r.doc);e.reset(48000);e.transport(125,true,0,true);
 for(int i=0;i<xs::Count;++i)e.set(i,s[i]);
 for(int n=first;n<first+count;++n)e.note(Pitches[n],true,.6f+.1f*n,n+1);
 for(int n=0;n<12000;++n)e.next();
 return r;
}
void render(xs::Engine&e,float*out){for(int n=0;n<Block;++n){e.next();out[n]=e.outputLeft();}}
double percent(double seconds,int blocks){return 100.*seconds/(blocks*double(Block)/48000.);}
// Lock-step: worker k renders engines k, k+threads, ... for one block, then a
// spin barrier; thread 0 sums. Returns the best of 3 passes.
double lockstep(std::vector<Synth>&synths,int threads,int blocks,DWORD_PTR firstCore){
 std::vector<std::vector<float>>buffers(synths.size(),std::vector<float>(Block));
 std::atomic<int>arrived{0},generation{0};std::atomic<bool>stop{false};float sink=0;
 auto work=[&](int k){for(size_t i=k;i<synths.size();i+=threads)render(*synths[i].e,buffers[i].data());};
 auto barrier=[&](int&seen){int g=generation.load(std::memory_order_acquire);if(arrived.fetch_add(1,std::memory_order_acq_rel)+1==threads){arrived.store(0,std::memory_order_relaxed);generation.store(g+1,std::memory_order_release);}else while(generation.load(std::memory_order_acquire)==g)_mm_pause();seen=g+1;};
 std::atomic<int>go{0};std::vector<std::thread>pool;
 for(int k=1;k<threads;++k)pool.emplace_back([&,k]{_mm_setcsr(_mm_getcsr()|0x8040);SetThreadAffinityMask(GetCurrentThread(),firstCore<<(2*k));SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_ABOVE_NORMAL);
  int seen=0;for(;;){barrier(seen);if(stop.load())return;work(k);barrier(seen);}});
 double best=1e30;int seen=0;
 for(int pass=0;pass<3;++pass){auto t0=std::chrono::steady_clock::now();
  for(int b=0;b<blocks;++b){if(threads>1)barrier(seen);work(0);if(threads>1)barrier(seen);for(auto&x:buffers)for(int n=0;n<Block;++n)sink+=x[n];}
  best=std::min(best,std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count());}
 if(threads>1){stop=true;barrier(seen);}
 for(auto&t:pool)t.join();
 if(sink==12345.f)std::cout<<' ';
 return percent(best,blocks);
}
}
int main(int argc,char**argv){
 _mm_setcsr(_mm_getcsr()|0x8040);DWORD_PTR core=cpuAudit::pin();
 double seconds=argc>1?std::atof(argv[1]):2;int distortion=argc>2?std::atoi(argv[2]):6;int blocks=int(48000*seconds/Block);
 auto s=baseState(distortion);
 // Workers go on every second logical processor (separate physical cores).
 DWORD_PTR first=1;while(first&&!(first&core))first<<=1;first=1;SetThreadAffinityMask(GetCurrentThread(),first);
 std::cout<<std::fixed<<std::setprecision(1);
 {std::vector<Synth>one;one.push_back(make(s,0,4));std::cout<<"A one engine, 4 notes, 1 thread            "<<std::setw(6)<<lockstep(one,1,blocks,first)<<"% of real time\n";}
 for(int threads:{1,2,4}){std::vector<Synth>four;for(int n=0;n<4;++n)four.push_back(make(s,n,1));
  std::cout<<(threads==1?"B":"C")<<" four engines, 1 note each, "<<threads<<" thread(s)   "<<std::setw(6)<<lockstep(four,threads,blocks,first)<<"% of real time (wall time of the busiest path)\n";}
 {std::vector<Synth>four;for(int n=0;n<4;++n)four.push_back(make(s,n,1));for(int n=0;n<4;++n){std::vector<Synth>one;one.push_back(std::move(four[n]));std::cout<<"D note "<<n<<" alone, 1 thread                  "<<std::setw(6)<<lockstep(one,1,blocks,first)<<"% of real time\n";}}
 return 0;
}
