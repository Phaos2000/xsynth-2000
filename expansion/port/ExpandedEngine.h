// GPL-2.0-or-later. Fixed-pool digital synthesis expansion, no realtime allocation.
#pragma once
#include <array>
#include <memory>
#include "Distortion.h"
#include "TableOscillator.h"
#include "Eg2Sync.h"
#include "DualVcfState.h"
#include "TableBatch.h"
#include "TableHoldBatch.h"
#include "PhaseWrap.h"
#include "LfoMotion.h"
#include "DiscreteDiagnostics.h"
#include "GroupRunner.h"
#ifdef XSYNTH_WORKER_THREADS
#include <atomic>
#if !defined(_MSC_VER)
#include <x86intrin.h>
#endif
#endif
// Worker-thread candidate: per-sample global values a member reads during
// rendering. On the serial path a member's frame is 0 and the engine fields are
// read exactly as before; inside a parallel sub-block frame k+1 holds sample k.
#ifdef XSYNTH_WORKER_THREADS
#define XS_LFO0(v) ((v).frame?blockFrames[(v).frame-1].lfo0:lfoValue)
#define XS_LFOV(v,l) ((v).frame?blockFrames[(v).frame-1].lfo[l]:lfoValues[l])
#define XS_DUALFRAMES(v) ((v).frame?blockFrames[(v).frame-1].dual:dualControlFrames)
#define XS_FAULTS faultCounter()
// Members and note groups are written by different threads: one cache line each.
#define XS_THREAD_ALIGN alignas(64)
#else
#define XS_LFO0(v) lfoValue
#define XS_LFOV(v,l) lfoValues[l]
#define XS_DUALFRAMES(v) dualControlFrames
#define XS_FAULTS numericalFaults
#define XS_THREAD_ALIGN
#endif
#include <emmintrin.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace xs {
#ifndef XSYNTH_MEMBER_CAPACITY
#define XSYNTH_MEMBER_CAPACITY 32
#endif
class Engine : public LegacyEngine {
  friend struct LfoFeatureProbe; // Focused test access; no public processing API.
  static constexpr int MemberCapacity=XSYNTH_MEMBER_CAPACITY;
  static_assert(MemberCapacity>=32&&MemberCapacity<=64&&MemberCapacity%16==0,"bounded member pool");
  struct BatchMask {
    std::array<uint32_t,(MemberCapacity+31)/32> words{};
    bool test(int i)const{if constexpr(MemberCapacity==32)return (words[0]&(1u<<i))!=0;else return (words[i/32]&(1u<<(i%32)))!=0;}
    void set(int i,uint32_t bits){if constexpr(MemberCapacity==32)words[0]|=bits<<i;else words[i/32]|=bits<<(i%32);}
  };
  friend struct DspValidationProbe;
  friend struct PreUnisonProbe;
  friend struct UnisonProbe;
  friend struct FourProbe;
  friend struct WidthProbe;
  friend struct StealProbe;
  // Long envelopes must keep sub-float increments through sustain/loop edges.
  struct Envelope { double value=0, start=0, progress=0; int stage=0; };
  static constexpr int DirectDepthCount=DirectLfoDepthDestinationEnd-Lfo2PitchDepthDestination;
  static constexpr unsigned PitchDepthBits=0x15,FilterDepthBits=0x2a;
  struct XS_THREAD_ALIGN Voice {
    float phase[2]{},highFilter[4]{};
    float highG=0,highStep=0;
    float resonanceStrength=0,resonanceStep=0;
    float cachedCutoff=-1,cachedHighCoefficient=0,cachedDamping=-1,cachedCalibration=1;
    int cachedFilterType=-1,cachedFilterStages=0;
    SignalBlend<6> waves[2],mix;
    SignalBlend<3> engines[2];SignalBlend<2> slope;
    table::Oscillator tables[2];
    uint64_t tableGeneration[2]{};
    SignalBlend<4> topology;
    std::array<std::array<float,2>,4> topologyPhase{};
    std::array<bool,4> topologyWrapped{};
    SignalBlend<3> cross;
    SignalBlend<4> types;
    // Discrete choice indices (-1..5): int8 keeps the Engine inside its memory budget.
    std::array<int8_t,23> selection=[] {std::array<int8_t,23> a{};a.fill(-1);return a;}();
    int envCurve[2]{1,1},egLoop=0;
    float egVelocity[2]{},egPitch[2]{},egFilter[2]{},lfoPitch=0,lfoFilter=0;
    float tracking=1,tune=1,glideRate=1,audibility=1,frozenEnvelope[2]{};
    bool retiring=false,firstSample=true;
    unsigned char depthPending=0,depthAltered=0;
    Envelope eg[2]{};
    std::array<float,DestinationCount> mod{},modStep{},stepTarget{},stepValue{},stepDelta{};
    std::array<unsigned char,DestinationCount> stepRemaining{};
    bool modSmoothing=false;
    uint64_t controlDestinations=0;
    float pitchRatio[2]{1,1}, pitchStep[2]{};
    float envelopeRate[2][3]{}, envelopeStep[2][3]{};
    float hz=0, targetHz=0, velocity=1, random=0;
    float damping=2, dampingStep=0;
    int note=0, noteId=-1, control=0, quiet=0;
    int group=-1,member=0,members=1;
    float detunePosition=0,spread=0;
    float cachedSpread=-1,cachedDetunePosition=-2,cachedDetuneRatio=1;
    uint32_t age=0;
    bool active=false, gate=false, glide=false, masterWrapped=false;
    float lastPm[2]{}; // XMOD phase offset of the previous sample (target topology path)
    bool keyDown=true,pedalLatched=false;
    uint32_t renderedSamples=0;
    int handoffRemaining=0,handoffTotal=0;
    uint32_t choicesGeneration=0;
    eg2::Runtime syncedEg2;
    DualFilterState dual;
    // Audit appendix per-voice state (all defaults reproduce the previous behavior),
    // packed to keep the Engine under its persistent memory budget.
    float followAdd=0,followMul=1;          // VCF A envelope/LFO terms reused by VCF B follow
    uint32_t quietSamples=0;                 // consecutive released samples below -96 dBFS
    int8_t shapeUsed[2]{};
    float dcX=0,dcY=0;                       // post-mixer DC blocker (RING/AM/XOR)
    std::array<std::array<float,2>,4> previousPulseDuty{{{{-1,-1}},{{-1,-1}},{{-1,-1}},{{-1,-1}}}};
#ifdef XSYNTH_WORKER_THREADS
    uint8_t frame=0;
#endif
    std::array<VoiceMatrixMotion,DirectDepthCount> depthMotion{};
  };
  table::Selection sourceSelection[2];
  uint64_t sourceSelectionGeneration=0;
  int sourceKind[2]{};const table::Table* selectedTables[2]{};
  const table::Bank* rom=nullptr;const table::Document* document=nullptr;int documentOwner=-1;
  std::array<Voice,MemberCapacity> pool{};
  int poolEnd=0;bool scanBoundsEnabled=true;
  int renderEnd()const{return scanBoundsEnabled?poolEnd:MemberCapacity;}
  int renderGroups()const{return scanBoundsEnabled?(poolEnd+groupSize-1)/groupSize:MemberCapacity;}
  std::array<bool,128> held{};
  std::array<float,128> velocities{};
  std::array<float,24> p{};
  float sr=44100, invSr=1/44100.f, lfoPos=0, lfoValue=0, randomA=0, randomB=0;
  float baseRates[2][3]{}, glideCoefficient=1, tuneBend=1, gain=1, lastHz=0;
  uint32_t seed=0x7853796e, serial=0,firstLfoSeed=0x4c464f31;
  double tempo=0, beat=0,eg2Tempo=120;
  int eg2Policy=0,eg2Division=5;
  bool tempoValid=false, beatValid=false, playing=false, expanded=false, changed=true;
  bool expandedLive=false,hostAnchor=true,forceExpanded=false;
  int previousSync=0,previousSlope=0;
  double lfoPhaseAccumulator=0;
  int transitionSamples=88;
  int effectivePhase=-1,effectivePolarity=-1;
  SignalBlend<2> polarityMix;
  SignalBlend<2> phaseMix;
  double previousLfoPhase=0;
  int voiceMode=0, voiceLimit=8, key=0;
  uint64_t expansionBits=0;
  uint32_t coefficients=(1u<<24)-1;
  bool tuningDirty=true;
  int waveKind[2]{}, engineKind[2]{}, crossMode=0, mixerKind=0, filterKind=0, filterStages=1;
  int attackShapeKind[2]{};float envelopeScale[2]{1,1};bool hzLaw=false;int bFollow=0;float cutoffBaseA=0;int quietWindow=960;bool pitchLimit=false;
  int curveKind[2]{1,1}, loopKind=0, lfoKind=0, randomKind=0, phaseKind=0;
  bool reverse=false,matrixActive=false,sampleControl=false,globalXmodOnly=false,globalPositionOnly=false,sparseRenderControl=false,filterLfoActive=false;
  int lfoTick=0;
  float lfoIncrement=0,lfoIncrementStep=0,lfoFactor=1;
  struct Route {float amount=0;uint8_t source=0,destination=0,sumIndex=0;};
  static_assert(sizeof(Route)==8&&2*DestinationCount<=256&&RouteDestinationCount<=256&&SourceCount<=256,
                "compiled matrix routes use byte indices and an eight-byte stride");
  std::array<Route,MatrixSlots> activeRoutes{};
#ifdef XSYNTH_TEST_EAGER_VOICE_SUMS
  bool useEagerVoiceSums=false;
  void eagerVoiceSums(std::array<float,2*DestinationCount>&sums,const float*source)const;
  void eagerVoiceTails(Voice&v,uint64_t visited)const;
#endif
  struct BKeytrackRoute {float amount; uint8_t source;};
  std::array<BKeytrackRoute,MatrixSlots> bKeytrackRoutes{};
  int bKeytrackRouteCount=0;
  bool bKeytrackMayExist=false; // retain pending note ramps when a route is removed
  // Routes to LFO2..4 Rate/Phase/Polarity: global targets, averaged over sounding notes.
  struct LfoTargetRoutes {
    struct Entry {float amount;uint8_t source,parameter;};
    std::array<Entry,MatrixSlots> route{};
    int count=0;
  };
  std::array<LfoTargetRoutes,3> lfoTargets{};
  int lfoRouteCount=0;
  unsigned steadyFreeLfos=0;
#ifdef XSYNTH_TEST_EAGER_LFO_ROUTES
  unsigned steadyFreeLfoSamples=0;
#endif
#ifdef XSYNTH_TEST_EAGER_LFO_ROUTES
  std::array<Route,MatrixSlots> eagerLfoRoutes{};
  bool useEagerLfoRoutes=false;
  int eagerLfoModulation(int index,float&rate,float&phase,float&polarity)const;
#endif
  int routeCount=0;
  uint64_t routeDestinations=0;
  std::array<uint8_t,MatrixSlots> matrixTargets{};
  unsigned arpMatrixMask=0;
  void refreshArpMatrixMask(){arpMatrixMask=0;for(int i=0;i<MatrixSlots;++i)if(arpDestination(matrixTargets[i]))arpMatrixMask|=1u<<i;}
  bool routesDirty=true, lfoRateRouted=false,lfoFeedbackMayExist=false;
  bool lfoFeedbackEverRouted=false;
  static constexpr uint64_t LfoFeedbackMask=(uint64_t(1)<<10)|(uint64_t(1)<<26)|(uint64_t(1)<<27);
  static constexpr uint64_t LfoModifierMask=(DestinationCount>=64?~uint64_t(0):((uint64_t(1)<<(DestinationCount&63))-1))^((uint64_t(1)<<LfoModifierDestinationFirst)-1);
  std::array<float,16> lfoModifierFeedback{};
  bool lfoModifierFeedbackMayExist=false;
  float preLimiterOutput=0;float outputDcX[3]{},outputDcY[3]{};
  unsigned numericalFaults=0;
  float velocitySensitivity[2]{};
  float random() {
    seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
    return float(seed>>8)*(2.f/16777216.f)-1.f;
  }
  static float flush(float v) { return std::abs(v)<1.e-20f?0:v; }
  static float wrap(float v) { return v>0&&v<1?v:v-std::floor(v); }
  static float sine(float phase) { return LegacyEngine::sineSample(wrap(phase)); }
  static void seedPulsePath(Voice&v,int target,int dominant) {
    v.previousPulseDuty[target]=v.topology.target<0?std::array<float,2>{-1,-1}:v.previousPulseDuty[dominant];
    for(auto&r:v.tables){r.current.previousPulseDuty[target]=r.current.previousPulseDuty[dominant];r.target.previousPulseDuty[target]=r.target.previousPulseDuty[dominant];}
  }
  static float raw(float phase,int wave,float shape) {
    switch(wave) {
    case 0:return sine(phase);
    case 1:return phase<.25f?4*phase:phase<.75f?2-4*phase:4*phase-4;
    case 2:return 2*phase-1;
    case 3:return 1-2*phase;
    case 4:return phase<.5f?1.f:-1.f;
    default:return phase<oscillator::pulseDuty(shape)?1.f:-1.f;
    }
  }
  void refreshLfoModifierFeedback(){
    if(!(routeDestinations&LfoModifierMask)&&!lfoModifierFeedbackMayExist)return;
    // Four lanes per field group: each field keeps its own float sum in voice order, so the
    // sums and the division are bit-identical to the scalar loop this replaces.
    __m128 sum[4]{_mm_setzero_ps(),_mm_setzero_ps(),_mm_setzero_ps(),_mm_setzero_ps()};int count=0;bool pending=false;
    const __m128i magnitude=_mm_set1_epi32(0x7fffffff);__m128i nonzero=_mm_setzero_si128();
    for(int i=0;i<renderEnd();++i)if(auto&v=pool[i];v.active&&!v.retiring){
      const auto&note=v.group>=0&&groups[v.group].noteShared?pool[v.group*groupSize]:v;++count;
      const float*m=note.mod.data()+LfoModifierDestinationFirst;
      for(int q=0;q<4;++q){auto x=_mm_loadu_ps(m+4*q);sum[q]=_mm_add_ps(sum[q],x);nonzero=_mm_or_si128(nonzero,_mm_and_si128(_mm_castps_si128(x),magnitude));}
      pending|=(note.controlDestinations&LfoModifierMask)!=0;
    }
    if(count){auto c=_mm_set1_ps(float(count));for(int q=0;q<4;++q)sum[q]=_mm_div_ps(sum[q],c);}
    for(int q=0;q<4;++q)_mm_storeu_ps(lfoModifierFeedback.data()+4*q,sum[q]);
    pending|=_mm_movemask_epi8(_mm_cmpeq_epi32(nonzero,_mm_setzero_si128()))!=0xffff;
    lfoModifierFeedbackMayExist=pending;
  }
  double effectiveLfoFeature(int lfo,int field)const{return std::clamp(state[lfoFeature(lfo,field)]+double(lfoModifierFeedback[lfo*4+field]),0.,1.);}
  static float analyticRendered(float phase,float delta,int wave,float shape,int renderer){
    if(renderer==2){phase=std::floor(oscillator::wrap(phase)*32)/32;if(wave==5)return phase<std::clamp(oscillator::pulseDuty(shape),1.f/32,31.f/32)?1.f:-1.f;}
    float sample=raw(phase,wave,shape);return renderer==1?oscillator::clean(phase,delta,wave,shape,sample):sample;
  }
  // CLEAN hard sync restarts the slave where the master's cycle really ended
  // inside the sample, not on the sample grid (grid restarts add pitch jitter and
  // ~10 dB more aliasing). Returns the slave's phase before this sample's advance.
  // CLASSIC, table slaves and through-zero FM keep the grid restart (0).
  // late: the master wrapped one sample earlier (2 > 1 direction).
  float syncPhase(int root,double masterPhase,float masterHz,float slaveHz,bool late)const{
    if(engineKind[1]!=1||sourceKind[1])return 0;
    float md=masterHz*invSr,sd=slaveHz*invSr;if(!(md>0)||!(sd>0))return 0;
    double cycle=masterPhase*root;cycle-=std::floor(cycle);
    // Floor keeps (since-1)*sd+sd from rounding below zero (a full-cycle wrap).
    float since=std::clamp(float(cycle)/md,1e-4f,1.f);
    return late?since*sd:(since-1)*sd;
  }
  int masterRoot(const table::Oscillator&o)const{return sourceKind[0]&&o.ready?(o.active?o.target:o.current).selection.root():1;}
  // The master phase in full (double) precision, exactly as the batch lanes read it.
  double masterPhase(const Voice&path,int t)const{const auto&o=path.tables[0];return sourceKind[0]&&o.ready?(o.active?o.target:o.current).phase[t]:double(path.phase[0]);}
  float oscillator(Voice &v,int o,float hz,float phaseMod,float shape,bool &wrapped,int path=0,bool silent=false,const Voice*noteState=nullptr) {
    int source=sourceKind[o];auto&reader=v.tables[o];
    if(source||reader.ready){
      if(!source||!reader.ready||v.tableGeneration[o]!=sourceSelectionGeneration){auto selected=sourceSelection[o];
      if(!source){selected.wave=v.waves[o].target<0?waveKind[o]:v.waves[o].target;selected.renderer=engineKind[o];}
      if(!reader.ready){auto initial=selected;if(!v.firstSample){initial.source=0;initial.data=nullptr;initial.owner=-1;initial.wave=waveKind[o];initial.renderer=engineKind[o];}reader.reset(initial,v.topologyPhase,o,sr);}
      reader.request(selected);v.tableGeneration[o]=sourceSelectionGeneration;}
      if(source||reader.active||reader.current.selection.source){
        float position=std::clamp(float(state[oscParam(o,3)])+(noteState?noteState->mod[42+o]:v.mod[42+o]),0.f,1.f);
        float sample=reader.read(path,hz,phaseMod,position,shape,sr,wrapped,[](float p,float delta,int wave,float shape,int renderer){return analyticRendered(p,delta,wave,shape,renderer);},silent);
        v.phase[o]=reader.phase(path);v.previousPulseDuty[path][o]=-1;return sample;
      }reader.ready=false;
    }
    const float delta=hz*invSr;
    // CLEAN under XMOD PM (approved 12-06): the BLEP width follows the actual
    // phase step, including the change of the PM offset since the last sample.
    float step=delta;if(noteState&&path==noteState->topology.target){step=delta+(phaseMod-v.lastPm[o]);v.lastPm[o]=phaseMod;}
    const float phase=phaseWrap::advanceScalar(v.phase[o]+delta,phaseMod,v.phase[o],wrapped);
    if(v.waves[o].target<0)v.waves[o].reset(waveKind[o]);
    if(v.engines[o].target<0)v.engines[o].reset(engineKind[o]);
    const auto&controls=noteState?*noteState:v;
    const auto &waves=controls.waves[o];const auto &engines=controls.engines[o];
    float previousDuty=v.previousPulseDuty[path][o],duty=oscillator::pulseDuty(shape);
    v.previousPulseDuty[path][o]=(waves.target==5||waves.weights[5]!=0)?duty:-1;
    auto correction=[&](float sample,int wave){return wave==5?oscillator::movingPulse(sample,phase,delta,duty,previousDuty):sample;};
    if(!waves.remaining&&!engines.remaining) {
      float sample=raw(phase,waves.target,shape);
      return engines.target==2?analyticRendered(phase,delta,waves.target,shape,2):engines.target?correction(oscillator::clean(phase,step,waves.target,shape,sample),waves.target):sample;
    }
    float sample=0;
    for(int k=0;k<6;++k)if(waves.weights[k]!=0){
      float x=raw(phase,k,shape),y=correction(oscillator::clean(phase,step,k,shape,x),k);
      sample+=waves.weights[k]*(engines.weights[0]*x+engines.weights[1]*y);
      if(engines.weights[2]!=0)sample+=waves.weights[k]*engines.weights[2]*analyticRendered(phase,delta,k,shape,2);
    }
    return sample;
  }

