// GPL-2.0-or-later. Real native editor input, all themes and display scales.
#include "Editor.h"
#include <iostream>
#include <stdexcept>
void check(bool ok,const char*text){if(!ok)throw std::runtime_error(text);}
int main(){try{xs::State state=xs::defaults();bool enabled=false,accept=true;int calls=0,edits=0;
 xs::Editor editor(nullptr);editor.read=[&]{return state;};editor.begin=editor.end=[](int){};
 editor.change=[&](int id,double v){state[id]=v;++edits;};
 editor.readProtect=[&]{return enabled;};editor.changeProtect=[&](bool on){++calls;if(accept)enabled=on;return accept;};
 HWND parent=CreateWindowW(L"STATIC",L"Protection input test",WS_POPUP,0,0,1920,1136,nullptr,nullptr,nullptr,nullptr);
 HWND w=editor.open(parent);check(w!=nullptr,"editor open");
 for(int percent:{100,125,150,200})for(unsigned theme=0;theme<xs::theme::Count;++theme){
  editor.resize(xs::NativeWidth*percent/100,568*percent/100);editor.setTheme(xs::theme::Id(theme));
  auto input=[&](UINT event,int x,int y){auto lp=MAKELPARAM(int(std::round(x*percent/100.)),int(std::round(y*percent/100.)));SendMessageW(w,event,MK_LBUTTON,lp);SendMessageW(w,WM_LBUTTONUP,0,lp);};
  auto before=state;int oldEdits=edits,oldCalls=calls;enabled=false;
  input(WM_LBUTTONDOWN,961,171);check(enabled&&calls==oldCalls+1,"ON click");
  input(WM_LBUTTONDBLCLK,961,171);check(!enabled&&calls==oldCalls+2,"double-click convention");
  accept=false;input(WM_LBUTTONDOWN,961,171);check(!enabled,"rejected delivery changed UI");accept=true;
  input(WM_LBUTTONDOWN,936,171);check(calls==oldCalls+3,"gap clicked protection");
  check(state==before&&edits==oldEdits,"instance option changed synthesis parameters");
  input(WM_LBUTTONDOWN,911,171);check(state[29]!=before[29],"Power hit region");state=before;
 }
 editor.close();DestroyWindow(parent);std::cout<<"PASS protection/Power regions, live click/double-click, rejected delivery, 6 themes x 4 scales; no synthesis edits\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
