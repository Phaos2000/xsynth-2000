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
// The host can represent only the existing named rate divisions. Preserve
// every raw ARPS value, but refuse unsupported live activations before the
// scheduler sees them. Full-document restore remains PARM-authoritative.
enum class SlotReason : uint8_t { None, UnsupportedRate, RecalledWithHostRate };
struct SlotStatus {
  int active=0,requested=0,queued=-1;
  SlotReason reason=SlotReason::None;
  constexpr uint32_t pack()const{return uint32_t(active)|(uint32_t(requested+1)<<2)|(uint32_t(queued+1)<<5)|(uint32_t(reason)<<8);}
  static constexpr SlotStatus unpack(uint32_t v){return {int(v&3u),int((v>>2)&7u)-1,int((v>>5)&7u)-1,SlotReason((v>>8)&3u)};}
  static constexpr bool valid(uint32_t v){auto s=unpack(v);return (v>>10)==0&&s.requested>=-1&&s.requested<4&&s.queued>=-1&&s.queued<4&&int(s.reason)<=int(SlotReason::RecalledWithHostRate);}
};
inline const char* slotStatusMessage(SlotReason reason){
  switch(reason){
    case SlotReason::UnsupportedRate:return "Slot not activated: unsupported saved rate. Convert to a named rate or enable KEEP SETTINGS.";
    case SlotReason::RecalledWithHostRate:return "Saved custom rate retained in pattern data; playback uses recalled host rate. Convert to a named rate or enable KEEP SETTINGS.";
    default:return "";
  }
}
struct SlotSelection {
  int requested=0;
  SlotReason reason=SlotReason::None;
  static bool unsupported(const Engine&arp,int k){const auto&p=(k==arp.slot()?arp.pattern:arp.slots[k]).play;return !arp.keepSettings&&p.valid&&slotRateIndex(p.stepBeats)<0;}
  void restore(const Engine&arp){requested=arp.slot();reason=unsupported(arp,requested)?SlotReason::RecalledWithHostRate:SlotReason::None;}
  void request(Engine&arp,int k){
    if(k<0||k>=int(arp.slots.size()))return;
    requested=k;
    if(k!=arp.slot()&&unsupported(arp,k)){
      // The most recent rejected request cancels any earlier pending switch.
      arp.selectSlot(arp.slot());reason=SlotReason::UnsupportedRate;return;
    }
    arp.selectSlot(k);
    reason=k==arp.slot()&&unsupported(arp,k)?SlotReason::RecalledWithHostRate:SlotReason::None;
  }
  SlotStatus status(const Engine&arp)const{return {arp.slot(),requested,arp.queued(),reason};}
};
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
      else after.stepBeats=before.stepBeats; // Defensive: host preflight normally refuses this slot.
    }
  }
};
}
