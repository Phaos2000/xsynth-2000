// SPDX-License-Identifier: GPL-2.0-or-later
#include "NativePackageHost.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/vstpresetfile.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace package_host;

namespace {
constexpr uint32 CutoffId = 0x1000 + 21;
const FUID ProcessorID(0x7923268C, 0x1C9D43DE, 0xAA65DAAC, 0x78C5232D);

template<typename T> Bytes state(T* object) {
    MemoryStream stream;
    check(object->getState(&stream) == kResultOk && stream.getSize() > 0, "getState");
    return {stream.getData(), stream.getData() + stream.getSize()};
}

void render(IComponent& component, IAudioProcessor& processor, const Run& run) {
    SpeakerArrangement stereo = SpeakerArr::kStereo;
    check(processor.setBusArrangements(nullptr, 0, &stereo, 1) == kResultOk, "stereo bus");
    ProcessSetup setup{kRealtime, kSample32, Block, Rate};
    check(processor.setupProcessing(setup) == kResultOk, "setupProcessing");
    check(component.activateBus(kAudio,kOutput,0,true) == kResultOk &&
          component.activateBus(kEvent,kInput,0,true) == kResultOk, "activate buses");
    check(component.setActive(true) == kResultOk && processor.setProcessing(true) == kResultOk, "start");
    std::array<float,Block> left{}, right{};
    float* channels[]{left.data(),right.data()};
    AudioBusBuffers bus{};
    bus.numChannels = 2;
    bus.channelBuffers32 = channels;
    EventList events(2);
    ProcessData data{};
    data.processMode = kRealtime;
    data.symbolicSampleSize = kSample32;
    data.numSamples = Block;
    data.numOutputs = 1;
    data.outputs = &bus;
    data.inputEvents = &events;
    Audio audio;
    for (int b = 0; b < Blocks; ++b) {
        if (b == 0 || b == Blocks/2) {
            Event event{};
            if (b == 0) {
                event.type = Event::kNoteOnEvent;
                event.noteOn.pitch = 60;
                event.noteOn.velocity = .8f;
                event.noteOn.noteId = 1;
            } else {
                event.type = Event::kNoteOffEvent;
                event.noteOff.pitch = 60;
                event.noteOff.noteId = 1;
            }
            check(events.addEvent(event) == kResultOk, "queue note");
        }
        left.fill(0); right.fill(0); bus.silenceFlags = 0;
        check(processor.process(data) == kResultOk, "process");
        audio.append(left.data(),right.data());
        events.clear();
    }
    check(processor.setProcessing(false) == kResultOk && component.setActive(false) == kResultOk, "stop");
    audio.finish(run, "vst3");
}
}

int main(int argc, char** argv) {
    try {
        Run run(argc,argv);
        HostApplication host;
        std::string error;
        auto module = VST3::Hosting::Module::create(run.bundle.string(), error);
        check(bool(module), "load package: " + error);
        auto& factory = module->getFactory();
        factory.setHostContext(&host);
        auto classes = factory.classInfos();
        auto effect = std::find_if(classes.begin(),classes.end(), [](const auto& cls) {
            return cls.category() == kVstAudioEffectClass &&
                   std::memcmp(cls.ID().data(),ProcessorID.toTUID(),sizeof(TUID)) == 0;
        });
        check(effect != classes.end(), "Xsynth 2000 class ID missing");
        auto component = factory.createInstance<IComponent>(effect->ID());
        check(component && component->initialize(&host) == kResultOk, "initialize component");
        TUID controllerId{};
        check(component->getControllerClassId(controllerId) == kResultOk, "controller class ID");
        auto controller = factory.createInstance<IEditController>(VST3::UID(controllerId));
        check(controller && controller->initialize(&host) == kResultOk, "initialize controller");
        auto before = state(component.get());
        if (run.capture) {
            size_t flag = protectionOffset(before);
            for (char value : {char(!before[flag]),before[flag]}) {
                auto initial = before;
                initial[flag] = value;
                MemoryStream input(initial.data(),initial.size());
                check(component->setState(&input) == kResultOk, "restore initial protection value");
                auto preset = owned(FileStream::open(run.preset.string().c_str(),"rb"));
                check(preset && PresetFile::loadPreset(preset,ProcessorID,component,controller), "load packaged .vstpreset");
                auto actual = state(component.get());
                check(actual != initial && actual[protectionOffset(actual)] == value, "factory preset sound or protection");
            }
            std::cout << "factory_preserves_protect=off,on\n";
        } else {
            auto sound = read(run.evidence/"vst3-component.bin");
            auto ui = read(run.evidence/"vst3-controller.bin");
            MemoryStream c(sound.data(),sound.size()), e(ui.data(),ui.size());
            check(component->setState(&c) == kResultOk, "restore component");
            check(c.seek(0,IBStream::kIBSeekSet,nullptr) == kResultOk &&
                  controller->setComponentState(&c) == kResultOk, "sync controller");
            check(controller->setState(&e) == kResultOk, "restore controller");
        }
        compareOrSave(run,"vst3-component.bin",state(component.get()));
        compareOrSave(run,"vst3-controller.bin",state(controller.get()));
        ParameterInfo info{};
        int found = 0;
        for (int32 i = 0; i < controller->getParameterCount(); ++i)
            if (controller->getParameterInfo(i,info) == kResultOk && info.id == CutoffId) ++found;
        check(found == 1, "host cutoff parameter unavailable");
        auto view = owned(controller->createView(ViewType::kEditor));
        std::cout << "host_parameters=" << controller->getParameterCount()
                  << " cutoff=" << controller->getParamNormalized(CutoffId)
                  << " custom_view=" << (view ? "offered" : "unavailable") << '\n';
        view = nullptr;
        IAudioProcessor* raw = nullptr;
        check(component->queryInterface(IAudioProcessor::iid.toTUID(),reinterpret_cast<void**>(&raw)) == kResultOk, "processor interface");
        auto processor = owned(raw);
        render(*component.get(),*processor.get(),run);
        processor = nullptr;
        check(controller->terminate() == kResultOk && component->terminate() == kResultOk, "terminate");
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL " << e.what() << '\n'; return 1;
    }
}
