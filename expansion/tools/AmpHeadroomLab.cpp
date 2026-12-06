// GPL-2.0-or-later. W17: production engine measurements, no output-law change.
#include "Core.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <xmmintrin.h>
namespace xs {struct DspValidationProbe {
 static float gain(const Engine&e){return e.gain;}static float left(const Engine&e){return e.preOutputLeft;}
 static float right(const Engine&e){return e.preOutputRight;}static unsigned faults(const Engine&e){return e.numericalFaults;}
 static size_t engineBytes(){return sizeof(Engine);}static size_t voiceBytes(){return sizeof(Engine::Voice);}
};}
struct Case{int source=0,unison=0,notes=1,note=48;float resonance=0,width=0;int interaction=0;bool moving=false,release=false,repeat=false;float cutoff=.02f;};
int main(int argc,char**argv){try{
 if(argc!=2)return 2;_mm_setcsr(_mm_getcsr()|0x8040);std::filesystem::path out=argv[1];std::filesystem::create_directories(out);
 const auto&bank=xs::table::factoryBank();xs::table::Document users;std::vector<float>samples(256*16);
 for(int f=0;f<16;++f)for(int i=0;i<256;++i)samples[f*256+i]=float(.5*std::sin(2*xs::Pi*i/256)+.2*f/15.*std::sin(2*xs::Pi*7*i/256));
 users.slots[0]=xs::table::prepareUser(std::move(samples),256,16,"W17 original USER control");
 std::vector<Case>cases;
 for(int u=0;u<4;++u)for(int notes:{1,4,16})for(float r:{0.f,.9f,.98f,1.f})cases.push_back({0,u,notes,48,r,float((u+notes)%2)});
 for(int source=1;source<7;++source)for(int notes:{1,4})cases.push_back({source,notes==1?0:3,notes,48,1,float(source%2),0,source>=3});
 for(int pitch:{24,84})for(int source:{0,3,5})cases.push_back({source,3,4,pitch,.98f,1,0,source>=3});
 for(int interaction:{1,2,3,4,5})cases.push_back({5,3,4,48,1,1,interaction,true});
 for(int source:{0,5})cases.push_back({source,3,16,48,1,1,0,true,true});
 cases.push_back({5,3,4,72,1,1,0,false,false,true});
 for(int notes:{1,4,16})for(float r:{0.f,.9f,.98f,1.f}){Case c{0,3,notes,48,r,1};c.cutoff=1;cases.push_back(c);}
 for(int source:{3,4,5,6})for(float r:{0.f,1.f}){Case c{source,3,4,48,r,1};c.cutoff=1;cases.push_back(c);}
 std::ofstream csv(out/"amp-headroom.csv"),raw(out/"amp100-stereo.f32",std::ios::binary),index(out/"raw-index.csv");uint64_t offset=0;
 csv<<"case,source,unison,notes,note,resonance,width,interaction,moving,release,repeat,cutoff,amp,actual_gain,peak,rms,crest_db,over_samples,channel_samples,scaled_error,finite,faults\n"<<std::setprecision(12);
 index<<"case,source,unison,notes,resonance,frames,sample_rate,channels,offset_bytes\n";
 int id=0;constexpr int frames=96000;
 for(const auto&c:cases){std::vector<float>reference;reference.reserve(frames*2);
  for(double amp:{1.,0.,.25,.5,.75}){
   auto e=std::make_unique<xs::Engine>();e->setAssets(&bank,&users);auto&s=e->state;s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Voices]=1;s[xs::Unison]=c.unison/3.;s[xs::Width]=c.width;s[xs::Detune]=.6;s[23]=amp;s[21]=c.cutoff;s[22]=c.resonance;s[28]=1;s[7]=.5;s[11]=s[17]=1;
   if(c.release)s[12]=s[18]=xs::normalized(12,.5);
   s[24]=2/5.;s[25]=5/5.;s[1]=.25;s[3]=.5;s[xs::Engine1]=s[xs::Engine2]=c.source==1;s[xs::RasterFirst]=s[xs::RasterFirst+1]=c.source==2;
   if(c.source>=3)for(int o=0;o<2;++o){s[xs::oscParam(o,0)]=c.source==6?1:.5;s[xs::oscParam(o,1)]=32/65535.;s[xs::oscParam(o,2)]=0;s[xs::oscParam(o,3)]=.5;s[xs::oscParam(o,4)]=c.source==3?0:c.source==4?.5:1;s[xs::oscParam(o,5)]=1;}
   if(c.interaction){s[xs::XDepth]=.4;s[xs::XMode]=c.interaction==1?.5:c.interaction==2?1:0;s[27]=c.interaction==3;}
   if(c.interaction==4){s[xs::MixerMode]=2/5.;s[7]=.25;}if(c.interaction==5){s[xs::MixerMode]=1/5.;s[7]=.75;}
   e->reset(48000);e->next();float actualGain=xs::DspValidationProbe::gain(*e);constexpr int chord[]={0,4,7,12};
   for(int n=0;n<c.notes;++n)e->note(std::min(120,c.note+chord[n%4]+12*(n/4)),true,.7f,n);
   double peak=0,square=0,error=0;uint64_t overs=0;bool finite=true;
   for(int i=0;i<frames;++i){if(c.moving&&i%128==0)for(int o=0;o<2;++o)e->set(xs::oscParam(o,3),double(i)/frames);
    if(c.repeat&&i>0&&i%11520==0)for(int n=0;n<c.notes;++n)e->note(std::min(120,c.note+chord[n%4]+12*(n/4)),true,.7f,i+n);
    if(c.repeat&&i%11520==9600)for(int n=0;n<c.notes;++n)e->note(std::min(120,c.note+chord[n%4]+12*(n/4)),false,0,(i/11520)*11520+n);
    if(c.release&&i==48000)for(int n=0;n<c.notes;++n)e->note(std::min(120,c.note+chord[n%4]+12*(n/4)),false,0,n);
    e->next();float l=e->outputLeft(),r=e->outputRight();if(l!=xs::DspValidationProbe::left(*e)||r!=xs::DspValidationProbe::right(*e))throw std::runtime_error("Unexpected final output processing");
    for(float x:{l,r}){finite&=std::isfinite(x);peak=std::max(peak,double(std::abs(x)));square+=double(x)*x;overs+=std::abs(x)>1;
     if(amp==1)reference.push_back(x);}
    if(amp!=1){error=std::max(error,double(std::abs(l-reference[i*2]*actualGain)));error=std::max(error,double(std::abs(r-reference[i*2+1]*actualGain)));}
   }
   double rms=std::sqrt(square/(frames*2));csv<<id<<','<<c.source<<','<<xs::UnisonCounts[c.unison]<<','<<c.notes<<','<<c.note<<','<<c.resonance<<','<<c.width<<','<<c.interaction<<','<<c.moving<<','<<c.release<<','<<c.repeat<<','<<c.cutoff<<','<<amp<<','<<actualGain<<','<<peak<<','<<rms<<','<<(rms?20*std::log10(peak/rms):0)<<','<<overs<<','<<frames*2<<','<<error<<','<<finite<<','<<xs::DspValidationProbe::faults(*e)<<'\n';
   if(!finite||xs::DspValidationProbe::faults(*e)||error>2e-5||amp==0&&peak!=0)throw std::runtime_error("AMP scaling/finite contract");
  }
  raw.write(reinterpret_cast<const char*>(reference.data()),reference.size()*4);index<<id<<','<<c.source<<','<<xs::UnisonCounts[c.unison]<<','<<c.notes<<','<<c.resonance<<','<<frames<<",48000,2,"<<offset<<'\n';offset+=reference.size()*4;++id;
 }
 std::ofstream(out/"storage.json")<<"{\"engine_bytes\":"<<xs::DspValidationProbe::engineBytes()<<",\"voice_bytes\":"<<xs::DspValidationProbe::voiceBytes()<<"}\n";
 std::cout<<"PASS "<<cases.size()<<" workloads x five actual AMP values, stereo finite output and downstream gain authority\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
