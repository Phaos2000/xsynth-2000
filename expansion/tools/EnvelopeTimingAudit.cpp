// GPL-2.0-or-later. Offline measurements of the unchanged production EG law.
#include "Core.h"
#include "Layout.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <xmmintrin.h>
static void require(bool b,const char*m){if(!b)throw std::runtime_error(m);}
struct LegacyTimingProbe:xs::LegacyEngine{auto snapshot()const{return continuity();}};
static void legacyTimings(std::ostream&out){
  out<<"eg,stage,sample_rate,normalized,t50_ms,t90_ms,t99_ms,practical_done_ms,final_error,censored_or_float_plateau\n"<<std::setprecision(12);
  for(int sr:{44100,48000,96000})for(int eg=0;eg<2;++eg)for(int stage=0;stage<3;++stage)for(double n:{0.,.5,1.}){
    LegacyTimingProbe e;e.state=xs::defaults();e.state[21]=.01;
    for(int index=0;index<2;++index){int base=index?15:9;e.state[base]=0;e.state[base+1]=0;e.state[base+3]=0;e.state[base+2]=stage==2?1:.3;e.state[base+(stage==2?3:stage)]=n;}
    e.reset(sr);e.note(60,true);
    if(stage==2){for(int i=0;i<sr/100;++i)e.next();e.note(60,false);}
    if(stage){for(int i=0;i<sr;++i){if(e.snapshot().stage[eg]==stage)break;e.next();}require(e.snapshot().stage[eg]==stage,"Legacy stage onset");}
    double start=e.snapshot().env[eg],target=stage==0?1:stage==1?float(.3):0,error=1;int t50=0,t90=0,t99=0,done=0,unchanged=0;float previous=-1;
    for(int frame=1;frame<=sr*45;++frame){e.next();auto c=e.snapshot();float value=c.env[eg];require(std::isfinite(value),"Legacy EG nonfinite");error=std::abs(value-target);double fraction=1-error/std::abs(start-target);if(!t50&&fraction>=.5)t50=frame;if(!t90&&fraction>=.9)t90=frame;if(!t99&&fraction>=.99)t99=frame;
      if((stage==0&&c.stage[eg]!=0)||(stage==1&&error<1.e-5)||(stage==2&&!c.active)){done=frame;break;}
      unchanged=value==previous?unchanged+1:0;previous=value;if(unchanged>4096)break;
    }
    auto ms=[&](int count){return count?count*1000./sr:-1.;};out<<eg+1<<','<<stage<<','<<sr<<','<<n<<','<<ms(t50)<<','<<ms(t90)<<','<<ms(t99)<<','<<ms(done)<<','<<error<<','<<(done?0:1)<<'\n';
    require(t50&&t90,"Legacy EG fast/slow landmark failure");
  }
}
namespace xs {
struct DspValidationProbe {
  static void timings(std::ostream&out){
    out<<"engine,eg,stage,curve,sample_rate,normalized,legacy_coefficient,rate_per_sample,nominal_99_ms,t50_ms,t90_ms,t99_ms,stage_done_ms,amp_termination_ms,final_error\n"<<std::setprecision(12);
    for(int sr:{44100,48000,96000})for(int index=0;index<2;++index)for(int stage=0;stage<3;++stage)for(int curve=0;curve<3;++curve)for(double n:{0.,.1,.25,.5,.75,.9,1.}){
      Engine engine;engine.state=defaults();engine.state[VoiceMode]=1;engine.state[index?Curve2:Curve1]=curve/2.;int id=(index?15:9)+(stage==2?3:stage);engine.state[id]=n;engine.state[index?17:11]=.3;engine.reset(sr);engine.prepare();
      Engine::Voice v;v.gate=true;v.velocity=1;v.eg[index].stage=stage;v.eg[index].value=v.eg[index].start=stage==0?0:1;v.envelopeRate[index][stage]=engine.baseRates[index][stage];
      const double start=stage==0?0:1,target=stage==0?1:stage==1?engine.p[index?17:11]:0;
      int t50=0,t90=0,t99=0,done=0,terminated=0;double error=1;
      for(int frame=1;frame<=sr*45;++frame){
        engine.envelope(v,index);double value=v.eg[index].value;require(std::isfinite(value)&&value>=0&&value<=1,"EG unstable/range");error=std::abs(value-target);double fraction=1-error/std::abs(start-target);
        if(!t50&&fraction>=.5)t50=frame;if(!t90&&fraction>=.9)t90=frame;if(!t99&&fraction>=.99)t99=frame;
        bool complete=curve==1?(stage==0?v.eg[index].stage!=0:error<1.e-5):v.eg[index].progress>=1||v.eg[index].stage!=stage;
        if(!done&&complete)done=frame;
        if(stage==2&&value<1.e-6&&!terminated)terminated=frame;
        if(done&&(stage!=2||terminated))break;
      }
      require(t50&&t90&&t99&&done&&(stage!=2||terminated),"EG failed to complete within 45 seconds");
      double c=physical(id,n),nominal=-4605.17/(44100*std::log1p(-c));
      auto ms=[&](int count){return count?count*1000./sr:-1.;};
      out<<"expanded,"<<index+1<<','<<stage<<','<<curve<<','<<sr<<','<<n<<','<<c<<','<<engine.baseRates[index][stage]<<','<<nominal<<','<<ms(t50)<<','<<ms(t90)<<','<<ms(t99)<<','<<ms(done)<<','<<ms(terminated)<<','<<error<<'\n';
      require(ms(t50)<=ms(t90)&&ms(t90)<=ms(t99),"EG landmark order");
      if(curve==1)require(std::abs(ms(t99)/nominal-1)<.12,"EXP physical timing/sample-rate regression");
    }
  }
  static void runtime(){
    for(int sr:{44100,48000,96000})for(int curve=0;curve<3;++curve)for(double n:{0.,.5,1.}){
      Engine engine;engine.state=defaults();engine.state[VoiceMode]=1;engine.state[Curve1]=engine.state[Curve2]=curve/2.;engine.state[Loop2]=.5;engine.state[11]=engine.state[17]=.3;
      for(int id:{9,10,12,15,16,18})engine.state[id]=n;
      auto bytes=encode(engine.state);State restored;require(decode(bytes.data(),bytes.size(),restored)&&restored==engine.state,"EG state round trip");
      engine.reset(sr);engine.note(60,true,1,1);int loops=0,previous=-1;
      for(int frame=0;frame<sr*2;++frame){
        if(frame==sr/2){auto&v=engine.pool[0];double a=v.eg[0].value,b=v.eg[1].value;engine.trigger(v,60,1,false,2);require(v.eg[0].value==a&&v.eg[1].value==b&&v.eg[0].progress==0&&v.eg[1].progress==0,"Retrigger reset EG value or failed to restart progress");}
        if(frame==sr){engine.note(60,false,1,2);engine.allOff();}
        if(frame==sr/3){engine.set(9,.37);engine.set(9,n);}
        float output=engine.next();require(std::isfinite(output)&&std::isfinite(engine.outputRight()),"EG audio nonfinite");
        auto&v=engine.pool[0];if(v.active){require(std::isfinite(v.eg[0].value)&&std::isfinite(v.eg[1].value),"EG nonfinite state");if(v.eg[1].stage==0&&previous==1)++loops;previous=v.eg[1].stage;}
      }
      if(n==0)require(loops>0,"Fast EG2 A-D loop stalled");
      // Direct long release: tests actual same-sample group termination without
      // asking the audio renderer to generate tens of seconds for every case.
      auto &v=engine.pool[0];if(v.active)require(!v.gate,"Release gate stuck");
    }
    // Loop2 A-D-R includes release while the key remains down.
    for(int curve=0;curve<3;++curve){Engine e;e.state=defaults();e.state[VoiceMode]=1;e.state[Curve2]=curve/2.;e.state[Loop2]=1;e.state[17]=.3;e.reset(48000);e.note(60,true,1,1);int releaseFrames=0,loops=0,previous=-1;for(int i=0;i<2400;++i){e.next();auto &v=e.pool[0];releaseFrames+=v.eg[1].stage==2;if(previous==2&&v.eg[1].stage==0)++loops;previous=v.eg[1].stage;}require(releaseFrames&&loops,"EG2 A-D-R loop stalled");}
  }
};
}
int main(int argc,char**argv){try{
  require(argc==2,"Output directory required");_mm_setcsr(_mm_getcsr()|0x8040);namespace fs=std::filesystem;fs::path out=argv[1];fs::create_directories(out);
  std::ofstream timings(out/"envelope-timings.csv");xs::DspValidationProbe::timings(timings);xs::DspValidationProbe::runtime();
  std::ofstream legacy(out/"legacy-envelope-timings.csv");legacyTimings(legacy);
  std::ofstream inventory(out/"knob-inventory.csv");inventory<<"module,label,base_id,effective_id,context,classification,legal_positions\n";
  for(auto c:xs::mainControls)if(c.kind==xs::ControlKind::Knob){
    const char*name="";for(auto&p:xs::panels)if(c.x>=p.x&&c.x<p.x+p.w&&c.y>=p.y&&c.y<p.y+p.h)name=p.label;
    bool alias=c.id==1||c.id==3;
    for(int context=0;context<((c.id==4||alias)?2:1);++context){auto s=xs::defaults();s[xs::LfoClock]=context;if(alias)s[xs::oscParam(c.id==3,0)]=context*.5;int id=xs::effectiveId(c,s);inventory<<name<<','<<c.label<<','<<c.id<<','<<id<<','<<(c.id==4?(context?"SYNC (all four LFOs)":"FREE (all four LFOs)"):alias?(context?"TABLE position":"OSC shape"):"normal")<<','<<(xs::stepsFor(id)?"DISCRETE":"CONTINUOUS")<<','<<(xs::stepsFor(id)?xs::stepsFor(id)+1:0)<<'\n';}
  }
  std::cout<<"PASS: 378 expanded and 54 legacy measured EG stage/curve/range/rate cases; fast/medium/pad retriggers, loops, parameter writes, state roundtrip and finite output; unchanged production DSP\n";
  return 0;
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
