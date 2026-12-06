// GPL-2.0-or-later. Bounded UI-only PCM8 frame authoring; no render-time work.
#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>
namespace xs::draw {
inline bool resolution(int n){return n==32||n==64||n==128||n==256;}
inline int8_t quantize(double v){return int8_t(std::clamp(int(std::floor(std::clamp(v,-1.,1.)*128+.5)),-128,127));}
struct Frame {
  uint16_t length=256;
  std::array<int8_t,256> points{};
  bool operator==(const Frame&b)const{return length==b.length&&std::equal(points.begin(),points.begin()+length,b.points.begin());}
};
// Periodic Fourier resampling, with a real Nyquist term. Downsampling removes
// out-of-band harmonics instead of discarding every Nth point. DC is retained.
inline std::vector<float> resample(const float*source,int n,int size){
  std::vector<float>out(size);if(n==size){std::copy_n(source,n,out.begin());return out;}
  const double tau=6.283185307179586476925286766559;int limit=std::min(n,size)/2;
  std::vector<std::complex<double>>spectrum(limit+1);
  for(int k=0;k<=limit;++k)for(int j=0;j<n;++j){double angle=-tau*k*j/n;spectrum[k]+=double(source[j])*std::complex<double>(std::cos(angle),std::sin(angle))/double(n);}
  for(int i=0;i<size;++i){double value=spectrum[0].real();
    for(int k=1;k<=limit;++k){double angle=tau*k*i/size;value+=(2*k==n?1.:2.)*(spectrum[k].real()*std::cos(angle)-spectrum[k].imag()*std::sin(angle));}
    out[i]=float(value);
  }return out;
}
inline Frame fromSamples(const float*source,int n,int size){
  Frame f;f.length=uint16_t(size);auto values=resample(source,n,size);
  for(int i=0;i<size;++i)f.points[i]=quantize(values[i]);return f;
}
inline Frame resized(const Frame&f,int n){std::array<float,256>values{};for(int i=0;i<f.length;++i)values[i]=f.points[i]/128.f;return fromSamples(values.data(),f.length,n);}
inline std::vector<float> playback(const Frame&f,int n){
  // Preserve the authored piecewise-linear cycle and its DC. Other frames in
  // a high-resolution imported table are never resampled or quantized here.
  std::vector<float>out(n);for(int i=0;i<n;++i){double x=double(i)*f.length/n;int a=int(x);float t=float(x-a);out[i]=((1-t)*f.points[a]+t*f.points[(a+1)%f.length])/128.f;}return out;
}
inline void stroke(Frame&f,int from,double a,int to,double b){
  from=std::clamp(from,0,int(f.length)-1);to=std::clamp(to,0,int(f.length)-1);
  int low=std::min(from,to),high=std::max(from,to);
  for(int i=low;i<=high;++i){double t=from==to?1.:double(i-from)/(to-from);f.points[i]=quantize(a+(b-a)*t);}
}
enum class Transform {Normalize,RemoveDC,Invert,Reverse,Rotate,Clear};
inline void transform(Frame&f,Transform op){
  if(op==Transform::Reverse){std::reverse(f.points.begin(),f.points.begin()+f.length);return;}
  if(op==Transform::Rotate){std::rotate(f.points.begin(),f.points.begin()+f.length-1,f.points.begin()+f.length);return;}
  double mean=0,peak=0;for(int i=0;i<f.length;++i){mean+=f.points[i]/128.;peak=std::max(peak,std::abs(f.points[i]/128.));}mean/=f.length;
  for(int i=0;i<f.length;++i){double v=f.points[i]/128.;switch(op){
    case Transform::Normalize:if(peak)v*=127./128/peak;break;
    case Transform::RemoveDC:v-=mean;break;
    case Transform::Invert:v=-v;break;
    case Transform::Clear:v=0;break;
    default:break;
  }f.points[i]=quantize(v);}
}
class History {
  std::array<Frame,25>states{};int count=0,cursor=0;
public:
  void reset(const Frame&f){states[0]=f;count=1;cursor=0;}
  bool push(const Frame&f){if(count&&states[cursor]==f)return false;if(!count){reset(f);return true;}
    count=cursor+1;if(count==int(states.size())){std::move(states.begin()+1,states.end(),states.begin());--count;--cursor;}
    states[count++]=f;cursor=count-1;return true;
  }
  bool undo(Frame&f){if(!cursor)return false;f=states[--cursor];return true;}
  bool redo(Frame&f){if(cursor+1>=count)return false;f=states[++cursor];return true;}
  bool canUndo()const{return cursor>0;}bool canRedo()const{return cursor+1<count;}
};
static_assert(sizeof(History)<=8192,"Combined Undo/Redo history must stay below8KiB");
} // namespace xs::draw
