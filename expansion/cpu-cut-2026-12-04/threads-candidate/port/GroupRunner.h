// GPL-2.0-or-later. Worker-thread prototype (candidate only, XSYNTH_WORKER_THREADS).
// Standard-library-only interface the engine sees, so engine headers never pull in
// windows.h. The Windows implementation is GroupWorkers.h, included only by the
// plugin and the offline check.
#pragma once
#ifdef XSYNTH_WORKER_THREADS
namespace xs {
// Numerical-fault counter of the current helper thread; null on the audio thread.
inline thread_local unsigned* workerFaultSink=nullptr;
class GroupRunner {
public:
  using Job=void(*)(void*context,int share);
  virtual ~GroupRunner()=default;
  virtual int shares()const=0;
  // Runs job(context,0..shares-1); returns when every share has finished.
  virtual void run(Job f,void*context)=0;
  // Faults counted by helpers since the last call.
  virtual unsigned takeFaults()=0;
};
}
#endif
