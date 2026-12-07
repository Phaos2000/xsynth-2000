// GPL-2.0-or-later. Win32 side of the preset manager hook-up: theme palette, keys,
// UTF-16 input, library folder, registry settings, atomic writes, ids and dates.
#include "PresetEditorWin.h"
#include "PresetFactoryWin.h"
#include <iostream>
using namespace xs::presets;
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }
int main() {
  auto pal = win::palette(xs::theme::style(xs::theme::Id::Graphite));
  check(pal.panelTop == 0x2A2E32 && pal.field == 0x101215 && pal.buttonTop == 0x3A3F45 && pal.accent == 0x5FB4E8 && pal.text == 0xD8DCE0, "Graphite roles map to the browser palette");
  Key k; check(win::keyFromVirtual(VK_UP, k) && k == Key::Up && win::keyFromVirtual(VK_ESCAPE, k) && k == Key::Escape && !win::keyFromVirtual(VK_F1, k), "virtual keys");
  check(win::keyFromVirtual(VK_APPS, k, false) && k == Key::ContextMenu && win::keyFromVirtual(VK_F10, k, true) &&
    k == Key::ContextMenu && !win::keyFromVirtual(VK_F10, k, false), "Apps key and Shift+F10 open context, plain F10 does not");
  win::CharDecoder d; char32_t c = 0;
  check(!d.feed(0xD83D, c) && d.feed(0xDE80, c) && c == 0x1F680, "surrogate pair -> one code point");
  check(d.feed(L'\u00E9', c) && c == 0xE9 && !d.feed(8, c) && !d.feed(0xDE80, c), "BMP char, control and lone low surrogate");
  auto folder = win::defaultLibraryFolder();
  check(!folder.empty() && folder.filename() == L"Presets" && folder.parent_path().filename() == L"Xsynth 2000", "default folder is Documents\\Xsynth 2000\\Presets");
  Library lib; lib.folder = u8"D:/Elsewhere/Prësets"; check(win::libraryFolder(lib) == std::filesystem::u8path(lib.folder), "changed folder wins");
  const wchar_t *key = L"Software\\Phaos\\XsynthExpansionDev\\PresetCiTest";
  std::string json = u8"{\"author\":\"Phaös\",\"favourites\":[\"a\"]}";
  check(win::writeSettings(key, json) && win::readSettings(key) == json, "settings round trip through the registry (UTF-8)");
  RegDeleteKeyW(HKEY_CURRENT_USER, key);
  check(win::readSettings(key).empty(), "missing settings read as empty");
  auto dir = std::filesystem::temp_directory_path() / L"xsynth-preset-win-test"; std::error_code ec; std::filesystem::remove_all(dir, ec); std::filesystem::create_directories(dir);
  auto file = dir / L"Prëset.XseDev";
  check(win::writeAtomic(file, {1, 2, 3}) && std::filesystem::file_size(file) == 3 && win::writeAtomic(file, {9}) && std::filesystem::file_size(file) == 1, "atomic write and replace");
  check(!win::writeAtomic(file, {2, 3}, false) && std::filesystem::file_size(file) == 1, "new-file publication cannot overwrite a concurrent destination");
  auto fresh = dir / L"new.XseDev";
  check(win::writeAtomic(fresh, {4, 5}, false) && std::filesystem::file_size(fresh) == 2, "exclusive publication succeeds on an unused name");
  std::filesystem::remove(fresh, ec);
  size_t fileCount = 0; for (const auto &entry : std::filesystem::directory_iterator(dir)) { (void)entry; ++fileCount; }
  check(fileCount == 1, "no staging file left behind after success or collision");
  ScanCache cache; CachedFile f; f.size = 3; f.mtime = 42; f.meta.name = "X"; cache["a.XseDev"] = f;
  win::writeIndex(dir, cache); auto back = win::readIndex(dir); check(back.size() == 1 && back["a.XseDev"].mtime == 42, "scan index round trip");
  check(win::recycle(file) && !std::filesystem::exists(file), "delete goes to the Recycle Bin");
  std::filesystem::remove_all(dir, ec);
  auto id = win::newUuid(); check(validUuid(id) && id != win::newUuid(), "random v4 ids");
  auto t = win::today(); check(t.size() == 10 && t[4] == '-' && t[7] == '-', "ISO date");
  auto bank = win::embeddedBank(); auto entries = bankEntries(bank);
  check(!bank.empty() && entries.size() == bank.size() && entries[0].meta.pack == FactoryPack, "factory bank is read from the RCDATA resource");
  if (failures) { std::cerr << failures << " preset win check(s) failed\n"; return 1; }
  std::cout << "preset editor win tests passed\n"; return 0;
}
