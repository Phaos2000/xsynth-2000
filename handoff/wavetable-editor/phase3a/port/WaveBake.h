// GPL-2.0-or-later. PATCH -> TABLE, phase 3a core (design §5, §12.3, §14).
// Renders the current patch offline on a private Engine (the live engine and
// render path are untouched), then turns the rendered note into frames with
// the recording path (pitch-followed cycles, aligned phase). Capture point:
// the final output (OSC / FILTER / AMP taps come with the engine patch).
// Off the UI and audio threads only.
#pragma once
#include "Core.h"
#include "DocumentAssets.h"
#include "WaveResynth.h"
#include <cstring>
#include <memory>
namespace xs { namespace table {

struct BakeOptions {
  int note=48;              // C3: the note USER tables are prepared for
  float velocity=.8f;
  double seconds=2;         // timeline end, from note on
  double start=0;           // timeline start
  int frames=64,length=2048;
  double rate=48000;
  bool removeDC=true;       // §14 item 4
  LevelMode level=LevelMode::Source;
  PhaseMode phase=PhaseMode::Align;
};
struct Baked : Resynthesized {
  int roughFrames=0;        // frames whose cycles do not repeat cleanly
  double outputPeakDb=-120;
  std::string bakeNote;     // e.g. "C3 PLAYED, C3 - 130.8 HZ DETECTED"
};

namespace bake {
// Controls that are performance gestures, not part of the sound: left at
// their neutral reset values (§14 item 3).
inline bool performance(int id){return id==30||id==31||id==AllNotesOff||id==AllSoundsOff||id==Pressure||id==Sustain||id==Sostenuto;}
}

inline Baked bakePatch(const State&patch,const Document&users,const BakeOptions&o,const ResynthControl&control={}){
  if(o.note<21||o.note>96)throw std::runtime_error("Bake note must be A0-C7");
  if(!(o.seconds>o.start)||o.seconds>30)throw std::runtime_error("Bake time must be 0-30 s with start before end");
  auto engine=std::make_unique<Engine>();
  engine->state=patch;engine->setAssets(&factoryBank(),&users,0);engine->reset(o.rate);
  for(int i=0;i<Count;++i)if(!bake::performance(i))engine->set(i,patch[i]);
  const size_t preroll=size_t(.05*o.rate),length=size_t((o.seconds+.05)*o.rate);
  for(size_t i=0;i<preroll;++i)engine->next();
  engine->note(o.note,true,o.velocity);
  std::vector<float>mono(length);double peak=0;
  for(size_t i=0;i<length;++i){if((i&16383)==0&&control.cancel&&control.cancel->load(std::memory_order_relaxed))throw std::runtime_error("Cancelled");
    engine->next();float v=.5f*(engine->outputLeft()+engine->outputRight());mono[i]=v;peak=std::max(peak,double(std::abs(v)));}
  if(!(peak>1e-6))throw std::runtime_error("The patch is silent at this note (check the amp envelope, VCA and volume)");
  ResynthOptions r;r.frames=o.frames;r.length=o.length;r.removeDC=o.removeDC;r.level=o.level;r.regionStart=o.start;r.regionEnd=o.seconds;r.phase=o.phase;
  Baked b;static_cast<Resynthesized&>(b)=resynthesize(mono,o.rate,r,control);b.outputPeakDb=20*std::log10(peak);
  // Periodicity per frame from the pitch clarity of the hops it covers.
  const auto&t=b.track;double span=(b.regionEnd-b.regionStart)/std::max(1,b.frames);
  for(int f=0;f<b.frames;++f){double a=b.regionStart+f*span,e=a+span,sum=0;int n=0;
    for(size_t h=0;h<t.times.size();++h)if(t.times[h]>=a&&t.times[h]<e){sum+=t.clarity[h];++n;}
    if(n&&sum/n<.9)++b.roughFrames;}
  b.bakeNote=resynth::noteName(440*std::exp2((o.note-69)/12.))+" PLAYED, "+b.note+" DETECTED";
  if(b.roughFrames)b.details+="; "+std::to_string(b.roughFrames)+" frame"+(b.roughFrames==1?" does":"s do")+" not repeat cleanly (detuned voices, noise or effects)";
  return b;
}
}} // namespace xs::table
