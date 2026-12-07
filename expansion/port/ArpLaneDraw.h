// GPL-2.0-or-later. Numeric lane ranges and cross-column stroke interpolation.
// Drawing is confined to the lane picked on pointer-down and its authored length.
#pragma once
#include "ArpPanel.h"
namespace xs::arpUi {
inline int strokeColumn(int x){return std::clamp((x-CellX+CellGap/2)/CellPitch,0,Steps-1);}
inline double strokeValue(arp::Lane lane,int y){
  auto it=std::find(Lanes.begin(),Lanes.end(),lane);
  if(it==Lanes.end())return 0.;
  const auto cell=editCell(int(it-Lanes.begin()),0);
  const double fraction=std::clamp(double(cell.y+cell.h-1-y)/(cell.h-1),0.,1.);
  switch(lane){
    case arp::Vel:return 1+126*fraction;
    case arp::Gate:return y<cell.y?101.:1+99*fraction;
    case arp::Prob:return 100*fraction;
    case arp::Ratch:return 1+7*fraction;
    case arp::Note:return -24+48*fraction;
    case arp::ModA:case arp::ModB:return -100+200*fraction;
    default:return 0.;
  }
}
inline void strokeSet(arp::Pattern& pattern,arp::Lane lane,int i,int value){
  auto& step=pattern.steps[i];
  switch(lane){
    case arp::Trig:step.on=value!=0;break;
    case arp::Vel:step.vel=uint8_t(value);break;
    case arp::Gate:
      step.gate=uint8_t(std::min(value,100));
      if(i<pattern.len(arp::Trig))step.tie=value>100;
      break;
    case arp::Prob:step.prob=uint8_t(value);break;
    case arp::Ratch:step.ratch=uint8_t(value);break;
    case arp::Note:step.note=int8_t(value);break;
    case arp::ModA:step.modA=int8_t(value);break;
    case arp::ModB:step.modB=int8_t(value);break;
    default:break;
  }
}
inline void strokeSegment(arp::Pattern& pattern,arp::Lane lane,int from,int to,int fromY,int toY,bool trigOn){
  if(!editablePattern(pattern)||lane<arp::Trig||lane>=arp::LaneCount||lane==arp::CondLane)return;
  const double a=strokeValue(lane,fromY),b=strokeValue(lane,toY);
  const int lo=std::max(0,std::min(from,to)),hi=std::min(pattern.len(lane)-1,std::max(from,to));
  for(int i=lo;i<=hi;++i){
    const double t=from==to?1.:double(i-from)/(to-from);
    strokeSet(pattern,lane,i,lane==arp::Trig?int(trigOn):int(std::lround(a+(b-a)*t)));
  }
}
inline bool laneChanged(const arp::Pattern& before,const arp::Pattern& after,arp::Lane lane){
  for(int i=0;i<before.len(lane);++i){
    const auto &a=before.steps[i], &b=after.steps[i];
    switch(lane){
      case arp::Trig:if(a.on!=b.on)return true;break;
      case arp::Note:if(a.note!=b.note)return true;break;
      case arp::Vel:if(a.vel!=b.vel)return true;break;
      case arp::Gate:if(a.gate!=b.gate||a.tie!=b.tie)return true;break;
      case arp::Prob:if(a.prob!=b.prob)return true;break;
      case arp::Ratch:if(a.ratch!=b.ratch)return true;break;
      case arp::ModA:if(a.modA!=b.modA)return true;break;
      case arp::ModB:if(a.modB!=b.modB)return true;break;
      default:return false;
    }
  }
  return false;
}
}
