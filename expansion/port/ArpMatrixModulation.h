// GPL-2.0-or-later. Global ARP modulation sampled from deterministic performance sources.
#pragma once
#include "ExpansionParameters.h"
#include "Arp.h"
#include <cstdint>

namespace xs::arp::matrix {
using Targets=std::array<uint8_t,MatrixSlots>;
inline unsigned targetMask(const Targets&targets) {
  unsigned mask=0;
  for(int i=0;i<MatrixSlots;++i)if(arpDestination(targets[i]))mask|=1u<<i;
  return mask;
}
struct Values {
  std::array<double,3> amount{}; // gate, chance, accent
  double rateOffset=0., swingOffset=0.;
  void setGrid(Settings&settings) const {
    settings.matrixRateOffset=rateOffset;
    settings.matrixSwingOffset=swingOffset;
  }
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
    const double amount=state[matrixId(i,2)]*2-1;
    if(amount==0||!std::isfinite(amount))continue;
    const int source=effectiveSource(state,i);
    if(source==0||!arpMatrixSourceAllowed(source))continue;
    // Exactly the existing matrix polarities. No arbitrary voice choice and
    // no direct ARP->ARP recurrence. Previous-rendered-sample LFO values.
    const double signal=source==1?lfo(0):source>=11?lfo(source-10):
      source==6?state[31]:source==7?state[Pressure]:source==8?state[30]*2-1:1.;
    if(!std::isfinite(signal))continue;
    const double offset=amount*std::clamp(signal,-1.,1.);
    if(target==ArpRateDestination)v.rateOffset+=offset;
    else if(target==ArpSwingDestination)v.swingOffset+=offset;
    else v.amount[target-ArpDestinationFirst]+=offset;
  }
  return v;
}
inline bool affectsChunk(int id,unsigned targetSlots,unsigned amountSlots,unsigned sources){
  if(id==31)return (sources&(1u<<6))!=0; // wheel
  if(id==Pressure)return (sources&(1u<<7))!=0;
  if(id==30)return (sources&(1u<<8))!=0; // bend
  if(sourceExtension(id))return (targetSlots&(1u<<(id-SourceExtensionFirst)))!=0;
  if(arpSourceExtension(id))return (targetSlots&(1u<<(id-ArpSourceFirst)))!=0;
  const int slot=matrixSlot(id);
  if(slot<0)return false;
  if(id==matrixId(slot))return (targetSlots&(1u<<slot))!=0;
  return id==matrixId(slot,2)&&(amountSlots&(1u<<slot))!=0;
}
// ARP precomputes events before rendering their audio. A contributing LFO
// needs the preceding rendered sample, even on a timing-only route: a new
// note or transport restart can start a pair anywhere in this chunk.
template<class S,class Lane>
inline int limitedChunk(int n,const S&state,unsigned mask,const Lane*lanes,int count,int sample,
                        bool preserveInputBoundaries=false){
  if(n<=1||!mask||state[ArpState]<=0)return n;
  unsigned amountSlots=0,sources=0;
  for(int i=0;i<MatrixSlots;++i)if(mask&(1u<<i)){
    const bool hasDepth=state[matrixId(i,2)]!=.5;
    if(!count&&!hasDepth)continue;
    const int source=effectiveSource(state,i);
    if(!source||!arpMatrixSourceAllowed(source))continue;
    amountSlots|=1u<<i; // an amount edit can activate a zero-depth route
    if(!hasDepth)continue;
    if(source==1||(source>=11&&source<=13))return 1;
    sources|=1u<<source;
  }
  for(int i=0;i<count;++i){
    const auto&lane=lanes[i];
    if(!lane.available||lane.id==MidiExpression)continue; // CC11 reaches ARP only through a MORPH tick
    if(!preserveInputBoundaries&&!affectsChunk(lane.id,mask,amountSlots,sources))continue;
    if(lane.continuous)return 1;
    n=std::min(n,std::max(1,lane.offset-sample));
  }
  return n;
}
}
