// GPL-2.0-or-later. One owned background thread for WAVE PROGRAMMER jobs
// (file read/decode, USER table preparation). Never used by the audio thread.
#pragma once
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <windows.h>
#include <xmmintrin.h>
namespace xs {
// Runs below normal priority so editing never competes with audio rendering,
// with FTZ/DAZ set like the audio thread. Unlike std::async, a future from
// submit() does not block in its destructor; the destructor of this worker
// drops queued jobs and waits only for the job that is already running.
class ProgrammerWorker {
  std::mutex lock;std::condition_variable wake;std::deque<std::function<void()>> queue;bool stopping=false;std::thread thread;
  void run(){
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);_mm_setcsr(_mm_getcsr()|0x8040);
    for(;;){std::function<void()> job;
      {std::unique_lock<std::mutex> l(lock);wake.wait(l,[&]{return stopping||!queue.empty();});if(stopping)return;job=std::move(queue.front());queue.pop_front();}
      job();
    }
  }
public:
  ProgrammerWorker():thread([this]{run();}){}
  ProgrammerWorker(const ProgrammerWorker&)=delete;ProgrammerWorker&operator=(const ProgrammerWorker&)=delete;
  ~ProgrammerWorker(){{std::lock_guard<std::mutex> l(lock);stopping=true;queue.clear();}wake.notify_all();if(thread.joinable())thread.join();}
  template<class F> auto submit(F f)->std::future<decltype(f())>{
    using Result=decltype(f());auto task=std::make_shared<std::packaged_task<Result()>>(std::move(f));auto result=task->get_future();
    {std::lock_guard<std::mutex> l(lock);queue.emplace_back([task]{(*task)();});}wake.notify_one();return result;
  }
};
}
