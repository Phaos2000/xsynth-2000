// GPL-2.0-or-later. Focused normalized Shape compatibility and pulse mapping.
#include "Core.h"
#include <iostream>
#include <stdexcept>
namespace xs {struct DspValidationProbe {
  static float raw(float p,int k,float shape){return Engine::raw(p,k,shape);}
};}
void check(bool x,const char*s){if(!x)throw std::runtime_error(s);}
int main(){try{
  check(xs::oscillator::pulseDuty(0)==1.f/256,"low duty");
  check(xs::oscillator::pulseDuty(.5f)==.5f,"center duty");
  check(xs::oscillator::pulseDuty(1)==255.f/256,"high duty");
  for(int i=-1000;i<=2000;++i){float resolved=std::clamp(i/1000.f,0.f,1.f),duty=xs::oscillator::pulseDuty(resolved);
    check(duty>0&&duty<1,"modulation endpoint escaped");}
  for(float shape:{0.f,.5f,1.f}){
    auto s=xs::defaults();s[1]=s[3]=shape;auto bytes=xs::encode(s);xs::State restored;
    check(xs::decode(bytes.data(),bytes.size(),restored)&&restored==s,"state semantics changed");
    for(int clean:{0,1}){double sum=0,squares=0;float lo=2,hi=-2;
      for(int i=0;i<65536;++i){float p=(i%4096)/4096.f,y=xs::DspValidationProbe::raw(p,5,shape);
        if(clean)y=xs::oscillator::clean(p,1.f/4096,5,shape,y);
        check(std::isfinite(y),"nonfinite pulse");lo=std::min(lo,y);hi=std::max(hi,y);sum+=y;squares+=y*y;}
      double ac=std::sqrt(std::max(0.,squares/65536-std::pow(sum/65536,2)));
      check(ac>.05&&hi>lo,"endpoint constant/silent");
      std::cout<<"shape="<<shape<<" duty="<<xs::oscillator::pulseDuty(shape)<<" clean="<<clean<<" AC_RMS="<<ac<<'\n';
    }
    for(int expanded:{0,1})for(int clean:{0,1})for(int oscillator:{0,1}){
      xs::Engine e;e.state=xs::defaults();e.state[24+oscillator]=1;e.state[1+2*oscillator]=shape;e.state[7]=oscillator;
      e.state[xs::Engine1+oscillator]=clean;if(expanded)e.state[xs::VoiceMode]=1;e.reset(48000);e.note(36,true);
      double sum=0,sq=0;for(int n=0;n<48000;++n){float y=e.next();check(std::isfinite(y),"nonfinite synth");if(n>=24000){sum+=y;sq+=y*y;}}
      check(sq/24000-std::pow(sum/24000,2)>1e-8,"synth pulse endpoint silent");
    }
  }
  std::cout<<"PASS pulse mapping, both engines/VCOs/quality paths, endpoint AC, resolved modulation clamp, exact normalized state roundtrip\n";
  return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
