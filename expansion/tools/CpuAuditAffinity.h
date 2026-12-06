// GPL-2.0-or-later. Offline benchmark affinity only; never included by plugin.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdlib>
#include <stdexcept>
namespace cpuAudit {
inline DWORD_PTR pin(){
 DWORD_PTR available=0,system=0;GetProcessAffinityMask(GetCurrentProcess(),&available,&system);
 DWORD_PTR chosen=1;while((chosen<<1)&&((chosen<<1)<=available))chosen<<=1;while(chosen&&!(chosen&available))chosen>>=1;
 if(const char*value=std::getenv("XSYNTH_AUDIT_CPU")){char*end=nullptr;unsigned index=unsigned(std::strtoul(value,&end,10));if(!end||*end||index>=sizeof(DWORD_PTR)*8||!(available&(DWORD_PTR(1)<<index)))throw std::runtime_error("Invalid XSYNTH_AUDIT_CPU");chosen=DWORD_PTR(1)<<index;}
 if(chosen&&!SetThreadAffinityMask(GetCurrentThread(),chosen))throw std::runtime_error("Benchmark affinity failed");
 SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_ABOVE_NORMAL);return chosen;
}
}
