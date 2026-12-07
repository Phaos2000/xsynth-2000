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
  bool freeze=false;        // FREEZE (§5.2): hold all modulation at each frame time, settle, then capture
  bool adaptive=false;      // ADAPTIVE FRAMES: keep at most `frames`, placed where the sound changes
  // Optional automation (MORPH SWEEP): called every 16 samples with the time from note on
  // (negative during the preroll). It may only call engine.set.
  std::function<void(Engine&,double)> automate;
};
struct Baked : Resynthesized {
  int roughFrames=0;        // frames whose cycles do not repeat cleanly
  double outputPeakDb=-120;
  std::string bakeNote;     // e.g. "C3 PLAYED, C3 - 130.8 HZ DETECTED"
  // COMPARE (§12.9): log-spectral distance per frame between the table and the
  // live render at that frame's time, over the harmonics within 60 dB of the
  // loudest. 0 dB = identical harmonic levels.
  std::vector<double>differenceDb;double meanDifferenceDb=0,worstDifferenceDb=0;int worstFrame=0;
};

namespace bake {
// Morph automation must follow the dense frame grid, not the adaptive
// retention budget. Continuous analysis uses all available frames, while
// the more expensive FREEZE path renders at least 64.
inline int renderedFrameCount(const BakeOptions&o){
  const int frames=o.adaptive?(o.freeze?std::max(o.frames,64):analyze::MaxFrames):o.frames;
  return std::clamp(frames,1,analyze::MaxFrames);
}
// Harmonic peak amplitudes of the live render around time c (Hann window over 4
// periods of the local pitch) and of a table frame (exact DFT bins).
inline std::vector<double> liveHarmonics(const std::vector<float>&x,double rate,double c,double hz,int H,const ResynthControl&control={}){
  int n=int(std::lround(4*rate/hz)),start=int(std::lround(c*rate))-n/2;std::vector<double>a(size_t(H)+1,0.);
  if(start<0)start=0;if(start+n>int(x.size()))start=int(x.size())-n;if(start<0||n<8)return a;
  const double tau=6.283185307179586476925286766559;double wsum=0;for(int i=0;i<n;++i)wsum+=.5-.5*std::cos(tau*i/n);
  for(int k=1;k<=H;++k){resynth::checkCancel(control);double re=0,im=0,w=tau*k*hz/rate;for(int i=0;i<n;++i){double h=.5-.5*std::cos(tau*i/n),v=x[size_t(start+i)]*h;re+=v*std::cos(w*i);im-=v*std::sin(w*i);}
    a[size_t(k)]=2*std::hypot(re,im)/wsum;}
  return a;
}
// A frame's time in the region: even frames sit at their centres; adaptive ones at their Position.
inline double frameTime(const Converted&c,double start,double end,int f){
  if(c.positions.size()==size_t(c.frames))return start+double(c.positions[size_t(f)])*(end-start);return start+(f+.5)*(end-start)/std::max(1,c.frames);}
inline void compare(Baked&b,const std::vector<float>&mono,double rate,const ResynthControl&control={}){
  const auto&t=b.track;const int M=b.length;b.differenceDb.assign(size_t(b.frames),0.);if(t.times.empty())return;
  double sum=0;b.worstDifferenceDb=0;
  for(int f=0;f<b.frames;++f){resynth::checkCancel(control);double c=frameTime(b,b.regionStart,b.regionEnd,f);size_t h=0;double best=1e9;
    for(size_t i=0;i<t.times.size();++i){double d=std::abs(t.times[i]-c);if(d<best){best=d;h=i;}}
    double hz=t.hz[h];if(!(hz>0))continue;int H=std::clamp(int(.45*rate/hz),1,std::min(64,M/2-1));
    auto live=liveHarmonics(mono,rate,c,hz,H,control);
    std::vector<convert::Complex>X(b.samples.begin()+ptrdiff_t(size_t(f)*M),b.samples.begin()+ptrdiff_t(size_t(f+1)*M));convert::fft(X,false);
    // Table levels are normalized; match overall gain first, then compare shapes.
    std::vector<double>tab(size_t(H)+1);double lp=0,tp=0;for(int k=1;k<=H;++k){tab[size_t(k)]=2*std::abs(X[size_t(k)])/M;lp=std::max(lp,live[size_t(k)]);tp=std::max(tp,tab[size_t(k)]);}
    if(!(lp>0&&tp>0))continue;double gainNum=0,gainDen=0;
    for(int k=1;k<=H;++k){gainNum+=live[size_t(k)]*tab[size_t(k)];gainDen+=tab[size_t(k)]*tab[size_t(k)];}double g=gainNum/gainDen;
    double e=0;int n=0;const double floorLive=lp*1e-3;
    for(int k=1;k<=H;++k){if(live[size_t(k)]<floorLive&&tab[size_t(k)]*g<floorLive)continue;
      double d=20*std::log10(std::max(live[size_t(k)],floorLive)/std::max(tab[size_t(k)]*g,floorLive));e+=d*d;++n;}
    double lsd=n?std::sqrt(e/n):0;b.differenceDb[size_t(f)]=lsd;sum+=lsd;if(lsd>b.worstDifferenceDb){b.worstDifferenceDb=lsd;b.worstFrame=f;}}
  b.meanDifferenceDb=b.frames?sum/b.frames:0;
}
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
// Engines with the offline FREEZE flag.
template<class E,class=void> struct HasFreeze:std::false_type{};
template<class E> struct HasFreeze<E,std::void_t<decltype(std::declval<E&>().freeze)>>:std::true_type{};
constexpr bool freezeAvailable=HasFreeze<Engine>::value;
template<class E> void setFreeze(E&engine,bool on){if constexpr(HasFreeze<E>::value)engine.freeze=on;else{(void)engine;(void)on;}}
template<class E> void expandedPath(E&engine){if constexpr(HasFreeze<E>::value)engine.useExpandedPath();else (void)engine;}
inline bool performance(int id){return id==30||id==31||id==AllNotesOff||id==AllSoundsOff||id==Pressure||id==Sustain||id==Sostenuto;}
}

