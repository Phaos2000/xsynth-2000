// GPL-2.0-or-later. Portable test of native logical ARP rev-7 rulers.
#include "ArpUi.h"
#include <iostream>
#include <stdexcept>
using namespace xs;
using namespace xs::arpUi;
int main(){try{
  int checks=0;auto check=[&](bool good,const char*msg){++checks;if(!good)throw std::runtime_error(msg);};
  for(int scale:{1,2}){
    for(int k=0;k<TabCount;++k){auto b=tab(k),h=tabHit(k);check(inside(h,b.x,b.y)&&inside(h,b.x+b.w-1,b.y+b.h-1),"tab hit misses painted bounds");if(k)check(tabHit(k-1).x+tabHit(k-1).w==h.x,"tab hit gutter overlap or gap");}
    for(int step=0;step<Steps;++step){
      auto trig=editStep(step);check(trig.x*scale==(214+48*step)*scale&&trig.w*scale==46*scale,"step grid pitch");
      if(step)check((editStep(step-1).x+CellW+CellGap)*scale==trig.x*scale,"step gap misalignment");
      for(int row=1;row<CompactRows;++row){auto b=compactCell(row,step);check(b.x==trig.x&&b.w==trig.w,"compact step column mismatch");check((b.y+faceGrid::HeaderHeight)*scale==(441+row*20)*scale,"compact row mismatch");}
      for(int lane=0;lane<int(Lanes.size());++lane){auto b=editCell(lane,step),g=graphic(lane,step);check(b.x==trig.x&&b.h==38&&inside(b,g.x,g.y)&&inside(b,g.x+g.w-1,g.y+g.h-1),"lane graphic leaves shared cell");check((g.y+g.h-1+faceGrid::HeaderHeight)*scale==(221+(2+2*lane)*20+17)*scale,"lane baseline drift");
        for(int seg=0;seg<SegmentCount;++seg){auto q=segment(lane,step,seg);check(inside(g,q.x,q.y)&&inside(g,q.x+q.w-1,q.y+q.h-1),"segment exceeds graphic");if(seg)check(segment(lane,step,seg-1).x+SegmentW+SegmentGap==q.x,"segment spacing drift");}}
    }
    for(int k=0;k<4;++k){auto c=slot(k,false),e=slot(k,true);check(c.x==e.x&&c.w==e.w&&c.y==compactRow(4)&&e.y==editRow(7),"slot columns failed like-with-like");}
    for(auto f:MainFields){auto c=settings(f.row,false),e=settings(f.row,true);check(c.x==e.x&&c.w==e.w&&c.h==e.h&&f.kind==ControlKind::Selector,"compact/editor main field mismatch");}
  }
  std::cout<<"PASS "<<checks<<" ARP rev-7 ruler checks (native 1x, integer 2x; no visual gate claimed)\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