  std::array<lfoMotion::Settings,4> lfoSettings{};
  // CPU cut 2026-12-05: memo of discrete() for extra LFO shape/random kind (pure function, bit-identical).
  struct LfoKindCache{double shapeIn=0,randomIn=0;int shape=0,random=0;bool valid=false;};
  std::array<LfoKindCache,4> lfoKindCache{};
  // CPU cut 2026-12-05: memo of lfoTime/lfoTimeBeats per LFO (pure function, bit-identical).
  struct LfoTimeCache{double delayIn=0,fadeIn=0,sr=0;decltype(lfoMotion::Settings{}.delay) delayOut{},fadeOut{};decltype(lfoMotion::Settings{}.sync) sync{};bool valid=false;};
  std::array<LfoTimeCache,4> lfoTimeCache{};
  std::array<lfoMotion::Runtime,4> lfoMotionState{};
  bool lfoFeaturesActive=false,lfoFeaturesRequireExpanded=false;
  void updateLfoFeatures(int parameter=-1){
    lfoFeaturesActive=false;lfoFeaturesRequireExpanded=false;
    for(int l=0;l<4;++l){auto &c=lfoSettings[l];
      bool all=parameter<LfoFeaturesFirst;
      if(all||(parameter-LfoFeaturesFirst)/5==l){int field=all?-1:(parameter-LfoFeaturesFirst)%5;
        if(all||field<2){
          c.sync=state[lfoParam(l,4)]>=.5;c.beatStep=(tempoValid?tempo:eg2Tempo)/(60*sr);
          if(all||field==0)c.delay=c.sync?lfoTimeBeats(state[lfoFeature(l,0)]):std::round(lfoTime(state[lfoFeature(l,0)],0)*sr);
          if(all||field==1)c.fade=c.sync?lfoTimeBeats(state[lfoFeature(l,1)]):std::round(lfoTime(state[lfoFeature(l,1)],1)*sr);
        }
        if(all||field==2)c.skew=state[lfoFeature(l,2)];
        if(all||field==3)c.start=state[lfoFeature(l,3)]==1?0:state[lfoFeature(l,3)];
        if(all||field==4){int finite=discrete(lfoFeature(l,4),state[lfoFeature(l,4)]),limit=finite?(1<<(finite-1)):0;if(c.cycles!=limit){lfoMotionState[l].travel=0;lfoMotionState[l].fired=false;}c.cycles=limit;}
        c.enabled=c.delay!=0||c.fade!=0||c.skew!=.5||c.start!=0||c.cycles!=0;
      }
      lfoFeaturesActive|=c.enabled;
      lfoFeaturesRequireExpanded|=c.delay!=0||c.fade!=0||c.skew!=.5||c.cycles!=0||(c.start!=0&&discrete(lfoParam(l,5),state[lfoParam(l,5)])==1);
    }
  }
#ifdef XSYNTH_CLASSIFY_DIAGNOSTICS
  bool forceFullClassification=false; // test-only eager scan reference
#endif
  void classify() {
    // Once a live instance chooses the expanded engine, that choice is
    // irreversible until reset(). Every reader checks !expandedLive first.
    // MORPH and dense automation need not re-scan the parameter bank then.
#ifdef XSYNTH_CLASSIFY_DIAGNOSTICS
    if(expandedLive&&!forceFullClassification)return;
#else
    if(expandedLive)return;
#endif
    expansionBits=0;
    auto active=[&](){
      expansionBits=1;
#ifdef XSYNTH_CLASSIFY_DIAGNOSTICS
      if(forceFullClassification)return false;
#endif
      expanded=true;return true;
    };
    // The predicates and numeric default comparisons are unchanged. They are
    // independent and side-effect free, so the first non-default is sufficient.
    for(int i=36;i<PreWavetableCount;++i)if(i!=Detune&&state[i]!=extraDefault(i)&&active())return;
    for(int o=0;o<2;++o)if((state[oscParam(o,0)]!=0||state[RasterFirst+o]>=.5)&&active())return;
    if((state[VcfRoute]!=0||(state[Eg2Sync]!=0&&state[Loop2]!=0)||state[DistMode]!=0||state[VoicesExtension]!=0)&&active())return;
    for(int i=PreAuditCount;i<PreMorphCount;++i)if(i!=DistLaw&&i!=DistQuality&&i!=DistOutput&&state[i]!=extraDefault(i)&&active())return;
    for(int i=PreMatrixLineCount;i<LfoFeaturesEnd;++i)if(state[i]!=extraDefault(i)&&active())return;
    if(lfoFeaturesRequireExpanded&&active())return;
    for(int i=ArpSourceFirst;i<ArpFirst;++i)if(state[i]!=0&&active())return; // Arp Mod A/B routes need the expanded matrix
    expanded=expansionBits!=0;
  }
  int highest() const { for(int n=96;n>=21;--n)if(held[n])return n; return 0; }
  void trigger(Voice &v,int n,float velocity,bool legato,int id) {
    poolEnd=std::max(poolEnd,int(&v-pool.data())+1);
    bool connected=v.active && v.gate;if(!v.active&&distortionControl.live())clearDistortion(v);v.retiring=false;v.audibility=1;
    float oldHz=v.hz>0?v.hz:lastHz;
    if(!connected || !legato) {v.syncedEg2={}; v.eg[0].stage=v.eg[1].stage=0; v.eg[0].progress=v.eg[1].progress=0; v.eg[0].start=v.eg[0].value; v.eg[1].start=v.eg[1].value; }
    if(!v.active){v.dual.route=filterRoute;v.dual.remaining=0;v.dual.keytrack={};if(v.depthPending){v.depthMotion={};v.depthPending=v.depthAltered=0;}}
    v.quietSamples=0;v.note=n; v.noteId=id; v.keyDown=true;v.pedalLatched=false;v.targetHz=440*std::exp2((n-69)/12.f);
    lastHz=v.targetHz;
    int mode=discrete(GlideMode,state[GlideMode]);
    bool any=key!=0;
    v.glide=mode==1 || (mode==2 && any) || (mode==3 && !any);
    v.hz=v.glide && oldHz>0?oldHz:v.targetHz;
    v.glideRate=glideCoefficient;v.velocity=velocity; v.random=random(); v.gate=v.active=true; v.age=++serial; v.control=0;
    for(int o=0;o<2;++o) {
      v.pitchRatio[o]=tuneBend*p[o?2:0];v.pitchStep[o]=0;
      for(int j=0;j<3;++j) {v.envelopeRate[o][j]=baseRates[o][j];v.envelopeStep[o][j]=0;}
    }
    for(int l=1;l<4;++l)if(discrete(lfoParam(l,5),state[lfoParam(l,5)])==1){extraLfos[l-1].lfoPos=0;extraLfos[l-1].lfoPhaseAccumulator=0;}
    if(effectivePhase==1 || (effectivePhase<0&&discrete(LfoPhase,state[LfoPhase])==1)){lfoPos=0;lfoPhaseAccumulator=0;}
    if(lfoFeaturesActive||(routeDestinations&LfoModifierMask)||lfoModifierFeedbackMayExist)for(int l=0;l<4;++l){auto &c=lfoSettings[l];if(c.cycles||(l?discrete(lfoParam(l,5),state[lfoParam(l,5)])==1:effectivePhase==1||(effectivePhase<0&&discrete(LfoPhase,state[LfoPhase])==1))){auto &r=lfoMotionState[l];r.age=0;r.beatAge=0;r.onset=true;r.travel=0;r.fired=true;double start=effectiveLfoFeature(l,3);start=start==1?0:start;if(l){extraLfos[l-1].lfoPhaseAccumulator=start;extraLfos[l-1].lfoPos=float(start-std::floor(start));}else{lfoPhaseAccumulator=start;lfoPos=float(start-std::floor(start));}}}
  }
  static void release(Voice &v) {
    v.gate=false;
    for(auto &e:v.eg) { e.stage=2; e.progress=0; e.start=e.value; }
  }
#include "StereoWidth.h"
#include "UnisonGroups.h"
#include "UnisonGain.h"
#include "SharedNote.h"
#include "VoiceStealing.h"
#include "Pedals.h"
#include "DistortionEngine.h"
#include "DistortionMatrix.h"
#include "WidthMatrix.h"
#include "DirectLfoDepthMatrix.h"
#include "AmpMatrix.h"
  // Invalidate constant choices on every prepare, independently of control
  // ticks. Do not reset that counter: it also clocks pitch/filter interpolation.
  uint32_t choicesGeneration=1;
#ifdef XSYNTH_TEST_EAGER_STATIC_CHOICES
  bool eagerStaticChoices=false;
#endif
  void prepare() {
    if(!++choicesGeneration){choicesGeneration=1;for(auto&v:pool)v.choicesGeneration=0;for(auto&v:topologyVoices)v.choicesGeneration=0;for(auto&r:retirePool)for(auto&v:r.voices)v.choicesGeneration=0;}

    // Until a first LFO1 feedback route, no live, shared or retained note can
    // carry any of its three modulation values. Other parameter edits need no scan.
    lfoFeedbackMayExist|=lfoFeedbackEverRouted;
    unshareNotes();if(noteSharingNeedsSettle)for(auto&group:groups)if(group.active)group.sharingDelay=transitionSamples+8;noteSharingNeedsSettle=false;
    for(int e=0;e<2;++e){float scale=float(envelopeRangeScale(state[e?Eg2Range:Eg1Range]));if(scale!=envelopeScale[e]){envelopeScale[e]=scale;coefficients|=e?(1u<<15)|(1u<<16)|(1u<<18):(1u<<9)|(1u<<10)|(1u<<12);}
      attackShapeKind[e]=discrete(e?Eg2Shape:Eg1Shape,state[e?Eg2Shape:Eg1Shape]);}
    for(int i=0;i<24;++i)if(coefficients&(1u<<i))p[i]=float(physical(i,state[i]));
    hzLaw=discrete(CutoffLaw,state[CutoffLaw])==1;bFollow=discrete(VcfBFollow,state[VcfBFollow]);
    cutoffBaseA=hzLaw?float(cutoffHzLaw(state[21])/440):p[21];
    for(int e=0;e<2;++e) for(int j=0;j<3;++j) {
      int id=(e?15:9)+(j==2?3:j);
      if(!(coefficients&(1u<<id)))continue;
      float c=p[id];
      baseRates[e][j]=float(-std::expm1(std::log1p(-c)*44100/(sr*envelopeScale[e])));
    }
    if(coefficients&(1u<<8))glideCoefficient=p[8]>=1?1:float(-std::expm1(std::log1p(-p[8])*44100/(256*sr)));
    int range=BendRanges[discrete(BendRange,state[BendRange])];
    if(tuningDirty)tuneBend=std::exp2(float(((state[30]*2-1)*range+(state[MasterTune]*2-1))/12));
    const bool volumeChanged=(coefficients&(1u<<23))!=0;
    coefficients=0;tuningDirty=false;
    int mode=discrete(VoiceMode,state[VoiceMode]);
    const int previousLimit=voiceLimit;
    voiceLimit=std::min(MemberCapacity,voiceCount(state));
    // Pedal-only notes must not become held keys when leaving polyphony.
    if(mode!=2&&voiceMode==2){
      if(groupLive){for(auto&i:intents){if(!i.keyDown)i.held=false;i.pedalLatched=false;}refreshHeld();}
      else for(auto&v:pool)if(v.active&&!v.keyDown)release(v);
    }
    if(mode!=2&&voiceMode==2&&groupLive)for(int g=0;g<groupLimit;++g)if(groups[g].active&&!pool[g*groupSize].keyDown)releaseGroup(g);
    if(state[Unison]>0 && !groupLive)enableGroups();
    if(groupLive){
      int count=std::min(voiceLimit,UnisonCounts[discrete(Unison,state[Unison])]);
      if(count!=groupSize || mode!=voiceMode || previousLimit!=voiceLimit)if(!rebuildGroups(count,mode)){voiceLimit=previousLimit;mode=voiceMode;}
    }
    if(!groupLive && mode!=voiceMode && expandedLive) {
      // Keep the selected sounding voice's oscillator/envelope/filter history.
      // Other voices retire individually; never clear or mute the whole pool.
      if(mode!=2) {
        int wanted=highest(),chosen=-1;
        for(int i=0;i<MemberCapacity;++i)if(pool[i].active && pool[i].gate && pool[i].note==wanted){chosen=i;break;}
        if(chosen>0){std::swap(pool[0],pool[chosen]);if(distortionControl.live())std::swap((*distortionBank)[0],(*distortionBank)[chosen]);}
        if(chosen<0&&wanted){pool[0]={};trigger(pool[0],wanted,velocities[wanted],false,-1);pool[0].audibility=0;}
        for(int i=1;i<MemberCapacity;++i)if(pool[i].active)pool[i].retiring=true;
      } else for(int n=21;n<=96;++n)if(held[n]){
        bool found=false;for(auto &v:pool)if(v.active&&v.gate&&v.note==n){v.retiring=false;found=true;}
        if(!found)for(int i=0;i<voiceLimit;++i)if(!pool[i].active||pool[i].retiring){pool[i]={};trigger(pool[i],n,velocities[n],false,-1);pool[i].audibility=0;break;}
      }
    }
    voiceMode=mode;
    int route=discrete(VcfRoute,state[VcfRoute]);if(route!=filterRoute){dualEverUsed=true;dualControlFrames=2*transitionSamples;}filterRoute=route;dualEverUsed|=route!=0;selectNetwork();
    if(filterRoute||dualControlFrames){bCutoffBase=hzLaw?float(cutoffHzLaw(state[VcfBCutoff])/440):float(physical(21,state[VcfBCutoff]));bNominalBase=float(physical(22,state[VcfBResonance]));bTrackingBase=float(state[VcfBKeytrack]);bTypeKind=discrete(VcfBType,state[VcfBType]);bFilterStages=state[VcfBSlope]>=.5?2:1;}
    requestWidthTargets();
    if(!groupLive && previousLimit!=voiceLimit)for(int i=voiceMode==2?voiceLimit:1;i<MemberCapacity;++i)if(pool[i].active)pool[i].retiring=true;
    std::array<table::Selection,2> previousSelections{sourceSelection[0],sourceSelection[1]};
    for(int o=0;o<2;++o){
      sourceKind[o]=discrete(oscParam(o,0),state[oscParam(o,0)]);selectedTables[o]=nullptr;
      if(sourceKind[o]==1&&rom){int id=discrete(oscParam(o,1),state[oscParam(o,1)]);for(const auto&t:rom->tables)if(t.id==id){selectedTables[o]=&t;break;}}
      if(sourceKind[o]==2&&document){auto&t=document->slots[discrete(oscParam(o,2),state[oscParam(o,2)])];if(t)selectedTables[o]=&t->playback;}
      waveKind[o]=discrete(24+o,state[24+o]);engineKind[o]=state[RasterFirst+o]>=.5?2:state[Engine1+o]>=.5;curveKind[o]=discrete(o?Curve2:Curve1,state[o?Curve2:Curve1]);
      auto&selection=sourceSelection[o];selection.source=sourceKind[o];selection.data=selectedTables[o];selection.owner=sourceKind[o]==2?documentOwner:-1;selection.wave=0;selection.renderer=0;selection.gain=sourceKind[o]==1?2.f:1.f; // One fixed ROM-only playback calibration; canonical data stay untouched.
      selection.sample=table::Sample(discrete(oscParam(o,4),state[oscParam(o,4)]));selection.frame=table::Frame(discrete(oscParam(o,5),state[oscParam(o,5)]));
    }
    // Unrelated note/geometry edits do not change immutable table selections.
    // Preserve pending reader transitions; invalidate only actual selection data.
    if(!sourceSelectionGeneration||sourceSelection[0]!=previousSelections[0]||sourceSelection[1]!=previousSelections[1])
      if(++sourceSelectionGeneration==0)++sourceSelectionGeneration;
    crossMode=discrete(XMode,state[XMode]);reverse=state[XDirection]>=.5;
    mixerKind=discrete(MixerMode,state[MixerMode]);pitchLimit=state[PitchLimit]>=.5;filterKind=discrete(FilterType,state[FilterType]);filterStages=state[28]<.5?1:2;
    eg2Policy=discrete(Eg2Sync,state[Eg2Sync]);eg2Division=discrete(Eg2Rate,state[Eg2Rate]);
    loopKind=discrete(Loop2,state[Loop2]);lfoKind=discrete(26,state[26]);randomKind=discrete(LfoRandom,state[LfoRandom]);phaseKind=discrete(LfoPhase,state[LfoPhase]);
    if(routesDirty) {
      clearDistortionRoutes();
      clearWidthRoutes();
      clearAmpRoutes();
      directDepthRouteCount=0;directDepthRouteMask=0;
      bKeytrackRouteCount=0;
      routeCount=0;routeDestinations=0;lfoRateRouted=false;lfoRouteCount=0;
      for(auto&target:lfoTargets)target.count=0;
      for(int i=0;i<MatrixSlots;++i) {
        int id=matrixId(i),source=effectiveSource(state,i);
        float amount=float(state[id+2]*2-1);
        if(source && amount!=0) {
          int destination=effectiveRouteDestination(routeDestination(state,i),matrixTargets[i]);
          if(destination==AmpVolumeDestination){addAmpRoute(source,state[id+2]*2-1);continue;}
          if(destination==UnisonWidthDestination){
            addWidthRoute(source,state[id+2]*2-1);
            continue;
          }
          if(directLfoDepthDestination(destination)){addDirectDepthRoute(source,destination,amount);continue;}
          if(destination==VcfBKeytrackDestination){
            bKeytrackRoutes[bKeytrackRouteCount++]={amount,uint8_t(source)};
            bKeytrackMayExist=true;
            continue;
          }
          if(distortionDestination(destination)){addDistortionRoute(source,destination,state[id+2]*2-1);continue;}
          if(arpDestination(destination))continue; // global ARP scheduling, not a voice or LFO route
          if(lfoGlobalDestination(destination)){
            auto&target=lfoTargets[lfoTargetIndex(destination)-1];
            target.route[target.count++]={amount,uint8_t(source),uint8_t(lfoTargetBase(destination))};
#ifdef XSYNTH_TEST_EAGER_LFO_ROUTES
            eagerLfoRoutes[lfoRouteCount]={amount,uint8_t(source),uint8_t(destination),0};
#endif
            ++lfoRouteCount;
            continue;
          }
          destination=renderDestination(state,destination);
          const bool continuous=(source>=1&&source<=3)||source>=11;
          const int sumIndex=destination+(continuous?DestinationCount:0);
          activeRoutes[routeCount++]={amount,uint8_t(source),uint8_t(destination),uint8_t(sumIndex)};
          routeDestinations|=uint64_t(1)<<destination;
          if(destination==10)lfoRateRouted=true;
        }
      }
      matrixActive=routeCount!=0;routesDirty=false;
      if(routeDestinations&LfoFeedbackMask)lfoFeedbackEverRouted=lfoFeedbackMayExist=true;
      if(routeDestinations&LfoModifierMask)lfoModifierFeedbackMayExist=true;
    }
    // In FREE, a settled bipolar LFO without a rate/phase/polarity route
    // advances independently of the transport. Feature and feedback tails
    // can change between prepare calls, so lfo() checks those at render time.
    steadyFreeLfos=0;
    if(!lfoRouteCount && !(routeDestinations&(LfoFeedbackMask|LfoModifierMask))){
      for(int l=0;l<4;++l){
        if(state[lfoParam(l,4)]==0 && state[lfoParam(l,5)]==0 &&
           state[lfoParam(l,6)]==0 && state[lfoParam(l,7)]==0)
          steadyFreeLfos|=1u<<l;
      }
    }
    if(ampRouteCount){
      if(volumeChanged){ampNeedsEvaluation=true;ampBaseGainPending=true;}
    }else if(volumeChanged||ampBaseGainPending||ampLevelBits!=NoRoutedAmpLevel){
      // Preserve the authored coefficient calculation, including the host's
      // current rounding when two distinct double edits map to the same float.
      gain=std::pow(p[23],float(1/(2*std::log10(2.))));
      ampBaseGainPending=false;ampLevelBits=NoRoutedAmpLevel;
    }
    for(int l=1;l<4;++l)extraLfoRates[l-1]=float(physical(4,state[lfoParam(l,0)]));
    sampleControl=matrixActive||p[5]!=0||p[6]!=0;for(int l=1;l<4;++l)sampleControl|=state[lfoParam(l,1)]!=0||state[lfoParam(l,2)]!=0;
    filterLfoActive=p[6]!=0;for(int l=1;l<4;++l)filterLfoActive|=state[lfoParam(l,2)]!=0;
    velocitySensitivity[0]=float(state[Velocity1]);velocitySensitivity[1]=float(state[Velocity2]);
    globalXmodOnly=routeCount>0&&routeDestinations==(uint64_t(1)<<6);
    for(int i=0;i<routeCount;++i)globalXmodOnly&=activeRoutes[i].source==1||activeRoutes[i].source>=11;
    constexpr uint64_t positionDestinations=(uint64_t(1)<<42)|(uint64_t(1)<<43);
    globalPositionOnly=routeCount>0&&(routeDestinations&~positionDestinations)==0;
    for(int i=0;i<routeCount;++i)globalPositionOnly&=activeRoutes[i].source==1||activeRoutes[i].source>=11;
    sparseRenderControl=routeCount>0&&(routeDestinations&~uint64_t(15447925722102ull))==0;
    // Parameter edits still take effect on the very next control evaluation.
    if(globalXmodOnly||globalPositionOnly){
      for(auto&v:pool)if(v.active)v.control=0;
      if(topologyTailRemaining)for(auto&v:topologyVoices)if(v.active)v.control=0;
      for(auto&r:retirePool)if(r.count)for(int i=0;i<r.count;++i)r.voices[i].control=0;
    }
    noteSharingSafe=liveNoteSharingSafe=true;sharedDirectionControl=false;sharedDiscreteControls=false;sharedWaveControls=false;
    for(int i=0;i<routeCount;++i){int d=activeRoutes[i].destination;
      // Direction changes share controls, but each member initializes its own
      // oscillator/sync phase bank from the pre-change dominant path.
      if(d==21)sharedDirectionControl=true;
      // Existing outgoing-tail lanes retain their original eligibility. Only
      // live groups use the newly verified direction-transition batching.
      if((d>=18&&d<=27)||d==33||d==37||d==38){
        noteSharingSafe=false; // Keep outgoing retirement/topology eligibility unchanged.
        bool waveChoice=d==18||d==19;
        sharedWaveControls|=waveChoice;
        bool commonDiscrete=waveChoice||d==20||d==22||d==23||d==24||d==27;
#ifdef XSYNTH_DISCRETE_DIAGNOSTICS
        commonDiscrete=commonDiscrete&&discreteModulationEnabled;
#endif
        sharedDiscreteControls|=commonDiscrete;
        // CPU cut 2026-12-05: keytrack, LFO phase and EG curve/loop are leader
        // note state that followers already read from the leader or copy on unshare.
        bool leaderNoteState=d==25||d==26||d==33||d==37||d==38;
        if(d!=21&&!commonDiscrete&&!leaderNoteState)liveNoteSharingSafe=false;
      }
    }
    changed=false;
  }
  struct LfoRuntime {
 float lfoPos=0,randomA=0,randomB=0,lfoFactor=1;
 double lfoPhaseAccumulator=0,previousLfoPhase=0;
 int effectivePhase=-1,effectivePolarity=-1;bool hostAnchor=true;
 SignalBlend<2> polarityMix,phaseMix;
 uint32_t seed=0x4c464f32;
 };
 std::array<LfoRuntime,3> extraLfos{};
 std::array<float,6> lfoValues{};   // LFO 1..4, then Arp Mod A, Arp Mod B (global, set by the plugin)
 std::array<float,3> extraLfoRates{.1f,.1f,.1f};
  // One matrix source for one note, as the per-voice control pass computes it.
  float routeSource(const Voice&v,int source)const{
    float sensitivity0=v.selection[15]<0?velocitySensitivity[0]:v.egVelocity[0],sensitivity1=v.selection[19]<0?velocitySensitivity[1]:v.egVelocity[1];
    switch(source){case 1:return lfoValues[0];case 2:return float(v.eg[0].value*(1-sensitivity0+sensitivity0*v.velocity));
      case 3:return float(v.eg[1].value*(1-sensitivity1+sensitivity1*v.velocity));case 4:return v.velocity;case 5:return (v.note-60)/36.f;
      case 6:return float(state[31]);case 7:return float(state[Pressure]);case 8:return float(state[30]*2-1);case 9:return v.random;case 10:return 1;
      default:return source>=11&&source<=15?lfoValues[source-10]:0;}
  }
  int extraLfoModulation(int index,float&rate,float&phase,float&polarity)const{
    const auto&target=lfoTargets[index-1];
    if(!target.count)return 0;
    int count=0;
    // Voice order and the original matrix-slot order within this LFO both matter.
    for(int i=0;i<renderEnd();++i)if(const auto&v=pool[i];v.active&&!v.retiring){
      const auto&note=v.group>=0&&groups[v.group].noteShared?pool[v.group*groupSize]:v;
      for(int r=0;r<target.count;++r){
        const auto&route=target.route[r];
        const float value=routeSource(note,route.source)*route.amount;
        (route.parameter==10?rate:route.parameter==26?phase:polarity)+=value;
      }
      ++count;
    }
    return count;
  }
 static void nextLfoRandom(float& a,float& b,uint32_t& seed){
   a=b;
   seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
   b=float(seed>>8)*(2.f/16777216.f)-1.f;
 }
 float lfo(int index=0) {
 auto &runtime=extraLfos[index?index-1:0];
 auto &randomSeed=index?runtime.seed:firstLfoSeed;
 auto &lfoPos=index?runtime.lfoPos:this->lfoPos;
 auto &randomA=index?runtime.randomA:this->randomA;auto &randomB=index?runtime.randomB:this->randomB;
 auto &lfoFactor=index?runtime.lfoFactor:this->lfoFactor;
 auto &lfoPhaseAccumulator=index?runtime.lfoPhaseAccumulator:this->lfoPhaseAccumulator;
 auto &previousLfoPhase=index?runtime.previousLfoPhase:this->previousLfoPhase;
 auto &effectivePhase=index?runtime.effectivePhase:this->effectivePhase;
 auto &effectivePolarity=index?runtime.effectivePolarity:this->effectivePolarity;
 auto &hostAnchor=index?runtime.hostAnchor:this->hostAnchor;
 auto &polarityMix=index?runtime.polarityMix:this->polarityMix;
 auto &phaseMix=index?runtime.phaseMix:this->phaseMix;
 int lfoKind=this->lfoKind,randomKind=this->randomKind;
 if(index){auto&kc=lfoKindCache[index];double a=state[lfoParam(index,3)],b=state[lfoParam(index,7)];if(!kc.valid||kc.shapeIn!=a){kc.shapeIn=a;kc.shape=discrete(lfoParam(index,3),a);}if(!kc.valid||kc.randomIn!=b){kc.randomIn=b;kc.random=discrete(lfoParam(index,7),b);}kc.valid=true;lfoKind=kc.shape;randomKind=kc.random;}
 float rateValue=index?extraLfoRates[index-1]:p[4];
    if((steadyFreeLfos&(1u<<index)) && !lfoFeaturesActive &&
       !lfoFeedbackMayExist && !lfoModifierFeedbackMayExist &&
       effectivePhase==0 && effectivePolarity==0 && !phaseMix.remaining && !polarityMix.remaining
#ifdef XSYNTH_TEST_EAGER_LFO_ROUTES
       && !useEagerLfoRoutes
#endif
       ){
#ifdef XSYNTH_TEST_EAGER_LFO_ROUTES
      ++steadyFreeLfoSamples;
#endif
      lfoFactor=1.f;
      const float previous=lfoPos;
      lfoPhaseAccumulator+=std::min(double(rateValue),1000.)/sr;
      lfoPos=float(lfoPhaseAccumulator-std::floor(lfoPhaseAccumulator));
      if(lfoPos<previous)nextLfoRandom(randomA,randomB,randomSeed);
      const float value=raw(lfoPos,lfoKind,.25f);
      // Keep the original weighted polarity expression, including signed zero.
      return value*polarityMix.weights[0]+(value+1)*.5f*polarityMix.weights[1];
    }
    auto valueFor=[&](int field){return field<4?effectiveLfoFeature(index,field):state[lfoParam(index,field)];};
    float previous=lfoPos;
    double duration=divisionBeats(valueFor(8));
    float rateMod=0,phaseMod=0,polarityMod=0;int count=0;
    if(!index){
      if(routeDestinations&LfoFeedbackMask){
        for(int i=0;i<renderEnd();++i)if(auto&v=pool[i];v.active&&!v.retiring){const auto&note=v.group>=0&&groups[v.group].noteShared?pool[v.group*groupSize]:v;rateMod+=note.mod[10];phaseMod+=note.mod[26];polarityMod+=note.mod[27];++count;}
      }else if(lfoFeedbackMayExist){
        // A removed route may still have a pending step tail. Skip the scan
        // only after all original averaging inputs and pending bits are zero.
        bool pendingFeedback=false;
        for(int i=0;i<renderEnd();++i)if(auto&v=pool[i];v.active&&!v.retiring){
          const auto&note=v.group>=0&&groups[v.group].noteShared?pool[v.group*groupSize]:v;
          rateMod+=note.mod[10];phaseMod+=note.mod[26];polarityMod+=note.mod[27];++count;
          uint32_t a,b,c;std::memcpy(&a,&note.mod[10],4);std::memcpy(&b,&note.mod[26],4);std::memcpy(&c,&note.mod[27],4);
          pendingFeedback|=(note.controlDestinations&LfoFeedbackMask)!=0||((a|b|c)&0x7fffffffu)!=0;
        }
        lfoFeedbackMayExist=pendingFeedback;
      }
    }
    if(index){
#ifdef XSYNTH_TEST_EAGER_LFO_ROUTES
      if(useEagerLfoRoutes)count=eagerLfoModulation(index,rateMod,phaseMod,polarityMod);
      else
#endif
      count=extraLfoModulation(index,rateMod,phaseMod,polarityMod);
      if(count){rateMod=std::clamp(rateMod/count,-4.f,4.f)*count;phaseMod=std::clamp(phaseMod/count,-4.f,4.f)*count;polarityMod=std::clamp(polarityMod/count,-4.f,4.f)*count;}
    }
    if(count){rateMod/=count;phaseMod/=count;polarityMod/=count;}
    lfoFactor=rateMod!=0?std::exp2(std::clamp(rateMod,-4.f,4.f)*4):1.f;
    int phase=lfoSettings[index].cycles?1:stableChoice(float(valueFor(5))+phaseMod,2,effectivePhase);
    int polarity=stableChoice(float(valueFor(6))+polarityMod,1,effectivePolarity);
    bool phaseEdit=effectivePhase>=0&&phase!=effectivePhase;
    if(phase!=effectivePhase){effectivePhase=phase;hostAnchor=true;}
    effectivePolarity=polarity;polarityMix.select(polarity,transitionSamples);polarityMix.advance();
    double rate=valueFor(4)<.5?rateValue:(tempoValid?tempo/(60*duration):0.);
    bool host=phase==2&&beatValid&&tempoValid;
    if(host && hostAnchor){
      if(phaseEdit){previousLfoPhase=lfoPhaseAccumulator;phaseMix.reset(0);phaseMix.select(1,transitionSamples);}
      double cycles=valueFor(4)>=.5?beat/duration:beat*60/tempo*rateValue;
      lfoPhaseAccumulator=cycles;hostAnchor=false;
    } else if((!host||playing)&&(!lfoSettings[index].cycles||(lfoMotionState[index].fired&&lfoMotionState[index].travel<lfoSettings[index].cycles-1.e-10)))lfoPhaseAccumulator+=std::min(rate*lfoFactor,1000.)/sr;
    // Accumulate frequency, never multiply absolute song position by changing
    // modulation. Double precision prevents slow-rate phase quantization.
    double cycles=lfoPhaseAccumulator;
    lfoPos=float(cycles-std::floor(cycles));
    if(randomKind && host){
      auto hash=[](uint32_t x){x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;return float(x>>8)*(2.f/16777216.f)-1.f;};
      uint32_t cycle=uint32_t(int64_t(std::floor(std::clamp(cycles,-1.e12,1.e12))));
      randomA=hash(cycle+uint32_t(index)*0x9e3779b9u);randomB=hash(cycle+1+uint32_t(index)*0x9e3779b9u);
    } else if(lfoPos<previous)nextLfoRandom(randomA,randomB,randomSeed);
    auto motion=lfoSettings[index];auto &motionState=lfoMotionState[index];
    if((routeDestinations&(uint64_t(0xf)<<(LfoModifierDestinationFirst+index*4)))||lfoModifierFeedbackMayExist){
      double delay=valueFor(0),fade=valueFor(1);auto&tc=lfoTimeCache[index];if(!tc.valid||tc.delayIn!=delay||tc.fadeIn!=fade||tc.sync!=motion.sync||tc.sr!=sr){tc.delayOut=motion.sync?lfoTimeBeats(delay):std::round(lfoTime(delay,0)*sr);tc.fadeOut=motion.sync?lfoTimeBeats(fade):std::round(lfoTime(fade,1)*sr);tc.delayIn=delay;tc.fadeIn=fade;tc.sync=motion.sync;tc.sr=sr;tc.valid=true;}motion.delay=tc.delayOut;motion.fade=tc.fadeOut;motion.skew=valueFor(2);double start=valueFor(3);motion.start=start==1?0:start;
      motion.enabled=motion.delay!=0||motion.fade!=0||motion.skew!=.5||motion.start!=0||motion.cycles!=0;
    }
    bool motionActive=lfoFeaturesActive||(routeDestinations&LfoModifierMask)||lfoModifierFeedbackMayExist;float shapePos=motionActive&&motion.skew!=.5?lfoMotion::warp(lfoPos,motion.skew):lfoPos;
    float value=randomKind==1?randomA:randomKind==2?randomA+(randomB-randomA)*shapePos*shapePos*(3-2*shapePos):raw(shapePos,lfoKind,.25f);
    if(phaseMix.remaining){
      previousLfoPhase+=std::min(rate*lfoFactor,1000.)/sr;
      // Only phase-mode edits crossfade signals; ordinary continuous modulation
      // remains sample-clocked without added smoothing/timing lag.
      float previousValue=randomKind?value:raw(motionActive&&motion.skew!=.5?lfoMotion::warp(float(previousLfoPhase-std::floor(previousLfoPhase)),motion.skew):float(previousLfoPhase-std::floor(previousLfoPhase)),lfoKind,.25f);
      value=phaseMix.weights[0]*previousValue+phaseMix.weights[1]*value;phaseMix.advance();
    }
    float output=value*polarityMix.weights[0]+(value+1)*.5f*polarityMix.weights[1];
    if(motionActive&&motion.enabled){
      float gain=lfoMotion::gain(motion,motionState);
      if(motion.cycles){if(!motionState.fired||motionState.travel>=motion.cycles-1.e-10)gain=0;else motionState.travel+=rate*lfoFactor/sr;}
      if(motion.delay||motion.fade){if(motion.sync){if(!host||playing)motionState.beatAge+=motion.beatStep;}else ++motionState.age;}
      output*=gain;
    }
    return output;
  }
  // EG sustain as a matrix destination (46 EG1, 47 EG2), derived from the
  // control-rate modulation state instead of stored per voice.
  bool sustainRouted(const Voice&v,int index)const{return ((v.controlDestinations|routeDestinations)>>(46+index))&1;}
  float sustainLevel(const Voice&v,int index)const{return std::clamp(float(state[index?17:11])+v.mod[46+index],0.f,1.f);}
  float envelopeLegacy(Voice &v,int index,int forcedLoop=-1) {
    auto &e=v.eg[index]; int offset=index?15:9;
    int curve=v.selection[index?19:15]<0?curveKind[index]:v.envCurve[index];
    int loop=forcedLoop>=0?forcedLoop:v.selection[20]<0?loopKind:v.egLoop;
    double coefficient=std::clamp(v.envelopeRate[index][e.stage],0.f,1.f);
    float target=e.stage==0?1:e.stage==1?(sustainRouted(v,index)?sustainLevel(v,index):p[offset+2]):0;
    // Appended attack shapes use the normalized progress timing of LINEAR/EASE.
    int shape=attackShapeKind[index];
    if(shape!=v.shapeUsed[index]){v.shapeUsed[index]=int8_t(shape);if(e.stage==0){e.start=e.value;e.progress=0;}}
    if(e.stage!=0)shape=0;
    // EXP: once decay has reached a matrix-modulated sustain, follow it through a
    // 2 ms smoother instead of the decay time constant.
    if(curve==1&&!shape&&e.stage==1&&e.progress>=1&&sustainRouted(v,index))coefficient=std::max(coefficient,1/(.002*double(sr)));
    if(curve==1&&!shape){e.value=coefficient*target+(1-coefficient)*e.value;
      if(e.stage==1&&e.progress<1&&eg2::expDone(e.value,e.start,target,1))e.progress=1;}
    else {
      e.progress=std::min(1.,e.progress+coefficient/4.60517);
      double t=shape?eg2::attackShape(shape,e.progress):curve==2?e.progress*(2-e.progress):e.progress;
      e.value=e.start+(target-e.start)*t;
    }
    bool done=curve==1&&!shape?std::abs(e.value-target)<(e.stage==0?.01f:1.e-5f):e.progress>=1;
    // Looping EG2 segments finish at 1% of their distance, matching the time readouts.
    if(!done&&curve==1&&index==1&&v.gate&&loop&&(e.stage==1||e.stage==2))done=eg2::expDone(e.value,e.start,target,e.stage);
    if(done) {
      if(e.stage==0) { e.stage=1; e.start=e.value; e.progress=0; }
      else if(index==1 && v.gate && loop && (e.stage==1 || e.stage==2)) {
        e.stage=e.stage==1 && loop==2?2:0;
        e.start=e.value; e.progress=0;
      }
    }
    if(std::abs(e.value)<1.e-20)e.value=0;
    float sensitivity=v.selection[index?19:15]<0?velocitySensitivity[index]:v.egVelocity[index];
    return float(e.value*(1-sensitivity+sensitivity*v.velocity));
  }
  // Offline bake FREEZE (wavetable design §5.2): while set, envelopes, LFOs and glide hold their
  // current values. Off (false) everywhere except the private bake engine.
  float envelope(Voice&v,int index){if(freeze)return v.frozenEnvelope[index];return v.frozenEnvelope[index]=advanceEnvelope(v,index);}
  float advanceEnvelope(Voice&v,int index){
    XS_DISCRETE_COUNT(1,1);
    if(index==1){int loop=v.selection[20]<0?loopKind:v.egLoop;
      if(eg2Policy&&loop){int curve=v.selection[19]<0?curveKind[1]:v.envCurve[1];
        v.syncedEg2.next(v.eg[1],v.envelopeRate[1],curve,sustainRouted(v,1)?sustainLevel(v,1):p[17],loop,eg2Policy,eg2Division,eg2Tempo,sr,v.gate,[&]{envelopeLegacy(v,1,0);},attackShapeKind[1]);
        float sensitivity=v.selection[19]<0?velocitySensitivity[1]:v.egVelocity[1];return float(v.eg[1].value*(1-sensitivity+sensitivity*v.velocity));}
      if(v.syncedEg2.mode)v.syncedEg2.leave(v.eg[1]);
    }
    return envelopeLegacy(v,index);
  }
  // Glide moves along log pitch like analog portamento (phaos 2026-12-06): up and down slides
  // take the same time. Snaps to the target within 0.002 cents so the steady state is exact.
  static float glideStep(float hz,float target,float rate){if(hz==target||!(hz>0))return target;
    float next=hz+hz*std::expm1(rate*std::log(target/hz));return std::abs(next-target)<=target*1.e-6f?target:next;}
  // Match the voice matrix's polarities and eight-sample stepped-source ramp.
  // The workers read LFO/ARP values from this sample's frozen frame.
  bool advanceBKeytrack(Voice&v,float lfoSample){
    auto& motion=v.dual.keytrack;
    if(!bKeytrackRouteCount&&!motion.active())return false;
    float continuous=0,stepped=0;
    for(int i=0;i<bKeytrackRouteCount;++i){
      const auto& route=bKeytrackRoutes[i];
      const int source=route.source;
      const float signal=frameRouteSource(v,source,lfoSample);
      if((source>=1&&source<=3)||source>=11)continuous+=signal*route.amount;
      else stepped+=signal*route.amount;
    }
    return motion.advance(continuous,stepped);
  }
  float effectiveBKeytrack(const Voice&v)const{
    const float offset=v.dual.keytrack.offset;
    return offset==0?bTrackingBase:std::clamp(bTrackingBase+offset,0.f,1.f);
  }
  bool filterBControlActive(const Voice&v)const{return filterRoute||XS_DUALFRAMES(v);}
  void refreshDirectFilter(Voice&v,float lfoSample){
    updateFilterControl(v,lfoSample,v.mod.data(),routeSource(v,2),routeSource(v,3));
  }
  void control(Voice&v,float lfoSample,bool directFilter=false){
    // Filter A alone has no B coefficient or keytrack state to advance.
    if(!filterBControlActive(v)){controlBase(v,lfoSample,directFilter);return;}
    if(bKeytrackMayExist)advanceBKeytrack(v,lfoSample);
    controlBase(v,lfoSample,directFilter);
    secondaryControl(v,bKeytrackMayExist?effectiveBKeytrack(v):bTrackingBase);
  }
  // CPU cut 2026-12-04: with matrix routes active the full control evaluation
  // runs on the existing eight-sample ticks only; between ticks every routed
  // destination moves linearly toward the value computed at the tick. Pitch,
  // envelope-rate and filter coefficients use their existing eight-sample
  // linear steps. Step tails, first samples, route removal and prepare
  // generation changes keep the per-sample evaluation.
#ifndef XSYNTH_CONTROL_RATE_DEFAULT
#define XSYNTH_CONTROL_RATE_DEFAULT false
#endif
  bool controlRateMatrix=XSYNTH_CONTROL_RATE_DEFAULT;
  void controlTick(Voice&v){
    const bool directFilter=(directDepthRouteCount||v.depthPending)&&advanceDirectDepths(v,XS_LFO0(v));
    if(v.control==0||v.modSmoothing){control(v,XS_LFO0(v),directFilter);return;}
    if(sampleControl){
      if(!(controlRateMatrix&&matrixActive&&!v.firstSample&&v.choicesGeneration==choicesGeneration&&v.controlDestinations==routeDestinations)){
        control(v,XS_LFO0(v),directFilter);return;
      }
      uint64_t bits=routeDestinations;
      while(bits){
#if defined(_MSC_VER)
        unsigned long i;_BitScanForward64(&i,bits);
#else
        int i=__builtin_ctzll(bits);
#endif
        bits&=bits-1;v.mod[i]+=v.modStep[i];}
    }
    // Only a changed filter depth requires A's sample-rate direct LFO law between ticks.
    // Pitch reads its effective depth directly in the oscillator renderers.
    if(directFilter)refreshDirectFilter(v,XS_LFO0(v));
    if((bKeytrackMayExist||(directFilter&&bFollow))&&filterBControlActive(v)){
      const bool trackingChanged=bKeytrackMayExist&&advanceBKeytrack(v,XS_LFO0(v));
      if(trackingChanged||(directFilter&&bFollow))secondaryControl(v,bKeytrackMayExist?effectiveBKeytrack(v):bTrackingBase);
    }
  }
  void controlBase(Voice &v,float lfoSample,bool directFilter=false) {
    XS_DISCRETE_COUNT(0,1);
    // Global table-position routes require sample-rate position evaluation, but do not
    // change waveform/engine choices, curves or envelope coefficients. Keep
    // the full evaluation on the existing eight-sample ticks and after every
    // prepare(), including parameter edits and route changes. Never lower the
    // modulation cadence to obtain the saving.
    if(globalPositionOnly&&v.control&&!v.modSmoothing&&v.controlDestinations==routeDestinations){
      float position[2]{};
      for(int i=0;i<routeCount;++i){const auto&r=activeRoutes[i];position[r.destination-42]+=(r.source==1?lfoSample:XS_LFOV(v,r.source-10))*r.amount;}
      for(int o=0;o<2;++o)v.mod[42+o]=std::clamp(position[o],-4.f,4.f);
      float s0=v.selection[15]<0?velocitySensitivity[0]:v.egVelocity[0],s1=v.selection[19]<0?velocitySensitivity[1]:v.egVelocity[1];
      if(!filterLfoActive&&!directFilter&&v.egFilter[0]==0&&v.egFilter[1]==0&&v.hz==v.targetHz&&v.cachedCutoff>=0)updateFilterSteps(v,v.cachedCutoff,0);
      else updateFilterControl(v,lfoSample,v.mod.data(),float(v.eg[0].value*(1-s0+s0*v.velocity)),float(v.eg[1].value*(1-s1+s1*v.velocity)));
      return;
    }
    // A global LFO->XMOD-only route changes a render-time scalar, not the
    // oscillator choices, ADSR coefficients or filter destinations. Between
    // full control ticks preserve those cached values, while updating PM/FM
    // and the original filter-coefficient recursion at the original cadence.
    if(globalXmodOnly&&v.control&&!v.modSmoothing&&v.controlDestinations==(uint64_t(1)<<6)){
      float value=0;for(int i=0;i<routeCount;++i){const auto&r=activeRoutes[i];value+=(r.source==1?lfoSample:XS_LFOV(v,r.source-10))*r.amount;}
      v.mod[6]=std::clamp(value,-4.f,4.f);
      float s0=v.selection[15]<0?velocitySensitivity[0]:v.egVelocity[0],s1=v.selection[19]<0?velocitySensitivity[1]:v.egVelocity[1];
      if(!filterLfoActive&&!directFilter&&v.egFilter[0]==0&&v.egFilter[1]==0&&v.hz==v.targetHz&&v.cachedCutoff>=0)updateFilterSteps(v,v.cachedCutoff,0);
      else updateFilterControl(v,lfoSample,v.mod.data(),float(v.eg[0].value*(1-s0+s0*v.velocity)),float(v.eg[1].value*(1-s1+s1*v.velocity)));
      return;
    }
    // With no routes or pending tails, the selectors and control targets stay
    // fixed until prepare(). Keep grouped and departing unison voices on the
    // full tick. Ordinary voices still renew their eight-sample interpolation.
    bool reuseUnroutedTick=!groupLive&&v.group<0;
#ifdef XSYNTH_TEST_EAGER_STATIC_CHOICES
    reuseUnroutedTick&=!eagerStaticChoices;
#endif
    if(routeCount==0&&v.controlDestinations==0&&(v.control||reuseUnroutedTick)&&!v.firstSample&&v.choicesGeneration==choicesGeneration){
      static constexpr std::array<float,DestinationCount> none{};
      v.modSmoothing=false;
      if(!v.control)updatePitchAndEnvelopeSteps<false>(v,none.data(),false);
      float s0=v.selection[15]<0?velocitySensitivity[0]:v.egVelocity[0],s1=v.selection[19]<0?velocitySensitivity[1]:v.egVelocity[1];
      updateFilterControl(v,lfoSample,none.data(),float(v.eg[0].value*(1-s0+s0*v.velocity)),float(v.eg[1].value*(1-s1+s1*v.velocity)));
      return;
    }
    // The lower half receives stepped sources, then the combined values.
    // The upper half receives continuous sources. Compilation selected each
    // slot's exact index; additions still run in the original slot order.
    std::array<float,2*DestinationCount> destinations{};
    float sensitivity0=v.selection[15]<0?velocitySensitivity[0]:v.egVelocity[0];
    float sensitivity1=v.selection[19]<0?velocitySensitivity[1]:v.egVelocity[1];
    const float source[]={0,lfoSample,float(v.eg[0].value*(1-sensitivity0+sensitivity0*v.velocity)),
      float(v.eg[1].value*(1-sensitivity1+sensitivity1*v.velocity)),v.velocity,(v.note-60)/36.f,
      float(state[31]),float(state[Pressure]),float(state[30]*2-1),v.random,1,XS_LFOV(v,1),XS_LFOV(v,2),XS_LFOV(v,3),XS_LFOV(v,4),XS_LFOV(v,5)};
#ifdef XSYNTH_TEST_EAGER_VOICE_SUMS
    if(useEagerVoiceSums)eagerVoiceSums(destinations,source);
    else
#endif
    for(int i=0;i<routeCount;++i) {
      const auto &route=activeRoutes[i];
      destinations[route.sumIndex]+=source[route.source]*route.amount;
    }
    v.modSmoothing=false;
    // Removed routes retain their original eight-sample step tails. Each
    // destination is independent here; route summation above stays ordered.
    uint64_t pending=v.controlDestinations|routeDestinations;const uint64_t choiceInputs=pending;
    v.controlDestinations=routeDestinations;
    while(pending){
      int i=0;
#if defined(_MSC_VER)
      unsigned long bitIndex;_BitScanForward64(&bitIndex,pending);i=int(bitIndex);
#else
      i=__builtin_ctzll(pending);
#endif
      pending&=pending-1;
      if(destinations[i]!=v.stepTarget[i]){
        v.stepTarget[i]=destinations[i];v.stepRemaining[i]=8;v.stepDelta[i]=(destinations[i]-v.stepValue[i])*.125f;
      }
      if(v.stepRemaining[i]){
        v.stepValue[i]+=v.stepDelta[i];
        if(--v.stepRemaining[i]){
          // Active destinations already have their bit. A removed route has
          // a zero target, and its last step snaps the value back to zero.
          v.modSmoothing=true;v.controlDestinations|=uint64_t(1)<<i;
        }else v.stepValue[i]=v.stepTarget[i];
      }
      destinations[i]=std::clamp(destinations[DestinationCount+i]+v.stepValue[i],-4.f,4.f);
      if(!controlRateMatrix)v.mod[i]=destinations[i];
    }
#ifdef XSYNTH_TEST_EAGER_VOICE_SUMS
    if(useEagerVoiceSums)eagerVoiceTails(v,choiceInputs);
#endif
    const bool ramp=controlRateMatrix&&matrixActive&&v.control==0&&!v.firstSample&&!v.modSmoothing&&v.controlDestinations==routeDestinations;
    if(controlRateMatrix){uint64_t bits=choiceInputs;
      while(bits){
#if defined(_MSC_VER)
        unsigned long i;_BitScanForward64(&i,bits);
#else
        int i=__builtin_ctzll(bits);
#endif
        bits&=bits-1;
        if(ramp){v.modStep[i]=(destinations[i]-v.mod[i])*.125f;v.mod[i]+=v.modStep[i];}else{v.mod[i]=destinations[i];v.modStep[i]=0;}}
    }
    auto n=[&](int id,int destination){return std::clamp(float(state[id])+destinations[destination],0.f,1.f);};
    // Retain the original ordered routing/step tails
    // above, and sample-rate Direction/filter/EG-depth updates below. Cached
    // waveform/mode/curve and unmodulated rate calculations remain valid
    // between full ticks while the prepare generation is unchanged.
    if(sparseRenderControl&&sampleControl&&v.control&&!v.firstSample&&v.choicesGeneration==choicesGeneration&&(choiceInputs&~uint64_t(15447925722102ull))==0){
      v.selection[3]=int8_t(stableChoice(n(XDirection,21),stepsFor(XDirection),v.selection[3]));
      int topology=v.selection[3]*2+(state[27]>=.5);
      if(topology!=v.topology.target){int dominant=0;for(int t=1;t<4;++t)if(v.topology.weights[t]>v.topology.weights[dominant])dominant=t;
        v.topologyPhase[topology]=v.topology.target<0?std::array<float,2>{v.phase[0],v.phase[1]}:v.topologyPhase[dominant];
      seedPulsePath(v,topology,dominant);
        v.topologyWrapped[topology]=v.topology.target<0?v.masterWrapped:v.topologyWrapped[dominant];}
      v.topology.select(topology,transitionSamples);
      for(int o=0;o<2;++o){v.egPitch[o]=n(o?19:13,o?34:30);v.egFilter[o]=destinations[o?35:31]==0?p[o?20:14]:50*n(o?20:14,o?35:31);}
      updateFilterControl(v,lfoSample,destinations.data(),source[2],source[3]);return;
    }
    // Destination identities/step counts are static, not per-voice controls.
    static constexpr auto choices=[] {
      std::array<std::array<int,3>,12> result{};int count=0;
      for(int i=0;i<23;++i){int id=DestinationParams[18+i],steps=stepsFor(id);
        if(steps)result[count++]={i,id,steps};}
      return result;
    }();
    static constexpr auto choiceLookup=[] {
      std::array<std::array<int,3>,DestinationCount> result{};
      for(const auto&choice:choices)result[18+choice[0]]=choice;
      return result;
    }();
    static constexpr uint64_t choiceMask=[] {uint64_t result=0;for(const auto&choice:choices)result|=uint64_t(1)<<(18+choice[0]);return result;}();
    // Only routed selectors can change within a prepare generation. Include
    // the prior mask so a removed selector still receives its final step.
    const uint64_t changingChoices=choiceInputs&choiceMask;
    bool routedTick=v.control==0&&changingChoices!=0;
#ifdef XSYNTH_TEST_EAGER_STATIC_CHOICES
    routedTick|=v.control==0&&eagerStaticChoices;
#endif
    if(v.choicesGeneration!=choicesGeneration||routedTick||v.firstSample){
      v.choicesGeneration=choicesGeneration;
      for(const auto&choice:choices){int i=choice[0];v.selection[i]=int8_t(stableChoice(n(choice[1],18+i),choice[2],v.selection[i]));}
    }else{
      // Only constant, already-evaluated inputs are omitted. Active routes and
      // their final removed-route tail sample retain the original cadence.
      uint64_t changing=changingChoices;
      while(changing){int destination=0;
#if defined(_MSC_VER)
        unsigned long bitIndex;_BitScanForward64(&bitIndex,changing);destination=int(bitIndex);
#else
        destination=__builtin_ctzll(changing);
#endif
        changing&=changing-1;
        const auto&choice=choiceLookup[destination];int i=choice[0];
        v.selection[i]=int8_t(stableChoice(n(choice[1],destination),choice[2],v.selection[i]));
      }
    }
    for(int o=0;o<2;++o){
      v.waves[o].select(v.selection[o],transitionSamples);
      v.engines[o].select(engineKind[o],transitionSamples);
      int curve=v.selection[o?19:15];
      if(curve!=v.envCurve[o]){auto &e=v.eg[o];e.start=e.value;e.progress=0;v.envCurve[o]=curve;}
      v.egVelocity[o]=n(o?Velocity2:Velocity1,o?36:32);
      v.egPitch[o]=n(o?19:13,o?34:30);
      v.egFilter[o]=destinations[o?35:31]==0?p[o?20:14]:50*n(o?20:14,o?35:31);
    }
    v.cross.select(v.selection[2],transitionSamples);
    int topology=v.selection[3]*2+(state[27]>=.5);
    if(topology!=v.topology.target){
      int dominant=0;for(int t=1;t<4;++t)if(v.topology.weights[t]>v.topology.weights[dominant])dominant=t;
      v.topologyPhase[topology]=v.topology.target<0?std::array<float,2>{v.phase[0],v.phase[1]}:v.topologyPhase[dominant];
      seedPulsePath(v,topology,dominant);
      v.topologyWrapped[topology]=v.topology.target<0?v.masterWrapped:v.topologyWrapped[dominant];
    }
    v.topology.select(topology,transitionSamples);
    v.mix.select(v.selection[4],transitionSamples);
    v.types.select(v.selection[5],transitionSamples);
    v.slope.select(v.selection[6],transitionSamples);
    v.egLoop=v.selection[20];v.tracking=n(Keytrack,25);
    v.lfoPitch=n(5,28);v.lfoFilter=n(6,29);
    v.tune=destinations[40]==0?1.f:std::exp2((n(MasterTune,40)-float(state[MasterTune]))/6.f);
    float glide=destinations[39]==0?p[8]:float(physical(8,n(8,39)));
    v.glideRate=destinations[39]==0?glideCoefficient:glide>=1?1:float(-std::expm1(std::log1p(-glide)*44100/(256*sr)));
    updatePitchAndEnvelopeSteps<true>(v,destinations.data(),ramp);
    updateFilterControl(v,lfoSample,destinations.data(),source[2],source[3]);
  }
  template<bool Routed>
  void updatePitchAndEnvelopeSteps(Voice&v,const float*destinations,bool ramp){
    for(int e=0;e<2;++e){
      float modulation=Routed?destinations[e?3:0]:0.f;
      float ratio=tuneBend*p[e?2:0]*(modulation!=0?std::exp2(modulation*4):1.f)*v.tune;
      // Matrix pitch can stack to +/-16 octaves. Optional (default off, phaos likes the
      // aliasing): keep the oscillator below 0.45 x sample rate.
      if(pitchLimit)ratio=std::min(ratio,.45f*sr/std::max(v.targetHz,1.f));
      if(sampleControl&&!ramp){v.pitchRatio[e]=ratio;v.pitchStep[e]=0;}else v.pitchStep[e]=(ratio-v.pitchRatio[e])*.125f;
      for(int j=0;j<3;++j){float amount=Routed?destinations[(e?15:12)+j]:0.f;
        float rate=std::clamp(baseRates[e][j]*(amount!=0?std::exp2(-4*amount):1.f),0.f,1.f);
        if(sampleControl&&!ramp){v.envelopeRate[e][j]=rate;v.envelopeStep[e][j]=0;}else v.envelopeStep[e][j]=(rate-v.envelopeRate[e][j])*.125f;
      }
    }
  }
  void updateFilterControl(Voice&v,float lfoSample,const float*destinations,float envSource1,float envSource2){
    float hz=v.hz*tuneBend*v.tune;
    float tracked=v.tracking==1?hz:v.tracking==0?440:440*std::pow(std::max(.01f,hz/440),v.tracking);
    const float filterLfo=addDirectLfoDepths<2>(v,lfoSample*v.lfoFilter*std::max(0.f,1+destinations[11]));
    float cutoff;
    if(!hzLaw){
      cutoff=tracked*(p[21]+v.egFilter[0]*envSource1+v.egFilter[1]*envSource2)*
      std::max(0.f,1+filterLfo)*(destinations[8]!=0?std::exp2(destinations[8]*4):1.f);
      if(bFollow){v.followAdd=v.egFilter[0]*envSource1+v.egFilter[1]*envSource2;v.followMul=std::max(0.f,1+filterLfo);}
    }else{
      // HZ law: envelope and LFO move the cutoff in octaves (EG depth 50 = +8 oct,
      // LFO depth 1 = +/-4 oct, same scale as the matrix route). The mod wheel no longer closes the filter by itself (phaos 2026-12-06): it only does what the matrix or MORPH routes.
      v.followAdd=0;v.followMul=std::exp2(.16f*(v.egFilter[0]*envSource1+v.egFilter[1]*envSource2)+4*filterLfo);
      cutoff=tracked*cutoffBaseA*v.followMul*(destinations[8]!=0?std::exp2(destinations[8]*4):1.f);
    }
    cutoff=std::clamp(cutoff,0.f,.49f*sr);
    updateFilterSteps(v,cutoff,destinations[9]);
  }
  void updateFilterSteps(Voice&v,float cutoff,float resonanceMod){
    float damping=std::clamp(p[22]-resonanceMod*1.5f,.005f,2.f);
    int type=v.types.target<0?filterKind:v.types.target;
    int stages=(v.slope.target<0?filterStages:v.slope.target+1);
    bool lawChanged=damping!=v.cachedDamping||type!=v.cachedFilterType||stages!=v.cachedFilterStages;
    if(lawChanged)v.cachedCalibration=highcut::productionRatio(damping,type,stages);
    if(cutoff!=v.cachedCutoff||lawChanged){
      v.cachedCutoff=cutoff;v.cachedDamping=damping;v.cachedFilterType=type;v.cachedFilterStages=stages;
      float g=highcut::coefficient(cutoff,sr);
      v.cachedHighCoefficient=type==0?g/v.cachedCalibration:type==1?g*v.cachedCalibration:g;
    }
    v.highStep=(v.cachedHighCoefficient-v.highG)*.125f;
    v.dampingStep=(highcut::resonanceDamping(damping)-v.damping)*.125f;
    v.resonanceStep=(highcut::resonanceStrength(damping)-v.resonanceStrength)*.125f;
  }

