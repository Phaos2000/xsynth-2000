// GPL-2.0-or-later. Win32 pieces of the preset manager hook-up: the library folder
// (Documents\Xsynth 2000\Presets unless changed), settings in the editor's registry key,
// the scan index, atomic file writes, Explorer, UUIDs, dates, key mapping and the
// theme palette. Everything else lives in PresetEditorHost.h (Windows-free).
#pragma once
#ifdef _MSC_VER // every target that compiles Editor.cpp links these without CMake changes
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "uuid.lib")
#endif
#include "PresetEditorHost.h"
#include "Theme.h"
#include <fstream>
#include <atomic>
#include <sstream>
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <shlobj.h>
namespace xs::presets::win {

// ---- Theme roles ----
inline Palette palette(const theme::Style &s) {
  auto mix = [](uint32_t a, uint32_t b, double t) { return theme::pack(theme::blend(theme::unpack(a), theme::unpack(b), t)); };
  return {s.panelTop, s.panelBottom, s.headerTop, s.headerBottom, s.fieldFace, s.selectorTop, s.selectorBottom, s.bevelHighlight, s.bevelShadow,
          s.primaryText, s.secondaryText, s.headerText, s.readoutText, s.activePrimary, s.activeSecondary,
          mix(s.fieldFace, s.activeSecondary, .3), mix(s.fieldFace, s.panelBottom, .5), 0xE8C460};
}

// ---- Keys (WM_KEYDOWN virtual keys; WM_CHAR goes straight to Key::Char) ----
inline bool keyFromVirtual(WPARAM vk, Key &out, bool shifted = (GetKeyState(VK_SHIFT) & 0x8000) != 0) {
  switch (vk) {
  case VK_TAB: out = shifted ? Key::BackTab : Key::Tab; return true;
  case VK_APPS: out = Key::ContextMenu; return true;
  case VK_F10: if (!shifted) return false; out = Key::ContextMenu; return true;
  case VK_LEFT: out = Key::Left; return true;
  case VK_RIGHT: out = Key::Right; return true;
  case VK_UP: out = Key::Up; return true;
  case VK_DOWN: out = Key::Down; return true;
  case VK_RETURN: out = Key::Enter; return true;
  case VK_ESCAPE: out = Key::Escape; return true;
  case VK_BACK: out = Key::Backspace; return true;
  default: return false;
  }
}
// UTF-16 WM_CHAR units -> code points (surrogate pairs arrive as two messages).
struct CharDecoder {
  wchar_t high = 0;
  bool feed(WPARAM unit, char32_t &out) {
    auto u = wchar_t(unit);
    if (u >= 0xD800 && u <= 0xDBFF) { high = u; return false; }
    if (u >= 0xDC00 && u <= 0xDFFF) { if (!high) return false; out = 0x10000 + ((char32_t(high) - 0xD800) << 10) + (char32_t(u) - 0xDC00); high = 0; return true; }
    high = 0; if (u < 0x20 || u == 0x7F) return false; out = char32_t(u); return true;
  }
};

// ---- Folders ----
inline std::filesystem::path documentsFolder() {
  PWSTR raw = nullptr; std::filesystem::path out;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &raw)) && raw) out = raw;
  if (raw) CoTaskMemFree(raw);
  return out;
}
inline std::filesystem::path defaultLibraryFolder() { auto d = documentsFolder(); return d.empty() ? d : d / L"Xsynth 2000" / L"Presets"; }
// The changeable folder (Library::folder, UTF-8) or the default.
inline std::filesystem::path libraryFolder(const Library &lib) { return lib.folder.empty() ? defaultLibraryFolder() : std::filesystem::u8path(lib.folder); }

// ---- Settings (favourites, recent, author, folder) in the editor's registry key ----
inline std::wstring wide(const std::string &s) {
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0); std::wstring w(size_t(n), L'\0');
  if (n) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n); return w;
}
inline std::string narrow(const std::wstring &w) {
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr); std::string s(size_t(n), '\0');
  if (n) WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr); return s;
}
inline constexpr wchar_t SettingsValue[] = L"PresetLibrary";
inline std::string readSettings(const wchar_t *key) {
  DWORD bytes = 0;
  if (RegGetValueW(HKEY_CURRENT_USER, key, SettingsValue, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS || bytes < 2 || bytes > (4u << 20)) return {};
  std::wstring w(bytes / 2, L'\0');
  if (RegGetValueW(HKEY_CURRENT_USER, key, SettingsValue, RRF_RT_REG_SZ, nullptr, w.data(), &bytes) != ERROR_SUCCESS) return {};
  while (!w.empty() && w.back() == L'\0') w.pop_back();
  return narrow(w);
}
inline bool writeSettings(const wchar_t *key, const std::string &json) {
  HKEY handle{}; if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &handle, nullptr) != ERROR_SUCCESS) return false;
  auto w = wide(json);
  auto status = RegSetValueExW(handle, SettingsValue, 0, REG_SZ, reinterpret_cast<const BYTE *>(w.c_str()), DWORD((w.size() + 1) * sizeof(wchar_t)));
  RegCloseKey(handle); return status == ERROR_SUCCESS;
}

