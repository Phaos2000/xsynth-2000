// GPL-2.0-or-later. EDIT tools (design §4.3): LINE, CURVE, SMOOTH and shape
// stamps on a DRAW frame. Portable; the Wave Programmer calls these from the
// UI thread on its working copy, and a stroke is published once it ends.
#pragma once
#include "DrawFrame.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace xs::draw {
enum class Tool {Pencil,Line,Curve,Smooth,Harmonics};
enum class Stamp {Sine,Triangle,Saw,Square,Pulse,Noise};
struct Point {int index;double level;};

// LINE: the frame as it was before the stroke, with a straight segment from
// the press point to the current point.
inline Frame line(const Frame&before,Point a,Point b){Frame f=before;stroke(f,a.index,a.level,b.index,b.level);return f;}

// CURVE ("drag to bend"): the stroke's ends are the press and release points;
// the point of the drag path farthest from that chord becomes the bend. The
// result is the quadratic Bezier through that point, sampled per index, so a
// rough arc drawn by hand becomes one clean curve.
inline Frame curve(const Frame&before,const std::vector<Point>&path){
  if(path.size()<2)return before;
  Point a=path.front(),b=path.back();Frame f=before;
  if(a.index==b.index){stroke(f,a.index,a.level,b.index,b.level);return f;}
  if(a.index>b.index)std::swap(a,b);
  // Farthest path point from the chord, measured in level at the same index.
  Point bend{(a.index+b.index)/2,.5*(a.level+b.level)};double farthest=-1;
  for(const auto&p:path){if(p.index<=a.index||p.index>=b.index)continue;
    double t=double(p.index-a.index)/(b.index-a.index),chord=a.level+(b.level-a.level)*t,d=std::abs(p.level-chord);
    if(d>farthest){farthest=d;bend=p;}}
  // Quadratic Bezier B(u)=(1-u)^2 A+2u(1-u) C+u^2 B through the bend at u_m.
  double um=double(bend.index-a.index)/(b.index-a.index);um=std::clamp(um,.05,.95);
  double cx=(bend.index-(1-um)*(1-um)*a.index-um*um*b.index)/(2*um*(1-um));
  double cy=(bend.level-(1-um)*(1-um)*a.level-um*um*b.level)/(2*um*(1-um));
  // Sample x(u) monotonically: x is quadratic in u; solve for each integer index.
  for(int i=a.index;i<=b.index;++i){
    double lo=0,hi=1;for(int k=0;k<40;++k){double u=.5*(lo+hi),x=(1-u)*(1-u)*a.index+2*u*(1-u)*cx+u*u*b.index;(x<i?lo:hi)=u;}
    double u=.5*(lo+hi);f.points[size_t(i)]=quantize((1-u)*(1-u)*a.level+2*u*(1-u)*cy+u*u*b.level);}
  return f;
}

// SMOOTH brush: one pass of a [1 2 1]/4 kernel on the points within radius of
// the cursor, weighted down toward the edge of the brush. The cycle wraps.
inline int smoothRadius(int length){return std::max(2,length/32);}
inline void smooth(Frame&f,int center){
  int n=f.length,r=smoothRadius(n);std::vector<double>v(static_cast<size_t>(n));
  for(int i=0;i<n;++i)v[size_t(i)]=f.points[size_t(i)]/128.;
  for(int d=-r;d<=r;++d){int i=((center+d)%n+n)%n;double w=1-double(std::abs(d))/(r+1);
    double s=.25*v[size_t((i+n-1)%n)]+.5*v[size_t(i)]+.25*v[size_t((i+1)%n)];
    f.points[size_t(i)]=quantize(v[size_t(i)]+(s-v[size_t(i)])*w);}
}

