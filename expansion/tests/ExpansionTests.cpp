// GPL-2.0-or-later. Behavioral expansion/compatibility and realtime allocation tests.
#define XSYNTH_CLASSIFY_DIAGNOSTICS
#define XSYNTH_TEST_EAGER_STATIC_CHOICES
#include "Core.h"
#include "HistoricalState.h"
#include "StateExchange.h"
#include <atomic>
#include <cstdlib>
#include <new>
#include <thread>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <memory>
#include <iomanip>
#include <ctime>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace xs {struct DspValidationProbe {
 static void referenceClassify(Engine&e){e.forceFullClassification=true;}
 static void referenceStaticChoices(Engine&e){e.eagerStaticChoices=true;}
 static bool sameChoices(const Engine&a,const Engine&b){
   for(size_t i=0;i<a.pool.size();++i){
     const auto&x=a.pool[i];const auto&y=b.pool[i];
     if(x.active!=y.active||x.selection!=y.selection||x.choicesGeneration!=y.choicesGeneration)return false;
   }
   return true;
 }
 static bool denseChoiceTick(const Engine&e,uint64_t mask){
   const auto&v=e.pool[0];
   return !e.changed&&e.routeCount==12&&e.routeDestinations==mask&&e.sampleControl&&!e.controlRateMatrix&&
     !e.sparseRenderControl&&v.active&&!v.firstSample&&v.control==0&&
     v.controlDestinations==mask&&v.choicesGeneration==e.choicesGeneration;
 }
 static int firstWave(const Engine&e){return e.pool[0].selection[0];}
 static int firstWaveTail(const Engine&e){return e.pool[0].stepRemaining[18];}
 static bool staticChoiceTick(const Engine&e){
   if(e.changed||e.routeDestinations!=0)return false;
   for(const auto&v:e.pool)if(v.active&&!v.retiring&&v.control==0&&!v.controlDestinations&&
       !v.firstSample&&v.choicesGeneration==e.choicesGeneration&&
       (v.group<0||v.member==0||!e.groups[v.group].noteShared))return true;
   return false;
 }
};}
std::atomic<size_t> allocations{0};
void *operator new(size_t n) { ++allocations; if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc(); }
void operator delete(void *p) noexcept {std::free(p);}
void *operator new[](size_t n) { return ::operator new(n); }
void operator delete[](void *p) noexcept {::operator delete(p);}
void operator delete(void *p,size_t) noexcept {std::free(p);}
void operator delete[](void *p,size_t) noexcept {std::free(p);}
void check(bool value,const char *message) { if(!value)throw std::runtime_error(message); }
void option(xs::Engine &e,int id,int value) {if(xs::legacyDestination(id)){if(value==xs::EstablishedDestinationCount)e.set(xs::DetuneRouteFirst+(id-xs::MatrixFirst)/3,1.);else e.set(xs::ExpandedDestinationFirst+(id-xs::MatrixFirst)/3,(value+1)/double(xs::EstablishedDestinationCount));}else e.set(id,double(value)/xs::stepsFor(id));}
double render(xs::Engine &e,int n) {double energy=0;for(int i=0;i<n;++i){float v=e.next();check(std::isfinite(v),"Nonfinite expansion output");energy+=v*v;}return energy;}
double alias(bool clean) {
 xs::Engine e;e.reset(48000);option(e,xs::FilterType,1);e.set(21,.01);e.set(24,.4);e.set(7,0);e.set(0,xs::normalized(0,7500/(440*std::exp2(27./12))));e.set(xs::Engine1,clean?1:0);
 e.note(96,true);render(e,2048);double re=0,im=0;
 for(int i=0;i<8192;++i){double v=e.next(),phase=2*xs::Pi*18000*i/48000;re+=v*std::cos(phase);im+=v*std::sin(phase);}
 return std::sqrt(re*re+im*im)/8192;
}
static void equalClassificationAudio(xs::Engine&a,xs::Engine&b,int count){
 for(int i=0;i<count;++i){
  check(a.usingLegacy()==b.usingLegacy(),"Expansion classification changed path");
  a.next();b.next();float al=a.outputLeft(),ar=a.outputRight(),bl=b.outputLeft(),br=b.outputRight();
  check(std::memcmp(&al,&bl,4)==0&&std::memcmp(&ar,&br,4)==0,"Expansion classification changed audio");
 }
}
static void classificationExact(){
 using namespace xs;
 auto a=std::make_unique<Engine>(),b=std::make_unique<Engine>();
 DspValidationProbe::referenceClassify(*a);
 for(auto*e:{a.get(),b.get()}){e->state=defaults();e->reset(48000);}
 check(a->usingLegacy()&&b->usingLegacy(),"Default reset did not select legacy");
 // Every appended field: classification stays equal before first render;
 // reverting prior to that sample can still select the legacy engine.
 for(int id=36;id<Count;++id){
  if(id==AllNotesOff||id==AllSoundsOff)continue;
  for(auto*e:{a.get(),b.get()}){e->state=defaults();e->reset(48000);e->set(id,extraDefault(id)==0?1:0);}
  check(a->usingLegacy()==b->usingLegacy(),"First nondefault classification changed");
  for(auto*e:{a.get(),b.get()})e->set(id,extraDefault(id));
  check(a->usingLegacy()==b->usingLegacy(),"Parameter revert before render changed classification");
 }
 for(int sr:{44100,48000,96000}){
  for(auto*e:{a.get(),b.get()}){e->state=defaults();e->reset(sr);e->note(60,true,.7f,1);}
  check(a->usingLegacy()&&b->usingLegacy(),"Reset did not return to legacy");
  equalClassificationAudio(*a,*b,128);
  for(auto*e:{a.get(),b.get()})e->set(XMode,1);
  for(auto*e:{a.get(),b.get()})e->set(XMode,extraDefault(XMode));
  check(a->usingLegacy()&&b->usingLegacy(),"Unrendered expansion edit did not revert");
  for(auto*e:{a.get(),b.get()})e->set(XMode,1);
  check(!a->usingLegacy()&&!b->usingLegacy(),"Expansion did not activate");
  equalClassificationAudio(*a,*b,128);
  for(auto*e:{a.get(),b.get()})e->set(XMode,extraDefault(XMode));
  check(!a->usingLegacy()&&!b->usingLegacy(),"Live expanded engine wrongly returned to legacy");
  for(int i=0;i<4096;++i){
   auto edits=[&](Engine&e){
    if(i==17){e.set(MatrixFirst,1);e.set(MatrixFirst+1,.2);}
    e.set(MatrixFirst+2,double(i%257)/256.);
    if(i%31==0)e.set(Keytrack,double(i%51)/50.);
    if(i%67==0)e.set(DriveExtension,double(i%29)/28.);
    if(i==641)e.set(ArpSourceFirst,.5);
    if(i==1301)e.set(ArpSourceFirst,0);
    if(i==1801)e.set(VcfRoute,.5);
    if(i==2401)e.set(VcfRoute,0);
    if(i==2901)e.set(lfoFeature(2,2),.75);
    if(i==3201)e.set(lfoFeature(2,2),.5);
    if(i==3701)e.note(60,false,0,1);
   };edits(*a);edits(*b);equalClassificationAudio(*a,*b,1);
  }
  for(auto*e:{a.get(),b.get()}){e->state=defaults();e->reset(sr);}
  check(a->usingLegacy()&&b->usingLegacy(),"Live expansion latch survived reset");
 }
 std::cout<<"PASS full/eager vs latched classification: all appended IDs, pre-render revert, held legacy-to-expanded, live default return, reset to legacy, 13056 exact stereo frames and dense automation at 3 rates\n";
}
static void classificationBenchmark(){
 using namespace xs;
 auto run=[](bool baseline){
  auto e=std::make_unique<Engine>();e->state=defaults();e->reset(48000);
  if(baseline)DspValidationProbe::referenceClassify(*e);
  e->set(XMode,1);e->set(MatrixFirst,1);e->set(MatrixFirst+1,.2);e->note(60,true,.7f,1);
  for(int i=0;i<4096;++i)e->next();
  uint64_t hash=1469598103934665603ull;auto begin=std::chrono::steady_clock::now();
  for(int i=0;i<48000;++i){e->set(MatrixFirst+2,double(i%257)/256.);e->next();for(float x:{e->outputLeft(),e->outputRight()}){uint32_t bits;std::memcpy(&bits,&x,4);hash=(hash^bits)*1099511628211ull;}}
  double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();return std::pair<double,uint64_t>{ms,hash};
 };
 std::cout<<"pair,old_ms,new_ms,cpu_reduction_pct,exact_stereo_hash\n";
 for(int k=0;k<7;++k){decltype(run(true)) old{},fast{};if(k&1){fast=run(false);old=run(true);}else{old=run(true);fast=run(false);}
  check(old.second==fast.second,"Classification benchmark changed stereo hash");std::cout<<k<<','<<std::fixed<<std::setprecision(4)<<old.first<<','<<fast.first<<','<<100*(old.first-fast.first)/old.first<<','<<old.second<<'\n';}
}
static std::unique_ptr<xs::Engine> staticChoiceFixture(bool reference,bool unison,bool direct,int rate){
 using namespace xs;
 auto e=std::make_unique<Engine>();
 if(reference)DspValidationProbe::referenceStaticChoices(*e);
 e->set(VoiceMode,1);e->set(Voices,1);e->set(Unison,unison?1.:0.);
 e->set(Detune,.39);e->set(Width,.75);e->set(21,.22);e->set(12,.65);
 if(direct){e->set(5,.07);e->set(lfoParam(1,2),.1);}
 e->reset(rate);e->transport(123,true,0,true,true);
 for(int i=0;i<(unison?4:16);++i)e->note(45+i,true,.35f+.035f*i,100+i);
 return e;
}

