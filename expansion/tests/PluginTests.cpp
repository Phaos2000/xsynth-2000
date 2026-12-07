// GPL-2.0-or-later. Exercise the built VST3 through its public interfaces.
#define NOMINMAX
#include "Core.h"
#include "Morph.h"
#include "ArpState.h"
#include "ArpSlotHost.h"
#include "ArpEdit.h"
#include "ProtectState.h"
#include "MutateRender.h"
#include <deque>
#include <limits>
#include <initializer_list>
#include <string>
#include "ProductIdentity.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include <iostream>
#include <stdexcept>
#include <windows.h>
#include <tlhelp32.h>
#include <cstdlib>
using namespace Steinberg;
using namespace Steinberg::Vst;
void check(bool b, const char *m) {
  if (!b)
    throw std::runtime_error(m);
}
// Characterize real host-visible tails without assuming a host re-queries
// getTailSamples after automation. This diagnostic deliberately does not
// change the advertised tail policy or the synthesizer's sound.
static void tailHostDiagnostic(IComponent* component, IAudioProcessor* processor, double sampleRate) {
  constexpr int block=512;
  struct Result { int64_t last=-1; int silentBlocks=0; double peak=0; };
  MemoryStream prior;check(component->getState(&prior)==kResultOk,"save before tail diagnostic");
  for(int mode:{0,1,2}) {
    auto state=xs::defaults();
    state[xs::ArpState]=mode==2?1.:0.;
    state[xs::VoiceMode]=mode==1?1.:0.; // pedal semantics are polyphonic
    state[xs::ArpRate]=1.;
    state[12]=.65; state[23]=.25; state[27]=1.;
    auto bytes=xs::protect::encodeHost(state,{},false);
    MemoryStream input(bytes.data(),bytes.size());
    check(component->setState(&input)==kResultOk,"tail state restore");
    const auto cached=processor->getTailSamples();
    check(cached==kInfiniteTail,"cached tail declaration must cover future latch and release automation");
    check(component->setActive(true)==kResultOk&&processor->setProcessing(true)==kResultOk,"tail activate");
    float left[block]{},right[block]{};float* channels[]={left,right};
    AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;
    ProcessContext clock{};clock.sampleRate=sampleRate;clock.tempo=120.;
    clock.state=ProcessContext::kPlaying|ProcessContext::kTempoValid|ProcessContext::kProjectTimeMusicValid;
    ProcessData data{};data.processMode=kOffline;data.symbolicSampleSize=kSample32;
    data.numSamples=block;data.numOutputs=1;data.outputs=&bus;data.processContext=&clock;
    int64_t elapsed=0;
    auto render=[&](int blocks,IEventList* events=nullptr,IParameterChanges* changes=nullptr){
      Result result;
      for(int b=0;b<blocks;++b){
        clock.projectTimeSamples=elapsed;clock.projectTimeMusic=double(elapsed)*120./(60.*sampleRate);
        data.inputEvents=b==0?events:nullptr;data.inputParameterChanges=b==0?changes:nullptr;
        bus.silenceFlags=3;
        check(processor->process(data)==kResultOk,"tail callback");
        bool silent=true;
        for(int i=0;i<block;++i){
          check(std::isfinite(left[i])&&std::isfinite(right[i]),"nonfinite tail output");
          if(left[i]!=0.f||right[i]!=0.f){silent=false;result.last=int64_t(b)*block+i;}
          result.peak=std::max(result.peak,std::max(std::abs(double(left[i])),std::abs(double(right[i]))));
        }
        check((bus.silenceFlags&3u)==(silent?3u:0u),"tail stereo silence flag mismatch");
        result.silentBlocks+=silent;elapsed+=block;
      }
      return result;
    };
    auto idle=render(8);check(idle.last==-1&&idle.silentBlocks==8,"fresh tail fixture not silent");
    EventList on;Event n{};n.type=Event::kNoteOnEvent;n.noteOn.pitch=60;n.noteOn.noteId=61;n.noteOn.velocity=.8f;on.addEvent(n);
    auto held=render(32,&on);check(held.last>=0&&held.peak>1e-6,"tail fixture never sounded");
    ParameterChanges pedal;int32 index=0;
    if(mode==1)pedal.addParameterData(xs::hostId(xs::Sustain),index)->addPoint(0,1.,index);
    EventList off;Event o{};o.type=Event::kNoteOffEvent;o.noteOff.pitch=60;o.noteOff.noteId=61;off.addEvent(o);
    const auto released=render(int(std::ceil(3.*sampleRate/block)),&off,mode==1?&pedal:nullptr);
    const auto queried=processor->getTailSamples();
    check(queried==cached,"tail policy changed during live processing");
    // The direct fixture must have real post-note-off audio. Report rather
    // than assert its exact duration: decay depends on the authored patch.
    check(released.last>=int64_t(processor->getLatencySamples()),"tail fixture had no post-latency release");
    if(mode==1){
      ParameterChanges up;up.addParameterData(xs::hostId(xs::Sustain),index)->addPoint(0,0.,index);
      const auto pedalRelease=render(int(std::ceil(3.*sampleRate/block)),nullptr,&up);
      check(pedalRelease.last>=0,"pedal release fixture never sounded");
      std::cout<<"TAIL pedal-up last="<<pedalRelease.last<<" silentBlocks="<<pedalRelease.silentBlocks<<'\n';
    }
    clock.state&=~ProcessContext::kPlaying;
    const auto stopped=render(int(std::ceil(sampleRate/block)));
    ParameterChanges panic;panic.addParameterData(xs::hostId(xs::AllSoundsOff),index)->addPoint(0,1.,index);
    const auto killed=render(8,nullptr,&panic);check(killed.last==-1&&killed.silentBlocks==8,"all sounds off did not clear tail");
    check(processor->getTailSamples()==cached,"panic changed cache-safe tail policy");
    std::cout<<"TAIL mode="<<mode<<" rate="<<sampleRate<<" cached="<<cached<<" requery="<<queried
      <<" releaseLast="<<released.last<<" releaseSilentBlocks="<<released.silentBlocks
      <<" stopLast="<<stopped.last<<" panicLast="<<killed.last<<'\n';
    check(processor->setProcessing(false)==kResultOk&&component->setActive(false)==kResultOk,"tail deactivate");
  }
  { // The host caches the tail while ARP is off. A later latch can produce
    // genuine silent buffers between notes; those buffers are not end-of-tail.
    auto state=xs::defaults();state[xs::ArpState]=0.;state[xs::ArpRate]=0.;
    state[xs::ArpRestart]=0.;state[xs::ArpSlot]=0.;state[xs::ArpGate]=.1;
    state[12]=0.;state[23]=.25;state[27]=1.;
    xs::table::Document doc;auto patch=std::make_shared<xs::arp::Patch>();
    patch->slots[0].length=2;
    for(auto&step:patch->slots[0].steps)step.on=false;
    patch->slots[0].steps[0].on=true;doc.arp=patch;
    auto bytes=xs::protect::encodeHost(state,doc,false);MemoryStream input(bytes.data(),bytes.size());
    check(component->setState(&input)==kResultOk,"sparse latch restore");
    const auto cached=processor->getTailSamples();check(cached==kInfiniteTail,"pre-automation tail");
    check(component->setActive(true)==kResultOk&&processor->setProcessing(true)==kResultOk,"sparse latch activate");
    float l[block]{},r[block]{};float* channels[]={l,r};
    AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;
    ProcessContext clock{};clock.sampleRate=sampleRate;clock.tempo=120.;
    clock.state=ProcessContext::kPlaying|ProcessContext::kTempoValid|ProcessContext::kProjectTimeMusicValid;
    ProcessData data{};data.processMode=kOffline;data.symbolicSampleSize=kSample32;data.numSamples=block;
    data.numOutputs=1;data.outputs=&bus;data.processContext=&clock;
    ParameterChanges latch;int32 index=0;latch.addParameterData(xs::hostId(xs::ArpState),index)->addPoint(0,1.,index);
    EventList on,off;Event e{};e.type=Event::kNoteOnEvent;e.noteOn.pitch=60;e.noteOn.noteId=12;e.noteOn.velocity=.8f;on.addEvent(e);
    Event o{};o.type=Event::kNoteOffEvent;o.noteOff.pitch=60;o.noteOff.noteId=12;off.addEvent(o);
    bool heard=false,resumed=false;int gap=0,longest=0;
    for(int b=0;b<int(std::ceil(5.*sampleRate/block));++b){
      clock.projectTimeSamples=int64_t(b)*block;clock.projectTimeMusic=double(clock.projectTimeSamples)*2./sampleRate;
      data.inputEvents=b==0?&on:b==4?&off:nullptr;data.inputParameterChanges=b==0?&latch:nullptr;
      check(processor->process(data)==kResultOk,"sparse latch callback");
      bool silent=true;for(int i=0;i<block;++i){check(std::isfinite(l[i])&&std::isfinite(r[i]),"sparse latch nonfinite");silent&=l[i]==0.f&&r[i]==0.f;}
      check((bus.silenceFlags&3u)==(silent?3u:0u),"sparse latch silence flags");
      if(heard&&silent){++gap;longest=std::max(longest,gap);}
      if(!silent){if(gap>=4)resumed=true;heard=true;gap=0;}
      check(processor->getTailSamples()==cached,"tail changed after automation");
    }
    check(heard&&resumed&&longest>=4,"sparse latch did not resume from genuine silence");
    std::cout<<"TAIL sparse-latch longestSilentBlocks="<<longest<<" resumed="<<resumed<<'\n';
    check(processor->setProcessing(false)==kResultOk&&component->setActive(false)==kResultOk,"sparse latch deactivate");
  }
  prior.seek(0,IBStream::kIBSeekSet,nullptr);
  check(component->setState(&prior)==kResultOk,"restore after tail diagnostic");
}
static void clockFallbackHostTest(IComponent* component, IAudioProcessor* processor, IConnectionPoint* processorLink,
                                  IConnectionPoint* controllerLink, double sampleRate) {
  struct ClockProbe : IConnectionPoint {
    double tempo=0., rate=0.;
    tresult PLUGIN_API queryInterface(const TUID,void** out) override {*out=nullptr;return kNoInterface;}
    uint32 PLUGIN_API addRef() override {return 1;} uint32 PLUGIN_API release() override {return 1;}
    tresult PLUGIN_API connect(IConnectionPoint*) override {return kResultOk;}
    tresult PLUGIN_API disconnect(IConnectionPoint*) override {return kResultOk;}
    tresult PLUGIN_API notify(IMessage* message) override {
      if(!message||!message->getMessageID()||std::strcmp(message->getMessageID(),"XsynthClockReply"))return kResultFalse;
      auto* values=message->getAttributes();
      return values&&values->getFloat("tempo",tempo)==kResultOk&&values->getFloat("rate",rate)==kResultOk?kResultOk:kResultFalse;
    }
  } probe;
  check(processorLink->disconnect(controllerLink)==kResultOk&&processorLink->connect(&probe)==kResultOk,"connect clock fallback probe");
  check(component->setActive(true)==kResultOk&&processor->setProcessing(true)==kResultOk,"activate clock fallback fixture");
  float left=0.f,right=0.f;float* channels[]={&left,&right};
  AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;
  ProcessData data{};data.processMode=kOffline;data.symbolicSampleSize=kSample32;data.numSamples=1;data.numOutputs=1;data.outputs=&bus;
  HostMessage request;request.setMessageID("XsynthClockRequest");
  auto expect=[&](ProcessContext* context,double tempo,const char* message) {
    data.processContext=context;probe.tempo=probe.rate=-1.;
    check(processor->process(data)==kResultOk&&std::isfinite(left)&&std::isfinite(right),"render clock fallback fixture");
    check(processorLink->notify(&request)==kResultOk&&probe.tempo==tempo&&probe.rate==sampleRate,message);
  };
  ProcessContext context{};context.state=ProcessContext::kPlaying|ProcessContext::kTempoValid;
  context.sampleRate=sampleRate;context.tempo=125.;
  expect(&context,125.,"valid host tempo did not reach clock reply");
  context.tempo=std::numeric_limits<double>::quiet_NaN();
  context.state|=ProcessContext::kProjectTimeMusicValid|ProcessContext::kBarPositionValid|ProcessContext::kTimeSigValid;
  context.projectTimeMusic=std::numeric_limits<double>::quiet_NaN();
  context.barPositionMusic=std::numeric_limits<double>::infinity();
  context.timeSigNumerator=0;context.timeSigDenominator=-1;
  expect(&context,125.,"invalid host tempo replaced last valid clock reply");
  context.state=ProcessContext::kPlaying;context.tempo=943.;
  expect(&context,125.,"unflagged tempo reached clock reply");
  expect(nullptr,125.,"missing context replaced last valid clock reply");
  context.state=ProcessContext::kTempoValid;context.tempo=137.;
  expect(&context,137.,"valid tempo after missing context did not reach clock reply");
  check(processor->setProcessing(false)==kResultOk&&component->setActive(false)==kResultOk,"stop clock fallback fixture");
  check(processorLink->disconnect(&probe)==kResultOk&&processorLink->connect(controllerLink)==kResultOk,"restore clock fallback connection");
}
// Read the live vector position through the same reply the editor receives.
static void expressionHostTest(IComponent* component, IAudioProcessor* processor, IEditController* controller,
                              IConnectionPoint* processorLink, IConnectionPoint* controllerLink, IMidiMapping* mapping) {
  ParamID cc11{};
  for(int channel=0;channel<16;++channel)
    check(mapping->getMidiControllerAssignment(0,int16(channel),kCtrlExpression,cc11)==kResultTrue &&
          cc11==xs::hostId(xs::MidiExpression),"CC11 assignment");
  check(mapping->getMidiControllerAssignment(1,0,kCtrlExpression,cc11)==kResultFalse &&
        mapping->getMidiControllerAssignment(0,16,kCtrlExpression,cc11)==kResultFalse,"CC11 bus/channel bounds");
  ParameterInfo info{};
  check(controller->getParameterInfo(xs::MidiExpression,info)==kResultOk && info.id==cc11 &&
        (info.flags&ParameterInfo::kIsHidden) && info.stepCount==0 && info.defaultNormalizedValue==1.,"CC11 descriptor");
  String128 label{};ParamValue parsed=-1;
  check(controller->getParamStringByValue(cc11,.375,label)==kResultOk &&
        controller->getParamValueByString(cc11,label,parsed)==kResultOk && parsed==.375 &&
        controller->normalizedParamToPlain(cc11,.375)==37.5 && controller->plainParamToNormalized(cc11,37.5)==.375,"CC11 value text");

  struct Probe : IConnectionPoint {
    double x=-1,y=-1;
    tresult PLUGIN_API queryInterface(const TUID,void**out)override{*out=nullptr;return kNoInterface;}
    uint32 PLUGIN_API addRef()override{return 1;}uint32 PLUGIN_API release()override{return 1;}
    tresult PLUGIN_API connect(IConnectionPoint*)override{return kResultOk;}
    tresult PLUGIN_API disconnect(IConnectionPoint*)override{return kResultOk;}
    tresult PLUGIN_API notify(IMessage*message)override{
      if(!message||!message->getMessageID()||std::strcmp(message->getMessageID(),"XsynthMorphReply"))return kResultFalse;
      auto* values=message->getAttributes();
      return values->getFloat("position",x)==kResultOk&&values->getFloat("y",y)==kResultOk?kResultOk:kResultFalse;
    }
  } probe;
  check(processorLink->disconnect(controllerLink)==kResultOk&&processorLink->connect(&probe)==kResultOk,"connect MORPH position probe");
  auto position=[&](bool yAxis,double expected){
    HostMessage request;request.setMessageID("XsynthMorphRequest");probe.x=probe.y=-1;
    check(processorLink->notify(&request)==kResultOk&&probe.x==(yAxis?0.:expected)&&probe.y==(yAxis?expected:0.),"CC11 live MORPH position");
  };
  float left[32]{},right[32]{};float* channels[]={left,right};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;
  auto process=[&](int n,IParameterChanges* changes=nullptr){
    ProcessData data{};data.numSamples=n;data.symbolicSampleSize=kSample32;data.numOutputs=1;data.outputs=&bus;data.inputParameterChanges=changes;
    check(processor->process(data)==kResultOk,"CC11 processing");
  };
  for(bool yAxis:{false,true}){
    auto state=xs::defaults();state[xs::MorphSnapshots]=1.;state[xs::MorphGlide]=0.;state[xs::MorphSource]=0.;
    state[yAxis?xs::MorphYSource:xs::MorphSource]=double(xs::morph::Expression)/(xs::MorphHostSourceCount-1);
    auto overlays=std::make_shared<xs::morph::Set>();overlays->overlays[yAxis?1:0].put(23,.875);
    xs::table::Document doc;doc.morph=overlays;auto bytes=xs::encodeDocument(state,doc);
    auto recall=[&]{
      MemoryStream input(bytes.data(),bytes.size());
      check(component->setState(&input)==kResultOk,"full performance recall");
      input.seek(0,IBStream::kIBSeekSet,nullptr);
      check(controller->setComponentState(&input)==kResultOk&&controller->getParamNormalized(cc11)==1.,"controller CC11 reset");
    };
    recall();component->setActive(true);processor->setProcessing(true);process(16);position(yAxis,1.);
    ParameterChanges changes;int32 index=0;auto* queue=changes.addParameterData(cc11,index);
    queue->addPoint(0,0.,index);queue->addPoint(31,.96875,index);
    process(32,&changes);position(yAxis,.5); // last tick in the ramp was at offset 16
    process(1);position(yAxis,.96875);
    check(controller->setParamNormalized(cc11,.96875)==kResultOk,"controller CC11 write");
    HostMessage patch;patch.setMessageID("XsynthPatch");
    check(patch.getAttributes()->setBinary("state",bytes.data(),uint32(bytes.size()))==kResultOk&&processorLink->notify(&patch)==kResultOk,"editor patch recall");
    process(1);position(yAxis,.96875);
    MemoryStream saved;const auto expected=xs::protect::encodeHost(state,doc,false);
    check(component->getState(&saved)==kResultOk&&saved.getSize()==expected.size()&&
          !std::memcmp(saved.getData(),expected.data(),expected.size()),"CC11 changed the historical patch or host-state bytes");
    recall();process(1);position(yAxis,1.);
    processor->setProcessing(false);component->setActive(false);
  }
  check(processorLink->disconnect(&probe)==kResultOk&&processorLink->connect(controllerLink)==kResultOk,"restore controller connection");
}
// MORPH: counts IComponentHandler2::setDirty (snapshot edits are document edits, not parameter edits).
class DirtyHandler : public IComponentHandler, public IComponentHandler2 {
public:
  int dirty = 0, edits = 0;
  tresult PLUGIN_API queryInterface(const TUID id, void **out) override {
    if (FUnknownPrivate::iidEqual(id, IComponentHandler2::iid)) { *out = static_cast<IComponentHandler2 *>(this); return kResultOk; }
    if (FUnknownPrivate::iidEqual(id, IComponentHandler::iid) || FUnknownPrivate::iidEqual(id, FUnknown::iid)) { *out = static_cast<IComponentHandler *>(this); return kResultOk; }
    *out = nullptr; return kNoInterface;
  }
  uint32 PLUGIN_API addRef() override { return 1; }
  uint32 PLUGIN_API release() override { return 1; }
  tresult PLUGIN_API beginEdit(ParamID) override { return kResultOk; }
  tresult PLUGIN_API performEdit(ParamID, ParamValue) override { ++edits; return kResultOk; }
  tresult PLUGIN_API endEdit(ParamID) override { return kResultOk; }
  tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
  tresult PLUGIN_API setDirty(TBool state) override { if (state) ++dirty; return kResultOk; }
  tresult PLUGIN_API requestOpenEditor(FIDString) override { return kResultOk; }
  tresult PLUGIN_API startGroupEdit() override { return kResultOk; }
  tresult PLUGIN_API finishGroupEdit() override { return kResultOk; }
};
class EditHandler : public IComponentHandler {
public:
  int begins = 0, edits = 0, ends = 0;
  ParamID lastID = 0;
  ParamValue lastValue = 0;
  tresult PLUGIN_API queryInterface(const TUID id, void **out) override {
    if (FUnknownPrivate::iidEqual(id, IComponentHandler::iid) ||
        FUnknownPrivate::iidEqual(id, FUnknown::iid)) {
      *out = static_cast<IComponentHandler *>(this);
      addRef();
      return kResultOk;
    }
    *out = nullptr;
    return kNoInterface;
  }
  uint32 PLUGIN_API addRef() override { return 1; }
  uint32 PLUGIN_API release() override { return 1; }
  tresult PLUGIN_API beginEdit(ParamID id) override {
    ++begins;
    lastID = id;
    return kResultOk;
  }
  tresult PLUGIN_API performEdit(ParamID id, ParamValue v) override {
    ++edits;
    lastID = id;
    lastValue = v;
    return kResultOk;
  }
  tresult PLUGIN_API endEdit(ParamID id) override {
    ++ends;
    lastID = id;
    return kResultOk;
  }
  tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
};
// Native, real VST3 adapter parity run in distinct processes, not a scheduler
// mock. A separate process is needed because the DLL has its own static CRT
// environment snapshot; changing getenv after activation is not reliable.
static int processThreads(){
  HANDLE handle=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);
  check(handle!=INVALID_HANDLE_VALUE,"snapshot host threads");
  THREADENTRY32 item{};item.dwSize=sizeof item;int count=0;
  if(Thread32First(handle,&item))do{if(item.th32OwnerProcessID==GetCurrentProcessId())++count;}while(Thread32Next(handle,&item));
  CloseHandle(handle);
  check(count>0,"enumerate host threads");return count;
}
struct NativeArpHash{
  uint64_t value=1469598103934665603ull;
  void bytes(const void*p,size_t n){auto*data=static_cast<const uint8_t*>(p);for(size_t i=0;i<n;++i)value=(value^data[i])*1099511628211ull;}
  template<class T>void add(T v){bytes(&v,sizeof v);}
};
static void arpWorkerHostParity(IComponent*component,IAudioProcessor*processor,IConnectionPoint*processorLink,IConnectionPoint*controllerLink,int helpers){
  namespace ar=xs::arp;
  struct StatusSink : IConnectionPoint {
    ar::SlotStatus status{};bool received=false;
    tresult PLUGIN_API queryInterface(const TUID id,void**out)override{if(FUnknownPrivate::iidEqual(id,IConnectionPoint::iid)||FUnknownPrivate::iidEqual(id,FUnknown::iid)){*out=static_cast<IConnectionPoint*>(this);return kResultOk;}*out=nullptr;return kNoInterface;}
    uint32 PLUGIN_API addRef()override{return 1;}uint32 PLUGIN_API release()override{return 1;}
    tresult PLUGIN_API connect(IConnectionPoint*)override{return kResultOk;}tresult PLUGIN_API disconnect(IConnectionPoint*)override{return kResultOk;}
    tresult PLUGIN_API notify(IMessage*message)override{int64 raw=0;if(!message||!message->getMessageID()||std::strcmp(message->getMessageID(),"XsynthArpSlotReply")||message->getAttributes()->getInt("status",raw)!=kResultOk||raw<0||raw>1023||!ar::SlotStatus::valid(uint32_t(raw)))return kResultFalse;status=ar::SlotStatus::unpack(uint32_t(raw));received=true;return kResultOk;}
  } sink;
  check(processorLink->disconnect(controllerLink)==kResultOk&&processorLink->connect(&sink)==kResultOk,"connect parity status sink");
  auto query=[&](){sink.received=false;HostMessage request;request.setMessageID("XsynthArpSlotRequest");check(processorLink->notify(&request)==kResultOk&&sink.received,"parity status reply");return sink.status;};
  namespace x=xs;
  auto fixture=x::defaults();
  fixture[x::VoiceMode]=1;fixture[x::VoicesExtension]=1;fixture[x::Unison]=1;fixture[x::Width]=1;fixture[x::Detune]=.6;
  for(int o=0;o<2;++o){fixture[x::oscParam(o,0)]=.5;fixture[x::oscParam(o,1)]=(o?8:0)/65535.;fixture[x::oscParam(o,3)]=.37;fixture[x::oscParam(o,4)]=1;fixture[x::oscParam(o,5)]=1;}
  fixture[x::XMode]=.5;fixture[x::XDepth]=.3;fixture[x::MixerMode]=.4;fixture[7]=.5;
  fixture[21]=.45;fixture[22]=.6;fixture[12]=.9;fixture[13]=.3;fixture[14]=.5;fixture[x::VcfRoute]=.5;fixture[x::VcfBCutoff]=.5;
  fixture[x::ArpState]=.5;fixture[x::ArpSlot]=0.;fixture[x::ArpRate]=7./11;fixture[x::ArpRestart]=1.;
  fixture[x::ArpGate]=(1.-.01)/1.99;fixture[x::ArpSwing]=0;fixture[x::ArpOrder]=13./14;
  for(int l=0;l<4;++l){fixture[x::lfoParam(l,0)]=.55+.1*l;fixture[x::lfoParam(l,1)]=.03;fixture[x::lfoParam(l,2)]=.2;}
  x::writeSource([&](int id,double v){fixture[id]=v;},0,14);
  x::writeSource([&](int id,double v){fixture[id]=v;},1,15);
  fixture[x::ExpandedDestinationFirst]=9./41.;fixture[x::PositionRouteFirst+1]=.5;
  fixture[x::matrixId(0,2)]=.85;fixture[x::matrixId(1,2)]=.275;
  auto patch=std::make_shared<ar::Patch>();patch->slots[0].length=4;patch->slots[1].length=4;
  for(int k=0;k<4;++k){
    auto&a=patch->slots[0].steps[k];a.modA=int8_t(k*50-85);a.modB=int8_t(75-k*45);
    auto&b=patch->slots[1].steps[k];b.modA=int8_t(90-k*51);b.modB=int8_t(k*17-60);b.note=12;
  }
  patch->slots[1].play={true,ar::Order::Chord,1,ar::OctOrder::Up,.5f,.8f,.625f,ar::VelSource::Pattern};
  patch->slots[2].play.valid=true;patch->slots[2].play.stepBeats=.3f;
  const auto raw=ar::state::encode(*patch);
  x::table::Document doc;doc.arp=patch;
  constexpr int boundary=22050,total=36000;
  for(int block:{63,65,127,256}){
    auto bytes=x::protect::encodeHost(fixture,doc,false);MemoryStream initial(bytes.data(),bytes.size());
    check(component->setState(&initial)==kResultOk,"restore native parity patch");
    const int before=processThreads();
    check(component->setActive(true)==kResultOk&&processor->setProcessing(true)==kResultOk,"activate native parity processor");
    const int after=processThreads();
    if(helpers>0)check(after>=before+helpers,"requested native workers were not created");
    NativeArpHash audio,state,events;double earlyEnergy=0,lateEnergy=0;
    int slotOutputs=0,gateOutputs=0,rateOutputs=0,swingOutputs=0;
    bool rejected=false;
    for(int start=0;start<total;start+=block){
      const int n=std::min(block,total-start);float l[256]{},r[256]{};float*ch[]={l,r};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=ch;
      EventList input;ParameterChanges changes,outputs;int32 index=0;
      auto point=[&](int at,int id,double v){if(start<=at&&at<start+n){auto*q=changes.addParameterData(x::hostId(id),index);check(q&&q->addPoint(at-start,v,index)==kResultOk,"native parity automation point");}};
      auto note=[&](int at,int pitch,int id,bool down){if(start<=at&&at<start+n){Event e{};e.sampleOffset=at-start;
        if(down){e.type=Event::kNoteOnEvent;e.noteOn.pitch=pitch;e.noteOn.noteId=id;e.noteOn.velocity=.8f;}
        else{e.type=Event::kNoteOffEvent;e.noteOff.pitch=pitch;e.noteOff.noteId=id;}
        check(input.addEvent(e)==kResultOk,"native parity note");}};
      for(int k=0;k<4;++k)note(0,48+k*4,11+k,true);
      point(63,x::Sustain,1);point(777,x::ArpSlot,1./3.);
      for(int k=0;k<4;++k)note(6500+k,48+k*4,11+k,false);
      point(10101,31,.6);point(boundary,x::ArpGate,.2); // host wins at exact slot boundary
      point(22501,x::ArpSlot,2./3.); // unsupported raw rate must not change the active slot
      point(27000,x::ArpState,0); // direct transition with physical pedal still held
      for(int k=0;k<4;++k)note(27001+k,52+k*3,31+k,true);
      for(int k=0;k<4;++k)note(27301+k,52+k*3,31+k,false);
      point(27500,x::Sustain,0);point(30000,x::AllNotesOff,1);
      ProcessContext clock{};clock.state=ProcessContext::kTempoValid|ProcessContext::kPlaying|ProcessContext::kProjectTimeMusicValid;
      clock.sampleRate=44100;clock.tempo=120;clock.projectTimeMusic=start/22050.;
      ProcessData data{};data.numSamples=n;data.symbolicSampleSize=kSample32;data.processMode=kOffline;data.numOutputs=1;data.outputs=&bus;
      data.inputEvents=&input;data.inputParameterChanges=&changes;data.outputParameterChanges=&outputs;data.processContext=&clock;
      check(processor->process(data)==kResultOk,"native parity repeated host block");
      for(int i=0;i<n;++i){check(std::isfinite(l[i])&&std::isfinite(r[i]),"nonfinite native parity audio");audio.add(l[i]);audio.add(r[i]);
        if(start+i<boundary)earlyEnergy+=double(l[i])*l[i]+double(r[i])*r[i];else lateEnergy+=double(l[i])*l[i]+double(r[i])*r[i];}
      audio.add(bus.silenceFlags);
      for(int q=0;q<outputs.getParameterCount();++q){auto*queue=outputs.getParameterData(q);
        for(int p=0;p<queue->getPointCount();++p){int32 offset;ParamValue v;check(queue->getPoint(p,offset,v)==kResultOk,"native parity output point");
          const int id=x::parameterIndex(queue->getParameterId());events.add(start+offset);events.add(id);events.add(v);
          check(start+offset==boundary,"slot writeback moved sample");
          if(id==x::ArpSlot){++slotOutputs;check(v==1./3.,"active slot value");}
          if(id==x::ArpRate){++rateOutputs;check(v==4./11.,"active slot rate");}
          if(id==x::ArpGate)++gateOutputs;
          if(id==x::ArpSwing){++swingOutputs;check(v==.5,"slot swing");}
        }}
      const auto status=query();state.add(status.pack());
      if(start+n>22501&&status.reason==ar::SlotReason::UnsupportedRate){rejected=true;check(status.active==1&&status.requested==2&&status.queued==-1,"rejected slot telemetry");}
      MemoryStream saved;check(component->getState(&saved)==kResultOk,"native parity state snapshot");state.bytes(saved.getData(),size_t(saved.getSize()));
    }
    check(slotOutputs==1&&rateOutputs==1&&swingOutputs==1&&gateOutputs==0,"native parity same-sample writeback, incomplete or duplicate");
    check(rejected&&earlyEnergy>1e-8&&lateEnergy>1e-8,"native parity fixture did not exercise audio and rejected slot");
    MemoryStream finalState;check(component->getState(&finalState)==kResultOk,"native parity final state");
    x::State actual;x::table::Document assets;
    check(x::decodeDocument(reinterpret_cast<const uint8_t*>(finalState.getData()),finalState.getSize(),actual,assets)&&assets.arp&&ar::state::encode(*assets.arp)==raw,
          "native parity ARPS document changed");
    check(actual[x::ArpSlot]==1./3.&&actual[x::ArpRate]==4./11.&&actual[x::ArpGate]==.2&&actual[x::Sustain]==0&&actual[x::ArpState]==0,"native parity final active slot/pedal");
    check(processor->setProcessing(false)==kResultOk&&component->setActive(false)==kResultOk,"deactivate native parity");
    std::cout<<block<<' '<<std::hex<<audio.value<<' '<<state.value<<' '<<events.value<<std::dec<<'\n';
  }
  check(processorLink->disconnect(&sink)==kResultOk&&processorLink->connect(controllerLink)==kResultOk,"restore native parity status link");
}


