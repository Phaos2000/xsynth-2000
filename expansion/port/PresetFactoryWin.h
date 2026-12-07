// GPL-2.0-or-later. Reads the embedded factory bank (RCDATA resource, see
// PresetFactory.h) from the module that contains this code (the plugin DLL or
// the preview EXE). The resource memory stays mapped while the module is loaded.
#pragma once
#include "PresetFactory.h"
#include <windows.h>
namespace xs::presets::win {
// Resource name used in Resources.rc:  XSYNTH_FACTORY_PRESETS RCDATA "..\\assets\\FactoryPresets.xsfb"
inline constexpr wchar_t FactoryResource[] = L"XSYNTH_FACTORY_PRESETS";
inline HMODULE thisModule() {
  HMODULE m = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&thisModule), &m);
  return m;
}
// The bank's documents; empty when the resource is missing or malformed.
inline std::vector<BankSlice> embeddedBank(HMODULE module = thisModule()) {
  HRSRC r = FindResourceW(module, FactoryResource, MAKEINTRESOURCEW(10)); // RT_RCDATA
  if (!r) return {};
  HGLOBAL g = LoadResource(module, r); if (!g) return {};
  auto *p = static_cast<const uint8_t *>(LockResource(g)); DWORD n = SizeofResource(module, r);
  return p ? parseBank(p, n) : std::vector<BankSlice>{};
}
} // namespace xs::presets::win
