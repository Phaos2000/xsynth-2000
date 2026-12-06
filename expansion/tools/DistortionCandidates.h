// GPL-2.0-or-later. Original isolated W19 definitions, not production modes/IDs.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace distortionLab {
inline constexpr const char* Names[]={"SATURATE","TUBE","DIODE","SOFT_CLIP","HARD_CLIP","ASYM_CLIP","RECTIFY","SINEFOLD","WAVEFOLD","WRAP","MODULO","CHEBYSHEV","RIPPLE","SIGNED_POWER","CUBIC","STAIR","BITCRUSH","DITHER_CRUSH","RATE","DELTA_QUANTIZE","SLEW_EDGE","XOR","AND","OR","ROTATE","SHIFT","BIT_FLIP","NIBBLE_SWAP","XOR_FEEDBACK","ERROR","INTEGER_MODULO","NOISE_MIX","NOISE_AM","NOISE_RING","NOISE_GATE","QUANT_NOISE","ZERO_EDGE","DIFFERENCE","HISTORY_AM"};
inline constexpr int Count=sizeof(Names)/sizeof(*Names);
struct State {uint32_t seed=0x31415926;uint16_t historyBits=0;double previous=0,held=0,phase=0,integrator=0;};
inline double noise(State&s){uint32_t x=s.seed;x^=x<<13;x^=x>>17;x^=x<<5;s.seed=x;return (double(x)/4294967295.)*2-1;}
inline uint16_t pcm(double x){return uint16_t(int32_t(std::round(std::clamp(x,-1.,1.)*32767))&65535);}
inline double signedPcm(uint16_t x){int32_t v=x<32768?x:int32_t(x)-65536;return v/32768.;}
inline double fold(double x){double t=std::fmod(x+1,4);if(t<0)t+=4;return t<=2?t-1:3-t;}
inline double sample(int mode,double x,double d,State&s){
 if(d<=0){s.previous=x;return x;}d=std::clamp(d,0.,1.);double pre=std::pow(16.,d),z=x*pre,y=x;
 // Fixed-width two's-complement operations use unsigned shifts/wrap only.
 int shift=std::clamp(int(std::round(1+11*d)),1,12);uint16_t bits=pcm(x),mask=uint16_t((uint32_t(1)<<shift)-1);
 switch(mode){
 case 0:y=std::tanh(z);break;
 case 1:y=std::tanh(z+.35)-std::tanh(.35);break;
 case 2:y=(1-std::exp(-std::abs(z)))*std::copysign(1.,z);break;
 case 3:y=z/std::sqrt(1+z*z);break;
 case 4:y=std::clamp(z,-1.,1.);break;
 case 5:y=std::clamp(z,-.35,1.);break;
 case 6:y=2*std::abs(x);break;
 case 7:y=std::sin(z*1.5707963267948966);break;
 case 8:y=fold(z);break;
 case 9:y=z-2*std::floor((z+1)/2);break;
 case 10:y=std::fmod(z,1.);break;
 case 11:{double q=std::tanh(x);y=(1-d)*q+d*(4*q*q*q-3*q);break;}
 case 12:y=std::tanh(z)+.3*std::sin(z*(2+12*d));break;
 case 13:y=std::copysign(std::pow(std::abs(x),1/(1+4*d)),x);break;
 case 14:{double q=std::clamp(z,-1.5,1.5);y=q-q*q*q/3;break;}
 case 15:{double steps=std::pow(2.,8-6*d);y=std::floor(x*steps)/steps;break;}
 case 16:{double steps=std::pow(2.,15-13*d);y=std::round(x*steps)/steps;break;}
 case 17:{double steps=std::pow(2.,15-13*d);double rnd=(noise(s)+noise(s))*.5;y=std::round(x*steps+rnd)/steps;break;}
 case 18:s.phase+=std::pow(2.,-7*d);if(s.phase>=1){s.phase-=1;s.held=x;}y=s.held;break;
 case 19:{double steps=std::pow(2.,10-8*d);s.integrator+=std::round((x-s.integrator)*steps)/steps;y=s.integrator;break;}
 case 20:{double step=.2*std::pow(.01,d);s.held+=std::clamp(x-s.held,-step,step);y=s.held;break;}
 case 21:y=signedPcm(uint16_t(bits^uint16_t(0x1111u*shift)));break;
 case 22:y=signedPcm(uint16_t(bits&uint16_t(~mask)));break;
 case 23:y=signedPcm(uint16_t(bits|mask));break;
 case 24:y=signedPcm(uint16_t((uint32_t(bits)<<shift)|(uint32_t(bits)>>(16-shift))));break;
 case 25:y=signedPcm(uint16_t(uint32_t(bits)<<shift));break;
 case 26:y=signedPcm(uint16_t(bits^(uint32_t(1)<<shift)));break;
 case 27:y=signedPcm(uint16_t((bits&0xff00)|((bits&15)<<4)|((bits>>4)&15)));break;
 case 28:s.historyBits=uint16_t(bits^(s.historyBits>>1));y=signedPcm(s.historyBits);break;
 case 29:y=signedPcm(uint16_t(uint32_t(bits)*uint32_t(bits^0x5a5a)));break;
 case 30:{int modulus=std::max(32,int(32768*(1-.95*d)));int signedBits=bits<32768?bits:int(bits)-65536;y=double(signedBits%modulus)/32768.;break;}
 case 31:y=x+noise(s)*.35*d;break;
 case 32:y=x*(1+noise(s)*d);break;
 case 33:y=x*noise(s);break;
 case 34:y=std::abs(noise(s))>.5*d?x:0;break;
 case 35:y=x*(1+std::round(noise(s)*4)/4*d);break;
 case 36:y=(x>=0)!=(s.previous>=0)?std::copysign(std::min(1.,std::abs(x-s.previous)*pre),x):x*.4;break;
 case 37:y=std::tanh((x-s.previous)*pre);break;
 case 38:{double old=s.held;s.held=.97*s.held+.03*std::abs(x);y=x*(1+8*d*old);break;}
 }
 s.previous=x;double out=x+(y-x)*d;return std::isfinite(out)?out:0;
}
}
