// GPL-2.0-or-later. Paired actual-VST3 ABI timings; active features may change audio.
#define main unused_host_audit_main
#include "support/ProductionHostPerformance.cpp"
#undef main
#include "support/CpuAuditAffinity.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include <iomanip>
int main(int argc,char**argv){try{require(argc==5,"patch,baseline DLL,candidate DLL,CSV");std::ifstream f(argv[1],std::ios::binary);std::vector<uint8_t>bytes{std::istreambuf_iterator<char>(f),{}};xs::State patch;xs::table::Document doc;require(xs::decodeDocument(bytes.data(),bytes.size(),patch,doc),"CPU patch decode");auto affinity=cpuAudit::pin();Module reference(argv[2]),candidate(argv[3]);std::ofstream csv(argv[4]);csv<<"mode,unison,scenario,old_mean_us,new_mean_us,mean_change_pct,old_p95_us,new_p95_us,old_max_us,new_max_us,old_budget_pct,new_budget_pct,exact_stereo_values\n";csv<<std::setprecision(10);uint64_t exact=0;int rows=0;
 const char*names[]={"LEGACY_DEFAULT","DELAY_FADE","MOVING_SKEW","RETRIG","FINITE_2X","SYNC_DELAY_FADE"};
 for(int mode=0;mode<6;++mode)for(int unison:{1,8})for(int scene=0;scene<4;++scene){auto base=patch;for(int l=0;l<4;++l){for(int field=0;field<5;++field)base[xs::lfoFeature(l,field)]=field==2?.5:0.;base[xs::lfoParam(l,0)]=.65;base[xs::lfoParam(l,1)]=.03;if(mode==3||mode==4)base[xs::lfoParam(l,5)]=.5;if(mode==5)base[xs::lfoParam(l,4)]=1;}base[xs::Unison]=unison==1?0:1;base[xs::Voices]=1;base[xs::Width]=0;
  auto active=base;for(int l=0;l<4;++l){if(mode==1){active[xs::lfoFeature(l,0)]=std::log1p(40.)/std::log(5001.);active[xs::lfoFeature(l,1)]=std::log1p(150.)/std::log(10001.);}if(mode==2)active[xs::lfoFeature(l,2)]=.8;if(mode==3||mode==4)active[xs::lfoFeature(l,3)]=.25;if(mode==4)active[xs::lfoFeature(l,4)]=.5;if(mode==5){active[xs::lfoFeature(l,0)]=.2;active[xs::lfoFeature(l,1)]=.3;}}
  Runtime a(reference),b(candidate);a.configure(base,48000,256,0,doc);b.configure(active,48000,256,0,doc);ProcessContext context{};context.sampleRate=48000;context.tempo=120;context.state=ProcessContext::kTempoValid|ProcessContext::kPlaying;a.data.processContext=b.data.processContext=&context;
  struct Timed{int at,pitch,id;bool down;};std::vector<Timed>events;int id=0;
  if(scene==0){events.push_back({0,60,0,true});events.push_back({72000,60,0,false});}
  else if(scene==1){for(int i=0;i<8;++i){events.push_back({i*10000,48+(i*5)%25,i,true});events.push_back({i*10000+8000,48+(i*5)%25,i,false});}}
  else if(scene==2){for(int at=0;at<96000;at+=12000){events.push_back({at,60,id,true});events.push_back({at+6000,60,id++,false});}}
  else for(int at=0;at<96000;at+=24000)for(int pitch:{48,55,60,64}){events.push_back({at,pitch,id,true});events.push_back({at+18000,pitch,id++,false});}
  std::sort(events.begin(),events.end(),[](auto&a,auto&b){return a.at<b.at;});size_t next=0;std::vector<double>oldTimes,newTimes;uint64_t same=0;
  for(int at=0;at<96000;at+=256){a.data.numSamples=b.data.numSamples=std::min(256,96000-at);EventList notes;while(next<events.size()&&events[next].at<at+a.data.numSamples){auto&t=events[next++];Event event{};event.sampleOffset=t.at-at;if(t.down){event.type=Event::kNoteOnEvent;event.noteOn.pitch=t.pitch;event.noteOn.noteId=t.id;event.noteOn.velocity=.7f;}else{event.type=Event::kNoteOffEvent;event.noteOff.pitch=t.pitch;event.noteOff.noteId=t.id;}notes.addEvent(event);}a.data.inputEvents=b.data.inputEvents=&notes;context.projectTimeSamples=at;context.projectTimeMusic=at/24000.;ParameterChanges change;
   if(mode==2)for(int l=0;l<4;++l){int32 index=0;auto*q=change.addParameterData(xs::hostId(xs::lfoFeature(l,2)),index);int32 point=0;q->addPoint(0,.5+.48*std::sin(at/12000.),point);q->addPoint(a.data.numSamples-1,.5+.48*std::sin((at+a.data.numSamples-1)/12000.),point);}
   double ta,tb;if((at/256)&1){tb=b.process(mode==2?&change:nullptr);ta=a.process();}else{ta=a.process();tb=b.process(mode==2?&change:nullptr);}oldTimes.push_back(ta);newTimes.push_back(tb);a.data.inputEvents=b.data.inputEvents=nullptr;
   for(int n=0;n<a.data.numSamples;++n){bool equal=!std::memcmp(&a.left[n],&b.left[n],4)&&!std::memcmp(&a.right[n],&b.right[n],4);if(mode==0)require(equal,"Legacy/default DLL audio changed");same+=equal?2:0;}
  }
  auto before=stats(oldTimes),after=stats(newTimes);double change=(after.mean/before.mean-1)*100,budget=256e6/48000;csv<<names[mode]<<','<<unison<<','<<scene<<','<<before.mean<<','<<after.mean<<','<<change<<','<<before.p95<<','<<after.p95<<','<<before.worst<<','<<after.worst<<','<<before.mean/budget*100<<','<<after.mean/budget*100<<','<<same<<'\n';csv.flush();if(!mode)exact+=same;++rows;std::cout<<names[mode]<<" U"<<unison<<" scene"<<scene<<" mean change="<<change<<"%\n";
 }
 std::cout<<"PASS "<<rows<<" paired actual-DLL rows,48kHz/256,U1/U8,held/varied/repeated/chords,6 feature conditions; "<<exact<<" legacy/default exact stereo values; affinity="<<affinity<<'\n';return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
