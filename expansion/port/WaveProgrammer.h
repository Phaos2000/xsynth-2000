// GPL-2.0-or-later. WAVE PROGRAMMER (wavetable editor phase 1): one 688x492
// window with BROWSE / EDIT / IMPORT / BAKE tabs on a shared grid
// (ProgrammerGrid.h). The parent paints everything except native controls
// into one back buffer; children are owner-drawn buttons and selectors.
// File work, analysis and table preparation run on ProgrammerWorker.
#pragma once
#include "Editor.h"
#include "WaveImport.h"
#include "WaveAnalyze.h"
#include "WaveConvert.h"
#include "WaveResynth.h"
#include "WaveBake.h"
#if __has_include("MorphBake.h")
#include "MorphBake.h"           // morph thread: MORPH SWEEP bakes the patch's morph A > ... as frames
#define XS_MORPH_SWEEP 1
#else
#define XS_MORPH_SWEEP 0
#endif
#include "WaveKeyframes.h"
#include <optional>
#include <map>
#include <cstring>
#include "FactoryFamilies.h"
#include "RomMenu.h"
#include "DrawFrame.h"
#include "DrawTools.h"
#include "TableOps.h"
#include "WaveNoise.h"
#include "SelectorGeometry.h"
#include "ProgrammerGrid.h"
#include "ProgrammerWorker.h"
#include <commdlg.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <future>
#include <windowsx.h>
namespace xs {
class WaveProgrammer {
public:
  enum Tab {Browse,Edit,Import,Bake};
  // Control ids. Stable: tests and the main editor address controls by id.
  enum : int {
    IdVco1=1,IdBank=2,IdTable=3,IdSample=4,IdFrame=5,IdSlot=7,IdChoose=10,IdVco2=13,
    IdTabBrowse=20,IdTabEdit=21,IdDrawFrames=22,IdPoints=23,IdCopyFrame=24,IdTabImport=25,IdTabBake=26,IdTool=28,IdStamp=29,IdShape=90,IdTableOps=95,IdImportNoise=66,
    IdTransform=30,IdUndo=36,IdRedo=37,
    IdCopyTable=40,IdPrevious=41,IdNext=42,IdAudition=43,IdExport=44,IdRename=45,IdClear=46,IdPreviousFrame=47,IdNextFrame=48,
    IdChannel=50,IdDc=51,IdLevel=52,IdPitch=53,IdPhase=54,IdFrames=55,IdLayout=60,IdCancel=63,IdImport=64,
    IdBakeNote=70,IdBakeTime=71,IdBakeFrames=72,IdBakeLevel=73,IdBakePhase=74,IdBakeDc=75,IdBakeCapture=76,IdBakeSetA=77,IdBakeSetB=78,IdBake=79,IdBakeCancel=80,IdBakeStore=81,IdBakeMode=82,IdBakeCompare=83,IdBakeFreeze=84,
  };
private:
  using Rect=programmerGrid::Rect;
  Editor&owner;HWND window{};HINSTANCE instance{};HFONT font{},canvasFont{},titleFont{};
  int vco=0,dpi=96;Tab tab=Browse;
  HWND drawTool{},drawStamp{},tableOps{},bakeMode{},bakeCapture{},bakeNote{},bakeTime{},bakeFrames{},bakeLevel{},bakePhase{},bank{},list{},sample{},frame{},slot{},drawFrames{},drawResolution{},copyFrame{},channel{},level{},pitch{},phase{},frames{};
  struct Child{HWND window;Rect r;unsigned tabs;bool combo;};
  std::vector<Child> children;
  std::vector<int> listIds;
  std::wstring statusText;bool statusWarning=false;
  int z(int n)const{return programmerGrid::scaled(n,dpi);}
  Rect zr(Rect r)const{return programmerGrid::scaled(r,dpi);}
  static RECT win(Rect r){return {r.x,r.y,r.x+r.w,r.y+r.h};}
  void change(int id,double value){owner.begin(id);owner.change(id,value);owner.end(id);}
  void tableSource(int kind){owner.lastTableSource[vco]=kind;if(owner.read()[oscParam(vco,0)]!=0)change(oscParam(vco,0),kind/2.);}
  static std::wstring wide(const std::string&s){int n=MultiByteToWideChar(CP_UTF8,0,s.c_str(),int(s.size()),nullptr,0);std::wstring r(size_t(std::max(0,n)),L' ');if(n>0)MultiByteToWideChar(CP_UTF8,0,s.c_str(),int(s.size()),r.data(),n);return r;}
  static std::wstring upper(std::wstring s){for(auto&c:s)c=wchar_t(towupper(c));return s;}
  // UTF-8 name of at most 255 bytes, never cut inside a character (§12.8).
  static std::string tableName(const std::filesystem::path&file){auto s=file.stem().u8string();std::string name(s.begin(),s.end());
    return limitName(name.empty()?"IMPORT":name);}
  // Table names: at most 16 characters (UTF-8 safe), like a hardware patch name.
  static constexpr size_t MaxTableName=16;
  static std::string limitName(std::string name){size_t chars=0,i=0;while(i<name.size()){if((uint8_t(name[i])&0xC0)!=0x80){if(chars==MaxTableName)break;++chars;}++i;}name.resize(i);
    while(!name.empty()&&name.back()==' ')name.pop_back();return name;}

  // ------------------------------------------------------------- colours
  const theme::Style&style()const{return theme::style(owner.currentTheme());}
  static COLORREF ref(uint32_t rgb){auto c=theme::unpack(rgb);return RGB(int(c.r),int(c.g),int(c.b));}
  static uint32_t bgra(uint32_t rgb){return rgb&0xFFFFFF;}

  // ------------------------------------------------------------- back buffer
  // One 32-bpp DIB for the window (static layer) and one for the frame.
  // Rebuilt only on size, DPI or theme change; zero GDI objects per paint
  // apart from the cached pens below.
  struct Dib{HDC dc{};HBITMAP bitmap{};HGDIOBJ old{};uint32_t*pixels{};int w=0,h=0;
    void reset(){if(dc){SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);}dc={};bitmap={};pixels={};w=h=0;}
    void make(int width,int height){if(dc&&w==width&&h==height)return;reset();w=width;h=height;BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
      void*bits=nullptr;dc=CreateCompatibleDC(nullptr);bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);pixels=static_cast<uint32_t*>(bits);old=SelectObject(dc,bitmap);}
    void fill(RECT r,uint32_t rgb){r.left=std::max<LONG>(0,r.left);r.top=std::max<LONG>(0,r.top);r.right=std::min<LONG>(w,r.right);r.bottom=std::min<LONG>(h,r.bottom);GdiFlush();
      for(LONG y=r.top;y<r.bottom;++y)std::fill(pixels+size_t(y)*w+r.left,pixels+size_t(y)*w+r.right,bgra(rgb));}
    ~Dib(){reset();}
  } layer,frameBuffer,buttonFace;
  HPEN wavePen{},gridPen{},zeroPen{},dimPen{};uint64_t cacheKey=0;
  void releasePens(){for(HPEN*p:{&wavePen,&gridPen,&zeroPen,&dimPen})if(*p){DeleteObject(*p);*p=nullptr;}}
  uint64_t key()const{RECT r{};if(window)GetClientRect(window,&r);return (uint64_t(unsigned(owner.currentTheme()))<<48)^(uint64_t(dpi)<<32)^(uint64_t(r.right)<<16)^uint64_t(r.bottom);}
  void bevel(HDC dc,RECT r,bool sunken){
    auto line=[&](int x0,int y0,int x1,int y1,uint32_t c){HGDIOBJ old=SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,ref(c));MoveToEx(dc,x0,y0,nullptr);LineTo(dc,x1,y1);SelectObject(dc,old);};
    const auto&s=style();uint32_t light=sunken?s.bevelShadow:s.bevelHighlight,dark=sunken?s.bevelHighlight:s.bevelShadow;
    for(int k=0;k<std::max(1,z(1));++k){line(r.left+k,r.bottom-1-k,r.left+k,r.top+k,light);line(r.left+k,r.top+k,r.right-1-k,r.top+k,light);
      line(r.right-1-k,r.top+k,r.right-1-k,r.bottom-1-k,dark);line(r.left+k,r.bottom-1-k,r.right-k,r.bottom-1-k,dark);}
  }
  void buildStatic(){
    RECT client;GetClientRect(window,&client);layer.make(client.right,client.bottom);frameBuffer.make(client.right,client.bottom);
    const auto&s=style();int steps=std::max(2,s.gradientSteps);GdiFlush();
    for(int y=0;y<layer.h;++y){double t=std::floor(double(y)/std::max(1,layer.h-1)*(steps-1))/(steps-1);auto c=theme::blend(theme::unpack(s.panelTop),theme::unpack(s.panelBottom),t);
      std::fill(layer.pixels+size_t(y)*layer.w,layer.pixels+size_t(y+1)*layer.w,bgra(theme::pack(c)));}
    // Wells: canvas, strip cells, status line, title and position readouts.
    auto well=[&](Rect r,uint32_t face){RECT w=win(zr(r));layer.fill(w,face);bevel(layer.dc,w,true);};
    well(programmerGrid::canvas(),s.fieldFace);well(programmerGrid::status(),s.fieldFace);well(programmerGrid::position(),s.fieldFace);
    for(int i=0;i<programmerGrid::StripCells;++i)well(programmerGrid::stripCell(i),s.fieldFace);
    releasePens();wavePen=CreatePen(PS_SOLID,std::max(1,z(1)),ref(s.activePrimary));gridPen=CreatePen(PS_SOLID,1,ref(mix(s.fieldFace,s.primaryText,.12)));
    zeroPen=CreatePen(PS_SOLID,1,ref(mix(s.fieldFace,s.primaryText,.35)));dimPen=CreatePen(PS_SOLID,1,ref(mix(s.fieldFace,s.activePrimary,.55)));
    // Button face: one cached 1-pixel-wide gradient, stretched per button.
    int h=z(programmerGrid::Row);buttonFace.make(1,h*2);GdiFlush();
    for(int y=0;y<h;++y){auto c=theme::blend(theme::unpack(s.selectorTop),theme::unpack(s.selectorBottom),double(y)/std::max(1,h-1));buttonFace.pixels[y]=bgra(theme::pack(c));buttonFace.pixels[h+y]=bgra(s.selectorPressed);}
    cacheKey=key();
  }
  // Ink: the columns the text really paints, measured by drawing it once off screen with the window's
  // font (advance widths under-report the drawn width by a few pixels, so centring on them drifts).
  struct Ink{int left=0,width=0;};
  mutable std::map<std::wstring,Ink> inkCache;
  Ink ink(const std::wstring&t,HFONT face)const{if(t.empty()||!face)return {};const std::wstring key=std::to_wstring(reinterpret_cast<uintptr_t>(face))+L"|"+t;auto f=inkCache.find(key);if(f!=inkCache.end())return f->second;
    HDC m=CreateCompatibleDC(nullptr);HGDIOBJ of=SelectObject(m,face);SIZE e{};GetTextExtentPoint32W(m,t.c_str(),int(t.size()),&e);const int pad=z(8),w=int(e.cx)+int(e.cx)/4+2*pad,h=std::max(1,int(e.cy));
    BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof bi.bmiHeader;bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=-h;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;void*bits=nullptr;
    HBITMAP b=CreateDIBSection(m,&bi,DIB_RGB_COLORS,&bits,nullptr,0);Ink out{0,int(e.cx)};
    if(b&&bits){HGDIOBJ ob=SelectObject(m,b);std::memset(bits,0,static_cast<size_t>(w)*static_cast<size_t>(h)*4);SetBkMode(m,TRANSPARENT);SetTextColor(m,RGB(255,255,255));RECT q{pad,0,w,h};
      DrawTextW(m,t.c_str(),-1,&q,DT_LEFT|DT_TOP|DT_SINGLELINE|DT_NOPREFIX|DT_NOCLIP);GdiFlush();auto px=static_cast<const uint32_t*>(bits);int lo=w,hi=-1;
      for(int x=0;x<w;++x)for(int y=0;y<h;++y)if(px[static_cast<size_t>(y)*static_cast<size_t>(w)+static_cast<size_t>(x)]&0xFFFFFFu){lo=std::min(lo,x);hi=std::max(hi,x);break;}
      if(hi>=lo)out={lo-pad,hi-lo+1};SelectObject(m,ob);}
    if(b)DeleteObject(b);SelectObject(m,of);DeleteDC(m);if(inkCache.size()>512)inkCache.clear();inkCache[key]=out;return out;}
  // Text that does not fit is cut at a whole glyph and ends in '...' (by ink, so it never stops mid-letter).
  std::wstring fit(HDC dc,std::wstring t,int width)const{HFONT face=HFONT(GetCurrentObject(dc,OBJ_FONT));auto right=[&](const std::wstring&u){auto k=ink(u,face);return k.left+k.width;};if(right(t)<=width)return t;
    while(!t.empty()){t.pop_back();while(!t.empty()&&t.back()==L' ')t.pop_back();std::wstring u=t+L"...";if(right(u)<=width)return u;}return t;}
  // Places text by its ink: left ink edge at the box's left, right ink edge at its right, or ink centre on the box centre.
  void place(HDC dc,RECT box,const std::wstring&t,UINT align)const{auto shown=fit(dc,t,box.right-box.left);auto k=ink(shown,HFONT(GetCurrentObject(dc,OBJ_FONT)));int x=box.left-k.left;
    if(align&DT_RIGHT)x=box.right-(k.left+k.width);else if(align&DT_CENTER)x=(box.left+box.right)/2-(k.left+k.width/2);
    RECT q{x,box.top,x+k.left+k.width+z(16),box.bottom};DrawTextW(dc,shown.c_str(),-1,&q,DT_LEFT|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_NOCLIP);}
  // Canvas text (readouts, hints, chart labels) uses the larger canvas font; controls and status use the control font.
  void ctext(HDC dc,Rect r,const std::wstring&t,uint32_t colour,UINT align=DT_LEFT,int pad=programmerGrid::TextPad){text(dc,r,t,colour,align,pad,canvasFont);}
  void text(HDC dc,Rect r,const std::wstring&t,uint32_t colour,UINT align=DT_LEFT,int pad=programmerGrid::TextPad,HFONT face=nullptr){RECT box=win(zr(r));box.left+=z(pad);box.right-=z(pad);SetTextColor(dc,ref(colour));SetBkMode(dc,TRANSPARENT);
    HGDIOBJ old=SelectObject(dc,face?face:font);place(dc,box,t,align);SelectObject(dc,old);}

  // ------------------------------------------------------------- table state
  const table::Table*current(table::Document&users)const{
    users=owner.readAssets?owner.readAssets():table::Document{};int index=int(SendMessageW(list,CB_GETCURSEL,0,0));
    if(selectedSource()==0&&index>=0&&index<int(listIds.size()))return &table::factoryBank().tables[listIds[index]];
    if(selectedSource()==1&&index>=0&&index<16&&users.slots[index])return &users.slots[index]->playback;
    return nullptr;}
  int selectedSource()const{return SendMessageW(bank,CB_GETCURSEL,0,0)==LRESULT(std::size(table::FamilyNames))?1:0;}
  int selectedSlot()const{return int(SendMessageW(slot,CB_GETCURSEL,0,0));}
  int importTarget()const{auto s=owner.read();return discrete(oscParam(vco,2),s[oscParam(vco,2)]);}
  float position()const{return float(owner.read()[oscParam(vco,3)]);}
  int positionFrame(const table::Table&t)const{return std::clamp(int(std::lround(position()*(t.frames-1))),0,t.frames-1);}
  // One format everywhere: '  |  ' between status parts, 'N FRAMES \x00D7 M SAMPLES', 'FRAME n/N'.
  static std::wstring normalize(std::wstring u){auto all=[&](const std::wstring&a,const std::wstring&b){for(size_t p=0;(p=u.find(a,p))!=std::wstring::npos;p+=b.size())u.replace(p,a.size(),b);};
    while(u.find(L"   ")!=std::wstring::npos)all(L"   ",L"  ");all(L"  |  ",L" | ");all(L" | ",L"  |  ");all(L"  -  ",L" - ");all(L" - ",L"  -  ");
    all(L" FRAMES X ",L" FRAMES \x00D7 ");all(L" FRAMES x ",L" FRAMES \x00D7 ");all(L" FRAMES OF ",L" FRAMES \x00D7 ");all(L"-0.0 DB",L"0.0 DB");
    for(size_t p=0;(p=u.find(L" / ",p))!=std::wstring::npos;++p)if(p>0&&iswdigit(u[p-1])&&p+3<u.size()&&iswdigit(u[p+3]))u.replace(p,3,L"/");return u;}
  static std::wstring statusForm(std::wstring u){size_t c=u.find(L": ");if(c!=std::wstring::npos&&c<=16&&u.find(L"  |  ")>c&&std::all_of(u.begin(),u.begin()+ptrdiff_t(c),[](wchar_t k){return (k>=L'A'&&k<=L'Z')||k==L' '||k==L'>';}))u.replace(c,2,L"  |  ");return u;}
  // Every status line ends in the same target clause, so the user always sees where COPY/IMPORT/STORE writes.
  std::wstring targetClause()const{auto users=owner.readAssets?owner.readAssets():table::Document{};int target=importTarget();
    return L"TARGET VCO"+std::to_wstring(vco+1)+L", USER "+std::to_wstring(target+1)+(users.slots[target]?L" HOLDS '"+upper(wide(users.slots[target]->name))+L"'":L" IS EMPTY");}
  // Shape: STATE  |  detail  -  detail  |  TARGET ...
  void setStatus(const std::wstring&t0,bool warning=false){std::wstring t=normalize(statusForm(t0));const std::wstring bar=L"  |  ";
    if(auto first=t.find(bar);first!=std::wstring::npos)for(size_t at=t.find(bar,first+bar.size());at!=std::wstring::npos;at=t.find(bar,at+bar.size()))t.replace(at,bar.size(),L"  -  ");
    t+=bar+targetClause();statusText=normalize(t);if(warning&&statusText.rfind(L"! ",0)!=0)statusText=L"! "+statusText;statusWarning=warning;if(window){RECT r=win(zr(programmerGrid::status()));InvalidateRect(window,&r,FALSE);}}
  void setStatus(const char*t,bool warning=false){setStatus(upper(wide(t)),warning);}

  // ------------------------------------------------------------- controls
  HWND child(const wchar_t*kind,const wchar_t*label,int id,Rect r,unsigned tabs,DWORD style=0){
    bool combo=!std::wcscmp(kind,L"COMBOBOX");Rect s=zr(r);
    HWND c=CreateWindowExW(0,kind,label,WS_CHILD|WS_TABSTOP|style|(combo?(CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL):BS_OWNERDRAW),
      s.x,s.y,s.w,combo?s.h+z(220):s.h,window,HMENU(INT_PTR(id)),nullptr,nullptr);
    SendMessageW(c,WM_SETFONT,WPARAM(font),TRUE);if(combo)fitCombo(c,s.h);children.push_back({c,r,tabs,combo});
    if(combo){SetPropW(c,L"XsynthComboOwner",this);auto previous=SetWindowLongPtrW(c,GWLP_WNDPROC,LONG_PTR(&comboProc));SetPropW(c,L"XsynthComboProc",HANDLE(previous));}
    return c;}
  void fitCombo(HWND c,int height){SendMessageW(c,CB_SETITEMHEIGHT,WPARAM(-1),std::max(1,height-z(6)));
    for(int retry=0;retry<3;++retry){RECT r;GetWindowRect(c,&r);int item=int(SendMessageW(c,CB_GETITEMHEIGHT,WPARAM(-1),0));if(r.bottom-r.top==height)break;SendMessageW(c,CB_SETITEMHEIGHT,WPARAM(-1),std::max(1,item+height-int(r.bottom-r.top)));}}
  static unsigned bit(Tab t){return 1u<<t;}
  static constexpr unsigned All=15;
  void showTab(){
    for(auto&c:children)ShowWindow(c.window,(c.tabs&bit(tab))?SW_SHOWNA:SW_HIDE);
    for(int id:{IdTabBrowse,IdTabEdit,IdTabImport,IdTabBake})InvalidateRect(GetDlgItem(window,id),nullptr,FALSE);
    InvalidateRect(window,nullptr,FALSE);}
