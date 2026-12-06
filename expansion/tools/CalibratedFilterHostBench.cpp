// GPL-2.0-or-later. Paired actual-DLL filter-stage callback comparison.
#define main unused_filter_host_entry
#include "../tests/ProductionHostPerformance.cpp"
#undef main
#include "CpuAuditAffinity.h"
#include <iomanip>
void musicalNotes(Runtime&r,int count){EventList list(count);for(int n=0;n<count;++n){Event e{};e.type=Event::kNoteOnEvent;e.noteOn.pitch=int16(36+n%36);e.noteOn.noteId=n;e.noteOn.velocity=.7f;require(list.addEvent(e)==kResultOk,"note list capacity");}require(list.getEventCount()==count,"note event count mismatch");r.data.inputEvents=&list;r.process();r.data.inputEvents=nullptr;for(int n=0;n<4096;n+=r.data.numSamples)r.process();}
int main(int argc,char**argv){try{require(argc==4||argc==5,"old DLL, new DLL, output directory required");_mm_setcsr(_mm_getcsr()|0x8040);cpuAudit::pin();Module oldModule(argv[1]),newModule(argv[2]);Runtime old(oldModule),now(newModule);std::filesystem::path out=argv[3];std::filesystem::create_directories(out);std::ofstream csv(out/"paired-dll-cpu.csv");csv<<"sample_rate,block,unison,notes,modulated,table,repeat,order,before_median_us,after_median_us,before_p95_us,after_p95_us,before_worst_us,after_worst_us,before_cycles,after_cycles\n"<<std::setprecision(12);
 for(int sr:{48000,96000})for(int block:{64,128})for(auto c:{std::pair<int,int>{0,1},{3,1},{3,16},{0,128}})for(int mod:{0,1})for(int table:{0,1})for(int repeat=0;repeat<(argc==5?25:5);++repeat){
  if(argc==5&&!(sr==96000&&block==128&&c.first==3&&c.second==16&&mod==1&&table==1))continue;
  auto s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Voices]=1;s[xs::Unison]=c.first/3.;s[xs::Keytrack]=0;s[21]=4800./22000;s[22]=.9;s[28]=1;s[6]=mod?.8:0;s[4]=xs::normalized(4,3);if(table){s[xs::XMode]=1;s[xs::XDepth]=.35;for(int o=0;o<2;++o){s[xs::oscParam(o,0)]=.5;s[xs::oscParam(o,1)]=0;s[xs::oscParam(o,4)]=1;}}
  old.configure(s,sr,block,0);now.configure(s,sr,block,0);musicalNotes(old,c.second);musicalNotes(now,c.second);
  Stats a{},b{};double ca=0,cb=0;
  auto run=[&](Runtime&r,Stats&st,double&cycles){for(int i=0;i<1024;i+=block)r.process();std::vector<double>times;times.reserve(8192/block);ULONG64 c0=0,c1=0;QueryThreadCycleTime(GetCurrentThread(),&c0);for(int n=0;n<8192;n+=block)times.push_back(r.process());QueryThreadCycleTime(GetCurrentThread(),&c1);cycles=double(c1-c0)/times.size();st=stats(times);};
  if(repeat%2){run(now,b,cb);run(old,a,ca);}else{run(old,a,ca);run(now,b,cb);}
  csv<<sr<<','<<block<<','<<xs::UnisonCounts[c.first]<<','<<c.second<<','<<mod<<','<<table<<','<<repeat<<','<<(repeat%2?"new_first":"old_first")<<','<<a.median<<','<<b.median<<','<<a.p95<<','<<b.p95<<','<<a.worst<<','<<b.worst<<','<<ca<<','<<cb<<'\n';
 }
 std::cout<<(argc==5?"PASS 25 focused paired 96k/128 U8 x16 PM/TABLE modulated cases":"PASS 320 paired actual-DLL callback cases, 64 workloads x 5 alternating repeats")<<"; all output finite and linked stereo\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
