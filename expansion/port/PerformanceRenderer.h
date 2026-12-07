// GPL-2.0-or-later. Shared VST and offline performance rendering up to the stereo output before PROTECT.
#pragma once
#include "Core.h"
#include "Morph.h"
#include "ArpScheduler.h"
#include "ArpSlotHost.h"
#include "ArpMatrixModulation.h"
#include "Simd.h"
#if defined(__aarch64__) || defined(_M_ARM64)
#include <cfenv>
#endif

namespace xs {
struct PerformanceDenormals {
#if defined(__aarch64__) || defined(_M_ARM64)
 // The pinned SSE2NEON MXCSR helpers only change rounding. Set ARM's flush
 // mode explicitly and restore the host's control and exception flags.
 std::fenv_t previous{};
 PerformanceDenormals(){std::fegetenv(&previous);_MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);}
 ~PerformanceDenormals(){std::fesetenv(&previous);}
#else
 unsigned previous=_mm_getcsr();
 PerformanceDenormals(){_mm_setcsr(previous|0x8040);}
 ~PerformanceDenormals(){_mm_setcsr(previous);}
#endif
};

struct PerformanceLane {
  int id, offset, previousOffset;
  bool available, continuous;
};

// Each renderer owns the synth and its gesture state. The host adapter handles
// telemetry, output protection and conversion of host events and automation.
class PerformanceRenderer {
public:
  xs::Engine engine;
  xs::morph::Runtime morph; // MORPH layer between host writes and the engine (inert with no snapshots)
  xs::morph::TickClock morphTick;
  uint32_t morphNoise=0x6d6f7270;
  // ARP between note input and the engine: pass-through when OFF. Runs in chunks of <= 64 samples
  // (Arp.h contract), so its output never exceeds MinOutCapacity events per chunk.
  xs::arp::Engine arp;
  std::array<xs::arp::Out,xs::arp::MinOutCapacity> arpOut{};
  xs::arp::HostInputs arpIn{};
  int arpOutCount=0,arpOutNext=0,arpChunkStart=0,arpChunkEnd=0;
  xs::arp::SlotTransition slotTransition;
  xs::arp::SlotSelection slotSelection;
  unsigned slotExplicitWrites=0;
  xs::arp::SustainRouter sustainRouter;

  PerformanceRenderer() { arp.setSlotHook({this,onArpSlot}); }
  PerformanceRenderer(const PerformanceRenderer &)=delete;
  PerformanceRenderer &operator=(const PerformanceRenderer &)=delete;

  void resetArp() {
    arp.panic();arpOutCount=arpOutNext=arpChunkStart=arpChunkEnd=0;
    slotTransition.reset();sustainRouter.reset();engine.setArpMods(0,0);
  }

  void restoreSound(const xs::State &base,const table::Bank*factory,const table::Document*document,
                    int owner,bool preserve) {
    engine.setAssets(factory,document,owner);for(int i=0;i<xs::Count;++i)if(!preserve || (i!=30&&i!=31&&i!=xs::AllNotesOff&&i!=xs::AllSoundsOff&&i!=xs::Pressure&&i!=xs::Sustain&&i!=xs::Sostenuto))engine.set(i,base[i]);
        if(!preserve)morph.resetExpression();
        morph.install(document&&document->morph?*document->morph:xs::morph::Set{},base.data(),engine);morphTick.reset();
        const int arpSlot=xs::discrete(xs::ArpSlot,base[xs::ArpSlot]);sustainRouter.reset(preserve?sustainRouter.physical:base[xs::Sustain]>=.5);
        if(document&&document->arp)arp.restorePatch(*document->arp,arpSlot);
        else arp.restorePatch(xs::arp::Patch{},arpSlot);slotSelection.restore(arp);
  }

