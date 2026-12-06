// GPL-2.0-or-later. Converts an analyzed import into canonical USER data
// (design §3, §12.1, §12.5). Off the audio thread only.
#pragma once
#include "WaveAnalyze.h"
#include <complex>
#include <cstdio>
#include <stdexcept>
namespace xs { namespace table {

namespace convert {
using Complex=std::complex<double>;
constexpr double Tau=6.283185307179586476925286766559;
inline bool powerOfTwo(int n){return n>0&&(n&(n-1))==0;}
inline void fft(std::vector<Complex>&a,bool inverse){
  size_t n=a.size();for(size_t i=1,j=0;i<n;++i){size_t bit=n>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j)std::swap(a[i],a[j]);}
  for(size_t len=2;len<=n;len<<=1){double angle=(inverse?Tau:-Tau)/double(len);Complex step(std::cos(angle),std::sin(angle));
    for(size_t i=0;i<n;i+=len){Complex w(1,0);for(size_t j=0;j<len/2;++j){Complex u=a[i+j],v=a[i+j+len/2]*w;a[i+j]=u+v;a[i+j+len/2]=u-v;w*=step;}}}
  if(inverse)for(auto&x:a)x/=double(n);
}
// Forward DFT of any length (Bluestein's chirp-z via power-of-two FFTs).
inline std::vector<Complex> dft(const float*x,int n){
  std::vector<Complex>out(static_cast<size_t>(n));
  if(powerOfTwo(n)){for(int i=0;i<n;++i)out[i]=x[i];fft(out,false);return out;}
  size_t m=1;while(m<size_t(2*n-1))m<<=1;
  std::vector<Complex>chirp(static_cast<size_t>(n)),a(m),b(m);
  for(int k=0;k<n;++k){double angle=Tau*0.5*double((uint64_t(k)*uint64_t(k))%(2*uint64_t(n)))/double(n);chirp[k]=Complex(std::cos(angle),-std::sin(angle));}
  for(int k=0;k<n;++k)a[k]=double(x[k])*chirp[k];
  b[0]=std::conj(chirp[0]);for(int k=1;k<n;++k)b[k]=b[m-k]=std::conj(chirp[k]);
  fft(a,false);fft(b,false);for(size_t i=0;i<m;++i)a[i]*=b[i];fft(a,true);
  for(int k=0;k<n;++k)out[k]=a[k]*chirp[k];
  return out;
}
// Periodic band-limited resampling of one cycle from n to size samples.
// Keeps DC and every harmonic both lengths can represent; a shared Nyquist
// bin is kept real (cosine part only), as in draw::resample.
inline std::vector<float> resampleCycle(const float*x,int n,int size){
  if(n==size)return std::vector<float>(x,x+n);
  auto spectrum=dft(x,n);int limit=std::min(n,size)/2;
  std::vector<Complex>bins(static_cast<size_t>(size));double scale=double(size)/double(n);
  bins[0]=spectrum[0]*scale;
  for(int k=1;k<=limit;++k){
    Complex v=spectrum[k]*scale;
    if(2*k==n&&2*k==size){bins[k]=v.real();continue;}             // shared Nyquist
    if(2*k==n){bins[k]=bins[size-k]=v.real()*.5;continue;}       // source Nyquist splits in two
    if(2*k==size){bins[k]=2*v.real();continue;}                  // target Nyquist keeps cosine part
    bins[k]=v;bins[size-k]=std::conj(v);
  }
  fft(bins,true);std::vector<float>out(static_cast<size_t>(size));for(int i=0;i<size;++i)out[i]=float(bins[i].real());return out;
}
} // namespace convert

struct ImportOptions {
  int targetLength=2048;   // used when the source length is not a power of two
  bool removeDC=false;     // per frame
};
struct Converted {
  std::vector<float>samples;int length=0,frames=0;
  bool resampled=false,reduced=false,peakFitted=false;float gain=1;
  std::string details; // shown in the import panel / entry details
  std::vector<float>positions; // ADAPTIVE FRAMES map (Table::positions); empty = even
};

// Turns the analyzed layout into canonical frames: power-of-two cycle length,
// at most 256 frames (chosen evenly along the whole table, never truncated,
// never blended), source level kept unless it would clip.
inline Converted convertLayout(const std::vector<float>&x,const Layout&layout,const ImportOptions&options={}){
  using namespace analyze;
  if(!layout.usable||layout.kind==LayoutKind::Recorded||layout.length<1||layout.frames<1)throw std::runtime_error("Layout is not a cycle grid; use the recording path");
  if(!convert::powerOfTwo(options.targetLength)||options.targetLength<MinLength||options.targetLength>MaxLength)throw std::runtime_error("Target length must be a power of two, 16-4096");
  const int L=layout.length;Converted c;
  // 1. Source frames (a single cycle repeated N times is averaged into one).
  std::vector<std::vector<float>>frames;
  if(layout.kind==LayoutKind::SingleCycle&&layout.repeats>1){
    std::vector<float>average(static_cast<size_t>(L),0.f);for(int r=0;r<layout.repeats;++r)for(int i=0;i<L;++i)average[i]+=x[size_t(r)*L+i]/float(layout.repeats);
    frames.push_back(std::move(average));
  }else{
    if(size_t(L)*size_t(layout.frames)>x.size())throw std::runtime_error("Layout exceeds the file");
    // 2. More than 256 frames: pick 256 evenly spaced source frames over the
    // complete trajectory (first and last kept), preserving their samples.
    int count=std::min(layout.frames,MaxFrames);c.reduced=count<layout.frames;
    for(int f=0;f<count;++f){size_t source=count==1?0:size_t(std::llround(double(f)*(layout.frames-1)/(count-1)));
      frames.emplace_back(x.begin()+ptrdiff_t(source*L),x.begin()+ptrdiff_t((source+1)*L));}
  }
  // 3. Cycle length: keep power-of-two sources, resample the rest.
  int length=convert::powerOfTwo(L)?L:options.targetLength;c.resampled=length!=L;
  if(c.resampled)for(auto&f:frames)f=convert::resampleCycle(f.data(),L,length);
  if(options.removeDC)for(auto&f:frames){double m=mean(f.data(),f.size());for(auto&v:f)v=float(v-m);}
  // 4. Level: keep the source level; fit the peak only if it would clip.
  float peak=0;for(auto&f:frames)for(float v:f)peak=std::max(peak,std::abs(v));
  if(!(peak>0))throw std::runtime_error("Imported frames are silent");
  if(peak>1){c.gain=1/peak;c.peakFitted=true;for(auto&f:frames)for(auto&v:f)v*=c.gain;}
  c.length=length;c.frames=int(frames.size());c.samples.reserve(size_t(length)*frames.size());
  for(auto&f:frames)c.samples.insert(c.samples.end(),f.begin(),f.end());
  c.details=std::to_string(c.frames)+(c.frames==1?" frame":" frames")+" x "+std::to_string(length)+" samples";
  if(c.resampled)c.details+="; resampled from "+std::to_string(L);
  if(c.reduced)c.details+="; "+std::to_string(layout.frames)+" frames reduced evenly to 256";
  if(layout.repeats>1)c.details+="; "+std::to_string(layout.repeats)+" identical cycles averaged";
  if(c.peakFitted){char text[64];double db=-20*std::log10(double(c.gain));if(db<.05)std::snprintf(text,sizeof text,"; level lowered slightly (under 0.1 dB) to avoid clipping");else std::snprintf(text,sizeof text,"; level lowered %.1f dB to avoid clipping",db);c.details+=text;}
  return c;
}
}} // namespace xs::table
