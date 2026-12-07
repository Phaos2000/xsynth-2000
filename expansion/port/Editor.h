// GPL-2.0-or-later
#pragma once
#include "Core.h"
#include "ArpEdit.h"
#include "ThemePreference.h"
#include <functional>
#include <memory>
#include <windows.h>
namespace xs {
class Editor {
public:
  std::function<State()> read;
  std::function<bool()> readProtect;
  std::function<bool(bool)> changeProtect;
  std::function<double()> readTempo,readSampleRate;
  // ARP page integration: actual active/requested/queued slots and refusal reason.
  // Read on the UI thread; slotStatusMessage gives the conversion/KEEP SETTINGS guidance.
  std::function<arp::SlotStatus()> readArpSlotStatus;
  // ARP page must test available before drawing any live playhead or
  // treating selection as confirmed. Last slot status remains informational.
  std::function<arp::MonitorSnapshot()> readArpMonitor;
  std::function<bool(int)> learnArpChord;
  std::function<bool(const arp::edit::Request&)> editArp; // slot-specific, no preset recall
  std::function<bool(int,const arp::Pattern*)> previewArp; // null ends a transient browser audition
  int selectedFilter=0,lastEg2Cycle=0; // Editor recall only, never audio parameters.
  std::function<table::Document()> readAssets;
  std::function<uint64_t()> readAssetsRevision;
  std::function<bool(const State&,const table::Document&)> restoreDocument;
  std::function<bool(int,int)> setMatrixDestination;
  std::function<void(int)> begin, end;
  std::function<void(int, double)> change;
  std::function<bool(const State&)> restorePatch; // Optional atomic controller/processor transaction.
  std::function<void()> dpiChanged;
  // Tests only: when set, a module right-click picks this command at once (0 = dismiss)
  // instead of opening the themed module menu (section 0 VCO1, 1 VCO2, 2 EG1, 3 EG2, 4 VCF, 5 DIST).
  std::function<int(int section)> moduleMenuChoice;
  // UI recall only, not a new audio parameter or document format. The host
  // controller retains this when an editor is closed and opened again.
  std::array<int,2> lastTableSource{1,1};
  // MORPH (UI only). readMorphPosition: live position 0..1 from the processor
  // (-1 when inactive); auditionMorph: play exactly at snapshot 0..3 (EDIT),
  // glide to snapshot 4..7 - 4 over the IMPULSE time (HOLD), -1 = live.
  std::function<double()> readMorphPosition;
  std::function<double()> readMorphY; // VECTOR XY: live Y 0..1 (0 otherwise)
  std::function<void(int)> auditionMorph;
  int morphPage=0; // 0 = MATRIX, 1 = MORPH, 2 = ARP (recall only)
  int morphEdit=0; // 0 = live/A, 1..3 = editing B..D (never persisted)
  explicit Editor(const wchar_t *preferenceKey = theme::PreferenceKey);
  ~Editor();
  HWND open(HWND parent, int width = NativeWidth, int height = NativeHeight);
  void resize(int width, int height);
  bool snapshot(const wchar_t *path, int percent = 100, bool dithering = true,
                bool about = false);
  bool snapshotProgrammer(const wchar_t*path,int oscillator=0);
  void close();
  void setTheme(theme::Id id); // Preview/testing override; does not write preferences.
  void factoryPreset(int index); // Load a historical factory preset (factory::Init = INIT); hosts and tests.
  theme::Id currentTheme() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};
} // namespace xs
