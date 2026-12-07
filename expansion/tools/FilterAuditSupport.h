// GPL-2.0-or-later. Offline reference filters; not included by the plugin.
#pragma once
#include "Core.h"
#include <memory>
#include <stdexcept>
namespace filterAudit {
enum Model {Current,Historical,Tpt,CascadeMatch,TptCalibrated,HistoricalHybrid};
inline constexpr const char*Names[]={"CURRENT","SAFE_CHAMBERLIN","PURE_TPT","LP24_MATCH_LP12","TPT_CALIBRATED","HISTORICAL_HYBRID"};
inline double ratio(double d,int stages){double b=d*d-2;return std::sqrt((-b+std::sqrt(b*b+4*(std::pow(2.,1./stages)-1)))/2);}
inline void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
}
namespace xs {struct DspValidationProbe {
 using ProductionVoice=Engine::Voice;
 struct Voice:ProductionVoice {float filter[4]{},g=0,highBlend=0;};
 static void configure(Voice&v,float cutoff,float resonance,float sr,int type,int stages,int model){
  cutoff=std::clamp(cutoff,0.f,.49f*sr);v.damping=std::clamp(float(physical(22,resonance)),.005f,2.f);v.types.reset(type);v.slope.reset(stages-1);
  if(model==filterAudit::CascadeMatch&&type==0&&stages==2)cutoff=std::min(.49f*sr,cutoff*float(filterAudit::ratio(v.damping,1)/filterAudit::ratio(v.damping,2)));
  v.g=std::min(.825f,float(2*Pi)*cutoff/sr);v.highG=highcut::coefficient(cutoff,sr);v.highBlend=highcut::weight(cutoff,sr);
  if(model==filterAudit::TptCalibrated&&type==0)v.highG/=float(filterAudit::ratio(v.damping,stages));
  if(model==filterAudit::Current){float nominal=v.damping;v.highG=highcut::productionCoefficient(cutoff,sr,nominal,type,stages);v.damping=highcut::resonanceDamping(nominal);v.resonanceStrength=highcut::resonanceStrength(nominal);v.highBlend=1;}
 }
 static float sample(Engine&e,Voice&v,float input,int model){
  if(model==filterAudit::Current)return e.filter(v,input);
  int stages=v.slope.target+1,type=v.types.target;
  float original=input;
  if(model==filterAudit::Historical||model==filterAudit::HistoricalHybrid||model==filterAudit::CascadeMatch){for(int s=0;s<stages;++s){float&band=v.filter[s*2],&low=v.filter[s*2+1];low=Engine::flush(low+v.g*band);float high=input-low-v.damping*band;band=Engine::flush(band+v.g*high);float outputs[]={low,high,band,low+high};input=outputs[type];}if(model==filterAudit::Historical)return input;}
  float lowPath=input;if(model==filterAudit::HistoricalHybrid||model==filterAudit::CascadeMatch)input=original;
  for(int s=0;s<stages;++s){float outputs[4]{};highcut::stage(input,v.highG,v.damping,v.highFilter+s*2,outputs);input=outputs[type];}
  return model==filterAudit::HistoricalHybrid||model==filterAudit::CascadeMatch?lowPath*(1-v.highBlend)+input*v.highBlend:input;
 }
 static float worstState(const Voice&v){float high=0;for(float x:v.filter)high=std::max(high,std::abs(x));for(float x:v.highFilter)high=std::max(high,std::abs(x));return high;}
 static bool finite(const Voice&v){for(float x:v.filter)if(!std::isfinite(x))return false;for(float x:v.highFilter)if(!std::isfinite(x))return false;return true;}
 static void reset(Voice&v){v.filter[0]=v.filter[1]=v.filter[2]=v.filter[3]=0;v.highFilter[0]=v.highFilter[1]=v.highFilter[2]=v.highFilter[3]=0;}
 static void mapping(Engine&e,int note,float tracking,double normalized){e.state=defaults();e.state[VoiceMode]=1;e.state[Keytrack]=tracking;e.state[21]=normalized;e.reset(e.sr);e.note(note,true,1,1);for(int i=0;i<2048;++i)e.next();}
 static const ProductionVoice&first(const Engine&e){return e.pool[0];}
 static auto&first(Engine&e){return e.pool[0];}
 static float request(const Engine&e){return e.pool[0].cachedCutoff;}
 static float lfo(const Engine&e){return e.lfoValue;}
 static void controlOnce(Engine&e,Voice&v,float lfo,float eg1,float eg2,const std::array<float,DestinationCount>&dest){e.updateFilterControl(v,lfo,dest.data(),eg1,eg2);}
 static void prepare(Engine&e){e.prepare();}
 static void advanceCoefficients(ProductionVoice&v){v.damping=std::clamp(v.damping+v.dampingStep,-.04f,2.f);v.resonanceStrength=std::clamp(v.resonanceStrength+v.resonanceStep,0.f,1.f);v.highG=std::max(0.f,v.highG+v.highStep);}
 static float raw(float p,int w,float pw){return Engine::raw(p,w,pw);}
 static void lanes(Voice**v,const Voice&note,const float*in,float*out){Engine::PreparedVoice prepared[4];for(int i=0;i<4;++i)prepared[i]={in[i],1};ProductionVoice*lanes[4]={v[0],v[1],v[2],v[3]};Engine::filterBatch<4>(lanes,prepared,static_cast<const ProductionVoice&>(note),out);}
 static size_t engineBytes(){return sizeof(Engine);}
 static unsigned faults(const Engine&e){return e.numericalFaults;}
 static float sharedSample(Engine&e,ProductionVoice&v,const ProductionVoice&note,float input){return e.filter(v,input,&note);}
};}