  float filter(Voice &v,float input,const Voice*shared=nullptr) {
    const Voice&coefficient=shared?*shared:v;
    if(v.types.target<0)v.types.reset(filterKind);
    if(v.slope.target<0)v.slope.reset(filterStages-1);
    // CPU cut 2026-12-05: a shared follower uses the leader's type/slope blend,
    // which equals its own unshared blend (same note-level inputs each sample).
    const auto&types=coefficient.types.target<0?v.types:coefficient.types;
    const auto&slope=coefficient.slope.target<0?v.slope:coefficient.slope;
    int stages=slope.remaining?2:slope.target+1;
    float highInput=input;
    float highFirst=0;
    double alpha=coefficient.resonanceStrength>0?highcut::radialAlpha(coefficient.highG,coefficient.resonanceStrength):0;
    for(int i=0;i<stages;++i){float outputs[4]{};
      float damping=coefficient.damping;
      if(coefficient.resonanceStrength>0&&i==0&&stages==2){float firstWeight=slope.remaining?slope.weights[0]:0;damping=std::max(.005f,damping)*(1-firstWeight)+damping*firstWeight;}
      highcut::stage(highInput,coefficient.highG,damping,v.highFilter+2*i,outputs);
      if(alpha>0)highcut::radialState(v.highFilter+2*i,alpha);highInput=0;
      if(!types.remaining)highInput=outputs[types.target];else for(int j=0;j<4;++j)highInput+=outputs[j]*types.weights[j];if(i==0)highFirst=highInput;}
    float highPath=slope.remaining?highFirst*slope.weights[0]+highInput*slope.weights[1]:highInput;
    return highPath;
  }

