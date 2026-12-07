// GPL-2.0-or-later. One display/parse law for the classic controls (IDs 0..23)
// plus the continuous LFO rates, MORPH controls and law-dependent readouts,
// shared by the editor and the host text so they
// cannot drift. ASCII only (hosts receive it through fromAscii).
#pragma once
#include "Core.h"
#include "Morph.h"
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
namespace xs::text {
struct Context {
  bool hzLaw=false;double keytrackA=1,keytrackB=0,scale[2]{1,1};
};
template<class S>inline Context context(const S&s){
  Context c;c.hzLaw=s[CutoffLaw]>=.5;c.keytrackA=s[Keytrack];c.keytrackB=s[VcfBKeytrack];
  c.scale[0]=envelopeRangeScale(s[Eg1Range]);c.scale[1]=envelopeRangeScale(s[Eg2Range]);return c;
}
inline bool envelopeTime(int id){return id==9||id==10||id==12||id==15||id==16||id==18;}
inline double envelopeMs(int id,double n,const Context&c){
  return -4605.17/(44100*std::log1p(-physical(id,n)))*c.scale[id>=15];
}
inline double glideMs(double n){double c=physical(8,n);return c>=1?0:-256000/(44100*std::log1p(-c));}
inline void timeText(double ms,char*out,size_t size){if(ms>=1000)std::snprintf(out,size,"%.2f s",ms/1000);else std::snprintf(out,size,"%.1f ms",ms);}
// Filter-depth readouts: percent under the classic law, semitones under HZ.
inline bool filterDepth(int id){return id==6||id==14||id==20;}
inline double depthSemitones(int id,double n){return id==6?n*48:n*96;}
inline bool lfoRate(int id){return lfoBase(id)==4;}
inline bool morphContinuous(int id){return id==MorphPosition||id==MorphYPosition||id==MorphDepth||id==MorphGlide;}
inline bool owns(int id){return (id>=0&&id<24)||id==VcfBCutoff||lfoRate(id)||morphContinuous(id);}
inline double lfoRateNormalized(double hz){return normalized(4,std::max(specs[4].a,hz));}
inline double morphPlain(int id,double n){
  if(id==MorphDepth)return morph::depth(n)*100;
  if(id==MorphGlide)return morph::glideMs(n);
  return n*100;
}
inline double morphFromPlain(int id,double v){
  if(id==MorphDepth)return std::clamp(v/200+.5,0.,1.);
  if(id==MorphGlide)return std::sqrt(std::clamp(v,0.,500.)/500.);
  return std::clamp(v/100,0.,1.);
}
// Returns false for IDs this shared formatter does not own.
inline bool format(int id,double n,const Context&c,char*out,size_t size){
  if(id==21||id==VcfBCutoff){bool b=id==VcfBCutoff;double hz=c.hzLaw?cutoffHzLaw(n):(b?n*22000:440*physical(21,n));
    cutoffText(hz,(b?c.keytrackB:c.keytrackA)!=0,out,size);return true;}
  if(morphContinuous(id)){extraText(id,n,out,size);return true;}
  if(lfoRate(id)){std::snprintf(out,size,"%.2f Hz",physical(4,n));return true;}
  if(id<0||id>=24)return false;
  if(id==0||id==2){std::snprintf(out,size,"%+.1f st",12*std::log2(physical(id,n)));return true;}
  if(id==8){timeText(glideMs(n),out,size);return true;}
  if(envelopeTime(id)){timeText(envelopeMs(id,n,c),out,size);return true;}
  if(filterDepth(id)&&c.hzLaw){std::snprintf(out,size,id==6?"+/-%.1f st":"+%.1f st",depthSemitones(id,n));return true;}
  if(id==5||filterDepth(id)||id==13||id==19){std::snprintf(out,size,"%.1f%%",n*100);return true;}
  std::snprintf(out,size,"%.0f%%",n*100);return true;
}
// Case-insensitive unit match after optional spaces; an empty unit is accepted.
inline bool unit(const char*end,std::initializer_list<const char*>units,const char**matched=nullptr){
  while(*end==' ')++end;
  if(!*end){if(matched)*matched="";return true;}
  for(auto u:units){size_t k=std::strlen(u);bool same=true;for(size_t i=0;i<k;++i)if(std::tolower((unsigned char)end[i])!=std::tolower((unsigned char)u[i])){same=false;break;}
    if(same){const char*rest=end+k;while(*rest==' ')++rest;if(!*rest){if(matched)*matched=u;return true;}}}
  return false;
}
// ARP's percentage strings are physical: gate 1..200%, swing 50..75%,
// chance and accent 0..100%. Keep bare normalized numbers accepted by older
// hosts; do not change existing host parameter IDs or plain mappings.
inline bool isArpPercentage(int id){return id==ArpGate||id==ArpSwing||id==ArpChance||id==ArpAccent;}
inline bool parseArpPercentage(int id,const char*b,double&n){
  if(!isArpPercentage(id)||!b)return false;
  char*end=nullptr;const double v=std::strtod(b,&end);const char*matched=nullptr;
  if(end==b||!std::isfinite(v)||!unit(end,{"%"},&matched))return false;
  if(!*matched){n=std::clamp(v,0.,1.);return true;}
  const double amount=v/100.;
  const double normalized=id==ArpGate?(amount-.01)/1.99:id==ArpSwing?(amount-.5)/.25:amount;
  n=std::clamp(normalized,0.,1.);return true;
}
inline bool parse(int id,const char*b,const Context&c,double&n){
  if(!std::strncmp(b,"+/-",3))b+=3; // bipolar depth readouts
  char*end=nullptr;double v=std::strtod(b,&end);if(end==b||!std::isfinite(v))return false;
  const char*u=nullptr;
  if(id==21||id==VcfBCutoff){
    std::string rest(end);auto at=rest.find("@");if(at!=std::string::npos)rest.resize(at);
    if(!unit(rest.c_str(),{"kHz","Hz"},&u))return false;double hz=v*(u&&!std::strcmp(u,"kHz")?1000:1);
    if(c.hzLaw)n=hz<=20?0:std::clamp(std::log(hz/20)/std::log(1100.),0.,1.);
    else n=std::clamp(hz/22000,0.,1.);
    return true;
  }
  if(morphContinuous(id)){
    if(id==MorphGlide?!unit(end,{"ms","s"},&u):!unit(end,{"%"},&u))return false;
    // Preserve the existing host's unitless normalized input; formatted text
    // and explicit units use the physical values shown by the editor.
    if(!*u){n=std::clamp(v,0.,1.);return true;}
    n=morphFromPlain(id,v*(!std::strcmp(u,"s")?1000.:1.));return true;
  }
  if(lfoRate(id)){if(!unit(end,{"Hz"}))return false;n=lfoRateNormalized(v);return true;}
  if(id<0||id>=24)return false;
  if(id==0||id==2){if(!unit(end,{"st"}))return false;n=normalized(id,std::exp2(v/12));return true;}
  if(id==8||envelopeTime(id)){
    if(!unit(end,{"ms","s"},&u))return false;double ms=v*(u&&!std::strcmp(u,"s")?1000:1);
    if(id==8){n=ms<=0?0:normalized(8,1-std::exp(-256000/(44100*ms)));return true;}
    ms=std::max(ms,1e-3);n=normalized(id,1-std::exp(-4605.17*c.scale[id>=15]/(44100*ms)));return true;
  }
  if(filterDepth(id)&&c.hzLaw){if(!unit(end,{"st"}))return false;n=std::clamp(std::abs(v)/(id==6?48:96),0.,1.);return true;}
  if(!unit(end,{"%"}))return false;n=std::clamp(v/100,0.,1.);return true;
}
// Host plain values in display units (monotonic, exact inverses of each other).
inline double plain(int id,double n,const Context&c){
  if(id==21||id==VcfBCutoff)return c.hzLaw?cutoffHzLaw(n):n*22000;
  if(id==0||id==2)return 12*std::log2(physical(id,n));
  if(lfoRate(id))return physical(4,n);
  if(morphContinuous(id))return morphPlain(id,n);
  if(id==8)return glideMs(n);
  if(envelopeTime(id))return envelopeMs(id,n,c);
  return n*100;
}
inline double fromPlain(int id,double v,const Context&c){
  if(id==21||id==VcfBCutoff)return c.hzLaw?(v<=20?0:std::clamp(std::log(v/20)/std::log(1100.),0.,1.)):std::clamp(v/22000,0.,1.);
  if(id==0||id==2)return normalized(id,std::exp2(v/12));
  if(lfoRate(id))return lfoRateNormalized(v);
  if(morphContinuous(id))return morphFromPlain(id,v);
  if(id==8)return v<=0?0:normalized(8,1-std::exp(-256000/(44100*v)));
  if(envelopeTime(id))return normalized(id,1-std::exp(-4605.17*c.scale[id>=15]/(44100*std::max(v,1e-3))));
  return std::clamp(v/100,0.,1.);
}
}
