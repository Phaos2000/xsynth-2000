// GPL-2.0-or-later. Noise residue table: level of the noise between harmonics, harmonics left out.
#include "WaveNoise.h"
#include <cmath>
#include <iostream>
using namespace xs::table;
static int fails=0,passes=0;
#define CHECK(c,m) do{if(c)++passes;else{++fails;std::cerr<<"FAIL "<<__LINE__<<": "<<m<<"\n";}}while(0)
int main(){
  const double pi=3.14159265358979323846,rate=48000,sigma=.02;std::mt19937 g(7);std::normal_distribution<double>n(0,sigma);
  std::vector<float>x(size_t(2*rate));for(size_t i=0;i<x.size();++i)x[i]=float(.5*std::sin(2*pi*220*i/rate)+.25*std::sin(2*pi*440*i/rate)+n(g));
  ResynthOptions o;o.frames=8;o.length=2048;auto r=noiseTable(x,rate,o);
  CHECK(r.frames==8&&r.length==2048,"shape");
  double expect=10*std::log10(sigma*sigma);CHECK(std::abs(r.meanLevelDb-expect)<2.5,"noise power "<<r.meanLevelDb<<" vs "<<expect<<" dB");
  // The harmonics stay out: partial 1 and 2 of the noise cycle are near the noise level, far below the tones.
  std::vector<convert::Complex>X(r.samples.begin(),r.samples.begin()+2048);convert::fft(X,false);
  double a1=2*std::abs(X[1])/2048/r.gain,a2=2*std::abs(X[2])/2048/r.gain;CHECK(a1<.05&&a2<.05,"harmonics excluded "<<a1<<" "<<a2);
  // A pure tone leaves (almost) nothing.
  std::vector<float>tone(static_cast<size_t>(rate));for(size_t i=0;i<tone.size();++i)tone[i]=float(.5*std::sin(2*pi*220*i/rate));
  auto q=noiseTable(tone,rate,o);CHECK(q.meanLevelDb<expect-30,"pure tone has no residue "<<q.meanLevelDb);
  std::cout<<"PASS NoiseTable "<<passes<<" passed, "<<fails<<" failed | noise "<<r.meanLevelDb<<" dB (expect "<<expect<<"), tone residue "<<q.meanLevelDb<<" dB\n";return fails;}
