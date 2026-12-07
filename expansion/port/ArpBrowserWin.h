// GPL-2.0-or-later. Native event routing for the ARP library. All filesystem
// work and pattern parsing happens on the UI thread.
#pragma once
#include "ArpBrowserView.h"
#include "ArpPanel.h"
#include "PresetEditorWin.h"
#include <windowsx.h>
namespace xs::arpBrowser {
inline std::filesystem::path pathOverride(const wchar_t* key){
  DWORD n=GetEnvironmentVariableW(key,nullptr,0);
  if(!n)return {};
  std::wstring value(n,L'\0');
  DWORD count=GetEnvironmentVariableW(key,value.data(),n);
  if(!count||count>=n)return {};
  value.resize(count);return value;
}
template<class Ui> struct Bridge{
  Ui& ui;
  View view;
  presets::win::CharDecoder chars;
  int pressed=-1,checkedQueue=-1;
  explicit Bridge(Ui& u):ui(u){}
  void refresh(HMODULE module){
    view.factoryFile=pathOverride(L"XSYNTH_ARP_FACTORY_FILE");
    if(view.factoryFile.empty()){
      std::wstring buf(32768,L'\0');
      DWORD n=GetModuleFileNameW(module,buf.data(),DWORD(buf.size()));
      if(n&&n<buf.size()){
        buf.resize(n);view.factoryFile=std::filesystem::path(buf).parent_path().parent_path()/L"Resources"/L"Arp"/L"factory.json";
      }
    }
    view.userDir=pathOverride(L"XSYNTH_ARP_USER_DIR");
    if(view.userDir.empty()){
      auto docs=presets::win::documentsFolder();
      if(!docs.empty())view.userDir=docs/L"Xsynth 2000"/L"Arp"/L"User";
    }
    view.refresh();
  }
  void repaint(){if(ui.window)InvalidateRect(ui.window,nullptr,FALSE);}
  void silencePreview(){
    if(view.previewed>=0 && ui.owner->previewArp)ui.owner->previewArp(view.slot,nullptr);
    view.previewed=-1;
  }
  void close(){
    silencePreview();view.opened=false;view.form=Form::None;pressed=-1;
    if(ui.window&&GetCapture()==ui.window)ReleaseCapture();
    repaint();
  }
  void open(const arpUi::PanelView& v,HMODULE module){
    refresh(module);
    view.slot=v.slot;view.observedSlot=v.monitor.available;view.opened=true;view.form=Form::None;view.previewed=-1;
    view.revision=ui.arpRevision();view.originalPattern=v.authored;
    view.originalName=table::arpSlotLabel(v.assets.arpNames,v.slot);
    // An authored pattern retains its exact play settings, including custom
    // rates. An unnamed/legacy slot without settings captures the host values.
    if(!view.originalPattern.play.valid){
      arp::Settings s;
      for(int id:arp::SlotPlayIds)arp::setSlotPlayValue(s,id,v.values[id]);
      auto& play=view.originalPattern.play;
      play.valid=true;play.order=s.order;play.octaves=uint8_t(s.octaves);play.octOrder=s.octOrder;
      play.stepBeats=float(s.stepBeats);play.gate=float(s.gate);play.swing=float(s.swing);play.velocity=s.velocity;
    }
    view.alignByName(view.originalName);pressed=-1;
    SetFocus(ui.window);repaint();
  }
  bool current()const{
    auto m=ui.arpMonitor();
    if(ui.arpRevision()!=view.revision)return false;
    if(m.available)return m.slot.active==view.slot;
    return !view.observedSlot&&discrete(ArpSlot,ui.owner->read()[ArpSlot])==view.slot;
  }
  bool mayAudition(const arp::Pattern& candidate,int queued){
    checkedQueue=queued;
    if(queued<0)return true;
    auto v=ui.arpView();
    if(arp::preservesQueuedGrid(v.authored,candidate,v.assets.arp&&v.assets.arp->keepSettings))return true;
    silencePreview();view.status="Audition available after queued slot switch";repaint();
    return false;
  }
  void preview(int index){
    if(index<0||index>=int(view.filtered.size()))return;
    view.reveal(index);
    if(!current()){silencePreview();view.status="Slot changed. Reopen the browser.";repaint();return;}
    int id=view.filtered[index];
    if(view.previewed!=id){
      auto&e=view.catalog.entries[id];
      if(!mayAudition(e.pattern,ui.arpMonitor().slot.queued))return;
      if(ui.owner->previewArp&&ui.owner->previewArp(view.slot,&e.pattern)){
        view.previewed=id;view.status=e.name;
      }else{silencePreview();view.status="Audition unavailable";}
    }
    repaint();
  }
  void load(){
    auto* e=view.entry();if(!e)return;
    if(!current()){silencePreview();view.status="Slot changed. Reopen the browser.";repaint();return;}
    arp::edit::Request request;
    request.kind=arp::edit::Kind::LoadPattern;request.slot=view.slot;request.pattern=e->pattern;
    if(request.name.set(e->name)&&ui.arpSend(request)){close();return;}
    silencePreview();view.status="Unable to load this pattern";repaint();
  }
  void step(const arpUi::PanelView& v,HMODULE module,int d){
    open(v,module);int n=int(view.filtered.size());
    if(!n){view.status="No patterns in this category";repaint();return;}
    bool matched=view.entry()&&view.entry()->name==view.originalName;
    view.reveal(matched?(view.selected+d+n)%n:(d>0?0:n-1));load();
  }
  void category(int g){
    if(g<0||g>=int(view.groups.size()))return;
    silencePreview();view.status.clear();view.filter(g);repaint();
  }
  void nameAction(Form f){silencePreview();chars={};view.beginName(f);repaint();}
  void acceptName(){
    if(!current()&&view.form==Form::Save){view.status="Slot changed. Reopen the browser.";repaint();return;}
    view.writeName();repaint();
  }
  void character(wchar_t ch){
    char32_t cp{};
    if(view.form==Form::None||!chars.feed(ch,cp))return;
    auto text=view.replaceName?std::string():view.name;
    presets::appendCodePoint(text,cp);
    table::ArpName checked;
    if(checked.set(text)){view.name=std::move(text);view.replaceName=false;view.status.clear();}
    else view.status="Up to 24 characters";
    repaint();
  }
  void key(WPARAM k){
    if(view.form!=Form::None){
      if(k==VK_ESCAPE){view.form=Form::None;view.status.clear();}
      else if(k==VK_RETURN)acceptName();
      else if(k==VK_BACK){if(view.replaceName)view.name.clear();else presets::popCodePoint(view.name);view.replaceName=false;chars={};}
      else if(k=='A'&&GetKeyState(VK_CONTROL)<0)view.replaceName=true;
      repaint();return;
    }
    switch(k){
      case VK_ESCAPE:close();return;
      case VK_RETURN:load();return;
      case VK_UP:case VK_DOWN:case VK_PRIOR:case VK_NEXT:case VK_HOME:case VK_END:{
        int n=int(view.filtered.size());if(!n)return;
        int i=k==VK_HOME?0:k==VK_END?n-1:view.selected+(k==VK_UP?-1:k==VK_DOWN?1:k==VK_PRIOR?-VisibleRows:VisibleRows);
        preview(std::clamp(i,0,n-1));return;
      }
      case VK_LEFT:category(view.group-1);return;
      case VK_RIGHT:category(view.group+1);return;
      case VK_F2:nameAction(Form::Rename);return;
      case 'S':if(GetKeyState(VK_CONTROL)<0)nameAction(Form::Save);return;
    }
  }
  enum Action{Nothing=-1,SaveButton,RenameButton,LoadButton,CancelButton,ConfirmName,CancelName,GroupBase=100,RowBase=1000};
  int hit(int x,int y)const{
    if(view.form!=Form::None)return NameOK.contains(x,y)?ConfirmName:NameCancel.contains(x,y)?CancelName:Nothing;
    if(SaveAs.contains(x,y))return SaveButton;
    if(Rename.contains(x,y)&&view.entry()&&view.entry()->user)return RenameButton;
    if(Load.contains(x,y)&&view.entry())return LoadButton;
    if(Cancel.contains(x,y))return CancelButton;
    for(int i=0;i<int(view.groups.size())&&i<VisibleRows;++i)if(categoryRow(i).contains(x,y))return GroupBase+i;
    int row=view.rowAt(x,y);return row<0?Nothing:RowBase+row;
  }
  void click(int action){
    if(action>=RowBase){preview(action-RowBase);return;}
    if(action>=GroupBase){category(action-GroupBase);return;}
    switch(action){
      case SaveButton:nameAction(Form::Save);break;
      case RenameButton:nameAction(Form::Rename);break;
      case LoadButton:load();break;
      case CancelButton:close();break;
      case ConfirmName:acceptName();break;
      case CancelName:view.form=Form::None;view.status.clear();repaint();break;
    }
  }
  bool message(UINT msg,WPARAM wp,LPARAM lp,LRESULT& result){
    if(!view.opened)return false;
    int x=ui.unscaled(GET_X_LPARAM(lp)),y=ui.unscaled(GET_Y_LPARAM(lp));
    switch(msg){
      case WM_MOUSEMOVE:
        if(view.form==Form::None&&pressed==Nothing){int row=view.rowAt(x,y);if(row>=0 && view.filtered[row]!=view.previewed)preview(row);}
        return true;
      case WM_MOUSEWHEEL:
        if(view.form==Form::None){
          const int maxFirst=std::max(0,int(view.filtered.size())-VisibleRows);
          view.first=std::clamp(view.first-3*GET_WHEEL_DELTA_WPARAM(wp)/WHEEL_DELTA,0,maxFirst);repaint();
        }
        return true;
      case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:
        pressed=hit(x,y);SetCapture(ui.window);return true;
      case WM_LBUTTONUP:{
        int action=hit(x,y),from=pressed;pressed=Nothing;
        if(GetCapture()==ui.window)ReleaseCapture();
        if(action!=Nothing&&action==from)click(action);
        return true;
      }
      case WM_CAPTURECHANGED:pressed=Nothing;return true;
      case WM_RBUTTONDOWN:case WM_RBUTTONUP:case WM_RBUTTONDBLCLK:return true;
      case WM_GETDLGCODE:result=DLGC_WANTALLKEYS|DLGC_WANTCHARS;return true;
      case WM_KEYDOWN:key(wp);return true;
      case WM_CHAR:character(wchar_t(wp));return true;
      case WM_CANCELMODE:case WM_KILLFOCUS:case WM_DESTROY:close();return false;
      case WM_TIMER:
        if(view.previewed>=0){
          if(!current()){silencePreview();view.status="Slot changed. Reopen the browser.";repaint();}
          else{
            int queued=ui.arpMonitor().slot.queued;
            if(queued!=checkedQueue)mayAudition(view.catalog.entries[view.previewed].pattern,queued);
          }
        }
        return false;
      case WM_SETCURSOR:{
        if(LOWORD(lp)!=HTCLIENT)return false;
        POINT pt{};GetCursorPos(&pt);ScreenToClient(ui.window,&pt);
        int action=hit(ui.unscaled(pt.x),ui.unscaled(pt.y));
        SetCursor(LoadCursor(nullptr,action==Nothing?IDC_ARROW:IDC_HAND));result=TRUE;return true;
      }
    }
    return false;
  }
};
} // namespace xs::arpBrowser
