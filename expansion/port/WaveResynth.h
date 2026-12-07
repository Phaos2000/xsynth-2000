// GPL-2.0-or-later. Recorded audio -> wavetable (design §3.4, §12.2, phase 2).
// Pitch tracking (YIN with continuity and octave checks, refined at the full
// rate on a short window), cycle extraction along the integrated pitch phase
// (windowed-sinc warp, then a harmonic projection, so there is no seam step),
// optional averaging of neighbouring cycles, phase alignment by sub-sample
// cross-correlation over all harmonics, level modes and a plain-text report.
// Pure and deterministic; call only off the UI and audio threads.
#pragma once
#include "WaveConvert.h"
#include "WaveAdaptive.h"
#include <atomic>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>
namespace xs { namespace table {

enum class PitchMode {Follow, Lock};
enum class PhaseMode {Align, Coherent, Off};
enum class LevelMode {Source, Flatten};

struct ResynthOptions {
  int frames=64;                 // 1..256, spread evenly over the region
  int length=2048;               // output cycle length (power of two, 16..4096)
  PitchMode pitch=PitchMode::Follow;
  double lockHz=0;               // Lock: 0 = median of the voiced track
  PhaseMode phase=PhaseMode::Align;
  int average=1;                 // neighbouring cycles averaged per frame, 1..8
  LevelMode level=LevelMode::Source;
  bool removeDC=false;
  double regionStart=-1,regionEnd=-1; // seconds; negative = the voiced part
  double floorHz=27,ceilingHz=2000;
  double octave=1;               // 0.5 / 2: the ÷2 and ×2 buttons
  bool adaptive=false;           // ADAPTIVE FRAMES: analyze 256 even frames, keep at most `frames` of them
  double toleranceDb=-40;        // adaptive: worst rebuilt frame error vs. mean power
};

struct PitchTrack {
  double hopSeconds=0;
  std::vector<double>times,hz;   // hop centres (s) and f0 (Hz, filled through gaps)
  std::vector<float>clarity;     // 1 - CMNDF at the chosen lag (1 = perfectly periodic)
  std::vector<uint8_t>voiced;
};

struct Resynthesized : Converted {
  PitchTrack track;
  double medianHz=0,startHz=0,endHz=0,spreadCents=0;
  std::string note;              // e.g. "A2 - 110.3 HZ - STABLE"
  std::vector<int>interpolated;  // frames that had no clear pitch
  double regionStart=0,regionEnd=0,cycles=0;
};

struct ResynthControl {
  const std::atomic<bool>*cancel=nullptr;
  std::atomic<float>*progress=nullptr; // 0..1
};

namespace resynth {
using convert::Complex;using convert::Tau;
constexpr double Pi=Tau/2;
constexpr double Threshold=.15,VoicedClarity=.7;

inline void checkCancel(const ResynthControl&c){
  if(c.cancel&&c.cancel->load(std::memory_order_relaxed))throw std::runtime_error("Cancelled");
}
inline void check(const ResynthControl&c,float at){
  checkCancel(c);
  if(c.progress)c.progress->store(at,std::memory_order_relaxed);
}
inline size_t nextPow2(size_t n){size_t m=1;while(m<n)m<<=1;return m;}

// Anti-aliased decimation for analysis only (Blackman-windowed sinc).
inline std::vector<float> decimate(const std::vector<float>&x,int D,const ResynthControl&control={}){
  checkCancel(control);
  if(D<=1)return x;
  const int half=16*D;std::vector<double>h(static_cast<size_t>(2*half+1));double fc=.45/D,sum=0;
  for(int i=-half;i<=half;++i){double s=i==0?2*fc:std::sin(Tau*fc*i)/(Pi*i);double w=.42+.5*std::cos(Pi*i/half)+.08*std::cos(2*Pi*i/half);h[size_t(i+half)]=s*w;sum+=h[size_t(i+half)];}
  for(auto&v:h)v/=sum;
  std::vector<float>y(x.size()/size_t(D));
  for(size_t k=0;k<y.size();++k){if((k&4095)==0)checkCancel(control);ptrdiff_t c=ptrdiff_t(k*size_t(D));double acc=0;
    ptrdiff_t lo=std::max<ptrdiff_t>(-half,-c),hi=std::min<ptrdiff_t>(half,ptrdiff_t(x.size())-1-c);
    for(ptrdiff_t i=lo;i<=hi;++i)acc+=h[size_t(i+half)]*x[size_t(c+i)];y[k]=float(acc);}
  return y;
}

// Squared difference over a window centred at c (full rate), for one lag.
inline double difference(const std::vector<float>&x,double c,int W,int lag){
  ptrdiff_t start=ptrdiff_t(std::llround(c-0.5*(W+lag)));
  if(start<0)start=0;if(size_t(start+W+lag)>x.size())start=ptrdiff_t(x.size())-W-lag;
  if(start<0)return 1e300;
  double d=0;for(int j=0;j<W;++j){double e=double(x[size_t(start+j)])-x[size_t(start+j+lag)];d+=e*e;}return d;
}
// Minimum of the difference function between lo and hi (integer lags),
// refined by a parabola. Returns the fractional lag, or 0 if out of range.
inline double refineLag(const std::vector<float>&x,double c,int W,int lo,int hi){
  lo=std::max(lo,2);if(hi<lo)return 0;
  std::vector<double>d(static_cast<size_t>(hi-lo+3));for(int t=lo-1;t<=hi+1;++t)d[size_t(t-lo+1)]=difference(x,c,W,t);
  int best=lo;for(int t=lo;t<=hi;++t)if(d[size_t(t-lo+1)]<d[size_t(best-lo+1)])best=t;
  double a=d[size_t(best-lo)],b=d[size_t(best-lo+1)],e=d[size_t(best-lo+2)],den=a-2*b+e;
  double off=den>0?.5*(a-e)/den:0;off=std::clamp(off,-.5,.5);return best+off;
}

struct Coarse {double lag=0;float clarity=0;};

// YIN (CMNDF) on the analysis-rate signal; one hop per call.
struct Yin {
  int W=0,minLag=0,maxLag=0;size_t N=0;
  std::vector<Complex>A,B;std::vector<double>cm;
  Yin(int w,int lo,int hi):W(w),minLag(lo),maxLag(hi),N(nextPow2(size_t(2*w+hi+1))),A(N),B(N),cm(size_t(hi+2)){}
  Coarse run(const std::vector<float>&y,size_t start){
    std::fill(A.begin(),A.end(),Complex());std::fill(B.begin(),B.end(),Complex());
    double Ea=0;for(int j=0;j<W;++j){A[size_t(j)]=y[start+size_t(j)];Ea+=double(y[start+size_t(j)])*y[start+size_t(j)];}
    for(int j=0;j<W+maxLag+1;++j)B[size_t(j)]=y[start+size_t(j)];
    convert::fft(A,false);convert::fft(B,false);for(size_t i=0;i<N;++i)A[i]=std::conj(A[i])*B[i];convert::fft(A,true);
    // E_b(t) = sum_{j<W} y[start+j+t]^2 by a running sum.
    double Eb=0;for(int j=0;j<W;++j)Eb+=double(y[start+size_t(j)])*y[start+size_t(j)];
    double running=0;cm[0]=1;
    for(int t=1;t<=maxLag+1;++t){
      double in=y[start+size_t(W+t-1)],out=y[start+size_t(t-1)];Eb+=in*in-out*out;
      double d=std::max(0.,Ea+Eb-2*A[size_t(t)].real());running+=d;cm[size_t(t)]=running>0?d*t/running:1;}
    // First dip under the threshold, walked down to its local minimum;
    // otherwise the global minimum.
    int pick=-1;
    for(int t=minLag;t<=maxLag;++t)if(cm[size_t(t)]<Threshold){while(t+1<=maxLag&&cm[size_t(t+1)]<cm[size_t(t)])++t;pick=t;break;}
    if(pick<0){pick=minLag;for(int t=minLag;t<=maxLag;++t)if(cm[size_t(t)]<cm[size_t(pick)])pick=t;}
    // Half-frequency check: a much deeper dip at twice the lag wins.
    if(cm[size_t(pick)]>.1&&2*pick<=maxLag){int t2=2*pick;int b=t2;for(int t=std::max(minLag,t2-2);t<=std::min(maxLag,t2+2);++t)if(cm[size_t(t)]<cm[size_t(b)])b=t;if(cm[size_t(b)]<.3*cm[size_t(pick)])pick=b;}
    double a=cm[size_t(pick-1)],b=cm[size_t(pick)],e=cm[size_t(pick+1)],den=a-2*b+e;double off=den>0?std::clamp(.5*(a-e)/den,-.5,.5):0;
    return {pick+off,float(std::clamp(1-b,0.,1.))};
  }
};

inline double centsBetween(double a,double b){return 1200*std::log2(b/a);}
inline double median(std::vector<double>v){if(v.empty())return 0;size_t m=v.size()/2;std::nth_element(v.begin(),v.begin()+ptrdiff_t(m),v.end());return v[m];}
inline double percentile(std::vector<double>v,double p){if(v.empty())return 0;std::sort(v.begin(),v.end());size_t i=size_t(std::clamp(p,0.,1.)*double(v.size()-1)+.5);return v[i];}

inline std::string noteName(double hz){
  static const char*names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
  int n=int(std::lround(69+12*std::log2(hz/440)));int octave=int(std::floor(n/12.))-1;
  return std::string(names[((n%12)+12)%12])+std::to_string(octave);
}

inline PitchTrack track(const std::vector<float>&x,double rate,const ResynthOptions&o,const ResynthControl&control){
  checkCancel(control);
  if(!(rate>0))throw std::runtime_error("Sample rate is missing");
  const int D=std::max(1,int(rate/22050));const double ar=rate/D;
  const double floorHz=std::clamp(o.floorHz,20.,1000.),ceilingHz=std::clamp(o.ceilingHz,floorHz*2,ar/4);
  const int maxLag=int(std::ceil(ar/floorHz))+2,minLag=std::max(2,int(ar/ceilingHz)),W=maxLag;
  auto y=decimate(x,D,control);
  if(y.size()<size_t(W+maxLag+2))throw std::runtime_error("Recording is too short for pitch detection (needs at least "+std::to_string(int(std::ceil(2*(W+maxLag+2)*D*1000/rate)))+" ms)");
  const int hop=std::max(32,int(std::lround(ar*.005)));  // ~5 ms
  PitchTrack t;t.hopSeconds=hop/ar;
  // Level gate: voiced hops must be within 50 dB of the loudest hop.
  Yin yin(W,minLag,maxLag);
  size_t hops=(y.size()-size_t(W+maxLag+2))/size_t(hop)+1;
  std::vector<double>energy(hops);double loudest=0;
  for(size_t h=0;h<hops;++h){if((h&63)==0)checkCancel(control);double e=0;size_t s=h*size_t(hop);for(int j=0;j<W;++j)e+=double(y[s+size_t(j)])*y[s+size_t(j)];energy[h]=e/W;loudest=std::max(loudest,energy[h]);}
  std::vector<Coarse>coarse(hops);
  for(size_t h=0;h<hops;++h){if((h&7)==0)checkCancel(control);if((h&63)==0)check(control,.4f*float(h)/float(hops));coarse[h]=yin.run(y,h*size_t(hop));}
  t.times.resize(hops);t.hz.assign(hops,0);t.clarity.resize(hops);t.voiced.assign(hops,0);
  for(size_t h=0;h<hops;++h){
    t.times[h]=(double(h*size_t(hop))+.5*(W+coarse[h].lag))/ar;t.clarity[h]=coarse[h].clarity;
    t.voiced[h]=coarse[h].clarity>=VoicedClarity&&energy[h]>loudest*1e-5&&energy[h]>1e-10;
    if(t.voiced[h])t.hz[h]=ar/coarse[h].lag;}
  // Octave errors: snap a voiced hop to its neighbourhood when it sits an
  // octave away and the other lag is nearly as periodic.
  {std::vector<double>logs;std::vector<double>snapped=t.hz;
    for(size_t h=0;h<hops;++h){if(!t.voiced[h])continue;logs.clear();
      for(size_t k=h>=20?h-20:0;k<std::min(hops,h+21);++k)if(t.voiced[k]&&k!=h)logs.push_back(std::log2(t.hz[k]));
      if(logs.size()<6)continue;double m=std::exp2(median(logs));double c=centsBetween(m,t.hz[h]);
      if(std::abs(std::abs(c)-1200)<150)snapped[h]=t.hz[h]*(c>0?.5:2);}
    t.hz=snapped;}
  check(control,.45f);
  bool any=false;for(auto v:t.voiced)any=any||v;
  if(!any)throw std::runtime_error("No clear pitch found: the recording may be unpitched (noise, drums) or too quiet");
  // Full-rate refinement on a short window (two periods) so vibrato and
  // glides are followed closely; the octave buttons scale the result.
  for(size_t h=0;h<hops;++h){if((h&7)==0)checkCancel(control);if(!t.voiced[h])continue;if((h&255)==0)check(control,.45f+.15f*float(h)/float(hops));
    double lag=rate/t.hz[h];int Wr=std::max(64,int(2*lag));double c=t.times[h]*rate;
    double fine=refineLag(x,c,Wr,int(lag)-D-1,int(lag)+D+2);if(fine>0&&std::abs(fine-lag)<D+2)t.hz[h]=rate/fine;}
  for(auto&v:t.hz)v*=o.octave;
  // Fill unvoiced hops (log-linear between voiced neighbours, held at the ends).
  std::vector<size_t>idx;for(size_t h=0;h<hops;++h)if(t.voiced[h])idx.push_back(h);
  for(size_t h=0;h<idx.front();++h)t.hz[h]=t.hz[idx.front()];
  for(size_t h=idx.back()+1;h<hops;++h)t.hz[h]=t.hz[idx.back()];
  for(size_t i=0;i+1<idx.size();++i){size_t a=idx[i],b=idx[i+1];for(size_t h=a+1;h<b;++h){double u=double(h-a)/double(b-a);t.hz[h]=std::exp2((1-u)*std::log2(t.hz[a])+u*std::log2(t.hz[b]));}}
  return t;
}

// Lock: one frequency, fine-tuned within ±30 cents per hop.
inline void lockTrack(PitchTrack&t,const std::vector<float>&x,double rate,double lockHz,const ResynthControl&control={}){
  for(size_t h=0;h<t.hz.size();++h){if((h&7)==0)checkCancel(control);
    double lag=rate/lockHz;int lo=int(std::floor(lag*std::exp2(-30/1200.))),hi=int(std::ceil(lag*std::exp2(30/1200.)));
    double fine=t.voiced[h]?refineLag(x,t.times[h]*rate,std::max(64,int(2*lag)),lo,hi):0;
    t.hz[h]=fine>0?rate/fine:lockHz;}
}

inline double hzAt(const PitchTrack&t,double seconds){
  if(seconds<=t.times.front())return t.hz.front();if(seconds>=t.times.back())return t.hz.back();
  size_t i=size_t(std::upper_bound(t.times.begin(),t.times.end(),seconds)-t.times.begin());
  double u=(seconds-t.times[i-1])/(t.times[i]-t.times[i-1]);return std::exp2((1-u)*std::log2(t.hz[i-1])+u*std::log2(t.hz[i]));
}

// Integrated phase (cycles) on a coarse grid of Step samples; linear between.
struct Phase {
  static constexpr int Step=16;
  std::vector<double>grid;double rate=0;size_t samples=0;
  Phase(const PitchTrack&t,double r,size_t n):rate(r),samples(n){
    grid.resize(n/Step+2);grid[0]=0;
    for(size_t g=1;g<grid.size();++g){double mid=(double(g)-.5)*Step/rate;grid[g]=grid[g-1]+hzAt(t,mid)*Step/rate;}
  }
  double at(double n)const{double g=n/Step;size_t i=size_t(std::clamp(g,0.,double(grid.size()-2)));double u=g-double(i);return grid[i]+(grid[i+1]-grid[i])*u;}
  double sampleOf(double phase)const{ // inverse; phase within range
    size_t i=size_t(std::upper_bound(grid.begin(),grid.end(),phase)-grid.begin());i=std::clamp<size_t>(i,1,grid.size()-1);
    double a=grid[i-1],b=grid[i];return (double(i-1)+(b>a?(phase-a)/(b-a):0))*Step;}
  double end()const{return at(double(samples-1));}
};

// Band-limited interpolation: 128-tap Kaiser-windowed sinc (beta 10), tabled.
// Flat to about 0.45 of the sample rate, so high harmonics keep their level.
struct Interpolator {
  static constexpr int Half=64,Phases=512;
  std::vector<float>table;
  static double bessel0(double x){double s=1,t=1;for(int k=1;k<40;++k){t*=(x/(2*k))*(x/(2*k));s+=t;}return s;}
  Interpolator():table(static_cast<size_t>((Phases+1)*2*Half)){
    const double beta=10,norm=bessel0(beta);
    for(int p=0;p<=Phases;++p){double frac=double(p)/Phases;
      for(int k=0;k<2*Half;++k){double t=double(k-Half+1)-frac;double s=std::abs(t)<1e-12?1:std::sin(Pi*t)/(Pi*t);
        double u=t/Half;double w=std::abs(u)>=1?0:bessel0(beta*std::sqrt(1-u*u))/norm;
        table[size_t(p*2*Half+k)]=float(s*w);}}
  }
  double operator()(const std::vector<float>&x,double n)const{
    double base=std::floor(n);double frac=n-base;double fp=frac*Phases;int p=int(fp);double u=fp-p;
    const float*a=&table[size_t(p*2*Half)];const float*b=&table[size_t(std::min(p+1,Phases)*2*Half)];
    ptrdiff_t first=ptrdiff_t(base)-Half+1;double acc=0;
    for(int k=0;k<2*Half;++k){ptrdiff_t j=first+k;if(j<0||size_t(j)>=x.size())continue;acc+=x[size_t(j)]*((1-u)*a[k]+u*b[k]);}
    return acc;
  }
};

// Waveform morph between two aligned spectra (design §14 item 2): power-domain
// magnitude and shortest-path phase per harmonic.
inline std::vector<Complex> morphSpectrum(const std::vector<Complex>&a,const std::vector<Complex>&b,double t){
  std::vector<Complex>out(a.size());
  for(size_t k=0;k<a.size();++k){double ma=std::abs(a[k]),mb=std::abs(b[k]);double m=std::sqrt((1-t)*ma*ma+t*mb*mb);
    double pa=ma>0?std::arg(a[k]):(mb>0?std::arg(b[k]):0),pb=mb>0?std::arg(b[k]):pa;double d=std::remainder(pb-pa,Tau);
    out[k]=std::polar(m,pa+t*d);}
  return out;
}
// Rotation (in samples of an M-point cycle) that best aligns X to P over all
// harmonics: integer search by inverse FFT, then Newton refinement.
inline double alignment(const std::vector<Complex>&X,const std::vector<Complex>&P,int M,int H){
  std::vector<Complex>z(static_cast<size_t>(M));for(int k=1;k<=H;++k){z[size_t(k)]=X[size_t(k)]*std::conj(P[size_t(k)]);z[size_t(M-k)]=std::conj(z[size_t(k)]);}
  // c[n] = sum_k z_k e^{+i 2 pi k n / M}: inverse FFT without the 1/M scale.
  auto c=z;convert::fft(c,true);int best=0;for(int n=1;n<M;++n)if(c[size_t(n)].real()>c[size_t(best)].real())best=n;
  double d=best>M/2?best-M:best;const double w=Tau/M;
  for(int it=0;it<6;++it){double g1=0,g2=0;
    for(int k=1;k<=H;++k){Complex e=z[size_t(k)]*std::polar(1.,w*k*d);g1+=-w*k*e.imag();g2+=-w*w*k*k*e.real();}
    if(!(g2<0))break;double step=-g1/g2;step=std::clamp(step,-.5,.5);d+=step;if(std::abs(step)<1e-9)break;}
  return d;
}
inline void rotate(std::vector<Complex>&X,int M,int H,double d){for(int k=1;k<=H;++k){X[size_t(k)]*=std::polar(1.,Tau*k*d/M);X[size_t(M-k)]=std::conj(X[size_t(k)]);}}

} // namespace resynth

// Recording -> wavetable. Throws std::runtime_error with a user-facing reason.
inline Resynthesized resynthesize(const std::vector<float>&x,double rate,const ResynthOptions&o,const ResynthControl&control={}){
  resynth::checkCancel(control);
  if(o.adaptive){ResynthOptions dense=o;dense.adaptive=false;dense.frames=analyze::MaxFrames;auto r=resynthesize(x,rate,dense,control);
    resynth::checkCancel(control);auto keep=adaptFrames(r,o.frames,o.toleranceDb);resynth::checkCancel(control);std::vector<int>still;
    for(int f:r.interpolated){auto i=std::find(keep.begin(),keep.end(),f);if(i!=keep.end())still.push_back(int(i-keep.begin()));}r.interpolated=std::move(still);return r;}
  using namespace resynth;
  if(!convert::powerOfTwo(o.length)||o.length<analyze::MinLength||o.length>analyze::MaxLength)throw std::runtime_error("Cycle length must be a power of two, 16-4096");
  const int F=std::clamp(o.frames,1,analyze::MaxFrames),K=std::clamp(o.average,1,8),M=o.length;
  Resynthesized r;r.track=track(x,rate,o,control);PitchTrack&t=r.track;
  // Report values from the voiced hops (before Lock replaces the track).
  {std::vector<double>v;for(size_t h=0;h<t.hz.size();++h)if(t.voiced[h])v.push_back(t.hz[h]);
    r.medianHz=median(v);std::vector<double>cents;for(double f:v)cents.push_back(centsBetween(r.medianHz,f));
    r.spreadCents=percentile(cents,.95)-percentile(cents,.05);
    size_t n=std::max<size_t>(1,v.size()/10);r.startHz=median(std::vector<double>(v.begin(),v.begin()+ptrdiff_t(n)));r.endHz=median(std::vector<double>(v.end()-ptrdiff_t(n),v.end()));}
  if(o.pitch==PitchMode::Lock)lockTrack(t,x,rate,o.lockHz>0?o.lockHz:r.medianHz,control);
  // Region: the voiced part unless given.
  size_t firstV=0,lastV=t.voiced.size()-1;while(!t.voiced[firstV])++firstV;while(!t.voiced[lastV])--lastV;
  double duration=double(x.size())/rate;
  r.regionStart=o.regionStart>=0?std::min(o.regionStart,duration):std::max(0.,t.times[firstV]-.5/t.hz[firstV]);
  r.regionEnd=o.regionEnd>=0?std::min(o.regionEnd,duration):std::min(duration,t.times[lastV]+.5/t.hz[lastV]);
  if(!(r.regionEnd>r.regionStart))throw std::runtime_error("Region is empty");
  Phase phase(t,rate,x.size());
  // Cycles must be whole and inside the file, with room for the sinc kernel.
  const double margin=Interpolator::Half+2;
  double p0=phase.at(std::max(r.regionStart*rate,margin)),p1=phase.at(std::min(r.regionEnd*rate,double(x.size())-1-margin));
  r.cycles=p1-p0;
  if(r.cycles<K+1)throw std::runtime_error("Region holds "+std::to_string(int(r.cycles))+" cycles; need at least "+std::to_string(K+1));
  check(control,.6f);
  Interpolator interp;
  // Harmonic limit per frame: what both the output and the source can hold.
  std::vector<std::vector<Complex>>spectra(static_cast<size_t>(F));std::vector<int>limits(static_cast<size_t>(F));std::vector<uint8_t>good(static_cast<size_t>(F),1);
  for(int f=0;f<F;++f){check(control,.6f+.3f*float(f)/float(F));
    double centre=F==1?.5*(p0+p1):p0+.5*K+(p1-p0-K)*double(f)/double(F-1);
    double start=centre-.5*K;if(o.phase!=PhaseMode::Off)start=std::clamp(std::round(start),std::ceil(p0),std::floor(p1-K));
    double seconds=phase.sampleOf(start+.5*K)/rate;double hz=hzAt(t,seconds);
    double period=rate/hz;int Mw=M;while(Mw<period&&Mw<(1<<16))Mw<<=1;
    int H=std::min(M/2-1,int(std::floor(.49*rate/hz)));H=std::max(H,1);limits[size_t(f)]=H;
    // Warp K+1 neighbouring cycles; the shift between consecutive cycles is the
    // remaining period error, so the local time scale is corrected (twice)
    // before the K output cycles are averaged.
    double first=start;if(start+K+1>phase.at(double(x.size())-1-margin))first=start-1;
    const double pivot=phase.sampleOf(start+.5*K);double stretch=1;
    std::vector<std::vector<Complex>>cycles(static_cast<size_t>(K+1),std::vector<Complex>(static_cast<size_t>(Mw)));
    auto warp=[&]{for(int c=0;c<=K;++c){checkCancel(control);auto&cy=cycles[size_t(c)];
        for(int i=0;i<Mw;++i){double n=pivot+stretch*(phase.sampleOf(first+c+double(i)/Mw)-pivot);cy[size_t(i)]=interp(x,n);}
        convert::fft(cy,false);}};
    for(int pass=0;pass<3;++pass){warp();if(pass==2)break;
      double d=0;for(int c=0;c<K;++c)d+=alignment(cycles[size_t(c+1)],cycles[size_t(c)],Mw,std::min(H,Mw/2-1));d/=K;
      if(!(std::abs(d)<.05*Mw))break;stretch*=1+d/Mw;if(std::abs(d)<1e-6)break;}
    std::vector<Complex>acc(static_cast<size_t>(Mw));const int offset=first<start?1:0;
    for(int c=0;c<K;++c)for(int i=0;i<Mw;++i)acc[size_t(i)]+=cycles[size_t(c+offset)][size_t(i)]/double(K);
    std::vector<Complex>X(static_cast<size_t>(M));double scale=double(M)/double(Mw);
    X[0]=o.removeDC?Complex():acc[0]*scale;for(int k=1;k<=H;++k){X[size_t(k)]=acc[size_t(k)]*scale;X[size_t(M-k)]=std::conj(X[size_t(k)]);}
    spectra[size_t(f)]=std::move(X);
    // Voicing of the frame: share of voiced hops inside its cycles.
    double a=phase.sampleOf(start)/rate,b=phase.sampleOf(start+K)/rate;size_t in=0,on=0;
    for(size_t h=0;h<t.times.size();++h)if(t.times[h]>=a-t.hopSeconds&&t.times[h]<=b+t.hopSeconds){++in;on+=t.voiced[h];}
    good[size_t(f)]=in==0||2*on>=in;
  }
  // Phase alignment over the good frames, then fill the others by the
  // waveform morph between their aligned neighbours.
  int previous=-1;
  for(int f=0;f<F;++f){if(!good[size_t(f)])continue;auto&X=spectra[size_t(f)];int H=limits[size_t(f)];
    if(o.phase==PhaseMode::Align){
      if(previous<0){double d=(-Pi/2-std::arg(X[1]))*M/Tau;if(std::abs(X[1])>0)rotate(X,M,H,d);}
      else rotate(X,M,H,alignment(X,spectra[size_t(previous)],M,std::min(H,limits[size_t(previous)])));}
    previous=f;}
  if(previous<0)throw std::runtime_error("No frame in the region has a clear pitch");
  for(int f=0;f<F;++f){if(good[size_t(f)])continue;r.interpolated.push_back(f);
    int a=f,b=f;while(a>=0&&!good[size_t(a)])--a;while(b<F&&!good[size_t(b)])++b;
    if(a<0)spectra[size_t(f)]=spectra[size_t(b)];else if(b>=F)spectra[size_t(f)]=spectra[size_t(a)];
    else spectra[size_t(f)]=morphSpectrum(spectra[size_t(a)],spectra[size_t(b)],double(f-a)/double(b-a));}
  // Back to samples.
  std::vector<std::vector<float>>frames(static_cast<size_t>(F));
  for(int f=0;f<F;++f){auto X=spectra[size_t(f)];X[size_t(M/2)]=0;for(int k=1;k<M/2;++k)X[size_t(M-k)]=std::conj(X[size_t(k)]);X[0]=X[0].real();
    convert::fft(X,true);auto&out=frames[size_t(f)];out.resize(size_t(M));for(int i=0;i<M;++i)out[size_t(i)]=float(X[size_t(i)].real());}
  // Level.
  float peak=0;std::vector<float>peaks(static_cast<size_t>(F));for(int f=0;f<F;++f){for(float v:frames[size_t(f)])peaks[size_t(f)]=std::max(peaks[size_t(f)],std::abs(v));peak=std::max(peak,peaks[size_t(f)]);}
  if(!(peak>0))throw std::runtime_error("Extracted cycles are silent");
  if(o.level==LevelMode::Flatten)for(int f=0;f<F;++f)if(peaks[size_t(f)]>0){float g=peak/peaks[size_t(f)];for(auto&v:frames[size_t(f)])v*=g;}
  if(peak>1){r.gain=1/peak;r.peakFitted=true;for(auto&fr:frames)for(auto&v:fr)v*=r.gain;}
  r.length=M;r.frames=F;r.resampled=true;r.samples.reserve(size_t(M)*size_t(F));for(auto&fr:frames)r.samples.insert(r.samples.end(),fr.begin(),fr.end());
  // Report.
  char text[160];
  std::string shape;
  double glide=centsBetween(r.startHz,r.endHz);
  if(o.pitch==PitchMode::Lock){std::snprintf(text,sizeof text,"LOCKED %.1f HZ",o.lockHz>0?o.lockHz:r.medianHz);shape=text;}
  else if(std::abs(glide)>100&&std::abs(glide)>.6*r.spreadCents){std::snprintf(text,sizeof text,"GLIDES %.1f -> %.1f HZ",r.startHz,r.endHz);shape=text;}
  else if(r.spreadCents<25)shape="STABLE";
  else{std::snprintf(text,sizeof text,"VARIES +/-%d CENTS",int(std::lround(r.spreadCents/2)));shape=text;}
  std::snprintf(text,sizeof text,"%s - %.1f HZ - ",noteName(r.medianHz).c_str(),r.medianHz);r.note=std::string(text)+shape;
  r.details=std::to_string(F)+(F==1?" frame":" frames")+" x "+std::to_string(M)+" samples from "+std::to_string(int(r.cycles))+" cycles";
  if(K>1)r.details+="; "+std::to_string(K)+" cycles averaged per frame";
  if(!r.interpolated.empty()){std::snprintf(text,sizeof text,"; %d frame%s had no clear pitch and %s interpolated from neighbours",int(r.interpolated.size()),r.interpolated.size()==1?"":"s",r.interpolated.size()==1?"was":"were");r.details+=text;}
  if(r.peakFitted){double db=-20*std::log10(double(r.gain));if(db<.05)std::snprintf(text,sizeof text,"; level lowered slightly (under 0.1 dB) to avoid clipping");else std::snprintf(text,sizeof text,"; level lowered %.1f dB to avoid clipping",db);r.details+=text;}
  check(control,1.f);
  return r;
}
}} // namespace xs::table
