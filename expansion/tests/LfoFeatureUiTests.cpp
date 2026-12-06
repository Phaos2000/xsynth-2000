// GUI-only verification for the permanent four-knob LFO layout.
#include "Editor.h"
#include "SelectorKind.h"
#include "PresetBrowser.h"
#include <filesystem>
#include <iostream>
#include <vector>
#include <string>
#include <cmath>
#include <cstring>
#include <windows.h>
using namespace xs;
static size_t checks=0,menus=0;static int command=1;static std::vector<std::string> expected;
static void check(bool ok,const char*msg){++checks;if(!ok)throw std::runtime_error(msg);}
static BOOL WINAPI menuFixture(HMENU menu,UINT,int,int,int,HWND,const RECT*){
 check(int(expected.size())==GetMenuItemCount(menu),"Menu item count");
 for(int i=0;i<int(expected.size());++i){char text[96]{};GetMenuStringA(menu,i,text,sizeof text,MF_BYPOSITION);check(expected[i]==text,"Menu item text/order");}
 ++menus;return command;
}
struct MenuFixture{ULONG_PTR*slot=nullptr;ULONG_PTR original=0;MenuFixture(){auto base=reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(base+dos->e_lfanew);auto imports=reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base+nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);for(;imports->Name;++imports){if(!imports->OriginalFirstThunk)continue;auto names=reinterpret_cast<IMAGE_THUNK_DATA*>(base+imports->OriginalFirstThunk),slots=reinterpret_cast<IMAGE_THUNK_DATA*>(base+imports->FirstThunk);for(;names->u1.AddressOfData;++names,++slots){if(IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))continue;auto name=reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base+names->u1.AddressOfData);if(std::strcmp(reinterpret_cast<char*>(name->Name),"TrackPopupMenu"))continue;slot=&slots->u1.Function;DWORD old,unused;check(VirtualProtect(slot,sizeof(*slot),PAGE_READWRITE,&old),"Menu hook access");*slot=reinterpret_cast<ULONG_PTR>(menuFixture);VirtualProtect(slot,sizeof(*slot),old,&unused);}}check(slot!=nullptr,"Native popup hook");}~MenuFixture(){if(slot){DWORD old,unused;VirtualProtect(slot,sizeof(*slot),PAGE_READWRITE,&old);*slot=original;VirtualProtect(slot,sizeof(*slot),old,&unused);}}};
int main(int argc,char**argv){try{
 check(argc==2,"Output directory");std::filesystem::path out=std::filesystem::absolute(argv[1]);std::filesystem::create_directories(out);MenuFixture fixture;
 const int centers[]={37,87,137,187};const int widths[]={44,48,52,48};const int modeIds[]={LfoClock,LfoPolarity,26,LfoPhase};const char* captions[]={"CLOCK","POLARITY","WAVE","RUN"};
 for(int i=0;i<4;++i){auto knob=lfoLayout::modifier(i,i,captions[i]);auto value=fieldBounds(knob);check(knob.x+15==centers[i],"Knob center grid");check(value.x+value.w/2==centers[i]&&value.w==48,"Readout center/width");check(knob.y==241&&labelBounds(knob).y==276,"Modifier vertical grid");auto mode=lfoLayout::modeField(i,modeIds[i],captions[i],widths[i]);check(mode.x+mode.w/2==centers[i]&&mode.y==330,"Mode button grid");check(labelBounds(mode).y==316&&labelBounds(mode).w==widths[i],"Mode caption grid");check(mode.x>=12&&mode.x+mode.w<=212,"Mode button content bounds");}
 check(centers[3]-centers[0]==150,"50 px pitch");check(lfoLayout::SecondaryY==241,"Preserved modifier row");
 auto state=factory::initState();Editor editor(nullptr);int edits=0;editor.read=[&]{return state;};editor.readProtect=[](){return true;};editor.change=[&](int id,double n){state[id]=n;++edits;};editor.begin=editor.end=[](int){};HWND parent=CreateWindowW(L"STATIC",L"LFO native checks",WS_POPUP,0,0,1984,1136,nullptr,nullptr,nullptr,nullptr);auto w=editor.open(parent);
 const std::vector<std::string>waves={"SINE","TRI","SAW UP","SAW DN","SQUARE","PULSE","S&H","SMOOTH"};const std::vector<std::string>runs={"FREE","RETRIG","1x","2x","4x","8x","HOST"};
 for(int percent:{100,125,150,200}){double scale=percent/100.;editor.resize(NativeWidth*percent/100,NativeHeight*percent/100);auto click=[&](int x,int y){auto pos=MAKELPARAM(int(std::round(x*scale)),int(std::round((y+48)*scale)));SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,pos);SendMessageW(w,WM_LBUTTONUP,0,pos);};auto wheel=[&](int x,int y,int delta){POINT p{int(std::round(x*scale)),int(std::round((y+48)*scale))};ClientToScreen(w,&p);SendMessageW(w,WM_MOUSEWHEEL,MAKEWPARAM(0,short(delta)),MAKELPARAM(p.x,p.y));};
  HDC measure=GetDC(parent);HFONT measureFont=CreateFontW(-int(std::round(10*scale)),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,NONANTIALIASED_QUALITY,DEFAULT_PITCH,L"Tahoma");auto oldFont=SelectObject(measure,measureFont);auto fits=[&](const char*text,int x,int width,int inset){SIZE extent{};check(GetTextExtentPoint32A(measure,text,int(std::strlen(text)),&extent),"Native text metrics");int available=int(std::round((x+width-inset)*scale))-int(std::round((x+inset)*scale));check(extent.cx<=available,"Native value/caption width overflow");};const char* values[]={"HZ","SYNC","BI","UNI","SINE","TRI","SAW UP","SAW DN","SQUARE","PULSE","S&H","SMOOTH","FREE","RETRIG","1X","2X","4X","8X","HOST"};const char* modifierLabels[]={"DELAY","FADE IN","SKEW","PHASE"};for(int i=0;i<4;++i){auto b=lfoLayout::modeField(i,modeIds[i],captions[i],widths[i]);fits(captions[i],b.x,b.w,0);int first=i==0?0:i==1?2:i==2?4:12;int last=i==0?2:i==1?4:i==2?12:19;for(int k=first;k<last;++k)fits(values[k],b.x,b.w,3);}for(int i=0;i<4;++i){auto b=lfoLayout::modifier(i,i,"X");auto f=fieldBounds(b);fits(modifierLabels[i],b.x-10,50,0);if(i<2)fits(i?"10.0000s":"5.0000s",f.x,f.w,0);}SelectObject(measure,oldFont);DeleteObject(measureFont);ReleaseDC(parent,measure);
  for(unsigned theme=0;theme<theme::Count;++theme){editor.setTheme(theme::Id(theme));char stem[80];std::snprintf(stem,sizeof stem,"%s-%d",theme::Names[theme],percent);
   for(int l=0;l<4;++l){auto tab=lfoTabs::bounds(l);click(tab.x+9,tab.y+9);for(int f=0;f<4;++f){auto knob=lfoLayout::modifier(f,f,"X");int id=lfoFeature(l,f);auto beforeState=state;double before=state[id];int oldEdits=edits;wheel(knob.x+15,knob.y+15,120);if(!(state[id]!=before&&edits>oldEdits)){std::cerr<<"bind l="<<l<<" f="<<f<<" id="<<id<<" old="<<before<<" now="<<state[id]<<" edits="<<edits<<" oldEdits="<<oldEdits<<"\\n";check(false,"Modifier knob hit/parameter binding");}for(int other=0;other<4;++other)if(other!=f)check(state[lfoFeature(l,other)]==beforeState[lfoFeature(l,other)],"Modifier changed neighboring parameter");}}
   click(lfoTabs::bounds(0).x+9,lfoTabs::bounds(0).y+9);
   auto save=[&](const std::string&suffix){auto path=out/(std::string(stem)+"-"+suffix+".png");check(editor.snapshot(path.wstring().c_str(),percent,true),"Native screenshot capture");};
   state=factory::initState();save("default");
   auto clk=lfoLayout::modeField(0,LfoClock,"CLOCK",44);for(int k=0;k<2;++k){state[LfoClock]=k;save("clock-"+std::to_string(k));}
   auto pol=lfoLayout::modeField(1,LfoPolarity,"POLARITY",48);for(int k=0;k<2;++k){state[LfoPolarity]=k;save("polarity-"+std::to_string(k));}
   for(int k=0;k<8;++k){state[LfoRandom]=k>=6?(k-5)/2.:0.;if(k<6)state[26]=k/5.;save("wave-"+std::to_string(k));}
   for(int k=0;k<7;++k){state[LfoFeaturesFirst+4]=k>=2&&k<=5?(k-1)/4.:0.;if(k==0)state[LfoPhase]=0.;else if(k==1)state[LfoPhase]=.5;else if(k==6)state[LfoPhase]=1.;else state[LfoPhase]=0.;save("run-"+std::to_string(k));}
   state=factory::initState();state[LfoFeaturesFirst]=1.;save("delay-max-precision");state=factory::initState();state[LfoFeaturesFirst+1]=1.;save("fade-max-precision");
   // The two menu controls are exercised at their full-surface corners; Clock/Polarity cycle at their corners too.
    state=factory::initState();auto wave=lfoLayout::modeField(2,26,"WAVE",52);expected=waves;for(int k=0;k<8;++k){command=k+1;click(wave.x+wave.w-1,wave.y+17);check(menus>0,"Wave popup access");check((state[LfoRandom]>0?5+discrete(LfoRandom,state[LfoRandom]):discrete(26,state[26]))==k,"Wave popup selection");}
   auto run=lfoLayout::modeField(3,LfoPhase,"RUN",48);expected=runs;for(int k=0;k<7;++k){command=k+1;click(run.x,run.y);check(lfoRunChoice(state,0)==k,"Run popup selection");}
    expected.clear();state=factory::initState();for(int k=0;k<2;++k){click(clk.x,clk.y);check(discrete(LfoClock,state[LfoClock])==(k+1)%2,"Clock button edge/cycle");}for(int k=0;k<2;++k){click(pol.x+pol.w-1,pol.y+17);check(discrete(LfoPolarity,state[LfoPolarity])==(k+1)%2,"Polarity button edge/cycle");}
  }
 }
 editor.close();DestroyWindow(parent);std::cout<<"PASS "<<checks<<" native checks; "<<menus<<" menu inspections; four-column geometry; 4 LFO parameter bindings; all 19 mode values; full-surface menu/button hits; 528 native screenshots across 6 themes and 4 scales\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
