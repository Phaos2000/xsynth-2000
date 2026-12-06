// GPL-2.0-or-later. Original isolated research; ordinals are private lab indices.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
namespace v2 {
constexpr double Pi=3.14159265358979323846;
enum Mode {Soft,Sat,Hard,Wave,Wrap,Rate,Rotate,Noise,Bitcrush,Difference,Sine,Asym,Window,
 Harmonic,Even,Polynomial,Rectify,RectifyDC,Sub,FeedbackFold,HighFeedback,FeedbackShape,
 Comb,CombFF,SelfRing,DelayedRing,ZeroWarp,PhaseTransfer,Ripple,Sculpt,Slew,AsymSlew,
 CurvedSlew,Memory,Map,Xor,Count};
inline constexpr const char*Names[]={"SOFT_CLIP","SATURATE","HARD_CLIP","WAVEFOLD","WRAP","RATE","ROTATE","NOISE_AM","BITCRUSH","DIFFERENCE","SINE_FOLD","ASYM_FOLD","WINDOW_FOLD","HARMONIC","HARMONIC_EVEN","POLY_MORPH","RECTIFY_RAW","RECTIFY_DC","SUB","FEEDBACK_FOLD","HIGH_FEEDBACK_FOLD","FEEDBACK_SHAPER","COMB","COMB_FF","SELF_RING","DELAYED_RING","ZERO_WARP","PHASE_TRANSFER","RIPPLE","SCULPT","SLEW","ASYM_SLEW","CURVED_SLEW","MEMORY","BOUNDED_MAP","XOR"};
struct State {
 double previous=0,last=0,memory=0,phase=0,held=0,dcX=0,dcY=0;
 int position=0;bool armed=false,negative=false;uint32_t random=0x31415926;
 std::array<float,768> delay{};
};
struct Config {
 double fs=48000,d=.5,c=.5,pre=4,k=1,feedback=.5,delay=100,step=.001,decay=.99,dc=.999,hold=1,levels=256;
 int shift=1;
 explicit Config(double sr=48000,double drive=.5,double character=.5):fs(sr),d(std::clamp(drive,0.,1.)),c(std::clamp(character,0.,1.)){
  pre=std::pow(16.,d);k=Pi*.5*(1+10*d);feedback=.15+.7*c;
  delay=std::clamp(fs/(160*std::pow(15.,c)),2.,765.);
  step=2000*std::pow(.01,d)/fs;decay=std::exp(-2*Pi*20/fs);dc=std::exp(-2*Pi*5/fs);
  hold=std::pow(2.,-7*d);levels=std::pow(2.,15-13*d);shift=std::clamp(int(std::round(1+11*d)),1,12);
 }
};
inline double zap(double x){return std::abs(x)<1e-20?0:x;}
inline double soft(double x){return x/std::sqrt(1+x*x);}
inline double fold(double x){double t=std::fmod(x+1,4);if(t<0)t+=4;return t<=2?t-1:3-t;}
inline double noise(State&s){uint32_t x=s.random;x^=x<<13;x^=x>>17;x^=x<<5;s.random=x;return x/4294967295.*2-1;}
inline double delayed(const State&s,double delay){double q=s.position-delay;while(q<0)q+=768;int a=int(q),b=(a+1)%768;return s.delay[a]+(s.delay[b]-s.delay[a])*(q-a);}
inline void push(State&s,double x){s.delay[s.position]=float(zap(x));if(++s.position==768)s.position=0;}
inline double sculpt(double x){
 constexpr double knots[]={0,.25,.65,1},values[]={0,.45,-.45,.7},slopes[]={3,0,0,0};
 double u=std::min(1.,std::abs(x));int i=u<.25?0:u<.65?1:2;double h=knots[i+1]-knots[i],t=(u-knots[i])/h;
 double y=(2*t*t*t-3*t*t+1)*values[i]+(t*t*t-2*t*t+t)*h*slopes[i]+(-2*t*t*t+3*t*t)*values[i+1]+(t*t*t-t*t)*h*slopes[i+1];
 return std::copysign(1.,x)*y;
}
inline double sample(int mode,double input,const Config&p,State&s){
 if(!std::isfinite(input)){s=State{};return 0;}
 if(p.d==0)return input; // Exact neutral, including tiny input; no wet/dry reordering.
 double x=std::clamp(input,-32.,32.),z=x*p.pre,y=x,d=p.d,c=p.c;
 switch(mode){
 case Soft:y=soft(z);break;
 case Sat:y=std::tanh(z);break;
 case Hard:y=std::clamp(z,-1.,1.);break;
 case Wave:y=fold(z);break;
 case Wrap:y=z-2*std::floor((z+1)/2);break;
 case Rate:s.phase+=p.hold;if(s.phase>=1){s.phase-=1;s.held=x;}y=s.held;break;
 case Rotate:case Xor:{int shift=p.shift;uint16_t bits=uint16_t(int32_t(std::round(std::clamp(x,-1.,1.)*32767))&65535);uint16_t v=mode==Rotate?uint16_t((uint32_t(bits)<<shift)|(bits>>(16-shift))):uint16_t(bits^((1u<<shift)-1));y=(v<32768?int(v):int(v)-65536)/32768.;break;}
 case Noise:y=x*(1+2*d*noise(s));break;
 case Bitcrush:y=std::round(x*p.levels)/p.levels;break;
 case Difference:y=std::tanh((x-s.last)*p.pre);break;
 case Sine:y=std::sin(p.k*x);break;
 case Asym:{double a=.15+.55*c;y=std::sin(p.k*(x+a*x*x)/(1+a));break;}
 case Window:{double u=std::clamp(x*(1+7*d),-3.,3.);double w=std::exp(-std::pow((std::abs(u)-(.3+.5*c))/.42,4));y=soft(u)+.7*w*std::sin(2*Pi*u);break;}
 case Harmonic:case Even:{double u=std::clamp(x*(1+3*d),-1.,1.);double t2=2*u*u-1,t3=4*u*u*u-3*u,t4=8*u*u*u*u-8*u*u+1,t5=16*std::pow(u,5)-20*u*u*u+5*u;y=mode==Harmonic?(1-c)*t3+c*t5:(1-c)*(t2+1)*.5+c*(t4-1)*.5;break;}
 case Polynomial:{double u=soft(x*(1+6*d));y=2*((1-c)*u*u*u+c*std::pow(u,5));break;}
 case Rectify:case RectifyDC:{double a=std::min(1.,2*d);y=d<.5?(1-a)*x+a*std::max(0.,x):(2-2*d)*std::max(0.,x)+(2*d-1)*std::abs(x);if(mode==RectifyDC){double q=y-s.dcX+p.dc*s.dcY;s.dcX=y;s.dcY=zap(q);y=q;}break;}
 case Sub:if(x<-.015)s.armed=true;if(s.armed&&x>.015){s.negative=!s.negative;s.armed=false;}y=(s.negative?-1:1)*std::abs(x);break;
 case FeedbackFold:case HighFeedback:{double a=mode==HighFeedback?.5+1.25*d:p.feedback;y=std::sin(p.k*x+a*s.previous);s.previous=zap(y);break;}
 case FeedbackShape:y=std::tanh((1+5*d)*x+p.feedback*s.previous);s.previous=zap(y);break;
 case Comb:{double q=delayed(s,p.delay);y=std::sin((1+5*d)*x+(.15+.65*d)*q);push(s,y);break;}
 case CombFF:{double q=delayed(s,p.delay);y=std::sin((1+5*d)*(x+.7*d*q));push(s,x);break;}
 case SelfRing:y=2*x*x;break;
 case DelayedRing:{double q=delayed(s,std::max(2.,p.fs*.00035));y=2*x*q;push(s,x);break;}
 case ZeroWarp:{double width=.08+.45*c;y=x-2.4*d*x*std::exp(-x*x/(width*width));break;}
 case PhaseTransfer:{double u=std::clamp(x*(1+4*d),-1.,1.),a=std::asin(u);y=std::sin(a+(.25+1.6*c)*d*std::sin(2*a));break;}
 case Ripple:{double u=std::clamp(x,-1.,1.);y=u+.35*d*(1-u*u)*std::sin(Pi*(2+10*c)*u);break;}
 case Sculpt:y=sculpt(x*(1+6*d));break;
 case Slew:case AsymSlew:case CurvedSlew:{double delta=x-s.previous,up=p.step,down=p.step;if(mode==AsymSlew){up*=.5;down*=1.5;}double q=mode==CurvedSlew?p.step*std::tanh(delta/p.step):std::clamp(delta,-down,up);s.previous=zap(s.previous+q);y=s.previous;break;}
 case Memory:s.memory=zap(p.decay*s.memory+(1-p.decay)*std::tanh((x-s.last)*p.fs*.002));y=std::tanh((1+5*d)*x+.7*d*s.memory);break;
 case Map:y=std::sin((1+5*d)*x+(1.2+2.2*d)*s.previous);s.previous=zap(y);break;
 }
 if(mode==Difference||mode==Memory)s.last=zap(x);double out=x+(y-x)*d;
 if(!std::isfinite(out)){s=State{};return 0;}
 return zap(out);
}
inline int stateBytes(int mode){switch(mode){case Comb:case CombFF:case DelayedRing:return 768*4+8;case RectifyDC:return 16;case Sub:return 2;case Rate:return 24;case Rotate:case Xor:return 0;case Noise:return 4;case Difference:return 8;case Memory:return 16;case FeedbackFold:case HighFeedback:case FeedbackShape:case Slew:case AsymSlew:case CurvedSlew:case Map:return 8;default:return 0;}}
inline bool stateless(int m){return stateBytes(m)==0;}
inline bool finite(const State&s){for(double x:{s.previous,s.last,s.memory,s.phase,s.held,s.dcX,s.dcY})if(!std::isfinite(x)||std::fpclassify(x)==FP_SUBNORMAL)return false;for(float x:s.delay)if(!std::isfinite(x)||std::fpclassify(x)==FP_SUBNORMAL)return false;return true;}
}
