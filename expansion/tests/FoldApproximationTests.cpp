// GPL-2.0-or-later. Differential gate against the immutable pre-optimization kernel.
// Built beside DistortionTests.cpp; do not edit performance-baseline/Distortion.h.
#include "Distortion.h"
#define distortion reference_distortion
#include "performance-baseline/Distortion.h"
#undef distortion
#include "Simd.h"
#include <cfenv>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace candidate=xs::distortion;
namespace reference=xs::reference_distortion;
namespace {
struct Round {const char*name; int fe; unsigned mx;};
constexpr Round rounds[]={
 {"nearest",FE_TONEAREST,_MM_ROUND_NEAREST},
 {"down",FE_DOWNWARD,_MM_ROUND_DOWN},
 {"up",FE_UPWARD,_MM_ROUND_UP},
 {"toward_zero",FE_TOWARDZERO,_MM_ROUND_TOWARD_ZERO}
};
struct RestoreRounding {
 int fe=std::fegetround();
 unsigned mx=_mm_getcsr();
 ~RestoreRounding(){std::fesetround(fe);_mm_setcsr(mx);}
};
void check(bool b,const char*why){if(!b)throw std::runtime_error(why);}
void setRound(const Round&r){
 check(std::fesetround(r.fe)==0,"could not set floating-point rounding");
 // Match host render FTZ/DAZ, keeping all unrelated MXCSR flags.
 _mm_setcsr(((_mm_getcsr()|0x8040u)&~_MM_ROUND_MASK)|r.mx);
 check((_mm_getcsr()&_MM_ROUND_MASK)==r.mx,"MXCSR rounding mismatch");
}
bool exact(double a,double b){return std::memcmp(&a,&b,sizeof(a))==0;}
// Released bounded approximation, with unconditional range reduction.
double previousFoldSin(double x){
 if(!(std::abs(x)<=2200.))return std::sin(x);
 const double q=x*0.31830988618379067154;
 const int n=_mm_cvttsd_si32(_mm_set_sd(q+std::copysign(.5,q)));
 const double r=(x-n*3.141592653589793116)-n*1.2246467991473532e-16,z=r*r,z2=z*z,z4=z2*z2;
 const double poly=(-1./6+z*(1./120))+z2*(-1./5040+z*(1./362880))+z4*((-1./39916800+z*(1./6227020800.))+z2*(-1./1307674368000.));
 const double v=r+r*z*poly;return n&1?-v:v;
}
bool expectCrtFold(const Round& round){
#if defined(_MSC_VER) && defined(_WIN32)
 (void)round;return true;
#else
 (void)round;return false;
#endif
}
void checkAngles(const Round& round,double& peak){
 struct Angle {double x,out;};
 std::vector<Angle> measured;
 const bool native=expectCrtFold(round);
 check(candidate::foldUsesCrtSine()==native,"wrong host rounding policy for fold sine");
 const bool checkPolynomial=!native||round.mx==_MM_ROUND_NEAREST;
 if(checkPolynomial)measured.reserve(250000);
 auto angle=[&](double x){
  double out=candidate::foldSin(x);
  check(std::isfinite(out),"nonfinite finite-angle sine");
  if(native){
   volatile double argument=x;
   const double ref=std::sin(argument);
   if(!exact(out,ref)){
    std::cerr<<std::setprecision(17)<<"round="<<round.name<<" angle="<<x<<" UCRT="<<ref<<" candidate="<<out<<'\n';
    throw std::runtime_error("Windows fold differs from the original UCRT sine");
   }
   if(!checkPolynomial)return;
   out=candidate::foldSin(x,false); // keep independent nearest-mode polynomial gate
  }
  const double previous=previousFoldSin(x);
  if(!exact(out,previous)){
   std::cerr<<std::setprecision(17)<<"round="<<round.name<<" angle="<<x<<" previous="<<previous<<" candidate="<<out<<'\n';
   throw std::runtime_error("small-angle shortcut changed the released bounded sine bits");
  }
  measured.push_back({x,out});
 };
 // A coarse full-domain sweep plus both sides of every nearest-integer
 // range-reduction boundary, including signed zeros and tiny normal inputs.
 for(int i=0;i<=200000;++i)angle(2200.*(2.*i/200000.-1.));
 for(int i=-16384;i<=16384;++i)angle(1.5*i/16384.);
 for(double x:{-1.5,1.5,-0.,0.,std::numeric_limits<double>::denorm_min(),-std::numeric_limits<double>::denorm_min()}){
  angle(x);angle(std::nextafter(x,2.));angle(std::nextafter(x,-2.));
 }
 for(int i=-701;i<=700;++i){
  double x=(i+.5)*reference::Pi;
  if(std::abs(x)>2200.)continue;
  angle(x);
  double a=x,b=x;
  for(int j=0;j<4;++j){
   a=std::nextafter(a,-std::numeric_limits<double>::infinity());
   b=std::nextafter(b,std::numeric_limits<double>::infinity());
   if(std::abs(a)<=2200.)angle(a);
   if(std::abs(b)<=2200.)angle(b);
  }
 }
 for(double x:{-2200.,2200.,0.,-0.,1.e-200,-1.e-200,1.e-9,-1.e-9})angle(x);
 // Outside the measured region delegate exactly to the old standard-library
 // path, notably avoiding undefined/out-of-range integer conversions.
 for(double x:{std::nextafter(2200.,3000.),std::nextafter(-2200.,-3000.),
               1.e6,-1.e6,1.e100,-1.e100,
               std::numeric_limits<double>::max(),-std::numeric_limits<double>::max()}){
  // Volatile prevents the compiler from folding away extreme libm calls.
  volatile double arg=x;
  check(exact(candidate::foldSin(arg),std::sin(arg)),"out-of-domain sine did not fall back exactly");
 }
 for(double x:{std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity(),
               std::numeric_limits<double>::quiet_NaN()})
  check(std::isnan(candidate::foldSin(x)),"nonfinite sine fallback");
 // Preserve the input and result from the host mode. On Windows, UCRT
 // sin(1.5) under downward rounding differs from its nearest result by
 // 1.31e-10, larger than the unchanged bound on mathematical sine error.
 // Switch once for the oracle, then restore both x87 and MXCSR before the
 // independent per-mode PCM comparison with the original kernel.
 if(!checkPolynomial)return;
 RestoreRounding restore;
 setRound(rounds[0]);
 for(const auto& sample:measured){
  const double ref=std::sin(sample.x),error=std::abs(ref-sample.out);
  peak=std::max(peak,error);
  if(error>8.e-12){
   std::cerr<<std::setprecision(17)<<"round="<<round.name<<" angle="<<sample.x<<" nearest sine="<<ref
            <<" candidate="<<sample.out<<" error="<<error<<'\n';
   throw std::runtime_error("bounded sine exceeded absolute error gate");
  }
 }

}
constexpr int frames=4096;
double mixedInput(int i,double rate){
 // Include alternating polarities, quiet samples, ordinary oscillator
 // levels, and inputs beyond the ±32 clamp used by the shaper.
 if(i%257==0)return (i&1)?40.:-40.;
 if(i%127==0)return (i&1)?32.:-32.;
 if((i%1024)>=960)return (i&1)?1.e-19:-1.e-19;
 double p=137.*i/rate,s=659.*i/rate;
 double saw=2.*(p-std::floor(p))-1.;
 double pulse=(s-std::floor(s))<.23?1.:-1.;
 return (i<1024?.5:i<2048?2.5:i<3072?31.:.001)*(.66*saw+.34*pulse);
}
struct Stats {double peak[3]{},anglePeak=0;uint64_t samples=0;};
void checkFoldNormalization(){
 for(double drive:{.000001,.03,.09,.091,.125,.76,1.,2.}){
  candidate::Configuration p;p.prepare(candidate::SineFold,drive,48000,candidate::NewLaw,candidate::Adaa,false);
  volatile double denominator=p.foldNorm; // retain the eager divide even at unity
  for(double x:{-2.,-.375,-.03125,-0.,0.,.03125,.375,2.}){
   const double oldRaw=candidate::foldSin(p.fold*x)/denominator;
   const double oldAdaa=candidate::foldAverage(p.fold,x,-.25)/denominator;
   candidate::History h;
   check(exact(candidate::shape(x,p,h),oldRaw),"Sine Fold raw normalization bits changed");
   check(exact(candidate::adaaValue(x,-.25,p),oldAdaa),"Sine Fold ADAA normalization bits changed");
   p.mode=candidate::FeedbackFold;h.previous=.125;h.previous2=-.25;
   const double oldFeedback=candidate::foldSin(p.fold*x+.5*drive*h.previous2)/denominator;
   check(exact(candidate::shape(x,p,h,2.),oldFeedback),"2x Feedback Fold normalization bits changed");
   p.mode=candidate::SineFold;
  }
 }
}
void checkLegalOversampledTail(){
 candidate::Configuration p;p.prepare(candidate::FeedbackFold,2.,48000,candidate::NewLaw,candidate::AdaaOversampled,false);
 candidate::History h;
 const auto& taps=candidate::halfband().interp;
 double between=0;
 for(size_t i=0;i<taps.size();++i){
  const double input=std::copysign(32.,taps[i]);
  between+=taps[i]*input;
  if(i+1<taps.size())candidate::oversampled(input,p,h);
 }
 // The final sign-aligned history is a legal clamped signal. The first
 // oversampling substep becomes previous2 after both substeps finish.
 const double angle=p.fold*between+.5*p.drive*h.previous2;
 check(angle>2200.,"legal oversampled fixture did not reach the libm tail");
 const double expected=candidate::zap(std::sin(angle)/p.foldNorm);
 candidate::oversampled(std::copysign(32.,taps.back()),p,h);
 check(exact(h.previous2,expected),"legal oversampled peak differs from the libm fallback");
}
void checkRound(const Round&r){
 setRound(r);checkFoldNormalization();checkLegalOversampledTail();
 Stats stats;
 checkAngles(r,stats.anglePeak);
 // Delay interpolation keeps exact arithmetic and wrap semantics independently
 // of the approved sine approximation, including all ring positions and host
 // rounding modes. The configuration bounds both delay lengths to [2,765].
 {candidate::History a;reference::History b;
  for(int j=0;j<768;++j)a.delay[j]=b.delay[j]=float((j%51-25)*.03);
  for(int pos=0;pos<768;++pos){a.position=b.position=pos;
   for(double delay:{2.,2.125,3.5,100.,100.875,383.25,764.75,765.})
    check(exact(candidate::delayed(a,delay),reference::delayed(b,delay)),"COMB ring interpolation changed");
  }
 }
 constexpr int modes[]={candidate::SineFold,candidate::FeedbackFold,candidate::Comb};
 // Two tight double-output envelopes; only Comb has float-backed delay state
 // which can turn sub-ULP kernel changes into small persistent differences.
 constexpr double limits[]={3.e-11,3.e-11,3.e-7};
 for(double rate:{44100.,48000.,96000.}){
  std::array<double,frames> signal{};
  for(int i=0;i<frames;++i)signal[i]=mixedInput(i,rate);
  for(int law:{candidate::LegacyLaw,candidate::NewLaw})
   for(int quality:{candidate::Raw,candidate::Adaa,candidate::AdaaOversampled}){
    candidate::Configuration off;off.prepare(candidate::Off,2.,rate,law,quality);
    candidate::History offHist;offHist.clear(candidate::Off);
    for(double x:signal)check(exact(candidate::process(x,off,offHist),x),"OFF not bit-exact");
    for(double x:{0.,-0.,std::numeric_limits<double>::max(),-std::numeric_limits<double>::max()})
     check(exact(candidate::process(x,off,offHist),x),"OFF lost extreme or signed-zero identity");
    for(int m=0;m<3;++m)
     for(double drive:{0.,.000001,.03,.5,1.,1.25,1.5,2.}){
      const int mode=modes[m];
      candidate::Configuration a;reference::Configuration b;
      a.prepare(mode,drive,rate,law,quality);b.prepare(mode,drive,rate,law,quality);
      candidate::History ah;reference::History bh;ah.clear(mode);bh.clear(mode);
      for(double x:signal){
       double av=candidate::process(x,a,ah),bv=reference::process(x,b,bh);
       check(std::isfinite(av)&&std::isfinite(bv),"nonfinite processed fold sample");
       if(drive==0.){
        check(exact(av,x)&&exact(bv,x),"zero-drive fold not bit-exact");
       }else{
        const double error=std::abs(av-bv);
        stats.peak[m]=std::max(stats.peak[m],error);
        if(error>limits[m]){
         std::cerr<<std::setprecision(17)<<"round="<<r.name<<" sr="<<rate<<" mode="<<mode
                  <<" law="<<law<<" quality="<<quality<<" drive="<<drive
                  <<" input="<<x<<" reference="<<bv<<" optimized="<<av<<" error="<<error<<'\n';
         throw std::runtime_error("fold differential exceeded per-mode gate");
        }
       }
       ++stats.samples;
      }
      // Check ring timing remains exact after every configuration's stream.
      check(ah.position==bh.position,"fold delay write position changed");
      check(ah.upPos==bh.upPos&&ah.downPos==bh.downPos,"fold oversampling clock changed");
     }
   }
 }
 std::cout<<std::scientific<<std::setprecision(5)<<"PASS fold "<<r.name;
 if(expectCrtFold(r))std::cout<<" exact UCRT sine";else std::cout<<" angles "<<stats.anglePeak;
 std::cout<<"; "<<stats.samples<<" kernel samples; peak errors sine="<<stats.peak[0]
          <<" feedback="<<stats.peak[1]<<" comb="<<stats.peak[2]<<'\n';
}
}
int main(int argc,char**argv){
 RestoreRounding restore;
 try{
  // CTest can call the four modes in distinct processes to exercise
  // calibration table initialization under each rounding mode. No argument
  // also runs all four modes for quick standalone use (nearest initializes).
  bool ran=false;
  for(const auto&r:rounds)if(argc==1||std::string(argv[1])==r.name){
   checkRound(r);ran=true;
  }
  check(ran&&argc<=2,"expected [nearest|down|up|toward_zero]");
  return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
}
