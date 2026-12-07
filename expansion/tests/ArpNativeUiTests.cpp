// GPL-2.0-or-later. Native ARP page opens on the real Editor at both scales.
// No processor/audio timing assumptions: processor continuity is independently
// tested by PluginTests; this fixture verifies actual UI requests and hit paths.
#include "Editor.h"
#include "InitState.h"
#include "ArpPanel.h"
#include "PresetGdiPainter.h"
#include <iostream>
#include <filesystem>
#include <stdexcept>
using namespace xs;
static int count=0;
static void check(bool v,const char*why){++count;if(!v)throw std::runtime_error(why);}
int main(){try{
  WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"ArpNativeUiTestHost";RegisterClassW(&wc);
  for(int zoom:{1,2}){
    State state=newInstanceState();state[ArpChordMode]=0.;table::Document doc;arp::Patch patch;
    patch.slots[0].length=12;patch.slots[0].steps[0].note=0;patch.slots[1].play.valid=true;patch.slots[1].play.stepBeats=.3f;
    doc.arp=std::make_shared<arp::Patch>(patch);
    arp::MonitorSnapshot monitor;monitor.available=true;
    uint64_t revision=0;int begins=0,ends=0,host=0,requests=0;
    int learnCalls=0,lastLearnSlot=-1;bool acceptLearn=true;
    Editor editor(nullptr);
    editor.read=[&]{return state;};editor.readAssets=[&]{return doc;};
    editor.readAssetsRevision=[&]{return revision;};editor.readArpMonitor=[&]{return monitor;};
    editor.begin=[&](int){++begins;};editor.end=[&](int){++ends;};
    editor.change=[&](int id,double v){state[id]=v;++host;if(id==ArpSlot){monitor.slot.requested=discrete(id,v);if(monitor.slot.requested==1&&!doc.arp->keepSettings&&arp::slotRateIndex(doc.arp->slots[1].play.stepBeats)<0)monitor.slot.reason=arp::SlotReason::UnsupportedRate;}};
    editor.editArp=[&](const arp::edit::Request&r){arp::edit::Changes changes;if(!arp::edit::apply(doc,r,changes))return false;++requests;++revision;return true;};
    // Mock just the native UI-to-controller seam. No audio-thread timing
    // assumptions; PluginTests independently exercises real held-key capture.
    editor.learnArpChord=[&](int slot){
      ++learnCalls;lastLearnSlot=slot;
      if(!acceptLearn)return false;
      arp::edit::Request r;r.kind=arp::edit::Kind::LearnedChord;r.slot=slot;r.chord.count=3;
      r.chord.intervals[0]=0;r.chord.intervals[1]=4;r.chord.intervals[2]=7;
      arp::edit::Changes changes;if(!arp::edit::apply(doc,r,changes))return false;
      if(changes.chords!=(1u<<slot)||changes.slots||changes.keep)return false;
      ++revision;return true;
    };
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
    auto route=[&](int slot,int target,int source) {
      writeSource([&](int id,double value){state[id]=value;},slot,source);
      state[matrixId(slot,2)]=.75;doc.matrixTargets[slot]=uint8_t(target);
    };
    shot(L"compact");
    click(arpUi::compactCell(1,0));check(requests==0&&host==0,"compact is read-only");
    click(arpUi::settings(5,false));paint();shot(L"expanded");
    {
      const State savedState=state;
      const auto savedTargets=doc.matrixTargets;
      const std::array<int,4> savedCalls={host,requests,begins,ends};
      state[ArpState]=.5;state[Unison]=2./3.;state[Width]=.375;
      doc.matrixTargets.fill(0);
      route(0,ArpRateDestination,1);route(1,ArpSwingDestination,6);route(2,UnisonWidthDestination,10);
      ++revision;
      check(modulationRoutes(state,ArpRate,doc.matrixTargets)==1u&&modulationRoutes(state,ArpSwing,doc.matrixTargets)==2u&&
            modulationRoutes(state,Width,doc.matrixTargets)==4u,"marker snapshot route identities");
      const auto markedState=state;const auto markedTargets=doc.matrixTargets;const auto markedRevision=revision;
      paint();shot(L"arp-timing-markers");
      click(arpUi::done());click(arpUi::tab(0));check(editor.morphPage==0,"matrix page for Width marker");
      paint();shot(L"unison-width-marker");
      click(arpUi::tab(2));click(arpUi::settings(5,false));
      check(editor.morphPage==2&&state==markedState&&doc.matrixTargets==markedTargets&&revision==markedRevision&&
            savedCalls==std::array<int,4>{host,requests,begins,ends},"marker screenshots changed host state or sent edits");
      state=savedState;doc.matrixTargets=savedTargets;++revision;paint();
    }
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
    const auto polarity=fieldBounds(lfoLayout::modeField(1,LfoPolarity,"POLARITY",48));
    const arpUi::PanelView expanded(state,doc,monitor,true,0);
    check(arpUi::hit(expanded,polarity.x+polarity.w/2,polarity.y+polarity.h/2).kind==arpUi::TargetKind::Blocked,"LFO polarity probe reaches the blocked ARP overlay");
    int before=host;click(polarity);check(host==before,"overlay consumes underlying hits");
    click(arpUi::keep());check(doc.arp->keepSettings&&requests==3,"keep settings remains a separate editable field");
    click(arpUi::keep());check(!doc.arp->keepSettings&&requests==4,"keep off");
    click(arpUi::slot(1,true));check(host==before+1&&monitor.slot.active==0&&monitor.slot.reason==arp::SlotReason::UnsupportedRate,"slot request is not active");
    // Themed pattern popup: disabled header, KEEP, CONVERT submenu. Explicitly
    // choose the first named rate by keyboard; no implicit request/activation.
    click(arpUi::pattern(true));shot(L"refused-rate");key(VK_DOWN);key(VK_DOWN);key(VK_RIGHT);key(VK_RETURN);
    check(requests==5&&arp::slotRateIndex(doc.arp->slots[1].play.stepBeats)==0&&monitor.slot.active==0,"explicit conversion only");
    check(begins==ends,"balanced host gestures");
    // Locate the expanded title icon using the same 100% GDI font measure
    // and shared hit ruler as Editor (rather than guessing device pixels).
    // Keyboard navigation follows root CHORD -> CHORD -> LEARN -> USER n.
    presets::GdiPainter measure(nullptr,double(zoom));
    const int titleRight=arpUi::TitleCenterQuarter/4+(measure.textWidth("ARPEGGIATOR",11,true)+1)/2;
    const int titleY=identityHeader::y(arpUi::overlay)+identityHeader::ButtonHeight/2+48;
    const auto icon=arpUi::chordMenuIcon(titleRight,titleY);
    const Bounds expandedLearn{icon.x,icon.y-48,icon.w,icon.h};
    const Bounds compactLearn{arpUi::ColX,arpUi::CompactLabelY,arpUi::ColW,12};
    auto learnMenu=[&](Bounds entry,int user){
      click(entry);key(VK_DOWN);key(VK_RIGHT); // root CHORD, first child MODE
      key(VK_DOWN);key(VK_RIGHT);             // child CHORD, first choice OFF
      key(VK_UP);key(VK_RIGHT);               // wrap from OFF to LEARN, first USER 1
      for(int i=0;i<user;++i)key(VK_DOWN);
    };
    const int learnSlot=zoom==1?0:arp::UserChords-1,otherSlot=zoom==1?arp::UserChords-1:0;
    const int hostBeforeLearn=host,editsBeforeLearn=requests,gesturesBeforeLearn=begins;
    const auto stateBeforeLearn=state;
    auto revBeforeLearn=revision;
    learnMenu(expandedLearn,learnSlot);key(VK_RETURN);
    check(learnCalls==1&&lastLearnSlot==learnSlot&&revision==revBeforeLearn+1,"expanded LEARN dispatch/wrong user slot");
    const auto chord=doc.arp->chords[learnSlot];
    check(chord.count==3&&chord.intervals[0]==0&&chord.intervals[1]==4&&chord.intervals[2]==7,"mock LEARN chord lost");
    // Recall a different document after the menu is open, even if its chord
    // values happen to match. Menu revision must prevent a stale LEARN write.
    learnMenu(expandedLearn,otherSlot);
    auto recalled=std::make_shared<arp::Patch>(*doc.arp);doc.arp=recalled;++revision;revBeforeLearn=revision;
    key(VK_RETURN);
    check(learnCalls==1&&revision==revBeforeLearn&&doc.arp==recalled&&!doc.arp->chords[otherSlot].count,"stale expanded LEARN invoked callback or edited new document");
    // A failed capture (e.g. no held physical notes) calls the seam once, but
    // must not learn anything or change a host parameter.
    acceptLearn=false;learnMenu(expandedLearn,otherSlot);key(VK_RETURN);
    check(learnCalls==2&&lastLearnSlot==otherSlot&&revision==revBeforeLearn&&!doc.arp->chords[otherSlot].count,"refused LEARN modified assets");
    acceptLearn=true;
    // Same action is available through the compact title, not just the
    // measured expanded icon. Both paths run at 100% and at 200%.
    click(arpUi::done());paint();
    learnMenu(compactLearn,otherSlot);key(VK_RETURN);
    check(learnCalls==3&&lastLearnSlot==otherSlot&&revision==revBeforeLearn+1&&doc.arp->chords[otherSlot].count==3,"compact LEARN dispatch");
    check(host==hostBeforeLearn&&requests==editsBeforeLearn&&begins==gesturesBeforeLearn&&ends==gesturesBeforeLearn&&state==stateBeforeLearn,"LEARN wrote host or ordinary editor parameters");
    click(arpUi::tab(0));check(editor.morphPage==0,"DONE then MATRIX");
    click(arpUi::tab(1));check(editor.morphPage==1,"MORPH still accessible");
    click(arpUi::tab(2));click(arpUi::settings(5,false));key(VK_ESCAPE);click(arpUi::tab(0));check(editor.morphPage==0,"Escape exits expanded edit");
    {
      const auto priorState=state;const auto priorTargets=doc.matrixTargets;
      const std::array<int,4> priorCalls={host,requests,begins,ends};
      state=newInstanceState();doc.matrixTargets.fill(0);
      route(0,AmpVolumeDestination,10);
      constexpr int depths[]={Lfo2PitchDepthDestination,Lfo2FilterDepthDestination,Lfo3PitchDepthDestination,
                              Lfo3FilterDepthDestination,Lfo4PitchDepthDestination,Lfo4FilterDepthDestination};
      for(int i=0;i<6;++i)route(i+1,depths[i],i%2?2:4);
      for(int lfo=1;lfo<=3;++lfo){
        state[lfoParam(lfo,1)]=.5+.05*lfo;state[lfoParam(lfo,2)]=.5-.05*lfo;
      }
      ++revision;
      const auto expectedState=state;const auto expectedTargets=doc.matrixTargets;const auto expectedRevision=revision;
      check(modulationRoutes(state,23,doc.matrixTargets)==1u&&!modulated(state,5,doc.matrixTargets)&&
            !modulated(state,6,doc.matrixTargets),"AMP or LFO1 marker identity in depth screenshots");
      const wchar_t* names[]={L"amp-lfo2-depth-markers",L"amp-lfo3-depth-markers",L"amp-lfo4-depth-markers"};
      for(int lfo=1;lfo<=3;++lfo){
        const int pitchSlot=2*lfo-1;
        check(modulationRoutes(state,lfoParam(lfo,1),doc.matrixTargets)==(1u<<pitchSlot)&&
              modulationRoutes(state,lfoParam(lfo,2),doc.matrixTargets)==(1u<<(pitchSlot+1)),"wrong LFO tab depth marker");
        click(lfoTabs::bounds(lfo));paint();shot(names[lfo-1]);
      }
      click(lfoTabs::bounds(0));
      check(editor.morphPage==0&&state==expectedState&&doc.matrixTargets==expectedTargets&&revision==expectedRevision&&
            priorCalls==std::array<int,4>{host,requests,begins,ends},"LFO tab screenshots edited the host or document");
      state=priorState;doc.matrixTargets=priorTargets;++revision;
    }
    editor.close();DestroyWindow(parent);
  }
  std::cout<<"PASS native ARP UI: "<<count<<" checks at 100% and 200%\n";
  return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}}