  // Tail stopping: a released member ends early once its amplitude envelope
  // (EG1, release only falls toward 0 and has no loop) is below -80 dB and
  // its own output has stayed below -100 dBFS for 2048 samples (43 ms at
  // 48 kHz, longer than half a period of anything at or above 12 Hz).
  // Only main-pool, non-retiring members outside a topology hand-off.
  static constexpr float tailEnvelope=1.e-4f,tailLevel=1.e-5f;
  static constexpr int tailHold=2048;
  bool tailStopping=true;
  void tailCheck(Voice&v,float weighted,const Voice&note){
    if(!tailStopping||v.gate||v.retiring||topologyTailRemaining||&v<pool.data()||&v>=pool.data()+MemberCapacity){v.quiet=0;return;}
    if(note.eg[0].stage==2&&note.eg[0].value<tailEnvelope&&std::abs(weighted)<tailLevel){if(v.quiet<tailHold)++v.quiet;}else v.quiet=0;
    if(v.quiet>=tailHold&&!(v.group>=0&&groups[v.group].noteShared))v={};
  }
  bool groupQuiet(int g)const{if(!tailStopping)return false;bool any=false;
    for(int m=0;m<groupSize;++m){const auto&v=pool[g*groupSize+m];if(!v.active)continue;if(v.quiet<tailHold)return false;any=true;}return any;}
  struct PreparedVoice {float input=0,env1=0;};
  // RING, AM and XOR create DC (e.g. XOR of in-phase VCOs is a constant). A 5 Hz
  // one-pole high-pass after the mixer removes it in those modes only; other modes
  // bypass it bit-exactly and keep the state primed so a mode change does not click.
  float dcPole=.99935f;
  // XOR output follows the louder VCO level (VCO1/VCO2 Level matrix destinations).
  static float xorLevel(const Voice&note){return std::max(std::clamp(1+note.mod[2],0.f,2.f),std::clamp(1+note.mod[5],0.f,2.f));}
  static bool dcMix(const Voice&note){return note.mix.remaining||(note.mix.target>=2&&note.mix.target<=4);}
  float dcBlock(Voice&v,float x)const{float y=x-v.dcX+dcPole*v.dcY;v.dcX=x;v.dcY=y;return y;}
  static void dcBypass(Voice&v,float x){v.dcX=x;v.dcY=0;}
  // A released voice may also end once its envelope is below 1e-4 AND its actual
  // output has stayed below -96 dBFS for 20 ms (resonant/serial filter gain is
  // seen in the output, unlike the envelope). Never later than the 1e-6 rule.
  bool releasedQuiet(Voice&v,const Voice&note,float weighted){
    if(v.gate||voiceMode!=2||(v.group>=0&&groups[v.group].noteShared))return false; // mono voices keep phase/filter continuity into the next note
    if(std::abs(weighted)<1.6e-5f){if(v.quietSamples<UINT32_MAX)++v.quietSamples;}else v.quietSamples=0;
    return note.eg[0].value<1.e-4f&&v.quietSamples>=uint32_t(quietWindow);
  }
  void tap(float osc,float filter,float amp){capture->osc+=osc;capture->filter+=filter;capture->amp+=amp;}
  float finishVoice(Voice&v,float sample,const Voice&note){
      if(!std::isfinite(sample)) { ++XS_FAULTS;if(v.group>=0)groups[v.group].fault=true;v={};return 0; }
      if(v.retiring){v.audibility=std::max(0.f,v.audibility-1.f/transitionSamples);}
      else if(v.audibility<1)v.audibility=std::min(1.f,v.audibility+1.f/transitionSamples);
    float weighted=sample*v.audibility;
    if(v.handoffRemaining){float t=float(v.handoffTotal-v.handoffRemaining)/std::max(1,v.handoffTotal-1);weighted*=handoffIn(t);--v.handoffRemaining;}
    tailCheck(v,weighted,note);if(!v.active)return weighted;
    if((v.retiring&&v.audibility==0)||(!v.gate&&note.eg[0].value<1.e-6f)||releasedQuiet(v,note,weighted)){if(v.group>=0&&groups[v.group].noteShared)groups[v.group].noteFinished=true;else v={};}
    return weighted;
  }
  template<bool Sharing> float renderVoicePath(Voice &v,Voice*common){
    Voice*shared=Sharing?common:nullptr;
    Voice&note=shared?*shared:v;
    if(!v.active)return 0;
    XS_DISCRETE_COUNT(4,1);
    if(v.renderedSamples!=UINT32_MAX)++v.renderedSamples;
      if(!shared&&v.group>=0&&groups[v.group].noteShared&&sharedDirectionControl)groups[v.group].topologyDominant=topologyDominant(v);
      if(shared&&sharedDirectionControl){adoptSharedTopology(v,*shared);v.resonanceStrength=shared->resonanceStrength;v.resonanceStep=shared->resonanceStep;}
      if(!shared){if(!freeze)v.hz=v.glide?glideStep(v.hz,v.targetHz,v.glideRate):v.targetHz;
      controlTick(v);
      for(int o=0;o<2;++o){v.waves[o].advance();v.engines[o].advance();}
      v.cross.advance();v.topology.advance();v.mix.advance();v.types.advance();v.slope.advance();advanceSecondary(v);
      for(int e=0;e<2;++e) {
        v.pitchRatio[e]+=v.pitchStep[e];
        for(int j=0;j<3;++j)v.envelopeRate[e][j]+=v.envelopeStep[e][j];
      }
      v.control=(v.control+1)&7;}
      float env1=shared?groups[v.group].envelopeValue[0]:envelope(v,0), env2=shared?groups[v.group].envelopeValue[1]:envelope(v,1);
      if(!shared&&v.group>=0&&groups[v.group].noteShared){groups[v.group].envelopeValue[0]=env1;groups[v.group].envelopeValue[1]=env2;}
      float lfoDepth=std::max(0.f,1+note.mod[11]);
      float detuneRatio=1;
      if(v.members>1||v.detunePosition!=0){
        float target=50*std::clamp(float(state[Detune])+note.mod[41],0.f,1.f);
        v.spread+=(target-v.spread)/transitionSamples;
        if(v.spread!=v.cachedSpread||v.detunePosition!=v.cachedDetunePosition){v.cachedSpread=v.spread;v.cachedDetunePosition=v.detunePosition;v.cachedDetuneRatio=std::exp2(v.detunePosition*v.spread/2400.f);}
        detuneRatio=v.cachedDetuneRatio;
      }
      const float directPitch=addDirectLfoDepths<1>(note,XS_LFO0(note)*lfoDepth*note.lfoPitch);
      float directRatio=std::max(0.f,1+directPitch);
      float hz1=note.hz*note.pitchRatio[0]*detuneRatio*directRatio;
      float hz2=note.hz*note.pitchRatio[1]*detuneRatio*std::max(0.f,1+env1*note.egPitch[0])*std::max(0.f,1+env2*note.egPitch[1])*
        directRatio;
      float shape1=std::clamp(p[1]+note.mod[1],0.f,1.f), shape2=std::clamp(p[3]+note.mod[4],0.f,1.f);
      float depth=std::clamp(float(state[XDepth])+note.mod[6],0.f,1.f);
      float fm=8*depth*note.cross.weights[1],pm=4*depth*note.cross.weights[2];
      float o1=0,o2=0;
      float balance=std::clamp(p[7]+note.mod[7],0.f,1.f);
      auto oscillators=[&](Voice &path,bool reversed,bool sync,float &a,float &b,int t){
        bool wa=false,wb=false;
        bool skipB=sourceKind[1]!=0&&balance==0&&fm==0&&pm==0&&!sync;
        if(!reversed){a=oscillator(path,0,hz1,0,shape1,wa,t,false,&note);if(sync&&wa){path.phase[1]=syncPhase(masterRoot(path.tables[0]),masterPhase(path,t),hz1,hz2*(1+fm*a),false);path.tables[1].sync(t);}
          b=oscillator(path,1,hz2*(1+fm*a),pm*a,shape2,wb,t,skipB,&note);
        }else{if(sync&&path.masterWrapped){path.phase[1]=syncPhase(masterRoot(path.tables[0]),masterPhase(path,t),hz1,hz2,true);path.tables[1].sync(t);}b=oscillator(path,1,hz2,0,shape2,wb,t,skipB,&note);
          a=oscillator(path,0,hz1*(1+fm*b),pm*b,shape1,wa,t,false,&note);}
        path.masterWrapped=wa;
      };
      auto path=[&](int t,float weight){
        std::copy_n(v.topologyPhase[t].data(),2,v.phase);v.masterWrapped=v.topologyWrapped[t];
        float a=0,b=0;oscillators(v,t/2!=0,t%2!=0,a,b,t);
        std::copy_n(v.phase,2,v.topologyPhase[t].data());v.topologyWrapped[t]=v.masterWrapped;
        o1+=weight*a;o2+=weight*b;
      };
      if(note.topology.remaining){
        for(int t=0;t<4;++t)if(note.topology.weights[t]!=0)path(t,note.topology.weights[t]);
        std::copy_n(v.topologyPhase[note.topology.target].data(),2,v.phase);
        v.masterWrapped=v.topologyWrapped[note.topology.target];
      }else path(note.topology.target,1); // The target already left its phase and wrap flag in v.
      for(auto&t:v.tables)t.advance();v.firstSample=false;
      o1*=std::clamp(1+note.mod[2],0.f,2.f);o2*=std::clamp(1+note.mod[5],0.f,2.f);
      float b=std::clamp(p[7]+note.mod[7],0.f,1.f), input=0;
      auto mix=[&](int kind){switch(kind){
        case 0:return (1-b)*o1+b*o2;
        case 1:return .5f*(std::min(1.f,2*(1-b))*o1+std::min(1.f,2*b)*o2);
        case 2:return (1-b)*o1+b*o1*o2;
        case 3:return (1-b)*o1+b*o1*(o2+1)*.5f;
        case 4:{float x=xorLevel(note);return (1-b)*o1+b*((o1>=0)!=(o2>=0)?x:-x);}
        default:return (1-b)*o1-b*o2;}};
      if(!note.mix.remaining)input=mix(note.mix.target);else for(int kind=0;kind<6;++kind)input+=note.mix.weights[kind]*mix(kind);
      if(!shared){v.damping=std::clamp(v.damping+v.dampingStep,-.04f,2.f);
      v.resonanceStrength=std::clamp(v.resonanceStrength+v.resonanceStep,0.f,1.f);
      v.highG=std::max(0.f,v.highG+v.highStep);}
      float filteredSample=networkSample(v,input,shared),sample=filteredSample*env1;
      if(capture)tap(input,filteredSample,sample);
      if(!std::isfinite(sample)) { ++XS_FAULTS;if(v.group>=0)groups[v.group].fault=true;v={};return 0; }
      if(v.retiring){v.audibility=std::max(0.f,v.audibility-1.f/transitionSamples);}
      else if(v.audibility<1)v.audibility=std::min(1.f,v.audibility+1.f/transitionSamples);
    float weighted=sample*v.audibility;
    if(v.handoffRemaining){float t=float(v.handoffTotal-v.handoffRemaining)/std::max(1,v.handoffTotal-1);weighted*=handoffIn(t);--v.handoffRemaining;}
    tailCheck(v,weighted,note);if(!v.active)return weighted;
    if((v.retiring&&v.audibility==0)||(!v.gate&&note.eg[0].value<1.e-6f)||releasedQuiet(v,note,weighted)){if(v.group>=0&&groups[v.group].noteShared)groups[v.group].noteFinished=true;else v={};}
    return weighted;
  }
  float renderVoice(Voice&v,Voice*shared=nullptr){
    return shared?renderVoicePath<true>(v,shared):renderVoicePath<false>(v,nullptr);
  }
  // SIMD lanes represent distinct members. No horizontal reduction, reciprocal
  // approximation, FMA, skipped filter state or reordered member summation.
  template<int N,class V> static __m128 gatherFilter(V**v,int field){
    auto at=[&](int i){return v[i]->highFilter[field];};
    if constexpr(N==4)return _mm_set_ps(at(3),at(2),at(1),at(0));
    else return _mm_set_ps(0,at(2),at(1),at(0));
  }
  template<int N,class V> static void storeFilter(V**v,int field,__m128 x){
    alignas(16) float lanes[4];_mm_store_ps(lanes,x);
    for(int i=0;i<N;++i)v[i]->highFilter[field]=lanes[i];
  }
  // All four filter-state fields of N members as field vectors: one 16-byte
  // load and store per member plus a 4x4 transpose (pure data movement, same
  // bits as the per-field gather/store). Untouched fields store back unchanged.
  template<int N,class V> struct FilterLanes {
    __m128 f[4];V**v;
    explicit FilterLanes(V**members):v(members){
      f[0]=_mm_loadu_ps(v[0]->highFilter);f[1]=_mm_loadu_ps(v[1]->highFilter);f[2]=_mm_loadu_ps(v[2]->highFilter);
      f[3]=N==4?_mm_loadu_ps(v[N-1]->highFilter):_mm_setzero_ps();_MM_TRANSPOSE4_PS(f[0],f[1],f[2],f[3]);}
    void store(){__m128 a=f[0],b=f[1],c=f[2],d=f[3];_MM_TRANSPOSE4_PS(a,b,c,d);
      _mm_storeu_ps(v[0]->highFilter,a);_mm_storeu_ps(v[1]->highFilter,b);_mm_storeu_ps(v[2]->highFilter,c);if constexpr(N==4)_mm_storeu_ps(v[3]->highFilter,d);}
  };
  static __m128 filterOutput4(int kind,__m128 low,__m128 high,__m128 band){switch(kind){case 0:return low;case 1:return high;case 2:return band;default:return _mm_add_ps(low,high);}}
  template<int N,class V> static void filterBatch(V**v,const PreparedVoice*p,const V&note,float*output){
    __m128 input;
    if constexpr(N==4)input=_mm_set_ps(p[3].input,p[2].input,p[1].input,p[0].input);
    else input=_mm_set_ps(0,p[2].input,p[1].input,p[0].input);
    __m128 highInput=input,g=_mm_set1_ps(note.highG),damping=_mm_set1_ps(note.damping);
    int stages=note.slope.target+1,kind=note.types.target;
    auto two=_mm_set1_ps(2.f);
    if(note.resonanceStrength<=0){
      // Preserve the accepted hot loop verbatim below the approved boundary.
      auto denominator=_mm_add_ps(_mm_set1_ps(1.f),_mm_mul_ps(g,_mm_add_ps(g,damping)));
      FilterLanes<N,V> state(v);
      for(int i=0;i<stages;++i){auto oldBand=state.f[i*2],oldLow=state.f[i*2+1];
        auto band=_mm_div_ps(_mm_add_ps(oldBand,_mm_mul_ps(g,_mm_sub_ps(highInput,oldLow))),denominator);
        auto low=_mm_add_ps(oldLow,_mm_mul_ps(g,band));
        state.f[i*2]=_mm_sub_ps(_mm_mul_ps(two,band),oldBand);state.f[i*2+1]=_mm_sub_ps(_mm_mul_ps(two,low),oldLow);
        auto high=_mm_sub_ps(_mm_sub_ps(highInput,_mm_mul_ps(damping,band)),low);highInput=filterOutput4(kind,low,high,band);
      }
      state.store();
      alignas(16)float result[4];_mm_store_ps(result,highInput);for(int i=0;i<N;++i)output[i]=result[i];return;
    }
    double alpha=note.resonanceStrength>0?highcut::radialAlpha(note.highG,note.resonanceStrength):0;
    FilterLanes<N,V> state(v);
    for(int i=0;i<stages;++i){
      auto stageDamping=(i==0&&stages==2)?_mm_set1_ps(std::max(.005f,note.damping)):damping;
      auto denominator=_mm_add_ps(_mm_set1_ps(1.f),_mm_mul_ps(g,_mm_add_ps(g,stageDamping)));
      auto oldBand=state.f[i*2],oldLow=state.f[i*2+1];
      auto band=_mm_div_ps(_mm_add_ps(oldBand,_mm_mul_ps(g,_mm_sub_ps(highInput,oldLow))),denominator);
      auto low=_mm_add_ps(oldLow,_mm_mul_ps(g,band));
      auto nextBand=_mm_sub_ps(_mm_mul_ps(two,band),oldBand),nextLow=_mm_sub_ps(_mm_mul_ps(two,low),oldLow);
      if(alpha>0){
        auto pair=[&](__m128 a,__m128 b){auto aa=_mm_cvtps_pd(a),bb=_mm_cvtps_pd(b);
          auto energy=_mm_add_pd(_mm_mul_pd(aa,aa),_mm_mul_pd(bb,bb));
          return _mm_cvtpd_ps(_mm_div_pd(_mm_set1_pd(1),_mm_sqrt_pd(_mm_add_pd(_mm_set1_pd(1),_mm_mul_pd(_mm_set1_pd(alpha),energy)))));};
        auto lo=pair(nextBand,nextLow),hi=pair(_mm_movehl_ps(nextBand,nextBand),_mm_movehl_ps(nextLow,nextLow));
        auto contraction=_mm_movelh_ps(lo,hi);nextBand=_mm_mul_ps(nextBand,contraction);nextLow=_mm_mul_ps(nextLow,contraction);
      }
      state.f[i*2]=nextBand;state.f[i*2+1]=nextLow;
      auto high=_mm_sub_ps(_mm_sub_ps(highInput,_mm_mul_ps(stageDamping,band)),low);
      highInput=filterOutput4(kind,low,high,band);
    }
    state.store();
    auto result=highInput;
    alignas(16) float lanes[4];_mm_store_ps(lanes,result);for(int i=0;i<N;++i)output[i]=lanes[i];
  }


#include "DualVcf.h"
#include "MemberMath.h"
  template<int N> __m128 XS_MEMBER_VECTORCALL analyticBatch(Voice**voices,int oscillator,int path,__m128 hz,__m128 pm,float shape,const Voice&note,bool*wrapped){
    auto delta=_mm_mul_ps(hz,_mm_set1_ps(invSr));
    alignas(16)float old[4]{},phase[4]{},position[4]{},increments[4]{},rawValues[4]{};
    for(int i=0;i<N;++i)old[i]=voices[i]->phase[oscillator];
    _mm_store_ps(phase,_mm_add_ps(_mm_load_ps(old),delta));
    phaseWrap::advance<N>(phase,wrapped);for(int i=0;i<N;++i)voices[i]->phase[oscillator]=phase[i];
    _mm_store_ps(position,_mm_add_ps(_mm_load_ps(phase),pm));
    phaseWrap::position<N>(position);
    int wave=note.waves[oscillator].target,renderer=note.engines[oscillator].target;
    auto phaseVector=_mm_load_ps(position),one=_mm_set1_ps(1.f);
    if(renderer==2){for(int i=0;i<N;++i)position[i]=std::floor(oscillator::wrap(position[i])*32)/32;phaseVector=_mm_load_ps(position);}
    __m128 raw;
    switch(wave){
      case 0:raw=memberSine<N>(phaseVector);break;
      case 1:{auto p4=_mm_mul_ps(_mm_set1_ps(4.f),phaseVector);auto first=_mm_cmplt_ps(phaseVector,_mm_set1_ps(.25f)),second=_mm_cmplt_ps(phaseVector,_mm_set1_ps(.75f));raw=table::MemberTableBatch::select(first,p4,table::MemberTableBatch::select(second,_mm_sub_ps(_mm_set1_ps(2.f),p4),_mm_sub_ps(p4,_mm_set1_ps(4.f))));break;}
      case 2:raw=_mm_sub_ps(_mm_mul_ps(_mm_set1_ps(2.f),phaseVector),one);break;
      case 3:raw=_mm_sub_ps(one,_mm_mul_ps(_mm_set1_ps(2.f),phaseVector));break;
      default:{float duty=wave==4?.5f:oscillator::pulseDuty(shape);if(renderer==2&&wave==5)duty=std::clamp(duty,1.f/32,31.f/32);raw=table::MemberTableBatch::select(_mm_cmplt_ps(phaseVector,_mm_set1_ps(duty)),one,_mm_set1_ps(-1.f));}
    }
    // Same PM-aware BLEP width as the scalar oscillator().
    alignas(16)float pms[4]{},steps[4]{};_mm_store_ps(pms,pm);_mm_store_ps(steps,delta);
    if(path==note.topology.target)for(int i=0;i<N;++i){steps[i]+=pms[i]-voices[i]->lastPm[oscillator];voices[i]->lastPm[oscillator]=pms[i];}
    if(renderer==1)raw=memberClean<N>(phaseVector,_mm_load_ps(steps),wave,shape,raw);
    if(wave==5){
      float duty=xs::oscillator::pulseDuty(shape);bool changing=false;
      for(int i=0;i<N;++i)changing|=voices[i]->previousPulseDuty[path][oscillator]!=duty;
      if(changing){
        if(renderer==1){
          alignas(16)float values[4]{},inc[4]{};_mm_store_ps(values,raw);_mm_store_ps(inc,delta);
          for(int i=0;i<N;++i)values[i]=xs::oscillator::movingPulse(values[i],position[i],inc[i],duty,voices[i]->previousPulseDuty[path][oscillator]);
          raw=_mm_load_ps(values);
        }
        // CLASSIC/RASTER also remember duty, matching scalar handoff into CLEAN.
        for(int i=0;i<N;++i)voices[i]->previousPulseDuty[path][oscillator]=duty;
      }
    }else for(int i=0;i<N;++i){float&previous=voices[i]->previousPulseDuty[path][oscillator];if(previous>=0)previous=-1;}
    return raw;
  }

