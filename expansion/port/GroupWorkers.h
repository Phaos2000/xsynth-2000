// GPL-2.0-or-later. Worker-thread prototype (candidate only, XSYNTH_WORKER_THREADS).
// A small pool of helper threads that render whole unison note groups in
// parallel inside one sample. The caller's thread takes share 0. Helpers spin
// briefly on a generation counter, then sleep in WaitOnAddress, so nothing on
// the audio path allocates, locks or makes a system call except one wake per
// host block. Helpers copy the caller's MXCSR before every job so flush-to-zero
// and rounding match the audio thread exactly.
#pragma once
#ifdef XSYNTH_WORKER_THREADS
#include "GroupRunner.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <avrt.h>
#include <atomic>
#include <thread>
#include <vector>
#include <immintrin.h>
#include <intrin.h>
#pragma comment(lib,"Synchronization.lib")
#pragma comment(lib,"avrt.lib")
namespace xs {
class GroupWorkers final:public GroupRunner {
public:
  static constexpr int MaxHelpers=7;
  explicit GroupWorkers(int helperCount,bool proAudio=true):helpers(helperCount<0?0:helperCount>MaxHelpers?MaxHelpers:helperCount){
    // The starting generation is read here, before any helper exists: a helper that
    // started after an immediate destructor would otherwise wait for a generation
    // that never comes (seen in the validator state-transition test).
    const unsigned initial=generation.load();
    // Join already-created helpers if OS thread creation fails partway through.
    threads.reserve(helpers);
    try{for(int h=0;h<helpers;++h)threads.emplace_back([this,h,proAudio,initial]{loop(h+1,proAudio,initial);});}
    catch(...){shutdown();throw;}
  }
  ~GroupWorkers()override{shutdown();}
  GroupWorkers(const GroupWorkers&)=delete;GroupWorkers&operator=(const GroupWorkers&)=delete;
  int shares()const override{return helpers+1;}
  // Runs job(context,0..shares-1); returns when every share has finished.
  void run(Job f,void*context)override{
    job=f;argument=context;csr=_mm_getcsr();remaining.store(helpers,std::memory_order_relaxed);
    generation.fetch_add(1,std::memory_order_seq_cst);
    if(sleepers.load(std::memory_order_seq_cst))WakeByAddressAll(&generation);
    f(context,0);
    while(remaining.load(std::memory_order_acquire))_mm_pause();
  }
  // Faults counted by helpers since the last call.
  unsigned takeFaults()override{unsigned sum=0;for(int h=1;h<=helpers;++h){sum+=faults[h].value;faults[h].value=0;}return sum;}
private:
  void shutdown(){stop.store(true);generation.fetch_add(1);WakeByAddressAll(&generation);for(auto&t:threads)t.join();}
  struct alignas(64) Counter{unsigned value=0;};
  void loop(int share,bool proAudio,unsigned initial){
    HANDLE task=nullptr;DWORD index=0;
    if(proAudio)task=AvSetMmThreadCharacteristicsW(L"Pro Audio",&index);
    if(proAudio)SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_TIME_CRITICAL);
    workerFaultSink=&faults[share].value;
    unsigned seen=initial;
    for(;;){
      unsigned long long start=__rdtsc();
      unsigned now;
      while((now=generation.load(std::memory_order_acquire))==seen){
        if(__rdtsc()-start<SpinCycles){_mm_pause();continue;}
        sleepers.fetch_add(1,std::memory_order_seq_cst);
        if(generation.load(std::memory_order_seq_cst)==seen&&!stop.load())WaitOnAddress(&generation,&seen,sizeof(seen),INFINITE);
        sleepers.fetch_sub(1,std::memory_order_seq_cst);
        start=__rdtsc();
      }
      seen=now;
      if(stop.load())break;
      if(_mm_getcsr()!=csr)_mm_setcsr(csr);
      job(argument,share);
      remaining.fetch_sub(1,std::memory_order_release);
    }
    if(task)AvRevertMmThreadCharacteristics(task);
  }
  static constexpr unsigned long long SpinCycles=200000; // about 70 us at 3 GHz
  int helpers;
  alignas(64) std::atomic<unsigned> generation{0};
  alignas(64) std::atomic<int> remaining{0};
  alignas(64) std::atomic<int> sleepers{0};
  std::atomic<bool> stop{false};
  Job job=nullptr;void*argument=nullptr;unsigned csr=0;
  Counter faults[MaxHelpers+1];
  std::vector<std::thread> threads;
};
}
#endif
