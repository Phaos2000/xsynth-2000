// GPL-2.0-or-later. Measurements call production filter code directly.
#include "FilterAuditSupport.h"
#include "CpuAuditAffinity.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <complex>
#include <xmmintrin.h>
namespace fs=std::filesystem;using Probe=xs::DspValidationProbe;using V=Probe::Voice;
static double radius(double g,double d,bool tpt){
 double trace=tpt?2*(1-g*g)/(1+g*g+g*d):2-g*g-g*d;
 double det=tpt?(1+g*g-g*d)/(1+g*g+g*d):1-g*d;
 auto root=std::sqrt(std::complex<double>(trace*trace-4*det,0));return std::max(std::abs((trace+root)/2.),std::abs((trace-root)/2.));
}
static void impulses(const fs::path&out,bool settled=false){
 std::ofstream index(out/"impulses.csv"),raw(out/"impulses.f32",std::ios::binary);index<<"model,sample_rate,cutoff,resonance,type,stages,g,damping,high_g,blend,frames,offset_bytes,peak,tail_max,finite\n"<<std::setprecision(12);uint64_t offset=0;int cases=0;
 auto e=std::make_unique<xs::Engine>();
 for(int sr:{44100,48000,96000,192000})for(float res:{0.f,.5f,.9f,1.f})for(int type=0;type<4;++type)for(int stages:{1,2})for(float cutoff:{100.f,200.f,500.f,1000.f,2000.f,5000.f,10000.f,15000.f,float(sr)*.49f,float(sr)*.08f,float(sr)*.10f,float(sr)*.12f})for(int model=0;model<5;++model){
  // LP receives complete grid. Other outputs get representative low/blend/high cases.
  if(type&&(cutoff!=1000&&cutoff!=sr*.10f&&cutoff!=sr*.49f))continue;
  if((model==filterAudit::CascadeMatch||model==filterAudit::TptCalibrated)&&type)continue;
  if(settled&&(res!=1||type||((sr!=48000)&&(sr!=192000||model!=0))||(cutoff!=100&&cutoff!=1000&&cutoff!=sr*.10f&&cutoff!=sr*.49f)))continue;
  if(cutoff>sr*.49f)continue;V v;Probe::configure(v,cutoff,res,float(sr),type,stages,model);
  // Set enough decay at maximum Q; retain power-of-two FFT-friendly records.
  double requested=sr*18./(std::max(.005f,v.damping)*xs::Pi*std::max(30.f,cutoff));
  if(settled){double rho=model==filterAudit::Historical?radius(v.g,v.damping,false):(model==filterAudit::Tpt||model==filterAudit::TptCalibrated)?radius(v.highG,v.damping,true):v.highBlend==0?radius(v.g,v.damping,false):v.highBlend==1?radius(v.highG,v.damping,true):std::max(radius(v.g,v.damping,false),radius(v.highG,v.damping,true));requested=40/-std::log(rho);}
  int frames=4096;while(frames<requested&&frames<(1<<24))frames*=2;
  std::vector<float>a(frames);double peak=0,tail=0;bool finite=true;
  for(int i=0;i<frames;++i){float x=Probe::sample(*e,v,i==0?.01f:0.f,model)/.01f;a[i]=x;finite&=std::isfinite(x)&&Probe::finite(v);peak=std::max(peak,double(std::abs(x)));if(i>=frames-std::min(1024,frames/8))tail=std::max(tail,double(std::abs(x)));}
  filterAudit::check(finite,"Static impulse filter nonfinite");raw.write(reinterpret_cast<const char*>(a.data()),a.size()*4);
  index<<filterAudit::Names[model]<<','<<sr<<','<<cutoff<<','<<res<<','<<type<<','<<stages<<','<<v.g<<','<<v.damping<<','<<v.highG<<','<<v.highBlend<<','<<frames<<','<<offset<<','<<peak<<','<<tail<<','<<finite<<'\n';offset+=a.size()*4;++cases;
 }std::cout<<"PASS "<<cases<<" production/reference/correction impulses, "<<offset<<" raw bytes\n";
}
static void controls(const fs::path&out){
 std::ofstream map(out/"control-mapping.csv");map<<"sample_rate,note,keytrack,normalized,gui_hz,requested_hz,tpt_g\n"<<std::setprecision(12);
 auto e=std::make_unique<xs::Engine>();
 for(int sr:{44100,48000,96000})for(int note:{36,48,60,69,81,93})for(float tracking:{0.f,.5f,1.f})for(int k=0;k<=100;++k){e->reset(sr);Probe::mapping(*e,note,tracking,k/100.);auto&v=Probe::first(*e);map<<sr<<','<<note<<','<<tracking<<','<<k/100.<<','<<22000*k/100.<<','<<v.cachedCutoff<<','<<v.highG<<'\n';}
 std::ofstream trace(out/"modulation-trace.csv");trace<<"scenario,frame,lfo,eg1,eg2,note_velocity,requested,tpt_g,eg1_filter,eg2_filter,matrix_cutoff,control_phase,left\n"<<std::setprecision(12);
 for(int scenario=0;scenario<9;++scenario){e->state=xs::defaults();e->state[xs::VoiceMode]=1;e->state[xs::Keytrack]=0;e->state[21]=.22;e->state[22]=.25;e->state[9]=.5;e->state[10]=.65;e->state[11]=.2;e->state[15]=.5;e->state[16]=.6;e->state[17]=.3;
  if(scenario==0)e->state[6]=.8;if(scenario==1)e->state[14]=.3;if(scenario==2)e->state[20]=.3;
  if(scenario>=3){e->state[xs::matrixId(0)]=(scenario==3?1.:scenario==4?2.:scenario==5?4.:scenario==6||scenario==8?5.:8.)/10.;e->state[xs::matrixId(0,1)]=8./17.;e->state[xs::matrixId(0,2)]=.75;}
  e->state[4]=xs::normalized(4,3);e->reset(48000);e->note(scenario==6?72:scenario==8?48:60,true,.6f,1);
  for(int frame=0;frame<48000;++frame){if(frame==24000)e->allOff();if(frame==13000&&scenario==7)e->set(xs::Pressure,1);float x=e->next();auto&v=Probe::first(*e);if(frame<8192||frame%16==0||std::abs(frame-13000)<16)trace<<scenario<<','<<frame<<','<<Probe::lfo(*e)<<','<<v.eg[0].value<<','<<v.eg[1].value<<','<<v.velocity<<','<<v.cachedCutoff<<','<<v.highG<<','<<v.egFilter[0]<<','<<v.egFilter[1]<<','<<v.mod[8]<<','<<v.control<<','<<x<<'\n';}
 }
 std::cout<<"PASS keytrack/GUI/control mapping and nine modulation traces\n";
}
static void stress(const fs::path&out){
 std::ofstream csv(out/"stability.csv");csv<<"model,sample_rate,type,stages,resonance,motion,max_output,max_state,end_tail,first_nonfinite,runaway\n"<<std::setprecision(12);auto e=std::make_unique<xs::Engine>();
 for(int sr:{44100,48000,96000,192000})for(int model=0;model<5;++model)for(int type=0;type<4;++type)for(int stages:{1,2})for(float res:{0.f,.5f,.9f,1.f})for(int motion=0;motion<3;++motion){
  V v;double peak=0,state=0,tail=0;int first=-1;uint32_t seed=12345;
  for(int frame=0;frame<sr;++frame){float hz=motion==0?sr*.49f:motion==1?float(100*std::pow(sr*.0049,(.5+.5*std::sin(2*xs::Pi*frame/(sr*.2))))):float(((frame/64)%2)?sr*.45:100);Probe::configure(v,hz,res,float(sr),type,stages,model);seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;float input=frame<sr/2?(float(int32_t(seed))*(.01f/2147483648.f)):0;float y=Probe::sample(*e,v,input,model);if(!std::isfinite(y)||!Probe::finite(v)){first=frame;break;}peak=std::max(peak,double(std::abs(y)));state=std::max(state,double(Probe::worstState(v)));if(frame>sr*9/10)tail=std::max(tail,double(std::abs(y)));}
  csv<<filterAudit::Names[model]<<','<<sr<<','<<type<<','<<stages<<','<<res<<','<<motion<<','<<peak<<','<<state<<','<<tail<<','<<first<<','<<(peak>1.e6||state>1.e6)<<'\n';
 }std::cout<<"Completed static/slow/64-sample-jump raw filter stress; faults reported without extra clamps\n";
}
static void cpu(const fs::path&out){
 std::ofstream csv(out/"filter-cpu.csv");csv<<"model,stages,region,lanes,modulated,repeat,ns_per_member_sample,cycles_per_member_sample\n"<<std::setprecision(12);auto e=std::make_unique<xs::Engine>();volatile float sink=0;
 for(int stages:{1,2})for(int region=0;region<3;++region)for(int model=0;model<5;++model)for(int lanes:{1,4,8,128})for(int mod:{0,1})for(int rep=0;rep<3;++rep){
  std::vector<V>voices(lanes);float cut=region==0?1000:region==1?4800:15000;for(auto&v:voices)Probe::configure(v,cut,.5,48000,0,stages,model);std::vector<float>inputs(4096);for(int i=0;i<4096;++i)inputs[i]=float(.01*std::sin(i*.12));
  ULONG64 c0=0,c1=0;QueryThreadCycleTime(GetCurrentThread(),&c0);auto at=std::chrono::steady_clock::now();
  for(int i=0;i<4096;++i){if(mod){float f=cut*float(1+.1*std::sin(i*.01));for(auto&v:voices)Probe::configure(v,f,.5,48000,0,stages,model);}if(model==0&&lanes>=4){for(int m=0;m<lanes;m+=4){V*vp[4]={&voices[m],&voices[m+1],&voices[m+2],&voices[m+3]};float in[4]={inputs[i],inputs[i],inputs[i],inputs[i]},output[4];Probe::lanes(vp,voices[m],in,output);sink=output[0]+output[1]+output[2]+output[3];}}else for(auto&v:voices)sink=Probe::sample(*e,v,inputs[i],model);}
  double ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-at).count();QueryThreadCycleTime(GetCurrentThread(),&c1);csv<<filterAudit::Names[model]<<','<<stages<<','<<region<<','<<lanes<<','<<mod<<','<<rep<<','<<ns/(4096*lanes)<<','<<double(c1-c0)/(4096*lanes)<<'\n';
 }std::cout<<"PASS filter kernel/coeff-update benchmark; current 4/8/128 use production SIMD\n";
}
static void writeWav(const fs::path&p,const std::vector<float>&a){std::ofstream f(p,std::ios::binary);auto put=[&](uint32_t v,int n){for(int j=0;j<n;++j)f.put(char(v>>(8*j)));};f.write("RIFF",4);put(36+uint32_t(a.size()*4),4);f.write("WAVEfmt ",8);put(16,4);put(3,2);put(2,2);put(48000,4);put(384000,4);put(8,2);put(32,2);f.write("data",4);put(uint32_t(a.size()*4),4);f.write(reinterpret_cast<const char*>(a.data()),a.size()*4);}
static void engineCpu(const fs::path&out){
 std::ofstream csv(out/"engine-filter-cpu.csv");csv<<"unison,notes,physical,block,modulated,resonance,repeat,median_us,p95_us,worst_us,cycles_per_block,faults\n"<<std::setprecision(12);
 for(int block:{64,128})for(auto config:{std::pair<int,int>{0,1},{0,16},{0,128},{3,1},{3,16}})for(int mod:{0,1})for(double resonance:{.5,.9})for(int repeat=0;repeat<3;++repeat){auto e=std::make_unique<xs::Engine>();e->setAssets(&xs::table::factoryBank());e->state=xs::defaults();e->state[xs::VoiceMode]=1;e->state[xs::Voices]=1;e->state[xs::Unison]=config.first/3.;e->state[xs::Keytrack]=0;e->state[21]=4800./22000;e->state[22]=resonance;e->state[28]=1;e->state[6]=mod?.8:0;e->state[4]=xs::normalized(4,3);for(int o=0;o<2;++o){e->state[xs::oscParam(o,0)]=.5;e->state[xs::oscParam(o,1)]=0;e->state[xs::oscParam(o,4)]=1;}e->reset(48000);for(int n=0;n<config.second;++n)e->note(36+n%36,true,.7f,n);for(int i=0;i<4096;++i)e->next();std::vector<double>times;ULONG64 cycles=0;volatile float sink=0;
  for(int frame=0;frame<8192;frame+=block){ULONG64 before=0,after=0;QueryThreadCycleTime(GetCurrentThread(),&before);auto at=std::chrono::steady_clock::now();for(int i=0;i<block;++i)sink=e->next();times.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-at).count());QueryThreadCycleTime(GetCurrentThread(),&after);cycles+=after-before;}
  std::sort(times.begin(),times.end());csv<<xs::UnisonCounts[config.first]<<','<<config.second<<','<<e->activeVoices()<<','<<block<<','<<mod<<','<<resonance<<','<<repeat<<','<<times[times.size()/2]<<','<<times[size_t(.95*times.size())]<<','<<times.back()<<','<<double(cycles)/times.size()<<','<<Probe::faults(*e)<<'\n';
 }std::cout<<"PASS 120 bounded whole-engine TABLE/BAND LP24 CPU cases; current production path\n";
}
static void criticalCpu(const fs::path&out){
 std::ofstream csv(out/"paired-filter-cpu.csv");csv<<"region,lanes,round,model,ns_per_member_sample,cycles_per_member_sample\n"<<std::setprecision(12);auto e=std::make_unique<xs::Engine>();volatile float sink=0;
 for(int region=0;region<3;++region)for(int lanes:{1,8,128})for(int round=0;round<9;++round)for(int order=0;order<2;++order){int model=((round+order)&1)?filterAudit::CascadeMatch:filterAudit::Current;std::vector<V>v(lanes);for(auto&x:v)Probe::configure(x,region==0?1000:region==1?4800:15000,.5,48000,0,2,model);std::vector<float>input(32768);for(int i=0;i<32768;++i)input[i]=float(.01*std::sin(i*.12));ULONG64 c0=0,c1=0;QueryThreadCycleTime(GetCurrentThread(),&c0);auto at=std::chrono::steady_clock::now();for(int i=0;i<32768;++i){if(lanes==1||model!=filterAudit::Current){for(auto&voice:v)sink=Probe::sample(*e,voice,input[i],model);}else for(int k=0;k<lanes;k+=4){V*p[4]={&v[k],&v[k+1],&v[k+2],&v[k+3]};float in[4]={input[i],input[i],input[i],input[i]},a[4];Probe::lanes(p,v[k],in,a);sink=a[0]+a[1]+a[2]+a[3];}}double ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-at).count();QueryThreadCycleTime(GetCurrentThread(),&c1);csv<<region<<','<<lanes<<','<<round<<','<<filterAudit::Names[model]<<','<<ns/(32768*lanes)<<','<<double(c1-c0)/(32768*lanes)<<'\n';
 }std::cout<<"PASS 162 alternating matched filter-kernel cases, 9 rounds, scalar/U8/128 lanes\n";
}
static void audio(const fs::path&out){
 auto e=std::make_unique<xs::Engine>();const auto&bank=xs::table::factoryBank();filterAudit::check(!bank.tables.empty(),"Factory bank");const auto&t=bank.tables.front();auto frames=xs::table::chooseFrames(t,.37f,xs::table::Frame::Morph);auto band=xs::table::chooseBand(t,130.8128/t.rootBin,48000);
 std::ofstream csv(out/"audio-metrics.csv"),index(out/"INDEX.md");csv<<"file,cutoff,resonance,stages,peak,rms,seconds\n"<<std::setprecision(12);index<<"# Completed filter listening study\n\nOffline comparisons of current production and references. Each file is 8 seconds, 48 kHz stereo FLOAT32 (linked mono). Source order/settings, phase and input are identical across models. Common source amplitude .04 and monitor gain .125 (-18.0618 dB), no per-file normalization, clipping, limiting or effects. Static notes have identical 10 ms edge fades on the SOURCE only, after-filter tails are retained. Bass/pad source envelope is identical for every model. TABLE uses factory table ID "<<t.id<<" ("<<t.name.data()<<"), BAND/MORPH position .37, root compensated.\n\nModels: CURRENT; SAFE_CHAMBERLIN = capped historical reference; PURE_TPT = uncompensated production TPT stage only; LP24_MATCH_LP12 = resonance-dependent analog cascade correction in the current hybrid; TPT_CALIBRATED = bilinear reference calibrated to overall LP -3 dB. Non-CURRENT references/corrections are offline, not installed.\n\n";
 int count=0;
 for(int scenario=0;scenario<6;++scenario)for(int model=0;model<5;++model)for(int stages:{1,2}){
  if(stages==1&&model!=filterAudit::Current&&(scenario!=0||model==filterAudit::CascadeMatch))continue;
  const char*src[] ={ "SAW_1k","PULSE_5k","TABLE_10k","BASS","PAD","RESONANT_SWEEP"};
  // Keep historical listening below its coefficient ceiling; its high-frequency
  // spectral limitations are measured independently, without source normalization.
  if(model==filterAudit::Historical&&(scenario==2||scenario==5))continue;
  double hz=scenario==3?65.4064:130.8128,phase=0;std::vector<float>a;a.reserve(48000*8*2);V v;double energy=0,peak=0;float previousCut=-1;
  for(int i=0;i<48000*8;++i){double time=i/48000.;float cut=scenario==0?1000:scenario==1?5000:scenario==2?10000:scenario==3?1200:scenario==4?3500:float(200*std::pow(80.,std::clamp((time-.5)/6.,0.,1.)));float resonance=scenario==5?.8f:.25f;
   if(cut!=previousCut){Probe::configure(v,cut,resonance,48000,0,stages,model);previousCut=cut;}
   phase=xs::table::wrap(phase+hz/48000);float input=scenario==1?Probe::raw(float(phase),5,.25f):scenario==2?xs::table::planned(t,frames,xs::table::plan(t,phase,xs::table::Sample::Band,band)):Probe::raw(float(phase),2,.5f);
   if(scenario==4)input=.5f*input+.5f*Probe::raw(float(xs::table::wrap(phase*1.003)),2,.5f);double env=std::clamp(time/.01,0.,1.)*std::clamp((6-time)/.01,0.,1.);if(scenario==3)env*=std::exp(-std::fmod(time,.5)*9);if(scenario==4)env=std::clamp(time/2,0.,1.)*std::clamp((6-time)/1.,0.,1.);input*=float(.04*env);float value=Probe::sample(*e,v,input,model)*.125f;filterAudit::check(std::isfinite(value),"Listening output nonfinite");peak=std::max(peak,double(std::abs(value)));energy+=double(value)*value;a.push_back(value);a.push_back(value);
  }
  std::string file=std::string(src[scenario])+"_LP"+(stages==1?"12_":"24_")+filterAudit::Names[model]+".wav";writeWav(out/file,a);csv<<file<<','<<(scenario==0?1000:scenario==1?5000:scenario==2?10000:scenario==3?1200:scenario==4?3500:-1)<<','<<(scenario==5?.8:.25)<<','<<stages<<','<<peak<<','<<std::sqrt(energy/a.size()*2)<<",8\n";index<<"- "<<file<<"\n";++count;
 }std::cout<<"PASS "<<count<<" controlled listening files\n";
}
int main(int argc,char**argv){try{filterAudit::check(argc==3,"folder impulses|settled|controls|stress|cpu|critical-cpu|engine-cpu|audio");_mm_setcsr(_mm_getcsr()|0x8040);cpuAudit::pin();fs::path out=argv[1];fs::create_directories(out);std::string mode=argv[2];if(mode=="impulses")impulses(out);else if(mode=="settled")impulses(out,true);else if(mode=="controls")controls(out);else if(mode=="stress")stress(out);else if(mode=="cpu")cpu(out);else if(mode=="critical-cpu")criticalCpu(out);else if(mode=="engine-cpu")engineCpu(out);else if(mode=="audio")audio(out);else throw std::runtime_error("Unknown mode");return 0;}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
