// GPL-2.0-or-later. Isolated capacity/retirement measurements; no audio device.
#define NOMINMAX
template<class E> void capacityRetireHook(const E&,int,int);
#define XSYNTH_RETIRE_HOOK(e,f,m) ::capacityRetireHook(e,f,m)
#ifndef XSYNTH_ENGINE_HEADER
#define XSYNTH_ENGINE_HEADER "Core.h"
#endif
#include XSYNTH_ENGINE_HEADER
#include "CpuAuditAffinity.h"
#include <windows.h>
#include <xmmintrin.h>
#include <chrono>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <memory>
#include <numeric>
#include <iomanip>
static void check(bool x,const char*s){if(!x)throw std::runtime_error(s);}
struct RetiredRecord {int frame=0,incoming=0,group=0,note=0,id=0,members=0;float eg=0,amplitude=0;uint32_t age=0,rendered=0;bool gate=false,key=false;};
static std::array<RetiredRecord,4096> retiredRecords;static int recordCount=0,eventFrame=0,eventPitch=0;
static float auditionWidth=1;static std::string auditionPolicy="accepted";static int auditionFamily=0;
static bool singleMode=false;
static uint64_t hashFloat(uint64_t h,float v){uint32_t n;std::memcpy(&n,&v,4);check(std::isfinite(v),"nonfinite");return(h^n)*1099511628211ull;}
namespace xs {struct DspValidationProbe {
 static int capacity(){return int(std::tuple_size<decltype(Engine::pool)>::value);}
 static size_t voiceBytes(){return sizeof(Engine::Voice);}static size_t groupBytes(){return sizeof(Engine::Group);}
 static size_t retirementBytes(){return sizeof(Engine::retirePool);}static size_t transitionBytes(){return sizeof(Engine::topologyVoices)+sizeof(Engine::topologyGroups);}
 struct Occupancy {int logical=0,active=0,held=0,released=0,pedal=0,retiring=0,partial=0;};
 static Occupancy counts(const Engine&e){Occupancy c;
  for(const auto&v:e.pool)if(v.active){++c.active;if(v.gate){if(v.keyDown)++c.held;else ++c.pedal;}else ++c.released;}
  if(e.groupLive){for(int g=0;g<e.groupLimit;++g)if(e.groups[g].active){++c.logical;int n=0;for(int m=0;m<e.groupSize;++m)n+=e.pool[g*e.groupSize+m].active;c.partial+=n!=e.groupSize;}}
  else c.logical=c.active;
  for(const auto&r:e.retirePool)if(r.count)c.retiring+=r.count;return c;
 }
 struct Victim {int group=-1,note=-1,id=-1;float eg=0,amplitude=0;uint32_t age=0,rendered=0;bool gate=false,key=false;};
 static Victim victim(const Engine&e){if(!e.groupLive)return{};for(int g=0;g<e.groupLimit;++g)if(!e.groups[g].active)return{};int g=e.allocateGroup();const auto&v=e.pool[g*e.groupSize];return{g,v.note,v.noteId,float(v.eg[0].value),e.predictedAmplitude(v),v.age,v.renderedSamples,v.gate,v.keyDown};}
 static unsigned steals(const Engine&e){return e.steals;}static unsigned overflows(const Engine&e){return e.retireOverflows;}
 static void recordRetirement(const Engine&e,int first,int members){check(recordCount<int(retiredRecords.size()),"retirement record bound");const auto&v=e.pool[first];retiredRecords[recordCount++]={eventFrame,eventPitch,v.group,v.note,v.noteId,members,float(v.eg[0].value),e.predictedAmplitude(v),v.age,v.renderedSamples,v.gate,v.keyDown};}
 static void duration(Engine&e,float ms){e.stealMilliseconds=ms;}
 static void policy(Engine&e){
#ifdef XSYNTH_HAS_RETIREMENT_LANES
  e.retirementLanesEnabled=auditionPolicy!="scalar";
#endif
#ifdef XSYNTH_RETIRE_EXPERIMENTS
  e.studyImmediateAttack=auditionPolicy=="soft"||auditionPolicy=="soft-same";e.studySamePitchReplace=auditionPolicy=="soft-same";e.retirementLanesEnabled=auditionPolicy!="scalar";
#endif
 }
 static void filters(const std::filesystem::path&out);
};}
template<class E> void capacityRetireHook(const E&e,int first,int members){xs::DspValidationProbe::recordRetirement(e,first,members);}
static void wave(const std::filesystem::path&p,const std::vector<float>&a,int rate){std::ofstream f(p,std::ios::binary);auto put=[&](uint32_t x,int n){for(int i=0;i<n;++i)f.put(char(x>>(8*i)));};f.write("RIFF",4);put(36+uint32_t(a.size()*4),4);f.write("WAVEfmt ",8);put(16,4);put(3,2);put(2,2);put(rate,4);put(rate*8,4);put(8,2);put(32,2);f.write("data",4);put(uint32_t(a.size()*4),4);f.write(reinterpret_cast<const char*>(a.data()),a.size()*4);}
static double pct(std::vector<double>a,double p){if(a.empty())return 0;std::sort(a.begin(),a.end());return a[std::min(a.size()-1,size_t(p*(a.size()-1)))];}
static void setup(xs::Engine&e,xs::State s,const xs::table::Document&d,int u,double release,int rate,bool analytic=false){s[xs::VoiceMode]=1;s[xs::Voices]=1;s[xs::Unison]=u/3.;s[xs::Width]=auditionWidth;s[12]=release;e.setAssets(&xs::table::factoryBank(),&d);if(analytic||auditionFamily)for(int o=0;o<2;++o)s[xs::oscParam(o,0)]=0;
 if(auditionFamily){s[xs::XMode]=0;s[xs::Detune]=.23;s[24]=auditionFamily==2?.8:.4;s[25]=auditionFamily==2?.8:.4;s[21]=auditionFamily==2?.25:.65;s[9]=auditionFamily==1?.3:0;s[11]=.8;}
 e.state=s;e.reset(rate);e.transport(125,true,0,true,true);e.next();xs::DspValidationProbe::policy(e);}
