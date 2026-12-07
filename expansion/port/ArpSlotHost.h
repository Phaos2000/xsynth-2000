// GPL-2.0-or-later. Fixed, sample-stamped bridge between live ARP slot selection and VST parameters.
#pragma once
#include "Arp.h"
#include "ExpansionParameters.h"
namespace xs::arp {
inline constexpr std::array<int,7> SlotPlayIds={ArpOrder,ArpOctaves,ArpOctOrder,ArpRate,ArpGate,ArpSwing,ArpVelocity};
inline unsigned slotPlayBit(int id){for(unsigned k=0;k<SlotPlayIds.size();++k)if(id==SlotPlayIds[k])return 1u<<k;return 0;}
// Rate is discrete in the VST parameter. Accept the float serialization of
// each supported division, but never silently snap an unsupported custom rate.
inline int slotRateIndex(double beats){
  for(int i=0;i<=stepsFor(ArpRate);++i)if(std::abs(beats-ArpRateBeats[i])<=2.e-7*ArpRateBeats[i])return i;
  return -1;
}
inline void setSlotPlayValue(Settings&s,int id,double n){
  switch(id){
    case ArpOrder:s.order=Order(discrete(id,n));break;
    case ArpOctaves:s.octaves=1+discrete(id,n);break;
    case ArpOctOrder:s.octOrder=OctOrder(discrete(id,n));break;
    case ArpRate:s.stepBeats=ArpRateBeats[discrete(id,n)];break;
    case ArpGate:s.gate=arpGate(n);break;
    case ArpSwing:s.swing=arpSwing(n);break;
    case ArpVelocity:s.velocity=VelSource(discrete(id,n));break;
  }
}
struct SlotTransition {
  int offset=-1, slot=0;
  unsigned changed=0;
  std::array<double,SlotPlayIds.size()> base{};
  void reset(){offset=-1;changed=0;}
  template<class Effective>
  void prepare(int off,int active,const Pattern::Play*play,unsigned explicitWrites,const Settings&before,Settings&after,Effective&&effective){
    offset=off;slot=active;changed=0;
    if(!play)return;
    const int rate=slotRateIndex(play->stepBeats);
    base={int(play->order)/double(stepsFor(ArpOrder)),(play->octaves-1)/double(stepsFor(ArpOctaves)),
      int(play->octOrder)/double(stepsFor(ArpOctOrder)),rate<0?0.:rate/double(stepsFor(ArpRate)),
      std::clamp((double(play->gate)-.01)/1.99,0.,1.),std::clamp((double(play->swing)-.5)/.25,0.,1.),int(play->velocity)/double(stepsFor(ArpVelocity))};
    for(unsigned k=0;k<SlotPlayIds.size();++k){
      const int id=SlotPlayIds[k];
      if((explicitWrites&(1u<<k))!=0){
        switch(id){
          case ArpOrder:after.order=before.order;break;
          case ArpOctaves:after.octaves=before.octaves;break;
          case ArpOctOrder:after.octOrder=before.octOrder;break;
          case ArpRate:after.stepBeats=before.stepBeats;break;
          case ArpGate:after.gate=before.gate;break;
          case ArpSwing:after.swing=before.swing;break;
          case ArpVelocity:after.velocity=before.velocity;break;
        }
      }else if(id!=ArpRate||rate>=0){changed|=1u<<k;setSlotPlayValue(after,id,effective(id,base[k]));}
      // Unsupported rate stays raw in the scheduler as before, with no fake
      // PARM value. A host policy is required before this case can be fixed.
    }
  }
};
}
