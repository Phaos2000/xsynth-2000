#pragma once
#include <sched.h>
#include <cstdlib>
namespace cpuAudit{inline unsigned long pin(){int c=0;if(const char*v=std::getenv("XSYNTH_AUDIT_CPU"))c=std::atoi(v);cpu_set_t s;CPU_ZERO(&s);CPU_SET(c,&s);sched_setaffinity(0,sizeof s,&s);return 1ul<<c;}}