  static __m128 discreteMixValue(__m128 a,__m128 b,float balance,int kind){
    auto one=_mm_set1_ps(1.f),zero=_mm_setzero_ps();
    switch(kind){
      case 0:return _mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),b));
      case 1:return _mm_mul_ps(_mm_set1_ps(.5f),_mm_add_ps(_mm_mul_ps(_mm_set1_ps(std::min(1.f,2*(1-balance))),a),_mm_mul_ps(_mm_set1_ps(std::min(1.f,2*balance)),b)));
      case 2:return _mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(balance),a),b));
      case 3:return _mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(balance),a),_mm_add_ps(b,one)),_mm_set1_ps(.5f)));
      case 4:{auto sign=_mm_xor_ps(_mm_cmpge_ps(a,zero),_mm_cmpge_ps(b,zero));auto wave=table::MemberTableBatch::select(sign,one,_mm_set1_ps(-1.f));return _mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),wave));}
      default:return _mm_sub_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),b));
    }
  }

  bool fullBatchReady(int first,const Voice&note)const{
    if(!note.active||note.topology.target<0||note.types.target<0||note.slope.target<0||note.mix.target<0||note.types.remaining||note.slope.remaining)return false;
    // A removed Wave route can start its final signal crossfade on the next
    // control evaluation. Keep the scalar leader for that sample and until
    // its wave/engine blends settle, including after the route flag clears.
    if(note.controlDestinations&((uint64_t(1)<<18)|(uint64_t(1)<<19)|(uint64_t(1)<<23)|(uint64_t(1)<<24)))return false;
    for(int o=0;o<2;++o)if(note.waves[o].remaining||note.engines[o].remaining)return false;
    // Preserve the scalar leader's fault recovery if its histories are outside
    // a conservative, finite operating region. This never truncates a tail or
    // changes a sample: it selects the original scalar path in those cases.
    auto magnitude=[](__m128 x){return _mm_and_ps(x,_mm_castsi128_ps(_mm_set1_epi32(0x7fffffff)));};
    if(_mm_movemask_ps(_mm_cmplt_ps(magnitude(_mm_loadu_ps(note.highFilter)),_mm_set1_ps(1.e10f)))!=15)return false;
    auto coefficients=_mm_set_ps(0,note.highG,note.damping,0);
    if(_mm_movemask_ps(_mm_and_ps(_mm_cmpge_ps(coefficients,_mm_set_ps(0,0,-.04f,0)),_mm_cmple_ps(coefficients,_mm_set_ps(1,128,2,1))))!=15)return false;
    auto steps=_mm_set_ps(0,note.highStep,note.dampingStep,0);
    if(_mm_movemask_ps(_mm_cmplt_ps(magnitude(steps),_mm_set1_ps(1024.f)))!=15)return false;
    for(int o=0;o<2;++o)if(sourceKind[o]&&!sourceSelection[o].data)return false;
    for(int i=0;i<groupSize;++i){const auto&m=pool[first+i];if(!m.active||m.group!=note.group)return false;
      for(int o=0;o<2;++o){const auto&r=m.tables[o];if(sourceKind[o]){if(!r.ready||r.active||m.tableGeneration[o]!=sourceSelectionGeneration)return false;}else if(r.ready)return false;}
    }return true;
  }
  void advanceSharedNote(Voice&v){
    if(sharedDirectionControl&&v.group>=0)groups[v.group].topologyDominant=topologyDominant(v);
    if(!freeze)v.hz=v.glide?glideStep(v.hz,v.targetHz,v.glideRate):v.targetHz;
    controlTick(v);
    for(int o=0;o<2;++o){v.waves[o].advance();v.engines[o].advance();}
    v.cross.advance();v.topology.advance();v.mix.advance();v.types.advance();v.slope.advance();advanceSecondary(v);
    for(int e=0;e<2;++e){v.pitchRatio[e]+=v.pitchStep[e];for(int j=0;j<3;++j)v.envelopeRate[e][j]+=v.envelopeStep[e][j];}
    v.control=(v.control+1)&7;
    groups[v.group].envelopeValue[0]=envelope(v,0);groups[v.group].envelopeValue[1]=envelope(v,1);
    v.damping=std::clamp(v.damping+v.dampingStep,-.04f,2.f);
      v.resonanceStrength=std::clamp(v.resonanceStrength+v.resonanceStep,0.f,1.f);
    v.highG=std::max(0.f,v.highG+v.highStep);
  }
  template<int N,bool Ready=false> bool renderDirectionBatch(int first,Voice&note,float*output){
    // Shared direction changes retain per-member histories; other mode blends stay scalar.
    // A ready, inactive table head carrying the current generation has fully
    // accepted that generation's immutable selection. No field-by-field
    // selection comparison or follower mode comparison is needed per sample.
    if constexpr(!Ready){if(!note.active)return false;for(int o=0;o<2;++o)if(sourceKind[o]&&!sourceSelection[o].data)return false;}
    int path=note.topology.target;if constexpr(!Ready){if(path<0||note.types.target<0||note.slope.target<0||note.mix.target<0||note.types.remaining||note.slope.remaining)return false;}
    Voice*v[N];table::Oscillator::Head*head[2][N];PreparedVoice prepared[N];
    for(int i=0;i<N;++i){v[i]=&pool[first+i];auto&m=*v[i];if constexpr(!Ready){if(!m.active||m.group!=note.group)return false;}
      for(int o=0;o<2;++o){auto&r=m.tables[o];auto&leader=note.tables[o];
        if(sourceKind[o]){if constexpr(!Ready){if(!r.ready||r.active||m.tableGeneration[o]!=sourceSelectionGeneration)return false;}head[o][i]=&r.current;}
        else if constexpr(!Ready){if(r.ready)return false;}
      }
    }
    for(int i=0;i<N;++i)if(v[i]!=&note){adoptSharedTopology(*v[i],note);v[i]->resonanceStrength=note.resonanceStrength;v[i]->resonanceStep=note.resonanceStep;}
    float env1=groups[note.group].envelopeValue[0],env2=groups[note.group].envelopeValue[1];
    float depth=std::clamp(float(state[XDepth])+note.mod[6],0.f,1.f),fm=8*depth*note.cross.weights[1],pm=4*depth*note.cross.weights[2];
    float lfoDepth=std::max(0.f,1+note.mod[11]);const float directPitch=addDirectLfoDepths<1>(note,XS_LFO0(note)*lfoDepth*note.lfoPitch);
    float ratio=std::max(0.f,1+directPitch),shape[2]={std::clamp(p[1]+note.mod[1],0.f,1.f),std::clamp(p[3]+note.mod[4],0.f,1.f)};
    float balance=std::clamp(p[7]+note.mod[7],0.f,1.f),spread=50*std::clamp(float(state[Detune])+note.mod[41],0.f,1.f);
    alignas(16)float detune[4]{};
    for(int i=0;i<N;++i){auto&m=*v[i];if(m.renderedSamples!=UINT32_MAX)++m.renderedSamples;detune[i]=1;
      if(m.members>1||m.detunePosition!=0){m.spread+=(spread-m.spread)/transitionSamples;if(m.spread!=m.cachedSpread||m.detunePosition!=m.cachedDetunePosition){m.cachedSpread=m.spread;m.cachedDetunePosition=m.detunePosition;m.cachedDetuneRatio=std::exp2(m.detunePosition*m.spread/2400.f);}detune[i]=m.cachedDetuneRatio;}
    }
    auto lanes=_mm_load_ps(detune);
    auto hz1=_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(note.hz*note.pitchRatio[0]),lanes),_mm_set1_ps(ratio));
    auto hz2=_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(note.hz*note.pitchRatio[1]),lanes),_mm_set1_ps(std::max(0.f,1+env1*note.egPitch[0]))),_mm_set1_ps(std::max(0.f,1+env2*note.egPitch[1]))),_mm_set1_ps(ratio));
    float position[2]={std::clamp(float(state[oscParam(0,3)])+note.mod[42],0.f,1.f),std::clamp(float(state[oscParam(1,3)])+note.mod[43],0.f,1.f)};
    auto one=_mm_set1_ps(1.f),zero=_mm_setzero_ps();
    __m128 totalA=zero,totalB=zero;
    auto renderPath=[&](int path,float weight){
      for(int i=0;i<N;++i){std::copy_n(v[i]->topologyPhase[path].data(),2,v[i]->phase);v[i]->masterWrapped=v[i]->topologyWrapped[path];}
    bool wa[N]{},wb[N]{};__m128 a,b;bool sync=path%2!=0,reversed=path/2!=0,skipB=sourceKind[1]!=0&&balance==0&&fm==0&&pm==0&&!sync;
    auto read=[&](int o,__m128 frequency,__m128 phaseMod,bool*wrapped,bool silent=false){
      return sourceKind[o]?table::MemberTableBatch::readCycle<N>(head[o],path,frequency,phaseMod,position[o],sr,wrapped,&note.tables[o].current,silent):analyticBatch<N>(v,o,path,frequency,phaseMod,shape[o],note,wrapped);
    };
    if(!reversed){a=read(0,hz1,zero,wa);
      if(sync){alignas(16)float f1[4],f2[4],av[4];_mm_store_ps(f1,hz1);_mm_store_ps(f2,hz2);_mm_store_ps(av,a);for(int i=0;i<N;++i)if(wa[i]){v[i]->phase[1]=syncPhase(sourceKind[0]?head[0][i]->selection.root():1,sourceKind[0]?head[0][i]->phase[path]:v[i]->phase[0],f1[i],f2[i]*(1+fm*av[i]),false);v[i]->tables[1].sync(path);}}
      b=read(1,_mm_mul_ps(hz2,_mm_add_ps(one,_mm_mul_ps(_mm_set1_ps(fm),a))),_mm_mul_ps(_mm_set1_ps(pm),a),wb,skipB);
    }else{if(sync){alignas(16)float f1[4],f2[4];_mm_store_ps(f1,hz1);_mm_store_ps(f2,hz2);for(int i=0;i<N;++i)if(v[i]->topologyWrapped[path]){v[i]->phase[1]=syncPhase(sourceKind[0]?head[0][i]->selection.root():1,sourceKind[0]?head[0][i]->phase[path]:v[i]->phase[0],f1[i],f2[i],true);v[i]->tables[1].sync(path);}}
      b=read(1,hz2,zero,wb,skipB);
      a=read(0,_mm_mul_ps(hz1,_mm_add_ps(one,_mm_mul_ps(_mm_set1_ps(fm),b))),_mm_mul_ps(_mm_set1_ps(pm),b),wa);
    }

      totalA=_mm_add_ps(totalA,_mm_mul_ps(_mm_set1_ps(weight),a));
      totalB=_mm_add_ps(totalB,_mm_mul_ps(_mm_set1_ps(weight),b));
      for(int i=0;i<N;++i){auto&m=*v[i];for(int o=0;o<2;++o){if(sourceKind[o])m.phase[o]=float(head[o][i]->phase[path]);m.topologyPhase[path][o]=m.phase[o];}m.topologyWrapped[path]=wa[i];}
    };
    if(note.topology.remaining){for(int t=0;t<4;++t)if(note.topology.weights[t]!=0)renderPath(t,note.topology.weights[t]);}
    else renderPath(note.topology.target,1);
    __m128 a=totalA,b=totalB;
    for(int i=0;i<N;++i){std::copy_n(v[i]->topologyPhase[note.topology.target].data(),2,v[i]->phase);v[i]->masterWrapped=v[i]->topologyWrapped[note.topology.target];}
    a=_mm_mul_ps(a,_mm_set1_ps(std::clamp(1+note.mod[2],0.f,2.f)));b=_mm_mul_ps(b,_mm_set1_ps(std::clamp(1+note.mod[5],0.f,2.f)));
    __m128 input;
    if(note.mix.remaining){input=zero;for(int kind=0;kind<6;++kind)
      input=_mm_add_ps(input,_mm_mul_ps(_mm_set1_ps(note.mix.weights[kind]),discreteMixValue(a,b,balance,kind)));
    }else{
    switch(note.mix.target){
      case 0:input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),b));break;
      case 1:input=_mm_mul_ps(_mm_set1_ps(.5f),_mm_add_ps(_mm_mul_ps(_mm_set1_ps(std::min(1.f,2*(1-balance))),a),_mm_mul_ps(_mm_set1_ps(std::min(1.f,2*balance)),b)));break;
      case 2:input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(balance),a),b));break;
      case 3:input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(balance),a),_mm_add_ps(b,one)),_mm_set1_ps(.5f)));break;
      case 4:{auto sign=_mm_xor_ps(_mm_cmpge_ps(a,zero),_mm_cmpge_ps(b,zero));auto wave=table::MemberTableBatch::select(sign,_mm_set1_ps(xorLevel(note)),_mm_set1_ps(-xorLevel(note)));input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),wave));break;}
      default:input=_mm_sub_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),b));
    }
    }
    alignas(16)float mixed[4];_mm_store_ps(mixed,input);
    for(int i=0;i<N;++i){v[i]->firstSample=false;prepared[i]={mixed[i],env1};}
    float filtered[N];networkBatch<N>(v,prepared,note,filtered);
    if(capture)for(int i=0;i<N;++i)tap(mixed[i],filtered[i],filtered[i]*env1);
    for(int i=0;i<N;++i)output[i]=finishVoice(*v[i],filtered[i]*env1,note);
    return true;
  }
  template<int N,bool Ready=false> bool renderHoldDirectionBatch(int first,Voice&note,float*output){
    // Shared direction changes retain per-member histories; other mode blends stay scalar.
    // A ready, inactive table head carrying the current generation has fully
    // accepted that generation's immutable selection. No field-by-field
    // selection comparison or follower mode comparison is needed per sample.
    if constexpr(!Ready){if(!note.active)return false;for(int o=0;o<2;++o)if(sourceKind[o]&&!sourceSelection[o].data)return false;}
    int path=note.topology.target;if constexpr(!Ready){if(path<0||note.types.target<0||note.slope.target<0||note.mix.target<0||note.types.remaining||note.slope.remaining)return false;}
    Voice*v[N];table::Oscillator::Head*head[2][N];PreparedVoice prepared[N];
    for(int i=0;i<N;++i){v[i]=&pool[first+i];auto&m=*v[i];if constexpr(!Ready){if(!m.active||m.group!=note.group)return false;}
      for(int o=0;o<2;++o){auto&r=m.tables[o];if constexpr(!Ready){if(!r.ready||r.active||m.tableGeneration[o]!=sourceSelectionGeneration)return false;}head[o][i]=&r.current;}
    }
    for(int i=0;i<N;++i)if(v[i]!=&note){adoptSharedTopology(*v[i],note);v[i]->resonanceStrength=note.resonanceStrength;v[i]->resonanceStep=note.resonanceStep;}
    float env1=groups[note.group].envelopeValue[0],env2=groups[note.group].envelopeValue[1];
    float depth=std::clamp(float(state[XDepth])+note.mod[6],0.f,1.f),fm=8*depth*note.cross.weights[1],pm=4*depth*note.cross.weights[2];
    float lfoDepth=std::max(0.f,1+note.mod[11]);const float directPitch=addDirectLfoDepths<1>(note,XS_LFO0(note)*lfoDepth*note.lfoPitch);
    float ratio=std::max(0.f,1+directPitch),shape[2]={std::clamp(p[1]+note.mod[1],0.f,1.f),std::clamp(p[3]+note.mod[4],0.f,1.f)};
    float balance=std::clamp(p[7]+note.mod[7],0.f,1.f),spread=50*std::clamp(float(state[Detune])+note.mod[41],0.f,1.f);
    alignas(16)float detune[4]{};
    for(int i=0;i<N;++i){auto&m=*v[i];if(m.renderedSamples!=UINT32_MAX)++m.renderedSamples;detune[i]=1;
      if(m.members>1||m.detunePosition!=0){m.spread+=(spread-m.spread)/transitionSamples;if(m.spread!=m.cachedSpread||m.detunePosition!=m.cachedDetunePosition){m.cachedSpread=m.spread;m.cachedDetunePosition=m.detunePosition;m.cachedDetuneRatio=std::exp2(m.detunePosition*m.spread/2400.f);}detune[i]=m.cachedDetuneRatio;}
    }
    auto lanes=_mm_load_ps(detune);
    auto hz1=_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(note.hz*note.pitchRatio[0]),lanes),_mm_set1_ps(ratio));
    auto hz2=_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(note.hz*note.pitchRatio[1]),lanes),_mm_set1_ps(std::max(0.f,1+env1*note.egPitch[0]))),_mm_set1_ps(std::max(0.f,1+env2*note.egPitch[1]))),_mm_set1_ps(ratio));
    float position[2]={std::clamp(float(state[oscParam(0,3)])+note.mod[42],0.f,1.f),std::clamp(float(state[oscParam(1,3)])+note.mod[43],0.f,1.f)};
    table::HoldBatch::Plan<N> plans[2]={table::HoldBatch::prepare<N>(head[0],hz1,position[0],sr),table::HoldBatch::prepare<N>(head[1],hz2,position[1],sr)};
    auto one=_mm_set1_ps(1.f),zero=_mm_setzero_ps();
    __m128 totalA=zero,totalB=zero;
    const bool blending=note.topology.remaining!=0;
    for(int iteration=0;iteration<(blending?4:1);++iteration){
      const int path=blending?iteration:note.topology.target;
      const float weight=blending?note.topology.weights[path]:1.f;
      if(blending&&weight==0)continue;
    bool wa[N]{},wb[N]{};__m128 a,b;bool sync=path%2!=0,reversed=path/2!=0,skipB=sourceKind[1]!=0&&balance==0&&fm==0&&pm==0&&!sync;

    if(!reversed){a=table::HoldBatch::readCycle<N>(plans[0],path,wa);
      if(sync)for(int i=0;i<N;++i)if(wa[i]){v[i]->tables[1].sync(path);}
      b=table::HoldBatch::readCycle<N>(plans[1],path,wb,skipB);
    }else{if(sync)for(int i=0;i<N;++i)if(v[i]->topologyWrapped[path]){v[i]->tables[1].sync(path);}
      b=table::HoldBatch::readCycle<N>(plans[1],path,wb,skipB);
      a=table::HoldBatch::readCycle<N>(plans[0],path,wa);
    }

      totalA=_mm_add_ps(totalA,_mm_mul_ps(_mm_set1_ps(weight),a));
      totalB=_mm_add_ps(totalB,_mm_mul_ps(_mm_set1_ps(weight),b));
      for(int i=0;i<N;++i){auto&m=*v[i];for(int o=0;o<2;++o)m.topologyPhase[path][o]=float(head[o][i]->phase[path]);m.topologyWrapped[path]=wa[i];}
    }
    __m128 a=totalA,b=totalB;
    for(int i=0;i<N;++i){std::copy_n(v[i]->topologyPhase[note.topology.target].data(),2,v[i]->phase);v[i]->masterWrapped=v[i]->topologyWrapped[note.topology.target];}
    a=_mm_mul_ps(a,_mm_set1_ps(std::clamp(1+note.mod[2],0.f,2.f)));b=_mm_mul_ps(b,_mm_set1_ps(std::clamp(1+note.mod[5],0.f,2.f)));
    __m128 input;
    if(note.mix.remaining){input=zero;for(int kind=0;kind<6;++kind)
      input=_mm_add_ps(input,_mm_mul_ps(_mm_set1_ps(note.mix.weights[kind]),discreteMixValue(a,b,balance,kind)));
    }else{
    switch(note.mix.target){
      case 0:input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),b));break;
      case 1:input=_mm_mul_ps(_mm_set1_ps(.5f),_mm_add_ps(_mm_mul_ps(_mm_set1_ps(std::min(1.f,2*(1-balance))),a),_mm_mul_ps(_mm_set1_ps(std::min(1.f,2*balance)),b)));break;
      case 2:input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(balance),a),b));break;
      case 3:input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(balance),a),_mm_add_ps(b,one)),_mm_set1_ps(.5f)));break;
      case 4:{auto sign=_mm_xor_ps(_mm_cmpge_ps(a,zero),_mm_cmpge_ps(b,zero));auto wave=table::MemberTableBatch::select(sign,_mm_set1_ps(xorLevel(note)),_mm_set1_ps(-xorLevel(note)));input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),wave));break;}
      default:input=_mm_sub_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),b));
    }
    }
    alignas(16)float mixed[4];_mm_store_ps(mixed,input);
    for(int i=0;i<N;++i){v[i]->firstSample=false;prepared[i]={mixed[i],env1};}
    float filtered[N];networkBatch<N>(v,prepared,note,filtered);
    if(capture)for(int i=0;i<N;++i)tap(mixed[i],filtered[i],filtered[i]*env1);
    for(int i=0;i<N;++i)output[i]=finishVoice(*v[i],filtered[i]*env1,note);
    return true;
  }
  template<int N,bool Ready=false> bool renderStableBatch(int first,Voice&note,float*output){
    // noteShared excludes discrete modulation and unfinished mode blends.
    // A ready, inactive table head carrying the current generation has fully
    // accepted that generation's immutable selection. No field-by-field
    // selection comparison or follower mode comparison is needed per sample.
    if constexpr(!Ready){if(!note.active)return false;for(int o=0;o<2;++o)if(sourceKind[o]&&!sourceSelection[o].data)return false;}
    int path=note.topology.target;if constexpr(!Ready){if(path<0||note.types.target<0||note.slope.target<0||note.mix.target<0||note.types.remaining||note.slope.remaining)return false;}
    Voice*v[N];table::Oscillator::Head*head[2][N];PreparedVoice prepared[N];
    for(int i=0;i<N;++i){v[i]=&pool[first+i];auto&m=*v[i];if constexpr(!Ready){if(!m.active||m.group!=note.group)return false;}
      for(int o=0;o<2;++o){auto&r=m.tables[o];auto&leader=note.tables[o];
        if(sourceKind[o]){if constexpr(!Ready){if(!r.ready||r.active||m.tableGeneration[o]!=sourceSelectionGeneration)return false;}head[o][i]=&r.current;}
        else if constexpr(!Ready){if(r.ready)return false;}
      }
    }
    for(int i=0;i<N;++i){std::copy_n(v[i]->topologyPhase[path].data(),2,v[i]->phase);v[i]->masterWrapped=v[i]->topologyWrapped[path];}
    float env1=groups[note.group].envelopeValue[0],env2=groups[note.group].envelopeValue[1];
    float depth=std::clamp(float(state[XDepth])+note.mod[6],0.f,1.f),fm=8*depth*note.cross.weights[1],pm=4*depth*note.cross.weights[2];
    float lfoDepth=std::max(0.f,1+note.mod[11]);const float directPitch=addDirectLfoDepths<1>(note,XS_LFO0(note)*lfoDepth*note.lfoPitch);
    float ratio=std::max(0.f,1+directPitch),shape[2]={std::clamp(p[1]+note.mod[1],0.f,1.f),std::clamp(p[3]+note.mod[4],0.f,1.f)};
    float balance=std::clamp(p[7]+note.mod[7],0.f,1.f),spread=50*std::clamp(float(state[Detune])+note.mod[41],0.f,1.f);
    alignas(16)float detune[4]{};
    for(int i=0;i<N;++i){auto&m=*v[i];if(m.renderedSamples!=UINT32_MAX)++m.renderedSamples;detune[i]=1;
      if(m.members>1||m.detunePosition!=0){m.spread+=(spread-m.spread)/transitionSamples;if(m.spread!=m.cachedSpread||m.detunePosition!=m.cachedDetunePosition){m.cachedSpread=m.spread;m.cachedDetunePosition=m.detunePosition;m.cachedDetuneRatio=std::exp2(m.detunePosition*m.spread/2400.f);}detune[i]=m.cachedDetuneRatio;}
    }
    auto lanes=_mm_load_ps(detune);
    auto hz1=_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(note.hz*note.pitchRatio[0]),lanes),_mm_set1_ps(ratio));
    auto hz2=_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(note.hz*note.pitchRatio[1]),lanes),_mm_set1_ps(std::max(0.f,1+env1*note.egPitch[0]))),_mm_set1_ps(std::max(0.f,1+env2*note.egPitch[1]))),_mm_set1_ps(ratio));
    float position[2]={std::clamp(float(state[oscParam(0,3)])+note.mod[42],0.f,1.f),std::clamp(float(state[oscParam(1,3)])+note.mod[43],0.f,1.f)};
    bool wa[N]{},wb[N]{};__m128 a,b;bool sync=path%2!=0,reversed=path/2!=0,skipB=sourceKind[1]!=0&&balance==0&&fm==0&&pm==0&&!sync;
    auto one=_mm_set1_ps(1.f),zero=_mm_setzero_ps();
    auto read=[&](int o,__m128 frequency,__m128 phaseMod,bool*wrapped,bool silent=false){
      return sourceKind[o]?table::MemberTableBatch::readCycle<N>(head[o],path,frequency,phaseMod,position[o],sr,wrapped,&note.tables[o].current,silent):analyticBatch<N>(v,o,path,frequency,phaseMod,shape[o],note,wrapped);
    };
    if(!reversed){a=read(0,hz1,zero,wa);
      if(sync){alignas(16)float f1[4],f2[4],av[4];_mm_store_ps(f1,hz1);_mm_store_ps(f2,hz2);_mm_store_ps(av,a);for(int i=0;i<N;++i)if(wa[i]){v[i]->phase[1]=syncPhase(sourceKind[0]?head[0][i]->selection.root():1,sourceKind[0]?head[0][i]->phase[path]:v[i]->phase[0],f1[i],f2[i]*(1+fm*av[i]),false);v[i]->tables[1].sync(path);}}
      b=read(1,_mm_mul_ps(hz2,_mm_add_ps(one,_mm_mul_ps(_mm_set1_ps(fm),a))),_mm_mul_ps(_mm_set1_ps(pm),a),wb,skipB);
    }else{if(sync){alignas(16)float f1[4],f2[4];_mm_store_ps(f1,hz1);_mm_store_ps(f2,hz2);for(int i=0;i<N;++i)if(v[i]->topologyWrapped[path]){v[i]->phase[1]=syncPhase(sourceKind[0]?head[0][i]->selection.root():1,sourceKind[0]?head[0][i]->phase[path]:v[i]->phase[0],f1[i],f2[i],true);v[i]->tables[1].sync(path);}}
      b=read(1,hz2,zero,wb,skipB);
      a=read(0,_mm_mul_ps(hz1,_mm_add_ps(one,_mm_mul_ps(_mm_set1_ps(fm),b))),_mm_mul_ps(_mm_set1_ps(pm),b),wa);
    }
    // Original path accumulation starts at +0 even for one settled path.
    a=_mm_add_ps(zero,a);b=_mm_add_ps(zero,b);
    a=_mm_mul_ps(a,_mm_set1_ps(std::clamp(1+note.mod[2],0.f,2.f)));b=_mm_mul_ps(b,_mm_set1_ps(std::clamp(1+note.mod[5],0.f,2.f)));
    __m128 input;
    if(note.mix.remaining){input=zero;for(int kind=0;kind<6;++kind)
      input=_mm_add_ps(input,_mm_mul_ps(_mm_set1_ps(note.mix.weights[kind]),discreteMixValue(a,b,balance,kind)));
    }else{
    switch(note.mix.target){
      case 0:input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),b));break;
      case 1:input=_mm_mul_ps(_mm_set1_ps(.5f),_mm_add_ps(_mm_mul_ps(_mm_set1_ps(std::min(1.f,2*(1-balance))),a),_mm_mul_ps(_mm_set1_ps(std::min(1.f,2*balance)),b)));break;
      case 2:input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(balance),a),b));break;
      case 3:input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(balance),a),_mm_add_ps(b,one)),_mm_set1_ps(.5f)));break;
      case 4:{auto sign=_mm_xor_ps(_mm_cmpge_ps(a,zero),_mm_cmpge_ps(b,zero));auto wave=table::MemberTableBatch::select(sign,_mm_set1_ps(xorLevel(note)),_mm_set1_ps(-xorLevel(note)));input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),wave));break;}
      default:input=_mm_sub_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),b));
    }
    }
    alignas(16)float mixed[4];_mm_store_ps(mixed,input);
    for(int i=0;i<N;++i){auto&m=*v[i];for(int o=0;o<2;++o){if(sourceKind[o])m.phase[o]=float(head[o][i]->phase[path]);m.topologyPhase[path][o]=m.phase[o];}m.masterWrapped=m.topologyWrapped[path]=wa[i];m.firstSample=false;prepared[i]={mixed[i],env1};}
    float filtered[N];networkBatch<N>(v,prepared,note,filtered);
    if(capture)for(int i=0;i<N;++i)tap(mixed[i],filtered[i],filtered[i]*env1);
    for(int i=0;i<N;++i)output[i]=finishVoice(*v[i],filtered[i]*env1,note);
    return true;
  }
  // Keep the previously accepted stable-mode kernel intact. The new
  // transition kernel is selected once per member batch, never per member.
  template<int N,bool Ready=false> bool renderBatch(int first,Voice&note,float*output){
    XS_DISCRETE_COUNT(3,N);
    // Wave crossfades retain their exact scalar signal accumulation order.
    // The common control envelope is shared; oscillator phase/history stays local.
    for(int o=0;o<2;++o)if(note.waves[o].remaining||note.engines[o].remaining)return false;
    if(!sharedDirectionControl)return renderStableBatch<N,Ready>(first,note,output);
    bool hold=sourceKind[0]&&sourceKind[1]&&note.tables[0].current.selection.sample==table::Sample::Hold&&note.tables[1].current.selection.sample==table::Sample::Hold;
    bool neutral=std::clamp(float(state[XDepth])+note.mod[6],0.f,1.f)==0||(note.cross.weights[1]==0&&note.cross.weights[2]==0);
    return hold&&neutral?renderHoldDirectionBatch<N,Ready>(first,note,output):renderDirectionBatch<N,Ready>(first,note,output);
  }