static void staticChoiceExact(){
 using namespace xs;
 unsigned eligible=0;
 for(int rate:{44100,96000})for(bool unison:{false,true}){
   auto a=staticChoiceFixture(false,unison,false,rate),b=staticChoiceFixture(true,unison,false,rate);
   bool sounding=false;
   for(int frame=0;frame<3072;++frame){
     for(auto*e:{a.get(),b.get()}){
       if(frame==259){e->set(24,.8);e->set(XDirection,1);e->set(Curve2,1);}
       if(frame==398){e->set(5,.09);e->set(lfoParam(1,2),.1);}
       if(frame==591){e->set(MatrixFirst,1);option(*e,legacyDestinationId(0),23);e->set(MatrixFirst+2,.9);}
       if(frame==709)e->set(MatrixFirst+2,.5);
       if(frame==711)option(*e,FilterType,2);
       if(frame==920){e->note(47,false,0,102);e->note(70,true,.53f,903);}
       if(frame==1079)e->set(Unison,unison?0.:1.);
       if(frame==1371){e->set(25,1);e->set(28,1);e->set(Loop2,.5);e->set(Curve1,0);}
       if(frame==1637){e->set(MatrixFirst+2,.2);option(*e,legacyDestinationId(0),18);}
       if(frame==1901)e->set(MatrixFirst,0);
       if(frame==2167){e->set(5,0);e->set(lfoParam(1,2),0);e->set(Unison,unison?1.:0.);}
       if(frame==2399)e->allOff();
     }
     eligible+=DspValidationProbe::staticChoiceTick(*a);
     const float x[]{a->next(),a->outputLeft(),a->outputRight()};
     const float y[]{b->next(),b->outputLeft(),b->outputRight()};
     check(std::isfinite(x[1])&&std::isfinite(x[2])&&!std::memcmp(x,y,sizeof x),"Static choice tick changed audio bits");
     check(DspValidationProbe::sameChoices(*a,*b),"Static choice tick changed stored selectors");
     sounding|=std::abs(x[1])>1e-6f;
   }
   check(sounding,"Static choice fixture did not sound");
 }
 check(eligible>100,"Static choice fixture missed the cached tick path");
 std::cout<<"PASS 12288 exact stereo frames and stored selectors; eligible frames "<<eligible<<'\n';
}

