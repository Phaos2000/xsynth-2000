// GPL-2.0-or-later. Native ARP page opens on the real Editor at both scales.
// No processor/audio timing assumptions: processor continuity is independently
// tested by PluginTests; this fixture verifies actual UI requests and hit paths.
#include "ArpBrowserView.h"
#include "ArpPatternLibrary.h"
#include <fstream>
#include <iterator>
#include <optional>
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
// A real editor window drives the production catalog against synthetic inputs.
// The controller callback captures the live preview separately from its document.
static void browserWorkflow(const WNDCLASSW& wc, int zoom) {
  namespace fs = std::filesystem;
  namespace lib = xs::arp::library;
  namespace view = xs::arpBrowser;
  const auto base = fs::absolute(fs::path("arp-native-ui-review") /
      ("browser-" + std::to_string(zoom * 100) + "-" + std::to_string(GetCurrentProcessId())
       + "-" + std::to_string(GetTickCount64())));
  const auto factory = base / "factory.json";
  const auto users = base / "user";
  fs::create_directories(users);

  lib::Entry alpha, beta;
  alpha.category = "TEST"; alpha.author = "QA"; alpha.name = "ALPHA";
  alpha.pattern.steps[0].note = 2;
  beta = alpha; beta.name = "BETA"; beta.pattern.steps[0].note = 7;
  beta.pattern.steps[1].vel = 62; beta.pattern.steps[3].on = false;
  beta.pattern.laneLen[arp::Note] = 5;
  beta.pattern.play.valid = true; beta.pattern.play.stepBeats = .5f;
  auto gamma = alpha; gamma.name = "GAMMA"; gamma.category = "OTHER";
  std::vector<lib::Entry> fixtures{alpha, beta, gamma};
  for (int i = 0; i < view::VisibleRows; ++i) {
    auto extra = gamma; extra.name = "ROW " + std::to_string(i + 1);
    extra.pattern.steps[0].note = int8_t(i);
    fixtures.push_back(extra);
  }
  fixtures[2].pattern.length = 8; // different trigger length from A-D request on the authored slot
  fixtures.back().name = "DOWN-UP INCLUSIVE 1/16 A";
  const auto factoryText = lib::factoryJson(fixtures);
  { std::ofstream out(factory, std::ios::binary); out << factoryText; check(bool(out), "write synthetic pattern set"); }
  struct Env {
    std::wstring key, previous;
    Env(const wchar_t* name, const fs::path& value) : key(name) {
      auto n = GetEnvironmentVariableW(name, nullptr, 0);
      if (n) {
        previous.resize(n);
        previous.resize(GetEnvironmentVariableW(name, previous.data(), n));
      }
      check(SetEnvironmentVariableW(name, value.c_str()) != FALSE, "set isolated browser path");
    }
    ~Env() { SetEnvironmentVariableW(key.c_str(), previous.empty() ? nullptr : previous.c_str()); }
  } factoryEnv(L"XSYNTH_ARP_FACTORY_FILE", factory), userEnv(L"XSYNTH_ARP_USER_DIR", users);

  auto state = newInstanceState();
  auto original = arp::Patch{};
  original.keepSettings = true;
  original.slots[2].steps[0].note = -7;
  original.slots[1].steps[0].note = -3;
  original.chords[0].count = 2; original.chords[0].intervals[1] = 4;
  table::Document doc;
  doc.arp = std::make_shared<const arp::Patch>(original);
  doc.arpNames[2].set("ORIGINAL");
  const auto untouchedName = doc.arpNames[1].text();
  const auto originalState = state;
  arp::MonitorSnapshot monitor;
  monitor.available = true; monitor.slot.active = 2;
  monitor.slot.requested = monitor.slot.queued = 1;
  int begins = 0, writes = 0, ends = 0, edits = 0, previewStarts = 0, previewStops = 0;
  uint64_t revision = 0;
  std::optional<arp::Pattern> livePreview;
  int previewSlot = -1;
  Editor editor(nullptr);
  editor.read = [&] { return state; };
  editor.begin = [&](int) { ++begins; };
  editor.change = [&](int id, double v) { ++writes; state[id] = v; };
  editor.end = [&](int) { ++ends; };
  editor.readAssets = [&] { return doc; };
  editor.readAssetsRevision = [&] { return revision; };
  editor.readArpMonitor = [&] { return monitor; };
  editor.previewArp = [&](int slot, const arp::Pattern* preview) {
    if (preview) { ++previewStarts; previewSlot = slot; livePreview = *preview; }
    else { ++previewStops; livePreview.reset(); }
    return true;
  };
  editor.editArp = [&](const arp::edit::Request& request) {
    arp::edit::Changes changes;
    if (!arp::edit::apply(doc, request, changes)) return false;
    ++edits; ++revision; livePreview.reset(); return true;
  };
  auto window = CreateWindowW(wc.lpszClassName, L"ARP browser", WS_OVERLAPPEDWINDOW,
      0, 0, NativeWidth * zoom + 40, NativeHeight * zoom + 60, nullptr, nullptr, wc.hInstance, nullptr);
  auto child = editor.open(window, NativeWidth * zoom, NativeHeight * zoom);
  check(child != nullptr, "native browser test editor opens");
  auto point = [&](int x, int y) { return MAKELPARAM(x * zoom, y * zoom); };
  auto mouseClick = [&](LPARAM xy) {
    SendMessageW(child, WM_LBUTTONDOWN, MK_LBUTTON, xy);
    SendMessageW(child, WM_LBUTTONUP, 0, xy);
  };
  auto centre = [&](auto r) { return point(r.x + r.w / 2, r.y + r.h / 2); };
  auto click = [&](auto r) { mouseClick(centre(r)); };
  auto panelClick = [&](Bounds b) { b.y += faceGrid::HeaderHeight; click(b); };
  auto key = [&](WPARAM vk) { SendMessageW(child, WM_KEYDOWN, vk, 0); };
  auto type = [&](const wchar_t* p) { for (; *p; ++p) SendMessageW(child, WM_CHAR, *p, 0); };
  auto open = [&] { panelClick(arpUi::pattern(false)); };
  auto samePattern = [](const arp::Pattern& a, const arp::Pattern& b) {
    arp::Patch l, r; l.slots[0] = a; r.slots[0] = b;
    return arp::state::encode(l) == arp::state::encode(r);
  };
  auto scan = [&] { lib::Catalog c; c.scan(factory, users); return c; };
  auto userEntries = [&] {
    std::vector<lib::Entry> result;
    for (const auto& e : scan().entries) if (e.user) result.push_back(e);
    return result;
  };
  auto snapshot = [&](const wchar_t* name) {
    auto target = base / (std::wstring(name) + L".png");
    check(editor.snapshot(target.c_str(), zoom * 100), "browser native snapshot");
  };

  panelClick(arpUi::tab(2)); open();
  check((SendMessageW(child, WM_GETDLGCODE, 0, 0) & DLGC_WANTALLKEYS) != 0,
        "browser requests keyboard navigation from the host");
  check(!livePreview && edits == 0, "opening must not audition or load");
  SendMessageW(child, WM_MOUSEMOVE, 0, centre(view::patternRow(2)));
  check(!livePreview && !previewStarts && !edits, "unsafe audition refused while slot B is queued");
  SendMessageW(child, WM_MOUSEMOVE, 0, centre(view::patternRow(0)));
  check(previewSlot == 2 && livePreview && samePattern(*livePreview, alpha.pattern),
        "mouse hover auditions selected row on audible slot");
  key(VK_DOWN);
  check(previewStarts >= 2 && livePreview && samePattern(*livePreview, beta.pattern),
        "keyboard navigation auditions next row");
  snapshot(L"audition");
  key(VK_END);
  check(livePreview && samePattern(*livePreview, fixtures.back().pattern),
        "End reaches and auditions a row below the first viewport");
  snapshot(L"end-of-list");
  key(VK_ESCAPE);
  check(!livePreview && previewStops && edits == 0 && revision == 0 &&
        arp::state::encode(*doc.arp) == arp::state::encode(original) && doc.arpNames[2].text() == "ORIGINAL",
        "Escape restores original and leaves document clean");
  key(VK_F4); click(view::categoryRow(2)); // ALL, OTHER, TEST, USER
  SendMessageW(child, WM_MOUSEMOVE, 0, centre(view::patternRow(1)));
  key(VK_RETURN);
  const auto loaded = arp::state::encode(*doc.arp);
  auto expected = original; expected.slots[2] = beta.pattern;
  check(edits == 1 && revision == 1 && loaded == arp::state::encode(expected)
        && doc.arpNames[2].text() == beta.name && doc.arpNames[1].text() == untouchedName,
        "load commits named template once to audible slot and preserves all other assets");
  check(monitor.slot.queued == 1 && state == originalState && !begins && !writes && !ends,
        "browse, preview, cancel and load with KEEP preserve all host controls and queued request");

  open(); SendMessageW(child, WM_MOUSEMOVE, 0, centre(view::patternRow(0)));
  click(view::SaveAs); snapshot(L"save-as"); type(L"MY TEST COPY"); key(VK_RETURN);
  auto saved = userEntries();
  check(saved.size() == 1 && saved[0].name == "MY TEST COPY" && samePattern(saved[0].pattern, beta.pattern),
        "Save As writes one playable user copy");
  click(view::categoryRow(3)); click(view::patternRow(0)); click(view::Rename);
  type(L"MY RENAMED COPY"); key(VK_RETURN);
  auto renamed = userEntries();
  check(renamed.size() == 1 && renamed[0].name == "MY RENAMED COPY"
        && samePattern(renamed[0].pattern, beta.pattern), "Rename persists with exact pattern payload");
  snapshot(L"renamed");
  key(VK_ESCAPE);
  check(edits == 1 && revision == 1 && loaded == arp::state::encode(*doc.arp)
        && doc.arpNames[2].text() == beta.name, "file-only actions preserve recalled slot and name");
  key(VK_F4); click(view::categoryRow(2)); click(view::Cancel);
  panelClick(arpUi::arrow(1, false));
  check(edits == 2 && doc.arpNames[2].text() == "ALPHA", "next arrow wraps inside TEST category");
  panelClick(arpUi::arrow(0, false));
  check(edits == 3 && doc.arpNames[2].text() == "BETA", "previous arrow wraps inside TEST category");
  key(VK_F4); SendMessageW(child, WM_MOUSEMOVE, 0, centre(view::patternRow(0)));
  monitor.available = false; key(VK_RETURN);
  check(edits == 3 && !livePreview, "stale telemetry prevents browser load");
  key(VK_ESCAPE); monitor.available = true;
  auto field = arpUi::pattern(false); field.y += faceGrid::HeaderHeight;
  SendMessageW(child, WM_RBUTTONDOWN, MK_RBUTTON, centre(field));
  SendMessageW(child, WM_RBUTTONUP, 0, centre(field));
  key(VK_DOWN); key(VK_RETURN);
  check(!doc.arp->keepSettings && edits == 4, "right-click pattern menu changes KEEP");
  key(VK_F4); click(view::categoryRow(1)); // OTHER
  click(view::patternRow(0)); key(VK_RETURN);
  check(edits==5 && doc.arp->slots[2].length==8 && doc.arpNames[2].text()=="GAMMA",
        "explicit load remains available for a queued-grid-incompatible preview");
  std::ifstream in(factory, std::ios::binary);
  check(std::string(std::istreambuf_iterator<char>(in), {}) == factoryText,
        "factory file remains byte-identical after native user actions");
  editor.close(); DestroyWindow(window);
}

