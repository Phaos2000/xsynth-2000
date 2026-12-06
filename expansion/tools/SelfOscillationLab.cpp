// GPL-2.0-or-later. Isolated W21 prototypes. Never linked into the plugin.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "FilterAuditSupport.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <chrono>
#include <xmmintrin.h>
#include <emmintrin.h>
namespace fs=std::filesystem;
constexpr double Pi=3.14159265358979323846;
struct Filter {
  float s[4]{};double residual=0;int failures=0,iterations=16;
  // model 0 is the real production primitive; 1 is implicit cubic band
  // damping; 2 dissipates energy inside both stored integrator histories.
  float run(float input,float g,float d,int type,int stages,int model,bool lastOnly=false,float strength=1){
    for(int j=0;j<stages;++j){float *v=s+2*j,o[4];
      int active=strength>0?model:0;
      float damping=(lastOnly&&j+1<stages)||!active?std::max(.005f,d):d;
      if(active==1){
        // Unique real root: A>0 and C>0, hence A*b+C*b^3 is monotone.
        double A=1.+double(g)*(g+damping),C=g*(.04*4/(3*.35*.35))*strength;
        double N=v[0]+double(g)*(input-v[1]),b=N/A;
        for(int k=0;k<iterations;++k)b-=(C*b*b*b+A*b-N)/(3*C*b*b+A);
        double r=std::abs(C*b*b*b+A*b-N)/(1+std::abs(N));residual=std::max(residual,r);if(r>1e-7)++failures;
        float band=float(b),low=v[1]+g*band;
        float force=float(damping*band+(.04*4/(3*.35*.35))*strength*band*band*band);
        v[0]=2*band-v[0];v[1]=2*low-v[1];
        float high=input-force-low;o[0]=low;o[1]=high;o[2]=band;o[3]=low+high;
      }else{
        xs::highcut::stage(input,g,damping,v,o);
        if(active==2){
          // Algebraic nonlinear state dissipation, not an output detector,
          // envelope follower, limiter, normalization or output gain stage.
          // Pole growth is countered by cubic radial energy loss.
          double E=double(v[0])*v[0]+double(v[1])*v[1],q=1.+double(g)*g;
          double alpha=2*g*.04*strength/(.35*.35*q*q);
          float contraction=float(1/std::sqrt(1+alpha*E));v[0]*=contraction;v[1]*=contraction;
        }
      }
      input=o[type];
    }return input;
  }
};
// Four independent histories, shared coefficients. Double pairs preserve the
// scalar prototype's radial-energy precision; no reciprocal/sqrt approximation.
void radial4(Filter *v,float input,float g,float d,int type,int stages,int model,float*out,float strength=1){
  __m128 x=_mm_set1_ps(input),vg=_mm_set1_ps(g),two=_mm_set1_ps(2);
  for(int j=0;j<stages;++j){bool active=model==2&&strength>0;
    float dd=j+1<stages||!active?std::max(.005f,d):d;
    __m128 s1=_mm_set_ps(v[3].s[j*2],v[2].s[j*2],v[1].s[j*2],v[0].s[j*2]);
    __m128 s2=_mm_set_ps(v[3].s[j*2+1],v[2].s[j*2+1],v[1].s[j*2+1],v[0].s[j*2+1]);
    __m128 band=_mm_div_ps(_mm_add_ps(s1,_mm_mul_ps(vg,_mm_sub_ps(x,s2))),_mm_set1_ps(1+g*(g+dd)));
    __m128 low=_mm_add_ps(s2,_mm_mul_ps(vg,band));
    s1=_mm_sub_ps(_mm_mul_ps(two,band),s1);s2=_mm_sub_ps(_mm_mul_ps(two,low),s2);
    __m128 high=_mm_sub_ps(_mm_sub_ps(x,_mm_mul_ps(_mm_set1_ps(dd),band)),low);
    x=type==0?low:type==1?high:type==2?band:_mm_add_ps(low,high);
    if(active){double q=1.+double(g)*g,alpha=2*g*.04*strength/(.35*.35*q*q);
      auto pair=[&](__m128 a,__m128 b){__m128d aa=_mm_cvtps_pd(a),bb=_mm_cvtps_pd(b);
        __m128d energy=_mm_add_pd(_mm_mul_pd(aa,aa),_mm_mul_pd(bb,bb));
        return _mm_cvtpd_ps(_mm_div_pd(_mm_set1_pd(1),_mm_sqrt_pd(_mm_add_pd(_mm_set1_pd(1),_mm_mul_pd(_mm_set1_pd(alpha),energy)))));};
      __m128 lo=pair(s1,s2),hi=pair(_mm_movehl_ps(s1,s1),_mm_movehl_ps(s2,s2));
      __m128 contraction=_mm_movelh_ps(lo,hi);s1=_mm_mul_ps(s1,contraction);s2=_mm_mul_ps(s2,contraction);
    }
    float a[4],b[4];_mm_storeu_ps(a,s1);_mm_storeu_ps(b,s2);for(int k=0;k<4;++k){v[k].s[j*2]=a[k];v[k].s[j*2+1]=b[k];}
  }_mm_storeu_ps(out,x);
}
float strength(double r,int law){double start=(2-(law==1?.2:.05))/1.995;return law?float(std::clamp((r-start)/(1-start),0.,1.)):0;}
float damping(double r,int law){
  if(!law)return float(std::max(.005,2-1.995*r));
  double start=(2-(law==1?.2:.05))/1.995;
  return float(r<=start?2-1.995*r:(2-1.995*start)*(1-(r-start)/(1-start))-.04*(r-start)/(1-start));
}
float coefficient(double hz,int sr,int type,int stages,double r,int law,int pitch){
  float old=xs::highcut::calibrated(float(hz),float(sr),std::max(.005f,damping(r,0)),type,stages);
  if(!pitch||!law)return old;
  double start=(2-(law==1?.2:.05))/1.995,t=std::clamp((r-start)/(1-start),0.,1.);
  float pole=xs::highcut::coefficient(float(hz),float(sr));
  return float(std::exp(std::log(old)*(1-t)+std::log(pole)*t));
}
int main(int argc,char**argv){try{
  if(argc!=3)return 2;fs::path out=argv[1];fs::create_directories(out);std::string mode=argv[2];_mm_setcsr(_mm_getcsr()|0x8040);
  if(mode=="grid"||mode=="listen"){
    std::ofstream csv(out/(mode+".csv")),raw(out/(mode+".f32"),std::ios::binary);uint64_t offset=0;
    csv<<"model,law,pitch,scope,sample_rate,type,stages,resonance,hz,g,damping,scenario,frames,offset_bytes,peak,state_peak,last_rms,previous_rms,solver_residual,solver_failures,finite\n"<<std::setprecision(12);
    auto render=[&](int model,int law,int pitch,int scope,int sr,int type,int stages,double r,double hz,int scenario,double seconds){
      Filter f;int n=int(sr*seconds);double peak=0,sp=0,last=0,prior=0;bool finite=true;
      float amount=strength(r,law),d=damping(r,law),g=coefficient(hz,sr,type,stages,r,law,pitch);
      for(int i=0;i<n;++i){double time=double(i)/sr;float in=0;
        if(scenario==0&&i==0)in=.01f; // struck, then no input
        if(scenario==1&&i==0)in=1.e-6f; // explicit tiny startup seed
        if(scenario==2)in=float(.1*std::sin(2*Pi*hz*time));
        if(scenario==3||scenario==6){double rr=.9+.1*std::min(1.,time/(seconds*.4));if(time>seconds*.75)rr=.9;amount=strength(rr,law);d=damping(rr,law);g=coefficient(hz,sr,type,stages,rr,law,pitch);
          // Identical -120 dB peak external test excitation prevents an exactly
          // zero deterministic filter from being mistaken for a failed onset.
          // This is a lab input, not a proposed production noise/seed policy.
          in=float((scenario==3?1.e-6:.003)*std::sin(2*Pi*hz*time));}
        if(scenario==4){double h=hz*std::pow(4.,std::sin(2*Pi*time/seconds));g=coefficient(h,sr,type,stages,r,law,pitch);if(i==0)in=.01f;}
        if(scenario==5&&i%(sr/5)==0)in=i%(sr/2)?2.f:-2.f;
        float y=f.run(in,g,d,type,stages,model,scope==1,amount);peak=std::max(peak,double(std::abs(y)));for(float s:f.s){sp=std::max(sp,double(std::abs(s)));finite&=std::isfinite(s);}finite&=std::isfinite(y);
        if(i>=n-sr)last+=double(y)*y;else if(i>=n-2*sr)prior+=double(y)*y;
        if(mode=="listen"||i>=n-sr)raw.write(reinterpret_cast<char*>(&y),4);
      }
      csv<<model<<','<<law<<','<<pitch<<','<<scope<<','<<sr<<','<<type<<','<<stages<<','<<r<<','<<hz<<','<<g<<','<<d<<','<<scenario<<','<<(mode=="listen"?n:sr)<<','<<offset<<','<<peak<<','<<sp<<','<<std::sqrt(last/sr)<<','<<std::sqrt(prior/sr)<<','<<f.residual<<','<<f.failures<<','<<finite<<'\n';offset+=uint64_t(mode=="listen"?n:sr)*4;
      if(!finite)throw std::runtime_error("Nonfinite isolated filter");
    };
    if(mode=="grid"){
      for(int sr:{44100,48000,96000,192000})for(int type=0;type<4;++type)for(int stages:{1,2})for(double hz:{100.,440.,5000.}){
        for(double r:{.9,.98,1.})render(0,0,0,0,sr,type,stages,r,hz,0,6);
        for(int model:{1,2})for(int scope:{0,1})render(model,2,1,scope,sr,type,stages,1,hz,1,6);
      }
      for(int model:{1,2})for(int law:{1,2})for(int stages:{1,2})for(double r:{.95,.975,.985,.99,.995,1.})render(model,law,1,1,48000,0,stages,r,440,0,6);
      for(int model:{1,2})for(int stages:{1,2})for(int type=0;type<4;++type)for(int scenario:{2,3,4,5})render(model,2,1,1,48000,type,stages,1,440,scenario,6);
      // Current calibration retained versus pole-aligned pitch: this is audible.
      for(int type:{0,1})for(int stages:{1,2})render(1,2,0,1,48000,type,stages,1,440,1,6);
      // Extreme cutoff/state stress, not a guarantee for every modulation path.
      for(int sr:{44100,48000,96000,192000})for(int model:{1,2})for(int stages:{1,2})for(int type=0;type<4;++type)
        render(model,2,1,1,sr,type,stages,1,sr*.49,5,3);
    }else{
      for(int model:{0,1,2})for(int stages:{1,2})for(double hz:{110.,440.,1760.})render(model,model?2:0,model?1:0,1,48000,0,stages,1,hz,0,4);
      for(int law:{1,2})for(int model:{1,2})for(int stages:{1,2})render(model,law,1,1,48000,0,stages,1,440,3,8);
      for(int law:{1,2})for(int stages:{1,2})render(2,law,1,1,48000,0,stages,1,440,6,8);
      for(int model:{1,2})for(int stages:{1,2})render(model,2,1,1,48000,0,stages,1,440,4,6);
      for(int pitch:{0,1})render(1,2,pitch,1,48000,0,1,1,440,0,4);
    }
  }else if(mode=="upper-driven"){
    std::ofstream csv(out/"upper-region-driven.csv"),raw(out/"upper-region-driven.f32",std::ios::binary);uint64_t offset=0;
    csv<<"model,law,stages,resonance,strength,input_peak,input_hz,g,damping,frames,offset_bytes,output_peak,tail_rms,overs_fraction,solver_failures,finite\n"<<std::setprecision(12);
    for(int model:{1,2})for(int law:{1,2})for(int stages:{1,2})for(double r:{.9,.95,.975,.98,.985,.99,.995,1.})for(double level:{.001,.01,.1,.7071067811865476}){
      Filter f;float g=coefficient(1000,48000,0,stages,r,law,1),d=damping(r,law),amount=strength(r,law);double hz=48000/Pi*std::atan(g);
      double peak=0,sum=0;int overs=0;bool finite=true;
      for(int i=0;i<48000*6;++i){float y=f.run(float(level*std::sin(2*Pi*hz*i/48000)),g,d,0,stages,model,true,amount);peak=std::max(peak,double(std::abs(y)));finite&=std::isfinite(y);
        if(i>=48000*5){sum+=double(y)*y;overs+=std::abs(y)>1;raw.write(reinterpret_cast<char*>(&y),4);}
      }
      csv<<model<<','<<law<<','<<stages<<','<<r<<','<<amount<<','<<level<<','<<hz<<','<<g<<','<<d<<",48000,"<<offset<<','<<peak<<','<<std::sqrt(sum/48000)<<','<<overs/48000.<<','<<f.failures<<','<<finite<<'\n';offset+=48000*4;
    }
  }else if(mode=="diagnose"){
    std::ofstream csv(out/"driven-current.csv"),raw(out/"driven-current.f32",std::ios::binary);uint64_t offset=0;
    csv<<"type,stages,resonance,frequency_policy,input_peak,input_hz,g,damping,frames,offset_bytes,output_peak,tail_rms,overs_fraction,finite\n"<<std::setprecision(12);
    for(int type=0;type<4;++type)for(int stages:{1,2})for(double r:{0.,.5,.9,.98,.995,1.})for(int policy:{0,1})for(double level:{.001,.01,.1,.7071067811865476}){
      Filter f;float g=coefficient(1000,48000,type,stages,r,0,0),d=damping(r,0);double hz=policy?48000/Pi*std::atan(g):1000;
      double peak=0,sum=0;int overs=0;bool finite=true;
      for(int i=0;i<48000*6;++i){float y=f.run(float(level*std::sin(2*Pi*hz*i/48000)),g,d,type,stages,0);peak=std::max(peak,double(std::abs(y)));finite&=std::isfinite(y);
        if(i>=48000*5){sum+=double(y)*y;overs+=std::abs(y)>1;raw.write(reinterpret_cast<char*>(&y),4);}
      }
      csv<<type<<','<<stages<<','<<r<<','<<policy<<','<<level<<','<<hz<<','<<g<<','<<d<<",48000,"<<offset<<','<<peak<<','<<std::sqrt(sum/48000)<<','<<overs/48000.<<','<<finite<<'\n';offset+=48000*4;
    }
  }else if(mode=="playability"){
    std::ofstream csv(out/"production-request-playability.csv");csv<<"model,sample_rate,stages,note,tracking_normalized,actual_request_hz,measured_hz,cents_error,tail_rms\n"<<std::setprecision(12);
    auto engine=std::make_unique<xs::Engine>();
    for(int model:{1,2})for(int sr:{44100,48000,96000,192000})for(int stages:{1,2})for(int note:{36,48,60,72,84})for(float tracking:{0.f,.5f,1.f}){
      engine->reset(float(sr));xs::DspValidationProbe::mapping(*engine,note,tracking,.02);double request=xs::DspValidationProbe::request(*engine);
      float g=coefficient(request,sr,0,stages,1,2,1),d=damping(1,2);Filter f;double first=0,last=0,sum=0;int crossings=0;float previous=0;
      for(int i=0;i<sr*4;++i){float y=f.run(i==0?.000001f:0,g,d,0,stages,model,true);if(i>=sr*3){sum+=double(y)*y;if(previous<0&&y>=0){double crossing=i-double(previous)/(y-previous)-1;if(!crossings)first=crossing;last=crossing;++crossings;}}previous=y;}
      double hz=crossings>1?(crossings-1)*sr/(last-first):0,cents=hz>0?1200*std::log2(hz/request):0;
      csv<<model<<','<<sr<<','<<stages<<','<<note<<','<<tracking<<','<<request<<','<<hz<<','<<cents<<','<<std::sqrt(sum/sr)<<'\n';
    }
  }else if(mode=="contracts"){
    uint64_t checks=0;
    for(int model:{1,2})for(int stages:{1,2}){
      Filter zero;for(int i=0;i<48000;++i){filterAudit::check(zero.run(0,.1f,-.04f,0,stages,model,true)==0,"Exact-zero policy changed");++checks;}
      std::vector<float>reference;
      for(int block:{1,64,128}){Filter f;int frame=0;while(frame<48000){int end=std::min(48000,frame+block);for(;frame<end;++frame){
        double r=.9+.1*(.5+.5*std::sin(2*Pi*frame/48000));float g=coefficient(440,48000,0,stages,r,1,1),d=damping(r,1);
        if(frame==24000)f={};float input=frame%12000?float(.01*std::sin(2*Pi*440*frame/48000)):.1f;
        float y=f.run(input,g,d,0,stages,model,true,strength(r,1));filterAudit::check(std::isfinite(y),"Contract output nonfinite");
        if(block==1)reference.push_back(y);else filterAudit::check(y==reference[frame],"Block/reset prototype mismatch");++checks;
      }}}
    }
    std::ofstream(out/"contracts.txt")<<"PASS "<<checks<<" exact-zero, reset and 1/64/128-frame partition checks; isolated filter only\n";
  }else if(mode=="lanes"){
    std::ofstream csv(out/"lane-equivalence.csv");csv<<"sample_rate,type,stages,samples,max_output_difference,max_state_difference\n"<<std::setprecision(12);
    for(int sr:{44100,48000,96000,192000})for(int type=0;type<4;++type)for(int stages:{1,2}){
      Filter a[4],b[4];double output=0,state=0;for(int k=0;k<4;++k){a[k].s[0]=b[k].s[0]=float((k+1)*.01);}
      for(int i=0;i<sr;++i){double hz=100*std::pow(sr*.0049,.5+.5*std::sin(2*Pi*i/sr));
        float g=coefficient(hz,sr,type,stages,1,2,1),d=damping(1,2),in=i%(sr/5)?0:.1f;
        float y[4];radial4(b,in,g,d,type,stages,2,y);
        for(int k=0;k<4;++k){float scalar=a[k].run(in,g,d,type,stages,2,true);filterAudit::check(std::isfinite(scalar)&&std::isfinite(y[k]),"Lane output nonfinite");output=std::max(output,double(std::abs(scalar-y[k])));for(int j=0;j<4;++j){filterAudit::check(std::isfinite(a[k].s[j])&&std::isfinite(b[k].s[j]),"Lane state nonfinite");state=std::max(state,double(std::abs(a[k].s[j]-b[k].s[j])));}}
      }
      csv<<sr<<','<<type<<','<<stages<<','<<sr*4<<','<<output<<','<<state<<'\n';filterAudit::check(output==0&&state==0,"Scalar/SSE2 mismatch");
    }
  }else if(mode=="equivalence"){
    std::ofstream csv(out/"solver-equivalence.csv");csv<<"law,sample_rate,type,stages,hz,max_output_difference,max_state_difference,fast_residual,fast_failures,reference_residual,reference_failures\n"<<std::setprecision(12);
    for(int law:{1,2})for(int sr:{44100,48000,96000,192000})for(int type=0;type<4;++type)for(int stages:{1,2})for(double hz:{100.,440.,5000.,sr*.49}){
      Filter a,b;b.iterations=4;double output=0,state=0;
      for(int i=0;i<sr*3;++i){constexpr double levels[]={.9,.95,.975,.978,.98,.985,.99,.995,1};double r=levels[std::min(8,i*9/(sr*3))];
        float g=coefficient(hz,sr,type,stages,r,law,1),d=damping(r,law),amount=strength(r,law),in=float(.70710678*std::sin(2*Pi*hz*i/sr));if(i%(sr/4)==0)in=2;
        output=std::max(output,double(std::abs(a.run(in,g,d,type,stages,1,true,amount)-b.run(in,g,d,type,stages,1,true,amount))));
        for(int j=0;j<4;++j)state=std::max(state,double(std::abs(a.s[j]-b.s[j])));
      }
      csv<<law<<','<<sr<<','<<type<<','<<stages<<','<<hz<<','<<output<<','<<state<<','<<b.residual<<','<<b.failures<<','<<a.residual<<','<<a.failures<<'\n';filterAudit::check(a.failures==0,"Reference solver failed");
    }
  }else if(mode=="batch-bench"){
    std::ofstream csv(out/"batch-cost.csv");csv<<"model,stages,lanes,repeat,ns_per_member_sample,cycles_per_member_sample\n";volatile float sink=0;SetThreadAffinityMask(GetCurrentThread(),1);
    for(int model:{0,2})for(int stages:{1,2})for(int lanes:{1,4})for(int repeat=0;repeat<7;++repeat){Filter f[8];for(auto&v:f)v.s[0]=.01f;
      float g=coefficient(440,48000,0,stages,1,model?2:0,model?1:0),d=damping(1,model?2:0);ULONG64 c0=0,c1=0;QueryThreadCycleTime(GetCurrentThread(),&c0);auto at=std::chrono::steady_clock::now();
      for(int i=0;i<65536;++i){if(lanes==1)for(auto&v:f)sink=v.run(i==0?.01f:0,g,d,0,stages,model,true);
        else for(int k=0;k<8;k+=4){float y[4];radial4(f+k,i==0?.01f:0,g,d,0,stages,model,y);sink=y[0]+y[1]+y[2]+y[3];}}
      double ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-at).count();QueryThreadCycleTime(GetCurrentThread(),&c1);
      csv<<model<<','<<stages<<','<<lanes<<','<<repeat<<','<<ns/(65536*8)<<','<<double(c1-c0)/(65536*8)<<'\n';
    }
  }else if(mode=="bench"){
    std::ofstream csv(out/"kernel-cost.csv");csv<<"model,stages,iterations,repeat,ns_per_member_sample,cycles_per_member_sample\n";volatile float sink=0;
    SetThreadAffinityMask(GetCurrentThread(),1);
    for(int model:{0,1,2})for(int stages:{1,2})for(int iterations:{4,16})for(int repeat=0;repeat<7;++repeat){Filter f[8];for(auto&v:f)v.iterations=iterations;
      float g=coefficient(440,48000,0,stages,1,model?2:0,model?1:0),d=damping(1,model?2:0);f[0].s[0]=.01f;
      ULONG64 before=0,after=0;QueryThreadCycleTime(GetCurrentThread(),&before);auto at=std::chrono::steady_clock::now();
      for(int i=0;i<65536;++i)for(int j=0;j<8;++j)sink=f[j].run(i==0?.01f:0,g,d,0,stages,model,true);
      double ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-at).count();QueryThreadCycleTime(GetCurrentThread(),&after);
      csv<<model<<','<<stages<<','<<iterations<<','<<repeat<<','<<ns/(65536*8)<<','<<double(after-before)/(65536*8)<<'\n';
    }
  }else return 2;
  std::cout<<"Completed "<<mode<<"; isolated only, no production self-oscillation change\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
