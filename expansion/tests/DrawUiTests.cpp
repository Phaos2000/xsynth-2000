// GPL-2.0-or-later. Hidden native DRAW input; no host/user desktop control.
#include "Editor.h"
#include "Layout.h"
#include "FactoryFamilies.h"
#include "ProgrammerGrid.h"
#include <iostream>
#include <filesystem>
#include <stdexcept>
void check(bool b,const char*why){if(!b)throw std::runtime_error(why);}
HWND programmer(){HWND found=nullptr;EnumThreadWindows(GetCurrentThreadId(),[](HWND w,LPARAM p){wchar_t name[128]{};GetClassNameW(w,name,128);if(!std::wcscmp(name,L"Xsynth2000WaveProgrammer"))*reinterpret_cast<HWND*>(p)=w;return TRUE;},LPARAM(&found));return found;}
void pumpUntil(const std::function<bool()>&done){for(int n=0;n<5000&&!done();++n){MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}Sleep(1);}check(done(),"DRAW worker/publication timed out");}
int main(int argc,char**argv){try{
  using namespace xs;
  HWND parent=CreateWindowW(L"STATIC",L"DRAW test parent",WS_OVERLAPPED,0,0,1200,900,nullptr,nullptr,nullptr,nullptr);check(parent,"parent");
  State state=defaults();state[oscParam(0,0)]=1;table::Document assets;
  std::vector<float>samples(2048);for(int i=0;i<1024;++i){samples[i]=float(.2+.31*std::sin(2*Pi*i/1024));samples[1024+i]=float(.17*std::cos(2*Pi*7*i/1024));}
  assets.slots[0]=table::prepareUser(samples,1024,2,"High resolution fixture",48000,0);
  uint64_t revision=0;int publications=0;DWORD uiThread=GetCurrentThreadId();Editor editor(nullptr);
  editor.read=[&]{return state;};editor.readAssets=[&]{return assets;};editor.readAssetsRevision=[&]{return revision;};
  editor.change=[&](int id,double n){state[id]=n;};editor.begin=editor.end=[](int){};
  editor.restoreDocument=[&](const State&s,const table::Document&doc){check(GetCurrentThreadId()==uiThread,"Document published from worker/audio thread");state=s;assets=doc;++revision;++publications;return true;};
  HWND main=editor.open(parent);auto pgm=vcoGrid::pgm(0);
  SendMessageW(main,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(pgm.x+8,pgm.y+56));SendMessageW(main,WM_LBUTTONUP,0,MAKELPARAM(pgm.x+8,pgm.y+56));
  HWND window=programmer();check(window,"Wave Programmer");SendMessageW(window,WM_COMMAND,21,0);
  check(GetWindowLongPtrW(GetDlgItem(window,23),GWL_STYLE)&WS_VISIBLE,"DRAW controls hidden");
  check(!(GetWindowLongPtrW(GetDlgItem(window,10),GWL_STYLE)&WS_VISIBLE),"BROWSE import controls overlap DRAW");
  auto command=[&](int id){int count=publications;SendMessageW(window,WM_COMMAND,id,0);pumpUntil([&]{return publications==count+1;});};
  auto points=GetDlgItem(window,23);SendMessageW(points,CB_SETCURSEL,1,0);int count=publications;
  SendMessageW(window,WM_COMMAND,MAKEWPARAM(23,CBN_SELENDOK),LPARAM(points));pumpUntil([&]{return publications==count+1;});
  check(assets.draw&&assets.draw->slots[0].frames[0].length==64,"POINTS64 not persisted");
  for(int i=0;i<1024;++i)check(assets.slots[0]->playback.pcm[1024+i]==samples[1024+i],"Resolution change quantized another USER frame");
  auto before=assets.slots[0];count=publications;
  SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(30,200));
  SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(300,130));
  SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(650,300));
  check(publications==count&&assets.slots[0]==before,"Mouse movement rebuilt/published USER content");
  SendMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(650,300));
  check(!IsWindowEnabled(GetDlgItem(window,13))&&!IsWindowEnabled(GetDlgItem(window,22)),"Pending edit did not freeze VCO/frame context");
  SendMessageW(window,WM_COMMAND,13,0);SendMessageW(window,WM_COMMAND,20,0);
  pumpUntil([&]{return publications==count+1;});
  check(IsWindowEnabled(GetDlgItem(window,13))&&IsWindowEnabled(GetDlgItem(window,22)),"Completed edit left controls disabled");
  check(GetWindowLongPtrW(GetDlgItem(window,23),GWL_STYLE)&WS_VISIBLE,"Pending queued command changed DRAW mode");
  auto after=assets.slots[0];check(after->playback.pcm!=before->playback.pcm,"Stroke did not edit");
  command(36);check(assets.slots[0]->playback.pcm==before->playback.pcm,"One-stroke Undo mismatch");
  command(37);check(assets.slots[0]->playback.pcm==after->playback.pcm,"Redo mismatch");
  count=publications;SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(30,210));SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(640,120));SendMessageW(window,WM_CANCELMODE,0,0);
  check(GetCapture()!=window&&publications==count&&assets.slots[0]==after,"Cancelled stroke published/leaked capture");
  for(int id=30;id<=35;++id)command(id);
  for(int i=0;i<1024;++i)check(assets.slots[0]->playback.pcm[i]==0&&assets.slots[0]->playback.pcm[1024+i]==samples[1024+i],"Explicit Clear affected another frame");
  command(36);
  // COPY a read-only ROM frame into an empty USER slot; ROM cannot be drawn on.
  auto bank=GetDlgItem(window,2);SendMessageW(bank,CB_SETCURSEL,0,0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(2,CBN_SELCHANGE),LPARAM(bank));
  count=publications;SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(60,150));SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(500,300));SendMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(500,300));check(publications==count,"Factory ROM was editable");
  auto slot=GetDlgItem(window,7);SendMessageW(slot,CB_SETCURSEL,1,0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(7,CBN_SELENDOK),LPARAM(slot));
  SendMessageW(points,CB_SETCURSEL,0,0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(23,CBN_SELENDOK),LPARAM(points));command(24);
  check(assets.slots[1]&&assets.slots[1]->playback.length==256&&assets.draw->slots[1].frames[0].length==32,"ROM copy did not create32-point USER frame");
  check(state[oscParam(0,0)]==1&&state[oscParam(0,2)]==1/15.,"COPY source/slot mapping");
  auto bytes=encodeDocument(state,assets);State restored;table::Document decoded;check(decodeDocument(bytes.data(),bytes.size(),restored,decoded)&&decoded.draw&&decoded.draw->slots[1].frames[0].points==assets.draw->slots[1].frames[0].points,"Project roundtrip lost authored points");
  if(argc>1)check(editor.snapshotProgrammer(std::filesystem::path(argv[1]).wstring().c_str()),"DRAW native preview failed");
  bool multiCycleChecked=false;
  for(const auto&t:table::factoryBank().tables)if(t.rootBin!=1){
    state[oscParam(0,0)]=.5;state[oscParam(0,1)]=t.id/65535.;
    SendMessageW(bank,CB_SETCURSEL,t.familyId,0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(2,CBN_SELCHANGE),LPARAM(bank));
    count=publications;check(!IsWindowEnabled(GetDlgItem(window,24)),"Calibrated multi-cycle ROM copy would change pitch");
    SendMessageW(window,WM_COMMAND,24,0);check(publications==count,"Unsupported ROM copy published");multiCycleChecked=true;break;
  }check(multiCycleChecked,"No calibrated multi-cycle ROM coverage");
  // EDIT tools: STAMP: SQUARE publishes a square frame; the selector returns to STAMP...
  {state[oscParam(0,0)]=1;SendMessageW(bank,CB_SETCURSEL,std::size(table::FamilyNames),0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(2,CBN_SELCHANGE),LPARAM(bank));
   HWND stampBox=GetDlgItem(window,29),toolBox=GetDlgItem(window,28);check(stampBox&&toolBox,"EDIT tool selectors exist");
   int before=publications;SendMessageW(stampBox,CB_SETCURSEL,4,0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(29,CBN_SELENDOK),LPARAM(stampBox));
   pumpUntil([&]{return IsWindowEnabled(GetDlgItem(window,13))!=FALSE;});
   check(publications==before+1,"STAMP did not publish");check(SendMessageW(stampBox,CB_GETCURSEL,0,0)==0,"STAMP selector not reset");
   const auto&pcm=assets.slots[1]->playback.pcm;int L=assets.slots[1]->playback.length;check(pcm[size_t(L/8)]>.9f&&pcm[size_t(5*L/8)]<-.9f,"STAMP: SQUARE shape");
   SendMessageW(toolBox,CB_SETCURSEL,1,0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(28,CBN_SELENDOK),LPARAM(toolBox));check(SendMessageW(toolBox,CB_GETCURSEL,0,0)==1,"TOOL: LINE selected");
   SendMessageW(toolBox,CB_SETCURSEL,0,0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(28,CBN_SELENDOK),LPARAM(toolBox));
   before=publications;SendMessageW(window,WM_COMMAND,93,0);pumpUntil([&]{return IsWindowEnabled(GetDlgItem(window,13))!=FALSE;});
   check(publications==before+1,"CRUSH did not publish");
   // HARMONICS: a press on bar 2 at half height sets the 2nd partial to 0.5 and keeps the 1st.
   SendMessageW(toolBox,CB_SETCURSEL,4,0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(28,CBN_SELENDOK),LPARAM(toolBox));
   before=publications;SendMessageW(window,WM_COMMAND,35,0);pumpUntil([&]{return IsWindowEnabled(GetDlgItem(window,13))!=FALSE;});   // CLEAR first: no clipping
   before=publications;int bars=std::min(32,int(assets.draw->slots[1].frames[0].length)/2),bx=24+int(1.5*640/bars),by=108+240-120;
   SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(bx,by));SendMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(bx,by));
   pumpUntil([&]{return IsWindowEnabled(GetDlgItem(window,13))!=FALSE;});check(publications==before+1,"HARMONICS did not publish");
   {const auto&h=assets.slots[1]->playback.pcm;int L=assets.slots[1]->playback.length;double re=0,im=0;for(int i=0;i<L;++i){re+=h[size_t(i)]*std::cos(2*Pi*2*i/L);im+=h[size_t(i)]*std::sin(2*Pi*2*i/L);}
    double a2=2*std::hypot(re,im)/L;static char m2[64];snprintf(m2,64,"HARMONICS 2nd partial %.3f pubs %d",a2,publications-before);check(a2>.4&&a2<.55,m2);}
   SendMessageW(toolBox,CB_SETCURSEL,0,0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(28,CBN_SELENDOK),LPARAM(toolBox));
   // TABLE...: duplicate twice, key the ends (frame 3 stamped square), MORPH FILL (asks twice).
   HWND ops=GetDlgItem(window,95),framesBox=GetDlgItem(window,22);check(ops!=nullptr,"TABLE selector exists");
   auto op=[&](int k){SendMessageW(ops,CB_SETCURSEL,k,0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(95,CBN_SELENDOK),LPARAM(ops));};
   auto settle=[&]{pumpUntil([&]{return IsWindowEnabled(GetDlgItem(window,13))!=FALSE;});};
   auto pick=[&](int f){SendMessageW(framesBox,CB_SETCURSEL,f,0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(22,CBN_SELENDOK),LPARAM(framesBox));};
   int frames0=assets.slots[1]->playback.frames;op(1);settle();op(1);settle();check(assets.slots[1]->playback.frames==frames0+2,"DUPLICATE FRAME");
   int last=assets.slots[1]->playback.frames-1;pick(last);SendMessageW(stampBox,CB_SETCURSEL,4,0);SendMessageW(window,WM_COMMAND,MAKEWPARAM(29,CBN_SELENDOK),LPARAM(stampBox));settle();
   op(3);pick(last-2);op(3);before=publications;op(4);check(publications==before,"MORPH FILL ran without confirmation");op(4);settle();check(publications==before+1,"MORPH FILL did not publish");
   {const auto&pb=assets.slots[1]->playback;int L=pb.length;auto r=[&](int f){double e=0;for(int i=0;i<L;++i)e+=double(pb.pcm[size_t(f*L+i)])*pb.pcm[size_t(f*L+i)];return std::sqrt(e/L);};
    double a=r(last-2),c=r(last),m=r(last-1),expect=std::sqrt(.5*(a*a+c*c));check(std::abs(20*std::log10(m/expect))<.5,"MORPH FILL midpoint power");}
   before=publications;op(2);check(publications==before,"DELETE ran without confirmation");op(2);settle();check(assets.slots[1]->playback.frames==frames0+1,"DELETE FRAME");}
  // A project/import arriving during preparation wins; no stale edit publishes.
  state[oscParam(0,0)]=1;SendMessageW(bank,CB_SETCURSEL,std::size(table::FamilyNames),0);
  SendMessageW(window,WM_COMMAND,MAKEWPARAM(2,CBN_SELCHANGE),LPARAM(bank));
  count=publications;auto retained=assets.slots[1];SendMessageW(window,WM_COMMAND,30,0);++revision;
  pumpUntil([&]{return IsWindowEnabled(GetDlgItem(window,13))!=FALSE;});
  check(publications==count&&assets.slots[1]==retained,"Stale DRAW overwrote a newer document revision");
  // Every EDIT control sits on the shared programmer grid at every scale.
  for(int dpi:{96,120,144,192,96}){RECT outer{100,100,100+MulDiv(704,dpi,96),100+MulDiv(531,dpi,96)};SendMessageW(window,WM_DPICHANGED,MAKEWPARAM(dpi,dpi),LPARAM(&outer));
    RECT a,b;GetWindowRect(GetDlgItem(window,22),&a);GetWindowRect(GetDlgItem(window,23),&b);check(a.top==b.top&&a.bottom==b.bottom&&a.right-a.left==b.right-b.left,"DRAW paired selectors not flush at DPI");
    auto at=[&](int id){RECT r;GetWindowRect(GetDlgItem(window,id),&r);MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&r),2);return r;};
    {const int row1[]={30,31,32,33,90,34};for(int i=0;i<6;++i){RECT r=at(row1[i]);auto g=programmerGrid::scaled(programmerGrid::cell(2*i,2,programmerGrid::Command1Y),dpi);check(r.left==g.x&&r.top==g.y&&r.right-r.left==g.w&&r.bottom-r.top==g.h,"DRAW transform button grid");}}
    {RECT r=at(95);auto g=programmerGrid::scaled(programmerGrid::cell(8,2,programmerGrid::ToolsY),dpi);check(r.left==g.x&&r.top==g.y&&r.right-r.left==g.w,"DRAW TABLE selector grid");}
    {const int row2[]={91,92,93,94,7,24};for(int i=0;i<6;++i){RECT r=at(row2[i]);auto g=programmerGrid::scaled(programmerGrid::cell(2*i,2,programmerGrid::Command2Y),dpi);check(r.left==g.x&&r.top==g.y&&r.right-r.left==g.w,"EDIT transform row 2 grid");}}
    {const int ids[]={28,29,23,22};for(int i=0;i<4;++i){RECT r=at(ids[i]);auto g=programmerGrid::scaled(programmerGrid::cell(2*i,2,programmerGrid::ToolsY),dpi);check(r.left==g.x&&r.top==g.y&&r.right-r.left==g.w,"EDIT tools row grid");}}
    for(int i=0;i<2;++i){RECT r=at(36+i);auto g=programmerGrid::scaled(programmerGrid::cell(10+i,1,programmerGrid::ToolsY),dpi);check(r.left==g.x&&r.top==g.y&&r.right-r.left==g.w&&r.bottom-r.top==g.h,"UNDO/REDO grid");}
  }
  count=publications;SendMessageW(window,WM_COMMAND,30,0);
  check(!IsWindowEnabled(GetDlgItem(window,13)),"Teardown fixture did not start preparation");
  editor.close();check(publications==count&&!programmer(),"Closed editor published a late DRAW job");
  DestroyWindow(parent);std::cout<<"PASS hidden native DRAW: completed-stroke-only publication, all transforms, Undo/Redo, ROM protection/copy, high-resolution sibling preservation, portable authored grid, revision rejection, pending-worker teardown and100/125/150/200% alignment\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
