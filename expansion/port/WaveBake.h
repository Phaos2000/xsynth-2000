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
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
namespace xs { namespace table {

enum class CapturePoint {Output,Osc,Filter,Amp};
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
  CapturePoint capture=CapturePoint::Output; // OSC/FILTER/AMP need the engine's capture tap
  // Optional automation (MORPH SWEEP): called every 16 samples with the time from note on
  // (negative during the preroll). It may only call engine.set.
  std::function<void(Engine&,double)> automate;
};
struct Baked : Resynthesized {
  int roughFrames=0;        // frames whose cycles do not repeat cleanly
  double outputPeakDb=-120;
  std::string bakeNote;     // e.g. "C3 PLAYED, C3 - 130.8 HZ DETECTED"
};

namespace bake {
// Controls that are performance gestures, not part of the sound: left at
// their neutral reset values (§14 item 3).
// Engines with the offline capture tap (ExpandedEngine.h capture-tap patch).
template<class E,class=void> struct HasTap:std::false_type{};
template<class E> struct HasTap<E,std::void_t<decltype(std::declval<E&>().capture)>>:std::true_type{};
constexpr bool tapAvailable=HasTap<Engine>::value;
template<class E,bool=HasTap<E>::value> struct TapType{using type=char;};
template<class E> struct TapType<E,true>{using type=typename E::CaptureTap;};
template<class E> float capture(E&engine,CapturePoint point,void*tap){
  if constexpr(HasTap<E>::value){if(point!=CapturePoint::Output){auto&t=*static_cast<typename E::CaptureTap*>(tap);return point==CapturePoint::Osc?t.osc:point==CapturePoint::Filter?t.filter:t.amp;}}
  (void)point;(void)tap;return .5f*(engine.outputLeft()+engine.outputRight());}
template<class E> void attach(E&engine,typename TapType<E>::type&tap,bool on){
  if constexpr(HasTap<E>::value)engine.capture=on?&tap:nullptr;else{(void)engine;(void)tap;(void)on;}}
inline bool performance(int id){return id==30||id==31||id==AllNotesOff||id==AllSoundsOff||id==Pressure||id==Sustain||id==Sostenuto;}
}

// Renders one note of a patch offline and returns the chosen capture point,
// mono, from note on. Throws on silence or cancel.
inline std::vector<float> renderPatch(const State&patch,const Document&users,int note,float velocity,double seconds,double rate,CapturePoint point,const ResynthControl&control,double*peakOut=nullptr,const std::function<void(Engine&,double)>&hook={}){
  if(note<21||note>96)throw std::runtime_error("Bake note must be A0-C7");
  auto engine=std::make_unique<Engine>();
  engine->state=patch;engine->setAssets(&factoryBank(),&users,0);engine->reset(rate);
  for(int i=0;i<Count;++i)if(!bake::performance(i))engine->set(i,patch[i]);
  const size_t preroll=size_t(.05*rate),length=size_t((seconds+.05)*rate);
  auto automate=[&](size_t i,double t){if(hook&&(i&15)==0)hook(*engine,t);};
  for(size_t i=0;i<preroll;++i){automate(i,(double(i)-double(preroll))/rate);engine->next();}
  if(point!=CapturePoint::Output&&!bake::tapAvailable)throw std::runtime_error("This build has no OSC/FILTER/AMP capture; use OUTPUT");
  [[maybe_unused]] bake::TapType<Engine>::type tap{};
  bake::attach(*engine,tap,point!=CapturePoint::Output);
  engine->note(note,true,velocity);
  std::vector<float>mono(length);double peak=0;
  for(size_t i=0;i<length;++i){if((i&16383)==0&&control.cancel&&control.cancel->load(std::memory_order_relaxed))throw std::runtime_error("Cancelled");
    automate(i,double(i)/rate);tap={};engine->next();float v=bake::capture(*engine,point,&tap);mono[i]=v;peak=std::max(peak,double(std::abs(v)));}
  if(!(peak>1e-6))throw std::runtime_error("The patch is silent at this note (check the amp envelope, VCA and volume)");
  if(peakOut)*peakOut=peak;
  return mono;
}

inline Baked bakePatch(const State&patch,const Document&users,const BakeOptions&o,const ResynthControl&control={}){
  if(!(o.seconds>o.start)||o.seconds>30)throw std::runtime_error("Bake time must be 0-30 s with start before end");
  double peak=0;auto mono=renderPatch(patch,users,o.note,o.velocity,o.seconds,o.rate,o.capture,control,&peak,o.automate);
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