public:
  void selectTab(Tab t){tab=t;showTab();if(tab==Edit)reloadDraw();else if(tab==Import)describeImport();else if(tab==Bake)describeBake();else describe();}
private:
  bool averageRow()const{return session.recording&&session.layoutChoice<=1&&!session.choices.empty()&&session.choices[0]==0;}
  // The layout button whose choice is in use is latched (0 = detected until the user picks).
  bool layoutDown(int id)const{int i=id-IdLayout;if(i<0||i>2||!session.bytes)return false;bool row=averageRow();if(row&&i==1)return false;if(row&&i==2&&session.choices.size()<=1)return false;
    int choice=row&&i==2?1:i,used=session.layoutChoice==0?0:session.layoutChoice-1;return choice<int(session.choices.size())&&choice==used;}
  bool down(int id)const{return layoutDown(id)||(id==IdVco1&&vco==0)||(id==IdVco2&&vco==1)||(id==IdTabBrowse&&tab==Browse)||(id==IdTabEdit&&tab==Edit)||(id==IdTabImport&&tab==Import)||(id==IdTabBake&&tab==Bake)||(id==IdDc&&session.removeDC)||(id==IdBakeDc&&bakeDc)||(id==IdBakeCompare&&bakeCompare)||(id==IdBakeFreeze&&bakeFreeze);}
  void drawButton(HDC dc,RECT r,const wchar_t*label,bool pressed,bool active,bool enabled){
    const auto&s=style();int h=z(programmerGrid::Row);
    StretchBlt(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,buttonFace.dc,0,pressed?h:0,1,h,SRCCOPY);bevel(dc,r,pressed);
    if(active){HGDIOBJ old=SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,ref(s.selectorActiveBorder));HGDIOBJ brush=SelectObject(dc,GetStockObject(NULL_BRUSH));activeFrame(dc,r);SelectObject(dc,brush);SelectObject(dc,old);}
    SetTextColor(dc,ref(!enabled?disabledText():active?s.activePrimary:s.primaryText));SetBkMode(dc,TRANSPARENT);HGDIOBJ old=SelectObject(dc,font);
    // The ink centre on the cell centre, inside a TextPad inset.
    RECT t=r;t.left+=z(programmerGrid::TextPad);t.right-=z(programmerGrid::TextPad);if(pressed&&!active)OffsetRect(&t,0,1);
    place(dc,t,label,DT_CENTER);SelectObject(dc,old);}
  // Value controls (on/off, cycling values) are sunken fields that always show their value; actions are raised buttons.
  bool valueControl(int id)const{return id==IdDc||id==IdBakeDc||id==IdBakeFreeze||id==IdBakeCompare||(id==IdLayout+1&&averageRow());}
  std::wstring valueLabel(int id,const wchar_t*text)const{
    if(id==IdDc)return session.removeDC?L"DC: REMOVE":L"DC: KEEP";if(id==IdBakeDc)return bakeDc?L"DC: REMOVE":L"DC: KEEP";
    if(id==IdBakeFreeze)return bakeFreeze?L"FREEZE: ON":L"FREEZE: OFF";if(id==IdBakeCompare)return bakeCompare?L"VIEW: COMPARE":L"VIEW: FRAMES";return text;}
  void drawValue(HDC dc,RECT r,const std::wstring&value,bool enabled){
    const auto&s=style();HBRUSH face=HBRUSH(GetStockObject(DC_BRUSH));SetDCBrushColor(dc,ref(s.fieldFace));FillRect(dc,&r,face);bevel(dc,r,true);
    SetTextColor(dc,ref(enabled?s.readoutText:disabledText()));SetBkMode(dc,TRANSPARENT);HGDIOBJ old=SelectObject(dc,font);RECT t=r;t.left+=z(programmerGrid::TextPad);t.right-=z(programmerGrid::TextPad);
    place(dc,t,value,DT_LEFT);SelectObject(dc,old);}
  void drawControl(HDC dc,RECT r,int id,const wchar_t*text,bool pressed,bool enabled){if(valueControl(id))drawValue(dc,r,valueLabel(id,text),enabled);else drawButton(dc,r,text,pressed||down(id),down(id),enabled);}
  // Menu buttons (STAMP, TABLE) run the picked item and return to their title: raised like an action, with the drop arrow.
  void drawCombo(HWND control,HDC dc,RECT r){
    const auto&s=style();const int cid=GetDlgCtrlID(control);
    if(cid==IdStamp||cid==IdTableOps){wchar_t v[64]{};SendMessageW(control,CB_GETLBTEXT,0,LPARAM(v));bool on=IsWindowEnabled(control)!=FALSE;RECT b=r;b.right-=z(selector::ArrowGutterWidth);drawButton(dc,r,L"",false,false,on);drawButton(dc,b,L"",false,false,on);
      {SetTextColor(dc,ref(on?s.primaryText:disabledText()));SetBkMode(dc,TRANSPARENT);HGDIOBJ of=SelectObject(dc,font);RECT t=r;t.left+=z(programmerGrid::TextPad);t.right-=z(programmerGrid::TextPad);place(dc,t,v,DT_CENTER);SelectObject(dc,of);}
      selector::drawArrow(dc,r,dpi/96.,ref(on?s.primaryText:disabledText()),ref(s.bevelSecondary));return;}
    HBRUSH face=HBRUSH(GetStockObject(DC_BRUSH));SetDCBrushColor(dc,ref(s.fieldFace));FillRect(dc,&r,face);bevel(dc,r,true);
    int index=int(SendMessageW(control,CB_GETCURSEL,0,0));wchar_t value[512]{};if(index>=0)SendMessageW(control,CB_GETLBTEXT,index,LPARAM(value));
    bool enabled=IsWindowEnabled(control)!=FALSE;SetTextColor(dc,ref(enabled?s.readoutText:disabledText()));SetBkMode(dc,TRANSPARENT);HGDIOBJ old=SelectObject(dc,font);
    auto label=selector::textRect(r,dpi/96.);label.left=r.left+z(programmerGrid::TextPad);place(dc,label,value,DT_LEFT);SelectObject(dc,old);
    selector::drawArrow(dc,r,dpi/96.,ref(enabled?s.readoutText:disabledText()),ref(s.bevelSecondary));}
  // Disabled text: the face colour pulled halfway to the label colour, so it
  // reads as inactive in every theme (secondaryText is an accent in some).
  uint32_t disabledText()const{const auto&s=style();return theme::pack(theme::blend(theme::unpack(s.primaryText),theme::unpack(s.selectorBottom),.68));}
  // Hints: one role, clearly brighter than disabled text.
  uint32_t hintText()const{return style().secondaryText;}
  // Warnings: an amber pulled toward the theme's text so it reads on light and dark fields; always with a leading '!'.
  uint32_t warningText()const{return mix(style().primaryText,0xF0A830,.6);}
  uint32_t mix(uint32_t a,uint32_t b,double t)const{return theme::pack(theme::blend(theme::unpack(a),theme::unpack(b),t));}
  static LRESULT CALLBACK comboProc(HWND c,UINT msg,WPARAM wp,LPARAM lp){
    auto*self=static_cast<WaveProgrammer*>(GetPropW(c,L"XsynthComboOwner"));auto previous=reinterpret_cast<WNDPROC>(GetPropW(c,L"XsynthComboProc"));
    if(msg==WM_PAINT){PAINTSTRUCT ps;HDC dc=BeginPaint(c,&ps);RECT r;GetClientRect(c,&r);self->drawCombo(c,dc,r);EndPaint(c,&ps);return 0;}
    if(msg==WM_PRINTCLIENT){RECT r;GetClientRect(c,&r);self->drawCombo(c,HDC(wp),r);return 0;}
    if(msg==WM_ERASEBKGND)return 1;
    // Queries go straight to the original procedure (no re-entry here).
    auto selection=[&]{return CallWindowProcW(previous,c,CB_GETCURSEL,0,0);};
    bool user=msg==WM_LBUTTONDOWN||msg==WM_LBUTTONUP||msg==WM_KEYDOWN||msg==WM_MOUSEWHEEL||msg==WM_COMMAND;
    LRESULT before=user?selection():0;auto result=CallWindowProcW(previous,c,msg,wp,lp);
    // Repaint only on a real state change (§12.4: no UpdateWindow storm).
    if(msg==CB_SETCURSEL||msg==CB_RESETCONTENT||msg==WM_ENABLE||msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==CB_SHOWDROPDOWN||(user&&selection()!=before))InvalidateRect(c,nullptr,FALSE);
    if(msg==WM_NCDESTROY){RemovePropW(c,L"XsynthComboOwner");RemovePropW(c,L"XsynthComboProc");}
    return result;}
  void add(HWND combo,std::initializer_list<const wchar_t*>items,int selection=0){for(auto i:items)SendMessageW(combo,CB_ADDSTRING,0,LPARAM(i));SendMessageW(combo,CB_SETCURSEL,selection,0);}

  // ------------------------------------------------------------- browse
  void describe(){
    table::Document users;const table::Table*t=current(users);char text[384]{};
    if(t){int f=positionFrame(*t);std::snprintf(text,sizeof text,"%s | %d FRAMES x %d SAMPLES | ROOT %d | FRAME %d/%d",selectedSource()?"USER | FLOAT32":"FACTORY ROM | 8-BIT PCM",t->frames,t->length,t->rootBin,f+1,t->frames);}
    else std::snprintf(text,sizeof text,"EMPTY USER SLOT | SILENT | IMPORT A WAV FILE OR DRAW A FRAME");
    if(tab==Browse)setStatus(L"TABLE  |  "+upper(wide(text)));
    bool user=selectedSource()==1&&t;EnableWindow(GetDlgItem(window,IdClear),user);EnableWindow(GetDlgItem(window,IdExport),t!=nullptr);
    EnableWindow(GetDlgItem(window,IdCopyTable),t&&t->rootBin==1);EnableWindow(GetDlgItem(window,IdPrevious),t&&t->frames>1);EnableWindow(GetDlgItem(window,IdNext),t&&t->frames>1);
    if(tab==Edit)reloadDraw();if(tab==Import)describeImport();InvalidateRect(window,nullptr,FALSE);}
  void populate(){
    auto s=owner.read();auto users=owner.readAssets?owner.readAssets():table::Document{};
    SendMessageW(list,CB_RESETCONTENT,0,0);listIds.clear();int family=int(SendMessageW(bank,CB_GETCURSEL,0,0));
    if(selectedSource()==0){for(int i:romMenu::adjacency(table::factoryBank())){const auto&t=table::factoryBank().tables[i];if(t.familyId==family){listIds.push_back(i);SendMessageA(list,CB_ADDSTRING,0,LPARAM(t.name.data()));}}}
    else for(int i=0;i<16;++i){listIds.push_back(i);auto name=upper(wide(std::to_string(i+1)+"  -  "+(users.slots[i]?users.slots[i]->name:"EMPTY")));SendMessageW(list,CB_ADDSTRING,0,LPARAM(name.c_str()));}
    int selection=0,which=selectedSource();for(size_t i=0;i<listIds.size();++i){int identity=which==0?table::factoryBank().tables[listIds[i]].id:listIds[i];if(identity==discrete(oscParam(vco,which==0?1:2),s[oscParam(vco,which==0?1:2)]))selection=int(i);}
    SendMessageW(list,CB_SETCURSEL,selection,0);SendMessageW(slot,CB_SETCURSEL,discrete(oscParam(vco,2),s[oscParam(vco,2)]),0);
    SendMessageW(sample,CB_SETCURSEL,discrete(oscParam(vco,4),s[oscParam(vco,4)]),0);SendMessageW(frame,CB_SETCURSEL,discrete(oscParam(vco,5),s[oscParam(vco,5)]),0);
    for(int id:{IdVco1,IdVco2})InvalidateRect(GetDlgItem(window,id),nullptr,FALSE);describe();}
  void selectBank(){auto s=owner.read();int family=0;if(s[oscParam(vco,0)]>=.75)family=int(std::size(table::FamilyNames));else{int id=discrete(oscParam(vco,1),s[oscParam(vco,1)]);for(const auto&t:table::factoryBank().tables)if(t.id==id)family=t.familyId;}SendMessageW(bank,CB_SETCURSEL,family,0);}
  void stepPosition(int delta){table::Document users;const table::Table*t=current(users);if(!t||t->frames<2)return;int f=std::clamp(positionFrame(*t)+delta,0,t->frames-1);change(oscParam(vco,3),double(f)/(t->frames-1));describe();}
  // Two presses confirm a destructive command; no modal dialog (§12.8).
  int armed=0;bool confirm(int id,const std::wstring&question){if(armed==id){armed=0;return true;}armed=id;setStatus(question,true);return false;}
  std::shared_ptr<const table::UserTable> pendingPublish;int publishSlot=0,publishVco=0;uint64_t publishRevision=0;
  void publish(std::shared_ptr<const table::UserTable> t,int targetSlot,const std::wstring&done){
    auto doc=owner.readAssets?owner.readAssets():table::Document{};doc.slots[targetSlot]=t;if(!t&&doc.draw){auto d=std::make_shared<table::DrawDocument>(*doc.draw);d->slots[targetSlot]={};doc.draw=d;}
    auto state=owner.read();if(t){if(state[oscParam(vco,0)]!=0)state[oscParam(vco,0)]=1;state[oscParam(vco,2)]=targetSlot/15.;}
    try{auto validated=encodeDocument(state,doc);(void)validated;
      if(!owner.restoreDocument||!owner.restoreDocument(state,doc))throw std::runtime_error("Document handoff busy; retry");
      if(t){owner.lastTableSource[vco]=2;SendMessageW(bank,CB_SETCURSEL,std::size(table::FamilyNames),0);}populate();setStatus(done);
    }catch(const std::exception&e){setStatus(e.what(),true);}}
  void exportWav(){
    table::Document users;const table::Table*t=current(users);if(!t)return;
    wchar_t path[32768]=L"wavetable.wav";OPENFILENAMEW d{sizeof d};d.hwndOwner=window;d.lpstrFilter=L"WAVE files\0*.wav\0\0";d.lpstrFile=path;d.nMaxFile=32768;d.lpstrDefExt=L"wav";d.Flags=OFN_NOCHANGEDIR|OFN_OVERWRITEPROMPT;
    if(!GetSaveFileNameW(&d))return;
    auto bytes=table::encodeWave(*t);std::ofstream f(std::filesystem::path(path),std::ios::binary);f.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
    setStatus(f?L"EXPORTED FLOAT32 WAV WITH FRAME-SIZE METADATA (CLM, SRGE)":L"EXPORT FAILED: FILE COULD NOT BE WRITTEN",!f);}