// Renders one note of a patch offline and returns the chosen capture point,
// mono, from note on. Throws on silence or cancel.
inline std::vector<float> renderPatch(const State&patch,const Document&users,int note,float velocity,double seconds,double rate,CapturePoint point,const ResynthControl&control,double*peakOut=nullptr,const std::function<void(Engine&,double)>&hook={}){
  resynth::checkCancel(control);
  if(note<21||note>96)throw std::runtime_error("Bake note must be A0-C7");
  auto engine=std::make_unique<Engine>();
  engine->state=patch;engine->setAssets(&factoryBank(),&users,0);engine->reset(rate);
  for(int i=0;i<Count;++i)if(!bake::performance(i))engine->set(i,patch[i]);
  const size_t preroll=size_t(.05*rate),length=size_t((seconds+.05)*rate);
  auto automate=[&](size_t i,double t){if(hook&&(i&15)==0)hook(*engine,t);};
  for(size_t i=0;i<preroll;++i){if((i&4095)==0)resynth::checkCancel(control);automate(i,(double(i)-double(preroll))/rate);engine->next();}
  if(point!=CapturePoint::Output&&!bake::tapAvailable)throw std::runtime_error("This build has no OSC/FILTER/AMP capture; use OUTPUT");
  [[maybe_unused]] bake::TapType<Engine>::type tap{};
  bake::attach(*engine,tap,point!=CapturePoint::Output);
  engine->note(note,true,velocity);
  std::vector<float>mono(length);double peak=0;
  for(size_t i=0;i<length;++i){if((i&4095)==0)resynth::checkCancel(control);
    automate(i,double(i)/rate);tap={};engine->next();float v=bake::capture(*engine,point,&tap);mono[i]=v;peak=std::max(peak,double(std::abs(v)));}
  resynth::checkCancel(control);
  if(!(peak>1e-6))throw std::runtime_error("The patch is silent at this note (check the amp envelope, VCA and volume)");
  if(peakOut)*peakOut=peak;
  return mono;
}

