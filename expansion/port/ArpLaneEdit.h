// GPL-2.0-or-later. Non-realtime transforms of the visible authored lane.
#pragma once
#include "ArpEdit.h"
#include <tuple>

namespace xs::arp::laneEdit {
enum class Action { Left, Right, Reverse, Copy, Paste, Clear };

struct Clipboard {
  Lane lane=LaneCount;
  int length=0;
  std::array<Step,edit::EditorSteps> cells{};

  bool accepts(Lane dst,int n) const {
    const bool mod=(lane==ModA||lane==ModB)&&(dst==ModA||dst==ModB);
    return n==length&&(lane==dst||mod);
  }
};

// Keep attributes together according to the lane that actually times them.
inline bool copyCell(Step& dst,Lane lane,const Step& src,Lane from){
  auto write=[](auto to,auto source){
    if(to==source)return false;
    to=source;return true;
  };
  switch(lane){
    case Trig:return write(std::tie(dst.on,dst.tie,dst.accent,dst.slide,dst.nudge),
                           std::tie(src.on,src.tie,src.accent,src.slide,src.nudge));
    case Vel:return write(std::tie(dst.vel),std::tie(src.vel));
    case Gate:return write(std::tie(dst.gate),std::tie(src.gate));
    case Prob:return write(std::tie(dst.prob),std::tie(src.prob));
    case CondLane:return write(std::tie(dst.cond,dst.a,dst.b),std::tie(src.cond,src.a,src.b));
    case Ratch:return write(std::tie(dst.ratch,dst.ratchVel,dst.ratchPitch,dst.ratchProb),
                            std::tie(src.ratch,src.ratchVel,src.ratchPitch,src.ratchProb));
    case Note:return write(std::tie(dst.note),std::tie(src.note));
    case ModA:case ModB:
      return write(std::tie(lane==ModA?dst.modA:dst.modB),std::tie(from==ModA?src.modA:src.modB));
    default:return false;
  }
}

// Return true only for an authored change. Copy remains local to this editor.
inline bool apply(Pattern& p,Lane lane,Action op,Clipboard& clipboard){
  if(lane<Trig||lane>=LaneCount||!edit::editablePattern(p))return false;
  const int n=p.len(lane);
  if(op==Action::Copy){
    clipboard.lane=lane;clipboard.length=n;
    std::copy_n(p.steps.begin(),n,clipboard.cells.begin());
    return false;
  }
  if(op==Action::Paste&&!clipboard.accepts(lane,n))return false;
  const auto original=p.steps;
  Step empty;empty.on=false; // Clearing triggers silences the rhythm.
  bool changed=false;
  for(int i=0;i<n;++i){
    switch(op){
      case Action::Left:changed|=copyCell(p.steps[i],lane,original[(i+1)%n],lane);break;
      case Action::Right:changed|=copyCell(p.steps[i],lane,original[(i+n-1)%n],lane);break;
      case Action::Reverse:changed|=copyCell(p.steps[i],lane,original[n-1-i],lane);break;
      case Action::Clear:changed|=copyCell(p.steps[i],lane,empty,lane);break;
      case Action::Paste:changed|=copyCell(p.steps[i],lane,clipboard.cells[i],clipboard.lane);break;
      default:break;
    }
  }
  return changed;
}
}
