// GPL-2.0-or-later. Offline topology-placement experiment, not a distortion feature.
#include "FilterAuditSupport.h"
#include "CpuAuditAffinity.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <xmmintrin.h>
namespace fs=std::filesystem;using P=xs::DspValidationProbe;using V=P::Voice;
enum Place {Linear,Pre,Between,Feedback,Post};static const char*places[]={"LINEAR","PRE","INTERNAL_STAGE","INTERNAL_DAMPING_FEEDBACK","POST"};
static double worstResidual=0;static unsigned long long solverCalls=0,solverIterations=0;
static float shape(float x){return std::tanh(8*x)/8;}
static float flush(float x){return std::abs(x)<1.e-20f?0:x;}
static float inserted(V&v,float input,int place){
 if(place==Pre)input=shape(input);float highInput=input;int stages=v.slope.target+1;float lowPath=input;
 for(int i=0;i<stages;++i){float&b=v.filter[i*2],&l=v.filter[i*2+1];l=flush(l+v.g*b);float h=lowPath-l-v.damping*(place==Feedback?shape(b):b);b=flush(b+v.g*h);float out[]={l,h,b,l+h};lowPath=out[v.types.target];if(place==Between&&i==0&&stages==2)lowPath=shape(lowPath);}
 for(int i=0;i<stages;++i){float outputs[4]{};
  if(place!=Feedback)xs::highcut::stage(highInput,v.highG,v.damping,v.highFilter+i*2,outputs);
  else{
   // True nonlinear TPT damping loop: solve the implicit band midpoint.
   // (1+g^2)*b + g*d*S(b) = ic1 + g*(input-ic2).
   double g=v.highG,d=v.damping,s1=v.highFilter[i*2],s2=v.highFilter[i*2+1],rhs=s1+g*(highInput-s2),a=1+g*g;
   double b=rhs/(a+g*d);int count=0;for(;count<16;++count){double t=std::tanh(8*b),res=a*b+g*d*t/8-rhs;if(std::abs(res)<1.e-12*(1+std::abs(rhs)))break;b-=res/(a+g*d*(1-t*t));}
   worstResidual=std::max(worstResidual,std::abs(a*b+g*d*std::tanh(8*b)/8-rhs)/(1+std::abs(rhs)));++solverCalls;solverIterations+=count;
   double l=s2+g*b,h=highInput-l-d*std::tanh(8*b)/8;v.highFilter[i*2]=float(2*b-s1);v.highFilter[i*2+1]=float(2*l-s2);outputs[0]=float(l);outputs[1]=float(h);outputs[2]=float(b);outputs[3]=float(l+h);
  }
  highInput=outputs[v.types.target];if(place==Between&&i==0&&stages==2)highInput=shape(highInput);
 }
 float value=lowPath*(1-v.highBlend)+highInput*v.highBlend;return place==Post?shape(value):value;
}
static void wav(const fs::path&p,const std::vector<float>&a){std::ofstream f(p,std::ios::binary);auto put=[&](uint32_t x,int n){for(int i=0;i<n;++i)f.put(char(x>>(8*i)));};f.write("RIFF",4);put(36+uint32_t(a.size()*4),4);f.write("WAVEfmt ",8);put(16,4);put(3,2);put(2,2);put(48000,4);put(384000,4);put(8,2);put(32,2);f.write("data",4);put(uint32_t(a.size()*4),4);f.write(reinterpret_cast<const char*>(a.data()),a.size()*4);}
int main(int argc,char**argv){try{
 filterAudit::check(argc==2,"output directory");_mm_setcsr(_mm_getcsr()|0x8040);cpuAudit::pin();fs::path out=argv[1];fs::create_directories(out);auto e=std::make_unique<xs::Engine>();double noShapeError=0;
 for(int sr:{44100,48000,96000})for(float cut:{1000.f,float(sr)*.10f,float(sr)*.2f})for(int type=0;type<4;++type)for(int stages:{1,2}){V a,b;P::configure(a,cut,.6,sr,type,stages,0);b=a;for(int i=0;i<4096;++i){float input=float(.1*std::sin(i*.13));noShapeError=std::max(noShapeError,double(std::abs(P::sample(*e,a,input,0)-inserted(b,input,Linear))));}}
 filterAudit::check(noShapeError==0,"Placement reference does not reproduce static production filter");
 std::ofstream csv(out/"placement-metrics.csv"),index(out/"INDEX.md");csv<<"file,stages,resonance,sweep,placement,peak,rms,max_state,ns_per_sample,solver_calls,mean_iterations,worst_relative_residual\n"<<std::setprecision(12);
 index<<"# Offline insertion-location comparisons\n\nResearch only. No production feature or final algorithm choice. One nonlinearity S(x)=tanh(8*x)/8 in every nonlinear location; unity small-signal slope, no compensating normalization. LP12 has no between-stage node. All 6-second files use identical C3 saw phase/input amplitude .25 and source envelope; common monitor gain .125 (-18.0618 dB). Static cutoff 1 kHz; sweep 200 Hz to 8 kHz over 4 seconds. High feedback experiment saturates the damping band signal BEFORE its gain. This is not automatically a resonance limiter. True nonlinear TPT feedback uses an offline Newton solve.\n\nStart with the five LP24 high-resonance STATIC files to judge placement, then high-resonance SWEEP. Low-resonance and LP12 are controls. LINEAR is the matching nondistorted reference. No oversampling; aliasing is measured separately.\n\n";
 int files=0;
 for(int stages:{1,2})for(float res:{.15f,.85f})for(int sweep:{0,1})for(int place=0;place<5;++place){if(stages==1&&place==Between)continue;if(sweep&&res==.15f)continue;V v;std::vector<float>a;a.reserve(48000*6*2);double phase=0,energy=0,peak=0,state=0;auto calls=solverCalls,iterations=solverIterations;auto at=std::chrono::steady_clock::now();
  for(int i=0;i<48000*6;++i){double time=i/48000.;float cut=sweep?float(200*std::pow(40.,std::clamp(time/4.,0.,1.))):1000;P::configure(v,cut,res,48000,0,stages,0);phase=xs::table::wrap(phase+130.81278265/48000);float env=float(std::clamp(time/.01,0.,1.)*std::clamp((4.5-time)/.01,0.,1.));float input=P::raw(float(phase),2,.5)*.25f*env;float y=inserted(v,input,place)*.125f;filterAudit::check(std::isfinite(y)&&P::finite(v),"Insertion instability/nonfinite");energy+=double(y)*y;peak=std::max(peak,double(std::abs(y)));state=std::max(state,double(P::worstState(v)));a.push_back(y);a.push_back(y);}
  double ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-at).count()/(48000*6);std::string name=std::string("LP")+(stages==1?"12_":"24_")+(res<.5?"LOWRES_":"HIGHRES_")+(sweep?"SWEEP_":"STATIC_")+places[place]+".wav";wav(out/name,a);csv<<name<<','<<stages<<','<<res<<','<<sweep<<','<<places[place]<<','<<peak<<','<<std::sqrt(energy/(a.size()/2))<<','<<state<<','<<ns<<','<<solverCalls-calls<<','<<(solverCalls==calls?0:double(solverIterations-iterations)/(solverCalls-calls))<<','<<worstResidual<<'\n';index<<"- "<<name<<'\n';++files;
 }
 // Coherent high-frequency sine isolates generated alias bins. Store unscaled
 // output at the same input/drive for analysis, separate from listening WAVs.
 std::ofstream spectra(out/"alias-probes.f32",std::ios::binary),specIndex(out/"alias-probes.csv");specIndex<<"stages,placement,frames,offset_bytes\n";uint64_t offset=0;
 for(int stages:{1,2})for(int place=0;place<5;++place){if(stages==1&&place==Between)continue;V v;P::configure(v,10000,.25,48000,0,stages,0);std::vector<float>a(48000);for(int i=0;i<96000;++i){float input=float(.25*std::sin(2*xs::Pi*6100*i/48000));float y=inserted(v,input,place);if(i>=48000)a[i-48000]=y;}spectra.write(reinterpret_cast<const char*>(a.data()),a.size()*4);specIndex<<stages<<','<<places[place]<<",48000,"<<offset<<'\n';offset+=a.size()*4;}
 std::ofstream proof(out/"REFERENCE-PROOF.json");proof<<"{\"no_shape_max_error\":"<<noShapeError<<",\"listening_files\":"<<files<<",\"max_solver_relative_residual\":"<<worstResidual<<",\"solver_calls\":"<<solverCalls<<"}\n";
 std::cout<<"PASS exact linear reference, "<<files<<" placement files, 9 alias probes; worst TPT solver relative residual "<<worstResidual<<". No production integration.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
