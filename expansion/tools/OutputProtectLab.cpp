// GPL-2.0-or-later. Causal core measurement and invariance checks.
#include "OutputProtect.h"
#include "CpuAuditAffinity.h"
#include <fstream>
#include <vector>
#include <iostream>
#include <chrono>
#include <stdexcept>
#include <memory>
#include <string>
int main(int argc,char**argv){try{
 if(argc!=8)throw std::runtime_error("input,out prefix,rate,mode(0=raw,1=on,2=delayed off),linear recovery,look ms,release ms");cpuAudit::pin();_mm_setcsr(_mm_getcsr()|0x8040);
 int sr=std::stoi(argv[3]),mode=std::stoi(argv[4]);bool linear=std::stoi(argv[5])!=0;
 std::ifstream f(argv[1],std::ios::binary|std::ios::ate);size_t bytes=size_t(f.tellg());if(!f||bytes%8)throw std::runtime_error("input geometry");f.seekg(0);std::vector<float>x(bytes/4);f.read(reinterpret_cast<char*>(x.data()),bytes);
 auto p=std::make_unique<xs::protect::Engine>();p->prepare(sr,std::stod(argv[6]),std::stod(argv[7]),-1,linear);int delay=mode==0?0:p->latency,n=int(x.size()/2);std::vector<float>y((n+delay)*2),g(n+delay);
 auto run=[&](int block,bool measure){p->reset();auto start=std::chrono::steady_clock::now();for(int at=0;at<n+delay;at+=block)for(int i=at;i<std::min(at+block,n+delay);++i){float l,r;p->sample(i<n?x[2*i]:0,i<n?x[2*i+1]:0,l,r,mode==1,mode!=0);if(!std::isfinite(l)||!std::isfinite(r))throw std::runtime_error("nonfinite output");if(measure){y[2*i]=l;y[2*i+1]=r;g[i]=float(p->gain);}else if(l!=y[2*i]||r!=y[2*i+1])throw std::runtime_error("partition/reset mismatch");}return std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/(n+delay);};
 double ns=run(64,true);for(int block:{1,128,256,37})run(block,false);
 if(mode!=1)for(int i=0;i<n;++i)if(y[(i+delay)*2]!=x[i*2]||y[(i+delay)*2+1]!=x[i*2+1])throw std::runtime_error("OFF not exact raw/delayed raw");
 std::ofstream out(std::string(argv[2])+".f32",std::ios::binary);out.write(reinterpret_cast<char*>(y.data()),y.size()*4);
 std::ofstream gains(std::string(argv[2])+".gain.f32",std::ios::binary);gains.write(reinterpret_cast<char*>(g.data()),g.size()*4);
 std::ofstream csv(std::string(argv[2])+".csv");csv<<"rate,mode,linear_recovery,detector_delay,lookahead,total_latency,ns_per_frame,memory_bytes,reconstructed_frames\n"<<sr<<','<<mode<<','<<linear<<','<<p->DetectorDelay<<','<<p->lookahead<<','<<delay<<','<<ns<<','<<sizeof(*p)<<','<<p->reconstructedFrames<<'\n';
 std::cout<<"PASS causal partition/reset/finite/OFF checks\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
