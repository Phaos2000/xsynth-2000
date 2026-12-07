// GPL-2.0-or-later. Native visual-review evidence only: real production
// capture, synthetic assets, no host, user preferences or private files.
#include <chrono>
#include <set>
#include <cwchar>
#include <cwctype>
#include "WaveProgrammer.h"
#include "NewInstanceDefaults.h"
#include <objidl.h>
#include <gdiplus.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace xs;
namespace fs=std::filesystem;
namespace g=programmerGrid;
using P=WaveProgrammer;
static void check(bool ok,const char*why){if(!ok)throw std::runtime_error(why);}

static bool tryDpi(HWND window,int dpi){
  const int width=g::scaled(g::Width,dpi),height=g::scaled(g::Height,dpi);
  RECT outer{},client{};
  check(GetWindowRect(window,&outer)&&GetClientRect(window,&client),"initial proof bounds");
  // The DPI message updates the real production font and control ruler.
  // Preserve real nonclient metrics, which can differ on a hosted runner.
  RECT suggested{outer.left,outer.top,outer.left+width+(outer.right-outer.left)-(client.right-client.left),
    outer.top+height+(outer.bottom-outer.top)-(client.bottom-client.top)};
  SendMessageW(window,WM_DPICHANGED,MAKEWPARAM(dpi,dpi),LPARAM(&suggested));
  for(int i=0;i<3;++i){
    check(GetClientRect(window,&client)!=FALSE,"client bounds");
    if(client.right==width&&client.bottom==height)break;
    check(GetWindowRect(window,&outer)!=FALSE,"outer proof bounds");
    // DefWindowProc can clamp overlapped-window sizes to the small hosted
    // desktop via WM_WINDOWPOSCHANGING. This hidden test window has no user
    // interaction; suppress only that sizing message, never the actual paint.
    if(!SetWindowPos(window,nullptr,0,0,outer.right-outer.left+width-client.right,
       outer.bottom-outer.top+height-client.bottom,
       SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOSENDCHANGING))break;
  }
  check(GetClientRect(window,&client)!=FALSE,"final proof bounds");
  const bool exact=client.right==width&&client.bottom==height;
  std::cout<<"DPI "<<dpi<<": requested "<<width<<'x'<<height<<", observed "
           <<client.right<<'x'<<client.bottom<<(exact?" exact":" constrained")<<'\n';
  return exact;
}
static void waitFor(const std::function<bool()>&ready){
  const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
  while(!ready()&&std::chrono::steady_clock::now()<deadline){
    MSG message;while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
    Sleep(1);
  }
  check(ready(),"background analysis or bake did not complete");
}
static void saveProof(P&programmer,HWND window,const fs::path&out,const char*tab,int dpi,std::ofstream&index){
  check(tryDpi(window,dpi),"exact proof client dimensions");
  const int w=g::scaled(g::Width,dpi),h=g::scaled(g::Height,dpi);
  HBITMAP bitmap=programmer.capture();check(bitmap!=nullptr,"production programmer capture");
  BITMAP dimensions{};bool correct=GetObjectW(bitmap,sizeof dimensions,&dimensions)!=0&&dimensions.bmWidth==w&&dimensions.bmHeight==h;
  const auto file=out/(std::string(tab)+"-"+std::to_string(dpi*100/96)+".png");
  bool saved=false;
  if(correct){
    Gdiplus::Bitmap image(bitmap,nullptr);
    UINT count=0,size=0;Gdiplus::GetImageEncodersSize(&count,&size);
    if(size){std::vector<uint8_t>bytes(size);auto codecs=reinterpret_cast<Gdiplus::ImageCodecInfo*>(bytes.data());
      if(Gdiplus::GetImageEncoders(count,size,codecs)==Gdiplus::Ok)for(UINT i=0;i<count;++i)
        if(!std::wcscmp(codecs[i].MimeType,L"image/png"))saved=image.Save(file.wstring().c_str(),&codecs[i].Clsid,nullptr)==Gdiplus::Ok;}
  }
  DeleteObject(bitmap);
  check(correct&&saved&&fs::file_size(file)>0,"save native PNG with exact dimensions");
  index<<file.filename().string()<<','<<dpi<<','<<w<<','<<h<<'\n';
  check(bool(index),"write proof index");
}
int main(int argc,char**argv){try{
  check(argc==2,"One proof output directory required");
  const auto out=fs::absolute(argv[1]);fs::create_directories(out);
  std::ofstream index(out/"proofs.csv");check(bool(index),"open proof index");
  index<<"image,dpi,client_width,client_height\n";
  // A known 16-frame single-cycle source. The harmonic motion, source title
  // and import filename are deliberately synthetic, not production presets.
  State state=newInstanceState();table::Document assets;std::vector<float>samples(16*256);
  for(int f=0;f<16;++f)for(int i=0;i<256;++i)samples[f*256+i]=float(.6*std::sin(2*Pi*i/256)+.2*f/15.*std::sin(2*Pi*5*i/256));
  assets.slots[0]=table::prepareUser(samples,256,16,"PROOF SOURCE");
  state[oscParam(0,0)]=1;state[oscParam(0,2)]=0;state[oscParam(0,3)]=.35;state[oscParam(0,4)]=1;state[oscParam(0,5)]=1;
  auto morphSet=std::make_shared<morph::Set>();check(morphSet->overlays[0].put(21,.3),"morph fixture");assets.morph=morphSet;
  Editor editor(nullptr);editor.setTheme(theme::Id::Steel);editor.read=[&]{return state;};editor.readAssets=[&]{return assets;};
  editor.begin=editor.end=[](int){};editor.change=[&](int id,double value){state[id]=value;};
  editor.restoreDocument=[&](const State&s,const table::Document&d){state=s;assets=d;return true;};
  HWND parent=CreateWindowW(L"STATIC",L"Native programmer proof",WS_POPUP,0,0,1920,1136,nullptr,nullptr,nullptr,nullptr);
  check(parent!=nullptr,"hidden proof parent");
  {
    P programmer(editor);programmer.open(parent,0,false);
    HWND window=FindWindowW(L"Xsynth2000WaveProgrammer",L"WAVE PROGRAMMER");check(window!=nullptr,"programmer window");
    auto command=[&](int id){SendMessageW(window,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),LPARAM(GetDlgItem(window,id)));};
    // Prefer the requested 200% proof. If the hosted desktop still refuses
    // a native-size hidden client, select the largest practical second scale.
    // Every PNG must be a full, exact production client, not an enlarged 100%.
    int highDpi=0;
    for(int dpi:{192,144,120})if(tryDpi(window,dpi)){highDpi=dpi;break;}
    check(highDpi>96,"no second exact native scale available");
    std::cout<<"Second native scale: "<<highDpi*100/96<<"%\n";
    auto pair=[&](const char*name,P::Tab expected){check(programmer.currentTab()==expected,"correct proof tab");
      for(int dpi:{96,highDpi})saveProof(programmer,window,out,name,dpi,index);};
    command(P::IdTabBrowse);pair("browse",P::Browse);
    command(P::IdTabEdit);pair("edit",P::Edit);
    // Exercise production import analysis with a self-authored WAV, then
    // capture the loaded report before publishing to a USER slot.
    const auto wave=out/"synthetic-import.wav";
    {auto bytes=table::encodeWave(assets.slots[0]->playback,48000);std::ofstream f(wave,std::ios::binary);
      f.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));check(bool(f),"synthetic WAV");}
    programmer.openFile(wave);waitFor([&]{return programmer.importReady();});pair("import",P::Import);
    // The real MORPH SWEEP + FREEZE control, with a completed offline result.
    command(P::IdTabBake);
    auto select=[&](int id,int choice){HWND child=GetDlgItem(window,id);check(child!=nullptr,"bake selector");
      check(SendMessageW(child,CB_SETCURSEL,choice,0)!=CB_ERR,"bake selector value");
      SendMessageW(window,WM_COMMAND,MAKEWPARAM(id,CBN_SELCHANGE),LPARAM(child));};
    select(P::IdBakeMode,4);select(P::IdBakeTime,2);select(P::IdBakeFrames,0);
    check(IsWindowEnabled(GetDlgItem(window,P::IdBakeFreeze))!=FALSE,"FREEZE enabled for MORPH SWEEP");
    command(P::IdBakeFreeze);command(P::IdBake);
    waitFor([&]{return IsWindowEnabled(GetDlgItem(window,P::IdBakeStore))!=FALSE;});pair("bake",P::Bake);
    fs::remove(wave);
  }
  DestroyWindow(parent);
  std::cout<<"PASS eight native Wave Programmer PNGs (4 tabs, 100% and second exact native scale, STEEL)\n";
  return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
