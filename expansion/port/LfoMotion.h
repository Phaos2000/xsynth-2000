// GPL-2.0-or-later. Global, allocation-free LFO output envelope and phase warp.
#pragma once
#include <algorithm>
#include <cstdint>
namespace xs::lfoMotion {
struct Settings {double delay=0,fade=0,skew=.5,start=0;int cycles=0;bool enabled=false,sync=false;double beatStep=0;};
struct Runtime {uint64_t age=0;double travel=0,beatAge=0;bool onset=false,fired=false;};
inline float warp(float phase,double skew){
 if(skew==.5)return phase;
 double breakpoint=.02+.96*skew,p=phase;
 return float(std::clamp(p<breakpoint?.5*p/breakpoint:.5+.5*(p-breakpoint)/(1-breakpoint),0.,1.));
}
inline float gain(const Settings&s,const Runtime&r){
 if(!s.delay&&!s.fade)return 1;
 double age=s.sync?r.beatAge:double(r.age);
 if(!r.onset||age+1.e-12<s.delay)return 0;
 return s.fade?float(std::clamp((age-s.delay)/s.fade,0.,1.)):1;
}
}
