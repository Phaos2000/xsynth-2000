// GPL-2.0-or-later. Isolated W18 sample-peak prototypes, never linked by plugin.
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <fstream>
#include <iostream>
#include <vector>
#include <stdexcept>
#include <string>
#include "CpuAuditAffinity.h"
struct PreviewLimiter {
 std::array<float,2048> left{},right{};std::array<double,2048> target{},slope{};int delay=0,write=0;double ceiling=1,recovery=0,gain=1;
 PreviewLimiter(int sr,double ms,double release,double db):delay(int(std::round(sr*ms/1000))),ceiling(std::pow(10.,db/20)),recovery(release>0?std::exp(-1/(sr*release*.001)):0){if(delay>=2048)throw std::runtime_error("Prototype delay bound");target.fill(1);}
 void sample(float l,float r,float&ol,float&orr){
  left[write]=l;right[write]=r;double peak=std::max(std::abs(l),std::abs(r));target[write]=peak>ceiling?ceiling/peak:1;slope[write]=delay?(1-target[write])/delay:0;int oldest=write+1;if(oldest>delay)oldest=0;
  double attack=1;int at=oldest;
  // A future-peak constraint ramps from unity at the lookahead boundary to
  // its required gain when that peak reaches the output. Including j=0
  // guarantees the delayed current sample cannot exceed the sample ceiling.
  for(int j=0;j<=delay;++j){double limit=target[at]+slope[at]*j;attack=std::min(attack,limit);if(++at>delay)at=0;}
  gain=std::min(attack,1-(1-gain)*recovery);ol=float(double(left[oldest])*gain);orr=float(double(right[oldest])*gain);write=oldest;
 }
};
int main(int argc,char**argv){try{
 if(argc!=7)throw std::runtime_error("input float-stereo, output prefix, rate, delay ms, recovery ms, ceiling dB");cpuAudit::pin();
 int sr=std::stoi(argv[3]);double ms=std::stod(argv[4]),release=std::stod(argv[5]),db=std::stod(argv[6]);
 std::ifstream input(argv[1],std::ios::binary|std::ios::ate);if(!input)throw std::runtime_error("Input file");auto bytes=input.tellg();input.seekg(0);if(size_t(bytes)%8)throw std::runtime_error("Stereo frame geometry");
 std::vector<float>x(size_t(bytes)/4);input.read(reinterpret_cast<char*>(x.data()),bytes);int n=int(x.size()/2);PreviewLimiter limiter(sr,ms,release,db);int total=n+limiter.delay;std::vector<float>y(size_t(total)*2);
 ULONG64 c0=0,c1=0;QueryThreadCycleTime(GetCurrentThread(),&c0);auto start=std::chrono::steady_clock::now();
 for(int i=0;i<total;++i)limiter.sample(i<n?x[i*2]:0,i<n?x[i*2+1]:0,y[i*2],y[i*2+1]);
 double ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count();QueryThreadCycleTime(GetCurrentThread(),&c1);
 double peak=0,square=0,stereoError=0;for(int i=0;i<total;++i){float l=y[i*2],r=y[i*2+1];if(!std::isfinite(l)||!std::isfinite(r))throw std::runtime_error("Nonfinite limiter");peak=std::max({peak,double(std::abs(l)),double(std::abs(r))});square+=double(l)*l+double(r)*r;
  if(i>=limiter.delay){int k=i-limiter.delay;double cross=double(l)*x[k*2+1]-double(r)*x[k*2];stereoError=std::max(stereoError,std::abs(cross)/(1+std::max(std::abs(x[k*2]),std::abs(x[k*2+1]))));}}
 if(peak>limiter.ceiling+1e-7||stereoError>1e-5)throw std::runtime_error("Sample ceiling/stereo linkage");
 // Real sample wrapper partitioning, including delay flush. No block-local
 // reset or process-length-dependent detector/recovery calculation is legal.
 for(int block:{1,64,128}){PreviewLimiter check(sr,ms,release,db);for(int at=0;at<std::min(total,8192);at+=block)for(int i=at;i<std::min({at+block,total,8192});++i){float l,r;check.sample(i<n?x[i*2]:0,i<n?x[i*2+1]:0,l,r);if(l!=y[i*2]||r!=y[i*2+1])throw std::runtime_error("Block partition mismatch");}}
 PreviewLimiter quiet(sr,ms,release,db);std::vector<float>past(4800);for(int i=0;i<4800;++i){float in=float(.1*std::sin(i*.13)),l,r;past[i]=in;quiet.sample(in,-in,l,r);float expected=i>=quiet.delay?past[i-quiet.delay]:0;if(l!=expected||r!=-expected)throw std::runtime_error("Below-ceiling transparency");}
 std::ofstream raw(std::string(argv[2])+".f32",std::ios::binary);raw.write(reinterpret_cast<const char*>(y.data()),y.size()*4);
 std::ofstream csv(std::string(argv[2])+".csv");csv<<"rate,delay_samples,recovery_ms,ceiling_db,frames,peak,rms,stereo_error,ns_per_frame,cycles_per_frame,memory_bytes\n";
 csv.precision(12);csv<<sr<<','<<limiter.delay<<','<<release<<','<<db<<','<<total<<','<<peak<<','<<std::sqrt(square/(2*total))<<','<<stereoError<<','<<ns/total<<','<<double(c1-c0)/total<<','<<sizeof(PreviewLimiter)<<'\n';
 return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