static void denseChoiceExact(){
 using namespace xs;
 constexpr int sources[]={1,2,4,5,6,8,9,10,1,2,4,5};
 constexpr int destinations[]={0,1,3,4,6,7,8,9,11,12,13,14};
 uint64_t mask=0;for(int destination:destinations)mask|=uint64_t(1)<<destination;
 auto fixture=[&](bool eager){
   auto e=std::make_unique<Engine>();
   if(eager)DspValidationProbe::referenceStaticChoices(*e);
   e->reset(48000);
   e->set(23,.25);e->set(24,.4);e->set(25,.6);e->set(7,.4);e->set(21,.34);e->set(22,.18);
   e->set(VoiceMode,1);e->set(Voices,1);e->set(Unison,0);
   e->set(31,.4);e->set(30,.56);e->set(Pressure,.3);
   for(int slot=0;slot<12;++slot){
     e->set(matrixId(slot),sources[slot]/10.);
     if(slot<6)e->set(ExpandedDestinationFirst+slot,(1+destinations[slot])/41.);
     else e->set(matrixId(slot,1),destinations[slot]/41.);
     e->set(matrixId(slot,2),.5+.5*(slot&1?-.22:.31));
   }
   e->transport(123.,true,0.,true,true);
   for(int n=0;n<16;++n)e->note(48+n,true,float(.55+.04*(n%8)),n);
   return e;
 };
 auto cached=fixture(false),eager=fixture(true);
 unsigned matrixTicks=0,directTicks=0;
 int baseWave=-1;bool changedWave=false,removedTail=false,restoredWave=false,sounding=false;
 for(int frame=0;frame<1024;++frame){
   for(auto*e:{cached.get(),eager.get()}){
     if(frame==257){e->set(5,.07);e->set(lfoParam(1,2),.1);}
     if(frame==509){e->set(matrixId(11),1);e->set(matrixId(11,1),18/41.);e->set(matrixId(11,2),1);}
     if(frame==651){e->set(matrixId(11),sources[11]/10.);e->set(matrixId(11,1),14/41.);e->set(matrixId(11,2),.5-.5*.22);}
   }
   if(frame<509&&DspValidationProbe::denseChoiceTick(*cached,mask)){
     if(frame<257)++matrixTicks;else ++directTicks;
   }
   const float x[]={cached->next(),cached->outputLeft(),cached->outputRight()};
   const float y[]={eager->next(),eager->outputLeft(),eager->outputRight()};
   check(std::isfinite(x[1])&&std::isfinite(x[2])&&!std::memcmp(x,y,sizeof x),"Dense choice tick changed audio bits");
   check(DspValidationProbe::sameChoices(*cached,*eager),"Dense choice tick changed stored selectors");
   sounding|=std::abs(x[1])>1e-6f;
   const int wave=DspValidationProbe::firstWave(*cached);
   if(frame==508)baseWave=wave;
   if(frame>=517&&frame<651)changedWave|=wave!=baseWave;
   if(frame>=651&&frame<659)removedTail|=DspValidationProbe::firstWaveTail(*cached)>0;
   if(frame==659)restoredWave=wave==baseWave;
 }
 check(matrixTicks>16&&directTicks>16,"Dense test missed eight-sample ticks with 12 continuous destinations");
 check(sounding&&baseWave>=0&&changedWave&&removedTail&&restoredWave,"Dense test missed waveform modulation or its removal tail");
 std::cout<<"PASS 1024 dense matrix frames match eager selector evaluation, direct LFO and removed waveform route\n";
}