#include "ArpDrawNativeChecks.h"

int main(){try{
  WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"ArpNativeUiTestHost";RegisterClassW(&wc);
  for(int zoom:{1,2}){
    browserWorkflow(wc, zoom);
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
    // The native lane menu targets confirmed audible slot C even while B is requested.
    {
      auto lanes=*doc.arp;auto& p=lanes.slots[2];p.length=6;p.laneLen[arp::Vel]=4;
      p.laneDir[arp::Vel]=arp::Dir::Rev;p.steps[0].note=-12;p.steps[4].vel=14;
      const std::array<int,4> initial={35,60,85,110};
      for(int i=0;i<4;++i)p.steps[i].vel=uint8_t(initial[i]);
      doc.arp=std::make_shared<arp::Patch>(lanes);++revision;
      monitor.available=true;monitor.slot={};monitor.slot.active=2;monitor.slot.requested=1;
      click(arpUi::tab(2));click(arpUi::settings(5,false));paint();
      const auto startEdits=requests;const auto startHost=host;const auto stored=state;
      const auto original=arp::state::encode(*doc.arp);
      auto dialogKey=[&](WPARAM k){
        MSG msg{};msg.hwnd=w;msg.message=WM_KEYDOWN;msg.wParam=k;
        return SendMessageW(w,WM_GETDLGCODE,k,reinterpret_cast<LPARAM>(&msg));
      };
      auto menuKeys=[&]{
        for(WPARAM k:{VK_LEFT,VK_RIGHT,VK_UP,VK_DOWN,VK_RETURN,VK_ESCAPE})
          check((dialogKey(k)&DLGC_WANTMESSAGE)!=0,"ARP popup must own navigation in dialog hosts");
      };
      // The themed lane menu can be reached through either its name or LEN.
      const auto label=arpUi::laneLabel(1);
      SendMessageW(w,WM_RBUTTONDOWN,MK_RBUTTON,pos(label));SendMessageW(w,WM_RBUTTONUP,0,pos(label));
      menuKeys();key(VK_ESCAPE);
      check((dialogKey(VK_DOWN)&DLGC_WANTALLKEYS)==0&&requests==startEdits,"closed lane menu releases keyboard routing");
      auto menuRow=[&](int row){
        click(arpUi::laneLength(1));menuKeys();
        for(int i=0;i<=row;++i)key(VK_DOWN);
      };
      auto action=[&](int row){menuRow(row);key(VK_RETURN);};
      auto expect=[&](std::array<int,4> values){
        const auto& edited=doc.arp->slots[2];
        for(int i=0;i<4;++i)check(edited.steps[i].vel==values[i],"wrong native lane transform");
        check(edited.steps[4].vel==14&&edited.steps[0].note==-12&&edited.laneDir[arp::Vel]==arp::Dir::Rev&&
              edited.length==6&&edited.len(arp::Vel)==4,"native transform changed other fields");
      };
      action(5);check(requests==startEdits&&arp::state::encode(*doc.arp)==original,"copy must not dirty a patch");
      action(2);expect({60,85,110,35});action(3);expect(initial);action(4);expect({110,85,60,35});
      action(7);expect({100,100,100,100});action(7);expect({100,100,100,100});
      action(6);expect(initial);action(6);
      check(requests==startEdits+5&&arp::state::encode(*doc.arp)==original,"native edits/unchanged paste or clear");
      menuRow(7);++revision;key(VK_RETURN);expect(initial);
      menuRow(7);monitor.slot.active=0;key(VK_RETURN);monitor.slot.active=2;
      check(requests==startEdits+5&&arp::state::encode(*doc.arp)==original&&state==stored&&host==startHost,
            "stale native lane menu or transform changed slot/host");
      click(arpUi::done());click(arpUi::tab(0));
    }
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
    arpDrawingChecks(w,zoom,doc,monitor,revision,requests);
    editor.close();DestroyWindow(parent);
  }
  std::cout<<"PASS native ARP UI: "<<count<<" checks at 100% and 200%\n";
  return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}}
