// GPL-2.0-or-later. Actual VST3 host-state and output-stage integration checks.
#define main unused_host_entry
#include "ProductionHostPerformance.cpp"
#undef main
#include "ProtectState.h"
#include "NewInstanceDefaults.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/gui/iplugview.h"
std::vector<uint8_t> saved(Runtime&r){MemoryStream stream;require(r.component->getState(&stream)==kResultOk,"getState");auto*p=reinterpret_cast<uint8_t*>(stream.getData());return std::vector<uint8_t>(p,p+stream.getSize());}
bool option(Runtime&r){auto b=saved(r);xs::State s;xs::table::Document doc;bool enabled=false;require(xs::decodeDocument(b.data(),b.size(),s,doc)&&xs::protect::readHost(b,enabled),"host decode");return enabled;}
void restore(Runtime&r,std::vector<uint8_t>b,bool success=true){MemoryStream stream(b.data(),b.size());require((r.component->setState(&stream)==kResultOk)==success,"setState result");}
void toggle(Runtime&r,int enabled,bool success=true){IConnectionPoint*connection=nullptr;require(r.component->queryInterface(IConnectionPoint::iid.toTUID(),reinterpret_cast<void**>(&connection))==kResultOk,"connection");HostMessage message;message.setMessageID("XsynthProtect");message.getAttributes()->setInt("enabled",enabled);auto result=connection->notify(&message);connection->release();require((result==kResultOk)==success,"option message");}
int main(int argc,char**argv){try{require(argc==3,"candidate and rollback DLL required");Module candidate(argv[1]),baseline(argv[2]);Runtime on(candidate),off(candidate),raw(baseline);
 require(option(on),"new instance working default ON");
 {auto b=saved(on);xs::State startup;xs::table::Document doc;require(xs::decodeDocument(b.data(),b.size(),startup,doc)&&startup==xs::newInstanceState(),"processor fresh nominal state before rendering");}
 xs::table::Document full;
 for(int slot=0;slot<16;++slot){std::vector<float>pcm(16);for(int n=0;n<16;++n)pcm[n]=float(.01*(slot+1)*std::sin(2*xs::Pi*n/16));full.slots[slot]=xs::table::prepareUser(std::move(pcm),16,1,"FULL SLOT");}
 auto fullBytes=xs::protect::encodeHost(xs::defaults(),full,true);xs::State numeric;xs::table::Document decoded;
 require(xs::decodeDocument(fullBytes.data(),fullBytes.size(),numeric,decoded),"16 USER slots plus instance metadata");
 require(decoded.slots[15]&&numeric==xs::defaults(),"full document compatibility");
 TUID id{};require(on.component->getControllerClassId(id)==kResultOk,"controller ID");IEditController*controller=nullptr;
 require(candidate.factory->createInstance(id,IEditController::iid.toTUID(),reinterpret_cast<void**>(&controller))==kResultOk,"controller");require(controller->initialize(&candidate.host)==kResultOk,"controller initialize");require(controller->getParameterCount()==xs::HostParameterCount,"parameter count");
 for(int i=0;i<xs::HostParameterCount;++i){ParameterInfo info{};require(controller->getParameterInfo(i,info)==kResultOk&&info.id==xs::hostId(i),"parameter IDs unchanged");}
 {ParameterInfo info{};require(controller->getParameterInfo(23,info)==kResultOk&&info.defaultNormalizedValue==xs::NominalAmpDefault,"host AMP default metadata");require(controller->getParamNormalized(xs::hostId(23))==xs::NominalAmpDefault,"controller fresh AMP value");}
 for(double amp:{0.,.1,.5,.75,1.}){auto s=xs::defaults();s[23]=amp;restore(on,xs::encode(s));auto b=saved(on);xs::State decoded;require(xs::decode(b.data(),b.size(),decoded)&&decoded==s,"old AMP state reinterpreted");require(!option(on),"old state gained PROTECT");}
 int cases=0;
 for(int sr:{44100,48000,96000,192000})for(int block:{1,37,64,128,256}){
  auto s=stateFor(7,16,2);s[23]=.025;s[xs::Unison]=1;s[xs::Voices]=1;
  on.configure(s,sr,block,4);off.configure(s,sr,block,4);raw.configure(s,sr,block,4);
  require(!option(on),"legacy state OFF");toggle(on,1);require(option(on),"message ON");toggle(on,2,false);require(option(on),"invalid message changed state");
  auto bytes=saved(on);MemoryStream componentState(bytes.data(),bytes.size());require(controller->setComponentState(&componentState)==kResultOk,"controller reads new host metadata");
  auto invalid=bytes;invalid[invalid.size()-3]=2;restore(on,invalid,false);require(option(on),"malformed metadata mutated instance");
  int delay=32+int(std::round(sr*.001));require(on.processor->getLatencySamples()==delay&&off.processor->getLatencySamples()==delay,"constant latency");
  std::vector<float>a,b,c;
  for(int n=0;n<2048;n+=block){on.process();off.process();raw.process();a.insert(a.end(),on.left.begin(),on.left.begin()+block);b.insert(b.end(),off.left.begin(),off.left.begin()+block);c.insert(c.end(),raw.left.begin(),raw.left.begin()+block);}
  for(size_t i=delay;i<a.size();++i)require(a[i]==c[i-delay]&&b[i]==c[i-delay],"quiet ON/OFF must equal delayed rollback exactly");
  toggle(on,0);require(!option(on),"message OFF");restore(on,bytes);require(option(on),"host option round-trip");++cases;
 }
 // Exercise the actual editor -> controller -> processor message connection.
 IConnectionPoint *processorPeer=nullptr,*controllerPeer=nullptr;
 require(on.component->queryInterface(IConnectionPoint::iid.toTUID(),reinterpret_cast<void**>(&processorPeer))==kResultOk,"processor peer");
 require(controller->queryInterface(IConnectionPoint::iid.toTUID(),reinterpret_cast<void**>(&controllerPeer))==kResultOk,"controller peer");
 require(processorPeer->connect(controllerPeer)==kResultOk&&controllerPeer->connect(processorPeer)==kResultOk,"connect peers");
 auto*view=controller->createView(ViewType::kEditor);require(view!=nullptr,"editor view");
 HWND parent=CreateWindowW(L"STATIC",L"Protection bridge test",WS_POPUP,0,0,xs::NativeWidth,xs::NativeHeight,nullptr,nullptr,nullptr,nullptr);
 require(view->attached(parent,kPlatformTypeHWND)==kResultOk,"attach protection editor");HWND child=GetWindow(parent,GW_CHILD);require(child!=nullptr,"editor child");
 auto click=[&](UINT kind){SendMessageW(child,kind,MK_LBUTTON,MAKELPARAM(xs::NativeWidth-31,171));SendMessageW(child,WM_LBUTTONUP,0,MAKELPARAM(xs::NativeWidth-31,171));};
 click(WM_LBUTTONDOWN);require(!option(on),"real GUI OFF message");click(WM_LBUTTONDBLCLK);require(option(on),"real GUI ON message");
 auto patch=xs::encodeDocument(xs::defaults(),{});HostMessage patchMessage;patchMessage.setMessageID("XsynthPatch");patchMessage.getAttributes()->setBinary("state",patch.data(),uint32(patch.size()));
 require(processorPeer->notify(&patchMessage)==kResultOk&&option(on),"ordinary patch load changed instance protection");
 require(view->removed()==kResultOk,"remove protection editor");view->release();DestroyWindow(parent);
 processorPeer->disconnect(controllerPeer);controllerPeer->disconnect(processorPeer);processorPeer->release();controllerPeer->release();
 controller->terminate();controller->release();
 std::cout<<"PASS "<<cases<<" rate/block groups; actual DLL quiet ON/OFF exact delayed rollback, constant latency, optional state validation/round-trip, legacy OFF, unchanged176 IDs\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
