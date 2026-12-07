// GPL-2.0-or-later. Original Xsynth (C) 1999 S. J. Brookes.
#include "ParamText.h"
#ifdef XSYNTH_WORKER_THREADS
#include "GroupWorkers.h"
#include <memory>
#include <vector>
#include <algorithm>
#endif
#include "Core.h"
#include "Morph.h"
#include "Arp.h"
#include "ArpScheduler.h"
#include "ArpSlotHost.h"
#include "ArpMatrixModulation.h"
#include "NewInstanceDefaults.h"
#include "OutputProtect.h"
#include "ProtectState.h"
#include <atomic>
#include "Editor.h"
#include "Version.h"
#include "StateExchange.h"
#include "DocumentExchange.h"
#include "ProductIdentity.h"
#include <xmmintrin.h>
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/common/pluginview.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "public.sdk/source/vst/vsteditcontroller.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <future>
using namespace Steinberg;
using namespace Steinberg::Vst;
namespace {
constexpr ParamID AllNotesOff = xs::AllNotesOff, AllSoundsOff = xs::AllSoundsOff;
using xs::HostParameterCount;
static_assert(std::atomic<bool>::is_always_lock_free,"PROTECT flag must remain lock-free");
static_assert(std::atomic<double>::is_always_lock_free,"GUI clock telemetry must remain lock-free");
const FUID ProcessorID(0x7923268C, 0x1C9D43DE, 0xAA65DAAC, 0x78C5232D);
const FUID ControllerID(0x0C0B572A, 0x7CD34DC5, 0x95F21C41, 0x22650E26);
bool load(IBStream *stream,xs::State&state,xs::table::Document* assets=nullptr,bool* protect=nullptr){try{
  std::vector<uint8_t> bytes(8);int32 n=0;
  if(!stream||stream->read(bytes.data(),8,&n)!=kResultOk||n!=8)return false;
  size_t total=0;
  if(!std::memcmp(bytes.data(),"XSED\7\0\0\0",8)){
    bytes.resize(32);if(stream->read(bytes.data()+8,24,&n)!=kResultOk||n!=24)return false;
    total=xs::documentState::u32(bytes.data()+12);if(total<32||total>xs::table::MaxStateBytes)return false;
  }else{int count=xs::stateValueCount(bytes.data());if(!count)return false;total=8+size_t(count)*8;}
  size_t header=bytes.size();bytes.resize(total);
  if(stream->read(bytes.data()+header,int32(total-header),&n)!=kResultOk||n!=total-header)return false;
  xs::table::Document doc;auto prepared=std::async(std::launch::async,[&]{return xs::decodeDocument(bytes.data(),bytes.size(),state,doc);});if(!prepared.get())return false;
  bool enabled=false;if(!xs::protect::readHost(bytes,enabled))return false;
  if(protect)*protect=enabled;
  if(assets)*assets=std::move(doc);return true;
}catch(...){return false;}
}
struct DenormalGuard {
 unsigned previous=_mm_getcsr();
 DenormalGuard(){_mm_setcsr(previous|0x8040);}
 ~DenormalGuard(){_mm_setcsr(previous);}
};
class Processor : public AudioEffect {
  xs::Engine engine;
  xs::morph::Runtime morph; // MORPH layer between host writes and the engine (inert with no snapshots)
  xs::morph::TickClock morphTick;
  uint32_t morphNoise=0x6d6f7270;
  std::atomic<double> morphShown{-1},morphShownY{0};       // live position for the editor (-1 = inactive)
  std::atomic<int> morphAuditionPoint{-1};  // editor EDIT: snapshot 0..3; HOLD: 4..7 (impulse glide); -1 = live
  xs::protect::Engine protection;
  // ARP between note input and the engine: pass-through when OFF. Runs in chunks of <= 64 samples
  // (Arp.h contract), so its output never exceeds MinOutCapacity events per chunk.
  xs::arp::Engine arp;
  std::array<xs::arp::Out,xs::arp::MinOutCapacity> arpOut{};
  xs::arp::HostInputs arpIn{};
  int arpOutCount=0,arpOutNext=0,arpChunkStart=0,arpChunkEnd=0;
  xs::arp::SlotTransition slotTransition;
  xs::arp::SlotSelection slotSelection;
  std::atomic<uint32_t> arpMonitor{xs::arp::MonitorSnapshot{}.pack()};
  uint16_t arpMonitorSequence=0;
  xs::arp::learn::Capture arpLearnCapture;uint64_t learnRevision=uint64_t(-1),learnGeneration=uint64_t(-1);
  void invalidateArpMonitor(){auto m=xs::arp::MonitorSnapshot::unpack(arpMonitor.load(std::memory_order_relaxed));m.unavailable();arpMonitor.store(m.pack(),std::memory_order_relaxed);}
  static_assert(std::atomic<uint32_t>::is_always_lock_free,"ARP slot telemetry must remain lock-free");
  unsigned slotExplicitWrites=0;
  xs::arp::SustainRouter sustainRouter;
  void arpReset(){invalidateArpMonitor();arpLearnCapture.publish(0,{});learnRevision=learnGeneration=uint64_t(-1);arp.panic();arpOutCount=arpOutNext=0;arpChunkStart=arpChunkEnd=0;slotTransition.reset();sustainRouter.reset();engine.setArpMods(0,0);}
  xs::arp::matrix::Values arpMatrixValues;
  void arpSettings(){
    using namespace xs; const auto &s=engine.state; auto &a=arp.settings;
    a.state=arp::State(discrete(ArpState,s[ArpState]));
    arpMatrixValues={};
    if(a.state!=arp::State::Off&&engine.arpMatrixSlots())arpMatrixValues=arp::matrix::evaluate(s,engine.arpMatrixTargets(),engine.arpMatrixSlots(),[&](int l){return engine.morphLfo(l);});
    a.order=arp::Order(discrete(ArpOrder,s[ArpOrder]));
    a.stepBeats=ArpRateBeats[discrete(ArpRate,s[ArpRate])];a.octaves=1+discrete(ArpOctaves,s[ArpOctaves]);
    a.octOrder=arp::OctOrder(discrete(ArpOctOrder,s[ArpOctOrder]));a.gate=arpGate(arpMatrixValues.effective(ArpGate,s[ArpGate]));a.swing=arpSwing(s[ArpSwing]);
    a.chance=arpMatrixValues.effective(ArpChance,s[ArpChance]);a.velocity=arp::VelSource(discrete(ArpVelocity,s[ArpVelocity]));a.restart=arp::Restart(discrete(ArpRestart,s[ArpRestart]));
    a.fill=s[ArpFill]>=.5;a.transpose=discrete(ArpTranspose,s[ArpTranspose])-24;a.scaleRoot=discrete(ArpScaleRoot,s[ArpScaleRoot]);
    a.scale=arp::Scale(discrete(ArpScale,s[ArpScale]));a.degrees=s[ArpNoteMode]>=.5;a.accent=arpMatrixValues.effective(ArpAccent,s[ArpAccent]);
    a.chord=discrete(ArpChord,s[ArpChord])-1;a.chordMode=arp::chords::Mode(discrete(ArpChordMode,s[ArpChordMode]));a.chordShape=discrete(ArpChordShape,s[ArpChordShape]);
    a.chordVoice=arp::chords::Voicing(discrete(ArpChordVoice,s[ArpChordVoice]));a.chordInv=discrete(ArpChordInv,s[ArpChordInv]);
  }
  static void onArpSlot(void* context,int offset,int slot,const xs::arp::Pattern::Play*play,const xs::arp::Settings&before,xs::arp::Settings&after){
    auto&self=*static_cast<Processor*>(context);
    self.slotTransition.prepare(offset,slot,play,offset==0?self.slotExplicitWrites:0,before,after,[&](int id,double value){
      // ARP may precompute future samples. MORPH position is constant across
      // each chunk; preview the effective value without changing live state.
      return self.arpMatrixValues.effective(id,self.morph.previewBaseWrite(id,value));
    });
  }
  std::atomic<bool> protectEnabled{true}; // New instances ON; old host states without metadata restore OFF.
  const xs::table::Bank* factory=&xs::table::factoryBank();
  std::atomic<double> editorTempo{120},editorRate{44100};
  bool wasPlaying = false;
  xs::DocumentExchange states;
  std::mutex preparationOnly;
  uint64_t stateGeneration=0;

public:
  Processor() { arp.setSlotHook({this,onArpSlot});setControllerClass(ControllerID);engine.state=xs::newInstanceState();states.restore(engine.state);engine.setAssets(&xs::table::factoryBank());protection.prepare(44100,1,20,-1,true); }
  uint32 PLUGIN_API getLatencySamples() override {return uint32(protection.latency);}
  uint32 PLUGIN_API getProcessContextRequirements() override {
    return IProcessContextRequirements::kNeedTempo | IProcessContextRequirements::kNeedProjectTimeMusic |
           IProcessContextRequirements::kNeedTransportState | IProcessContextRequirements::kNeedBarPositionMusic |
           IProcessContextRequirements::kNeedTimeSignature;
  }
  static FUnknown *create(void *) { return static_cast<IAudioProcessor *>(new Processor); }
  tresult PLUGIN_API initialize(FUnknown *c) override {
    auto r = AudioEffect::initialize(c);
    if (r != kResultOk)
      return r;
    addAudioOutput(STR16("Stereo Out"), SpeakerArr::kStereo);
    addEventInput(STR16("MIDI In"), 1);
    return kResultOk;
  }
  tresult PLUGIN_API setBusArrangements(SpeakerArrangement *in, int32 ni, SpeakerArrangement *out,
                                        int32 no) override {
    if (ni != 0 || no != 1 || (out[0] != SpeakerArr::kStereo && out[0] != SpeakerArr::kMono))
      return kResultFalse;
    return AudioEffect::setBusArrangements(in, ni, out, no);
  }
  tresult PLUGIN_API canProcessSampleSize(int32 size) override {
    return size == kSample32 || size == kSample64 ? kResultTrue : kResultFalse;
  }
  tresult PLUGIN_API setupProcessing(ProcessSetup &s) override {
    if (!std::isfinite(s.sampleRate) || s.sampleRate < 1)
      return kResultFalse;
    engine.reset(s.sampleRate);morph.setSampleRate(s.sampleRate);morphTick.reset();editorTempo.store(120,std::memory_order_relaxed);editorRate.store(s.sampleRate,std::memory_order_relaxed);
    // Bounded recovery avoids a long exponential attenuation tail after a rare peak.
    protection.prepare(s.sampleRate,1,20,-1,true);
    return AudioEffect::setupProcessing(s);
  }
#ifdef XSYNTH_WORKER_THREADS
  // Helper threads exist while the processor is active. Default: one helper
  // (2 threads, phaos 2026-12-06). XSYNTH_WORKERS=<helpers> overrides; 0 = serial.
  std::unique_ptr<xs::GroupWorkers> workers;
  static int workerHelpers(){
    if(const char*value=std::getenv("XSYNTH_WORKERS"))return std::clamp(std::atoi(value),0,xs::GroupWorkers::MaxHelpers);
    DWORD bytes=0;GetLogicalProcessorInformation(nullptr,&bytes);std::vector<SYSTEM_LOGICAL_PROCESSOR_INFORMATION> info(bytes/sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION));
    int cores=0;if(!info.empty()&&GetLogicalProcessorInformation(info.data(),&bytes))for(const auto&i:info)cores+=i.Relationship==RelationProcessorCore;
    return std::clamp(cores-1,0,1);
  }
#endif
  tresult PLUGIN_API setActive(TBool on) override {
    wasPlaying = false;
    protection.reset();
    engine.reset(processSetup.sampleRate > 0 ? processSetup.sampleRate : 44100);arpReset();morphTick.reset();
#ifdef XSYNTH_WORKER_THREADS
    engine.attachWorkers(nullptr);workers.reset();
    // Resource exhaustion must leave a usable serial processor, not an exception
    // crossing the VST3 ABI or a partially created, joinable worker pool.
    if(on){
      try{if(int helpers=workerHelpers()){workers=std::make_unique<xs::GroupWorkers>(helpers);engine.attachWorkers(workers.get());}}
      catch(...){engine.attachWorkers(nullptr);workers.reset();}
    }
#endif
    return AudioEffect::setActive(on);
  }
  tresult PLUGIN_API setProcessing(TBool on) override {
    if (!on) {
      protection.reset();
      engine.reset(processSetup.sampleRate > 0 ? processSetup.sampleRate : 44100);arpReset();morphTick.reset();
      wasPlaying = false;
    }
    return kResultOk;
  }
  tresult PLUGIN_API notify(IMessage *message) override {
    // Requested by the editor outside process(); message allocation never happens in audio rendering.
    if(message&&message->getMessageID()&&!std::strcmp(message->getMessageID(),"XsynthArpSlotRequest")){
      auto*reply=allocateMessage();if(!reply)return kResultFalse;reply->setMessageID("XsynthArpSlotReply");
      const uint32_t monitor=arpMonitor.load(std::memory_order_relaxed);
      reply->getAttributes()->setInt("status",monitor&1023u);
      reply->getAttributes()->setInt("monitor",monitor);
      const auto capture=arpLearnCapture.read();reply->getAttributes()->setInt("chord",int64(capture.bits));reply->getAttributes()->setInt("chordGeneration",int64(capture.generation));
      auto result=sendMessage(reply);reply->release();return result;
    }
    if(message&&message->getMessageID()&&!std::strcmp(message->getMessageID(),"XsynthClockRequest")){
      auto*reply=allocateMessage();if(!reply)return kResultFalse;reply->setMessageID("XsynthClockReply");reply->getAttributes()->setFloat("tempo",editorTempo.load(std::memory_order_relaxed));reply->getAttributes()->setFloat("rate",editorRate.load(std::memory_order_relaxed));auto result=sendMessage(reply);reply->release();return result;
    }
    if(message&&message->getMessageID()&&!std::strcmp(message->getMessageID(),"XsynthMorphRequest")){
      auto*reply=allocateMessage();if(!reply)return kResultFalse;reply->setMessageID("XsynthMorphReply");reply->getAttributes()->setFloat("position",morphShown.load(std::memory_order_relaxed));reply->getAttributes()->setFloat("y",morphShownY.load(std::memory_order_relaxed));auto result=sendMessage(reply);reply->release();return result;
    }
    if(message&&message->getMessageID()&&!std::strcmp(message->getMessageID(),"XsynthMorphAudition")){
      int64 point=-1;if(message->getAttributes()->getInt("point",point)!=kResultOk||point<-1||point>7)return kInvalidArgument;
      morphAuditionPoint.store(int(point),std::memory_order_relaxed);return kResultOk;
    }
    if(message&&message->getMessageID()&&!std::strcmp(message->getMessageID(),"XsynthProtect")){
      int64 enabled=0;if(message->getAttributes()->getInt("enabled",enabled)!=kResultOk||(enabled!=0&&enabled!=1))return kInvalidArgument;
      protectEnabled.store(enabled!=0,std::memory_order_relaxed);return kResultOk;
    }
    if(message && message->getMessageID() && !std::strcmp(message->getMessageID(),"XsynthPatch")){
      std::lock_guard<std::mutex> preparation(preparationOnly);
      const void *data=nullptr;uint32 bytes=0;xs::State restored;xs::table::Document doc;
      if(message->getAttributes()->getBinary("state",data,bytes)!=kResultOk)return kInvalidArgument;
      auto prepared=std::async(std::launch::async,[&]{return xs::decodeDocument(static_cast<const uint8_t*>(data),bytes,restored,doc);});if(!prepared.get())return kInvalidArgument;
      return states.restore(restored,doc,true)?kResultOk:kResultFalse;
    }
    if(message&&message->getMessageID()&&!std::strcmp(message->getMessageID(),"XsynthArpEdit")){
      std::lock_guard<std::mutex>preparation(preparationOnly);
      try{
        const void*bytes=nullptr;uint32 count=0;xs::arp::edit::Request edit;
        if(message->getAttributes()->getBinary("edit",bytes,count)!=kResultOk||!xs::arp::edit::decode(static_cast<const uint8_t*>(bytes),count,edit))return kInvalidArgument;
        if(edit.kind==xs::arp::edit::Kind::LearnedChord){
          int64 expected=0;const auto capture=arpLearnCapture.read();
          if(message->getAttributes()->getInt("chordGeneration",expected)!=kResultOk||expected<0||uint64_t(expected)!=capture.generation||!capture.bits||capture.bits!=xs::arp::learn::pack(edit.chord))return kResultFalse;
          return states.restoreLearnedChord(edit,capture.generation)?kResultOk:kResultFalse;
        }
        return states.restoreArpEdit(edit)?kResultOk:kResultFalse;
      }catch(...){return kResultFalse;}
    }
    if(message&&message->getMessageID()&&!std::strcmp(message->getMessageID(),"XsynthMatrixTarget")){
      int64 slot=0,target=0;if(message->getAttributes()->getInt("slot",slot)!=kResultOk||message->getAttributes()->getInt("target",target)!=kResultOk)return kInvalidArgument;
      if(slot<0||slot>=xs::MatrixSlots||target<0||target>=xs::RouteDestinationCount)return kInvalidArgument;
      return states.restoreMatrixTarget(int(slot),int(target))?kResultOk:kResultFalse;
    }
    return AudioEffect::notify(message);
  }
  tresult PLUGIN_API setState(IBStream *s) override {
    std::lock_guard<std::mutex> preparation(preparationOnly);
    xs::State v;xs::table::Document doc;
    bool enabled=false;
    if (!load(s, v,&doc,&enabled))
      return kResultFalse;
    if(!states.restore(v,doc))return kResultFalse;
    protectEnabled.store(enabled,std::memory_order_relaxed);return kResultOk;
  }
  tresult PLUGIN_API getState(IBStream *s) override {
    if (!s)
      return kInvalidArgument;
    std::vector<uint8_t> b;
    try{auto snapshot=states.snapshot();b=xs::protect::encodeHost(snapshot.first,snapshot.second,protectEnabled.load(std::memory_order_relaxed));}
    catch(...){return kResultFalse;} // Never let an exception cross the VST3 ABI.
    int32 n = 0;
    return s->write(b.data(), int32(b.size()), &n) == kResultOk && n == b.size() ? kResultOk
                                                                                 : kResultFalse;
  }
  tresult PLUGIN_API process(ProcessData &data) override {
    DenormalGuard denormals;
    bool numericChanged=false;
    xs::StateMessage restored;
    const xs::table::Document* restoredAssets=nullptr;int assetOwner=-1;
    if(states.audioRestore(restored,restoredAssets,assetOwner)) {
      if(restored.applyParameters){engine.setAssets(factory,restoredAssets,assetOwner);for(int i=0;i<xs::Count;++i)if(!restored.preservePerformance || (i!=30&&i!=31&&i!=xs::AllNotesOff&&i!=xs::AllSoundsOff&&i!=xs::Pressure&&i!=xs::Sustain&&i!=xs::Sostenuto))engine.set(i,restored.value[i]);
        if(!restored.preservePerformance)morph.resetExpression();
        morph.install(restoredAssets&&restoredAssets->morph?*restoredAssets->morph:xs::morph::Set{},restored.value.data(),engine);morphTick.reset();
        const int arpSlot=xs::discrete(xs::ArpSlot,restored.value[xs::ArpSlot]);sustainRouter.reset(restored.preservePerformance?sustainRouter.physical:restored.value[xs::Sustain]>=.5);
        if(restoredAssets&&restoredAssets->arp)arp.restorePatch(*restoredAssets->arp,arpSlot);
        else arp.restorePatch(xs::arp::Patch{},arpSlot);slotSelection.restore(arp);}
      else if(restoredAssets){
        engine.setMatrixTargets(restoredAssets->matrixTargets);
        if(restoredAssets->arp&&(restored.arpEditSlots||restored.arpEditKeep||restored.arpEditChords))
          xs::arp::edit::audioApply(arp,slotSelection,*restoredAssets->arp,{restored.arpEditSlots,restored.arpEditKeep,restored.arpEditChords});
      }
      stateGeneration=restored.generation;numericChanged=true;
    }
    xs::arp::Clock arpClock;arpClock.sigValid=false;arpClock.sampleRate=processSetup.sampleRate>0?processSetup.sampleRate:44100;
    if(data.processContext) {
      const auto &c=*data.processContext;
      arpClock.bpm=(c.state&ProcessContext::kTempoValid)?c.tempo:0;arpClock.playing=(c.state&ProcessContext::kPlaying)!=0;
      arpClock.ppq=c.projectTimeMusic;arpClock.ppqValid=(c.state&ProcessContext::kProjectTimeMusicValid)!=0;
      arpClock.barPpq=c.barPositionMusic;arpClock.barValid=(c.state&ProcessContext::kBarPositionValid)!=0;
      if(c.state&ProcessContext::kTimeSigValid){arpClock.sigNum=c.timeSigNumerator;arpClock.sigDen=c.timeSigDenominator;arpClock.sigValid=true;}
      bool playing=(c.state&ProcessContext::kPlaying)!=0;
      if(wasPlaying && !playing){engine.allOff();if(xs::discrete(xs::ArpState,engine.state[xs::ArpState])==0)sustainRouter.reset();numericChanged=true;}
      wasPlaying=playing;
      if((c.state&ProcessContext::kTempoValid)&&std::isfinite(c.tempo)&&c.tempo>0)editorTempo.store(c.tempo,std::memory_order_relaxed);
      engine.transport(c.tempo,(c.state&ProcessContext::kTempoValid)!=0,
        c.projectTimeMusic,(c.state&ProcessContext::kProjectTimeMusicValid)!=0,playing);
    } else {engine.transport(0,false,0,false,false);arpClock.valid=false;}
    struct Lane {
      IParamValueQueue *queue;
      int id,index,count,offset,previousOffset,priority;
      double value,previousValue;
      bool available,continuous;
      void advance() {
        available=index<count && queue->getPoint(index,offset,value)==kResultOk;
        ++index;
      }
    };
    std::array<Lane,HostParameterCount> lanes;
    int active=0;
    if(data.inputParameterChanges)
      for(int q=0;q<data.inputParameterChanges->getParameterCount() && active<HostParameterCount;++q) {
        auto *queue=data.inputParameterChanges->getParameterData(q);
        if(!queue || xs::parameterIndex(queue->getParameterId())<0)continue;
        auto &lane=lanes[active++];lane={};lane.previousOffset=-1; lane.queue=queue; lane.id=xs::parameterIndex(queue->getParameterId());
        lane.count=queue->getPointCount(); lane.previousValue=morph.hostValue(engine.state.data(),lane.id);
        lane.priority=lane.id==xs::Sustain||lane.id==xs::Voices||xs::lfoBase(lane.id)==xs::LfoPhase||xs::legacyDestination(lane.id)||xs::matrixSource(lane.id)||xs::morphBaseSource(lane.id)?2:xs::expandedDestination(lane.id)||xs::arpSourceExtension(lane.id)||xs::morphSourceExtension(lane.id)?1:0;
        lane.continuous=xs::stepsFor(lane.id)==0 && lane.id!=AllNotesOff && lane.id!=AllSoundsOff;
        lane.advance();
      }
    int eventIndex=0,eventCount=data.inputEvents?data.inputEvents->getEventCount():0;
    Event event{};
    bool eventReady=eventCount && data.inputEvents->getEvent(0,event)==kResultOk;
    auto apply=[&](int sample) {
      slotExplicitWrites=0;
      for(int pass=0;pass<3;++pass)for(int q=0;q<active;++q) {
        auto &lane=lanes[q];
        if(lane.priority!=pass||!lane.available)continue;
        while(lane.available && lane.offset<=sample) {
          if(lane.id==AllNotesOff){engine.allOff();arp.panic();sustainRouter.reset();numericChanged=true;}
          else if(lane.id==AllSoundsOff){engine.reset(processSetup.sampleRate);protection.reset();arp.panic();sustainRouter.reset();numericChanged=true;}
          else if(lane.id==xs::Sustain){sustainRouter.physical=lane.value>=.5;numericChanged=true;} // routed after all same-sample automation
          else if(lane.id==xs::ArpSlot){if(xs::valid(lane.value))slotSelection.request(arp,xs::discrete(xs::ArpSlot,lane.value));}
          else {if(xs::valid(lane.value))slotExplicitWrites|=xs::arp::slotPlayBit(lane.id);if(!morph.write(lane.id,lane.value,engine))engine.set(lane.id,lane.value);numericChanged|=lane.id!=xs::MidiExpression;}
          lane.previousValue=lane.value;lane.previousOffset=lane.offset;lane.advance();
        }
        if(lane.available && lane.continuous && lane.offset>lane.previousOffset && xs::valid(lane.value)) {
          double t=double(sample-lane.previousOffset)/(lane.offset-lane.previousOffset);
          {double v=lane.previousValue+(lane.value-lane.previousValue)*std::clamp(t,0.,1.);if(xs::valid(v))slotExplicitWrites|=xs::arp::slotPlayBit(lane.id);if(!morph.write(lane.id,v,engine))engine.set(lane.id,v);}numericChanged|=lane.id!=xs::MidiExpression;
        }
      }
      (void)sample;
    };
    // ARP chunk: host note events in [start, start + n) go through the arp; its output is applied per sample.
    auto runArp=[&](int start,int n) {
      slotTransition.reset();arpSettings();
      int inCount=0;
      const auto route=sustainRouter.prepare(arp.settings.state!=xs::arp::State::Off,arp.enteringDirect());
      if(route.arpChanged)arpIn[inCount++]={0,0,route.arpValue,0.f,-1,xs::arp::Input::Sustain};
      // Never let a held direct pedal catch generated note-offs. On ARP -> direct
      // the ToDirect barrier re-engages the pedal after releasing generated notes.
      const bool directDown=route.directValue&&!route.deferDirect;
      if((engine.state[xs::Sustain]>=.5)!=directDown)engine.set(xs::Sustain,directDown?1.:0.);
      while(eventReady && (n==0 || event.sampleOffset<start+n || start+n>=data.numSamples)) {
        const int off=std::clamp(int(event.sampleOffset)-start,0,std::max(0,n-1));
        if(event.type==Event::kNoteOnEvent)xs::arp::appendHostNoteOn(arpIn,inCount,off,event.noteOn.pitch,event.noteOn.channel,event.noteOn.velocity,event.noteOn.noteId);
        else if(event.type==Event::kNoteOffEvent)xs::arp::appendHostNoteOff(arpIn,inCount,off,event.noteOff.pitch,event.noteOff.channel,event.noteOff.noteId);
        ++eventIndex;
        eventReady=eventIndex<eventCount && data.inputEvents->getEvent(eventIndex,event)==kResultOk;
      }
      xs::arp::stableSort(arpIn.begin(),arpIn.begin()+inCount,[](const xs::arp::Input&a,const xs::arp::Input&b){return a.offset<b.offset;});
      xs::arp::Clock c=xs::arp::offsetClock(arpClock,start,arp.settings.freeBpm);
      arpOutCount=arp.process(c,n,arpIn.data(),inCount,arpOut.data(),int(arpOut.size()));arpOutNext=0;arpChunkStart=start;arpChunkEnd=start+n;
    };
    auto applyArp=[&](int sample) {
      if(slotTransition.offset>=0&&arpChunkStart+slotTransition.offset==sample){
        auto announce=[&](int id,double v){
          const bool changed=morph.hostValue(engine.state.data(),id)!=v;
          if(!morph.write(id,v,engine))engine.set(id,v);
          if(changed&&data.outputParameterChanges){int32 qIndex=0,pIndex=0;auto*q=data.outputParameterChanges->addParameterData(xs::hostId(id),qIndex);if(q)q->addPoint(sample,v,pIndex);}
        };
        for(unsigned k=0;k<xs::arp::SlotPlayIds.size();++k)if(slotTransition.changed&(1u<<k))announce(xs::arp::SlotPlayIds[k],slotTransition.base[k]);
        announce(xs::ArpSlot,slotTransition.slot/3.);numericChanged=true;slotTransition.reset();
      }
      while(arpOutNext<arpOutCount && arpChunkStart+arpOut[arpOutNext].offset<=sample) {
        const auto &o=arpOut[arpOutNext++];
        switch(o.kind) {
          case xs::arp::Out::NoteOn:
            if(morph.isActive()){morphNoise=morphNoise*1664525u+1013904223u;morph.noteOn(o.value,o.pitch,(morphNoise>>8)/16777216.,engine);}
            engine.note(o.pitch,true,o.value,o.noteId);break;
          case xs::arp::Out::NoteOff:engine.note(o.pitch,false,0,o.noteId,(o.flags&xs::arp::Out::KeepPitch)!=0);break;
          case xs::arp::Out::ModA:engine.setArpMods(o.value,engine.arpMod(1));break;
          case xs::arp::Out::ModB:engine.setArpMods(engine.arpMod(0),o.value);break;
          case xs::arp::Out::ToDirect:if((engine.state[xs::Sustain]>=.5)!=sustainRouter.physical)engine.set(xs::Sustain,sustainRouter.physical?1.:0.);break;
          case xs::arp::Out::Panic:engine.allOff();sustainRouter.reset();numericChanged=true;break;
        }
      }
    };
    auto publishState=[&]{
      if(learnRevision!=arp.heldChordRevision()||learnGeneration!=stateGeneration){
        learnRevision=arp.heldChordRevision();learnGeneration=stateGeneration;arpLearnCapture.publish(stateGeneration,arp.heldChord());
      }
      const bool running=arp.running();
      arpMonitor.store(xs::arp::MonitorSnapshot{slotSelection.status(arp),running?std::clamp(arp.playingStep(),-1,xs::arp::MaxSteps-1):-1,running,true,++arpMonitorSequence}.pack(),std::memory_order_relaxed);
      if(morph.isActive()||(engine.state[xs::Sustain]>=.5)!=sustainRouter.physical){auto published=engine.state;morph.publish(published);published[xs::Sustain]=sustainRouter.physical?1.:0.;states.audioPublish(published,stateGeneration,engine.assetOwners(),numericChanged);}
      else states.audioPublish(engine.state,stateGeneration,engine.assetOwners(),numericChanged);
    };
    morph.setAudition(morphAuditionPoint.load(std::memory_order_relaxed));morph.setTempo(editorTempo.load(std::memory_order_relaxed));
    if(data.numSamples==0){apply(0);runArp(0,0);applyArp(0);publishState();return kResultOk;}
    bool silent=true;
    const bool protecting=protectEnabled.load(std::memory_order_relaxed);
    arpChunkEnd=0;arpOutCount=arpOutNext=0;
    float blockLeft[64],blockRight[64];
    for(int i=0;i<data.numSamples;) {
      if(active)apply(i);else slotExplicitWrites=0;
      if(i==arpChunkEnd){
        int n=xs::arp::chunkSamples(lanes.data(),active,i,data.numSamples-i);
        n=xs::arp::matrix::limitedChunk(n,engine.state,engine.arpMatrixSlots(),lanes.data(),active,i);
        if(morph.isActive())n=std::min(n,morphTick.arpSpan());
        runArp(i,n);
      }
      applyArp(i);
      if(morph.isActive()&&morphTick.due())morph.tick(engine,morph.inputs(engine));
      int span=1;
#ifdef XSYNTH_WORKER_THREADS
      // Host note events are already consumed by runArp. Bound the render by
      // its pending outputs AND the independent slot writeback marker.
      const int nextOut=arpOutNext<arpOutCount?arpChunkStart+arpOut[arpOutNext].offset:-1;
      const int nextSlot=slotTransition.offset>=0?arpChunkStart+slotTransition.offset:-1;
      const int untilMorph=morph.isActive()?morphTick.untilTick():64;
      span=xs::arp::renderSpan(lanes.data(),active,i,data.numSamples-i,arpChunkEnd,nextOut,nextSlot,untilMorph);
#endif
      const int rendered=engine.nextBlock(blockLeft,blockRight,span);
      if(morph.isActive())morphTick.advance(rendered);else morphTick.reset();
      for(int k=0;k<rendered;++k,++i) {
        float left=blockLeft[k],right=blockRight[k];
        protection.sample(left,right,left,right,protecting);silent&=left==0&&right==0;
        if(data.numOutputs>0 && data.outputs)
          for(int c=0;c<data.outputs[0].numChannels;++c) {
            float y=data.outputs[0].numChannels==1?(left+right)*.5f:c==0?left:right;
            if(data.symbolicSampleSize==kSample32) { if(data.outputs[0].channelBuffers32[c])data.outputs[0].channelBuffers32[c][i]=y; }
            else if(data.outputs[0].channelBuffers64[c])data.outputs[0].channelBuffers64[c][i]=y;
          }
      }
    }
    if(data.numOutputs>0 && data.outputs)data.outputs[0].silenceFlags=silent?((uint64(1)<<data.outputs[0].numChannels)-1):0;
    publishState();
    morphShown.store(morph.isActive()?morph.position():-1.,std::memory_order_relaxed);morphShownY.store(morph.positionY(),std::memory_order_relaxed);
    return kResultOk;
  }
};
class Controller;
class View : public CPluginView, public IPlugViewContentScaleSupport {
  Controller *controller;
  xs::Editor editor;
  double dpi = 1;
  bool hostScale = false, requestingSize = false;
  static double windowDpi(HWND parent) {
    using Fn = UINT(WINAPI *)(HWND);
    auto get = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    auto value = get ? get(parent) : 96;
    return std::clamp(double(value ? value : 96) / 96., .5, 4.);
  }

public:
  View(Controller *c);
  ~View() override;
  tresult requestSize();
  tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override {
    return type && std::strcmp(type, kPlatformTypeHWND) == 0 ? kResultTrue : kResultFalse;
  }
  tresult PLUGIN_API attached(void *parent, FIDString type) override {
    if (isPlatformTypeSupported(type) != kResultTrue || !parent || systemWindow)
      return kResultFalse;
    if (!hostScale) { dpi = windowDpi(HWND(parent)); requestSize(); }
    auto r = CPluginView::attached(parent, type);
    if (r != kResultOk)
      return r;
    if (!editor.open(HWND(parent), rect.getWidth(), rect.getHeight())) {
      CPluginView::removed();
      return kResultFalse;
    }
    return r;
  }
  tresult PLUGIN_API removed() override {
    editor.close();
    return CPluginView::removed();
  }
  tresult PLUGIN_API onSize(ViewRect *r) override;
  tresult PLUGIN_API canResize() override { return kResultTrue; }
  tresult PLUGIN_API checkSizeConstraint(ViewRect *r) override {
    if (!r) return kInvalidArgument;
    double width = r->getWidth();
    if (std::abs(r->getHeight() - rect.getHeight()) * double(xs::NativeWidth) / xs::NativeHeight >
        std::abs(r->getWidth() - rect.getWidth())) width = r->getHeight() * double(xs::NativeWidth) / xs::NativeHeight;
    const int w = int(std::round(std::clamp(width, 720. * dpi, std::min(1920. * dpi, 3000.))));
    r->right = r->left + w;
    r->bottom = r->top + int(std::round(w * double(xs::NativeHeight) / xs::NativeWidth));
    return kResultTrue;
  }
  tresult PLUGIN_API setContentScaleFactor(ScaleFactor factor) override {
    if (!std::isfinite(factor) || factor < .5 || factor > 4)
      return kInvalidArgument;
    const auto previous = dpi;
    dpi = factor;
    auto result = requestSize();
    if (result != kResultOk) dpi = previous;
    else hostScale = true;
    return result;
  }
  OBJ_METHODS(View, CPluginView)
  DEFINE_INTERFACES DEF_INTERFACE(IPlugViewContentScaleSupport) END_DEFINE_INTERFACES(CPluginView)
      REFCOUNT_METHODS(CPluginView)
};
class Controller : public EditControllerEx1, public IMidiMapping {
public:
  std::atomic<uint32_t> latestArpMonitor{xs::arp::MonitorSnapshot{}.pack()};
  xs::arp::learn::Capture latestArpLearn;
  ULONGLONG arpSlotRequestAt=0,arpMonitorSeenAt=0;uint32_t arpMonitorSeen=xs::arp::MonitorSnapshot{}.pack();
  xs::arp::MonitorSnapshot readArpMonitor(){
    auto now=GetTickCount64();
    if(now-arpSlotRequestAt>=30){arpSlotRequestAt=now;auto*message=allocateMessage();if(message){message->setMessageID("XsynthArpSlotRequest");sendMessage(message);message->release();}}
    const auto raw=latestArpMonitor.load(std::memory_order_relaxed);auto monitor=xs::arp::MonitorSnapshot::unpack(raw);
    if(raw!=arpMonitorSeen){arpMonitorSeen=raw;arpMonitorSeenAt=now;}
    if(!monitor.available||now-arpMonitorSeenAt>500)monitor.unavailable();
    return monitor;
  }
  xs::arp::SlotStatus readArpSlotStatus(){return readArpMonitor().slot;}
  std::atomic<double> latestTempo{120},latestRate{48000};ULONGLONG clockRequestAt=0;
  void requestClock(){auto now=GetTickCount64();if(now-clockRequestAt<250)return;clockRequestAt=now;auto*message=allocateMessage();if(!message)return;message->setMessageID("XsynthClockRequest");sendMessage(message);message->release();}
  tresult PLUGIN_API notify(IMessage*message)override{
    if(message&&message->getMessageID()&&!std::strcmp(message->getMessageID(),"XsynthArpSlotReply")){
      int64 status=0,monitor=0;if(message->getAttributes()->getInt("status",status)!=kResultOk||status<0||status>1023||!xs::arp::SlotStatus::valid(uint32_t(status)))return kInvalidArgument;
      // If a future bridged controller receives an older status-only reply,
      // it can still show the last slot but must not claim live playhead data.
      if(message->getAttributes()->getInt("monitor",monitor)!=kResultOk)monitor=xs::arp::MonitorSnapshot{xs::arp::SlotStatus::unpack(uint32_t(status))}.pack();
      if(monitor<0||monitor>0xffffffffLL||!xs::arp::MonitorSnapshot::valid(uint32_t(monitor))||(uint32_t(monitor)&1023u)!=uint32_t(status))return kInvalidArgument;
      int64 bits=0,generation=0;xs::arp::UserChordMemory chord;
      if(message->getAttributes()->getInt("chord",bits)==kResultOk&&bits!=0){
        if(bits<0||!xs::arp::learn::unpack(uint64_t(bits),chord)||message->getAttributes()->getInt("chordGeneration",generation)!=kResultOk||generation<0)return kInvalidArgument;
      }
      latestArpLearn.publish(uint64_t(generation),chord);latestArpMonitor.store(uint32_t(monitor),std::memory_order_relaxed);return kResultOk;
    }
    if(message&&message->getMessageID()&&!std::strcmp(message->getMessageID(),"XsynthMorphReply")){double position=-1;if(message->getAttributes()->getFloat("position",position)!=kResultOk||!std::isfinite(position))return kInvalidArgument;latestMorph.store(position,std::memory_order_relaxed);double y=0;if(message->getAttributes()->getFloat("y",y)!=kResultOk||!std::isfinite(y))y=0;latestMorphY.store(y,std::memory_order_relaxed);return kResultOk;}
    if(message&&message->getMessageID()&&!std::strcmp(message->getMessageID(),"XsynthClockReply")){double tempo=0,rate=0;if(message->getAttributes()->getFloat("tempo",tempo)!=kResultOk||message->getAttributes()->getFloat("rate",rate)!=kResultOk||!std::isfinite(tempo)||tempo<=0||!std::isfinite(rate)||rate<=0)return kInvalidArgument;latestTempo.store(tempo,std::memory_order_relaxed);latestRate.store(rate,std::memory_order_relaxed);return kResultOk;}return EditControllerEx1::notify(message);}
  int lastFilter=0,lastCycle=0,lastMorphPage=0;
  std::atomic<double> latestMorph{-1},latestMorphY{0};ULONGLONG morphRequestAt=0;
  void requestMorph(){auto now=GetTickCount64();if(now-morphRequestAt<30)return;morphRequestAt=now;auto*message=allocateMessage();if(!message)return;message->setMessageID("XsynthMorphRequest");sendMessage(message);message->release();}
  void auditionMorph(int point){auto*message=allocateMessage();if(!message)return;message->setMessageID("XsynthMorphAudition");message->getAttributes()->setInt("point",point);sendMessage(message);message->release();}
  bool protectEnabled=true;
  bool setProtect(bool enabled){
    auto* message=allocateMessage();if(!message)return false;
    message->setMessageID("XsynthProtect");message->getAttributes()->setInt("enabled",enabled?1:0);
    const bool ok=sendMessage(message)==kResultOk;message->release();
    if(ok){protectEnabled=enabled;setDirty(true);}return ok;
  }
  xs::table::Document assets;
  std::mutex assetsOnly;
  uint64_t assetsRevision=0;
  uint64_t documentRevision(){std::lock_guard<std::mutex>lock(assetsOnly);return assetsRevision;}
  xs::table::Document documentAssets(){std::lock_guard<std::mutex>lock(assetsOnly);return assets;}
  void publishAssets(const xs::table::Document&doc){std::lock_guard<std::mutex>lock(assetsOnly);assets=doc;++assetsRevision;}
  double editorWidth = xs::NativeWidth; // Logical pixels; monitor DPI is never serialized.
  std::array<int,2> lastTableSource{1,1}; // UI-only recall, independent per VCO.
  std::vector<View *> views;
  tresult PLUGIN_API getState(IBStream *stream) override {
    if (!stream) return kInvalidArgument;
    std::array<uint8_t, 16> bytes{'X','S','E','U',1,0,0,0};
    uint64_t value; std::memcpy(&value, &editorWidth, 8);
    for (int i = 0; i < 8; ++i) bytes[8+i] = uint8_t(value >> (i*8));
    int32 written = 0;
    return stream->write(bytes.data(), int32(bytes.size()), &written) == kResultOk && written == bytes.size() ? kResultOk : kResultFalse;
  }
  tresult PLUGIN_API setState(IBStream *stream) override {
    if (!stream) return kInvalidArgument;
    std::array<uint8_t, 16> bytes{}; int32 count = 0;
    auto result = stream->read(bytes.data(), int32(bytes.size()), &count);
    if (count == 0) return kResultOk; // Earlier versions had no controller state.
    if (result != kResultOk || count != bytes.size() || std::memcmp(bytes.data(), "XSEU\1\0\0\0", 8)) return kResultFalse;
    uint64_t value = 0; for (int i = 0; i < 8; ++i) value |= uint64_t(bytes[8+i]) << (i*8);
    double width; std::memcpy(&width, &value, 8);
    if (!std::isfinite(width) || width < 400 || width > 1920) return kResultFalse;
    editorWidth = width <= 625 ? xs::NativeWidth : width;
    for (auto view : views) view->requestSize();
    return kResultOk;
  }
  tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue value) override {
    int index=xs::parameterIndex(id);
    if(index<0 || !xs::valid(value))return kInvalidArgument;
    if(xs::lfoBase(index)==xs::LfoPhase)EditControllerEx1::setParamNormalized(xs::hostId(xs::lfoFeature(xs::lfoOwner(index),4)),0.);
    if(index==xs::Voices)EditControllerEx1::setParamNormalized(xs::hostId(xs::VoicesExtension),0.);
    if(index>=xs::PositionRouteFirst&&index<xs::RasterFirst){EditControllerEx1::setParamNormalized(xs::hostId(xs::BFilterRouteFirst+index-xs::PositionRouteFirst),0.);EditControllerEx1::setParamNormalized(xs::hostId(xs::SustainRouteFirst+index-xs::PositionRouteFirst),0.);}
    if(index>=xs::BFilterRouteFirst&&index<xs::PreDistortionCount)EditControllerEx1::setParamNormalized(xs::hostId(xs::SustainRouteFirst+index-xs::BFilterRouteFirst),0.);
    if(xs::matrixDestination(index)||xs::expandedDestination(index)||(index>=xs::DetuneRouteFirst&&index<xs::PreFourLfoCount)){int slot=xs::matrixDestination(index)?xs::matrixSlot(index):xs::expandedDestination(index)?index-xs::ExpandedDestinationFirst:index-xs::DetuneRouteFirst;EditControllerEx1::setParamNormalized(xs::hostId(xs::PositionRouteFirst+slot),0.);EditControllerEx1::setParamNormalized(xs::hostId(xs::BFilterRouteFirst+slot),0.);EditControllerEx1::setParamNormalized(xs::hostId(xs::SustainRouteFirst+slot),0.);}
    if(xs::morphBaseSource(index))EditControllerEx1::setParamNormalized(xs::hostId(xs::morphExtensionId(index)),0.);
    if(xs::matrixSource(index))EditControllerEx1::setParamNormalized(xs::hostId(xs::SourceExtensionFirst+xs::matrixSlot(index)),0.);
    if(xs::matrixSource(index)||xs::sourceExtension(index))EditControllerEx1::setParamNormalized(xs::hostId(xs::ArpSourceFirst+(xs::matrixSource(index)?xs::matrixSlot(index):index-xs::SourceExtensionFirst)),0.);
    if(xs::legacyDestination(index)||xs::expandedDestination(index))EditControllerEx1::setParamNormalized(xs::hostId(xs::DetuneRouteFirst+(xs::legacyDestination(index)?(index-xs::MatrixFirst)/3:index-xs::ExpandedDestinationFirst)),0.);
    if(xs::legacyDestination(index))EditControllerEx1::setParamNormalized(xs::hostId(xs::ExpandedDestinationFirst+(index-xs::MatrixFirst)/3),0.);
    auto result=EditControllerEx1::setParamNormalized(id,xs::stepped(index,value));
    // Readouts of other parameters depend on these (cutoff law, keytrack, EG time range).
    if((index==xs::CutoffLaw||index==xs::Keytrack||index==xs::VcfBKeytrack||index==xs::Eg1Range||index==xs::Eg2Range)&&componentHandler)componentHandler->restartComponent(kParamValuesChanged);
    return result;
  }
  static FUnknown *create(void *) { return static_cast<IEditController *>(new Controller); }
  tresult PLUGIN_API initialize(FUnknown *c) override {
    auto r = EditControllerEx1::initialize(c);
    if (r != kResultOk)
      return r;
    auto d = xs::newInstanceState();
    const char *sections[24] = {"VCO1",      "VCO1",      "VCO2",      "VCO2",       "LFO",
                                "LFO",       "LFO",       "MIXER",     "PORTAMENTO", "EG1 (VCA)",
                                "EG1 (VCA)", "EG1 (VCA)", "EG1 (VCA)", "EG1 (VCA)",  "EG1 (VCA)",
                                "EG2",       "EG2",       "EG2",       "EG2",        "EG2",
                                "EG2",       "VCF",       "VCF",       "VOLUME"};
    for (int i = 0; i < xs::LegacyCount; ++i) {
      std::string name;
      int steps = 0;
      if (i < 24)
        name = std::string(sections[i]) + " " + xs::specs[i].name;
      else if (i < 27) {
        name = i == 24 ? "VCO1 waveform" : i == 25 ? "VCO2 waveform" : "LFO waveform";
        steps = 5;
      } else {
        name = i == 27   ? "oscillator sync"
               : i == 28 ? "12-24 db/oct"
               : i == 29 ? "POWER"
               : i == 30 ? "pitch bend"
                         : "modulation";
        steps = i < 30 ? 1 : 0;
      }
      String128 title{};
      UString(title, 128).fromAscii(name.c_str());
      parameters.addParameter(title, nullptr, steps, d[i], ParameterInfo::kCanAutomate, xs::hostId(i));
    }
    parameters.addParameter(STR16("MIDI All Notes Off"), nullptr, 0, 0, ParameterInfo::kIsHidden, xs::hostId(AllNotesOff));
    parameters.addParameter(STR16("MIDI All Sounds Off"), nullptr, 0, 0, ParameterInfo::kIsHidden, xs::hostId(AllSoundsOff));
    for(int i=34;i<xs::Count;++i) {
      char label[96]{};
      if(i>=xs::LfoFeaturesFirst&&i<xs::LfoFeaturesEnd){int f=(i-xs::LfoFeaturesFirst)%5;std::snprintf(label,sizeof label,"LFO%d %s",(i-xs::LfoFeaturesFirst)/5+1,f<4?xs::LfoFeatureNames[f]:"Run cycles");}
      else if(i==xs::DriveExtension)std::snprintf(label,sizeof label,"Drive extension (additional %%)");
      else if(xs::morphSourceExtension(i))std::snprintf(label,sizeof label,"Morph %ssource extension",i==xs::MorphYSourceExtension?"Y ":"");
      else if(i>=xs::MorphFirst&&i<xs::MorphEnd){const char*names[]={"Morph position","Morph source","Morph depth","Morph curve","Morph snapshots","Morph switch","Morph glide","Morph impulse","Morph Y position","Morph Y source"};std::snprintf(label,sizeof label,"%s",names[i-xs::MorphFirst]);}
      else if(i==xs::VoicesExtension)std::snprintf(label,sizeof label,"Voice count extension");
      else if(i>=xs::SustainRouteFirst&&i<xs::PitchLimit)std::snprintf(label,sizeof label,"Matrix %d sustain destination",i-xs::SustainRouteFirst+1);
      else if(i==xs::PitchLimit)std::snprintf(label,sizeof label,"%s","Clean pitch limit");
      else if(i>=xs::LfoTargetFirst&&i<xs::PreMorphCount)std::snprintf(label,sizeof label,"Matrix %d LFO target",i-xs::LfoTargetFirst+1);
      else if(i>=xs::ArpSourceFirst&&i<xs::ArpFirst)std::snprintf(label,sizeof label,"Matrix %d arp source",i-xs::ArpSourceFirst+1);
      else if(i>=xs::ArpFirst&&i<xs::ArpEnd){const char*names[]={"Arp state","Arp order","Arp rate","Arp octaves","Arp octave order","Arp gate","Arp swing","Arp chance","Arp velocity","Arp restart","Arp fill","Arp transpose","Arp scale root","Arp scale","Arp note mode","Arp accent","Arp slot","Arp chord","Arp chord mode","Arp chord shape","Arp chord voicing","Arp chord inversion"};static_assert(sizeof names/sizeof*names==xs::ArpEnd-xs::ArpFirst,"one name per arp parameter");std::snprintf(label,sizeof label,"%s",names[i-xs::ArpFirst]);}
      else if(i>=xs::PreAuditCount){const char*names[]={"VCF cutoff law","VCF B follow","Distortion law","Distortion quality","Distortion output","EG1 attack shape","EG2 attack shape","EG1 time range","EG2 time range"};std::snprintf(label,sizeof label,"%s",names[i-xs::PreAuditCount]);}
      else if(i>=xs::PreDistortionCount){const char*names[]={"Distortion mode","Distortion drive","Distortion mix","Distortion placement"};std::snprintf(label,sizeof label,"%s",names[i-xs::PreDistortionCount]);}
      else if(i>=xs::PreDualCount){const char*names[]={"EG2 sync policy","EG2 sync rate","VCF B cutoff","VCF B resonance","VCF B keytrack","VCF B type","VCF B slope","VCF route"};if(i<xs::BFilterRouteFirst)std::snprintf(label,sizeof label,"%s",names[i-xs::PreDualCount]);else std::snprintf(label,sizeof label,"Matrix %d VCF B destination",i-xs::BFilterRouteFirst+1);}
      else if(i==xs::Sustain||i==xs::Sostenuto)std::snprintf(label,sizeof label,"MIDI %s",i==xs::Sustain?"Sustain":"Sostenuto");
      else if(i==xs::Width)std::snprintf(label,sizeof label,"Unison width");
      else if(i>=xs::RasterFirst)std::snprintf(label,sizeof label,"VCO%d RASTER32",i-xs::RasterFirst+1);
      else if(i>=xs::PositionRouteFirst)std::snprintf(label,sizeof label,"Matrix %d Position Override",i-xs::PositionRouteFirst+1);
      else if(i>=xs::OscSourceFirst){const char*names[]={"Source","Factory table","USER slot","Position","Sample read","Frame read"};std::snprintf(label,sizeof label,"VCO%d %s",1+(i-xs::OscSourceFirst)/6,names[(i-xs::OscSourceFirst)%6]);}
      else if(i<xs::MatrixFirst)std::snprintf(label,sizeof label,"%s",xs::extraSpecs[i-34].name);
      else if(i==xs::Unison)std::snprintf(label,sizeof label,"Unison");
      else if(i==xs::Detune)std::snprintf(label,sizeof label,"Unison detune");
      else if(i>=xs::ExtraLfoFirst&&i<xs::NewMatrixFirst){const char*fields[]={"Rate","Pitch Depth","Filter Depth","Wave","Clock","Phase","Polarity","Digital Wave","Division"};std::snprintf(label,sizeof label,"LFO %d %s",2+(i-xs::ExtraLfoFirst)/9,fields[(i-xs::ExtraLfoFirst)%9]);}
      else if(xs::sourceExtension(i))std::snprintf(label,sizeof label,"Matrix %d LFO Source Extension",i-xs::SourceExtensionFirst+1);
      else if(i>=xs::NewMatrixFirst&&i<xs::NewDestinationFirst)std::snprintf(label,sizeof label,"Matrix %d %s",xs::matrixSlot(i)+1,(i-xs::NewMatrixFirst)%3==0?"Source":(i-xs::NewMatrixFirst)%3==1?"Destination":"Amount");
      else if(i>=xs::DetuneRouteFirst&&i<xs::PreFourLfoCount)std::snprintf(label,sizeof label,"Matrix %d Unison Detune Route",i-xs::DetuneRouteFirst+1);
      else if(xs::expandedDestination(i))std::snprintf(label,sizeof label,"Matrix %d Expanded Destination",i-xs::ExpandedDestinationFirst+1);
      else std::snprintf(label,sizeof label,"Matrix %d %s",(i-xs::MatrixFirst)/3+1,(i-xs::MatrixFirst)%3==0?"Source":(i-xs::MatrixFirst)%3==1?"Destination":"Amount");
      String128 title{};UString(title,128).fromAscii(label);
      // Laws are patch-format choices: not automatable, and a host "reset to default" keeps the legacy law.
      bool law=i==xs::CutoffLaw||i==xs::DistLaw;
      parameters.addParameter(title,nullptr,xs::stepsFor(i),law?0.:d[i],i==xs::Pressure||i==xs::Sustain||i==xs::Sostenuto?ParameterInfo::kIsHidden:law?0:ParameterInfo::kCanAutomate,xs::hostId(i));
    }
    parameters.addParameter(STR16("MIDI Expression"), nullptr, 0, xs::DefaultMidiExpression, ParameterInfo::kIsHidden, xs::hostId(xs::MidiExpression));
    return kResultOk;
  }
  bool restorePatch(const xs::State &state,const xs::table::Document&doc={}){
    bool delivered=false;
    std::vector<uint8_t> bytes;
    try{bytes=xs::encodeDocument(state,doc);}catch(...){return false;} // Oversize/invalid: refuse, never throw to the host.
    if(auto *message=allocateMessage()){
      message->setMessageID("XsynthPatch");
      if(message->getAttributes()->setBinary("state",bytes.data(),uint32(bytes.size()))==kResultOk)delivered=sendMessage(message)==kResultOk;
      message->release();
    }
    // Legacy-only patches can still travel through ordinary parameter edits
    // when a minimal host has no component messaging connection.
    if(!delivered){if(state[xs::MorphSourceExtension]!=0||state[xs::MorphYSourceExtension]!=0)return false;if(doc.arp||(doc.morph&&!doc.morph->empty())||std::any_of(doc.arpNames.begin(),doc.arpNames.end(),[](const auto&n){return !n.empty();}))return false;for(const auto&t:doc.slots)if(t)return false;for(uint8_t target:doc.matrixTargets)if(target)return false;for(int slot=0;slot<6;++slot)if(state[xs::ExpandedDestinationFirst+slot]>0||state[xs::DetuneRouteFirst+slot]>0)return false;for(int slot=0;slot<xs::MatrixSlots;++slot)if(state[xs::SourceExtensionFirst+slot]>0||state[xs::ArpSourceFirst+slot]>0||state[xs::BFilterRouteFirst+slot]>0)return false;}
    publishAssets(doc);for(int i=0;i<xs::Count;++i)setParamNormalized(xs::hostId(i),state[i]);
    return true;
  }
  bool learnArpChord(int slot){
    if(!readArpMonitor().available)return false;
    auto capture=latestArpLearn.read();xs::arp::edit::Request r{xs::arp::edit::Kind::LearnedChord,slot};
    return xs::arp::learn::unpack(capture.bits,r.chord)&&editArp(r,capture.generation);
  }
  bool editArp(const xs::arp::edit::Request&edit,uint64_t generation=0){
    try{
      auto doc=documentAssets();xs::arp::edit::Changes changes;
      if(!xs::arp::edit::apply(doc,edit,changes))return false;
      auto bytes=xs::arp::edit::encode(edit);if(bytes.empty())return false;
      auto*message=allocateMessage();if(!message)return false;message->setMessageID("XsynthArpEdit");
      const bool ok=message->getAttributes()->setBinary("edit",bytes.data(),uint32(bytes.size()))==kResultOk
        &&(edit.kind!=xs::arp::edit::Kind::LearnedChord||message->getAttributes()->setInt("chordGeneration",int64(generation))==kResultOk)&&sendMessage(message)==kResultOk;
      message->release();if(!ok)return false;
      publishAssets(doc);setDirty(true);return true;
    }catch(...){return false;}
  }
  bool setMatrixDestination(int slot,int destination){
    if(slot<0||slot>=xs::MatrixSlots||!xs::validDocumentMatrixTarget(destination))return false;
    auto*message=allocateMessage();if(!message)return false;message->setMessageID("XsynthMatrixTarget");message->getAttributes()->setInt("slot",slot);message->getAttributes()->setInt("target",destination);bool delivered=sendMessage(message)==kResultOk;message->release();if(!delivered)return false;
    {std::lock_guard<std::mutex>lock(assetsOnly);assets.matrixTargets[slot]=uint8_t(destination);++assetsRevision;}
    setDirty(true);return true;
  }
  IPlugView *PLUGIN_API createView(FIDString name) override {
    return name && std::strcmp(name, ViewType::kEditor) == 0 ? new View(this) : nullptr;
  }
  tresult PLUGIN_API setComponentState(IBStream *s) override {
    xs::State v;xs::table::Document doc;
    bool enabled=false;
    if (!load(s, v,&doc,&enabled))
      return kResultFalse;
    protectEnabled=enabled;
    publishAssets(doc);
    for (int i = 0; i < xs::Count; ++i)
      setParamNormalized(xs::hostId(i), v[i]);
    setParamNormalized(xs::hostId(xs::MidiExpression), xs::DefaultMidiExpression);
    return kResultOk;
  }
  tresult PLUGIN_API getMidiControllerAssignment(int32 bus, int16 channel, CtrlNumber cc,
                                                 ParamID &id) override {
    if (bus != 0 || channel < 0 || channel > 15)
      return kResultFalse;
    if (cc == kPitchBend) {
      id = xs::hostId(30);
      return kResultTrue;
    }
    if (cc == kCtrlModWheel) {
      id = xs::hostId(31);
      return kResultTrue;
    }
    if (cc == kAfterTouch) { id=xs::hostId(xs::Pressure); return kResultTrue; }
    if (cc == kCtrlExpression) { id=xs::hostId(xs::MidiExpression); return kResultTrue; }
    if (cc == 64 || cc == 66){id=xs::hostId(cc==64?xs::Sustain:xs::Sostenuto);return kResultTrue;}
    if (cc == kCtrlAllNotesOff || cc == kCtrlAllSoundsOff) {
      id = xs::hostId(cc == kCtrlAllNotesOff ? AllNotesOff : AllSoundsOff);
      return kResultTrue;
    }
    return kResultFalse;
  }
  // Law/range/keytrack context for the host's text and plain values.
  xs::text::Context textContext(){xs::State s=xs::defaults();for(int id:{int(xs::CutoffLaw),int(xs::Keytrack),int(xs::VcfBKeytrack),int(xs::Eg1Range),int(xs::Eg2Range)})s[id]=getParamNormalized(xs::hostId(id));return xs::text::context(s);}
  static bool isMatrixAmount(int id){int slot=xs::matrixSlot(id);return slot>=0&&id==xs::matrixId(slot,2);}
  tresult PLUGIN_API getParamStringByValue(ParamID hostId, ParamValue value, String128 text) override {
    int id=xs::parameterIndex(hostId);if(id<0)return kInvalidArgument;
    if (id >= HostParameterCount || !xs::valid(value)) return kInvalidArgument;
    value = xs::stepped(id, value);
    char b[64]{};auto context=textContext();
    if (xs::text::format(id,value,context,b,sizeof b)) {}
    else if(id>=xs::LfoFeaturesFirst&&id<xs::LfoFeaturesEnd&&(id-xs::LfoFeaturesFirst)%5<2&&getParamNormalized(xs::hostId(xs::lfoParam((id-xs::LfoFeaturesFirst)/5,4)))>=.5)xs::lfoTimeRatioText(value,b,sizeof b);
    else if (id>=xs::ExtraLfoFirst&&id<xs::NewMatrixFirst&&xs::lfoBase(id)==6&&context.hzLaw) xs::text::format(6,value,context,b,sizeof b);
    else if (id >= 34) xs::extraText(id,value,b,sizeof b);
    else if (id < 27) {
      const char *w[] = {"sine", "triangle", "up sawtooth", "down sawtooth", "square", "pulse"};
      std::snprintf(b, sizeof b, "%s", w[std::clamp(int(std::round(value * 5)), 0, 5)]);
    } else if (id == 28)
      std::snprintf(b, sizeof b, "%s", value >= .5 ? "24 dB/oct" : "12 dB/oct");
    else if (id == 27 || id == 29)
      std::snprintf(b, sizeof b, "%s", value >= .5 ? "On" : "Off");
    else
      std::snprintf(b, sizeof b, "%.4g", value);
    UString(text, 128).fromAscii(b);
    return kResultOk;
  }
  tresult PLUGIN_API getParamValueByString(ParamID hostId, TChar *text, ParamValue &value) override {
    int id=xs::parameterIndex(hostId);if(id<0)return kInvalidArgument;
    if (!text || id >= HostParameterCount)
      return kInvalidArgument;
    char b[128]{};
    UString(text, 128).toAscii(b, 128);
    auto context=textContext();
    if(xs::text::owns(id)){double n=0;if(!xs::text::parse(id,b,context,n))return kResultFalse;value=xs::stepped(id,n);return kResultOk;}
    if((id==xs::Curve1||id==xs::Curve2)&&!std::strcmp(b,"LOG")){value=1;return kResultOk;} // pre-rename host text
    if(id>=xs::ExtraLfoFirst&&id<xs::NewMatrixFirst&&xs::lfoBase(id)==6&&context.hzLaw){double n=0;if(!xs::text::parse(6,b,context,n))return kResultFalse;value=n;return kResultOk;}
    if(xs::text::isArpPercentage(id))return xs::text::parseArpPercentage(id,b,value)?kResultOk:kResultFalse;
    if(id==xs::VcfBResonance||id==xs::VcfBKeytrack){char*e=nullptr;double v=std::strtod(b,&e);if(e==b||!std::isfinite(v)||!xs::text::unit(e,{"%"}))return kResultFalse;value=std::clamp(v/100,0.,1.);return kResultOk;}
    if(id==xs::DistOutput){char*e=nullptr;double v=std::strtod(b,&e);if(e==b||!std::isfinite(v)||!xs::text::unit(e,{"dB"}))return kResultFalse;value=std::clamp((v+12)/24,0.,1.);return kResultOk;}
    if(id>=xs::OscSourceFirst&&id<xs::PositionRouteFirst&&((id-xs::OscSourceFirst)%6==1||(id-xs::OscSourceFirst)%6==2)){char*end=nullptr;long number=std::strtol(b,&end,10);if(end==b||*end||number<0||number>xs::stepsFor(id))return kResultFalse;value=number/double(xs::stepsFor(id));return kResultOk;}
    if(id>=xs::LfoFeaturesFirst&&id<xs::LfoFeaturesEnd&&(id-xs::LfoFeaturesFirst)%5<2&&getParamNormalized(xs::hostId(xs::lfoParam((id-xs::LfoFeaturesFirst)/5,4)))>=.5){for(int k=0;k<=30;++k){char label[32]{};xs::lfoTimeRatioText(k/30.,label,sizeof label);if(!std::strcmp(b,label)){value=k/30.;return kResultOk;}}return kResultFalse;}
    if(id>=34 && xs::stepsFor(id)>0) {
      for(int i=0;i<=xs::stepsFor(id);++i) { char choice[96]{};xs::extraText(id,double(i)/xs::stepsFor(id),choice,sizeof choice);
        if(!std::strcmp(b,choice)){value=double(i)/xs::stepsFor(id);return kResultOk;} }
      return kResultFalse;
    }
    if (id >= 27 && id <= 29) {
      if (std::strcmp(b, id == 28 ? "24 dB/oct" : "On") == 0) { value = 1; return kResultOk; }
      if (std::strcmp(b, id == 28 ? "12 dB/oct" : "Off") == 0) { value = 0; return kResultOk; }
    }
    if (id >= 24 && id < 27) {
      const char *w[] = {"sine", "triangle", "up sawtooth", "down sawtooth", "square", "pulse"};
      for (int i = 0; i < 6; ++i)
        if (std::strcmp(b, w[i]) == 0) {
          value = i / 5.;
          return kResultOk;
        }
      return kResultFalse;
    }
    char *end{};
    double v = std::strtod(b, &end);
    if(id>=xs::LfoFeaturesFirst&&id<xs::LfoFeaturesEnd){int f=(id-xs::LfoFeaturesFirst)%5;if(end==b||!std::isfinite(v))return kResultFalse;if(f<2){double milliseconds=v;if(*end){if(!std::strcmp(end,"s")||!std::strcmp(end," s"))milliseconds=v*1000.;else if(std::strcmp(end," ms"))return kResultFalse;}value=std::clamp(std::log1p(std::clamp(milliseconds,0.,f?10000.:5000.))/std::log(f?10001.:5001.),0.,1.);}else{const char*unit=f==2?"%":" deg";if(*end&&std::strcmp(end,unit))return kResultFalse;value=f==2?std::clamp(v/200+.5,0.,1.):std::clamp(v/360,0.,1.);}return kResultOk;}
    if(id>=xs::ExtraLfoFirst&&id<xs::NewMatrixFirst&&!xs::stepsFor(id)){
      int base=xs::lfoBase(id);if(end==b||!std::isfinite(v))return kResultFalse;
      if((base==5||base==6)&&std::strcmp(end,"%")==0){value=std::clamp(v/100,0.,1.);return kResultOk;}
      return kResultFalse;
    }
    if(id==xs::MidiExpression||id==xs::Width||id==xs::DriveExtension||id==xs::DistDrive||id==xs::DistMix||id==xs::oscParam(0,3)||id==xs::oscParam(1,3)){if(end==b||!std::isfinite(v)||(*end&&std::strcmp(end,"%")))return kResultFalse;value=std::clamp(v/100,0.,1.);return kResultOk;}
    if(id==xs::Detune && end && std::strcmp(end," ct")==0)end+=3;
    if(id==xs::MasterTune && end && std::strcmp(end," ct")==0)end+=3;
    if (end == b || *end || !std::isfinite(v))
      return kResultFalse;
    if(id==xs::Detune){value=std::clamp(v/50,0.,1.);return kResultOk;}
    if(id==xs::MasterTune || isMatrixAmount(id)) {
      value=std::clamp(v/200+.5,0.,1.);return kResultOk;
    }
    value = xs::stepped(id, id < 24 ? xs::normalized(id, v) : std::clamp(v, 0., 1.));
    return xs::valid(value) ? kResultOk : kResultFalse;
  }
  ParamValue PLUGIN_API normalizedParamToPlain(ParamID hostId, ParamValue v) override {
    int id=xs::parameterIndex(hostId);if(id<0)return 0;
    if(xs::text::owns(id))return xs::text::plain(id,v,textContext());
    if(id==xs::DistOutput)return v*24-12;
    if(id>=34 && xs::stepsFor(id))return xs::discrete(id,v);
    if(id>=xs::ExtraLfoFirst&&id<xs::NewMatrixFirst)return xs::lfoBase(id)==4?xs::physical(4,v):v*100;
    if(id>=xs::LfoFeaturesFirst&&id<xs::LfoFeaturesEnd){int f=(id-xs::LfoFeaturesFirst)%5;if(f<2)return xs::lfoTime(v,f)*1000;if(f==2)return (v*2-1)*100;if(f==3)return v*360;}
    if(id==xs::Width||id==xs::DriveExtension||id==xs::DistDrive||id==xs::DistMix||id==xs::oscParam(0,3)||id==xs::oscParam(1,3))return v*100;
    if(id==xs::Detune)return v*50;
    if(id==xs::MasterTune)return (v*2-1)*100;
    if(isMatrixAmount(id))return (v*2-1)*100;
    if(id>=34)return v*100;
    if (id >= 24 && id < 27) return std::round(std::clamp(v, 0., 1.) * 5.);
    if (id >= 27 && id < 30) return xs::stepped(id, v);
    return id < 24 ? xs::physical(id, v) : EditControllerEx1::normalizedParamToPlain(hostId, v);
  }
  ParamValue PLUGIN_API plainParamToNormalized(ParamID hostId, ParamValue v) override {
    int id=xs::parameterIndex(hostId);if(id<0)return 0;
    if(xs::text::owns(id))return xs::text::fromPlain(id,v,textContext());
    if(id==xs::DistOutput)return std::clamp((v+12)/24,0.,1.);
    if(id>=34 && xs::stepsFor(id))return std::round(std::clamp(v,0.,double(xs::stepsFor(id))))/xs::stepsFor(id);
    if(id>=xs::ExtraLfoFirst&&id<xs::NewMatrixFirst)return xs::lfoBase(id)==4?xs::normalized(4,std::max(.1,v)):std::clamp(v/100,0.,1.);
    if(id>=xs::LfoFeaturesFirst&&id<xs::LfoFeaturesEnd){int f=(id-xs::LfoFeaturesFirst)%5;if(f<2)return std::log1p(std::clamp(v,0.,f?10000.:5000.))/std::log(f?10001.:5001.);if(f==2)return std::clamp(v/200+.5,0.,1.);if(f==3)return std::clamp(v/360,0.,1.);}
    if(id==xs::Width||id==xs::DriveExtension||id==xs::DistDrive||id==xs::DistMix||id==xs::oscParam(0,3)||id==xs::oscParam(1,3))return std::clamp(v/100,0.,1.);
    if(id==xs::Detune)return std::clamp(v/50,0.,1.);
    if(id==xs::MasterTune || isMatrixAmount(id))return std::clamp(v/200+.5,0.,1.);
    if(id>=34)return std::clamp(v/100,0.,1.);
    if (id >= 24 && id < 27) return std::round(std::clamp(v, 0., 5.)) / 5.;
    if (id >= 27 && id < 30) return xs::stepped(id, v);
    return id < 24 ? xs::normalized(id, v) : EditControllerEx1::plainParamToNormalized(hostId, v);
  }
  OBJ_METHODS(Controller, EditControllerEx1)
  DEFINE_INTERFACES DEF_INTERFACE(IMidiMapping) END_DEFINE_INTERFACES(EditControllerEx1)
      REFCOUNT_METHODS(EditControllerEx1)
};
View::View(Controller *c) : controller(c) {
  controller->addRef();
  controller->views.push_back(this);
  editor.readProtect=[this]{return controller->protectEnabled;};
  editor.changeProtect=[this](bool enabled){return controller->setProtect(enabled);};
  editor.lastTableSource=controller->lastTableSource;editor.selectedFilter=controller->lastFilter;editor.lastEg2Cycle=controller->lastCycle;editor.morphPage=controller->lastMorphPage;
  editor.readArpSlotStatus=[this]{return controller->readArpSlotStatus();};
  editor.readArpMonitor=[this]{return controller->readArpMonitor();};
  editor.editArp=[this](const xs::arp::edit::Request&r){return controller->editArp(r);};
  editor.learnArpChord=[this](int slot){return controller->learnArpChord(slot);};
  editor.readTempo=[this]{controller->requestClock();return controller->latestTempo.load(std::memory_order_relaxed);};editor.readSampleRate=[this]{return controller->latestRate.load(std::memory_order_relaxed);};
  rect = ViewRect(0, 0, int32(std::round(c->editorWidth)), int32(std::round(c->editorWidth * double(xs::NativeHeight) / xs::NativeWidth)));
  editor.dpiChanged = [this] {
    if (!hostScale && systemWindow) { dpi = windowDpi(HWND(systemWindow)); requestSize(); }
  };
  editor.read = [this] {
    xs::State s;
    for (int i = 0; i < xs::Count; ++i)
      s[i] = controller->getParamNormalized(xs::hostId(i));
    return s;
  };
  editor.readAssetsRevision=[this]{return controller->documentRevision();};
  editor.readAssets=[this]{return controller->documentAssets();};
  editor.restoreDocument=[this](const xs::State&s,const xs::table::Document&doc){bool ok=controller->restorePatch(s,doc);if(ok)controller->setDirty(true);return ok;};
  // MORPH: the position is polled (30 ms) only while the document holds snapshots.
  editor.readMorphPosition=[this]{if(!controller->documentAssets().morph)return -1.;controller->requestMorph();return controller->latestMorph.load(std::memory_order_relaxed);};
  editor.auditionMorph=[this](int point){controller->auditionMorph(point);};
  editor.readMorphY=[this]{return controller->latestMorphY.load(std::memory_order_relaxed);};
  editor.setMatrixDestination=[this](int slot,int destination){return controller->setMatrixDestination(slot,destination);};
  editor.restorePatch = [this](const xs::State &state){return controller->restorePatch(state);};
  editor.begin = [this](int id) { controller->beginEdit(xs::hostId(id)); };
  editor.end = [this](int id) { controller->endEdit(xs::hostId(id)); };
  editor.change = [this](int id, double v) {
    controller->setParamNormalized(xs::hostId(id), v);
    controller->performEdit(xs::hostId(id), v);
  };
}
View::~View() {
  controller->lastTableSource=editor.lastTableSource;controller->lastFilter=editor.selectedFilter;controller->lastCycle=editor.lastEg2Cycle;controller->lastMorphPage=editor.morphPage;
  editor.close();
  auto &views = controller->views;
  views.erase(std::remove(views.begin(), views.end(), this), views.end());
  controller->release();
}
tresult View::requestSize() {
  const auto width = int32(std::round(std::min(controller->editorWidth * dpi, 3000.)));
  ViewRect desired(0, 0, width, int32(std::round(width * double(xs::NativeHeight) / xs::NativeWidth)));
  if (desired.getWidth() == rect.getWidth() && desired.getHeight() == rect.getHeight()) return kResultOk;
  requestingSize = true;
  auto result = plugFrame ? plugFrame->resizeView(this, &desired) : onSize(&desired);
  requestingSize = false;
  return result;
}
tresult View::onSize(ViewRect *r) {
  if (!r || r->getWidth() < 1 || r->getWidth() > 3000 || r->getHeight() < 1 ||
      std::abs(r->getHeight() - r->getWidth() * double(xs::NativeHeight) / xs::NativeWidth) > 1.) return kInvalidArgument;
  if (!requestingSize) controller->editorWidth = std::clamp(r->getWidth() / dpi, 720., 1920.);
  editor.resize(r->getWidth(), r->getHeight());
  return CPluginView::onSize(r);
}
} // namespace
BEGIN_FACTORY_DEF(XSYNTH_VENDOR_NAME, "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(ProcessorID), PClassInfo::kManyInstances, kVstAudioEffectClass,
           XSYNTH_PRODUCT_NAME, 0, "Instrument|Synth", XSYNTH_VERSION, kVstVersionString, Processor::create)
DEF_CLASS2(INLINE_UID_FROM_FUID(ControllerID), PClassInfo::kManyInstances,
           kVstComponentControllerClass, XSYNTH_PRODUCT_NAME " Controller", 0, "", XSYNTH_VERSION, kVstVersionString,
           Controller::create)
END_FACTORY


