// GPL-2.0-or-later. Deterministic rendered controls; no image-generation
// assets.
#include "Editor.h"
#include "Version.h"
#include "TitleBitmap.h"
#include "Layout.h"
#include "DssiDialog.h"
#include "PresetBrowser.h"
#include "FactoryMenu.h"
#include "UiGeometry.h"
#include "ContextRegions.h"
#include "SelectorKind.h"
#include "FeatureControls.h"
#include "AmountInput.h"
#include "SourceMenu.h"
#include "DestinationMenu.h"
#include "RomMenu.h"
#include "WaveProgrammer.h"
#include "ParamText.h"
#include "NewInstanceDefaults.h"
#include "PresetEditorBridge.h"
#include "MorphUi.h"
#include "ArpPanel.h"
#include "ArpLaneEdit.h"
#include "ArpLaneDraw.h"
#include "ArpBrowserWin.h"
#include "PresetGdiPainter.h"
#include <commdlg.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <objidl.h>
#include <gdiplus.h>
#include <string>
#include <tuple>
#include <windowsx.h>
#include <shellapi.h>
namespace xs {
namespace {
HINSTANCE module() {
  HMODULE h{};
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                         GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&module), &h);
  return h;
}
struct Button {
  int x, y, id;
  const char *label;
};
constexpr Button buttons[] = {{ui::LoadPatch.x,ui::LoadPatch.y-48,-1,"BROWSE"},{ui::SavePatch.x,ui::SavePatch.y-48,-2,"SAVE"}};
using Color=theme::Color;
// Classic-law cutoffs are linear in Hz; edit them in octave space so each
// drag pixel/wheel step is the same musical distance across the whole range.
double cutoffKnob(const State&s,double start,double delta){
  if(s[CutoffLaw]>=.5)return start+delta;
  const double l=std::log(1100.);double u=start>1./1100?std::log(1100*start)/l:0;
  if(start<=1./1100&&delta<=0)return delta<0?0:start;
  u+=delta;return u<0?0:std::pow(1100.,u)/1100;
}
double cutoffToHzLaw(double n){return n>1./1100?std::clamp(std::log(1100*n)/std::log(1100.),0.,1.):0;}
double cutoffFromHzLaw(double u){return std::pow(1100.,std::clamp(u,0.,1.))/1100;}
Color mix(Color a, Color b, double t) {
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
std::vector<Color> ramp(Color a, Color b, int steps) {
  std::vector<Color> colors;
  for (int i = 0; i < steps; ++i) {
    auto c = mix(a, b, double(i) / (steps - 1));
    colors.push_back({std::round(c.r), std::round(c.g), std::round(c.b)});
  }
  return colors;
}
} // namespace
struct Editor::Impl {
  Editor *owner;
  HWND window{};
  std::unique_ptr<WaveProgrammer> programmer;
  HDC dc{};
  HBITMAP image{}, old{};
  uint32_t *pixels{};
  int width = NativeWidth, height = NativeHeight;
  double scale = 1;
  ULONG_PTR gdiplus{};
  int drag = -100, startY = 0, startX=0;
  bool draggingAmount=false;
  int amountAxis=0,pendingMatrixMenu=-1,pendingVcoTableMenu=-1;
  int pressedAction = 0;
  int pressedParam=-1,lastPressedParam=-1;
  bool swallowLeftRelease=false;
  double startValue = 0;
  State last{};
  std::array<uint8_t,MatrixSlots> renderedMatrixTargets{};
  factory::Browser presets;
  PresetBridge<Impl> bridge{*this}; // preset manager overlay (PresetEditorBridge.h)
  uint64_t lastBridgeRevision=0;
  std::string lastPresetLabel;
  std::wstring importedName;
  std::array<Control,36> routes=matrixControls();
  std::array<Control,std::size(mainControls)> controls=[] {std::array<Control,std::size(mainControls)> a{};std::copy(std::begin(mainControls),std::end(mainControls),a.begin());return a;}();
  int selectedLfo=0,wheelPitchId=-1,wheelPitchRemainder=0,wheelPitchDestination=-1;
  bool wheelPitchFine=false;
  void refreshControls(){for(size_t i=0;i<controls.size();++i){controls[i]=mainControls[i];int field=lfoField(controls[i].id);if(field>=0)controls[i].id=lfoParam(selectedLfo,field);else if(controls[i].id>=LfoFeaturesFirst&&controls[i].id<LfoFeaturesEnd)controls[i].id=lfoFeature(selectedLfo,(controls[i].id-LfoFeaturesFirst)%5);controls[i].id=features::filterId(controls[i].id,owner->selectedFilter);}}
  void selectLfo(int index){finishPointer();selectedLfo=index;refreshControls();background.clear();if(window)InvalidateRect(window,nullptr,FALSE);}
  int filterTab(int x,int y)const{for(int i=0;i<2;++i)if(vcoGrid::contains(vcfTabs::hit(i),x,y))return i;return -1;}
  void selectFilter(int index){finishPointer();owner->selectedFilter=index;refreshControls();background.clear();if(window)InvalidateRect(window,nullptr,FALSE);}
  double guiTempo=120,guiRate=48000;
  void updateClock(){guiTempo=owner->readTempo?owner->readTempo():120;guiRate=owner->readSampleRate?owner->readSampleRate():48000;if(!std::isfinite(guiTempo)||guiTempo<=0)guiTempo=120;if(!std::isfinite(guiRate)||guiRate<=0)guiRate=48000;}
  bool rateAllowed(const State&s,int division){return discrete(Eg2Sync,s[Eg2Sync])!=3||features::rateValid(s,division,guiTempo,guiRate,owner->lastEg2Cycle);}
  void featureSelect(const Control&c,int direction,bool wheel){
    auto s=shown();int id=c.id;updateClock();int count=id==Loop2?2:id==Eg2Sync?5:id==Eg2Rate?10:5;
    int current=id==Loop2?features::cycle(s,owner->lastEg2Cycle):id==Eg2Sync?features::loopMode(s):discrete(id,s[id]);int chosen=wheel?std::clamp(current+direction,0,count-1):(current+direction+count)%count;
    auto set=[&](int p,double n){owner->begin(p);edit(p,n);owner->end(p);};
    if(id==Eg2Rate&&!wheel){HMENU menu=CreatePopupMenu();for(int i=0;i<10;++i)AppendMenuA(menu,MF_STRING|(i==current?MF_CHECKED:0)|(rateAllowed(s,i)?0:MF_GRAYED),i+1,eg2::Rates[i]);POINT p{z(c.x),z(c.y+66)};ClientToScreen(window,&p);PopupScope modal(*this);UINT result=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,window,nullptr);DestroyMenu(menu);if(!result)return;chosen=int(result)-1;}
    if(id==Loop2){owner->lastEg2Cycle=chosen;if(s[Loop2]!=0)set(Loop2,(chosen+1)/2.);else {background.clear();InvalidateRect(window,nullptr,FALSE);}return;}
    if(id==Eg2Sync){if(!chosen)set(Loop2,0);else {set(Eg2Sync,(chosen-1)/3.);if(s[Loop2]==0)set(Loop2,(owner->lastEg2Cycle+1)/2.);}return;}
    if(id==Eg2Rate&&!rateAllowed(s,chosen))return;set(id,chosen/double(count-1));
  }
  void chooseLfoRun(int id,int choice){int l=lfoOwner(id);auto set=[&](int p,double v){owner->begin(p);edit(p,v);owner->end(p);};if(choice>=2&&choice<=5){set(lfoFeature(l,4),(choice-1)/4.);return;}set(lfoFeature(l,4),0);set(id,choice==6?1.:choice==0?0.:.5);}
  int lfoTab(int x,int y)const{for(int i=0;i<4;++i){auto b=lfoTabs::bounds(i);if(x>=b.x&&x<b.x+b.w&&y>=b.y&&y<b.y+b.h)return i;}return -1;}
  struct SectionCopy { std::array<double,13> values{}; int kind=0,count=0; } copied;
  uint32_t randomSeed=0x5068616f;
  HFONT font{}, header{}, presetFont{}, linkFont{};
  std::vector<uint32_t> background;
  bool dithering = true;
  bool aboutOpen = false;
  bool modalActive = false;
  const Control* hoveredRouteControl=nullptr;
  unsigned lastHighlightedRoutes=0;
  bool lastAboutOpen=false,lastProtect=false;
  static constexpr int ProtectX=942,ProtectY=114,ProtectW=38,ProtectH=18;
  int lastPressedAction=0;
  theme::Id themeId=theme::Id::Steel;
  std::wstring preferenceKey;
  bool themeOverride=false;
  void finishPointer(){
    arpCancel();
    if(drag>=0){int id=drag;drag=-100;if(!morphOwns(id))endManual(id);}
    morphAltPoint=0;flushMorph();
    draggingAmount=false;amountAxis=0;pendingMatrixMenu=-1;pendingVcoTableMenu=-1;pressedAction=0;pressedParam=-1;
    if(GetCapture()==window)ReleaseCapture();
    if(window)InvalidateRect(window,nullptr,FALSE);
  }
  struct PopupScope {
    Impl& ui;bool prior;
    explicit PopupScope(Impl& value):ui(value),prior(value.modalActive){ui.modalActive=true;ui.finishPointer();}
    ~PopupScope(){
      ui.finishPointer();
      // Consume already-queued tail events owned by the popup/dismissal click.
      // No timers: the next new click remains immediately actionable.
      if(ui.window&&IsWindow(ui.window)){
        MSG tail{};
        while(PeekMessageW(&tail,ui.window,WM_LBUTTONDOWN,WM_LBUTTONDBLCLK,PM_REMOVE)){}
        while(PeekMessageW(&tail,ui.window,WM_RBUTTONDOWN,WM_RBUTTONDBLCLK,PM_REMOVE)){}
      }
      ui.modalActive=prior;
      if(!prior&&ui.window&&IsWindow(ui.window)&&(GetAsyncKeyState(VK_LBUTTON)&0x8000)){
        ui.swallowLeftRelease=true;SetCapture(ui.window);
        if(GetCapture()!=ui.window)ui.swallowLeftRelease=false;
      }
    }
  };
  const theme::Style &style() const {return theme::style(themeId);}
  // Inverse of rounded, half-open painted ruler boundaries, including DPI ties.
  int unscaled(int value) const {return int(std::ceil((value+.5)/scale))-1;}
  static COLORREF ref(uint32_t rgb){return RGB((rgb>>16)&255,(rgb>>8)&255,rgb&255);}
  COLORREF ink(COLORREF steel) const {
    return ref(theme::rgb((uint32_t(GetRValue(steel))<<16)|(uint32_t(GetGValue(steel))<<8)|GetBValue(steel),themeId));
  }
  Color tone(Color steel) const {return theme::colour(steel,themeId);}
  void changeTheme(theme::Id id,bool persist) {
    if(!theme::valid(unsigned(id)))return;
    if(themeId!=id){themeId=id;if(programmer)programmer->refreshTheme();background.clear();if(window)InvalidateRect(window,nullptr,FALSE);}
    if(persist && !preferenceKey.empty() && !theme::save(preferenceKey.c_str(),id))
      MessageBoxW(window,L"The theme changed for this session, but Windows could not save the preference.",XSYNTH_WIDE(XSYNTH_PRODUCT_NAME),MB_OK|MB_ICONINFORMATION);
  }
  static constexpr wchar_t AboutUrl[] = L"https://phaos.neocities.org/";
  static constexpr wchar_t AboutEmail[] = L"phaos2000@pm.me";
  static constexpr wchar_t AboutMailto[] = L"mailto:phaos2000@pm.me";
  explicit Impl(Editor *e,const wchar_t *key) : owner(e),themeId(theme::load(key)),preferenceKey(key?key:L"") {
    Gdiplus::GdiplusStartupInput input;
    Gdiplus::GdiplusStartup(&gdiplus, &input, nullptr);
  }
  ~Impl() {
    release();
    Gdiplus::GdiplusShutdown(gdiplus);
  }
  void release() {
    if (dc) {
      SelectObject(dc, old);
      DeleteObject(image);
      DeleteDC(dc);
      dc = nullptr;
    }
    if (font)
      DeleteObject(font);
    if (header)
      DeleteObject(header);
    if (presetFont)
      DeleteObject(presetFont);
    if (linkFont)
      DeleteObject(linkFont);
    font = header = presetFont = linkFont = nullptr;
  }
  int z(double n) const { return int(std::round(n * scale)); }
  void prepare() {
    release();
    background.clear();
    scale = width / double(NativeWidth);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    dc = CreateCompatibleDC(nullptr);
    image =
        CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void **>(&pixels), nullptr, 0);
    old = HBITMAP(SelectObject(dc, image));
    font = CreateFontW(-z(10), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY,
                       DEFAULT_PITCH, L"Tahoma");
    header = CreateFontW(-z(10), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY,
                         DEFAULT_PITCH, L"Tahoma");
    presetFont = CreateFontW(-z(ui::PresetFontPixels), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            NONANTIALIASED_QUALITY, DEFAULT_PITCH, L"Tahoma");
    LOGFONTW linkStyle{};GetObjectW(font,sizeof(linkStyle),&linkStyle);
    linkStyle.lfUnderline=TRUE;linkFont=CreateFontIndirectW(&linkStyle);
  }
  void pixel(int x, int y, Color c) {
    if (x >= 0 && y >= 0 && x < width && y < height)
      pixels[y * width + x] = (uint32_t(std::clamp(c.r, 0., 255.)) << 16) |
                              (uint32_t(std::clamp(c.g, 0., 255.)) << 8) |
                              uint32_t(std::clamp(c.b, 0., 255.));
  }
  // Actual Floyd–Steinberg diffusion: right 7/16; below-left 3/16;
  // below 5/16; below-right 1/16. Error buffers are reset per material.
  template <class Shader>
  void material(double x, double y, double w, double h, const std::vector<Color> &palette, Shader shader) {
    GdiFlush();
    int l = z(x), t = z(y + 48), ww = z(w), hh = z(h);
    std::vector<Color> err(ww + 2), next(ww + 2);
    for (int row = 0; row < hh; ++row) {
      std::fill(next.begin(), next.end(), Color{});
      for (int col = 0; col < ww; ++col) {
        Color src;
        bool shade = true;
        bool visible = shader((col + .5) / scale, (row + .5) / scale, src, shade);
        if (!visible)
          continue;
        if (!dithering || !shade) {
          pixel(l + col, t + row, src);
          continue;
        }
        Color c{src.r + err[col + 1].r, src.g + err[col + 1].g, src.b + err[col + 1].b};
        // Quantize to this material's authored color ramp, rather than an
        // independent RGB cube that introduces unrelated colored speckles.
        Color q = palette.front();
        double nearest = 1.e30;
        for (const auto &candidate : palette) {
          double dr = c.r - candidate.r, dg = c.g - candidate.g, db = c.b - candidate.b;
          double distance = dr * dr + dg * dg + db * db;
          if (distance < nearest) {
            nearest = distance;
            q = candidate;
          }
        }
        pixel(l + col, t + row, q);
        Color diff{c.r - q.r, c.g - q.g, c.b - q.b};
        auto add = [&](Color &e, double n) {
          e.r += diff.r * n * style().ditherStrength;
          e.g += diff.g * n * style().ditherStrength;
          e.b += diff.b * n * style().ditherStrength;
        };
        add(err[col + 2], 7. / 16);
        add(next[col], 3. / 16);
        add(next[col + 1], 5. / 16);
        add(next[col + 2], 1. / 16);
      }
      err.swap(next);
    }
  }
  void gradient(double x, double y, double w, double h, Color a, Color b) {
    a=tone(a);b=tone(b);
    material(x, y, w, h, ramp(a, b, style().gradientSteps), [&](double, double yy, Color &c, bool &) {
      c = mix(a, b, yy / h);
      return true;
    });
  }
  void fill(int x, int y, int w, int h, COLORREF color) {
    RECT r{z(x), z(y + 48), z(x + w), z(y + h + 48)};
    auto brush = CreateSolidBrush(ink(color));
    FillRect(dc, &r, brush);
    DeleteObject(brush);
  }
  void line(double x, double y, double xx, double yy, COLORREF c, int thickness = 1) {
    auto pen = CreatePen(PS_SOLID, std::max(1, z(thickness)), ink(c));
    auto oldpen = SelectObject(dc, pen);
    MoveToEx(dc, z(x), z(y + 48), nullptr);
    LineTo(dc, z(xx), z(yy + 48));
    SelectObject(dc, oldpen);
    DeleteObject(pen);
  }
  void bevel(int x, int y, int w, int h, bool inset = false) {
    auto light = RGB(165, 195, 194), dark = RGB(15, 34, 38);
    if (inset)
      std::swap(light, dark);
    fill(x, y, w, 1, light);
    fill(x, y, 1, h, light);
    fill(x + w - 1, y, 1, h, dark);
    fill(x, y + h - 1, w, 1, dark);
  }
  void well(int x, int y, int w, int h) {
    fill(x, y, w, h, RGB(8, 45, 53));
    fill(x, y, w, 1, RGB(4, 18, 22));
    fill(x, y, 1, h, RGB(4, 18, 22));
    fill(x + w - 1, y, 1, h, RGB(50, 102, 115));
    fill(x, y + h - 1, w, 1, RGB(50, 102, 115));
  }
  void screw(int x, int y) {
    auto brush = CreateSolidBrush(ink(RGB(74, 115, 123)));
    auto pen = CreatePen(PS_SOLID, std::max(1, z(1)), ink(RGB(8, 27, 33)));
    auto oldBrush = SelectObject(dc, brush), oldPen = SelectObject(dc, pen);
    Ellipse(dc, z(x-faceGrid::ScrewRadius), z(y+48-faceGrid::ScrewRadius), z(x+faceGrid::ScrewRadius), z(y+48+faceGrid::ScrewRadius));
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
    line(x - 1, y - 2, x + 1, y - 2, RGB(172, 199, 195));
    line(x - 1, y + 1, x + 1, y - 1, RGB(12, 31, 36));
  }
  void text(int x, int y, int w, int h, const char *s, COLORREF c = RGB(226, 226, 212),
            bool bold = false) {
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, ink(c));
    auto f = SelectObject(dc, bold ? header : font);
    RECT r{z(x), z(y + 48), z(x + w), z(y + h + 48)};
    DrawTextA(dc, s, -1, &r, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SelectObject(dc, f);
  }
  void knob(int x, int y, int id, const char *label, const State &s, bool staticOnly = false, int valueWidth = 54) {
    if(id==oscParam(0,3)||id==oscParam(1,3))label="Position";
    double n = id==DistDrive?effectiveDrive(s)*.5:s[id];
    n=stepped(id,n);
    if (staticOnly) {
      const auto dark=tone({23,75,79}),light=tone({127,177,164}),mid=theme::unpack(style().knobMid);
      const auto rim=tone({8,24,29}),edgeDark=tone({10,34,42}),edgeLight=tone({50,99,109});
      const auto bevelLight=tone({188,199,194}),bevelDark=tone({23,43,46});
      auto shadeKnob=[&](double t){return themeId==theme::Id::Steel?mix(dark,light,t):
        t<.5?mix(dark,mid,t*2):mix(mid,light,(t-.5)*2);};
      auto palette=ramp(dark,light,style().knobSteps);
      if(themeId!=theme::Id::Steel)for(size_t i=0;i<palette.size();++i){auto c=shadeKnob(double(i)/(palette.size()-1));palette[i]={std::round(c.r),std::round(c.g),std::round(c.b)};}
      material(x - 3, y - 3, 36, 36, palette,
               [&](double xx, double yy, Color &c, bool &shade) {
                 double dx = xx - 18, dy = yy - 18, r = std::sqrt(dx * dx + dy * dy);
                 if (r > 18)
                   return false;
                 if (r > 17) {
                   c = rim;
                   shade = false;
                   return true;
                 }
                 if (r > 16) {
                   c = mix(edgeDark,edgeLight, std::clamp((dy + 17) / 34, 0., 1.));
                   shade = false;
                   return true;
                 }
                 if (r > 14) {
                   shade = false;
                   c = mix(bevelLight,bevelDark,
                           std::clamp((dy + .3 * dx + 16) / 32, 0., 1.));
                   return true;
                 }
                 double lighting = std::clamp(
                     .56 - dx / 65 - dy / 60 + .07 * std::exp(-std::pow((dy + 9) / 3, 2)), 0., 1.);
                 c = shadeKnob(lighting);
                 return true;
               });
      return;
    }
    double angle = (1.25 - n * 1.5) * Pi;
    line(x + 16 + 3 * std::cos(angle), y + 16 - 3 * std::sin(angle), x + 16 + 13 * std::cos(angle),
         y + 16 - 13 * std::sin(angle), RGB(22, 49, 51), 2);
    line(x + 15 + 3 * std::cos(angle), y + 15 - 3 * std::sin(angle), x + 15 + 13 * std::cos(angle),
         y + 15 - 13 * std::sin(angle), stepsFor(id) ? RGB(216, 119, 71) : RGB(239, 244, 224), 2);
    const Control geometry{id,x,y,40,label,ControlKind::Knob,valueWidth};
    const auto labelRect=labelBounds(geometry),valueRect=fieldBounds(geometry);
    text(labelRect.x,labelRect.y,labelRect.w,labelRect.h,label);
    const int valueX=valueRect.x,valueY=valueRect.y;
    well(valueX,valueY,valueRect.w,valueRect.h);
    char value[64]{}; valueText(id,s,value,sizeof value);
    text(valueX,valueY,valueWidth,moduleGrid::ValueHeight,value, RGB(127, 215, 216));
    if(modulated(s,id,renderedMatrixTargets)) {
      auto bounds=markerBounds(x,y,label);
      auto brush=CreateSolidBrush(ink(RGB(66,184,208)));FillRect(dc,&bounds,brush);DeleteObject(brush);
    }
  }
  RECT markerBounds(int x,int y,const char *label) {
    auto previous=SelectObject(dc,font);SIZE extent{};
    GetTextExtentPoint32A(dc,label,int(std::strlen(label)),&extent);SelectObject(dc,previous);
    int left=z(x+15)+int(std::ceil(extent.cx/2.))+z(3),top=z(y+48+39);
    return {left,top,left+std::max(1,z(3)),top+std::max(1,z(3))};
  }
  void hoverRoutes(POINT point) {
    const Control* hovered=nullptr;auto state=shown();auto targets=matrixTargetSnapshot();
    for(const auto &c:controls)if(c.kind==ControlKind::Knob) {
      if(&c!=hoveredRouteControl&&!modulated(state,effectiveId(c,state),targets))continue;
      auto bounds=markerBounds(c.x,c.y,c.label);InflateRect(&bounds,z(2),z(2));
      if(contains(bounds,point)){hovered=&c;break;}
    }
    if(hovered!=hoveredRouteControl){hoveredRouteControl=hovered;InvalidateRect(window,nullptr,FALSE);}
    if(hovered){TRACKMOUSEEVENT track{sizeof track,TME_LEAVE,window,0};TrackMouseEvent(&track);}
  }
  std::array<uint8_t,MatrixSlots> matrixTargetSnapshot()const{return owner->readAssets?owner->readAssets().matrixTargets:std::array<uint8_t,MatrixSlots>{};}
  int matrixRouteDestination(const State&s,int slot)const{return effectiveRouteDestination(routeDestination(s,slot),matrixTargetSnapshot()[slot]);}
  void valueText(int id,const State &s,char *out,size_t size) {
    if(id>=LfoFeaturesFirst&&id<LfoFeaturesEnd&&(id-LfoFeaturesFirst)%5<2&&s[lfoParam((id-LfoFeaturesFirst)/5,4)]>=.5){lfoTimeRatioText(s[id],out,size);return;}
    if(lfoBase(id)==LfoPhase){std::snprintf(out,size,"%s",LfoRunNames[lfoRunChoice(s,lfoOwner(id))]);return;}
    if(id==DistDrive){std::snprintf(out,size,"%.1f%%",effectiveDrive(s)*100);return;}
    if(id==Voices){std::snprintf(out,size,"%d",voiceCount(s));return;}
    if(id==Unison){int request=UnisonCounts[discrete(Unison,s[Unison])],limit=voiceCount(s);if(request>limit){std::snprintf(out,size,"%d (%d eff)",request,limit);return;}}
    if(morphBaseSource(id)){choiceText(morph::SourceNames,effectiveMorphSource(s,id),out,size);return;}
    if(matrixSource(id)){int slot=matrixSlot(id),source=effectiveSource(s,slot);
      if(!matrixSourceAllowed(matrixRouteDestination(s,slot),source))std::snprintf(out,size,"Inactive (%s)",sourceMenu::label(source));
      else std::snprintf(out,size,"%s",sourceMenu::label(source));return;}
    if(matrixDestination(id)){std::snprintf(out,size,"%s",Destinations[matrixRouteDestination(s,matrixSlot(id))]);return;}
    if(id>=ExtraLfoFirst&&id<NewMatrixFirst){State proxy=s;int l=(id-ExtraLfoFirst)/9+1;for(int f=0;f<9;++f)proxy[LfoBaseIds[f]]=s[lfoParam(l,f)];valueText(lfoBase(id),proxy,out,size);return;}
    if(id<24||id==VcfBCutoff){if(text::format(id,s[id],text::context(s),out,size)){
      // The 54 px knob field fits about 9 characters: keytracked cutoff uses a compact
      // "2.30k@A4" / "440@A4" form (the host text keeps the long "2.30 kHz @A4").
      if((id==21||id==VcfBCutoff)&&std::strstr(out," @A4")){double hz=std::atof(out)*(std::strstr(out,"kHz")?1000:1);
        if(hz>=10000)std::snprintf(out,size,"%.1fk@A4",hz/1000);else if(hz>=1000)std::snprintf(out,size,"%.2fk@A4",hz/1000);else std::snprintf(out,size,"%.0f@A4",hz);}
      return;}}
    // Keep fine depth edits visible without rounding the stored/automated value.
    if(id==5 || id==6 || id==13 || id==14 || id==19 || id==20) {
      std::snprintf(out,size,"%.1f%%",s[id]*100);return;
    }
    if(id==26 && s[LfoRandom]>0) { std::snprintf(out,size,"%s",s[LfoRandom]<.75?"S&H":"SMOOTH");return; }
    if(id==Keytrack || id==Velocity1 || id==Velocity2 || id==XDepth) {
      std::snprintf(out,size,"%.0f%%",s[id]*100);return;
    }
    if(id>=34) { extraText(id,s[id],out,size);return; }
    if(id>=24 && id<27) {
      const char *waves[]={"SINE","TRI","SAW UP","SAW DN","SQUARE","PULSE"};
      std::snprintf(out,size,"%s",waves[discrete(id,s[id])]);
    } else if(id==28)std::snprintf(out,size,"%s",s[id]<.5?"12 dB/oct":"24 dB/oct");
    else if(id>=27)std::snprintf(out,size,"%s",s[id]<.5?"OFF":"ON");
    else if(id==0 || id==2)std::snprintf(out,size,"%+.1f st",12*std::log2(physical(id,s[id])));
    else if(id==4)std::snprintf(out,size,"%.2f Hz",physical(id,s[id]));
    else if(id==8) { double c=physical(id,s[id]);std::snprintf(out,size,"%.0f ms",c>=1?0:-256000/(44100*std::log1p(-c))); }
    else if(id==9 || id==10 || id==12 || id==15 || id==16 || id==18)std::snprintf(out,size,"%.1f ms",-4605.17/(44100*std::log1p(-physical(id,s[id]))));
    else if(id==21)std::snprintf(out,size,"%.0f Hz",440*physical(id,s[id]));
    else std::snprintf(out,size,"%.0f%%",s[id]*100);
  }

  void drawVcos(const State&s){
    auto users=owner->readAssets?owner->readAssets():table::Document{};
    auto field=[&](int x,int y,int w,const char*label,bool button=false,bool selected=false,int param=-1){
      if(button){gradient(x,y,w,18,{139,153,150},{52,82,88});bevel(x,y,w,18,selected);}else well(x,y,w,18);
      int inset=3;bool pressed=param>=0&&pressedParam==param;
      int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,label,-1,nullptr,0);std::wstring unicode(count?count:1,L' ');if(count)MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,label,-1,unicode.data(),count);
      auto previous=SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,selected?ref(style().primaryText):ref(style().activePrimary));RECT outer{z(x),z(y+48),z(x+w),z(y+48+18)};RECT labelBounds=button?RECT{z(x+inset),z(y+48+(pressed?1:0)),z(x+w-inset),z(y+48+18+(pressed?1:0))}:selector::textRect(outer,scale);DrawTextW(dc,unicode.c_str(),-1,&labelBounds,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_END_ELLIPSIS);SelectObject(dc,previous);
      if(!button)selector::drawArrow(dc,outer,scale,ref(style().activePrimary),ink(RGB(50,102,115)));
    };
    for(int o=0;o<2;++o){int x=vcoGrid::left(o);int source=discrete(oscParam(o,0),s[oscParam(o,0)]);
      if(source)owner->lastTableSource[o]=source;
      const auto mode=vcoGrid::sourceMode(o);
      field(mode.x,mode.y,mode.w,source?"TBL":"OSC",true,source!=0,oscParam(o,0));
      if(!source){const char*waves[]={"SINE","TRI","SAW UP","SAW DN","SQUARE","PULSE"};field(vcoGrid::wave(o).x,vcoGrid::wave(o).y,vcoGrid::wave(o).w,waves[discrete(24+o,s[24+o])]);
        const char*labels[]={"RASTER","CLASSIC","CLEAN"};int selected=s[RasterFirst+o]>=.5?0:s[Engine1+o]>=.5?2:1;
        for(int k=0;k<3;++k)field(vcoGrid::renderer(o,k).x,vcoGrid::renderer(o,k).y,vcoGrid::renderer(o,k).w,labels[k],true,k==selected,k==selected?(k?Engine1+o:RasterFirst+o):-1);
      }else{
        field(vcoGrid::source(o).x,vcoGrid::source(o).y,vcoGrid::source(o).w,source==1?"ROM":"USER");char name[512]="MISSING";
        if(source==1){int id=discrete(oscParam(o,1),s[oscParam(o,1)]);for(const auto&t:table::factoryBank().tables)if(t.id==id)std::snprintf(name,sizeof name,"%s",t.name.data());}
        else{int slot=discrete(oscParam(o,2),s[oscParam(o,2)]);std::snprintf(name,sizeof name,"%s",users.slots[slot]?users.slots[slot]->name.c_str():"EMPTY");}
        // Full name is available in the popup and PGM; never shrink normal type.
        
        field(vcoGrid::table(o).x,vcoGrid::table(o).y,vcoGrid::table(o).w,name);field(vcoGrid::pgm(o).x,vcoGrid::pgm(o).y,vcoGrid::pgm(o).w,"PGM",true);
        const char*samples[]={"S:HOLD","S:LINEAR","S:BAND"};field(vcoGrid::sample(o).x,vcoGrid::sample(o).y,vcoGrid::sample(o).w,samples[discrete(oscParam(o,4),s[oscParam(o,4)])],true,false,oscParam(o,4));
        field(vcoGrid::frame(o).x,vcoGrid::frame(o).y,vcoGrid::frame(o).w,s[oscParam(o,5)]<.5?"F:STEP":"F:MORPH",true,false,oscParam(o,5));
      }
    }
  }
  int vcoTableAt(int x,int y)const{
    auto s=owner->read();for(int o=0;o<2;++o)if(s[oscParam(o,0)]!=0&&vcoGrid::contains(vcoGrid::table(o),x,y))return o;return -1;
  }
  bool deferVcoTableMenu(int x,int y){
    int o=vcoTableAt(x,y);if(o<0)return false;
    // The opening release belongs to the field, not to the popup's menu loop.
    pendingVcoTableMenu=o;SetCapture(window);return true;
  }
  bool vcoAction(int x,int y,int wheel,bool reverse=false){
    for(int o=0;o<2;++o){int left=vcoGrid::left(o);if(!vcoGrid::contains(vcoGrid::sourceMode(o),x,y)&&!vcoGrid::contains(vcoGrid::wave(o),x,y)&&!(y>=vcoGrid::Row2&&y<vcoGrid::Row2+vcoGrid::Height&&x>=left&&x<left+vcoGrid::Width))continue;
      auto s=shown();int source=discrete(oscParam(o,0),s[oscParam(o,0)]),relative=x-left;
      auto set=[&](int id,double n){owner->begin(id);edit(id,n);owner->end(id);};
      if(vcoGrid::contains(vcoGrid::sourceMode(o),x,y)){
        // Only a deliberate button click changes the analytic/table family.
        if(!wheel){if(source)owner->lastTableSource[o]=source;pressedParam=oscParam(o,0);SetCapture(window);set(oscParam(o,0),source?0:std::clamp(owner->lastTableSource[o],1,2)/2.);}
        return true;
      }
      auto menu=[&](const std::vector<std::string>&labels,int current,int px,int py){
        if(wheel)return std::clamp(current+wheel,0,int(labels.size())-1);
        HMENU list=CreatePopupMenu();for(size_t i=0;i<labels.size();++i){const auto&text=labels[i];int size=MultiByteToWideChar(CP_UTF8,0,text.c_str(),-1,nullptr,0);std::wstring unicode(size,L' ' );MultiByteToWideChar(CP_UTF8,0,text.c_str(),-1,unicode.data(),size);AppendMenuW(list,MF_STRING|(int(i)==current?MF_CHECKED:0),i+1,unicode.c_str());}
        POINT p{z(px),z(py+48)};ClientToScreen(window,&p);PopupScope modal(*this);int selected=int(TrackPopupMenu(list,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,window,nullptr))-1;DestroyMenu(list);return selected;
      };
      if(vcoGrid::contains(vcoGrid::wave(o),x,y)){
        if(!source){int next=menu({"SINE","TRI","SAW UP","SAW DN","SQUARE","PULSE"},discrete(24+o,s[24+o]),left,112);
          if(next>=0)set(24+o,next/5.);return true;
        }
        if(vcoGrid::contains(vcoGrid::source(o),x,y)){int next=menu({"ROM","USER"},source-1,left,112);if(next>=0){owner->lastTableSource[o]=next+1;set(oscParam(o,0),(next+1)/2.);}return true;}
        if(vcoGrid::contains(vcoGrid::pgm(o),x,y)){if(!wheel&&!reverse){if(!programmer)programmer=std::make_unique<WaveProgrammer>(*owner);programmer->open(window,o);}return true;}
        if(vcoGrid::contains(vcoGrid::table(o),x,y)){std::vector<std::string>labels;int current=0,id=oscParam(o,source==1?1:2);auto users=owner->readAssets?owner->readAssets():table::Document{};
          auto romOrder=romMenu::order(table::factoryBank());
          if(source==1){for(int index:romOrder){const auto&t=table::factoryBank().tables[index];if(t.id==discrete(id,s[id]))current=int(labels.size());labels.emplace_back(t.name.data());}}
          else{current=discrete(id,s[id]);for(int i=0;i<16;++i)labels.push_back(std::to_string(i+1)+" "+(users.slots[i]?users.slots[i]->name:"EMPTY"));}
          int next=-1;
          if(source==1&&!wheel){
            HMENU rootMenu=CreatePopupMenu();std::vector<std::string>folderNames;std::vector<HMENU>folders;
            for(size_t displayed=0;displayed<romOrder.size();++displayed){const auto&t=table::factoryBank().tables[romOrder[displayed]];
              std::string folder=romMenu::CategoryNames[romMenu::category(t)];
              auto found=std::find(folderNames.begin(),folderNames.end(),folder);size_t group=size_t(found-folderNames.begin());
              if(found==folderNames.end()){folderNames.push_back(folder);HMENU child=CreatePopupMenu();folders.push_back(child);std::string caption;for(char c:folder){caption+=c;if(c=='&')caption+='&';}AppendMenuA(rootMenu,MF_POPUP,UINT_PTR(child),caption.c_str());}
              AppendMenuA(folders[group],MF_STRING|(int(displayed)==current?MF_CHECKED:0),displayed+1,t.name.data());
            }
            POINT point{z(left+52),z(112+48)};ClientToScreen(window,&point);PopupScope modal(*this);
            next=int(TrackPopupMenu(rootMenu,TPM_RETURNCMD|TPM_NONOTIFY,point.x,point.y,0,window,nullptr))-1;DestroyMenu(rootMenu);
          }else next=menu(labels,current,left+52,112);
          if(next>=0)set(id,(source==1?table::factoryBank().tables[romOrder[next]].id:next)/double(source==1?65535:15));return true;
        }
      }else if(y>=vcoGrid::Row2){
        if(!source){int chosen=relative/49;if(chosen>2)chosen=2;int current=s[RasterFirst+o]>=.5?0:s[Engine1+o]>=.5?2:1;if(wheel)chosen=std::clamp(current+wheel,0,2);else if(reverse)chosen=(current+2)%3;if(!wheel){pressedParam=chosen?Engine1+o:RasterFirst+o;SetCapture(window);}set(RasterFirst+o,chosen==0?1:0);if(chosen)set(Engine1+o,chosen==2?1:0);return true;}
        if(relative<68||relative>=78){int id=oscParam(o,relative<68?4:5),count=stepsFor(id)+1;int current=discrete(id,s[id]);int next=wheel?std::clamp(current+wheel,0,count-1):(current+(reverse?count-1:1))%count;if(!wheel){pressedParam=id;SetCapture(window);}set(id,next/double(count-1));return true;}
      }
      return true;
    }return false;
  }
  void selector(const Control &c,const State &s) {
    const auto labelRect=labelBounds(c),field=fieldBounds(c);
    text(labelRect.x,labelRect.y,labelRect.w,labelRect.h,c.label);
    bool dropdown=isDropdown(c,s),pressed=pressedParam==c.id;
    if(dropdown)well(field.x,field.y,field.w,field.h);
    else {
      // Match the existing half-open field edges at fractional DPI, too.
      gradient(field.x,field.y,(z(field.x+field.w)-z(field.x))/scale,
               (z(field.y+48+field.h)-z(field.y+48))/scale,{139,153,150},{52,82,88});
      bevel(field.x,field.y,field.w,field.h,pressed);
    }
    char value[96]{};int id=effectiveId(c,s);
    if(id==Loop2)std::snprintf(value,sizeof value,"%s",features::cycle(s,owner->lastEg2Cycle)?"A-D-R":"A-D");
    else if(id==Eg2Sync)choiceText("OFF|FREE|RETRIG|FIT|LIMIT",features::loopMode(s),value,sizeof value);
    else if(id==28||id==VcfBSlope)std::snprintf(value,sizeof value,"%ddB",s[id]>=.5?24:12);
    else {valueText(id,s,value,sizeof value);if(id==Eg2Rate&&!rateAllowed(s,discrete(id,s[id])))strcat_s(value,"!");}
    if(lfoBase(id)==LfoClock)std::snprintf(value,sizeof value,"%s",discrete(id,s[id])?"SYNC":"HZ");
    else if(lfoBase(id)==LfoPolarity)std::snprintf(value,sizeof value,"%s",discrete(id,s[id])?"UNI":"BI");
    else if(lfoBase(id)==LfoPhase){static constexpr const char*runLabels[]={"FREE","RETRIG","1X","2X","4X","8X","HOST"};std::snprintf(value,sizeof value,"%s",runLabels[lfoRunChoice(s,lfoOwner(id))]);}
    const bool lfoModeButton=lfoLayout::mode(id);
    if(dropdown&&!lfoModeButton){RECT outer{z(field.x),z(field.y+48),z(field.x+field.w),z(field.y+48+field.h)};auto label=selector::textRect(outer,scale);SetTextColor(dc,ink(RGB(127,215,216)));SetBkMode(dc,TRANSPARENT);auto previous=SelectObject(dc,font);DrawTextA(dc,value,-1,&label,DT_CENTER|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(dc,previous);selector::drawArrow(dc,outer,scale,ink(RGB(127,215,216)),ink(RGB(50,102,115)));}
    else if(lfoModeButton){gradient(field.x,field.y,field.w,field.h,{139,153,150},{52,82,88});bevel(field.x,field.y,field.w,field.h,pressed);text(field.x+3,field.y+2+(pressed?1:0),field.w-6,field.h-4,value,RGB(127,215,216));}
    else {int padding=c.w<90?3:moduleGrid::SelectorTextInset;text(c.x+padding,c.y+2+(pressed?1:0),c.w-2*padding,moduleGrid::SelectorHeight-4,value,RGB(127,215,216));}
  }
  void toggle(const Control &c,const State &s) {
    bool on=s[c.id]>=.5;
    gradient(c.x,c.y,c.w,22,{139,153,150},{52,82,88});
    bevel(c.x,c.y,c.w,22,on||pressedParam==c.id);
    gradient(c.x+3,c.y+3,c.w-6,16,on?Color{66,184,208}:Color{48,80,87},
             on?Color{41,138,153}:Color{18,43,51});
    bevel(c.x+3,c.y+3,c.w-6,16,true);
    text(c.x+3,c.y+4+(pressedParam==c.id?1:0),c.w-6,14,on?"ON":"OFF",on?RGB(8,45,53):RGB(226,226,212));
    const auto labelRect=labelBounds(c);
    text(labelRect.x,labelRect.y,labelRect.w,labelRect.h,c.label);
  }
  void amount(const Control &c,const State &s) {
    // Opaque pale readout; its lower six pixels alone carry the bipolar fill.
    fill(c.x,c.y,c.w,faceGrid::AmountHeight,RGB(245,245,235));bevel(c.x,c.y,c.w,faceGrid::AmountHeight,true);
    int destination=matrixRouteDestination(s,matrixSlot(c.id));
    char value[32]{};
    double pitchRange=amountInput::semitoneRange(destination);bool octaves=destination==8 || lfoTargetBase(destination)==10 || destination==44;
    std::snprintf(value,sizeof value,pitchRange?"%+.2f st":octaves?"%+.2f oct":"%+.1f%%",(s[c.id]*2-1)*(pitchRange?pitchRange:octaves?4:100));
    text(c.x+2,c.y+1,c.w-4,14,value,RGB(0,0,0));
    int center=c.x+c.w/2,endpoint=c.x+5+int(std::round(s[c.id]*(c.w-10)));
    if(endpoint!=center)fill(std::min(center,endpoint),c.y+14,std::abs(endpoint-center),3,ref(style().activePrimary));
    line(center,c.y+14,center,c.y+17,RGB(0,0,0));
  }
  const Control *controlAt(int x,int y) const {
    for(const auto &c:controls) {
      if(c.id==24||c.id==25||c.id==Engine1||c.id==Engine2)continue;
      if(c.kind==ControlKind::Selector || c.kind==ControlKind::Toggle) { if(x>=c.x && x<c.x+c.w && y>=c.y && y<c.y+(c.kind==ControlKind::Toggle?22:18))return &c; }
      else if(x>=c.x-5 && x<c.x+40 && y>=c.y-5 && y<c.y+63)return &c;
    }
    auto inside=[&](const Control&c){return x>=c.x && x<c.x+c.w && y>=c.y && y<c.y+(c.kind==ControlKind::Amount?faceGrid::AmountHeight:18);};
    if(owner->morphPage==1){for(const auto &c:morphControls)if(morphShows(c)&&inside(c))return &c;}
    else if(owner->morphPage==0)for(const auto &c:routes)if(inside(c))return &c;
    return nullptr;
  }
  int lfoShapeIndex(int id,const State &state) const {
    int lfo=id>=ExtraLfoFirst&&id<NewMatrixFirst?(id-ExtraLfoFirst)/9+1:0;
    int randomId=lfoParam(lfo,7);
    return state[randomId]>0?5+discrete(randomId,state[randomId]):discrete(id,state[id]);
  }
  void chooseLfoShape(int id,int chosen) {
    int lfo=id>=ExtraLfoFirst&&id<NewMatrixFirst?(id-ExtraLfoFirst)/9+1:0;
    auto change=[&](int p,double value){owner->begin(p);edit(p,value);owner->end(p);};
    change(lfoParam(lfo,7),chosen>=6?(chosen-5)/2.:0);
    if(chosen<6)change(lfoParam(lfo,3),chosen/5.);
  }
  void chooseVoices(int chosen){
    auto change=[&](int id,double n){owner->begin(id);edit(id,n);owner->end(id);};
    // 32 is the maximum (old 64 entry retired); always edit the base selector.
    change(Voices,chosen/5.);if(shown()[VoicesExtension]!=0)change(VoicesExtension,0);
  }
  void select(const Control &c,int direction=1) {
    if(features::isFeatureSelector(c.id)){featureSelect(c,direction,false);return;}
    auto state=shown();int id=effectiveId(c,state),slot=matrixSlot(id);
    if(lfoBase(id)==LfoPhase){HMENU menu=CreatePopupMenu();int current=lfoRunChoice(state,lfoOwner(id));for(int i=0;i<7;++i)AppendMenuA(menu,MF_STRING|(i==current?MF_CHECKED:0),i+1,LfoRunNames[i]);POINT p{z(c.x),z(c.y+66)};ClientToScreen(window,&p);PopupScope modal(*this);int result=int(TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,window,nullptr));DestroyMenu(menu);if(result)chooseLfoRun(id,result-1);return;}
    bool destination=matrixDestination(id),source=matrixSource(id),wave=lfoBase(id)==26;
    int lfo=id>=ExtraLfoFirst&&id<NewMatrixFirst?(id-ExtraLfoFirst)/9+1:0;
    int randomId=lfoParam(lfo,7),waveId=lfoParam(lfo,3);
    int count=selectorCount(c,state),current=id==Voices?voiceChoice(state):destination?matrixRouteDestination(state,slot):source?sourceMenu::position(effectiveSource(state,slot)):morphBaseSource(id)?effectiveMorphSource(state,id):wave?lfoShapeIndex(id,state):discrete(id,state[id]);
    int chosen=destination?destinationMenu::step(current,direction,true):(current+direction+count)%count;
    if(isDropdown(c,state)){
      HMENU menu=destination?destinationMenu::createMenu(current):CreatePopupMenu();
      const int sourceTarget=source?matrixRouteDestination(state,slot):0;
      for(int i=0;!destination&&i<count;++i){char label[96]{};
        if(source)std::snprintf(label,sizeof label,"%s",sourceMenu::label(sourceMenu::identity(i)));
        else if(morphBaseSource(id))choiceText(morph::SourceNames,i,label,sizeof label);
        else if(destination)std::snprintf(label,sizeof label,"%s",Destinations[i]);
        else {auto candidate=state;if(wave){candidate[randomId]=i>=6?(i-5)/2.:0;if(i<6)candidate[waveId]=i/5.;}else candidate[id]=double(i)/(count-1);valueText(id,candidate,label,sizeof label);}
        AppendMenuA(menu,MF_STRING|(i==current?MF_CHECKED:0)|(source&&!matrixSourceAllowed(sourceTarget,sourceMenu::identity(i))?MF_GRAYED:0),i+1,label);
      }
      POINT point{z(c.x),z(c.y+48+18)};ClientToScreen(window,&point);PopupScope modal(*this);
      UINT result=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,point.x,point.y,0,window,nullptr);DestroyMenu(menu);if(!result)return;
      if(destination&&result==destinationMenu::OffCommand){
        // Disconnect through the existing OFF source representation. Preserve
        // the last target/amount for re-enabling; no new saved destination ID.
        writeSource([&](int p,double v){owner->begin(p);edit(p,v);owner->end(p);},slot,0);return;
      }
      chosen=int(result)-1;
    }
    auto change=[&](int p,double value){owner->begin(p);edit(p,value);owner->end(p);};
    if(id==Voices)chooseVoices(chosen);
    else if(wave)chooseLfoShape(id,chosen);
    else if(morphBaseSource(id)){writeMorphSource(change,id,chosen);}
    else if(source){int identity=sourceMenu::identity(chosen);if(matrixSourceAllowed(matrixRouteDestination(state,slot),identity))writeSource([&](int p,double v){change(p,v);},slot,identity);}
    else if(destination){
      wheelPitchId=-1;wheelPitchDestination=-1;wheelPitchRemainder=0;
      if(documentMatrixTarget(chosen)){if(owner->setMatrixDestination)owner->setMatrixDestination(slot,chosen);return;}
      {int was=matrixRouteDestination(state,slot);if(documentMatrixTarget(was)&&owner->setMatrixDestination&&!owner->setMatrixDestination(slot,0))return;}
      change(LfoTargetFirst+slot,lfoTargetIndex(chosen)/3.);chosen=lfoTargetBase(chosen);
      change(SustainRouteFirst+slot,chosen>=46?(chosen-45)/2.:0.);if(chosen>=46)return;
      change(BFilterRouteFirst+slot,chosen>=44?(chosen-43)/2.:0.);if(chosen>=44)return;
      change(PositionRouteFirst+slot,chosen>=42?(chosen-41)/2.:0.);if(chosen>=42)return;
      if(slot>=6){change(id,chosen/41.);return;}
      change(DetuneRouteFirst+slot,chosen==EstablishedDestinationCount?1.:0.);if(chosen==EstablishedDestinationCount)return;
      if(chosen<LegacyDestinationCount){change(ExpandedDestinationFirst+slot,0.);change(id,chosen/double(LegacyDestinationCount-1));}
      else change(ExpandedDestinationFirst+slot,(chosen+1)/double(EstablishedDestinationCount));
    }else change(id,double(chosen)/(count-1));
  }
  int titleScale() const { return std::max(1, int(std::floor(scale))); }
  // Center the visible bitmap in the 48-unit header; match its left inset.
  // An odd pixel remainder stays below the logo (at most one pixel difference).
  int titleInset() const { return std::max(0, (z(48) - title::Height * titleScale()) / 2); }
  int titleBaseline() const { return titleInset() + title::Height * titleScale(); }
  int versionCenter() const { return titleInset() + title::Width * titleScale() + z(25); }
  RECT logoBounds() const {
    return {titleInset(), titleInset(), titleInset() + title::Width * titleScale(),
            titleBaseline()};
  }
  RECT aboutBounds() const { return {z(278), z(100), z(714), z(516)}; }
  RECT themeBounds() const {auto b=ui::ThemeButton;return {z(b.x),z(b.y),z(b.x+b.w),z(b.y+b.h)};}
  RECT aboutLinkBounds(const wchar_t *label,int y) {
    auto previous = SelectObject(dc, linkFont);
    SIZE size{};
    GetTextExtentPoint32W(dc, label, int(std::wcslen(label)), &size);
    SelectObject(dc, previous);
    return {(width - size.cx) / 2, z(y), (width + size.cx + 1) / 2, z(y+16)};
  }
  static bool contains(RECT r, POINT p) { return PtInRect(&r, p) != FALSE; }
  void bitmapTitle(int left, int top, int step, bool shadow = false) {
    // Native source pixels only. Integer replication keeps every edge, shade,
    // highlight and cell advance intact, even at fractional host DPI factors.
    GdiFlush();
    // One native pixel of hard underside/right-edge shadow, clipped to the
    // original title footprint. Padding and every opaque source pixel survive.
    // No filtering, alpha blur, resampling or change to the authored bitmap.
    if(shadow)for(int y=0;y<title::Height-1;++y)
      for(int x=0;x<title::Width-1;++x) {
        if(!(title::Pixels[y*title::Width+x]>>24))continue;
        for(int dy=0;dy<step;++dy)for(int dx=0;dx<step;++dx) {
          int xx=left+(x+1)*step+dx,yy=top+(y+1)*step+dy;
          if(xx>=0 && xx<width && yy>=0 && yy<height)pixels[yy*width+xx]=theme::rgb(0x09191e,themeId);
        }
      }
    for (int y = 0; y < title::Height; ++y)
      for (int x = 0; x < title::Width; ++x) {
        const auto color = title::Pixels[y * title::Width + x];
        if (!(color >> 24)) continue;
        for (int dy = 0; dy < step; ++dy)
          for (int dx = 0; dx < step; ++dx) {
            const int xx = left + x * step + dx, yy = top + y * step + dy;
            if (xx >= 0 && xx < width && yy >= 0 && yy < height)
              pixels[yy * width + xx] = theme::title(color & 0xffffff,themeId);
          }
      }
  }
  void logo() { bitmapTitle(titleInset(), titleInset(), titleScale(), true); }
  void headerMaterial(double x,double y,double w,double h,bool contained=false) {
    gradient(x,y,w,h,{27,79,91},{7,34,42});
    if(contained){RECT top{z(x),z(y+48),z(x+w),z(y+48)+std::max(1,z(1))},bottom{z(x),z(y+48+h)-std::max(1,z(1)),z(x+w),z(y+48+h)};auto brush=CreateSolidBrush(ink(RGB(9,29,35)));FillRect(dc,&top,brush);DeleteObject(brush);brush=CreateSolidBrush(ink(RGB(73,126,137)));FillRect(dc,&bottom,brush);DeleteObject(brush);return;}
    line(x,y,x+w,y,RGB(9,29,35));
    line(x,y+h,x+w,y+h,RGB(73,126,137));
  }
  void headerMaterialPixels(Bounds b) {
    headerMaterial(b.x/scale,b.y/scale-48,b.w/scale,b.h/scale,true);
    // About-only raised plaque: crisp light upper/left and dark lower/right.
    const int depth=std::max(1,z(1));
    auto edge=[&](RECT r,COLORREF c){auto brush=CreateSolidBrush(ink(c));FillRect(dc,&r,brush);DeleteObject(brush);};
    edge({b.x,b.y,b.x+b.w,b.y+depth},RGB(131,169,171));
    edge({b.x,b.y+depth,b.x+depth,b.y+b.h},RGB(91,132,141));
    edge({b.x,b.y+b.h-depth,b.x+b.w,b.y+b.h},RGB(9,24,29));
    edge({b.x+b.w-depth,b.y,b.x+b.w,b.y+b.h},RGB(19,42,48));
  }
  void themeButton() {
    const auto b=ui::ThemeButton;const bool pressed=pressedAction==-3;
    gradient(b.x,b.y-48,b.w,b.h,{139,153,150},{52,82,88});bevel(b.x,b.y-48,b.w,b.h,pressed);
    std::string label=std::string("THEME: ")+theme::Names[unsigned(themeId)];
    text(b.x,b.y-44+(pressed?1:0),b.w,16,label.c_str());
  }
  void aboutText(int y, const wchar_t *value, COLORREF color = RGB(226, 226, 212),bool link=false) {
    auto previous = SelectObject(dc, link?linkFont:font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, ink(color));
    SIZE extent{};
    GetTextExtentPoint32W(dc, value, int(std::wcslen(value)), &extent);
    // One physical center axis for every line, measured with its actual font.
    const int x=(width-extent.cx)/2;
    TextOutW(dc,x,z(y)+(z(y+16)-z(y)-extent.cy)/2,value,int(std::wcslen(value)));
    SelectObject(dc, previous);
  }
  void aboutPanel() {
    // A stepped steel rim raises the face above the surrounding modules.
    // Keep every edge inside the existing panel bounds, with no blurred shadow.
    fill(278, 52, 436, 416, RGB(9, 25, 30));
    const COLORREF light[] = {RGB(195, 218, 211), RGB(131, 169, 171),
                              RGB(91, 132, 141), RGB(64, 108, 120)};
    const COLORREF dark[] = {RGB(9, 24, 29), RGB(19, 42, 48),
                             RGB(31, 65, 74), RGB(42, 85, 95)};
    for (int i = 1; i <= 4; ++i) {
      fill(278 + i, 52 + i, 436 - 2 * i, 1, light[i - 1]);
      fill(278 + i, 52 + i, 1, 416 - 2 * i, light[i - 1]);
      fill(713 - i, 52 + i, 1, 416 - 2 * i, dark[i - 1]);
      fill(278 + i, 467 - i, 436 - 2 * i, 1, dark[i - 1]);
    }
    gradient(283, 57, 426, 406, {49, 83, 91}, {23, 58, 67});
    for (int x : {286, 706})
      for (int y : {62, 458})
        screw(x, y);
    const auto plaque=ui::plaque(width,scale),art=ui::aboutLogo(width,scale);
    // Invert only the coordinate transform; bitmap replication remains integer.
    headerMaterialPixels(plaque);
    bitmapTitle(art.x,art.y,titleScale(),true);
    for(int line=0;line<3;++line)aboutText(ui::ProtectNoteY[line],ui::ProtectNote[line]);
    aboutText(ui::CreditY[0], L"Version " XSYNTH_WIDE(XSYNTH_VERSION));
    aboutText(ui::CreditY[1], L"Developed by Phaos", RGB(127, 215, 216));
    aboutText(ui::CreditY[2], AboutUrl, RGB(66, 184, 208),true);
    aboutText(ui::AboutEmailY, AboutEmail, RGB(66, 184, 208),true);
    aboutText(ui::CreditY[3], L"2026");
    aboutText(ui::CreditY[4], L"Originally based on Xsynth 1.0.2");
    aboutText(ui::CreditY[5], L"by Steve J. Brookes, 1999");
    aboutText(ui::CreditY[6], L"Original Xsynth code");
    aboutText(ui::CreditY[7], L"Copyright \u00a9 1999 S. J. Brookes");
    aboutText(ui::CreditY[8], L"Xsynth 2000 developed by Phaos");
    aboutText(ui::CreditY[9], L"as a substantial expansion of Xsynth 1.0.2");
    aboutText(ui::CreditY[10], L"Windows VST3 implementation and GUI");
    aboutText(ui::CreditY[11], L"Copyright \u00a9 2026 Phaos");
    aboutText(ui::CreditY[12], L"Based on the GPL-licensed Xsynth source.");
    themeButton();
    const auto divider=ui::ProtectDivider;
    line(divider.x,divider.y-48,divider.x+divider.w,divider.y-48,RGB(9,29,35));
    line(divider.x,divider.y-47,divider.x+divider.w,divider.y-47,RGB(73,126,137));
  }
  void headerButtons(bool pressed) {
    for(const auto &b:buttons) {
      gradient(b.x,b.y,104,24,{139,153,150},{52,82,88});bevel(b.x,b.y,104,24,pressed && pressedAction==b.id);
      text(b.x,b.y+4,104,16,b.label);
    }
  }
  void presetStrip(const std::string& label) {
    auto button=[&](Bounds b,bool previous){
      gradient(b.x,b.y-48,b.w,b.h,{139,153,150},{52,82,88});bevel(b.x,b.y-48,b.w,b.h);
      int center=b.x+b.w/2,yy=b.y-48+b.h/2;
      for(int row=-4;row<=4;++row){int length=5-std::abs(row);int x=previous?center+2-length:center-2;line(x,yy+row,x+length,yy+row,RGB(226,226,212));}
    };
    button(ui::PresetPrevious,true);button(ui::PresetNext,false);
    const auto b=ui::PresetField;well(b.x,b.y-48,b.w,b.h);
    auto oldFont=SelectObject(dc,presetFont);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,ref(style().readoutText));
    RECT rect{z(b.x+ui::PresetTextLeft),z(b.y+3),z(b.x+b.w-ui::PresetTextRight),z(b.y+b.h-3)};
    auto displayed=dssi::wide(label);
    DrawTextW(dc,displayed.c_str(),-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(dc,oldFont);
    selector::drawArrow(dc,RECT{z(b.x),z(b.y),z(b.x+b.w),z(b.y+b.h)},scale,ref(style().readoutText),ink(RGB(50,102,115)));
  }
  void factoryPreset(int index) {
    if(index!=factory::Init&&(index<0||index>=factory::Count))return;
    if(applyPatch(index==factory::Init?factory::initState():factory::presetState(index)))presets.select(index);
    importedName=index==factory::Init?L"INIT":dssi::wide(factory::Presets[index].name);
    for(auto& c:importedName)if(c<32||wcschr(L"<>:\"/\\|?*",c))c=L'_';
    InvalidateRect(window,nullptr,FALSE);
  }
  void presetMenu() {
    PopupScope modal(*this);
    HMENU menu=factory::createMenu(presets.current());
    POINT point{z(ui::PresetField.x),z(ui::PresetField.y+ui::PresetField.h)};ClientToScreen(window,&point);
    UINT chosen=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,point.x,point.y,0,window,nullptr);DestroyMenu(menu);
    if(chosen==factory::InitCommand)factoryPreset(factory::Init);
    else if(chosen>=1000&&chosen<1000+factory::Count)factoryPreset(int(chosen)-1000);
  }
  void headerStrip() {
    gradient(2, -46, NativeWidth-4, 44, {73, 108, 116}, {13, 47, 57});
    bevel(2, -46, NativeWidth-4, 44);
    headerButtons(false);
    logo();
    auto previousFont = SelectObject(dc, font);
    auto previousAlignment = SetTextAlign(dc, TA_CENTER | TA_BASELINE);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, themeId==theme::Id::Steel?RGB(226,226,212):ref(style().headerText));
    // The user requested the original visible version, separately from port metadata.
    TextOutA(dc, versionCenter(), titleBaseline(), XSYNTH_VERSION_LABEL, int(sizeof(XSYNTH_VERSION_LABEL)-1));
    SetTextAlign(dc, previousAlignment);
    SelectObject(dc, previousFont);
  }
  // ------------------------------------------------------------ MORPH (M1)
  // Snapshot editing, ring overlays, header chip, tabs and the MORPH page
  // (docs/MORPH-MODULATOR-DESIGN.md sections 4, 5, 9). Snapshot edits travel through
  // restoreDocument (MRPH sub-chunk), never as host parameter edits. The GUI
  // computes every shown value from one position read from the processor.
  morph::Set pendingMorph{};bool morphPending=false;ULONGLONG lastMorphStore=0;
  morph::Plan morphPlan{};
  int morphScroll=0,morphPressed=0,morphHold=-1,morphAltPoint=0;bool morphLatch=false;
  const std::array<Control,10> morphControls=morphUi::controls();
  bool morphShows(const Control&c) const {return (c.id!=MorphYSource&&c.id!=MorphYPosition)||morph::vector(owner->read()[MorphSnapshots]);}
  using MorphKey=std::tuple<double,uint64_t,int,int,int,int,int,bool,bool,double>;
  MorphKey lastMorphKey{-1.,0,0,0,0,0,0,false,false,-1.};
  morphUi::Colours morphColours() const {return morphUi::colours(themeId);}
  morph::Set morphSet() const {
    if(morphPending)return pendingMorph;
    auto doc=owner->readAssets?owner->readAssets():table::Document{};
    return doc.morph?*doc.morph:morph::Set{};
  }
  double morphPosition() const {
    double p=owner->readMorphPosition?owner->readMorphPosition():0;
    return std::isfinite(p)?std::clamp(p,0.,1.):0;
  }
  double morphPositionY() const {
    double p=owner->readMorphY?owner->readMorphY():0;
    return std::isfinite(p)?std::clamp(p,0.,1.):0;
  }
  MorphKey morphKey() const {
    return {morphPosition(),owner->readAssetsRevision?owner->readAssetsRevision():0,owner->morphEdit,owner->morphPage,morphScroll,morphPressed,morphHold,morphLatch,morphPending,morphPositionY()};
  }
  int morphBuild(const State&a){auto set=morphSet();morphPlan.build(set,morph::points(a[MorphSnapshots]),a.data(),morph::vector(a[MorphSnapshots]));return morphPlan.pointCount;}
  bool morphActive() const {return morphPlan.rows>0;}
  State morphLive(const State&a,double position,double y=0) const {
    const int c=int(std::round(a[MorphCurve]*3));State out=a;const double p=morph::curve(c,position),q=morph::curve(c,y);const int policy=int(std::round(a[MorphSwitch]*2));
    for(int r=0;r<morphPlan.rows;++r)out[morphPlan.id[r]]=morphPlan.value2(r,p,q,p,q,policy);
    return out;
  }
  // What the panel edits: A normally, the selected snapshot (with inheritance) in EDIT mode.
  State shown(){
    auto s=owner->read();
    if(owner->morphEdit>0){
      morphBuild(s);if(owner->morphEdit>=morphPlan.pointCount){exitMorphEdit();return s;}
      for(int r=0;r<morphPlan.rows;++r)s[morphPlan.id[r]]=morphPlan.value[r][owner->morphEdit];
    }
    return s;
  }
  int morphTarget() const {return owner->morphEdit>0?owner->morphEdit:morphAltPoint;}
  bool morphOwns(int id) const {return morphTarget()>0&&morph::kind(id)!=morph::Kind::Excluded;}
  bool morphEditValue(int id,double value){
    if(!morphOwns(id))return false;
    auto s=morphSet();if(!s.overlays[morphTarget()-1].put(id,value))return false;
    storeMorph(s);return true;
  }
  void storeMorph(const morph::Set&s){
    pendingMorph=s;morphPending=true;
    if(GetTickCount64()-lastMorphStore>=50)flushMorph();
    if(window)InvalidateRect(window,nullptr,FALSE);
  }
  void flushMorph(){
    if(!morphPending)return;
    morphPending=false;lastMorphStore=GetTickCount64();
    auto doc=owner->readAssets?owner->readAssets():table::Document{};
    doc.morph=pendingMorph.empty()?nullptr:std::make_shared<const morph::Set>(pendingMorph);
    if(owner->restoreDocument&&!owner->restoreDocument(owner->read(),doc))MessageBeep(MB_ICONWARNING);
  }
  void morphAudition(){if(owner->auditionMorph)owner->auditionMorph(owner->morphEdit>0?owner->morphEdit:morphHold>=0?morph::MaxPoints+morphHold:-1);}
  void enterMorphEdit(int point){flushMorph();owner->morphEdit=point;morphHold=-1;morphAudition();if(window)InvalidateRect(window,nullptr,FALSE);}
  void exitMorphEdit(){flushMorph();if(owner->morphEdit>0||morphHold>=0){owner->morphEdit=0;morphHold=-1;morphAudition();}if(window)InvalidateRect(window,nullptr,FALSE);}
  // Raw (un-inked) drawing: morph colours are defined per theme in MorphUi.h.
  void fillRaw(int x,int y,int w,int h,uint32_t rgb){
    if(w<=0||h<=0)return;RECT r{z(x),z(y+48),z(x+w),z(y+h+48)};auto brush=CreateSolidBrush(ref(rgb));FillRect(dc,&r,brush);DeleteObject(brush);
  }
  void textRaw(int x,int y,int w,int h,const char*s,COLORREF c,UINT align=DT_CENTER,bool bold=false,bool ellipsis=true){
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,c);auto f=SelectObject(dc,bold?header:font);
    RECT r{z(x),z(y+48),z(x+w),z(y+h+48)};DrawTextA(dc,s,-1,&r,align|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|(ellipsis?DT_END_ELLIPSIS:0));SelectObject(dc,f);
  }
  void morphTag(int x,int y,int w){const auto k=morphColours();for(int j=0;j<morphUi::TagSize;++j)fillRaw(x+w-morphUi::TagSize+j,y+j,morphUi::TagSize-j,1,k.accent);}
  static Gdiplus::Color gdi(uint32_t rgb){return Gdiplus::Color(255,BYTE(rgb>>16),BYTE(rgb>>8),BYTE(rgb));}
  // Ring overlay on the knob's existing tick ring (centre x+15, y+15, radius 21).
  void morphKnob(const Control&c,int id,int r,const State&live,const State&s){
    const auto k=morphColours();const int count=morphPlan.pointCount,editing=owner->morphEdit;
    double v[morph::MaxPoints]{},lo=1,hi=0;
    for(int i=0;i<count;++i){v[i]=stepped(id,morphPlan.value[r][i]);lo=std::min(lo,v[i]);hi=std::max(hi,v[i]);}
    const double a=v[0],now=editing?v[editing]:stepped(id,live[id]);
    Gdiplus::Graphics g(dc);g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    const float cx=float((c.x+faceGrid::KnobCenter)*scale),cy=float((c.y+faceGrid::KnobCenter+faceGrid::HeaderHeight)*scale),radius=float(morphUi::Ring*scale);
    auto point=[&](double n,float&x,float&y){double t=(1.25-n*1.5)*Pi;x=cx+radius*float(std::cos(t));y=cy-radius*float(std::sin(t));};
    auto arc=[&](double n0,double n1,uint32_t rgb){if(n1-n0<1e-6)return;Gdiplus::Pen pen(gdi(rgb),float(morphUi::RingStroke*scale));
      g.DrawArc(&pen,cx-radius,cy-radius,2*radius,2*radius,float(270*n0-225),float(270*(n1-n0)));};
    auto dot=[&](double n,double size,const uint32_t*inside,uint32_t edge){float x,y;point(n,x,y);float rr=float(size*scale);
      if(inside){Gdiplus::SolidBrush b(gdi(*inside));g.FillEllipse(&b,x-rr,y-rr,2*rr,2*rr);}
      Gdiplus::Pen p(gdi(edge),float(std::max(1.,scale)));g.DrawEllipse(&p,x-rr,y-rr,2*rr,2*rr);};
    arc(lo,hi,k.dim);
    for(int t=0;t<11;++t){double n=t/10.;if(n>=lo-1e-9&&n<=hi+1e-9){float x,y;point(n,x,y);float rr=float(morphUi::TickDot*scale);Gdiplus::SolidBrush b(gdi(k.accent));g.FillEllipse(&b,x-rr,y-rr,2*rr,2*rr);}}
    if(!editing)arc(std::min(a,now),std::max(a,now),k.accent);
    const auto bg=tone({36,70,79});const uint32_t hollow=uint32_t(bg.r)<<16|uint32_t(bg.g)<<8|uint32_t(bg.b);
    if(editing)dot(a,morphUi::SnapRing,&hollow,k.dim);
    for(int i=1;i<count;++i)if(i!=editing)dot(v[i],morphUi::SnapRing,&hollow,k.accent);
    dot(now,morphUi::LiveDot,&k.live,k.accent);
    if(editing&&((morphPlan.explicitMask[r]>>editing)&1)){
      // The needle moves to the snapshot value, in morph colour.
      double angle=(1.25-now*1.5)*Pi;Gdiplus::Pen pen(gdi(k.accent),float(2*scale));
      const double kx=c.x+faceGrid::KnobCenter,ky=c.y+faceGrid::HeaderHeight+faceGrid::KnobCenter;
      g.DrawLine(&pen,float((kx+morphUi::NeedleInner*std::cos(angle))*scale),float((ky-morphUi::NeedleInner*std::sin(angle))*scale),float((kx+morphUi::NeedleOuter*std::cos(angle))*scale),float((ky-morphUi::NeedleOuter*std::sin(angle))*scale));
    }
    const Control geometry{id,c.x,c.y,40,c.label,ControlKind::Knob,c.valueWidth};const auto field=fieldBounds(geometry);
    well(field.x,field.y,field.w,field.h);char value[64]{};valueText(id,editing?s:live,value,sizeof value);
    textRaw(field.x,field.y,c.valueWidth,moduleGrid::ValueHeight,value,ref(k.text),DT_CENTER,false,false); // same clipping as knob()
  }
  void morphOverlays(const State&s,const State&live){
    if(!morphActive())return;
    for(const auto&c:controls){
      if(c.id==24||c.id==25||c.id==Engine1||c.id==Engine2)continue;
      int id=effectiveId(c,s),r=morphPlan.rowOf[id];if(r<0)continue;
      if(c.kind==ControlKind::Knob)morphKnob(c,id,r,live,s);
      else{if(!owner->morphEdit){if(c.kind==ControlKind::Toggle)toggle(c,live);else selector(c,live);}morphTag(c.x,c.y,c.w);}
    }
    // VCO wave / sample / frame fields are painted by drawVcos, not by controls.
    bool vco=false;for(int o=0;o<2;++o)for(int id:{24+o,oscParam(o,4),oscParam(o,5)})if(morphPlan.rowOf[id]>=0)vco=true;
    if(vco){
      if(!owner->morphEdit)drawVcos(live);
      for(int o=0;o<2;++o){const bool table=s[oscParam(o,0)]!=0;
        if(!table&&morphPlan.rowOf[24+o]>=0){auto b=vcoGrid::wave(o);morphTag(b.x,b.y,b.w);}
        if(table&&morphPlan.rowOf[oscParam(o,4)]>=0){auto b=vcoGrid::sample(o);morphTag(b.x,b.y,b.w);}
        if(table&&morphPlan.rowOf[oscParam(o,5)]>=0){auto b=vcoGrid::frame(o);morphTag(b.x,b.y,b.w);}
      }
    }
    if(owner->morphPage==0)for(const auto&c:routes)if(c.kind==ControlKind::Amount){
      int r=morphPlan.rowOf[c.id];if(r<0)continue;const auto k=morphColours();
      if(!owner->morphEdit)amount(c,live);morphTag(c.x,c.y,c.w);
      double target=morphPlan.value[r][morphPlan.pointCount-1];int x=c.x+morphUi::AmountBarInset+int(std::round(target*(c.w-2*morphUi::AmountBarInset)));
      fillRaw(x,c.y+morphUi::AmountBarY,1,morphUi::AmountBarH,k.accent); // inside the amount bar band
    }
  }
  void morphChip(double position,double positionY=0){
    const auto b=morphUi::Chip;const int y=b.y-48;const auto k=morphColours();const bool editing=owner->morphEdit>0,active=morphActive();
    gradient(b.x,y,b.w,b.h,{139,153,150},{52,82,88});bevel(b.x,y,b.w,b.h,editing||morphPressed==1);
    char label[32]{};
    if(editing)std::snprintf(label,sizeof label,"EDITING %c",char('A'+owner->morphEdit));
    else if(active&&morphPlan.xy)std::snprintf(label,sizeof label,"XY %d / %d",int(std::round(position*100)),int(std::round(positionY*100)));
    else if(active)std::snprintf(label,sizeof label,"MORPH %d%%",int(std::round(position*100)));
    else std::snprintf(label,sizeof label,"MORPH");
    const COLORREF colour=!active&&!editing?ref(style().secondaryText):morphUi::textOnButtons(themeId)?ref(k.text):ref(style().primaryText);
    textRaw(b.x,y+morphUi::ChipTextY,b.w,morphUi::ChipTextH,label,colour);if(!active)return;
    const int left=b.x+morphUi::ChipInset,w=b.w-2*morphUi::ChipInset,top=y+morphUi::ChipTrackY,count=morphPlan.xy?2:morphPlan.pointCount;
    const int bar=top+(morphUi::ChipMarkH-morphUi::ChipTrackH)/2;fillRaw(left,bar,w,morphUi::ChipTrackH,k.dim);
    const double shownAt=editing?(morphPlan.xy?double(owner->morphEdit&1):double(owner->morphEdit)/(count-1)):position; // XY: the chip track shows X
    fillRaw(left,bar,int(std::round(shownAt*(w-1)))+1,morphUi::ChipTrackH,k.accent);
    for(int i=0;i<count;++i)fillRaw(left+int(std::round(i*(w-1)/double(count-1))),top,1,morphUi::ChipMarkH,k.text);
    fillRaw(left+int(std::round(shownAt*(w-1)))-morphUi::LiveW/2,top,morphUi::LiveW,morphUi::ChipMarkH,k.live);
  }
  void morphTabs(){
    const char*names[]={"MATRIX","MORPH","ARP"};
    for(int i=0;i<arpUi::TabCount;++i){auto b=arpUi::tab(i);bool on=owner->morphPage==i;
      gradient(b.x,b.y,b.w,b.h,{139,153,150},{52,82,88});bevel(b.x,b.y,b.w,b.h,on);
      const int v=selector::TextVerticalPadding;textRaw(b.x,b.y+v,b.w,b.h-2*v,names[i],ref(style().activePrimary)); // same treatment as the VCF A|B tabs
    }
  }
  void morphButton(Bounds b,const char*label,bool pressed,bool enabled,bool morphy=true){
    const auto k=morphColours();
    gradient(b.x,b.y,b.w,b.h,{139,153,150},{52,82,88});bevel(b.x,b.y,b.w,b.h,pressed);
    COLORREF colour=!enabled?ref(style().secondaryText):pressed&&morphy&&morphUi::textOnButtons(themeId)?ref(k.text):pressed?ref(style().activePrimary):ref(style().primaryText);
    const int in=morphUi::TextInset,v=selector::TextVerticalPadding;textRaw(b.x+in,b.y+v+(pressed?1:0),b.w-2*in,b.h-2*v,label,colour);
    if(pressed&&morphy)fillRaw(b.x+in,b.y+b.h-v-morphUi::TrackH,b.w-2*in,morphUi::TrackH,k.accent);
  }
  void morphAmount(const Control&c,const State&s){
    fill(c.x,c.y,c.w,faceGrid::AmountHeight,RGB(245,245,235));bevel(c.x,c.y,c.w,faceGrid::AmountHeight,true);
    char value[32]{},shown[40]{};valueText(c.id,s,value,sizeof value);
    // VECTOR XY: the two position fields carry their axis letter, like the X / Y tracks.
    const char*axis=morphPlan.xy&&c.id==MorphPosition?"X":morphPlan.xy&&c.id==MorphYPosition?"Y":nullptr;(void)shown;
    if(axis){const int side=morphUi::TrackInset+morphUi::AxisW;textRaw(c.x+morphUi::TrackInset,c.y,morphUi::AxisW,moduleGrid::SelectorHeight,axis,ref(morphColours().text)); /* same letter as the X / Y tracks */text(c.x+side,c.y+1,c.w-2*side,14,value,RGB(0,0,0));}
    else text(c.x+2,c.y+1,c.w-4,14,value,RGB(0,0,0));
    const bool bipolar=c.id==MorphDepth;const int left=c.x+morphUi::AmountBarInset,span=c.w-2*morphUi::AmountBarInset,start=bipolar?c.x+c.w/2:left,end=left+int(std::round(s[c.id]*span));
    if(end!=start){if(c.id==MorphPosition||c.id==MorphYPosition)fillRaw(std::min(start,end),c.y+morphUi::AmountBarY,std::abs(end-start),morphUi::AmountBarH,morphColours().accent);else fill(std::min(start,end),c.y+morphUi::AmountBarY,std::abs(end-start),morphUi::AmountBarH,ref(style().activePrimary));}
    if(bipolar)line(start,c.y+morphUi::AmountBarY,start,c.y+morphUi::AmountBarY+morphUi::AmountBarH,RGB(0,0,0));
  }
  std::vector<int> morphRows() const {std::vector<int> ids;for(int id=0;id<Count;++id)if(morphPlan.rowOf[id]>=0)ids.push_back(id);return ids;}
  // One track drawing for the page and XY tracks: TrackH bar, TickH ticks at every snapshot, LiveW x LiveH marker.
  void morphTrack(int left,int w,int mid,double at,int ticks){
    const auto k=morphColours();const int end=int(std::round(at*(w-1)));
    fillRaw(left,mid-morphUi::TrackH/2,w,morphUi::TrackH,k.dim);
    if(morphActive())fillRaw(left,mid-morphUi::TrackH/2,end+1,morphUi::TrackH,k.accent);
    for(int i=0;i<ticks;++i)fillRaw(left+int(std::round(i*(w-1)/double(ticks-1))),mid-morphUi::TickH/2,1,morphUi::TickH,k.text);
    if(morphActive())fillRaw(left+end-morphUi::LiveW/2,mid-morphUi::LiveH/2,morphUi::LiveW,morphUi::LiveH,k.live);
  }
  void morphPageDraw(const State&a,const State&s,const State&live,double position,double positionY=0){
    const auto k=morphColours();const int count=morphPlan.pointCount,editing=owner->morphEdit;const bool xy=morphPlan.xy;
    const char*chains[]={"A > B","A > B > C","A > B > C > D"};const char*chain=xy?"VECTOR XY":chains[count-2];
    const char*headings[2][3]={{"SETUP","SNAPSHOTS","MORPH"},{"PARAMETER",chain,"NOW"}};
    for(int half=0;half<2;++half)for(int column=0;column<3;++column)
      text(half*matrixGrid::HalfWidth+matrixGrid::FieldX[column],matrixGrid::LabelY,matrixGrid::FieldWidth[column],matrixGrid::LabelHeight,headings[half][column],ref(style().secondaryText));
    for(const auto&c:morphControls){if(!morphShows(c))continue;if(c.kind==ControlKind::Amount)morphAmount(c,a);else{auto field=c;field.label="";selector(field,a);}}
    // Row 1: position track.
    auto track=morphUi::field(0,1,0);if(!xy)well(track.x,track.y,track.w,track.h);
    if(xy){
      // Two tracks, X (A..B) and Y (A..C), each with its live marker.
      const double at[2]={editing?double(editing&1):position,editing?double(editing>>1):positionY};const char*axis[2]={"X","Y"};
      // Two wells on the A/B and C/D sub-button edges.
      for(int i=0;i<2;++i){
        const auto b=morphUi::axisTrack(i,0);well(b.x,b.y,b.w,b.h);
        const int left=b.x+3*morphUi::TrackInset,w=b.w-4*morphUi::TrackInset,mid=b.y+b.h/2;
        textRaw(b.x+morphUi::TrackInset,b.y,morphUi::AxisW,b.h,axis[i],ref(k.text));morphTrack(left,w,mid,at[i],2);
      }
    } else {
    const int left=track.x+morphUi::TrackInset,w=track.w-2*morphUi::TrackInset,mid=track.y+track.h/2;
    morphTrack(left,w,mid,editing?double(editing)/(count-1):position,count);
    }
    // Rows 2, 4, 5: snapshot, command and hold buttons.
    for(int i=0;i<4;++i){char label[2]={char('A'+i),0};morphButton(morphUi::sub(i,1),label,editing>0&&i==editing,i<count);}
    morphButton(morphUi::field(0,2,1),"DONE",false,editing>0,false);
    const char*commands[]={"COPY","SWAP","CLEAR","TO A"};
    for(int i=0;i<4;++i)morphButton(morphUi::sub(i,3),commands[i],morphPressed==31+i,i<3?editing>0:(!editing&&morphActive()),false);
    { char vary[16]{};std::snprintf(vary,sizeof vary,"VARY %c...",char('A'+std::max(1,editing)));morphButton(morphUi::field(0,2,3),vary,morphPressed==39,true,false); }
    const char*holds[]={"HOLD B","HOLD C","HOLD D","LATCH"};
    for(int i=0;i<3;++i)morphButton(morphUi::sub(i,4),holds[i],morphHold==i+1,!editing&&i+1<count);
    morphButton(morphUi::sub(3,4),holds[3],morphLatch,!editing);
    morphButton(morphUi::field(0,2,4),"BAKE TABLE...",morphPressed==49,!editing&&morphActive(),false);
    // Row 6: status.
    const auto rows=morphRows();int discreteRows=0;for(int r=0;r<morphPlan.rows;++r)if(morphPlan.kinds[r]==morph::Kind::Discrete)++discreteRows;
    char policy[24]{},source[24]{},status[160]{};choiceText(morph::SwitchNames,int(std::round(a[MorphSwitch]*2)),policy,sizeof policy);choiceText(morph::SourceNames,effectiveMorphSource(a,MorphSource),source,sizeof source);
    const bool held=discreteRows>0&&int(std::round(a[MorphSwitch]*2))==0;
    if(xy){
      // Row 5 holds Y SOURCE and Y position; the status shrinks to the middle column.
      if(rows.empty())std::snprintf(status,sizeof status,"XY   press B, C or D and turn knobs");
      else if(held)std::snprintf(status,sizeof status,"XY   %d switch%s held at A",discreteRows,discreteRows==1?"":"es");
      else std::snprintf(status,sizeof status,"XY   %d move%s   %d switch%s%s",int(rows.size()),rows.size()==1?"":"s",discreteRows,discreteRows==1?"":"es",editing?"   EDIT":"");
      auto st=morphUi::field(0,1,5);well(st.x,st.y,st.w,st.h);textRaw(st.x+morphUi::TextInset,st.y,st.w-2*morphUi::TextInset,st.h,status,held?morphColours().accent:ref(style().readoutText),DT_LEFT);
    } else {
    if(rows.empty())std::snprintf(status,sizeof status,"%s   No parameter moves yet: press B and turn knobs, or Alt-drag a knob",chain);
    // HOLD A keeps every switch at A, so a switch stored in B/C/D would be silently unused: say so.
    else if(held)std::snprintf(status,sizeof status,"%s   %d switch%s held at A: set SWITCH to AT 50%%",chain,discreteRows,discreteRows==1?"":"es");
    else std::snprintf(status,sizeof status,"%s   %d parameter%s move   %d switch%s (%s)   Source %s%s",chain,int(rows.size()),rows.size()==1?"":"s",discreteRows,discreteRows==1?"":"es",policy,source,editing?"   EDITING":"");
    auto st=morphUi::status();well(st.x,st.y,st.w,st.h);textRaw(st.x+morphUi::TextInset,st.y,st.w-2*morphUi::TextInset,st.h,status,held?morphColours().accent:ref(style().readoutText),DT_LEFT);
    }
    // Right half: every parameter that moves.
    morphScroll=std::clamp(morphScroll,0,std::max(0,int(rows.size())-morphUi::ListRows));
    for(int line=0;line<morphUi::ListRows;++line){
      auto nameField=morphUi::field(1,0,line),bar=morphUi::field(1,1,line),now=morphUi::field(1,2,line);
      well(nameField.x,nameField.y,nameField.w,nameField.h);well(bar.x,bar.y,bar.w,bar.h);well(now.x,now.y,now.w,now.h);
      int index=morphScroll+line;if(index>=int(rows.size()))continue;
      int id=rows[index],r=morphPlan.rowOf[id];char name[48]{},value[64]{};morphUi::name(id,name,sizeof name);
      textRaw(nameField.x+morphUi::TextInset,nameField.y,nameField.w-2*morphUi::TextInset,nameField.h,name,ref(style().readoutText));
      const int bl=bar.x+morphUi::TrackInset,bw=bar.w-2*morphUi::TrackInset,bm=bar.y+bar.h/2;fillRaw(bl,bm-morphUi::TrackH/2,bw,morphUi::TrackH,k.dim);
      for(int i=0;i<count;++i){int x=bl+int(std::round(stepped(id,morphPlan.value[r][i])*(bw-1)));bool held=i==0||((morphPlan.explicitMask[r]>>i)&1);
        fillRaw(x,bm-morphUi::TickH/2,1,morphUi::TickH,i==0?style().secondaryText:held?k.accent:k.text);}
      double nowValue=editing?s[id]:live[id];int x=bl+int(std::round(stepped(id,nowValue)*(bw-1)));fillRaw(x-morphUi::LiveW/2,bm-morphUi::LiveH/2,morphUi::LiveW,morphUi::LiveH,k.live);
      valueText(id,editing?s:live,value,sizeof value);textRaw(now.x+morphUi::TextInset,now.y,now.w-2*morphUi::TextInset,now.h,value,ref(k.text));
    }
    if(int(rows.size())>morphUi::ListRows){
      const int top=matrixGrid::row(0),height=matrixGrid::row(morphUi::ListRows-1)+moduleGrid::SelectorHeight-top-morphUi::ScrollEndGap;
      fillRaw(morphUi::ScrollX,top,morphUi::ScrollW,height,k.dim);
      int thumb=std::max(morphUi::ScrollThumbMin,height*morphUi::ListRows/int(rows.size())),offset=(height-thumb)*morphScroll/std::max(1,int(rows.size())-morphUi::ListRows);
      fillRaw(morphUi::ScrollX,top+offset,morphUi::ScrollW,thumb,k.accent);
    }
  }
  void morphFrame(){
    const auto k=morphColours();const int f=morphUi::EditFrame;
    fillRaw(0,-48,NativeWidth,f,k.accent);fillRaw(0,NativeHeight-48-f,NativeWidth,f,k.accent);
    fillRaw(0,-48,f,NativeHeight,k.accent);fillRaw(NativeWidth-f,-48,f,NativeHeight,k.accent);
  }
  // Page buttons: 11..14 A..D, 19 DONE, 31..34 COPY/SWAP/CLEAR/TO A, 39 VARY, 41..44 HOLD B..D/LATCH, 49 BAKE.
  int morphButtonAt(int x,int y) const {
    if(owner->morphPage!=1)return 0;
    for(int row:{1,3,4})for(int i=0;i<4;++i)if(vcoGrid::contains(morphUi::sub(i,row),x,y))return row*10+1+i;
    for(int row:{1,3,4})if(vcoGrid::contains(morphUi::field(0,2,row),x,y))return row*10+9;
    return 0;
  }
  void morphCopyMenu(int count){
    HMENU menu=CreatePopupMenu();int items=0;
    for(int from=0;from<count;++from)for(int to=1;to<count;++to)if(from!=to){char label[32]{};std::snprintf(label,sizeof label,"Copy %c to %c",char('A'+from),char('A'+to));AppendMenuA(menu,MF_STRING,1+from*4+to,label);++items;}
    auto b=morphUi::sub(0,3);POINT p{z(b.x),z(b.y+48+b.h)};ClientToScreen(window,&p);
    UINT chosen=0;{PopupScope modal(*this);chosen=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,window,nullptr);}DestroyMenu(menu);
    if(!chosen||!items)return;int from=int(chosen-1)/4,to=int(chosen-1)%4;
    auto set=morphSet();auto a=owner->read();morphBuild(a);
    for(int r=0;r<morphPlan.rows;++r)set.overlays[to-1].put(morphPlan.id[r],morphPlan.value[r][from]);
    storeMorph(set);flushMorph();
  }
  // VARY: fill the snapshot (B, or the one being edited) with A plus a random
  // offset on every continuous morphable control. Pitch, tuning and volume stay
  // as A; unused matrix amounts are skipped. Undo = CLEAR or Alt+double-click.
  void morphVary(int point,double amount){
    auto a=owner->read();auto set=morphSet();auto&o=set.overlays[point-1];
    auto random=[&]{randomSeed^=randomSeed<<13;randomSeed^=randomSeed>>17;randomSeed^=randomSeed<<5;return (randomSeed>>8)/16777216.;};
    for(int id=0;id<Count;++id){
      if(morph::kind(id)!=morph::Kind::Continuous||id==0||id==2||id==MasterTune||id==23||id==Detune)continue;
      if(matrixSlot(id)>=0&&!effectiveSource(a,matrixSlot(id)))continue;
      o.put(id,std::clamp(a[id]+amount*(2*random()-1),0.,1.));
    }
    storeMorph(set);flushMorph();
  }
  void morphVaryMenu(int point){
    HMENU menu=CreatePopupMenu();const int amounts[]={10,25,50};
    for(int i=0;i<3;++i){char label[48]{};std::snprintf(label,sizeof label,"Vary %c from A by +/-%d %%",char('A'+point),amounts[i]);AppendMenuA(menu,MF_STRING,i+1,label);}
    auto b=morphUi::field(0,2,3);POINT p{z(b.x),z(b.y+48+b.h)};ClientToScreen(window,&p);
    UINT chosen=0;{PopupScope modal(*this);chosen=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,window,nullptr);}DestroyMenu(menu);
    if(chosen)morphVary(point,amounts[chosen-1]/100.);
  }
  void morphCommand(int code){
    auto a=owner->read();const int count=morphBuild(a),editing=owner->morphEdit;
    auto host=[&](int id,double v){owner->begin(id);owner->change(id,v);owner->end(id);};
    if(code>=11&&code<=14){int point=code-11;if(point>=count)return;if(point==0)exitMorphEdit();else enterMorphEdit(point);return;}
    if(code==19){exitMorphEdit();return;}
    if(code==49&&!editing&&morphActive()){flushMorph();if(!programmer)programmer=std::make_unique<WaveProgrammer>(*owner);programmer->openBakeMorph(window,0);return;}
    if(code==31&&editing){morphCopyMenu(count);return;}
    if(code==32&&editing){ // A <-> edited snapshot, for the parameters it holds
      auto set=morphSet();auto&o=set.overlays[editing-1];
      for(int i=0;i<o.count;++i){int id=o.entries[i].id;double b=o.entries[i].value,old=a[id];host(id,b);o.entries[i].value=stepped(id,old);}
      storeMorph(set);flushMorph();return;
    }
    if(code==33&&editing){auto set=morphSet();set.overlays[editing-1]=morph::Overlay{};storeMorph(set);flushMorph();return;}
    if(code==34&&!editing&&morphActive()){ // freeze the live position into A; B..D stay
      auto live=morphLive(a,morphPosition(),morphPositionY());for(int r=0;r<morphPlan.rows;++r){int id=morphPlan.id[r];if(live[id]!=a[id])host(id,live[id]);}return;
    }
    if(code>=41&&code<=43&&!editing){int point=code-40;if(point>=count)return;morphHold=morphLatch&&morphHold==point?-1:point;morphAudition();return;}
    if(code==39){morphVaryMenu(std::max(1,editing));return;}
    if(code==44&&!editing){morphLatch=!morphLatch;if(!morphLatch&&morphHold>=0){morphHold=-1;morphAudition();}return;}
  }
  bool morphPointerDown(int x,int y){
    auto chip=morphUi::Chip;if(x>=chip.x&&x<chip.x+chip.w&&y+48>=chip.y&&y+48<chip.y+chip.h){
      arpExpanded=false;arpCancel();owner->morphPage=owner->morphPage==1&&!owner->morphEdit?0:1;morphPressed=1;SetCapture(window);InvalidateRect(window,nullptr,FALSE);return true;}

    int code=morphButtonAt(x,y);if(!code)return false;
    morphPressed=code;SetCapture(window);morphCommand(code);InvalidateRect(window,nullptr,FALSE);return true;
  }
  bool morphPointerUp(){
    if(!morphPressed)return false;
    int code=morphPressed;morphPressed=0;if(GetCapture()==window)ReleaseCapture();
    if(code>=41&&code<=43&&!morphLatch&&morphHold>=0){morphHold=-1;morphAudition();}
    InvalidateRect(window,nullptr,FALSE);return true;
  }
  bool morphWheel(int x,int y,int step){
    if(owner->morphPage!=1||x<matrixGrid::HalfWidth||y<matrixGrid::row(0)||y>=matrixGrid::row(morphUi::ListRows-1)+moduleGrid::SelectorHeight)return false;
    morphScroll=std::max(0,morphScroll+step);InvalidateRect(window,nullptr,FALSE);return true;
  }
  // ARP transactions use the dedicated slot edit channel, never a full patch
  // recall. Pointer edits are previewed locally and commit once on release.
  arpBrowser::Bridge<Impl> patternBrowser{*this};
  bool arpExpanded=false,arpPressed=false,arpAmount=false;
  int arpDetail=0,arpDragSlot=-1,arpDragY=0,arpAmountId=-1,arpPressSlot=-1;
  uint64_t arpDragRevision=0,arpPressRevision=0;
  double arpAmountStart=0;
  arpUi::Target arpTarget{};
  arp::Pattern arpDragBase{},arpDragPreview{};
  arp::laneEdit::Clipboard arpLaneClipboard;
  bool arpDragChanged=false,arpCrossed=false,arpStraight=false;
  int arpLastX=0,arpLastY=0;
  menu::MenuState arpMenu;
  arpUi::Target arpMenuTarget{};
  int arpMenuSlot=-1;
  uint64_t arpMenuRevision=0;
  std::string arpLearnStatus;ULONGLONG arpLearnUntil=0;
  uint32_t lastArpMonitor=0;
  arp::MonitorSnapshot arpMonitor()const{return owner->readArpMonitor?owner->readArpMonitor():arp::MonitorSnapshot{};}
  uint64_t arpRevision()const{return owner->readAssetsRevision?owner->readAssetsRevision():0;}
  arpUi::PanelView arpView()const{
    auto doc=owner->readAssets?owner->readAssets():table::Document{};
    arpUi::PanelView v(owner->read(),doc,arpMonitor(),arpExpanded,arpDetail,bool(owner->editArp)&&bool(owner->readAssetsRevision));
    v.libraryArrows=v.connected&&!patternBrowser.view.filtered.empty();
    if(arpDragSlot==v.slot&&arpDragChanged&&v.canEdit&&arpRevision()==arpDragRevision)v.authored=arpDragPreview;
    if(GetTickCount64()<arpLearnUntil)v.learnStatus=arpLearnStatus;
    return v;
  }
  int arpTitleRight(presets::Painter&p){return arpUi::TitleCenterQuarter/4+(p.textWidth("ARPEGGIATOR",11,true)+1)/2;}
  int arpTitleY()const{return identityHeader::y(arpUi::overlay)+identityHeader::ButtonHeight/2+48;}
  void arpCancel(){
    arpPressed=false;arpDragSlot=-1;arpDragChanged=false;arpMenu.close();
    if(arpAmount){arpAmount=false;owner->end(arpAmountId);}
  }
  void arpPage(int page){
    finishPointer();arpExpanded=false;
    if(page==2){exitMorphEdit();patternBrowser.refresh(module());SetFocus(window);}
    owner->morphPage=page;hoveredRouteControl=nullptr;
    InvalidateRect(window,nullptr,FALSE);
  }
  void arpPaint(){
    presets::GdiPainter p(dc,scale);auto c=arpUi::palette(style());
    p.light=c.bevelLight;p.dark=c.bevelDark;p.darkSunken=c.bevelLight;
    if(arpExpanded){
      const auto shell=arpUi::overlayShell(),head=identityHeader::forPanel(arpUi::overlay);
      gradient(shell.x+1,shell.y+1,shell.w-2,shell.h-2,{49,83,91},{23,58,67});
      bevel(shell.x,shell.y,shell.w,shell.h);
      headerMaterial(head.x,head.y,arpUi::done().x-arpUi::TabGap-head.x,head.h);
      p.text(arpUi::TitleCenterQuarter/4,arpTitleY(),"ARPEGGIATOR",11,true,c.barText,menu::Align::Center);
      auto v=arpView();arpUi::drawChordMenuIcon(p,c,arpTitleRight(p),arpTitleY(),arpMenu.isOpen(),v.values,v.assets.arp.get());
      for(int x:{arpUi::overlay.x+faceGrid::ScrewInset,arpUi::overlay.x+arpUi::overlay.w-faceGrid::ScrewInset})
        for(int y:{arpUi::overlay.y+faceGrid::ScrewInset,arpUi::overlay.y+arpUi::overlay.h-faceGrid::ScrewInset})screw(x,y);
      arpUi::button(p,c,arpUi::done(),"DONE");
    }else{
      auto head=identityHeader::forPanel(panels[11]);head.w=arpUi::tab(0).x-arpUi::TabGap-head.x;
      headerMaterial(head.x,head.y,head.w,head.h);
      p.text(arpUi::TitleCenterQuarter/4,head.y+head.h/2+48,"ARPEGGIATOR",11,true,c.barText,menu::Align::Center);
    }
    auto v=arpView();arpUi::paintPanel(p,c,v);lastArpMonitor=v.monitor.pack()&0x3ffffu;
    if(arpMenu.isOpen())menu::drawMenu(p,c,arpMenu);
    if(patternBrowser.view.opened)patternBrowser.view.draw(p,c);
  }
  arpUi::Target arpHit(const arpUi::PanelView&v,int x,int y){
    if(!arpExpanded)return arpUi::hit(v,x,y);
    presets::GdiPainter p(dc,scale);return arpUi::hit(v,x,y,arpTitleRight(p),arpTitleY());
  }
  void arpHost(int id,double value){
    owner->begin(id);owner->change(id,stepped(id,std::clamp(value,0.,1.)));owner->end(id);
    InvalidateRect(window,nullptr,FALSE);
  }
  bool arpSend(const arp::edit::Request&r){
    bool ok=owner->editArp&&owner->editArp(r);InvalidateRect(window,nullptr,FALSE);return ok;
  }
  bool arpPattern(const arpUi::PanelView&v,const arp::Pattern&p){
    if(!v.canEdit||!arpUi::editablePattern(p))return false;
    arp::edit::Request r;r.slot=v.slot;r.pattern=p;return arpSend(r);
  }
  static constexpr int ArpHostCommand=10000,ArpDetailCommand=20000,ArpLenCommand=20100,ArpDirCommand=20200,
    ArpConvertCommand=20300,ArpKeepCommand=20400,ArpResetCommand=20401,ArpTieCommand=20402,
    ArpAccentCommand=20403,ArpSlideCommand=20404,ArpBrowseCommand=20405,ArpLaneActionCommand=20410,ArpCondCommand=20500,ArpRatioCommand=20600;
  menu::Menu arpParameterMenu(int id,const State&s){
    menu::Menu rows;
    for(int k=0;k<=stepsFor(id);++k)rows.push_back(menu::MenuItem::radio(arpUi::paramText(id,double(k)/stepsFor(id)),ArpHostCommand+(id-ArpState)*128+k,k==discrete(id,s[id])));
    return rows;
  }
  menu::Menu arpLaneMenu(const arpUi::PanelView&v,int lane){
    menu::Menu lengths,dirs;
    if(lane!=arp::Trig)lengths.push_back(menu::MenuItem::radio("FOLLOW STEPS",ArpLenCommand,v.authored.laneLen[lane]==0));
    for(int i=1;i<=arpUi::Steps;++i)lengths.push_back(menu::MenuItem::radio(std::to_string(i),ArpLenCommand+i,(lane==arp::Trig?v.authored.len(lane):v.authored.laneLen[lane])==i));
    const char*names[]={"FORWARD","REVERSE","PENDULUM","RANDOM"};
    for(int i=0;i<4;++i)dirs.push_back(menu::MenuItem::radio(names[i],ArpDirCommand+i,int(v.authored.laneDir[lane])==i));
    menu::Menu rows={menu::MenuItem::submenu("LENGTH",std::move(lengths)),menu::MenuItem::submenu("DIRECTION",std::move(dirs))};
    using Op=arp::laneEdit::Action;
    auto action=[](const char* name,Op op){return menu::MenuItem::action(name,ArpLaneActionCommand+int(op));};
    rows.push_back(action("SHIFT LEFT",Op::Left));rows.push_back(action("SHIFT RIGHT",Op::Right));
    rows.push_back(action("REVERSE VALUES",Op::Reverse));rows.push_back(action("COPY LANE",Op::Copy));
    auto paste=action("PASTE LANE",Op::Paste);
    if(!arpLaneClipboard.accepts(arp::Lane(lane),v.authored.len(lane)))paste.disabled();
    rows.push_back(std::move(paste));rows.push_back(action("CLEAR LANE",Op::Clear));
    return rows;
  }
  menu::Menu arpCellMenu(const arpUi::PanelView&v,const arpUi::Target&t){
    menu::Menu rows;
    const auto&s=v.authored.steps[t.step];
    if(t.id==arp::CondLane){
      const char*names[]={"ALWAYS","RATIO","FIRST","NOT FIRST","PRE","NOT PRE","FILL","NOT FILL","HELD","HARD"};
      for(int i=0;i<10;++i)if(i!=int(arp::Cond::Ratio))rows.push_back(menu::MenuItem::radio(names[i],ArpCondCommand+i,int(s.cond)==i));
      menu::Menu ratios;
      for(int b=2;b<=8;++b){menu::Menu a;for(int k=1;k<=b;++k)a.push_back(menu::MenuItem::radio(std::to_string(k)+":"+std::to_string(b),ArpRatioCommand+b*9+k,s.cond==arp::Cond::Ratio&&s.a==k&&s.b==b));ratios.push_back(menu::MenuItem::submenu("OF "+std::to_string(b),std::move(a)));}
      rows.push_back(menu::MenuItem::submenu("RATIO",std::move(ratios)));
    }
    if(t.step<v.authored.len(arp::Trig)){
      if(t.id==arp::Gate||t.id==arp::Trig)rows.push_back(menu::MenuItem::check("TIE",ArpTieCommand,s.tie));
      if(t.id==arp::Note||t.id==arp::Trig){rows.push_back(menu::MenuItem::check("ACCENT",ArpAccentCommand,s.accent));rows.push_back(menu::MenuItem::check("SLIDE",ArpSlideCommand,s.slide));}
    }
    rows.push_back(menu::MenuItem::action("RESET",ArpResetCommand));
    return rows;
  }
  void arpOpenMenu(const arpUi::PanelView&v,arpUi::Target t,int x,int y){
    using K=arpUi::TargetKind;menu::Menu rows;arpMenuTarget=t;arpMenuSlot=v.slot;arpMenuRevision=arpRevision();
    if(t.kind==K::TitleMenu){
      rows=arpUi::chordTitleMenu(v.values,v.assets.arp.get(),bool(owner->learnArpChord)&&bool(owner->readAssetsRevision));
      for(auto item:std::array<std::pair<int,const char*>,3>{{{ArpOctOrder,"OCTAVE ORDER"},{ArpRestart,"RESTART"},{ArpVelocity,"VELOCITY"}}})
        rows.push_back(menu::MenuItem::submenu(item.second,arpParameterMenu(item.first,v.values)));
    }else if(t.kind==K::Host){
      if(!stepsFor(t.id))return;
      if(t.id==ArpScale)rows={menu::MenuItem::submenu("ROOT",arpParameterMenu(ArpScaleRoot,v.values)),menu::MenuItem::submenu("SCALE",arpParameterMenu(ArpScale,v.values))};
      else rows=arpParameterMenu(t.id,v.values);
    }else if(t.kind==K::Detail){
      for(int i=0;i<int(arpUi::CompactDetails.size());++i)rows.push_back(menu::MenuItem::radio(arpUi::laneName(arpUi::CompactDetails[i]),ArpDetailCommand+i,v.detail==i));
    }else if(t.kind==K::PatternMenu){
      rows.push_back(menu::MenuItem::header(v.status()));
      auto keep=menu::MenuItem::check("KEEP SETTINGS",ArpKeepCommand,v.assets.arp&&v.assets.arp->keepSettings);
      if(!v.connected)keep.disabled();rows.push_back(std::move(keep));
      if(v.monitor.available&&v.connected&&v.assets.arp){
        int slot=v.monitor.slot.reason==arp::SlotReason::UnsupportedRate?v.monitor.slot.requested:v.slot;
        if(slot>=0&&slot<4){
          const auto&s=v.assets.arp->slots[slot].play;
          if(s.valid&&arp::slotRateIndex(s.stepBeats)<0){
            arpMenuSlot=slot;menu::Menu rates;
            for(int k=0;k<=stepsFor(ArpRate);++k)rates.push_back(menu::MenuItem::action(arpUi::paramText(ArpRate,double(k)/stepsFor(ArpRate)),ArpConvertCommand+k));
            rows.push_back(menu::MenuItem::submenu(std::string("CONVERT SLOT ")+char('A'+slot)+" SAVED RATE",std::move(rates)));
            rows.push_back(menu::MenuItem::header("Select the slot again after conversion"));
          }
        }
      }
      rows.push_back(menu::MenuItem::action("BROWSE PATTERNS (F4)",ArpBrowseCommand));
    }else if((t.kind==K::Length||t.kind==K::LaneMenu)&&v.canEdit)rows=arpLaneMenu(v,t.id);
    else if(t.kind==K::Cell&&v.canEdit)rows=arpCellMenu(v,t);
    if(rows.empty())return;
    presets::GdiPainter p(dc,scale);arpMenu.open(p,std::move(rows),x,y+48);
    InvalidateRect(window,nullptr,FALSE);
  }
  void arpMenuResult(menu::MenuResult result){
    if(result.kind!=menu::MenuResult::Picked){if(result.kind!=menu::MenuResult::None)InvalidateRect(window,nullptr,FALSE);return;}
    InvalidateRect(window,nullptr,FALSE);
    const int cmd=result.command;int id;double value;
    auto v=arpView();
    if(cmd==ArpBrowseCommand){patternBrowser.open(v,module());return;}
    if(cmd>=arpUi::LearnCommandBase&&cmd<arpUi::LearnCommandBase+arp::UserChords){
      const int slot=cmd-arpUi::LearnCommandBase;
      const bool ok=arpRevision()==arpMenuRevision&&owner->learnArpChord&&owner->learnArpChord(slot);
      arpLearnStatus=ok?"SAVED USER "+std::to_string(slot+1):"LEARN FAILED";arpLearnUntil=GetTickCount64()+2500;InvalidateRect(window,nullptr,FALSE);return;
    }
    if(arpUi::chordParameterCommand(cmd,id,value)){arpHost(id,value);return;}
    if(cmd>=ArpHostCommand&&cmd<ArpDetailCommand){
      id=ArpState+(cmd-ArpHostCommand)/128;int k=(cmd-ArpHostCommand)%128;
      if(id>=ArpState&&id<=ArpSlot&&stepsFor(id)&&k<=stepsFor(id))arpHost(id,double(k)/stepsFor(id));
      return;
    }
    if(cmd>=ArpDetailCommand&&cmd<ArpDetailCommand+int(arpUi::CompactDetails.size()))arpDetail=cmd-ArpDetailCommand;
    else if(cmd==ArpKeepCommand){arp::edit::Request r;r.kind=arp::edit::Kind::KeepSettings;r.keep=!(v.assets.arp&&v.assets.arp->keepSettings);arpSend(r);}
    else if(cmd>=ArpConvertCommand&&cmd<=ArpConvertCommand+stepsFor(ArpRate)&&arpRevision()==arpMenuRevision&&v.monitor.available){
      int target=v.monitor.slot.reason==arp::SlotReason::UnsupportedRate?v.monitor.slot.requested:v.slot;
      if(target==arpMenuSlot){arp::edit::Request r;r.kind=arp::edit::Kind::ConvertRate;r.slot=target;r.rate=cmd-ArpConvertCommand;arpSend(r);}
    }else if(v.canEdit&&v.slot==arpMenuSlot&&arpRevision()==arpMenuRevision){
      auto p=v.authored;int lane=arpMenuTarget.id,step=arpMenuTarget.step;
      if(lane<0||lane>=arp::LaneCount)return;
      if(cmd>=ArpLaneActionCommand&&cmd<=ArpLaneActionCommand+int(arp::laneEdit::Action::Clear)){
        auto op=arp::laneEdit::Action(cmd-ArpLaneActionCommand);
        if(arp::laneEdit::apply(p,arp::Lane(lane),op,arpLaneClipboard))arpPattern(v,p);
        return;
      }
      if(cmd>=ArpLenCommand&&cmd<=ArpLenCommand+arpUi::Steps){int n=cmd-ArpLenCommand;if(lane==arp::Trig){if(!n)return;p.length=uint8_t(n);p.laneLen[lane]=0;}else p.laneLen[lane]=uint8_t(n);}
      else if(cmd>=ArpDirCommand&&cmd<ArpDirCommand+4)p.laneDir[lane]=arp::Dir(cmd-ArpDirCommand);
      else if(step>=0&&step<p.len(lane)){
        auto&s=p.steps[step];
        if(cmd==ArpResetCommand)arpUi::editValue(p,arp::Lane(lane),step,0,true);
        else if(cmd==ArpTieCommand&&step<p.len(arp::Trig))s.tie=!s.tie;
        else if(cmd==ArpAccentCommand&&step<p.len(arp::Trig))s.accent=!s.accent;
        else if(cmd==ArpSlideCommand&&step<p.len(arp::Trig))s.slide=!s.slide;
        else if(cmd>=ArpCondCommand&&cmd<ArpCondCommand+10){s.cond=arp::Cond(cmd-ArpCondCommand);s.a=s.b=1;}
        else if(cmd>ArpRatioCommand&&cmd<ArpRatioCommand+81){s.cond=arp::Cond::Ratio;s.a=uint8_t((cmd-ArpRatioCommand)%9);s.b=uint8_t((cmd-ArpRatioCommand)/9);}
        else return;
      }else return;
      arpPattern(v,p);
    }
    InvalidateRect(window,nullptr,FALSE);
  }
  bool arpPointerDown(int x,int y,bool right=false){
    using K=arpUi::TargetKind;
    if(arpMenu.isOpen()){
      if(right){arpMenu.close();InvalidateRect(window,nullptr,FALSE);return true;}
      arpPressed=true;SetCapture(window);return true;
    }
    if(!arpExpanded)for(int i=0;i<arpUi::TabCount;++i)if(arpUi::inside(arpUi::tabHit(i),x,y)){if(!right)arpPage(i);return true;}
    if(owner->morphPage!=2)return false;
    auto v=arpView();auto t=arpHit(v,x,y);
    if(t.kind==K::None)return false;
    if(right){arpOpenMenu(v,t,x,y);return true;}
    if(t.kind==K::Done){arpExpanded=false;InvalidateRect(window,nullptr,FALSE);return true;}
    if(t.kind==K::Edit){arpExpanded=true;InvalidateRect(window,nullptr,FALSE);return true;}
    if(t.kind==K::Blocked)return true;
    arpTarget=t;arpPressed=true;arpDragY=y;arpPressSlot=v.slot;arpPressRevision=arpRevision();
    if(t.kind==K::Host&&!stepsFor(t.id)){arpAmount=true;arpAmountId=t.id;arpAmountStart=v.values[t.id];owner->begin(t.id);}
    if(t.kind==K::Cell&&t.id!=arp::CondLane){
      arpDragSlot=v.slot;arpDragBase=arpDragPreview=v.authored;arpDragRevision=arpRevision();arpDragChanged=false;
      arpLastX=x;arpLastY=y;arpCrossed=false;arpStraight=(GetKeyState(VK_MENU)&0x8000)!=0;
    }
    SetCapture(window);return true;
  }
  void arpStroke(int x,int y,bool fine){
    auto lane=arp::Lane(arpTarget.id);int start=arpTarget.step,step=arpUi::strokeColumn(x);
    const bool firstSegment=!arpCrossed&&step!=start;
    if(firstSegment){arpCrossed=true;arpDragPreview=arpDragBase;}
    if(arpCrossed){
      // A straight line starts from the original pattern on every move so a
      // shortened or reversed line leaves no edits beyond its new endpoint.
      if(arpStraight)arpDragPreview=arpDragBase;
      const int from=arpStraight?start:arpUi::strokeColumn(arpLastX);
      const int fromY=arpStraight||firstSegment?arpDragY:arpLastY;
      arpUi::strokeSegment(arpDragPreview,lane,from,step,fromY,y,!arpDragBase.steps[start].on);
    }else if(lane!=arp::Trig){
      arpDragPreview=arpDragBase;int delta=(arpDragY-y)/(fine?8:2);
      if(delta)arpUi::editValue(arpDragPreview,lane,start,delta);
    }
    arpDragChanged=arpUi::laneChanged(arpDragBase,arpDragPreview,lane);
    arpLastX=x;arpLastY=y;
  }
  bool cancelStaleArpStroke(){
    if(arpDragSlot<0)return false;
    auto monitor=arpMonitor();
    if(monitor.available&&monitor.slot.active==arpDragSlot&&arpRevision()==arpDragRevision)return false;
    arpCancel();if(GetCapture()==window)ReleaseCapture();
    InvalidateRect(window,nullptr,FALSE);return true;
  }
  bool arpMove(int x,int y,bool fine){
    if(arpMenu.isOpen()){presets::GdiPainter p(dc,scale);arpMenuResult(arpMenu.mouseMove(p,x,y+48));return true;}
    if(!arpPressed)return false;
    if(arpAmount){owner->change(arpAmountId,std::clamp(arpAmountStart+(arpDragY-y)/(fine?1500.:150.),0.,1.));InvalidateRect(window,nullptr,FALSE);}
    else if(arpDragSlot>=0){
      if(!cancelStaleArpStroke())arpStroke(x,y,fine);
      InvalidateRect(window,nullptr,FALSE);
    }
    return true;
  }
  bool arpPointerUp(int x,int y,bool fine=false){
    using K=arpUi::TargetKind;
    if(!arpPressed)return false;arpPressed=false;
    if(arpMenu.isOpen()){
      presets::GdiPainter p(dc,scale);auto result=arpMenu.click(p,x,y+48);if(GetCapture()==window)ReleaseCapture();arpMenuResult(result);return true;
    }
    auto v=arpView();auto t=arpHit(v,x,y),old=arpTarget;
    if(arpAmount){arpAmount=false;owner->end(arpAmountId);}
    else if(arpDragSlot>=0){
      const bool valid=v.canEdit&&arpDragSlot==v.slot&&arpRevision()==arpDragRevision;
      if(valid){
        if(x!=arpLastX||y!=arpLastY)arpStroke(x,y,fine);
        if(old.id==arp::Trig&&!arpCrossed&&t.kind==K::Cell&&t.id==old.id&&t.step==old.step){
          arpDragPreview.steps[old.step].on=!arpDragBase.steps[old.step].on;arpDragChanged=true;
        }
      }
      arpDragSlot=-1;
      if(valid&&arpDragChanged)arpPattern(v,arpDragPreview);
      arpDragChanged=false;
    }
    else if(t.kind==old.kind&&t.id==old.id&&t.step==old.step){
      if(t.kind==K::LibraryArrow)patternBrowser.step(v,module(),t.id?1:-1);
      else if(t.kind==K::PatternMenu&&v.monitor.slot.reason!=arp::SlotReason::UnsupportedRate)patternBrowser.open(v,module());
      else if(t.kind==K::Slot)arpHost(ArpSlot,t.id/3.);
      else if(t.kind==K::Keep){arp::edit::Request r;r.kind=arp::edit::Kind::KeepSettings;r.keep=!(v.assets.arp&&v.assets.arp->keepSettings);arpSend(r);}
      else if(t.kind==K::Host&&t.id==ArpFill)arpHost(ArpFill,v.values[ArpFill]>=.5?0.:1.);
      else if((t.kind!=K::Cell&&t.kind!=K::LaneMenu&&t.kind!=K::Length)||(v.slot==arpPressSlot&&arpRevision()==arpPressRevision))arpOpenMenu(v,t,x,y);
    }
    if(GetCapture()==window)ReleaseCapture();InvalidateRect(window,nullptr,FALSE);return true;
  }
  bool arpWheel(int x,int y,int delta){
    using K=arpUi::TargetKind;if(arpMenu.isOpen())return true;
    if(owner->morphPage!=2)return false;
    auto v=arpView();auto t=arpHit(v,x,y);
    if(t.kind==K::None)return false;
    if(!delta)return true;
    if(t.kind==K::Cell&&t.id!=arp::Trig&&t.id!=arp::CondLane){auto p=v.authored;if(arpUi::editValue(p,arp::Lane(t.id),t.step,delta))arpPattern(v,p);}
    else if(t.kind==K::Host){int n=stepsFor(t.id);arpHost(t.id,v.values[t.id]+delta*(n?1./n:.01));}
    return true;
  }
  bool arpKeyDown(WPARAM key){
    if(arpMenu.isOpen()){
      menu::MenuKey k;
      switch(key){case VK_UP:k=menu::MenuKey::Up;break;case VK_DOWN:k=menu::MenuKey::Down;break;case VK_LEFT:k=menu::MenuKey::Left;break;case VK_RIGHT:k=menu::MenuKey::Right;break;case VK_RETURN:k=menu::MenuKey::Enter;break;case VK_ESCAPE:k=menu::MenuKey::Escape;break;default:return true;}
      presets::GdiPainter p(dc,scale);arpMenuResult(arpMenu.key(p,k));return true;
    }
    if(owner->morphPage==2&&!aboutOpen&&(key==VK_F4||(key=='B'&&GetKeyState(VK_CONTROL)<0))){
      if(arpPressed)finishPointer();
      patternBrowser.open(arpView(),module());return true;
    }
    if(key==VK_ESCAPE&&arpExpanded){finishPointer();arpExpanded=false;InvalidateRect(window,nullptr,FALSE);return true;}
    return false;
  }
  void render(const State &s) {
    if (!dc)
      prepare();
    if(s[Loop2]>0)owner->lastEg2Cycle=features::cycle(s);updateClock();
    const auto presetLabel=presets.label(s);
    const bool protecting=owner->readProtect&&owner->readProtect();
    const auto morphNow=morphKey();
    const auto matrixNow=matrixTargetSnapshot();
    const unsigned highlightedRoutes=hoveredRouteControl?modulationRoutes(s,effectiveId(*hoveredRouteControl,s),matrixNow):0;
    if(owner->morphPage!=2 && !background.empty() && s==last && protecting==lastProtect && presetLabel==lastPresetLabel && aboutOpen==lastAboutOpen &&
       pressedAction==lastPressedAction && pressedParam==lastPressedParam && highlightedRoutes==lastHighlightedRoutes && bridge.revision==lastBridgeRevision && morphNow==lastMorphKey&&matrixNow==renderedMatrixTargets)return;
    renderedMatrixTargets=matrixNow;
    GdiFlush();
    for(int o=0;o<2;++o)if(s[oscParam(o,0)]!=last[oscParam(o,0)]){if(drag>=0)finishPointer();background.clear();}
    if (background.empty()) {
      gradient(0,-48,NativeWidth,NativeHeight,{62,98,106},{25,56,62});
      for(const auto &p:panels) {
        gradient(p.x+2,p.y+2,p.w-4,p.h-4,{49,83,91},{23,58,67});
        const auto shell=faceGrid::shell(p);auto headerRect=identityHeader::forPanel(p);
        if(p.y==MiddleRowBottom)headerRect.w=arpUi::tab(0).x-arpUi::TabGap-headerRect.x; // ends before MATRIX|MORPH, as VCF's ends before A|B
        bevel(shell.x,shell.y,shell.w,shell.h);
        headerMaterial(headerRect.x,headerRect.y,headerRect.w,headerRect.h);
        text(headerRect.x,headerRect.y,headerRect.w,headerRect.h,p.label,ref(style().headerText),true);
        screw(p.x+faceGrid::ScrewInset,p.y+faceGrid::ScrewInset);screw(p.x+p.w-faceGrid::ScrewInset,p.y+faceGrid::ScrewInset);
        screw(p.x+faceGrid::ScrewInset,p.y+p.h-faceGrid::ScrewInset);screw(p.x+p.w-faceGrid::ScrewInset,p.y+p.h-faceGrid::ScrewInset);
      }
      for(const auto &c:controls)if(c.kind==ControlKind::Knob)knob(c.x,c.y,effectiveId(c,s),c.label,s,true);
      headerStrip();
      GdiFlush();background.assign(pixels,pixels+width*height);
    } else std::copy(background.begin(),background.end(),pixels);
    drawVcos(s);
    auto filterHeader=identityHeader::forPanel(panels[4]);headerMaterial(filterHeader.x,filterHeader.y,filterHeader.w,filterHeader.h);text(filterHeader.x,filterHeader.y,filterHeader.w,filterHeader.h,owner->selectedFilter?"VCF B >":"VCF A >",ref(style().headerText),true);
    for(int i=0;i<2;++i){auto b=vcfTabs::bounds(i);gradient(b.x,b.y,b.w,b.h,{139,153,150},{52,82,88});bevel(b.x,b.y,b.w,b.h,i==owner->selectedFilter);text(b.x,b.y+2,b.w,b.h-4,i?"B":"A",ref(style().activePrimary));}
    for(const auto &c:controls) {
      if(c.id==24||c.id==25||c.id==Engine1||c.id==Engine2)continue;
      if(c.kind==ControlKind::Knob)knob(c.x,c.y,effectiveId(c,s),c.label,s,false,c.valueWidth);
      else if(c.kind==ControlKind::Toggle)toggle(c,s);
      else selector(c,s);
    }
    text(ProtectX,ProtectY-15,ProtectW,12,"Protect");
    gradient(ProtectX,ProtectY,ProtectW,ProtectH,{139,153,150},{52,82,88});
    bevel(ProtectX,ProtectY,ProtectW,ProtectH,pressedAction==-4);
    text(ProtectX+3,ProtectY+2,ProtectW-6,ProtectH-4,protecting?"ON":"OFF",protecting?ref(style().activePrimary):ref(style().primaryText));
    for(int tab=0;tab<4;++tab){auto b=lfoTabs::bounds(tab);gradient(b.x,b.y,b.w,b.h,{139,153,150},{52,82,88});bevel(b.x,b.y,b.w,b.h,tab==selectedLfo);char label[2]={char('1'+tab),0};text(b.x,b.y+2,b.w,b.h-4,label,tab==selectedLfo?ref(style().activePrimary):ref(style().primaryText));}
    const auto morphA=owner->read();morphBuild(morphA);const double morphAt=morphActive()?std::get<0>(morphNow):0,morphAtY=morphActive()?std::get<9>(morphNow):0;
    const auto morphNowState=morphActive()?morphLive(morphA,morphAt,morphAtY):morphA;
    if(owner->morphPage==0){
    for(const auto &c:routes) {
      if(c.kind==ControlKind::Amount)amount(c,s);
      else { auto field=c;field.label="";selector(field,s); }
    }
    const char *headings[]={"SOURCE","DESTINATION","AMOUNT"};
    for(int half=0;half<2;++half)for(int column=0;column<3;++column)
      text(half*matrixGrid::HalfWidth+matrixGrid::FieldX[column],matrixGrid::LabelY,matrixGrid::FieldWidth[column],matrixGrid::LabelHeight,headings[column],ref(style().secondaryText));
    for(int i=0;i<MatrixSlots;++i) {
      int offset=matrixGrid::origin(i),y=matrixGrid::row(i);char number[4]{};std::snprintf(number,sizeof number,"%d",i+1);
      text(offset+10,y,14,moduleGrid::SelectorHeight,number,ref(style().secondaryText));text(offset+132,y,14,moduleGrid::SelectorHeight,">");
    }
    } else if(owner->morphPage==1)morphPageDraw(morphA,s,morphNowState,morphAt,morphAtY);
    morphTabs();if(owner->morphPage!=2)morphOverlays(s,morphNowState);
    if(modulated(s,-1,renderedMatrixTargets))fill(144,8,3,3,RGB(66,184,208));
    if(modulated(s,-2,renderedMatrixTargets))fill(432,8,3,3,RGB(66,184,208));
    if(pressedAction)headerButtons(true);
    presetStrip(presetLabel);morphChip(morphAt,morphAtY);
    for(int slot=0;slot<MatrixSlots;++slot)if(owner->morphPage==0&&(highlightedRoutes&(1u<<slot))) {
      int offset=matrixGrid::origin(slot),y=matrixGrid::row(slot);
      line(offset+28,y-2,offset+486,y-2,RGB(127,215,216));
      line(offset+28,y+19,offset+486,y+19,RGB(127,215,216));
    }
    if(owner->morphEdit>0)morphFrame();
    bridge.drawModuleIcons();
    if(owner->morphPage==2)arpPaint();
    if (aboutOpen)
      aboutPanel();
    bridge.draw();lastBridgeRevision=bridge.revision;
    lastMorphKey=morphNow;lastProtect=protecting;last = s;lastAboutOpen=aboutOpen;lastPressedAction=pressedAction;lastPressedParam=pressedParam;lastHighlightedRoutes=highlightedRoutes;lastPresetLabel=presetLabel;
  }
  double manualValue(int id)const{auto s=owner->read();return id==DistDrive?effectiveDrive(s)*.5:s[id];}
  void beginManual(int id){owner->begin(id);if(id==DistDrive)owner->begin(DriveExtension);}
  void endManual(int id){if(id==DistDrive)owner->end(DriveExtension);owner->end(id);}
  void editManual(int id,double value){
    if(id!=DistDrive){edit(id,value);return;}
    double drive=2*std::clamp(value,0.,1.);
    if(drive<=1){edit(DriveExtension,0);edit(DistDrive,drive);}
    else {edit(DistDrive,1);edit(DriveExtension,drive-1);}
  }
  void edit(int id, double value) {
    value = std::clamp(value, 0., 1.);
    value=stepped(id,value);
    if(morphEditValue(id,value)){if(window)InvalidateRect(window,nullptr,FALSE);return;}
    owner->change(id, value);
    if (window)
      InvalidateRect(window, nullptr, FALSE);
  }
  // Module-menu settings that have no panel control (audit appendix, ModuleMenus.h); commands >=100.
  void applySetting(int section,int command,const State&s){
    auto change=[&](int id,double value){if(s[id]==stepped(id,std::clamp(value,0.,1.)))return;owner->begin(id);edit(id,value);owner->end(id);};
    if(command>=100&&command<102){
      bool hz=command==101;if(hz==(s[CutoffLaw]>=.5))return;
      // Keep both cutoffs at the same A4 frequency across the law change.
      change(CutoffLaw,hz?1:0);
      change(21,hz?cutoffToHzLaw(s[21]):cutoffFromHzLaw(s[21]));
      change(VcfBCutoff,hz?cutoffToHzLaw(s[VcfBCutoff]):cutoffFromHzLaw(s[VcfBCutoff]));
    }else if(command>=110&&command<113)change(VcfBFollow,(command-110)/2.);
    else if(command==170)change(PitchLimit,s[PitchLimit]>=.5?0:1);
    else if(command>=120&&command<122){
      bool upgrade=command==121;if(upgrade==(s[DistLaw]>=.5))return;
      change(DistLaw,upgrade?1:0);
      // Approximate conversion: the new law has no inherent dry blend, so fold it into MIX.
      if(upgrade)change(DistMix,s[DistMix]*s[DistDrive]);
      if(!upgrade&&s[DistQuality]==.5)change(DistQuality,0);
    }else if(command>=130&&command<133)change(DistQuality,(command-130)/2.);
    else if(command>=140&&command<146){static const int trimDb[]={-12,-6,-3,0,3,6};change(DistOutput,(trimDb[command-140]+12)/24.);}
    else if(command>=150&&command<153)change(Eg1Shape+(section-2),(command-150)/2.);
    else if(command>=160&&command<162)change(Eg1Range+(section-2),command-160);
  }
  // Right-click on a module (or its ≡ icon): the themed module menu (ModuleMenus.h), hosted by the
  // preset bridge as a non-modal overlay; a pick comes back through sectionCommand.
  void sectionMenu(int x,int y) {
    const int section=context::sectionAt(x,y,width,height);
    if(section<0)return;
    if(owner->moduleMenuChoice){int command=owner->moduleMenuChoice(section);if(command)sectionCommand(section,command);return;}
    bridge.moduleMenu(section,unscaled(x),unscaled(y));
  }
  bool canPaste(int section) const {return copied.kind==(section<2?1:2);}
  // ≡ icon of a module menu section (0 VCO1, 1 VCO2, 2 EG1, 3 EG2, 4 VCF, 5 DIST), window coordinates:
  // 4 px after the centred header label (ThemedMenu.h declared exception).
  presets::layout::Rect moduleIcon(int section) {
    static constexpr int panelOf[6]={0,2,8,9,4,5};
    const auto &p=panels[panelOf[section]];auto h=faceGrid::header(p);const char *label=p.label;
    if(section==4){h={550,4,130,14};label=owner->selectedFilter?"VCF B >":"VCF A >";} // the A|B header box (render)
    auto previous=SelectObject(dc,header);SIZE extent{};GetTextExtentPoint32A(dc,label,int(std::strlen(label)),&extent);SelectObject(dc,previous);
    int right=h.x+h.w/2+int(std::ceil(extent.cx/scale/2));
    return menu::iconBox(right,h.y+48+h.h/2);
  }
  int moduleIconAt(int x,int y){for(int i=0;i<6;++i)if(moduleIcon(i).contains(x,y))return i;return -1;} // window coordinates
  void sectionCommand(int section,int command) {
    if(section<0||section>5||command<=0)return;
    if(command>=100){applySetting(section,command,owner->read());return;}
    if(section>=4)return;
    static constexpr int ids[4][13]={{0,1,24,Engine1,147,148,149,150,151,152,RasterFirst,-1,-1},
      {2,3,25,Engine2,153,154,155,156,157,158,RasterFirst+1,-1,-1},{9,10,11,12,Curve1,Velocity1,13,14,Eg1Shape,Eg1Range,-1,-1,-1},
      {15,16,17,18,Curve2,Velocity2,19,20,Eg2Shape,Eg2Range,Loop2,Eg2Sync,Eg2Rate}};
    int count=section<2?11:section==2?10:13,kind=section<2?1:2;
    auto state=owner->read();
    auto change=[&](int id,double value){owner->begin(id);edit(id,value);owner->end(id);};
    if(command==1) { copied.kind=kind;copied.count=count;for(int i=0;i<count;++i)copied.values[i]=state[ids[section][i]];return; }
    if(command==4) { for(int i=0;i<11;++i){change(ids[0][i],state[ids[1][i]]);change(ids[1][i],state[ids[0][i]]);}return; }
    if(command==2 || command==3) {
      int target=command==3?(section^1):section,n=target<2?11:target==2?10:13;
      for(int i=0;i<n;++i)if(ids[target][i]>=0)change(ids[target][i],i<copied.count?copied.values[i]:defaultFor(ids[target][i],state));
      return;
    }
    auto random=[&]{randomSeed^=randomSeed<<13;randomSeed^=randomSeed>>17;randomSeed^=randomSeed<<5;return (randomSeed>>8)/16777216.;};
    for(int i=0;i<count;++i) {
      int id=ids[section][i]; double value=state[id];
      if(command==5)value=defaultFor(id,state);
      else if(command==6)value=random();
      else {
        double amount=command==10?.05:command==11?.1:command==12?.2:.4;
        if(stepsFor(id)) { if(random()<amount)value=random(); }
        else value+=(random()*2-1)*amount;
      }
      if(command!=5&&id>=OscSourceFirst&&id<PositionRouteFirst){int field=(id-OscSourceFirst)%6;
        if(field==0&&value>=.75){auto doc=owner->readAssets?owner->readAssets():table::Document{};bool populated=false;for(const auto&t:doc.slots)populated|=bool(t);if(!populated)value=.5;}
        if(field==1){const auto&tables=table::factoryBank().tables;value=tables[std::min(tables.size()-1,size_t(value*tables.size()))].id/65535.;}
        if(field==2){auto doc=owner->readAssets?owner->readAssets():table::Document{};std::vector<int>occupied;for(int slot=0;slot<16;++slot)if(doc.slots[slot])occupied.push_back(slot);if(occupied.empty())value=state[id];else value=occupied[std::min(occupied.size()-1,size_t(value*occupied.size()))]/15.;}
      }
      change(id,value);
    }
  }
  bool applyPatch(const State& s) {
    // Keep live MIDI controls; restore destination representations atomically.
    State patch=s,current=owner->read();
    const int performanceIds[]={30,31,AllNotesOff,AllSoundsOff,Pressure};
    for(int i:performanceIds)patch[i]=current[i];
    for(int i=0;i<Count;++i)patch[i]=stepped(i,patch[i]);
    bool transaction=bool(owner->restorePatch);
    if(transaction && !owner->restorePatch(patch)){
      MessageBoxW(window,L"The host did not provide the component connection needed to restore this expanded routing patch.",L"Xsynth 2000",MB_OK|MB_ICONERROR);return false;
    }
    for(int i=0;i<Count;++i) {
      if(i==30||i==31||i==AllNotesOff||i==AllSoundsOff||i==Pressure)continue;
      if(transaction && (legacyDestination(i)||expandedDestination(i)||(i>=DetuneRouteFirst&&i<PreFourLfoCount)||matrixSource(i)||sourceExtension(i)||arpSourceExtension(i)||morphBaseSource(i)||morphSourceExtension(i)))continue;
      owner->begin(i);edit(i,patch[i]);owner->end(i);
    }
    // Only the active representation becomes a host automation edit. Inactive
    // fallbacks are already restored by the transaction and must not override it.
    if(transaction)for(int slot=0;slot<6;++slot){
      int id=patch[DetuneRouteFirst+slot]>=.5?DetuneRouteFirst+slot:
        patch[ExpandedDestinationFirst+slot]>0?ExpandedDestinationFirst+slot:legacyDestinationId(slot);
      owner->begin(id);edit(id,patch[id]);owner->end(id);
    }
    if(transaction)for(int base : {int(MorphSource),int(MorphYSource)}){int ext=morphExtensionId(base),id=patch[ext]>0?ext:base;owner->begin(id);edit(id,patch[id]);owner->end(id);}
    if(transaction)for(int slot=0;slot<MatrixSlots;++slot){int id=patch[ArpSourceFirst+slot]>0?ArpSourceFirst+slot:patch[SourceExtensionFirst+slot]>0?SourceExtensionFirst+slot:matrixId(slot);owner->begin(id);edit(id,patch[id]);owner->end(id);}
    return true;
  }
  bool importDssi() {
    PopupScope modal(*this);
    wchar_t path[MAX_PATH]{};OPENFILENAMEW f{sizeof f};
    f.hwndOwner=window;f.lpstrTitle=L"Import Xsynth-DSSI Bank...";
    f.lpstrFilter=L"Xsynth-DSSI banks (including extensionless banks)\0*.*\0\0";
    f.lpstrFile=path;f.nMaxFile=MAX_PATH;f.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_FILEMUSTEXIST;
    if(!GetOpenFileNameW(&f))return false;
    try {
      std::ifstream input(path,std::ios::binary|std::ios::ate);
      if(!input||input.tellg()<0||input.tellg()>dssi::MaxBytes) {
        MessageBoxW(window,L"Could not read bank (maximum 4 MiB).",XSYNTH_WIDE(XSYNTH_PRODUCT_NAME),MB_ICONERROR);return false;
      }
      std::string text(size_t(input.tellg()),'\0');input.seekg(0);
      if(!input.read(text.data(),text.size()))return false;
      auto bank=dssi::parse(text);
      if(!bank.error.empty()){MessageBoxW(window,dssi::wide(bank.error).c_str(),L"Xsynth-DSSI import",MB_ICONERROR);return false;}
      int selected=dssi::choose(window,bank);
      if(selected<0)return false;
      auto& entry=bank.entries[size_t(selected)];
      if(!applyPatch(entry.state))return false;
      presets.loaded(entry.state,entry.patch.name);
      importedName=dssi::wide(entry.patch.name);
      for(auto& c:importedName)if(c<32||wcschr(L"<>:\"/\\|?*",c))c=L'_';
      // Bank text and diagnostics die here; playback receives only normal State.
      return true;
    } catch(const std::exception&) {
      MessageBoxW(window,L"Could not import this bank.",XSYNTH_WIDE(XSYNTH_PRODUCT_NAME),MB_ICONERROR);
      return false;
    }
  }
  void loadMenu() {
    PopupScope modal(*this);
    HMENU menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,1,L"Load Patch...");
    AppendMenuW(menu,MF_STRING,2,L"Import Xsynth-DSSI Bank...");
    POINT point{z(ui::LoadPatch.x),z(ui::LoadPatch.y+ui::LoadPatch.h)};ClientToScreen(window,&point);
    UINT choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,point.x,point.y,0,window,nullptr);
    DestroyMenu(menu);
    if(choice==1)patch(false);else if(choice==2)importDssi();
  }
  bool patch(bool save) {
    PopupScope modal(*this);
    wchar_t path[MAX_PATH]{};
    if(save&&!importedName.empty())wcsncpy_s(path,importedName.c_str(),_TRUNCATE);
    OPENFILENAMEW f{sizeof f};
    f.hwndOwner = window;
    f.lpstrFilter = L"Xsynth 2000 presets\0*.XseDev\0Original Xsynth patches\0*.Xpatch\0\0";
    f.lpstrFile = path;
    f.nMaxFile = MAX_PATH;
    f.lpstrDefExt = L"XseDev";
    f.Flags =
        OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (!(save ? GetSaveFileNameW(&f) : GetOpenFileNameW(&f)))
      return false;
    if (save) {
      const wchar_t *extension=wcsrchr(path,L'.');
      if(extension&&_wcsicmp(extension,L".Xpatch")==0){auto s=owner->read();// Like other expansion features, appendix settings are dropped on export,
          // except the two that change what the classic knobs mean.
          if(s[Eg1Range]>=.5||s[Eg2Range]>=.5){MessageBoxW(window,L"This patch uses a x3 envelope time range, which the original Xpatch format cannot hold. Set Time range to x1 (right-click the EG panels) or save a native preset.",L"Xsynth 2000",MB_ICONERROR);return false;}
          if(s[oscParam(0,0)]||s[oscParam(1,0)]||s[RasterFirst]||s[RasterFirst+1]){MessageBoxW(window,L"ROM/USER/RASTER cannot be exported as an original Xpatch. Save a native preset.",L"Xsynth 2000",MB_ICONERROR);return false;}}
      auto document=owner->readAssets?owner->readAssets():table::Document{};
      if(extension&&_wcsicmp(extension,L".Xpatch")==0){
        auto state=owner->read();bool hasArp=bool(document.arp);
        for(const auto&name:document.arpNames)hasArp|=!name.text().empty();
        for(int i=ArpSourceFirst;i<ArpEnd;++i)hasArp|=state[i]!=extraDefault(i);
        hasArp|=state[MorphSourceExtension]!=0||state[MorphYSourceExtension]!=0;
        if(hasArp){MessageBoxW(window,L"ARP parameters or patterns cannot be held in the original Xpatch format. Save a native preset.",L"Xsynth 2000",MB_ICONERROR);return false;}
      }
      bool legacyPatch=extension&&_wcsicmp(extension,L".Xpatch")==0&&std::none_of(document.matrixTargets.begin(),document.matrixTargets.end(),[](uint8_t target){return target!=0;});
      auto exported=owner->read();if(exported[CutoffLaw]>=.5){exported[21]=cutoffFromHzLaw(exported[21]);exported[CutoffLaw]=0;} // Xpatch holds the classic cutoff
      auto b = legacyPatch ? exportPatch(exported) : encodeDocument(owner->read(),document);
      // Complete a sibling temporary file before replacing an existing preset.
      wchar_t temporary[MAX_PATH]{};
      auto directory=std::filesystem::path(path).parent_path().wstring();
      bool saved=false;
      if(GetTempFileNameW(directory.c_str(),L"XSE",0,temporary)) {
        HANDLE file=CreateFileW(temporary,GENERIC_WRITE,0,nullptr,TRUNCATE_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file!=INVALID_HANDLE_VALUE) {
          DWORD written=0;
          saved=WriteFile(file,b.data(),DWORD(b.size()),&written,nullptr)&&written==b.size()&&FlushFileBuffers(file);
          CloseHandle(file);
          if(saved)saved=MoveFileExW(temporary,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
        }
        if(!saved)DeleteFileW(temporary);
      }
      if (!saved)
        MessageBoxW(window, L"Could not save patch.", XSYNTH_WIDE(XSYNTH_PRODUCT_NAME), MB_ICONERROR);
      else {presets.loaded(owner->read(),std::filesystem::path(path).stem().u8string());importedName=std::filesystem::path(path).stem().wstring();InvalidateRect(window,nullptr,FALSE);}
      return saved;
    } else {
      std::ifstream in(path, std::ios::binary | std::ios::ate);
      if (!in || in.tellg()<8 || in.tellg()>table::MaxStateBytes) {
        MessageBoxW(window, L"Expected an original Xsynth patch or an Xsynth 2000 preset.", XSYNTH_WIDE(XSYNTH_PRODUCT_NAME), MB_ICONERROR);
        return false;
      }
      auto length=size_t(in.tellg());in.seekg(0);
      std::vector<uint8_t> b(length);
      in.read(reinterpret_cast<char *>(b.data()), length);
      State s;table::Document doc;
      if (!(length==209?importPatch(b,s):decodeDocument(b.data(),b.size(),s,doc))) {
        MessageBoxW(window, L"Invalid Xsynth patch data.", XSYNTH_WIDE(XSYNTH_PRODUCT_NAME), MB_ICONERROR);
        return false;
      }
      if(owner->restoreDocument){if(!owner->restoreDocument(s,doc))return false;}else if(!applyPatch(s))return false;
      presets.loaded(s,std::filesystem::path(path).stem().u8string());
      importedName=std::filesystem::path(path).stem().wstring();
      return true;
    }
  }
  int hit(int x,int y) { auto c=controlAt(x,y);return c?effectiveId(*c,shown()):-100; }
  static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto *self = reinterpret_cast<Impl *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
      self = static_cast<Impl *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
      SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
      self->window = w;
    }
    if (!self)
      return DefWindowProcW(w, msg, wp, lp);
    // A synchronous native popup owns all pointer events, not only right-click.
    if(self->modalActive&&(msg==WM_LBUTTONDOWN||msg==WM_LBUTTONUP||msg==WM_LBUTTONDBLCLK||
       msg==WM_RBUTTONDOWN||msg==WM_RBUTTONUP||msg==WM_RBUTTONDBLCLK||
       msg==WM_MOUSEMOVE||msg==WM_MOUSEWHEEL))return 0;
    if(self->swallowLeftRelease&&(msg==WM_LBUTTONDOWN||msg==WM_LBUTTONDBLCLK||msg==WM_LBUTTONUP)){
      if(msg==WM_LBUTTONUP){self->swallowLeftRelease=false;self->finishPointer();}return 0;
    }
    {LRESULT handled=0;if(self->patternBrowser.message(msg,wp,lp,handled))return handled;}
    {LRESULT handled=0;if(!self->modalActive&&self->bridge.message(msg,wp,lp,handled))return handled;} // preset overlay is modal
    switch (msg) {
    case WM_GETDLGCODE:
      if(self->arpMenu.isOpen()&&!self->aboutOpen)return DLGC_WANTALLKEYS;
      if(self->owner->morphPage==2&&!self->aboutOpen&&
         (wp==VK_F4||(wp=='B'&&GetKeyState(VK_CONTROL)<0)))return DLGC_WANTMESSAGE;
      break;
    case WM_DPICHANGED:
    case WM_DPICHANGED_AFTERPARENT:
      if (self->owner->dpiChanged)
        self->owner->dpiChanged();
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_PRINTCLIENT:
      self->render(self->shown());
      BitBlt(reinterpret_cast<HDC>(wp), 0, 0, self->width, self->height,
             self->dc, 0, 0, SRCCOPY);
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT) {
        POINT p{};
        GetCursorPos(&p);
        ScreenToClient(w, &p);
        bool clickable = contains(self->logoBounds(), p) ||
            self->aboutOpen;
        if(!self->aboutOpen){int x=self->unscaled(p.x),y=self->unscaled(p.y);for(auto b:{ui::PresetPrevious,ui::PresetField,ui::PresetNext,morphUi::Chip})if(x>=b.x&&x<b.x+b.w&&y>=b.y&&y<b.y+b.h)clickable=true;}
        if(!self->aboutOpen){
          int x=self->unscaled(p.x),y=self->unscaled(p.y)-48;
          if(self->owner->morphPage==2){
            const auto t=self->arpHit(self->arpView(),x,y);
            if(t.kind!=arpUi::TargetKind::None)clickable=t.kind!=arpUi::TargetKind::Blocked;
          }else for(int i=0;i<arpUi::TabCount;++i)if(arpUi::inside(arpUi::tabHit(i),x,y))clickable=true;
        }
        SetCursor(LoadCursor(nullptr, clickable ? IDC_HAND : IDC_ARROW));
        return TRUE;
      }
      break;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      auto target = BeginPaint(w, &ps);
      self->render(self->shown());
      BitBlt(target, 0, 0, self->width, self->height, self->dc, 0, 0, SRCCOPY);
      EndPaint(w, &ps);
      return 0;
    }
    case WM_TIMER:
      self->cancelStaleArpStroke();
      if(self->arpLearnUntil&&GetTickCount64()>=self->arpLearnUntil){self->arpLearnUntil=0;InvalidateRect(w,nullptr,FALSE);}
      {double oldTempo=self->guiTempo,oldRate=self->guiRate;self->updateClock();if(oldTempo!=self->guiTempo||oldRate!=self->guiRate)self->background.clear();}
      if(self->morphPending&&self->drag<0)self->flushMorph();
      if (self->last != self->shown()||self->background.empty()||self->morphKey()!=self->lastMorphKey||(self->owner->morphPage==2&&(self->arpMonitor().pack()&0x3ffffu)!=self->lastArpMonitor))
        InvalidateRect(w, nullptr, FALSE);
      return 0;
    case WM_LBUTTONDOWN: {
      POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      if(self->arpMenu.isOpen()&&!self->aboutOpen){self->arpPointerDown(self->unscaled(point.x),self->unscaled(point.y)-48);return 0;}
      if (contains(self->logoBounds(), point) && self->drag < 0) {
        self->finishPointer();
        self->aboutOpen = !self->aboutOpen;
        self->hoveredRouteControl=nullptr;
        InvalidateRect(w, nullptr, FALSE);
        return 0;
      }
      if (self->aboutOpen) {
        if(contains(self->themeBounds(),point)) {
          self->pressedAction=-3;SetCapture(w);
          self->changeTheme(theme::Id((unsigned(self->themeId)+1)%theme::Count),true);
          InvalidateRect(w,nullptr,FALSE);
          return 0;
        }
        if (contains(self->aboutLinkBounds(AboutUrl,ui::CreditY[2]), point)) {
          // Fixed HTTPS destination only; never interpret patch or host-supplied input.
          ShellExecuteW(w, L"open", AboutUrl, nullptr, nullptr, SW_SHOWNORMAL);
        } else if (contains(self->aboutLinkBounds(AboutEmail,ui::AboutEmailY),point)) {
          ShellExecuteW(w,L"open",AboutMailto,nullptr,nullptr,SW_SHOWNORMAL);
        } else {
          self->aboutOpen = false;
          InvalidateRect(w, nullptr, FALSE);
        }
        return 0; // No click-through to knobs, switches or patch actions.
      }
      int x = self->unscaled(GET_X_LPARAM(lp)), y = self->unscaled(GET_Y_LPARAM(lp)) - 48;
      auto inside=[&](Bounds b){return x>=b.x&&x<b.x+b.w&&y+48>=b.y&&y+48<b.y+b.h;};
      if(inside(ui::PresetPrevious)){self->bridge.step(-1);return 0;}
      if(inside(ui::PresetNext)){self->bridge.step(1);return 0;}
      if(inside(ui::PresetField)){self->bridge.openBrowser();return 0;}
      if(self->arpPointerDown(x,y))return 0;
      if(int m=self->moduleIconAt(x,y+48);m>=0){self->bridge.moduleMenu(m,x,y+48);return 0;}
      if(x>=ProtectX&&x<ProtectX+ProtectW&&y>=ProtectY&&y<ProtectY+ProtectH){
        if(self->owner->changeProtect)self->owner->changeProtect(!(self->owner->readProtect&&self->owner->readProtect()));
        self->pressedAction=-4;SetCapture(w);InvalidateRect(w,nullptr,FALSE);return 0;
      }
      if(self->morphPointerDown(x,y))return 0;
      if(self->deferVcoTableMenu(x,y))return 0;
      if(self->vcoAction(x,y,0)){InvalidateRect(w,nullptr,FALSE);return 0;}
      if(self->filterTab(x,y)>=0){self->selectFilter(self->filterTab(x,y));return 0;}
      if(self->lfoTab(x,y)>=0){self->selectLfo(self->lfoTab(x,y));return 0;}
      const auto *control=self->controlAt(x,y);
      if(control && (matrixSlot(control->id)>=0||control->id==Eg2Rate||control->id==DistMode||control->id==MorphSource||control->id==MorphYSource||control->id==MorphImpulse) && control->kind==ControlKind::Selector) {
        // Open on the completed opening click, not while its button is held.
        self->pendingMatrixMenu=control->id;SetCapture(w);return 0;
      }
      if(control && (control->kind==ControlKind::Selector || control->kind==ControlKind::Toggle)) {
        if(!isDropdown(*control,self->shown())){self->pressedParam=control->id;SetCapture(w);}
        self->select(*control);InvalidateRect(w,nullptr,FALSE);return 0;
      }
      auto id = self->hit(x, y);
      if (id >= 0) {
        self->drag = id;
        self->startY = GET_Y_LPARAM(lp);
        self->startX = GET_X_LPARAM(lp);
        self->draggingAmount=control && control->kind==ControlKind::Amount;
        self->amountAxis=0;
        self->startValue = self->manualValue(id);
        // Alt + drag: set this knob's B target directly, without EDIT mode.
        if(!self->owner->morphEdit&&(GetKeyState(VK_MENU)&0x8000)&&morph::kind(id)!=morph::Kind::Excluded){
          auto a=self->owner->read();self->morphBuild(a);int r=self->morphPlan.rowOf[id];
          self->morphAltPoint=1;self->startValue=r>=0?self->morphPlan.value[r][1]:a[id];
        }
        if(!self->morphOwns(id))self->beginManual(id);
        SetCapture(w);
        return 0;
      }
      for (auto &b : buttons)
        if (x >= b.x && x <= b.x + 104 && y >= b.y && y <= b.y + 24) {
          if (b.id < 0) {
            self->pressedAction = b.id;
            InvalidateRect(w, nullptr, FALSE);
            UpdateWindow(w);
            if(b.id==-2)self->bridge.save();else self->bridge.openBrowser();
            self->pressedAction = 0;
            InvalidateRect(w, nullptr, FALSE);
          } else {
            self->owner->begin(b.id);
            self->edit(b.id, self->shown()[b.id] >= .5 ? 0 : 1);
            self->owner->end(b.id);
          }
          break;
        }
      return 0;
    }
    case WM_RBUTTONUP:
      if(!self->aboutOpen && !self->modalActive && self->drag<0 && self->pendingMatrixMenu<0 && IsWindowEnabled(w)) {
        int x=self->unscaled(GET_X_LPARAM(lp)),y=self->unscaled(GET_Y_LPARAM(lp))-48;
        if(self->arpPressed)return 0;
        if(self->arpPointerDown(x,y,true))return 0;
        {const auto f=ui::PresetField;if(x>=f.x&&x<f.x+f.w&&y+48>=f.y&&y+48<f.y+f.h){self->bridge.nameMenu(x,y+48);return 0;}}
        if(self->vcoAction(x,y,0,true)){
          self->pressedParam=-1;if(GetCapture()==w)ReleaseCapture();InvalidateRect(w,nullptr,FALSE);return 0;
        }
        if(self->lfoTab(x,y)>=0||self->filterTab(x,y)>=0)return 0; // tabs never open the panel menu
        const auto *c=self->controlAt(x,y);
        if(c&&(c->kind==ControlKind::Selector||c->kind==ControlKind::Toggle)) {
          self->select(*c,-1);InvalidateRect(w,nullptr,FALSE);return 0;
        }
        self->sectionMenu(GET_X_LPARAM(lp),GET_Y_LPARAM(lp));
      }
      return 0;
    case WM_MOUSELEAVE:
      if(self->hoveredRouteControl){self->hoveredRouteControl=nullptr;InvalidateRect(w,nullptr,FALSE);}
      return 0;
    case WM_MOUSEMOVE:
      if(!self->aboutOpen&&self->arpMove(self->unscaled(GET_X_LPARAM(lp)),self->unscaled(GET_Y_LPARAM(lp))-48,bool(wp&MK_SHIFT)))return 0;
      if(self->drag<0 && !self->aboutOpen&&self->owner->morphPage==0)self->hoverRoutes(POINT{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
      if (self->aboutOpen)
        return 0;
      if (self->drag >= 0) {
        int dx=GET_X_LPARAM(lp)-self->startX,dy=self->startY-GET_Y_LPARAM(lp);
        if(self->draggingAmount && !self->amountAxis) {
          if(std::max(std::abs(dx),std::abs(dy))<std::max(2,self->z(3)))return 0;
          self->amountAxis=std::abs(dx)>=std::abs(dy)?1:2;
        }
        double value = self->startValue +
            (self->draggingAmount && self->amountAxis==1 ? dx : dy) /
            ((self->draggingAmount ? 200 : 150)*self->scale*((wp & MK_SHIFT) ? 10 : 1));
        if(self->drag>=LfoFeaturesFirst&&self->drag<LfoFeaturesEnd&&(self->drag-LfoFeaturesFirst)%5<2&&self->owner->read()[lfoParam((self->drag-LfoFeaturesFirst)/5,4)]>=.5&&!(wp&MK_SHIFT))value=std::round(value*30)/30.;
        double amountPitch=self->draggingAmount?amountInput::range(self->owner->read(),self->drag,self->matrixTargetSnapshot()):0.;
        if(self->draggingAmount&&amountPitch)value=amountInput::drag(self->startValue,self->amountAxis==1?dx:dy,self->scale,bool(wp&MK_SHIFT),amountPitch);
        // Manual coarse Pitch edits only: 48 semitones span normalized [0,1].
        // Imported/state/automation values and Shift fine edits remain continuous.
        if ((self->drag == 0 || self->drag == 2) && !(wp & MK_SHIFT))
          value = std::round(value * 48.0) / 48.0;
        if (self->drag == 21 || self->drag == VcfBCutoff)
          value = cutoffKnob(self->owner->read(), self->startValue, value - self->startValue);
        self->editManual(self->drag, value);
      }
      return 0;
    case WM_LBUTTONUP:
      if(self->arpPointerUp(self->unscaled(GET_X_LPARAM(lp)),self->unscaled(GET_Y_LPARAM(lp))-48,bool(wp&MK_SHIFT)))return 0;
      if(self->morphPointerUp())return 0;
      if(self->pendingVcoTableMenu>=0){
        int o=self->pendingVcoTableMenu;self->pendingVcoTableMenu=-1;
        if(GetCapture()==w)ReleaseCapture();
        int x=self->unscaled(GET_X_LPARAM(lp)),y=self->unscaled(GET_Y_LPARAM(lp))-48;
        if(self->vcoTableAt(x,y)==o)self->vcoAction(x,y,0);
        return 0;
      }
      if(self->pendingMatrixMenu>=0) {
        int id=self->pendingMatrixMenu;self->pendingMatrixMenu=-1;
        if(GetCapture()==w)ReleaseCapture();
        const auto *c=self->controlAt(self->unscaled(GET_X_LPARAM(lp)),self->unscaled(GET_Y_LPARAM(lp))-48);
        if(c&&c->id==id)self->select(*c);return 0;
      }
      if(self->pressedParam>=0){self->pressedParam=-1;if(GetCapture()==w)ReleaseCapture();InvalidateRect(w,nullptr,FALSE);}
      if(self->pressedAction==-3||self->pressedAction==-4){self->pressedAction=0;ReleaseCapture();InvalidateRect(w,nullptr,FALSE);}
      if (self->drag >= 0) {
        if(!self->morphOwns(self->drag))self->endManual(self->drag);
        self->drag = -100;self->morphAltPoint=0;self->flushMorph();
        ReleaseCapture();
      }
      return 0;
    case WM_CAPTURECHANGED:
      if(self->arpPressed){self->arpCancel();InvalidateRect(w,nullptr,FALSE);}
      self->pendingMatrixMenu=-1;self->pendingVcoTableMenu=-1;self->pressedParam=-1;self->swallowLeftRelease=false;
      if(self->pressedAction==-3||self->pressedAction==-4){self->pressedAction=0;InvalidateRect(w,nullptr,FALSE);}
      if(self->morphPressed){int code=self->morphPressed;self->morphPressed=0;if(code>=41&&code<=43&&!self->morphLatch&&self->morphHold>=0){self->morphHold=-1;self->morphAudition();}InvalidateRect(w,nullptr,FALSE);}
      if (self->drag >= 0) {
        if(!self->morphOwns(self->drag))self->endManual(self->drag);
        self->drag = -100;self->morphAltPoint=0;self->flushMorph();
      }
      return 0;
    case WM_CANCELMODE:
    case WM_KILLFOCUS:
      self->swallowLeftRelease=false;self->finishPointer();
      break;
    case WM_MOUSEWHEEL: {
      if (self->aboutOpen)
        return 0;
      const int wheelDelta=GET_WHEEL_DELTA_WPARAM(wp),selectorStep=selectorWheelStep(wheelDelta);
      if(!wheelDelta)return 0;
      POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      ScreenToClient(w, &pt);
      if(self->arpWheel(self->unscaled(pt.x),self->unscaled(pt.y)-48,selectorStep))return 0;
      if(self->morphWheel(self->unscaled(pt.x),self->unscaled(pt.y)-48,selectorStep))return 0;
      if(self->vcoAction(self->unscaled(pt.x),self->unscaled(pt.y)-48,selectorStep)){InvalidateRect(w,nullptr,FALSE);return 0;}
      int id = self->hit(self->unscaled(pt.x), self->unscaled(pt.y) - 48);
      if (id >= 0) {
        if(features::isFeatureSelector(id)){const auto*c=self->controlAt(self->unscaled(pt.x),self->unscaled(pt.y)-48);self->featureSelect(*c,selectorStep,true);InvalidateRect(w,nullptr,FALSE);return 0;}
        if(id==Voices){auto state=self->shown();if(selectorStep)self->chooseVoices(std::clamp(voiceChoice(state)+selectorStep,0,5));return 0;}
        if(id>=LfoFeaturesFirst&&id<LfoFeaturesEnd&&(id-LfoFeaturesFirst)%5<2&&self->shown()[lfoParam((id-LfoFeaturesFirst)/5,4)]>=.5){auto s=self->shown();self->owner->begin(id);self->edit(id,std::clamp(std::round(s[id]*30)+double(wheelDelta)/WHEEL_DELTA,0.,30.)/30.);self->owner->end(id);return 0;}
        if(lfoBase(id)==LfoPhase){auto s=self->shown();self->chooseLfoRun(id,std::clamp(lfoRunChoice(s,lfoOwner(id))+selectorStep,0,6));return 0;}
        if(lfoBase(id)==26){
          const auto *control=self->controlAt(self->unscaled(pt.x),self->unscaled(pt.y)-48);
          auto state=self->shown();int delta=GET_WHEEL_DELTA_WPARAM(wp);
          if(delta)self->chooseLfoShape(id,std::clamp(self->lfoShapeIndex(id,state)+selectorStep,0,selectorCount(*control,state)-1));
          return 0;
        }
        if(morphBaseSource(id)){
          auto state=self->shown();int next=std::clamp(effectiveMorphSource(state,id)+selectorStep,0,MorphUiSourceCount-1);
          writeMorphSource([&](int p,double v){self->owner->begin(p);self->edit(p,v);self->owner->end(p);},id,next);return 0;
        }
        if(matrixSource(id)){
          auto state=self->shown();int slot=matrixSlot(id),position=std::clamp(sourceMenu::position(effectiveSource(state,slot))+selectorStep,0,SourceCount-1),next=sourceMenu::identity(position);
          const int target=self->matrixRouteDestination(state,slot);
          while(!matrixSourceAllowed(target,next)){int p=position+selectorStep;if(p<0||p>=SourceCount)return 0;position=p;next=sourceMenu::identity(position);}
          auto change=[&](int p,double v){self->owner->begin(p);self->edit(p,v);self->owner->end(p);};
          writeSource([&](int p,double v){change(p,v);},slot,next);return 0;
        }
        if(matrixDestination(id)){
          self->wheelPitchId=-1;self->wheelPitchDestination=-1;self->wheelPitchRemainder=0;
          auto state=self->shown();int slot=matrixSlot(id),was=self->matrixRouteDestination(state,slot),next=destinationMenu::step(was,selectorStep);
          auto change=[&](int p,double v){self->owner->begin(p);self->edit(p,v);self->owner->end(p);};
          if(documentMatrixTarget(next)){if(self->owner->setMatrixDestination)self->owner->setMatrixDestination(slot,next);return 0;}
          if(documentMatrixTarget(was)&&self->owner->setMatrixDestination&&!self->owner->setMatrixDestination(slot,0))return 0;
          change(LfoTargetFirst+slot,lfoTargetIndex(next)/3.);next=lfoTargetBase(next);
          change(SustainRouteFirst+slot,next>=46?(next-45)/2.:0.);if(next>=46)return 0;
          change(BFilterRouteFirst+slot,next>=44?(next-43)/2.:0.);if(next>=44)return 0;
          change(PositionRouteFirst+slot,next>=42?(next-41)/2.:0.);if(next>=42)return 0;
          if(slot>=6){change(id,next/41.);return 0;}
          change(DetuneRouteFirst+slot,next==41?1.:0.);if(next==41)return 0;
          if(next<LegacyDestinationCount){change(ExpandedDestinationFirst+slot,0);change(id,next/double(LegacyDestinationCount-1));}else change(ExpandedDestinationFirst+slot,(next+1)/41.);return 0;
        }
        self->beginManual(id);
        double value=self->manualValue(id),direction=GET_WHEEL_DELTA_WPARAM(wp)/double(WHEEL_DELTA);
        const auto*wheelControl=self->controlAt(self->unscaled(pt.x),self->unscaled(pt.y)-48);
        if(wheelControl&&(wheelControl->kind==ControlKind::Selector||wheelControl->kind==ControlKind::Toggle))direction=-direction;
        if(self->drag>=LfoFeaturesFirst&&self->drag<LfoFeaturesEnd&&(self->drag-LfoFeaturesFirst)%5<2&&self->owner->read()[lfoParam((self->drag-LfoFeaturesFirst)/5,4)]>=.5&&!(wp&MK_SHIFT))value=std::round(value*30)/30.;
        double amountPitch=matrixSlot(id)>=0?amountInput::range(self->owner->read(),id,self->matrixTargetSnapshot()):0.;
        if(amountPitch){auto state=self->owner->read();int destination=self->matrixRouteDestination(state,matrixSlot(id));bool fine=bool(GET_KEYSTATE_WPARAM(wp)&MK_SHIFT);
          if(self->wheelPitchId!=id||self->wheelPitchDestination!=destination||self->wheelPitchFine!=fine){self->wheelPitchId=id;self->wheelPitchDestination=destination;self->wheelPitchFine=fine;self->wheelPitchRemainder=0;}
          if(fine)value=amountInput::wheel(value,direction,true,amountPitch);
          else{self->wheelPitchRemainder+=GET_WHEEL_DELTA_WPARAM(wp);int ticks=self->wheelPitchRemainder/WHEEL_DELTA;self->wheelPitchRemainder%=WHEEL_DELTA;if(ticks)value=amountInput::wheel(value,ticks,false,amountPitch);}
        }
        else if((id==0||id==2)&&!(GET_KEYSTATE_WPARAM(wp)&MK_SHIFT)){if(self->wheelPitchId!=id){self->wheelPitchId=id;self->wheelPitchRemainder=0;}self->wheelPitchRemainder+=GET_WHEEL_DELTA_WPARAM(wp);int ticks=self->wheelPitchRemainder/WHEEL_DELTA;self->wheelPitchRemainder%=WHEEL_DELTA;if(ticks)value=std::clamp(std::round(value*48-24)+ticks,-24.,24.)/48+.5;}
        else if(id==21||id==VcfBCutoff)value=cutoffKnob(self->owner->read(),value,direction*((GET_KEYSTATE_WPARAM(wp)&MK_SHIFT)?.001:.01));
        else {if(matrixSlot(id)>=0&&id==matrixId(matrixSlot(id),2)){self->wheelPitchId=-1;self->wheelPitchDestination=-1;self->wheelPitchRemainder=0;}value+=direction*(stepsFor(id)?1./stepsFor(id):(GET_KEYSTATE_WPARAM(wp)&MK_SHIFT)?.001:.01);}
        self->editManual(id,value);
        self->endManual(id);
      }
      return 0;
    }
    case WM_LBUTTONDBLCLK: {
      // CS_DBLCLKS replaces the second DOWN of two rapid physical clicks.
      // Discrete actions still activate once per click; continuous controls
      // retain their existing double-click-to-default gesture.
      int x=self->unscaled(GET_X_LPARAM(lp)),y=self->unscaled(GET_Y_LPARAM(lp))-48;
      if(!self->aboutOpen&&self->arpPointerDown(x,y))return 0;
      if(!self->aboutOpen&&self->deferVcoTableMenu(x,y))return 0;
      if(!self->aboutOpen&&self->vcoAction(x,y,0)){InvalidateRect(w,nullptr,FALSE);return 0;}
      if(!self->aboutOpen&&self->lfoTab(x,y)>=0){self->selectLfo(self->lfoTab(x,y));return 0;}
      const auto* control=self->controlAt(x,y);
      if(self->aboutOpen||y<0||(x>=ProtectX&&x<ProtectX+ProtectW&&y>=ProtectY&&y<ProtectY+ProtectH)||(control&&(control->kind==ControlKind::Selector||control->kind==ControlKind::Toggle)))
        return proc(w,WM_LBUTTONDOWN,wp,lp);
      int id =
          self->hit(self->unscaled(GET_X_LPARAM(lp)), self->unscaled(GET_Y_LPARAM(lp)) - 48);
      if(id>=0&&(GetKeyState(VK_MENU)&0x8000)&&morph::kind(id)!=morph::Kind::Excluded){
        auto set=self->morphSet();if(set.overlays[std::max(1,self->owner->morphEdit)-1].erase(id)){self->storeMorph(set);self->flushMorph();}return 0;
      }
      if (id >= 0) {
        self->beginManual(id);
        {auto state=self->owner->read();self->editManual(id,id==DistDrive?(defaultFor(DistDrive,state)+defaultFor(DriveExtension,state))*.5:defaultFor(id,state));}
        self->endManual(id);
        if(id==26) {
          self->owner->begin(LfoRandom);self->edit(LfoRandom,0);self->owner->end(LfoRandom);
        }
      }
      return 0;
    }
    case WM_KEYDOWN:
      if(self->arpKeyDown(wp))return 0;
      if(wp==VK_ESCAPE&&(self->owner->morphEdit>0||self->morphHold>=0)){self->exitMorphEdit();return 0;}
      break;
    case WM_DESTROY:
      KillTimer(w, 1);
      self->window = nullptr;
      return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
  }
};
Editor::Editor(const wchar_t *key) : impl(std::make_unique<Impl>(this,key)) {}
void Editor::setTheme(theme::Id id){impl->themeOverride=true;impl->changeTheme(id,false);}
void Editor::factoryPreset(int index){impl->factoryPreset(index);}
theme::Id Editor::currentTheme() const {return impl->themeId;}
Editor::~Editor() { close(); }
HWND Editor::open(HWND parent, int w, int h) {
  if(!impl->themeOverride && !impl->preferenceKey.empty())impl->changeTheme(theme::load(impl->preferenceKey.c_str()),false);
  WNDCLASSW cls{};
  cls.hInstance = module();
  cls.lpfnWndProc = Impl::proc;
  cls.lpszClassName = L"XsynthExpansionDevEditor";
  cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
  cls.style = CS_DBLCLKS;
  RegisterClassW(&cls);
  impl->refreshControls();
  impl->width = w;
  impl->height = h;
  impl->prepare();
  auto hwnd = CreateWindowExW(0, cls.lpszClassName, XSYNTH_WIDE(XSYNTH_PRODUCT_NAME), WS_CHILD | WS_VISIBLE, 0, 0, w, h,
                              parent, nullptr, module(), impl.get());
  if (hwnd)
    SetTimer(hwnd, 1, 33, nullptr);
  return hwnd;
}
void Editor::close() {
  if(impl->patternBrowser.view.opened)impl->patternBrowser.close();
  impl->arpCancel();impl->arpExpanded=false;
  impl->flushMorph();
  if((morphEdit>0||impl->morphHold>=0)&&auditionMorph)auditionMorph(-1);
  morphEdit=0;impl->morphHold=-1;impl->morphLatch=false;
  impl->programmer.reset();
  impl->aboutOpen = false;
  impl->hoveredRouteControl=nullptr;
  if (impl->window) {
    if (impl->drag >= 0) {
      if(!impl->morphOwns(impl->drag))end(impl->drag);
      impl->drag = -100;
    }
    DestroyWindow(impl->window);
  }
  // A DLL's window classes must not outlive its window procedures. If another
  // view is open, this fails harmlessly; the last view unregisters the class.
  UnregisterClassW(L"XsynthExpansionDevEditor", module());
  impl->release();
  impl->background.clear();impl->background.shrink_to_fit();
}
void Editor::resize(int w, int h) {
  if (w <= 0 || h <= 0 || (impl->dc && w==impl->width && h==impl->height))
    return;
  impl->hoveredRouteControl=nullptr;
  impl->width = w;
  impl->height = h;
  impl->prepare();
  if (impl->window) {
    SetWindowPos(impl->window, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOMOVE);
    InvalidateRect(impl->window, nullptr, FALSE);
  }
}
bool Editor::snapshot(const wchar_t *path, int percent, bool dithering, bool about) {
  impl->refreshControls();
  if(impl->dithering!=dithering){impl->dithering=dithering;impl->background.clear();}
  resize(NativeWidth * percent / 100, NativeHeight * percent / 100);
  const bool previousAbout = impl->aboutOpen;
  impl->aboutOpen = about;
  impl->render(impl->shown());
  impl->aboutOpen = previousAbout;
  Gdiplus::Bitmap b(impl->image, nullptr);
  UINT size = 0, count = 0;
  Gdiplus::GetImageEncodersSize(&count, &size);
  std::vector<uint8_t> bytes(size);
  auto codecs = reinterpret_cast<Gdiplus::ImageCodecInfo *>(bytes.data());
  Gdiplus::GetImageEncoders(count, size, codecs);
  for (UINT i = 0; i < count; ++i)
    if (std::wcscmp(codecs[i].MimeType, L"image/png") == 0)
      return b.Save(path, &codecs[i].Clsid, nullptr) == Gdiplus::Ok;
  return false;
}
bool Editor::snapshotProgrammer(const wchar_t*path,int oscillator){
  if(!impl->programmer)impl->programmer=std::make_unique<WaveProgrammer>(*this);
  impl->programmer->open(impl->window,oscillator,false);HBITMAP bitmap=impl->programmer->capture();
  bool ok=false;{Gdiplus::Bitmap image(bitmap,nullptr);UINT count=0,size=0;Gdiplus::GetImageEncodersSize(&count,&size);std::vector<uint8_t>bytes(size);auto codecs=reinterpret_cast<Gdiplus::ImageCodecInfo*>(bytes.data());Gdiplus::GetImageEncoders(count,size,codecs);for(UINT n=0;n<count;++n)if(!std::wcscmp(codecs[n].MimeType,L"image/png"))ok=image.Save(path,&codecs[n].Clsid,nullptr)==Gdiplus::Ok;}
  DeleteObject(bitmap);return ok;
}
} // namespace xs

