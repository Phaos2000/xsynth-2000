// GPL-2.0-or-later. Non-grid global ARP modulation. No voice-derived sources.
#pragma once
#include "ExpansionParameters.h"
#include <cstdint>

namespace xs::arp::matrix {
using Targets=std::array<uint8_t,MatrixSlots>;
inline unsigned targetMask(const Targets&targets) {
  unsigned mask=0;
  for(int i=0;i<MatrixSlots;++i)if(arpDestination(targets[i]))mask|=1u<<i;
  return mask;
}
struct Values {
  std::array<double,3> amount{};
  // Modulation is an ephemeral normalized offset, applied AFTER base or MORPH.
  // Zero offset returns the input exactly (no conversion/rounding).
  double effective(int id,double base)const{
    int k=id==ArpGate?0:id==ArpChance?1:id==ArpAccent?2:-1;
    if(k<0||amount[k]==0)return base;
    return std::clamp(base+amount[k],0.,1.);
  }
};
template<class S,class Lfo>
inline Values evaluate(const S&state,const Targets&targets,unsigned mask,Lfo&&lfo){
  Values v;
  for(int i=0;i<MatrixSlots;++i)if(mask&(1u<<i)){
    const int target=targets[i];
    if(!arpDestination(target))continue;
    const int source=effectiveSource(state,i);
    const double amount=state[matrixId(i,2)]*2-1;
    if(source==0||amount==0||!std::isfinite(amount)||!arpMatrixSourceAllowed(source))continue;
    // Exactly the existing matrix polarities. No arbitrary voice choice and
    // no direct ARP->ARP recurrence. Previous-rendered-sample LFO values.
    const double signal=source==1?lfo(0):source>=11?lfo(source-10):
      source==6?state[31]:source==7?state[Pressure]:source==8?state[30]*2-1:1.;
    if(std::isfinite(signal))v.amount[target-ArpDestinationFirst]+=amount*std::clamp(signal,-1.,1.);
  }
  return v;
}
// ARP precomputes events before rendering their audio. An active LFO route
// needs single-sample scheduling (using the preceding rendered LFO value).
// Other sources are constant between host automation boundaries; preserve
// batched rendering, but split before any future host write/ramp that could
// change the source/amount/value. Disabled ARP and untagged patches use the
// identical scheduling path as before.
template<class S,class Lane>
inline int limitedChunk(int n,const S&state,unsigned mask,const Lane*lanes,int count,int sample){
  if(!mask||state[ArpState]<=0)return n;
  for(int i=0;i<MatrixSlots;++i)if(mask&(1u<<i)){
    int source=effectiveSource(state,i);
    if((source==1||(source>=11&&source<=13))&&state[matrixId(i,2)]!=.5)return std::min(n,1);
  }
  for(int i=0;i<count;++i){
    const auto&lane=lanes[i];
    if(!lane.available||lane.id==MidiExpression)continue; // CC11 reaches ARP only through a MORPH tick
    if(lane.continuous)return std::min(n,1);
    n=std::min(n,std::max(1,lane.offset-sample));
  }
  return n;
}
}
