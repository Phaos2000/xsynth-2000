// GPL-2.0-or-later. New-default versus explicit historical gain semantics.
#include "NewInstanceDefaults.h"
#include "InitState.h"
#include "FactoryData.h"
#include <iostream>
#include <memory>
void check(bool b,const char*s){if(!b)throw std::runtime_error(s);}
float historicalGain(double n,bool legacy){double exponent=1/(2*std::log10(2.));if(!legacy)return std::pow(float(n),float(exponent));float w=float(n)*100;int i=std::min(99,int(w));float a=float(std::pow(i/100.,exponent)),b=float(std::pow((i+1)/100.,exponent));return a+(b-a)*(w-i);}
int main(){try{
 auto legacy=xs::defaults(),fresh=xs::newInstanceState();check(legacy[23]==.5,"historical defaults reinterpreted");check(xs::specs[23].initial==.5,"decoder-spec default changed");check(xs::NominalAmpDefault==.5&&fresh[23]==.5,"selected new default");for(int i=0;i<xs::PreAuditCount;++i)if(i!=23&&i!=xs::Keytrack)check(fresh[i]==legacy[i],"unrelated startup default changed");/* Keytrack: HZ cutoff law starts untracked (audit) *//* IDs >= PreAuditCount: audit appendix, on for new instances by design */check(xs::factory::initState()[23]==.5,"INIT nominal default");
 int cases=0;for(bool expanded:{false,true})for(double amp:{0.,.001,.01,.1,.25,.3,.5,.625,.75,.875,1.}){
  auto s=legacy;if(expanded)s[xs::VoiceMode]=1;s[23]=amp;auto bytes=xs::encode(s);xs::State decoded;check(xs::decode(bytes.data(),bytes.size(),decoded)&&decoded==s,"explicit saved values changed");
  auto level=std::make_unique<xs::Engine>(),unity=std::make_unique<xs::Engine>();level->state=decoded;s[23]=1;unity->state=s;level->reset(48000);unity->reset(48000);level->note(60,true,.7,1);unity->note(60,true,.7,1);float g=historicalGain(amp,!expanded);
  for(int i=0;i<4096;++i){level->next();unity->next();check(std::abs(level->outputLeft()-unity->outputLeft()*g)<2e-6,"AMP gain law changed");if(!amp)check(level->outputLeft()==0,"zero not mute");if(amp==1)check(level->outputLeft()==unity->outputLeft(),"unity not exact");}++cases;
 }
 for(const auto&p:xs::factory::Presets){auto bytes=xs::encode(p.state);xs::State decoded;check(xs::decode(bytes.data(),bytes.size(),decoded)&&decoded==p.state,"factory explicit AMP/state changed");}
  std::cout<<"PASS new instance/INIT50%, historical defaults50%, "<<cases<<" actual legacy/expanded gain checks, all50 factory state roundtrips\n";return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
