// GPL-2.0-or-later. Times the actual VST3 process ABI, not an oscillator proxy.
#define NOMINMAX
#include "Core.h"
#include "ProductIdentity.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include <windows.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
using namespace Steinberg;using namespace Steinberg::Vst;
void require(bool value,const char*text){if(!value)throw std::runtime_error(text);}
struct Module{
 HMODULE library;IPluginFactory*factory;HostApplication host;PClassInfo info{};
 explicit Module(const char*path){library=LoadLibraryA(path);require(library,"DLL load");auto init=reinterpret_cast<bool(*)()>(GetProcAddress(library,"InitDll"));if(init)require(init(),"DLL init");auto entry=reinterpret_cast<IPluginFactory*(*)()>(GetProcAddress(library,"GetPluginFactory"));require(entry,"factory export");factory=entry();factory->getClassInfo(0,&info);}
 ~Module(){factory->release();auto end=reinterpret_cast<bool(*)()>(GetProcAddress(library,"ExitDll"));if(end)end();FreeLibrary(library);}
};
struct Runtime{
 IComponent*component=nullptr;IAudioProcessor*processor=nullptr;int stateCapacity=0;
 std::array<float,1024>left{},right{};float*channels[2]={left.data(),right.data()};AudioBusBuffers bus{};ProcessData data{};
 explicit Runtime(Module&m){require(m.factory->createInstance(m.info.cid,IComponent::iid.toTUID(),reinterpret_cast<void**>(&component))==kResultOk,"component");require(component->initialize(&m.host)==kResultOk,"initialize");require(component->queryInterface(IAudioProcessor::iid.toTUID(),reinterpret_cast<void**>(&processor))==kResultOk,"processor");TUID cid{};IEditController*controller=nullptr;
  if(component->getControllerClassId(cid)==kResultOk&&m.factory->createInstance(cid,IEditController::iid.toTUID(),reinterpret_cast<void**>(&controller))==kResultOk){if(controller->initialize(&m.host)==kResultOk){stateCapacity=controller->getParameterCount();controller->terminate();}controller->release();}
  bus.numChannels=2;bus.channelBuffers32=channels;data.processMode=kRealtime;data.symbolicSampleSize=kSample32;data.numOutputs=1;data.outputs=&bus;}
 ~Runtime(){processor->setProcessing(false);component->setActive(false);processor->release();component->terminate();component->release();}
 void configure(xs::State state,double sr,int block,int voices,const xs::table::Document&assets={}){
  processor->setProcessing(false);component->setActive(false);ProcessSetup setup{};setup.processMode=kRealtime;setup.symbolicSampleSize=kSample32;setup.maxSamplesPerBlock=1024;setup.sampleRate=sr;require(processor->setupProcessing(setup)==kResultOk,"setup");
  auto bytes=xs::encodeDocument(state,assets);
  // Older rollback binaries accept their original PARM count. Trim only the
  // test stream for that binary; never rewrite a historical bundle or fixture.
  MemoryStream schema;if(component->getState(&schema)==kResultOk&&schema.getSize()>=32){auto*h=reinterpret_cast<const uint8_t*>(schema.getData());if(!std::memcmp(h,"XSED\7\0\0\0",8)){int count=stateCapacity?stateCapacity:int(xs::documentState::u32(h+16));int encodedCount=int(xs::documentState::u32(bytes.data()+16));if(count<encodedCount&&count>=xs::PreWidthCount){size_t at=40+size_t(count)*8;bytes.erase(bytes.begin()+at,bytes.begin()+40+size_t(encodedCount)*8);auto put=[&](int offset,uint32_t n){for(int i=0;i<4;++i)bytes[offset+i]=uint8_t(n>>(8*i));};put(12,uint32_t(bytes.size()));put(16,count);put(36,count*8);}}}
  MemoryStream stream(bytes.data(),bytes.size());require(component->setState(&stream)==kResultOk,"state restore");component->activateBus(kAudio,kOutput,0,true);component->activateBus(kEvent,kInput,0,true);require(component->setActive(true)==kResultOk,"activate");require(processor->setProcessing(true)==kResultOk,"processing");
  data.numSamples=block;data.inputParameterChanges=nullptr;EventList notes;
  for(int v=0;v<voices;++v){Event note{};note.type=Event::kNoteOnEvent;note.noteOn.pitch=int16(48+v);note.noteOn.noteId=v;note.noteOn.velocity=.7f;notes.addEvent(note);}data.inputEvents=&notes;process();data.inputEvents=nullptr;
  for(int n=0;n<1024;n+=block)process();
 }
 double process(ParameterChanges*changes=nullptr){data.inputParameterChanges=changes;auto start=std::chrono::steady_clock::now();auto result=processor->process(data);double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();require(result==kResultOk,"process failure");for(int n=0;n<data.numSamples;++n)require(std::isfinite(left[n])&&left[n]==right[n],"invalid linked audio");return us;}
};
struct Stats{double mean,median,p95,worst;};
Stats stats(std::vector<double>times){double mean=std::accumulate(times.begin(),times.end(),0.)/times.size();std::sort(times.begin(),times.end());return {mean,times[times.size()/2],times[size_t(std::ceil(.95*times.size()))-1],times.back()};}
xs::State stateFor(int mode,int voices,int vcos){auto s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Voices]=voices==1?0:voices==8?.6:voices==16?.8:1;s[23]=.15;s[24]=.4;s[25]=.4;s[7]=vcos==1?0:.5;s[21]=.35;
 for(int o=0;o<2;++o){if(mode<3){s[xs::Engine1+o]=mode==1?1:0;s[xs::RasterFirst+o]=mode==2?1:0;}else if(o<vcos){s[xs::oscParam(o,0)]=mode==9?1:.5;s[xs::oscParam(o,1)]=(o?8:0)/65535.;s[xs::oscParam(o,3)]=.37;s[xs::oscParam(o,4)]=((mode-3)/2)/2.;s[xs::oscParam(o,5)]=(mode-3)%2;if(mode==9){s[xs::oscParam(o,4)]=1;s[xs::oscParam(o,5)]=1;}}}
 return s;
}
void wav(const std::filesystem::path&path,const std::vector<float>&samples){
 std::ofstream f(path,std::ios::binary);auto put=[&](uint32_t n,int bytes){for(int j=0;j<bytes;++j)f.put(char(n>>(j*8)));};f.write("RIFF",4);put(uint32_t(36+samples.size()*3),4);f.write("WAVEfmt ",8);put(16,4);put(1,2);put(1,2);put(48000,4);put(48000*3,4);put(3,2);put(24,2);f.write("data",4);put(uint32_t(samples.size()*3),4);for(float sample:samples){require(std::abs(sample)<=1,"WAV clip");int32_t code=int32_t(std::llround(double(sample)*8388607));put(uint32_t(code),3);}
}
int main(int argc,char**argv){try{require(argc==3,"DLL and output directory required");std::filesystem::path out=argv[2];std::filesystem::create_directories(out/"benchmarks");std::filesystem::create_directories(out/"audio");Module module(argv[1]);Runtime runtime(module);
 xs::table::Document users;std::vector<float>samples(128*16);for(int frame=0;frame<16;++frame)for(int i=0;i<128;++i)samples[frame*128+i]=float(.5*std::sin(2*xs::Pi*i/128)+.2*frame/15.*std::sin(2*xs::Pi*7*i/128));users.slots[0]=xs::table::prepareUser(std::move(samples),128,16,"PORTABLE USER");
 const char*names[]={"CLASSIC","CLEAN","RASTER32","ROM-HOLD-STEP","ROM-HOLD-MORPH","ROM-LINEAR-STEP","ROM-LINEAR-MORPH","ROM-BAND-STEP","ROM-BAND-MORPH","USER-BAND-MORPH"};
 std::ofstream csv(out/"benchmarks/production-performance.csv");csv<<"category,scenario,sample_rate,block,voices,audible_vcos,mean_us,median_us,p95_us,worst_us,mean_budget_ratio,p95_budget_ratio,worst_budget_ratio\n";
 auto report=[&](const char*category,const char*scenario,int sr,int block,int voices,int vcos,const std::vector<double>&times){auto s=stats(times);double budget=block*1e6/sr;csv<<category<<','<<scenario<<','<<sr<<','<<block<<','<<voices<<','<<vcos<<','<<s.mean<<','<<s.median<<','<<s.p95<<','<<s.worst<<','<<s.mean/budget<<','<<s.p95/budget<<','<<s.worst/budget<<'\n';csv.flush();};
 int rows=0;
 for(int sr:{44100,48000,96000,192000})for(int block:{16,32,64,128,256,512,1024})for(int voices:{1,8,16,32})for(int vcos:{1,2})for(int mode=0;mode<10;++mode){auto s=stateFor(mode,voices,vcos);runtime.configure(s,sr,block,voices,mode==9?users:xs::table::Document{});std::vector<double>times;times.reserve(31);for(int repeat=0;repeat<31;++repeat)times.push_back(runtime.process());report("SUSTAINED",names[mode],sr,block,voices,vcos,times);if(++rows%280==0)std::cout<<"Sustained rows "<<rows<<std::endl;}
 for(int sr:{44100,48000,96000,192000})for(int block:{16,32,64,128,256,512,1024})for(int scenario=0;scenario<5;++scenario){auto s=stateFor(8,32,2);if(scenario==0){s[xs::matrixId(0)]=.1;s[xs::matrixId(0,2)]=.9;s[xs::PositionRouteFirst]=.5;s[4]=.8;}runtime.configure(s,sr,block,32);std::vector<double>times;times.reserve(sr/block+1);
  int spacing=scenario==4?7:sr/4;
  for(int start=0;start<sr;start+=block){runtime.data.numSamples=std::min(block,sr-start);ParameterChanges changes;int32 index=0;
   auto point=[&](int id,int offset,double value){changes.addParameterData(xs::hostId(id),index)->addPoint(offset,value,index);};
   if(scenario)for(int n=0;n<runtime.data.numSamples;++n)if((start+n)%spacing==0){int sequence=(start+n)/spacing;const int tables[]={0,29,32,33,31,34};point(xs::oscParam(0,1),n,tables[sequence%6]/65535.);if(scenario>=2)point(xs::oscParam(0,4),n,(sequence%3)/2.);if(scenario>=3){point(xs::oscParam(0,5),n,sequence%2);point(xs::oscParam(1,1),n,tables[(sequence+2)%6]/65535.);}}
   times.push_back(runtime.process(scenario?&changes:nullptr));
  }
  const char*scenarios[]={"position-LFO","root-table-edits-4-per-sec","reader-edits-4-per-sec","combined-edits-4-per-sec","hammer-every-7-samples"};report(scenario==4?"PATHOLOGICAL":"PRACTICAL",scenarios[scenario],sr,block,32,2,times);std::cout<<scenarios[scenario]<<' '<<sr<<'/'<<block<<std::endl;
 }
 for(int clip=0;clip<7;++clip){int mode=clip==0?2:clip==1?3:clip==2?5:clip==6?9:8;auto state=stateFor(mode,1,1);state[21]=.8;runtime.configure(state,48000,128,1,clip==6?users:xs::table::Document{});std::vector<float>audio;audio.reserve(192000);
  for(int start=0;start<192000;start+=128){runtime.data.numSamples=std::min(128,192000-start);ParameterChanges edits;int32 index=0;
   if(clip==4)edits.addParameterData(xs::hostId(xs::oscParam(0,3)),index)->addPoint(0,double(start)/191999,index);
   if(clip==5){const int ids[]={0,29,32,33,31,34,0,29};edits.addParameterData(xs::hostId(xs::oscParam(0,1)),index)->addPoint(0,ids[start/24000]/65535.,index);}
   runtime.process(&edits);audio.insert(audio.end(),runtime.left.begin(),runtime.left.begin()+runtime.data.numSamples);
  }
  const char*files[]={"raster32-reference.wav","rom-hold.wav","rom-linear.wav","rom-band.wav","morph.wav","rootbin-transition.wav","user-import.wav"};wav(out/"audio"/files[clip],audio);
 }
 std::cout<<"PASS actual VST3:2240 sustained cases,140 continuous practical/stress traces,7 auditions\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
