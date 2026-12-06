// GPL-2.0-or-later. Real native messages; intercept only this test's OS popup.
#include "Editor.h"
#include "FeatureControls.h"
#include <iostream>
#include <stdexcept>
void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int popupCalls=0,choice=0,expectedItems=10;unsigned disabled=0;
BOOL WINAPI popup(HMENU menu,UINT,int,int,int,HWND,const RECT*){
 ++popupCalls;check(GetMenuItemCount(menu)==expectedItems,"Unexpected feature menu item count");disabled=0;
 for(int i=0;i<expectedItems;++i)if(GetMenuState(menu,i,MF_BYPOSITION)&MF_GRAYED)disabled|=1u<<i;
 return choice;
}
SHORT WINAPI idleMouse(int){return 0;}
struct Imports{
 struct Entry{ULONG_PTR*slot;ULONG_PTR old;};std::vector<Entry> entries;
 Imports(){auto*base=reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));auto*dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);auto*nt=reinterpret_cast<IMAGE_NT_HEADERS*>(base+dos->e_lfanew);auto*imports=reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base+nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
  for(;imports->Name;++imports){if(!imports->OriginalFirstThunk)continue;auto*names=reinterpret_cast<IMAGE_THUNK_DATA*>(base+imports->OriginalFirstThunk);auto*slots=reinterpret_cast<IMAGE_THUNK_DATA*>(base+imports->FirstThunk);
   for(;names->u1.AddressOfData;++names,++slots){if(IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))continue;auto*name=reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base+names->u1.AddressOfData);ULONG_PTR target=0;if(!strcmp((char*)name->Name,"TrackPopupMenu"))target=reinterpret_cast<ULONG_PTR>(popup);if(!strcmp((char*)name->Name,"GetAsyncKeyState"))target=reinterpret_cast<ULONG_PTR>(idleMouse);if(target){DWORD old,ignored;auto*slot=&slots->u1.Function;check(VirtualProtect(slot,sizeof(*slot),PAGE_READWRITE,&old),"IAT access");entries.push_back({slot,*slot});*slot=target;VirtualProtect(slot,sizeof(*slot),old,&ignored);}}
  }check(entries.size()==2,"Missing native fixture hooks");
 }
 ~Imports(){for(auto&e:entries){DWORD old,ignored;VirtualProtect(e.slot,sizeof(*e.slot),PAGE_READWRITE,&old);*e.slot=e.old;VirtualProtect(e.slot,sizeof(*e.slot),old,&ignored);}}
};
int main(){try{using namespace xs;Imports imports;auto parent=CreateWindowW(L"STATIC",L"Feature test",WS_POPUP,0,0,2100,1200,nullptr,nullptr,nullptr,nullptr);check(parent!=nullptr,"parent");
 for(int percent:{100,125,150,200}){State s=defaults();int edits=0;Editor e(nullptr);e.read=[&]{return s;};e.change=[&](int id,double v){++edits;s[id]=v;};e.begin=e.end=[](int){};double tempo=125;e.readTempo=[&]{return tempo;};e.readSampleRate=[]{return 48000.;};double scale=percent/100.;auto w=e.open(parent,NativeWidth*percent/100,NativeHeight*percent/100);
  auto pt=[&](int x,int y){return MAKELPARAM(int(std::round(x*scale)),int(std::round(y*scale)));};
  auto click=[&](int x,int y){SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,pt(x,y));SendMessageW(w,WM_LBUTTONUP,0,pt(x,y));};
  auto wheel=[&](int x,int y,int delta){POINT p{int(std::round(x*scale)),int(std::round(y*scale))};ClientToScreen(w,&p);SendMessageW(w,WM_MOUSEWHEEL,MAKEWPARAM(0,short(delta)),MAKELPARAM(p.x,p.y));};
  auto before=s;click(715,59);check(e.selectedFilter==1&&s==before&&edits==0,"B tab edited audio state");
  s[VcfBCutoff]=.4;before=s;wheel(577,93,120);check(s[VcfBCutoff]!=before[VcfBCutoff]&&s[21]==before[21],"B cutoff not independently mapped");before[VcfBCutoff]=s[VcfBCutoff];check(s==before,"B cutoff leaked");
  s[21]=.4;before=s;click(693,59);check(e.selectedFilter==0&&s==before,"A tab edited state");wheel(577,93,120);check(s[21]!=before[21]&&s[VcfBCutoff]==before[VcfBCutoff],"A cutoff not restored");
  s[VcfRoute]=0;for(int r=1;r<=5;++r){click(696,171);check(discrete(VcfRoute,s[VcfRoute])==r%5,"Route click order/wrap");}wheel(696,171,120);check(s[VcfRoute]==0,"Route upper boundary convention");wheel(696,171,-120);check(discrete(VcfRoute,s[VcfRoute])==1,"Route wheel direction");
  // Cycle is remembered while OFF without secretly enabling looping.
  s[Loop2]=0;before=s;click(546,387);check(e.lastEg2Cycle==1&&s==before,"Cycle OFF changed audio");
  for(int mode=1;mode<=5;++mode){click(605,387);check(features::loopMode(s)==mode%5,"Five-mode loop selector order");if(mode<5)check(s[Loop2]==1,"ADR topology lost");}
  s[Loop2]=1;s[Eg2Sync]=2./3;choice=6;int calls=popupCalls;
  SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,pt(665,387));check(popupCalls==calls,"Rate opened before completed click");SendMessageW(w,WM_LBUTTONUP,0,pt(665,387));check(popupCalls==calls+1&&discrete(Eg2Rate,s[Eg2Rate])==5,"Rate popup selection");check(disabled==0,"FIT incorrectly disabled divisions");
  s[Eg2Sync]=1;s[15]=s[16]=s[18]=.7;choice=0;click(665,387);unsigned expected=0;for(int i=0;i<10;++i)if(!features::rateValid(s,i,tempo,48000,e.lastEg2Cycle))expected|=1u<<i;check(disabled==expected&&disabled!=0,"LIMIT menu unavailable choices");
  before=s;choice=10;click(665,387);check(s==before,"Unavailable LIMIT division silently substituted");
  // A host edit is visible immediately and does not reinterpret legacy Loop2.
  s[Loop2]=.5;s[Eg2Sync]=1./3;check(features::loopMode(s)==2&&features::cycle(s)==0,"Automation projection");
  for(int mode=0;mode<5;++mode)for(int delta:{-120,120,0}){
   s=defaults();s[Loop2]=mode?1:0;s[Eg2Sync]=mode?(mode-1)/3.:0;e.lastEg2Cycle=1;auto expected=s;int next=std::clamp(mode+(delta<0?1:delta>0?-1:0),0,4);
   if(delta){if(!next)expected[Loop2]=0;else{expected[Eg2Sync]=(next-1)/3.;if(s[Loop2]==0)expected[Loop2]=1;}}
   wheel(605,387,delta);check(s==expected,"Composite loop wheel direction/bounds/zero delta");
  }
  for(int cycle=0;cycle<2;++cycle)for(int delta:{-120,120,0})for(int flags:{0,MK_SHIFT}){
   s=defaults();s[Loop2]=(cycle+1)/2.;auto expected=s;int next=std::clamp(cycle+(delta<0?1:delta>0?-1:0),0,1);expected[Loop2]=(next+1)/2.;POINT p{int(std::round(546*scale)),int(std::round(387*scale))};ClientToScreen(w,&p);SendMessageW(w,WM_MOUSEWHEEL,MAKEWPARAM(flags,short(delta)),MAKELPARAM(p.x,p.y));check(s==expected,"Cycle wheel/fine values");
  }
  // New distortion uses the same completed-click popup, clamped wheel and
  // discrete-button grammar, at all three existing test scales.
  expectedItems=11;
  for(int mode=0;mode<=10;++mode){
   s=defaults();s[DistMode]=mode/10.;before=s;choice=mode+1;int calls=popupCalls;
   SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,pt(808,151));check(popupCalls==calls,"Distortion opened on button-down");
   SendMessageW(w,WM_LBUTTONUP,0,pt(808,151));check(popupCalls==calls+1&&s==before,"Distortion popup changed wrong field");
   for(int delta:{-120,120}){s=before;auto expected=before;expected[DistMode]=std::clamp(mode+(delta<0?1:-1),0,10)/10.;wheel(808,151,delta);check(s==expected,"Distortion wheel order/direction/bounds");}
  }
  s=defaults();before=s;choice=0;click(808,151);check(s==before,"Cancelled distortion popup edited state");
  s[DistPlace]=1;click(808,171);check(s[DistPlace]==0,"Placement did not select PRE");click(808,171);check(s[DistPlace]==1,"Placement did not select POST");
  for(int start=0;start<8;++start){
   s=defaults();if(start==5||start==6)s[VoicesExtension]=(start-4)/2.;else s[Voices]=(start==7?5:start)/5.;
   auto original=s;int calls=popupCalls;click(775,351);
   check(popupCalls==calls&&voiceChoice(s)==(start+1)%8,"Voices cycling-button order/wrap/style");
   for(int delta:{-120,120}){s=original;wheel(775,351,delta);check(voiceChoice(s)==std::clamp(start+(delta<0?1:-1),0,7),"Voices wheel order/direction/clamp");}
  }
  expectedItems=10;e.close();
 }
 DestroyWindow(parent);std::cout<<"PASS native feature tabs, independent A/B edits, route order, composite loop/cycle, distortion deferred popup/wheel, eight Voices choices and LIMIT validity at 100/125/150/200%\n";return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