#include "RetirementLanes.h"
#include "TopologyLanes.h"



public:
  unsigned arpMatrixSlots()const{return arpMatrixMask;}
  const std::array<uint8_t,MatrixSlots>&arpMatrixTargets()const{return matrixTargets;}
  float morphLfo(int lfo) const {return lfoValues[std::clamp(lfo,0,3)];} // MORPH source (LFO 1..4 global value)
  // ARP mod lanes (-1..1), written by the plugin when the arp emits them; matrix sources 14/15 and MORPH sources.
  void setArpMods(float a,float b){
    const unsigned changedLanes=(a!=lfoValues[4]?1u<<14:0u)|(b!=lfoValues[5]?1u<<15:0u);
    distortionNeedsEvaluation|=(distortionSources&changedLanes)!=0;
    widthNeedsEvaluation|=(widthSources&changedLanes)!=0;
    ampNeedsEvaluation|=(ampSources&changedLanes)!=0;
    lfoValues[4]=a;lfoValues[5]=b;
  }
  float arpMod(int lane) const {return lfoValues[4+(lane&1)];}
  // MORPH source (M2): the newest sounding note's envelope, scaled by velocity
  // sensitivity exactly as the matrix EG sources are. Shared unison groups read
  // their leader voice. Read-only; called every 16 samples only for EG sources.
  float morphEnvelope(int k) const {
    k=std::clamp(k,0,1);
    // A pending switch still has the previous legacy sample until the
    // first expanded render transfers the sounding note into the voice pool.
    if(!expandedLive){
      const auto legacy=continuity();
      return legacy.active?legacy.env[k]:0.f;
    }
    const Voice*newest=nullptr;
    for(int i=0;i<renderEnd();++i){const auto&v=pool[i];if(v.active&&!v.retiring&&(!newest||v.age>newest->age))newest=&v;}
    if(!newest)return 0;
    const auto&note=newest->group>=0&&groups[newest->group].noteShared?pool[newest->group*groupSize]:*newest;
    const float sensitivity=note.selection[k?19:15]<0?velocitySensitivity[k]:note.egVelocity[k];
    return float(note.eg[k].value*(1-sensitivity+sensitivity*note.velocity));
  }
  Engine(){resetDistortion();}
  // Offline bake capture points (wavetable design §5.2a): oscillator mix,
  // filter output, after the amp envelope, summed over voices. Null in the
  // plugin: one predictable branch per voice sample, no arithmetic changed.
  struct CaptureTap{float osc=0,filter=0,amp=0;};
  CaptureTap*capture=nullptr;
  bool freeze=false; // offline bake only; see envelope()
  void useExpandedPath(){forceExpanded=true;} // offline bake: FREEZE holds only the expanded path's modulators
  void setAssets(const table::Bank* bank,const table::Document* users=nullptr,int owner=-1){unshareNotes();noteSharingNeedsSettle=true;rom=bank;document=users;documentOwner=owner;matrixTargets=users?users->matrixTargets:std::array<uint8_t,MatrixSlots>{};refreshArpMatrixMask();changed=true;routesDirty=true;}
  void setMatrixTargets(const std::array<uint8_t,MatrixSlots>&targets){if(matrixTargets==targets)return;matrixTargets=targets;refreshArpMatrixMask();changed=true;routesDirty=true;}
  unsigned assetOwners()const{unsigned mask=documentOwner<0?0:1u<<documentOwner;for(int i=0;i<renderEnd();++i)if(const auto&v=pool[i];v.active)for(const auto&t:v.tables)mask|=t.owners();return mask|retireOwners()|topologyOwners();}
  void reset(double rate) {
    bKeytrackMayExist=false;
    lfoFeedbackEverRouted=lfoFeedbackMayExist=false;
    LegacyEngine::reset(rate); sr=float(rate); invSr=1/sr;dcPole=float(std::exp(-2*3.14159265358979*5/rate));for(int c=0;c<3;++c)outputDcX[c]=outputDcY[c]=0;
    resetDistortion();distortionSources=0;distortionRouteCount=0;distortionNeedsEvaluation=false;
    filterRoute=0;dualEverUsed=false;dualControlFrames=0;eg2Tempo=120;
    widthRouteCount=0;widthSources=0;widthNeedsEvaluation=false;
    ampRouteCount=0;ampSources=0;ampNeedsEvaluation=false;ampBaseGainPending=false;ampLevelBits=NoRoutedAmpLevel;
    resetWidth();topologyFromLeft=topologyFromRight=0;topologyTailRemaining=topologyTailTotal=0;topologyPending=false;topologyEpoch=0;topologyIncomingWeight=1;topologyExtraRenders=0;topologyRetained.fill(-1);topologyRetainedOld.fill(-1);
    for(auto&r:retirePool)r.count=0;batchSaturated=false;steals=retireOverflows=0;
    sustainDown=sostenutoDown=false;state[Sustain]=state[Sostenuto]=0;
    lfoMotionState={};updateLfoFeatures();extraLfos={};firstLfoSeed=0x4c464f31;lfoValues={};for(int l=0;l<3;++l)extraLfos[l].seed+=l*0x9e3779b9u;
    pool={};poolEnd=0;retirementLaneFrames=0;groups={};intents={};groupLive=state[Unison]>0;groupSize=groupLive?0:1;groupLimit=8;topologyRemaining=0;topologyFrom=lastPreOutput=0;held={}; velocities={}; key=0; serial=0; seed=0x7853796e;numericalFaults=0;
    lfoPos=0;lfoPhaseAccumulator=previousLfoPhase=0;expandedLive=false;forceExpanded=false;previousSync=state[27]>=.5;previousSlope=state[28]>=.5;hostAnchor=true;effectivePhase=effectivePolarity=-1;polarityMix={};phaseMix={};transitionSamples=std::max(1,int(sr*.002));quietWindow=std::max(1,int(sr*.02)); lastHz=0; randomA=0; randomB=0;lfoTick=0;lfoIncrement=lfoIncrementStep=0; changed=true;coefficients=(1u<<24)-1;tuningDirty=true;routesDirty=true;noteSharingNeedsSettle=true;classify();
  }
  void set(int id,double value) {
    if(id<0 || id>=Count || id==AllNotesOff || id==AllSoundsOff || !valid(value))return;
    value=stepped(id,value);
    if(id>=LfoFeaturesFirst&&id<LfoFeaturesEnd){if(state[id]!=value){bool active=lfoFeaturesRequireExpanded;state[id]=value;updateLfoFeatures(id);if(active!=lfoFeaturesRequireExpanded)classify();}return;}
    if(lfoBase(id)==LfoPhase&&state[lfoFeature(lfoOwner(id),4)]!=0){state[lfoFeature(lfoOwner(id),4)]=0;updateLfoFeatures();classify();}
    if(id==DriveExtension){if(state[id]!=value){state[id]=value;requestDistortionEdit();classify();}return;}
    if(id==VoicesExtension){if(state[id]!=value){state[id]=value;changed=true;classify();}return;}
    if(id==Voices&&state[VoicesExtension]!=0){state[VoicesExtension]=0;changed=true;classify();}
    if(id>=PreDistortionCount&&id<PreVoicesCount){if(state[id]!=value){state[id]=value;requestDistortionEdit();if(id==DistMode)classify();}return;}
    if(id==DistLaw||id==DistQuality||id==DistOutput){if(state[id]!=value){state[id]=value;requestDistortionEdit();}return;}
    if(id==Sustain||id==Sostenuto){unshareNotes();setPedal(id,value);return;}
    if(morphBaseSource(id)){state[morphExtensionId(id)]=0;state[id]=value;return;}
    if(morphSourceExtension(id)){state[id]=value;return;}
    if(arpParameter(id)){state[id]=value;return;}   // the plugin's arp reads these; no voice or route effect
    if(arpSourceExtension(id)){if(state[id]!=value){state[id]=value;changed=true;routesDirty=true;classify();}return;}
    if((matrixSource(id)||sourceExtension(id))&&state[ArpSourceFirst+(matrixSource(id)?matrixSlot(id):id-SourceExtensionFirst)]!=0){state[ArpSourceFirst+(matrixSource(id)?matrixSlot(id):id-SourceExtensionFirst)]=0;changed=true;routesDirty=true;classify();}
    if(id==Width){state[id]=value;requestWidthTargets();return;}
    if(id==oscParam(0,3)||id==oscParam(1,3)){state[id]=value;return;}
    auto releaseS=[&](int slot){if(state[SustainRouteFirst+slot]!=0){state[SustainRouteFirst+slot]=0;changed=true;routesDirty=true;}};
    auto releaseB=[&](int slot){releaseS(slot);if(state[BFilterRouteFirst+slot]!=0){state[BFilterRouteFirst+slot]=0;changed=true;routesDirty=true;}};
    if(id>=BFilterRouteFirst&&id<PreDistortionCount)releaseS(id-BFilterRouteFirst);
    if(id>=PositionRouteFirst&&id<RasterFirst)releaseB(id-PositionRouteFirst);
    if(matrixDestination(id)||expandedDestination(id)|| (id>=DetuneRouteFirst&&id<PreFourLfoCount)){int slot=matrixDestination(id)?matrixSlot(id):expandedDestination(id)?id-ExpandedDestinationFirst:id-DetuneRouteFirst;if(state[PositionRouteFirst+slot]!=0){state[PositionRouteFirst+slot]=0;changed=true;routesDirty=true;}releaseB(slot);}
    if(legacyDestination(id)||expandedDestination(id)){
      int extension=DetuneRouteFirst+(legacyDestination(id)?(id-MatrixFirst)/3:id-ExpandedDestinationFirst);
      if(state[extension]!=0){state[extension]=0;changed=true;routesDirty=true;classify();}
    }
    if(legacyDestination(id)) {
      int extension=ExpandedDestinationFirst+(id-MatrixFirst)/3;
      if(state[extension]!=0){state[extension]=0;changed=true;routesDirty=true;classify();}
    }
    if(matrixSource(id)&&state[SourceExtensionFirst+matrixSlot(id)]!=0){state[SourceExtensionFirst+matrixSlot(id)]=0;routesDirty=true;changed=true;classify();}
    if(value==state[id])return;
    if((distortionSources||widthSources||ampSources)&&(id==30||id==31||id==Pressure)){
      const int source=id==30?8:id==31?6:7;
      if(distortionSources&(1u<<source))distortionNeedsEvaluation=true;
      if(widthSources&(1u<<source))widthNeedsEvaluation=true;
      if(ampSources&(1u<<source))ampNeedsEvaluation=true;
    }
    // A lone cutoff edit in a prepared, ungrouped expanded voice patch changes
    // only the authored A cutoff. Preserve the prepare generation: even after
    // a route is removed, a retained voice can still be finishing its control ramp.
    // Group sharing, sample-rate routes, pending edits and generation wrap use prepare().
    if(id==21&&!changed&&expandedLive&&!groupLive&&!sampleControl&&!filterRoute&&!dualControlFrames
       &&choicesGeneration!=UINT32_MAX){
      LegacyEngine::set(id,value);
      p[21]=float(physical(21,state[21]));
      cutoffBaseA=hzLaw?float(cutoffHzLaw(state[21])/440):p[21];
      ++choicesGeneration;
      lfoFeedbackMayExist|=lfoFeedbackEverRouted;
      requestWidthTargets();
      return;
    }
    // Spread is read per sample; it does not invalidate unrelated control caches.
    if(id==Detune){LegacyEngine::set(id,value);return;}
    if((id==27||id==28)&&!forceExpanded&&!expandedLive&&continuity().active){
      previousSync=state[27]>=.5;previousSlope=state[28]>=.5;forceExpanded=true;
    }
    if(stepsFor(id)>0&&id!=Unison)noteSharingNeedsSettle=true;
    LegacyEngine::set(id,value); changed=true;if(lfoBase(id)==LfoClock||lfoBase(id)==LfoPhase)updateLfoFeatures();
    if(id<24)coefficients|=1u<<id;
    if(id==30 || id==MasterTune || id==BendRange)tuningDirty=true;
    if((id>=MatrixFirst&&id<PreUnisonCount)||id>=DetuneRouteFirst)routesDirty=true;
    if(matrixSource(id)&&state[SourceExtensionFirst+matrixSlot(id)]!=0){state[SourceExtensionFirst+matrixSlot(id)]=0;routesDirty=true;}
    if(id>=36)classify();
  }
  void transport(double bpm,bool bpmValid,double songBeat,bool songValid,bool running=true) {
    bool changedTempo=tempo!=bpm || tempoValid!=(bpmValid && std::isfinite(bpm) && bpm>0);
    if(bpmValid&&std::isfinite(bpm)&&bpm>0)eg2Tempo=bpm;
    tempo=bpm; tempoValid=bpmValid && std::isfinite(bpm) && bpm>0;
    bool anchor=(running&&!playing)||(songValid&&std::isfinite(songBeat)&&(!beatValid||std::abs(songBeat-beat)>std::max(1.e-7,(bpmValid?bpm:120)/(60*sr)*2)));
    if(anchor){hostAnchor=true;for(auto &l:extraLfos)l.hostAnchor=true;}
    beat=songBeat; beatValid=songValid && std::isfinite(songBeat);
    playing=running;
    if(changedTempo){lfoTick=0;updateLfoFeatures();}
    if(state[LfoClock]>=.5 && !tempoValid)lfoIncrement=lfoIncrementStep=0;
  }
  void note(int n,bool down,float velocity=1,int id=-1,bool keepPitch=false) {
    // Note-off velocity is unused; invalid note-ons must not change gates or history.
    if(n<21 || n>96 || (down&&!valid(velocity)))return;
    if(down&&lfoFeaturesActive)for(auto &r:lfoMotionState){r.age=0;r.beatAge=0;r.onset=true;}
    unshareNotes();LegacyEngine::note(n,down||keepPitch);
    if(changed)prepare();
    if(!down&&topologyTailRemaining&&(!keepPitch||voiceMode==2))for(auto&v:topologyVoices)if(v.active&&v.note==n&&(id<0||v.noteId==id)){v.keyDown=false;if(!sustainDown&&!v.pedalLatched)release(v);}
    if(groupLive){groupNote(n,down,velocity,id);return;}
    bool wasHeld=key!=0; if(keepPitch&&!down&&voiceMode!=2)return; held[n]=down||keepPitch; if(down||!keepPitch)velocities[n]=std::clamp(velocity,0.f,1.f);
    if(voiceMode==2) {
      if(down) {
        Voice *chosen=nullptr;
        for(int i=0;i<voiceLimit;++i) if(!pool[i].active) { chosen=&pool[i];break; }
        bool handoff=false;
        if(!chosen) {chosen=&pool[polyVictim()];handoff=retireNote(int(chosen-pool.data()),1);}
        *chosen={}; trigger(*chosen,n,velocity,false,id);if(handoff)incomingHandoff(*chosen);
      } else for(auto &v:pool) if(v.active && v.note==n && (id<0 || v.noteId==id)){v.keyDown=false;if(!sustainDown&&!v.pedalLatched)release(v);}
    } else {
      int highestNote=highest();
      if(highestNote && (highestNote!=key || (down && n==highestNote)))
        trigger(pool[0],highestNote,velocities[highestNote],voiceMode==1 && wasHeld,id);
      else if(!highestNote)release(pool[0]);
    }
    key=highest();
  }
  void allOff() {
    unshareNotes();
    if(topologyTailRemaining)for(auto&v:topologyVoices)if(v.active){v.keyDown=v.pedalLatched=false;release(v);}
    LegacyEngine::allOff();intents={};for(auto&g:groups)g.gate=false;held={}; key=0;sustainDown=sostenutoDown=false;state[Sustain]=state[Sostenuto]=0;for(auto &v:pool)if(v.active){v.keyDown=v.pedalLatched=false;release(v);}
  }
  int activeVoices() const { int n=0;for(auto &v:pool)n+=v.active&&!v.retiring;return n; }
  float modulationPhase() const { return lfoPos; }
  bool usingLegacy() const { return !expandedLive&&!expanded&&!forceExpanded; }
  float outputLeft()const{return outputLeftValue;}
  float outputRight()const{return outputRightValue;}
  // Keep the original scalar loop free of SIMD eligibility/bit-mask work.
  // Its prelude and final ordered summing intentionally match next(). Changing
  // shared control or transition behavior requires updating both and parity tests.
