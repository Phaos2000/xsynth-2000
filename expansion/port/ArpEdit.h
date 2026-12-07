// GPL-2.0-or-later. Slot-specific editor operations, off the audio thread.
// One validated request changes only its named authoring field; no PARM
// refresh, no voice reset, no whole-patch replacement.
#pragma once
#include "DocumentAssets.h"
#include "ArpState.h"
#include "ArpSlotHost.h"
#include "ArpLearnCapture.h"
namespace xs::arp::edit {
inline constexpr int EditorSteps=16;
inline bool editablePattern(const Pattern&p){
  if(p.length>EditorSteps)return false;
  for(int lane=0;lane<LaneCount;++lane)if(p.len(lane)>EditorSteps)return false;
  return true;
}
enum class Kind:int{Pattern,Name,KeepSettings,ConvertRate,LearnedChord};
struct Request {
  Kind kind=Kind::Pattern;int slot=0;
  Pattern pattern{};table::ArpName name{};bool keep=false;int rate=0;UserChordMemory chord{};
};
struct Changes {unsigned slots=0;bool keep=false;unsigned chords=0;};
inline bool validSlot(const Request&r){return r.slot>=0&&r.slot<(r.kind==Kind::LearnedChord?UserChords:4);}
inline bool apply(table::Document&doc,const Request&r,Changes&changes){
  changes={};
  if(!validSlot(r))return false;
  if(r.kind==Kind::Name){doc.arpNames[r.slot]=r.name;return true;}
  Patch p=doc.arp?*doc.arp:Patch{};
  switch(r.kind){
    case Kind::Pattern:
      // A 16-cell editor cannot alter/truncate existing extended patterns,
      // including a forged bulk edit. Saved play settings are independent.
      if(!editablePattern(p.slots[r.slot])||!editablePattern(r.pattern))return false;
      {
        const auto saved=p.slots[r.slot];p.slots[r.slot]=r.pattern;p.slots[r.slot].play=saved.play;
        for(int i=EditorSteps;i<MaxSteps;++i)p.slots[r.slot].steps[i]=saved.steps[i]; // unseen cells never change
      }
      changes.slots=1u<<r.slot;break;
    case Kind::LearnedChord:if(!learn::valid(r.chord))return false;p.chords[r.slot]=r.chord;changes.chords=1u<<r.slot;break;
    case Kind::KeepSettings:p.keepSettings=r.keep;changes.keep=true;break;
    case Kind::ConvertRate:
      // Explicit authoring conversion only, never a raw-rate snap in playback.
      if(r.rate<0||r.rate>stepsFor(ArpRate)||!p.slots[r.slot].play.valid)return false;
      p.slots[r.slot].play.stepBeats=float(ArpRateBeats[r.rate]);changes.slots=1u<<r.slot;break;
    default:return false;
  }
  if(!state::valid(p))return false;
  doc.arp=std::make_shared<const Patch>(p);return true;
}
// Controller and component exchange a bounded v1 wire message, not C++
// structs. The Pattern body reuses ARPS v1's tested canonical validation.
inline std::vector<uint8_t> encode(const Request&r){
  if(!validSlot(r))return {};
  std::vector<uint8_t>out{1,uint8_t(r.kind),uint8_t(r.slot)};
  switch(r.kind){
    case Kind::Pattern:{Patch p;p.slots[r.slot]=r.pattern;auto b=state::encode(p);out.insert(out.end(),b.begin(),b.end());break;}
    case Kind::Name:{auto name=r.name.text();out.insert(out.end(),name.begin(),name.end());break;}
    case Kind::LearnedChord:{auto bits=learn::pack(r.chord);if(!bits)return {};for(int i=0;i<7;++i)out.push_back(uint8_t(bits>>(8*i)));break;}
    case Kind::KeepSettings:out.push_back(r.keep?1:0);break;
    case Kind::ConvertRate:if(r.rate<0||r.rate>stepsFor(ArpRate))return {};out.push_back(uint8_t(r.rate));break;
    default:return {};
  }
  return out;
}
inline bool decode(const uint8_t*p,size_t n,Request&out){
  if(!p||n<3||p[0]!=1||p[1]>uint8_t(Kind::LearnedChord))return false;
  Request r;r.kind=Kind(p[1]);r.slot=p[2];if(!validSlot(r))return false;p+=3;n-=3;
  switch(r.kind){
    case Kind::Pattern:{Patch a;if(!state::decode(p,n,state::Version,a))return false;r.pattern=a.slots[r.slot];break;}
    case Kind::Name:if(n>table::ArpName::MaxBytes||!r.name.set(std::string(reinterpret_cast<const char*>(p),n)))return false;break;
    case Kind::LearnedChord:{if(n!=7)return false;uint64_t bits=0;for(int i=0;i<7;++i)bits|=uint64_t(p[i])<<(8*i);if(!learn::unpack(bits,r.chord))return false;break;}
    case Kind::KeepSettings:if(n!=1||p[0]>1)return false;r.keep=p[0]!=0;break;
    case Kind::ConvertRate:if(n!=1||p[0]>stepsFor(ArpRate))return false;r.rate=p[0];break;
  }
  out=r;return true;
}
inline void audioApply(Engine&arp,SlotSelection&selection,const Patch&p,Changes edits){
  if(edits.keep)arp.keepSettings=p.keepSettings;
  for(int slot=0;slot<4;++slot)if(edits.slots&(1u<<slot))arp.editSlot(slot,p.slots[slot]);
  for(int k=0;k<UserChords;++k)if(edits.chords&(1u<<k))arp.setUserChord(k,p.chords[k].intervals.data(),p.chords[k].count);
  if(edits.slots||edits.keep)selection.revalidateAfterEdit(arp);
}
}
