// GPL-2.0-or-later. Real editor mouse input; fractional state stays continuous.
#include "Editor.h"
#include "Layout.h"
#include <iostream>
static void check(bool ok,const char*msg){if(!ok)throw std::runtime_error(msg);}
static void checkNear(double a,double b,const char*msg){check(std::abs(a-b)<1e-10,msg);}
static void target(xs::State&s,int slot,int destination){using namespace xs;
 if(slot<6)s[ExpandedDestinationFirst+slot]=0;
 s[DetuneRouteFirst+slot]=0;s[PositionRouteFirst+slot]=0;s[BFilterRouteFirst+slot]=0;
 if(destination>=44)s[BFilterRouteFirst+slot]=(destination-43)/2.;
 else if(destination>=42)s[PositionRouteFirst+slot]=(destination-41)/2.;
 else if(slot>=6)s[matrixId(slot,1)]=destination/41.;
 else if(destination==41)s[DetuneRouteFirst+slot]=1;
 else if(destination>=18)s[ExpandedDestinationFirst+slot]=(destination+1)/41.;
 else s[matrixId(slot,1)]=destination/17.;
}
int main(){try{using namespace xs;State state=defaults();Editor editor(nullptr);table::Document doc;int edits=0;editor.read=[&]{return state;};editor.readAssets=[&]{return doc;};editor.change=[&](int id,double x){state[id]=x;++edits;};editor.begin=editor.end=[](int){};
 HWND parent=CreateWindowW(L"STATIC",L"Pitch Amount UI regression",WS_POPUP,0,0,1984,1136,nullptr,nullptr,nullptr,nullptr);auto w=editor.open(parent);size_t checks=0,recalls=0;
 for(int percent:{100,125,150,200}){double scale=percent/100.;editor.resize(NativeWidth*percent/100,NativeHeight*percent/100);
  for(int slot=0;slot<MatrixSlots;++slot){auto c=matrixControls()[slot*3+2];int id=c.id;auto point=[&](double x,double y){return POINT{int(std::round(x*scale)),int(std::round(y*scale))};};auto center=point(c.x+c.w/2,c.y+48+9);
   auto wheelAt=[&](POINT p,int delta,bool fine=false){ClientToScreen(w,&p);SendMessageW(w,WM_MOUSEWHEEL,MAKEWPARAM(fine?MK_SHIFT:0,short(delta)),MAKELPARAM(p.x,p.y));};
   auto wheel=[&](int delta,bool fine=false){wheelAt(center,delta,fine);};
   auto drag=[&](int dx,int dy,bool fine,bool horizontal){
    SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(center.x,center.y));
    auto first=point(horizontal?4:0,horizontal?0:-4);SendMessageW(w,WM_MOUSEMOVE,MK_LBUTTON|(fine?MK_SHIFT:0),MAKELPARAM(center.x+first.x,center.y+first.y));
    auto d=point(dx,dy);SendMessageW(w,WM_MOUSEMOVE,MK_LBUTTON|(fine?MK_SHIFT:0),MAKELPARAM(center.x+d.x,center.y+d.y));SendMessageW(w,WM_LBUTTONUP,0,MAKELPARAM(center.x+d.x,center.y+d.y));check(GetCapture()!=w,"Amount capture leaked");return horizontal?d.x/scale:-d.y/scale;
   };
   for(int dest:{0,3,40}){double range=dest==40?2:48;target(state,slot,dest);check(routeDestination(state,slot)==dest,"Pitch destination fixture");
    auto norm=[&](double st){return (st/range+1)*.5;};auto semi=[&](){return (state[id]*2-1)*range;};
    for(double initial:{-range,-1.37,-.03,0.,.03,1.37,range})for(int sign:{-1,1}){
     state[id]=norm(initial);wheel(sign*120);checkNear(semi(),std::clamp(std::round(initial)+sign,-range,range),"Normal Amount wheel is not a semitone step");++checks;
     state[id]=norm(initial);wheel(sign*120,true);checkNear(semi(),std::clamp(initial+sign*.01,-range,range),"Shift wheel is not one cent");++checks;
     for(bool fine:{false,true})for(bool horizontal:{false,true}){state[id]=norm(initial);double delta=drag(horizontal?20*sign:80, horizontal?80:-20*sign,fine,horizontal);
      double wanted=fine?initial+.01*delta:std::round(initial+delta/200*(2*range));checkNear(semi(),std::clamp(wanted,-range,range),"Amount drag step/fine/axis/range");++checks;
     }
    }
    state[id]=norm(-1);wheel(120);checkNear(semi(),0,"Pitch Amount zero crossing");wheel(120);checkNear(semi(),1,"Pitch Amount positive crossing");++checks;
    // Start a new high-resolution gesture after fine mode so its remainder is clear.
    wheel(120,true);state[id]=.5;for(int k=0;k<3;++k){wheel(30);checkNear(state[id],.5,"Partial wheel quantized before a complete notch");}wheel(30);checkNear(semi(),1,"High-resolution semitone accumulation");++checks;
    state[id]=.437159265358979;auto before=state;auto bytes=encode(state);State restored;check(decode(bytes.data(),bytes.size(),restored)&&restored==before,"Fractional Amount state recall changed");
    HDC dc=GetDC(w);SendMessageW(w,WM_PRINTCLIENT,WPARAM(dc),PRF_CLIENT);ReleaseDC(w,dc);check(state==before,"Painting quantized a recalled Amount");++recalls;
   }
   // Every non-pitch target, including depth/spread controls and old aliases,
   // retains the existing continuous amount gestures and wheel sensitivity.
   for(int dest=0;dest<DestinationCount;++dest)if(dest!=0&&dest!=3&&dest!=40){target(state,slot,dest);state[id]=.4321;wheel(120);checkNear(state[id],.4421,"Non-pitch wheel changed");
    state[id]=.4321;wheel(120,true);checkNear(state[id],.4331,"Non-pitch Shift wheel changed");
    state[id]=.4321;double d=drag(20,80,false,true);checkNear(state[id],.4321+d/200,"Non-pitch drag changed");
    state[id]=.4321;d=drag(20,80,true,true);checkNear(state[id],.4321+d/2000,"Non-pitch Shift drag changed");checks+=4;
   }
   // A document-only LFO modifier overrides the stale host pitch target.
   // The marker and editor gestures must use the same destination as the DSP.
   target(state,slot,0);state[matrixId(slot)]=1.;state[id]=.4321;
   doc.matrixTargets[slot]=uint8_t(LfoModifierDestinationFirst+2);
   check((modulationRoutes(state,0,doc.matrixTargets)&(1u<<slot))==0,"Stale pitch marker under document override");
   check((modulationRoutes(state,lfoFeature(0,2),doc.matrixTargets)&(1u<<slot))!=0,"Document-only LFO marker missing");
   wheel(120);checkNear(state[id],.4421,"Document modifier wheel used pitch stepping");
   state[id]=.4321;wheel(120,true);checkNear(state[id],.4331,"Document modifier Shift wheel used pitch stepping");
   state[id]=.4321;double docDelta=drag(20,80,false,true);checkNear(state[id],.4321+docDelta/200,"Document modifier drag used pitch stepping");
   state[id]=.4321;docDelta=drag(20,80,true,true);checkNear(state[id],.4321+docDelta/2000,"Document modifier Shift drag used pitch stepping");
   doc.matrixTargets[slot]=0;
   check((modulationRoutes(state,0,doc.matrixTargets)&(1u<<slot))!=0,"Pitch marker not restored");
   check((modulationRoutes(state,lfoFeature(0,2),doc.matrixTargets)&(1u<<slot))==0,"Removed LFO marker still present");
   state[id]=.5;wheel(120);checkNear((state[id]*2-1)*48,1.,"Pitch gesture not restored");
   state[matrixId(slot)]=0;checks+=9;
   // Destination changes through the actual wheel path cannot reuse old
   // partial-notch history after switching away and back.
   target(state,slot,0);wheel(120,true);state[id]=.5;wheel(60);auto dst=matrixControls()[slot*3+1];auto p=point(dst.x+dst.w/2,dst.y+48+9);wheelAt(p,-120);check(routeDestination(state,slot)==1,"Switch to non-pitch");wheelAt(p,120);check(routeDestination(state,slot)==0,"Switch back to pitch");wheel(60);checkNear(state[id],.5,"Destination switch retained partial pitch tick");wheel(60);checkNear((state[id]*2-1)*48,1,"Destination switch lost new wheel tick");++checks;
  }
 }
 editor.close();DestroyWindow(parent);std::cout<<"PASS "<<checks<<" real Amount mouse checks, "<<recalls<<" exact fractional state/paint recalls; all12 slots x4 scales; VCO1/VCO2 Pitch(+/-48st),Master Tune(+/-2st),every non-pitch target; drag/wheel/Shift/sign/zero/extents/high-resolution and destination switching\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