#if defined(_MSC_VER)
  __declspec(noinline)
#endif
  float nextScalar() {
    batchSaturated=false;
    if(!expandedLive&&!expanded&&!forceExpanded){if(changed)prepare();refreshLfoModifierFeedback();lfoValue=lfoValues[0]=lfo();for(int l=1;l<4;++l)lfoValues[l]=lfo(l);if(beatValid&&tempoValid&&playing)beat+=tempo/(60*sr);LegacyEngine::next();preLimiterOutput=preOutputLeft=preOutputRight=lastOutputBeforeClamp;return finishOutput();}
    if(!expandedLive){
      auto c=continuity();expandedLive=true;
      if(c.active&&pool[0].active){if(pool[0].group>=0)groups[pool[0].group].noteCoherent=false;auto &v=pool[0];v.firstSample=false;std::copy_n(c.oscillator,2,v.phase);std::copy_n(c.highFilter,4,v.highFilter);v.highG=c.coefficient;v.damping=c.damping;v.resonanceStrength=c.strength;
        for(int e=0;e<2;++e){v.eg[e].value=v.eg[e].start=c.env[e];v.eg[e].stage=c.stage[e];v.eg[e].progress=0;}
        lfoPos=c.lfo;lfoPhaseAccumulator=c.lfo;
        v.cross.reset(0);v.mix.reset(0);v.types.reset(0);v.slope.reset(forceExpanded?previousSlope:state[28]>=.5);
        int topology=forceExpanded?previousSync:state[27]>=.5;v.topology.reset(topology);v.topologyPhase[topology]={v.phase[0],v.phase[1]};v.previousPulseDuty[topology]={c.pulseDuty[0],c.pulseDuty[1]};v.topologyWrapped[topology]=v.masterWrapped;
        if(voiceMode==2)for(int n=21;n<=96;++n)if(held[n]&&n!=v.note){
          for(int i=1;i<voiceLimit;++i)if(!pool[i].active){trigger(pool[i],n,velocities[n],false,-1);pool[i].audibility=0;break;}
        }
      }
    }
    if(changed)prepare();
    if(distortionControl.live()){
      if(distortionNeedsEvaluation)updateRoutedDistortion();
      distortionControl.advance();
    }
    refreshLfoModifierFeedback();
    if(!freeze){lfoValue=lfoValues[0]=lfo();for(int l=1;l<4;++l)lfoValues[l]=lfo(l);} if(beatValid && tempoValid && playing)beat+=tempo/(60*sr);
    selectSharedNotes();
    if(widthNeedsEvaluation)updateRoutedWidth();
    advanceWidth();
    const bool stereo=groupLive&&(widthStereoRequested||panRemaining!=0||panLeft[0]!=1||retiredStereo()||topologyStereo());
    float out=0,outLeft=0,outRight=0;std::array<float,MemberCapacity> groupOutput,groupLeft,groupRight,rendered;
#ifdef XSYNTH_POISON_SCRATCH
    auto poison=std::numeric_limits<float>::quiet_NaN();groupOutput.fill(poison);groupLeft.fill(poison);groupRight.fill(poison);rendered.fill(poison);
#endif
    const int end=renderEnd(),groupEnd=renderGroups();
    // Prepare every retained member before any packed read of the group.
    // Scalar rendering previously updated each member immediately before use.
    if(topologyTailRemaining)for(int i=0;i<end;++i)if(pool[i].active&&topologyRetainedOld[i]>=0)
      pool[i].detunePosition=topologyPositionFrom[i]+(topologyPositionTo[i]-topologyPositionFrom[i])*topologyProgress();
    // Clear only accumulator fields that this frame consumes. Four-float
    // stores stay inside the fixed pool (capacity is a multiple of16).
    if(groupLive){auto zero=_mm_setzero_ps();for(int g=0;g<groupEnd;g+=4){_mm_storeu_ps(groupOutput.data()+g,zero);if(stereo){_mm_storeu_ps(groupLeft.data()+g,zero);_mm_storeu_ps(groupRight.data()+g,zero);}}}
    // Every live member writes rendered[] before use; only a topology handoff
    // can read retained members outside the current live range.
    if(topologyTailRemaining)rendered.fill(0.f);
    for(int i=0;i<end;++i) {
      auto &v=pool[i];if(!v.active)continue;
      int group=v.group,member=v.member,members=v.members;Voice*shared=group>=0&&member>0&&groups[group].noteShared?&pool[group*groupSize]:nullptr;float weighted=renderVoice(v,shared);rendered[i]=weighted;
      if(group>=0){weighted/=members;groupOutput[group]+=weighted;if(stereo){groupLeft[group]+=weighted*panLeft[member];groupRight[group]+=weighted*panRight[member];}}
      else {out+=weighted;outLeft+=weighted;outRight+=weighted;}
    }
    if(groupLive)for(int g=0;g<groupEnd;++g)if(groups[g].active){
      auto &group=groups[g];float value=normalizeGroup(g,groupOutput[g]);
      float left=stereo?normalizeGroup(g,groupLeft[g]):value,right=stereo?normalizeGroup(g,groupRight[g]):value;
      if(group.fault){clearGroup(g);continue;}
      if(group.fade){float t=1-float(group.fade)/transitionSamples;value=group.previous*(1-t)+value*t;left=group.previousLeft*(1-t)+left*t;right=group.previousRight*(1-t)+right*t;--group.fade;}
      group.last=value;group.lastLeft=left;group.lastRight=right;out+=value;outLeft+=left;outRight+=right;
      if(group.noteFinished||(group.noteShared&&groupQuiet(g))){clearGroup(g);continue;}
      bool live=false;for(int m=0;m<groupSize;++m)live|=pool[g*groupSize+m].active;
      if(!live)group={};
    }
    while(poolEnd&&!pool[poolEnd-1].active)--poolEnd;
    renderTopologyTransition(out,outLeft,outRight,rendered);
    if(smoothSteals)renderRetirements(out,outLeft,outRight);
    if(distortionControl.live())distortionControl.finish();
    if(ampNeedsEvaluation)updateRoutedAmp(lfoValues);
    preLimiterOutput=out*gain;
    preOutputLeft=stereo?outLeft*gain:preLimiterOutput;preOutputRight=stereo?outRight*gain:preLimiterOutput;
    if(topologyRemaining){float t=1-float(topologyRemaining)/transitionSamples;preLimiterOutput=topologyFrom*(1-t)+preLimiterOutput*t;preOutputLeft=topologyFromLeft*(1-t)+preOutputLeft*t;preOutputRight=topologyFromRight*(1-t)+preOutputRight*t;if(!--topologyRemaining&&topologyPending)changed=true;}
    return finishOutput();
  }
  #ifdef XSYNTH_WORKER_THREADS
  // ---- Worker-thread candidate, sub-block version (2026-12-06) ----
  // A sub-block of up to 64 event-free samples runs in three steps:
  // 1. the serial prefix of every sample (distortion control, the 4 LFOs, beat,
  //    stereo width) on the calling thread, storing what members read per sample;
  // 2. whole note groups on worker shares, each group rendering all samples:
  //    its part of selectSharedNotes, its member loop and its group suffix,
  //    exactly as next() does them, into per-sample group results;
  // 3. the serial suffix of every sample on the calling thread: groups are
  //    summed in ascending order, then gain and output, as in next().
  // Only one hand-off per sub-block instead of one per sample. When any state
  // couples notes within a sample (LFO feedback routes, topology switches,
  // smooth-steal fades, distortion ramps, voices outside their group) the
  // sub-block falls back to next(), so the output is bit-identical either way.
  struct BlockFrame{float lfo0=0;decltype(lfoValues) lfo{};int dual=0;bool stereo=false;std::array<float,8> panL{},panR{};};
  struct GroupSample{float value=0,left=0,right=0;bool live=false;};
  static constexpr int MaxBlock=64;
  std::array<BlockFrame,MaxBlock> blockFrames{};
  // [group][sample]: each group writes only its own run of cache lines.
  struct alignas(64) GroupBlock{std::array<GroupSample,MaxBlock> samples{};};
  std::array<GroupBlock,MemberCapacity> blockGroups{};
  GroupRunner*workers=nullptr;
  unsigned long long parallelSamples=0,serialSamples=0;
  std::array<unsigned long long,MemberCapacity> blockHazards{};
  struct BlockJob{Engine*engine;int count;int groupCount;int shares;std::array<int,MemberCapacity> group,order;std::atomic<int> next{0};};
  // Notes do not cost the same (pitch, routes, sharing), so groups are handed
  // out costliest first (last sub-block's time) to whichever share is free.
  std::array<unsigned long long,MemberCapacity> groupCost{};
  unsigned&faultCounter(){if(workerFaultSink)return *workerFaultSink;return numericalFaults;}
  static void blockShare(void*context,int){auto&j=*static_cast<BlockJob*>(context);
    for(int q;(q=j.next.fetch_add(1,std::memory_order_relaxed))<j.groupCount;){const int g=j.order[q];
      const unsigned long long start=__rdtsc();j.engine->renderGroupBlock(g,j.count);j.engine->groupCost[g]=__rdtsc()-start;}}
  static bool distortionSteady(const distortion::Control&c){
    return !c.live()||(c.drive.remaining==0&&c.mix.remaining==0&&c.trim.remaining==0&&c.placementGain.remaining==0&&c.placementPhase==0&&c.requestedPlace==c.place&&c.fadeRemaining==0&&c.pending==c.mode[c.active]&&c.pendingLaw==c.law[c.active]&&c.pendingQuality==c.quality[c.active]);}
  // Every condition is decided from the state at the start of the sub-block and
  // cannot change inside it without a host event (which ends the sub-block).
  bool blockEligible(BlockJob&job)const{
#ifdef XSYNTH_DISCRETE_DIAGNOSTICS
    // Global diagnostic counters are not concurrent accumulators.
    return false;
#endif
    // A capture tap is a single global accumulator, so keep offline capture serial.
    if(!canAttemptWorkerBlock())return false;
    if(topologyRemaining||topologyTailRemaining||topologyPending)return false;
    if((routeDestinations&(LfoModifierMask|LfoFeedbackMask))||lfoRouteCount||lfoModifierFeedbackMayExist||lfoFeedbackMayExist)return false; // LFO2-4 target routes read every voice
    // Workers read one shared distortion configuration per span. An LFO can
    // retarget its coefficients on the next sample even with settled ramps.
    if(!distortionSteady(distortionControl)||(distortionNeedsEvaluation&&distortionControl.live()))return false;
    for(const auto&r:retirePool)if(r.count)return false;
    job.groupCount=0;int lastGroup=-1;
    for(int i=0;i<MemberCapacity;++i)if(const auto&v=pool[i];v.active){
      if(i>=poolEnd||v.group<0||v.group!=i/groupSize||!groups[v.group].active)return false;
      if(v.group!=lastGroup)job.group[job.groupCount++]=lastGroup=v.group;
    }
    if(job.groupCount<2)return false;
    for(int g=0;g<MemberCapacity;++g){const auto&group=groups[g];
      if(group.noteShared&&!pool[g*groupSize].active)return false;   // would unshare every group
      if(group.active&&(lastGroup<0||std::find(job.group.begin(),job.group.begin()+job.groupCount,g)==job.group.begin()+job.groupCount))return false;}
    return true;
  }
  // selectSharedNotes() restricted to one group. The global branch that
  // unshares every group cannot trigger inside a sub-block (blockEligible
  // excludes it at the start; inside, a shared leader only stops together with
  // its group); blockHazards counts it if it ever does.
  void selectSharedGroup(int g){
    if(groupSize<2)return;
    auto&group=groups[g];auto&leader=pool[g*groupSize];
    if(!noteSharingEnabled||!liveNoteSharingSafe||topologyRemaining){
      if(g<std::min(groupLimit,renderGroups())&&group.noteShared){
        for(int m=1;m<groupSize;++m)if(pool[g*groupSize+m].active){auto&v=pool[g*groupSize+m];copyNoteState(v,leader);if(group.discreteShared){v.cross=leader.cross;v.mix=leader.mix;v.types=leader.types;v.slope=leader.slope;v.choicesGeneration=leader.choicesGeneration;v.resonanceStrength=leader.resonanceStrength;v.resonanceStep=leader.resonanceStep;}}
        group.noteShared=false;group.discreteShared=false;
      }
      return;
    }
    if(g>=std::min(groupLimit,renderGroups()))return;
    if(group.noteShared&&!leader.active){++blockHazards[g];return;}
    if(group.sharingDelay){--group.sharingDelay;return;}
    if(!group.active||group.noteShared||!group.noteCoherent)return;
    bool ready=leader.active&&leader.control!=0&&!leader.firstSample;
    for(int m=0;m<groupSize&&ready;++m){const auto&v=pool[g*groupSize+m];ready=v.active&&!v.retiring&&(!v.topology.remaining||sharedDirectionControl)&&(!v.cross.remaining||sharedDiscreteControls)&&(!v.mix.remaining||sharedDiscreteControls)&&!v.types.remaining&&!v.slope.remaining;
      for(int o=0;o<2;++o){ready=ready&&!v.engines[o].remaining;
        if(sharedWaveControls)ready=ready&&!std::memcmp(&v.waves[o],&leader.waves[o],sizeof(v.waves[o]));
        else ready=ready&&!v.waves[o].remaining;}
      if(ready&&sharedDiscreteControls&&m){ready=v.resonanceStrength==leader.resonanceStrength&&v.resonanceStep==leader.resonanceStep&&v.selection==leader.selection&&!std::memcmp(&v.cross,&leader.cross,sizeof(v.cross))&&!std::memcmp(&v.mix,&leader.mix,sizeof(v.mix))&&!std::memcmp(&v.types,&leader.types,sizeof(v.types))&&!std::memcmp(&v.slope,&leader.slope,sizeof(v.slope));if(!ready)XS_DISCRETE_COUNT(5,1);}}
    group.noteShared=ready;group.discreteShared=ready&&sharedDiscreteControls;
  }
  // One note group for every sample of the sub-block: the member loop and group
  // suffix of next(), unchanged except that sums stay in this group's scalars.
  void renderGroupBlock(int g,int count){
    const int first=g*groupSize,last=first+groupSize;
    for(int k=0;k<count;++k){
      const auto&f=blockFrames[k];auto&result=blockGroups[g].samples[k];result.live=false;
      for(int i=first;i<last;++i)pool[i].frame=uint8_t(k+1);
      selectSharedGroup(g);
      float groupOutput=0,groupLeft=0,groupRight=0;std::array<float,MemberCapacity> rendered;BatchMask batchReady;
      const bool stereo=f.stereo;
      for(int i=first;i<last;++i){
        auto &v=pool[i];if(!v.active)continue;
        int group=v.group,member=v.member,members=v.members;Voice*shared=member>0&&groups[group].noteShared?&pool[group*groupSize]:nullptr;
        if(member==0&&groups[group].noteShared&&groupSize>=4&&!sharedWaveControls&&fullBatchReady(i,v)){
          advanceSharedNote(v);
          renderBatch<4,true>(i,v,rendered.data()+i);
          if(groupSize==8)renderBatch<4,true>(i+4,v,rendered.data()+i+4);
          for(int lane=0;lane<groupSize;++lane){
            const auto&m=pool[i+lane];if(lane&&!m.active)continue;
            const int cnt=lane?m.members:members,pan=lane?m.member:member;
            float weighted=rendered[i+lane];weighted/=cnt;
            groupOutput+=weighted;
            if(stereo){groupLeft+=weighted*f.panL[pan];groupRight+=weighted*f.panR[pan];}
          }
          i+=groupSize-1;continue;
        }
        if(shared&&!batchReady.test(i)&&(member==1||member==5)){
          int available=groupSize-member;
          if(available>=4&&renderBatch<4>(i,*shared,rendered.data()+i))batchReady.set(i,15u);
          else if(available==3&&renderBatch<3>(i,*shared,rendered.data()+i))batchReady.set(i,7u);
        }
        float weighted=batchReady.test(i)?rendered[i]:renderVoice(v,shared);rendered[i]=weighted;
        weighted/=members;groupOutput+=weighted;if(stereo){groupLeft+=weighted*f.panL[member];groupRight+=weighted*f.panR[member];}
      }
      if(!groups[g].active)continue;
      auto &group=groups[g];float value=normalizeGroup(g,groupOutput);
      float left=stereo?normalizeGroup(g,groupLeft):value,right=stereo?normalizeGroup(g,groupRight):value;
      if(group.fault){clearGroup(g);continue;}
      if(group.fade){float t=1-float(group.fade)/transitionSamples;value=group.previous*(1-t)+value*t;left=group.previousLeft*(1-t)+left*t;right=group.previousRight*(1-t)+right*t;--group.fade;}
      group.last=value;group.lastLeft=left;group.lastRight=right;result={value,left,right,true};
      if(group.noteFinished||(group.noteShared&&groupQuiet(g))){clearGroup(g);continue;}
      bool live=false;for(int m=0;m<groupSize;++m)live|=pool[g*groupSize+m].active;
      if(!live)group={};
    }
    for(int i=first;i<last;++i)pool[i].frame=0;
  }
  void attachWorkers(GroupRunner*w){workers=w;}
  unsigned long long parallelSampleCount()const{return parallelSamples;}
  unsigned long long serialSampleCount()const{return serialSamples;}
  unsigned long long blockHazardCount()const{unsigned long long count=0;for(auto n:blockHazards)count+=n;return count;}
  // Renders up to n (<=64) samples that contain no host event and returns how
  // many it rendered: all n on the parallel path, otherwise 1 through next().
  // Cheap necessary condition, evaluated after the current frame's events.
  // False implies blockEligible() would reject every multi-sample span.
  bool canAttemptWorkerBlock() const {
    return !capture&&workers&&groupLive&&groupSize>=4&&expandedLive&&!changed;
  }
  int nextBlock(float*left,float*right,int n){
    auto serial=[&]{next();left[0]=outputLeftValue;right[0]=outputRightValue;++serialSamples;return 1;};
    if(n<2||!canAttemptWorkerBlock())return serial();
    BlockJob job;job.engine=this;
    if(!blockEligible(job))return serial();
    n=std::min(n,MaxBlock);job.count=n;job.shares=std::min(job.groupCount,workers->shares());
    for(int q=0;q<job.groupCount;++q){int g=job.group[q],p=q;while(p>0&&groupCost[job.order[p-1]]<groupCost[g]){job.order[p]=job.order[p-1];--p;}job.order[p]=g;}
    for(int k=0;k<n;++k){   // serial prefix of next(), minus selectSharedNotes (per group, in step 2)
      batchSaturated=false;
      if(distortionControl.live())distortionControl.advance();
      refreshLfoModifierFeedback();
      lfoValue=lfoValues[0]=lfo();for(int l=1;l<4;++l)lfoValues[l]=lfo(l); if(beatValid && tempoValid && playing)beat+=tempo/(60*sr);
      if(widthNeedsEvaluation)updateRoutedWidth();
      advanceWidth();
      auto&f=blockFrames[k];f.lfo0=lfoValue;f.lfo=lfoValues;f.dual=dualControlFrames;
      f.stereo=groupLive&&(widthStereoRequested||panRemaining!=0||panLeft[0]!=1||retiredStereo()||topologyStereo());f.panL=panLeft;f.panR=panRight;
    }
    workers->run(&Engine::blockShare,&job);
    if(unsigned faults=workers->takeFaults())numericalFaults+=faults;
    static const std::array<float,MemberCapacity> noRendered{};
    for(int k=0;k<n;++k){   // serial suffix of next()
      const bool stereo=blockFrames[k].stereo;float out=0,outLeft=0,outRight=0;
      for(int q=0;q<job.groupCount;++q){const auto&r=blockGroups[job.group[q]].samples[k];if(r.live){out+=r.value;outLeft+=r.left;outRight+=r.right;}}
      renderTopologyTransition(out,outLeft,outRight,noRendered);
      if(smoothSteals)renderRetirements(out,outLeft,outRight);
      if(distortionControl.live())distortionControl.finish();
      if(ampNeedsEvaluation)updateRoutedAmp(blockFrames[k].lfo);
      preLimiterOutput=out*gain;
      preOutputLeft=stereo?outLeft*gain:preLimiterOutput;preOutputRight=stereo?outRight*gain:preLimiterOutput;
      finishOutput();left[k]=outputLeftValue;right[k]=outputRightValue;
    }
    while(poolEnd&&!pool[poolEnd-1].active)--poolEnd;
    parallelSamples+=n;return n;
  }
