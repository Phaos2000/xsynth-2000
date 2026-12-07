// GPL-2.0-or-later. Approved 10-mode production, old-state/OFF and lifecycle tests.
#include "Core.h"
#include "Distortion.h"
#include "fixtures/distortion-v2-audition.h"
namespace previous_parameters {
#include "fixtures/pre-distortion-parameters.h"
}
#include <memory>
#include <iostream>
#include <stdexcept>
#include <cstdlib>
static bool watch=false;static size_t allocations=0;
void*operator new(size_t n){if(watch)++allocations;if(void*p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void*p)noexcept{std::free(p);}void operator delete(void*p,size_t)noexcept{std::free(p);}
static void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
namespace xs {struct DspValidationProbe {
 static unsigned faults(const Engine&e){return e.numericalFaults;}
 static size_t voiceBytes(){return sizeof(Engine::Voice);}
 static size_t distortionBytes(){return sizeof(std::array<distortion::VoiceState,Engine::DistortionSlots>);}
 static void corrupt(Engine&e){for(auto&v:e.pool)if(v.active)v.highFilter[0]=NAN;}
 static void monoHistory(Engine&e){
  e.set(VoiceMode,1);e.set(DistMode,distortion::Comb/10.);e.next();e.note(48,true);e.note(60,true);
  check(e.pool[1].active&&e.pool[1].note==60,"poly/mono history fixture");
  (*e.distortionBank)[0].history[0].position=17;(*e.distortionBank)[1].history[0].position=29;
  (*e.distortionBank)[0].history[0].dcY=.12;(*e.distortionBank)[1].history[0].dcY=.34;
  e.set(VoiceMode,0);e.prepare();
  check(e.pool[0].note==60&&(*e.distortionBank)[0].history[0].position==29&&(*e.distortionBank)[0].history[0].dcY==.34&&(*e.distortionBank)[1].history[0].position==17,"poly/mono swap detached distortion history");
 }
};}
int main(){try{using namespace xs;_mm_setcsr(_mm_getcsr()|0x8040);int kernels=0,whole=0,neutral=0;
 static_assert(DistMode==196&&DistPlace==199&&PreVoicesCount==200&&PreAuditCount==201&&PreMorphCount==235);
 for(int id=0;id<PreDistortionCount;++id){check(stepsFor(id)==previous_parameters::xs::stepsFor(id),"old step encoding changed");if(id>=34){check(extraDefault(id)==previous_parameters::xs::extraDefault(id),"old default changed");for(double n:{0.,.1,.5,.99,1.}){char a[128]{},b[128]{};extraText(id,n,a,sizeof a);previous_parameters::xs::extraText(id,n,b,sizeof b);if((id==Curve1||id==Curve2)&&!std::strcmp(b,"LOG"))check(!std::strcmp(a,"EASE"),"approved LOG->EASE curve rename");else if(id>=ExtraLfoFirst&&id<NewMatrixFirst&&lfoBase(id)==4)check(std::strstr(a," Hz")!=nullptr,"approved LFO 0.01-100 Hz range");else if(id==Voices&&!std::strcmp(b,"128"))check(!std::strcmp(a,"32"),"approved 32-voice cap");else if(std::strstr(a,"Shape / Position")&&(std::strstr(b,"Shape")||std::strstr(b,"Position")))check(true,"approved unified Shape / Position destination name");else check(!std::strcmp(a,b),"old text/enum mapping changed");}}}
 const int oldModes[]={0,0,10,13,17,18,19,22,4,5,29};
 for(double sr:{44100.,48000.,96000.})for(int mode=1;mode<distortion::ModeCount;++mode)for(double d:{0.,.001,.3,.65,1.})for(int src:{0,1,2}){
  distortion::Configuration cfg;cfg.prepare(mode,d,sr);distortion::History a;v2::State b;v2::Config ref(sr,d,.5);
  watch=true;for(int i=0;i<8192;++i){double phase=130.81278265*i/sr,x=src==0?.35*std::sin(2*v2::Pi*phase):src==1?.35*(2*std::fmod(phase,1.)-1):std::fmod(phase,1.)<.3?.35:-.35;
   double y=distortion::process(x,cfg,a),z=v2::sample(oldModes[mode],x,ref,b);check(std::isfinite(y),"nonfinite kernel");
   // Audit 12-05 (approved): SUB zero-crossing/peak-follower fix changes SUB at every rate;
   // RATE is rate-independent, so it stays exact only at its 48 kHz reference.
   bool approvedChange=mode==distortion::Sub||(mode==distortion::Rate&&sr!=48000);
   if(mode==distortion::SineFold||mode==distortion::FeedbackFold){
    // Owner-approved, bounded sine approximation only. Other kernels retain
    // the original exact oracle; DRIVE 0 remains exactly dry.
    check(std::abs(y-z)<=3e-11,"fold audition approximation exceeded bound");if(!d)check(y==x,"fold DRIVE0 not exact");
   }else if(mode==distortion::Comb){check(a.position==b.position,"COMB ring timing changed");
    if(d){const auto j=(a.position+767)%768;check(std::abs(a.delay[j]-b.delay[j])<=2e-7f,"COMB feedback approximation exceeded bound");}else check(a.delay==b.delay,"COMB DRIVE0 history changed");
    if(!d)check(y==x,"COMB DRIVE0 is not exact dry");
   }else if(!approvedChange)check(y==z,"approved audition kernel changed");
   else check(a.position==b.position&&a.delay==b.delay,"unrelated history changed");
  }watch=false;++kernels;
 }
 // Decode the exact pre-distortion XSED7 schema with appended defaults.
 State old=defaults();old[DistMode]=0;auto bytes=encode(old);size_t at=40+PreDistortionCount*8;bytes.erase(bytes.begin()+at,bytes.begin()+40+Count*8);
 auto put=[&](int pos,uint32_t n){for(int i=0;i<4;++i)bytes[pos+i]=uint8_t(n>>(i*8));};put(12,uint32_t(bytes.size()));put(16,PreDistortionCount);put(36,PreDistortionCount*8);
 State restored;check(decode(bytes.data(),bytes.size(),restored),"196-parameter state rejected");for(int i=0;i<PreDistortionCount;++i)check(restored[i]==old[i],"old parameter altered");check(restored[DistMode]==0&&restored[DistMix]==1&&restored[DistPlace]==1,"old distortion defaults");
 {auto s=defaults();s[DistMode]=.7;s[DistMix]=.3;s[Voices]=1;auto b=encode(s);b.erase(b.begin()+40+PreVoicesCount*8,b.begin()+40+Count*8);auto putOld=[&](int pos,uint32_t n){for(int i=0;i<4;++i)b[pos+i]=uint8_t(n>>(i*8));};putOld(12,uint32_t(b.size()));putOld(16,PreVoicesCount);putOld(36,PreVoicesCount*8);State decoded;check(decode(b.data(),b.size(),decoded)&&decoded==s&&voiceCount(decoded)==32,"200-parameter state/voice fallback changed");}
 for(int sr:{48000,96000})for(int u:{1,2,4,8})for(int place:{0,1})for(int mode=1;mode<distortion::ModeCount;++mode){
  auto a=std::make_unique<Engine>(),b=std::make_unique<Engine>();auto s=defaults();s[VoiceMode]=1;s[Voices]=1;s[Unison]=(u==1?0:u==2?1:u==4?2:3)/3.;s[Width]=.75;s[DistMode]=mode/10.;s[DistDrive]=.65;s[DistMix]=.7;s[DistPlace]=place;s[VcfRoute]=((mode-1)%5)/4.;s[23]=.1;s[12]=s[18]=.25;
  a->state=b->state=s;a->reset(sr);b->reset(sr);watch=true;
  for(int i=0;i<8192;++i){auto edit=[&](Engine&e){
   if(i==13)for(int n:{48,55,60,64})e.note(n,true,.7f,n);
   if(i==1301)e.set(DistDrive,0);if(i==1901)e.set(DistDrive,.9);
   if(i==2101)e.set(DistMix,0);if(i==2801)e.set(DistMix,1);
   if(i==3101)e.set(DistMode,((mode%10)+1)/10.);
   if(i==3701)e.set(DistPlace,1-place);
   if(i==4101)for(int n=0;n<20;++n)e.note(48+n%24,true,.6f,1000+n);
   if(i==4901)e.set(Unison,u==8?1./3:1.);
   if(i==5501)e.set(VcfRoute,1);if(i==6301)e.allOff();if(i==6901)e.set(DistMode,0);
  };edit(*a);edit(*b);a->nextScalar();b->next();float x=a->outputLeft(),y=b->outputLeft(),xr=a->outputRight(),yr=b->outputRight();
   if(std::memcmp(&x,&y,4)||std::memcmp(&xr,&yr,4)){std::cerr<<"mode="<<mode<<" sr="<<sr<<" u="<<u<<" place="<<place<<" frame="<<i<<" scalar="<<x<<" batch="<<y<<'\n';throw std::runtime_error("distortion scalar/SSE2 mismatch");}
   check(std::isfinite(x)&&std::isfinite(xr),"nonfinite whole engine");
  }watch=false;check(DspValidationProbe::faults(*a)==0&&DspValidationProbe::faults(*b)==0,"DSP numerical fault");++whole;
 }
 // Identical raw paths with arbitrary inactive settings; no active shaper work.
 for(int sr:{48000,96000})for(int u:{1,4,8}){
  auto a=std::make_unique<Engine>(),b=std::make_unique<Engine>();auto s=defaults();s[VoiceMode]=1;s[Voices]=1;s[Unison]=(u==1?0:u==4?2:3)/3.;a->state=b->state=s;a->reset(sr);b->reset(sr);b->set(DistDrive,1);b->set(DistMix,.37);b->set(DistPlace,0);a->note(60,true);b->note(60,true);
  watch=true;for(int i=0;i<4096;++i){check(a->next()==b->next(),"OFF settings changed audio");}watch=false;++neutral;
 }
 for(int mode=1;mode<distortion::ModeCount;++mode){auto e=std::make_unique<Engine>();e->state=defaults();e->state[VoiceMode]=1;e->state[Unison]=1;e->state[DistMode]=mode/10.;e->reset(48000);e->note(60,true);for(int n=0;n<1024;++n)e->next();DspValidationProbe::corrupt(*e);watch=true;for(int n=0;n<64;++n)check(std::isfinite(e->next()),"nonfinite escaped DSP fault policy");watch=false;check(DspValidationProbe::faults(*e)>0,"distortion concealed upstream numerical fault");}
 {auto a=std::make_unique<Engine>();a->set(VoiceMode,1);a->set(Unison,1);a->set(DistMode,distortion::Comb/10.);a->note(60,true);for(int i=0;i<4096;++i)a->next();auto b=std::make_unique<Engine>(*a);watch=true;for(int i=0;i<4096;++i)check(a->next()==b->next(),"copied engines share distortion history");watch=false;}
 {auto e=std::make_unique<Engine>();DspValidationProbe::monoHistory(*e);}
 check(allocations==0,"render/event allocation");check(sizeof(Engine)<768*1024,"hot Engine storage budget");
 std::cout<<"PASS distortion: "<<kernels<<" approved-kernel cases, "<<whole<<" exact scalar/batch lifecycle cases, "<<neutral<<" neutral OFF cases; 196-ID legacy state; no render allocations; Engine="<<sizeof(Engine)<<" Voice="<<DspValidationProbe::voiceBytes()<<" external_distortion_bytes="<<DspValidationProbe::distortionBytes()<<'\n';return 0;
 }catch(const std::exception&e){watch=false;std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
