#include "WaveAnalyze.h"
#include <cstdio>
#include <random>
using namespace xs::table;
static std::mt19937 rng(7);
static double U(){return std::uniform_real_distribution<double>(0,1)(rng);}
static const double TAU=6.283185307179586;
// one cycle with given harmonic amplitudes/phases
static void cycle(std::vector<float>&out,int L,const std::vector<double>&amp,const std::vector<double>&ph,double dc=0){
  for(int i=0;i<L;++i){double v=dc;for(size_t k=0;k<amp.size();++k)v+=amp[k]*std::sin(TAU*(k+1)*i/L+ph[k]);out.push_back(float(v*.5));}
}
static std::vector<float> saw(int L,int reps=1){std::vector<float>o;std::vector<double>a,p;for(int k=1;k<=std::min(60,L/2-1);++k){a.push_back(1./k);p.push_back(0);}for(int r=0;r<reps;++r)cycle(o,L,a,p);return o;}
// smoothly evolving table: harmonic amplitudes interpolate between two random sets
static std::vector<float> evolving(int L,int F,double dc=0,bool randomPhase=true){
  int H=std::min(40,L/2-1);std::vector<double>a0(H),a1(H),ph(H);for(int k=0;k<H;++k){a0[k]=U()/(k+1);a1[k]=U()/(k+1);ph[k]=randomPhase?U()*TAU:0;}
  std::vector<float>o;for(int f=0;f<F;++f){double t=F>1?double(f)/(F-1):0;std::vector<double>a(H);for(int k=0;k<H;++k)a[k]=a0[k]+(a1[k]-a0[k])*t;cycle(o,L,a,ph,dc);}return o;
}
static std::vector<float> noise(size_t n){std::vector<float>o(n);for(auto&v:o)v=float(U()*2-1)*.5f;return o;}
static std::vector<float> hardsync(int L,int F){std::vector<float>o;for(int f=0;f<F;++f){double ratio=1+3.*f/F;for(int i=0;i<L;++i){double p=std::fmod(ratio*i/L,1.);o.push_back(float(p*2-1)*.5f);}}return o;}
static std::vector<float> recording(size_t n,double hz,double sr=48000){std::vector<float>o(n);double ph=0;for(size_t i=0;i<n;++i){double f=hz*(1+.01*std::sin(TAU*5*i/sr));ph+=f/sr;double v=0;for(int k=1;k<=20;++k)v+=std::sin(TAU*k*ph)/k;o[i]=float(v*.3);}return o;}
static std::vector<float> independent(int L,int F){std::vector<float>o;int H=std::min(40,L/2-1);for(int f=0;f<F;++f){std::vector<double>a(H),ph(H);for(int k=0;k<H;++k){a[k]=U()/(k+1);ph[k]=U()*TAU;}cycle(o,L,a,ph);}return o;}
static std::vector<float> weakFundamental(int L,int F){std::vector<float>o;int H=std::min(30,L/2-1);std::vector<double>ph(H);for(auto&p:ph)p=U()*TAU;for(int f=0;f<F;++f){std::vector<double>a(H);a[0]=.1;for(int k=1;k<H;++k)a[k]=(k%2?1.:.2)*(.5+.5*U())/(k+1);cycle(o,L,a,ph);}return o;}
static const char*kind(LayoutKind k){return k==LayoutKind::SingleCycle?"single":k==LayoutKind::Wavetable?"table":"recorded";}
static const char*conf(Confidence c){return c==Confidence::Certain?"certain":c==Confidence::High?"high":"medium";}
int fails=0;
static void expect(const char*name,const std::vector<float>&x,LayoutKind k,int L,int hint=0,bool usable=true){
  auto r=analyzeLayout(x,hint);bool ok=r.usable==usable&&(!usable||(r.kind==k&&(L==0||r.length==L)));
  std::printf("%s %-34s -> %-8s L=%-5d F=%-4d %-7s %s",ok?"PASS":"FAIL",name,kind(r.kind),r.length,r.frames,conf(r.confidence),r.basis.c_str());if(!r.alternatives.empty()){std::printf(" | alt:");for(int a:r.alternatives)std::printf(" %d",a);}std::printf("\n");fails+=!ok;
}
int main(){
  expect("AKWF-style saw 600",saw(600),LayoutKind::SingleCycle,600);
  expect("saw 2048",saw(2048),LayoutKind::SingleCycle,2048);
  expect("saw 4096",saw(4096),LayoutKind::SingleCycle,4096);
  expect("4 repeats of 512 saw",saw(512,4),LayoutKind::SingleCycle,512);
  expect("random single 1000 (no wrap)",evolving(1000,1),LayoutKind::SingleCycle,1000);
  expect("table 2048x64",evolving(2048,64),LayoutKind::Wavetable,2048);
  expect("table 2048x3",evolving(2048,3),LayoutKind::Wavetable,2048);
  expect("table 1024x32",evolving(1024,32),LayoutKind::Wavetable,1024);
  expect("table 1024x32 dc .5",evolving(1024,32,.5),LayoutKind::Wavetable,1024);
  expect("table 256x64 (WaveEdit)",evolving(256,64),LayoutKind::Wavetable,256);
  expect("table 128x64 (PPG-style)",evolving(128,64),LayoutKind::Wavetable,128);
  expect("AKWF bank 600x10",evolving(600,10),LayoutKind::Wavetable,600);
  expect("table 2048x300 (reduce)",evolving(2048,300),LayoutKind::Wavetable,2048);
  expect("zero-phase table 2048x16",evolving(2048,16,0,false),LayoutKind::Wavetable,2048);
  expect("hard-sync table 2048x32",hardsync(2048,32),LayoutKind::Wavetable,2048);
  expect("noise table 2048x16",noise(2048*16),LayoutKind::Wavetable,2048);
  expect("recording 110 Hz, 100003",recording(100003,110),LayoutKind::Recorded,0);
  expect("recording 220 Hz, 96000",recording(96000,220),LayoutKind::Recorded,0);
  expect("independent frames 2048x32",independent(2048,32),LayoutKind::Wavetable,2048);
  expect("independent frames 1024x32",independent(1024,32),LayoutKind::Wavetable,1024);
  expect("independent 256x16 (4096, ambiguous)",independent(256,16),LayoutKind::SingleCycle,4096);
  expect("weak H1 (-20 dB) 2048x16",weakFundamental(2048,16),LayoutKind::Wavetable,2048);
  expect("weak H1 (-20 dB) 1024x16",weakFundamental(1024,16),LayoutKind::Wavetable,1024);
  expect("recording 110 Hz, 2048x40 long",recording(2048*40,110),LayoutKind::Recorded,0);
  expect("recording 187.5 Hz (period 256)",recording(256*200,187.5),LayoutKind::Wavetable,256);
  {// Sung note with vibrato at 44.1 kHz: the file length is a multiple of 294,
   // close to the 300-sample period. Must not be taken for a 294-sample table.
   const double R=44100,T=6.283185307179586;size_t n=size_t(R*1.6);std::vector<float>v(n);double ph=0;
   for(size_t i=0;i<n;++i){double t=i/R,f=146.83*std::exp2(.35/12*std::sin(T*5.5*t)),y=0;for(int k=1;k*f<16000;++k)y+=std::sin(T*k*ph)*(.15/k+std::exp(-std::pow((k*f-700)/400,2)));v[i]=float(.1*y);ph+=f/R;ph-=std::floor(ph);}
   expect("sung note with vibrato, 70560 = 240x294",v,LayoutKind::Recorded,0);}
  expect("clm hint 2048",evolving(2048,8),LayoutKind::Wavetable,2048,2048);
  expect("bad hint 3000 ignored",evolving(2048,8),LayoutKind::Wavetable,2048,3000);
  expect("silent",std::vector<float>(4096,0.f),LayoutKind::Recorded,0,0,false);
  expect("too short",std::vector<float>(8,.1f),LayoutKind::Recorded,0,0,false);
  std::printf("%d failure(s)\n",fails);return fails!=0;
}
