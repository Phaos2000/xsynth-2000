// GPL-2.0-or-later. Production TPT response/impulse/stress measurements.
#include "FilterAuditSupport.h"
#include <complex>
#include <fstream>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <xmmintrin.h>
using P=xs::DspValidationProbe;using V=P::Voice;using C=std::complex<double>;
static C response(double f,double sr,double g,double d,int type,int m){C s(0,std::tan(xs::Pi*f/sr)/g);C den=1.+d*s+s*s;C h=type==0?1./den:type==1?s*s/den:type==2?s/den:(1.+s*s)/den;return m==2?h*h:h;}
static double cross(double sr,double g,double d,int type,int m,double lo,double hi,double target,bool rising){for(int i=0;i<70;++i){double mid=(lo+hi)*.5,mag=std::abs(response(mid,sr,g,d,type,m));if((mag<target)==rising)lo=mid;else hi=mid;}return (lo+hi)*.5;}
static double pole(double g,double d){double t=2*(1-g*g)/(1+g*g+g*d),det=(1+g*g-g*d)/(1+g*g+g*d);C r=std::sqrt(C(t*t-4*det));return std::max(std::abs((t+r)/2.),std::abs((t-r)/2.));}
int main(int argc,char**argv){try{if(argc!=3)return 2;_mm_setcsr(_mm_getcsr()|0x8040);std::filesystem::path out=argv[1];std::filesystem::create_directories(out);auto engine=std::make_unique<xs::Engine>();std::string mode=argv[2];
 if(mode=="knees"){
 std::ofstream index(out/"native-knee-impulses.csv"),raw(out/"native-knee-impulses.f32",std::ios::binary);index<<"sample_rate,type,stages,resonance,requested_hz,g,damping,frames,offset_bytes,tail_max\n"<<std::setprecision(12);uint64_t offset=0;
 for(int sr:{44100,48000,96000,192000})for(int type:{0,1})for(int m:{1,2})for(float f:{100.f,1000.f,5000.f,10000.f,15000.f,float(sr)*.49f}){
 V v;P::configure(v,f,0,float(sr),type,m,0);std::vector<float>a(65536);double tail=0;for(int i=0;i<65536;++i){a[i]=P::sample(*engine,v,i==0?.001f:0,0)/.001f;if(i>64512)tail=std::max(tail,double(std::abs(a[i])));filterAudit::check(std::isfinite(a[i]),"Native knee impulse nonfinite");}
 raw.write(reinterpret_cast<const char*>(a.data()),a.size()*4);index<<sr<<','<<type<<','<<m<<",0,"<<f<<','<<v.highG<<','<<v.damping<<','<<a.size()<<','<<offset<<','<<tail<<'\n';offset+=a.size()*4;
 }
 std::cout<<"Completed 96 native LP/HP knee impulse records, 65536 frames each\n";
 }else if(mode=="response"){
 std::ofstream csv(out/"frequency-response.csv"),curves(out/"response-curves.csv");csv<<"sample_rate,type,stages,resonance,requested_hz,damping,g,feature_hz,feature_error_hz,gain_at_request_db,peak_center_hz,center_gain_db,lower_halfpower_hz,upper_halfpower_hz,bandwidth_hz,nyquist_db\n"<<std::setprecision(12);curves<<"sample_rate,type,stages,resonance,requested_hz,frequency_hz,gain_db,phase_rad\n"<<std::setprecision(12);
 for(int sr:{44100,48000,96000,192000})for(int type=0;type<4;++type)for(int m:{1,2})for(float res:{0.f,.5f,.9f,1.f})for(float f:{20.f,100.f,1000.f,5000.f,10000.f,float(sr)*.08f,float(sr)*.1f,float(sr)*.12f,float(sr)*.49f}){
 if(f>sr*.49f)continue;V v;P::configure(v,f,res,float(sr),type,m,filterAudit::Current);double g=v.highG,d=v.damping,center=sr/xs::Pi*std::atan(g),half=std::sqrt(.5),feature=f,lo=0,hi=sr*.5-1e-7,peakHz=center;
 if(type==0){feature=cross(sr,g,d,type,m,center,hi,half,false);if(std::abs(response(center,sr,g,d,type,m))<half)feature=cross(sr,g,d,type,m,0,center,half,false);peakHz=d<sqrt(2.)?sr/xs::Pi*std::atan(g*std::sqrt(1-d*d*.5)):0;}
 if(type==1){feature=cross(sr,g,d,type,m,0,hi,half,true);peakHz=d<sqrt(2.)?sr/xs::Pi*std::atan(g/std::sqrt(1-d*d*.5)):sr*.5;}
 if(type==2){feature=center;double target=std::pow(1/d,m)*half;lo=cross(sr,g,d,type,m,0,center,target,true);hi=cross(sr,g,d,type,m,center,hi,target,false);}
 if(type==3){feature=center;lo=cross(sr,g,d,type,m,0,center,half,false);hi=cross(sr,g,d,type,m,center,hi,half,true);}
 auto db=[](double mag){return 20*std::log10(std::max(1e-30,mag));};
 csv<<sr<<','<<type<<','<<m<<','<<res<<','<<f<<','<<d<<','<<g<<','<<feature<<','<<feature-f<<','<<db(std::abs(response(f,sr,g,d,type,m)))<<','<<peakHz<<','<<db(std::abs(response(center,sr,g,d,type,m)))<<','<<(type>1?lo:0)<<','<<(type>1?hi:0)<<','<<(type>1?hi-lo:0)<<','<<db(std::abs(response(sr*.5-1.e-6,sr,g,d,type,m)))<<'\n';
 if(sr==48000&&(f==1000||f==5000||f==10000||f==float(sr)*.1f))for(int k=0;k<1024;++k){double hz=10*std::pow(sr*.049999,k/1023.);auto h=response(hz,sr,g,d,type,m);curves<<sr<<','<<type<<','<<m<<','<<res<<','<<f<<','<<hz<<','<<db(std::abs(h))<<','<<std::arg(h)<<'\n';}
 }
 std::cout<<"Completed production coefficient transfer grid\n";
 }else if(mode=="native"){
 std::ofstream csv(out/"native-transfer.csv");csv<<"sample_rate,type,stages,resonance,requested_hz,frames,tail_max,peak,max_state,native_real,native_imag,model_real,model_imag,complex_relative_error,finite,requested_gain_db\n"<<std::setprecision(12);
 for(int sr:{44100,48000,96000,192000})for(int type=0;type<4;++type)for(int m:{1,2})for(float res:{0.f,.5f,.9f,1.f})for(float f:{100.f,1000.f,float(sr)*.49f}){
 V v;P::configure(v,f,res,float(sr),type,m,0);double rho=pole(v.highG,v.damping);int frames=4096;double length=36/-std::log(rho);while(frames<length&&frames<(1<<24))frames*=2;
 // Probe BP/NOTCH away from an exact zero; the center remains in analytical table.
 double probe=type==3?f*.9:f;C step=std::polar(1.,-2*xs::Pi*probe/sr),z=1,h=0,requestStep=std::polar(1.,-2*xs::Pi*f/sr),requestZ=1,requestH=0;double peak=0,tail=0,state=0;bool finite=true;
 for(int i=0;i<frames;++i){float y=P::sample(*engine,v,i==0?.001f:0,0)/.001f;h+=double(y)*z;z*=step;requestH+=double(y)*requestZ;requestZ*=requestStep;peak=std::max(peak,double(std::abs(y)));if(i>=frames-1024)tail=std::max(tail,double(std::abs(y)));state=std::max(state,double(P::worstState(v)));finite&=std::isfinite(y)&&P::finite(v);}
 C expected=response(probe,sr,v.highG,v.damping,type,m);double error=std::abs(h-expected)/std::max(1.e-12,std::abs(expected));csv<<sr<<','<<type<<','<<m<<','<<res<<','<<f<<','<<frames<<','<<tail<<','<<peak<<','<<state<<','<<h.real()<<','<<h.imag()<<','<<expected.real()<<','<<expected.imag()<<','<<error<<','<<finite<<','<<20*std::log10(std::max(1.e-30,std::abs(requestH)))<<'\n';filterAudit::check(finite,"Native impulse nonfinite");}
 std::cout<<"Completed 384 settled native transfer probes\n";
 }else if(mode=="stress"){
 std::ofstream csv(out/"raw-stability.csv");csv<<"sample_rate,type,stages,resonance,motion,peak,state_peak,tail,finite\n"<<std::setprecision(12);
 for(int sr:{44100,48000,96000,192000})for(int type=0;type<4;++type)for(int m:{1,2})for(float res:{0.f,.5f,.9f,1.f})for(int motion=0;motion<3;++motion){V v;double peak=0,state=0,tail=0;bool finite=true;uint32_t seed=1234;for(int i=0;i<sr;++i){float f=motion==0?sr*.49f:motion==1?float(100*std::pow(sr*.0049,.5+.5*std::sin(10*xs::Pi*i/sr))):(i/64%2?sr*.45f:100.f);P::configure(v,f,res,float(sr),type,m,0);seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;float input=i<sr/2?float(int32_t(seed))*(.01f/2147483648.f):0;float y=P::sample(*engine,v,input,0);finite&=std::isfinite(y)&&P::finite(v);peak=std::max(peak,double(std::abs(y)));state=std::max(state,double(P::worstState(v)));if(i>sr*9/10)tail=std::max(tail,double(std::abs(y)));if(!finite)break;}csv<<sr<<','<<type<<','<<m<<','<<res<<','<<motion<<','<<peak<<','<<state<<','<<tail<<','<<finite<<'\n';}
 std::cout<<"Completed 384 static/slow/jump raw stress cases\n";
 }else return 2;return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
