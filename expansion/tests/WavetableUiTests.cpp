// GPL-2.0-or-later. Native controls at their actual shared grid bounds.
#include "Editor.h"
#include "Layout.h"
#include "ProgrammerGrid.h"
#include "MorphBake.h"
#include "NewInstanceDefaults.h"
#include <functional>
#include <iostream>
#include <stdexcept>
#include <filesystem>
#include <fstream>
#include <thread>
#include <xmmintrin.h>
#include <commdlg.h>
void check(bool b,const char*t){if(!b)throw std::runtime_error(t);}
std::wstring fixturePath;
BOOL WINAPI wavChooser(OPENFILENAMEW*file){wcscpy_s(file->lpstrFile,file->nMaxFile,fixturePath.c_str());return TRUE;}
struct FileHook{ULONG_PTR*slot=nullptr;ULONG_PTR previous=0;
 FileHook(){auto base=reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(base+dos->e_lfanew);auto entries=reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base+nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
  for(;entries->Name;++entries){auto names=reinterpret_cast<IMAGE_THUNK_DATA*>(base+entries->OriginalFirstThunk),addresses=reinterpret_cast<IMAGE_THUNK_DATA*>(base+entries->FirstThunk);for(;names->u1.AddressOfData;++names,++addresses)if(!IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)){auto name=reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base+names->u1.AddressOfData);if(!std::strcmp(reinterpret_cast<char*>(name->Name),"GetOpenFileNameW")){slot=&addresses->u1.Function;previous=*slot;DWORD old;check(VirtualProtect(slot,sizeof(*slot),PAGE_READWRITE,&old),"picker hook protection");*slot=reinterpret_cast<ULONG_PTR>(wavChooser);DWORD ignored;VirtualProtect(slot,sizeof(*slot),old,&ignored);}}}check(slot,"file picker import");
 }
 ~FileHook(){DWORD old,ignored;VirtualProtect(slot,sizeof(*slot),PAGE_READWRITE,&old);*slot=previous;VirtualProtect(slot,sizeof(*slot),old,&ignored);}
};
// Verify the actual painted title against the untruncated native Tahoma glyphs.
// No screenshot is emitted: only the ink extents and their grid placement are tested.
static void checkProgrammerTitle(HWND window,int dpi,uint32_t colour){
 using namespace xs::programmerGrid;
 RECT client{};GetClientRect(window,&client);const int w=client.right,h=client.bottom;
 auto titleBox=scaled(title(),dpi);const int right=scaled(tab(0),dpi).x,bottom=scaled(TargetY,dpi);
 check(w>=right&&h>=bottom,"title capture size");
 BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof bi.bmiHeader;bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=-h;
 bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
 HDC dc=CreateCompatibleDC(nullptr);void*data=nullptr;HBITMAP bmp=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&data,nullptr,0);
 check(dc&&bmp&&data,"title capture allocation");HGDIOBJ old=SelectObject(dc,bmp);auto pixels=static_cast<uint32_t*>(data);
 auto bounds=[&](uint32_t c){int x0=right,y0=bottom,x1=-1,y1=-1;for(int y=0;y<bottom;++y)for(int x=0;x<right;++x)
   if((pixels[size_t(y)*w+x]&0xffffffu)==c){x0=std::min(x0,x);y0=std::min(y0,y);x1=std::max(x1,x);y1=std::max(y1,y);}
   return Rect{x0,y0,x1-x0+1,y1-y0+1};};
 SendMessageW(window,WM_PRINTCLIENT,WPARAM(dc),PRF_CLIENT);GdiFlush();
 const auto actual=bounds(colour&0xffffffu);
 std::fill(pixels,pixels+size_t(w)*h,0u);
 HFONT face=CreateFontW(-scaled(TitleType,dpi),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,NONANTIALIASED_QUALITY,0,L"Tahoma");
 check(face,"title reference font");HGDIOBJ oldFont=SelectObject(dc,face);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));
 RECT box{titleBox.x,titleBox.y,titleBox.right(),titleBox.bottom()};
 DrawTextW(dc,L"WAVE PROGRAMMER",-1,&box,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_NOCLIP);GdiFlush();
 const auto expected=bounds(0xffffffu);
 SelectObject(dc,oldFont);DeleteObject(face);SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);
 check(actual.w>0&&actual.h>0&&actual.x==titleBox.x&&actual.right()<=titleBox.right()&&actual.y>=titleBox.y&&actual.bottom()<=titleBox.bottom(),"title ink inside its four-column row");
 check(actual.w==expected.w&&actual.h==expected.h&&actual.y==expected.y,"title-only 16 px native font, full untruncated ink");
}
int main(){try{using namespace xs;State state=defaults();table::Document assets;Editor editor(nullptr);int gestures=0;
 editor.read=[&]{return state;};editor.readAssets=[&]{return assets;};editor.begin=[&](int){++gestures;};editor.end=[&](int){--gestures;};editor.change=[&](int id,double n){state[id]=n;};editor.restoreDocument=[&](const State&s,const table::Document&d){state=s;assets=d;return true;};
 HWND parent=CreateWindowW(L"STATIC",L"Wavetable UI test",WS_POPUP,0,0,1920,1136,nullptr,nullptr,nullptr,nullptr);check(parent,"parent");HWND window=editor.open(parent);
 for(int percent:{100,125,150,200}){double scale=percent/100.;editor.resize(xs::NativeWidth*percent/100,568*percent/100);
  auto click=[&](Bounds b){int x=int((b.x+b.w/2)*scale),y=int((b.y+48+b.h/2)*scale);SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));SendMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(x,y));};
  for(int o=0;o<2;++o)for(int renderer=0;renderer<3;++renderer){state=defaults();auto bounds=vcoGrid::renderer(o,renderer);click(bounds);check((state[RasterFirst+o]>=.5)==(renderer==0),"renderer flag");if(renderer)check(state[Engine1+o]==(renderer==2?1:0),"legacy engine shadow");check(state[RasterFirst+(1-o)]==0&&state[Engine1+(1-o)]==0,"other VCO changed");check(!gestures&&GetCapture()!=window,"stale gesture/capture");check(bounds.w==48&&bounds.h==18,"renderer size");}
  for(int o=0;o<2;++o){state=defaults();state[oscParam(o,0)]=.5;state[o?3:1]=.23;state[oscParam(o,3)]=.7;
   auto wheel=[&](Bounds b,int delta){POINT point{int((b.x+b.w/2)*scale),int((b.y+48+b.h/2)*scale)};ClientToScreen(window,&point);SendMessageW(window,WM_MOUSEWHEEL,MAKEWPARAM(0,short(delta)),MAKELPARAM(point.x,point.y));};
   wheel(vcoGrid::source(o),-120);check(state[oscParam(o,0)]==1,"Source wheel USER");wheel(vcoGrid::source(o),120);check(state[oscParam(o,0)]==.5,"Source wheel ROM");wheel(vcoGrid::source(o),120);check(state[oscParam(o,0)]==.5,"Table source wheel escaped to analytic");
   wheel(vcoGrid::table(o),-120);check(discrete(oscParam(o,1),state[oscParam(o,1)])==1,"factory wheel down follows list order");wheel(vcoGrid::table(o),120);check(state[oscParam(o,1)]==0,"factory wheel up follows list order");
   click(vcoGrid::sample(o));check(state[oscParam(o,4)]==.5,"sample button");click(vcoGrid::frame(o));check(state[oscParam(o,5)]==1,"frame button");
   const Control*actual=nullptr;for(const auto&c:mainControls)if(c.id==(o?3:1))actual=&c;check(actual,"shape knob");check(effectiveId(*actual,state)==oscParam(o,3),"Position did not select its own parameter");
   int x=int((actual->x+15)*scale),y=int((actual->y+15+48)*scale);SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x,y-int(15*scale)));SendMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(x,y-int(15*scale)));
   check(state[o?3:1]==.23&&state[oscParam(o,3)]>.7,"Position drag changed Shape");click(vcoGrid::pgm(o));check(FindWindowW(L"Xsynth2000WaveProgrammer",L"WAVE PROGRAMMER"),"PGM did not open programmer");
   state[oscParam(o,0)]=0;check(effectiveId(*actual,state)==(o?3:1),"analytic Shape not restored");
  }
  for(int o=0;o<2;++o){state=defaults();state[24+o]=1;auto field=vcoGrid::wave(o);POINT pt{int((field.x+field.w-2)*scale),int((field.y+48+8)*scale)};ClientToScreen(window,&pt);for(int n=0;n<10;++n)SendMessageW(window,WM_MOUSEWHEEL,MAKEWPARAM(0,short(-120)),MAKELPARAM(pt.x,pt.y));check(state[24+o]==1&&state[oscParam(o,0)]==0,"analytic wheel escaped six-wave family");for(int n=0;n<10;++n)SendMessageW(window,WM_MOUSEWHEEL,MAKEWPARAM(0,short(120)),MAKELPARAM(pt.x,pt.y));check(state[24+o]==0&&state[oscParam(o,0)]==0,"analytic wheel lower clamp/source");}
  for(int o=0;o<2;++o){state=defaults();state[oscParam(o,0)]=1;state[24+o]=.6;state[o?3:1]=.23;state[RasterFirst+o]=1;state[Engine1+o]=1;state[oscParam(o,1)]=32/65535.;state[oscParam(o,2)]=7/15.;state[oscParam(o,3)]=.71;state[oscParam(o,4)]=1;state[oscParam(o,5)]=1;auto saved=state;auto mode=vcoGrid::sourceMode(o);click(mode);check(state[oscParam(o,0)]==0,"Explicit toggle did not select analytic");auto analytic=state;POINT point{int((mode.x+mode.w/2)*scale),int((mode.y+48+mode.h/2)*scale)};ClientToScreen(window,&point);SendMessageW(window,WM_MOUSEWHEEL,MAKEWPARAM(0,short(120)),MAKELPARAM(point.x,point.y));check(state==analytic,"Mode changed by accidental button wheel");click(mode);check(state==saved,"Toggle lost latent analytic/table settings or USER recall");check(mode.h==vcoGrid::Height&&mode.x*2+mode.w==2*(vcoGrid::left(o)+vcoGrid::Width/2),"Source toggle not centered on shared ruler");check(!gestures&&GetCapture()!=window,"Source toggle stale gesture/capture");}
  for(int role=0;role<3;++role){auto a=vcoGrid::renderer(0,role),b=vcoGrid::renderer(1,role);check(b.x-a.x==288&&a.y==b.y&&a.w==b.w&&a.h==b.h,"VCO translation");}
 }
 // The programmer uses its common logical ruler at representative monitor DPI.
 {HWND pgm=FindWindowW(L"Xsynth2000WaveProgrammer",L"WAVE PROGRAMMER");check(pgm,"programmer DPI HWND");for(int dpi:{96,120,144,192,96}){RECT outer{100,100,100+MulDiv(704,dpi,96),100+MulDiv(531,dpi,96)};SendMessageW(pgm,WM_DPICHANGED,MAKEWPARAM(dpi,dpi),LPARAM(&outer));const std::pair<int,programmerGrid::Rect> expected[]={{1,programmerGrid::vco(0)},{13,programmerGrid::vco(1)},{2,programmerGrid::bank()},{20,programmerGrid::tab(0)},{26,programmerGrid::tab(3)},{10,programmerGrid::cell(0,4,programmerGrid::Command2Y)}};for(auto[id,cell]:expected){RECT bounds;HWND child=GetDlgItem(pgm,id);GetWindowRect(child,&bounds);MapWindowPoints(nullptr,pgm,reinterpret_cast<POINT*>(&bounds),2);auto g=programmerGrid::scaled(cell,dpi);check(bounds.left==g.x&&bounds.top==g.y&&bounds.right-bounds.left==g.w&&(id==2||bounds.bottom-bounds.top==g.h),"programmer scaled shared grid");}checkProgrammerTitle(pgm,dpi,theme::style(editor.currentTheme()).headerText);}}
 // Complete real SINGLE CYCLE and WAVETABLE imports through the production UI.
 // Complete real SINGLE CYCLE and WAVETABLE imports through the production UI:
 // CHOOSE FILE, automatic detection on the worker, IMPORT. No dialogs.
 auto path=std::filesystem::absolute("wavetable-ui-import-fixture.wav");fixturePath=path.wstring();
 auto writeFixture=[&](bool table){std::ofstream f(path,std::ios::binary|std::ios::trunc);auto put=[&](uint32_t n,int bytes){for(int i=0;i<bytes;++i)f.put(char(n>>(i*8)));};std::string clm="<!>128 00000000 wavetable (test)";if(clm.size()&1)clm+=' ';
  f.write("RIFF",4);put(uint32_t(36+512+(table?8+clm.size():0)),4);f.write("WAVEfmt ",8);put(16,4);put(1,2);put(1,2);put(44100,4);put(88200,4);put(2,2);put(16,2);if(table){f.write("clm ",4);put(uint32_t(clm.size()),4);f.write(clm.data(),std::streamsize(clm.size()));}
  f.write("data",4);put(512,4);for(int i=0;i<256;++i){double v=table&&i>=128?.5*(2.*(i-128)/128-1):std::sin(2*Pi*i/128);put(uint16_t(int16_t(std::round(16384*v))),2);}};
 FileHook picker;HWND programmer=FindWindowW(L"Xsynth2000WaveProgrammer",L"WAVE PROGRAMMER");check(programmer,"programmer HWND");state[oscParam(0,0)]=.5;SendMessageW(programmer,WM_COMMAND,1,0);
 auto pump=[&](const std::function<bool()>&done){for(int retry=0;retry<5000&&!done();++retry){MSG message;while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}Sleep(1);}return done();};
 for(bool table:{false,true}){writeFixture(table);auto before=assets.slots[0];SendMessageW(programmer,WM_COMMAND,10,0);
  check(pump([&]{return IsWindowEnabled(GetDlgItem(programmer,64))!=FALSE;}),"import analysis not ready");
  SendMessageW(programmer,WM_COMMAND,64,0);check(pump([&]{return assets.slots[0]&&assets.slots[0]!=before;}),"worker import not published");
  check(assets.slots[0]->playback.frames==(table?2:1)&&assets.slots[0]->playback.length==128,"UI frame detection");check(state[oscParam(0,0)]==1,"UI import target/source");
 }
 // A recording (no frame grid) goes through pitch detection: 64 frames by
 // default, FRAMES: 16 re-analyzes, IMPORT publishes 16 x 2048.
 {std::ofstream f(path,std::ios::binary|std::ios::trunc);auto put=[&](uint32_t n,int bytes){for(int i=0;i<bytes;++i)f.put(char(n>>(i*8)));};const int n=44100;
  f.write("RIFF",4);put(uint32_t(36+2*n),4);f.write("WAVEfmt ",8);put(16,4);put(1,2);put(1,2);put(44100,4);put(88200,4);put(2,2);put(16,2);f.write("data",4);put(uint32_t(2*n),4);
  double ph=0;for(int i=0;i<n;++i){double v=0;for(int k=1;k*190<20000;++k)v+=std::sin(2*Pi*k*ph)/k;put(uint16_t(int16_t(std::round(9000*v))),2);ph+=190/44100.;ph-=std::floor(ph);}}
 {auto before=assets.slots[0];SendMessageW(programmer,WM_COMMAND,10,0);
  check(pump([&]{return IsWindowEnabled(GetDlgItem(programmer,64))!=FALSE;}),"recording analysis not ready");
  HWND framesBox=GetDlgItem(programmer,55);check(IsWindowEnabled(GetDlgItem(programmer,53))&&IsWindowEnabled(GetDlgItem(programmer,54))&&IsWindowEnabled(framesBox),"recording options enabled");
  SendMessageW(framesBox,CB_SETCURSEL,1,0);SendMessageW(programmer,WM_COMMAND,MAKEWPARAM(55,CBN_SELCHANGE),LPARAM(framesBox));
  check(!IsWindowEnabled(GetDlgItem(programmer,64)),"import disabled while re-analyzing");
  check(pump([&]{return IsWindowEnabled(GetDlgItem(programmer,64))!=FALSE;}),"recording re-analysis not ready");
  // AVERAGE cycles 1 -> 2; dragging the start marker to mid-file re-analyzes the region.
  SendMessageW(programmer,WM_COMMAND,61,0);check(pump([&]{return IsWindowEnabled(GetDlgItem(programmer,64))!=FALSE;}),"average re-analysis");
  wchar_t avg[64]{};GetWindowTextW(GetDlgItem(programmer,61),avg,64);check(std::wstring(avg)==L"AVERAGE: 2 CYCLES","average label");
  {auto p=programmerGrid::plot();int y=p.y+p.h-18,x0=p.x+2,x1=p.x+p.w/2;
   SendMessageW(programmer,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x0,y));SendMessageW(programmer,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x1,y));SendMessageW(programmer,WM_LBUTTONUP,0,MAKELPARAM(x1,y));}
  check(!IsWindowEnabled(GetDlgItem(programmer,64)),"region drag re-analyzes");
  check(pump([&]{return IsWindowEnabled(GetDlgItem(programmer,64))!=FALSE;}),"region re-analysis not ready");
  {auto prior=assets.slots[0];check(IsWindowEnabled(GetDlgItem(programmer,66))!=FALSE,"IMPORT NOISE not offered for a recording");
   SendMessageW(programmer,WM_COMMAND,66,0);check(pump([&]{return assets.slots[0]&&assets.slots[0]!=prior;}),"noise import not published");
   check(assets.slots[0]->playback.frames==16&&assets.slots[0]->name.rfind("NOISE",0)==0,"noise table shape/name");
   check(pump([&]{return IsWindowEnabled(GetDlgItem(programmer,64))!=FALSE;}),"recording closed after the noise import");before=assets.slots[0];}
  SendMessageW(programmer,WM_COMMAND,64,0);check(pump([&]{return assets.slots[0]&&assets.slots[0]!=before;}),"recording import not published");
  check(assets.slots[0]->playback.frames==16&&assets.slots[0]->playback.length==2048,"recording became 16 x 2048");
  // The selection persists for the next file but grid imports ignore it.
  SendMessageW(framesBox,CB_SETCURSEL,3,0);}
 // PATCH TO TABLE: BAKE renders the current patch offline (live engine and
 // state untouched), STORE publishes 16 frames of 2048 into the target slot.
 {auto before=assets.slots[0];auto patchBefore=state;SendMessageW(programmer,WM_COMMAND,26,0);
  HWND bakeFrames=GetDlgItem(programmer,72);SendMessageW(bakeFrames,CB_SETCURSEL,1,0);
  SendMessageW(programmer,WM_COMMAND,79,0);check(pump([&]{return IsWindowEnabled(GetDlgItem(programmer,81))!=FALSE;}),"bake not ready");
  check(state==patchBefore&&assets.slots[0]==before,"bake changed the patch or assets before STORE");
  check(IsWindowEnabled(GetDlgItem(programmer,83))!=FALSE,"COMPARE not offered after a timeline bake");SendMessageW(programmer,WM_COMMAND,83,0);UpdateWindow(programmer);SendMessageW(programmer,WM_COMMAND,83,0);
  SendMessageW(programmer,WM_COMMAND,81,0);check(pump([&]{return assets.slots[0]&&assets.slots[0]!=before;}),"bake not stored");
  check(assets.slots[0]->playback.frames==16&&assets.slots[0]->playback.length==2048,"bake became 16 x 2048");
  // KEYFRAMES: ADD PANEL three times with different waves, BAKE, STORE.
  {HWND mode=GetDlgItem(programmer,82);SendMessageW(mode,CB_SETCURSEL,3,0);SendMessageW(programmer,WM_COMMAND,MAKEWPARAM(82,CBN_SELCHANGE),LPARAM(mode));
   state[24]=0;SendMessageW(programmer,WM_COMMAND,77,0);SendMessageW(programmer,WM_COMMAND,78,0);state[24]=.8;SendMessageW(programmer,WM_COMMAND,77,0);   // panel, recording, panel
   auto prior=assets.slots[0];SendMessageW(programmer,WM_COMMAND,79,0);check(pump([&]{return IsWindowEnabled(GetDlgItem(programmer,81))!=FALSE;}),"keyframes not ready");
   SendMessageW(programmer,WM_COMMAND,81,0);check(pump([&]{return assets.slots[0]&&assets.slots[0]!=prior;}),"keyframes not stored");
   check(assets.slots[0]->playback.frames==16,"keyframes became 16 frames");SendMessageW(programmer,WM_COMMAND,80,0);SendMessageW(programmer,WM_COMMAND,80,0);state[24]=0;}
  // A TO B (WAVE): SET A from the panel, change the wave, SET B, BAKE, STORE.
  HWND mode=GetDlgItem(programmer,82);SendMessageW(mode,CB_SETCURSEL,1,0);SendMessageW(programmer,WM_COMMAND,MAKEWPARAM(82,CBN_SELCHANGE),LPARAM(mode));
  check(IsWindowEnabled(GetDlgItem(programmer,77))&&!IsWindowEnabled(GetDlgItem(programmer,71)),"A/B buttons on, TIME off");
  auto beforeAB=assets.slots[0];SendMessageW(programmer,WM_COMMAND,77,0);double savedWave=state[24];state[24]=savedWave<.5?.8:.2;SendMessageW(programmer,WM_COMMAND,78,0);state[24]=savedWave;
  SendMessageW(programmer,WM_COMMAND,79,0);check(pump([&]{return IsWindowEnabled(GetDlgItem(programmer,81))!=FALSE;}),"A to B bake not ready");
  SendMessageW(programmer,WM_COMMAND,81,0);check(pump([&]{return assets.slots[0]&&assets.slots[0]!=beforeAB;}),"A to B not stored");
  check(assets.slots[0]->playback.frames==16&&assets.slots[0]->playback.length==2048,"A to B became 16 x 2048");
  SendMessageW(mode,CB_SETCURSEL,0,0);SendMessageW(programmer,WM_COMMAND,MAKEWPARAM(82,CBN_SELCHANGE),LPARAM(mode));
  // A captured USER reference must not be silently rebound to another preset's slot.
  {auto savedState=state;auto savedAssets=assets;
   state=defaults();state[oscParam(0,0)]=1;state[oscParam(0,2)]=0;state[7]=0;
   std::vector<float>x(128),y(128);for(int i=0;i<128;++i){
     x[i]=float(.5*std::sin(2*Pi*i/128));y[i]=float(.4*std::sin(2*Pi*i/128)+.2*std::sin(4*Pi*i/128));}
   auto X=table::prepareUser(x,128,1,"USER X"),Y=table::prepareUser(y,128,1,"USER Y");
   auto select=[&](int m){SendMessageW(mode,CB_SETCURSEL,m,0);SendMessageW(programmer,WM_COMMAND,MAKEWPARAM(82,CBN_SELCHANGE),LPARAM(mode));};
   auto refused=[&]{auto current=assets.slots[0];auto before=state;
     SendMessageW(programmer,WM_COMMAND,79,0);
     check(IsWindowEnabled(GetDlgItem(programmer,79))&&!IsWindowEnabled(GetDlgItem(programmer,81)),
       "Mismatched captured USER started Bake or left a stale STORE result");
     SendMessageW(programmer,WM_COMMAND,81,0);check(assets.slots[0]==current&&state==before,"Mismatched USER changed assets/state");};
   for(int m:{1,2,3}){select(m);assets.slots[0]=X;SendMessageW(programmer,WM_COMMAND,77,0);
     assets.slots[0]=Y;SendMessageW(programmer,WM_COMMAND,m==3?77:78,0);refused();
     if(m==3)SendMessageW(programmer,WM_COMMAND,80,0);}
   // A changed label or unrelated slot must not refuse a valid same-content re-take.
   select(1);assets.slots[0]=X;SendMessageW(programmer,WM_COMMAND,77,0);
   assets.slots[0]=table::prepareUser(x,128,1,"USER X RENAMED");assets.slots[1]=Y;
   SendMessageW(programmer,WM_COMMAND,78,0);SendMessageW(programmer,WM_COMMAND,79,0);
   check(pump([&]{return IsWindowEnabled(GetDlgItem(programmer,81))!=FALSE;}),"Same USER audio re-take did not bake");
   SendMessageW(programmer,WM_COMMAND,80,0);state=savedState;assets=savedAssets;select(0);}
  // FREEZE on TIMELINE: modulation held per frame, still 16 x 2048.
  check(IsWindowEnabled(GetDlgItem(programmer,84))!=FALSE,"FREEZE not offered in TIMELINE");SendMessageW(programmer,WM_COMMAND,84,0);
  {auto prior=assets.slots[0];SendMessageW(programmer,WM_COMMAND,79,0);check(pump([&]{return IsWindowEnabled(GetDlgItem(programmer,81))!=FALSE;}),"frozen bake not ready");
   SendMessageW(programmer,WM_COMMAND,81,0);check(pump([&]{return assets.slots[0]&&assets.slots[0]!=prior;}),"frozen bake not stored");
   check(assets.slots[0]->playback.frames==16&&assets.slots[0]->playback.length==2048,"frozen bake became 16 x 2048");SendMessageW(programmer,WM_COMMAND,84,0);}
  // FRAMES: AUTO (ADAPTIVE FRAMES): the stored table carries its Position map.
  {HWND bakeFrames=GetDlgItem(programmer,72);SendMessageW(bakeFrames,CB_SETCURSEL,6,0);auto prior=assets.slots[0];SendMessageW(programmer,WM_COMMAND,79,0);
   check(pump([&]{return IsWindowEnabled(GetDlgItem(programmer,81))!=FALSE;}),"adaptive bake not ready");SendMessageW(programmer,WM_COMMAND,81,0);
   check(pump([&]{return assets.slots[0]&&assets.slots[0]!=prior;}),"adaptive bake not stored");const auto&t=assets.slots[0]->playback;
   check(t.frames>=2&&t.frames<=256&&(t.positions.empty()||table::validPositions(t.positions,t.frames)),"adaptive bake map");SendMessageW(bakeFrames,CB_SETCURSEL,1,0);}
  for(int k=1;k<=3;++k){SendMessageW(mode,CB_SETCURSEL,k,0);SendMessageW(programmer,WM_COMMAND,MAKEWPARAM(82,CBN_SELCHANGE),LPARAM(mode));
    check(!IsWindowEnabled(GetDlgItem(programmer,84)),"FREEZE disabled for A/B and keyframes");}
  // Existing FREEZE control also drives MORPH SWEEP, which uses the same
  // private engine replay. Compare the stored table with the direct frozen
  // bake, not just its dimensions (a continuous sweep has the same shape).
  {auto savedState=state;auto savedMorph=assets.morph;auto prior=assets.slots[0];
   state=newInstanceState();state[24]=1;state[oscParam(0,2)]=0;
   auto m=std::make_shared<morph::Set>();check(m->overlays[0].put(21,.3),"morph fixture");assets.morph=m;
   auto patch=state;table::BakeOptions o;o.frames=8;o.seconds=1;o.freeze=true;
   auto previousMxcsr=_mm_getcsr();_mm_setcsr(previousMxcsr|0x8040); // match ProgrammerWorker FTZ/DAZ
   auto expected=morph::bakeMorph(patch,assets,*m,o);_mm_setcsr(previousMxcsr);
   for(auto setting:{std::pair<int,int>{70,2},{71,2},{72,0},{73,0},{74,0},{76,0}})
     SendMessageW(GetDlgItem(programmer,setting.first),CB_SETCURSEL,setting.second,0);
   SendMessageW(mode,CB_SETCURSEL,4,0);SendMessageW(programmer,WM_COMMAND,MAKEWPARAM(82,CBN_SELCHANGE),LPARAM(mode));
   check(IsWindowEnabled(GetDlgItem(programmer,84))!=FALSE,"FREEZE not offered in MORPH SWEEP");
   SendMessageW(programmer,WM_COMMAND,84,0);SendMessageW(programmer,WM_COMMAND,79,0);
   check(pump([&]{return IsWindowEnabled(GetDlgItem(programmer,81))!=FALSE;}),"frozen morph bake not ready");
   check(state==patch&&assets.slots[0]==prior&&assets.morph==m,"frozen morph bake changed live patch/assets before STORE");
   SendMessageW(programmer,WM_COMMAND,81,0);
   check(pump([&]{return assets.slots[0]&&assets.slots[0]!=prior;}),"frozen morph bake not stored");
   check(assets.slots[0]->playback.pcm==expected.samples,"MORPH SWEEP did not store the exact frozen bake");
   SendMessageW(programmer,WM_COMMAND,84,0);state=savedState;assets.morph=savedMorph;}
  SendMessageW(mode,CB_SETCURSEL,0,0);SendMessageW(programmer,WM_COMMAND,MAKEWPARAM(82,CBN_SELCHANGE),LPARAM(mode));
  SendMessageW(programmer,WM_COMMAND,20,0);}
 // An already-open programmer edits latent table choices without activating
 // TABLE while its VCO is currently analytic.
 state[oscParam(0,0)]=0;state[24]=.8;auto analyticWave=state[24];HWND bank=GetDlgItem(programmer,2),list=GetDlgItem(programmer,3),slot=GetDlgItem(programmer,7);
 SendMessageW(bank,CB_SETCURSEL,0,0);SendMessageW(programmer,WM_COMMAND,MAKEWPARAM(2,CBN_SELCHANGE),LPARAM(bank));SendMessageW(list,CB_SETCURSEL,0,0);SendMessageW(programmer,WM_COMMAND,MAKEWPARAM(3,CBN_SELENDOK),LPARAM(list));check(state[oscParam(0,0)]==0&&state[24]==analyticWave&&editor.lastTableSource[0]==1,"Programmer ROM dropdown activated TABLE");
 SendMessageW(slot,CB_SETCURSEL,0,0);SendMessageW(programmer,WM_COMMAND,MAKEWPARAM(7,CBN_SELENDOK),LPARAM(slot));check(state[oscParam(0,0)]==0&&state[24]==analyticWave&&editor.lastTableSource[0]==2,"Programmer USER dropdown activated TABLE");
 // The PAD browser shares the main selectors' ETHEREAL/#2 adjacency while
 // publishing original identities, even when edited latently in OSC mode.
 SendMessageW(bank,CB_SETCURSEL,18,0);SendMessageW(programmer,WM_COMMAND,MAKEWPARAM(2,CBN_SELCHANGE),LPARAM(bank));
 int padIds[]={18,19,20,35,21,22,23,24,25,26,27,28,29,30,31,32,33,34};check(SendMessageW(list,CB_GETCOUNT,0,0)==18,"PAD browser inventory");
 for(int i=0;i<18;++i){char name[128]{};SendMessageA(list,CB_GETLBTEXT,i,LPARAM(name));const table::Table*table=nullptr;
   for(const auto&t:table::factoryBank().tables)if(t.id==padIds[i])table=&t;
   check(table&&std::string(name)==table->name.data(),"PGM PAD adjacency/label mismatch");
   auto saved=state;SendMessageW(list,CB_SETCURSEL,i,0);SendMessageW(programmer,WM_COMMAND,MAKEWPARAM(3,CBN_SELENDOK),LPARAM(list));saved[oscParam(0,1)]=padIds[i]/65535.;check(state==saved,"PGM PAD selection changed stored identity/source or unrelated state");
 }
 std::filesystem::remove(path);auto portable=encodeDocument(state,assets);State restored;table::Document restoredAssets;check(decodeDocument(portable.data(),portable.size(),restored,restoredAssets)&&restoredAssets.slots[0]->playback.pcm==assets.slots[0]->playback.pcm,"portable USER state depended on deleted WAV");
 editor.close();DestroyWindow(parent);std::cout<<"PASS native renderer/Source context/Position/PGM, both VCOs at100/125/150/200%, balanced gestures and exact translated geometry\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