#else
  // Without the candidate option: the same API, one sample per call through next().
  int nextBlock(float*left,float*right,int){next();left[0]=outputLeftValue;right[0]=outputRightValue;return 1;}
#endif
  float next() {
    if(!groupLive||groupSize<4)return nextScalar();
    batchSaturated=false;
    if(!expandedLive&&!expanded&&!forceExpanded){if(changed)prepare();refreshLfoModifierFeedback();lfoValue=lfoValues[0]=lfo();for(int l=1;l<4;++l)lfoValues[l]=lfo(l);if(beatValid&&tempoValid&&playing)beat+=tempo/(60*sr);LegacyEngine::next();preLimiterOutput=preOutputLeft=preOutputRight=lastOutputBeforeClamp;return finishOutput();}
    if(!expandedLive){
      auto c=continuity();expandedLive=true;
      if(c.active&&pool[0].active){if(pool[0].group>=0)groups[pool[0].group].noteCoherent=false;auto &v=pool[0];v.firstSample=false;std::copy_n(c.oscillator,2,v.phase);std::copy_n(c.highFilter,4,v.highFilter);v.highG=c.coefficient;v.damping=c.damping;v.resonanceStrength=c.strength;
        for(int e=0;e<2;++e){v.eg[e].value=v.eg[e].start=c.env[e];v.eg[e].stage=c.stage[e];v.eg[e].progress=0;}
        lfoPos=c.lfo;lfoPhaseAccumulator=c.lfo;
        v.cross.reset(0);v.mix.reset(0);v.types.reset(0);v.slope.reset(forceExpanded?previousSlope:state[28]>=.5);
        int topology=forceExpanded?previousSync:state[27]>=.5;v.topology.reset(topology);v.topologyPhase[topology]={v.phase[0],v.phase[1]};v.previousPulseDuty[topology]={c.pulseDuty[0],c.pulseDuty[1]};v.topologyWrapped[topology]=v.masterWrapped;
        if(voiceMode==2)for(int n=21;n<=96;++n)if(held[n]&&n!=v.note){
          for(int i=1;i<voiceLimit;++i)if(!pool[i].active){trigger(pool[i],n,velocities[n],false,-1);pool[i].audibility=0;break;}
        }
      }
    }
    if(changed)prepare();
    if(distortionControl.live()){
      if(distortionNeedsEvaluation)updateRoutedDistortion();
      distortionControl.advance();
    }
    refreshLfoModifierFeedback();
    if(!freeze){lfoValue=lfoValues[0]=lfo();for(int l=1;l<4;++l)lfoValues[l]=lfo(l);} if(beatValid && tempoValid && playing)beat+=tempo/(60*sr);
    selectSharedNotes();
    if(widthNeedsEvaluation)updateRoutedWidth();
    advanceWidth();
    const bool stereo=groupLive&&(widthStereoRequested||panRemaining!=0||panLeft[0]!=1||retiredStereo()||topologyStereo());
    float out=0,outLeft=0,outRight=0;std::array<float,MemberCapacity> groupOutput,groupLeft,groupRight,rendered;
#ifdef XSYNTH_POISON_SCRATCH
    auto poison=std::numeric_limits<float>::quiet_NaN();groupOutput.fill(poison);groupLeft.fill(poison);groupRight.fill(poison);rendered.fill(poison);
#endif
    const int end=renderEnd(),groupEnd=renderGroups();
    // Prepare every retained member before any packed read of the group.
    // Scalar rendering previously updated each member immediately before use.
    if(topologyTailRemaining)for(int i=0;i<end;++i)if(pool[i].active&&topologyRetainedOld[i]>=0)
      pool[i].detunePosition=topologyPositionFrom[i]+(topologyPositionTo[i]-topologyPositionFrom[i])*topologyProgress();
    // Clear only accumulator fields that this frame consumes. Four-float
    // stores stay inside the fixed pool (capacity is a multiple of16).
    if(groupLive){auto zero=_mm_setzero_ps();for(int g=0;g<groupEnd;g+=4){_mm_storeu_ps(groupOutput.data()+g,zero);if(stereo){_mm_storeu_ps(groupLeft.data()+g,zero);_mm_storeu_ps(groupRight.data()+g,zero);}}}
    // Every live member writes rendered[] before use; only a topology handoff
    // can read retained members outside the current live range.
    if(topologyTailRemaining)rendered.fill(0.f);
    BatchMask batchReady;
    for(int i=0;i<end;++i) {
      auto &v=pool[i];if(!v.active)continue;
      int group=v.group,member=v.member,members=v.members;Voice*shared=group>=0&&member>0&&groups[group].noteShared?&pool[group*groupSize]:nullptr;
      if(group>=0&&member==0&&groups[group].noteShared&&groupSize>=4&&!sharedWaveControls&&fullBatchReady(i,v)){
        advanceSharedNote(v);
        renderBatch<4,true>(i,v,rendered.data()+i);
        if(groupSize==8)renderBatch<4,true>(i+4,v,rendered.data()+i+4);
        // Consume a completed stack in its original scalar summation order.
        // Preserve the leader's pre-render metadata and follower fault skipping.
        for(int lane=0;lane<groupSize;++lane){
          const auto&m=pool[i+lane];if(lane&&!m.active)continue;
          const int count=lane?m.members:members,pan=lane?m.member:member;
          float weighted=rendered[i+lane];weighted/=count;
          groupOutput[group]+=weighted;
          if(stereo){groupLeft[group]+=weighted*panLeft[pan];groupRight[group]+=weighted*panRight[pan];}
        }
        i+=groupSize-1;continue;
      }
      if(shared&&!batchReady.test(i)&&(member==1||member==5)){
        int available=groupSize-member;
        if(available>=4&&renderBatch<4>(i,*shared,rendered.data()+i))batchReady.set(i,15u);
        else if(available==3&&renderBatch<3>(i,*shared,rendered.data()+i))batchReady.set(i,7u);
      }
      float weighted=batchReady.test(i)?rendered[i]:renderVoice(v,shared);rendered[i]=weighted;
      if(group>=0){weighted/=members;groupOutput[group]+=weighted;if(stereo){groupLeft[group]+=weighted*panLeft[member];groupRight[group]+=weighted*panRight[member];}}
      else {out+=weighted;outLeft+=weighted;outRight+=weighted;}
    }
    if(groupLive)for(int g=0;g<groupEnd;++g)if(groups[g].active){
      auto &group=groups[g];float value=normalizeGroup(g,groupOutput[g]);
      float left=stereo?normalizeGroup(g,groupLeft[g]):value,right=stereo?normalizeGroup(g,groupRight[g]):value;
      if(group.fault){clearGroup(g);continue;}
      if(group.fade){float t=1-float(group.fade)/transitionSamples;value=group.previous*(1-t)+value*t;left=group.previousLeft*(1-t)+left*t;right=group.previousRight*(1-t)+right*t;--group.fade;}
      group.last=value;group.lastLeft=left;group.lastRight=right;out+=value;outLeft+=left;outRight+=right;
      if(group.noteFinished||(group.noteShared&&groupQuiet(g))){clearGroup(g);continue;}
      bool live=false;for(int m=0;m<groupSize;++m)live|=pool[g*groupSize+m].active;
      if(!live)group={};
    }
    while(poolEnd&&!pool[poolEnd-1].active)--poolEnd;
    renderTopologyTransition(out,outLeft,outRight,rendered);
    if(smoothSteals)renderRetirements(out,outLeft,outRight);
    if(distortionControl.live())distortionControl.finish();
    if(ampNeedsEvaluation)updateRoutedAmp(lfoValues);
    preLimiterOutput=out*gain;
    preOutputLeft=stereo?outLeft*gain:preLimiterOutput;preOutputRight=stereo?outRight*gain:preLimiterOutput;
    if(topologyRemaining){float t=1-float(topologyRemaining)/transitionSamples;preLimiterOutput=topologyFrom*(1-t)+preLimiterOutput*t;preOutputLeft=topologyFromLeft*(1-t)+preOutputLeft*t;preOutputRight=topologyFromRight*(1-t)+preOutputRight*t;if(!--topologyRemaining&&topologyPending)changed=true;}
    return finishOutput();
  }
private:
  float finishOutput() {
    // 5 Hz DC blocker on the output (approved 12-06): a narrow pulse was up to 89% DC.
    // Same pole as the mixer blocker; -0.26 dB at 20 Hz, nothing measurable from 80 Hz.
    auto block=[&](float&x,int c){float y=x-outputDcX[c]+dcPole*outputDcY[c];outputDcX[c]=x;if(x==0&&std::abs(y)<1e-7f)y=0;outputDcY[c]=y;x=y;};
    block(preLimiterOutput,0);block(preOutputLeft,1);block(preOutputRight,2);
    // Guard after the DC filter: nonfinite input and arithmetic overflow must
    // both silence the frame and clear filter history, not leave a poisoned tail.
    // Finite output is preserved; this is not a level-dependent limiter.
    if(!std::isfinite(preLimiterOutput)||!std::isfinite(preOutputLeft)||!std::isfinite(preOutputRight)){
      ++numericalFaults;preLimiterOutput=preOutputLeft=preOutputRight=0;
      for(int c=0;c<3;++c)outputDcX[c]=outputDcY[c]=0;
    }
    lastPreOutput=preLimiterOutput;
    const bool powered=state[29]>=.5;
    outputLeftValue=powered?preOutputLeft:0;outputRightValue=powered?preOutputRight:0;
    return powered?preLimiterOutput:0;
  }
};
} // namespace xs
// The class-local included fragments may also be used by frozen serial test
// engines. Do not leak worker-only frame or alignment helpers into those.
#undef XS_LFO0
#undef XS_LFOV
#undef XS_DUALFRAMES
#undef XS_FAULTS
#undef XS_THREAD_ALIGN

