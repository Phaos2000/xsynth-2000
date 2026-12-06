// GPL-2.0-or-later. Read CPU occupancy; recommend one core without changing apps.
#include "CpuAuditAffinity.h"
#include <vector>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <limits>
struct CpuTimes{LARGE_INTEGER idle,kernel,user,dpc,interrupt;ULONG count;};
int main(int argc,char**argv){try{
 if(argc!=2)throw std::runtime_error("Output JSON required");
 using Query=LONG(WINAPI*)(ULONG,PVOID,ULONG,PULONG);auto query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQuerySystemInformation"));if(!query)throw std::runtime_error("CPU telemetry unavailable");
 unsigned count=GetActiveProcessorCount(0);std::vector<CpuTimes>a(count),b(count);ULONG bytes=0;
 if(query(8,a.data(),ULONG(a.size()*sizeof(CpuTimes)),&bytes)<0)throw std::runtime_error("CPU telemetry read failed");Sleep(500);
 if(query(8,b.data(),ULONG(b.size()*sizeof(CpuTimes)),&bytes)<0)throw std::runtime_error("CPU telemetry read failed");
 std::vector<double>load(count);for(unsigned i=0;i<count;++i){auto total=b[i].kernel.QuadPart-a[i].kernel.QuadPart+b[i].user.QuadPart-a[i].user.QuadPart;auto idle=b[i].idle.QuadPart-a[i].idle.QuadPart;load[i]=total?double(total-idle)/total:1;}
 DWORD length=0;GetLogicalProcessorInformation(nullptr,&length);std::vector<SYSTEM_LOGICAL_PROCESSOR_INFORMATION>cores(length/sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION));if(!GetLogicalProcessorInformation(cores.data(),&length))throw std::runtime_error("Core topology failed");
 DWORD_PTR allowed=0,system=0;GetProcessAffinityMask(GetCurrentProcess(),&allowed,&system);double best=std::numeric_limits<double>::max();unsigned cpu=0;
 for(auto&core:cores)if(core.Relationship==RelationProcessorCore){double sum=0;unsigned selected=0;double least=2;bool valid=false;for(unsigned i=0;i<count;++i)if(core.ProcessorMask&(DWORD_PTR(1)<<i)){sum+=load[i];if((allowed&(DWORD_PTR(1)<<i))&&load[i]<least){least=load[i];selected=i;valid=true;}}if(valid&&sum<best){best=sum;cpu=selected;}}
 std::ofstream output(argv[1]);output<<std::setprecision(8)<<"{\n  \"recommended_cpu\": "<<cpu<<",\n  \"logical_cpu_load\": [";for(unsigned i=0;i<count;++i)output<<(i?", ":"")<<load[i];output<<"],\n  \"method\": \"500 ms kernel/user/idle deltas; least-busy available physical core; no other process changed\"\n}\n";
 std::cout<<cpu<<'\n';return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
