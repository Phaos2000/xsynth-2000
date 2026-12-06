// GPL-2.0-or-later. Isolated genuine calibrated-TPT insertion experiment.
#include "FilterAuditSupport.h"
#include "DistortionCandidates.h"
#include "CpuAuditAffinity.h"
#include <filesystem>
#include <fstream>
#include <chrono>
#include <iostream>
#include <iomanip>
using V=xs::DspValidationProbe::Voice;
struct Result{double residual=0;int iterations=0;};
static float process(V&v,float input,int mode,int place,double drive,distortionLab::State*state,Result&result){
 auto shape=[&](double x,int stage){return float(distortionLab::sample(mode,x,drive,state[stage]));};
 if(place==1)input=shape(input,0);int stages=v.slope.target+1;
 double alpha=v.resonanceStrength>0?xs::highcut::radialAlpha(v.highG,v.resonanceStrength):0;
 for(int stage=0;stage<stages;++stage){float out[4]{};float d=v.resonanceStrength>0&&stage==0&&stages==2?std::max(.005f,v.damping):v.damping;float*s=v.highFilter+2*stage;
  if(place!=3)xs::highcut::stage(input,v.highG,d,s,out);
  else{
   // Actual implicit damping-feedback node, not an external waveshaper.
   // Smooth monotone candidates retain a unique root in the tested law.
   double g=v.highG,a=1+g*g,rhs=s[0]+g*(input-s[1]),pre=std::pow(16.,drive);
   auto nonlinear=[&](double b){double z=b*pre;return (1-drive)*b+drive*(mode==0?std::tanh(z):mode==3?z/std::sqrt(1+z*z):std::copysign(1-std::exp(-std::abs(z)),z));};
   auto derivative=[&](double b){double z=b*pre,t=std::tanh(z);return (1-drive)+drive*pre*(mode==0?1-t*t:mode==3?std::pow(1+z*z,-1.5):std::exp(-std::abs(z)));};
   double b=rhs/(a+g*d);int iterations=0;
   for(;iterations<32;++iterations){double residual=a*b+g*d*nonlinear(b)-rhs;if(std::abs(residual)<1e-11*(1+std::abs(rhs)))break;double denominator=a+g*d*derivative(b);if(denominator<=0)throw std::runtime_error("feedback derivative not unique");b-=residual/denominator;}
   double residual=std::abs(a*b+g*d*nonlinear(b)-rhs)/(1+std::abs(rhs));if(residual>1e-8)throw std::runtime_error("implicit feedback solve failed");result.residual=std::max(result.residual,residual);result.iterations+=iterations;
   double low=s[1]+g*b,high=input-low-d*nonlinear(b);s[0]=float(2*b-s[0]);s[1]=float(2*low-s[1]);out[0]=float(low);out[1]=float(high);out[2]=float(b);out[3]=float(low+high);
  }
  if(alpha>0)xs::highcut::radialState(s,alpha);input=out[v.types.target];if(place==2&&stage==0&&stages==2)input=shape(input,1);
 }
 return place==4?shape(input,0):input;
}
int main(int argc,char**argv){try{
 if(argc!=2)throw std::runtime_error("output directory");cpuAudit::pin();_mm_setcsr(_mm_getcsr()|0x8040);std::filesystem::path root=argv[1];std::filesystem::create_directories(root);std::ofstream csv(root/"measurements.csv");csv<<"file,mode,place,rate,stages,resonance,scenario,frames,peak,rms,dc,state_peak,ns_per_frame,solver_residual,mean_iterations\n"<<std::setprecision(12);
 auto engine=std::make_unique<xs::Engine>();
 // Neutral insertion exactly matches the actual current production primitive.
 for(int sr:{44100,48000,96000,192000})for(int stages:{1,2})for(float r:{.5f,.98f,1.f}){V a,b;xs::DspValidationProbe::configure(a,440,r,sr,0,stages,0);b=a;distortionLab::State state[2];Result result;for(int i=0;i<8192;++i){float x=float(.2*std::sin(i*.2));float y=xs::DspValidationProbe::sample(*engine,a,x,0),z=process(b,x,0,0,.75,state,result);if(y!=z)throw std::runtime_error("neutral insertion is not current production");}}
 const int modes[]={0,2,3,4,8,9,16,32};const char*places[]={"BYPASS","PRE","INT_STAGE","INT_FEEDBACK","POST"};int count=0;
 for(int sr:{48000,96000})for(int stages:{1,2})for(float r:{.5f,.98f,1.f})for(int mode:modes)for(int place:{1,2,3,4})for(int scenario:{0,1}){
  if(place==2&&stages==1)continue;if(place==3&&mode!=0&&mode!=2&&mode!=3)continue;
  V v;xs::DspValidationProbe::configure(v,440,r,sr,0,stages,0);distortionLab::State state[2];Result result;int frames=sr*2;std::vector<float>samples(frames);double peak=0,energy=0,dc=0,statePeak=0;
  auto begin=std::chrono::steady_clock::now();for(int i=0;i<frames;++i){float x=scenario==1?(i==0?.01f:0.f):float(.18*std::sin(2*xs::Pi*130.81278265*i/sr)+.07*std::sin(2*xs::Pi*3*130.81278265*i/sr));float y=process(v,x,mode,place,.75,state,result);if(!std::isfinite(y)||!xs::DspValidationProbe::finite(v))throw std::runtime_error("nonfinite placement");samples[i]=y;peak=std::max(peak,double(std::abs(y)));energy+=double(y)*y;dc+=y;statePeak=std::max(statePeak,double(xs::DspValidationProbe::worstState(v)));}
  double ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-begin).count()/frames;
  std::string file=std::string(distortionLab::Names[mode])+"_"+places[place]+"_LP"+std::to_string(stages*12)+"_R"+std::to_string(int(std::round(r*100)))+"_"+std::to_string(sr)+"_"+std::to_string(scenario)+".f32";
  std::ofstream raw(root/file,std::ios::binary);raw.write(reinterpret_cast<char*>(samples.data()),samples.size()*4);
  csv<<file<<','<<distortionLab::Names[mode]<<','<<places[place]<<','<<sr<<','<<stages<<','<<r<<','<<scenario<<','<<frames<<','<<peak<<','<<std::sqrt(energy/frames)<<','<<dc/frames<<','<<statePeak<<','<<ns<<','<<result.residual<<','<<double(result.iterations)/(frames*stages)<<'\n';++count;
 }
 std::cout<<"PASS "<<count<<" genuine-placement cases, exact neutral production comparison, no fake LP12 interstage, converged implicit loops\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
