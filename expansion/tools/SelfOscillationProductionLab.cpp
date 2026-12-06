// GPL-2.0-or-later. Full production note/control/VCA self-oscillation evidence.
#include "FilterAuditSupport.h"
#include <fstream>
#include <filesystem>
#include <iostream>
#include <iomanip>
#include <xmmintrin.h>
int main(int argc,char**argv){try{
 if(argc!=2&&argc!=3)return 2;_mm_setcsr(_mm_getcsr()|0x8040);std::filesystem::path out=argv[1];std::filesystem::create_directories(out);
 if(argc==3){
  auto e=std::make_unique<xs::Engine>();std::ofstream csv(out/"endurance.csv");csv<<"rate,type,stages,hz,seconds,peak,state_peak,last_rms,previous_rms\n"<<std::setprecision(12);
  for(int sr:{48000,192000})for(int type=0;type<4;++type)for(int stages:{1,2})for(float hz:{20.f,440.f,float(sr)*.49f}){
   xs::DspValidationProbe::Voice v;xs::DspValidationProbe::configure(v,hz,1,sr,type,stages,0);double peak=0,state=0,last=0,previous=0;
   double bound=1/xs::highcut::radialAlpha(v.highG,v.resonanceStrength);
   for(int i=0;i<sr*30;++i){float y=xs::DspValidationProbe::sample(*e,v,i==0?.01f:0,0);filterAudit::check(std::isfinite(y)&&xs::DspValidationProbe::finite(v),"Endurance nonfinite");peak=std::max(peak,double(std::abs(y)));state=std::max(state,double(xs::DspValidationProbe::worstState(v)));
    if(i>=sr*29)last+=double(y)*y;else if(i>=sr*28)previous+=double(y)*y;
   }
   filterAudit::check(state*state<=bound*1.001&&std::abs(std::sqrt(last/previous)-1)<.005,"Endurance bound/level drift");
   csv<<sr<<','<<type<<','<<stages<<','<<hz<<",30,"<<peak<<','<<state<<','<<std::sqrt(last/sr)<<','<<std::sqrt(previous/sr)<<'\n';
  }
  std::cout<<"PASS 48 production 30-second endurance cases: all modes/slopes, low/mid/near-Nyquist,48/192k; bounded histories and sustained amplitude\n";return 0;
 }
 std::ofstream csv(out/"musical-notes.csv"),raw(out/"listening.f32",std::ios::binary),index(out/"listening.csv");uint64_t offset=0;xs::table::Document empty;
 csv<<"rate,stages,note,tracking,tune_case,actual_request_hz,measured_hz,cents_error,early_rms,steady_rms,terminal_peak,faults\n"<<std::setprecision(12);
 index<<"stages,note,frames,sample_rate,offset_bytes\n";
 for(int sr:{44100,48000,96000,192000})for(int stages:{1,2})for(int note:{36,48,69,72,84})for(float tracking:{0.f,.5f,1.f})for(int tune=0;tune<3;++tune){
  auto e=std::make_unique<xs::Engine>();e->setAssets(&xs::table::factoryBank(),&empty);auto&s=e->state;s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Keytrack]=tracking;s[21]=.02;s[22]=1;s[28]=stages-1;s[23]=.5;
  if(tune==1)s[xs::MasterTune]=1;if(tune==2){s[30]=.75;s[xs::BendRange]=12/24.;}
  e->reset(sr);e->note(note,true,.7f,1);double first=0,last=0,energy=0,early=0,terminal=0,request=0;int crossings=0;float previous=0;bool emit=sr==48000&&tracking==1&&tune==0&&(note==36||note==69||note==84);
  for(int i=0;i<sr*8;++i){if(i==sr/4)for(int o=0;o<2;++o)e->set(xs::oscParam(o,0),1);if(i==sr*29/4)e->note(note,false,0,1);
   float y=e->next();filterAudit::check(std::isfinite(y)&&!xs::DspValidationProbe::faults(*e),"Musical self-oscillation fault");
   if(i==sr)request=xs::DspValidationProbe::request(*e);
   if(i>=sr&&i<sr*5/2)early+=double(y)*y;
   if(i>=sr*6&&i<sr*7){energy+=double(y)*y;if(previous<0&&y>=0){double t=i-1-double(previous)/(y-previous);if(!crossings)first=t;last=t;++crossings;}}
   if(i>sr*79/10)terminal=std::max(terminal,double(std::abs(y)));previous=y;if(emit)raw.write(reinterpret_cast<char*>(&y),4);
  }
  double hz=crossings>1?(crossings-1)*sr/(last-first):0,cents=hz>0?1200*std::log2(hz/request):1e10,rms=std::sqrt(energy/sr);
  csv<<sr<<','<<stages<<','<<note<<','<<tracking<<','<<tune<<','<<request<<','<<hz<<','<<cents<<','<<std::sqrt(early/(sr*1.5))<<','<<rms<<','<<terminal<<','<<xs::DspValidationProbe::faults(*e)<<'\n';
  filterAudit::check(std::abs(cents)<.6&&rms>.04&&rms<.14&&terminal<1e-7,"Full note tuning/sustain/VCA release mismatch");
  if(emit){index<<stages<<','<<note<<','<<sr*8<<','<<sr<<','<<offset<<'\n';offset+=uint64_t(sr)*8*4;}
 }
 std::cout<<"PASS 360 real production notes: four rates, LP12/24, 0/50/100% tracking, master tune/bend; oscillation after excitation removal and real EG release\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
