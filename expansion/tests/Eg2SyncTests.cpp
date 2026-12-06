// GPL-2.0-or-later. Production sync versus approved research; full legacy audio parity.
#include "Core.h"
#include "../artifacts/post-cpu-research-review/SyncModel.h"
#define Engine AcceptedEngine
#include "fixtures/AcceptedFeatureBase.h"
#undef Engine
#include <iostream>
#include <memory>
#include <stdexcept>
namespace xs {struct DspValidationProbe {
 template<class E>static float envelopeStep(E&e,typename E::Voice&v){return e.envelope(v,1);}
 using V=Engine::Voice;
 static void setup(Engine&e,V&v,const study::Envelope&a){e.p[17]=a.env.sustain;e.curveKind[1]=a.env.curve;e.loopKind=a.cycle;e.eg2Policy=int(a.mode)-1;e.eg2Division=5;v.gate=true;v.velocity=1;v.selection[19]=v.selection[20]=-1;for(int i=0;i<3;++i)v.envelopeRate[1][i]=a.env.rates[i];}
};}
static void check(bool b,const char*t){if(!b)throw std::runtime_error(t);}
int main(){try{
 _mm_setcsr(_mm_getcsr()|0x8040);int cases=0;uint64_t samples=0;
 for(int sr:{48000,96000})for(int curve:{0,1,2})for(int cycle:{1,2})for(int division=0;division<10;++division)for(int mode:{1,2,3}){
  study::Envelope expected;expected.sr=sr;expected.cycle=cycle;expected.env.curve=curve;expected.env.sustain=.35f;expected.mode=study::Mode(mode+1);expected.requestedBeats=xs::eg2::Beats[division];expected.configure();
  auto e=std::make_unique<xs::Engine>();xs::DspValidationProbe::V v{};xs::DspValidationProbe::setup(*e,v,expected);e->transport(125,true,0,true);e->reset(sr); // reset source-independent engine settings then configure the probe again.
  xs::DspValidationProbe::setup(*e,v,expected);
  // Runtime unit follows the same production legacy recurrence, with real engine SR/tempo.
  struct Env{double value=0,start=0,progress=0;int stage=0;} env;xs::eg2::Runtime runtime;study::Free absolute;absolute.curve=curve;absolute.sustain=.35f;absolute.loop=0;for(int j=0;j<3;++j)absolute.rates[j]=expected.env.rates[j];
  int total=sr*2;for(int i=0;i<total;++i){double bpm=i<sr?125:300;bool gate=i<total-sr/4;if(!gate&&i==total-sr/4){expected.env.release();env.stage=2;env.progress=0;env.start=env.value;}
   float x=runtime.next(env,absolute.rates,curve,.35f,cycle,mode,division,bpm,sr,gate,[&]{absolute.value=env.value;absolute.start=env.start;absolute.progress=env.progress;absolute.stage=env.stage;absolute.next();env.value=absolute.value;env.start=absolute.start;env.progress=absolute.progress;env.stage=absolute.stage;});float y=expected.next(bpm);check(std::memcmp(&x,&y,4)==0,"production sync differs from approved research");++samples;
  }++cases;
 }
 int parity=0;
 for(int sr:{48000,96000})for(int u:{1,2,4,8})for(int loop:{0,1,2})for(int source:{0,1}){
  auto old=std::make_unique<xs::AcceptedEngine>();auto now=std::make_unique<xs::Engine>();xs::State s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Voices]=1;s[xs::Unison]=(u==1?0:u==2?1:u==4?2:3)/3.;s[xs::Loop2]=loop/2.;s[17]=.35;s[15]=.2;s[16]=.3;s[18]=.25;s[20]=.1;s[xs::Curve2]=.5;s[23]=.25;
  if(source){s[xs::oscParam(0,0)]=s[xs::oscParam(1,0)]=.5;s[xs::oscParam(0,1)]=20./65535;s[xs::oscParam(1,1)]=21./65535;}
  old->state=now->state=s;old->setAssets(&xs::table::factoryBank());now->setAssets(&xs::table::factoryBank());old->reset(sr);now->reset(sr);
  for(int i=0;i<24000;++i){auto events=[&](auto&e){if(i%64==0)e.transport(125,true,i*125./(60*sr),true,true);if(i==17||i==123||i==999)e.note(60+i%12,true,.7f,i);if(i==6000)e.set(18,.4);if(i==12000)e.allOff();if(i==16000)e.note(67,true,.7f,2);};events(*old);events(*now);old->next();now->next();float a=old->outputLeft(),b=now->outputLeft(),c=old->outputRight(),d=now->outputRight();check(std::memcmp(&a,&b,4)==0&&std::memcmp(&c,&d,4)==0,"legacy full audio changed");}++parity;
 }
 auto s=xs::defaults();s[xs::Eg2Sync]=1;s[xs::Eg2Rate]=1;s[xs::VcfRoute]=1;auto bytes=xs::encode(s);xs::State decoded;check(xs::decode(bytes.data(),bytes.size(),decoded)&&s==decoded,"new schema roundtrip");
 // Construct the exact old XSED7 parameter count without new fields.
 auto old=xs::defaults();auto b=xs::encode(old);size_t removed=(xs::Count-xs::PreDualCount)*8;const size_t oldEnd=40+xs::PreDualCount*8;b.erase(b.begin()+oldEnd,b.begin()+oldEnd+removed);auto put=[&](size_t at,uint32_t n){for(int i=0;i<4;++i)b[at+i]=uint8_t(n>>(8*i));};put(12,uint32_t(b.size()));put(16,xs::PreDualCount);put(36,xs::PreDualCount*8);check(xs::decode(b.data(),b.size(),decoded),"old XSED7 rejected");check(decoded[xs::Eg2Sync]==0&&decoded[xs::VcfRoute]==0,"new defaults leaked into old state");
 std::cout<<"PASS sync cases="<<cases<<" exact samples="<<samples<<" legacy full-audio cases="<<parity<<" state fallback/roundtrip; Count="<<xs::Count<<" Eg2Sync="<<xs::Eg2Sync<<" Eg2Rate="<<xs::Eg2Rate<<" Bfirst="<<xs::VcfBCutoff<<" Route="<<xs::VcfRoute<<"\n";return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
