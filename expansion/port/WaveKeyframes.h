// GPL-2.0-or-later. A -> B keyframes for PATCH -> TABLE (design §13.1, §14
// items 1-4). WAVE: one cycle of each end at its amp-envelope peak, then the
// waveform morph between them (power-domain magnitude, shortest-path phase,
// after alignment). PARAM: each frame renders the patch with continuous
// parameters interpolated from A to B; switches and performance controls are
// held at A and reported. Off the UI and audio threads only.
#pragma once
#include "WaveBake.h"
#include <optional>
namespace xs { namespace table {

enum class MorphMethod {Wave,Param};
struct KeyframeOptions {
  int frames=64,length=2048,note=48;float velocity=.8f;double rate=48000;
  MorphMethod method=MorphMethod::Wave;CapturePoint capture=CapturePoint::Output;bool removeDC=true;
};
struct KeyframeResult : Converted {int held=0;std::string summary;};

namespace keyframe {
using convert::Complex;
// A panel key is captured before another preset can replace its USER slot.
// Only active USER references matter; hash immutable canonical audio and frame
// positions (names and source-rate labels don't change sound). No table ownership
// is retained by the key, and this check is off the audio thread.
struct UserReference {
  int slot=-1,root=0; // root=0 means explicitly empty selected USER slot
  std::array<uint8_t,32> hash{};
  bool operator==(const UserReference&o)const{return slot==o.slot&&root==o.root&&hash==o.hash;}
};
using UserReferenceCache=std::array<std::optional<UserReference>,UserSlots>;
inline const UserReference& userReference(const Document&users,int slot,UserReferenceCache&cache){
  auto&value=cache[size_t(slot)];
  if(!value){
    UserReference r;r.slot=slot;
    if(auto t=users.slots[size_t(slot)]){const auto&w=t->playback;r.root=w.rootBin;
      r.hash=documentState::tableHash(w.length,w.frames,w.pcm,w.positions);}
    value=r;
  }
  return *value;
}
struct CapturedPanel {State state{};std::array<UserReference,2> user{};};
inline CapturedPanel capturePanel(const State&state,const Document&users){
  CapturedPanel p;p.state=state;UserReferenceCache cache;
  for(int o=0;o<2;++o)if(discrete(oscParam(o,0),state[oscParam(o,0)])==2){
    int slot=discrete(oscParam(o,2),state[oscParam(o,2)]);p.user[o]=userReference(users,slot,cache);}
  return p;
}
inline bool matchesPanelUsers(const CapturedPanel&p,const Document&users,UserReferenceCache&cache){
  for(const auto&r:p.user)if(r.slot>=0&&!(r==userReference(users,r.slot,cache)))return false;
  return true;
}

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
// Per-parameter domains (§14 item 3): blend each control where equal steps sound equal.
// Cutoffs move in octaves, resonance in log(1/damping), pulse width in log of the
// narrow side; pitch-modulation depths and VCO2 tune without sync stay at A.
inline constexpr double MaxResonance=.98;
enum class Domain{Linear,Octaves,Damping,Width,Hold};
inline Domain domainFor(int id,const State&a){
  if(id==5||id==13||id==19)return Domain::Hold;               // pitch depths: LFO, EG1, EG2
  if(id==2&&a[27]<.5)return Domain::Hold;                     // VCO2 tune beats unless synced
  if(id==21||id==VcfBCutoff)return Domain::Octaves;
  if(id==22||id==VcfBResonance)return Domain::Damping;
  if(id==1||id==3)return Domain::Width;
  return Domain::Linear;
}
inline double damping(int id,double n){return id==22?2-1.995*n:std::max(1e-3,1.-n);}
inline double fromDamping(int id,double d){return std::clamp(id==22?(2-d)/1.995:1.-d,0.,1.);}
inline double blend(int id,double a,double b,double t,Domain d){
  switch(d){
  case Domain::Octaves:                                       // an end at 0 means OFF: stay linear
    if(a<=0||b<=0)break;
    return a*std::pow(b/a,t);
  case Domain::Damping:{a=std::min(a,MaxResonance);b=std::min(b,MaxResonance);   // §14.3: clamp at n <= 0.98
    double x=std::log(damping(id,a)),y=std::log(damping(id,b));return fromDamping(id,std::exp(x+(y-x)*t));}
  case Domain::Width:{double da=oscillator::pulseDuty(float(a)),db=oscillator::pulseDuty(float(b));
    if((da-.5)*(db-.5)<0)break;                               // crosses square: linear
    bool high=da>.5||db>.5;double na=std::min(da,1-da),nb=std::min(db,1-db),n=na*std::pow(nb/na,t),d2=high?1-n:n;
    double lo=oscillator::pulseDuty(0.f),hi=oscillator::pulseDuty(1.f);return std::clamp((d2-lo)/(hi-lo),0.,1.);}
  default:break;}
  return a+(b-a)*t;
}
// An OFF or neutral end takes the other end's mode and ramps its amount from the identity (§14.3):
// distortion OFF or drive 0, XMOD OFF or depth 0.
struct ModePair{int mode,amount;};
inline constexpr ModePair ModePairs[]={{DistMode,DistDrive},{XMode,XDepth}};
inline State interpolate(const State&a,const State&b,double t,int&held){
  State s=a;held=0;bool adopted[Count]{};
  for(auto p:ModePairs){bool offA=a[p.mode]==0||a[p.amount]==0,offB=b[p.mode]==0||b[p.amount]==0;
    if(offA==offB)continue;
    s[p.mode]=offA?b[p.mode]:a[p.mode];s[p.amount]=offA?b[p.amount]*t:a[p.amount]*(1-t);adopted[p.mode]=adopted[p.amount]=true;}
  for(int i=0;i<Count;++i){if(adopted[i]||bake::performance(i)||a[i]==b[i])continue;
    Domain d=stepsFor(i)>0?Domain::Hold:domainFor(i,a);
    if(d==Domain::Hold){++held;continue;}                     // switches and pitch depths stay at A
    s[i]=blend(i,a[i],b[i],t,d);}
  return s;
}
} // namespace keyframe

inline KeyframeResult bakeKeyframes(const State&a,const State&b,const Document&users,const KeyframeOptions&o,const ResynthControl&control={}){
  resynth::checkCancel(control);
  using namespace resynth;
  const int F=std::clamp(o.frames,2,analyze::MaxFrames),M=o.length,H=M/2-1;
  if(F<5)throw std::runtime_error("A to B needs at least 5 frames");
  std::vector<std::vector<Complex>>spectra(static_cast<size_t>(F));KeyframeResult r;
  if(o.method==MorphMethod::Wave){
    auto A=keyframe::peakCycle(a,users,o,control),B=keyframe::peakCycle(b,users,o,control);
    rotate(B,M,H,alignment(B,A,M,H));
    for(int f=0;f<F;++f){checkCancel(control);spectra[size_t(f)]=morphSpectrum(A,B,double(f)/(F-1));}
    r.summary="Waveform morph from A to B at their amp-envelope peaks";
  }else{
    int held=0;
    for(int f=0;f<F;++f){check(control,float(f)/float(F));auto s=keyframe::interpolate(a,b,double(f)/(F-1),held);
      spectra[size_t(f)]=keyframe::peakCycle(s,users,o,control);if(f)rotate(spectra[size_t(f)],M,H,alignment(spectra[size_t(f)],spectra[size_t(f-1)],M,H));}
    r.held=held;r.summary="Parameter morph from A to B, one render per frame";
    if(std::max({a[22],b[22],a[VcfBResonance],b[VcfBResonance]})>keyframe::MaxResonance)r.summary+="; resonance above 98% is limited to 98%";
    if(held)r.summary+="; "+std::to_string(held)+(held==1?" control differs and stays at A":" controls differ and stay at A");
  }
  std::vector<float>out;out.reserve(size_t(F)*size_t(M));float peak=0;
  for(auto&X:spectra){checkCancel(control);X[size_t(M/2)]=0;X[0]=X[0].real();for(int k=1;k<M/2;++k)X[size_t(M-k)]=std::conj(X[size_t(k)]);convert::fft(X,true);
    for(int i=0;i<M;++i){float v=float(X[size_t(i)].real());out.push_back(v);peak=std::max(peak,std::abs(v));}}
  if(!(peak>0))throw std::runtime_error("Keyframes are silent");
  if(peak>1){r.gain=1/peak;r.peakFitted=true;for(auto&v:out)v*=r.gain;}
  r.samples=std::move(out);r.length=M;r.frames=F;r.resampled=true;
  r.details=std::to_string(F)+" frames x "+std::to_string(M)+" samples; "+r.summary;
  if(F<9)r.details+="; fewer than 9 frames per segment can sound stepped";
  return r;
}

// Keyframe lists (design §13.4, §13.5, §14 items 1-2, 6, 8): one table that
// morphs through several sources. A source is a panel (one cycle at its
// amp-envelope peak) or a recording (resynthesized to one cycle, averaging 16
// cycles of its voiced part, harmonics only). Recordings are matched in level
// to the panels (or to each other). Each key is aligned to the previous one,
// keys sit at even frame positions, and the frames between neighbours are the
// waveform morph. Fewer than 5 frames per segment is refused, under 9 noted.
struct KeySource {bool panel=true;State state{};std::vector<float>mono;double rate=48000;};
inline KeyframeResult bakeKeySources(const std::vector<KeySource>&keys,const Document&users,const KeyframeOptions&o,const ResynthControl&control={}){
  resynth::checkCancel(control);
  using namespace resynth;
  const int K=int(keys.size()),F=std::clamp(o.frames,2,analyze::MaxFrames),M=o.length,H=M/2-1;
  if(K<2)throw std::runtime_error("Add at least two keyframes");
  std::vector<int>at(static_cast<size_t>(K));for(int i=0;i<K;++i)at[size_t(i)]=int(std::lround(double(i)*(F-1)/(K-1)));
  int shortest=F;for(int i=1;i<K;++i)shortest=std::min(shortest,at[size_t(i)]-at[size_t(i-1)]+1);
  if(shortest<5)throw std::runtime_error("Too few frames for this many keyframes: each segment needs at least 5");
  std::vector<std::vector<Complex>>cycles;cycles.reserve(size_t(K));
  auto power=[&](const std::vector<Complex>&X){double e=0;for(int k=1;k<=H;++k)e+=std::norm(X[size_t(k)]);return e;};
  double panelPower=0;int panels=0,sounds=0;
  for(int i=0;i<K;++i){check(control,float(i)/float(K));const auto&k=keys[size_t(i)];
    if(k.panel){cycles.push_back(keyframe::peakCycle(k.state,users,o,control));panelPower+=power(cycles.back());++panels;}
    else{ResynthOptions r;r.frames=1;r.length=M;r.average=8;r.removeDC=true;auto c=resynthesize(k.mono,k.rate,r,control);
      std::vector<Complex>X(c.samples.begin(),c.samples.end());convert::fft(X,false);cycles.push_back(std::move(X));++sounds;}}
  // Level: recordings take the panels' mean power, or the first recording's.
  double target=panels?panelPower/panels:0;
  for(int i=0;i<K;++i)if(!keys[size_t(i)].panel){double p=power(cycles[size_t(i)]);if(!(p>0))throw std::runtime_error("A recording has no tonal part");
    if(!(target>0))target=p;double g=std::sqrt(target/p);for(auto&z:cycles[size_t(i)])z*=g;}
  for(int i=1;i<K;++i)rotate(cycles[size_t(i)],M,H,alignment(cycles[size_t(i)],cycles[size_t(i-1)],M,H));
  std::vector<float>out(size_t(F)*size_t(M));float peak=0;
  for(int f=0;f<F;++f){checkCancel(control);int seg=0;while(seg<K-2&&f>at[size_t(seg+1)])++seg;
    double t=double(f-at[size_t(seg)])/std::max(1,at[size_t(seg+1)]-at[size_t(seg)]);auto X=morphSpectrum(cycles[size_t(seg)],cycles[size_t(seg+1)],t);
    X[size_t(M/2)]=0;X[0]=0;for(int k=1;k<M/2;++k)X[size_t(M-k)]=std::conj(X[size_t(k)]);convert::fft(X,true);
    for(int i=0;i<M;++i){float v=float(X[size_t(i)].real());out[size_t(f)*M+size_t(i)]=v;peak=std::max(peak,std::abs(v));}}
  if(!(peak>0))throw std::runtime_error("Keyframes are silent");
  KeyframeResult r;if(peak>1){r.gain=1/peak;r.peakFitted=true;for(auto&v:out)v*=r.gain;}
  r.samples=std::move(out);r.length=M;r.frames=F;r.resampled=true;
  auto count=[](int n,const char*one,const char*many){return std::to_string(n)+" "+(n==1?one:many);};
  r.summary=std::to_string(K)+" keyframes ("+count(panels,"panel","panels")+", "+count(sounds,"recording","recordings")+"), waveform morph between neighbours";
  if(sounds)r.summary+="; recordings level-matched";
  r.details=std::to_string(F)+" frames x "+std::to_string(M)+" samples; "+r.summary;
  if(shortest<9)r.details+="; fewer than 9 frames per segment can sound stepped";
  return r;
}
inline KeyframeResult bakeKeyframeList(const std::vector<State>&keys,const Document&users,const KeyframeOptions&o,const ResynthControl&control={}){
  resynth::checkCancel(control);
  std::vector<KeySource>k;for(const auto&s:keys){KeySource x;x.state=s;k.push_back(std::move(x));}return bakeKeySources(k,users,o,control);
}
}} // namespace xs::table
