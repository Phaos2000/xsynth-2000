// GPL-2.0-or-later. Native capture, host slots, logical rulers and modifiers.
// Invoked from the real Editor fixture once per 100% and 200% scale.
#pragma once
static void arpDrawingChecks(HWND w,int zoom,xs::table::Document& doc,xs::arp::MonitorSnapshot& monitor,
                             uint64_t& revision,int& requests){
  using namespace xs;
  auto patch=std::make_shared<arp::Patch>();
  patch->slots[0].laneLen[arp::Vel]=5;
  patch->slots[0].steps[1].accent=true;
  patch->slots[0].steps[2].tie=true;
  doc.arp=patch;++revision;monitor={};monitor.available=true;
  auto pos=[&](Bounds r,int y){return MAKELPARAM((r.x+r.w/2)*zoom,(r.y+48+y)*zoom);};
  auto click=[&](Bounds r){auto p=pos(r,r.h/2);SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,p);SendMessageW(w,WM_LBUTTONUP,0,p);};
  click(arpUi::tab(2));click(arpUi::settings(5,false));
  using namespace arpUi;
  auto velocity=[&](int i,int y){return pos(editCell(1,i),y);};
  constexpr int bottom=LaneH-1;
  auto down=[&](LPARAM p){SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,p);};
  auto move=[&](LPARAM p,WPARAM flags=MK_LBUTTON){SendMessageW(w,WM_MOUSEMOVE,flags,p);};
  auto up=[&](LPARAM p,WPARAM flags=0){SendMessageW(w,WM_LBUTTONUP,flags,p);};
  auto value=[&](int i){return int(doc.arp->slots[0].steps[i].vel);};
  int old=requests;
  down(velocity(0,bottom));move(velocity(4,0));move(velocity(2,bottom));
  check(requests==old&&value(0)==100,"freehand paint is provisional until release");
  up(velocity(2,bottom));
  check(requests==++old&&value(0)==1&&value(1)==33&&value(2)==1&&value(3)==64&&value(4)==127,
        "freehand interpolates skipped columns and revisits in reverse");
  BYTE originalKeys[256]{},altKeys[256]{};
  check(GetKeyboardState(originalKeys)!=FALSE,"read test keyboard modifiers");
  std::copy_n(originalKeys,256,altKeys);altKeys[VK_MENU]|=0x80;
  check(SetKeyboardState(altKeys)!=FALSE,"set native Alt modifier");down(velocity(0,0));
  check(SetKeyboardState(originalKeys)!=FALSE,"restore test keyboard modifiers");
  move(velocity(4,bottom));move(velocity(2,bottom));up(velocity(2,bottom));
  check(requests==++old&&value(0)==127&&value(1)==64&&value(2)==1&&value(3)==64&&value(4)==127,
        "retracted Alt line restores prior values beyond its endpoint");
  down(velocity(2,bottom));up(velocity(7,0));
  check(requests==++old&&value(2)==1&&value(3)==26&&value(4)==51&&value(5)==100&&value(7)==100,
        "release without mousemove interpolates to ghost edge only");
  auto note=editCell(0,0);
  down(pos(note,20));move(pos(note,4),MK_LBUTTON|MK_SHIFT);up(pos(note,4),MK_SHIFT);
  check(requests==++old&&doc.arp->slots[0].steps[0].note==2,"single-cell Shift fine note drag remains relative");
  auto trig=[&](int i){auto r=editStep(i);return pos(r,r.h/2);};
  down(trig(1));move(trig(4));move(trig(2));up(trig(2));
  for(int i=1;i<=4;++i)check(!doc.arp->slots[0].steps[i].on,"trigger erase stroke must not toggle revisited steps");
  check(requests==++old&&doc.arp->slots[0].steps[1].accent&&doc.arp->slots[0].steps[2].tie,"trigger erase preserves other fields");
  down(trig(2));up(trig(4));
  check(requests==++old&&doc.arp->slots[0].steps[2].on&&doc.arp->slots[0].steps[3].on&&doc.arp->slots[0].steps[4].on,"trigger fill uses source polarity");
  const auto saved=arp::state::encode(*doc.arp);
  down(velocity(0,0));move(velocity(4,bottom));ReleaseCapture();up(velocity(4,bottom));
  down(velocity(0,0));move(velocity(4,bottom));++revision;up(velocity(4,bottom));
  down(velocity(0,0));monitor.slot.active=1;move(velocity(4,bottom));monitor.slot.active=0;up(velocity(4,bottom));
  down(velocity(0,0));move(velocity(4,bottom));SendMessageW(w,WM_CANCELMODE,0,0);up(velocity(4,bottom));
  down(velocity(0,0));move(velocity(4,bottom));monitor.slot.active=1;
  SendMessageW(w,WM_TIMER,1,0);monitor.slot.active=0;SendMessageW(w,WM_TIMER,1,0);up(velocity(4,bottom));
  down(velocity(0,0));move(velocity(4,bottom));SendMessageW(w,WM_KEYDOWN,VK_F4,0);
  check(GetCapture()!=w,"opening browser relinquishes provisional stroke capture");
  SendMessageW(w,WM_KEYDOWN,VK_ESCAPE,0);up(velocity(4,bottom));
  check(requests==old&&arp::state::encode(*doc.arp)==saved,"capture cancellation, recalled revision and changed slot discard drawings");
  auto extended=std::make_shared<arp::Patch>(*doc.arp);extended->slots[0].length=32;doc.arp=extended;++revision;
  down(velocity(0,0));move(velocity(4,bottom));up(velocity(4,bottom));
  check(requests==old&&doc.arp==extended,"extended pattern cannot be drawn into");
}
