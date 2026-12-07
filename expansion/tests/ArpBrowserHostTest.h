// GPL-2.0-or-later. Exercise both sides of the native editor/controller and
// processor connection. The only musical input is one synthetic note.
#pragma once
#include "ArpBrowserView.h"
#include "ArpUi.h"
#include "ThemePreference.h"
#include "PresetLibrary.h"
namespace arp_browser_host {
namespace lib=xs::arp::library;
namespace browser=xs::arpBrowser;
namespace fs=std::filesystem;

struct EnvironmentPath {
  const wchar_t* key;
  std::wstring previous;
  EnvironmentPath(const wchar_t* k,const fs::path& p):key(k){
    auto n=GetEnvironmentVariableW(key,nullptr,0);
    if(n){previous.resize(n);previous.resize(GetEnvironmentVariableW(key,previous.data(),n));}
    check(SetEnvironmentVariableW(key,p.empty()?nullptr:p.c_str())!=FALSE,"set isolated host catalog path");
  }
  ~EnvironmentPath(){SetEnvironmentVariableW(key,previous.empty()?nullptr:previous.c_str());}
};

// The real editor seeds a synth WIP bank on first open. Give this host
// process a volatile HKCU and an isolated on-disk preset folder.
struct TestProfile {
  HKEY root{};
  std::wstring key;
  bool redirected=false;
  TestProfile(){
    key=L"Software\\XsynthArpBrowserTest-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());
    DWORD disposition=0;
    check(RegCreateKeyExW(HKEY_CURRENT_USER,key.c_str(),0,nullptr,REG_OPTION_VOLATILE,KEY_ALL_ACCESS,nullptr,
                         &root,&disposition)==ERROR_SUCCESS&&disposition==REG_CREATED_NEW_KEY,"create unique volatile test profile");
    try{
      HKEY settings{};
      check(RegCreateKeyExW(root,xs::theme::PreferenceKey,0,nullptr,REG_OPTION_VOLATILE,KEY_ALL_ACCESS,nullptr,
                           &settings,nullptr)==ERROR_SUCCESS,"create test editor settings");
      xs::presets::Library lib;
      lib.folder=(fs::current_path()/("arp-host-presets-"+std::to_string(GetCurrentProcessId()))).u8string();
      const auto utf8=lib.saveSettings();
      const int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),int(utf8.size()),nullptr,0);
      check(count>0,"encode test library path");
      std::wstring json(size_t(count),L'\0');
      MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),int(utf8.size()),json.data(),count);
      LONG status=RegSetValueExW(settings,L"PresetLibrary",0,REG_SZ,reinterpret_cast<const BYTE*>(json.c_str()),DWORD((json.size()+1)*sizeof(wchar_t)));
      RegCloseKey(settings);
      check(status==ERROR_SUCCESS&&RegOverridePredefKey(HKEY_CURRENT_USER,root)==ERROR_SUCCESS,"redirect only test process settings");
      redirected=true;
    }catch(...){cleanup();throw;}
  }
  void cleanup(){
    if(redirected)RegOverridePredefKey(HKEY_CURRENT_USER,nullptr);
    if(root){RegDeleteTreeW(root,nullptr);RegCloseKey(root);RegDeleteKeyW(HKEY_CURRENT_USER,key.c_str());root=nullptr;}
  }
  ~TestProfile(){cleanup();}
};

