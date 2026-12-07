// GPL-2.0-or-later. Public VST3 interfaces, no editor or audio device.
#define main unused_performance_entry
#include "ProductionHostPerformance.cpp"
#undef main
#include "HistoricalState.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include <iomanip>
int main(int argc,char**argv){try{
 require(argc==3,"DLL and evidence folder required");namespace fs=std::filesystem;fs::path out=argv[2];fs::create_directories(out);Module m(argv[1]);Runtime r(m);PClassInfo info{};m.factory->getClassInfo(1,&info);IEditController*c=nullptr;require(m.factory->createInstance(info.cid,IEditController::iid.toTUID(),reinterpret_cast<void**>(&c))==kResultOk,"controller");require(c->initialize(&m.host)==kResultOk,"initialize");
 std::ofstream meta(out/"host-parameter-metadata.csv");meta<<"index,host_id,steps,default,flags\n"<<std::setprecision(17);
 require(c->getParameterCount()==xs::HostParameterCount,"parameter count changed");
 for(int i=0;i<xs::HostParameterCount;++i){ParameterInfo p{};require(c->getParameterInfo(i,p)==kResultOk,"info");meta<<i<<','<<p.id<<','<<p.stepCount<<','<<p.defaultNormalizedValue<<','<<p.flags<<'\n';if(p.id==xs::hostId(xs::Voices))require(p.stepCount==5&&p.defaultNormalizedValue==.6,"VOICES metadata changed");for(int id:{9,10,12,15,16,18})if(p.id==xs::hostId(id))require(p.stepCount==0,"Time control became discrete");}
 std::ofstream states(out/"host-state-compatibility.csv");states<<"version,voices_normalized,curve_normalized,eg_unchanged,voices_unchanged\n";
 int cases=0;
 for(int version=1;version<=7;++version)for(int k=0;k<6;++k){auto s=xs::defaults();s[xs::Voices]=k/5.;s[xs::Curve1]=s[xs::Curve2]=(k%3)/2.;for(int id:{9,10,12,15,16,18})s[id]=(id%7)/6.;int count=version<=3?xs::PreviousCount:version==4?xs::PreUnisonCount:version==5?xs::PreFourLfoCount:xs::PreWavetableCount;auto bytes=version==7?xs::encode(s):historicalState(s,count,version);MemoryStream incoming(bytes.data(),bytes.size());require(r.component->setState(&incoming)==kResultOk,"old processor state");incoming.seek(0,IBStream::kIBSeekSet,nullptr);require(c->setComponentState(&incoming)==kResultOk,"old controller state");for(int id:{9,10,12,15,16,18})require(c->getParamNormalized(xs::hostId(id))==s[id],"old EG normalization changed");require(c->getParamNormalized(xs::hostId(xs::Voices))==s[xs::Voices],"old VOICES normalization changed");MemoryStream saved;require(r.component->getState(&saved)==kResultOk,"get state");xs::State restored;require(xs::decode(reinterpret_cast<const uint8_t*>(saved.getData()),saved.getSize(),restored),"resaved state");for(int id:{9,10,12,15,16,18})require(restored[id]==s[id],"processor EG state changed");states<<version<<','<<s[xs::Voices]<<','<<s[xs::Curve1]<<",1,1\n";++cases;}
 std::ofstream automation(out/"host-automation-compatibility.csv");automation<<"index,input,controller_value,expected\n"<<std::setprecision(17);
 for(int id:std::array<int,10>{xs::Voices,xs::Curve1,xs::Curve2,xs::Loop2,9,10,12,15,16,18})for(int j=0;j<=1000;++j){double n=j/1000.;require(c->setParamNormalized(xs::hostId(id),n)==kResultOk,"automation write");double v=c->getParamNormalized(xs::hostId(id)),expected=xs::stepped(id,n);require(v==expected,"automation semantics changed");automation<<id<<','<<n<<','<<v<<','<<expected<<'\n';}
 c->terminate();c->release();std::cout<<"PASS public VST3: "<<xs::HostParameterCount<<" parameter descriptors, "<<cases<<" old/current processor+controller state fixtures, 10010 automation values; no device/GUI\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
