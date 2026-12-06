// GPL-2.0-or-later. CPU-cut audit: paired actual-VST3 timings at 48 kHz / 256,
// percent of one core, for the user's repro patch, the repro song and a
// constructed 64-member worst case. Also reports sample exactness between DLLs.
#define main unused_host_audit_main
#include "support/ProductionHostPerformance.cpp"
#undef main
#include "support/CpuAuditAffinity.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "CpuCutWorst.h"
#include <iomanip>
#include <string>
namespace {
struct Timed{int at,pitch,id;bool down;float velocity;};
struct Scene{std::string name;xs::State state;xs::table::Document doc;std::vector<Timed>events;int length;double bpm;};
double timed(Runtime&r){auto start=std::chrono::steady_clock::now();auto result=r.processor->process(r.data);double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();require(result==kResultOk,"process failure");return us;}
std::vector<uint8_t> load(const char*path){std::ifstream f(path,std::ios::binary);require(bool(f),"patch open");return {std::istreambuf_iterator<char>(f),{}};}
}
int main(int argc,char**argv){try{
 require(argc>=6,"repro patch, song patch, baseline DLL, candidate DLL, CSV [repeats] [survey]");
 int repeats=argc>6?std::atoi(argv[6]):3;bool survey=argc>7;
 auto affinity=cpuAudit::pin();Module reference(argv[3]),candidate(argv[4]);
 std::vector<Scene>scenes;
 {xs::State patch;xs::table::Document doc;auto bytes=load(argv[1]);require(xs::decodeDocument(bytes.data(),bytes.size(),patch,doc),"repro patch decode");
  auto base=xs::defaults();std::cout<<"repro patch non-default parameters:";for(int i=0;i<xs::Count;++i)if(patch[i]!=base[i])std::cout<<' '<<i<<'='<<patch[i];std::cout<<"\nrepro patch matrix targets:";for(auto t:doc.matrixTargets)std::cout<<' '<<int(t);std::cout<<'\n';
  Scene one{"repro_patch_one_note",patch,doc,{},144000,125};one.events.push_back({0,50,0,true,.8f});one.events.push_back({96000,50,0,false,0});scenes.push_back(one);
  Scene chord{"repro_patch_8_note_chord",patch,doc,{},144000,125};int pitches[]={38,45,50,53,57,60,64,69};for(int i=0;i<8;++i){chord.events.push_back({i*64,pitches[i],i,true,.8f});chord.events.push_back({96000,pitches[i],i,false,0});}scenes.push_back(chord);}
 {xs::State patch;xs::table::Document doc;auto bytes=load(argv[2]);require(xs::decodeDocument(bytes.data(),bytes.size(),patch,doc),"song patch decode");
  auto base=xs::defaults();std::cout<<"song patch non-default parameters:";for(int i=0;i<xs::Count;++i)if(patch[i]!=base[i])std::cout<<' '<<i<<'='<<patch[i];std::cout<<"\nsong patch matrix targets:";for(auto t:doc.matrixTargets)std::cout<<' '<<int(t);std::cout<<'\n';
  // cpu spike.xrns: 125 BPM, 8 lines per beat, one note every 8 lines, each
  // new note ends the previous one (same pattern column), two passes.
  Scene song{"repro_song_two_passes",patch,doc,{},23040*17,125};int notes[]={50,52,53,57,53,57,52,50};
  for(int i=0;i<16;++i){if(i)song.events.push_back({i*23040,notes[(i-1)%8],i-1,false,0});song.events.push_back({i*23040,notes[i%8],i,true,1});}scenes.push_back(song);}
 for(int mode=survey?0:10;mode<=10;++mode){Scene worst{"worst_64_members_dist"+std::to_string(mode),{},{},{},192000,125};worst.state=worstState(worst.doc,mode);
  int id=0;for(int pass=0;pass<4;++pass)for(int i=0;i<8;++i){int pitch=36+i*7,at=pass*48000+i*96;worst.events.push_back({at,pitch,id,true,.9f});worst.events.push_back({at+36000,pitch,id++,false,0});}scenes.push_back(worst);}
 std::ofstream csv(argv[5]);csv<<"scene,blocks,old_mean_pct,new_mean_pct,old_median_pct,new_median_pct,old_p95_pct,new_p95_pct,old_worst_pct,new_worst_pct,old_raw_worst_pct,new_raw_worst_pct,mean_change_pct,exact_values,different_values,max_abs_difference,peak\n"<<std::setprecision(8);
 const double budget=256e6/48000;
 for(auto&scene:scenes){std::sort(scene.events.begin(),scene.events.end(),[](auto&a,auto&b){return a.at<b.at||(a.at==b.at&&!a.down&&b.down);});
  int blocks=(scene.length+255)/256;std::vector<double>oldBest(blocks,1e30),newBest(blocks,1e30);double oldRaw=0,newRaw=0;uint64_t same=0,different=0;double maxDifference=0,peak=0;double lowA[8]{},lowB[8]{},bandA[9]{},bandB[9]{},coefficient[8];for(int k=0;k<8;++k)coefficient[k]=1-std::exp(-6.283185307179586*100*(1<<k)/48000);
  for(int repeat=0;repeat<repeats;++repeat){Runtime a(reference),b(candidate);a.configure(scene.state,48000,256,0,scene.doc);b.configure(scene.state,48000,256,0,scene.doc);
   ProcessContext context{};context.sampleRate=48000;context.tempo=scene.bpm;context.state=ProcessContext::kTempoValid|ProcessContext::kPlaying|ProcessContext::kProjectTimeMusicValid;a.data.processContext=b.data.processContext=&context;size_t next=0;
   for(int block=0;block<blocks;++block){int at=block*256;a.data.numSamples=b.data.numSamples=std::min(256,scene.length-at);a.data.inputParameterChanges=b.data.inputParameterChanges=nullptr;EventList notes;
    while(next<scene.events.size()&&scene.events[next].at<at+a.data.numSamples){auto&t=scene.events[next++];Event event{};event.sampleOffset=t.at-at;if(t.down){event.type=Event::kNoteOnEvent;event.noteOn.pitch=int16(t.pitch);event.noteOn.noteId=t.id;event.noteOn.velocity=t.velocity;}else{event.type=Event::kNoteOffEvent;event.noteOff.pitch=int16(t.pitch);event.noteOff.noteId=t.id;}notes.addEvent(event);}
    a.data.inputEvents=b.data.inputEvents=&notes;context.projectTimeSamples=at;context.projectTimeMusic=at*scene.bpm/(60.*48000);
    double ta,tb;if((block+repeat)&1){tb=timed(b);ta=timed(a);}else{ta=timed(a);tb=timed(b);}a.data.inputEvents=b.data.inputEvents=nullptr;
    oldBest[block]=std::min(oldBest[block],ta);newBest[block]=std::min(newBest[block],tb);oldRaw=std::max(oldRaw,ta);newRaw=std::max(newRaw,tb);
    if(!repeat)for(int n=0;n<a.data.numSamples;++n){double xa=a.left[n],xb=b.left[n];for(int k=7;k>=0;--k){lowA[k]+=coefficient[k]*(xa-lowA[k]);lowB[k]+=coefficient[k]*(xb-lowB[k]);double ha=xa-lowA[k],hb=xb-lowB[k];bandA[k+1]+=ha*ha;bandB[k+1]+=hb*hb;xa=lowA[k];xb=lowB[k];}bandA[0]+=xa*xa;bandB[0]+=xb*xb;}
    if(!repeat)for(int n=0;n<a.data.numSamples;++n)for(int c=0;c<2;++c){float x=c?a.right[n]:a.left[n],y=c?b.right[n]:b.left[n];require(std::isfinite(x)&&std::isfinite(y),"non-finite output");peak=std::max(peak,double(std::abs(y)));if(!std::memcmp(&x,&y,4))++same;else{++different;maxDifference=std::max(maxDifference,double(std::abs(x-y)));}}
   }
  }
  auto before=stats(oldBest),after=stats(newBest);auto pct=[&](double us){return us/budget*100;};
  csv<<scene.name<<','<<blocks<<','<<pct(before.mean)<<','<<pct(after.mean)<<','<<pct(before.median)<<','<<pct(after.median)<<','<<pct(before.p95)<<','<<pct(after.p95)<<','<<pct(before.worst)<<','<<pct(after.worst)<<','<<pct(oldRaw)<<','<<pct(newRaw)<<','<<(after.mean/before.mean-1)*100<<','<<same<<','<<different<<','<<maxDifference<<','<<peak<<'\n';csv.flush();
  std::cout<<std::fixed<<std::setprecision(2)<<scene.name<<": old mean "<<pct(before.mean)<<"% p95 "<<pct(before.p95)<<"% worst "<<pct(before.worst)<<"% | new mean "<<pct(after.mean)<<"% p95 "<<pct(after.p95)<<"% worst "<<pct(after.worst)<<"% | change "<<(after.mean/before.mean-1)*100<<"% | different "<<different<<" max "<<std::scientific<<maxDifference<<std::fixed<<" peak "<<peak<<" | octave-band level change dB (below 100 Hz, then 100,200,...,12800 Hz and up):";for(int k=0;k<9;++k)std::cout<<' '<<(bandA[k]>1e-12&&bandB[k]>1e-12?10*std::log10(bandB[k]/bandA[k]):0.);std::cout<<std::endl;
 }
 std::cout<<"DONE "<<scenes.size()<<" scenes, 48kHz/256, repeats="<<repeats<<" (per-block minimum across repeats), affinity="<<affinity<<'\n';return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
