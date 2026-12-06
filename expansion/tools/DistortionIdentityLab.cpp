// GPL-2.0-or-later. Standardized original distortion identities and timed sweeps.
#include "DistortionCandidates.h"
#include "CpuAuditAffinity.h"
#include <filesystem>
#include <fstream>
#include <vector>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
int main(int argc,char**argv){try{
 if(argc!=3)throw std::runtime_error("stereo source sequence float32,output directory");cpuAudit::pin();std::filesystem::path out=argv[2];std::filesystem::create_directories(out);
 std::ifstream input(argv[1],std::ios::binary|std::ios::ate);size_t bytes=size_t(input.tellg());input.seekg(0);std::vector<float>x(bytes/4);input.read(reinterpret_cast<char*>(x.data()),bytes);int frames=int(x.size()/2);
 std::ofstream csv(out/"native-metrics.csv");csv<<"mode,drive,frames,peak,rms,dc,ns_per_frame,state_bytes\n";
 for(int mode=0;mode<distortionLab::Count;++mode)for(int setting=0;setting<6;++setting){std::vector<float> y(x.size());distortionLab::State state[2];double peak=0,square=0,dc=0;auto start=std::chrono::steady_clock::now();
  for(int i=0;i<frames;++i){double d=setting==5?double(i)/(frames-1):setting*.25;for(int c=0;c<2;++c){double v=distortionLab::sample(mode,x[i*2+c],d,state[c]);if(!std::isfinite(v))throw std::runtime_error("nonfinite distortion");y[i*2+c]=float(v);peak=std::max(peak,std::abs(v));square+=v*v;dc+=v;}}
  double ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/frames;
  if(setting==0&&x!=y)throw std::runtime_error("drive zero not exact bypass");
  // A second reset render must be deterministic, including seeded noise/history.
  distortionLab::State repeat[2];for(int i=0;i<frames;++i)for(int c=0;c<2;++c){double d=setting==5?double(i)/(frames-1):setting*.25;if(float(distortionLab::sample(mode,x[i*2+c],d,repeat[c]))!=y[i*2+c])throw std::runtime_error("reset nondeterminism");}
  std::string filename=std::string(distortionLab::Names[mode])+"_"+(setting==5?"SWEEP":std::to_string(setting*25))+".f32";std::ofstream raw(out/filename,std::ios::binary);raw.write(reinterpret_cast<char*>(y.data()),y.size()*4);
  csv<<distortionLab::Names[mode]<<','<<(setting==5?-1:setting*.25)<<','<<frames<<','<<peak<<','<<std::sqrt(square/y.size())<<','<<dc/y.size()<<','<<ns<<','<<sizeof(state)<<'\n';
 }
 std::cout<<"PASS 39 candidates x 6 drive trajectories; finite, exact drive-zero, deterministic reset\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
