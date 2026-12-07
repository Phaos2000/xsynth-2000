// GPL-2.0-or-later. Connects the preset manager (PresetEditorHost.h) to the editor.
// Included by Editor.cpp after Editor::Impl's helpers; `Ui` is Editor::Impl. Uses only
// what Impl already has: owner (read/readAssets/restoreDocument), applyPatch, patch,
// importDssi, factoryPreset, presets (header label), window, dc, scale, style(),
// unscaled(), preferenceKey; for the module menus canPaste(), moduleIcon(), sectionCommand().
// Everything runs on the UI thread, off the audio path.
#pragma once
#include "PresetDocument.h"
#include "PresetEditorWin.h"
#include "PresetFactoryWin.h"
#include "PresetGdiPainter.h"
#include "PresetBrowser.h"
#include "MutateController.h"
#include "MutateGuard.h"
#include "MutateMorphTarget.h"
#include "ModuleMenus.h"
#include "Layout.h"
#include <atomic>
#include <mutex>
#include <optional>
#include <thread>
#include "UiGeometry.h"
#include <windowsx.h>
namespace xs {
template <class Ui> class PresetBridge {
public:
  struct Sound { State state{}; table::Document doc; factory::Browser label; };
  presets::EditorHost<Sound> host;
  uint64_t revision = 0; // bumps on every overlay change; part of Impl::render's cache key

  static constexpr UINT MutateDone = WM_APP + 0x2D; // the worker finished a GENERATE
  presets::mutatectl::Session<mutate::Patch> mutation;

  explicit PresetBridge(Ui &owner) : editor(owner) {}
  ~PresetBridge() { stopWorker(); }
  // Call once the window exists (Impl::open). Cheap: no folder scan until the browser opens.
  void start() {
    if (started) return; started = true;
    bank = presets::win::embeddedBank();
    if (!editor.preferenceKey.empty()) host.lib.loadSettings(presets::win::readSettings(editor.preferenceKey.c_str()));
    host.root = presets::win::libraryFolder(host.lib);
    host.cache = presets::win::readIndex(host.root);
    if (presets::FactoryBankIsWip && !editor.preferenceKey.empty()) presets::seedWip(host.root, bank, &presets::safeFileStem, &presets::win::writeNewPreset); // WIP: editable copies
    auto &h = host.hooks;
    h.capture = [this] { return Sound{editor.owner->read(), editor.owner->readAssets ? editor.owner->readAssets() : table::Document{}, editor.presets}; };
    h.restore = [this](const Sound &s) { if (!apply(s.state, s.doc)) return false; editor.presets = s.label; return true; };
    h.load = [this](const presets::Entry &e, const std::filesystem::path &path) { return load(e, path); };
    h.write = [this](const std::filesystem::path &path, const presets::Meta &m, bool replace) {
      try {
        auto bytes = presets::encodePreset(editor.owner->read(), editor.owner->readAssets ? editor.owner->readAssets() : table::Document{}, m);
        if (!presets::win::writeAtomic(path, bytes, replace)) return false;
      } catch (const std::exception &) { return false; }
      editor.presets.loaded(editor.owner->read(), m.name); return true;
    };
    h.factory = [this] { auto all = presets::FactoryBankIsWip ? std::vector<presets::Entry>{} : presets::bankEntries(bank); for (auto &e : presets::legacyEntries(factory::Presets)) all.push_back(std::move(e)); return all; };
    h.newId = [] { return presets::win::newUuid(); };
    h.today = [] { return presets::win::today(); };
    h.storeSettings = [this](const std::string &json) { if (!editor.preferenceKey.empty()) presets::win::writeSettings(editor.preferenceKey.c_str(), json); };
    h.storeIndex = [this](const presets::ScanCache &cache) { if (!editor.preferenceKey.empty()) presets::win::writeIndex(host.root, cache); };
    h.importFile = [this] { return editor.patch(false); };
    h.exportFile = [this] { editor.patch(true); };
    h.importDssi = [this] { return editor.importDssi(); };
    h.init = [this] { editor.factoryPreset(factory::Init); };
    h.reveal = [](const std::filesystem::path &p) { presets::win::reveal(p); };
    h.remove = [](const std::filesystem::path &p) { presets::win::recycle(p); };
    host.mutation = &mutation.sheet;
    h.mutate = [this] { beginMutate(presets::mutatesheet::Mode::Mutate); };
    h.moreLikeThis = [this](const presets::Entry &e) { int i = host.lib.find(e.meta.id); if (i >= 0) host.audition(i); beginMutate(presets::mutatesheet::Mode::Nearby); };
    h.breed = [this](const presets::Entry &e) { beginMutate(presets::mutatesheet::Mode::Breed); setPartner(e); };
    h.partner = [this](const presets::Entry &e) { setPartner(e); };
    h.mutateEvent = [this](const presets::mutatesheet::Outcome &o) { return mutateEvent(o); };
  }
  bool active() const { return host.isOpen() || host.menu.isOpen() || module.isOpen(); }

  // ---- Module menus (VCO1, VCO2, EG1, EG2, VCF, DIST): themed, non-modal, opened by a
  // right-click on the module or a click on its header's ≡ icon (x, y in window coordinates) ----
  void moduleMenu(int section, int x, int y) {
    if (section < 0 || section > 5) return;
    host.menu.close(); presets::GdiPainter p(editor.dc, editor.scale);
    module.open(p, moduleItems(section,true), x, y); moduleSection = section; SetFocus(editor.window); changed();
  }
  // The ≡ icons: accent when a sound-changing option is away from its default, white while open.
  void drawModuleIcons() {
    presets::GdiPainter p(editor.dc, editor.scale); auto pal = presets::win::palette(editor.style());
    for (int s = 0; s < 6; ++s) menu::drawIcon(p, pal, editor.moduleIcon(s), menu::changed(moduleItems(s)), module.isOpen() && moduleSection == s);
  }

  // ---- Header actions ----
  void openBrowser() { start(); host.openBrowser(); SetFocus(editor.window); changed(); }
  void save() { start(); host.openSave(false); if (host.isOpen()) SetFocus(editor.window); changed(); }
  void step(int direction) { start(); if (host.lib.entries.empty()) host.reload(); host.stepPreset(direction); changed(); }
  void nameMenu(int x, int y) { start(); presets::GdiPainter p(editor.dc, editor.scale); host.openNameMenu(p, x, y); SetFocus(editor.window); changed(); }

  // ---- Drawing: over everything Impl::render drew ----
  void draw() {
    if (!active()) return;
    presets::GdiPainter p(editor.dc, editor.scale);
    if (module.isOpen()) { menu::drawMenu(p, presets::win::palette(editor.style()), module); return; }
    host.draw(p, presets::win::palette(editor.style()));
  }

  // ---- Input: true when the message was consumed (the overlay is modal) ----
  bool message(UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    if (msg == MutateDone) { result = 0; if (wp == generation && worker.joinable()) finishGenerate(); return true; }
    if (!active()) return false;
    if (module.isOpen()) return moduleMessage(msg, wp, lp, result);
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
    case WM_SYSKEYDOWN: // Windows can deliver F10 as a system key.
      if (wp != VK_F10 || !(GetKeyState(VK_SHIFT) & 0x8000)) return false;
      [[fallthrough]];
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
  menu::MenuState module; int moduleSection = -1;
  static constexpr int SectionPanel[6] = {0, 2, 8, 9, 4, 5}; // context::panels index per module-menu section
  menu::Menu moduleItems(int section,bool opening=false) {
    const auto state=editor.owner->read();
    // The trim has no separate face knob. Read the document only when the
    // user opens DIST, never while painting the six module icons.
    bool routed=opening&&SectionPanel[section]==5&&editor.owner->readAssets&&
      modulated(state,DistOutput,editor.owner->readAssets().matrixTargets);
    return menu::moduleMenu(SectionPanel[section],state,editor.canPaste(section),routed);
  }
  bool moduleMessage(UINT msg, WPARAM wp, LPARAM lp, LRESULT &result) {
    result = 0; presets::GdiPainter p(editor.dc, editor.scale); menu::MenuResult r;
    int x = editor.unscaled(GET_X_LPARAM(lp)), y = editor.unscaled(GET_Y_LPARAM(lp));
    switch (msg) {
    case WM_GETDLGCODE: result = DLGC_WANTALLKEYS | DLGC_WANTCHARS; return true;
    case WM_MOUSEMOVE: r = module.mouseMove(p, x, y); break;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: r = module.click(p, x, y); break;
    case WM_RBUTTONUP: { bool in = false; for (size_t l = 0; l < module.depth(); ++l) in |= module.rect(l).contains(x, y); if (!in) { module.close(); r.kind = menu::MenuResult::Closed; } break; }
    case WM_KEYDOWN: {
      menu::MenuKey k;
      switch (wp) { case VK_UP: k = menu::MenuKey::Up; break; case VK_DOWN: k = menu::MenuKey::Down; break; case VK_LEFT: k = menu::MenuKey::Left; break;
                    case VK_RIGHT: k = menu::MenuKey::Right; break; case VK_RETURN: case VK_SPACE: k = menu::MenuKey::Enter; break; case VK_ESCAPE: k = menu::MenuKey::Escape; break; default: return true; }
      r = module.key(p, k); break;
    }
    case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_MOUSEWHEEL: case WM_MOUSELEAVE: case WM_KEYUP: case WM_CHAR: case WM_SYSCHAR: return true;
    default: return false;
    }
    if (r.kind == menu::MenuResult::Picked) { int section = moduleSection; moduleSection = -1; changed(); editor.sectionCommand(section, r.command); return true; }
    if (!module.isOpen()) moduleSection = -1;
    if (r.kind != menu::MenuResult::None || !module.isOpen()) changed();
    return true;
  }
  bool started = false;
  std::vector<presets::BankSlice> bank;
  presets::win::CharDecoder chars;
  void changed() { ++revision; if (editor.window) InvalidateRect(editor.window, nullptr, FALSE); }

  // ---- MUTATE: the sheet's state lives in `mutation`; generate() runs on a worker thread ----
  std::optional<State> partnerState;
  std::thread worker; std::atomic<bool> cancel{false};
  WPARAM generation = 0; // UI-thread owned; queued messages carry the generation they belong to
  std::mutex done; std::optional<mutate::Result> result;
  void beginMutate(presets::mutatesheet::Mode mode) {
    start(); stopWorker();
    auto *e = host.currentEntry();
    mutation.begin({editor.owner->read(), editor.owner->readAssets ? editor.owner->readAssets() : table::Document{}},
                   e ? e->meta.name : std::string("Init"));
    mutation.sheet.mode = mode; partnerState.reset(); mutation.sheet.partner.clear();
    host.openMutate(); SetFocus(editor.window); changed();
  }
  void setPartner(const presets::Entry &e) {
    State s; table::Document doc;
    // BREED takes scalar settings only from the partner: the structural source,
    // table and slot of each oscillator stay with A, as do its USER assets.
    if (decodeEntry(e, s, doc)) { partnerState = s; mutation.sheet.partner = e.meta.name; } else { partnerState.reset(); mutation.sheet.partner.clear(); mutation.failed("PARTNER UNREADABLE"); }
    changed();
  }
  bool mutateEvent(const presets::mutatesheet::Outcome &o) {
    using K = presets::mutatesheet::Outcome;
    bool ok = true;
    switch (o.kind) {
    case K::Generate: startGenerate(); break;
    case K::Stop: cancel = true; break;
    case K::Undo: if (mutation.undo() && mutation.sheet.target == presets::mutatesheet::Target::MorphB && mutation.auditioning()) restoreOrigin(); break;
    case K::Audition: auditionCandidate(o.tile); break;
    case K::TargetChanged: if (o.tile >= 0) auditionCandidate(o.tile); else if (mutation.auditioning()) restoreOrigin(); break;
    case K::Keep: stopWorker(); ok = keepCandidate(o.tile); break;
    case K::Cancel: stopWorker(); if (mutation.auditioning()) ok = restoreOrigin(); break;
    default: break;
    }
    changed(); return ok;
  }
  bool restoreOrigin() {
    mutation.sheet.actionError.clear();
    if (apply(mutation.origin().state, mutation.origin().doc)) return true;
    mutation.sheet.actionError = "COULD NOT RESTORE - RETRY CANCEL"; return false;
  }
  void auditionCandidate(int tile) {
    const auto *c = mutation.audition(tile); if (!c) return;
    mutation.sheet.actionError.clear();
    if (mutation.sheet.target == presets::mutatesheet::Target::Patch) {
      if (!apply(c->state, c->doc)) mutation.sheet.actionError = "COULD NOT AUDITION";
      return;
    }
    auto b = mutate::morphBTransfer(mutation.origin(), *c);
    if (b.conflict != mutate::BConflict::None) {
      // The selected tile remains visible with the reason; do not audition
      // an incompatible PATCH while the user has chosen MORPH B.
      mutation.sheet.tiles[size_t(tile)].morphBReason = mutate::bConflictText(b.conflict);
      restoreOrigin();
      return;
    }
    if (!apply(b.audition.state, b.audition.doc)) mutation.sheet.actionError = "COULD NOT AUDITION";
  }
  void startGenerate() {
    stopWorker();
    auto &sheet = mutation.sheet;
    if (sheet.mode == presets::mutatesheet::Mode::Breed && !partnerState) { mutation.failed("PICK A PARTNER"); return; }
    mutate::Patch origin = mutation.origin(), base = origin;
    if (sheet.mode == presets::mutatesheet::Mode::Random) {
      if (auto *seed = presets::randomFactorySeed(bank, sheet.category, sheet.seed)) {
        mutate::Patch selected;
        if (decodeDocument(seed->data, seed->size, selected.state, selected.doc)) base = std::move(selected);
      }
    }
    auto request = mutation.start(); mutate::GenerateSpec spec; presets::mutatectl::toSpec(request, spec);
    if(editor.owner->readTempo) {
      const double bpm = editor.owner->readTempo();
      if(std::isfinite(bpm) && bpm > 0) spec.render.bpm = bpm;
    }
    cancel = false; const WPARAM ticket = generation; std::optional<State> partner = partnerState; HWND window = editor.window;
    worker = std::thread([this, origin=std::move(origin), base=std::move(base), spec, partner, window, ticket]() mutable {
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
      if (partner) spec.partner = &*partner;
      spec.cancel = &cancel;
      mutate::Result r;
      try {
        r = mutate::generate(base.state, base.doc, spec);
        for (auto &c : r.kept)
          c.morphBReason = mutate::bConflictText(mutate::morphBTransfer(origin, c).conflict);
      } catch (...) { r = {}; r.cancelled = true; }
      { std::lock_guard<std::mutex> lock(done); result = std::move(r); }
      if (window) PostMessageW(window, MutateDone, ticket, 0);
    });
  }
  void finishGenerate() {
    if (worker.joinable()) worker.join();
    std::optional<mutate::Result> r; { std::lock_guard<std::mutex> lock(done); r.swap(result); }
    if (r) {
      mutation.accept(*r, [](const mutate::Candidate &c) -> mutate::Patch { return c; },
        [](const mutate::Candidate &c) { return c.morphBReason; });
      if (mutation.sheet.target == presets::mutatesheet::Target::MorphB && mutation.sheet.selected < 0 && mutation.auditioning())
        restoreOrigin();
    } else mutation.sheet.busy = false;
    changed();
  }
  void stopWorker() {
    ++generation; // invalidate completion messages already in the UI queue
    if (worker.joinable()) { cancel = true; worker.join(); }
    std::lock_guard<std::mutex> lock(done); result.reset(); mutation.sheet.busy = false;
  }
  // KEEP: INTO PATCH plays the candidate as the patch; INTO MORPH B keeps the source and writes
  // the candidate's differences into morph snapshot B, with the wheel driving A > B if MORPH
  // had no source yet. The save sheet opens next (EditorHost::saveMutation).
  bool keepCandidate(int tile) {
    const auto *c = mutation.candidate(tile); if (!c) return false;
    mutation.sheet.actionError.clear();
    if (mutation.sheet.target == presets::mutatesheet::Target::Patch) {
      if (apply(c->state, c->doc)) return true;
    } else {
      auto b = mutate::morphBTransfer(mutation.origin(), *c);
      if (b.conflict != mutate::BConflict::None) {
        mutation.sheet.actionError = mutate::bConflictText(b.conflict); return false;
      }
      if (apply(b.kept.state, b.kept.doc)) return true;
    }
    mutation.sheet.actionError = "COULD NOT APPLY"; return false;
  }
  bool decodeEntry(const presets::Entry &e, State &s, table::Document &doc) {
    if (presets::isLegacy(e)) { if (e.factoryIndex < 0 || e.factoryIndex >= factory::Count) return false; s = factory::presetState(e.factoryIndex); return true; }
    if (e.source == presets::Source::Factory) {
      if (e.factoryIndex < 0 || e.factoryIndex >= int(bank.size())) return false;
      auto &slice = bank[size_t(e.factoryIndex)]; return decodeDocument(slice.data, slice.size, s, doc);
    }
    std::ifstream in(host.absolute(e), std::ios::binary | std::ios::ate); if (!in) return false;
    auto size = in.tellg(); if (size < 8 || uint64_t(size) > table::MaxStateBytes) return false;
    std::vector<uint8_t> b(static_cast<size_t>(size)); in.seekg(0);
    return in.read(reinterpret_cast<char *>(b.data()), std::streamsize(b.size())) && decodeDocument(b.data(), b.size(), s, doc);
  }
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
    State s; table::Document doc; (void)path;
    if (!decodeEntry(e, s, doc) || !apply(s, doc)) return false;
    editor.presets.loaded(editor.owner->read(), e.meta.name);
    return true;
  }
};
} // namespace xs
