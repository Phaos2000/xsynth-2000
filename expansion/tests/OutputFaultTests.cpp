// GPL-2.0-or-later. Host-independent DC output and numerical fault recovery.
#include "Core.h"
#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>
namespace xs {
struct DspValidationProbe {
  static std::array<float,3> inject(Engine& e, std::array<float,3> v) {
    e.preLimiterOutput=v[0]; e.preOutputLeft=v[1]; e.preOutputRight=v[2];
    float mono=e.finishOutput();
    return {mono,e.outputLeft(),e.outputRight()};
  }
  static unsigned faults(const Engine& e) { return e.numericalFaults; }
};
}
using namespace xs;
using Sample=std::array<float,3>;
void require(bool pass,const char* message) {
  if(!pass) throw std::runtime_error(message);
}
int main() {
  try {
    size_t checks=0;
    for(double rate:{44100.,48000.,96000.}) {
      Engine e; e.reset(rate);
      float pole=float(std::exp(-2*3.14159265358979*5/rate));
      Sample x{},y{};
      // Exact comparison with the approved 5 Hz filter on ordinary finite inputs.
      for(int n=0;n<16384;++n) {
        Sample input{float(4*std::sin(n*.017)),float(3*std::cos(n*.043)),float(-5*std::sin(n*.071))};
        if(n>=8192)input={0,0,0};
        for(int c=0;c<3;++c) {
          float next=input[c]-x[c]+pole*y[c];
          x[c]=input[c];
          if(input[c]==0&&std::abs(next)<1e-7f)next=0;
          y[c]=next;
        }
        require(DspValidationProbe::inject(e,input)==y,"Finite output changed");
        ++checks;
      }
      require(DspValidationProbe::faults(e)==0,"Finite signal counted as a fault");
      const float maximum=std::numeric_limits<float>::max();
      for(int channel=0;channel<3;++channel) for(float bad:{
          std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),
          std::numeric_limits<float>::quiet_NaN()}) {
        e.reset(rate);
        require(DspValidationProbe::inject(e,{maximum,-maximum,2})==Sample{maximum,-maximum,2},"Finite peak transformed");
        Sample fault{1,2,3};fault[channel]=bad;
        require(DspValidationProbe::inject(e,fault)==Sample{},"Nonfinite fault escaped");
        require(DspValidationProbe::faults(e)==1,"Fault counted incorrectly");
        require(DspValidationProbe::inject(e,{2,-3,4})==Sample{2,-3,4},"Fault poisoned subsequent frame");
        checks+=4;
      }
      // Opposite finite extremes overflow intermediate float arithmetic in the DC filter.
      e.reset(rate);
      require(DspValidationProbe::inject(e,{maximum,-maximum,2})==Sample{maximum,-maximum,2},"Finite peak transformed");
      require(DspValidationProbe::inject(e,{-maximum,maximum,3})==Sample{},"DC arithmetic overflow escaped");
      require(DspValidationProbe::faults(e)==1,"Overflow counted incorrectly");
      require(DspValidationProbe::inject(e,{2,-3,4})==Sample{2,-3,4},"Overflow poisoned subsequent frame");
      checks+=4;
    }
    std::cout<<checks<<" exact finite-filter and fault-recovery checks passed\n";
    return 0;
  } catch(const std::exception& e) {
    std::cerr<<"FAIL "<<e.what()<<'\n';return 1;
  }
}