namespace morph_timing_host {
namespace x = xs;
struct Note { int sample, pitch; float velocity; }; // zero is a MIDI release
struct Point {
  int sample, id;
  double value;
  bool operator==(const Point& other) const {return sample==other.sample&&id==other.id&&value==other.value;}
};
struct Fixture {
  x::State parameters=x::defaults();
  x::table::Document document;
  std::vector<Note> notes;
  std::vector<Point> points;
  int frames=1024;
};
struct Result {std::vector<float> audio; std::vector<Point> outputs; x::State saved;};

// Use a new processor for each partition. Note-random, previous inputs and
// delay/voice memories from a prior comparison cannot become fixture inputs.
static Result render(IPluginFactory& factory, FUnknown& host, const Fixture& f,
                     const std::vector<int>& blocks, bool emptyCallbacks=false) {
  PClassInfo info{};
  IComponent* component=nullptr;
  IAudioProcessor* processor=nullptr;
  check(factory.getClassInfo(0,&info)==kResultOk&&
        factory.createInstance(info.cid,IComponent::iid.toTUID(),reinterpret_cast<void**>(&component))==kResultOk,
        "create independent MORPH timing processor");
  check(component->initialize(&host)==kResultOk&&
        component->queryInterface(IAudioProcessor::iid.toTUID(),reinterpret_cast<void**>(&processor))==kResultOk,
        "initialize MORPH timing processor");
  ProcessSetup setup{};
  setup.processMode=kOffline; setup.symbolicSampleSize=kSample32;
  setup.maxSamplesPerBlock=512; setup.sampleRate=48000;
  check(processor->setupProcessing(setup)==kResultOk,"MORPH timing setup");
  auto bytes=x::protect::encodeHost(f.parameters,f.document,false);
  MemoryStream initial(bytes.data(),bytes.size());
  check(component->setState(&initial)==kResultOk&&component->activateBus(kAudio,kOutput,0,true)==kResultOk&&
        component->activateBus(kEvent,kInput,0,true)==kResultOk&&component->setActive(true)==kResultOk&&
        processor->setProcessing(true)==kResultOk,"activate MORPH timing fixture");
  Result result;
  result.audio.reserve(2*f.frames);
  std::array<float,512> left{},right{};
  float* channels[]={left.data(),right.data()};
  AudioBusBuffers bus{}; bus.numChannels=2; bus.channelBuffers32=channels;
  size_t blockIndex=0;
  for(int start=0;start<f.frames;){
    const int n=std::min(blocks[blockIndex++%blocks.size()],f.frames-start);
    ProcessContext clock{};
    clock.state=ProcessContext::kTempoValid|ProcessContext::kPlaying|ProcessContext::kProjectTimeMusicValid;
    clock.tempo=240.; clock.sampleRate=setup.sampleRate; clock.projectTimeMusic=start/12000.;
    ProcessData data{};
    data.processMode=kOffline; data.symbolicSampleSize=kSample32; data.processContext=&clock;
    if(emptyCallbacks)check(processor->process(data)==kResultOk,"MORPH empty callback");
    EventList notes;
    for(const auto& note:f.notes)if(start<=note.sample&&note.sample<start+n){
      Event e{}; e.sampleOffset=note.sample-start;
      if(note.velocity>0){e.type=Event::kNoteOnEvent;e.noteOn.pitch=note.pitch;e.noteOn.noteId=note.pitch;e.noteOn.velocity=note.velocity;}
      else{e.type=Event::kNoteOffEvent;e.noteOff.pitch=note.pitch;e.noteOff.noteId=note.pitch;}
      check(notes.addEvent(e)==kResultOk,"MORPH timing input note");
    }
    ParameterChanges changes,outputs;
    for(const auto& point:f.points)if(start<=point.sample&&point.sample<start+n){
      int32 q=0,p=0;
      auto* queue=changes.addParameterData(x::hostId(point.id),q);
      check(queue&&queue->addPoint(point.sample-start,point.value,p)==kResultOk,"MORPH timing input point");
    }
    data.numSamples=n; data.numOutputs=1; data.outputs=&bus;
    data.inputEvents=&notes; data.inputParameterChanges=&changes; data.outputParameterChanges=&outputs;
    check(processor->process(data)==kResultOk,"render MORPH timing stream");
    for(int i=0;i<n;++i){
      check(std::isfinite(left[i])&&std::isfinite(right[i]),"nonfinite MORPH timing audio");
      result.audio.push_back(left[i]); result.audio.push_back(right[i]);
    }
    for(int q=0;q<outputs.getParameterCount();++q){
      auto* queue=outputs.getParameterData(q);
      for(int p=0;p<queue->getPointCount();++p){
        int32 offset; ParamValue v;
        check(queue->getPoint(p,offset,v)==kResultOk&&offset>=0&&offset<n,"MORPH timing writeback");
        result.outputs.push_back({start+offset,x::parameterIndex(queue->getParameterId()),v});
      }
    }
    start+=n;
  }
  MemoryStream saved;
  check(component->getState(&saved)==kResultOk&&
        x::decode(reinterpret_cast<const uint8_t*>(saved.getData()),saved.getSize(),result.saved),"MORPH timing final state");
  check(processor->setProcessing(false)==kResultOk&&component->setActive(false)==kResultOk,"MORPH timing shutdown");
  processor->release(); component->terminate(); component->release();
  std::sort(result.outputs.begin(),result.outputs.end(),[](const Point& a,const Point& b){
    return a.sample==b.sample?a.id<b.id:a.sample<b.sample;
  });
  return result;
}
static void sameAudio(const Result& actual,const Result& expected,const char* message){
  check(actual.audio.size()==expected.audio.size(),"MORPH timing output size");
  for(size_t i=0;i<actual.audio.size();++i)if(std::memcmp(&actual.audio[i],&expected.audio[i],sizeof(float)))
    throw std::runtime_error(std::string(message)+" at sample "+std::to_string(i/2)+" channel "+std::to_string(i%2));
}
static void checks(IPluginFactory& factory,FUnknown& host){
  auto compareBlocks=[&](const Fixture& fixture){
    auto one=render(factory,host,fixture,{1});
    check(std::any_of(one.audio.begin(),one.audio.end(),[](float v){return std::abs(v)>1.e-5f;}),"silent MORPH timing fixture");
    for(const std::vector<int>& blocks:std::initializer_list<std::vector<int>>{{7},{17},{64},{127},{512},{1,63,5,97,16,3}}){
      auto actual=render(factory,host,fixture,blocks,blocks.size()>1);
      sameAudio(actual,one,"MORPH across host partitions");
      check(actual.outputs==one.outputs&&actual.saved==one.saved,"MORPH partition changed absolute writeback or final host state");
    }
    return one;
  };

  Fixture dry;
  auto& s=dry.parameters;
  s[x::VoiceMode]=1.; s[x::VoicesExtension]=1.; s[x::Unison]=2./3.;
  s[23]=.25; s[8]=.9; s[x::GlideMode]=0.;
  s[x::MorphDepth]=1.; s[x::MorphSource]=double(x::morph::Velocity)/(x::MorphHostSourceCount-1);
  s[x::MorphGlide]=.1; s[x::MorphCurve]=0.;
  dry.notes={{3,45,.125f},{35,78,.875f},{42,69,.125f},{64,81,.875f},{79,52,.125f},{81,74,.875f},
             {511,45,0},{512,78,0},{519,69,0},{521,81,0},{522,52,0},{523,74,0}};
  auto empty=compareBlocks(dry);
  Fixture gliding=dry;
  auto volume=std::make_shared<x::morph::Set>();
  check(volume->overlays[0].put(23,.875),"continuous MORPH fixture");
  gliding.document.morph=volume;
  auto swept=compareBlocks(gliding);
  check(swept.audio!=empty.audio&&swept.saved[23]==.25,"continuous MORPH had no effect or published effective volume");

  // Only D has an entry. MORPH starts, stops and restarts at actual host offsets.
  Fixture toggled=gliding;
  auto dormant=std::make_shared<x::morph::Set>();dormant->overlays[2].put(23,.875);
  toggled.document.morph=dormant;
  toggled.points={{23,x::MorphSnapshots,2./3.},{117,x::MorphSnapshots,0.},{181,x::MorphSnapshots,2./3.}};
  auto reactivated=compareBlocks(toggled);
  check(reactivated.audio!=empty.audio&&reactivated.saved[x::MorphSnapshots]==2./3.,"D-only MORPH activation fixture");


  // GlideMode is consumed inside the voice trigger. A late update can never
  // repair that voice's initial pitch. Two onsets interrupt one control period.
  Fixture latched=dry;
  latched.parameters[x::MorphSwitch]=1.; latched.parameters[x::MorphGlide]=0.;
  auto switches=std::make_shared<x::morph::Set>();switches->overlays[0].put(x::GlideMode,1./3.);
  latched.document.morph=switches;
  const auto keyed=compareBlocks(latched);
  Fixture explicitSwitch=latched;
  explicitSwitch.document.morph.reset();
  for(const auto& note:explicitSwitch.notes)if(note.velocity>0)
    explicitSwitch.points.push_back({note.sample,x::GlideMode,note.velocity<.5f?0.:1./3.});
  const auto keyedReference=render(factory,host,explicitSwitch,{1});
  check(keyedReference.audio!=empty.audio,"GlideMode reference did not affect new voice pitch");
  sameAudio(keyed,keyedReference,"AT NOTE-ON before voice initialization");

  Fixture arp=dry;
  arp.frames=3344; arp.notes={{4,60,.75f},{3265,60,0}};
  arp.parameters[x::ArpState]=.5; arp.parameters[x::ArpRate]=1.; arp.parameters[x::ArpRestart]=0.;
  arp.parameters[x::ArpGate]=.125; arp.parameters[x::MorphGlide]=0.;
  arp.parameters[x::MorphSourceExtension]=.5;
  auto pattern=std::make_shared<x::arp::Patch>();
  for(int k=0;k<2;++k){
    auto& p=pattern->slots[k];p.length=2;p.steps[0].modA=100;p.steps[1].modA=0;
  }
  pattern->slots[1].play.valid=true; pattern->slots[1].play.stepBeats=.0625f; pattern->slots[1].play.gate=1.f;
  arp.document.arp=pattern; arp.points={{31,x::ArpSlot,1./3.}};
  auto overlay=std::make_shared<x::morph::Set>();overlay->overlays[0].put(23,.875);overlay->overlays[0].put(x::ArpGate,.875);
  arp.document.morph=overlay;
  const auto modulated=compareBlocks(arp);

  // 48 kHz, 240 bpm, 1/64 note and KEY restart put steps at 4 + 750*k.
  // The third step changes slot on sample 1504, exactly on a MORPH tick. A
  // one-sample host runs independent explicit parameters at their causal times.
  Fixture programmed=arp; programmed.document.morph.reset();
  const double recalledGate=(1.-.01)/1.99;
  for(int step=0;step<5;++step){
    const int at=4+750*step;
    const int tick=((at+15)/16)*16;
    const bool high=(step%2)==0;
    programmed.points.push_back({tick,23,high?.875:.25});
    programmed.points.push_back({tick+1,x::ArpGate,high?.875:step<2?.125:recalledGate});
  }
  sameAudio(modulated,render(factory,host,programmed,{1}),"ARP MOD A to MORPH volume/gate causal timing");
  const std::vector<Point> writeback={{1504,x::ArpGate,recalledGate},{1504,x::ArpSlot,1./3.}};
  check(modulated.outputs==writeback&&modulated.saved[23]==.25&&modulated.saved[x::ArpGate]==recalledGate,
        "MORPH/ARP slot writeback offset or host base");

  // The slot lands between MORPH ticks. Its base-write preview reads the
  // current curve before the ordinary next tick would update the effective gate.
  Fixture curvedSlot=arp;curvedSlot.frames=2240;curvedSlot.notes={{7,60,.75f},{2210,60,0}};
  curvedSlot.parameters[x::ArpGate]=.25;curvedSlot.parameters[x::MorphPosition]=.5;
  curvedSlot.parameters[x::MorphSource]=0.;curvedSlot.parameters[x::MorphSourceExtension]=0.;
  auto gateOnly=std::make_shared<x::morph::Set>();gateOnly->overlays[0].put(x::ArpGate,1.);
  curvedSlot.document.morph=gateOnly;
  curvedSlot.document.matrixTargets[8]=x::ArpAccentDestination;
  curvedSlot.parameters[x::matrixId(8,2)]=.5; // dormant matrix route
  curvedSlot.points={{31,x::ArpSlot,1./3.},{1506,x::MorphCurve,double(x::morph::Exp)/3.}};
  const auto curved=compareBlocks(curvedSlot);
  Fixture untaggedCurve=curvedSlot;untaggedCurve.document.matrixTargets.fill(0);
  sameAudio(compareBlocks(untaggedCurve),curved,"untagged slot must see the same pre-tick curve gesture");

  // At 1507 the slot recalls a 1x physical gate. B is 2x. At position .5 the
  // EXP weight is .2, so the 50% gate on a 750-sample step lasts exactly 450.
  Fixture gateReference=curvedSlot;gateReference.document.morph.reset();
  gateReference.parameters[x::ArpGate]=.625; // initial linear blend of A=.25, B=1
  gateReference.points.push_back({1507,x::ArpGate,(1.2-.01)/1.99});
  sameAudio(curved,render(factory,host,gateReference,{1}),"slot gate uses the new MORPH curve before its next tick");
  Fixture oldCurve=curvedSlot;oldCurve.points.pop_back();
  check(render(factory,host,oldCurve,{1}).audio!=curved.audio,"stale LINEAR slot gate did not distinguish the reference");
}
} // namespace morph_timing_host