// ---- Files ----
// Write a uniquely owned temporary file next to the destination, then publish the
// complete file in one operation. New files never replace an existing preset,
// even when another plugin instance wins a race after name selection.
inline bool writeAtomicBytes(const std::filesystem::path &path, const uint8_t *bytes, size_t size, bool replace) {
  if (path.empty()) return false;
  static std::atomic<uint64_t> sequence{0};
  std::filesystem::path temp;
  HANDLE out = INVALID_HANDLE_VALUE;
  for (int attempt = 0; attempt < 16; ++attempt) {
    temp = path;
    temp += L".tmp-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(sequence.fetch_add(1, std::memory_order_relaxed));
    out = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out != INVALID_HANDLE_VALUE) break;
    if (GetLastError() != ERROR_FILE_EXISTS && GetLastError() != ERROR_ALREADY_EXISTS) return false;
  }
  if (out == INVALID_HANDLE_VALUE) return false;
  bool ok = true;
  while (size && ok) {
    const DWORD chunk = DWORD(std::min<size_t>(size, 1u << 20)); DWORD written = 0;
    ok = WriteFile(out, bytes, chunk, &written, nullptr) && written == chunk;
    if (ok) { bytes += written; size -= written; }
  }
  if (ok) ok = FlushFileBuffers(out) != 0;
  if (!CloseHandle(out)) ok = false;
  const DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
  if (!ok || !MoveFileExW(temp.c_str(), path.c_str(), flags)) { DeleteFileW(temp.c_str()); return false; }
  return true;
}
inline bool writeAtomic(const std::filesystem::path &path, const std::vector<uint8_t> &bytes, bool replace = true) {
  return writeAtomicBytes(path, bytes.data(), bytes.size(), replace);
}
inline bool writeNewPreset(const std::filesystem::path &path, const uint8_t *bytes, size_t size) {
  return writeAtomicBytes(path, bytes, size, false);
}
// Scan index lives in the library folder (only .XseDev files are presets).
inline constexpr wchar_t IndexFile[] = L"xsynth-preset-index.json";
inline ScanCache readIndex(const std::filesystem::path &root) {
  std::ifstream in(root / IndexFile, std::ios::binary); if (!in) return {};
  std::stringstream text; text << in.rdbuf(); return loadCache(text.str());
}
inline void writeIndex(const std::filesystem::path &root, const ScanCache &cache) {
  auto text = saveCache(cache); std::error_code ec; if (!std::filesystem::is_directory(root, ec)) return;
  writeAtomic(root / IndexFile, std::vector<uint8_t>(text.begin(), text.end()));
}
// Explorer with the file selected, or the folder opened.
inline void reveal(const std::filesystem::path &p) {
  std::error_code ec;
  if (std::filesystem::is_directory(p, ec)) { std::filesystem::create_directories(p, ec); ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); return; }
  auto args = L"/select,\"" + p.wstring() + L"\"";
  ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}
// Deletes to the Recycle Bin (undoable), never permanently.
inline bool recycle(const std::filesystem::path &p) {
  std::wstring from = p.wstring(); from.push_back(L'\0'); // double-NUL terminated list
  SHFILEOPSTRUCTW op{}; op.wFunc = FO_DELETE; op.pFrom = from.c_str(); op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
  return SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted;
}

// ---- Ids and dates ----
inline std::string newUuid() {
  std::array<uint8_t, 16> b{};
  if (BCryptGenRandom(nullptr, b.data(), ULONG(b.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
    LARGE_INTEGER t{}; QueryPerformanceCounter(&t); uint64_t x = uint64_t(t.QuadPart) ^ (uint64_t(GetCurrentProcessId()) << 32);
    for (auto &v : b) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; v = uint8_t(x); }
  }
  return uuidFromBytes(b);
}
inline std::string today() {
  SYSTEMTIME t{}; GetLocalTime(&t); char s[16];
  std::snprintf(s, sizeof s, "%04u-%02u-%02u", unsigned(t.wYear), unsigned(t.wMonth), unsigned(t.wDay)); return s;
}
} // namespace xs::presets::win
