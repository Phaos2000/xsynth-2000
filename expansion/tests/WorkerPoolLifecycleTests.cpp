// GPL-2.0-or-later. Worker pool publication, waking, fault collection and teardown.
#ifdef _WIN32
#include "GroupWorkers.h"
#else
#include "PortableWorkers.h"
#endif
#include <array>
#include <cassert>
#include <chrono>
#include <iostream>
#include <memory>
#include <thread>
#include <xmmintrin.h>

namespace {
std::unique_ptr<xs::GroupRunner> make(int helpers) {
#ifdef _WIN32
    return std::make_unique<xs::GroupWorkers>(helpers,false);
#else
    return std::make_unique<xs::PortableWorkers>(helpers);
#endif
}
struct Job {
    std::array<unsigned,8> seen{}, csr{};
    unsigned generation=0;
};
void call(void* context,int share) {
    auto& j=*static_cast<Job*>(context);
    j.seen[share]=j.generation;
    j.csr[share]=_mm_getcsr();
    if(xs::workerFaultSink)++*xs::workerFaultSink;
}
bool check(bool value,const char* reason) {
    if(!value)std::cerr<<"FAIL "<<reason<<'\n';
    return value;
}
}
int main() {
    for(int helpers:{1,3}) {
        // Teardown even if a newly created helper has not entered its loop yet.
        for(int iteration=0;iteration<64;++iteration)make(helpers);
        auto workers=make(helpers);
        if(!check(workers->shares()==helpers+1,"share count"))return 1;
        const unsigned saved=_mm_getcsr();
        Job j;
        for(unsigned generation=1;generation<=128;++generation) {
            j.generation=generation;
            // Alternate FTZ/DAZ and rounding mode to prove MXCSR copies per job.
            unsigned csr=(saved&~0xe040u)|((generation&1)?0xa040u:0);
            _mm_setcsr(csr);
            // Idle long enough for helpers to block, then verify the next wake.
            if(generation%8==0)std::this_thread::sleep_for(std::chrono::milliseconds(2));
            workers->run(call,&j);
            for(int share=0;share<workers->shares();++share)
                if(!check(j.seen[share]==generation&&j.csr[share]==csr,"job publication/MXCSR"))return 1;
            if(!check(workers->takeFaults()==unsigned(helpers),"helper fault collection"))return 1;
            if(!check(workers->takeFaults()==0,"helper fault reset"))return 1;
        }
        _mm_setcsr(saved);
    }
    std::cout<<"PASS worker pool immediate teardown, repeated publication/sleep and wake, MXCSR parity and helper fault collection\n";
}
