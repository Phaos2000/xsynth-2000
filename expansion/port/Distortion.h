// GPL-2.0-or-later. Original ten-mode 1x distortion, no oversampling/limiter.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include "Simd.h"
namespace xs::distortion {
inline constexpr double Pi=3.14159265358979323846;
enum Mode {Off,SoftClip,SineFold,Harmonic,RectifyDC,Sub,FeedbackFold,Comb,Wrap,Rate,Sculpt,ModeCount};
inline constexpr const char* Names[]={"OFF","SOFT CLIP","SINE FOLD","HARMONIC","RECTIFY DC","SUB","FEEDBACK FOLD","COMB","WRAP","RATE","SCULPT"};
inline double zap(double x){return std::abs(x)<1e-20?0:x;}
inline double blend(double a,double b,double m){return m==0?a:m==1?b:a+(b-a)*m;}
inline bool foldUsesCrtSine(){
#if defined(_MSC_VER) && defined(_WIN32)
 // UCRT's directed rounding can depart from its nearest sine by over 1e-10.
 // Use the original shaper in every mode for this Windows CPU experiment.
 return true; // Native A/B candidate: use original UCRT in every host rounding mode.
#else
 return false;
#endif
}
inline double foldSin(double x,bool useCrt=foldUsesCrtSine()){
 if(useCrt){volatile double argument=x;return std::sin(argument);}
 const double magnitude=std::abs(x);
 int n=0;
 double r=(x-0.)-0.; // Same signed-zero arithmetic as reduction with n=0.
 // For |x|<=1.5, |x/pi| + .5 < 1 in every MXCSR rounding mode.
 // Small ADAA differences and unamplified inputs need no integer conversion.
 if(!(magnitude<=1.5)){
  // A 200% NEW-law Feedback Fold can exceed 2200 after 2x interpolation
  // even with clamped input. Preserve the libm tail for those legal peaks.
  if(!(magnitude<=2200.))return std::sin(x);
  const double q=x*0.31830988618379067154;
  n=_mm_cvttsd_si32(_mm_set_sd(q+std::copysign(.5,q)));
  r=(x-n*3.141592653589793116)-n*1.2246467991473532e-16;
 }
 const double z=r*r,z2=z*z,z4=z2*z2;
 const double poly=(-1./6+z*(1./120))+z2*(-1./5040+z*(1./362880))+z4*((-1./39916800+z*(1./6227020800.))+z2*(-1./1307674368000.));
 const double s=r+r*z*poly;return n&1?-s:s;
}
struct History {
 double previous=0,phase=0,held=0,dcX=0,dcY=0;int position=0;bool armed=false,negative=false;
 // Audit appendix state: ADAA input history, SUB level follower/zero-crossing and
 // its 1 Hz DC remover, FEEDBACK FOLD second tap and the 2x oversampler state.
 double last=0,peak=0,subPrev=0,subDcX=0,subDcY=0,previous2=0;
 std::array<double,16> up{};std::array<double,32> down{};int upPos=0,downPos=0;
 std::array<float,768> delay{};
 void clear(int mode){previous=phase=held=dcX=dcY=0;position=0;armed=negative=false;
  last=peak=subPrev=subDcX=subDcY=previous2=0;up.fill(0);down.fill(0);upPos=downPos=0;if(mode==Comb)delay.fill(0);}
};
enum Law {LegacyLaw,NewLaw};
enum Quality {Raw,Adaa,AdaaOversampled};
inline bool adaaMode(int m){return m==SoftClip||m==SineFold||m==Harmonic||m==Wrap;}
inline bool oversampledMode(int m){return m==FeedbackFold||m==Comb;}
inline double levelGain(int mode,double drive);
struct Configuration {
 int mode=Off;double drive=0,pre=1,k=Pi*.5,hold=1,delay=100,dcPole=0,combPole=0;
 double preparedDrive=-1;int preparedMode=-1;double sr=0;
 int law=LegacyLaw,quality=Raw,preparedLaw=-1,preparedQuality=-1;
 double soft=0,softNorm=1,fold=0,foldNorm=1,level=1,subRelease=0,delay2=200,combPole2=0;
 void prepare(int m,double d,double fs,int l=LegacyLaw,int q=Raw,bool matchLevel=true){
  if(m==preparedMode&&d==preparedDrive&&fs==sr&&l==preparedLaw&&q==preparedQuality)return;
  if(fs!=sr){dcPole=std::exp(-2*Pi*5/fs);combPole=std::exp(-2*Pi/fs);delay=std::clamp(fs/(160*std::pow(15.,.5)),2.,765.);
   subRelease=std::exp(-1/(.2*fs));delay2=std::clamp(2*fs/(160*std::pow(15.,.5)),2.,765.);combPole2=std::exp(-2*Pi/(2*fs));}
  mode=m;drive=d;law=l;quality=q;
  if(m==SoftClip||m==Wrap)pre=std::pow(16.,d);
  if(m==RectifyDC||m==Sub)pre=d>1?std::pow(4.,d-1):1;
  if(m==SineFold||m==FeedbackFold)k=Pi*.5*(1+10*d);
  // RATE is defined at the 48 kHz validation rate: identical there, rate-independent elsewhere.
  if(m==Rate)hold=std::min(1.,std::pow(2.,-7*d)*(48000./fs));
  if(l==NewLaw){
   soft=pre-1;softNorm=std::sqrt(1+soft*soft);
   fold=5.5*Pi*d;foldNorm=std::sin(std::min(fold,Pi*.5));
   level=matchLevel?levelGain(m,d):1;
  }else level=1;
  sr=fs;preparedDrive=d;preparedMode=m;preparedLaw=l;preparedQuality=q;
 }
};
// Configuration bounds delay to [2,765]; exactly one ring wrap is sufficient.
inline double delayed(const History&s,double delay){double q=s.position-delay;if(q<0)q+=768;int a=int(q),b=a==767?0:a+1;return s.delay[a]+(s.delay[b]-s.delay[a])*(q-a);}
inline double sculpt(double x){
 constexpr double knots[]={0,.25,.65,1},values[]={0,.45,-.45,.7},slopes[]={3,0,0,0};
 double u=std::min(1.,std::abs(x));int i=u<.25?0:u<.65?1:2;double h=knots[i+1]-knots[i],t=(u-knots[i])/h;
 double y=(2*t*t*t-3*t*t+1)*values[i]+(t*t*t-2*t*t+t)*h*slopes[i]+(-2*t*t*t+3*t*t)*values[i+1]+(t*t*t-t*t)*h*slopes[i+1];
 return std::copysign(1.,x)*y;
}
// ---- Memoryless shapes, their ADAA (first-order antiderivative) averages ----
inline double wrapUnit(double z){return z-2*std::floor((z+1)/2);}
inline double harmonicCurve(double u){return 8*u*u*u*u*u-8*u*u*u+u;} // .5*T3+.5*T5
inline double harmonicIntegral(double u){double a=std::abs(u);if(a>1)return a-7./6;double u2=u*u;return (4./3)*u2*u2*u2-2*u2*u2+.5*u2;}
inline double sinc(double h,bool useCrt=foldUsesCrtSine()){return std::abs(h)<1e-4?1-h*h/6:foldSin(h,useCrt)/h;}
// Average of a sine fold over [x0,x]: sin(k*mid)*sinc(k*delta/2).
inline double foldAverage(double k,double x,double x0){
 const bool useCrt=foldUsesCrtSine(); // both sine evaluations share one host-mode read
 return foldSin(k*.5*(x+x0),useCrt)*sinc(k*.5*(x-x0),useCrt);
}
// Average of z/sqrt(1+z^2) at z=g*x: closed form with no cancellation.
inline double softAverage(double g,double x,double x0){return g*(x+x0)/(std::sqrt(1+g*g*x*x)+std::sqrt(1+g*g*x0*x0));}
inline double wrapAverage(double g,double x,double x0){
 double a=g*x,b=g*x0;
 if(std::floor((a+1)/2)==std::floor((b+1)/2))return .5*(wrapUnit(a)+wrapUnit(b));
 if(std::abs(a-b)<1e-9)return wrapUnit(.5*(a+b));
 double wa=wrapUnit(a),wb=wrapUnit(b);return .5*(wa*wa-wb*wb)/(a-b);
}
inline double harmonicAverage(double g,double x,double x0){
 double a=g*x,b=g*x0;if(std::abs(a-b)<1e-5)return harmonicCurve(std::clamp(.5*(a+b),-1.,1.));
 return (harmonicIntegral(a)-harmonicIntegral(b))/(a-b);
}
// Above the first fold, the prepared normalizer is generally exactly one.
// Preserve division for every other value, including host rounding variants.
inline double normalizedFold(double value,double norm){return norm==1.?value:value/norm;}
// Anti-aliased value of the complete memoryless transfer (including its internal dry term).
inline double adaaValue(double x,double x0,const Configuration&p){
 double d=p.drive,dry=.5*(x+x0);
 switch(p.mode){
 case SoftClip:return p.law==NewLaw?p.softNorm*(x+x0)/(std::sqrt(1+p.soft*p.soft*x*x)+std::sqrt(1+p.soft*p.soft*x0*x0)):dry+(softAverage(p.pre,x,x0)-dry)*d;
 case SineFold:return p.law==NewLaw?(p.fold<1e-9?dry:normalizedFold(foldAverage(p.fold,x,x0),p.foldNorm)):dry+(foldAverage(p.k,x,x0)-dry)*d;
 case Harmonic:return dry+(harmonicAverage(1+3*d,x,x0)-dry)*d;
 case Wrap:return p.law==NewLaw?wrapAverage(p.pre,x,x0):dry+(wrapAverage(p.pre,x,x0)-dry)*d;
 default:return x;
 }
}
// One shaper step for the given input. NEW law shapes satisfy y(x,0)=x, so Mix
// is the only dry/wet; LEGACY keeps the historical y + drive-weighted blend.
inline double shape(double x,const Configuration&p,History&s,double fsScale=1){
 double d=p.drive,y=x;
 switch(p.mode){
 case SoftClip:if(p.law==NewLaw)return p.softNorm*x/std::sqrt(1+p.soft*p.soft*x*x);{double z=x*p.pre;y=z/std::sqrt(1+z*z);break;}
 case SineFold:if(p.law==NewLaw)return p.fold<1e-9?x:normalizedFold(foldSin(p.fold*x),p.foldNorm);y=foldSin(p.k*x);break;
 case Harmonic:{double u=std::clamp(x*(1+3*d),-1.,1.);double t3=4*u*u*u-3*u,t5=16*std::pow(u,5)-20*u*u*u+5*u;y=.5*t3+.5*t5;break;}
 case RectifyDC:{double a=std::min(1.,2*d);y=d<.5?(1-a)*x+a*std::max(0.,x):(2-2*d)*std::max(0.,x)+(2*d-1)*std::abs(x);double q=y-s.dcX+p.dcPole*s.dcY;s.dcX=y;s.dcY=zap(q);y=q;if(p.law==NewLaw)return y;break;}
 case Sub:{
  // Level-relative hysteresis and true zero-crossing flips: quiet signals keep
  // dividing, flips land where the input crosses zero (no step), 1 Hz DC removal.
  double a=std::abs(x);s.peak=std::max(a,s.peak*p.subRelease);double h=std::max(1e-5,.015*s.peak);
  if(x< -h)s.armed=true;if(s.armed&&x>=0&&s.subPrev<0){s.negative=!s.negative;s.armed=false;}s.subPrev=x;
  double raw=(s.negative?-1:1)*a,pole=fsScale==1?p.combPole:p.combPole2;double q=(1+pole)*.5*(raw-s.subDcX)+pole*s.subDcY;s.subDcX=raw;s.subDcY=zap(q);y=q;break;}
 case FeedbackFold:{
  double feedback=fsScale==1?s.previous:s.previous2;
  if(p.law==NewLaw)y=p.fold<1e-9?x:normalizedFold(foldSin(p.fold*x+.5*d*feedback),p.foldNorm);else y=foldSin(p.k*x+.5*feedback);
  if(fsScale!=1)s.previous2=s.previous;s.previous=zap(y);if(p.law==NewLaw)return y;break;}
 case Comb:{double core=foldSin((1+5*d)*x+(.15+.65*d)*delayed(s,fsScale==1?p.delay:p.delay2));s.delay[s.position]=float(zap(core));if(++s.position==768)s.position=0;
  double pole=fsScale==1?p.combPole:p.combPole2;
  // Explicit COMB-only 1Hz core-output DC removal; raw feedback is unchanged.
  double q=(1+pole)*.5*(core-s.dcX)+pole*s.dcY;s.dcX=core;s.dcY=zap(q);y=q;break;}
 case Wrap:{double z=x*p.pre;y=z-2*std::floor((z+1)/2);if(p.law==NewLaw)return y;break;}
 case Rate:s.phase+=p.hold;if(s.phase>=1){s.phase-=1;s.held=x;}y=s.held;if(p.law==NewLaw)return y;break;
 case Sculpt:y=sculpt(x*(1+6*d));break;
 default:break;
 }
 return x+(y-x)*d;
}
// 2x path for the feedback modes (no ADAA inside a loop). Half-sample
// interpolator and decimator are symmetric windowed-sinc FIRs; their integer
// latency (OversampleLatency base samples) is matched on the dry path.
inline constexpr int OversampleLatency=13;
struct HalfbandTables {
 std::array<double,16> interp{};std::array<double,25> decim{};
 HalfbandTables(){
  // Half-sample interpolator: 16-tap Hann-windowed sinc centred between taps 7 and 8.
  double sum=0;for(int i=0;i<16;++i){double t=i-7.5,w=.5+.5*std::cos(Pi*t/8.);interp[i]=std::sin(Pi*t)/(Pi*t)*w;sum+=interp[i];}
  for(double&v:interp)v/=sum;
  // 2x-rate halfband lowpass (cutoff = base Nyquist), 25 taps, Blackman window, centre tap 12.
  sum=0;for(int i=0;i<25;++i){double t=i-12,w=.42+.5*std::cos(Pi*t/13.)+.08*std::cos(2*Pi*t/13.);decim[i]=(t==0?.5:std::sin(Pi*t*.5)/(Pi*t))*w;sum+=decim[i];}
  for(double&v:decim)v/=sum;
 }
};
inline const HalfbandTables& halfband(){static const HalfbandTables t;return t;}
// Latency: 7 base samples (aligned tap) + 12 2x samples (decimator centre) = 13 base samples.
inline double oversampled(double x,const Configuration&p,History&s){
 const auto&h=halfband();
 s.up[s.upPos]=x;s.upPos=(s.upPos+1)&15;
 auto tap=[&](int back){return s.up[(s.upPos-1-back+32)&15];};
 double between=0;for(int i=0;i<16;++i)between+=h.interp[i]*tap(15-i);
 auto push=[&](double v){s.down[s.downPos]=v;s.downPos=(s.downPos+1)&31;};
 push(shape(between,p,s,2));push(shape(tap(7),p,s,2)); // time order: n-7.5, then n-7
 double out=0;for(int i=0;i<25;++i)out+=h.decim[i]*s.down[(s.downPos-1-i+64)&31];
 return out;
}
inline double process(double input,const Configuration&p,History&s){
 if(!std::isfinite(input)){s.clear(p.mode);return 0;}
 if(p.mode==Off){s.last=input;return input;}
 double d=p.drive;
 if(d==0){if(p.mode==Comb){s.dcY=zap(-(1+p.combPole)*.5*s.dcX+p.combPole*s.dcY);s.dcX=0;}s.last=std::clamp(input,-32.,32.);return input;}
 double x=std::clamp(input,-32.,32.),out;
 if(p.quality!=Raw&&adaaMode(p.mode))out=adaaValue(x,s.last,p);
 else if(p.quality==AdaaOversampled&&oversampledMode(p.mode))out=oversampled(x,p,s);
 else out=shape(x,p,s);
 s.last=x;
 out*=p.level;
 if(!std::isfinite(out)){s.clear(p.mode);return 0;}return zap(out);
}
// Static NEW-law level match: attenuation-only gain per mode and drive,
// measured once from a -6 dBFS 187.5 Hz sine at 48 kHz (no signal-following, no pumping).
inline double levelGain(int mode,double drive){
 struct Table{std::array<std::array<double,33>,ModeCount> g{};
  Table(){for(int m=0;m<ModeCount;++m)for(int i=0;i<33;++i){
   Configuration c;c.prepare(m,i/32.,48000,NewLaw,Raw,false);History h{};h.clear(Comb);double in=0,out=0;
   for(int n=0;n<256*8;++n){double x=.5*std::sin(2*Pi*n/256.),y=process(x,c,h);if(n>=256*2){in+=x*x;out+=y*y;}}
   g[m][i]=out>in?std::sqrt(in/out):1;}}};
 static const Table table;
 if(mode<=Off||mode>=ModeCount)return 1;
 double t=std::clamp(drive,0.,1.)*32;int i=std::min(31,int(t));return table.g[mode][i]+(table.g[mode][i+1]-table.g[mode][i])*(t-i);
}
struct Ramp {
 double value=0,target=0,step=0;int remaining=0;
 void reset(double n){value=target=n;step=0;remaining=0;}
 void set(double n,int duration){if(n==target)return;target=n;remaining=std::max(1,duration);step=(target-value)/remaining;}
 double advance(){if(remaining){if(!--remaining)value=target;else value+=step;}return value;}
};
// Controls and coefficient preparation run once per ENGINE sample, not once
// per physical Unison member. Every member keeps independent signal history.
struct Control {
 Ramp drive,mix,placementGain,trim;Configuration config[2];
 int mode[2]={Off,Off},active=0,pending=Off,fadeRemaining=0,fadeTotal=1;
 int law[2]={LegacyLaw,LegacyLaw},quality[2]={Raw,Raw},pendingLaw=LegacyLaw,pendingQuality=Raw;
 int place=1,requestedPlace=1,placementPhase=0,rampSamples=240,fadeSamples=96;
 unsigned generation[2]={1,1};double sr=48000,weight=0,effectiveMix=0,requestedOutput=.5;
 static double trimGain(double n){return n==.5?1.:std::pow(10.,(n*24-12)/20);}
 void reset(double fs,int m,double d,double wet,int location,int l=LegacyLaw,int q=Raw,double output=.5){
  sr=fs;rampSamples=std::max(1,int(fs*.005));fadeSamples=std::max(2,int(fs*.002));
  mode[0]=mode[1]=pending=m;law[0]=law[1]=pendingLaw=l;quality[0]=quality[1]=pendingQuality=q;active=0;fadeRemaining=0;fadeTotal=1;generation[0]=generation[1]=1;
  place=requestedPlace=location;placementPhase=0;placementGain.reset(1);drive.reset(d);mix.reset(wet);requestedOutput=output;trim.reset(trimGain(output));weight=0;effectiveMix=wet;
  for(int i=0;i<2;++i){config[i]=Configuration{};config[i].prepare(m,d,fs,l,q);}
 }
 void requestLevels(double d,double wet,double output){
  drive.set(d,rampSamples);mix.set(wet,rampSamples);
  if(output!=requestedOutput){requestedOutput=output;trim.set(trimGain(output),rampSamples);}
 }
 void requestMode(int m,int location,int l,int q){pending=m;pendingLaw=l;pendingQuality=q;requestedPlace=location;}
 void request(int m,double d,double wet,int location,int l=LegacyLaw,int q=Raw,double output=.5){
  requestMode(m,location,l,q);requestLevels(d,wet,output);
 }
 void advance(){
  const bool movingDrive=drive.remaining!=0;
  double d=drive.advance();mix.advance();trim.advance();
  if(placementPhase==0&&requestedPlace!=place){placementPhase=1;placementGain.set(0,rampSamples);}
  placementGain.advance();
  if(placementPhase==1&&!placementGain.remaining){place=requestedPlace;for(auto&g:generation)if(!++g)++g;placementPhase=2;placementGain.set(1,rampSamples);}
  else if(placementPhase==2&&!placementGain.remaining)placementPhase=0;
  // Mode, law and quality changes share the bounded 2 ms equal-sum crossfade.
  const bool beginFade=!fadeRemaining&&(pending!=mode[active]||pendingLaw!=law[active]||pendingQuality!=quality[active]);
  if(beginFade){int next=1-active;mode[next]=pending;law[next]=pendingLaw;quality[next]=pendingQuality;if(!++generation[next])++generation[next];fadeRemaining=fadeTotal=fadeSamples;}
  weight=fadeRemaining?double(fadeTotal-fadeRemaining+1)/fadeTotal:0;
  // Reset prepares both banks. The idle bank first becomes audible on the
  // leading sample of a crossfade, so it needs no drive tracking beforehand.
  auto prepareBank=[&](int i){config[i].prepare(mode[i],d,sr,law[i],quality[i]);};
  if(movingDrive)prepareBank(active);
  if(beginFade||(movingDrive&&fadeRemaining))prepareBank(1-active);
  effectiveMix=mix.value*placementGain.value;
 }
 // Called once after all primary/topology/retirement members for this frame.
 void finish(){if(fadeRemaining&&!--fadeRemaining)active=1-active;}
 bool live()const{return mode[active]!=Off||fadeRemaining!=0||pending!=Off;}
 // Dry-path latency matching for the active setup: 0, half a sample (ADAA) or the 2x latency.
 int dryAlignment()const{int m=mode[active],q=quality[active];return q!=Raw&&adaaMode(m)?1:q==AdaaOversampled&&oversampledMode(m)?2:0;}
};
struct VoiceState {
 History history[2];unsigned generation[2]{};
 // Dry alignment state: first-order Thiran half-sample allpass and an integer delay line.
 double thiranX=0,thiranY=0;std::array<double,16> dry{};int dryPos=0;
 void clear(){generation[0]=generation[1]=0;thiranX=thiranY=0;dry.fill(0);dryPos=0;}
 double sample(double input,const Control&c){
  auto one=[&](int i){if(generation[i]!=c.generation[i]){history[i].clear(c.mode[i]);generation[i]=c.generation[i];}return process(input,c.config[i],history[i]);};
  double wet=one(c.active);if(c.fadeRemaining)wet=blend(wet,one(1-c.active),c.weight);
  if(c.trim.value!=1)wet*=c.trim.value;
  int alignment=c.dryAlignment();double dryValue=input;
  if(alignment){
   double half=(1./3)*input+thiranX-(1./3)*thiranY;thiranX=input;thiranY=zap(half);
   dry[dryPos]=input;dryPos=(dryPos+1)&15;
   dryValue=alignment==1?half:dry[(dryPos-1-OversampleLatency+32)&15];
  }else{thiranX=thiranY=input;dry[dryPos]=input;dryPos=(dryPos+1)&15;}
  return blend(dryValue,wet,c.effectiveMix);
 }
};
template<size_t N>struct Storage {
 std::unique_ptr<std::array<VoiceState,N>> data=std::make_unique<std::array<VoiceState,N>>();
 Storage()=default;
 Storage(const Storage&other):data(std::make_unique<std::array<VoiceState,N>>(*other.data)){}
 Storage&operator=(const Storage&other){if(this!=&other)*data=*other.data;return *this;}
 auto&operator*(){return *data;}const auto&operator*()const{return *data;}
};
}
