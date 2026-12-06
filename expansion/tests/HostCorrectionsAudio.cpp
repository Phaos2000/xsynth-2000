// GPL-2.0-or-later. Measurements and new auditions only; old fixtures remain frozen.
#include "Core.h"
#define xs prior_host
#include "pre-host-corrections/Core.h"
#undef xs
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <xmmintrin.h>
namespace xs {struct DspValidationProbe{static float raw(float p,int w,float s){return Engine::raw(p,w,s);}static float pre(const Engine&e){return e.preLimiterOutput;}static float compensation(int n){return Engine::stackCompensation(n);}static float filterPeak(const Engine&e){float peak=0;for(const auto&v:e.pool){for(float x:v.highFilter)peak=std::max(peak,std::abs(x));}return peak;}static unsigned faults(const Engine&e){return e.numericalFaults;}};}
namespace prior_host {struct DspValidationProbe{static float pre(const Engine&e){return e.preLimiterOutput;}};}
void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
struct Metric{double square=0,sum=0,peak=0;size_t count=0,clip=0;void add(double x){square+=x*x;sum+=x;peak=std::max(peak,std::abs(x));++count;clip+=std::abs(x)>1;}double rms()const{return std::sqrt(square/count);}};
void wave(const std::filesystem::path&p,const std::vector<float>&a){std::ofstream f(p,std::ios::binary);auto put=[&](uint32_t n,int bytes){for(int i=0;i<bytes;++i)f.put(char(n>>(i*8)));};f.write("RIFF",4);put(uint32_t(36+a.size()*3),4);f.write("WAVEfmt ",8);put(16,4);put(1,2);put(1,2);put(48000,4);put(144000,4);put(3,2);put(24,2);f.write("data",4);put(uint32_t(a.size()*3),4);for(float x:a){check(std::isfinite(x)&&std::abs(x)<1,"audition would clip");put(uint32_t(int32_t(std::llround(x*8388607.))),3);}}
template<class Engine,class State>void configure(Engine&e,const State&s){for(int i=0;i<xs::Count;++i)e.set(i,s[i]);e.reset(48000);}
int main(int argc,char**argv){try{check(argc==4,"root,out,preset required");_mm_setcsr(_mm_getcsr()|0x8040);std::filesystem::path root=argv[1],out=argv[2];const auto&bank=xs::table::factoryBank();prior_host::table::Bank oldBank((root/"artifacts/continuation-review/reader/prepared.p8rd").string().c_str());
 std::ofstream levels(out/"benchmarks/oscillator-levels-before.csv");levels<<"family,table_id,name,position,rms,peak,crest_db\n";
 for(int w:{0,1,2,4,5}){Metric m;for(int n=0;n<65536;++n)m.add(xs::DspValidationProbe::raw(n/65536.f,w,.5f));levels<<"ANALYTIC,"<<w<<",wave"<<w<<",0,"<<m.rms()<<','<<m.peak<<','<<20*std::log10(m.peak/m.rms())<<'\n';}
 for(const auto&t:bank.tables)for(float position:{0.f,.25f,.5f,.75f,1.f}){Metric m;for(int n=0;n<65536;++n)m.add(xs::table::read(t,n/65536.,position,xs::table::Sample::Linear,xs::table::Frame::Morph,130.81278/t.rootBin,48000));levels<<"ROM,"<<t.id<<','<<t.name.data()<<','<<position<<','<<m.rms()<<','<<m.peak<<','<<20*std::log10(m.peak/std::max(1e-20,m.rms()))<<'\n';}
 std::ofstream metrics(out/"benchmarks/unison-options.csv");metrics<<"sound,stack,policy,rms,peak,clip_samples\n";
 for(int sound=0;sound<4;++sound)for(int u=1;u<=3;++u){auto s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Voices]=1;s[xs::Unison]=u/3.;s[xs::Detune]=.6;s[23]=.18;s[21]=.8;s[7]=0;s[24]=(sound==0?0:sound==1?2:5)/5.;s[1]=sound==2?.3:.5;
  xs::Engine e;prior_host::Engine old;e.setAssets(&bank);old.setAssets(&oldBank);if(sound==3)s[xs::oscParam(0,0)]=.5,s[xs::oscParam(0,1)]=11/65535.,s[xs::oscParam(0,4)]=1,s[xs::oscParam(0,5)]=1,s[xs::oscParam(0,3)]=.5;configure(e,s);configure(old,s);e.note(48,true,.7);old.note(48,true,.7);std::vector<float>current,previous;current.reserve(192000);previous.reserve(192000);Metric m,prior;
  for(int n=0;n<192000;++n){e.next();old.next();float a=xs::DspValidationProbe::pre(e)/(sound==3?2.f:1.f),b=prior_host::DspValidationProbe::pre(old);m.add(a);prior.add(b);current.push_back(a);previous.push_back(b);}
  const char*names[]={"SINE","SAW","PULSE","ROM-HARMONIC"};std::string prefix=std::string(names[sound])+"_UNISON"+std::to_string(xs::UnisonCounts[u]);wave(out/"audio/unison"/(prefix+"_DYNAMIC.wav"),previous);wave(out/"audio/unison"/(prefix+"_STATIC.wav"),current);
  metrics<<names[sound]<<','<<xs::UnisonCounts[u]<<",DYNAMIC,"<<prior.rms()<<','<<prior.peak<<','<<prior.clip<<'\n';for(double scale:{1.,.85,.7071067811865475})metrics<<names[sound]<<','<<xs::UnisonCounts[u]<<",STATICx"<<scale<<','<<m.rms()*scale<<','<<m.peak*scale<<",0\n";
 }
 std::ifstream file(argv[3],std::ios::binary);std::vector<uint8_t>bytes{std::istreambuf_iterator<char>(file),{}};xs::State preset;xs::table::Document assets;check(xs::decodeDocument(bytes.data(),bytes.size(),preset,assets),"preset decode");xs::Engine exact;exact.setAssets(&bank,&assets);configure(exact,preset);std::array<Metric,3> measured;for(int n=0;n<480000;++n){int pitch=48+((n/12000)%4)*4;if(n%12000==0)exact.note(pitch,true,.7,n/12000);if(n%12000==9600)exact.note(pitch,false,0,n/12000);exact.next();float x=xs::DspValidationProbe::pre(exact);for(int i=0;i<3;++i)measured[i].add(x*(i==0?1:i==1?.85:.7071067811865475));}
 for(int i=0;i<3;++i)metrics<<"SUPPLIED-PRESET,8,STATICx"<<(i==0?1:i==1?.85:.7071067811865475)<<','<<measured[i].rms()<<','<<measured[i].peak<<','<<measured[i].clip<<'\n';
 std::cout<<"PASS raw analytic/35-ROM levels,24 unison auditions and supplied-preset static headroom options\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
