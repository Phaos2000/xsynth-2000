// Mutation phase 2: the quality guard rejects duds, keeps good candidates, is reproducible and fast.
#include "MutateGuard.h"
#include "NewInstanceDefaults.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <random>
using namespace xs;using namespace xs::mutate;
static int fails=0,passes=0;
#define CHECK(c,m) do{if(c)++passes;else{++fails;std::cerr<<"FAIL "<<__LINE__<<": "<<m<<"\n";}}while(0)
static std::vector<float> tone(double hz,double amp,double offset,size_t n=96000){std::vector<float>x(n);for(size_t i=0;i<n;++i)x[i]=float(offset+amp*std::sin(6.283185307179586*hz*i/48000));return x;}
int main(){
  const double rate=48000,hold=1.5;Guard g;
  auto init=newInstanceState();init[24]=1;init[21]=.6; // a saw through an open-ish filter
  table::Document users;RenderSpec spec;
  const auto srcAudio=render(init,users,spec);const Features src=measure(srcAudio,rate,hold);
  CHECK(src.valid&&src.rmsDb>-40&&src.peakDb<0,"factory init renders: rms "<<src.rmsDb<<" peak "<<src.peakDb);
  // Synthetic duds.
  CHECK(judge(measure(tone(220,1e-5,0),rate,hold),src,g,Mode::Mutate)==Silent,"silence");
  CHECK(judge(measure(tone(220,1.4,0),rate,hold),src,g,Mode::Mutate)==Clipping,"clipping");
  CHECK(judge(measure(tone(220,.2,.2),rate,hold),src,g,Mode::Mutate)==DcOffset,"DC");
  {std::mt19937 r(5);std::normal_distribution<float>n(0,.1f);std::vector<float>x(96000);for(auto&v:x)v=n(r);auto f=measure(x,rate,hold);
   auto why=judge(f,src,g,Mode::Mutate);CHECK(why==NoiseOnly||why==Harsh,"white noise rejected (flatness "<<f.flatness<<", high "<<f.high<<")");}
  CHECK(judge(src,src,g,Mode::Mutate)==TooClose,"the source itself is too close");
  CHECK(judge(src,src,g,Mode::Random)==Accepted,"RANDOM has no too-close rule");
  // A silent patch fails to render and is rejected, not thrown.
  {auto quiet=init;quiet[23]=0;auto f=measure(render(quiet,users,spec),rate,hold);CHECK(judge(f,src,g,Mode::Mutate)==RenderFailed||judge(f,src,g,Mode::Mutate)==Silent,"volume 0 rejected");}
  // Distance: a real change is far from nothing.
  {auto dark=init;dark[21]=.25;auto f=measure(render(dark,users,spec),rate,hold);double d=distance(f,src);CHECK(d>.1&&d<5,"closing the filter moves the distance: "<<d);CHECK(distance(src,src)==0,"distance to itself");}
  // generate(): 7 candidates within budget, reproducible, no NaN, locks hold.
  GenerateSpec gs;gs.options.seed=42;gs.options.strength=.5;gs.seconds=30; // generous here; timing measured below
  auto t0=std::chrono::steady_clock::now();auto a=generate(init,users,gs);double secs=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  std::cout<<"MUTATE: kept "<<a.kept.size()<<", "<<a.summary()<<", "<<secs<<" s\n";
  CHECK(a.kept.size()==7,"7 candidates kept");
  auto b=generate(init,users,gs);bool same=a.kept.size()==b.kept.size();for(size_t i=0;same&&i<a.kept.size();++i)same=a.kept[i].state==b.kept[i].state&&a.kept[i].seed==b.kept[i].seed;
  CHECK(same,"same seed, same candidates");
  bool finite=true,kept=true;for(auto&c:a.kept){for(double v:c.state)finite&=std::isfinite(v);for(float v:c.thumb)finite&=std::isfinite(v);kept&=c.state[0]==init[0]&&c.state[23]==init[23];finite&=std::isfinite(c.distance);}
  CHECK(finite,"no NaN in candidates");CHECK(kept,"pitch and volume always kept");
  for(auto&c:a.kept)CHECK(c.reason==Accepted&&c.distance>=limits(Strict::Mid).close,"kept candidates passed the guard");
  {GenerateSpec n=gs;n.mode=Mode::Nearby;auto r=generate(init,users,n);std::cout<<"NEARBY: kept "<<r.kept.size()<<", "<<r.summary()<<"\n";for(auto&c:r.kept)CHECK(c.distance<=g.nearbyBand,"nearby stays inside the band");}
  {GenerateSpec l=gs;l.options.locks=1u<<Vcf;auto r=generate(init,users,l);bool vcf=true;for(auto&c:r.kept)vcf&=c.state[21]==init[21]&&c.state[22]==init[22];CHECK(vcf,"VCF lock holds through generate");}
  {auto partner=init;partner[24]=.4;partner[21]=.3;partner[22]=.5;GenerateSpec br=gs;br.mode=Mode::Breed;br.partner=&partner;auto r=generate(init,users,br);std::cout<<"BREED: kept "<<r.kept.size()<<", "<<r.summary()<<"\n";CHECK(!r.kept.empty(),"breed keeps some");}
  {std::atomic<bool> cancel{true};GenerateSpec stopped=gs;stopped.cancel=&cancel;auto r=generate(init,users,stopped);
   int rejected=0;for(int n:r.rejected)rejected+=n;CHECK(r.cancelled&&r.tried==0&&rejected==0&&r.kept.empty(),"cancel is not a failed candidate");}
  // Soak: 200 random candidates, nothing non-finite.
  {int bad=0;for(int k=0;k<200;++k){Options o;o.seed=1000+k;o.strength=1;o.keepVoicing=false;o.keepControls=false;auto s=xs::mutate::mutate(init,o);for(double v:s)bad+=!std::isfinite(v)||v<0||v>1;}CHECK(bad==0,"soak: states in range");}
  // Budget: 7 candidates on the default 3 s budget (cloud machine; reported, checked loosely).
  {GenerateSpec t=gs;t.seconds=3;auto t1=std::chrono::steady_clock::now();auto r=generate(init,users,t);double s=std::chrono::duration<double>(std::chrono::steady_clock::now()-t1).count();
   std::cout<<"budget run: kept "<<r.kept.size()<<" of "<<r.tried<<" in "<<s<<" s"<<(r.timedOut?" (timed out)":"")<<"\n";CHECK(s<6,"respects the time budget");}
  std::cout<<passes<<" passed, "<<fails<<" failed\n";return fails?1:0;
}
