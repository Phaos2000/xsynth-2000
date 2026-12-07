// GPL-2.0-or-later. The preset manager as the editor hosts it: overlay open/close,
// mouse/keys, audition with CANCEL restoring the previous sound, header arrows, the
// header name menu, the row menu and the save sheet (files under the library folder).
// Windows-free: the editor supplies Hooks (sound capture/restore/load, file encode)
// and a Painter; PresetEditorWin.h has the Win32 pieces (folder, keys, atomic write).
#pragma once
#include "PresetBrowserView.h"
#include "PresetMutateSheet.h"
#include "PresetMenus.h"
#include "ThemedMenu.h"
#include <filesystem>
#include <functional>
#include <optional>
namespace xs::presets {

// ---- File names inside the library folder ----
// Windows-safe file stem for a preset name: no reserved characters or device names,
// no trailing dots/spaces. Never empty.
inline std::string safeFileStem(const std::string &name) {
  std::string s;
  for (unsigned char ch : name) s += (ch < 32 || std::string_view("<>:\"/\\|?*").find(char(ch)) != std::string_view::npos) ? '_' : char(ch);
  while (!s.empty() && (s.back() == '.' || s.back() == ' ')) s.pop_back();
  while (!s.empty() && s.front() == ' ') s.erase(s.begin());
  if (s.empty()) s = "Untitled";
  auto base = lower(s.substr(0, s.find('.')));
  static const char *reserved[] = {"con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9",
                                   "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"};
  for (auto *r : reserved) if (base == r) { s += '_'; break; }
  return s;
}
// A relative folder ("" or "Leads/Acid") that stays inside the library root.
inline bool safeRelativeFolder(const std::string &rel) {
  std::filesystem::path p = std::filesystem::u8path(rel);
  if (p.is_absolute() || p.has_root_name() || p.has_root_directory()) return false;
  for (auto &part : p) { auto s = part.u8string(); if (s == ".." || s == "." ) return false; }
  return true;
}
// "<dir>/<stem>.XseDev", or "<stem> 2.XseDev", "<stem> 3.XseDev"... if taken.
inline std::filesystem::path uniquePresetPath(const std::filesystem::path &dir, const std::string &stem, int limit = 9999) {
  std::error_code ec;
  for (int n = 1; n <= limit; ++n) {
    auto p = dir / std::filesystem::u8path(n == 1 ? stem + ".XseDev" : stem + " " + std::to_string(n) + ".XseDev");
    const bool exists = std::filesystem::exists(p, ec);
    if (ec) return {}; // do not guess on a failed file check
    if (!exists) return p;
  }
  return {}; // all names taken; never fall back to a known existing file
}

// ---- The host ----
template <class Snapshot> class EditorHost {
public:
  struct Hooks {
    std::function<Snapshot()> capture;                              // the sound playing now
    std::function<bool(const Snapshot &)> restore;                  // put a captured sound back
    std::function<bool(const Entry &, const std::filesystem::path &)> load; // entry (+ absolute path for user files)
    std::function<bool(const std::filesystem::path &, const Meta &, bool replace)> write; // explicit overwrite only
    std::function<std::vector<Entry>()> factory;                    // embedded factory (+ hidden Legacy) entries
    std::function<std::string()> newId, today;                      // UUID v4, "YYYY-MM-DD"
    std::function<void(const std::string &)> storeSettings;         // favourites/recent/author/folder JSON
    std::function<void(const ScanCache &)> storeIndex;              // scan index after a reload
    std::function<bool()> importFile, importDssi; // true only when an external sound was loaded
    std::function<void()> exportFile, init, mutate;
    std::function<void(const Entry &)> moreLikeThis, breed;         // open the MUTATE sheet (NEARBY / BREED)
    // MUTATE sheet events the host does not handle itself: Generate, Stop, Undo, Audition,
    // Keep (apply the candidate before the save sheet opens), Cancel (restore the origin).
    std::function<bool(const mutatesheet::Outcome &)> mutateEvent;
    std::function<void(const Entry &)> partner;                     // BREED partner picked
    std::function<void(const std::filesystem::path &)> reveal, remove;
  };
  enum class Mode { Closed, Browser, Save, Mutate };

  Hooks hooks;
  Library lib;
  std::filesystem::path root;  // library folder (absolute)
  ScanCache cache;
  BrowserState browser;
  SaveSheetState sheet;
  menu::MenuState menu;
  Mode mode = Mode::Closed;
  int current = -1;            // entry whose sound is loaded (-1: none / edited from init)
  mutatesheet::State *mutation = nullptr; // the MUTATE sheet's state (owned by the editor side)

  // Rebuilds the entry list (factory + user folder) and keeps `current` by id.
  void reload() {
    std::string id = current >= 0 && current < int(lib.entries.size()) ? lib.entries[size_t(current)].meta.id : std::string();
    lib.entries = hooks.factory ? hooks.factory() : std::vector<Entry>{};
    for (auto &e : scanUser(root, cache)) lib.entries.push_back(std::move(e));
    if (hooks.storeIndex) hooks.storeIndex(cache);
    current = id.empty() ? -1 : lib.find(id);
    browser.selected = current;
    browser.refresh(lib);
  }
  bool isOpen() const { return mode != Mode::Closed; }
  const Entry *currentEntry() const { return current >= 0 && current < int(lib.entries.size()) ? &lib.entries[size_t(current)] : nullptr; }
  std::filesystem::path absolute(const Entry &e) const { return e.source == Source::User ? root / std::filesystem::u8path(e.path) : std::filesystem::path(); }

  // ---- Browser overlay ----
  void openBrowser() {
    menu.close(); reload();
    before = hooks.capture ? std::optional<Snapshot>(hooks.capture()) : std::nullopt;
    beforeId = currentEntry() ? currentEntry()->meta.id : std::string();
    browser.selected = current; browser.keyboardFocus = {}; browser.error.clear(); browser.refresh(lib); browser.reveal();
    mode = Mode::Browser;
  }
  // KEEP: the auditioned sound stays.
  void keep() { if (auto *e = currentEntry()) { lib.touch(e->meta.id); persist(); } before.reset(); beforeId.clear(); browser.error.clear(); mode = Mode::Closed; menu.close(); }
  // CANCEL / Escape: the sound from before the browser opened comes back.
  bool cancel() {
    if (before && (!hooks.restore || !hooks.restore(*before))) {
      browser.error = "COULD NOT RESTORE - RETRY CANCEL";
      return false; // retain the heard sound, selection and original snapshot
    }
    current = beforeId.empty() ? -1 : lib.find(beforeId);
    browser.error.clear(); browser.selected = current; before.reset(); beforeId.clear(); mode = Mode::Closed; menu.close();
    return true;
  }
  bool audition(int entry) {
    auto failed = [&] { browser.selected = current; browser.reveal(); return false; };
    if (entry < 0 || entry >= int(lib.entries.size()) || !hooks.load) return failed();
    auto &e = lib.entries[size_t(entry)];
    if (!hooks.load(e, absolute(e))) return failed();
    current = entry; browser.error.clear(); browser.selected = entry; browser.reveal(); return true;
  }
  // Header < > arrows: next/previous in the browser's current filter (wraps). Loads and keeps.
  // With nothing visible at all (no bank, no user presets) they walk the hidden Legacy pack in
  // its historical order, so the arrows never go dead.
  bool stepPreset(int direction) {
    if (browser.list.empty()) { reload(); }
    std::vector<int> legacy; const std::vector<int> *list = &browser.list;
    if (list->empty()) { for (int i = 0; i < int(lib.entries.size()); ++i) if (lib.entries[size_t(i)].meta.pack == LegacyPack) legacy.push_back(i); list = &legacy; }
    int next = step(*list, current, direction); if (next < 0 || !audition(next)) return false;
    browser.selected = next; browser.reveal(); lib.touch(lib.entries[size_t(next)].meta.id); persist(); return true;
  }

  // ---- Save sheet ----
  // asNew=false overwrites the loaded user preset (Ctrl+S / "Save"); otherwise opens the sheet.
  // showSheet forces the sheet even when overwriting (Rename).
  void openSave(bool asNew, bool showSheet = false) {
    menu.close();
    if (lib.folder.empty() && root.empty()) return;
    auto *e = currentEntry(); bool own = e && e->source == Source::User;
    Meta source = e ? e->meta : Meta{};
    std::string author = !lib.author.empty() ? lib.author : (own ? source.author : std::string());
    sheet = {}; sheet.canOverwrite = own && (!asNew || showSheet);
    sheet.meta = derive(source, newId(), author, today(), sheet.canOverwrite);
    if (!e) sheet.meta.name.clear();
    sheet.folders = folders();
    if (own) { auto rel = std::filesystem::u8path(e->path).parent_path().generic_u8string(); auto at = std::find(sheet.folders.begin(), sheet.folders.end(), rel); if (at != sheet.folders.end()) sheet.folder = int(at - sheet.folders.begin()); }
    if (sheet.canOverwrite && !showSheet) { if (writeSheet()) return; }
    mode = Mode::Save;
  }
  void closeSave() { mode = before ? Mode::Browser : Mode::Closed; menu.close(); }

  // ---- MUTATE sheet (state and engine on the editor side; see mutateEvent) ----
  void openMutate() { if (!mutation) return; menu.close(); if (lib.entries.empty()) reload(); mode = Mode::Mutate; }
  void closeMutate() { mode = before ? Mode::Browser : Mode::Closed; menu.close(); }
  // After KEEP applied a candidate: the save sheet, based on the source, noted as mutated.
  void saveMutation(const std::string &note) {
    auto *e = currentEntry(); int was = current;
    openSave(true);
    if (mode == Mode::Save) {
      if (!sheet.meta.notes.empty()) sheet.meta.notes += "\n";
      sheet.meta.notes += note;
      if (e) sheet.meta.name = mutatedName(e->meta.name);
    }
    current = was;
  }

  // ---- Input (native 992x568 window coordinates). Each returns true when a redraw is needed. ----
  bool mouseDown(Painter &p, int x, int y, bool doubleClick = false) {
    if (menu.isOpen()) return menuResult(p, menu.click(p, x, y));
    if (mode == Mode::Browser) return browserOutcome(p, browserClick(browser, lib, x, y, doubleClick), x, y);
    if (mode == Mode::Save) return sheetOutcome(p, sheetClick(sheet, x, y));
    if (mode == Mode::Mutate && mutation) return mutateOutcome(p, mutatesheet::click(*mutation, x, y, doubleClick));
    return false;
  }
  bool rightClick(Painter &p, int x, int y) {
    if (menu.isOpen()) { menu.close(); return true; }
    if (mode == Mode::Browser) return browserOutcome(p, browserRightClick(browser, x, y), x, y);
    return false;
  }
  bool mouseMove(Painter &p, int x, int y) { return menu.isOpen() && menu.mouseMove(p, x, y).kind != menu::MenuResult::None; }
  bool wheel(int notches) { return mode == Mode::Browser && !menu.isOpen() && browserWheel(browser, notches); }
  bool key(Painter &p, Key k, char32_t ch = 0) {
    if (menu.isOpen()) {
      menu::MenuKey mk;
      switch (k) { case Key::Up: mk = menu::MenuKey::Up; break; case Key::Down: mk = menu::MenuKey::Down; break; case Key::Enter: mk = menu::MenuKey::Enter; break;
                   case Key::Escape: mk = menu::MenuKey::Escape; break; case Key::Left: mk = menu::MenuKey::Left; break; case Key::Right: mk = menu::MenuKey::Right; break;
                   case Key::Char: if (ch != U' ') return false; mk = menu::MenuKey::Enter; break; default: return false; }
      return menuResult(p, menu.key(p, mk));
    }
    if (mode == Mode::Browser) {
      auto o = browserKey(browser, lib, k, ch);
      if (o.kind == BrowserOutcome::RowMenu) {
        auto anchor = browserRowAnchor(browser, o.entry);
        if (!anchor.w) return false;
        return browserOutcome(p, o, anchor.x + layout::Pad, anchor.y + anchor.h / 2);
      }
      return browserOutcome(p, o, 0, 0);
    }
    if (mode == Mode::Save) return sheetOutcome(p, sheetKey(sheet, p, k, ch));
    if (mode == Mode::Mutate && mutation) return mutateOutcome(p, mutatesheet::key(*mutation, k, ch));
    return false;
  }
  // Right-click (or click on the ▾) on the header preset name.
  void openNameMenu(Painter &p, int x, int y) {
    auto *e = currentEntry(); menuOwner = MenuOwner::Name; menuEntry = current;
    menu.open(p, menus::nameMenu(e && lib.isFavourite(*e), e && e->source == Source::User, e != nullptr), x, y);
  }

  void draw(Painter &p, const Palette &c) {
    if (mode == Mode::Browser) drawBrowser(p, c, lib, browser);
    if (mode == Mode::Mutate && mutation) { if (before) drawBrowser(p, c, lib, browser); mutatesheet::draw(p, c, *mutation); }
    if (mode == Mode::Save) { if (before) drawBrowser(p, c, lib, browser); drawSaveSheet(p, c, sheet); }
    if (menu.isOpen()) menu::drawMenu(p, c, menu);
  }

private:
  enum class MenuOwner { Row, Name, Category, Folder, Partner, RandomCategory, Sort };
  enum : int { CategoryCommand = 1000, FolderCommand = 2000, PartnerCommand = 3000, RandomCommand = 6000, SortCommand = 7000 };
  std::vector<int> partnerEntries; // PARTNER menu rows -> entries
  static std::string mutatedName(const std::string &name) { // "Name m" within the name limit
    std::string base = name; while (utf8Length(base) + 2 > MaxNameChars) popCodePoint(base);
    return base + " m";
  }
  bool mutateOutcome(Painter &p, const mutatesheet::Outcome &o) {
    using mutatesheet::Outcome; using menu::MenuItem;
    switch (o.kind) {
    case Outcome::None: return false;
    case Outcome::Redraw: return true;
    case Outcome::PartnerMenu: { // up to 24 presets from the browser's current list, sorted as shown
      menu::Menu m; partnerEntries.clear();
      if (browser.list.empty()) browser.refresh(lib);
      for (int index : browser.list) { if (int(partnerEntries.size()) == 24) break; if (index == current) continue; partnerEntries.push_back(index); m.push_back(MenuItem::radio(lib.entries[size_t(index)].meta.name, PartnerCommand + int(partnerEntries.size()) - 1, lib.entries[size_t(index)].meta.name == mutation->partner)); }
      if (m.empty()) m.push_back(MenuItem::action("No presets in the browser list", 0).disabled());
      menuOwner = MenuOwner::Partner; menu.open(p, m, layout::MutOption.x, layout::MutOption.b()); return true;
    }
    case Outcome::CategoryMenu: {
      menu::Menu m{MenuItem::radio("Any", RandomCommand - 1, mutation->category.empty())};
      for (int i = 0; i < int(Category::Count); ++i) m.push_back(MenuItem::radio(CategoryNames[i], RandomCommand + i, mutation->category == CategoryNames[i]));
      menuOwner = MenuOwner::RandomCategory; menu.open(p, m, layout::MutOption.x, layout::MutOption.b()); return true;
    }
    case Outcome::Cancel: if (hooks.mutateEvent && !hooks.mutateEvent(o)) return true; closeMutate(); return true;
    case Outcome::Keep: if (!mutation->canKeep(o.tile) || !hooks.mutateEvent || !hooks.mutateEvent(o)) return true; closeMutate(); saveMutation("Mutated (" + std::string(mutatesheet::ModeNames[int(mutation->mode)]) + ", seed " + std::to_string(mutation->tiles.size() > size_t(o.tile) && o.tile >= 0 ? mutation->tiles[size_t(o.tile)].seed : mutation->seed) + ")."); return true;
    default: if (hooks.mutateEvent) hooks.mutateEvent(o); return true;
    }
  }
  std::optional<Snapshot> before;
  std::string beforeId; // entry indices may change if the library is rescanned while open
  int menuEntry = -1;
  MenuOwner menuOwner = MenuOwner::Row;

  std::string newId() { return hooks.newId ? hooks.newId() : std::string(); }
  std::string today() { return hooks.today ? hooks.today() : std::string(); }
  void persist() { if (hooks.storeSettings) hooks.storeSettings(lib.saveSettings()); }
  std::vector<std::string> folders() const {
    std::vector<std::string> out{""}; std::error_code ec;
    if (std::filesystem::is_directory(root, ec))
      for (std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        if (it.depth() > 2) { it.disable_recursion_pending(); continue; }
        if (it->is_directory(ec)) out.push_back(std::filesystem::relative(it->path(), root, ec).generic_u8string());
      }
    std::sort(out.begin() + 1, out.end()); return out;
  }
  bool writeSheet() {
    if (!sheetReady(sheet)) return false;
    auto rel = sheet.folder >= 0 && sheet.folder < int(sheet.folders.size()) ? sheet.folders[size_t(sheet.folder)] : std::string();
    if (!safeRelativeFolder(rel)) { sheet.error = "That folder is outside the preset folder."; return false; }
    std::filesystem::path path; auto *e = currentEntry();
    std::filesystem::path replaced; bool replace = false;
    if (sheet.canOverwrite && e && e->source == Source::User) {
      path = absolute(*e); auto stem = safeFileStem(sheet.meta.name);
      if (lower(path.stem().u8string()) != lower(stem)) { replaced = path; path = uniquePresetPath(path.parent_path(), stem); } // renamed: new file name
      else replace = true; // overwrite only the exact existing preset the user elected to save
    } else { std::error_code ec; auto dir = root / std::filesystem::u8path(rel); std::filesystem::create_directories(dir, ec); path = uniquePresetPath(dir, safeFileStem(sheet.meta.name)); }
    if (path.empty()) { sheet.error = "No unused preset file name available."; return false; }
    if (!hooks.write || !hooks.write(path, sheet.meta, replace)) { sheet.error = "Could not write the preset file."; return false; }
    if (!replaced.empty()) { std::error_code ec; std::filesystem::remove(replaced, ec); }
    if (!sheet.meta.author.empty() && sheet.meta.author != lib.author) lib.author = sheet.meta.author;
    std::string id = sheet.meta.id; reload(); current = lib.find(id);
    if (current >= 0) { lib.touch(id); browser.selected = current; browser.reveal(); }
    persist(); closeSave(); return true;
  }
  void imported(const std::function<bool()> &action) {
    if (!action || !action()) return;
    // Imported sounds are not a loaded library entry. SAVE must not overwrite
    // the previously heard user file merely because an import succeeded.
    current = browser.selected = -1;
    reload();
  }
  bool browserOutcome(Painter &p, BrowserOutcome o, int x, int y) {
    switch (o.kind) {
    case BrowserOutcome::None: return false;
    case BrowserOutcome::Redraw: return true;
    case BrowserOutcome::Load: audition(o.entry); return true;
    case BrowserOutcome::Keep: if (o.entry >= 0 && o.entry != current && !audition(o.entry)) return true; keep(); return true;
    case BrowserOutcome::Cancel: cancel(); return true;
    case BrowserOutcome::Import: imported(hooks.importFile); return true;
    case BrowserOutcome::Folder: if (hooks.reveal) hooks.reveal(root); return false;
    case BrowserOutcome::FavouriteChanged: persist(); return true;
    case BrowserOutcome::Mutate: if (hooks.mutate) hooks.mutate(); return true;
    case BrowserOutcome::RowMenu: menuOwner = MenuOwner::Row; menuEntry = o.entry; menu.open(p, menus::rowMenu(lib, o.entry), x, y); return true;
    case BrowserOutcome::SortMenu: {
      menu::Menu m;
      for (int i = 0; i < int(sizeof SortNames / sizeof *SortNames); ++i)
        m.push_back(menu::MenuItem::radio(SortNames[i], SortCommand + i, int(browser.query.sort) == i));
      menuOwner = MenuOwner::Sort; menu.open(p, m, layout::SortButton.x, layout::SortButton.b()); return true;
    }
    }
    return false;
  }
  bool sheetOutcome(Painter &p, SheetOutcome o) {
    using namespace layout; using menu::MenuItem;
    switch (o.kind) {
    case SheetOutcome::None: return false;
    case SheetOutcome::Redraw: return true;
    case SheetOutcome::Cancel: closeSave(); return true;
    case SheetOutcome::Save: writeSheet(); return true;
    case SheetOutcome::Export: if (sheetReady(sheet) && hooks.exportFile) hooks.exportFile(); return true;
    case SheetOutcome::CategoryMenu: {
      menu::Menu m; for (int i = 0; i < int(Category::Count); ++i) m.push_back(MenuItem::radio(CategoryNames[i], CategoryCommand + i, int(sheet.meta.category) == i));
      menuOwner = MenuOwner::Category; menu.open(p, m, SheetCategory.x, SheetCategory.b()); return true;
    }
    case SheetOutcome::FolderMenu: {
      menu::Menu m; for (int i = 0; i < int(sheet.folders.size()); ++i) m.push_back(MenuItem::radio(sheet.folders[size_t(i)].empty() ? "(Presets)" : sheet.folders[size_t(i)], FolderCommand + i, sheet.folder == i));
      menuOwner = MenuOwner::Folder; menu.open(p, m, SheetFolder.x, SheetFolder.b()); return true;
    }
    case SheetOutcome::NewFolder: {
      std::error_code ec; std::string name = "New folder";
      for (int n = 2; std::filesystem::exists(root / std::filesystem::u8path(name), ec) && n < 1000; ++n) name = "New folder " + std::to_string(n);
      if (std::filesystem::create_directories(root / std::filesystem::u8path(name), ec)) { sheet.folders = folders(); auto at = std::find(sheet.folders.begin(), sheet.folders.end(), name); if (at != sheet.folders.end()) sheet.folder = int(at - sheet.folders.begin()); }
      else sheet.error = "Could not create a folder.";
      return true;
    }
    case SheetOutcome::CustomTag: return false; // custom tag entry: hook-up phase
    }
    return false;
  }
  bool menuResult(Painter &, menu::MenuResult r) {
    if (r.kind != menu::MenuResult::Picked) return r.kind != menu::MenuResult::None;
    int cmd = r.command;
    if (menuOwner == MenuOwner::Sort) {
      int i = cmd - SortCommand;
      if (i >= 0 && i < int(sizeof SortNames / sizeof *SortNames)) { browser.query.sort = Sort(i); browser.refresh(lib); browser.reveal(); }
      return true;
    }
    if (menuOwner == MenuOwner::Category) { if (cmd >= CategoryCommand && cmd < CategoryCommand + int(Category::Count)) sheet.meta.category = Category(cmd - CategoryCommand); return true; }
    if (menuOwner == MenuOwner::Folder) { if (cmd >= FolderCommand && cmd < FolderCommand + int(sheet.folders.size())) sheet.folder = cmd - FolderCommand; return true; }
    if (menuOwner == MenuOwner::Partner && mutation) {
      int i = cmd - PartnerCommand; if (i < 0 || i >= int(partnerEntries.size())) return true;
      auto &e = lib.entries[size_t(partnerEntries[size_t(i)])]; mutation->partner = e.meta.name; if (hooks.partner) hooks.partner(e); return true;
    }
    if (menuOwner == MenuOwner::RandomCategory && mutation) {
      int i = cmd - RandomCommand; mutation->category = i >= 0 && i < int(Category::Count) ? CategoryNames[i] : std::string(); return true;
    }
    const Entry *e = menuEntry >= 0 && menuEntry < int(lib.entries.size()) ? &lib.entries[size_t(menuEntry)] : nullptr;
    switch (cmd) {
    case menus::Browse: openBrowser(); break;
    case menus::Favourite: if (e) { lib.setFavourite(*e, !lib.isFavourite(*e)); browser.refresh(lib); persist(); } break;
    case menus::MoreLikeThis: if (e && hooks.moreLikeThis) hooks.moreLikeThis(*e); break;
    case menus::BreedWithCurrent: if (e && hooks.breed) hooks.breed(*e); break;
    case menus::Save: openSave(false); break;
    case menus::SaveAsNew: openSave(true); break;
    case menus::Rename: if (e && e->source == Source::User && (menuEntry == current || audition(menuEntry))) openSave(true, true); break; // loads it, then the sheet overwrites it
    case menus::Delete: if (e && e->source == Source::User && hooks.remove) { hooks.remove(absolute(*e)); reload(); } break;
    case menus::ShowInExplorer: if (e && e->source == Source::User && hooks.reveal) hooks.reveal(absolute(*e)); break;
    case menus::Init: if (hooks.init) hooks.init(); current = browser.selected = -1; break;
    case menus::ImportFile: imported(hooks.importFile); break;
    case menus::ImportDssi: imported(hooks.importDssi); break;
    case menus::ExportFile: if (hooks.exportFile) hooks.exportFile(); break;
    default: break;
    }
    return true;
  }
};
} // namespace xs::presets
