// GPL-2.0-or-later. PresetEditorBridge.h against a stand-in for Editor::Impl: the real
// embedded bank (RCDATA), real decodeDocument, Win32 messages (keys, chars, clicks),
// audition + Escape restoring the sound, the hidden Legacy pack, saving a user file,
// and drawing with the GDI painter.
#include "Core.h"
#include "PresetEditorBridge.h"
#include <atomic>
#include <functional>
#include <iostream>
using namespace xs;
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }

struct FakeOwner {
  std::function<State()> read;
  std::function<double()> readTempo;
  std::function<table::Document()> readAssets;
  std::function<bool(const State &, const table::Document &)> restoreDocument;
};
struct FakeUi {
  FakeOwner *owner = nullptr; std::wstring preferenceKey; HWND window{}; HDC dc{}; double scale = 1;
  factory::Browser presets; State state = defaults(); table::Document doc; int imports = 0, exports = 0, inits = 0;
  const theme::Style &style() const { return theme::style(theme::Id::Graphite); }
  int unscaled(int v) const { return v; }
  bool applyPatch(const State &s) { state = s; return true; }
  bool patch(bool save) { if (save) ++exports; else ++imports; return true; }
  bool importDssi() { return true; }
  void factoryPreset(int) { ++inits; state = factory::initState(); }
  // Module menus: the bridge hosts them; picks come back here.
  int lastSection = -1, lastCommand = 0; bool pasteReady = false;
  bool canPaste(int) const { return pasteReady; }
  presets::layout::Rect moduleIcon(int section) const { return menu::iconBox(100 + 120 * section, 59); }
  void sectionCommand(int section, int command) { lastSection = section; lastCommand = command; }
};
static LPARAM at(int x, int y) { return MAKELPARAM(x, y); }

