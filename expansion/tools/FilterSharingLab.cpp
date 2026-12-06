// GPL-2.0-or-later. Isolated filter-linearity/stereo experiment; never production.
#define NOMINMAX
#include "Core.h"
#include "CpuAuditAffinity.h"
#include <xmmintrin.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <chrono>
namespace xs {struct DspValidationProbe {
 static void run(const std::filesystem::path&out){
  auto e=std::make_unique<Engine>();e->reset(48000);std::ofstream csv(out/"shared-filter.csv");csv<<"cutoff,damping,stages,type,moving_width,max_abs_difference,rms_difference,reference_rms,residual_db,independent_filter_us,shared_filter_us\n";
  for(float cutoff:{100.f,1000.f,18000.f})for(float damping:{.08f,1.8f})for(int stages:{1,2})for(int type=0;type<4;++type)for(int moving=0;moving<2;++moving){
   std::array<Engine::Voice,8>members;Engine::Voice left,right,note;for(auto*v:{&left,&right,&note}){v->types.reset(type);v->slope.reset(stages-1);}for(auto&v:members){v.types.reset(type);v.slope.reset(stages-1);}
   note.g=std::min(.825f,float(2*Pi)*cutoff/48000);note.damping=damping;note.highG=highcut::coefficient(cutoff,48000);note.highBlend=highcut::weight(cutoff,48000);
   double error=0,energy=0,maximum=0,independentTime=0,sharedTime=0;float phases[8]{};int measured=0;
   for(int block=0;block<48000;block+=128){float inputs[128][8]{},panL[128][8]{},panR[128][8]{},actual[128][2]{},sums[128][2]{},independent[128][8]{},shared[128][2]{};
    for(int i=0;i<128&&block+i<48000;++i){int frame=block+i;float width=moving?std::clamp((frame-24000)/96.f,0.f,1.f):1.f;
     for(int m=0;m<8;++m){phases[m]+=float(110*std::exp2((m-3.5)*.003))/48000;phases[m]-=std::floor(phases[m]);inputs[i][m]=std::sin(float(2*Pi)*phases[m])*.125f;float position=(2*m-7)/7.f;
      // Match StereoWidth's 2 ms linear interpolation of equal-power targets.
      panL[i][m]=moving?1+width*(std::sqrt(1-position)-1):std::sqrt(1-position);panR[i][m]=moving?1+width*(std::sqrt(1+position)-1):std::sqrt(1+position);sums[i][0]+=inputs[i][m]*panL[i][m];sums[i][1]+=inputs[i][m]*panR[i][m];}
    }
    auto at=std::chrono::steady_clock::now();for(int i=0;i<128&&block+i<48000;++i)for(int m=0;m<8;++m)independent[i][m]=e->filter(members[m],inputs[i][m],&note);independentTime+=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-at).count();
    at=std::chrono::steady_clock::now();for(int i=0;i<128&&block+i<48000;++i){shared[i][0]=e->filter(left,sums[i][0],&note);shared[i][1]=e->filter(right,sums[i][1],&note);}sharedTime+=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-at).count();
    for(int i=0;i<128&&block+i<48000;++i){for(int m=0;m<8;++m){actual[i][0]+=independent[i][m]*panL[i][m];actual[i][1]+=independent[i][m]*panR[i][m];}int frame=block+i;
     if(frame>=24000&&frame<36000)for(int channel=0;channel<2;++channel){double difference=double(actual[i][channel])-shared[i][channel];if(!std::isfinite(difference))throw std::runtime_error("nonfinite shared filter experiment");maximum=std::max(maximum,std::abs(difference));error+=difference*difference;energy+=double(actual[i][channel])*actual[i][channel];++measured;}}
   }
   csv<<cutoff<<','<<damping<<','<<stages<<','<<type<<','<<moving<<','<<maximum<<','<<std::sqrt(error/measured)<<','<<std::sqrt(energy/measured)<<','<<10*std::log10(std::max(error,1.e-300)/std::max(energy,1.e-300))<<','<<independentTime<<','<<sharedTime<<'\n';csv.flush();
  }
 }
};}
int main(int argc,char**argv){try{if(argc!=2)throw std::runtime_error("output directory");std::filesystem::path out=argv[1];std::filesystem::create_directories(out);_mm_setcsr(_mm_getcsr()|0x8040);cpuAudit::pin();xs::DspValidationProbe::run(out);std::cout<<"Completed isolated shared-filter experiment; production filters unchanged.\n";return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
