// GPL-2.0-or-later. Connects the preset manager (PresetEditorHost.h) to the editor.
// Included by Editor.cpp after Editor::Impl's helpers; `Ui` is Editor::Impl. Uses only
// what Impl already has: owner (read/readAssets/restoreDocument), applyPatch, patch,
// importDssi, factoryPreset, presets (header label), window, dc, scale, style(),
// unscaled(), preferenceKey. Everything runs on the UI thread, off the audio path.
#pragma once
#include "PresetDocument.h"
#include "PresetEditorWin.h"
#include "PresetFactoryWin.h"
#include "PresetGdiPainter.h"
#include "PresetBrowser.h"
#include "UiGeometry.h"
#include <windowsx.h>
namespace xs {
template <class Ui> class PresetBridge {
public:
  struct Sound { State state{}; table::Document doc; factory::Browser label; };
  presets::EditorHost<Sound> host;
  uint64_t revision = 0; // bumps on every overlay change; part of Impl::render's cache key

  explicit PresetBridge(Ui &owner) : editor(owner) {}
  // Call once the window exists (Impl::open). Cheap: no folder scan until the browser opens.
  void start() {
    if (started) return; started = true;
    bank = presets::win::embeddedBank();
    if (!editor.preferenceKey.empty()) host.lib.loadSettings(presets::win::readSettings(editor.preferenceKey.c_str()));
    host.root = presets::win::libraryFolder(host.lib);
    host.cache = presets::win::readIndex(host.root);
    if (presets::FactoryBankIsWip && !editor.preferenceKey.empty()) presets::seedWip(host.root, bank, &presets::safeFileStem); // WIP: editable copies
    auto &h = host.hooks;
    h.capture = [this] { return Sound{editor.owner->read(), editor.owner->readAssets ? editor.owner->readAssets() : table::Document{}, editor.presets}; };
    h.restore = [this](const Sound &s) { if (!apply(s.state, s.doc)) return false; editor.presets = s.label; return true; };
    h.load = [this](const presets::Entry &e, const std::filesystem::path &path) { return load(e, path); };
    h.write = [this](const std::filesystem::path &path, const presets::Meta &m) {
      try {
        auto bytes = presets::encodePreset(editor.owner->read(), editor.owner->readAssets ? editor.owner->readAssets() : table::Document{}, m);
        if (!presets::win::writeAtomic(path, bytes)) return false;
      } catch (const std::exception &) { return false; }
      editor.presets.loaded(editor.owner->read(), m.name); return true;
    };
    h.factory = [this] { auto all = presets::FactoryBankIsWip ? std::vector<presets::Entry>{} : presets::bankEntries(bank); for (auto &e : presets::legacyEntries(factory::Presets)) all.push_back(std::move(e)); return all; };
    h.newId = [] { return presets::win::newUuid(); };
    h.today = [] { return presets::win::today(); };
    h.storeSettings = [this](const std::string &json) { if (!editor.preferenceKey.empty()) presets::win::writeSettings(editor.preferenceKey.c_str(), json); };
    h.storeIndex = [this](const presets::ScanCache &cache) { if (!editor.preferenceKey.empty()) presets::win::writeIndex(host.root, cache); };
    h.importFile = [this] { editor.patch(false); };
    h.exportFile = [this] { editor.patch(true); };
    h.importDssi = [this] { editor.importDssi(); };
    h.init = [this] { editor.factoryPreset(factory::Init); };
    h.reveal = [](const std::filesystem::path &p) { presets::win::reveal(p); };
    h.remove = [](const std::filesystem::path &p) { presets::win::recycle(p); };
    // h.mutate / h.moreLikeThis / h.breed: set by the morph hook-up (xs::mutate).
  }
  bool active() const { return host.isOpen() || host.menu.isOpen(); }

  // ---- Header actions ----
  void openBrowser() { start(); host.openBrowser(); SetFocus(editor.window); changed(); }
  void save() { start(); host.openSave(false); if (host.isOpen()) SetFocus(editor.window); changed(); }
  void step(int direction) { start(); if (host.lib.entries.empty()) host.reload(); host.stepPreset(direction); changed(); }
  void nameMenu(int x, int y) { start(); presets::GdiPainter p(editor.dc, editor.scale); host.openNameMenu(p, x, y); SetFocus(editor.window); changed(); }

  // ---- Drawing: over everything Impl::render drew ----
  void draw() {
    if (!active()) return;
    presets::GdiPainter p(editor.dc, editor.scale);
    host.draw(p, presets::win::palette(editor.style()));
  }

  // ---- Input: true when the message was consumed (the overlay is modal) ----
  bool message(UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    if (!active()) return false;
    result = 0; presets::GdiPainter p(editor.dc, editor.scale); bool redraw = false;
    int x = editor.unscaled(GET_X_LPARAM(lp)), y = editor.unscaled(GET_Y_LPARAM(lp));
    switch (msg) {
    case WM_GETDLGCODE: result = DLGC_WANTALLKEYS | DLGC_WANTCHARS; return true;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
      if (!host.menu.isOpen() && y < 48 && host.mode == presets::EditorHost<Sound>::Mode::Browser) { redraw = header(x, y); break; }
      redraw = host.mouseDown(p, x, y, msg == WM_LBUTTONDBLCLK); break;
    case WM_RBUTTONUP: redraw = host.rightClick(p, x, y); break;
    case WM_MOUSEMOVE: redraw = host.mouseMove(p, x, y); break;
    case WM_MOUSEWHEEL: redraw = host.wheel(GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA); break;
    case WM_KEYDOWN: { presets::Key k; if (presets::win::keyFromVirtual(wp, k)) redraw = host.key(p, k); break; }
    case WM_CHAR: { char32_t c; if (chars.feed(wp, c)) redraw = host.key(p, presets::Key::Char, c); break; }
    case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_MOUSELEAVE: case WM_KEYUP: case WM_SYSCHAR: break;
    default: return false;
    }
    if (redraw || !active()) changed();
    return true;
  }

private:
  Ui &editor;
  bool started = false;
  std::vector<presets::BankSlice> bank;
  presets::win::CharDecoder chars;
  void changed() { ++revision; if (editor.window) InvalidateRect(editor.window, nullptr, FALSE); }
  // Header while the browser is open: the arrows audition through the list.
  bool header(int x, int y) {
    auto in = [&](Bounds b) { return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h; };
    if (in(ui::PresetPrevious)) { presets::GdiPainter p(editor.dc, editor.scale); return host.key(p, presets::Key::Up); }
    if (in(ui::PresetNext)) { presets::GdiPainter p(editor.dc, editor.scale); return host.key(p, presets::Key::Down); }
    return false;
  }
  bool apply(const State &s, const table::Document &doc) {
    if (editor.owner->restoreDocument) return editor.owner->restoreDocument(s, doc);
    return editor.applyPatch(s);
  }
  bool load(const presets::Entry &e, const std::filesystem::path &path) {
    State s; table::Document doc;
    if (presets::isLegacy(e)) {
      if (e.factoryIndex < 0 || e.factoryIndex >= factory::Count) return false;
      s = factory::presetState(e.factoryIndex);
    } else if (e.source == presets::Source::Factory) {
      if (e.factoryIndex < 0 || e.factoryIndex >= int(bank.size())) return false;
      auto &slice = bank[size_t(e.factoryIndex)];
      if (!decodeDocument(slice.data, slice.size, s, doc)) return false;
    } else {
      std::ifstream in(path, std::ios::binary | std::ios::ate); if (!in) return false;
      auto size = in.tellg(); if (size < 8 || uint64_t(size) > table::MaxStateBytes) return false;
      std::vector<uint8_t> b(static_cast<size_t>(size)); in.seekg(0);
      if (!in.read(reinterpret_cast<char *>(b.data()), std::streamsize(b.size())) || !decodeDocument(b.data(), b.size(), s, doc)) return false;
    }
    if (!apply(s, doc)) return false;
    editor.presets.loaded(editor.owner->read(), e.meta.name);
    return true;
  }
};
} // namespace xs