static double choiceProcessSeconds(){
#ifdef _WIN32
 FILETIME created,exited,kernel,user;
 check(GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user)!=0,"Cannot read process CPU time");
 auto ticks=[](const FILETIME&t){return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
 return double(ticks(kernel)+ticks(user))*1e-7;
#else
 const auto ticks=std::clock();
 check(ticks!=std::clock_t(-1),"Cannot read process CPU time");
 return double(ticks)/CLOCKS_PER_SEC;
#endif
}

static void staticChoiceBenchmark(){
 using namespace xs;
 std::cout<<"case,pair,eager_process_ms,cached_process_ms,eager_wall_ms,cached_wall_ms,stereo_hash\n";
 struct Case{const char*name;bool unison,direct;};
 for(const auto&c:std::array<Case,3>{{{"static-16",false,false},{"direct-16",false,true},{"static-U8",true,false}}}){
   for(int pair=0;pair<7;++pair){
     double cpu[2]{},wall[2]{};uint64_t hash[2]{};
     for(int order=0;order<2;++order){
       const int cached=order^(pair&1);
       auto e=staticChoiceFixture(!cached,c.unison,c.direct,48000);
       for(int n=0;n<2048;++n)e->next();
       uint64_t value=1469598103934665603ull;
       const auto start=std::chrono::steady_clock::now();const double cpuStart=choiceProcessSeconds();
       for(int n=0;n<32768;++n){
         e->next();
         for(float sample:{e->outputLeft(),e->outputRight()}){
           uint32_t bits;std::memcpy(&bits,&sample,4);value=(value^bits)*1099511628211ull;
         }
       }
       cpu[cached]=1000*(choiceProcessSeconds()-cpuStart);
       wall[cached]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
       hash[cached]=value;
     }
     check(hash[0]==hash[1],"Static choice benchmark changed the stereo hash");
     std::cout<<c.name<<','<<pair<<','<<cpu[0]<<','<<cpu[1]<<','<<wall[0]<<','<<wall[1]<<','<<hash[0]<<'\n';
   }
 }
}
int main(int argc,char**argv) {
 try {
  if(argc>1&&std::strcmp(argv[1],"--classify-bench")==0){classificationBenchmark();return 0;}
  staticChoiceExact();
  denseChoiceExact();
  if(argc>1&&std::strcmp(argv[1],"--static-choice-check")==0)return 0;
  if(argc>1&&std::strcmp(argv[1],"--static-choice-bench")==0){staticChoiceBenchmark();return 0;}
  classificationExact();
  static_assert(sizeof(xs::Engine)<768*1024,"128 primary,128 topology-transition and16 steal members must remain below768KiB");
  auto original=xs::defaults();auto legacy=original;legacy[0]=legacy[2]=0;auto bytes=historicalState(legacy);bytes.resize(8+xs::LegacyCount*8);bytes[4]=1;bytes[2]='V';bytes[3]='3';xs::State old{};
  check(xs::decode(bytes.data(),bytes.size(),old)&&old==original,"Version-1 state migration failed");
  auto mixed=original;
  for(int i=34;i<xs::PreWavetableCount;++i)mixed[i]=xs::stepped(i,.723);
  bytes=xs::encode(mixed);xs::State restored{};
  check(xs::decode(bytes.data(),bytes.size(),restored)&&restored==mixed,"Expansion state recall failed");
  bytes[4]=99;check(!xs::decode(bytes.data(),bytes.size(),restored),"Unknown state version accepted");
  for(int voices=0;voices<6;++voices) {
    xs::Engine e;e.reset(48000);option(e,xs::VoiceMode,2);option(e,xs::Voices,voices);
    for(int n=36;n<76;++n)e.note(n,true,.7f,n);
    check(e.activeVoices()==std::min(40,xs::VoiceCounts[voices]),"Fixed voice-pool cap failed");
    auto before=allocations.load();check(render(e,2048)>0,"Polyphonic silence");
    for(int n=36;n<76;++n)e.note(n,false,0,n);
    render(e,20000);check(e.activeVoices()==0,"Voice release did not free fixed slots");
    check(before==allocations.load(),"Realtime DSP allocated memory");
  }
  for(int mode=0;mode<3;++mode)for(int direction=0;direction<2;++direction)
   for(int mixer=0;mixer<6;++mixer)for(int filter=0;filter<4;++filter) {
    xs::Engine e;e.reset(48000);option(e,xs::Engine1,1);option(e,xs::Engine2,1);
    option(e,xs::XMode,mode);option(e,xs::XDirection,direction);option(e,xs::MixerMode,mixer);option(e,xs::FilterType,filter);
    e.set(xs::XDepth,.8);e.set(27,1);e.set(28,1);e.set(24,.4);e.set(25,.8);
    e.note(72,true,.8);render(e,2048);
   }
  auto clockInstance=std::make_unique<xs::Engine>();auto&clock=*clockInstance;clock.reset(48000);clock.set(xs::LfoClock,1);option(clock,xs::LfoPhase,2);
  clock.transport(120,true,1.25,true,false);clock.note(60,true);clock.next();check(std::abs(clock.modulationPhase()-.25)<1.e-5,"HOST phase not locked to song beat");
  clock.transport(0,false,0,false,false);auto phase=clock.modulationPhase();render(clock,100);check(clock.modulationPhase()==phase,"Sync invented an internal tempo");
  option(clock,xs::LfoPhase,1);clock.transport(120,true,0,true);render(clock,800);clock.note(72,true);clock.next();check(clock.modulationPhase()<.001,"KEY did not reset LFO phase");
  for(int curve=0;curve<3;++curve)for(int loop=0;loop<3;++loop) {
    xs::Engine e;e.reset(44100);option(e,xs::Curve1,curve);option(e,xs::Curve2,curve);option(e,xs::Loop2,loop);e.set(xs::Velocity1,1);e.set(xs::Velocity2,1);e.note(60,true,.2);check(render(e,10000)>0,"Curve/loop silence");e.allOff();render(e,20000);check(e.next()==0,"Loop did not release");
  }
  for(int destination=0;destination<xs::HistoricalDestinationCount;++destination) {
    xs::Engine e;e.reset(48000);option(e,xs::Engine1,1);
    option(e,xs::MatrixFirst,10);option(e,xs::MatrixFirst+1,destination);e.set(xs::MatrixFirst+2,.8);
    e.note(60,true,.6);check(render(e,4096)>0,"Matrix destination silence");
  }
  {
    auto softInstance=std::make_unique<xs::Engine>(),loudInstance=std::make_unique<xs::Engine>();auto&soft=*softInstance;auto&loud=*loudInstance;soft.reset(48000);loud.reset(48000);
    soft.set(xs::Velocity1,1);loud.set(xs::Velocity1,1);soft.note(60,true,.25);loud.note(60,true,1);
    double low=render(soft,4096),high=render(loud,4096);
    check(low<high*.15 && low>0,"Velocity did not scale EG1 amplitude");
    auto routesInstance=std::make_unique<xs::Engine>(),unroutedInstance=std::make_unique<xs::Engine>();auto&routes=*routesInstance;auto&unrouted=*unroutedInstance;routes.reset(48000);unrouted.reset(48000);
    routes.set(xs::Engine1,1);unrouted.set(xs::Engine1,1);
    option(routes,xs::MatrixFirst,10);option(routes,xs::MatrixFirst+1,0);routes.set(xs::MatrixFirst+2,.75);
    routes.note(60,true);unrouted.note(60,true);double difference=0;
    for(int i=0;i<4096;++i)difference+=std::abs(routes.next()-unrouted.next());
    check(difference>10,"Constant-to-pitch matrix route did not affect audio");
    auto legatoInstance=std::make_unique<xs::Engine>(),retriggerInstance=std::make_unique<xs::Engine>();auto&legato=*legatoInstance;auto&retrigger=*retriggerInstance;legato.reset(48000);retrigger.reset(48000);
    option(legato,xs::VoiceMode,1);retrigger.set(xs::Engine1,1);
    legato.set(9,.5);retrigger.set(9,.5);legato.set(11,.3);retrigger.set(11,.3);legato.note(60,true);retrigger.note(60,true);render(legato,10000);render(retrigger,10000);
    legato.note(72,true);retrigger.note(72,true);
    check(render(legato,1000)!=render(retrigger,1000),"Mono legato/retrigger not distinguished");
  }
  auto classic=alias(false),clean=alias(true);
  check(clean<classic*.5,"CLEAN saw failed to reduce folded 4th harmonic");
  std::cout<<"Saw folded harmonic amplitude CLASSIC="<<classic<<" CLEAN="<<clean<<'\n';
  xs::StateExchange exchange;std::atomic<bool> done{false};std::atomic<bool> coherent{true};
  std::thread audio([&]{xs::StateMessage s;while(!done.load()){if(exchange.audioRestore(s)){for(int i=0;i<xs::Count;++i)if(s.value[i]!=s.value[0])coherent=false;exchange.audioPublish(s.value,s.generation);}}});
  for(int k=1;k<=10000;++k){xs::State s;s.fill(k/10000.);exchange.restore(s);auto snapshot=exchange.snapshot();for(auto v:snapshot)check(v==snapshot[0],"UI snapshot torn");}
  done=true;audio.join();check(coherent,"Audio state handoff torn");
  auto loadInstance=std::make_unique<xs::Engine>();auto&e=*loadInstance; e.reset(48000);option(e,xs::VoiceMode,2);option(e,xs::Voices,5);option(e,xs::Engine1,1);option(e,xs::Engine2,1);
  for(int n=36;n<68;++n)e.note(n,true);
  auto start=std::chrono::steady_clock::now();render(e,48000);
  auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
  std::cout<<"Engine bytes="<<sizeof(xs::Engine)<<"; 32 CLEAN voices CPU ms/audio second="<<ms<<'\n';
  std::cout<<"PASS: migration, fixed pool, no DSP allocation, XMOD/mixer/filter combinations, tempo, envelopes, matrix, aliasing, coherent state exchange\n";
  return 0;
 }catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}
}


