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
  std::cout<<"PASS DrawTools "<<passes<<" passed, "<<fails<<" failed\n";return fails;}
