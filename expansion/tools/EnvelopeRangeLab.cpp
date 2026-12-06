// GPL-2.0-or-later. Offline EG range experiments; never changes shipping mapping.
#include "Core.h"
#include "CpuAuditAffinity.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <windows.h>
#include <xmmintrin.h>
namespace fs=std::filesystem;
static void need(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static const char* names[]={"LEGACY","LOG_0p5ms_60s","PIECEWISE_0p5ms_60s"};
static double seconds(int mapping,double n){
 if(!mapping)return -4.60517/(44100*std::log1p(-xs::physical(9,n)));
 if(mapping==1)return .0005*std::pow(120000.,n);
 // Five useful timing bands, each with a deliberate amount of travel.
 constexpr double x[]={0,.25,.50,.75,.94,1},y[]={.0005,.01,.1,1,10,60};
 for(int k=1;k<6;++k)if(n<=x[k])return y[k-1]*std::pow(y[k]/y[k-1],(n-x[k-1])/(x[k]-x[k-1]));
 return 60;
}
static float rate(double t,int sr){return float(-std::expm1(-4.60517/(sr*t)));}
static void wav(const fs::path&p,const std::vector<float>&a,int sr){std::ofstream f(p,std::ios::binary);auto put=[&](uint32_t x,int n){for(int j=0;j<n;++j)f.put(char(x>>(j*8)));};f.write("RIFF",4);put(36+uint32_t(a.size()*4),4);f.write("WAVEfmt ",8);put(16,4);put(3,2);put(2,2);put(sr,4);put(sr*8,4);put(8,2);put(32,2);f.write("data",4);put(uint32_t(a.size()*4),4);f.write(reinterpret_cast<const char*>(a.data()),a.size()*4);need(bool(f),"WAV write");}
namespace xs {struct DspValidationProbe {
 static void map(Engine&e,int mapping,double overrideAttack=0){
  if(!mapping&&!overrideAttack)return;
  for(int i=0;i<2;++i)for(int j=0;j<3;++j){int id=(i?15:9)+(j==2?3:j);e.baseRates[i][j]=rate(overrideAttack?(j==0?overrideAttack:.005):seconds(mapping,e.state[id]),int(e.sr));}
  for(auto&v:e.pool)if(v.active)for(int i=0;i<2;++i)for(int j=0;j<3;++j){v.envelopeRate[i][j]=e.baseRates[i][j];v.envelopeStep[i][j]=0;}
 }
 static void timing(const fs::path&out,bool extension){
  std::ofstream csv(out/(extension?"candidate-timings.csv":"current-timings.csv")),trace(out/(extension?"candidate-trajectories.csv":"current-trajectories.csv"));
  csv<<"eg,stage,curve,sample_rate,normalized,sustain,start,nominal_99_seconds,rate,t10_ms,t50_ms,t90_ms,t99_ms,stage_done_ms,threshold_ms,stalled,final_value,iterations\n"<<std::setprecision(14);
  trace<<"eg,stage,curve,sample_rate,normalized,sustain,start,nominal_99_seconds,time_ms,value\n"<<std::setprecision(14);
  const std::vector<double> points=extension?std::vector<double>{.00025,.0005,.001,.002,.005,.01,10,20,30,60,120}:std::vector<double>{0,.1,.25,.5,.75,.9,1};
  size_t cases=0;
  for(int sr:{44100,48000,96000})for(int eg=0;eg<2;++eg)for(int curve=0;curve<3;++curve)for(int stage=0;stage<3;++stage)for(double setting:points){
   // Both decay distances; releases include a low-level tail as well as unity.
   for(double level:stage==0?std::vector<double>{1}:stage==1?std::vector<double>{0,.3,.8}:std::vector<double>{1,.3,.01}){
    auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[eg?Curve2:Curve1]=curve/2.;int id=(eg?15:9)+(stage==2?3:stage);e->state[id]=extension?0:setting;e->state[eg?17:11]=stage==1?level:.3;e->reset(sr);e->prepare();
    Engine::Voice v;v.gate=stage!=2;v.velocity=1;v.eg[eg].stage=stage;v.eg[eg].value=v.eg[eg].start=stage==0?0:stage==1?1:level;
    float c=extension?rate(setting,sr):e->baseRates[eg][stage];v.envelopeRate[eg][stage]=c;
    double nominal=extension?setting:seconds(0,setting),start=v.eg[eg].value,target=stage==0?1:stage==1?double(e->p[eg?17:11]):0,dist=std::abs(start-target);
    int t10=0,t50=0,t90=0,t99=0,done=0,threshold=0,stalled=0,still=0;double previous=start;
    // EXP release reaches 1e-6 after approximately three nominal t99 periods.
    int cap=int(std::ceil((nominal*4+1)*sr)),stride=std::max(1,cap/1100),last=0;
    bool saveTrace=eg==0&&sr==48000&&((!extension&&(setting==0||setting==.5||setting==1))||(extension&&(setting==.0005||setting==.002||setting==60||setting==120)))&&level==(stage==1?.3:1);
    for(int frame=1;frame<=cap;++frame){
     e->envelope(v,eg);double value=v.eg[eg].value;need(std::isfinite(value)&&value>=0&&value<=1,"Envelope nonfinite/out of range");need(std::fpclassify(value)!=FP_SUBNORMAL,"Double denormal");
     double fraction=1-std::abs(value-target)/dist;
     if(!t10&&fraction>=.1)t10=frame;if(!t50&&fraction>=.5)t50=frame;if(!t90&&fraction>=.9)t90=frame;if(!t99&&fraction>=.99)t99=frame;
     if(!done&&(curve==1?(stage==0?v.eg[eg].stage!=stage:std::abs(value-target)<1.e-5):v.eg[eg].progress>=1||v.eg[eg].stage!=stage))done=frame;
     if(stage==2&&!threshold&&value<1.e-6f)threshold=frame;
     if(saveTrace&&(frame==1||frame%stride==0||(!last&&done)))trace<<eg+1<<','<<stage<<','<<curve<<','<<sr<<','<<(extension?-1:setting)<<','<<(stage==1?level:.3)<<','<<start<<','<<nominal<<','<<frame*1000./sr<<','<<value<<'\n';
     still=value==previous?still+1:0;previous=value;last=frame;
     if(done&&(stage!=2||threshold))break;
     if(still>4096){stalled=1;break;}
    }
    auto ms=[&](int n){return n?n*1000./sr:-1.;};
    csv<<eg+1<<','<<stage<<','<<curve<<','<<sr<<','<<(extension?-1:setting)<<','<<(stage==1?level:.3)<<','<<start<<','<<nominal<<','<<c<<','<<ms(t10)<<','<<ms(t50)<<','<<ms(t90)<<','<<ms(t99)<<','<<ms(done)<<','<<ms(threshold)<<','<<stalled<<','<<v.eg[eg].value<<','<<last<<'\n';
    need(t10&&t50&&t90&&t99&&done&&!stalled&&(stage!=2||threshold),"Stage failed to complete");++cases;
   }
  }
  std::cout<<(extension?"candidate":"current")<<" timings PASS "<<cases<<" real recurrences\n";
 }
 static void reuse(const fs::path&out){
  std::ofstream csv(out/"engine-reuse.csv");csv<<"sample_rate,curve,normalized,unison,release_start,threshold_prediction_ms,actual_reusable_ms,active_after,steals\n"<<std::setprecision(14);
  for(int sr:{44100,48000,96000})for(int curve=0;curve<3;++curve)for(double n:{0.,1.})for(int u:{0,3}){
   auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[Voices]=1;e->state[Unison]=u/3.;e->state[Curve1]=curve/2.;e->state[12]=n;e->reset(sr);e->note(48,true,.7f,7);for(int i=0;i<sr/50;++i)e->next();
   e->note(48,false,0,7);auto&v=e->pool[0];double value=v.eg[0].value,progress=0,start=value;float c=e->baseRates[0][2];int predicted=0,actual=0;
   for(int i=1;i<int(sr*40.);++i){if(curve==1)value=(1-double(c))*value;else{progress=std::min(1.,progress+c/4.60517);double t=curve==2?progress*(2-progress):progress;value=start*(1-t);}if(!predicted&&value<1.e-6f)predicted=i;e->next();if(!e->activeVoices()){actual=i;break;}}
   need(actual&&predicted&&std::abs(actual-predicted)<=1,"Engine reuse differs from release recurrence");
   csv<<sr<<','<<curve<<','<<n<<','<<UnisonCounts[u]<<','<<start<<','<<predicted*1000./sr<<','<<actual*1000./sr<<','<<e->activeVoices()<<','<<e->steals<<'\n';
   e->note(50,true,.7f,8);need(e->activeVoices()==UnisonCounts[u]&&e->steals==0,"Finished slot not reusable");
  }std::cout<<"PASS 36 rendered voice-reuse cases, U1/U8, three rates\n";
 }
 static void precision(const fs::path&out){
  std::ofstream csv(out/"precision-192k.csv");csv<<"curve,stage,nominal_seconds,stage_done_ms,threshold_ms,stalled\n";
  for(int curve=0;curve<3;++curve)for(int stage=0;stage<3;++stage){auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[Curve1]=curve/2.;e->state[11]=.3;e->reset(192000);e->prepare();Engine::Voice v;v.velocity=1;v.gate=stage!=2;v.eg[0].stage=stage;v.eg[0].value=v.eg[0].start=stage?1:0;v.envelopeRate[0][stage]=rate(120,192000);int done=0,threshold=0,stalled=0,still=0;double previous=-1;
   for(int i=1;i<192000*490;++i){e->envelope(v,0);double value=v.eg[0].value,target=stage==0?1:stage==1?double(e->p[11]):0;need(std::isfinite(value)&&std::fpclassify(value)!=FP_SUBNORMAL,"192k numeric failure");if(!done&&(curve==1?(stage==0?v.eg[0].stage!=0:std::abs(value-target)<1.e-5):v.eg[0].progress>=1||v.eg[0].stage!=stage))done=i;if(stage==2&&!threshold&&value<1.e-6f)threshold=i;still=value==previous?still+1:0;previous=value;if(done&&(stage!=2||threshold))break;if(still>4096){stalled=1;break;}}
   need(done&&!stalled&&(stage!=2||threshold),"192k stage stalled");csv<<curve<<','<<stage<<",120,"<<done*1000./192000<<','<<(threshold?threshold*1000./192000:-1)<<','<<stalled<<'\n';
  }std::cout<<"PASS 192k/120-second nominal stress\n";
 }
 static void loops(const fs::path&out){
  std::ofstream csv(out/"loop-cycles.csv");csv<<"sample_rate,curve,loop,nominal_seconds,first_cycle_ms,second_cycle_ms,release_stage_frames,finite,stalled\n"<<std::setprecision(14);
  int cases=0;
  for(int sr:{44100,48000,96000,192000})for(int curve=0;curve<3;++curve)for(int loop:{1,2})for(double t:{.0005,.002,.01,10.,60.,120.}){
   if(sr==192000&&t!=120)continue;auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[Curve2]=curve/2.;e->state[Loop2]=loop/2.;e->state[17]=.3;e->reset(sr);e->prepare();Engine::Voice v;v.velocity=1;v.gate=true;for(int j=0;j<3;++j)v.envelopeRate[1][j]=rate(t,sr);int previous=0,wraps=0,first=0,second=0,releaseFrames=0;double old=-1;int still=0;
   for(int i=1;i<int((t*16+1)*sr);++i){e->envelope(v,1);int stage=v.eg[1].stage;double value=v.eg[1].value;need(std::isfinite(value)&&value>=0&&value<=1&&std::fpclassify(value)!=FP_SUBNORMAL,"Loop numerical fault");releaseFrames+=stage==2;still=value==old?still+1:0;old=value;need(still<8192,"Loop numerical plateau");if(previous>stage&&stage==0){if(++wraps==1)first=i;else{second=i-first;break;}}previous=stage;}
   need(wraps==2&&(loop==1||releaseFrames>0),"Slow/fast EG2 loop did not complete two cycles");csv<<sr<<','<<curve<<','<<loop<<','<<t<<','<<first*1000./sr<<','<<second*1000./sr<<','<<releaseFrames<<",1,0\n";++cases;
  }std::cout<<"PASS "<<cases<<" two-cycle EG2 A-D/A-D-R cases through 120 seconds and 192k\n";
 }
 static void audio(const fs::path&out){
  std::ofstream index(out/"INDEX.md"),metrics(out/"audio-metrics.csv");index<<"# Completed envelope listening experiments\n\nOffline study only. No production timing or saved state changed.\n\nAll files: 48 kHz stereo FLOAT32, C3 (MIDI 48), velocity 0.7, same analytic saw/pulse/filter setup, fixed gain 0.125 (-18.0618 dB), no normalization, effects, compression or limiting. The production AMP value stays 50%.\n\nLEGACY is current behavior. LOG and PIECEWISE change timing at identical normalized knob values; compare named files back to back. FAST files vary only the isolated nominal Attack t99 (other nominal times 5 ms). These are not candidate presets for the shipping plugin.\n\n";
  metrics<<"file,frames,seconds,peak,rms,max_adjacent_step,first_nonzero_frame\n"<<std::setprecision(12);
  auto render=[&](const std::string&name,int scenario,int mapping,double fast){
   constexpr int sr=48000;double duration=scenario==4?48:scenario==5?94:scenario==6?8:4;int frames=int(sr*duration);auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[Voices]=1;e->state[24]=.4;e->state[25]=1;e->state[7]=.35;e->state[21]=.6;e->state[22]=.12;e->state[Curve1]=e->state[Curve2]=.5;e->state[11]=scenario==1?0:.7;e->state[9]=scenario==4?.97:scenario==3?.1:0;e->state[10]=scenario==1?.35:.2;e->state[12]=scenario==5?.94:scenario==2?0:.25;
   e->state[15]=.25;e->state[16]=.4;e->state[18]=.35;e->state[17]=.2;if(scenario==7)for(int id:{9,10,12,15,16,18})e->state[id]=.5;if(scenario==6){e->state[Loop2]=1;e->state[20]=.15;e->state[19]=.04;}
   e->reset(sr);e->next();map(*e,mapping,fast);std::vector<float>a;a.reserve(size_t(frames)*2);double energy=0,peak=0,step=0;float previous=0;int first=-1;
   int interval=sr/2,off=sr/4;if(scenario==3){interval=sr/2;off=sr/3;}
   for(int i=0;i<frames;++i){bool one=scenario>=4;if((one&&i==sr/4)||(!one&&i%(interval)==sr/8))e->note(48,true,.7f,i/interval);if((one&&i==(scenario==4?sr*43:scenario==5||scenario==7?sr*2:sr*7))||(!one&&i%interval==sr/8+off))e->allOff();e->next();float l=e->outputLeft()*.125f,r=e->outputRight()*.125f;need(std::isfinite(l)&&std::isfinite(r),"Audio fault");peak=std::max(peak,double(std::max(std::abs(l),std::abs(r))));energy+=double(l)*l+double(r)*r;step=std::max(step,double(std::abs(l-previous)));previous=l;if(first<0&&l!=0)first=i;a.push_back(l);a.push_back(r);}
   wav(out/name,a,sr);metrics<<name<<','<<frames<<','<<duration<<','<<peak<<','<<std::sqrt(energy/(frames*2))<<','<<step<<','<<first<<'\n';index<<"- "<<name<<" ("<<duration<<" seconds)\n";
  };
  const char*cases[]={"FAST_ATTACK","PLUCK","SHORT_RELEASE","BASS","PAD_ATTACK","PAD_RELEASE","EG2_ADR_LOOP","SAME_KNOB_MID"};
  for(int s=0;s<8;++s)for(int m=0;m<3;++m)render(std::string(cases[s])+"_"+names[m]+".wav",s,m,0);
  for(double ms:{.25,.5,1.,2.,5.,10.}){std::string name="FAST_ATTACK_NOMINAL_"+std::to_string(ms)+"ms.wav";render(name,0,0,ms/1000.);}
  index<<"\nSame-knob mapping comparisons retain identical normalized settings. These are timing changes, not loudness-matched comparisons; differing RMS is an expected consequence of envelope shape/time. A nonzero maximum adjacent step also includes the saw/pulse oscillator's intentional edges and is not a click detector.\n";
  std::cout<<"PASS 30 labeled listening files\n";
 }
 static void cpu(const fs::path&out){
  std::ofstream csv(out/"envelope-cpu.csv");csv<<"kind,curve,nominal_seconds,unison,notes,physical,block,repeat,ns_per_call,median_us,p95_us,cycles_per_block,hash\n"<<std::setprecision(12);volatile float sink=0;
  for(int curve=0;curve<3;++curve)for(double t:{.0005,.01,10.,120.})for(int rep=0;rep<5;++rep){auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[Curve1]=curve/2.;e->reset(48000);e->prepare();Engine::Voice v;v.velocity=1;v.gate=true;v.envelopeRate[0][0]=rate(t,48000);auto at=std::chrono::steady_clock::now();for(int i=0;i<1000000;++i){if(!(i&4095)){v.eg[0]={};}sink=e->envelope(v,0);}double ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-at).count()/1000000;csv<<"eg_kernel,"<<curve<<','<<t<<",0,0,0,0,"<<rep<<','<<ns<<",0,0,0,0\n";}
  for(int block:{64,128})for(int kind=0;kind<3;++kind)for(int u:{0,3})for(int rep=0;rep<3;++rep){auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[Voices]=1;e->state[Unison]=u/3.;e->state[12]=1;e->state[Loop2]=kind?1:0;e->state[15]=e->state[16]=.25;e->state[17]=.3;
   if(kind==2){e->state[matrixId(0)]=.2;e->state[matrixId(0,2)]=.55;e->state[ExpandedDestinationFirst]=31./41.;e->state[13]=.2;e->state[20]=.1;}
   e->reset(48000);int notes=128/UnisonCounts[u];for(int n=0;n<notes;++n)e->note(36+n%48,true,.7f,n);for(int i=0;i<8192;++i)e->next();if(kind==0)e->allOff();std::vector<double>times;ULONG64 cycles=0;uint64_t hash=1469598103934665603ull;
   for(int b=0;b<256;++b){ULONG64 before=0,after=0;QueryThreadCycleTime(GetCurrentThread(),&before);auto at=std::chrono::steady_clock::now();for(int i=0;i<block;++i){float x=e->next();uint32_t bits;std::memcpy(&bits,&x,4);hash=(hash^bits)*1099511628211ull;}times.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-at).count());QueryThreadCycleTime(GetCurrentThread(),&after);cycles+=after-before;}
   std::sort(times.begin(),times.end());csv<<(kind==0?"long_release":kind==1?"eg2_loop":"heavy_eg_modulation")<<",1,0,"<<UnisonCounts[u]<<','<<notes<<','<<e->activeVoices()<<','<<block<<','<<rep<<",0,"<<times[times.size()/2]<<','<<times[size_t(times.size()*.95)]<<','<<double(cycles)/times.size()<<','<<hash<<'\n';
  }std::cout<<"PASS envelope kernels and 128-member callback costs\n";
 }
};}
int main(int argc,char**argv){try{need(argc==3,"output-folder timings|extensions|reuse|precision|loops|audio|cpu");_mm_setcsr(_mm_getcsr()|0x8040);cpuAudit::pin();fs::path out=argv[1];fs::create_directories(out);std::string mode=argv[2];if(mode=="timings")xs::DspValidationProbe::timing(out,false);else if(mode=="extensions")xs::DspValidationProbe::timing(out,true);else if(mode=="reuse")xs::DspValidationProbe::reuse(out);else if(mode=="precision")xs::DspValidationProbe::precision(out);else if(mode=="loops")xs::DspValidationProbe::loops(out);else if(mode=="audio")xs::DspValidationProbe::audio(out);else if(mode=="cpu")xs::DspValidationProbe::cpu(out);else throw std::runtime_error("Unknown mode");return 0;}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