private:

  // ------------------------------------------------------------- import
  struct Session{
    std::shared_ptr<const std::vector<uint8_t>>bytes;std::filesystem::path file;
    int channel=2;bool removeDC=false;int layoutChoice=0; // 0 = detected, else index into alternatives+1
    table::Layout layout;std::vector<int>choices;table::Converted converted;table::WaveData info;std::vector<std::string>notes;bool autoLeft=false;
    // Recordings (phase 2): choices hold 0 for "as a recording".
    table::ResynthOptions resynth;bool flatten=false,recording=false;std::string pitchNote;
    double regionStart=0,regionEnd=0,duration=0;std::vector<std::pair<float,float>>overview; // recording region and file overview
    bool ready=false;std::string error;
  } session;
  std::future<Session> analysis;std::future<std::shared_ptr<const table::UserTable>> preparation;uint64_t importRevision=0;int importSlot=0,importVco=0;bool noiseImport=false;
  static Session analyze(Session s){
    s.notes.clear();s.error.clear();s.ready=false;s.autoLeft=false;
    try{
      if(!s.bytes){std::ifstream f(s.file,std::ios::binary|std::ios::ate);if(!f||f.tellg()<0)throw std::runtime_error("The file could not be read");
        if(f.tellg()>32*1024*1024)throw std::runtime_error("File is larger than 32 MiB");std::vector<uint8_t>bytes(size_t(f.tellg()));f.seekg(0);
        f.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(bytes.size()));if(!f)throw std::runtime_error("Incomplete file read");s.bytes=std::make_shared<const std::vector<uint8_t>>(std::move(bytes));}
      s.info=table::decodeWave(*s.bytes,s.channel,&s.notes);
      // Stereo that cancels when averaged: use the left channel and say so.
      if(s.channel==2&&s.info.cancellation){s.info=table::decodeWave(*s.bytes,0,&s.notes);s.autoLeft=true;}
      {const auto&m=s.info.mono;s.duration=s.info.rate?double(m.size())/s.info.rate:0;s.overview.assign(OverviewColumns,{0.f,0.f});
        for(size_t i=0;i<m.size();++i){auto&c=s.overview[i*OverviewColumns/m.size()];c.first=std::min(c.first,m[i]);c.second=std::max(c.second,m[i]);}}
      auto detected=table::analyzeLayout(s.info.mono,s.info.suggestedLength);
      s.choices.clear();s.recording=false;s.pitchNote.clear();
      if(detected.usable)s.choices.push_back(detected.kind==table::LayoutKind::Recorded?0:detected.length);
      for(int l:detected.alternatives)if(std::find(s.choices.begin(),s.choices.end(),l)==s.choices.end())s.choices.push_back(l);
      s.layout=detected;
      if(s.layoutChoice>1&&s.layoutChoice<=int(s.choices.size())&&s.choices[size_t(s.layoutChoice-1)]==0){s.layout.kind=table::LayoutKind::Recorded;s.layout.basis="Chosen by you: treated as a recording (pitch detection)";}
      else if(s.layoutChoice>1&&s.layoutChoice<=int(s.choices.size())){
        int L=s.choices[size_t(s.layoutChoice-1)];size_t n=s.info.mono.size();s.layout.kind=n==size_t(L)?table::LayoutKind::SingleCycle:table::LayoutKind::Wavetable;
        s.layout.length=L;s.layout.frames=int(n/size_t(L));s.layout.repeats=1;s.layout.reduce=s.layout.frames>256;s.layout.confidence=table::Confidence::Medium;s.layout.basis="Chosen by you: "+std::to_string(s.layout.frames)+" frames of "+std::to_string(L)+" samples";}
      if(s.layout.usable&&s.layout.kind==table::LayoutKind::Recorded){
        auto o=s.resynth;o.removeDC=s.removeDC;o.level=s.flatten?table::LevelMode::Flatten:table::LevelMode::Source;
        auto r=table::resynthesize(s.info.mono,double(s.info.rate),o);s.pitchNote=r.note;s.regionStart=r.regionStart;s.regionEnd=r.regionEnd;s.recording=true;s.converted=std::move(static_cast<table::Converted&>(r));s.ready=true;}
      else if(s.layout.usable){table::ImportOptions o;o.removeDC=s.removeDC;s.converted=table::convertLayout(s.info.mono,s.layout,o);
        if(s.flatten&&s.converted.frames>1){auto&c=s.converted;float top=0;std::vector<float>peaks(size_t(c.frames));
          for(int f=0;f<c.frames;++f){for(int i=0;i<c.length;++i)peaks[size_t(f)]=std::max(peaks[size_t(f)],std::abs(c.samples[size_t(f)*c.length+i]));top=std::max(top,peaks[size_t(f)]);}
          for(int f=0;f<c.frames;++f)if(peaks[size_t(f)]>0)for(int i=0;i<c.length;++i)c.samples[size_t(f)*c.length+i]*=top/peaks[size_t(f)];
          c.details+="; each frame brought to the loudest frame's peak";}
        s.ready=true;}
    }catch(const std::exception&e){s.error=e.what();}
    return s;}
  void startAnalysis(Session s){if(analysis.valid()||preparation.valid()){setStatus(L"BUSY | AN IMPORT IS ALREADY BEING ANALYZED OR PREPARED",true);return;}
    analysis=worker.submit([s]()mutable{return analyze(std::move(s));});describeImport(false);setStatus(L"READING AND ANALYZING THE FILE...");SetTimer(window,1,40,nullptr);}
  void chooseFile(){
    if(preparing()){setStatus(L"BUSY | AN EDIT OR IMPORT IS ALREADY BEING PREPARED",true);return;}
    wchar_t path[32768]{};OPENFILENAMEW d{sizeof d};d.hwndOwner=window;d.lpstrFilter=L"WAVE files\0*.wav\0\0";d.lpstrFile=path;d.nMaxFile=32768;d.Flags=OFN_NOCHANGEDIR|OFN_FILEMUSTEXIST;
    if(!GetOpenFileNameW(&d))return;openFile(path);}
public:
  void addKeyFile(const std::filesystem::path&file){if(keyList.size()>=16)return;UiKey k;k.panel=false;k.file=file;keyList.push_back(k);describeBake(false);InvalidateRect(window,nullptr,FALSE);}
  void openFile(const std::filesystem::path&file){if(tab!=Import)selectTab(Import);Session s;s.file=file;s.channel=2;
    readRecordingOptions(s.resynth);s.flatten=SendMessageW(level,CB_GETCURSEL,0,0)==1;s.removeDC=session.removeDC;startAnalysis(std::move(s));}
  bool importReady()const{return session.ready&&!analysis.valid()&&!preparation.valid();}
  const Session&importSession()const{return session;}
