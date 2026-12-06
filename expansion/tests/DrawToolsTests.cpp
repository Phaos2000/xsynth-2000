// GPL-2.0-or-later. EDIT tools: LINE, CURVE, SMOOTH, stamps.
#include "DrawTools.h"
#include <iostream>
using namespace xs::draw;
static int fails=0,passes=0;
#define CHECK(c,m) do{if(c)++passes;else{++fails;std::cerr<<"FAIL "<<__LINE__<<": "<<m<<"\n";}}while(0)
static double lv(const Frame&f,int i){return f.points[size_t(i)]/128.;}
int main(){
  Frame flat;flat.length=64;
  // LINE replaces only the span between the ends, from the pre-stroke frame.
  auto l=line(flat,{10,-.5},{20,.5});CHECK(std::abs(lv(l,10)+.5)<.01&&std::abs(lv(l,20)-.5)<.01&&std::abs(lv(l,15))<.01,"line ends/mid");
  CHECK(l.points[9]==0&&l.points[21]==0,"line leaves the rest");
  auto back=line(flat,{20,.5},{10,-.5});CHECK(back==l,"line direction-free");
  // CURVE passes through both ends and the farthest path point, and is smooth.
  std::vector<Point>path{{8,0},{16,.4},{24,.8},{32,.4},{40,0}};
  auto c=curve(flat,path);CHECK(std::abs(lv(c,8))<.01&&std::abs(lv(c,40))<.01,"curve ends");
  CHECK(std::abs(lv(c,24)-.8)<.02,"curve through bend "<<lv(c,24));
  bool monotone=true;for(int i=9;i<=24;++i)monotone&=c.points[i]>=c.points[i-1];for(int i=25;i<=40;++i)monotone&=c.points[i]<=c.points[i-1];CHECK(monotone,"curve one arc");
  CHECK(c.points[7]==0&&c.points[41]==0,"curve leaves the rest");
  auto straight=curve(flat,{{8,0},{40,.5}});CHECK(std::abs(lv(straight,24)-.25)<.02,"two-point curve is a line");
  // SMOOTH lowers a spike locally and leaves far points alone.
  Frame spike=flat;spike.points[32]=100;auto s=spike;smooth(s,32);CHECK(s.points[32]<100&&s.points[31]>0&&s.points[0]==0,"smooth local");
  Frame wrap=flat;wrap.points[0]=100;smooth(wrap,0);CHECK(wrap.points[63]>0,"smooth wraps the cycle");
  // Stamps: right shapes, no clipping, zero mean (except saw/sine exact), deterministic noise.
  for(int n:{32,64,128,256})for(int k=0;k<6;++k){auto f=stamp(Stamp(k),n);double mean=0;int mx=-200,mn=200;
    for(int i=0;i<n;++i){mean+=f.points[size_t(i)];mx=std::max(mx,int(f.points[size_t(i)]));mn=std::min(mn,int(f.points[size_t(i)]));}
    mean/=n*128.;CHECK(f.length==n&&mx<=127&&mn>=-128,"stamp range");if(k!=5)CHECK(std::abs(mean)<.03,"stamp "<<k<<" mean "<<mean);}
  auto sq=stamp(Stamp::Square,64);CHECK(sq.points[0]==127&&sq.points[40]==-127,"square");
  auto sn=stamp(Stamp::Sine,64);CHECK(sn.points[0]==0&&sn.points[16]==127,"sine");
  CHECK(stamp(Stamp::Noise,128)==stamp(Stamp::Noise,128),"noise deterministic");
  // Transforms.
  {auto saw=stamp(Stamp::Saw,64);auto m=saw;shape(m,Shape::Mirror);bool odd=true;for(int i=0;i<32;++i)odd&=m.points[size_t(63-i)]==-saw.points[size_t(i)]||saw.points[size_t(i)]==-128;CHECK(odd,"mirror odd symmetry");
   auto s=stamp(Stamp::Sine,64);auto fo=s;shape(fo,Shape::Fold);CHECK(fo.points[16]<s.points[16]-100&&std::abs(int(fo.points[2])-2*int(s.points[2]))<=2,"fold reflects peaks, doubles small values");
   auto q=s;shape(q,Shape::Quantize);bool lv8=true;for(int i=0;i<64;++i)lv8&=q.points[size_t(i)]%16==0||q.points[size_t(i)]==127;CHECK(lv8,"quantize 8 levels");
   auto c=s;shape(c,Shape::Crush);CHECK(c.points[1]==c.points[0]&&c.points[2]!=c.points[1],"crush holds pairs at 64 points");
   auto sq=stamp(Stamp::Square,256);auto lp=sq;shape(lp,Shape::LowPass);int jumps=0;for(int i=1;i<256;++i)jumps=std::max(jumps,std::abs(int(lp.points[size_t(i)])-int(lp.points[size_t(i-1)])));
   auto lp2=lp;shape(lp2,Shape::LowPass);int j2=0;for(int i=1;i<256;++i)j2=std::max(j2,std::abs(int(lp2.points[size_t(i)])-int(lp2.points[size_t(i-1)])));
   CHECK(jumps<60&&j2<jumps&&lp.points[64]>80,"low-pass softens edges, again further "<<jumps<<" "<<j2<<" body "<<int(lp.points[64]));
   auto lps=s;shape(lps,Shape::LowPass);int diff=0;for(int i=0;i<64;++i)diff=std::max(diff,int(std::abs(lps.points[size_t(i)]-s.points[size_t(i)]*(1/(1+1/16.)))+.5));CHECK(diff<=1,"low-pass keeps a sine shape (fundamental 6% down) "<<diff);}
  // Harmonics.
  {auto s=stamp(Stamp::Sine,64);auto X=spectrum(s);CHECK(std::abs(std::abs(X[1])-127./128)<.01&&std::abs(X[2])<.01,"sine reads one bar at full scale");
   setHarmonic(X,3,.3);auto f=fromSpectrum(X,64);auto Y=spectrum(f);CHECK(std::abs(std::abs(Y[3])-.3)<.01&&std::abs(std::abs(Y[1])-127./128)<.01,"raise 3rd keeps the 1st");
   CHECK(std::abs(std::arg(Y[3])+1.5707963)<.05,"new partial in sine phase");
   auto sq=stamp(Stamp::Square,128);auto Q=spectrum(sq);double ph=std::arg(Q[5]);setHarmonic(Q,5,.05);auto g=spectrum(fromSpectrum(Q,128));CHECK(std::abs(std::arg(g[5])-ph)<.05,"edit keeps phase");
   setHarmonic(Q,1,0);auto h=spectrum(fromSpectrum(Q,128));CHECK(std::abs(h[1])<.01,"remove fundamental");CHECK(harmonicBars(32)==16&&harmonicBars(256)==32,"bar count");}
  std::cout<<"PASS DrawTools "<<passes<<" passed, "<<fails<<" failed\n";return fails;}
