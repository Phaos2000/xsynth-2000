// GPL-2.0-or-later. Paired actual-DLL filter-stage callback comparison.
#define main unused_filter_host_entry
#include "../tests/ProductionHostPerformance.cpp"
#undef main
#include "CpuAuditAffinity.h"
#include <iomanip>
void musicalNotes(Runtime&r,int count){EventList list(count);for(int n=0;n<count;++n){Event e{};e.type=Event::kNoteOnEvent;e.noteOn.pitch=int16(36+n%36);e.noteOn.noteId=n;e.noteOn.velocity=.7f;require(list.addEvent(e)==kResultOk,"note list capacity");}require(list.getEventCount()==count,"note event count mismatch");r.data.inputEvents=&list;r.process();r.data.inputEvents=nullptr;for(int n=0;n<4096;n+=r.data.numSamples)r.process();}
int main(int argc,char**argv){try{require(argc==4,"old DLL, new DLL, output directory required");_mm_setcsr(_mm_getcsr()|0x8040);cpuAudit::pin();Module oldModule(argv[1]),newModule(argv[2]);Runtime old(oldModule),now(newModule);std::filesystem::path out=argv[3];std::filesystem::create_directories(out);std::ofstream csv(out/"paired-dll-cpu.csv");csv<<"sample_rate,block,unison,notes,modulated,table,resonance,repeat,order,before_median_us,after_median_us,before_p95_us,after_p95_us,before_worst_us,after_worst_us,before_cycles,after_cycles\n"<<std::setprecision(12);
 for(int sr:{48000})for(int block:{64,128})for(int u=0;u<4;++u)for(int notes:{1,2,4,8,16})for(int table:{0,1})for(double resonance:{.9,.98,1.})for(int repeat=0;repeat<3;++repeat){
  std::pair<int,int>c{u,notes};int mod=1;
  auto s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Voices]=1;s[xs::Unison]=c.first/3.;s[xs::Keytrack]=0;s[21]=4800./22000;s[22]=resonance;s[28]=1;s[6]=mod?.8:0;s[4]=xs::normalized(4,3);if(table){s[xs::XMode]=1;s[xs::XDepth]=.35;for(int o=0;o<2;++o){s[xs::oscParam(o,0)]=.5;s[xs::oscParam(o,1)]=0;s[xs::oscParam(o,4)]=1;}}
  old.configure(s,sr,block,0);now.configure(s,sr,block,0);musicalNotes(old,c.second);musicalNotes(now,c.second);
  if(resonance==.9){old.process();now.process();for(int i=0;i<block;++i)require(old.left[i]==now.left[i]&&old.right[i]==now.right[i],"Unapproved lower-range DLL audio difference");}
  Stats a{},b{};double ca=0,cb=0;
  auto run=[&](Runtime&r,Stats&st,double&cycles){for(int i=0;i<1024;i+=block)r.process();std::vector<double>times;times.reserve(8192/block);ULONG64 c0=0,c1=0;QueryThreadCycleTime(GetCurrentThread(),&c0);for(int n=0;n<8192;n+=block)times.push_back(r.process());QueryThreadCycleTime(GetCurrentThread(),&c1);cycles=double(c1-c0)/times.size();st=stats(times);};
  if(repeat%2){run(now,b,cb);run(old,a,ca);}else{run(old,a,ca);run(now,b,cb);}
  csv<<sr<<','<<block<<','<<xs::UnisonCounts[c.first]<<','<<c.second<<','<<mod<<','<<table<<','<<resonance<<','<<repeat<<','<<(repeat%2?"new_first":"old_first")<<','<<a.median<<','<<b.median<<','<<a.p95<<','<<b.p95<<','<<a.worst<<','<<b.worst<<','<<ca<<','<<cb<<'\n';
 }
 std::cout<<"PASS 720 paired real-DLL callbacks: U1/2/4/8 x 1/2/4/8/16 notes, 48k64/128, analytic/PM TABLE, R.9/.98/1; exact R.9 audio comparisons\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