struct Session {
  IComponent* component{};
  IEditController* controller{};
  IAudioProcessor* processor{};
  IConnectionPoint *fromProcessor{}, *fromController{};
  IPlugView* view{};
  HWND child{};
  DirtyHandler handler;
  int64_t elapsed=0;
  static constexpr int Frames=127;
  Session(IPluginFactory& factory,HostApplication& host,HWND parent,std::vector<uint8_t> bytes){
    PClassInfo info{};
    check(factory.getClassInfo(0,&info)==kResultOk&&factory.createInstance(info.cid,IComponent::iid.toTUID(),
          reinterpret_cast<void**>(&component))==kResultOk,"create ARP host component");
    check(factory.getClassInfo(1,&info)==kResultOk&&factory.createInstance(info.cid,IEditController::iid.toTUID(),
          reinterpret_cast<void**>(&controller))==kResultOk,"create ARP host controller");
    check(component->initialize(&host)==kResultOk&&controller->initialize(&host)==kResultOk,"initialize ARP host");
    check(component->queryInterface(IAudioProcessor::iid.toTUID(),reinterpret_cast<void**>(&processor))==kResultOk&&
          component->queryInterface(IConnectionPoint::iid.toTUID(),reinterpret_cast<void**>(&fromProcessor))==kResultOk&&
          controller->queryInterface(IConnectionPoint::iid.toTUID(),reinterpret_cast<void**>(&fromController))==kResultOk,
          "ARP host interfaces");
    check(fromProcessor->connect(fromController)==kResultOk&&fromController->connect(fromProcessor)==kResultOk,"connect ARP host interfaces");
    controller->setComponentHandler(&handler);
    ProcessSetup setup{};setup.processMode=kOffline;setup.symbolicSampleSize=kSample32;setup.maxSamplesPerBlock=Frames;setup.sampleRate=48000;
    MemoryStream stream(bytes.data(),bytes.size());
    check(processor->setupProcessing(setup)==kResultOk&&component->setState(&stream)==kResultOk,"restore ARP host component");
    stream.seek(0,IBStream::kIBSeekSet,nullptr);
    check(controller->setComponentState(&stream)==kResultOk,"restore ARP host controller");
    check(component->activateBus(kAudio,kOutput,0,true)==kResultOk&&component->activateBus(kEvent,kInput,0,true)==kResultOk&&
          component->setActive(true)==kResultOk&&processor->setProcessing(true)==kResultOk,"activate ARP host");
    // Publish audio telemetry before the first UI-side status query.
    render(1,false);
    view=controller->createView(ViewType::kEditor);
    check(view&&view->attached(parent,kPlatformTypeHWND)==kResultOk,"attach ARP plug-in view");
    IPlugViewContentScaleSupport* scaling{};
    check(view->queryInterface(IPlugViewContentScaleSupport::iid.toTUID(),reinterpret_cast<void**>(&scaling))==kResultOk,"ARP host scale interface");
    check(scaling->setContentScaleFactor(1.f)==kResultOk,"set ARP host scale");scaling->release();
    child=GetWindow(parent,GW_CHILD);check(child!=nullptr,"find ARP editor child window");
    auto tab=xs::arpUi::tab(2);tab.y+=xs::faceGrid::HeaderHeight;click(tab);
  }
  ~Session(){
    view->removed();view->release();controller->setComponentHandler(nullptr);
    processor->setProcessing(false);component->setActive(false);
    fromController->disconnect(fromProcessor);fromProcessor->disconnect(fromController);
    fromController->release();fromProcessor->release();controller->terminate();component->terminate();
    controller->release();processor->release();component->release();
  }
  template<class Rect> static LPARAM centre(Rect r){return MAKELPARAM(r.x+r.w/2,r.y+r.h/2);}
  template<class Rect> void click(Rect r){
    auto p=centre(r);SendMessageW(child,WM_LBUTTONDOWN,MK_LBUTTON,p);SendMessageW(child,WM_LBUTTONUP,0,p);
  }
  void key(WPARAM vk){SendMessageW(child,WM_KEYDOWN,vk,0);}
  void type(const wchar_t* name){for(;*name;++name)SendMessageW(child,WM_CHAR,*name,0);}
  void browse(){key(VK_F4);check((SendMessageW(child,WM_GETDLGCODE,0,0)&DLGC_WANTALLKEYS)!=0,"native host opened pattern browser");}
  void hover(int n){SendMessageW(child,WM_MOUSEMOVE,0,centre(browser::patternRow(n)));}
  std::vector<uint8_t> saved()const{
    MemoryStream stream;check(component->getState(&stream)==kResultOk,"save native host document");
    auto ptr=reinterpret_cast<const uint8_t*>(stream.getData());return {ptr,ptr+stream.getSize()};
  }
  double render(int blocks,bool pressKey){
    std::array<float,Frames> l{},r{};float* channels[]={l.data(),r.data()};
    AudioBusBuffers out{};out.numChannels=2;out.channelBuffers32=channels;
    EventList notes;Event note{};note.type=Event::kNoteOnEvent;note.noteOn.pitch=60;note.noteOn.noteId=1;note.noteOn.velocity=1.f;
    if(pressKey)notes.addEvent(note);
    ProcessContext clock{};clock.sampleRate=48000;clock.tempo=120.;
    clock.state=ProcessContext::kPlaying|ProcessContext::kTempoValid|ProcessContext::kProjectTimeMusicValid;
    double peak=0.;
    for(int n=0;n<blocks;++n){
      clock.projectTimeSamples=elapsed;clock.projectTimeMusic=elapsed/24000.;
      ProcessData data{};data.numSamples=Frames;data.symbolicSampleSize=kSample32;data.processMode=kOffline;
      data.numOutputs=1;data.outputs=&out;data.processContext=&clock;data.inputEvents=n==0&&pressKey?&notes:nullptr;
      check(processor->process(data)==kResultOk,"render real ARP host callback");
      elapsed+=Frames;
      for(int i=0;i<Frames;++i){
        check(std::isfinite(l[i])&&std::isfinite(r[i]),"nonfinite browser host audio");
        peak=std::max(peak,std::max(std::abs(double(l[i])),std::abs(double(r[i]))));
      }
    }
    return peak;
  }
};
inline void run(IPluginFactory& factory,HostApplication& host,HWND parent){
  const auto folder=fs::current_path()/("arp-browser-host-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
  check(fs::create_directory(folder),"acquire ARP host test folder");
  struct Cleanup{fs::path folder;~Cleanup(){std::error_code ec;fs::remove_all(folder,ec);}} cleanup{folder};
  const auto pack=folder/"factory.json",users=folder/"user";
  EnvironmentPath env1(L"XSYNTH_ARP_FACTORY_FILE",pack),env2(L"XSYNTH_ARP_USER_DIR",users);
  lib::Entry row;row.name="HOST PROOF";row.author="QA";row.category="TEST";
  row.pattern.play.valid=true;row.pattern.play.stepBeats=.125f;row.pattern.steps[0].note=4;
  {std::ofstream out(pack,std::ios::binary);out<<lib::factoryJson({row});check(bool(out),"write synthetic host catalog");}
  auto state=xs::defaults();state[27]=1.;state[xs::ArpState]=.5;state[xs::ArpRate]=1.;state[xs::ArpSlot]=2./3.;
  xs::arp::Patch original;for(auto& step:original.slots[2].steps)step.on=false;
  xs::table::Document doc;doc.arp=std::make_shared<const xs::arp::Patch>(original);doc.arpNames[2].set("SILENT SLOT");
  auto initial=xs::protect::encodeHost(state,doc,false);
  auto verify=[&](const std::vector<uint8_t>& bytes,bool loaded){
    xs::State actual;xs::table::Document assets;
    check(xs::decodeDocument(bytes.data(),bytes.size(),actual,assets)&&assets.arp,"decode real host save");
    const auto& expected=loaded?row.pattern:original.slots[2];
    check(actual[xs::ArpSlot]==state[xs::ArpSlot]&&assets.arpNames[2].text()==(loaded?row.name:"SILENT SLOT")&&
          lib::slotHex(assets.arp->slots[2])==lib::slotHex(expected),"saved host slot and ARP name");
    check(std::abs(actual[xs::ArpRate]-(loaded?9./11.:state[xs::ArpRate]))<1e-12,"saved active rate is independent of temporary preview");
  };
  std::vector<uint8_t> reopened;
  {
    Session s(factory,host,parent,initial);
    check(s.render(40,true)==0.,"authored all-rest pattern must be silent with key held");
    s.browse();s.hover(0);verify(s.saved(),false);
    double preview=s.render(128,false);check(preview>1e-6,"audition must sound with no new note-on");
    verify(s.saved(),false);s.key(VK_ESCAPE);
    s.render(450,false);double cancelled=s.render(40,false);
    check(cancelled==0.&&s.handler.dirty==0,"cancel must return to silence and leave the host document clean");
    verify(s.saved(),false);
    s.browse();s.hover(0);s.key(VK_RETURN);reopened=s.saved();verify(reopened,true);
    check(s.handler.dirty==1&&s.render(128,false)>1e-6,"load must sound on held key and dirty the host once");
    s.browse();s.click(browser::SaveAs);s.type(L"HOST COPY");s.key(VK_RETURN);
    s.click(browser::Rename);s.type(L"HOST RENAMED");s.key(VK_RETURN);s.key(VK_ESCAPE);
    lib::Catalog catalog;check(catalog.scan(pack,users)&&catalog.entries.size()==2&&catalog.entries.back().user&&
          catalog.entries.back().name=="HOST RENAMED"&&lib::slotHex(catalog.entries.back().pattern)==lib::slotHex(row.pattern),
          "real host file actions persisted one renamed, playable user copy");
    check(s.handler.dirty==1,"library file actions dirtied host state");
    verify(s.saved(),true);
    std::cout<<"ARP browser host PCM peaks preview="<<preview<<" cancelled="<<cancelled<<"\n";
  }
  {
    Session fresh(factory,host,parent,reopened);verify(fresh.saved(),true);
    check(fresh.render(128,true)>1e-6,"fresh plug-in must play the immediately saved slot");
    fresh.browse();fresh.click(browser::categoryRow(2));fresh.hover(0);fresh.key(VK_RETURN);
    xs::State actual;xs::table::Document assets;auto bytes=fresh.saved();
    check(xs::decodeDocument(bytes.data(),bytes.size(),actual,assets)&&assets.arpNames[2].text()=="HOST RENAMED",
          "fresh plug-in browser did not reload renamed user file");
  }
  std::cout<<"PASS native ARP browser component/controller/editor/audio/save/rename/reopen\n";
}

// Optional user-supplied collection. Check first, middle and last UI selections
// against the actual catalog and restore their saved slot in a new component.
inline void suppliedCatalog(IPluginFactory& factory,HostApplication& host,HWND parent,const fs::path& pack,bool bundled){
  lib::Catalog catalog;
  check(catalog.scan(pack,{})&&!catalog.entries.empty(),"read supplied pattern catalog");
  const auto temp=fs::current_path()/("arp-browser-scan-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
  check(!fs::exists(temp),"isolated read-only catalog user path");
  EnvironmentPath factoryEnv(L"XSYNTH_ARP_FACTORY_FILE",bundled?fs::path{}:fs::absolute(pack)),userEnv(L"XSYNTH_ARP_USER_DIR",temp);
  xs::table::Document doc;xs::arp::Patch patch;patch.keepSettings=true;doc.arp=std::make_shared<const xs::arp::Patch>(patch);
  auto state=xs::defaults();state[xs::ArpState]=.5;state[xs::ArpRate]=1.;state[27]=1.;
  std::vector<uint8_t> bytes=xs::protect::encodeHost(state,doc,false);
  auto verify=[&](const std::vector<uint8_t>& saved,int index){
    xs::State recalled;xs::table::Document assets;
    check(xs::decodeDocument(saved.data(),saved.size(),recalled,assets)&&assets.arp&&assets.arp->keepSettings&&
          recalled[xs::ArpRate]==state[xs::ArpRate]&&assets.arpNames[0].text()==catalog.entries[index].name&&
          lib::slotHex(assets.arp->slots[0])==lib::slotHex(catalog.entries[index].pattern),
          "supplied catalog selection and exact slot recall");
  };
  int count=int(catalog.entries.size());
  for(int target:{0,count/2,count-1}){
    {
      Session session(factory,host,parent,bytes);
      session.browse();
      if(target==count-1)session.key(VK_END);
      else{
        session.key(VK_HOME);
        for(int i=0;i<target;++i)session.key(VK_DOWN);
      }
      session.key(VK_RETURN);bytes=session.saved();verify(bytes,target);
    }
    Session fresh(factory,host,parent,bytes);verify(fresh.saved(),target);
  }
  std::cout<<(bundled?"PASS bundle-relative catalog entries=":"PASS supplied catalog entries=")<<count<<", native first/middle/last slot bytes and fresh recall\n";
}
inline void focused(IPluginFactory& factory,HostApplication& host,const fs::path& module,const char* supplied){
  TestProfile isolated;
  auto parent=CreateWindowW(L"STATIC",L"ARP host",WS_POPUP,0,0,1000,600,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
  check(parent!=nullptr,"create isolated ARP host HWND");
  run(factory,host,parent);
  if(supplied){
    const auto installed=fs::absolute(module).parent_path().parent_path()/"Resources"/"Arp"/"factory.json";
    std::error_code ec;
    const bool bundled=fs::equivalent(installed,fs::absolute(supplied),ec);
    suppliedCatalog(factory,host,parent,fs::path(supplied),bundled);
  }
  DestroyWindow(parent);
}
}
