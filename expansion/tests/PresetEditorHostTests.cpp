// GPL-2.0-or-later. Preset manager hook-up logic without Windows: open/audition/
// cancel-restores/keep, header arrows, row and name menus, the save sheet writing
// files into the library folder (new, overwrite, rename), file-name safety.
#include "PresetEditorHost.h"
#include <cstdio>
#include <fstream>
#include <iostream>
using namespace xs::presets;
using namespace xs::presets::layout;
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }

struct Recorder final : Painter {
  void fill(Rect, uint32_t) override {}
  void gradient(Rect, uint32_t, uint32_t) override {}
  void bevel(Rect, bool) override {}
  void text(int, int, const std::string &, int, bool, uint32_t, Align, int) override {}
  int textWidth(const std::string &s, int px, bool) override { int w = 0; for (char c : s) w += (c == 'W' || c == 'M') ? 9 : px >= 11 ? 6 : 5; return w; }
  void star(int, int, int, bool, uint32_t) override {}
  void dim(Rect, double) override {}
};
// A preset file as encodeDocument() lays it out: header, PARM, then "\x80EDT" holding META.
static std::vector<uint8_t> presetFile(const Meta &m, int sound) {
  std::vector<uint8_t> b = {'X', 'S', 'E', 'D'}; b.resize(32, 0);
  auto put = [](std::vector<uint8_t> &v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back(uint8_t(x >> (8 * i))); };
  auto chunk = [&](const char *name, const std::vector<uint8_t> &p) { b.insert(b.end(), name, name + 4); put(b, uint32_t(p.size())); b.insert(b.end(), p.begin(), p.end()); while (b.size() % 4) b.push_back(0); };
  std::vector<uint8_t> parm; put(parm, uint32_t(sound)); chunk("PARM", parm);
  auto meta = encodeMeta(m); std::vector<uint8_t> edit; put(edit, 1); put(edit, 1);
  edit.insert(edit.end(), {'M', 'E', 'T', 'A', 1, 0, 0, 0}); put(edit, uint32_t(meta.size())); edit.insert(edit.end(), meta.begin(), meta.end()); while (edit.size() % 4) edit.push_back(0);
  chunk("\x80" "EDT", edit); b[20] = 2; return b;
}
static int soundOf(const std::filesystem::path &p) { std::ifstream in(p, std::ios::binary); std::vector<char> b(44); in.read(b.data(), 44); return in ? int(uint8_t(b[40])) : -1; }

