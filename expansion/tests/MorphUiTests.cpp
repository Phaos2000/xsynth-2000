// GPL-2.0-or-later. MORPH M1 editor interaction: EDIT mode writes snapshots
// (never host parameters), audition messages, Alt-drag, Alt+double-click,
// HOLD, TO A, chip/tabs, Esc and close. Drives the real Editor window.
#include "Editor.h"
#include "InitState.h"
#include "Layout.h"
#include "Morph.h"
#include "MorphUi.h"
#include "ArpUi.h"
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace xs;
static void check(bool ok, const char *m) { if(!ok) throw std::runtime_error(m); }
static LPARAM at(int x, int y) { return MAKELPARAM(x, y + 48); } // below-header coordinates
static Control knob(int id) { for(const auto &c : mainControls) if(c.id == id) return c; throw std::runtime_error("no knob"); }
int main() {
  try {
    State state = newInstanceState(); table::Document assets; std::vector<int> auditions, hostEdits; double position = -1;
    Editor editor(nullptr);
    editor.read = [&] { return state; };
    editor.readAssets = [&] { return assets; };
    uint64_t revision = 0; editor.readAssetsRevision = [&] { return revision; };
    editor.restoreDocument = [&](const State &s, const table::Document &d) { state = s; assets = d; ++revision; return true; };
    editor.begin = editor.end = [](int) {};
    editor.change = [&](int id, double v) { state[id] = v; hostEdits.push_back(id); };
    editor.readMorphPosition = [&] { return position; };
    editor.auditionMorph = [&](int p) { auditions.push_back(p); };
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"MorphUiTestHost"; RegisterClassW(&wc);
    HWND parent = CreateWindowW(wc.lpszClassName, L"t", WS_OVERLAPPEDWINDOW, 0, 0, NativeWidth + 40, NativeHeight + 60, nullptr, nullptr, wc.hInstance, nullptr);
    HWND w = editor.open(parent, NativeWidth, NativeHeight); check(w != nullptr, "editor opens");
    auto click = [&](Bounds b) { SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, at(b.x + b.w / 2, b.y + b.h / 2)); SendMessageW(w, WM_LBUTTONUP, 0, at(b.x + b.w / 2, b.y + b.h / 2)); };
    auto drag = [&](int id, int dy) { auto c = knob(id); int x = c.x + 15, y = c.y + 15;
      SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, at(x, y)); SendMessageW(w, WM_MOUSEMOVE, MK_LBUTTON, at(x, y - dy)); SendMessageW(w, WM_LBUTTONUP, 0, at(x, y - dy)); };
    auto held = [&](int point, int id, double &v) { if(!assets.morph) return false; auto i = assets.morph->overlays[point - 1].find(id); if(i < 0) return false; v = assets.morph->overlays[point - 1].entries[i].value; return true; };
    state[21] = .5; state[22] = .3; const double cutoff = state[21];
    // Chip opens the MORPH page; tabs switch back and forth.
    click(morphUi::Chip.x == 395 ? Bounds{morphUi::Chip.x, morphUi::Chip.y - 48, morphUi::Chip.w, morphUi::Chip.h} : Bounds{});
    check(editor.morphPage == 1, "chip opens the MORPH page");
    click(arpUi::tab(0)); check(editor.morphPage == 0, "MATRIX tab"); click(arpUi::tab(1)); check(editor.morphPage == 1, "MORPH tab");
    // EDIT B: a knob drag writes B only; the synth auditions B.
    click(morphUi::sub(1, 1)); check(editor.morphEdit == 1 && !auditions.empty() && auditions.back() == 1, "B enters EDIT and auditions B");
    hostEdits.clear(); drag(21, 30); double b = 0;
    check(held(1, 21, b) && std::abs(b - cutoff) > .1, "EDIT B: cutoff drag stored in B");
    check(state[21] == cutoff && hostEdits.empty(), "EDIT B: A (host parameter) untouched, no host edit");
    // Structure is never morphed: Voices edits in EDIT mode still reach the host.
    // DONE returns to A and the live source.
    click(morphUi::field(0, 2, 1)); check(editor.morphEdit == 0 && auditions.back() == -1, "DONE leaves EDIT, audition off");
    // Alt + drag without EDIT mode targets B.
    BYTE keys[256]{}; GetKeyboardState(keys); keys[VK_MENU] = 0x80; SetKeyboardState(keys);
    hostEdits.clear(); drag(22, 30); double r = 0;
    check(held(1, 22, r) && hostEdits.empty(), "Alt-drag sets the B target without a host edit");
    // Alt + double-click removes the knob from the snapshot.
    { auto c = knob(22); SendMessageW(w, WM_LBUTTONDBLCLK, MK_LBUTTON, at(c.x + 15, c.y + 15)); SendMessageW(w, WM_LBUTTONUP, 0, at(c.x + 15, c.y + 15)); }
    check(!held(1, 22, r) && held(1, 21, b), "Alt+double-click removes only that knob");
    keys[VK_MENU] = 0; SetKeyboardState(keys);
    // HOLD B auditions while pressed, releases on mouse up.
    auditions.clear(); auto hold = morphUi::sub(0, 4);
    SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, at(hold.x + 5, hold.y + 5)); check(auditions.size() == 1 && auditions[0] == morph::MaxPoints + 1, "HOLD B glides to B (impulse)");
    SendMessageW(w, WM_LBUTTONUP, 0, at(hold.x + 5, hold.y + 5)); check(auditions.size() == 2 && auditions[1] == -1, "HOLD B releases");
    // TO A: freeze the live position (here fully at B) into A.
    position = 1; hostEdits.clear(); click(morphUi::sub(3, 3));
    check(state[21] == b && hostEdits.size() == 1, "TO A writes the live value into A");
    // CLEAR in EDIT mode empties B; Esc leaves EDIT; close never leaves an audition behind.
    click(morphUi::sub(1, 1)); click(morphUi::sub(2, 3)); check(!assets.morph, "CLEAR empties B (no MRPH left)");
    drag(21, -20); check(held(1, 21, b), "EDIT B again");
    SendMessageW(w, WM_KEYDOWN, VK_ESCAPE, 0); check(editor.morphEdit == 0 && auditions.back() == -1, "Esc leaves EDIT");
    click(morphUi::sub(1, 1)); auditions.clear(); editor.close(); check(editor.morphEdit == 0 && auditions.size() == 1 && auditions[0] == -1, "close stops the audition");
    DestroyWindow(parent);
    std::cout << "PASS morph UI: EDIT writes snapshots only, Alt-drag/Alt+double-click, HOLD, TO A, CLEAR, Esc, close" << std::endl;
    return 0;
  } catch(const std::exception &e) { std::cerr << "FAIL " << e.what() << std::endl; return 1; }
}
