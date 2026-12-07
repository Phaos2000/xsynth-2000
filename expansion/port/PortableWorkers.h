// GPL-2.0-or-later. Worker-thread candidate: portable pool for offline checks and
// cloud timing (std::thread, spin then condition-variable sleep). The Windows
// plugin uses GroupWorkers.h (MMCSS, WaitOnAddress); the job protocol is the same.
#pragma once
#ifdef XSYNTH_WORKER_THREADS
#include "GroupRunner.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>
#include "Simd.h"
#if defined(__aarch64__) || defined(_M_ARM64)
#include <cfenv>
#endif
namespace xs {
class PortableWorkers final:public GroupRunner {
public:
  static constexpr int MaxHelpers=7;
  explicit PortableWorkers(int helperCount):helpers(helperCount<0?0:helperCount>MaxHelpers?MaxHelpers:helperCount){
    const unsigned initial=generation.load();
    // If creation of a later helper fails, join those already created.
    // Destroying a joinable std::thread during constructor unwinding terminates.
    threads.reserve(helpers);
    try{for(int h=0;h<helpers;++h)threads.emplace_back([this,h,initial]{loop(h+1,initial);});}
    catch(...){shutdown();throw;}
  }
  ~PortableWorkers()override{shutdown();}
  int shares()const override{return helpers+1;}
  void run(Job f,void*context)override{
    job=f;argument=context;
#if defined(__aarch64__) || defined(_M_ARM64)
    std::fegetenv(&floatEnvironment);
#else
    csr=_mm_getcsr();
#endif
    remaining.store(helpers,std::memory_order_relaxed);
    // Publish first, then look for sleepers (a helper registers as a sleeper
    // before its last look at the generation), so no wake-up is lost.
    generation.fetch_add(1,std::memory_order_seq_cst);
    if(sleepers.load(std::memory_order_seq_cst)){std::lock_guard<std::mutex> l(m);cv.notify_all();}
    f(context,0);
    while(remaining.load(std::memory_order_acquire))_mm_pause();
  }
  unsigned takeFaults()override{unsigned sum=0;for(int h=1;h<=helpers;++h){sum+=faults[h].value;faults[h].value=0;}return sum;}
private:
  void shutdown(){{std::lock_guard<std::mutex> l(m);stop.store(true);generation.fetch_add(1);}cv.notify_all();for(auto&t:threads)t.join();}
  struct alignas(64) Counter{unsigned value=0;};
  void loop(int share,unsigned initial){
    workerFaultSink=&faults[share].value;unsigned seen=initial;
    for(;;){
      auto start=std::chrono::steady_clock::now();unsigned now;int spins=0;
      while((now=generation.load(std::memory_order_acquire))==seen){
        if((++spins&1023)||std::chrono::steady_clock::now()-start<std::chrono::microseconds(200)){_mm_pause();continue;}
        std::unique_lock<std::mutex> l(m);sleepers.fetch_add(1,std::memory_order_seq_cst);
        cv.wait(l,[&]{return generation.load(std::memory_order_seq_cst)!=seen||stop.load();});
        sleepers.fetch_sub(1,std::memory_order_seq_cst);start=std::chrono::steady_clock::now();
      }
      seen=now;if(stop.load())break;
#if defined(__aarch64__) || defined(_M_ARM64)
      std::fesetenv(&floatEnvironment);
#else
      if(_mm_getcsr()!=csr)_mm_setcsr(csr);
#endif
      job(argument,share);
      remaining.fetch_sub(1,std::memory_order_release);
    }
  }
  int helpers;
  alignas(64) std::atomic<unsigned> generation{0};
  alignas(64) std::atomic<int> remaining{0};
  alignas(64) std::atomic<int> sleepers{0};
  std::atomic<bool> stop{false};
  std::mutex m;std::condition_variable cv;
  Job job=nullptr;void*argument=nullptr;
#if defined(__aarch64__) || defined(_M_ARM64)
  std::fenv_t floatEnvironment{};
#else
  unsigned csr=0;
#endif
  Counter faults[MaxHelpers+1];
  std::vector<std::thread> threads;
};
}
#endif
