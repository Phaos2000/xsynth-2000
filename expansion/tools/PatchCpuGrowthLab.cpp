// GPL-2.0-or-later. Isolated supplied-patch CPU-growth diagnosis, no device I/O.
#define main unused_host_performance_entry
#include "../tests/ProductionHostPerformance.cpp"
#undef main
#include <memory>
#include <iomanip>
#include <xmmintrin.h>
#include "CpuAuditAffinity.h"
namespace xs {struct DspValidationProbe {
 static void control8(Engine&e){if(e.changed)e.prepare();e.sampleControl=false;}
 static int tails(const Engine&e){int n=0;for(auto&r:e.retirePool)n+=r.count;return n;}
 static unsigned steals(const Engine&e){return e.steals;}
 static unsigned faults(const Engine&e){return e.numericalFaults;}
};}
constexpr int Rate=48000;
struct ScheduledNote {int sample,pitch,id;bool on;};
std::vector<ScheduledNote> schedule(int chord){std::vector<ScheduledNote> result;int id=0;int pitches[]={60,64,67,72};
 for(int at=Rate;at<17*Rate;at+=11520)for(int k=0;k<chord;++k){int pitch=chord==1?72:pitches[k];result.push_back({at,pitch,id,true});result.push_back({at+5760,pitch,id++,false});}
 std::stable_sort(result.begin(),result.end(),[](auto&a,auto&b){return a.sample<b.sample;});return result;
}
struct Bucket {std::vector<double> ordinary,onset;int voices=0,tails=0;double peak=0;};
void report(std::ofstream&f,const std::string&path,const std::string&variant,int chord,int block,const std::vector<Bucket>&b,unsigned steals,uint64_t hash){
 for(size_t i=0;i<b.size();++i){auto a=b[i].ordinary,o=b[i].onset;if(a.empty())a=o;auto s=stats(a);double note=o.empty()?0:*std::max_element(o.begin(),o.end());f<<path<<','<<variant<<','<<chord<<','<<block<<','<<i<<','<<b[i].voices<<','<<b[i].tails<<','<<s.median<<','<<s.p95<<','<<s.worst<<','<<note<<','<<s.median/(block*1e6/Rate)*100<<','<<b[i].peak<<','<<steals<<','<<hash<<'\n';}f.flush();
}
void hashSample(uint64_t&hash,float sample){require(std::isfinite(sample),"nonfinite output");uint32_t v;std::memcpy(&v,&sample,4);hash^=v;hash*=1099511628211ull;}
int main(int argc,char**argv){try{require(argc>=5,"preset output source|dll variant|DLL [chord] [block]");_mm_setcsr(_mm_getcsr()|0x8040);
 auto chosen=cpuAudit::pin();
 std::filesystem::path out=argv[2];std::filesystem::create_directories(out);std::ifstream input(argv[1],std::ios::binary);std::vector<uint8_t>bytes{std::istreambuf_iterator<char>(input),{}};xs::State saved;xs::table::Document doc;require(xs::decodeDocument(bytes.data(),bytes.size(),saved,doc),"preset decode");
 std::ofstream environment(out/"timing-environment.txt");environment<<"Benchmark affinity mask="<<chosen<<"; above-normal benchmark thread;48k/125BPM; serial labs, no audio device. Shared desktop background remains possible.\n";
 std::ofstream param(out/"parameters.csv");param<<"id,normalized\n";for(int i=0;i<xs::Count;++i)param<<i<<','<<std::setprecision(17)<<saved[i]<<'\n';
 std::ofstream assets(out/"user-dimensions.txt");for(size_t i=0;i<doc.slots.size();++i)if(auto&t=doc.slots[i])assets<<i<<' '<<t->name<<' '<<t->playback.length<<'x'<<t->playback.frames<<'\n';
 const bool dll=std::string(argv[3])=="dll";const std::string variant=dll?std::filesystem::path(argv[4]).parent_path().parent_path().parent_path().parent_path().filename().u8string():argv[4];int chord=argc>5?std::atoi(argv[5]):1,block=argc>6?std::atoi(argv[6]):128;require(chord==1||chord==4,"chord 1 or 4");require(block==64||block==128||block==256,"block 64/128/256");
 auto events=schedule(chord);size_t cursor=0;const int seconds=40;std::vector<Bucket> buckets(seconds);uint64_t hash=1469598103934665603ull;unsigned steals=0;
 std::ofstream csv(out/(std::string(dll?"dll":"source")+"-"+variant+"-n"+std::to_string(chord)+"-b"+std::to_string(block)+".csv"));csv<<"path,variant,chord,block,second,max_primary,max_steal_tails,ordinary_median_us,ordinary_p95_us,ordinary_worst_us,onset_worst_us,median_budget_percent,peak,steals,audio_hash\n";
 std::ofstream rawAudio;if(argc>7&&std::string(argv[7])=="raw")rawAudio.open(out/"audio-stereo.f32",std::ios::binary);std::array<float,2048> rawBlock{};
 if(!dll){auto e=std::make_unique<xs::Engine>();e->setAssets(&xs::table::factoryBank(),&doc);e->state=saved;
  if(variant=="NO_MOD"){for(int l=0;l<4;++l){e->state[xs::lfoParam(l,1)]=e->state[xs::lfoParam(l,2)]=0;}for(int i=0;i<xs::MatrixSlots;++i)e->state[xs::matrixId(i)]=e->state[xs::SourceExtensionFirst+i]=0;}
  if(variant=="ANALYTIC")for(int o=0;o<2;++o)e->state[xs::oscParam(o,0)]=0;
  if(variant=="SHORT_RELEASE")e->state[12]=0;
  e->reset(Rate);
  for(int at=0;at<seconds*Rate;at+=block){int count=std::min(block,seconds*Rate-at);bool onset=false;e->transport(125,true,at*125./(60*Rate),true,true);auto start=std::chrono::steady_clock::now();
   for(int n=0;n<count;++n){while(cursor<events.size()&&events[cursor].sample==at+n){auto event=events[cursor++];e->note(event.pitch,event.on,event.on?100.f/127:0,event.id);onset|=event.on;}if(variant=="CONTROL8_DIAGNOSTIC")xs::DspValidationProbe::control8(*e);e->next();hashSample(hash,e->outputLeft());hashSample(hash,e->outputRight());buckets[(at+n)/Rate].peak=std::max(buckets[(at+n)/Rate].peak,std::abs(double(e->outputLeft())));}
   double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();auto&b=buckets[at/Rate];(onset?b.onset:b.ordinary).push_back(us);b.voices=std::max(b.voices,e->activeVoices());b.tails=std::max(b.tails,xs::DspValidationProbe::tails(*e));
  }steals=xs::DspValidationProbe::steals(*e);require(!xs::DspValidationProbe::faults(*e),"numerical faults");
 }else{std::ofstream callbacks(out/("callbacks-"+variant+"-n"+std::to_string(chord)+"-b"+std::to_string(block)+".csv"));callbacks<<"sample,onset,wall_us,thread_cycles\n";Module module(argv[4]);Runtime r(module);ProcessSetup setup{};setup.processMode=kRealtime;setup.symbolicSampleSize=kSample32;setup.maxSamplesPerBlock=1024;setup.sampleRate=Rate;require(r.processor->setupProcessing(setup)==kResultOk,"setup");MemoryStream stream(bytes.data(),bytes.size());require(r.component->setState(&stream)==kResultOk,"exact state");r.component->activateBus(kAudio,kOutput,0,true);r.component->activateBus(kEvent,kInput,0,true);require(r.component->setActive(true)==kResultOk,"active");require(r.processor->setProcessing(true)==kResultOk,"processing");ProcessContext context{};context.state=ProcessContext::kTempoValid|ProcessContext::kProjectTimeMusicValid|ProcessContext::kPlaying;context.sampleRate=Rate;context.tempo=125;r.data.processContext=&context;
  for(int at=0;at<seconds*Rate;at+=block){r.data.numSamples=std::min(block,seconds*Rate-at);context.projectTimeSamples=at;context.projectTimeMusic=at*125./(60*Rate);bool onset=false;EventList list;
   while(cursor<events.size()&&events[cursor].sample<at+r.data.numSamples){auto event=events[cursor++];Event ev{};ev.sampleOffset=event.sample-at;ev.type=event.on?Event::kNoteOnEvent:Event::kNoteOffEvent;if(event.on){ev.noteOn.pitch=event.pitch;ev.noteOn.noteId=event.id;ev.noteOn.velocity=100.f/127;}else{ev.noteOff.pitch=event.pitch;ev.noteOff.noteId=event.id;}list.addEvent(ev);onset|=event.on;}
   r.data.inputEvents=&list;ULONG64 cyclesBefore=0,cyclesAfter=0;QueryThreadCycleTime(GetCurrentThread(),&cyclesBefore);auto start=std::chrono::steady_clock::now();require(r.processor->process(r.data)==kResultOk,"process");double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();QueryThreadCycleTime(GetCurrentThread(),&cyclesAfter);callbacks<<at<<','<<onset<<','<<us<<','<<cyclesAfter-cyclesBefore<<'\n';auto&b=buckets[at/Rate];(onset?b.onset:b.ordinary).push_back(us);
   for(int n=0;n<r.data.numSamples;++n){hashSample(hash,r.left[n]);hashSample(hash,r.right[n]);b.peak=std::max(b.peak,std::abs(double(r.left[n])));rawBlock[2*n]=r.left[n];rawBlock[2*n+1]=r.right[n];}if(rawAudio)rawAudio.write(reinterpret_cast<const char*>(rawBlock.data()),r.data.numSamples*2*sizeof(float));
  }
 }
 report(csv,dll?"dll":"source",variant,chord,block,buckets,steals,hash);std::cout<<"PASS "<<(dll?"dll ":"source ")<<variant<<" chord="<<chord<<" block="<<block<<" audio_hash="<<hash<<"\n";return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