int main() {
  FakeUi ui; FakeOwner owner; ui.owner = &owner;
  owner.read = [&] { return ui.state; };
  owner.readAssets = [&] { return ui.doc; };
  owner.restoreDocument = [&](const State &s, const table::Document &d) { ui.state = s; ui.doc = d; return true; };
  ui.window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 992, 568, nullptr, nullptr, nullptr, nullptr);
  BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), 992, -568, 1, 32, BI_RGB}; void *bits = nullptr;
  ui.dc = CreateCompatibleDC(nullptr); auto bmp = CreateDIBSection(ui.dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); SelectObject(ui.dc, bmp);

  PresetBridge<FakeUi> bridge(ui);
  bridge.start();
  auto root = std::filesystem::temp_directory_path() / L"xsynth-bridge-test"; std::error_code ec; std::filesystem::remove_all(root, ec);
  bridge.host.root = root; // hermetic: never the real Documents folder
  auto bank = presets::win::embeddedBank();
  check(bank.size() >= 1, "embedded bank present");
  // WIP bank: the factory set is copied into the library as editable user files.
  check(presets::FactoryBankIsWip && presets::seedWip(root, bank, &presets::safeFileStem) == int(bank.size()), "WIP copies of every factory preset");
  check(presets::seedWip(root, bank, &presets::safeFileStem) == 0, "seeding happens once per preset id");
  LRESULT r = 0;
  check(!bridge.message(WM_KEYDOWN, VK_DOWN, 0, r), "closed overlay does not take input");

  // Audition with the keyboard, then Escape restores the sound from before.
  State before = ui.state; ui.state[21] = .123; before = ui.state;
  bridge.openBrowser(); auto rev = bridge.revision;
  check(bridge.active() && rev > 0, "BROWSE opens the overlay");
  check(bridge.message(WM_GETDLGCODE, 0, 0, r) && (r & DLGC_WANTCHARS), "overlay asks the host for keys");
  bridge.message(WM_KEYDOWN, VK_DOWN, 0, r);
  int cur = bridge.host.current; check(cur >= 0, "Down auditions the first preset");
  if (cur >= 0) {
    auto &e = bridge.host.lib.entries[size_t(cur)]; State s; table::Document d;
    std::ifstream in(bridge.host.absolute(e), std::ios::binary); std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    check(e.source == presets::Source::User && e.pack() == std::string("User / ") + presets::WipFolder && decodeDocument(b.data(), b.size(), s, d) && factory::sameSound(ui.state, s), "audition loads the editable WIP copy");
    check(ui.presets.label(ui.state) == e.meta.name, "header label is the preset name");
  }
  bridge.message(WM_KEYDOWN, VK_ESCAPE, 0, r);
  check(!bridge.active() && factory::sameSound(ui.state, before) && bridge.revision > rev, "Escape restores the previous sound and closes");

  // Header arrows: next preset, kept.
  bridge.step(1); check(bridge.host.current >= 0 && !bridge.active(), "header arrow loads without opening the overlay");

  // Typing goes to search; the overlay draws.
  bridge.openBrowser();
  for (wchar_t ch : std::wstring(L"lead")) bridge.message(WM_CHAR, ch, 0, r);
  check(bridge.host.browser.query.text == "lead" && bridge.host.browser.list.size() <= bank.size(), "WM_CHAR types into search");
  bridge.draw(); GdiFlush();
  auto *px = static_cast<uint32_t *>(bits); check(px[200 * 992 + 400] != 0, "overlay drew pixels");
  bridge.message(WM_KEYDOWN, VK_ESCAPE, 0, r); // clears search
  bridge.message(WM_KEYDOWN, VK_ESCAPE, 0, r); // cancels
  check(!bridge.active(), "two Escapes: clear search, then close");

  // Legacy pack: picked in the query, the arrows walk historical patches.
  bridge.host.browser.query.packs = {presets::LegacyPack}; bridge.host.browser.refresh(bridge.host.lib);
  bridge.step(1);
  auto *e = bridge.host.currentEntry();
  check(e && presets::isLegacy(*e) && factory::sameSound(ui.state, factory::presetState(e->factoryIndex)), "Legacy preset loads its historical state");
  bridge.host.browser.query.packs.clear(); bridge.host.browser.refresh(bridge.host.lib);

  // Save as a user preset, then it loads back from disk.
  ui.state[22] = .456; State saved = ui.state;
  bridge.host.openSave(true); bridge.host.sheet.meta.name = "Bridge Test";
  presets::GdiPainter p(ui.dc, 1); bridge.host.key(p, presets::Key::Enter);
  auto file = root / L"Bridge Test.XseDev";
  check(std::filesystem::exists(file) && ui.presets.label(ui.state) == "Bridge Test", "Save writes the user file and names the header");
  { std::ifstream in(file, std::ios::binary); std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); State s; table::Document d; presets::Meta m;
    check(decodeDocument(b.data(), b.size(), s, d) && presets::getMeta(d, m) && m.name == "Bridge Test" && factory::sameSound(s, saved), "saved file holds the sound and its metadata"); }
  ui.state = defaults();
  int user = bridge.host.lib.find(bridge.host.currentEntry() ? bridge.host.currentEntry()->meta.id : std::string());
  check(user >= 0 && bridge.host.audition(user) && factory::sameSound(ui.state, saved), "user preset loads back");

  // WIP presets can be saved over (no factory lock).
  { int wip = -1; for (int i = 0; i < int(bridge.host.lib.entries.size()); ++i) if (bridge.host.lib.entries[size_t(i)].pack() == std::string("User / ") + presets::WipFolder) wip = i;
    check(wip >= 0 && bridge.host.audition(wip), "WIP preset loads");
    auto path = bridge.host.absolute(bridge.host.lib.entries[size_t(wip)]); ui.state[23] = .789; bridge.host.openSave(false);
    std::ifstream in(path, std::ios::binary); std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); State s; table::Document d;
    check(decodeDocument(b.data(), b.size(), s, d) && std::abs(s[23] - .789) < 1e-9, "Save overwrites the WIP factory preset in place"); }
  // Header name menu opens on right-click and closes with Escape.
  bridge.nameMenu(500, 30); check(bridge.active() && bridge.host.menu.isOpen(), "name menu opens");
  bridge.message(WM_KEYDOWN, VK_ESCAPE, 0, r); check(!bridge.active(), "Escape closes the name menu");
  // Consume actual generation-tagged completion messages. A synthetic/stale
  // message must not join the active worker or clear its busy state.
  auto waitMutation = [&] {
    using B = PresetBridge<FakeUi>;
    bridge.message(B::MutateDone, 0, 0, r);
    check(bridge.mutation.sheet.busy, "stale generation message leaves active worker busy");
    const auto deadline = GetTickCount64() + 30000;
    while(bridge.mutation.sheet.busy && GetTickCount64() < deadline) {
      MSG m{};
      while(PeekMessageW(&m, ui.window, B::MutateDone, B::MutateDone, PM_REMOVE))
        bridge.message(m.message, m.wParam, m.lParam, r);
      if(bridge.mutation.sheet.busy) Sleep(1);
    }
    check(!bridge.mutation.sheet.busy, "actual generation completed");
  };
  // MUTATE: sheet opens on the current sound, GENERATE runs on the worker, a tile auditions,
  // CANCEL restores, KEEP plays the candidate and opens the save sheet noted "Mutated".
  { namespace L = presets::layout; namespace ms = presets::mutatesheet;
    ui.state = factory::initState(); ui.state[24] = 1; ui.state[21] = .6; State origin = ui.state;
    auto click = [&](presets::layout::Rect q) { bridge.message(WM_LBUTTONDOWN, 0, at(q.x + q.w / 2, q.y + q.h / 2), r); };
    bridge.host.hooks.mutate();
    check(bridge.host.mode == presets::EditorHost<PresetBridge<FakeUi>::Sound>::Mode::Mutate && bridge.active(), "MUTATE opens the sheet");
    click(L::mutButton(L::MutGenerate)); check(bridge.mutation.sheet.busy, "GENERATE starts the worker");
    waitMutation();
    check(!bridge.mutation.sheet.busy && bridge.mutation.sheet.ran && !bridge.mutation.sheet.tiles.empty(), "candidates arrive");
    click(L::mutTile(0)); check(!factory::sameSound(ui.state, origin), "a tile auditions its candidate");
    click(L::mutButton(L::MutCancel)); check(factory::sameSound(ui.state, origin) && !bridge.active(), "CANCEL restores the source");
    bridge.host.hooks.mutate(); click(L::mutButton(L::MutGenerate)); waitMutation();
    State kept = bridge.mutation.candidate(0)->state;
    click(L::mutTile(0)); click(L::mutButton(L::MutKeepButton));
    check(factory::sameSound(ui.state, kept) && bridge.host.mode == presets::EditorHost<PresetBridge<FakeUi>::Sound>::Mode::Save && bridge.host.sheet.meta.notes.find("Mutated (MUTATE") != std::string::npos, "KEEP plays the candidate and opens the save sheet");
    bridge.message(WM_KEYDOWN, VK_ESCAPE, 0, r);
    // INTO MORPH B: the source stays, the differences go into snapshot B, the wheel drives it.
    origin[MorphSwitch] = .5; ui.state = origin; ui.doc = {}; bridge.host.hooks.mutate(); click(L::mutTarget(1));
    bridge.mutation.sheet.locks = ((1u << mutate::SectionCount) - 1u) & ~(1u << mutate::Vcf);
    bridge.mutation.sheet.guards = 0;
    click(L::mutButton(L::MutGenerate)); waitMutation();
    State cand = bridge.mutation.candidate(0)->state; click(L::mutTile(0));
    check(bridge.mutation.sheet.canKeep(0) && ui.state[21] == cand[21] && !ui.doc.morph, "compatible B previews its actual scalar endpoint");
    click(L::mutButton(L::MutKeepButton));
    int diffs = 0; for (int id = 0; id < Count; ++id) diffs += cand[id] != origin[id] && morph::kind(id) != morph::Kind::Excluded;
    check(ui.doc.morph && ui.doc.morph->overlays[0].count == diffs && diffs > 0 && ui.state[21] == origin[21] && morph::sourceIndex(ui.state[MorphSource]) == morph::Wheel, "INTO MORPH B writes snapshot B and keeps the source");
    bridge.message(WM_KEYDOWN, VK_ESCAPE, 0, r); (void)ms::CandidateCount; }
  // The editor samples host tempo before starting the MUTATE worker. A short
  // alternating ARP pattern gives the worker thumbnail an audible tempo reference.
  {
    constexpr double hostTempo = 73.;
    const DWORD editorThread = GetCurrentThreadId();
    std::atomic<int> reads{0};
    std::atomic<DWORD> readerThread{0};
    owner.readTempo = [&] {
      ++reads;
      readerThread = GetCurrentThreadId();
      return hostTempo;
    };
    ui.state = factory::initState();
    ui.state[ArpState] = .5;
    ui.state[ArpRate] = 7./11;
    ui.state[ArpGate] = .1;
    auto pattern = std::make_shared<arp::Patch>();
    pattern->slots[0].length = 2;
    pattern->slots[0].steps[1].on = false;
    ui.doc = {};
    ui.doc.arp = pattern;

    bridge.host.hooks.mutate();
    auto &sheet = bridge.mutation.sheet;
    sheet.locks = (1u << mutate::SectionCount) - 1u;
    sheet.guards = 0;
    sheet.hold = 0;
    const auto request = presets::mutatectl::request(sheet);
    auto click = [&](presets::layout::Rect q) { bridge.message(WM_LBUTTONDOWN, 0, at(q.x + q.w / 2, q.y + q.h / 2), r); };
    click(presets::layout::mutButton(presets::layout::MutGenerate));
    waitMutation();
    check(reads == 1 && readerThread == editorThread, "GENERATE captures host tempo once on the editor thread");
    const auto *candidate = bridge.mutation.candidate(0);
    check(candidate && !sheet.tiles.empty(), "tempo fixture produced a candidate");
    if (candidate && !sheet.tiles.empty()) {
      mutate::RenderSpec spec;
      spec.note = request.note;
      spec.hold = request.hold;
      const auto fallback = mutate::thumbnail(mutate::render(candidate->state, candidate->doc, spec));
      spec.bpm = hostTempo;
      const auto expected = mutate::thumbnail(mutate::render(candidate->state, candidate->doc, spec));
      check(expected != fallback && sheet.tiles.front().thumb == expected, "worker thumbnail follows the captured BPM");
    }
    click(presets::layout::mutButton(presets::layout::MutCancel));
    owner.readTempo = {};
  }
  // RANDOM must select the embedded factory bank during WIP and must not play
  // a chosen seed against whatever USER slot happened to be in the origin.
  { namespace L = presets::layout; namespace ms = presets::mutatesheet;
    auto click = [&](presets::layout::Rect q) { bridge.message(WM_LBUTTONDOWN, 0, at(q.x + q.w / 2, q.y + q.h / 2), r); };
    State origin = factory::initState(); origin[24] = 1; origin[21] = .6;
    origin[oscParam(0, 0)] = 1; origin[oscParam(0, 2)] = 4. / 15;
    table::Document assets; std::vector<float> pcm(256);
    for (size_t i = 0; i < pcm.size(); ++i) pcm[i] = float(.7 * std::sin(6.283185307179586 * i / pcm.size()));
    assets.slots[4] = table::prepareUser(pcm, 256, 1, "Synthetic original");
    ui.state = origin; ui.doc = assets;
    auto *seed = presets::randomFactorySeed(bank, "Lead", 42); State seeded; table::Document seedDoc;
    bool seedOk = seed && decodeDocument(seed->data, seed->size, seeded, seedDoc);
    check(seedOk, "decode deterministic embedded RANDOM seed");
    auto generate = [&] {
      bridge.host.hooks.mutate(); bridge.mutation.sheet.mode = ms::Mode::Random;
      bridge.mutation.sheet.target = ms::Target::Patch; bridge.mutation.sheet.category = "Lead";
      bridge.mutation.sheet.setSeed(42); bridge.mutation.sheet.locks = (1u << mutate::SectionCount) - 1u;
      bridge.mutation.sheet.guards = 0;
      click(L::mutButton(L::MutGenerate)); waitMutation();
    };
    auto sameAssets = [&](const table::Document &expected) {
      for (size_t i = 0; i < table::UserSlots; ++i) {
        const auto &x = ui.doc.slots[i], &y = expected.slots[i];
        if (bool(x) != bool(y)) return false;
        if (x && (x->playback.pcm != y->playback.pcm || x->playback.positions != y->playback.positions)) return false;
      }
      return true;
    };
    if (seedOk) {
      generate(); check(bridge.mutation.candidate(0) != nullptr, "RANDOM candidate from embedded factory during WIP");
      if (bridge.mutation.candidate(0)) {
        click(L::mutTile(0)); check(ui.state == seeded && sameAssets(seedDoc), "RANDOM tile applies the complete selected seed, not origin assets");
        click(L::mutTarget(1));
        check(!bridge.mutation.sheet.canKeep(0) && !bridge.mutation.sheet.keepReason(0).empty() &&
              ui.state == origin && sameAssets(assets), "incompatible B target restores origin and explains why");
        click(L::mutButton(L::MutKeepButton));
        auto tile = L::mutTile(0);
        bridge.message(WM_LBUTTONDBLCLK, 0, at(tile.x + tile.w / 2, tile.y + tile.h / 2), r);
        check(bridge.host.mode == presets::EditorHost<PresetBridge<FakeUi>::Sound>::Mode::Mutate &&
              ui.state == origin && sameAssets(assets), "rejected KEEP and double-click do not open Save");
        click(L::mutTarget(0));
        check(bridge.mutation.sheet.canKeep(0) && ui.state == seeded && sameAssets(seedDoc), "switch back to PATCH resumes exact candidate audition");
      }
      click(L::mutButton(L::MutCancel)); check(ui.state == origin && sameAssets(assets), "RANDOM Cancel restores original USER table and state");
      generate();
      if (bridge.mutation.candidate(0)) {
        click(L::mutTile(0)); click(L::mutButton(L::MutKeepButton));
        check(ui.state == seeded && sameAssets(seedDoc), "RANDOM Keep applies candidate document");
        bridge.host.sheet.meta.name = "Random Asset Test"; bridge.host.sheet.folder = 0;
        bridge.host.key(p, presets::Key::Enter);
        std::ifstream in(root / L"Random Asset Test.XseDev", std::ios::binary);
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        State savedState; table::Document savedDoc;
        check(decodeDocument(bytes.data(), bytes.size(), savedState, savedDoc) && savedState == seeded && sameAssets(savedDoc), "RANDOM Save writes exact candidate assets");
        int savedIndex = bridge.host.lib.find(bridge.host.currentEntry() ? bridge.host.currentEntry()->meta.id : std::string());
        ui.state = origin; ui.doc = assets;
        check(savedIndex >= 0 && bridge.host.audition(savedIndex) && ui.state == seeded && sameAssets(seedDoc), "RANDOM saved candidate reloads its own document");
      } else { check(false, "second RANDOM candidate absent"); click(L::mutButton(L::MutCancel)); }
    }
  }
  (void)at;
  { // Module menu: opens themed at the click, Escape closes; a click on an item comes back as the command.
    LRESULT r = 0;
    bridge.moduleMenu(0, 300, 200); check(bridge.active(), "module menu opens");
    bridge.draw(); bridge.drawModuleIcons(); GdiFlush();
    bridge.message(WM_KEYDOWN, VK_ESCAPE, 0, r); check(!bridge.active() && ui.lastCommand == 0, "Escape closes the module menu without a command");
    bridge.moduleMenu(2, 300, 200); bridge.message(WM_KEYDOWN, VK_DOWN, 0, r); bridge.message(WM_KEYDOWN, VK_RETURN, 0, r);
    check(!bridge.active() && ui.lastSection == 2 && ui.lastCommand == 1, "Down + Enter picks Copy for EG1");
    bridge.moduleMenu(4, 300, 200); bridge.message(WM_RBUTTONUP, 0, at(5, 5), r); check(!bridge.active(), "a right-click outside closes it");
    bridge.moduleMenu(5, 300, 200); bridge.message(WM_LBUTTONDOWN, 0, at(5, 5), r); check(!bridge.active() && ui.lastSection == 2, "a click outside closes it without a command");
    check(!bridge.message(WM_KEYDOWN, VK_DOWN, 0, r), "closed module menu takes no input");
  }

  std::filesystem::remove_all(root, ec);
  DeleteDC(ui.dc); DeleteObject(bmp); DestroyWindow(ui.window);
  if (failures) { std::cerr << failures << " bridge check(s) failed\n"; return 1; }
  std::cout << "preset bridge tests passed\n"; return 0;
}