// Drive the guard gesture independently through the public DLL. PROTECT OFF
// retains its fixed latency. Compare after exactly the published delay.
static void mutationGuardHostParity(IPluginFactory *factory, HostApplication &host) {
  using namespace xs;
  auto fixture=newInstanceState();
  fixture[ArpState]=.5;fixture[ArpSlot]=2./3;fixture[ArpRate]=1;fixture[ArpRestart]=1;fixture[ArpChance]=1;fixture[ArpGate]=.24;
  fixture[24]=.2;fixture[21]=.67;fixture[VoiceMode]=1;
  fixture[MorphSnapshots]=1;fixture[MorphPosition]=.46;fixture[MorphYPosition]=.12;
  fixture[MorphDepth]=.85;fixture[MorphGlide]=.16;fixture[MorphSourceExtension]=.5;
  fixture[MorphYSource]=double(morph::NoteRandom)/(MorphHostSourceCount-1);
  writeSource([&](int id,double v){fixture[id]=v;},0,1);fixture[matrixId(0,2)]=.67;
  table::Document doc;doc.matrixTargets[0]=ArpGateDestination;
  auto arpPatch=std::make_shared<arp::Patch>();auto&pattern=arpPatch->slots[2];pattern.length=3;
  pattern.steps[0].modA=80;pattern.steps[0].ratch=2;pattern.steps[1].modA=-75;pattern.steps[1].note=12;
  pattern.steps[2].modA=40;pattern.steps[2].note=-5;doc.arp=arpPatch;
  auto snapshots=std::make_shared<morph::Set>();snapshots->overlays[0].put(21,.23);snapshots->overlays[1].put(21,.9);
  snapshots->overlays[2].put(21,.41);doc.morph=snapshots;
  mutate::RenderSpec spec;spec.rate=44100;spec.bpm=137;spec.hold=4621./44100;spec.tail=3401./44100;
  const auto expected=mutate::render(fixture,doc,spec);
  check(expected.size()==8022&&std::any_of(expected.begin(),expected.end(),[](float v){return std::abs(v)>1.e-5f;}),"audible mutation guard reference");
  auto packed=protect::encodeHost(fixture,doc,false);
  PClassInfo info{};check(factory->getClassInfo(0,&info)==kResultOk,"guard parity class");
  for(int block:{17,64,127}) {
    IComponent *component=nullptr;IAudioProcessor *processor=nullptr;
    check(factory->createInstance(info.cid,IComponent::iid.toTUID(),reinterpret_cast<void**>(&component))==kResultOk&&
          component->initialize(&host)==kResultOk&&component->queryInterface(IAudioProcessor::iid.toTUID(),reinterpret_cast<void**>(&processor))==kResultOk,"fresh guard parity processor");
    ProcessSetup setup{};setup.processMode=kOffline;setup.symbolicSampleSize=kSample32;setup.maxSamplesPerBlock=block;setup.sampleRate=44100;
    MemoryStream stream(packed.data(),packed.size());
    check(processor->setupProcessing(setup)==kResultOk&&component->setState(&stream)==kResultOk&&
          component->activateBus(kAudio,kOutput,0,true)==kResultOk&&component->activateBus(kEvent,kInput,0,true)==kResultOk&&
          component->setActive(true)==kResultOk&&processor->setProcessing(true)==kResultOk,"prepare guard parity processor");
    const int latency=int(processor->getLatencySamples()),on=2205,off=on+4621,total=on+8022+latency;
    std::vector<float> actual;actual.reserve(expected.size());
    for(int at=0;at<total;at+=block){
      const int n=std::min(block,total-at);EventList notes;
      if(on>=at&&on<at+n){Event e{};e.sampleOffset=on-at;e.type=Event::kNoteOnEvent;e.noteOn.pitch=48;e.noteOn.noteId=1;e.noteOn.velocity=.8f;check(notes.addEvent(e)==kResultOk,"guard key down");}
      if(off>=at&&off<at+n){Event e{};e.sampleOffset=off-at;e.type=Event::kNoteOffEvent;e.noteOff.pitch=48;e.noteOff.noteId=1;check(notes.addEvent(e)==kResultOk,"guard key up");}
      ProcessContext context{};context.state=ProcessContext::kPlaying|ProcessContext::kTempoValid|ProcessContext::kProjectTimeMusicValid|
        ProcessContext::kBarPositionValid|ProcessContext::kTimeSigValid;
      context.sampleRate=44100;context.tempo=137;context.timeSigNumerator=context.timeSigDenominator=4;
      context.projectTimeMusic=(at-on)*137./(60.*44100);context.barPositionMusic=4.*std::floor(context.projectTimeMusic/4.);
      float l[127]{},r[127]{};float *channels[]={l,r};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;
      ProcessData data{};data.processMode=kOffline;data.symbolicSampleSize=kSample32;data.numSamples=n;data.processContext=&context;
      data.numOutputs=1;data.outputs=&bus;data.inputEvents=&notes;check(processor->process(data)==kResultOk,"render host mutation gesture");
      for(int i=0;i<n;++i)if(at+i>=on+latency)actual.push_back(.5f*(l[i]+r[i]));
    }
    check(actual==expected,"native host and mutation guard samples differ");
    check(processor->setProcessing(false)==kResultOk&&component->setActive(false)==kResultOk,"stop guard parity processor");
    processor->release();component->terminate();component->release();
  }
}


