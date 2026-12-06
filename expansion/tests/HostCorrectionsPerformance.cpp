// GPL-2.0-or-later. Corrective actual-DLL callback distributions and supplied preset.
#define main previous_profile_main
#include "ProductionHostPerformance.cpp"
#undef main
#include <thread>
#include <atomic>
struct Distribution{double mean,median,p95,p99,worst;size_t misses;};
Distribution distribution(std::vector<double>v,double budget){auto a=stats(v);size_t misses=std::count_if(v.begin(),v.end(),[&](double x){return x>budget;});std::sort(v.begin(),v.end());return{a.mean,a.median,a.p95,v[size_t(std::ceil(.99*v.size()))-1],a.worst,misses};}
int main(int argc,char**argv){try{require(argc==5||argc==6,"DLL,review,phase,preset required");bool primaryOnly=argc==6;std::filesystem::path out=argv[2];std::string phase=argv[3];Module module(argv[1]);Runtime runtime(module);
 std::ifstream pf(argv[4],std::ios::binary);std::vector<uint8_t>bytes{std::istreambuf_iterator<char>(pf),{}};xs::State preset;xs::table::Document assets;require(xs::decodeDocument(bytes.data(),bytes.size(),preset,assets),"supplied preset decode");
 std::filesystem::create_directories(out/"benchmarks");bool fresh=!std::filesystem::exists(out/"benchmarks/buffer-size-performance.csv");std::ofstream csv(out/"benchmarks/buffer-size-performance.csv",phase=="before"?std::ios::out:std::ios::app);if(phase=="before"||fresh)csv<<"phase,category,scenario,sample_rate,block,voices,audible_vcos,callbacks,mean_us,median_us,p95_us,p99_us,worst_us,over_budget_count,over_budget_percent,mean_budget_ratio,p99_budget_ratio,worst_budget_ratio,rail_samples\n";
 auto report=[&](const char*category,const char*scenario,int sr,int block,int voices,int vcos,const std::vector<double>&times,size_t rails){double budget=block*1e6/sr;auto d=distribution(times,budget);csv<<phase<<','<<category<<','<<scenario<<','<<sr<<','<<block<<','<<voices<<','<<vcos<<','<<times.size()<<','<<d.mean<<','<<d.median<<','<<d.p95<<','<<d.p99<<','<<d.worst<<','<<d.misses<<','<<100.*d.misses/times.size()<<','<<d.mean/budget<<','<<d.p99/budget<<','<<d.worst/budget<<','<<rails<<'\n';csv.flush();};
 const char*names[]={"CLASSIC","CLEAN","RASTER32","HOLD-STEP","HOLD-MORPH","LINEAR-STEP","LINEAR-MORPH","BAND-STEP","BAND-MORPH"};int rows=0;
 if(!primaryOnly){for(int sr:{44100,48000,96000})for(int block:{16,32,64,128,256,512})for(int voices:{1,8,16,32})for(int vcos:{1,2})for(int mode=0;mode<9;++mode){runtime.configure(stateFor(mode,voices,vcos),sr,block,voices);std::vector<double>times;times.reserve(200);size_t rails=0;for(int n=0;n<200;++n){times.push_back(runtime.process());for(int i=0;i<block;++i)rails+=std::abs(runtime.left[i])>=1;}report("GRID",names[mode],sr,block,voices,vcos,times,rails);if(++rows%216==0)std::cout<<phase<<" grid "<<rows<<std::endl;}
 for(int block:{16,32,64,128,256,512})for(int notes:{1,2,4}){runtime.configure(preset,48000,block,notes,assets);std::vector<double>times;size_t rails=0;for(int n=0;n<1000;++n){times.push_back(runtime.process());for(int i=0;i<block;++i)rails+=std::abs(runtime.left[i])>=1;}report("USER-PRESET","sustained",48000,block,notes*8,2,times,rails);}
 }
 for(int scenario=0;scenario<3;++scenario){runtime.configure(preset,48000,64,0,assets);std::vector<double>times;times.reserve(7500);std::atomic<bool>stop{false},failed{false};std::atomic<int>snapshots{0};std::thread ui;
  if(scenario==2)ui=std::thread([&]{while(!stop){MemoryStream stream;if(runtime.component->getState(&stream)!=kResultOk)failed=true;++snapshots;std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
  auto due=std::chrono::steady_clock::now();size_t rails=0;
  for(int start=0;start<480000;start+=64){EventList events;ParameterChanges changes;int32 index=0;for(int n=0;n<64;++n){int sample=start+n;if(sample%12000==0||sample%12000==9600){Event e{};e.sampleOffset=n;int voice=(sample/12000)%4;e.type=sample%12000==0?Event::kNoteOnEvent:Event::kNoteOffEvent;if(e.type==Event::kNoteOnEvent){e.noteOn.pitch=int16(48+voice*4);e.noteOn.noteId=sample/12000;e.noteOn.velocity=.7f;}else{e.noteOff.pitch=int16(48+voice*4);e.noteOff.noteId=sample/12000;}events.addEvent(e);}}
   if(scenario){auto point=[&](int id,double value){changes.addParameterData(xs::hostId(id),index)->addPoint(0,value,index);};point(xs::oscParam(1,3),.5+.45*std::sin(2*xs::Pi*start/(48000*5.)));if(start%24000<64)point(xs::oscParam(1,1),((start/24000)%2?10:32)/65535.);}
   runtime.data.inputEvents=&events;times.push_back(runtime.process(scenario?&changes:nullptr));runtime.data.inputEvents=nullptr;for(float x:runtime.left){}for(int i=0;i<64;++i)rails+=std::abs(runtime.left[i])>=1;
   due+=std::chrono::nanoseconds(1333333);std::this_thread::sleep_until(due);
  }
  stop=true;if(ui.joinable())ui.join();require(!failed,"concurrent UI snapshot failure");const char*trace[]={"supplied-preset-eighth-notes","preset-normal-table-position-edits","preset-edits-and-state-snapshots"};report("PRIMARY",trace[scenario],48000,64,32,2,times,rails);std::cout<<phase<<' '<<trace[scenario]<<" snapshots="<<snapshots<<std::endl;
 }
 std::cout<<"PASS "<<phase<<(primaryOnly?"3paced10-second primary traces only":"1296grid +18supplied-preset +3paced10-second primary traces")<<std::endl;return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
