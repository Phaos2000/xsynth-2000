// GPL-2.0-or-later. Per-note normalized matrix offset outside the historical voice array.
#pragma once
#include <algorithm>
namespace xs {
struct VoiceMatrixMotion {
 float offset=0,stepValue=0,stepTarget=0,stepDelta=0;
 unsigned char remaining=0;
 bool active() const {return offset!=0||stepValue!=0||remaining!=0;}
 bool advance(float continuous,float stepped){
   if(stepped!=stepTarget){
     stepTarget=stepped;remaining=8;stepDelta=(stepped-stepValue)*.125f;
   }
   if(remaining){
     stepValue+=stepDelta;
     if(!--remaining)stepValue=stepTarget;
   }
   const float previous=offset;
   offset=std::clamp(continuous+stepValue,-4.f,4.f);
   return offset!=previous;
 }
};
}
