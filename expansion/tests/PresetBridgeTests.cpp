// GPL-2.0-or-later. PresetEditorBridge.h against a stand-in for Editor::Impl: the real
// embedded bank (RCDATA), real decodeDocument, Win32 messages (keys, chars, clicks),
// audition + Escape restoring the sound, the hidden Legacy pack, saving a user file,
// and drawing with the GDI painter.
#include "Core.h"
#include "PresetEditorBridge.h"
#include <iostream>
using namespace xs;
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }

struct FakeOwner {
  std::function<State()> read;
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
  // MUTATE: sheet opens on the current sound, GENERATE runs on the worker, a tile auditions,
  // CANCEL restores, KEEP plays the candidate and opens the save sheet noted "Mutated".
  { namespace L = presets::layout; namespace ms = presets::mutatesheet;
    ui.state = factory::initState(); ui.state[24] = 1; ui.state[21] = .6; State origin = ui.state;
    auto click = [&](presets::layout::Rect q) { bridge.message(WM_LBUTTONDOWN, 0, at(q.x + q.w / 2, q.y + q.h / 2), r); };
    bridge.host.hooks.mutate();
    check(bridge.host.mode == presets::EditorHost<PresetBridge<FakeUi>::Sound>::Mode::Mutate && bridge.active(), "MUTATE opens the sheet");
    click(L::mutButton(L::MutGenerate)); check(bridge.mutation.sheet.busy, "GENERATE starts the worker");
    bridge.message(PresetBridge<FakeUi>::MutateDone, 0, 0, r);
    check(!bridge.mutation.sheet.busy && bridge.mutation.sheet.ran && !bridge.mutation.sheet.tiles.empty(), "candidates arrive");
    click(L::mutTile(0)); check(!factory::sameSound(ui.state, origin), "a tile auditions its candidate");
    click(L::mutButton(L::MutCancel)); check(factory::sameSound(ui.state, origin) && !bridge.active(), "CANCEL restores the source");
    bridge.host.hooks.mutate(); click(L::mutButton(L::MutGenerate)); bridge.message(PresetBridge<FakeUi>::MutateDone, 0, 0, r);
    State kept = *bridge.mutation.candidate(0);
    click(L::mutTile(0)); click(L::mutButton(L::MutKeepButton));
    check(factory::sameSound(ui.state, kept) && bridge.host.mode == presets::EditorHost<PresetBridge<FakeUi>::Sound>::Mode::Save && bridge.host.sheet.meta.notes.find("Mutated (MUTATE") != std::string::npos, "KEEP plays the candidate and opens the save sheet");
    bridge.message(WM_KEYDOWN, VK_ESCAPE, 0, r);
    // INTO MORPH B: the source stays, the differences go into snapshot B, the wheel drives it.
    ui.state = origin; ui.doc = {}; bridge.host.hooks.mutate(); click(L::mutTarget(1)); click(L::mutButton(L::MutGenerate)); bridge.message(PresetBridge<FakeUi>::MutateDone, 0, 0, r);
    State cand = *bridge.mutation.candidate(0); click(L::mutTile(0)); click(L::mutButton(L::MutKeepButton));
    int diffs = 0; for (int id = 0; id < Count; ++id) diffs += cand[id] != origin[id] && morph::kind(id) != morph::Kind::Excluded;
    check(ui.doc.morph && ui.doc.morph->overlays[0].count == diffs && diffs > 0 && ui.state[21] == origin[21] && morph::sourceIndex(ui.state[MorphSource]) == morph::Wheel, "INTO MORPH B writes snapshot B and keeps the source");
    bridge.message(WM_KEYDOWN, VK_ESCAPE, 0, r); (void)ms::CandidateCount; }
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
