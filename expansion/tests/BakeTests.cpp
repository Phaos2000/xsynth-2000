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
  // A different note changes the detected pitch by the interval.
  o.note=60;auto h=bakePatch(s,users,o);double iv=1200*std::log2(h.medianHz/b.medianHz);CHECK(std::abs(iv-1200)<10,"octave up "<<iv);
  // Errors.
  bool threw=false;o.note=10;try{bakePatch(s,users,o);}catch(const std::runtime_error&){threw=true;}CHECK(threw,"note range");
  std::atomic<bool>cancel{true};ResynthControl ctl;ctl.cancel=&cancel;o.note=48;threw=false;try{bakePatch(s,users,o,ctl);}catch(const std::runtime_error&e){threw=std::string(e.what())=="Cancelled";}CHECK(threw,"cancel");
  std::cout<<passes<<" passed, "<<fails<<" failed\n";return fails?1:0;}