  // All callbacks inline on the audio thread. No heap storage or virtual dispatch.
  template<class Lane,class Apply,class Gather,class SlotChange,class Audio>
  bool renderPerformance(int frames,const xs::arp::Clock &arpClock,const Lane*lanes,int active,
                         Apply&& apply,Gather&& gather,SlotChange&& slotChange,Audio&& audio,int hostEventCount=0) {
    // A full note buffer may insert a safety panic. Keep its existing sample
    // and recovery boundary, including room for a synthetic sustain event.
    const bool preserveInputBoundaries=hostEventCount>=xs::arp::MaxHostInputs;
    bool numericChanged=false;
    auto runArp=[&](int start,int n) {
      slotTransition.reset();arpSettings();
      int inCount=0;
      const auto route=sustainRouter.prepare(arp.settings.state!=xs::arp::State::Off,arp.enteringDirect());
      if(route.arpChanged)arpIn[inCount++]={0,0,route.arpValue,0.f,-1,xs::arp::Input::Sustain};
      // Never let a held direct pedal catch generated note-offs. On ARP -> direct
      // the ToDirect barrier re-engages the pedal after releasing generated notes.
      const bool directDown=route.directValue&&!route.deferDirect;
      if((engine.state[xs::Sustain]>=.5)!=directDown)engine.set(xs::Sustain,directDown?1.:0.);
      gather(start,n,arpIn,inCount);
      xs::arp::stableSort(arpIn.begin(),arpIn.begin()+inCount,[](const xs::arp::Input&a,const xs::arp::Input&b){return a.offset<b.offset;});
      xs::arp::Clock c=xs::arp::offsetClock(arpClock,start,arp.settings.freeBpm);
      arpOutCount=arp.process(c,n,arpIn.data(),inCount,arpOut.data(),int(arpOut.size()));arpOutNext=0;arpChunkStart=start;arpChunkEnd=start+n;
    };
    auto applyArp=[&](int sample) {
      if(slotTransition.offset>=0&&arpChunkStart+slotTransition.offset==sample){
        auto announce=[&](int id,double v){
          const bool changed=morph.hostValue(engine.state.data(),id)!=v;
          if(!morph.write(id,v,engine))engine.set(id,v);
          if(changed)slotChange(sample,id,v);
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
    if(frames==0){apply(0);runArp(0,0);applyArp(0);return numericChanged;}
    arpChunkEnd=0;arpOutCount=arpOutNext=0;
    float blockLeft[64],blockRight[64];
    for(int i=0;i<frames;) {
      if(active)apply(i);else slotExplicitWrites=0;
      if(i==arpChunkEnd){
        const int queued=arp.queued();
        const bool previewSlotCurve=active&&queued>=0&&morph.isActive()&&!arp.keepSettings&&arp.authoredPattern(queued).play.valid&&
          (morph.currentPlan().morphed(xs::ArpGate)||morph.currentPlan().morphed(xs::ArpSwing));
        int n=xs::arp::chunkSamples(lanes,active,i,frames-i,previewSlotCurve);
        n=xs::arp::matrix::limitedChunk(n,engine.state,engine.arpMatrixSlots(),lanes,active,i,preserveInputBoundaries);
        if(morph.isActive())n=std::min(n,morphTick.arpSpan());
        runArp(i,n);
      }
      applyArp(i);
      if(morph.isActive()&&morphTick.due())morph.tick(engine,morph.inputs(engine));
      int span=1;
#ifdef XSYNTH_WORKER_THREADS
      // Host note events are already consumed by runArp. Bound the render by
      // its pending outputs AND the independent slot writeback marker.
      // Serial-only frames cannot use an event-free worker span. Avoid the
      // lane scan and worker boundary arithmetic without skipping any event.
      if(engine.canAttemptWorkerBlock()){
        const int nextOut=arpOutNext<arpOutCount?arpChunkStart+arpOut[arpOutNext].offset:-1;
        const int nextSlot=slotTransition.offset>=0?arpChunkStart+slotTransition.offset:-1;
        const int untilMorph=morph.isActive()?morphTick.untilTick():64;
        span=xs::arp::renderSpan(lanes,active,i,frames-i,arpChunkEnd,nextOut,nextSlot,untilMorph);
      }
#endif
      const int rendered=engine.nextBlock(blockLeft,blockRight,span);
      if(morph.isActive())morphTick.advance(rendered);else morphTick.reset();
      for(int k=0;k<rendered;++k,++i)audio(i,blockLeft[k],blockRight[k]);
    }
    return numericChanged;
  }
private:
  xs::arp::matrix::Values arpMatrixValues;
  void arpSettings(){
    using namespace xs; const auto &s=engine.state; auto &a=arp.settings;
    a.state=arp::State(discrete(ArpState,s[ArpState]));
    arpMatrixValues={};
    if(a.state!=arp::State::Off&&engine.arpMatrixSlots())arpMatrixValues=arp::matrix::evaluate(s,engine.arpMatrixTargets(),engine.arpMatrixSlots(),[&](int l){return engine.morphLfo(l);});
    a.order=arp::Order(discrete(ArpOrder,s[ArpOrder]));
    a.stepBeats=ArpRateBeats[discrete(ArpRate,s[ArpRate])];a.octaves=1+discrete(ArpOctaves,s[ArpOctaves]);
    a.octOrder=arp::OctOrder(discrete(ArpOctOrder,s[ArpOctOrder]));a.gate=arpGate(arpMatrixValues.effective(ArpGate,s[ArpGate]));a.swing=arpSwing(s[ArpSwing]);
    arpMatrixValues.setGrid(a);
    a.chance=arpMatrixValues.effective(ArpChance,s[ArpChance]);a.velocity=arp::VelSource(discrete(ArpVelocity,s[ArpVelocity]));a.restart=arp::Restart(discrete(ArpRestart,s[ArpRestart]));
    a.fill=s[ArpFill]>=.5;a.transpose=discrete(ArpTranspose,s[ArpTranspose])-24;a.scaleRoot=discrete(ArpScaleRoot,s[ArpScaleRoot]);
    a.scale=arp::Scale(discrete(ArpScale,s[ArpScale]));a.degrees=s[ArpNoteMode]>=.5;a.accent=arpMatrixValues.effective(ArpAccent,s[ArpAccent]);
    a.chord=discrete(ArpChord,s[ArpChord])-1;a.chordMode=arp::chords::Mode(discrete(ArpChordMode,s[ArpChordMode]));a.chordShape=discrete(ArpChordShape,s[ArpChordShape]);
    a.chordVoice=arp::chords::Voicing(discrete(ArpChordVoice,s[ArpChordVoice]));a.chordInv=discrete(ArpChordInv,s[ArpChordInv]);
  }
  static void onArpSlot(void* context,int offset,int slot,const xs::arp::Pattern::Play*play,const xs::arp::Settings&before,xs::arp::Settings&after){
    auto&self=*static_cast<PerformanceRenderer*>(context);
    self.slotTransition.prepare(offset,slot,play,offset==0?self.slotExplicitWrites:0,before,after,[&](int id,double value){
      // ARP may precompute future samples. MORPH position is constant across
      // each chunk; preview the effective value without changing live state.
      return self.arpMatrixValues.effective(id,self.morph.previewBaseWrite(id,value));
    });
    self.arpMatrixValues.setGrid(after);
  }
};
} // namespace xs
