#include "WaveBake.h"
#include "NewInstanceDefaults.h"
#include <chrono>
#include <iostream>
using namespace xs;using namespace xs::table;
static int fails=0,passes=0;
#define CHECK(c,m) do{if(c)++passes;else{++fails;std::cerr<<"FAIL "<<__LINE__<<": "<<m<<"\n";}}while(0)
int main(){
  auto s=newInstanceState();Document users;BakeOptions o;o.frames=16;o.seconds=1.5;
  auto t0=std::chrono::steady_clock::now();auto b=bakePatch(s,users,o);double sec=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  std::cout<<b.bakeNote<<" | "<<b.details<<" | peak "<<b.outputPeakDb<<" dB | "<<sec<<" s\n";
  CHECK(b.frames==16&&b.length==2048,"shape");
  double c=1200*std::log2(b.medianHz/130.8128);CHECK(std::abs(std::remainder(c,1200))<50,"init patch pitch is a C: "<<b.medianHz);
  float pk=0;for(float v:b.samples)pk=std::max(pk,std::abs(v));CHECK(pk>.01f&&pk<=1.f,"level "<<pk);
  CHECK(sec<10,"bake time "<<sec);
  // COMPARE: the table matches the live render (low log-spectral distance); a brighter wave too.
  std::cout<<"COMPARE init: mean "<<b.meanDifferenceDb<<" dB, worst "<<b.worstDifferenceDb<<" dB at frame "<<b.worstFrame+1<<"\n";
  CHECK(b.differenceDb.size()==16&&b.meanDifferenceDb<1.5&&b.worstDifferenceDb<3,"bake matches live "<<b.meanDifferenceDb);
  {auto bright=s;bright[24]=.4;auto w=bakePatch(bright,users,o);std::cout<<"COMPARE saw-ish: mean "<<w.meanDifferenceDb<<" worst "<<w.worstDifferenceDb<<"\n";CHECK(w.meanDifferenceDb<1.5,"bright bake matches live");
   // A doctored table reads as different: zero the upper half of frame 5's harmonics and recompare.
   auto d=w;std::vector<convert::Complex>X(d.samples.begin()+5*2048,d.samples.begin()+6*2048);convert::fft(X,false);for(int k=6;k<2048-5;++k)X[size_t(k)]=0;convert::fft(X,true);for(int i=0;i<2048;++i)d.samples[size_t(5*2048+i)]=float(X[size_t(i)].real());
   auto mono=renderPatch(bright,users,o.note,o.velocity,o.seconds,o.rate,o.capture,{});bake::compare(d,mono,o.rate);
   CHECK(d.worstFrame==5&&d.worstDifferenceDb>10,"doctored frame flagged "<<d.worstFrame<<" "<<d.worstDifferenceDb);}
  // FREEZE: a saw through a filter wobbled by a fast LFO. Frozen frames repeat cleanly and still differ from each other.
  {auto w=s;w[24]=.4;w[21]=.25;w[22]=.5;w[4]=1;w[6]=.8;BakeOptions q=o;q.frames=8;q.seconds=1;q.freeze=true;
   auto fz=bakePatch(w,users,q);std::cout<<"FREEZE: "<<fz.details<<"\n";
   CHECK(fz.frames==8&&fz.roughFrames==0,"frozen frames repeat cleanly "<<fz.roughFrames);
   double lo=1;for(int f=1;f<8;++f){double ab=0,aa=0,bb=0;for(int i=0;i<2048;++i){double x=fz.samples[size_t((f-1)*2048+i)],y=fz.samples[size_t(f*2048+i)];ab+=x*y;aa+=x*x;bb+=y*y;}lo=std::min(lo,ab/std::sqrt(aa*bb));}
   CHECK(lo<.995,"frozen frames follow the LFO (they differ) "<<lo);
   auto plain=w;plain[4]=0;plain[6]=0;auto still=bakePatch(plain,users,q);BakeOptions c=q;c.freeze=false;auto cont=bakePatch(plain,users,c);
   double ab=0,aa=0,bb=0;for(int i=0;i<2048;++i){double x=still.samples[size_t(3*2048+i)],y=cont.samples[size_t(3*2048+i)];ab+=x*y;aa+=x*x;bb+=y*y;}CHECK(ab/std::sqrt(aa*bb)>.99,"without modulation FREEZE matches the continuous bake "<<ab/std::sqrt(aa*bb));}
  // ADAPTIVE FRAMES: a still patch collapses to a few frames; the LFO wobble keeps more, all with a valid map.
  {BakeOptions q=o;q.frames=64;q.seconds=1;q.adaptive=true;auto still=bakePatch(s,users,q);std::cout<<"ADAPTIVE still: "<<still.details<<"\n";
   CHECK(still.frames<=8&&validPositions(still.positions,still.frames),"still patch adapts to few frames "<<still.frames);
   auto w=s;w[24]=.4;w[21]=.25;w[22]=.5;w[4]=1;w[6]=.8;auto moving=bakePatch(w,users,q);std::cout<<"ADAPTIVE wobble: "<<moving.details<<"\n";
   CHECK(moving.frames>still.frames&&moving.frames<=64&&validPositions(moving.positions,moving.frames)&&moving.differenceDb.size()==size_t(moving.frames),"wobble keeps more frames "<<moving.frames);
   auto table=prepareUser(moving.samples,moving.length,moving.frames,"ADAPT",48000,0,moving.positions);CHECK(table->playback.positions.size()==size_t(moving.frames),"adaptive bake prepares");}
  // A different note changes the detected pitch by the interval.
  o.note=60;auto h=bakePatch(s,users,o);double iv=1200*std::log2(h.medianHz/b.medianHz);CHECK(std::abs(iv-1200)<10,"octave up "<<iv);
  // Errors.
  bool threw=false;o.note=10;try{bakePatch(s,users,o);}catch(const std::runtime_error&){threw=true;}CHECK(threw,"note range");
  std::atomic<bool>cancel{true};ResynthControl ctl;ctl.cancel=&cancel;o.note=48;threw=false;try{bakePatch(s,users,o,ctl);}catch(const std::runtime_error&e){threw=std::string(e.what())=="Cancelled";}CHECK(threw,"cancel");
  for(bool freeze:{false,true}){
    BakeOptions q=o;q.freeze=freeze;cancel=true;threw=false;
    try{bakePatch(s,users,q,ctl);}catch(const std::runtime_error&e){threw=std::string(e.what())=="Cancelled";}
    CHECK(threw,"pre-cancelled bake, freeze="<<freeze);
    cancel=false;q.automate=[&](Engine&,double t){if(t>=.01)cancel=true;};threw=false;
    try{bakePatch(s,users,q,ctl);}catch(const std::runtime_error&e){threw=std::string(e.what())=="Cancelled";}
    CHECK(threw,"mid-render cancelled bake, freeze="<<freeze);}
  std::cout<<passes<<" passed, "<<fails<<" failed\n";return fails?1:0;}
