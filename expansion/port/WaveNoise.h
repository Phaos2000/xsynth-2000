// GPL-2.0-or-later. Noise residue of a recording as its own table (design
// §11.6, §12.2 "the residue can become a noise table"). The tonal table keeps
// only harmonics; this keeps what lies between them. Per frame time: a Hann
// STFT of the source, a low-percentile floor across two harmonic spacings
// (so harmonic peaks drop out), then one cycle whose partial k has the floor's
// power in the band around k x f0. Phases are random with a fixed seed shared
// by all frames, so the table morphs smoothly. Off the UI and audio threads.
#pragma once
#include "WaveResynth.h"
#include <algorithm>
#include <random>

namespace xs { namespace table {
struct NoiseTable : Converted {double meanLevelDb=-120;};
inline constexpr double PercentileBias=0.22314355131420976;

inline NoiseTable noiseTable(const std::vector<float>&mono,double rate,ResynthOptions o,const ResynthControl&control={}){
  using convert::Complex;const double tau=6.283185307179586476925286766559;
  o.average=1;o.adaptive=false;auto tonal=resynthesize(mono,rate,o,control);           // pitch track and region, as the tonal import uses
  const int F=tonal.frames,M=tonal.length,N=4096;const auto&t=tonal.track;
  if(t.times.empty())throw std::runtime_error("No pitch found: nothing to separate");
  std::vector<double>hann(static_cast<size_t>(N));double w2=0;for(int i=0;i<N;++i){hann[size_t(i)]=.5-.5*std::cos(tau*i/N);w2+=hann[size_t(i)]*hann[size_t(i)];}
  std::mt19937 random(0x5EEDu);std::uniform_real_distribution<double>angle(0,tau);std::vector<double>phase(static_cast<size_t>(M/2));for(auto&p:phase)p=angle(random);
  NoiseTable r;r.samples.assign(size_t(F)*size_t(M),0.f);r.length=M;r.frames=F;double span=(tonal.regionEnd-tonal.regionStart)/std::max(1,F),levelSum=0;
  for(int f=0;f<F;++f){
    if(control.cancel&&control.cancel->load())throw std::runtime_error("Cancelled");
    double c=tonal.regionStart+(f+.5)*span;size_t h=0;double best=1e9;for(size_t i=0;i<t.times.size();++i){double d=std::abs(t.times[i]-c);if(d<best){best=d;h=i;}}
    double hz=t.hz[h];if(!(hz>0))continue;
    long start=std::lround(c*rate)-N/2;std::vector<Complex>X(static_cast<size_t>(N));
    for(int i=0;i<N;++i){long j=start+i;X[size_t(i)]=(j>=0&&j<long(mono.size()))?double(mono[size_t(j)])*hann[size_t(i)]:0.;}
    convert::fft(X,false);
    // One-sided power spectral density per bin.
    std::vector<double>psd(static_cast<size_t>(N/2+1));for(int k=0;k<=N/2;++k)psd[size_t(k)]=(k&&2*k<N?2.:1.)*std::norm(X[size_t(k)])/(rate*w2);
    // Floor: 20th percentile over +-one harmonic spacing. A noise PSD bin is
    // exponentially distributed, so its 20th percentile is -ln(0.8) = 0.223 of
    // the mean; dividing restores the mean level.
    const double binHz=rate/N;int half=std::max(2,int(std::lround(hz/binHz)));std::vector<double>floorPsd(psd.size()),win;
    for(int k=0;k<=N/2;++k){win.clear();for(int j=std::max(0,k-half);j<=std::min(N/2,k+half);++j)win.push_back(psd[size_t(j)]);
      auto q=win.begin()+ptrdiff_t(win.size()/5);std::nth_element(win.begin(),q,win.end());floorPsd[size_t(k)]=*q/PercentileBias;}
    std::vector<Complex>Y(static_cast<size_t>(M));double power=0;
    for(int k=1;k<M/2;++k){double fk=k*hz;if(fk>=.5*rate*.98)break;double bin=fk/binHz;int b0=int(bin);double u=bin-b0;
      double p=(1-u)*floorPsd[size_t(b0)]+u*floorPsd[size_t(std::min(N/2,b0+1))];double a=std::sqrt(2*p*hz);    // peak amplitude of partial k
      power+=a*a/2;Y[size_t(k)]=std::polar(a*M/2,phase[size_t(k)]);Y[size_t(M-k)]=std::conj(Y[size_t(k)]);}
    convert::fft(Y,true);for(int i=0;i<M;++i)r.samples[size_t(f)*M+size_t(i)]=float(Y[size_t(i)].real());
    levelSum+=10*std::log10(std::max(power,1e-12));}
  r.meanLevelDb=levelSum/std::max(1,F);
  float peak=0;for(float v:r.samples)peak=std::max(peak,std::abs(v));
  if(peak>1){r.gain=1/peak;r.peakFitted=true;for(auto&v:r.samples)v*=r.gain;}
  r.resampled=true;r.details=std::to_string(F)+" noise frames x "+std::to_string(M)+" samples from the parts between the harmonics";
  return r;
}
}} // namespace xs::table