int main() {
  namespace fs = std::filesystem;
  auto root = fs::temp_directory_path() / "xsynth-preset-host-test"; std::error_code ec; fs::remove_all(root, ec); fs::create_directories(root / "Leads");
  // Exhausting the bounded name search must not return the existing bare file.
  { auto folder = root / "collision"; fs::create_directories(folder); std::ofstream(folder/"Same.XseDev") << "keep"; std::ofstream(folder/"Same 2.XseDev") << "keep too";
    check(uniquePresetPath(folder, "Same", 2).empty(), "name exhaustion fails closed");
    check(uniquePresetPath(folder, "Same", 3) == folder/"Same 3.XseDev", "unused suffix remains available");
    fs::remove_all(folder, ec); }
  int sound = 7;           // the "synth": which sound is playing
  bool rejectLoad = false, rejectRestore = false;
  int written = 0, settingsStored = 0, ids = 0, mutated = 0;
  std::vector<std::string> revealed;
  EditorHost<int> host; host.root = root;
  auto &h = host.hooks;
  h.capture = [&] { return sound; };
  h.restore = [&](const int &s) { if (rejectRestore) return false; sound = s; return true; };
  h.load = [&](const Entry &e, const fs::path &p) { if (rejectLoad) return false; sound = e.source == Source::Factory ? 100 + e.factoryIndex : soundOf(p); return true; };
  h.write = [&](const fs::path &p, const Meta &m, bool replace) { if (!replace && fs::exists(p)) return false; auto bytes = presetFile(m, sound); std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size())); ++written; return true; };
  h.factory = [] {
    std::vector<Entry> out; const char *names[] = {"Acid Rain", "Bell Tower", "Cold Pad", "Dust Lead"};
    for (int i = 0; i < 4; ++i) { Entry e; e.source = Source::Factory; e.factoryIndex = i; e.meta.name = names[i]; e.meta.author = "Phaos"; e.meta.pack = "Xsynth 2000 Factory";
      e.meta.category = i == 2 ? Category::Pad : Category::Lead; std::array<uint8_t, 16> b{}; b[15] = uint8_t(i + 1); e.meta.id = uuidFromBytes(b); out.push_back(e); }
    return out;
  };
  h.newId = [&] { std::array<uint8_t, 16> b{}; b[0] = 0xEE; b[15] = uint8_t(++ids); return uuidFromBytes(b); };
  h.today = [] { return std::string("2026-12-06"); };
  h.storeSettings = [&](const std::string &) { ++settingsStored; };
  h.reveal = [&](const fs::path &p) { revealed.push_back(p.u8string()); };
  h.remove = [&](const fs::path &p) { fs::remove(p); };
  h.mutate = [&] { ++mutated; };
  Recorder p;

  // 1. Open, audition, CANCEL restores the sound from before.
  host.openBrowser();
  check(host.isOpen() && host.browser.list.size() == 4, "browser opens on the factory list");
  auto rowY = [](int i) { return listRow(i).y + 4; };
  check(host.mouseDown(p, listRow(0).x + 40, rowY(1)) && sound == 101 && host.current == 1, "click on a row auditions it");
  check(host.rightClick(p, listRow(0).x + 40, rowY(3)) && host.menu.isOpen() && host.browser.selected == 1 && host.current == 1 && sound == 101, "right-click on another row keeps selection and heard sound");
  host.key(p, Key::Escape);
  check(!host.menu.isOpen() && host.browser.selected == 1, "dismissing the row menu keeps the audible row");
  host.browser.keyboardFocus = listRowBody(3);
  int focusTarget = host.browser.list[3]; auto anchor = listRowBody(3);
  check(host.key(p, Key::ContextMenu) && host.menu.isOpen() && host.menu.items(0)[0].label == host.lib.entries[size_t(focusTarget)].meta.name &&
        host.browser.selected == 1 && host.current == 1 && sound == 101, "keyboard context targets the focused row without audition");
  if (host.menu.isOpen()) {
    auto expected = xs::menu::place(anchor.x + Pad, anchor.y + anchor.h / 2, xs::menu::menuWidth(p, host.menu.items(0)),
                                  xs::menu::menuHeight(host.menu.items(0)), anchor.x + Pad, anchor.y + anchor.h / 2);
    check(sameRect(host.menu.rect(0), expected), "keyboard context menu is anchored to focused row rather than window origin");
  }
  host.key(p, Key::Escape);
  host.browser.keyboardFocus = {};
  check(host.key(p, Key::ContextMenu) && host.menu.isOpen() && host.menu.items(0)[0].label == host.currentEntry()->meta.name &&
        host.browser.selected == 1 && sound == 101, "keyboard context falls back to the heard row without changing sound");
  host.key(p, Key::Escape);
  rejectLoad = true;
  host.mouseDown(p, listRow(0).x + 40, rowY(3));
  check(host.browser.selected == 1 && host.current == 1 && sound == 101, "failed audition preserves selection and sound");
  host.mouseDown(p, listRow(0).x + 40, rowY(3), true);
  check(host.mode == EditorHost<int>::Mode::Browser && host.browser.selected == 1 && sound == 101, "failed double-click audition does not keep or close");
  rejectLoad = false;
  check(host.mouseDown(p, SortButton.x + 4, SortButton.y + 4) && host.menu.isOpen() && host.browser.query.sort == Sort::Name && host.browser.selected == 1, "SORT opens without changing order or sound");
  host.key(p, Key::Down); host.key(p, Key::Down); host.key(p, Key::Enter);
  check(!host.menu.isOpen() && host.browser.query.sort == Sort::Category && host.browser.selected == 1 && sound == 101, "SORT menu selects a mode and preserves the heard row");
  host.mouseDown(p, SortButton.x + 4, SortButton.y + 4);
  host.key(p, Key::Down); host.key(p, Key::Enter);
  check(host.browser.query.sort == Sort::Name, "SORT returns to name order");
  check(host.key(p, Key::Down) && sound == 102, "Down auditions the next row");
  rejectRestore = true; host.key(p, Key::Escape);
  check(host.isOpen() && sound == 102 && host.current == 2 && host.browser.selected == 2 && !host.browser.error.empty(), "failed CANCEL retains audition, selection and retry status");
  rejectRestore = false; host.key(p, Key::Escape);
  check(!host.isOpen() && sound == 7 && host.current == -1 && host.browser.error.empty(), "retry Escape cancels: previous sound and preset are back");

  // 2. KEEP by double-click; recent and settings are updated.
  host.openBrowser(); int stored = settingsStored;
  host.mouseDown(p, listRow(0).x + 40, rowY(3), true);
  check(!host.isOpen() && sound == 103 && host.current == 3 && !host.lib.recent.empty() && settingsStored > stored, "double-click keeps the sound and records it");

  // 3. Header arrows walk the filtered list and wrap.
  check(host.stepPreset(+1) && host.current == 0 && sound == 100, "next wraps to the first preset");
  check(host.stepPreset(-1) && host.current == 3, "previous wraps to the last preset");
  host.browser.query.category = int(Category::Pad); host.browser.refresh(host.lib);
  check(host.stepPreset(+1) && host.current == 2 && sound == 102, "arrows follow the browser filter");
  host.browser.query.category = -1; host.browser.refresh(host.lib);

  // 4. Save as new from a factory preset: sheet, name rule, file in the chosen folder.
  host.openSave(true);
  check(host.mode == EditorHost<int>::Mode::Save && host.sheet.meta.name == "Cold Pad" && host.sheet.meta.author.empty() && host.sheet.meta.basedOn.name == "Cold Pad", "save sheet starts from the loaded preset (based-on)");
  host.sheet.meta.name.clear(); for (char c : std::string("Tidal/Lock?")) host.key(p, Key::Char, char32_t(c));
  for (char c : std::string("phaos")) { host.mouseDown(p, SheetAuthor.x + 4, SheetAuthor.y + 4); host.key(p, Key::Char, char32_t(c)); }
  host.mouseDown(p, SheetFolder.x + 4, SheetFolder.y + 4);
  check(host.menu.isOpen(), "folder field opens a themed menu");
  host.key(p, Key::Down); host.key(p, Key::Down); host.key(p, Key::Enter); // (Presets) -> Leads
  check(!host.menu.isOpen() && host.sheet.folders[size_t(host.sheet.folder)] == "Leads", "folder picked from the menu");
  host.mouseDown(p, SheetCategory.x + 4, SheetCategory.y + 4); host.key(p, Key::Down); host.key(p, Key::Down); host.key(p, Key::Down); host.key(p, Key::Enter);
  check(host.sheet.meta.category != Category::Pad, "category picked from the menu");
  sound = 55; host.key(p, Key::Enter);
  auto saved = root / "Leads" / "Tidal_Lock_.XseDev";
  check(host.mode == EditorHost<int>::Mode::Closed && fs::exists(saved) && soundOf(saved) == 55, "Save writes a safe file name into the chosen folder");
  auto *cur = host.currentEntry();
  check(cur && cur->source == Source::User && cur->meta.name == "Tidal/Lock?" && cur->meta.author == "phaos" && host.lib.author == "phaos", "the new user preset is current, author remembered");

  // 5. Save (overwrite own) writes the same file without a sheet.
  sound = 56; int before = written; host.openSave(false);
  check(host.mode == EditorHost<int>::Mode::Closed && written == before + 1 && soundOf(saved) == 56 && fs::directory_iterator(root / "Leads") != fs::directory_iterator(), "Save overwrites the user's own file in place");
  check(host.lib.find(host.currentEntry()->meta.id) == host.current, "same id after overwrite");

  // 6. Name clash: a second preset with the same name gets " 2".
  host.openSave(true); host.sheet.folder = 1; host.key(p, Key::Enter);
  check(fs::exists(root / "Leads" / "Tidal_Lock_ 2.XseDev"), "same name gets a numbered file instead of overwriting");

  // 7. Row menu: right-click -> Rename via sheet renames the file; Delete removes it.
  host.openBrowser(); host.browser.query.scope = Scope::User; host.browser.refresh(host.lib);
  check(host.browser.list.size() == 2, "user scope lists both saved presets");
  host.rightClick(p, listRow(0).x + 40, rowY(0));
  check(host.menu.isOpen(), "right-click on a row opens the row menu");
  int target = host.browser.list[0]; auto oldPath = host.absolute(host.lib.entries[size_t(target)]);
  // Items: header, More like this, Breed, separator, Favourite, Rename, Delete, Show in Explorer.
  for (int i = 0; i < 4; ++i) host.key(p, Key::Down);
  host.key(p, Key::Enter);
  check(host.mode == EditorHost<int>::Mode::Save && host.sheet.canOverwrite, "Rename opens the sheet in overwrite mode");
  while (!host.sheet.meta.name.empty()) host.key(p, Key::Backspace);
  for (char c : std::string("Renamed")) host.key(p, Key::Char, char32_t(c));
  host.key(p, Key::Enter);
  check(!fs::exists(oldPath) && fs::exists(oldPath.parent_path() / "Renamed.XseDev") && host.mode == EditorHost<int>::Mode::Browser, "rename writes the new file name, removes the old one, back to the browser");
  host.rightClick(p, listRow(0).x + 40, rowY(0)); for (int i = 0; i < 3; ++i) host.key(p, Key::Down); host.key(p, Key::Enter);
  check(!host.lib.favourites.empty(), "Favourite from the row menu");
  int userBefore = int(host.browser.list.size());
  host.rightClick(p, listRow(0).x + 40, rowY(0)); for (int i = 0; i < 5; ++i) host.key(p, Key::Down); host.key(p, Key::Enter);
  host.browser.refresh(host.lib);
  check(int(host.browser.list.size()) == userBefore - 1, "Delete removes a user preset");
  host.mouseDown(p, Mutate.x + 4, Mutate.y + 4); check(mutated == 1, "MUTATE... reaches the morph hook");
  host.mouseDown(p, Folder.x + 4, Folder.y + 4); check(!revealed.empty() && revealed.back() == root.u8string(), "FOLDER... opens the library folder");
  host.mouseDown(p, Keep.x + 4, Keep.y + 4); check(!host.isOpen(), "KEEP closes");

  // 8. Factory presets: Rename/Delete stay disabled; header name menu.
  host.stepPreset(+1); host.openNameMenu(p, 400, 30);
  check(host.menu.isOpen() && host.menu.rect(0).h == 2 * xs::menu::PadY + 11 * xs::menu::RowH + 2 * xs::menu::SeparatorH, "header name menu opens with every item");
  host.key(p, Key::Escape); check(!host.menu.isOpen(), "Escape closes the menu");

  // 9. Importing an external sound must detach from the last library entry.
  int own = -1;
  for (int i = 0; i < int(host.lib.entries.size()); ++i) if (host.lib.entries[size_t(i)].source == Source::User) own = i;
  check(own >= 0 && host.audition(own), "load a user preset before import");
  const int previousSound = sound;
  const auto ownId = host.currentEntry()->meta.id;
  const auto ownPath = host.absolute(*host.currentEntry());
  bool importSucceeds = false;
  h.importFile = [&] { if (!importSucceeds) return false; sound = 91; return true; };
  auto importNameMenu = [&] {
    host.openNameMenu(p, 400, 30);
    for (int n = 0; n < 3; ++n) host.key(p, Key::Up);
    host.key(p, Key::Enter);
  };
  importNameMenu();
  check(host.currentEntry() && host.currentEntry()->meta.id == ownId && sound == previousSound, "cancelled import keeps library association");
  importSucceeds = true;
  importNameMenu();
  check(!host.currentEntry() && host.browser.selected == -1 && sound == 91, "successful import detaches library association");
  before = written; host.openSave(false);
  check(host.mode == EditorHost<int>::Mode::Save && !host.sheet.canOverwrite && written == before && soundOf(ownPath) == previousSound, "Save after import opens a fresh sheet, not overwrite");
  host.closeSave();
  check(host.audition(host.lib.find(ownId)), "reload previously heard library preset");
  h.importDssi = [&] { sound = 92; return true; };
  host.openBrowser(); host.openNameMenu(p, 400, 30);
  host.key(p, Key::Up); host.key(p, Key::Up); host.key(p, Key::Enter);
  check(!host.currentEntry() && host.browser.selected == -1 && sound == 92, "DSSI import detaches library association");
  host.cancel(); check(host.currentEntry() && host.currentEntry()->meta.id == ownId && sound == previousSound, "browser Cancel restores library sound and id after import");

  // No save sheet may open from blocked B, including double-click; the
  // engine can also reject a stale or failed apply even if the tile was enabled.
  {
    namespace ms = mutatesheet;
    ms::State mutation; mutation.target = ms::Target::MorphB; mutation.tiles.resize(2);
    mutation.tiles[0].morphBReason = "B NEEDS SAME USER TABLE - USE PATCH";
    host.mutation = &mutation; host.openMutate();
    int keepCalls = 0; bool permitKeep = false, permitCancel = false;
    h.mutateEvent = [&](const ms::Outcome &o) {
      if (o.kind == ms::Outcome::Keep) { ++keepCalls; return permitKeep; }
      return o.kind != ms::Outcome::Cancel || permitCancel;
    };
    auto hit = [&](Rect q, bool dbl = false) { host.mouseDown(p, q.x + q.w / 2, q.y + q.h / 2, dbl); };
    hit(mutButton(MutCancel));
    check(host.mode == EditorHost<int>::Mode::Mutate, "failed restore keeps MUTATE sheet open");
    permitCancel = true;
    hit(mutTile(0), true); hit(mutButton(MutKeepButton));
    check(host.mode == EditorHost<int>::Mode::Mutate && keepCalls == 0, "blocked B double-click and button never open Save");
    hit(mutTarget(0)); hit(mutButton(MutKeepButton));
    check(host.mode == EditorHost<int>::Mode::Mutate && keepCalls == 1, "failed final apply vetoes the Save sheet");
    permitKeep = true; hit(mutButton(MutKeepButton));
    check(host.mode == EditorHost<int>::Mode::Save && keepCalls == 2, "PATCH remains an explicit valid alternative");
    host.closeSave(); host.mutation = nullptr; h.mutateEvent = {};
  }
  // 10. File-name safety.
  check(safeFileStem("CON") == "CON_" && safeFileStem("lpt1.x") == "lpt1.x_" && safeFileStem("a<b>") == "a_b_" && safeFileStem(" . ") == "Untitled" && safeFileStem("Ok.") == "Ok", "safe file stems");
  check(safeRelativeFolder("") && safeRelativeFolder("Leads/Acid") && !safeRelativeFolder("../x") && !safeRelativeFolder("/abs") && !safeRelativeFolder("a/../../b"), "folders stay inside the library");

  fs::remove_all(root, ec);
  if (failures) { std::cerr << failures << " preset host check(s) failed\n"; return 1; }
  std::cout << "preset editor host tests passed\n"; return 0;
}
