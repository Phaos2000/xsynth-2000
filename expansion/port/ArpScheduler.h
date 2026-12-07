// GPL-2.0-or-later. Sample-accurate boundaries for the plug-in's bounded ARP chunks.
#pragma once
#include "ExpansionParameters.h"
#include "Arp.h"
#include <algorithm>
#include <cmath>
namespace xs::arp {
// The host may leave an optional ProcessContext field uninitialized when its flag is clear.
template<class ProcessContext> inline Clock processClock(const ProcessContext* context,double sampleRate) {
  Clock clock;
  clock.valid=context!=nullptr;
  clock.sigValid=false;
  clock.sampleRate=sampleRate>0?sampleRate:44100.;
  if(!context)return clock;
  const auto flags=context->state;
  clock.playing=(flags&ProcessContext::kPlaying)!=0;
  if(flags&ProcessContext::kTempoValid){
    const double bpm=context->tempo;
    if(std::isfinite(bpm)&&bpm>0)clock.bpm=bpm;
  }
  if(flags&ProcessContext::kProjectTimeMusicValid){
    const double ppq=context->projectTimeMusic;
    if(std::isfinite(ppq)){clock.ppq=ppq;clock.ppqValid=true;}
  }
  if(flags&ProcessContext::kBarPositionValid){
    const double bar=context->barPositionMusic;
    if(std::isfinite(bar)){clock.barPpq=bar;clock.barValid=true;}
  }
  if(flags&ProcessContext::kTimeSigValid){
    const int numerator=context->timeSigNumerator,denominator=context->timeSigDenominator;
    if(numerator>0&&denominator>0){clock.sigNum=numerator;clock.sigDen=denominator;clock.sigValid=true;}
  }
  return clock;
}
inline constexpr bool chunkRelevant(int id,bool previewSlotCurve=false) {
  // A snapshot change can replace a plan; a queued slot previews Gate/Swing
  // using the host curve even between regular MORPH ticks.
  return arpParameter(id)||id==Sustain||id==AllNotesOff||id==AllSoundsOff||id==MorphSnapshots||(id==MorphCurve&&previewSlotCurve);
}
// Input gathering must never silently discard a later NoteOff. Keep the normal
// capacity and reserve one additional item for a safety panic at the first
// unrepresentable note event; subsequent input in this pathological chunk is
// discarded and the next chunk starts with an empty key/voice ledger.
inline constexpr int MaxHostInputs=512;
using HostInputs=std::array<Input,MaxHostInputs+1>;
inline void appendHostInput(HostInputs&buffer,int&count,const Input&item){
  if(item.kind==Input::Note&&!validNoteInput(item))return;
  if(count<MaxHostInputs)buffer[count++]=item;
  else if(count==MaxHostInputs)buffer[count++]={item.offset,0,false,0.f,-1,Input::Panic};
}
// Invalid note-ons are not releases. Valid zero velocity remains one.
inline void appendHostNoteOn(HostInputs&buffer,int&count,int offset,int pitch,int channel,float velocity,int32_t id){
  if(validNoteAddress(pitch,channel)&&validNoteVelocity(velocity))
    appendHostInput(buffer,count,{offset,uint8_t(pitch),velocity>0,velocity,id,Input::Note,uint8_t(channel)});
}
inline void appendHostNoteOff(HostInputs&buffer,int&count,int offset,int pitch,int channel,int32_t id){
  if(validNoteAddress(pitch,channel))appendHostInput(buffer,count,{offset,uint8_t(pitch),false,0.f,id,Input::Note,uint8_t(channel)});
}
// One physical pedal, routed to exactly one consumer. On ARP -> direct
// the new direct pedal becomes active only after generated notes are released.
struct SustainRouter {
  bool physical=false,arpDown=false;
  void reset(bool down=false){physical=down;arpDown=false;}
  struct Route {bool arpChanged,arpValue,directValue,deferDirect;};
  Route prepare(bool enabled,bool enteringDirect){
    const bool arpValue=enabled&&physical;
    const Route route{arpDown!=arpValue,arpValue,!enabled&&physical,enteringDirect};
    arpDown=arpValue;
    return route;
  }
};
// Called after applying automation at sample. Split before future ARP-affecting
// events; continuous ramps must be sampled until their next point.
template<class Lane> int chunkSamples(const Lane*lanes,int count,int sample,int remaining,bool previewSlotCurve=false) {
  int n=std::min(64,remaining);
  for(int i=0;i<count;++i){
    const auto&lane=lanes[i];
    if(!lane.available||!chunkRelevant(lane.id,previewSlotCurve))continue;
    if(lane.continuous)n=std::min(n,1);
    else n=std::min(n,std::max(1,lane.offset-sample));
  }
  return n;
}
// Called after the current sample's automation, ARP outputs, slot writeback
// and MORPH tick. Workers may render a half-open event-free span [sample,end).
// All lane writes (not merely ARP-related ones) can change the engine.
template<class Lane> int renderSpan(const Lane*lanes,int count,int sample,int remaining,
                                   int chunkEnd,int nextOut,int nextSlot,int untilMorph) {
  int n=std::min({64,remaining,chunkEnd-sample,untilMorph});
  if(nextOut>=0)n=std::min(n,std::max(1,nextOut-sample));
  if(nextSlot>=0)n=std::min(n,std::max(1,nextSlot-sample));
  for(int i=0;i<count&&n>1;++i){const auto&lane=lanes[i];if(!lane.available)continue;
    // CC11 is sampled at MORPH ticks and note events; their boundaries already split the span.
    if(lane.continuous&&lane.id!=MidiExpression&&lane.offset>lane.previousOffset)n=1;
    else n=std::min(n,std::max(1,lane.offset-sample));}
  return n;
}

}