// FREEZE: play the note once; at each frame time copy the private engine, hold
// every envelope, LFO and glide in the copy, let it settle (at least 30 ms and
// 8 cycles), then take 4 cycles and resynthesize one frame. Frames are aligned
// in turn. A frame whose last two cycles differ (periodicity error > 1e-3)
// counts as rough. Fast LFOs and resonant filters give clean frames this way.
inline Baked bakeFrozen(const State&patch,const Document&users,const BakeOptions&o,const ResynthControl&control={}){
  resynth::checkCancel(control);
  if(!bake::freezeAvailable)throw std::runtime_error("This build has no FREEZE");
  if(o.note<21||o.note>96)throw std::runtime_error("Bake note must be A0-C7");
  if(!(o.seconds>o.start)||o.seconds>30)throw std::runtime_error("Bake time must be 0-30 s with start before end");
  if(o.capture!=CapturePoint::Output&&!bake::tapAvailable)throw std::runtime_error("This build has no OSC/FILTER/AMP capture; use OUTPUT");
  using convert::Complex;const int F=bake::renderedFrameCount(o),M=o.length,H=M/2-1;const double rate=o.rate,hz=440*std::exp2((o.note-69)/12.);
  // The engine is not copyable (voice pointers), so each frame replays the note up to its time.
  auto start=[&]{auto e=std::make_unique<Engine>();e->state=patch;e->setAssets(&factoryBank(),&users,0);e->reset(rate);bake::expandedPath(*e);
    for(int i=0;i<Count;++i)if(!bake::performance(i))e->set(i,patch[i]);
    for(size_t i=0,n=size_t(.05*rate);i<n;++i){
      if((i&4095)==0)resynth::checkCancel(control);
      if(o.automate&&(i&15)==0)o.automate(*e,(double(i)-double(n))/rate);
      e->next();
    }e->note(o.note,true,o.velocity);return e;};
  const size_t settle=size_t(std::max(.03,8/hz)*rate),take=size_t(std::max(.4*rate,std::ceil(16*rate/hz)+8));double span=(o.seconds-o.start)/F;
  std::vector<std::vector<Complex>>frames;frames.reserve(size_t(F));Baked b;double peak=0;int rough=0;
  [[maybe_unused]] bake::TapType<Engine>::type tap{};
  for(int f=0;f<F;++f){
    resynth::checkCancel(control);
    if(control.progress)control.progress->store(float(f)/float(F),std::memory_order_relaxed);
    auto held=start();size_t at=size_t((o.start+(f+.5)*span)*rate);
    for(size_t i=0;i<at;++i){if((i&4095)==0)resynth::checkCancel(control);
      if(o.automate&&(i&15)==0)o.automate(*held,double(i)/rate); // MORPH SWEEP: the frame's morph state is in place when the frame freezes
      held->next();peak=std::max(peak,double(std::abs(.5f*(held->outputLeft()+held->outputRight()))));}
    bake::setFreeze(*held,true);bake::attach(*held,tap,o.capture!=CapturePoint::Output);
    std::vector<float>x(settle+take);for(size_t i=0;i<x.size();++i){if((i&4095)==0)resynth::checkCancel(control);auto&v=x[i];tap={};held->next();v=bake::capture(*held,o.capture,&tap);peak=std::max(peak,double(std::abs(v)));}
    // Periodicity: the last two cycles at the note's period.
    size_t per=size_t(std::lround(rate/hz));double e=0,ref=0;for(size_t i=x.size()-per;i<x.size();++i){double d=x[i]-x[i-per];e+=d*d;ref+=double(x[i])*x[i];}
    // Frames below -60 dBFS RMS (a closed filter) only hold ringing residue; they are not counted.
    if(ref>per*1e-6&&e/ref>1e-3)++rough;
    std::vector<float>cycles(x.end()-ptrdiff_t(take),x.end());ResynthOptions r;r.frames=1;r.length=M;r.average=4;r.removeDC=o.removeDC;r.pitch=PitchMode::Lock;r.lockHz=0;r.regionStart=0;r.regionEnd=double(take)/rate;
    Resynthesized c=resynthesize(cycles,rate,r,control);
    std::vector<Complex>X(c.samples.begin(),c.samples.end());convert::fft(X,false);
    if(!frames.empty())resynth::rotate(X,M,H,resynth::alignment(X,frames.back(),M,H));frames.push_back(std::move(X));}
  resynth::checkCancel(control);
  if(!(peak>1e-6))throw std::runtime_error("The patch is silent at this note (check the amp envelope, VCA and volume)");
  std::vector<float>out;out.reserve(size_t(F)*size_t(M));float top=0;
  for(auto&X:frames){resynth::checkCancel(control);X[size_t(M/2)]=0;X[0]=o.removeDC?0:X[0].real();for(int k=1;k<M/2;++k)X[size_t(M-k)]=std::conj(X[size_t(k)]);convert::fft(X,true);
    for(int i=0;i<M;++i){float v=float(X[size_t(i)].real());out.push_back(v);top=std::max(top,std::abs(v));}}
  if(o.level==LevelMode::Flatten||top>1){float g=top>0?.98f/top:1.f;if(top>1||o.level==LevelMode::Flatten){b.gain=g;b.peakFitted=top>1;for(auto&v:out)v*=g;}}
  b.samples=std::move(out);b.length=M;b.frames=F;b.resampled=true;b.regionStart=o.start;b.regionEnd=o.seconds;b.medianHz=hz;b.outputPeakDb=20*std::log10(peak);b.roughFrames=rough;
  b.note=resynth::noteName(hz)+" - FROZEN";b.bakeNote=resynth::noteName(hz)+" PLAYED - FROZEN PER FRAME";
  b.details=std::to_string(F)+" frames x "+std::to_string(M)+" samples, modulation held at each frame time";
  if(rough)b.details+="; "+std::to_string(rough)+" frame"+(rough==1?" does":"s do")+" not settle to a repeating cycle (noise, unison drift or feedback)";
  if(o.adaptive)adaptFrames(b,o.frames);
  resynth::checkCancel(control);return b;
}
inline Baked bakePatch(const State&patch,const Document&users,const BakeOptions&o,const ResynthControl&control={}){
  resynth::checkCancel(control);
  if(o.freeze)return bakeFrozen(patch,users,o,control);
  if(!(o.seconds>o.start)||o.seconds>30)throw std::runtime_error("Bake time must be 0-30 s with start before end");
  double peak=0;auto mono=renderPatch(patch,users,o.note,o.velocity,o.seconds,o.rate,o.capture,control,&peak,o.automate);
  ResynthOptions r;r.frames=o.frames;r.adaptive=o.adaptive;r.length=o.length;r.removeDC=o.removeDC;r.level=o.level;r.regionStart=o.start;r.regionEnd=o.seconds;r.phase=o.phase;
  Baked b;static_cast<Resynthesized&>(b)=resynthesize(mono,o.rate,r,control);b.outputPeakDb=20*std::log10(peak);
  // Periodicity per frame from the pitch clarity of the hops it covers.
  const auto&t=b.track;double span=(b.regionEnd-b.regionStart)/std::max(1,b.frames);
  for(int f=0;f<b.frames;++f){double mid=bake::frameTime(b,b.regionStart,b.regionEnd,f),a=mid-span/2,e=mid+span/2,sum=0;int n=0;
    for(size_t h=0;h<t.times.size();++h)if(t.times[h]>=a&&t.times[h]<e){sum+=t.clarity[h];++n;}
    if(n&&sum/n<.9)++b.roughFrames;}
  bake::compare(b,mono,o.rate,control);
  resynth::checkCancel(control);
  {auto d=b.note;auto cut=d.find(" - ");b.bakeNote=resynth::noteName(440*std::exp2((o.note-69)/12.))+" PLAYED - "+(cut==std::string::npos?d+" DETECTED":d.substr(0,cut)+" DETECTED"+d.substr(cut));}
  if(b.roughFrames)b.details+="; "+std::to_string(b.roughFrames)+" frame"+(b.roughFrames==1?" does":"s do")+" not repeat cleanly (detuned voices, noise or effects)";
  return b;
}
}} // namespace xs::table
