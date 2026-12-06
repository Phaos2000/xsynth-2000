// GPL-2.0-or-later. Wavetable import layout analysis (design §3.2-3.3, §12.1).
// Pure, deterministic, allocation-bounded; call only off the audio thread.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
namespace xs { namespace table {

enum class LayoutKind {SingleCycle, Wavetable, Recorded};
enum class Confidence {Medium, High, Certain};

struct Layout {
  bool usable=true;     // false: silent or too short; basis explains
  LayoutKind kind=LayoutKind::Recorded;
  Confidence confidence=Confidence::Medium;
  int length=0;        // samples per frame in the source (cycle length)
  int frames=0;        // source frames (may exceed 256: reduce() later)
  int repeats=1;       // SingleCycle only: identical cycles found in the file
  bool reduce=false;   // frames > MaxFrames; reduce across the whole trajectory
  std::string basis;   // human-readable reason, shown in the import panel
  std::vector<int> alternatives; // other plausible frame lengths (one-click); 0 = as a recording
};

namespace analyze {
constexpr int MinLength=16, MaxLength=4096, MaxFrames=256, MaxSourceFrames=1024;
constexpr double SilentEnergy=1e-12;  // per sample, ~-120 dBFS
constexpr double RepeatResidual=1e-3; // -30 dB: cycles are copies of each other
constexpr double OddStrong=.3;        // C(L) above this: frame holds one cycle
constexpr double OddMargin=.15;       // C(L)-C(2L) must exceed this

inline double mean(const float*x,size_t n){double s=0;for(size_t i=0;i<n;++i)s+=x[i];return n?s/double(n):0;}

// Share of a frame's (mean-removed) energy in odd harmonics, i.e. the part that
// flips sign after half a frame. A frame that holds exactly one cycle has
// plenty; a frame that holds two copies of a cycle has none.
// Uses x = e + o with o[n] = (x[n]-x[n+L/2])/2 (Parseval, exact for even L).
inline bool oddShare(const float*x,int L,double&share){
  if(L<2||L%2)return false;
  double m=mean(x,size_t(L)),total=0,odd=0;int h=L/2;
  for(int i=0;i<L;++i){double v=x[i]-m;total+=v*v;}
  if(total<SilentEnergy*L)return false;
  for(int i=0;i<h;++i){double d=double(x[i])-double(x[i+h]);odd+=d*d*.5;}
  share=odd/total;return true;
}
// Median odd share over all non-silent frames of length L. Returns -1 when no
// frame qualifies (silent file or odd L).
inline double frameOddShare(const std::vector<float>&x,int L,size_t frames){
  std::vector<double>values;values.reserve(frames);
  for(size_t f=0;f<frames;++f){double s;if(oddShare(x.data()+f*L,L,s))values.push_back(s);}
  if(values.empty())return -1;
  auto mid=values.begin()+values.size()/2;std::nth_element(values.begin(),mid,values.end());return *mid;
}
// Energy of the frames' deviation from their mean frame, relative to total
// (mean-removed) energy. Near zero: the file is N/L copies of one cycle.
inline double repeatResidual(const std::vector<float>&x,int L){
  size_t frames=x.size()/size_t(L);if(frames<2)return 1;
  std::vector<double>average(size_t(L),0.);double dc=mean(x.data(),x.size()),total=0,residual=0;
  for(size_t f=0;f<frames;++f)for(int i=0;i<L;++i)average[i]+=x[f*L+i]-dc;
  for(auto&a:average)a/=double(frames);
  for(size_t f=0;f<frames;++f)for(int i=0;i<L;++i){double v=x[f*L+i]-dc,d=v-average[i];total+=v*v;residual+=d*d;}
  return total>SilentEnergy*x.size()?residual/total:1;
}
inline bool silent(const std::vector<float>&x){double e=0,m=mean(x.data(),x.size());for(float v:x)e+=(v-m)*(v-m);return e<SilentEnergy*std::max<size_t>(1,x.size());}

// A frame length L "holds one cycle" when its odd share is strong and clearly
// beats the share at 2L (where frames would hold two cycles). Odd L cannot be
// tested at L itself; it qualifies only through 2L being a clear two-cycle fit.
inline bool holdsOneCycle(const std::vector<float>&x,int L,double*score=nullptr){
  double c=frameOddShare(x,L,x.size()/size_t(L));
  double c2=x.size()/size_t(L)>=2?frameOddShare(x,2*L,x.size()/size_t(2*L)):-1;
  if(score)*score=c-(c2<0?0:c2);
  if(c<0)return false;                 // silent or odd length
  if(c2<0)return c>=OddStrong;         // only one frame: nothing to compare
  return c>=OddStrong&&c-c2>=OddMargin;
}
// Dominant repetition period of the material, from a mean-removed normalized
// autocorrelation of (at most) a 16384-sample window from the middle of the
// file. Returns the peak after the first zero crossing, or {0,0} when nothing
// repeats (noise). Used to veto frame lengths that hold several cycles or a
// non-integer number of cycles of a recording.
struct Period {int lag=0;double r=0;};
inline Period dominantPeriod(const std::vector<float>&x){
  size_t w=std::min<size_t>(x.size(),16384),start=(x.size()-w)/2;std::vector<double>v(w);double m=mean(x.data()+start,w);
  for(size_t i=0;i<w;++i)v[i]=x[start+i]-m;
  int maxLag=int(std::min<size_t>(size_t(MaxLength)+64,w/2));if(maxLag<=MinLength)return {};
  auto corr=[&](int lag){double a=0,e1=0,e2=0;for(size_t i=0;i+size_t(lag)<w;++i){a+=v[i]*v[i+lag];e1+=v[i]*v[i];e2+=v[i+lag]*v[i+lag];}return e1>0&&e2>0?a/std::sqrt(e1*e2):0.;};
  int lag=1;while(lag<maxLag&&corr(lag)>0)++lag; // skip the zero-lag lobe
  Period best;for(;lag<=maxLag;++lag){double r=corr(lag);if(r>best.r){best.r=r;best.lag=lag;}}
  // Prefer the shortest lag that is nearly as strong (avoid picking 2P or 3P).
  if(best.lag)for(int k=5;k>=2;--k){int sub=int(std::lround(double(best.lag)/k));if(sub>=MinLength){double r=0;int at=sub;for(int d=-2;d<=2;++d){double c=corr(sub+d);if(c>r){r=c;at=sub+d;}}if(r>=best.r-.05){best.lag=at;best.r=r;break;}}}
  return best;
}
// Cycle drift between neighbouring frames: in a real table every frame starts
// at a cycle start, so consecutive frames line up at cyclic lag 0. A recording
// sliced on a grid close to (but not at) its period walks by L-P samples per
// frame. Median best lag over up to 16 evenly spread pairs; 0 when unclear.
inline int frameDrift(const std::vector<float>&x,int L){
  size_t frames=x.size()/size_t(L);if(frames<3)return 0;int range=std::max(4,L/16);size_t pairs=std::min<size_t>(16,frames-1);
  std::vector<int>lags;
  for(size_t p=0;p<pairs;++p){size_t f=pairs==1?0:p*(frames-2)/(pairs-1);const float*a=x.data()+f*L,*b=a+L;
    double best=-1e300;int at=0;double ea=0,eb=0;for(int i=0;i<L;++i){ea+=double(a[i])*a[i];eb+=double(b[i])*b[i];}
    if(ea<SilentEnergy*L||eb<SilentEnergy*L)continue;
    for(int l=-range;l<=range;++l){double c=0;for(int i=0;i<L;++i)c+=double(a[i])*b[((i+l)%L+L)%L];if(c>best){best=c;at=l;}}
    if(best>.5*std::sqrt(ea*eb))lags.push_back(at);}
  if(lags.size()<3)return 0;auto mid=lags.begin()+ptrdiff_t(lags.size()/2);std::nth_element(lags.begin(),mid,lags.end());return *mid;
}
inline bool powerOfTwoLength(int L){return L>0&&(L&(L-1))==0;}
constexpr double ClearPeriod=.6;   // autocorrelation peak that defines a period
constexpr double PeriodTolerance=.02;
} // namespace analyze

// Decide the layout of a decoded mono file. `hint` is a clm/srge frame length
// (0 when absent). Never throws; malformed hints are ignored and reported.
inline Layout analyzeLayout(const std::vector<float>&x,int hint=0){
  using namespace analyze;Layout r;const size_t n=x.size();
  if(n<size_t(MinLength)){r.usable=false;r.basis="Too short to be a waveform";return r;}
  if(silent(x)){r.usable=false;r.basis="File is silent";return r;}
  std::string note;
  if(hint){
    if(hint>=MinLength&&hint<=MaxLength&&n%size_t(hint)==0&&n/size_t(hint)<=size_t(MaxSourceFrames)){
      r.kind=n==size_t(hint)?LayoutKind::SingleCycle:LayoutKind::Wavetable;r.confidence=Confidence::Certain;
      r.length=hint;r.frames=int(n/hint);r.reduce=r.frames>MaxFrames;r.basis="Frame size from file metadata";return r;
    }
    note="; metadata frame size "+std::to_string(hint)+" ignored (does not fit the file)";
  }
  // Short files: a single cycle unless they are proven repeats of a shorter one.
  if(n<=size_t(MaxLength)){
    for(int L=MinLength;L<=int(n/2);++L)if(n%size_t(L)==0&&repeatResidual(x,L)<RepeatResidual){
      r.kind=LayoutKind::SingleCycle;r.confidence=Confidence::High;r.length=L;r.frames=1;r.repeats=int(n/L);
      r.basis=std::to_string(r.repeats)+" identical cycles of "+std::to_string(L)+" samples (averaged)"+note;return r;
    }
    r.kind=LayoutKind::SingleCycle;r.confidence=Confidence::High;r.length=int(n);r.frames=1;
    r.basis="Short file: one cycle of "+std::to_string(n)+" samples"+note;
    // Only common table frame sizes are offered as alternatives, and only on
    // a clear odd-harmonic margin: smooth single cycles cut into short pieces
    // otherwise look like tables of ramps.
    for(int L:{2048,1024,512,256,128})if(L<=int(n/2)&&n%size_t(L)==0){double score;holdsOneCycle(x,L,&score);if(score>=.2)r.alternatives.push_back(L);}
    if(!r.alternatives.empty()){r.confidence=Confidence::Medium;
      r.basis+=" (could also be a "+std::to_string(n/size_t(r.alternatives.front()))+"-frame table)";}
    return r;
  }
  // Longer files: choose the largest frame length that holds exactly one cycle.
  std::vector<std::pair<int,double>>passing;Period period=dominantPeriod(x);
  bool clear=period.lag&&period.r>=ClearPeriod;
  for(int L=MaxLength;L>=MinLength;--L){
    if(n%size_t(L)||n/size_t(L)>size_t(MaxSourceFrames))continue;
    // A clear repetition period that is not this frame length means the frame
    // holds several cycles (or a non-integer number of them): veto.
    if(clear&&std::abs(period.lag-L)>PeriodTolerance*L+1)continue;
    // A clear period equal to L is direct evidence, even when the odd-harmonic
    // test is weak (frames dominated by even harmonics).
    double score;bool one=holdsOneCycle(x,L,&score);
    if(one||clear)passing.push_back({L,clear?std::max(score,period.r):score});
  }
  // A grid that drifts against the material is a recording, not a table:
  // drop non-standard lengths; keep standard ones but offer the recording path.
  bool driftOffer=false;
  for(auto it=passing.begin();it!=passing.end();){int d=frameDrift(x,it->first);
    if(std::abs(d)>=std::max(2,it->first/200)){if(powerOfTwoLength(it->first)){driftOffer=true;it->second*=.5;++it;}else it=passing.erase(it);}
    else ++it;}
  if(!passing.empty()){
    // Several lengths can pass on degenerate material (e.g. frames with only
    // even harmonics). Prefer the best score; ties prefer the larger length.
    auto best=std::max_element(passing.begin(),passing.end(),[](auto a,auto b){return a.second<b.second-1e-9||(std::abs(a.second-b.second)<=1e-9&&a.first<b.first);});
    r.kind=LayoutKind::Wavetable;r.length=best->first;r.frames=int(n/best->first);r.reduce=r.frames>MaxFrames;
    r.confidence=passing.size()==1||best->second>=.6?Confidence::High:Confidence::Medium;
    r.basis="Wavetable: "+std::to_string(r.frames)+" frames of "+std::to_string(r.length)+" samples (one cycle per frame)"+note;
    if(driftOffer){r.confidence=Confidence::Medium;r.basis+="; cycles drift against the grid, so it may be a recording";}
    if(driftOffer||!powerOfTwoLength(r.length))r.alternatives.push_back(0); // one click to the recording path
    for(auto&p:passing)if(p.first!=r.length)r.alternatives.push_back(p.first);
    for(int alt:{r.length/2,r.length*2})if(alt>=MinLength&&alt<=MaxLength&&n%size_t(alt)==0&&std::find(r.alternatives.begin(),r.alternatives.end(),alt)==r.alternatives.end())r.alternatives.push_back(alt);
    return r;
  }
  // Nothing holds a clean cycle. Noise or hard-sync tables still slice on the
  // standard 2048 grid; anything else is treated as a recording to pitch-track.
  if(!clear&&n%2048==0&&n/2048<=size_t(MaxSourceFrames)){
    r.kind=LayoutKind::Wavetable;r.confidence=Confidence::Medium;r.length=2048;r.frames=int(n/2048);r.reduce=r.frames>MaxFrames;
    r.basis="Standard 2048-sample frames assumed (frames are noisy or non-repeating)"+note;return r;
  }
  r.kind=LayoutKind::Recorded;r.confidence=Confidence::Medium;
  r.basis=clear?"Repeats every "+std::to_string(period.lag)+" samples - on no frame grid - a recording"+note
               :"No frame grid found: a recording"+note;
  for(int L:{2048,1024,4096,512,256})if(n%size_t(L)==0&&n/size_t(L)<=size_t(MaxSourceFrames))r.alternatives.push_back(L);
  return r;
}
}} // namespace xs::table