#include "ArpBrowserHostTest.h"

int main(int argc, char **argv) {
  try {
    const bool arpParity=argc==4&&!std::strcmp(argv[2],"--arp-worker-parity");
    const bool arpBrowserOnly=(argc==3||argc==4)&&!std::strcmp(argv[2],"--arp-browser-only");
    check(argc==2||arpParity||arpBrowserOnly,"plugin argument");
    auto dll = LoadLibraryA(argv[1]);
    check(dll != nullptr, "load DLL");
    auto init = reinterpret_cast<bool (*)()>(GetProcAddress(dll, "InitDll"));
    if (init)
      check(init(), "InitDll");
    auto getFactory =
        reinterpret_cast<IPluginFactory *(*)()>(GetProcAddress(dll, "GetPluginFactory"));
    check(getFactory != nullptr, "factory export");
    auto factory = getFactory();
    PFactoryInfo factoryInfo{};
    check(factory->getFactoryInfo(&factoryInfo)==kResultOk && std::strcmp(factoryInfo.vendor,"Phaos")==0,"Phaos vendor identity");
    HostApplication host;
    if(arpBrowserOnly){
      arp_browser_host::focused(*factory,host,argv[1],argc==4?argv[3]:nullptr);
      factory->release();
      auto exitDll=reinterpret_cast<bool (*)()>(GetProcAddress(dll,"ExitDll"));
      if(exitDll)exitDll();
      FreeLibrary(dll);return 0;
    }
    PClassInfo info{};
    factory->getClassInfo(0, &info);
    check(std::strcmp(info.name,"Xsynth 2000")==0,"Xsynth 2000 processor name");
    IComponent *component{};
    check(factory->createInstance(info.cid, IComponent::iid.toTUID(),
                                  reinterpret_cast<void **>(&component)) == kResultOk,
          "processor");
    check(component->initialize(&host) == kResultOk, "initialize");
    IAudioProcessor *processor{};
    check(component->queryInterface(IAudioProcessor::iid.toTUID(),
                                    reinterpret_cast<void **>(&processor)) == kResultOk,
          "audio interface");
    IProcessContextRequirements *contextRequirements{};
    check(component->queryInterface(IProcessContextRequirements::iid.toTUID(),reinterpret_cast<void**>(&contextRequirements))==kResultOk,"process context requirements");
    constexpr auto meterFlags=IProcessContextRequirements::kNeedBarPositionMusic|IProcessContextRequirements::kNeedTimeSignature;
    check((contextRequirements->getProcessContextRequirements()&meterFlags)==meterFlags,"ARP needs bar position and time signature");
    contextRequirements->release();
    factory->getClassInfo(1, &info);
    check(std::strcmp(info.name,"Xsynth 2000 Controller")==0,"Xsynth 2000 controller name");
    IEditController *controller{};
    check(factory->createInstance(info.cid, IEditController::iid.toTUID(),
                                  reinterpret_cast<void **>(&controller)) == kResultOk,
          "controller");
    check(controller->initialize(&host) == kResultOk, "controller initialize");
    IConnectionPoint *processorLink{},*controllerLink{};
    check(component->queryInterface(IConnectionPoint::iid.toTUID(),reinterpret_cast<void**>(&processorLink))==kResultOk,"processor connection point");
    check(controller->queryInterface(IConnectionPoint::iid.toTUID(),reinterpret_cast<void**>(&controllerLink))==kResultOk,"controller connection point");
    check(processorLink->connect(controllerLink)==kResultOk&&controllerLink->connect(processorLink)==kResultOk,"connect processor/controller");
    auto state = xs::defaults();
    state[0] = .35;
    state[24] = .4;
    state[27] = 1;
    auto encoded = xs::encode(state);
    MemoryStream input(encoded.data(), encoded.size());
    check(component->setState(&input) == kResultOk, "restore processor");
    input.seek(0, IBStream::kIBSeekSet, nullptr);
    check(controller->setComponentState(&input) == kResultOk, "restore controller");
    for (int i = 0; i < xs::Count; ++i)
      check(controller->getParamNormalized(xs::hostId(i)) == state[i], "controller recall");
    MemoryStream saved;
    check(component->getState(&saved) == kResultOk, "save processor");
    auto hostEncoded=xs::protect::encodeHost(state,{},false);
    check(saved.getSize() == hostEncoded.size() &&
              std::memcmp(saved.getData(), hostEncoded.data(), hostEncoded.size()) == 0,
          "serialized recall");
    ProcessSetup setup{};
    setup.processMode = kOffline;
    setup.symbolicSampleSize = kSample32;
    setup.maxSamplesPerBlock = 512;
    setup.sampleRate = 44100;
    check(processor->setupProcessing(setup) == kResultOk, "setup");
    const int latency=int(processor->getLatencySamples());check(latency==76,"44100Hz protection latency");
    component->activateBus(kAudio, kOutput, 0, true);
    component->activateBus(kEvent, kInput, 0, true);
    morph_timing_host::checks(*factory,host);
    if(arpParity){
      const int helpers=std::atoi(argv[3]);check(helpers==0||helpers==1||helpers==3,"native parity helper count");
      arpWorkerHostParity(component,processor,processorLink,controllerLink,helpers);
      controllerLink->disconnect(processorLink);processorLink->disconnect(controllerLink);controllerLink->release();processorLink->release();
      controller->terminate();controller->release();processor->release();component->terminate();component->release();factory->release();
      auto exit=reinterpret_cast<bool (*)()>(GetProcAddress(dll,"ExitDll"));if(exit)exit();FreeLibrary(dll);return 0;
    }
    mutationGuardHostParity(factory,host);
    auto render = [&](int blockSize) {
      component->setActive(true);
      processor->setProcessing(true);
      std::vector<float> out(2048);
      float l[512]{}, r[512]{};
      float *channels[] = {l, r};
      AudioBusBuffers bus{};
      bus.numChannels = 2;
      bus.channelBuffers32 = channels;
      for (int offset = 0; offset < 2048; offset += blockSize) {
        int n = std::min(blockSize, 2048 - offset);
        EventList events;
        Event e{};
        e.type = Event::kNoteOnEvent;
        e.noteOn.pitch = 60;
        e.noteOn.velocity = 1;
        if (offset <= 37 && offset + n > 37) {
          e.sampleOffset = 37 - offset;
          events.addEvent(e);
        }
        ParameterChanges changes;
        int32 index = 0;
        for (auto time : {700, 900})
          if (offset <= time && offset + n > time) {
            auto q = changes.addParameterData(xs::hostId(29), index);
            q->addPoint(time - offset, time == 700 ? 0 : 1, index);
          }
        ProcessData data{};
        data.processMode = kOffline;
        data.symbolicSampleSize = kSample32;
        data.numSamples = n;
        data.numOutputs = 1;
        data.outputs = &bus;
        data.inputEvents = &events;
        data.inputParameterChanges = &changes;
        check(processor->process(data) == kResultOk, "process");
        for (int i = 0; i < n; ++i) {
          check(l[i] == r[i], "dual mono");
          out[offset + i] = l[i];
        }
      }
      processor->setProcessing(false);
      component->setActive(false);
      return out;
    };
    auto a = render(512);
    auto b = render(17);
    check(a == b, "host block independence");
    double energy = 0;
    for (int i = 0; i < 2048; ++i) {
      if (i < 37+latency || (i >= 700+latency && i < 900+latency))
        check(a[i] == 0, "sample accurate gate/event");
      energy += a[i] * a[i];
    }
    check(energy > 1, "render energy");
    check(controller->getParameterCount()==xs::HostParameterCount,"Expanded host parameter count");
    // The host's displayed values must be editable in the same physical units.
    // Text is rounded for display; plain values must be exact inverse mappings.
    {
      const std::array<int,8> ids{xs::lfoParam(0,0),xs::lfoParam(1,0),xs::lfoParam(2,0),xs::lfoParam(3,0),
                                 xs::MorphPosition,xs::MorphYPosition,xs::MorphDepth,xs::MorphGlide};
      int cases=0;
      for(int id:ids){
        const ParamID hostId=xs::hostId(id);
        const bool rate=xs::lfoBase(id)==4;
        for(int k=0;k<=1000;++k){
          const double n=k/1000.;
          const double expected=rate?.01*std::pow(10.,4*n):id==xs::MorphDepth?200*n-100:id==xs::MorphGlide?500*n*n:100*n;
          const double plain=controller->normalizedParamToPlain(hostId,n);
          check(std::abs(plain-expected)<1e-10,"Host physical unit mapping");
          check(std::abs(controller->plainParamToNormalized(hostId,plain)-n)<1e-12,"Host physical unit inverse");
          String128 label{};ParamValue parsed=-1;
          check(controller->getParamStringByValue(hostId,n,label)==kResultOk,"Host physical text format");
          check(controller->getParamValueByString(hostId,label,parsed)==kResultOk,"Host physical text parse");
          check(std::abs(controller->normalizedParamToPlain(hostId,parsed)-expected)<(rate?.005000001:.050000001),"Host text exceeds display precision");
          if(rate&&k==0)check(parsed==0,"Host minimum LFO frequency");
          ++cases;
        }
      }
      std::cout<<"PASS "<<cases<<" LFO/MORPH host text and plain unit roundtrips\n";
    }
    { // Host automation text is physical percent; legacy bare normalized input/host plain mapping remain unchanged.
      int count=0;
      for(int id:{xs::ArpGate,xs::ArpSwing,xs::ArpChance,xs::ArpAccent}){
        const double scale=id==xs::ArpGate?199.:id==xs::ArpSwing?25.:100.;
        for(int i=0;i<=1000;++i){double n=i/1000.;String128 label{};ParamValue parsed=-1;
          check(controller->getParamStringByValue(xs::hostId(id),n,label)==kResultOk&&controller->getParamValueByString(xs::hostId(id),label,parsed)==kResultOk&&std::abs(parsed-n)<=.5/scale+1.e-12,"ARP percent host roundtrip");
          check(std::abs(controller->normalizedParamToPlain(xs::hostId(id),n)-n*100.)<1.e-10&&std::abs(controller->plainParamToNormalized(xs::hostId(id),n*100.)-n)<1.e-10,"ARP plain mapping compatibility");++count;}
        String128 legacy{};UString(legacy,128).fromAscii("0.25");ParamValue parsed=-1;
        check(controller->getParamValueByString(xs::hostId(id),legacy,parsed)==kResultOk&&parsed==.25,"legacy ARP bare normalized input");
      }
      std::cout<<"PASS "<<count<<" ARP percentage host string/plain roundtrips\n";
    }
    // Editor stepping must never quantize processor queues, host controller
    // values or recalled state for pitch Amount parameters.
    {
      int recalls=0;for(int slot=0;slot<xs::MatrixSlots;++slot)for(int destination:{0,3,40})for(double value:{0.,.000123456789,.1234567890123,.49987654321,.5,.500123456789,.987654321,1.}){
        auto fixture=xs::defaults();int amount=xs::matrixId(slot,2);fixture[xs::matrixId(slot)]=.1;
        if(slot<6){if(destination<18)fixture[xs::matrixId(slot,1)]=destination/17.;else fixture[xs::ExpandedDestinationFirst+slot]=(destination+1)/41.;}
        else fixture[xs::matrixId(slot,1)]=destination/41.;
        fixture[amount]=.375;auto bytes=xs::encode(fixture);MemoryStream input(bytes.data(),bytes.size());check(component->setState(&input)==kResultOk,"Pitch Amount fixture state");
        component->setActive(true);processor->setProcessing(true);float l[1]{},r[1]{};float*channels[]={l,r};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;
        ParameterChanges changes;int32 index=0;changes.addParameterData(xs::hostId(amount),index)->addPoint(0,value,index);ProcessData data{};data.numSamples=1;data.symbolicSampleSize=kSample32;data.numOutputs=1;data.outputs=&bus;data.inputParameterChanges=&changes;
        check(processor->process(data)==kResultOk,"Pitch Amount automation process");processor->setProcessing(false);component->setActive(false);
        MemoryStream saved;check(component->getState(&saved)==kResultOk,"Pitch Amount automation save");xs::State actual;check(xs::decode(reinterpret_cast<const uint8_t*>(saved.getData()),saved.getSize(),actual)&&actual[amount]==value&&xs::routeDestination(actual,slot)==destination,"Host automation Amount was quantized or rerouted");
        saved.seek(0,IBStream::kIBSeekSet,nullptr);check(controller->setComponentState(&saved)==kResultOk&&controller->getParamNormalized(xs::hostId(amount))==value,"Fractional controller recall changed");
        ParameterInfo info{};check(controller->getParameterInfo(amount,info)==kResultOk&&info.stepCount==0,"Amount exposed as a discrete host parameter");
        check(controller->setParamNormalized(xs::hostId(amount),value)==kResultOk&&controller->getParamNormalized(xs::hostId(amount))==value,"Fractional controller input changed");++recalls;
      }
      std::cout<<"PASS "<<recalls<<" fractional pitch Amount processor queues, save/reload/controller recalls and continuous host parameter declarations\n";
    }
    {int recalls=0,ratios=0;
      for(int lfo=0;lfo<4;++lfo)for(int field=0;field<4;++field)for(int sync=0;sync<(field<2?2:1);++sync)for(double value:{0.,.000123456789,.1234567890123,.49987654321,.5,.500123456789,.987654321,1.}){
        int id=xs::lfoFeature(lfo,field);auto fixture=xs::defaults();fixture[xs::lfoParam(lfo,4)]=sync;auto bytes=xs::encode(fixture);MemoryStream input(bytes.data(),bytes.size());check(component->setState(&input)==kResultOk,"LFO feature fixture restore");component->setActive(true);processor->setProcessing(true);
        float left[1]{},right[1]{};float*channels[]={left,right};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;ParameterChanges changes;int32 index=0;changes.addParameterData(xs::hostId(id),index)->addPoint(0,value,index);ProcessData data{};data.numSamples=1;data.symbolicSampleSize=kSample32;data.numOutputs=1;data.outputs=&bus;data.inputParameterChanges=&changes;check(processor->process(data)==kResultOk,"LFO feature processor automation");processor->setProcessing(false);component->setActive(false);
        MemoryStream saved;check(component->getState(&saved)==kResultOk,"LFO feature save");xs::State actual;check(xs::decode(reinterpret_cast<const uint8_t*>(saved.getData()),saved.getSize(),actual)&&actual[id]==value,"Fractional LFO feature automation quantized");saved.seek(0,IBStream::kIBSeekSet,nullptr);check(controller->setComponentState(&saved)==kResultOk&&controller->getParamNormalized(xs::hostId(id))==value,"LFO feature controller/state mismatch");
        for(int l=0;l<4;++l)for(int f=0;f<4;++f)if(l!=lfo||f!=field)check(actual[xs::lfoFeature(l,f)]==xs::defaults()[xs::lfoFeature(l,f)],"LFO automation leaked to hidden/other parameter");ParameterInfo info{};check(controller->getParameterInfo(id,info)==kResultOk&&info.id==xs::hostId(id)&&info.stepCount==0,"New semantic LFO parameter identity/continuity");double plain=controller->normalizedParamToPlain(xs::hostId(id),value);check(std::abs(controller->plainParamToNormalized(xs::hostId(id),plain)-value)<1.e-12,"New LFO plain/normalized mapping");++recalls;
      }
      int freeTextRoundtrips=0;double maxDisplayErrorMs=0;
      for(int l=0;l<4;++l){controller->setParamNormalized(xs::hostId(xs::lfoParam(l,4)),0);for(int f=0;f<2;++f){for(int k=0;k<=1000;++k){double n=k/1000.;ParamID id=xs::hostId(xs::lfoFeature(l,f));String128 text{};ParamValue parsed=-1;check(controller->getParamStringByValue(id,n,text)==kResultOk,"Free Delay/Fade host format");char ascii[128]{};UString(text,128).toAscii(ascii,128);size_t length=std::strlen(ascii);check(length&&ascii[length-1]=='s',"Free Delay/Fade host formatter did not emit seconds");check(controller->getParamValueByString(id,text,parsed)==kResultOk,"Free Delay/Fade formatted text rejected by host parser");double error=std::abs(controller->normalizedParamToPlain(id,parsed)-xs::lfoTime(n,f)*1000.);maxDisplayErrorMs=std::max(maxDisplayErrorMs,error);check(error<=.0501,"Free Delay/Fade text roundtrip exceeds 0.1 ms display precision");++freeTextRoundtrips;}String128 legacyMs{};UString(legacyMs,128).fromAscii("123.4 ms");ParamValue parsed=-1;ParamID id=xs::hostId(xs::lfoFeature(l,f));check(controller->getParamValueByString(id,legacyMs,parsed)==kResultOk&&std::abs(controller->normalizedParamToPlain(id,parsed)-123.4)<1.e-8,"Legacy millisecond text compatibility");}}
      for(int l=0;l<4;++l){controller->setParamNormalized(xs::hostId(xs::lfoParam(l,4)),1);for(int f=0;f<2;++f)for(int k=0;k<=30;++k){String128 text{};ParamValue parsed=-1;check(controller->getParamStringByValue(xs::hostId(xs::lfoFeature(l,f)),k/30.,text)==kResultOk&&controller->getParamValueByString(xs::hostId(xs::lfoFeature(l,f)),text,parsed)==kResultOk&&std::abs(parsed-k/30.)<1.e-12,"Synced host beat-ratio string mapping");++ratios;}controller->setParamNormalized(xs::hostId(xs::lfoFeature(l,4)),1);controller->setParamNormalized(xs::hostId(xs::lfoParam(l,5)),.5);check(controller->getParamNormalized(xs::hostId(xs::lfoFeature(l,4)))==0,"Old Phase controller automation takeover");}
      int runQueues=0;for(int l=0;l<4;++l)for(int finite=1;finite<=4;++finite)for(int order=0;order<3;++order){auto fixture=xs::defaults();fixture[xs::lfoParam(l,5)]=.5;fixture[xs::lfoFeature(l,4)]=.25;auto bytes=xs::encode(fixture);MemoryStream input(bytes.data(),bytes.size());check(component->setState(&input)==kResultOk,"Run queue fixture restore");component->setActive(true);processor->setProcessing(true);ParameterChanges changes;auto add=[&](int id,double value){int32 index=0;changes.addParameterData(xs::hostId(id),index)->addPoint(0,value,index);};if(order==1)add(xs::lfoParam(l,5),.5);add(xs::lfoFeature(l,4),finite/4.);if(order==2)add(xs::lfoParam(l,5),.5);
        float left[1]{},right[1]{};float*channels[]={left,right};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;ProcessData data{};data.numSamples=1;data.symbolicSampleSize=kSample32;data.numOutputs=1;data.outputs=&bus;data.inputParameterChanges=&changes;check(processor->process(data)==kResultOk,"Run queue process");processor->setProcessing(false);component->setActive(false);MemoryStream saved;component->getState(&saved);xs::State actual;check(xs::decode(reinterpret_cast<const uint8_t*>(saved.getData()),saved.getSize(),actual)&&actual[xs::lfoFeature(l,4)]==(order?0:finite/4.)&&actual[xs::lfoParam(l,5)]==.5,"Finite selection or repeated old Phase priority depends on queue order");++runQueues;}
      std::cout<<"PASS "<<runQueues<<" actual finite-selection/old-Phase same-offset queue checks, both insertion orders\n";
      std::cout<<"PASS "<<recalls<<" exact fractional new LFO processor/state/controller recalls (free/sync), hidden parameter independence and plain mappings; "<<freeTextRoundtrips<<" free Delay/Fade host text roundtrips (max error "<<maxDisplayErrorMs<<" ms); "<<ratios<<" synced host ratio roundtrips; stable semantic automation identities\n";
    }
    for(int id=34;id<xs::Count;++id) {
      ParameterInfo parameter{};check(controller->getParameterInfo(id,parameter)==kResultOk && parameter.id==xs::hostId(id),"Stable expansion parameter IDs");
      check(parameter.stepCount==xs::stepsFor(id),"Discrete step semantics");
      check(controller->setParamNormalized(xs::hostId(id),.723)==kResultOk,"Controller accepts expansion parameter");
      check(controller->getParamNormalized(xs::hostId(id))==xs::stepped(id,.723),"Controller quantizes selectors");
    }
    IMidiMapping *mapping{};
    check(controller->queryInterface(IMidiMapping::iid.toTUID(),reinterpret_cast<void **>(&mapping))==kResultOk,"MIDI mapping interface");
    expressionHostTest(component,processor,controller,processorLink,controllerLink,mapping);
    ParamID pressure{};check(mapping->getMidiControllerAssignment(0,0,kAfterTouch,pressure)==kResultTrue && pressure==xs::hostId(xs::Pressure),"Pressure source mapping");
    for(int channel=0;channel<16;++channel)for(int cc:{64,66}){ParamID pedal{};check(mapping->getMidiControllerAssignment(0,int16(channel),CtrlNumber(cc),pedal)==kResultTrue&&pedal==xs::hostId(cc==64?xs::Sustain:xs::Sostenuto),"Pedal MIDI mapping");}mapping->release();
    {
      auto initial=xs::defaults();auto serialized=xs::encode(initial);
      MemoryStream restored(serialized.data(),serialized.size());
      check(component->setState(&restored)==kResultOk,"Restore automation fixture");
      component->setActive(true);processor->setProcessing(true);
      float left[512]{},right[512]{};float *channels[]={left,right};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;
      EventList events;Event event{};event.type=Event::kNoteOnEvent;event.noteOn.pitch=60;event.noteOn.velocity=1;events.addEvent(event);
      ParameterChanges changes;int32 index=0;changes.addParameterData(xs::hostId(23),index)->addPoint(511,0,index);
      ProcessData data{};data.numSamples=512;data.symbolicSampleSize=kSample32;data.numOutputs=1;data.outputs=&bus;data.inputEvents=&events;data.inputParameterChanges=&changes;
      check(processor->process(data)==kResultOk,"Continuous automation process");
      xs::Engine expected;expected.reset(44100);
      std::deque<float> delayed(latency,0);
      for(int i=0;i<512;++i){expected.set(23,.5*(511-i)/512.);if(i==0)expected.note(60,true);delayed.push_back(expected.next());check(std::abs(left[i]-delayed.front())<1.e-7,"VST3 implicit -1 point ramp mismatch after PDC delay");delayed.pop_front();}
      data.numSamples=latency+1;data.inputEvents=nullptr;data.inputParameterChanges=nullptr;
      check(processor->process(data)==kResultOk,"Continuous automation drain");
      for(int i=0;i<latency+1;++i){delayed.push_back(expected.next());check(std::abs(left[i]-delayed.front())<1.e-7,"Delayed ramp drain");delayed.pop_front();}
      // The approved 5 Hz output DC blocker has a decaying tail even at zero volume.
      // The sample-by-sample delayed engine comparison above covers that tail;
      // verify the automation endpoint independently via the public VST3 state.
      processor->setProcessing(false);component->setActive(false);
      MemoryStream rampState;xs::State rampActual;
      check(component->getState(&rampState)==kResultOk&&xs::decode(reinterpret_cast<const uint8_t*>(rampState.getData()),rampState.getSize(),rampActual)&&rampActual[23]==0,"Continuous ramp final volume must be exactly zero");
      // Controller values used by the GUI remain an independent host-owned view.
      MemoryStream ui(serialized.data(),serialized.size());controller->setComponentState(&ui);
    }
    // Real VST3 MIDI boundary: ARP Off/On/Latch, active XY MORPH, all engine voice modes.
    // Every malformed event is a no-op; valid zero velocity still releases direct notes.
    for(int expanded:{0,1,2})for(int arpMode:{0,1,2}){
      auto malformedRender=[&](bool malformed,bool zeroOff){
        auto st=xs::defaults();st[xs::VoiceMode]=expanded/2.;st[23]=.1;
        st[xs::ArpState]=arpMode/2.;st[xs::ArpRate]=1.;st[xs::ArpVelocity]=.5;st[xs::ArpRestart]=0.;
        st[xs::MorphSource]=double(xs::morph::Velocity)/(xs::MorphHostSourceCount-1);st[xs::MorphSnapshots]=1;
        st[xs::MorphPosition]=.25;st[xs::MorphDepth]=.5;st[xs::MorphGlide]=0; // NaN*0 was enough to poison the old interpolation
        auto set=std::make_shared<xs::morph::Set>();set->overlays[0].put(21,.8);xs::table::Document assets;assets.morph=set;
        auto packed=xs::encodeDocument(st,assets);MemoryStream restored(packed.data(),packed.size());check(component->setState(&restored)==kResultOk,"Malformed-note fixture restore");
        component->setActive(true);processor->setProcessing(true);
        std::vector<float> audio;float l[512]{},r[512]{};float* channels[]={l,r};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;
        for(int block=0;block<16;++block){EventList events;
          auto note=[&](int offset,float velocity,int pitch=60,int channel=0){Event e{};e.type=Event::kNoteOnEvent;e.sampleOffset=offset;e.noteOn.pitch=pitch;e.noteOn.channel=channel;e.noteOn.noteId=7;e.noteOn.velocity=velocity;events.addEvent(e);};
          if(block==0)note(0,.7f);
          if(block==1&&malformed){
            const auto nan=std::numeric_limits<float>::quiet_NaN(),inf=std::numeric_limits<float>::infinity();
            note(32,nan);note(64,-.1f);note(96,inf);note(128,-inf);note(160,1.1f);
            note(192,1.f,-1);note(224,1.f,128);note(256,0.f,60,-1);note(288,0.f,60,256);
            Event off{};off.type=Event::kNoteOffEvent;off.sampleOffset=320;off.noteOff.pitch=60;off.noteOff.channel=256;off.noteOff.noteId=7;events.addEvent(off);
          }
          if(block==4&&zeroOff)note(0,0);
          ProcessData data{};data.numSamples=512;data.processMode=kOffline;data.symbolicSampleSize=kSample32;data.numOutputs=1;data.outputs=&bus;data.inputEvents=&events;
          ProcessContext clock{};clock.state=ProcessContext::kPlaying|ProcessContext::kTempoValid|ProcessContext::kProjectTimeMusicValid;clock.tempo=120;clock.sampleRate=44100;clock.projectTimeMusic=(block*512)*120./(60*44100);data.processContext=&clock;
          check(processor->process(data)==kResultOk,"Malformed-note process");for(int i=0;i<512;++i){check(std::isfinite(l[i])&&std::isfinite(r[i]),"Malformed note emitted nonfinite audio");audio.push_back(l[i]);audio.push_back(r[i]);}
        }
        processor->setProcessing(false);component->setActive(false);return audio;
      };
      const auto reference=malformedRender(false,true);
      check(reference==malformedRender(true,true),"Malformed VST3 event mutated a valid ARP/MORPH note");
      if(!arpMode)check(reference!=malformedRender(false,false),"Valid zero-velocity note-on failed to release");
    }
    // Exercise public VST3 queues, not merely state migration or engine setters.
    for(int slot=0;slot<6;++slot)for(int block:{1,7,32,128,512})for(int expanded=0;expanded<2;++expanded)
      for(int destination=0;destination<(expanded?41:18);++destination){
        auto initial=xs::defaults();initial[xs::VoiceMode]=1.;initial[23]=.1;
        initial[xs::MatrixFirst+slot*3]=1.;initial[xs::MatrixFirst+slot*3+2]=.6;
        auto bytes=xs::encode(initial);MemoryStream restored(bytes.data(),bytes.size());
        check(component->setState(&restored)==kResultOk,"Modern fixture restore");
        component->setActive(true);processor->setProcessing(true);
        xs::Engine expected;expected.state=initial;expected.reset(44100);
        std::deque<float> delayed(latency,0);
        int legacy=xs::legacyDestinationId(slot),extension=xs::ExpandedDestinationFirst+slot;
        for(int pass=0;pass<3+(latency+block-1)/block;++pass){
          ParameterChanges changes;int32 point=0;
          // Insert legacy queue first: equal-offset precedence must be independent of queue order.
          if(!expanded)changes.addParameterData(xs::hostId(legacy),point)->addPoint(block-1,destination/17.,point);
          changes.addParameterData(xs::hostId(extension),point)->addPoint(0,expanded?(destination+1)/41.:1.,point);
          EventList events;if(pass==0){Event event{};event.type=Event::kNoteOnEvent;event.noteOn.pitch=60;event.noteOn.velocity=.7;events.addEvent(event);}
          float l[512]{},r[512]{};float *channels[]={l,r};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;
          ProcessData data{};data.numSamples=block;data.symbolicSampleSize=kSample32;data.numOutputs=1;data.outputs=&bus;data.inputEvents=&events;data.inputParameterChanges=&changes;
          check(processor->process(data)==kResultOk,"Destination host automation processing");
          for(int sample=0;sample<block;++sample){
            if(sample==0)expected.set(extension,expanded?(destination+1)/41.:1.);
            if(!expanded && sample==block-1)expected.set(legacy,destination/17.);
            if(pass==0&&sample==0)expected.note(60,true,.7);
            delayed.push_back(expected.next());
            check(std::abs(l[sample]-delayed.front())<1.e-7,"Destination queue timing/audio mismatch after PDC delay");delayed.pop_front();
          }
          MemoryStream saved;component->getState(&saved);xs::State actual{};
          check(xs::decode(reinterpret_cast<const uint8_t*>(saved.getData()),saved.getSize(),actual),"Automation state read");
          check(xs::effectiveDestination(actual,slot)==destination,"Public VST3 automation destination meaning");
        }
        processor->setProcessing(false);component->setActive(false);
        controller->setParamNormalized(xs::hostId(extension),1.);
        controller->setParamNormalized(xs::hostId(legacy),destination%18/17.);
        check(controller->getParamNormalized(xs::hostId(extension))==0.,"Controller legacy takeover");
      }
    std::cout<<"PASS public VST3 queues: six slots, all 18 legacy and 41 expanded choices, five block sizes, repeats, sample timing, same-offset precedence\n";
    for(int slot=0;slot<6;++slot)for(int takeover=0;takeover<3;++takeover){
      auto initial=xs::defaults();initial[xs::Unison]=1.;initial[xs::Detune]=.5;initial[xs::VoiceMode]=1.;
      initial[xs::MatrixFirst+slot*3]=1.;initial[xs::MatrixFirst+slot*3+2]=.6;
      auto bytes=xs::encode(initial);MemoryStream restored(bytes.data(),bytes.size());component->setState(&restored);component->setActive(true);processor->setProcessing(true);
      ParameterChanges changes;int32 point=0;changes.addParameterData(xs::hostId(xs::DetuneRouteFirst+slot),point)->addPoint(0,1.,point);
      if(takeover)changes.addParameterData(xs::hostId(takeover==1?xs::ExpandedDestinationFirst+slot:xs::legacyDestinationId(slot)),point)->addPoint(0,takeover==1?41/41.:17/17.,point);
      EventList events;Event event{};event.type=Event::kNoteOnEvent;event.noteOn.pitch=60;event.noteOn.velocity=.7;event.noteOn.noteId=17;events.addEvent(event);
      float l[128]{},r[128]{};float *channels[]={l,r};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;ProcessData data{};data.numSamples=128;data.symbolicSampleSize=kSample32;data.numOutputs=1;data.outputs=&bus;data.inputEvents=&events;data.inputParameterChanges=&changes;check(processor->process(data)==kResultOk,"New destination queue processing");
      MemoryStream saved;component->getState(&saved);xs::State actual{};check(xs::decode(reinterpret_cast<const uint8_t*>(saved.getData()),saved.getSize(),actual),"New destination queue state");check(xs::effectiveDestination(actual,slot)==(takeover==0?41:takeover==1?40:17),"Appended destination precedence");
      for(int i=0;i<128;++i)check(std::isfinite(l[i])&&l[i]==r[i],"Unison mono output mismatch");
      ParameterChanges stop;stop.addParameterData(xs::hostId(xs::AllSoundsOff),point)->addPoint(0,1,point);data.inputParameterChanges=&stop;data.inputEvents=nullptr;processor->process(data);for(float x:l)check(x==0,"Unison All Sounds Off did not clear");
      controller->setParamNormalized(xs::hostId(xs::DetuneRouteFirst+slot),1.);controller->setParamNormalized(xs::hostId(xs::ExpandedDestinationFirst+slot),1.);check(controller->getParamNormalized(xs::hostId(xs::DetuneRouteFirst+slot))==0.,"Controller appended route takeover");
      processor->setProcessing(false);component->setActive(false);
    }
    for(int slot=0;slot<xs::MatrixSlots;++slot)for(int source=0;source<xs::SourceCount;++source)for(int order=0;order<2;++order){
      auto initial=xs::defaults();initial[xs::matrixId(slot)]=.1;auto bytes=xs::encode(initial);MemoryStream restored(bytes.data(),bytes.size());component->setState(&restored);component->setActive(true);processor->setProcessing(true);
      ParameterChanges changes;int32 point=0;int sourceId=xs::matrixId(slot),extension=xs::SourceExtensionFirst+slot;
      auto legacy=[&]{changes.addParameterData(xs::hostId(sourceId),point)->addPoint(0,source<11?source/10.:.1,point);};
      auto ext=[&]{changes.addParameterData(xs::hostId(extension),point)->addPoint(0,source<11?1.:(source-10)/3.,point);};
      auto arp=[&]{changes.addParameterData(xs::hostId(xs::ArpSourceFirst+slot),point)->addPoint(0,(source-13)/2.,point);};
      if(source<11){if(order){legacy();ext();}else{ext();legacy();}}else if(source<14)ext();else {auto clearExt=[&]{changes.addParameterData(xs::hostId(extension),point)->addPoint(0,0.,point);};if(order){arp();clearExt();}else{clearExt();arp();}}
      float l[32]{},r[32]{};float *channels[]={l,r};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;ProcessData data{};data.numSamples=32;data.symbolicSampleSize=kSample32;data.numOutputs=1;data.outputs=&bus;data.inputParameterChanges=&changes;check(processor->process(data)==kResultOk,"Source queue processing");
      MemoryStream saved;component->getState(&saved);xs::State actual{};check(xs::decode(reinterpret_cast<const uint8_t*>(saved.getData()),saved.getSize(),actual),"Source queue state");check(xs::effectiveSource(actual,slot)==source,"Historical source /10 or extension precedence changed");
      controller->setParamNormalized(xs::hostId(extension),1);controller->setParamNormalized(xs::hostId(xs::ArpSourceFirst+slot),1);controller->setParamNormalized(xs::hostId(sourceId),.1);check(controller->getParamNormalized(xs::hostId(extension))==0&&controller->getParamNormalized(xs::hostId(xs::ArpSourceFirst+slot))==0,"Controller source takeover");processor->setProcessing(false);component->setActive(false);
    }
    // Original 14 normalized source values are public host automation ABI.
    const char* legacyMorphNames[]={"OFF","Mod Wheel","Pressure","Pitch Bend","Expression","LFO 1","LFO 2","LFO 3","LFO 4","Velocity","Key","Note Random","EG1","EG2"};
    for(int id:{int(xs::MorphSource),int(xs::MorphYSource)}){
      const int ext=xs::morphExtensionId(id);
      ParameterInfo baseInfo{},extInfo{};
      check(controller->getParameterInfo(id,baseInfo)==kResultOk&&baseInfo.stepCount==13&&baseInfo.id==xs::hostId(id),"historical MORPH host grid");
      check(controller->getParameterInfo(ext,extInfo)==kResultOk&&extInfo.stepCount==2&&extInfo.defaultNormalizedValue==0&&extInfo.id==xs::hostId(ext),"ARP MORPH extension host grid");
      for(int source=0;source<xs::MorphUiSourceCount;++source)for(int order=0;order<2;++order){
        const bool old=source<xs::MorphHostSourceCount;
        auto initial=xs::defaults();initial[id]=1./13;initial[ext]=1;
        auto bytes=xs::encode(initial);MemoryStream restored(bytes.data(),bytes.size());
        check(component->setState(&restored)==kResultOk,"MORPH source fixture restore");
        component->setActive(true);processor->setProcessing(true);
        ParameterChanges changes;int32 point=0;
        auto base=[&]{changes.addParameterData(xs::hostId(id),point)->addPoint(0,source/13.,point);};
        auto extension=[&]{changes.addParameterData(xs::hostId(ext),point)->addPoint(0,old?1.:(source-13)/2.,point);};
        if(old){if(order){base();extension();}else{extension();base();}}else extension();
        float l[32]{},r[32]{};float* channels[]={l,r};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;
        ProcessData data{};data.numSamples=32;data.symbolicSampleSize=kSample32;data.numOutputs=1;data.outputs=&bus;data.inputParameterChanges=&changes;
        check(processor->process(data)==kResultOk,"MORPH source queue processing");
        MemoryStream saved;check(component->getState(&saved)==kResultOk,"MORPH source queue state");
        xs::State actual{};check(xs::decode(reinterpret_cast<const uint8_t*>(saved.getData()),saved.getSize(),actual),"MORPH source queue decode");
        check(xs::effectiveMorphSource(actual,id)==source&&actual[id]==(old?source/13.:1./13)&&actual[ext]==(old?0.:(source-13)/2.),"MORPH selector identity/priority or fallback changed");
        if(old){
          String128 str{};ParamValue parsed=-1;char ascii[128]{};
          check(controller->getParamStringByValue(xs::hostId(id),source/13.,str)==kResultOk,"legacy MORPH source string");
          UString(str,128).toAscii(ascii,128);
          check(!std::strcmp(ascii,legacyMorphNames[source])&&controller->getParamValueByString(xs::hostId(id),str,parsed)==kResultOk&&parsed==source/13.,"legacy MORPH host label or parsing changed");
          controller->setParamNormalized(xs::hostId(ext),1.);
          controller->setParamNormalized(xs::hostId(id),source/13.);
          check(controller->getParamNormalized(xs::hostId(ext))==0.&&controller->getParamNormalized(xs::hostId(id))==source/13.,"legacy MORPH controller takeover");
        }
        processor->setProcessing(false);component->setActive(false);
      }
    }
    std::cout<<"PASS historical MORPH /13 host selectors, ARP extensions and both queue orders\n";
    std::cout<<"PASS public source queues: 12 slots x 16 sources, both insertion orders, historical /10 writes take precedence including repeats\n";
    {
      auto initial=xs::defaults();initial[xs::VoiceMode]=1.;initial[xs::matrixId(0)]=.1;
      xs::table::Document emptyDocument;auto bytes=xs::encodeDocument(initial,emptyDocument);MemoryStream restored(bytes.data(),bytes.size());check(component->setState(&restored)==kResultOk,"restore modifier-message fixture");
      HostMessage route;route.setMessageID("XsynthMatrixTarget");route.getAttributes()->setInt("slot",0);route.getAttributes()->setInt("target",xs::LfoModifierDestinationFirst);
      check(processorLink->notify(&route)==kResultOk,"live matrix-target handoff");
      component->setActive(true);processor->setProcessing(true);
      ParameterChanges changes;int32 point=0;changes.addParameterData(xs::hostId(xs::lfoFeature(0,0)),point)->addPoint(7,.4,point);
      float left[32]{},right[32]{};float*channels[]={left,right};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;
      ProcessData data{};data.numSamples=32;data.symbolicSampleSize=kSample32;data.numOutputs=1;data.outputs=&bus;data.inputParameterChanges=&changes;
      check(processor->process(data)==kResultOk,"live route plus host automation process");
      MemoryStream savedRoute;check(component->getState(&savedRoute)==kResultOk,"save live matrix target");xs::State actual{};xs::table::Document document;
      check(xs::decodeDocument(reinterpret_cast<const uint8_t*>(savedRoute.getData()),savedRoute.getSize(),actual,document),"decode live matrix target");
      check(document.matrixTargets[0]==xs::LfoModifierDestinationFirst,"live matrix target absent from state");
      check(std::abs(actual[xs::lfoFeature(0,0)]-.4)<1.e-9,"route-only handoff overwrote concurrent host automation");
      processor->setProcessing(false);component->setActive(false);
    }
    std::cout<<"PASS live VST3 modifier destination handoff, LFMX state save and same-block host automation precedence\n";
    { // ARP global matrix destinations: exercise the actual VST3 processor, not only the pure scheduler.
      MemoryStream prior;check(component->getState(&prior)==kResultOk,"save before ARP matrix fixture");
      constexpr int slots[]={6,7,8,9,10};
      constexpr int targets[]={xs::ArpGateDestination,xs::ArpChanceDestination,xs::ArpAccentDestination,xs::ArpRateDestination,xs::ArpSwingDestination};
      enum ArpMatrixCase {NoTags,NeutralTags,GateRoute,ChanceRoute,AccentRoute,LfoGateRoute,TimingBaseline,RateWheelRoute,SwingLfoRoute};
      auto renderMatrix=[&](ArpMatrixCase mode,int hostBlock,bool viaMessage=false,bool denseRamp=false){
        auto fixture=xs::defaults();fixture[xs::VoiceMode]=1.;fixture[xs::Velocity1]=1.;
        fixture[xs::ArpState]=.5;fixture[xs::ArpRate]=9./11;fixture[xs::ArpRestart]=1.;
        fixture[xs::ArpGate]=.25;fixture[xs::ArpChance]=1.;fixture[xs::ArpAccent]=.125;fixture[xs::ArpSwing]=0.;
        fixture[xs::LfoPolarity]=1.;fixture[4]=.65;
        xs::table::Document doc;auto patch=std::make_shared<xs::arp::Patch>();patch->slots[0].length=4;
        for(auto&step:patch->slots[0].steps){step.vel=32;step.accent=true;}
        doc.arp=patch;
        for(int k=0;k<5;++k){
          xs::writeSource([&](int id,double v){fixture[id]=v;},slots[k],k==3?6:k==4||((mode==LfoGateRoute)&&k==0)?1:10);
          fixture[xs::matrixId(slots[k],2)]=.5;
          if(mode!=NoTags)doc.matrixTargets[slots[k]]=uint8_t(targets[k]);
        }
        if(mode==GateRoute||mode==LfoGateRoute)fixture[xs::matrixId(slots[0],2)]=.8;
        if(mode==ChanceRoute)fixture[xs::matrixId(slots[1],2)]=0.;
        if(mode==AccentRoute)fixture[xs::matrixId(slots[2],2)]=.875;
        if(mode==RateWheelRoute)fixture[xs::matrixId(slots[3],2)]=.5+2./22.;
        if(mode==SwingLfoRoute)fixture[xs::matrixId(slots[4],2)]=1.;
        auto inputDoc=doc;if(viaMessage)inputDoc.matrixTargets={};
        auto bytes=xs::protect::encodeHost(fixture,inputDoc,false);
        MemoryStream initial(bytes.data(),bytes.size());
        check(component->setState(&initial)==kResultOk&&component->setActive(true)==kResultOk
          &&processor->setProcessing(true)==kResultOk,"restore and activate ARP matrix fixture");
        // Consume the full preset before editor messages so the next callback applies the live matrix edit.
        ProcessData flush{};
        flush.processMode=kOffline;flush.symbolicSampleSize=kSample32;
        check(processor->process(flush)==kResultOk,"commit ARP fixture state before editing live routes");
        if(viaMessage)for(int k=0;k<5;++k){
          HostMessage message;message.setMessageID("XsynthMatrixTarget");
          check(message.getAttributes()->setInt("slot",slots[k])==kResultOk
            &&message.getAttributes()->setInt("target",targets[k])==kResultOk
            &&processorLink->notify(&message)==kResultOk,"live ARP matrix route handoff");
        }
        const auto checkBase=[&](){
          MemoryStream saved;check(component->getState(&saved)==kResultOk,"save after ARP matrix audio");
          xs::State actual{};xs::table::Document savedDoc;
          check(xs::decodeDocument(reinterpret_cast<const uint8_t*>(saved.getData()),saved.getSize(),actual,savedDoc)
            &&savedDoc.matrixTargets==doc.matrixTargets&&savedDoc.arp
            &&xs::arp::state::encode(*savedDoc.arp)==xs::arp::state::encode(*patch),"ARP matrix route/pattern persistence");
          for(int id:{xs::ArpGate,xs::ArpChance,xs::ArpAccent,xs::ArpSlot,xs::ArpRate,xs::ArpSwing})
            check(actual[id]==fixture[id],"ARP matrix modulation overwrote base host state");
          for(int k=0;k<5;++k)
            check(actual[xs::matrixId(slots[k],2)]==fixture[xs::matrixId(slots[k],2)]
              &&xs::effectiveSource(actual,slots[k])==xs::effectiveSource(fixture,slots[k]),"ARP matrix changed base source/amount");
        };
        constexpr int total=24013,releaseAt=20003,maxBlock=251;
        float left[maxBlock]{},right[maxBlock]{};float*channels[]={left,right};AudioBusBuffers output{};
        output.numChannels=2;output.channelBuffers32=channels;
        std::vector<float> audio;audio.reserve(2*total);
        for(int start=0;start<total;start+=hostBlock){
          const int n=std::min(hostBlock,total-start);
          EventList events;ParameterChanges outputs,inputs;
          if(mode==TimingBaseline||mode==RateWheelRoute||mode==SwingLfoRoute){
            int32 queueIndex=0,pointIndex=0;auto*q=inputs.addParameterData(xs::hostId(31),queueIndex);
            auto point=[&](int sample){
              const double wheel=std::clamp((sample-256)/8192.,0.,1.);
              check(q&&q->addPoint(sample-start,wheel,pointIndex)==kResultOk,"could not enqueue wheel ramp");
            };
            if(denseRamp){for(int i=0;i<n;++i)point(start+i);}
            else{
              // The preceding block ends at the true trajectory value. Publish
              // its slope changes and final sample, as a sample-accurate VST host does.
              for(int kink:{256,8448})if(kink>=start&&kink<start+n-1)point(kink);
              point(start+n-1);
            }
          }
          if(start==0){Event e{};e.type=Event::kNoteOnEvent;e.noteOn.noteId=701;e.noteOn.pitch=60;e.noteOn.velocity=.75f;events.addEvent(e);}
          if(start<=releaseAt&&releaseAt<start+n){Event e{};e.type=Event::kNoteOffEvent;e.sampleOffset=releaseAt-start;e.noteOff.noteId=701;e.noteOff.pitch=60;events.addEvent(e);}
          ProcessContext clock{};clock.state=ProcessContext::kTempoValid|ProcessContext::kPlaying|ProcessContext::kProjectTimeMusicValid;
          clock.tempo=120;clock.projectTimeMusic=start/22050.;clock.sampleRate=44100;clock.projectTimeSamples=start;
          ProcessData data{};data.numSamples=n;data.symbolicSampleSize=kSample32;data.processMode=kOffline;
          data.numOutputs=1;data.outputs=&output;data.inputEvents=&events;data.inputParameterChanges=&inputs;data.outputParameterChanges=&outputs;data.processContext=&clock;
          check(processor->process(data)==kResultOk,"ARP matrix real host audio");
          check(outputs.getParameterCount()==0,"ARP matrix modulation leaked to host output parameters");
          for(int i=0;i<n;++i){check(std::isfinite(left[i])&&std::isfinite(right[i]),"non-finite ARP matrix audio");audio.push_back(left[i]);audio.push_back(right[i]);}
          if((start<=6001&&6001<start+n)||(start<=16001&&16001<start+n))checkBase();
        }
        checkBase();
        check(processor->setProcessing(false)==kResultOk&&component->setActive(false)==kResultOk,"stop ARP matrix fixture");
        return audio;
      };
      const auto baseline=renderMatrix(NoTags,63);
      check(std::any_of(baseline.begin(),baseline.end(),[](float v){return v!=0.f;}),"ARP matrix reference did not sound");
      for(auto mode:{NeutralTags,GateRoute,ChanceRoute,AccentRoute,LfoGateRoute}){
        const auto reference=renderMatrix(mode,63);
        // Different host-block cuts must not change the scheduled steps or resulting audio.
        for(int block:{17,127,251})check(renderMatrix(mode,block)==reference,"ARP matrix block partition changed host audio");
        if(mode==NeutralTags)check(reference==baseline,"zero-amount ARP routes changed old host audio");
        else if(mode==ChanceRoute)check(std::all_of(reference.begin(),reference.end(),[](float v){return v==0.f;}),"negative full-scale ARP chance did not suppress triggering");
        else check(reference!=baseline,"active ARP Gate/Accent modulation made no audible change");
      }
      for(int block:{17,127,251}){
        check(renderMatrix(NoTags,block)==baseline,"untagged ARP partition changed host audio");
        check(renderMatrix(NeutralTags,block)==baseline,"neutral ARP tags changed untagged host audio");
      }
      const auto wheelBaseline=renderMatrix(TimingBaseline,63);
      for(auto mode:{RateWheelRoute,SwingLfoRoute}){
        const auto reference=renderMatrix(mode,63);
        check(reference!=wheelBaseline,"active timing destination produced no audible change");
        for(int n:{17,127,251})check(renderMatrix(mode,n)==reference,"wheel/LFO timing route changed with host partitions");
        check(renderMatrix(mode,127,true)==reference,"live timing destination handoff changed routed audio");
      }
      check(renderMatrix(RateWheelRoute,127,false,true)==renderMatrix(RateWheelRoute,127),
        "sparse and dense representations of the same wheel ramp changed the pair clock");
      check(renderMatrix(GateRoute,127,true)==renderMatrix(GateRoute,127),"live versus restored ARP matrix route changed audio");
      prior.seek(0,IBStream::kIBSeekSet,nullptr);check(component->setState(&prior)==kResultOk,"restore after ARP matrix fixture");
      std::cout<<"PASS native ARP Gate/Chance/Accent/Rate/Swing routes, CC1 interpolation, real LFO, odd block partitions and base-state isolation\n";
    }
    { // ARPS: the public host state restores the selected pattern immediately, without disturbing PARM.
      MemoryStream prior; check(component->getState(&prior) == kResultOk, "save state before ARPS test");
      auto fixture=xs::defaults(); fixture[27]=1.; fixture[xs::ArpState]=.5;
      xs::table::Document document;
      auto arpPatch=std::make_shared<xs::arp::Patch>();
      for(auto &step:arpPatch->slots[1].steps) step.on=false;
      arpPatch->chords[7]={2,{0,127}};
      document.arp=arpPatch;
      const auto expected=xs::arp::state::encode(*arpPatch);
      auto renderSlot=[&](int slot,int enableAt=-1,int blockSize=64) {
        fixture[xs::ArpSlot]=slot/3.;fixture[xs::ArpState]=enableAt<0?.5:0.;
        auto bytes=xs::protect::encodeHost(fixture,document,false);
        MemoryStream input(bytes.data(),bytes.size());
        check(component->setState(&input)==kResultOk,"restore host ARPS");
        check(component->setActive(true)==kResultOk && processor->setProcessing(true)==kResultOk,"activate ARPS");
        float l[512]{},r[512]{};float *channels[]={l,r};
        AudioBusBuffers output{};output.numChannels=2;output.channelBuffers32=channels;
        double sum=0.;
        for(int offset=0;offset<4096;offset+=blockSize){
          int n=std::min(blockSize,4096-offset);
          EventList notes;Event e{};e.type=Event::kNoteOnEvent;e.noteOn.pitch=60;e.noteOn.velocity=1.;
          ParameterChanges changes;int32 index=0;
          const int noteAt=std::max(0,enableAt);
          if(offset<=noteAt && noteAt<offset+n){
            e.sampleOffset=noteAt-offset;notes.addEvent(e);
            if(enableAt>=0){auto q=changes.addParameterData(xs::hostId(xs::ArpState),index);q->addPoint(e.sampleOffset,.5,index);}
          }
          ProcessData data{};data.processMode=kOffline;data.symbolicSampleSize=kSample32;
          data.numSamples=n;data.numOutputs=1;data.outputs=&output;data.inputEvents=&notes;data.inputParameterChanges=&changes;
          check(processor->process(data)==kResultOk,"process restored ARPS");
          for(int i=0;i<n;++i)sum+=double(l[i])*l[i];
        }
        processor->setProcessing(false);component->setActive(false);
        MemoryStream after;check(component->getState(&after)==kResultOk,"save host ARPS");
        xs::State actual{};xs::table::Document assets;
        check(xs::decodeDocument(reinterpret_cast<const uint8_t*>(after.getData()),after.getSize(),actual,assets)
          && actual[xs::ArpSlot]==fixture[xs::ArpSlot] && assets.arp
          && xs::arp::state::encode(*assets.arp)==expected,"host ARPS changed after playback");
        return sum;
      };
      check(renderSlot(1)==0. && renderSlot(2)>0.,"restored inactive/active ARPS slots must produce different playback");
      // Enabling the silent slot and a MIDI note at the same sample must never leak a direct note.
      for(int at:{0,17,63})for(int block:{7,17,64,127})
        check(renderSlot(1,at,block)==0.,"same-sample ARP activation leaked direct MIDI");
      prior.seek(0,IBStream::kIBSeekSet,nullptr);
      check(component->setState(&prior)==kResultOk,"restore state after ARPS test");
      std::cout<<"PASS host ARPS state, selected slot playback and roundtrip\n";
    }
    { // Live ARPS: the host save follows the audibly active slot; parameter writeback is on the exact switch sample.
      MemoryStream prior;check(component->getState(&prior)==kResultOk,"save before live slot test");
      auto fixture=xs::defaults();fixture[xs::ArpState]=.5;fixture[xs::ArpSlot]=0.;fixture[xs::ArpRate]=7./11;
      fixture[xs::ArpGate]=(1.-.01)/1.99;fixture[xs::ArpSwing]=0.;fixture[xs::ArpRestart]=1.;
      auto patch=std::make_shared<xs::arp::Patch>();patch->slots[0].length=4;patch->slots[1].length=4;
      patch->slots[1].play={true,xs::arp::Order::Down,1,xs::arp::OctOrder::Up,.5f,.8f,.625f,xs::arp::VelSource::Pattern};
      xs::table::Document document;document.arp=patch;
      constexpr int boundary=22050; // four 1/16 steps at 120 BPM, 44.1 kHz
      for(int hostBlock:{64,127})for(bool automatedGate:{false,true}){
        auto bytes=xs::protect::encodeHost(fixture,document,false);MemoryStream initial(bytes.data(),bytes.size());
        check(component->setState(&initial)==kResultOk,"restore live slot fixture");
        component->setActive(true);processor->setProcessing(true);
        float l[127]{},r[127]{};float*ch[]={l,r};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=ch;
        int slotOutputs=0,rateOutputs=0,gateOutputs=0,swingOutputs=0;
        auto snapshot=[&](int slot,double rate,double gate,double swing){MemoryStream saved;check(component->getState(&saved)==kResultOk,"live slot state save");xs::State actual;xs::table::Document assets;
          check(xs::decodeDocument(reinterpret_cast<const uint8_t*>(saved.getData()),saved.getSize(),actual,assets)&&assets.arp,"live slot state decode");
          check(std::abs(actual[xs::ArpSlot]-slot/3.)<1.e-12 && actual[xs::ArpRate]==rate && std::abs(actual[xs::ArpGate]-gate)<1.e-10 && actual[xs::ArpSwing]==swing && xs::arp::state::encode(*assets.arp)==xs::arp::state::encode(*patch),"saved active ARP slot/playing parameters disagree");};
        for(int start=0;start<boundary+23000;start+=hostBlock){
          EventList events;ParameterChanges changes,outputChanges;int32 index=0;
          auto point=[&](int id,int sample,double value){auto*q=changes.addParameterData(xs::hostId(id),index);q->addPoint(sample-start,value,index);};
          if(start==0){Event event{};event.type=Event::kNoteOnEvent;event.noteOn.noteId=101;event.noteOn.pitch=60;event.noteOn.velocity=1.;events.addEvent(event);point(xs::ArpSlot,17,1./3.);}
          if(automatedGate&&start<=boundary&&boundary<start+hostBlock)point(xs::ArpGate,boundary,.2);
          ProcessContext clock{};clock.state=ProcessContext::kTempoValid|ProcessContext::kPlaying|ProcessContext::kProjectTimeMusicValid;
          clock.tempo=120;clock.projectTimeMusic=start/22050.;clock.sampleRate=44100;
          ProcessData data{};data.numSamples=hostBlock;data.symbolicSampleSize=kSample32;data.processMode=kOffline;data.numOutputs=1;data.outputs=&bus;data.inputEvents=&events;data.inputParameterChanges=&changes;data.outputParameterChanges=&outputChanges;data.processContext=&clock;
          check(processor->process(data)==kResultOk,"live slot render");
          for(int q=0;q<outputChanges.getParameterCount();++q){auto*queue=outputChanges.getParameterData(q);int id=xs::parameterIndex(queue->getParameterId());for(int p=0;p<queue->getPointCount();++p){int32 offset;ParamValue value;check(queue->getPoint(p,offset,value)==kResultOk&&start+offset==boundary,"slot output parameter emitted before/after audible boundary");
            if(id==xs::ArpSlot){++slotOutputs;check(value==1./3.,"slot output value");}if(id==xs::ArpRate){++rateOutputs;check(value==4./11.,"rate output value");}
            if(id==xs::ArpGate){++gateOutputs;check(!automatedGate&&std::abs(value-(double(.8f)-.01)/1.99)<1.e-10,"gate output value/precedence");}if(id==xs::ArpSwing){++swingOutputs;check(value==.5,"swing output value");}}}
          if(start==0)snapshot(0,7./11,(1.-.01)/1.99,0.);
        }
        const double gate=automatedGate?.2:(double(.8f)-.01)/1.99;
        check(slotOutputs==1&&rateOutputs==1&&gateOutputs==(automatedGate?0:1)&&swingOutputs==1,"missing/duplicate live slot output points");
        snapshot(1,4./11,gate,.5);
        MemoryStream saved;check(component->getState(&saved)==kResultOk,"save active live slot");
        processor->setProcessing(false);component->setActive(false);saved.seek(0,IBStream::kIBSeekSet,nullptr);check(component->setState(&saved)==kResultOk,"reopen active live slot");
        component->setActive(true);processor->setProcessing(true);ProcessData flush{};flush.numSamples=0;flush.symbolicSampleSize=kSample32;check(processor->process(flush)==kResultOk,"live slot reopen flush");
        snapshot(1,4./11,gate,.5);processor->setProcessing(false);component->setActive(false);
      }
      prior.seek(0,IBStream::kIBSeekSet,nullptr);check(component->setState(&prior)==kResultOk,"restore after live slot test");
      std::cout<<"PASS live ARPS boundary writeback, active save/reopen, and same-sample automation precedence\n";
    }
    { // Unsupported live rates must not momentarily enter the scheduler, and refusal is available off the audio thread.
      MemoryStream prior;check(component->getState(&prior)==kResultOk,"save before unsupported-slot test");
      struct SlotStatusSink : IConnectionPoint {
        xs::arp::SlotStatus status{};xs::arp::MonitorSnapshot monitor{};bool received=false;int64 chord=0,chordGeneration=0;
        tresult PLUGIN_API connect(IConnectionPoint*)override{return kResultOk;}
        tresult PLUGIN_API disconnect(IConnectionPoint*)override{return kResultOk;}
        tresult PLUGIN_API queryInterface(const TUID,void**out)override{*out=nullptr;return kNoInterface;}
        uint32 PLUGIN_API addRef()override{return 1;}uint32 PLUGIN_API release()override{return 1;}
        tresult PLUGIN_API notify(IMessage*m)override{int64 raw=0,live=0;if(!m||!m->getMessageID()||std::strcmp(m->getMessageID(),"XsynthArpSlotReply")||m->getAttributes()->getInt("status",raw)!=kResultOk||raw<0||raw>1023||!xs::arp::SlotStatus::valid(uint32_t(raw)))return kResultFalse;
          if(m->getAttributes()->getInt("monitor",live)!=kResultOk||live<0||live>0xffffffffLL||!xs::arp::MonitorSnapshot::valid(uint32_t(live))||(uint32_t(live)&1023u)!=uint32_t(raw))return kResultFalse;
          if(m->getAttributes()->getInt("chord",chord)!=kResultOk||m->getAttributes()->getInt("chordGeneration",chordGeneration)!=kResultOk||chord<0||chordGeneration<0)return kResultFalse;
          status=xs::arp::SlotStatus::unpack(uint32_t(raw));monitor=xs::arp::MonitorSnapshot::unpack(uint32_t(live));received=true;return kResultOk;}
      } sink;
      check(processorLink->disconnect(controllerLink)==kResultOk&&processorLink->connect(&sink)==kResultOk,"connect status reply sink");
      auto query=[&](){sink.received=false;HostMessage request;request.setMessageID("XsynthArpSlotRequest");check(processorLink->notify(&request)==kResultOk&&sink.received,"non-RT active slot/status reply missing");return sink.status;};
      for(int mode:{0,1,2}){ // reject / KEEP SETTINGS bypass / full PARM-authoritative recall of custom B
        auto fixture=xs::defaults();fixture[xs::ArpState]=.5;fixture[xs::ArpSlot]=mode==2?1./3.:0.;fixture[xs::ArpRate]=7./11;fixture[xs::ArpRestart]=1.;
        auto patch=std::make_shared<xs::arp::Patch>();patch->slots[0].length=4;patch->slots[1].length=4;patch->slots[1].play.valid=true;patch->slots[1].play.stepBeats=.3f;patch->keepSettings=mode==1;
        xs::table::Document document;document.arp=patch;const auto raw=xs::arp::state::encode(*patch);auto bytes=xs::protect::encodeHost(fixture,document,false);MemoryStream initial(bytes.data(),bytes.size());
        check(component->setState(&initial)==kResultOk,"restore unsupported-slot fixture");component->setActive(true);processor->setProcessing(true);
        constexpr int block=127,boundary=22050;int slotOutputs=0;
        for(int start=0;start<boundary+12000;start+=block){
          EventList events;ParameterChanges changes,outputs;int32 index=0;
          if(start==0){Event e{};e.type=Event::kNoteOnEvent;e.noteOn.pitch=60;e.noteOn.velocity=1.;events.addEvent(e);if(mode!=2)changes.addParameterData(xs::hostId(xs::ArpSlot),index)->addPoint(17,1./3.,index);}
          ProcessContext clock{};clock.state=ProcessContext::kTempoValid|ProcessContext::kPlaying|ProcessContext::kProjectTimeMusicValid;clock.tempo=120;clock.projectTimeMusic=start/22050.;clock.sampleRate=44100;
          ProcessData data{};data.numSamples=block;data.symbolicSampleSize=kSample32;data.processMode=kOffline;data.inputEvents=&events;data.inputParameterChanges=&changes;data.outputParameterChanges=&outputs;data.processContext=&clock;
          check(processor->process(data)==kResultOk,"unsupported slot render");
          for(int q=0;q<outputs.getParameterCount();++q){auto*queue=outputs.getParameterData(q);for(int p=0;p<queue->getPointCount();++p){int32 offset;ParamValue value;check(mode==1&&queue->getParameterId()==xs::hostId(xs::ArpSlot)&&queue->getPoint(p,offset,value)==kResultOk&&start+offset==boundary&&value==1./3.,"unsupported request wrote fake rate or early slot");++slotOutputs;}}
          if(start==0){const auto status=query();check(sink.monitor.available&&sink.monitor.running&&sink.monitor.step>=0,"live slot monitor missing playhead");check(status.active==(mode==2?1:0)&&status.requested==1&&status.queued==(mode==1?1:-1)&&status.reason==(mode==0?xs::arp::SlotReason::UnsupportedRate:mode==2?xs::arp::SlotReason::RecalledWithHostRate:xs::arp::SlotReason::None),"requested/active/queued/refusal telemetry incorrect");}
        }
        const auto status=query();check(status.active==(mode==0?0:1)&&status.queued==-1&&slotOutputs==(mode==1?1:0),"unsupported/live slot final commitment wrong");
        MemoryStream saved;check(component->getState(&saved)==kResultOk,"save custom rate document");xs::State actual;xs::table::Document assets;
        check(xs::decodeDocument(reinterpret_cast<const uint8_t*>(saved.getData()),saved.getSize(),actual,assets)&&assets.arp&&actual[xs::ArpSlot]==(mode==0?0.:1./3.)&&actual[xs::ArpRate]==7./11&&xs::arp::state::encode(*assets.arp)==raw,"custom rate was snapped, deleted or persisted as active host rate");
        processor->setProcessing(false);component->setActive(false);query();check(!sink.monitor.available&&!sink.monitor.running&&sink.monitor.step==-1,"stopped processor claimed live playhead");
      }
      { // Native LEARN wire and persisted ARPS, including rejected stale captures.
        namespace ar=xs::arp;namespace ed=xs::arp::edit;
        auto fixture=xs::defaults();fixture[xs::ArpState]=0.;auto bytes=xs::protect::encodeHost(fixture,{},false);
        MemoryStream input(bytes.data(),bytes.size());check(component->setState(&input)==kResultOk,"LEARN restore");
        component->setActive(true);processor->setProcessing(true);
        auto block=[&](bool keys,bool down){
          EventList events;if(keys)for(int pitch:{60,64,67}){Event e{};e.type=down?Event::kNoteOnEvent:Event::kNoteOffEvent;
            if(down){e.noteOn.pitch=pitch;e.noteOn.noteId=pitch;e.noteOn.velocity=1.f;}else{e.noteOff.pitch=pitch;e.noteOff.noteId=pitch;}
            events.addEvent(e);}
          ProcessContext clock{};clock.state=ProcessContext::kTempoValid|ProcessContext::kPlaying;clock.tempo=120;clock.sampleRate=44100;
          ProcessData data{};data.numSamples=127;data.symbolicSampleSize=kSample32;data.processMode=kOffline;data.inputEvents=&events;data.processContext=&clock;
          check(processor->process(data)==kResultOk,"LEARN render");
        };
        block(true,true);query();ar::UserChordMemory chord;check(ar::learn::unpack(uint64_t(sink.chord),chord)&&chord.count==3&&chord.intervals[1]==4&&chord.intervals[2]==7,"native held-note capture");
        ed::Request r{ed::Kind::LearnedChord,7};r.chord=chord;const auto packet=ed::encode(r);const auto generation=sink.chordGeneration;
        auto send=[&](int64 gen){HostMessage message;message.setMessageID("XsynthArpEdit");check(message.getAttributes()->setBinary("edit",packet.data(),uint32(packet.size()))==kResultOk&&message.getAttributes()->setInt("chordGeneration",gen)==kResultOk,"LEARN packet");return processorLink->notify(&message);};
        check(send(generation+1)!=kResultOk&&send(generation)==kResultOk,"LEARN generation guard");
        MemoryStream pending;check(component->getState(&pending)==kResultOk,"LEARN immediate save");xs::State actual;xs::table::Document saved;
        check(xs::decodeDocument(reinterpret_cast<const uint8_t*>(pending.getData()),pending.getSize(),actual,saved)&&saved.arp&&saved.arp->chords[7].intervals==chord.intervals&&actual[xs::ArpState]==0.,"LEARN immediate host persistence");
        block(false,false);query();check(sink.chordGeneration!=generation&&send(generation)!=kResultOk,"old capture accepted after edit");
        const auto learnedGeneration=sink.chordGeneration;block(true,false);query();check(!sink.chord&&send(learnedGeneration)!=kResultOk,"released notes accepted");
        processor->setProcessing(false);component->setActive(false);query();check(!sink.chord,"stopped capture remained available");
        pending.seek(0,IBStream::kIBSeekSet,nullptr);check(component->setState(&pending)==kResultOk,"reopen learned chord");
        MemoryStream reopened;check(component->getState(&reopened)==kResultOk&&xs::decodeDocument(reinterpret_cast<const uint8_t*>(reopened.getData()),reopened.getSize(),actual,saved)&&saved.arp&&saved.arp->chords[7].intervals==chord.intervals,"learned chord lost reopening");
        std::cout<<"PASS native ARP LEARN held keys, stale capture rejection and persistent ARPS\n";
      }
      check(processorLink->disconnect(&sink)==kResultOk&&processorLink->connect(controllerLink)==kResultOk,"restore controller status link");
      prior.seek(0,IBStream::kIBSeekSet,nullptr);check(component->setState(&prior)==kResultOk,"restore after custom rate test");
      std::cout<<"PASS unsupported slot refusal, active host rate/payload preservation, KEEP SETTINGS, recall and off-thread status\n";
    }
    { // Dedicated authoring handoff, not a full patch restore or held-note panic.
      namespace ar=xs::arp;namespace ed=xs::arp::edit;
      MemoryStream prior;check(component->getState(&prior)==kResultOk,"save before ARP edit test");
      auto fixture=xs::defaults();fixture[27]=1.;fixture[xs::ArpState]=.5;fixture[xs::ArpRate]=7./11;fixture[xs::ArpRestart]=1.;
      auto patch=std::make_shared<ar::Patch>();patch->slots[0].length=4;patch->slots[1].length=32;xs::table::Document doc;doc.arp=patch;
      auto sendEdit=[&](const ed::Request&r){auto bytes=ed::encode(r);HostMessage message;message.setMessageID("XsynthArpEdit");check(message.getAttributes()->setBinary("edit",bytes.data(),uint32(bytes.size()))==kResultOk,"edit packet");return processorLink->notify(&message);};
      auto preview=[&](const ar::Pattern* pattern){
        HostMessage message;message.setMessageID("XsynthArpPreview");
        message.getAttributes()->setInt("slot",pattern?0:-1);
        if(pattern){ar::Patch p;p.slots[0]=*pattern;auto raw=ar::state::encode(p);
          check(message.getAttributes()->setBinary("pattern",raw.data(),uint32(raw.size()))==kResultOk,"browser preview packet");}
        return processorLink->notify(&message);
      };
      auto renderEdit=[&](int mode){
        auto bytes=xs::protect::encodeHost(fixture,doc,false);MemoryStream input(bytes.data(),bytes.size());
        check(component->setState(&input)==kResultOk&&component->setActive(true)==kResultOk&&processor->setProcessing(true)==kResultOk,"restore edit test");
        constexpr int block=127,total=28000;std::vector<float>audio;audio.reserve(total);
        for(int start=0;start<total;start+=block){
          int n=std::min(block,total-start);float left[block]{},right[block]{};float*channels[]={left,right};AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;
          EventList events;ParameterChanges changes;int32 index=0;
          if(start==0){Event note{};note.type=Event::kNoteOnEvent;note.noteOn.pitch=60;note.noteOn.noteId=500;note.noteOn.velocity=.8f;events.addEvent(note);}
          if((start==8*block||start==110*block)&&mode>=3){
            const bool begin=start==8*block;
            ar::Pattern candidate=patch->slots[0];candidate.length=32;
            for(auto& step:candidate.steps)step.note=12;
            if(mode==4){
              ed::Request load{ed::Kind::LoadPattern,0};load.pattern=begin?candidate:patch->slots[0];
              check(load.name.set(begin?"BROWSER 32":"HOME")&&sendEdit(load)==kResultOk,"VST3 browser load transaction");
            }else{
              check(preview(begin?&candidate:nullptr)==kResultOk,"VST3 transient browser message");
              if(begin&&mode==5)check(preview(nullptr)==kResultOk,"coalesced browser cancellation");
            }
          }
          if(start==13*block&&mode>=3){
            MemoryStream mid;xs::State values;xs::table::Document assets;
            check(component->getState(&mid)==kResultOk&&xs::decodeDocument(reinterpret_cast<const uint8_t*>(mid.getData()),mid.getSize(),values,assets)
              &&assets.arp&&assets.arp->slots[0].length==(mode==4?32:4)&&assets.arpNames[0].text()==(mode==4?"BROWSER 32":"")
              &&values[xs::ArpSlot]==0,"host saved hovered pattern or missed explicit library load");
          }
          if(start==8*block&&mode>0&&mode<3){
            ed::Request invalid{ed::Kind::Pattern,1};invalid.pattern.length=16;check(sendEdit(invalid)!=kResultOk,"forged extended slot edit");
            ed::Request edit{ed::Kind::Pattern,0};edit.pattern=patch->slots[0];if(mode==2)for(int i=0;i<4;++i)edit.pattern.steps[i].note=12;
            check(sendEdit(edit)==kResultOk,"live step edit");
            ed::Request name{ed::Kind::Name,0};check(name.name.set("UP 4")&&sendEdit(name)==kResultOk,"live name edit");
            MemoryStream pending;check(component->getState(&pending)==kResultOk,"save accepted edit before next callback");xs::State actual;xs::table::Document assets;
            check(xs::decodeDocument(reinterpret_cast<const uint8_t*>(pending.getData()),pending.getSize(),actual,assets)&&assets.arp&&assets.arp->slots[0].steps[0].note==(mode==2?12:0)&&assets.arp->slots[1].length==32&&assets.arpNames[0].text()=="UP 4"&&actual[xs::ArpSlot]==0.,"pending editor state lost active slot or pattern metadata");
          }
          if(start==12*block){auto*q=changes.addParameterData(xs::hostId(31),index);q->addPoint(0,.4,index);}
          ProcessContext clock{};clock.state=ProcessContext::kTempoValid|ProcessContext::kPlaying|ProcessContext::kProjectTimeMusicValid;clock.tempo=120;clock.projectTimeMusic=start/22050.;clock.sampleRate=44100;
          ProcessData data{};data.numSamples=n;data.symbolicSampleSize=kSample32;data.processMode=kOffline;data.numOutputs=1;data.outputs=&bus;data.inputEvents=&events;data.inputParameterChanges=&changes;data.processContext=&clock;
          check(processor->process(data)==kResultOk,"live edit process");audio.insert(audio.end(),left,left+n);
        }
        MemoryStream saved;check(component->getState(&saved)==kResultOk,"save after edit");xs::State actual;xs::table::Document assets;
        check(xs::decodeDocument(reinterpret_cast<const uint8_t*>(saved.getData()),saved.getSize(),actual,assets)&&assets.arp&&actual[31]==.4&&assets.arp->slots[0].steps[2].note==(mode==2?12:0)&&assets.arp->slots[1].length==32,"edit disturbed host automation or extended slot");
        check(processor->setProcessing(false)==kResultOk&&component->setActive(false)==kResultOk,"stop edit fixture");return audio;
      };
      auto baseline=renderEdit(0),unchanged=renderEdit(1),edited=renderEdit(2);
      check(baseline==unchanged,"no-op pattern/name edit altered sound or reset held keys");
      check(std::equal(baseline.begin(),baseline.begin()+11025,edited.begin()),"active edit changed old scheduled step or gate before next safe boundary");
      check(!std::equal(baseline.begin()+11025,baseline.end(),edited.begin()+11025),"new active pattern did not sound without a second host note-on");
      auto heard=renderEdit(3),loaded=renderEdit(4),cancelledBeforePlayback=renderEdit(5);
      check(heard==loaded,"browser audition/cancel differs from loading and restoring the same two patterns on the host timeline");
      check(cancelledBeforePlayback==baseline,"cancel before callback changed PCM");
      check(!std::equal(heard.begin()+12000,heard.begin()+13970,baseline.begin()+12000),"audition produced no sound change on held key");
      std::cout<<"PASS VST3 browser held-key PCM, transient save, 32-step bulk load, cancellation and sample-exact control\n";
      prior.seek(0,IBStream::kIBSeekSet,nullptr);check(component->setState(&prior)==kResultOk,"restore after edit fixture");
      std::cout<<"PASS live ARP edit, exact old audio and held-note continuity, metadata and same-host-state persistence\n";
    }
    { // Pathological host burst: the dropped note-off must trigger an exact-sample safety release.
      MemoryStream prior;check(component->getState(&prior)==kResultOk,"save before overflow");
      auto fixture=xs::defaults();fixture[xs::VoiceMode]=1.;fixture[xs::ArpState]=0.;
      auto bytes=xs::protect::encodeHost(fixture,{},false);MemoryStream input(bytes.data(),bytes.size());
      check(component->setState(&input)==kResultOk,"restore overflow fixture");
      component->setActive(true);processor->setProcessing(true);
      EventList events(1024);Event on{};on.type=Event::kNoteOnEvent;on.noteOn.pitch=48;on.noteOn.velocity=1;on.noteOn.noteId=731;
      check(events.addEvent(on)==kResultOk,"overflow note on");
      Event dummy{};dummy.type=Event::kNoteOffEvent;dummy.sampleOffset=17;dummy.noteOff.pitch=80;
      for(int i=0;i<511;++i){dummy.noteOff.noteId=i;check(events.addEvent(dummy)==kResultOk,"overflow dummy release");}
      Event release{};release.type=Event::kNoteOffEvent;release.sampleOffset=37;release.noteOff.pitch=48;release.noteOff.noteId=731;
      check(events.addEvent(release)==kResultOk,"overflow matching release");
      ParameterChanges changes;int32 q=0;auto pedal=changes.addParameterData(xs::hostId(xs::Sustain),q);pedal->addPoint(0,1.,q);
      float l[64]{},r[64]{};float*channels[]={l,r};AudioBusBuffers output{};output.numChannels=2;output.channelBuffers32=channels;
      ProcessData data{};data.processMode=kOffline;data.symbolicSampleSize=kSample32;data.numSamples=64;data.numOutputs=1;data.outputs=&output;data.inputEvents=&events;data.inputParameterChanges=&changes;
      check(processor->process(data)==kResultOk,"process overflow burst");
      MemoryStream after;check(component->getState(&after)==kResultOk,"save overflow state");
      xs::State actual{};xs::table::Document assets;
      check(xs::decodeDocument(reinterpret_cast<const uint8_t*>(after.getData()),after.getSize(),actual,assets)&&actual[xs::Sustain]==0.,"overflow left a held pedal");
      processor->setProcessing(false);component->setActive(false);prior.seek(0,IBStream::kIBSeekSet,nullptr);
      check(component->setState(&prior)==kResultOk,"restore after overflow");
      std::cout<<"PASS host event overflow safety release\n";
    }
    auto view = controller->createView(ViewType::kEditor);
    check(view != nullptr, "editor interface");
    EditHandler handler;
    controller->setComponentHandler(&handler);
    IPlugViewContentScaleSupport *scaling{};
    check(view->queryInterface(IPlugViewContentScaleSupport::iid.toTUID(),
                               reinterpret_cast<void **>(&scaling)) == kResultOk,
          "DPI interface");
    auto parent = CreateWindowW(L"STATIC", L"Xsynth integration host", WS_POPUP, 0, 0, 1000, 1146,
                                nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    check(parent != nullptr, "hidden host window");
    for (int pass = 0; pass < 3; ++pass) {
      check(view->attached(parent, kPlatformTypeHWND) == kResultOk, "attach editor");
      for (float factor : {1.f, 1.25f, 1.5f, 2.f, 1.f}) {
        check(scaling->setContentScaleFactor(factor) == kResultOk, "content scaling");
        ViewRect size;
        view->getSize(&size);
        check(size.getWidth() == int(std::round(xs::NativeWidth * factor)) && size.getHeight() == int(std::round(xs::NativeHeight * factor)),
              "scaled view size");
      }
      auto child = GetWindow(parent, GW_CHILD);
      check(child != nullptr, "native editor window");
      SendMessageW(child, WM_PAINT, 0, 0);
      auto initial = controller->getParamNormalized(xs::hostId(0));
      int before = handler.begins;
      SendMessageW(child, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(39, 93));
      SendMessageW(child, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(39, 78));
      SendMessageW(child, WM_LBUTTONUP, 0, MAKELPARAM(39, 78));
      check(handler.begins == before + 1 && handler.ends == handler.begins && handler.edits > 0,
            "balanced host edit gesture");
      check(handler.lastID == xs::hostId(0) &&
                std::abs(handler.lastValue - std::min(1., std::round((initial + .1)*48)/48)) < 1.e-10,
            "knob drag reaches host");
      check(view->removed() == kResultOk, "remove editor");
      check(GetWindow(parent, GW_CHILD) == nullptr, "native editor cleanup");
    }
    { // MORPH: an editor snapshot edit marks the project dirty once; host state restores never do.
      DirtyHandler dirty; controller->setComponentHandler(&dirty);
      MemoryStream saved; check(component->getState(&saved) == kResultOk, "saved state");
      saved.seek(0, IBStream::kIBSeekSet, nullptr); check(controller->setComponentState(&saved) == kResultOk && dirty.dirty == 0, "setComponentState never marks dirty");
      saved.seek(0, IBStream::kIBSeekSet, nullptr); check(component->setState(&saved) == kResultOk && dirty.dirty == 0, "setState never marks dirty");
      check(view->attached(parent, kPlatformTypeHWND) == kResultOk, "attach editor (morph)"); check(scaling->setContentScaleFactor(1.f) == kResultOk, "native scale");
      auto child = GetWindow(parent, GW_CHILD); check(child != nullptr, "native editor window (morph)");
      auto click = [&](int x, int y) { SendMessageW(child, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y)); SendMessageW(child, WM_LBUTTONUP, 0, MAKELPARAM(x, y)); };
      click(447, 28);  // header chip: MORPH page
      click(231, 470); // B: EDIT B
      check(dirty.dirty == 0, "entering EDIT does not mark dirty");
      const int edits = dirty.edits;
      SendMessageW(child, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(39, 93));
      SendMessageW(child, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(39, 78));
      SendMessageW(child, WM_LBUTTONUP, 0, MAKELPARAM(39, 78));
      check(dirty.dirty == 1 && dirty.edits == edits, "snapshot edit marks dirty once and sends no host edit");
      click(433, 470); // DONE
      check(view->removed() == kResultOk, "remove editor (morph)");
      saved.seek(0, IBStream::kIBSeekSet, nullptr); check(controller->setComponentState(&saved) == kResultOk && dirty.dirty == 1, "project reload after edit stays clean");
      controller->setComponentHandler(nullptr);
      std::cout << "PASS morph dirty flag: snapshot edits only; setState/setComponentState never\n";
    }
    arp_browser_host::run(*factory,host,parent);
    DestroyWindow(parent);
    scaling->release();
    view->release();
    controller->setComponentHandler(nullptr);
    clockFallbackHostTest(component,processor,processorLink,controllerLink,setup.sampleRate);
    tailHostDiagnostic(component,processor,setup.sampleRate);
    controllerLink->disconnect(processorLink);processorLink->disconnect(controllerLink);controllerLink->release();processorLink->release();
    controller->terminate();
    controller->release();
    processor->release();
    component->terminate();
    component->release();
    factory->release();
    auto exit = reinterpret_cast<bool (*)()>(GetProcAddress(dll, "ExitDll"));
    if (exit)
      exit();
    FreeLibrary(dll);
    std::cout << "Passed: built VST3 state recall, controller recall, MIDI "
                 "offset, automation offsets, stereo, editor attach/detach, DPI, "
                 "host edit gestures, block sizes 17 and 512\n";
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}

