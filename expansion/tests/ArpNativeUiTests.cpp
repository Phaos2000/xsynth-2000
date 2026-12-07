// GPL-2.0-or-later. Native ARP page opens on the real Editor at both scales.
// No processor/audio timing assumptions: processor continuity is independently
// tested by PluginTests; this fixture verifies actual UI requests and hit paths.
#include "Editor.h"
#include "InitState.h"
#include "ArpPanel.h"
#include <iostream>
#include <filesystem>
#include <stdexcept>
using namespace xs;
static int count=0;
static void check(bool v,const char*why){++count;if(!v)throw std::runtime_error(why);}
int main(){try{
  WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"ArpNativeUiTestHost";RegisterClassW(&wc);
  for(int zoom:{1,2}){
    State state=newInstanceState();table::Document doc;arp::Patch patch;
    patch.slots[0].length=12;patch.slots[0].steps[0].note=0;patch.slots[1].play.valid=true;patch.slots[1].play.stepBeats=.3f;
    doc.arp=std::make_shared<arp::Patch>(patch);
    arp::MonitorSnapshot monitor;monitor.available=true;
    uint64_t revision=0;int begins=0,ends=0,host=0,requests=0;
    Editor editor(nullptr);
    editor.read=[&]{return state;};editor.readAssets=[&]{return doc;};
    editor.readAssetsRevision=[&]{return revision;};editor.readArpMonitor=[&]{return monitor;};
    editor.begin=[&](int){++begins;};editor.end=[&](int){++ends;};
    editor.change=[&](int id,double v){state[id]=v;++host;if(id==ArpSlot){monitor.slot.requested=discrete(id,v);if(monitor.slot.requested==1&&!doc.arp->keepSettings&&arp::slotRateIndex(doc.arp->slots[1].play.stepBeats)<0)monitor.slot.reason=arp::SlotReason::UnsupportedRate;}};
    editor.editArp=[&](const arp::edit::Request&r){arp::edit::Changes changes;if(!arp::edit::apply(doc,r,changes))return false;++requests;++revision;return true;};
    HWND parent=CreateWindowW(wc.lpszClassName,L"t",WS_OVERLAPPEDWINDOW,0,0,NativeWidth*zoom+40,NativeHeight*zoom+60,nullptr,nullptr,wc.hInstance,nullptr);
    HWND w=editor.open(parent,NativeWidth*zoom,NativeHeight*zoom);check(w!=nullptr,"editor opens");
    auto pos=[&](Bounds b,int dy=0){return MAKELPARAM((b.x+b.w/2)*zoom,(b.y+b.h/2+48+dy)*zoom);};
    auto click=[&](Bounds b){SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,pos(b));SendMessageW(w,WM_LBUTTONUP,0,pos(b));};
    auto drag=[&](Bounds b,int dy){SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,pos(b));SendMessageW(w,WM_MOUSEMOVE,MK_LBUTTON,pos(b,dy));SendMessageW(w,WM_LBUTTONUP,0,pos(b,dy));};
    auto key=[&](WPARAM k){SendMessageW(w,WM_KEYDOWN,k,0);};
    auto paint=[&]{InvalidateRect(w,nullptr,FALSE);UpdateWindow(w);};
    click(arpUi::tab(2));check(editor.morphPage==2,"ARP tab");paint();
    std::filesystem::create_directories("arp-native-ui-review");
    auto shot=[&](const wchar_t*name){auto path=std::filesystem::path("arp-native-ui-review")/(std::wstring(name)+L"-"+std::to_wstring(zoom*100)+L".png");check(editor.snapshot(path.c_str(),zoom*100),"native snapshot");};
    shot(L"compact");
    click(arpUi::compactCell(1,0));check(requests==0&&host==0,"compact is read-only");
    click(arpUi::settings(5,false));paint();shot(L"expanded");
    click(arpUi::editStep(0));check(!doc.arp->slots[0].steps[0].on&&requests==1,"expanded trigger click writes one slot edit");
    drag(arpUi::editCell(0,0),-12);check(doc.arp->slots[0].steps[0].note==6&&requests==2,"note drag commits once");
    click(arpUi::editStep(13));check(requests==2,"ghost step blocked");
    // A queued slot can become active between two pointer messages.
    auto trigger=arpUi::editStep(1);SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,pos(trigger));
    monitor.slot.active=2;SendMessageW(w,WM_LBUTTONUP,0,pos(trigger));check(requests==2&&doc.arp->slots[2].steps[1].on,"slot switch during click must not edit new slot");
    monitor.slot.active=0;
    monitor.available=false;click(arpUi::editStep(1));check(requests==2,"unconfirmed slot blocked");
    monitor.available=true;
    // Explicitly extend one independent lane as a recalled document would:
    auto large=*doc.arp;large.slots[0].laneLen[arp::Note]=32;doc.arp=std::make_shared<arp::Patch>(large);++revision;
    click(arpUi::editStep(1));drag(arpUi::editCell(0,0),-10);click(arpUi::laneLength(0));check(requests==2&&doc.arp->slots[0].len(arp::Note)==32,"extended slot stays unchanged");
    // No click-through to the underlying LFO/EG/Voice panel while expanded.
    int before=host;click({30,240,16,16});check(host==before,"overlay consumes underlying hits");
    click(arpUi::keep());check(doc.arp->keepSettings&&requests==3,"keep settings remains a separate editable field");
    click(arpUi::keep());check(!doc.arp->keepSettings&&requests==4,"keep off");
    click(arpUi::slot(1,true));check(host==before+1&&monitor.slot.active==0&&monitor.slot.reason==arp::SlotReason::UnsupportedRate,"slot request is not active");
    // Themed pattern popup: disabled header, KEEP, CONVERT submenu. Explicitly
    // choose the first named rate by keyboard; no implicit request/activation.
    click(arpUi::pattern(true));shot(L"refused-rate");key(VK_DOWN);key(VK_DOWN);key(VK_RIGHT);key(VK_RETURN);
    check(requests==5&&arp::slotRateIndex(doc.arp->slots[1].play.stepBeats)==0&&monitor.slot.active==0,"explicit conversion only");
    check(begins==ends,"balanced host gestures");
    click(arpUi::done());paint();click(arpUi::tab(0));check(editor.morphPage==0,"DONE then MATRIX");
    click(arpUi::tab(1));check(editor.morphPage==1,"MORPH still accessible");
    click(arpUi::tab(2));click(arpUi::settings(5,false));key(VK_ESCAPE);click(arpUi::tab(0));check(editor.morphPage==0,"Escape exits expanded edit");
    editor.close();DestroyWindow(parent);
  }
  std::cout<<"PASS native ARP UI: "<<count<<" checks at 100% and 200%\n";
  return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}}
