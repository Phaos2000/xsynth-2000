// GPL-2.0-or-later. A -> B keyframes for PATCH -> TABLE (design §13.1, §14
// items 1-4). WAVE: one cycle of each end at its amp-envelope peak, then the
// waveform morph between them (power-domain magnitude, shortest-path phase,
// after alignment). PARAM: each frame renders the patch with continuous
// parameters interpolated from A to B; switches and performance controls are
// held at A and reported. Off the UI and audio threads only.
#pragma once
#include "WaveBake.h"
namespace xs { namespace table {

enum class MorphMethod {Wave,Param};
struct KeyframeOptions {
  int frames=64,length=2048,note=48;float velocity=.8f;double rate=48000;
  MorphMethod method=MorphMethod::Wave;CapturePoint capture=CapturePoint::Output;bool removeDC=true;
};
struct KeyframeResult : Converted {int held=0;std::string summary;};

namespace keyframe {
using convert::Complex;
// One aligned cycle of a patch, taken just after its amp-envelope peak
// (never at sustain: §14 item 4), averaged over 4 cycles.
inline std::vector<Complex> peakCycle(const State&patch,const Document&users,const KeyframeOptions&o,const ResynthControl&control){
  auto mono=renderPatch(patch,users,o.note,o.velocity,1.0,o.rate,o.capture,control);
  const size_t window=size_t(.01*o.rate);size_t best=0;double loud=-1;
  for(size_t s=size_t(.005*o.rate);s+window<mono.size();s+=window/2){double e=0;for(size_t i=0;i<window;++i)e+=double(mono[s+i])*mono[s+i];if(e>loud){loud=e;best=s;}}
  double hz=440*std::exp2((o.note-69)/12.),span=std::max(.04,8/hz);
  double start=std::min(double(best)/o.rate,double(mono.size())/o.rate-span-.06);
  ResynthOptions r;r.frames=1;r.length=o.length;r.average=4;r.removeDC=o.removeDC;r.regionStart=std::max(0.,start);r.regionEnd=r.regionStart+span;
  auto c=resynthesize(mono,o.rate,r,control);
  std::vector<Complex>X(c.samples.begin(),c.samples.end());convert::fft(X,false);return X;
}
inline State interpolate(const State&a,const State&b,double t,int&held){
  State s=a;held=0;
  for(int i=0;i<Count;++i){if(bake::performance(i)||a[i]==b[i])continue;
    if(stepsFor(i)>0){++held;continue;}           // switches stay at A (§14 item 3)
    s[i]=a[i]+(b[i]-a[i])*t;}
  return s;
}
} // namespace keyframe

inline KeyframeResult bakeKeyframes(const State&a,const State&b,const Document&users,const KeyframeOptions&o,const ResynthControl&control={}){
  using namespace resynth;
  const int F=std::clamp(o.frames,2,analyze::MaxFrames),M=o.length,H=M/2-1;
  if(F<5)throw std::runtime_error("A to B needs at least 5 frames");
  std::vector<std::vector<Complex>>spectra(static_cast<size_t>(F));KeyframeResult r;
  if(o.method==MorphMethod::Wave){
    auto A=keyframe::peakCycle(a,users,o,control),B=keyframe::peakCycle(b,users,o,control);
    rotate(B,M,H,alignment(B,A,M,H));
    for(int f=0;f<F;++f)spectra[size_t(f)]=morphSpectrum(A,B,double(f)/(F-1));
    r.summary="Waveform morph from A to B at their amp-envelope peaks";
  }else{
    int held=0;
    for(int f=0;f<F;++f){check(control,float(f)/float(F));auto s=keyframe::interpolate(a,b,double(f)/(F-1),held);
      spectra[size_t(f)]=keyframe::peakCycle(s,users,o,control);if(f)rotate(spectra[size_t(f)],M,H,alignment(spectra[size_t(f)],spectra[size_t(f-1)],M,H));}
    r.held=held;r.summary="Parameter morph from A to B, one render per frame";
    if(held)r.summary+="; "+std::to_string(held)+(held==1?" switch differs and stays at A":" switches differ and stay at A");
  }
  std::vector<float>out;out.reserve(size_t(F)*size_t(M));float peak=0;
  for(auto&X:spectra){X[size_t(M/2)]=0;X[0]=X[0].real();for(int k=1;k<M/2;++k)X[size_t(M-k)]=std::conj(X[size_t(k)]);convert::fft(X,true);
    for(int i=0;i<M;++i){float v=float(X[size_t(i)].real());out.push_back(v);peak=std::max(peak,std::abs(v));}}
  if(!(peak>0))throw std::runtime_error("Keyframes are silent");
  if(peak>1){r.gain=1/peak;r.peakFitted=true;for(auto&v:out)v*=r.gain;}
  r.samples=std::move(out);r.length=M;r.frames=F;r.resampled=true;
  r.details=std::to_string(F)+" frames x "+std::to_string(M)+" samples; "+r.summary;
  if(F<9)r.details+="; fewer than 9 frames per segment can sound stepped";
  return r;
}
}} // namespace xs::table