// Shape stamps replace the whole frame at its point count. Levels stay a hair
// under full scale so quantize never clips the positive peak. Noise is a fixed
// seed: the same stamp twice gives the same frame (undo-friendly, testable).
inline Frame stamp(Stamp shape,int length){
  Frame f;f.length=uint16_t(length);const double pi=3.14159265358979323846,peak=127./128;uint32_t seed=0x9E3779B9u;
  for(int i=0;i<length;++i){double x=double(i)/length,v=0;
    switch(shape){
    case Stamp::Sine:v=std::sin(2*pi*x);break;
    case Stamp::Triangle:v=x<.25?4*x:x<.75?2-4*x:4*x-4;break;
    case Stamp::Saw:v=2*i==length?0:x<.5?2*x:2*x-2;break;      // rises through 0; the jump sample sits mid-jump
    case Stamp::Square:v=x<.5?1:-1;break;
    case Stamp::Pulse:v=x<.25?1:-1;v+=.5;v/=1.5;break;           // 25% duty, DC removed, peak kept
    case Stamp::Noise:seed=seed*1664525u+1013904223u;v=double(seed>>8)/double(1u<<23)-1;break;}
    f.points[size_t(i)]=quantize(v*peak);}
  return f;
}
// Frame transforms beyond DrawFrame's six (design §4.4). Each press applies a
// fixed step, so pressing again goes further; UNDO steps back.
enum class Shape {Mirror,Fold,Quantize,Crush,LowPass};
inline void shape(Frame&f,Shape op){
  const int n=f.length;std::vector<double>v(static_cast<size_t>(n));
  for(int i=0;i<n;++i)v[size_t(i)]=f.points[size_t(i)]/128.;
  switch(op){
  case Shape::Mirror:                                                // second half = first half, inverted and reversed (odd symmetry)
    for(int i=0;i<n/2;++i)v[size_t(n-1-i)]=-v[size_t(i)];break;
  case Shape::Fold:                                                  // double the gain, reflect at +-1
    for(auto&x:v){x*=2;while(x>1||x<-1)x=x>1?2-x:-2-x;}break;
  case Shape::Quantize:                                              // 8 levels per polarity
    for(auto&x:v)x=std::round(x*8)/8;break;
  case Shape::Crush:{int hold=std::max(2,n/32);                       // sample-and-hold in groups
    for(int i=0;i<n;++i)v[size_t(i)]=v[size_t(i-i%hold)];break;}
  case Shape::LowPass:{                                              // gentle 1st-order roll-off at n/16 harmonics, so each press darkens further
    const double tau=6.283185307179586476925286766559,kc=std::max(2.,n/16.);std::vector<double>out(static_cast<size_t>(n));
    for(int k=0;k<=n/2;++k){double re=0,im=0;for(int i=0;i<n;++i){re+=v[size_t(i)]*std::cos(tau*k*i/n);im-=v[size_t(i)]*std::sin(tau*k*i/n);}
      double g=(k==0?1.:(2*k==n?1.:2.))/(1+(k/kc)*(k/kc))/n;
      for(int i=0;i<n;++i)out[size_t(i)]+=g*(re*std::cos(tau*k*i/n)-im*std::sin(tau*k*i/n));}
    v=out;break;}}
  for(int i=0;i<n;++i)f.points[size_t(i)]=quantize(v[size_t(i)]);
}
// HARMONICS view (design §4.3): partial k's amplitude is its peak level in the
// cycle (a full-scale sine reads 1). Editing a bar keeps every partial's phase
// and the DC; a partial raised from silence starts in sine phase.
using Spectrum=std::vector<std::complex<double>>;                    // bins 0..n/2, scaled so |X[k]| is peak amplitude
inline int harmonicBars(int length){return std::min(32,length/2);}
inline Spectrum spectrum(const Frame&f){
  const int n=f.length;const double tau=6.283185307179586476925286766559;Spectrum X(static_cast<size_t>(n/2+1));
  for(int k=0;k<=n/2;++k){std::complex<double>a;for(int i=0;i<n;++i)a+=double(f.points[size_t(i)])/128.*std::polar(1.,-tau*k*i/n);
    X[size_t(k)]=a*((k==0||2*k==n)?1.:2.)/double(n);}
  return X;
}
inline Frame fromSpectrum(const Spectrum&X,int n){
  const double tau=6.283185307179586476925286766559;Frame f;f.length=uint16_t(n);
  for(int i=0;i<n;++i){double v=X[0].real();for(int k=1;k<=n/2;++k)v+=std::real(X[size_t(k)]*std::polar(1.,tau*k*i/n));f.points[size_t(i)]=quantize(v);}
  return f;
}
inline double spectrumPeak(const Spectrum&X,int n){             // before quantize clips it
  const double tau=6.283185307179586476925286766559;double peak=0;
  for(int i=0;i<n;++i){double v=X[0].real();for(int k=1;k<=n/2;++k)v+=std::real(X[size_t(k)]*std::polar(1.,tau*k*i/n));peak=std::max(peak,std::abs(v));}
  return peak;
}
inline void setHarmonic(Spectrum&X,int k,double amplitude){
  if(k<1||k>=int(X.size()))return;amplitude=std::clamp(amplitude,0.,1.);auto&z=X[size_t(k)];
  z=std::abs(z)>1e-9?z*(amplitude/std::abs(z)):std::polar(amplitude,-1.5707963267948966);   // sine phase
}
} // namespace xs::draw
