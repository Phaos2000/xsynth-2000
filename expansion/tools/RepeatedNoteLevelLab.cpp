// GPL-2.0-or-later. Exact-preset repeated-note diagnosis; no production changes.
#define main unused_performance_entry
#include "../tests/ProductionHostPerformance.cpp"
#undef main
#include <memory>
#include <iomanip>
#include <xmmintrin.h>
namespace xs {struct DspValidationProbe {
 static auto& voices(Engine&e){return e.pool;}
 static void isolate(Engine&e,int id){for(auto&v:e.pool)if(v.active&&v.noteId!=id)v={};for(auto&r:e.retirePool)r.count=0;e.topologyTailRemaining=0;}
 static unsigned faults(const Engine&e){return e.numericalFaults;}
 static unsigned steals(const Engine&e){return e.steals;}
};}
constexpr int Rate=48000;
struct NoteEvent{int sample,id;bool on;};
struct Plan{std::string name;int pitch,total;std::vector<int>onsets;std::vector<NoteEvent>events;};
Plan plan(int pitch,bool irregular){
 Plan p{irregular?"IRREGULAR":"REGULAR",pitch,0};int at=12000;const int intervals[]={9120,12960,11040,14880,7680,13920,10080,11520};
 for(int i=0;i<24;++i){p.onsets.push_back(at);p.events.push_back({at,i,true});p.events.push_back({at+4800,i,false});at+=irregular?intervals[i%8]:12000;}
 p.total=at+5*Rate;std::stable_sort(p.events.begin(),p.events.end(),[](auto&a,auto&b){return a.sample<b.sample;});return p;
}
void floating(const std::filesystem::path&p,const std::vector<float>&a){std::ofstream f(p,std::ios::binary);auto put=[&](uint32_t v,int n){for(int i=0;i<n;++i)f.put(char(v>>(8*i)));};f.write("RIFF",4);put(36+uint32_t(a.size()*4),4);f.write("WAVEfmt ",8);put(16,4);put(3,2);put(1,2);put(Rate,4);put(Rate*4,4);put(4,2);put(32,2);f.write("data",4);put(uint32_t(a.size()*4),4);f.write(reinterpret_cast<const char*>(a.data()),a.size()*4);}
struct Metric{double peak=0,energy=0;int n=0;void add(float x){require(std::isfinite(x),"nonfinite");peak=std::max(peak,std::abs(double(x)));energy+=double(x)*x;++n;}double rms()const{return std::sqrt(energy/std::max(1,n));}};
struct Trace{std::vector<float>audio;std::vector<double>individualRms,phase,env;std::vector<int>active;unsigned steals=0;};
Trace source(xs::State s,const xs::table::Document&doc,const Plan&p){
 auto e=std::make_unique<xs::Engine>();e->setAssets(&xs::table::factoryBank(),&doc);e->state=s;e->reset(Rate);Trace t;t.audio.reserve(p.total);size_t cursor=0;
 for(int n=0;n<p.total;++n){if(n%128==0)e->transport(125,true,n*125./(60*Rate),true,true);
  while(cursor<p.events.size()&&p.events[cursor].sample==n){auto event=p.events[cursor++];e->note(p.pitch,event.on,event.on?100.f/127:0,event.id);if(event.on){
   double phase=-1,env=-1;int active=0;for(auto&v:xs::DspValidationProbe::voices(*e))if(v.active){++active;if(v.noteId!=event.id){phase=v.phase[0];env=v.eg[0].value;}}
   t.phase.push_back(phase);t.env.push_back(env);t.active.push_back(active);
   auto alone=std::make_unique<xs::Engine>(*e);xs::DspValidationProbe::isolate(*alone,event.id);Metric m;for(int k=0;k<3840;++k)m.add(alone->next());t.individualRms.push_back(m.rms());
  }}
  float x=e->next();require(e->outputLeft()==x&&e->outputRight()==x,"mono fixture changed");t.audio.push_back(x);
 }
 require(!xs::DspValidationProbe::faults(*e),"numerical fault");t.steals=xs::DspValidationProbe::steals(*e);return t;
}
std::vector<float> host(Module&m,const std::vector<uint8_t>&bytes,const Plan&p,int block){
 Runtime r(m);ProcessSetup setup{};setup.processMode=kRealtime;setup.symbolicSampleSize=kSample32;setup.maxSamplesPerBlock=1024;setup.sampleRate=Rate;require(r.processor->setupProcessing(setup)==kResultOk,"setup");MemoryStream stream(const_cast<uint8_t*>(bytes.data()),bytes.size());require(r.component->setState(&stream)==kResultOk,"original preset bytes");r.component->activateBus(kAudio,kOutput,0,true);r.component->activateBus(kEvent,kInput,0,true);require(r.component->setActive(true)==kResultOk,"active");require(r.processor->setProcessing(true)==kResultOk,"processing");
 ProcessContext context{};context.state=ProcessContext::kTempoValid|ProcessContext::kProjectTimeMusicValid|ProcessContext::kPlaying;context.sampleRate=Rate;context.tempo=125;r.data.processContext=&context;
 std::vector<float>a;a.reserve(p.total);size_t cursor=0;
 for(int n=0;n<p.total;n+=block){r.data.numSamples=std::min(block,p.total-n);context.projectTimeSamples=n;context.projectTimeMusic=n*125./(60*Rate);EventList list;
  while(cursor<p.events.size()&&p.events[cursor].sample<n+r.data.numSamples){auto event=p.events[cursor++];Event ev{};ev.sampleOffset=event.sample-n;ev.type=event.on?Event::kNoteOnEvent:Event::kNoteOffEvent;if(event.on){ev.noteOn.pitch=p.pitch;ev.noteOn.noteId=event.id;ev.noteOn.velocity=100.f/127;}else{ev.noteOff.pitch=p.pitch;ev.noteOff.noteId=event.id;}list.addEvent(ev);}r.data.inputEvents=&list;r.process();a.insert(a.end(),r.left.begin(),r.left.begin()+r.data.numSamples);
 }return a;
}
void measure(std::ofstream&csv,const char*path,const char*variant,const Plan&p,const Trace&t){
 for(int i=0;i<24;++i){Metric m;int at=p.onsets[i];for(int n=at;n<at+3840;++n)m.add(t.audio[n]);csv<<path<<','<<variant<<','<<p.pitch<<','<<p.name<<','<<i+1<<','<<at<<','<<m.rms()<<','<<m.peak<<','<<(t.individualRms.empty()?0:t.individualRms[i])<<','<<(t.active.empty()?0:t.active[i])<<','<<(t.phase.empty()?0:t.phase[i])<<','<<(t.env.empty()?0:t.env[i])<<','<<t.steals<<'\n';}
}
int main(int argc,char**argv){try{require(argc==4,"preset output DLL");_mm_setcsr(_mm_getcsr()|0x8040);std::filesystem::path out=argv[2];std::filesystem::create_directories(out/"audio");
 std::ifstream f(argv[1],std::ios::binary);std::vector<uint8_t>bytes{std::istreambuf_iterator<char>(f),{}};xs::State saved;xs::table::Document doc;require(xs::decodeDocument(bytes.data(),bytes.size(),saved,doc),"fixture decode");
 std::ofstream params(out/"parameters.csv");params<<"id,name,normalized,value\n";for(int id=0;id<xs::Count;++id){char text[128]{};if(id>=34)xs::extraText(id,saved[id],text,sizeof text);else if(id<24)std::snprintf(text,sizeof text,"%.12g",xs::physical(id,saved[id]));params<<id<<','<<(id<24?xs::specs[id].name:id>=34&&id<xs::MatrixFirst?xs::extraSpecs[id-34].name:"parameter")<<','<<std::setprecision(17)<<saved[id]<<','<<text<<'\n';}
 std::ofstream csv(out/"note-levels.csv");csv<<"path,variant,pitch,sequence,note,onset_sample,rms80ms,peak80ms,new_voice_rms80ms,active_onset,last_tail_phase,last_tail_envelope,total_steals\n";csv<<std::setprecision(12);Module module(argv[3]);
 for(int pitch:{72,60})for(bool irregular:{false,true}){auto p=plan(pitch,irregular);std::vector<float>reference;for(std::string variant:{"ORIGINAL","SHORT_RELEASE","VOICES32","VCO1_ONLY"}){
  if(pitch==60&&variant!="ORIGINAL")continue;xs::State s=saved;if(variant=="SHORT_RELEASE")s[12]=0;if(variant=="VOICES32")s[xs::Voices]=1;if(variant=="VCO1_ONLY")s[7]=0;
  auto t=source(s,doc,p);measure(csv,"source",variant.c_str(),p,t);csv.flush();if(variant=="ORIGINAL"||variant=="SHORT_RELEASE"){auto stateBytes=variant=="ORIGINAL"?bytes:xs::encodeDocument(s,doc);auto h=host(module,stateBytes,p,128);require(h==t.audio,"source/actual DLL differ");Trace hostTrace;hostTrace.audio=h;measure(csv,"plugin",variant.c_str(),p,hostTrace);if(variant=="ORIGINAL"&&pitch==72&&!irregular){reference=h;for(int block:{64,256})require(host(module,bytes,p,block)==h,"block-specific repeated note audio");}
   std::string name=variant+"_MIDI"+std::to_string(pitch)+"_"+p.name;floating(out/"audio"/(name+"_RAW_FLOAT.wav"),h);for(auto&x:h)x*=.25f;wav(out/"audio"/(name+"_MONITOR_minus12dB.wav"),h);
  }
  std::cout<<pitch<<' '<<p.name<<' '<<variant<<" done\n";
 }}
 auto e=std::make_unique<xs::Engine>();e->state=saved;e->reset(Rate);std::cout<<"PASS exact preset/source/actual DLL;24fixed-velocity notes per sequence;regular/irregular; MIDI72/60;64/128/256 block parity.\n";return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}