static void matrix(const xs::State&s,const xs::table::Document&d,const std::filesystem::path&out){
 std::ofstream csv(out/"matrix.csv");csv<<"capacity,unison,requested,active,logical,block,source,repeat,median_us,p95_us,worst_us,thread_cycles,hash\n";
 for(int source=0;source<2;++source)for(int block:{128,64})for(int u=0;u<4;++u)for(int notes:{0,1,2,4,8,12,16}){
  for(int rep=0;rep<3;++rep){auto e=std::make_unique<xs::Engine>();setup(*e,s,d,u,.95,48000,source==1);for(int n=0;n<notes;++n)e->note(36+n*3,true,.7f,n);for(int n=0;n<8192;++n)e->next();auto c=xs::DspValidationProbe::counts(*e);uint64_t hash=1469598103934665603ull;std::vector<double>times;ULONG64 cycles=0;
   for(int start=0;start<32768;start+=block){ULONG64 c0=0,c1=0;QueryThreadCycleTime(GetCurrentThread(),&c0);auto at=std::chrono::steady_clock::now();for(int i=0;i<block;++i){e->next();hash=hashFloat(hash,e->outputLeft());hash=hashFloat(hash,e->outputRight());}double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-at).count();QueryThreadCycleTime(GetCurrentThread(),&c1);cycles+=c1-c0;times.push_back(us);}
   csv<<xs::DspValidationProbe::capacity()<<','<<xs::UnisonCounts[u]<<','<<notes<<','<<c.active<<','<<c.logical<<','<<block<<','<<(source?"ANALYTIC":"SUPPLIED_TABLE")<<','<<rep<<','<<pct(times,.5)<<','<<pct(times,.95)<<','<<pct(times,1)<<','<<double(cycles)/times.size()<<','<<hash<<'\n';csv.flush();
  }
 }std::cout<<"matrix complete\n";
}
static void pressure(const xs::State&s,const xs::table::Document&d,const std::filesystem::path&out,bool saveAudio=false,float duration=2,bool identical=false){
 constexpr int rate=48000;std::ofstream totals(out/"pressure.csv"),timeline(out/"timeline.csv"),victims(out/"victims.csv");
 totals<<"capacity,unison,release,pedal,block,identical,duration_ms,steals,overflows,max_logical,max_active,max_retiring,partial_callbacks,steady_median_us,onset_median_us,onset_worst_us,worst_us,peak,rms,hash\n";
 timeline<<"unison,release,pedal,block,sample,requested,logical,active,held,released,pedal_members,retiring,steals,callback_us\n";
 victims<<"unison,release,pedal,block,sample,incoming_note,victim_group,victim_note,victim_id,eg,amplitude,age_order,note_age_ms,release_age_ms,gate,key_down\n";
 int chord[4][4]={{48,52,55,60},{53,57,60,65},{55,59,62,67},{48,55,60,64}};
 const int interval=singleMode?4608:46080,gateFrames=singleMode?1440:14400,notesPerEvent=singleMode?1:4;
 for(int block:{128,64})for(int u=0;u<4;++u)for(int rel=0;rel<3;++rel)for(int pedal=0;pedal<2;++pedal){
  if(singleMode&&(u<2||rel!=2||pedal))continue;
  if(saveAudio&&(block!=128||(u!=2&&u!=3)||rel!=2||pedal))continue;
  recordCount=0;auto e=std::make_unique<xs::Engine>();setup(*e,s,d,u,rel==0?.15:rel==1?.6:.98,rate);xs::DspValidationProbe::duration(*e,duration);
  std::array<int,128>birth{},released{},pitches{};released.fill(-1);int requested=0,maxLogical=0,maxActive=0,maxRetiring=0,partial=0;std::vector<double>ordinary,onsets;std::vector<float>audio; if(saveAudio)audio.reserve(rate*12*2);
  double energy=0,peak=0,worst=0;uint64_t hash=1469598103934665603ull;
  for(int start=0;start<rate*12;start+=block){bool onset=false;auto at=std::chrono::steady_clock::now();
   for(int i=0;i<block&&start+i<rate*12;++i){int frame=start+i;
    if(pedal&&frame==rate/2)e->set(xs::Sustain,1);if(pedal&&frame==rate*9)e->set(xs::Sustain,0);
    if(frame>=rate&&frame<rate*10&&(frame-rate)%interval==0){int k=(frame-rate)/interval;onset=true;
     for(int j=0;j<notesPerEvent;++j){int id=k*notesPerEvent+j,pitch=identical?chord[0][j]:chord[k%4][j];eventFrame=frame;eventPitch=pitch;
      birth[id]=frame;pitches[id]=pitch;e->note(pitch,true,.7f,id);++requested;
     }
    }
    if(frame>=rate+gateFrames&&frame<rate*10+gateFrames&&(frame-rate-gateFrames)%interval==0){int k=(frame-rate-gateFrames)/interval;for(int j=0;j<notesPerEvent;++j){int id=k*notesPerEvent+j;released[id]=frame;e->note(pitches[id],false,0,id);}}
    e->next();float l=e->outputLeft(),r=e->outputRight();hash=hashFloat(hash,l);hash=hashFloat(hash,r);energy+=double(l)*l+double(r)*r;peak=std::max(peak,double(std::max(std::abs(l),std::abs(r))));if(saveAudio){audio.push_back(l*.0625f);audio.push_back(r*.0625f);}
   }
   double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-at).count();worst=std::max(worst,us);(onset?onsets:ordinary).push_back(us);auto c=xs::DspValidationProbe::counts(*e);maxLogical=std::max(maxLogical,c.logical);maxActive=std::max(maxActive,c.active);maxRetiring=std::max(maxRetiring,c.retiring);partial+=c.partial!=0;
   if(onset||start%6144==0)timeline<<xs::UnisonCounts[u]<<','<<rel<<','<<pedal<<','<<block<<','<<start<<','<<requested<<','<<c.logical<<','<<c.active<<','<<c.held<<','<<c.released<<','<<c.pedal<<','<<c.retiring<<','<<xs::DspValidationProbe::steals(*e)<<','<<us<<'\n';
  }
  for(int k=0;k<recordCount;++k){const auto&v=retiredRecords[k];victims<<xs::UnisonCounts[u]<<','<<rel<<','<<pedal<<','<<block<<','<<v.frame<<','<<v.incoming<<','<<v.group<<','<<v.note<<','<<v.id<<','<<v.eg<<','<<v.amplitude<<','<<v.age<<','<<(v.id>=0?(v.frame-birth[v.id])*1000./rate:0)<<','<<(v.id>=0&&released[v.id]>=0&&released[v.id]<=v.frame?(v.frame-released[v.id])*1000./rate:-1)<<','<<v.gate<<','<<v.key<<'\n';}
  totals<<xs::DspValidationProbe::capacity()<<','<<xs::UnisonCounts[u]<<','<<rel<<','<<pedal<<','<<block<<','<<identical<<','<<duration<<','<<xs::DspValidationProbe::steals(*e)<<','<<xs::DspValidationProbe::overflows(*e)<<','<<maxLogical<<','<<maxActive<<','<<maxRetiring<<','<<partial<<','<<pct(ordinary,.5)<<','<<pct(onsets,.5)<<','<<pct(onsets,1)<<','<<worst<<','<<peak<<','<<std::sqrt(energy/(rate*12*2))<<','<<hash<<'\n';totals.flush();
  if(saveAudio)wave(out/(std::string("U")+std::to_string(xs::UnisonCounts[u])+"_"+(identical?"IDENTICAL":"GLOBAL")+"_"+std::to_string(duration)+"ms_MINUS24dB.wav"),audio,rate);
 }
 std::cout<<"pressure complete\n";
}
static void trace(const xs::State&s,const xs::table::Document&d,const std::filesystem::path&out,float duration){
 std::ofstream csv(out/"sample-retirement.csv");csv<<"chord,frame,logical,main,retiring,partial,left,right\n";
 for(int chord:{1,4}){auto e=std::make_unique<xs::Engine>();setup(*e,s,d,3,.98,48000);xs::DspValidationProbe::duration(*e,duration);int notes=xs::DspValidationProbe::capacity()/8;
  for(int n=0;n<notes;++n)e->note(36+n%24,true,.7f,n);for(int i=0;i<4096;++i)e->next();for(int n=0;n<notes;++n)e->note(36+n%24,false,0,n);for(int i=0;i<512;++i)e->next();
  for(int j=0;j<chord;++j)e->note(72+j,true,.7f,200+j);
  int lifetime=std::max(2,int(48000*duration*.001f)),maximum=0;
  for(int frame=-1;frame<lifetime+32;++frame){if(frame>=0)e->next();auto c=xs::DspValidationProbe::counts(*e);maximum=std::max(maximum,c.retiring);check(!c.partial,"partial traced stack");csv<<chord<<','<<frame<<','<<c.logical<<','<<c.active<<','<<c.retiring<<','<<c.partial<<','<<std::setprecision(9)<<e->outputLeft()<<','<<e->outputRight()<<'\n';if(frame==lifetime-1)check(!c.retiring,"fade endpoint did not reclaim outgoing storage");}
  std::cout<<"Traced duration="<<duration<<"ms chord="<<chord<<" max-outgoing="<<maximum<<" lifetime="<<lifetime<<" frames\n";
 }
}
int main(int argc,char**argv){try{check(argc>=4,"preset output matrix|pressure|listen|identical [duration-ms policy width family]");if(argc>5)auditionPolicy=argv[5];if(argc>6)auditionWidth=std::stof(argv[6]);if(argc>7)auditionFamily=std::atoi(argv[7]);_mm_setcsr(_mm_getcsr()|0x8040);auto affinity=cpuAudit::pin();std::filesystem::path out=argv[2];std::filesystem::create_directories(out);std::ifstream f(argv[1],std::ios::binary);std::vector<uint8_t>bytes{std::istreambuf_iterator<char>(f),{}};xs::State s;xs::table::Document doc;check(xs::decodeDocument(bytes.data(),bytes.size(),s,doc),"preset");
 std::ofstream storage(out/"storage.txt");storage<<"Engine="<<sizeof(xs::Engine)<<" Voice="<<xs::DspValidationProbe::voiceBytes()<<" Group="<<xs::DspValidationProbe::groupBytes()<<" retirement="<<xs::DspValidationProbe::retirementBytes()<<" transition_voice_groups="<<xs::DspValidationProbe::transitionBytes()<<" capacity="<<xs::DspValidationProbe::capacity()<<" affinity="<<affinity<<'\n';
 std::string mode=argv[3];singleMode=mode=="single";if(mode=="trace")trace(s,doc,out,argc>4?std::stof(argv[4]):2);else if(mode=="export"){for(int width:{0,1}){auditionWidth=float(width);auto e=std::make_unique<xs::Engine>();setup(*e,s,doc,3,.98,48000);auto encoded=xs::encodeDocument(e->state,doc);std::ofstream preset(out/(std::string("PRESSURE-U8-WIDTH")+(width?"100":"0")+".XseDev"),std::ios::binary);preset.write(reinterpret_cast<const char*>(encoded.data()),encoded.size());}std::cout<<"Exported measured U8 pressure presets.\n";}else if(mode=="matrix")matrix(s,doc,out);else pressure(s,doc,out,mode=="listen"||mode=="identical",argc>4?std::stof(argv[4]):2,mode=="identical");return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
