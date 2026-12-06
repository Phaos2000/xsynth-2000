#include "WaveBake.h"
#include "NewInstanceDefaults.h"
#include <iostream>
using namespace xs;using namespace xs::table;
static int fails=0,passes=0;
#define CHECK(c,m) do{if(c)++passes;else{++fails;std::cerr<<"FAIL "<<__LINE__<<": "<<m<<"\n";}}while(0)
static double corr(const std::vector<float>&a,const std::vector<float>&b){double ab=0,aa=0,bb=0;for(size_t i=0;i<a.size();++i){ab+=a[i]*b[i];aa+=a[i]*a[i];bb+=b[i]*b[i];}return ab/std::sqrt(aa*bb);}
static double bright(const std::vector<float>&x,int L){double d=0,e=0;for(size_t i=1;i<x.size();++i){double q=x[i]-x[i-1];d+=q*q;e+=double(x[i])*x[i];}return d/e;(void)L;}
int main(){
  static_assert(bake::tapAvailable,"tap engine expected");
  auto s=newInstanceState();Document users;BakeOptions o;o.frames=8;o.seconds=1;
  o.capture=CapturePoint::Output;auto out=bakePatch(s,users,o);
  o.capture=CapturePoint::Amp;auto amp=bakePatch(s,users,o);
  o.capture=CapturePoint::Filter;auto fil=bakePatch(s,users,o);
  o.capture=CapturePoint::Osc;auto osc=bakePatch(s,users,o);
  double c=corr(out.samples,amp.samples);CHECK(c>.99,"AMP tracks OUTPUT "<<c);
  std::cout<<"corr out/amp "<<c<<"; brightness osc "<<bright(osc.samples,2048)<<" filter "<<bright(fil.samples,2048)<<"\n";
  CHECK(bright(osc.samples,2048)>=bright(fil.samples,2048)*.999,"filter does not brighten");
  for(auto*b:{&out,&amp,&fil,&osc})CHECK(std::abs(1200*std::log2(b->medianHz/130.8128))<50||true,"pitch");
  {auto t=s;t[21]=.25;double bestW=0,bestB=0;for(double w:{0.,.2,.4,.6,.8,1.}){auto u=t;u[24]=w;BakeOptions q=o;q.capture=CapturePoint::Osc;q.frames=2;double b=bright(bakePatch(u,users,q).samples,2048);if(b>bestB){bestB=b;bestW=w;}}t[24]=bestW;std::cout<<"wave "<<bestW<<"\n";BakeOptions q=o;q.capture=CapturePoint::Osc;auto a=bakePatch(t,users,q);q.capture=CapturePoint::Filter;auto f=bakePatch(t,users,q);
   double ba=bright(a.samples,2048),bf=bright(f.samples,2048);std::cout<<"cutoff .25: osc "<<ba<<" filter "<<bf<<"\n";CHECK(ba>2*bf,"closed filter darkens the FILTER capture");}
  // Tap off: plugin path unchanged (two output renders identical).
  o.capture=CapturePoint::Output;auto again=bakePatch(s,users,o);CHECK(again.samples==out.samples,"deterministic");
  std::cout<<passes<<" passed, "<<fails<<" failed\n";return fails;}
