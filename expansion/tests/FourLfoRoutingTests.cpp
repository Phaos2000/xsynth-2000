// GPL-2.0-or-later. Direct-depth isolation and all twelve matrix lanes.
#define XSYNTH_TEST_EAGER_LFO_ROUTES
#define XSYNTH_TEST_EAGER_VOICE_SUMS
#include "Core.h"
#include <cstring>
#include <memory>
#include <chrono>
#include <iostream>
#include <stdexcept>
// Former flat slot scan, retained only in the differential and timed reference.
namespace xs {
void Engine::eagerVoiceSums(std::array<float,2*DestinationCount>&sums,const float*source)const{
  std::array<float,DestinationCount> stepped{},continuous{};
  for(int i=0;i<routeCount;++i){
    const auto&r=activeRoutes[i];
    auto&destination=((r.source>=1&&r.source<=3)||r.source>=11)?continuous:stepped;
    destination[r.destination]+=source[r.source]*r.amount;
  }
  std::copy(stepped.begin(),stepped.end(),sums.begin());
  std::copy(continuous.begin(),continuous.end(),sums.begin()+DestinationCount);
}
void Engine::eagerVoiceTails(Voice&v,uint64_t visited)const{
  v.controlDestinations=routeDestinations;v.modSmoothing=false;
  for(int i=0;i<DestinationCount;++i){
    const uint64_t bit=uint64_t(1)<<i;
    if(!(visited&bit))continue;
    v.modSmoothing|=v.stepRemaining[i]!=0;
    if(v.stepRemaining[i]||v.stepValue[i]!=0||v.stepTarget[i]!=0)v.controlDestinations|=bit;
  }
}
int Engine::eagerLfoModulation(int index,float&rate,float&phase,float&polarity) const {
  bool targeted=false;
  for(int r=0;r<lfoRouteCount;++r)targeted|=lfoTargetIndex(eagerLfoRoutes[r].destination)==index;
  int count=0;
  if(targeted)for(int i=0;i<renderEnd();++i)if(const auto&v=pool[i];v.active&&!v.retiring){
    const auto&note=v.group>=0&&groups[v.group].noteShared?pool[v.group*groupSize]:v;
    for(int r=0;r<lfoRouteCount;++r){
      const auto&route=eagerLfoRoutes[r];
      if(lfoTargetIndex(route.destination)!=index)continue;
      const float value=routeSource(note,route.source)*route.amount;
      const int parameter=lfoTargetBase(route.destination);
      (parameter==10?rate:parameter==26?phase:polarity)+=value;
    }
    ++count;
  }
  return count;
}
}
namespace xs {struct FourProbe {
 static void eager(Engine&e){e.useEagerLfoRoutes=true;}
 static unsigned freeSamples(const Engine&e){return e.steadyFreeLfoSamples;}
 static bool sameFreeHistory(const Engine&a,const Engine&b){
   if(std::memcmp(a.lfoValues.data(),b.lfoValues.data(),sizeof a.lfoValues) ||
      a.lfoPhaseAccumulator!=b.lfoPhaseAccumulator || a.firstLfoSeed!=b.firstLfoSeed ||
      a.randomA!=b.randomA || a.randomB!=b.randomB)return false;
   for(int i=0;i<3;++i){
     const auto&x=a.extraLfos[i];const auto&y=b.extraLfos[i];
     if(x.lfoPhaseAccumulator!=y.lfoPhaseAccumulator || x.seed!=y.seed ||
        x.randomA!=y.randomA || x.randomB!=y.randomB)return false;
   }
   return true;
 }
 static void eagerVoice(Engine&e){e.useEagerVoiceSums=true;}
 static bool voiceIndices(const Engine&e,unsigned&sources,bool&highStepped,bool&highContinuous){
   for(int i=0;i<e.routeCount;++i){const auto&r=e.activeRoutes[i];
     const bool continuous=(r.source>=1&&r.source<=3)||r.source>=11;
     if(r.sumIndex!=r.destination+(continuous?DestinationCount:0))return false;
     sources|=1u<<r.source;
     highStepped|=r.sumIndex==DestinationCount-1;highContinuous|=r.sumIndex==2*DestinationCount-1;
   }
   return true;
 }
 static int highTail(const Engine&e){return e.pool[0].stepRemaining[DestinationCount-1];}
 static bool highPending(const Engine&e){return (e.pool[0].controlDestinations&(uint64_t(1)<<(DestinationCount-1)))!=0;}
 static bool sameVoiceMatrix(const Engine&a,const Engine&b){
   for(size_t i=0;i<a.pool.size();++i){const auto&x=a.pool[i];const auto&y=b.pool[i];
     if(x.active!=y.active||x.controlDestinations!=y.controlDestinations||x.modSmoothing!=y.modSmoothing||
        x.stepRemaining!=y.stepRemaining||std::memcmp(x.mod.data(),y.mod.data(),sizeof x.mod)||
        std::memcmp(x.stepTarget.data(),y.stepTarget.data(),sizeof x.stepTarget)||
        std::memcmp(x.stepValue.data(),y.stepValue.data(),sizeof x.stepValue)||
        std::memcmp(x.stepDelta.data(),y.stepDelta.data(),sizeof x.stepDelta))return false;
   }
   return true;
 }
 static int globalRouteCount(const Engine&e){return e.lfoRouteCount;}
 static bool sameSums(const Engine&e){
   for(int lfo=1;lfo<4;++lfo){
     std::array<float,3> actual{},reference{};
     const int count=e.extraLfoModulation(lfo,actual[0],actual[1],actual[2]);
     const int expected=e.eagerLfoModulation(lfo,reference[0],reference[1],reference[2]);
     if(count!=expected||std::memcmp(actual.data(),reference.data(),sizeof actual)!=0)return false;
   }
   return true;
 }
 static auto&voice(Engine&e){return e.pool[0];}
 static int depthRoutes(const Engine&e){return e.directDepthRouteCount;}
 static int steals(const Engine&e){return e.steals;}
 static unsigned topologySamples(const Engine&e){return e.topologyExtraRenders;}
 static void setControlRate(Engine&e,bool enabled){e.controlRateMatrix=enabled;}
 static const auto&findNote(const Engine&e,int note){
   for(const auto&v:e.pool)if(v.active&&v.note==note)return v;
   throw std::runtime_error("missing depth test note");
 }
 static auto values(Engine&e){return e.lfoValues;}
 static auto&groups(Engine&e){return e.groups;}
 static float feedback(Engine&e,int field){return e.lfoModifierFeedback[field];}
 static double effective(Engine&e,int lfo,int field){return e.effectiveLfoFeature(lfo,field);}
 static double beatAge(Engine&e,int lfo){return e.lfoMotionState[lfo].beatAge;}
 static double phase(Engine&e){return e.lfoPhaseAccumulator;}
 static int target(Engine&e,int slot){return e.matrixTargets[slot];}
 static double beatStep(Engine&e,int lfo){return e.lfoSettings[lfo].beatStep;}
 static double sync(Engine&e,int lfo){return e.lfoSettings[lfo].sync;}
 static void converge(Engine&e){for(auto &v:e.pool)if(v.active){v.phase[0]=v.phase[1]=0;for(auto &phase:v.topologyPhase)phase={0,0};}}
 static auto&extra(Engine&e,int l){return e.extraLfos[l-1];}
 static float firstFactor(Engine&e){return e.lfoFactor;}
 static int destination(Engine&e){e.prepare();return e.routeCount==1?e.activeRoutes[0].destination:-1;}
};}
void check(bool value,const char*text){if(!value)throw std::runtime_error(text);}
double timed(xs::Engine&e,int samples){auto begin=std::chrono::steady_clock::now();for(int n=0;n<samples;++n)e.next();return std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-begin).count()/samples;}
namespace {
void setLfoRoutes(xs::Engine&e,int slots,bool split,int revision){
  using namespace xs;
  constexpr double amounts[]{.873212,.50001,.109847,.99999,.499998,.674993,.281739,.904023,.386214,.75,.1,.500003};
  constexpr int parameters[]{10,26,27};
  for(int slot=0;slot<MatrixSlots;++slot){
    if(slot>=slots){e.set(matrixId(slot,2),.5);continue;}
    const int source=1+(slot+4*revision)%15;
    writeSource([&](int id,double value){e.set(id,value);},slot,source);
    const int base=parameters[(slot/3+revision)%3];
    if(slot<6)e.set(ExpandedDestinationFirst+slot,(base+1.)/EstablishedDestinationCount);
    else e.set(matrixId(slot,1),base/41.);
    const int target=1+((split?slot:0)+revision)%3;
    e.set(LfoTargetFirst+slot,target/3.);
    e.set(matrixId(slot,2),amounts[slot]);
  }
}

std::unique_ptr<xs::Engine> lfoFixture(bool eager,bool unison,int slots,bool split){
  using namespace xs;
  auto e=std::make_unique<Engine>();
  if(eager)FourProbe::eager(*e);
  e->set(VoiceMode,1);e->set(Voices,1);e->set(Unison,unison?1.:0.);
  e->set(Detune,.43);e->set(Width,.67);e->set(21,.16);
  for(int l=0;l<4;++l){
    e->set(lfoParam(l,0),.4+.1*l);
    e->set(lfoParam(l,1),.025*(l+1));
    e->set(lfoParam(l,2),.016*(4-l));
  }
  setLfoRoutes(*e,slots,split,0);
  e->reset(48000);
  e->transport(119,true,0,true,true);
  return e;
}

void chord(xs::Engine&e,bool unison){
  for(int n=0;n<(unison?4:16);++n)e.note(40+n,true,.35f+.031f*n,101+n);
}

void steadyFreeLfoDifferential(){
  using namespace xs;
  auto fast=lfoFixture(false,false,0,false),full=lfoFixture(true,false,0,false);
  for(auto*e:{fast.get(),full.get()}){
    for(int l=0;l<4;++l){
      e->set(lfoParam(l,0),1.-.025*l);
      e->set(lfoParam(l,3),l/5.);
    }
  }
  unsigned samplesAtWake=0;
  bool sounded=false;
  for(int frame=0;frame<9216;++frame){
    for(auto*e:{fast.get(),full.get()}){
      if(frame==2305)e->note(60,true,.73f,7);
      if(frame==2903)for(int l=0;l<4;++l)e->set(lfoParam(l,7),l%2?.5:1.);
      if(frame==3533)for(int l=0;l<4;++l)e->set(lfoParam(l,7),0.);
      if(frame==3731){e->set(lfoParam(2,5),1.);e->set(lfoParam(2,4),1.);e->set(lfoParam(1,6),1.);}
      if(frame==3989)e->transport(153,true,4.3,true,true);
      if(frame==4417){e->set(lfoParam(2,5),0.);e->set(lfoParam(2,4),0.);e->set(lfoParam(1,6),0.);}
      if(frame==4731)e->set(lfoFeature(3,2),.77);
      if(frame==4897)e->set(lfoFeature(3,2),.5);
      if(frame==5077)setLfoRoutes(*e,6,true,1);
      if(frame==5621)setLfoRoutes(*e,0,false,0);
      if(frame==5953)e->note(60,false,0,7);
      if(frame==7039){e->reset(44100);e->transport(97,true,0,true,true);}
      if(frame==8201)e->note(52,true,.65f,8);
    }
    const float actual[]{fast->next(),fast->outputLeft(),fast->outputRight()};
    const float expected[]{full->next(),full->outputLeft(),full->outputRight()};
    check(!std::memcmp(actual,expected,sizeof actual)&&FourProbe::sameFreeHistory(*fast,*full),
          "Free LFO changed oscillator state or output during idle, wake or mode switching");
    if(frame==2304){
      samplesAtWake=FourProbe::freeSamples(*fast);
      check(samplesAtWake>8000,"Steady Free LFO path missed the idle fixture");
    }
    if(frame<2305)check(actual[0]==0&&actual[1]==0&&actual[2]==0,"Idle LFO fixture sounded");
    if(frame>=2305&&frame<2903)sounded|=std::abs(actual[1])>1.e-6f;
  }
  check(sounded&&FourProbe::freeSamples(*fast)>samplesAtWake+4000&&FourProbe::freeSamples(*full)==0,
        "Free LFO differential missed the audible or resumed steady path");
  std::cout<<"PASS 9216 exact Free LFO frames, idle/wake, random history, host/polarity/matrix/motion transitions and reset\n";
}

void voiceRouteDifferential(){
  using namespace xs;
  auto routes=[](Engine&e,int revision){
    constexpr double levels[]={.873212,.50001,.109847,.99999,.499998,.674993,.281739,.904023,.386214,.75,.1,.500003};
    constexpr int spread[]={8,0,8,3,8,12,12,0,8,3,12,8};
    std::array<uint8_t,MatrixSlots> targets{};
    for(int slot=0;slot<MatrixSlots;++slot){
      const int source=1+(slot+4*revision)%15;
      writeSource([&](int id,double value){e.set(id,value);},slot,source);
      const int dest=revision?spread[slot]:8;
      if(slot<6)e.set(ExpandedDestinationFirst+slot,(dest+1.)/EstablishedDestinationCount);
      else e.set(matrixId(slot,1),dest/41.);
      e.set(matrixId(slot,2),levels[slot]);
      if(revision==1&&(slot==0||slot==8))targets[slot]=DestinationCount-1;
    }
    e.setMatrixTargets(targets);
  };
  for(bool unison:{false,true}){
    auto current=lfoFixture(false,unison,0,false),eager=lfoFixture(false,unison,0,false);
    FourProbe::eagerVoice(*eager);
    unsigned sources=0;bool highStepped=false,highContinuous=false,sounding=false;
    for(int frame=0;frame<1152;++frame){
      for(auto*e:{current.get(),eager.get()}){
        if(frame==0){routes(*e,0);chord(*e,unison);}
        if(frame==283)routes(*e,1);
        if(frame==701)for(int slot=0;slot<MatrixSlots;++slot)e->set(matrixId(slot,2),.5);
        if(frame==719)routes(*e,2);
        if(frame==859){e->note(42,false,0,103);e->note(67,true,.83f,901);}
        if(frame==907||frame==913)routes(*e,1);
        if(frame==910)for(int slot=0;slot<MatrixSlots;++slot)e->set(matrixId(slot,2),.5);
        if(frame%53==0){e->set(31,(frame%337)/337.);e->set(Pressure,(frame%509)/509.);
          e->setArpMods(float(frame%67)/34.f-1,float(frame%73)/37.f-1);}
      }
      const float a[]{current->next(),current->outputLeft(),current->outputRight()};
      const float b[]{eager->next(),eager->outputLeft(),eager->outputRight()};
      check(std::isfinite(a[1])&&std::isfinite(a[2])&&!std::memcmp(a,b,sizeof a),"Compiled matrix sum changed stereo bits");
      check(FourProbe::sameVoiceMatrix(*current,*eager),"Compiled matrix sum changed modulation or a step tail");
      check(FourProbe::voiceIndices(*current,sources,highStepped,highContinuous),"Compiled matrix sum has an incorrect destination index");
      if(frame>=701&&frame<=709){
        check(FourProbe::highTail(*current)==std::max(0,708-frame),"Removed route dropped or extended an eight-sample step");
        check(FourProbe::highPending(*current)==(frame<708),"Removed route retained the wrong pending mask");
      }
      sounding|=std::abs(a[1])>1e-6f;
    }
    check(sources==(1u<<SourceCount)-2&&highStepped&&highContinuous&&sounding,"Voice matrix scenario missed a source or sum boundary");
  }
  std::cout<<"PASS exact voice matrix sums, per-voice ramps and stereo for 2304 frames, all 15 sources and both accumulation boundaries\n";
}

void setDepthSource(xs::Engine&e,int slot,int source,double amount){
  xs::writeSource([&](int id,double value){e.set(id,value);},slot,source);
  e.set(xs::matrixId(slot,2),.5+amount*.5);
}

void directDepthLaw(){
  using namespace xs;
  static_assert(Lfo2PitchDepthDestination==84&&Lfo4FilterDepthDestination==89&&Count==302&&DestinationCount==64);
  constexpr float base=.375f;
  for(int slot=0;slot<MatrixSlots;++slot)for(int lane=0;lane<6;++lane){
    const int lfo=1+lane/2,field=1+lane%2,destination=84+lane;
    auto routed=std::make_unique<Engine>(),authored=std::make_unique<Engine>(),flat=std::make_unique<Engine>();
    for(auto*e:{routed.get(),authored.get(),flat.get()}){
      e->state=defaults();e->state[VoiceMode]=1;e->state[GlideMode]=0;
      e->state[21]=.075;e->state[22]=.3;e->state[23]=.25;
      e->state[VcfBCutoff]=.1;e->state[VcfBFollow]=.5;e->state[VcfRoute]=.5;
      e->state[CutoffLaw]=slot&1;e->state[Engine1]=e->state[Engine2]=(slot>>1)&1;
      e->state[lfoParam(0,1)]=.0625; // Same existing full control cadence on all three renders.
      e->state[lfoParam(lfo,0)]=normalized(4,23.);e->state[lfoParam(lfo,field)]=base;
      e->reset(48000);
    }
    std::array<uint8_t,MatrixSlots> tags{};tags[slot]=uint8_t(destination);
    routed->setMatrixTargets(tags);setDepthSource(*routed,slot,10,.875);
    for(auto*e:{routed.get(),authored.get(),flat.get()})e->note(60,true,.75f,42);
    float offset=0,goal=0,increment=0;int left=0;bool audible=false;
    for(int frame=0;frame<96;++frame){
      float requested=frame<19?.875f:frame<29?-.875f:frame<32?.5f:frame<44?0.f:frame<49?.75f:0.f;
      if(frame==19||frame==29||frame==32||frame==44)setDepthSource(*routed,slot,10,requested);
      if(frame==49)setDepthSource(*routed,slot,0,.75);
      if(requested!=goal){goal=requested;increment=(goal-offset)*.125f;left=8;}
      if(left){offset+=increment;if(!--left)offset=goal;}
      authored->set(lfoParam(lfo,field),std::clamp(base+offset,0.f,1.f));
      const float a=routed->next(),b=authored->next(),z=flat->next();
      auto&v=FourProbe::voice(*routed);auto&w=FourProbe::voice(*authored);
      check(v.depthMotion[lane].offset==offset,"Direct LFO depth missed a stepped attack, edit or removal");
      check(a==b&&v.phase[0]==w.phase[0]&&v.phase[1]==w.phase[1]&&v.cachedCutoff==w.cachedCutoff&&
            v.dual.b.cachedCutoff==w.dual.b.cachedCutoff,"Routed direct depth differs from the authored pitch/filter law");
      check(FourProbe::values(*routed)==FourProbe::values(*authored),"A direct depth changed the raw LFO waveforms");
      check(routed->state[lfoParam(lfo,field)]==base&&routeDestination(routed->state,slot)==0,"Depth route rewrote authored parameter or old selector");
      check(FourProbe::depthRoutes(*routed)==int(frame<32||(frame>=44&&frame<49)),"Zero amount/Off source still computes a depth plan");
      audible|=a!=z;
    }
    check(audible,"Direct depth failed to change the actual audio");
    check(FourProbe::voice(*routed).depthPending==0,"Removed stepped route never finished its tail");
  }
}

void directDepthSources(){
  using namespace xs;
  // Independent source sums for both overlapping notes. The global LFO signal for
  // this sample is published before note control; envelope sources use the prior note sample.
  constexpr int notes[]{45,81};
  for(int source=1;source<SourceCount;++source){
    const int lane=(source-1)%6;
    auto e=std::make_unique<Engine>(),waveReference=std::make_unique<Engine>();
    for(auto*engine:{e.get(),waveReference.get()}){
      engine->state=defaults();engine->state[VoiceMode]=1;engine->state[GlideMode]=0;
      engine->state[Velocity1]=.25;engine->state[Velocity2]=.75;
      engine->state[31]=.25;engine->state[Pressure]=.875;engine->state[30]=.25;
      for(int l=0;l<4;++l)engine->state[lfoParam(l,0)]=normalized(4,11.+9*l);
      engine->reset(48000);
    }
    std::array<uint8_t,MatrixSlots> tags{};tags[0]=tags[11]=uint8_t(84+lane);
    e->setMatrixTargets(tags);setDepthSource(*e,0,source,.75);setDepthSource(*e,11,source,-.25);
    for(auto*engine:{e.get(),waveReference.get()}){
      engine->note(notes[0],true,.125f,1);engine->note(notes[1],true,.875f,2);
    }
    float step[2]{},goal[2]{},delta[2]{};int left[2]{};
    for(int frame=0;frame<64;++frame){
      float priorEG[2][2]{};
      for(int n=0;n<2;++n){
        const auto&v=FourProbe::findNote(*e,notes[n]);
        priorEG[n][0]=float(v.eg[0].value*(1.f-.25f+.25f*v.velocity));
        priorEG[n][1]=float(v.eg[1].value*(1.f-.75f+.75f*v.velocity));
      }
      for(auto*engine:{e.get(),waveReference.get()}){
        engine->setArpMods(frame<17?-.625f:.75f,frame<31?.5f:-.875f);
        if(frame==13){engine->set(31,.75);engine->set(Pressure,.25);engine->set(30,.875);}
      }
      e->next();waveReference->next();
      const auto waves=FourProbe::values(*e);
      check(waves==FourProbe::values(*waveReference),"Self/cross depth routing changed the published source");
      for(int n=0;n<2;++n){
        auto&v=FourProbe::findNote(*e,notes[n]);
        const float values[]{0,waves[0],priorEG[n][0],priorEG[n][1],v.velocity,(notes[n]-60)/36.f,
          float(e->state[31]),float(e->state[Pressure]),float(e->state[30]*2-1),v.random,1,
          waves[1],waves[2],waves[3],waves[4],waves[5]};
        const float sum=values[source]*.75f+values[source]*-.25f;
        const bool smooth=source>=4&&source<=10;
        if(smooth&&sum!=goal[n]){goal[n]=sum;delta[n]=(sum-step[n])*.125f;left[n]=8;}
        if(left[n]){step[n]+=delta[n];if(!--left[n])step[n]=goal[n];}
        check(std::abs(v.depthMotion[lane].offset-(smooth?step[n]:sum))<2e-7f,"Depth source was damped, averaged between notes, or read the wrong sample");
        for(int other=0;other<6;++other)if(other!=lane)check(v.depthMotion[other].offset==0,"A depth source leaked into another target");
      }
    }
  }
}

void directDepthFilterCadence(){
  using namespace xs;
  for(bool hz:{false,true})for(bool follow:{false,true}){
    auto e=std::make_unique<Engine>();
    e->state=defaults();e->state[VoiceMode]=1;e->state[GlideMode]=0;e->state[CutoffLaw]=hz;
    e->state[21]=.08;e->state[VcfBCutoff]=.12;e->state[VcfRoute]=.5;e->state[VcfBFollow]=follow?.5:0.;
    e->state[Keytrack]=e->state[VcfBKeytrack]=0.;
    e->state[5]=e->state[6]=e->state[14]=e->state[20]=0.;
    e->state[lfoParam(2,0)]=normalized(4,35.);e->state[lfoParam(2,3)]=.4; // saw up
    std::array<uint8_t,MatrixSlots> tags{};tags[0]=Lfo3FilterDepthDestination;
    e->setMatrixTargets(tags);e->reset(48000);setDepthSource(*e,0,14,1);
    e->note(60,true);
    for(int frame=0;frame<32;++frame){
      const float depth=frame<3?0.f:frame<12?.5f:frame<17?0.f:.25f;
      e->setArpMods(depth,0);e->next();
      const auto&v=FourProbe::voice(*e);
      const float x=FourProbe::values(*e)[2]*depth;
      const float mul=hz?std::exp2(4*x):std::max(0.f,1+x);
      const float baseA=hz?float(cutoffHzLaw(.08)/440.):float(physical(21,.08));
      const float baseB=hz?float(cutoffHzLaw(.12)/440.):float(physical(21,.12));
      const float expectedA=440.f*baseA*mul,expectedB=440.f*baseB*(follow?mul:1.f);
      check(std::abs(v.cachedCutoff-expectedA)<.001f*(1+expectedA),"Filter depth skipped the current sample or removal between ticks");
      check(std::abs(v.dual.b.cachedCutoff-expectedB)<.001f*(1+expectedB),"B follow used the wrong direct LFO cutoff");
    }
  }
}

void directDepthUnison(){
  using namespace xs;
  for(bool neutral:{false,true}){
    auto fast=std::make_unique<Engine>(),ref=std::make_unique<Engine>();
    for(auto*e:{fast.get(),ref.get()}){
      e->state=defaults();e->state[VoiceMode]=1;e->state[Voices]=1;e->state[Unison]=1;e->state[Width]=.75;
      e->state[Detune]=.3;e->state[GlideMode]=0;e->state[21]=.08;e->state[23]=.25;
      for(int l=0;l<4;++l)e->state[lfoParam(l,0)]=normalized(4,21.+5*l);
      e->reset(48000);
      if(neutral){
        // Preserve the independent retirement control cadence, including the optional control-rate matrix.
        FourProbe::setControlRate(*e,true);
        e->set(ExpandedDestinationFirst,7./41); // slot 0, XMOD Depth
        setDepthSource(*e,0,1,.5);
      }
      if(!neutral||e==fast.get()){
        std::array<uint8_t,MatrixSlots> tags{};tags[8]=Lfo2PitchDepthDestination;tags[9]=Lfo4FilterDepthDestination;
        e->setMatrixTargets(tags);
        setDepthSource(*e,8,neutral?10:4,neutral?-.5:.625);setDepthSource(*e,9,neutral?10:11,neutral?-.75:.375);
      }
    }
    unsigned topologyFrames=0;
    for(int frame=0;frame<640;++frame){
      for(auto*e:{fast.get(),ref.get()}){
        if(!frame)for(int n=0;n<4;++n)e->note(48+4*n,true,.125f+.25f*n,10+n);
        if(frame==131)e->note(79,true,.875f,99); // U8 full: retire a sounding group.
        if(frame==303)e->set(Unison,2./3.);
        if(frame==476)e->set(Unison,1.);
      }
      const float a=fast->next(),b=neutral?ref->next():ref->nextScalar();
      topologyFrames+=FourProbe::topologySamples(*fast)!=0;
      check(a==b&&fast->outputLeft()==ref->outputLeft()&&fast->outputRight()==ref->outputRight(),"Depth routing changed unison, retirement or topology lane arithmetic");
    }
    check(FourProbe::steals(*fast)>0&&topologyFrames>0,"Direct depth fixture missed retirement or unison topologies");
  }
}

void lfoRouteDifferential(){
  using namespace xs;
  for(bool unison:{false,true}){
    auto current=lfoFixture(false,unison,MatrixSlots,true);
    auto eager=lfoFixture(true,unison,MatrixSlots,true);
    bool sounding=false;
    for(int frame=0;frame<3072;++frame){
      for(auto*e:{current.get(),eager.get()}){
        if(frame==64)chord(*e,unison);
        if(frame==257)setLfoRoutes(*e,MatrixSlots,false,1);
        if(frame==542)setLfoRoutes(*e,MatrixSlots,true,2);
        if(frame==777){e->note(42,false,0,103);e->note(67,true,.83f,901);}
        if(frame==1001)setLfoRoutes(*e,1,true,3);
        if(frame==1299)setLfoRoutes(*e,0,true,0);
        if(frame==1541)setLfoRoutes(*e,MatrixSlots,true,1);
        if(frame==1984)e->allOff();
        if(frame%97==0){
          e->set(31,(frame%997)/997.);e->set(Pressure,(frame%631)/631.);
          e->setArpMods(float(frame%113)/57.f-1,float(frame%79)/40.f-1);
        }
      }
      const float a[]{current->next(),current->outputLeft(),current->outputRight()};
      const float b[]{eager->next(),eager->outputLeft(),eager->outputRight()};
      const auto av=FourProbe::values(*current),bv=FourProbe::values(*eager);
      check(std::isfinite(a[1])&&std::isfinite(a[2])&&!std::memcmp(a,b,sizeof a)&&!std::memcmp(av.data(),bv.data(),sizeof av),
            "LFO target edit changed audio or LFO bits");
      sounding|=std::abs(a[1])>1e-6f;
      check(FourProbe::sameSums(*current),"LFO target accumulator or voice count differs from flat slot scan");
      const int expected=frame<1001?MatrixSlots:frame<1299?1:frame<1541?0:MatrixSlots;
      check(FourProbe::globalRouteCount(*current)==expected,"LFO target fixture route count");
    }
    check(sounding,"LFO target fixture emitted no audio");
  }
  std::cout<<"PASS exact LFO target sums, voice counts, four LFO outputs and stereo for 6144 frames\n";
}

int lfoRouteBenchmark(){
  struct Workload {const char*name;int slots;bool split,unison;};
  constexpr Workload cases[]={{"unrouted-16",0,false,false},{"one-route-16",1,false,false},
    {"12-one-target-16",12,false,false},{"12-split-16",12,true,false},{"12-split-U8",12,true,true}};
  constexpr int runs=7,frames=16384;
  std::cout<<"workload,eager_ns_per_frame,indexed_ns_per_frame,indexed_delta_percent\n";
  for(const auto&work:cases){
    std::array<double,runs> old{},now{};
    for(int trial=0;trial<runs;++trial){
      std::array<float,2> last{};
      for(int order=0;order<2;++order){
        const bool eager=(order^(trial&1))==0;
        auto e=lfoFixture(eager,work.unison,work.slots,work.split);
        chord(*e,work.unison);
        for(int k=0;k<1024;++k)e->next();
        (eager?old:now)[trial]=timed(*e,frames);
        last[eager]=e->outputLeft();
      }
      check(!std::memcmp(&last[0],&last[1],sizeof(float)),"timed LFO renders ended on different samples");
    }
    std::sort(old.begin(),old.end());std::sort(now.begin(),now.end());
    std::cout<<work.name<<','<<old[runs/2]<<','<<now[runs/2]<<','<<100*(now[runs/2]/old[runs/2]-1)<<'\n';
  }
  return 0;
}
}
int cpu(){using namespace xs;std::cout<<"workload,baseline_min,baseline_median,baseline_max,modifier_min,modifier_median,modifier_max,median_delta_percent\n";for(int work=0;work<3;++work){std::array<double,9>base{},modifier{};for(int trial=0;trial<9;++trial)for(int order=0;order<2;++order){int which=order^(trial&1),target=which?LfoModifierDestinationFirst+2:26;Engine e;e.reset(48000);e.set(VoiceMode,1);e.set(Unison,work==2?1.:0.);e.set(Detune,.5);e.set(21,.1);e.set(matrixId(0),1);e.set(matrixId(0,2),.75);if(target<HistoricalDestinationCount)e.set(matrixId(0,1),target/41.);else{std::array<uint8_t,MatrixSlots>targets{};targets[0]=uint8_t(target);e.setMatrixTargets(targets);}e.transport(120,true,0,true,true);for(int note=0;note<(work==1?4:1);++note)e.note(48+note*5,true);for(int n=0;n<4096;++n)e.next();double value=timed(e,180000);(which?modifier:base)[trial]=value;}std::sort(base.begin(),base.end());std::sort(modifier.begin(),modifier.end());std::cout<<(work==0?"one-note":work==1?"four-note-chord":"U8")<<','<<base.front()<<','<<base[4]<<','<<base.back()<<','<<modifier.front()<<','<<modifier[4]<<','<<modifier.back()<<','<<(modifier[4]/base[4]-1)*100<<'\n';}return 0;}
int main(int argc,char**argv){if(argc>1&&std::string(argv[1])=="--cpu")return cpu();try{using namespace xs;
 directDepthLaw();directDepthSources();directDepthFilterCadence();directDepthUnison();
 std::cout<<"PASS LFO2-4 per-note direct depth law, source isolation, filter cadence and unison/retirement parity\n";
 if(argc>1&&std::string(argv[1])=="--direct-depth-check")return 0;
 lfoRouteDifferential();
 steadyFreeLfoDifferential();
 voiceRouteDifferential();
 if(argc>1&&std::string(argv[1])=="--lfo-target-check")return 0;
 if(argc>1&&std::string(argv[1])=="--lfo-target-cpu")return lfoRouteBenchmark();
 for(int slot=0;slot<12;++slot)for(int destination=0;destination<HistoricalDestinationCount;++destination){Engine e;e.set(VoiceMode,1);e.set(matrixId(slot),1);e.set(matrixId(slot,2),.6);if(destination>=46)e.set(SustainRouteFirst+slot,(destination-45)/2.);else if(destination>=44)e.set(BFilterRouteFirst+slot,(destination-43)/2.);else if(destination>=42)e.set(PositionRouteFirst+slot,(destination-41)/2.);else if(slot<6){if(destination==41)e.set(DetuneRouteFirst+slot,1);else e.set(ExpandedDestinationFirst+slot,(destination+1)/41.);}else e.set(matrixId(slot,1),destination/41.);int expected=destination==42?1:destination==43?4:destination;check(FourProbe::destination(e)==expected,"Destination inaccessible on matrix lane");e.note(60,true);for(int n=0;n<256;++n)check(std::isfinite(e.next()),"Destination render nonfinite");}
 // Reasserting an already-set lower-priority selector must invalidate a
 // cached shape/position override, even when its own normalized value is unchanged.
 for(int slot=0;slot<MatrixSlots;++slot)for(int kind=0;kind<(slot<6?3:1);++kind){
  Engine e;e.set(VoiceMode,1);e.set(matrixId(slot),1);e.set(matrixId(slot,2),.75);
  const int id=kind==0?matrixId(slot,1):kind==1?DetuneRouteFirst+slot:ExpandedDestinationFirst+slot;
  const int destination=kind==0?8:kind==1?41:25;
  const double n=kind==0?8./(slot<6?17.:41.):kind==1?1.:26./41.;
  e.set(id,n);e.set(PositionRouteFirst+slot,.5);
  check(FourProbe::destination(e)==1,"Position override fixture");
  const double same=e.state[id];e.set(id,same);
  check(routeDestination(e.state,slot)==destination,"Legacy/expanded/detune reassert did not clear position state");
  check(FourProbe::destination(e)==destination,"Same-value destination write left stale cached route");
 }
 for(int slot=0;slot<MatrixSlots;++slot)for(int destination=LfoModifierDestinationFirst;destination<DestinationCount;++destination){Engine e;e.set(VoiceMode,1);e.set(matrixId(slot),1);e.set(matrixId(slot,2),.75);std::array<uint8_t,MatrixSlots> targets{};targets[slot]=uint8_t(destination);e.setMatrixTargets(targets);check(lfoModifierParameter(destination)==lfoFeature((destination-LfoModifierDestinationFirst)/4,(destination-LfoModifierDestinationFirst)%4),"New destination parameter map changed");check(FourProbe::destination(e)==destination,"New destination inaccessible on matrix lane");check(routeDestination(e.state,slot)==0,"New destination altered historical normalized selector meaning");e.note(60,true);for(int n=0;n<16;++n)e.next();check(std::abs(FourProbe::feedback(e,destination-LfoModifierDestinationFirst)-.5f)<1.e-6f,"Constant-source new destination amount");check(FourProbe::effective(e,(destination-LfoModifierDestinationFirst)/4,(destination-LfoModifierDestinationFirst)%4)==std::clamp(e.state[lfoModifierParameter(destination)]+.5,0.,1.),"Positive LFO modifier modulation/clamp");}
 for(int slot=0;slot<MatrixSlots;++slot)for(int destination=LfoModifierDestinationFirst;destination<DestinationCount;++destination){Engine e;e.set(VoiceMode,1);e.set(matrixId(slot),1);e.set(matrixId(slot,2),.25);std::array<uint8_t,MatrixSlots>targets{};targets[slot]=uint8_t(destination);e.setMatrixTargets(targets);e.note(60,true);for(int n=0;n<16;++n)e.next();int field=destination-LfoModifierDestinationFirst;check(std::abs(FourProbe::feedback(e,field)+.5f)<1.e-6f,"Negative LFO modifier amount sign");check(FourProbe::effective(e,field/4,field%4)==std::clamp(e.state[lfoModifierParameter(destination)]-.5,0.,1.),"Negative LFO modifier clamp");}
 for(double tempo:{60.,120.}){Engine e;e.reset(48000);e.set(VoiceMode,1);e.set(lfoParam(0,4),1);e.set(matrixId(0),1);e.set(matrixId(0,2),.75);std::array<uint8_t,MatrixSlots>targets{};targets[0]=uint8_t(LfoModifierDestinationFirst);e.setMatrixTargets(targets);e.transport(tempo,true,0,true,true);e.note(60,true);for(int n=0;n<24000;++n)e.next();const double expected=(24000-1)*tempo/(60*48000.);check(std::abs(FourProbe::beatAge(e,0)-expected)<1.e-10,"Synced modifier age did not follow transport beat rate/sample onset");}
 {Engine e;e.set(VoiceMode,1);e.set(LfoPhase,.5);e.set(matrixId(0),1);e.set(matrixId(0,2),.75);std::array<uint8_t,MatrixSlots>targets{};targets[0]=uint8_t(LfoModifierDestinationFirst+3);e.setMatrixTargets(targets);e.note(60,true);for(int n=0;n<16;++n)e.next();e.note(60,false);e.note(60,true);check(std::abs(FourProbe::phase(e)-.5)<1.e-8,"Start Phase route did not apply at retrigger");}
 {Engine e;e.set(VoiceMode,1);for(int slot=0;slot<2;++slot){e.set(matrixId(slot),1);e.set(matrixId(slot,2),slot?.25:.75);}std::array<uint8_t,MatrixSlots>targets{};targets[0]=targets[1]=uint8_t(LfoModifierDestinationFirst+2);e.setMatrixTargets(targets);e.note(60,true);for(int n=0;n<16;++n)e.next();check(std::abs(FourProbe::feedback(e,2))<1.e-7f,"Multiple routes did not sum at a shared LFO modifier");}
 for(double sr:{44100.,48000.,88200.,96000.})for(int clean:{0,1})for(int lfo=0;lfo<4;++lfo){Engine pitch,filter,flat;for(auto*e:{&pitch,&filter,&flat}){e->set(VoiceMode,1);e->set(Engine1,clean);e->set(Engine2,clean);e->set(21,.1);e->set(lfoParam(lfo,0),normalized(4,1.3));e->reset(sr);}pitch.set(lfoParam(lfo,1),.1);filter.set(lfoParam(lfo,2),.1);for(auto*e:{&pitch,&filter,&flat})e->note(60,true);double largestFilter=0;
  for(int n=0;n<int(sr/4);++n){auto &v=FourProbe::voice(pitch);float phase[2]={v.phase[0],v.phase[1]};pitch.next();filter.next();flat.next();auto values=FourProbe::values(pitch);float expected=v.hz*float(physical(0,pitch.state[0]))*std::max(0.f,1+values[lfo]*.1f)/float(sr);for(int o=0;o<2;++o){float delta=v.phase[o]-phase[o];if(delta<0)delta+=1;check(std::abs(delta-expected)<2e-6,"Direct pitch rate law or sample smoothness differs between VCOs");}largestFilter=std::max(largestFilter,double(std::abs(FourProbe::voice(filter).highG-FourProbe::voice(flat).highG)));}
  check(largestFilter>.001,"Dedicated filter depth did not reach cutoff");
 }
 Engine e;e.set(VoiceMode,1);for(int l=0;l<4;++l)e.set(lfoParam(l,0),.13*(l+1));int destinations[]={0,8,1,41};for(int slot=0;slot<12;++slot){e.set(matrixId(slot),.1);if(slot%4)e.set(SourceExtensionFirst+slot,(slot%4)/3.);e.set(matrixId(slot,2),.6);int destination=destinations[slot%4];if(destination>=46)e.set(SustainRouteFirst+slot,(destination-45)/2.);else if(destination>=44)e.set(BFilterRouteFirst+slot,(destination-43)/2.);else if(destination>=42)e.set(PositionRouteFirst+slot,(destination-41)/2.);else if(slot<6){if(destination==41)e.set(DetuneRouteFirst+slot,1);else e.set(ExpandedDestinationFirst+slot,(destination+1)/41.);}else e.set(matrixId(slot,1),destination/41.);}e.note(60,true);for(int n=0;n<4096;++n){e.next();auto values=FourProbe::values(e);for(int l=0;l<4;++l)check(std::abs(FourProbe::voice(e).mod[destinations[l]]-values[l]*.6f)<2e-6,"LFO source alias or non-sample-clock summing");}
 for(double sr:{44100.,48000.,88200.,96000.})for(int count=1;count<=3;++count)for(int wave=0;wave<6;++wave){Engine group;group.set(VoiceMode,1);group.set(Unison,count/3.);group.set(24,wave/5.);group.set(25,wave/5.);group.set(7,.5);group.set(21,.1);group.set(Detune,.5);group.reset(sr);group.note(60,true);for(int n=0;n<10000;++n){if(n==4096||n==6000)FourProbe::converge(group);group.next();if(n>2048)for(auto &g:FourProbe::groups(group))if(g.active)check(std::isfinite(g.last),"Static group became nonfinite under forced convergence");}}
 // LFO targets: Rate/Phase/Polarity routes reach LFO2..4 without touching the global LFO1.
 for(int slot=0;slot<12;++slot)for(int lfo=1;lfo<4;++lfo)for(int field=0;field<3;++field){
  Engine e;e.set(VoiceMode,1);int base=field==0?10:field==1?26:27;
  e.set(matrixId(slot),1.);e.set(matrixId(slot,2),field==1?.75:1.);
  if(slot<6){if(base<LegacyDestinationCount)e.set(matrixId(slot,1),base/double(LegacyDestinationCount-1));else e.set(ExpandedDestinationFirst+slot,(base+1)/double(EstablishedDestinationCount));}
  else e.set(matrixId(slot,1),base/41.);
  e.set(LfoTargetFirst+slot,lfo/3.);
  check(routeDestination(e.state,slot)==DestinationCount+(lfo-1)*3+field,"LFO target did not decode");
  check(lfoTargetBase(routeDestination(e.state,slot))==base&&lfoTargetIndex(routeDestination(e.state,slot))==lfo,"LFO target helpers disagree");
  e.reset(48000);e.note(60,true);for(int n=0;n<64;++n)e.next();
  for(int other=1;other<4;++other){auto&x=FourProbe::extra(e,other);bool hit=other==lfo;
   if(field==0)check(std::abs(x.lfoFactor-(hit?16.f:1.f))<1e-4,"LFO target rate factor wrong");
   if(field==1)check(x.effectivePhase==(hit?1:0),"LFO target phase choice wrong");
   if(field==2)check(x.effectivePolarity==(hit?1:0),"LFO target polarity choice wrong");}
  check(FourProbe::firstFactor(e)==1.f,"LFO target leaked into the global LFO1");
  e.note(60,false);for(int n=0;n<48000;++n)e.next();
 }
 std::cout<<"PASS LFO2-4 Rate/Phase/Polarity targets on all 12 lanes, isolated from LFO1 and each other\n";
 std::cout<<"PASS all 48 parameter-routed and 16 LFO modifier destinations on all 12 lanes; signed/clamped modifier routing; sync-beat modifier age at 60/120 BPM; retriggered Start Phase; 4 isolated direct pitch/filter depths at 4 rates in CLASSIC/CLEAN; exact simultaneous four-source summing; finite static 2/4/8 output under forced convergence at all rates (intentional crest reinforcement retained)\n";return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