private:
  static constexpr int FrameCounts[]={8,16,32,64,128,256,256}; // 6: AUTO (ADAPTIVE FRAMES), as few as the sound needs, at most 256
  static bool adaptiveChoice(int index){return index>=6;}
  void readRecordingOptions(table::ResynthOptions&o)const{
    auto pick=[](HWND c){return int(SendMessageW(c,CB_GETCURSEL,0,0));};int p=pick(pitch);
    o.pitch=p==1?table::PitchMode::Lock:table::PitchMode::Follow;o.octave=p==2?.5:p==3?2.:1.;
    int ph=pick(phase);o.phase=ph==1?table::PhaseMode::Coherent:ph==2?table::PhaseMode::Off:table::PhaseMode::Align;
    int f=std::clamp(pick(frames),0,6);o.frames=FrameCounts[size_t(f)];o.adaptive=adaptiveChoice(f);}
  void reanalyze(){if(!session.bytes)return;Session s=session;s.channel=int(SendMessageW(channel,CB_GETCURSEL,0,0));s.channel=s.channel==0?2:s.channel-1;startAnalysis(std::move(s));}
  void analysisFinished(){
    if(!analysis.valid()||analysis.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
    session=analysis.get();describeImport();}
  void startImport(){
    if(!importReady())return;noiseImport=false;importRevision=owner.readAssetsRevision?owner.readAssetsRevision():0;importSlot=importTarget();importVco=vco;
    auto c=session.converted;auto name=tableName(session.file);uint32_t rate=session.info.rate;bool dc=session.removeDC;
    preparation=worker.submit([c,name,rate,dc]()mutable{return table::prepareUser(std::move(c.samples),c.length,c.frames,name,rate,dc?1u:0u,std::move(c.positions));});
    setStatus(L"PREPARING USER TABLE OFF THE AUDIO THREAD...");SetTimer(window,1,40,nullptr);describeImport(false);}
  // IMPORT NOISE: the parts between the harmonics of the same region, as a table of its own (§12.2).
  void startNoiseImport(){
    if(!importReady()||!session.recording)return;noiseImport=true;importRevision=owner.readAssetsRevision?owner.readAssetsRevision():0;importSlot=importTarget();importVco=vco;
    auto mono=session.info.mono;double rate=session.info.rate;auto o=session.resynth;o.regionStart=session.regionStart;o.regionEnd=session.regionEnd;
    std::string name=limitName("NOISE "+tableName(session.file));
    preparation=worker.submit([mono,rate,o,name]()mutable{auto n=table::noiseTable(mono,rate,o);return table::prepareUser(std::move(n.samples),n.length,n.frames,name,uint32_t(rate),1u);});
    setStatus(L"SEPARATING THE NOISE AND PREPARING ITS TABLE OFF THE AUDIO THREAD...");SetTimer(window,1,40,nullptr);describeImport(false);}
  void importFinished(){
    if(!preparation.valid()||preparation.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
    try{auto t=preparation.get();if(owner.readAssetsRevision&&owner.readAssetsRevision()!=importRevision)throw std::runtime_error("Patch changed while importing; import cancelled");
      int savedVco=vco;vco=importVco;wchar_t done[160];swprintf_s(done,L"IMPORTED  |  %d FRAMES x %d SAMPLES",t->playback.frames,t->playback.length);(void)importSlot;
      publish(t,importSlot,done);vco=savedVco;
      // The noise table keeps the recording open, so the tonal table can follow into another slot.
      if(noiseImport){noiseImport=false;describeImport(false);setStatus(std::wstring(done)+L"  |  NOISE TABLE  |  PICK ANOTHER SLOT FOR THE TONAL TABLE");}
      else{session={};selectTab(Browse);setStatus(done);}
    }catch(const std::exception&e){setStatus(e.what(),true);describeImport(false);}}
  void describeImport(bool status=true){
    auto users=owner.readAssets?owner.readAssets():table::Document{};int target=importTarget();
    bool busy=analysis.valid()||preparation.valid();bool have=session.bytes!=nullptr;
    bool recordingRow=session.recording&&session.layoutChoice<=1&&!session.choices.empty()&&session.choices[0]==0;
    for(int i=0;i<3;++i){HWND b=GetDlgItem(window,IdLayout+i);
      if(recordingRow&&i>0&&!(i==2&&session.choices.size()>1)){
        if(i==1){int k=session.resynth.average;SetWindowTextW(b,k==1?L"AVERAGE: 1 CYCLE":k==8?L"AVERAGE: 8 CYCLES (TONAL)":(L"AVERAGE: "+std::to_wstring(k)+L" CYCLES").c_str());}
        else SetWindowTextW(b,L"USE VOICED PART");
        EnableWindow(b,!busy);InvalidateRect(b,nullptr,FALSE);continue;}
      int choice=recordingRow&&i==2?1:i;bool shown=have&&choice<int(session.choices.size());
      if(shown){int L=session.choices[size_t(choice)];size_t n=session.info.mono.size();std::wstring label=L==0?std::wstring(L"AS A RECORDING"):std::to_wstring(n/size_t(L))+L" FRAMES \x00D7 "+std::to_wstring(L)+L" SAMPLES";
        if(choice==0)label+=L" (DETECTED)";SetWindowTextW(b,label.c_str());}
      else SetWindowTextW(b,L"\x2014");EnableWindow(b,shown&&!busy);InvalidateRect(b,nullptr,FALSE);}
    HWND go=GetDlgItem(window,IdImport);SetWindowTextW(go,L"IMPORT");EnableWindow(go,importReady());EnableWindow(GetDlgItem(window,IdImportNoise),importReady()&&session.recording);InvalidateRect(go,nullptr,FALSE);
    EnableWindow(GetDlgItem(window,IdCancel),have&&!busy);for(HWND c:{channel,level})EnableWindow(c,have&&!busy);EnableWindow(GetDlgItem(window,IdDc),have&&!busy);
    // Recording options apply to the sample-to-wavetable path only.
    bool recordingOptions=have&&!busy&&(session.recording||(session.layout.kind==table::LayoutKind::Recorded&&!session.error.empty()));
    for(HWND c:{pitch,phase,frames})EnableWindow(c,recordingOptions);
    if(!status)return;
    if(!have)setStatus(L"NO FILE  |  PRESS CHOOSE FILE");
    else if(!session.error.empty())setStatus(upper(wide(session.error)),true);
    else setStatus(session.recording?L"READY  |  DRAG THE REGION MARKERS TO CHOOSE THE PART":L"READY  |  PRESS IMPORT");
    InvalidateRect(window,nullptr,FALSE);}
  // Readout values use one separator: '; ' and ': ' inside a value become '  -  '.
  static std::wstring dashes(const std::wstring&t){std::wstring o;auto sep=[&](size_t n,size_t&i){while(!o.empty()&&o.back()==L' ')o.pop_back();o+=L"  -  ";i+=n;while(i<t.size()&&t[i]==L' ')++i;};
    for(size_t i=0;i<t.size();){if(!t.compare(i,2,L"; ")||!t.compare(i,2,L": "))sep(2,i);else if(!t.compare(i,3,L" - "))sep(3,i);else o+=t[i++];}return o;}
  // CHANGES and the adaptive-frames note go on their own readout lines.
  // The level change is reported once, on the LEVEL line, so CHANGES drops it.
  static void changeLines(std::vector<std::wstring>&lines,std::wstring details){{auto l=details.find(L"; LEVEL LOWERED");if(l!=std::wstring::npos){auto e=details.find(L";",l+2);details.erase(l,e==std::wstring::npos?std::wstring::npos:e-l);}}
   const std::wstring key=L"; FRAMES AUTO: ";auto at=details.find(key);
    lines.push_back(L"CHANGES    "+dashes(at==std::wstring::npos?details:details.substr(0,at)+details.substr(std::min(details.size(),details.find(L";",at+key.size())))));
    if(at!=std::wstring::npos){auto end=details.find(L";",at+key.size());lines.push_back(L"FRAMES     AUTO  -  "+dashes(details.substr(at+key.size(),end==std::wstring::npos?std::wstring::npos:end-at-key.size())));}}
  std::vector<std::wstring> importReport()const{
    std::vector<std::wstring>lines;if(!session.bytes&&session.error.empty())return lines;
    auto kind=[&]{switch(session.layout.kind){case table::LayoutKind::SingleCycle:return std::wstring(L"SINGLE CYCLE");case table::LayoutKind::Wavetable:return std::wstring(L"WAVETABLE");default:return std::wstring(L"RECORDED AUDIO");}}();
    const wchar_t*confidence=session.layout.confidence==table::Confidence::Certain?L"CERTAIN":session.layout.confidence==table::Confidence::High?L"HIGH":L"MEDIUM";
    if(!session.error.empty()){lines.push_back(L"ERROR      "+upper(wide(session.error)));return lines;}
    std::wstring detected=L"DETECTED   "+kind;if(session.ready)detected+=L"  -  "+std::to_wstring(session.converted.frames)+L" FRAMES \x00D7 "+std::to_wstring(session.converted.length)+L" SAMPLES";
    lines.push_back(detected);lines.push_back(L"BASIS      "+dashes(upper(wide(session.layout.basis)))+(session.recording?std::wstring():std::wstring(L"  -  CONFIDENCE ")+confidence));
    if(session.recording)lines.push_back(L"PITCH      "+dashes(upper(wide(session.pitchNote))));
    lines.push_back(L"SOURCE     "+upper(session.file.filename().wstring())+L"  -  "+std::to_wstring(session.info.rate)+L" HZ  -  "+(session.info.channels==2?(session.autoLeft?L"STEREO (LEFT: AVERAGE CANCELS)":L"STEREO"):L"MONO")+L"  -  "+std::to_wstring(session.info.mono.size())+L" SAMPLES");
    if(session.ready)changeLines(lines,upper(wide(session.converted.details)));else lines.push_back(L"CHANGES    NOTHING IMPORTED YET");
    wchar_t lv[96];double peak=session.ready?0:session.info.peak;if(session.ready)for(float v:session.converted.samples)peak=std::max(peak,double(std::abs(v)));
    swprintf_s(lv,L"LEVEL      %s  -  PEAK %.1f DB",session.ready&&session.converted.peakFitted?L"LOWERED TO AVOID CLIPPING":L"SOURCE LEVEL KEPT",peak>0?20*std::log10(peak):-120.);lines.push_back(lv);
    for(const auto&n:session.notes)lines.push_back(L"NOTE       "+dashes(upper(wide(n))));
    return lines;}

  // ------------------------------------------------------------- paint
  // Strip of up to 24 frame thumbnails; pcm is frames x length samples.
  // In IMPORT the strip previews the converted table (no marker).
  void paintStrip(HDC dc,const table::Table*t){if(t)paintStrip(dc,t->pcm.data(),t->length,t->frames,positionFrame(*t),true);}
  void paintStrip(HDC dc,const float*pcm,int length,int total,int pf,bool marker){
    const auto&s=style();int count=std::min(total,programmerGrid::StripCells),marked=-1,selected=-1;
    auto cellFrame=[&](int i){return count<=1?0:int(std::lround(double(i)*(total-1)/(count-1)));};
    int edit=tab==Edit?drawnIndex:pf;double best=1e9;const bool selects=marker||tab==Edit;
    for(int i=0;i<count;++i){double d=std::abs(cellFrame(i)-double(pf));if(d<best){best=d;marked=i;}}best=1e9;
    if(selects)for(int i=0;i<count;++i){double d=std::abs(cellFrame(i)-double(edit));if(d<best){best=d;selected=i;}}
    HGDIOBJ old=SelectObject(dc,dimPen);
    for(int i=0;i<count;++i){Rect c=zr(programmerGrid::stripCell(i));int f=cellFrame(i);POINT p[25];int n=std::max(2,std::min(24,c.w-z(4)));const double mid=(c.h-1)/2.,amp=mid-z(2);
      // Inset z(2) on every side: points span the first to the last inner pixel, and one extra point paints the end pixel.
      for(int k=0;k<n;++k){float v=pcm[size_t(f)*length+size_t(k)*length/n];p[k]={c.x+z(2)+int(std::lround(double(k)*(c.w-z(4)-1)/(n-1))),c.y+int(std::lround(mid-std::clamp(double(v),-1.,1.)*amp))};}
      p[n]={p[n-1].x+1,p[n-1].y};
      if(i==selected){SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,ref(s.activePrimary));}else SelectObject(dc,dimPen);Polyline(dc,p,n+1);
      if(tab==Edit&&std::any_of(keys.begin(),keys.end(),[&](int k){return std::abs(k-f)*2<std::max(1,total/std::max(1,count));})){HBRUSH kb=HBRUSH(GetStockObject(DC_BRUSH));SetDCBrushColor(dc,ref(s.activePrimary));RECT kr{c.x+z(2),c.y+z(2),c.x+z(6),c.y+z(6)};FillRect(dc,&kr,kb);}
      if(i==selected){SelectObject(dc,GetStockObject(NULL_BRUSH));HGDIOBJ pen=SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,ref(s.selectorActiveBorder));activeFrame(dc,{c.x,c.y,c.x+c.w,c.y+c.h});SelectObject(dc,pen);}}
    SelectObject(dc,old);
    if(marker&&marked>=0){Rect m=zr(programmerGrid::stripMarker(marked));RECT r{m.x,m.y,m.x+m.w,m.y+m.h};HBRUSH b=HBRUSH(GetStockObject(DC_BRUSH));SetDCBrushColor(dc,ref(s.activeSecondary));FillRect(dc,&r,b);}}
  static int deviceY(const Rect&p,double v){return p.y+p.h/2-int(v*(p.h/2-1)+(v>=0?.5:-.5));}
  // The latched border is as thick as the bevel it covers (z(1) nested 1 px rings), so it frames cleanly at every DPI.
  void activeFrame(HDC dc,RECT r)const{for(int i=0;i<std::max(1,z(1));++i)Rectangle(dc,r.left+i,r.top+i,r.right-i,r.bottom-i);}
  // Traces are clipped to the plot, so a wider pen at high DPI never caps past its edges.
  void plotLine(HDC dc,const POINT*p,int n){RECT b=win(zr(programmerGrid::plot()));int saved=SaveDC(dc);IntersectClipRect(dc,b.left,b.top,b.right,b.bottom);Polyline(dc,p,n);RestoreDC(dc,saved);}
  void paintWave(HDC dc,const table::Table&t,bool grid){
    Rect p=zr(programmerGrid::plot());HGDIOBJ old=SelectObject(dc,gridPen);
    if(grid)for(int i=0;i<=32;++i){int x=z(programmerGrid::pointX(i,32));if(i==32)x=p.x+p.w-1;MoveToEx(dc,x,p.y,nullptr);LineTo(dc,x,p.y+p.h);}
    SelectObject(dc,zeroPen);int mid=deviceY(p,0);MoveToEx(dc,p.x,mid,nullptr);LineTo(dc,p.x+p.w,mid);
    auto s=owner.read();float pos=float(s[oscParam(vco,3)]);auto smp=table::Sample(discrete(oscParam(vco,4),s[oscParam(vco,4)]));auto frm=table::Frame(discrete(oscParam(vco,5),s[oscParam(vco,5)]));
    std::vector<POINT>pts(size_t(p.w)+1);for(int x=0;x<=p.w;++x){float y=table::read(t,double(x)/p.w,pos,smp,frm,130.81278/t.rootBin,48000);pts[size_t(x)]={p.x+x,deviceY(p,std::clamp(double(y),-1.,1.))};}
    SelectObject(dc,wavePen);plotLine(dc,pts.data(),int(pts.size()));SelectObject(dc,old);}
  // --------------------------------------------------------------- bake
  struct BakeResult{table::Converted converted;std::string played,details;double peakDb=-120,start=0,end=0,meanDiff=0,worstDiff=0;std::vector<double>diff;int rough=0,point=0,worstFrame=0;bool keyframes=false,waveMorph=false;bool ready=false;std::string error;} baked;
  std::future<BakeResult> baking;std::shared_ptr<std::atomic<bool>> bakeCancel;bool bakeDc=true,bakeCompare=false,bakeFreeze=false;std::optional<table::keyframe::CapturedPanel>keyA,keyB;struct UiKey{bool panel=true;table::keyframe::CapturedPanel capture;std::filesystem::path file;};std::vector<UiKey>keyList;
  int bakeModeIndex()const{return std::clamp(int(SendMessageW(bakeMode,CB_GETCURSEL,0,0)),0,XS_MORPH_SWEEP?4:3);}
  bool listMode()const{return bakeModeIndex()==3;}
  bool abMode()const{int m=bakeModeIndex();return m==1||m==2;}
  static constexpr bool freezeMode(int mode){return table::bake::freezeAvailable&&(mode==0||(XS_MORPH_SWEEP&&mode==4));}
  static constexpr int BakeNotes[]={24,36,48,60,72,84};static constexpr double BakeTimes[]={.25,.5,1,2,4,8};
  bool bakeReady()const{return baked.ready&&!baking.valid()&&!preparation.valid();}
  bool takePanel(table::keyframe::CapturedPanel&out){
    try{
      uint64_t revision=owner.readAssetsRevision?owner.readAssetsRevision():0;
      auto state=owner.read();auto users=owner.readAssets?owner.readAssets():table::Document{};
      if(owner.readAssetsRevision&&owner.readAssetsRevision()!=revision)throw std::runtime_error("PANEL CHANGED WHILE TAKING KEY; TRY AGAIN");
      out=table::keyframe::capturePanel(state,users);return true;}
    catch(const std::exception&e){setStatus(upper(wide(e.what())),true);return false;}
  }
  void rejectKeyUsers(const char*message){
    baked={};bakeCompare=false;describeBake(false);setStatus(upper(wide(message)),true); // disable STORE: no stale result
  }
  void stopBake(){if(bakeCancel)bakeCancel->store(true,std::memory_order_relaxed);}
  void startBake(){
    if(preparing()||baking.valid()){setStatus(L"BUSY | ANOTHER JOB IS RUNNING",true);return;}
    auto cancel=std::make_shared<std::atomic<bool>>(false);
    auto pick=[](HWND c){return std::clamp(int(SendMessageW(c,CB_GETCURSEL,0,0)),0,5);};
    table::BakeOptions o;o.note=BakeNotes[size_t(pick(bakeNote))];o.seconds=BakeTimes[size_t(pick(bakeTime))];{int f=std::clamp(int(SendMessageW(bakeFrames,CB_GETCURSEL,0,0)),0,6);o.frames=FrameCounts[size_t(f)];o.adaptive=adaptiveChoice(f);}
    o.level=SendMessageW(bakeLevel,CB_GETCURSEL,0,0)==1?table::LevelMode::Flatten:table::LevelMode::Source;o.removeDC=bakeDc;
    int ph=int(SendMessageW(bakePhase,CB_GETCURSEL,0,0));auto phaseMode=ph==1?table::PhaseMode::Coherent:ph==2?table::PhaseMode::Off:table::PhaseMode::Align;
    o.phase=phaseMode;int mode=bakeModeIndex();o.freeze=bakeFreeze&&freezeMode(mode);
    if(mode==3){if(keyList.size()<2){setStatus(L"KEYFRAMES: ADD AT LEAST TWO PANELS FIRST",true);return;}
      table::KeyframeOptions k;k.frames=o.frames;k.note=o.note;k.capture=table::CapturePoint(std::clamp(int(SendMessageW(bakeCapture,CB_GETCURSEL,0,0)),0,3));k.removeDC=o.removeDC;
      auto list=keyList;auto users=owner.readAssets?owner.readAssets():table::Document{};
      try{table::keyframe::UserReferenceCache cache;for(const auto&u:list)
        if(u.panel&&!table::keyframe::matchesPanelUsers(u.capture,users,cache)){
          rejectKeyUsers("KEYFRAMES: USER TABLE CHANGED; CLEAR LIST AND RE-TAKE PANELS");return;}}
      catch(const std::exception&e){rejectKeyUsers(e.what());return;}
      bakeCancel=cancel;
      baking=worker.submit([list,users,k,cancel]{BakeResult r;try{table::ResynthControl control;control.cancel=cancel.get();std::vector<table::KeySource>sources;
          for(const auto&u:list){table::resynth::checkCancel(control);table::KeySource x;x.panel=u.panel;x.state=u.capture.state;
            if(!u.panel){std::ifstream in(u.file,std::ios::binary|std::ios::ate);
              std::streamoff size=in?std::streamoff(in.tellg()):-1;if(size<=0)throw std::runtime_error("Cannot read "+u.file.filename().string());
              if(size>32*1024*1024)throw std::runtime_error("Key recording exceeds 32 MiB");
              std::vector<uint8_t>bytes(static_cast<size_t>(size));in.seekg(0);
              for(size_t at=0;at<bytes.size();){table::resynth::checkCancel(control);
                size_t n=std::min<size_t>(1024*1024,bytes.size()-at);
                if(!in.read(reinterpret_cast<char*>(bytes.data()+at),std::streamsize(n)))throw std::runtime_error("Incomplete key recording read");at+=n;}
              std::vector<std::string>notes;auto w=table::decodeWave(bytes,0,&notes);x.mono=std::move(w.mono);x.rate=w.rate;}
            sources.push_back(std::move(x));}
          auto x=table::bakeKeySources(sources,users,k,control);r.played=std::to_string(list.size())+" KEYFRAMES AT "+table::resynth::noteName(440*std::exp2((k.note-69)/12.));r.details=x.details;r.point=int(k.capture);r.keyframes=true;r.waveMorph=true;
          r.converted=std::move(static_cast<table::Converted&>(x));r.ready=true;}catch(const std::exception&e){r.error=e.what();}return r;});
      baked={};describeBake(false);setStatus(L"RENDERING THE KEYFRAMES OFFLINE (PRIVATE ENGINE, LIVE SOUND UNTOUCHED)...");SetTimer(window,1,40,nullptr);return;}
    if((mode==1||mode==2)&&(!keyA||!keyB)){setStatus(L"A TO B: PRESS A AND B TO TAKE THEM FROM THE PANEL FIRST",true);return;}o.capture=table::CapturePoint(std::clamp(int(SendMessageW(bakeCapture,CB_GETCURSEL,0,0)),0,3));State patch=owner.read();auto users=owner.readAssets?owner.readAssets():table::Document{};
    if(mode==1||mode==2){table::KeyframeOptions k;k.frames=std::max(5,o.frames);k.note=o.note;k.capture=o.capture;k.removeDC=o.removeDC;k.method=mode==1?table::MorphMethod::Wave:table::MorphMethod::Param;
      try{table::keyframe::UserReferenceCache cache;
        if(!table::keyframe::matchesPanelUsers(*keyA,users,cache)||!table::keyframe::matchesPanelUsers(*keyB,users,cache)){
          rejectKeyUsers("A TO B: USER TABLE CHANGED; RE-TAKE A AND B");return;}}
      catch(const std::exception&e){rejectKeyUsers(e.what());return;}
      auto a=keyA->state,b=keyB->state;
      bakeCancel=cancel;
      baking=worker.submit([a,b,users,k,cancel]{BakeResult r;try{table::ResynthControl control;control.cancel=cancel.get();auto x=table::bakeKeyframes(a,b,users,k,control);r.played="A TO B AT "+table::resynth::noteName(440*std::exp2((k.note-69)/12.));r.details=x.details;r.point=int(k.capture);r.keyframes=true;r.waveMorph=k.method==table::MorphMethod::Wave;r.rough=x.held;
          r.converted=std::move(static_cast<table::Converted&>(x));r.ready=true;}catch(const std::exception&e){r.error=e.what();}return r;});
      baked={};describeBake(false);setStatus(L"RENDERING A AND B OFFLINE (PRIVATE ENGINE, LIVE SOUND UNTOUCHED)...");SetTimer(window,1,40,nullptr);return;}
#if XS_MORPH_SWEEP
    const bool sweep=mode==4;
    if(sweep&&!(users.morph&&!users.morph->empty())){setStatus(L"MORPH SWEEP: THE PANEL HAS NO MORPH",true);return;}
    bakeCancel=cancel;
    baking=worker.submit([patch,users,o,sweep,cancel]{BakeResult r;try{table::ResynthControl control;control.cancel=cancel.get();auto b=sweep?morph::bakeMorph(patch,users,*users.morph,o,{},control):table::bakePatch(patch,users,o,control);
#else
    bakeCancel=cancel;
    baking=worker.submit([patch,users,o,cancel]{BakeResult r;try{table::ResynthControl control;control.cancel=cancel.get();auto b=table::bakePatch(patch,users,o,control);
#endif
        r.played=b.bakeNote;r.details=b.details;r.peakDb=b.outputPeakDb;r.rough=b.roughFrames;r.start=b.regionStart;r.end=b.regionEnd;r.diff=b.differenceDb;r.meanDiff=b.meanDifferenceDb;r.worstDiff=b.worstDifferenceDb;r.worstFrame=b.worstFrame;r.point=int(o.capture);
        r.converted=std::move(static_cast<table::Converted&>(b));r.ready=true;}catch(const std::exception&e){r.error=e.what();}return r;});
    baked={};describeBake(false);setStatus(L"BUSY  |  PLAYING ONE NOTE OF THE PANEL ON A PRIVATE ENGINE (LIVE SOUND UNTOUCHED)");SetTimer(window,1,40,nullptr);}
  void bakeFinished(){if(!baking.valid()||baking.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;baked=baking.get();
    // A cancellation requested even just before completion must never publish a stale table.
    if(bakeCancel&&bakeCancel->load(std::memory_order_relaxed)){baked={};baked.error="Cancelled";}bakeCancel.reset();describeBake();}
  void storeBake(){
    if(!bakeReady())return;importRevision=owner.readAssetsRevision?owner.readAssetsRevision():0;importSlot=importTarget();importVco=vco;
    auto c=baked.converted;std::string name=limitName(baked.keyframes?baked.played:"BAKE "+baked.played.substr(0,baked.played.find(' ')));
    preparation=worker.submit([c,name]()mutable{return table::prepareUser(std::move(c.samples),c.length,c.frames,name,48000,0u,std::move(c.positions));});
    setStatus(L"PREPARING USER TABLE OFF THE AUDIO THREAD...");SetTimer(window,1,40,nullptr);describeBake(false);}
  void describeBake(bool status=true){
    bool busy=baking.valid()||preparation.valid();int target=importTarget();
    bool ab=abMode();
    for(HWND c:{bakeNote,bakeFrames,bakeLevel,bakePhase,bakeMode})EnableWindow(c,!busy);EnableWindow(bakeTime,!busy&&!ab);
    bool list=listMode();
    for(int id:{IdBakeSetA,IdBakeSetB}){HWND h=GetDlgItem(window,id);EnableWindow(h,!busy&&(ab||(list&&keyList.size()<16)));bool set=id==IdBakeSetA?keyA.has_value():keyB.has_value();
      if(list)SetWindowTextW(h,id==IdBakeSetA?L"ADD PANEL":L"ADD FILE...");else SetWindowTextW(h,id==IdBakeSetA?L"TAKE A":L"TAKE B");(void)set;InvalidateRect(h,nullptr,FALSE);}EnableWindow(bakeCapture,!busy&&table::bake::tapAvailable);EnableWindow(GetDlgItem(window,IdBakeDc),!busy);EnableWindow(GetDlgItem(window,IdBakeFreeze),!busy&&freezeMode(bakeModeIndex()));EnableWindow(GetDlgItem(window,IdBake),!busy);
    HWND clear=GetDlgItem(window,IdBakeCancel);bool rendering=baking.valid();
    SetWindowTextW(clear,rendering?L"CANCEL":L"CLEAR");
    EnableWindow(clear,rendering?(bakeCancel&&!bakeCancel->load(std::memory_order_relaxed)):(!busy&&(baked.ready||!baked.error.empty()||(list&&!keyList.empty()))));EnableWindow(GetDlgItem(window,IdBakeCompare),!busy&&baked.ready&&!baked.diff.empty());
    HWND go=GetDlgItem(window,IdBakeStore);SetWindowTextW(go,L"STORE");EnableWindow(go,bakeReady());
    for(int id:{IdBakeDc,IdBakeFreeze,IdBake,IdBakeCancel,IdBakeCompare,IdBakeStore})InvalidateRect(GetDlgItem(window,id),nullptr,FALSE);
    if(status){auto users=owner.readAssets?owner.readAssets():table::Document{};
      if(rendering)setStatus(bakeCancel&&bakeCancel->load(std::memory_order_relaxed)?L"CANCELLING...":L"RENDERING OFFLINE...");
      else if(!baked.error.empty())setStatus(upper(wide(baked.error)),true);
      else if(baked.ready)setStatus(L"BAKED  |  PRESS STORE");
      else setStatus(L"READY  |  PRESS BAKE");}
    InvalidateRect(window,nullptr,FALSE);}
  std::vector<std::wstring> bakeReport()const{
    std::vector<std::wstring>lines;
    if(!baked.error.empty()){lines.push_back(L"ERROR      "+upper(wide(baked.error)));return lines;}
    if(!baked.ready)return lines;
    lines.push_back(L"BAKED      "+std::to_wstring(baked.converted.frames)+L" FRAMES \x00D7 "+std::to_wstring(baked.converted.length)+L" SAMPLES");
    lines.push_back(L"NOTE       "+dashes(upper(wide(baked.played))));
    wchar_t cap[160];static const wchar_t*points[]={L"OUTPUT",L"OSC",L"FILTER",L"AMP"};
    if(baked.keyframes)swprintf_s(cap,L"TAP        %s  -  EACH FRAME AT ITS AMP-ENVELOPE PEAK",points[size_t(baked.point)]);
    else swprintf_s(cap,L"TAP        %s  -  %.2f TO %.2f S AFTER NOTE ON  -  PEAK %.1f DB",points[size_t(baked.point)],baked.start,baked.end,baked.peakDb);lines.push_back(cap);
    changeLines(lines,upper(wide(baked.details)));
    if(baked.keyframes&&baked.waveMorph)lines.push_back(L"CHECK      A AND B ARE EACH RENDERED AS SET  -  THE FRAMES MORPH BETWEEN THEIR WAVEFORMS");
    else if(baked.keyframes)lines.push_back(baked.rough?L"CHECK      SWITCHES THAT DIFFER BETWEEN A AND B STAY AT A (WAVE, MODES, TYPES)":L"CHECK      A AND B DIFFER ONLY IN CONTINUOUS CONTROLS");
    else lines.push_back(baked.rough?L"CHECK      SOME FRAMES DO NOT REPEAT CLEANLY: TRY ONE VOICE, NO DETUNE, OR EFFECTS OFF":L"CHECK      EVERY FRAME REPEATS CLEANLY");
    if(!baked.keyframes&&!baked.diff.empty()){wchar_t d[160];swprintf_s(d,L"COMPARE    TABLE VS LIVE  -  %.1f DB AVERAGE HARMONIC DIFFERENCE  -  WORST %.1f DB AT FRAME %d/%d",baked.meanDiff,baked.worstDiff,baked.worstFrame+1,baked.converted.frames);lines.push_back(d);if(bakeCompare)lines.push_back(L"SCALE      0 TO 12 DB PER FRAME  -  OUTLINED BARS ARE OVER 6 DB");}
    return lines;}
  static constexpr int OverviewColumns=640;
  Rect overviewRect()const{using namespace programmerGrid;auto p=plot();return {p.x,p.bottom()-OverviewH,p.w,OverviewH};}
  int regionDrag=0; // 1 = start handle, 2 = end handle
  bool showsOverview()const{return tab==Import&&session.recording&&!session.overview.empty()&&session.duration>0;}
  double secondsAt(int x)const{Rect r=zr(overviewRect());return std::clamp(double(x-r.x)/std::max(1,r.w),0.,1.)*session.duration;}
  int xAt(double seconds)const{Rect r=zr(overviewRect());return r.x+int(std::lround(seconds/session.duration*r.w));}
  bool regionStartDrag(int x,int y){if(!showsOverview()||analysis.valid()||preparation.valid())return false;Rect r=zr(overviewRect());if(x<r.x-z(4)||x>r.x+r.w+z(4)||y<r.y||y>r.y+r.h)return false;
    regionDrag=std::abs(x-xAt(session.regionStart))<=std::abs(x-xAt(session.regionEnd))?1:2;SetCapture(window);regionMove(x);return true;}
  void regionMove(int x){double t=secondsAt(x),gap=std::min(.02,session.duration/4);
    if(regionDrag==1)session.regionStart=std::clamp(t,0.,session.regionEnd-gap);else session.regionEnd=std::clamp(t,session.regionStart+gap,session.duration);InvalidateRect(window,nullptr,FALSE);}
  void regionEndDrag(int x){regionMove(x);regionDrag=0;ReleaseCapture();Session s=session;s.resynth.regionStart=session.regionStart;s.resynth.regionEnd=session.regionEnd;startAnalysis(std::move(s));}
  void paintOverview(HDC dc){
    const auto&s=style();Rect r=zr(overviewRect());int mid=r.y+r.h/2,half=r.h/2-z(2);
    HGDIOBJ old=SelectObject(dc,dimPen);int a=xAt(session.regionStart),b=xAt(session.regionEnd);
    for(int x=0;x<r.w;++x){auto c=session.overview[size_t(x)*OverviewColumns/size_t(std::max(1,r.w))];int px=r.x+x;
      SelectObject(dc,px>=a&&px<=b?wavePen:dimPen);MoveToEx(dc,px,mid-int(c.second*half),nullptr);LineTo(dc,px,mid-int(c.first*half)+1);}
    HBRUSH h=HBRUSH(GetStockObject(DC_BRUSH));SetDCBrushColor(dc,ref(s.activePrimary));
    for(int x:{a,b}){RECT m{x-z(1),r.y,x+z(1),r.y+r.h};FillRect(dc,&m,h);}
    SelectObject(dc,old);
    wchar_t t[96];swprintf_s(t,L"REGION %.2f TO %.2f S",session.regionStart,session.regionEnd);
    auto o=overviewRect();ctext(dc,{o.x,o.y-programmerGrid::LineH,o.w,programmerGrid::LineH},t,s.readoutText,DT_RIGHT|DT_NOCLIP,0);}
  // A readout line: the label at the canvas inset, the value in the value column.
  void readout(HDC dc,int i,const std::wstring&line,uint32_t colour){auto t=normalize(line);size_t gap=t.find(L"  ");
    if(gap==std::wstring::npos){ctext(dc,programmerGrid::canvasLine(i),t,colour,DT_LEFT,0);return;}size_t v=t.find_first_not_of(L' ',gap);
    ctext(dc,programmerGrid::canvasLine(i),t.substr(0,gap),colour,DT_LEFT,0);if(v!=std::wstring::npos)ctext(dc,programmerGrid::canvasValue(i),t.substr(v),colour,DT_LEFT|DT_END_ELLIPSIS,0);}
  void paintStack(HDC dc,const table::Converted&c,size_t lineCount,int reserve=0){
    int shown=std::min(c.frames,24);Rect p=zr(programmerGrid::plot());
    using namespace programmerGrid;int top=p.y+z(LineH)*(int(std::min<size_t>(lineCount,8))+1),bottom=p.y+p.h-z(reserve);if(bottom-top<z(2*LineH))return;
    int amplitude=std::max(1,(bottom-top)/StackAmplitude),lean=p.w/StackLean,width=p.w-lean,rise=bottom-top-2*amplitude;
    std::vector<POINT>pts(129);HGDIOBJ old=SelectObject(dc,dimPen);
    for(int k=0;k<shown;++k){int f=shown<=1?0:int(std::lround(double(k)*(c.frames-1)/(shown-1)));int ox=p.x+(shown>1?lean*k/(shown-1):0),oy=top+amplitude+(shown>1?rise*k/(shown-1):0);
      for(int i=0;i<=128;++i){float v=c.samples[size_t(f)*c.length+size_t(i%128)*c.length/128];pts[size_t(i)]={ox+i*width/128,oy-int(v*amplitude)};}
      SelectObject(dc,k==shown-1||k==0?wavePen:dimPen);plotLine(dc,pts.data(),129);}
    SelectObject(dc,old);}
  void paintBake(HDC dc){
    const auto&s=style();auto lines=bakeReport();
    if(lines.empty()&&listMode()){ctext(dc,programmerGrid::canvasLine(0),L"KEYFRAMES: ONE TABLE THAT MORPHS THROUGH SEVERAL PANELS",s.primaryText,DT_LEFT,0);
      if(keyList.empty())ctext(dc,programmerGrid::canvasLine(1),L"ADD PANEL TAKES THE CURRENT PANEL (LOAD A PRESET FIRST); ADD FILE... TAKES A RECORDING. THEN BAKE.",s.readoutText,DT_LEFT,0);
      for(size_t i=0;i<keyList.size()&&i<7;++i){const auto&key=keyList[i];wchar_t t[160];
        if(!key.panel)swprintf_s(t,L"KEY %d   RECORDING  -  %s",int(i+1),upper(key.file.filename().wstring()).c_str());
        else{int differs=0,prev=-1;for(int j=int(i)-1;j>=0;--j)if(keyList[size_t(j)].panel){prev=j;break;}
          if(prev>=0){for(int k=0;k<Count;++k)differs+=key.capture.state[k]!=keyList[size_t(prev)].capture.state[k];swprintf_s(t,L"KEY %d   PANEL   -  %d CONTROLS DIFFER FROM KEY %d",int(i+1),differs,prev+1);}
          else swprintf_s(t,L"KEY %d   PANEL",int(i+1));}
        readout(dc,int(i)+1,i==6&&keyList.size()>7?std::wstring(L"MORE  ")+std::to_wstring(keyList.size()-6)+L" KEYS":std::wstring(t),s.readoutText);}
      if(baking.valid())ctext(dc,programmerGrid::canvasLine(std::min<int>(8,int(keyList.size())+2)),L"RENDERING...",s.readoutText,DT_LEFT,0);return;}
    if(lines.empty()){if(abMode()){readout(dc,0,keyA?L"A  TAKEN FROM THE PANEL":L"A  \x2014",s.readoutText);readout(dc,1,keyB?L"B  TAKEN FROM THE PANEL":L"B  \x2014",s.readoutText);}
      ctext(dc,programmerGrid::plot(),baking.valid()?L"RENDERING...":L"PRESS BAKE TO PLAY ONE NOTE OF THE PANEL ON A PRIVATE ENGINE AND TURN IT INTO FRAMES",hintText(),DT_CENTER);return;}
    for(size_t i=0;i<lines.size()&&i<8;++i)readout(dc,int(i),lines[i],i==0?s.primaryText:s.readoutText);
    if(baked.ready&&bakeCompare&&!baked.diff.empty()){paintDifference(dc,lines.size());return;}
    if(baked.ready)paintStack(dc,baked.converted,lines.size());}
  // COMPARE view: one bar per frame, harmonic-level difference to the live render, 0-12 dB.
  void paintDifference(HDC dc,size_t lineCount){
    using namespace programmerGrid;const auto&s=style();(void)lineCount;
    // 0-12 dB on the plot's last 6 lines (3 dB = 24 = 6 units); scale labels centred on their ticks in the label column, bars in the value column.
    const Rect pl=plot();const int chartH=6*LineH,chartBottom=pl.bottom()-1-programmerGrid::Unit,chartTop=chartBottom-chartH;Rect p=zr({ValueX,chartTop,pl.right()-ValueX,chartH+1});
    int n=int(baked.diff.size());HBRUSH b=HBRUSH(GetStockObject(DC_BRUSH));HGDIOBJ old=SelectObject(dc,gridPen);
    const int zero=p.y+p.h-1,span=p.h-1;
    for(int db:{0,3,6,9,12}){int y=zero-span*db/12;if(db){MoveToEx(dc,p.x,y,nullptr);LineTo(dc,p.x+p.w,y);}ctext(dc,{pl.x,chartBottom-chartH*db/12-LineH/2,ValueX-Gutter-pl.x,LineH},std::to_wstring(db)+L" DB",hintText(),DT_RIGHT,0);}
    SelectObject(dc,zeroPen);MoveToEx(dc,p.x,zero,nullptr);LineTo(dc,p.x+p.w,zero);
    for(int f=0;f<n;++f){int x0=p.x+f*p.w/n,x1=p.x+(f+1)*p.w/n,h=int(std::lround(std::min(12.,baked.diff[size_t(f)])/12*span));if(h<1)continue;
      RECT r{x0+(n<=64?z(1):0),zero-h,x1-(n<=64?z(1):0),zero};SetDCBrushColor(dc,ref(s.activePrimary));if(baked.diff[size_t(f)]>6)FrameRect(dc,&r,b);else FillRect(dc,&r,b);}
    SelectObject(dc,old);}
  void paintImport(HDC dc){
    const auto&s=style();auto lines=importReport();for(size_t i=0;i<lines.size()&&i<8;++i)readout(dc,int(i),lines[i],i==0?s.primaryText:s.readoutText);
    if(lines.empty()){ctext(dc,programmerGrid::plot(),L"DROP A WAV FILE HERE OR PRESS CHOOSE FILE",hintText(),DT_CENTER);return;}
    if(!session.ready)return;
    if(showsOverview()){paintStack(dc,session.converted,lines.size(),programmerGrid::OverviewH+programmerGrid::LineH);paintOverview(dc);}
    else paintStack(dc,session.converted,lines.size());(void)s;}
  void paintEdit(HDC dc){
    const auto&s=style();if(!drawReady){ctext(dc,programmerGrid::plot(),L"NO TABLE SELECTED",hintText(),DT_CENTER);return;}
    Rect p=zr(programmerGrid::plot());HGDIOBJ old=SelectObject(dc,gridPen);int n=drawn.length;
    if(tool==draw::Tool::Harmonics){                                   // bars for partials 1..K, linear peak amplitude, bottom-up
      auto X=draw::spectrum(drawn);int K=draw::harmonicBars(n);HBRUSH b=HBRUSH(GetStockObject(DC_BRUSH));int gap=z(2);
      for(int k=1;k<=K;++k){int x0=p.x+(k-1)*p.w/K,x1=p.x+k*p.w/K;MoveToEx(dc,x1-1,p.y,nullptr);LineTo(dc,x1-1,p.y+p.h);
        int h=int(std::lround(std::min(1.,std::abs(X[size_t(k)]))*(p.h-1)));if(!h)continue;
        SetDCBrushColor(dc,ref(drawEditable?s.activePrimary:hintText()));RECT r{x0+gap,p.y+p.h-h,x1-1-gap,p.y+p.h};FillRect(dc,&r,b);}
      SelectObject(dc,old);return;}
    for(int i=0;i<=n;++i){if(n>32&&i%(n/32))continue;int x=i==n?p.x+p.w-1:z(programmerGrid::pointX(i,n));MoveToEx(dc,x,p.y,nullptr);LineTo(dc,x,p.y+p.h);}
    SelectObject(dc,zeroPen);int mid=deviceY(p,0);MoveToEx(dc,p.x,mid,nullptr);LineTo(dc,p.x+p.w,mid);
    std::vector<POINT>pts(size_t(n)+1);for(int i=0;i<=n;++i)pts[size_t(i)]={i==n?p.x+p.w:z(programmerGrid::pointX(i,n)),deviceY(p,drawn.points[size_t(i%n)]/128.)};
    SelectObject(dc,wavePen);plotLine(dc,pts.data(),int(pts.size()));
    if(drawEditable&&n<=128){HBRUSH b=HBRUSH(GetStockObject(DC_BRUSH));SetDCBrushColor(dc,ref(s.activePrimary));int h=z(2);for(int i=0;i<n;++i){RECT r{pts[size_t(i)].x-h,pts[size_t(i)].y-h,pts[size_t(i)].x+h+1,pts[size_t(i)].y+h+1};FillRect(dc,&r,b);}}
    SelectObject(dc,old);
    if(!drawEditable)ctext(dc,programmerGrid::canvasLine(0),L"READ ONLY  -  COPY THIS FRAME TO A USER SLOT TO DRAW",hintText(),DT_LEFT,0);}
  void paintTo(HDC target){
    if(cacheKey!=key()||!layer.dc)buildStatic();
    HDC dc=frameBuffer.dc;BitBlt(dc,0,0,layer.w,layer.h,layer.dc,0,0,SRCCOPY);const auto&s=style();
    text(dc,programmerGrid::title(),L"WAVE PROGRAMMER",s.headerText,DT_LEFT,0,titleFont);
    table::Document users;const table::Table*t=current(users);
    wchar_t pos[32];swprintf_s(pos,L"POS: %.1f%%",position()*100);text(dc,programmerGrid::position(),pos,s.readoutText,DT_LEFT);
    if(tab==Import){if(session.ready)paintStrip(dc,session.converted.samples.data(),session.converted.length,session.converted.frames,-1,false);}
    else if(tab==Bake){if(baked.ready)paintStrip(dc,baked.converted.samples.data(),baked.converted.length,baked.converted.frames,-1,false);}
    else paintStrip(dc,t);
    if(tab==Browse){if(t)paintWave(dc,*t,true);else ctext(dc,programmerGrid::plot(),L"EMPTY USER SLOT  -  SILENT  -  IMPORT A WAV FILE OR DRAW A FRAME",hintText(),DT_CENTER);}
    else if(tab==Edit)paintEdit(dc);
    else if(tab==Import)paintImport(dc);
    else paintBake(dc);
    text(dc,programmerGrid::status(),statusText,statusWarning?warningText():s.readoutText,DT_LEFT);
    GdiFlush();BitBlt(target,0,0,layer.w,layer.h,dc,0,0,SRCCOPY);}
  void paint(){PAINTSTRUCT ps;HDC dc=BeginPaint(window,&ps);paintTo(dc);EndPaint(window,&ps);}

  // ------------------------------------------------------------- EDIT (draw)
  bool drawReady=false,drawEditable=false,drawCopySupported=true,drawing=false;
  draw::Tool tool=draw::Tool::Pencil;std::vector<draw::Point>strokePath;draw::Spectrum strokeSpectrum;std::set<int>keys;int pendingIndex=0;
  draw::Frame drawn{},beforeStroke{};draw::History history;
  int drawnIndex=0,lastPoint=0;double lastAmplitude=0;uint64_t drawnRevision=0;const table::Table*drawContext=nullptr;
  struct DrawPublication{table::Document doc;int slot=0,vco=0;uint64_t revision=0;bool copy=false,table=false;std::wstring done;};
  std::future<DrawPublication>drawJob;std::vector<std::pair<HWND,bool>>drawDisabled;bool pushDrawHistory=false;
  draw::History historyBefore;draw::Frame drawnBefore{};
  void rememberBefore(const draw::Frame&f){historyBefore=history;drawnBefore=f;}
  void restoreBefore(){history=historyBefore;drawn=drawnBefore;}
#include "WaveDraw.h"
  bool preparing()const{return analysis.valid()||preparation.valid()||drawJob.valid()||baking.valid();}

  // ------------------------------------------------------------- messages
  void layout(){for(auto&c:children){Rect s=zr(c.r);SetWindowPos(c.window,nullptr,s.x,s.y,s.w,c.combo?s.h+z(220):s.h,SWP_NOZORDER|SWP_NOACTIVATE);SendMessageW(c.window,WM_SETFONT,WPARAM(font),FALSE);if(c.combo)fitCombo(c.window,s.h);}}
  void makeFont(){inkCache.clear();for(HFONT*f:{&font,&canvasFont,&titleFont})if(*f)DeleteObject(*f);
    font=CreateFontW(-z(programmerGrid::ControlType),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,NONANTIALIASED_QUALITY,0,L"Tahoma");
    canvasFont=CreateFontW(-z(programmerGrid::CanvasType),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,NONANTIALIASED_QUALITY,0,L"Tahoma");
    titleFont=CreateFontW(-z(programmerGrid::TitleType),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,NONANTIALIASED_QUALITY,0,L"Tahoma");}
  void timer(){analysisFinished();bakeFinished();importFinished();drawFinished();if(!preparing())KillTimer(window,1);}
  void command(int id,int code,HWND from){
    if(drawJob.valid())return; // a completed edit owns the frame until it publishes
    if(id!=IdClear&&id!=IdCopyFrame&&id!=IdTableOps)armed=0;
    switch(id){
      case IdTabBrowse:selectTab(Browse);return;case IdTabEdit:selectTab(Edit);return;case IdTabImport:selectTab(Import);return;case IdTabBake:selectTab(Bake);return;
      case IdVco1:case IdVco2:vco=id==IdVco1?0:1;selectBank();populate();return;
      case IdBank:if(code==CBN_SELCHANGE)populate();return;
      case IdTable:if(code==CBN_SELENDOK){int index=int(SendMessageW(list,CB_GETCURSEL,0,0));if(index>=0){int which=selectedSource();change(oscParam(vco,which?2:1),(which?index:table::factoryBank().tables[listIds[index]].id)/double(which?15:65535));tableSource(which?2:1);}describe();}return;
      case IdSample:if(code==CBN_SELCHANGE){change(oscParam(vco,4),SendMessageW(sample,CB_GETCURSEL,0,0)/2.);describe();}return;
      case IdFrame:if(code==CBN_SELCHANGE){change(oscParam(vco,5),double(SendMessageW(frame,CB_GETCURSEL,0,0)));describe();}return;
      case IdSlot:if(code==CBN_SELENDOK){int index=selectedSlot();change(oscParam(vco,2),index/15.);auto assets=owner.readAssets?owner.readAssets():table::Document{};
        if(assets.slots[index]){tableSource(2);SendMessageW(bank,CB_SETCURSEL,std::size(table::FamilyNames),0);populate();}else setStatus(L"EMPTY SLOT SELECTED AS IMPORT TARGET  |  PLAYBACK UNCHANGED");}return;
      case IdPrevious:stepPosition(-1);return;case IdNext:stepPosition(1);return;
      case IdExport:exportWav();return;
      case IdClear:{int s=importTarget();table::Document users;current(users);if(!users.slots[s])return;wchar_t q[160];swprintf_s(q,L"PRESS CLEAR SLOT AGAIN TO EMPTY USER %d",s+1);if(confirm(id,q)){wchar_t d[64];swprintf_s(d,L"USER %d CLEARED",s+1);publish(nullptr,s,d);}return;}
      case IdCopyTable:{table::Document users;const table::Table*t=current(users);if(!t||t->rootBin!=1)return;int s=selectedSlot();
        if(users.slots[s]){wchar_t q[160];swprintf_s(q,L"PRESS COPY TABLE AGAIN TO REPLACE USER %d",s+1);if(!confirm(id,q))return;}
        std::string name;for(char c:t->name)if(c)name+=c;else break;if(selectedSource())name=users.slots[size_t(SendMessageW(list,CB_GETCURSEL,0,0))]->name;
        try{wchar_t d[64];swprintf_s(d,L"COPIED TO USER %d",s+1);publish(table::prepareUser(t->pcm,t->length,t->frames,name,0,0),s,d);}catch(const std::exception&e){setStatus(e.what(),true);}return;}
      case IdChoose:chooseFile();return;
      case IdChannel:if(code==CBN_SELCHANGE)reanalyze();return;
      case IdDc:session.removeDC=!session.removeDC;InvalidateRect(from,nullptr,FALSE);if(session.bytes){Session s=session;startAnalysis(std::move(s));}return;
      case IdLevel:if(code==CBN_SELCHANGE&&session.bytes){Session s=session;s.flatten=SendMessageW(level,CB_GETCURSEL,0,0)==1;startAnalysis(std::move(s));}return;
      case IdPitch:case IdPhase:case IdFrames:if(code==CBN_SELCHANGE&&session.bytes){Session s=session;readRecordingOptions(s.resynth);startAnalysis(std::move(s));}return;
      case IdLayout:case IdLayout+1:case IdLayout+2:if(session.bytes){Session s=session;int i=id-IdLayout;
        bool recordingRow=session.recording&&session.layoutChoice<=1&&!session.choices.empty()&&session.choices[0]==0;
        if(recordingRow&&i==1){int k=s.resynth.average;s.resynth.average=k>=8?1:k*2;startAnalysis(std::move(s));return;}
        if(recordingRow&&i==2&&session.choices.size()<=1){s.resynth.regionStart=s.resynth.regionEnd=-1;startAnalysis(std::move(s));return;}
        s.layoutChoice=(recordingRow&&i==2?1:i)+1;startAnalysis(std::move(s));}return;
      case IdCancel:session={};describeImport();return;
      case IdImport:startImport();return;case IdImportNoise:startNoiseImport();return;
      case IdBake:startBake();return;case IdBakeStore:storeBake();return;case IdBakeCancel:if(baking.valid()){stopBake();describeBake();return;}if(listMode()&&!baked.ready&&baked.error.empty())keyList.clear();baked={};bakeCompare=false;describeBake();InvalidateRect(window,nullptr,FALSE);return;case IdBakeCompare:bakeCompare=!bakeCompare;describeBake();InvalidateRect(window,nullptr,FALSE);return;
      case IdBakeDc:bakeDc=!bakeDc;InvalidateRect(from,nullptr,FALSE);return;
      case IdBakeFreeze:bakeFreeze=!bakeFreeze;describeBake(false);InvalidateRect(from,nullptr,FALSE);return;
      case IdBakeMode:if(code==CBN_SELCHANGE){describeBake();InvalidateRect(window,nullptr,FALSE);}return;
      case IdBakeSetA:case IdBakeSetB:if(listMode()){
          if(id==IdBakeSetA){UiKey k;if(!takePanel(k.capture))return;keyList.push_back(std::move(k));}
          else{wchar_t path[32768]{};OPENFILENAMEW d{sizeof d};d.hwndOwner=window;d.lpstrFilter=L"WAVE files\0*.wav\0\0";d.lpstrFile=path;d.nMaxFile=32768;d.Flags=OFN_NOCHANGEDIR|OFN_FILEMUSTEXIST;
            if(!GetOpenFileNameW(&d))return;addKeyFile(path);}
          describeBake(false);InvalidateRect(window,nullptr,FALSE);
          setStatus(L"KEYFRAMES: "+std::to_wstring(keyList.size())+L"  |  ADD A PANEL (LOAD A PRESET FIRST) OR A RECORDING, THEN BAKE");return;}
        table::keyframe::CapturedPanel capture;if(!takePanel(capture))return;(id==IdBakeSetA?keyA:keyB)=std::move(capture);describeBake(false);
        setStatus(id==IdBakeSetA?L"A TAKEN FROM THE CURRENT PANEL  |  CHANGE THE PANEL, THEN PRESS B":L"B TAKEN FROM THE CURRENT PANEL  |  PRESS BAKE");return;
    }
    drawCommand(id,code);}
  void clickStrip(int x,int y){
    table::Document users;const table::Table*t=current(users);if(!t||tab==Import)return;int count=std::min(t->frames,programmerGrid::StripCells);
    for(int i=0;i<count;++i){Rect c=zr(programmerGrid::stripCell(i));if(x>=c.x&&x<c.x+c.w&&y>=c.y&&y<c.y+c.h+z(programmerGrid::MarkerH)){int f=count<=1?0:int(std::lround(double(i)*(t->frames-1)/(count-1)));
      if(tab==Edit){drawnIndex=f;SendMessageW(drawFrames,CB_SETCURSEL,f,0);reloadDraw();}else{change(oscParam(vco,3),t->frames>1?double(f)/(t->frames-1):0);describe();}return;}}}
  static LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    auto*self=reinterpret_cast<WaveProgrammer*>(GetWindowLongPtrW(w,GWLP_USERDATA));
    if(msg==WM_NCCREATE){self=static_cast<WaveProgrammer*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);self->window=w;SetWindowLongPtrW(w,GWLP_USERDATA,LONG_PTR(self));}
    if(!self)return DefWindowProcW(w,msg,wp,lp);
    switch(msg){
      case WM_ERASEBKGND:return 1;
      case WM_PAINT:self->paint();return 0;
      case WM_PRINTCLIENT:self->paintTo(HDC(wp));return 0;
      case WM_MEASUREITEM:{auto item=reinterpret_cast<MEASUREITEMSTRUCT*>(lp);if(item&&item->CtlType==ODT_COMBOBOX){item->itemHeight=self->z(14);return TRUE;}break;}
      case WM_DRAWITEM:{auto item=reinterpret_cast<DRAWITEMSTRUCT*>(lp);if(!item)break;
        if(item->CtlType==ODT_COMBOBOX){const auto&s=self->style();bool sel=item->itemState&ODS_SELECTED;HBRUSH b=HBRUSH(GetStockObject(DC_BRUSH));SetDCBrushColor(item->hDC,ref(sel?s.selectorPressed:s.fieldFace));FillRect(item->hDC,&item->rcItem,b);
          if(item->itemID!=UINT(-1)){wchar_t t[512]{};SendMessageW(item->hwndItem,CB_GETLBTEXT,item->itemID,LPARAM(t));SetTextColor(item->hDC,ref(sel?s.activePrimary:s.readoutText));SetBkMode(item->hDC,TRANSPARENT);HGDIOBJ old=SelectObject(item->hDC,self->font);RECT r=item->rcItem;r.left+=self->z(programmerGrid::TextPad);DrawTextW(item->hDC,t,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(item->hDC,old);}return TRUE;}
        if(item->CtlType==ODT_BUTTON){wchar_t t[256]{};GetWindowTextW(item->hwndItem,t,256);
          self->drawControl(item->hDC,item->rcItem,int(item->CtlID),t,(item->itemState&ODS_SELECTED)!=0,!(item->itemState&ODS_DISABLED));return TRUE;}break;}
      case WM_DPICHANGED:{self->dpi=HIWORD(wp);self->makeFont();self->layout();auto r=reinterpret_cast<RECT*>(lp);SetWindowPos(w,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);self->cacheKey=0;InvalidateRect(w,nullptr,FALSE);return 0;}
      case WM_TIMER:self->timer();return 0;
      case WM_DROPFILES:{HDROP drop=HDROP(wp);wchar_t path[32768]{};bool ok=DragQueryFileW(drop,0,path,32768)>0;DragFinish(drop);if(ok&&!self->preparing())self->openFile(path);return 0;}
      case WM_LBUTTONDOWN:{int x=GET_X_LPARAM(lp),y=GET_Y_LPARAM(lp);if(self->tab==Edit&&self->strokeStart(x,y))return 0;if(self->regionStartDrag(x,y))return 0;self->clickStrip(x,y);return 0;}
      case WM_MOUSEMOVE:if(self->regionDrag){self->regionMove(GET_X_LPARAM(lp));return 0;}if(self->drawing){self->drawPoint(GET_X_LPARAM(lp),GET_Y_LPARAM(lp));return 0;}break;
      case WM_LBUTTONUP:if(self->regionDrag){self->regionEndDrag(GET_X_LPARAM(lp));return 0;}if(self->drawing){self->strokeEnd(GET_X_LPARAM(lp),GET_Y_LPARAM(lp));return 0;}break;
      case WM_CANCELMODE:case WM_CAPTURECHANGED:if(self->regionDrag&&msg==WM_CANCELMODE){self->regionDrag=0;ReleaseCapture();InvalidateRect(w,nullptr,FALSE);return 0;}if(self->drawing){self->drawn=self->beforeStroke;self->drawing=false;if(msg==WM_CANCELMODE&&GetCapture()==w)ReleaseCapture();InvalidateRect(w,nullptr,FALSE);return 0;}break;
      case WM_CTLCOLORLISTBOX:{const auto&s=self->style();SetTextColor(HDC(wp),ref(s.readoutText));SetBkColor(HDC(wp),ref(s.fieldFace));SetDCBrushColor(HDC(wp),ref(s.fieldFace));return LRESULT(GetStockObject(DC_BRUSH));}
      case WM_CLOSE:ShowWindow(w,SW_HIDE);return 0;
      case WM_COMMAND:self->command(LOWORD(wp),HIWORD(wp),HWND(lp));return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);}
  // Declared last so it is destroyed first: queued jobs are dropped and the
  // running one finishes before the futures and window state go away.
  ProgrammerWorker worker;
public:
  explicit WaveProgrammer(Editor&o):owner(o){}
  ~WaveProgrammer(){stopBake();if(window)DestroyWindow(window);if(instance)UnregisterClassW(L"Xsynth2000WaveProgrammer",instance);if(font)DeleteObject(font);if(canvasFont)DeleteObject(canvasFont);if(titleFont)DeleteObject(titleFont);releasePens();}
  void refreshTheme(){cacheKey=0;if(window){InvalidateRect(window,nullptr,FALSE);for(auto&c:children)InvalidateRect(c.window,nullptr,FALSE);}}
  Tab currentTab()const{return tab;}
#if XS_MORPH_SWEEP
  // MORPH page BAKE TABLE...: the BAKE tab with MODE: MORPH SWEEP.
  void openBakeMorph(HWND parent,int oscillator){open(parent,oscillator);SendMessageW(bakeMode,CB_SETCURSEL,4,0);selectTab(Bake);}
#endif
  void open(HWND parent,int oscillator,bool visible=true){
    vco=oscillator;if(parent&&!IsWindowVisible(parent))visible=false;
    if(!window){
      dpi=parent?int(GetDpiForWindow(parent)):96;if(dpi<96)dpi=96;makeFont();
      WNDCLASSW cls{};cls.lpfnWndProc=proc;GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&proc),&instance);
      cls.hInstance=instance;cls.lpszClassName=L"Xsynth2000WaveProgrammer";cls.hCursor=LoadCursor(nullptr,IDC_ARROW);RegisterClassW(&cls);
      RECT r{0,0,z(programmerGrid::Width),z(programmerGrid::Height)};AdjustWindowRectEx(&r,WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU,FALSE,WS_EX_TOOLWINDOW|WS_EX_ACCEPTFILES);
      window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_ACCEPTFILES,cls.lpszClassName,L"WAVE PROGRAMMER",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,100,100,r.right-r.left,r.bottom-r.top,parent,nullptr,instance,this);
      using namespace programmerGrid;const unsigned B=bit(Browse),E=bit(Edit),I=bit(Import),Top=B|E|I;
      child(L"BUTTON",L"BROWSE",IdTabBrowse,programmerGrid::tab(0),All);child(L"BUTTON",L"EDIT",IdTabEdit,programmerGrid::tab(1),All);child(L"BUTTON",L"IMPORT",IdTabImport,programmerGrid::tab(2),All);child(L"BUTTON",L"BAKE",IdTabBake,programmerGrid::tab(3),All);
      child(L"BUTTON",L"VCO1",IdVco1,programmerGrid::vco(0),All);child(L"BUTTON",L"VCO2",IdVco2,programmerGrid::vco(1),All);
      bank=child(L"COMBOBOX",L"",IdBank,programmerGrid::bank(),All);for(auto name:table::FamilyNames)SendMessageA(bank,CB_ADDSTRING,0,LPARAM(name));SendMessageW(bank,CB_ADDSTRING,0,LPARAM(L"USER"));
      list=child(L"COMBOBOX",L"",IdTable,programmerGrid::table(),All);
      // BROWSE
      sample=child(L"COMBOBOX",L"",IdSample,cell(0,6,ToolsY),B);add(sample,{L"SAMPLE: HOLD",L"SAMPLE: LINEAR",L"SAMPLE: BAND"});
      frame=child(L"COMBOBOX",L"",IdFrame,cell(6,6,ToolsY),B);add(frame,{L"FRAME: STEP",L"FRAME: MORPH"});
      // TARGET: the USER slot every tab writes to (and the VCO plays from USER); the same cell on every tab, beside the commit at (10,2).
      slot=child(L"COMBOBOX",L"",IdSlot,cell(8,2,Command2Y),All);for(int i=1;i<=16;++i){auto n=L"TARGET: USER "+std::to_wstring(i);SendMessageW(slot,CB_ADDSTRING,0,LPARAM(n.c_str()));}
      child(L"BUTTON",L"COPY TABLE",IdCopyTable,cell(10,2,Command2Y),B);
      child(L"BUTTON",L"PREVIOUS",IdPrevious,cell(0,6,Command1Y),B);child(L"BUTTON",L"NEXT",IdNext,cell(6,6,Command1Y),B);
      child(L"BUTTON",L"EXPORT WAV...",IdExport,cell(0,4,Command2Y),B);child(L"BUTTON",L"CLEAR SLOT",IdClear,cell(4,4,Command2Y),B);
      // EDIT
      drawTool=child(L"COMBOBOX",L"",IdTool,cell(0,2,ToolsY),E);add(drawTool,{L"TOOL: PENCIL",L"TOOL: LINE",L"TOOL: CURVE",L"TOOL: SMOOTH",L"TOOL: HARMONIC"});
      drawStamp=child(L"COMBOBOX",L"",IdStamp,cell(2,2,ToolsY),E);add(drawStamp,{L"STAMP",L"STAMP: SINE",L"STAMP: TRIANGLE",L"STAMP: SAW",L"STAMP: SQUARE",L"STAMP: PULSE",L"STAMP: NOISE",L"STAMP: SILENCE"});
      drawResolution=child(L"COMBOBOX",L"",IdPoints,cell(4,2,ToolsY),E);add(drawResolution,{L"POINTS: 32",L"POINTS: 64",L"POINTS: 128",L"POINTS: 256"},3);
      drawFrames=child(L"COMBOBOX",L"",IdDrawFrames,cell(6,2,ToolsY),E);
      tableOps=child(L"COMBOBOX",L"",IdTableOps,cell(8,2,ToolsY),E);child(L"BUTTON",L"UNDO",IdUndo,cell(10,1,ToolsY),E);child(L"BUTTON",L"REDO",IdRedo,cell(11,1,ToolsY),E);
      // Command1: shape and level; Command2: tone, then TARGET and the commit.
      {const wchar_t*one[]={L"NORMALIZE",L"REMOVE DC",L"INVERT",L"REVERSE",L"MIRROR",L"ROTATE +1"};const int ids[]={IdTransform,IdTransform+1,IdTransform+2,IdTransform+3,IdShape,IdTransform+4};for(int i=0;i<6;++i)child(L"BUTTON",one[i],ids[i],cell(2*i,2,Command1Y),E);}
      add(tableOps,{L"TABLE",L"DUPLICATE FRAME",L"DELETE FRAME",L"KEY ON/OFF",L"MORPH FILL"});
      const wchar_t*shapes[]={L"FOLD",L"QUANTIZE",L"CRUSH",L"LOW-PASS"};for(int i=0;i<4;++i)child(L"BUTTON",shapes[i],IdShape+1+i,cell(2*i,2,Command2Y),E);
      copyFrame=child(L"BUTTON",L"COPY FRAME",IdCopyFrame,cell(10,2,Command2Y),E);
      // IMPORT
      channel=child(L"COMBOBOX",L"",IdChannel,cell(0,2,ToolsY),I);add(channel,{L"CH: AVERAGE",L"CH: LEFT",L"CH: RIGHT"});
      child(L"BUTTON",L"DC: REMOVE",IdDc,cell(6,2,ToolsY),I);level=child(L"COMBOBOX",L"",IdLevel,cell(8,2,ToolsY),I);add(level,{L"LEVEL: SOURCE",L"LEVEL: FLATTEN"});
      pitch=child(L"COMBOBOX",L"",IdPitch,cell(2,2,ToolsY),I);add(pitch,{L"PITCH: FOLLOW",L"PITCH: LOCK",L"PITCH: OCT -1",L"PITCH: OCT +1"});phase=child(L"COMBOBOX",L"",IdPhase,cell(10,2,ToolsY),I);add(phase,{L"PHASE: ALIGN",L"PHASE: KEEP",L"PHASE: OFF"});
      frames=child(L"COMBOBOX",L"",IdFrames,cell(4,2,ToolsY),I);add(frames,{L"FRAMES: 8",L"FRAMES: 16",L"FRAMES: 32",L"FRAMES: 64",L"FRAMES: 128",L"FRAMES: 256",L"FRAMES: AUTO"});SendMessageW(frames,CB_SETCURSEL,3,0);
      for(int i=0;i<3;++i)child(L"BUTTON",L"",IdLayout+i,cell(4*i,4,Command1Y),I);
      const unsigned K=bit(Bake);
      bakeNote=child(L"COMBOBOX",L"",IdBakeNote,cell(0,2,ToolsY),K);add(bakeNote,{L"NOTE: C1",L"NOTE: C2",L"NOTE: C3",L"NOTE: C4",L"NOTE: C5",L"NOTE: C6"},2);
      bakeTime=child(L"COMBOBOX",L"",IdBakeTime,cell(2,2,ToolsY),K);add(bakeTime,{L"TIME: 0.25 S",L"TIME: 0.5 S",L"TIME: 1 S",L"TIME: 2 S",L"TIME: 4 S",L"TIME: 8 S"},3);
      bakeFrames=child(L"COMBOBOX",L"",IdBakeFrames,cell(4,2,ToolsY),K);add(bakeFrames,{L"FRAMES: 8",L"FRAMES: 16",L"FRAMES: 32",L"FRAMES: 64",L"FRAMES: 128",L"FRAMES: 256",L"FRAMES: AUTO"},3);
      child(L"BUTTON",L"DC: REMOVE",IdBakeDc,cell(6,2,ToolsY),K);bakeLevel=child(L"COMBOBOX",L"",IdBakeLevel,cell(8,2,ToolsY),K);add(bakeLevel,{L"LEVEL: SOURCE",L"LEVEL: FLATTEN"});
      bakePhase=child(L"COMBOBOX",L"",IdBakePhase,cell(10,2,ToolsY),K);add(bakePhase,{L"PHASE: ALIGN",L"PHASE: KEEP",L"PHASE: OFF"});
      bakeCapture=child(L"COMBOBOX",L"",IdBakeCapture,cell(4,2,Command1Y),K);child(L"BUTTON",L"FREEZE",IdBakeFreeze,cell(6,2,Command1Y),K);
      if(table::bake::tapAvailable)add(bakeCapture,{L"TAP: OUTPUT",L"TAP: OSC",L"TAP: FILTER",L"TAP: AMP"});else add(bakeCapture,{L"TAP: OUTPUT"});bakeMode=child(L"COMBOBOX",L"",IdBakeMode,cell(0,4,Command1Y),K);add(bakeMode,{L"MODE: TIMELINE",L"MODE: A TO B WAVE",L"MODE: A TO B PARAM",L"MODE: KEYFRAMES"});if(XS_MORPH_SWEEP)add(bakeMode,{L"MODE: MORPH SWEEP"});
      child(L"BUTTON",L"TAKE A",IdBakeSetA,cell(8,2,Command1Y),K);child(L"BUTTON",L"TAKE B",IdBakeSetB,cell(10,2,Command1Y),K);
      child(L"BUTTON",L"BAKE",IdBake,cell(0,4,Command2Y),K);child(L"BUTTON",L"CLEAR",IdBakeCancel,cell(4,2,Command2Y),K);child(L"BUTTON",L"VIEW: FRAMES",IdBakeCompare,cell(6,2,Command2Y),K);child(L"BUTTON",L"STORE",IdBakeStore,cell(10,2,Command2Y),K);
      child(L"BUTTON",L"CHOOSE FILE...",IdChoose,cell(0,4,Command2Y),I);child(L"BUTTON",L"CLEAR",IdCancel,cell(4,2,Command2Y),I);child(L"BUTTON",L"IMPORT NOISE",IdImportNoise,cell(6,2,Command2Y),I);child(L"BUTTON",L"IMPORT",IdImport,cell(10,2,Command2Y),I);
      (void)Top;showTab();
    }
    selectBank();populate();ShowWindow(window,visible?SW_SHOW:SW_HIDE);if(visible)SetForegroundWindow(window);}
  // Production rendering of the whole window (snapshots, screenshot tests).
  HBITMAP capture(){RECT r;GetClientRect(window,&r);HDC screen=GetDC(nullptr);HBITMAP bitmap=CreateCompatibleBitmap(screen,r.right,r.bottom);ReleaseDC(nullptr,screen);
    HDC dc=CreateCompatibleDC(nullptr);auto old=SelectObject(dc,bitmap);paintTo(dc);
    for(auto&c:children){if(!(c.tabs&bit(tab)))continue;Rect s=zr(c.r);RECT box{s.x,s.y,s.x+s.w,s.y+s.h};
      if(c.combo)drawCombo(c.window,dc,box);else{wchar_t t[256]{};GetWindowTextW(c.window,t,256);drawControl(dc,box,GetDlgCtrlID(c.window),t,false,IsWindowEnabled(c.window)!=FALSE);}}
    GdiFlush();SelectObject(dc,old);DeleteDC(dc);return bitmap;}
};
}
