// SPDX-License-Identifier: GPL-2.0-or-later
#include "Core.h"
#include "ProductIdentity.h"
#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"

#include <windows.h>
#include <tlhelp32.h>
#include <immintrin.h>
#include <algorithm>
#include <array>
#include <cfenv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
#include <memory>
#endif
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace Steinberg;
using namespace Steinberg::Vst;
using Module = VST3::Hosting::Module;
using WallClock = std::chrono::steady_clock;
namespace fs = std::filesystem;

constexpr int sampleRate = 48000;
constexpr int blockSize = 128;
constexpr int warmBlocks = 64;
constexpr int timedBlocks = 512;
constexpr int pairs = 8;
constexpr int sharedCount = xs::LfoFeaturesEnd;
constexpr int cutoffParam = 21;
constexpr double tempo = 123.;
constexpr double foldTolerance = 1.e-7;
static_assert(sharedCount == 266 && xs::MatrixSlots == 12);
static_assert(sizeof(float) == sizeof(uint32_t) && std::numeric_limits<float>::is_iec559);

enum class Workload { Static, Matrix, LfoTargets, CutoffRamp, SineFold, FeedbackFold, Idle };
struct Scene {
    const char* name;
    int notes;
    int unison;
    Workload workload;
    double tolerance = 0.;
};
constexpr Scene scenes[] = {
    {"idle-16", 16, 1, Workload::Idle},
    {"poly-16", 16, 1, Workload::Static},
    {"poly-32", 32, 1, Workload::Static},
    {"unison-4x8", 4, 8, Workload::Static},
    {"matrix-12", 16, 1, Workload::Matrix},
    {"lfo-targets-12", 16, 1, Workload::LfoTargets},
    {"cutoff-ramp", 16, 1, Workload::CutoffRamp},
    {"sine-fold-adaa", 16, 1, Workload::SineFold, foldTolerance},
    {"feedback-fold-2x", 16, 1, Workload::FeedbackFold, foldTolerance},
};

void require(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}

void configureRoutes(xs::State& state, bool targetLfos) {
    constexpr int sources[] = {1, 2, 4, 5, 6, 8, 9, 10, 11, 12, 13, 5};
    constexpr int destinations[] = {0, 1, 3, 4, 6, 7, 8, 9, 11, 12, 13, 14};
    constexpr int lfoTargets[] = {10, 26, 27};
    state[31] = .4;
    state[30] = .56;
    state[xs::Pressure] = .3;
    for (int slot = 0; slot < xs::MatrixSlots; ++slot) {
        const int destination = targetLfos ? lfoTargets[(slot / 3) % 3] : destinations[slot];
        xs::writeSource([&](int id, double value) { state[id] = value; }, slot, sources[slot]);
        if (slot < 6) state[xs::ExpandedDestinationFirst + slot] = (destination + 1) / 41.;
        else state[xs::matrixId(slot, 1)] = destination / 41.;
        state[xs::matrixId(slot, 2)] = slot % 2 ? .39 : .655;
        if (targetLfos) state[xs::LfoTargetFirst + slot] = (1 + slot % 3) / 3.;
        require(xs::effectiveSource(state, slot) == sources[slot] &&
                xs::baseRouteDestination(state, slot) == destination &&
                (!targetLfos || xs::lfoGlobalDestination(xs::routeDestination(state, slot))),
                "matrix route was encoded incorrectly");
    }
    if (targetLfos) {
        for (int lfo = 1; lfo <= 3; ++lfo) state[xs::lfoParam(lfo, 1)] = .04;
    }
}

std::vector<uint8_t> sharedState(const Scene& scene) {
    auto state = xs::defaults();
    state[xs::VoiceMode] = 1.;
    state[xs::Voices] = scene.notes == 16 ? .8 : 1.;
    state[23] = .25;
    state[24] = .4;
    state[25] = .6;
    state[7] = .4;
    state[cutoffParam] = .34;
    state[22] = .18;
    if (scene.unison == 8) {
        state[xs::Unison] = 1.;
        state[xs::Detune] = .31;
        state[xs::Width] = .46;
    }
    if (scene.workload == Workload::Matrix || scene.workload == Workload::LfoTargets) {
        configureRoutes(state, scene.workload == Workload::LfoTargets);
    }
    if (scene.workload == Workload::SineFold || scene.workload == Workload::FeedbackFold) {
        const bool feedback = scene.workload == Workload::FeedbackFold;
        state[xs::DistLaw] = 1.;
        state[xs::DistQuality] = feedback ? 1. : .5;
        state[xs::DistMode] = feedback ? .6 : .2;
        state[xs::DistDrive] = .76;
        state[xs::DistMix] = .8;
    }
    const int members = scene.notes * scene.unison;
    require(xs::voiceCount(state) == members &&
            xs::UnisonCounts[xs::discrete(xs::Unison, state[xs::Unison])] == scene.unison,
            "unexpected configured voice count");

    // Exact common XSED7 schema: 266 normalized parameters, empty user map.
    using xs::documentState::chunk;
    using xs::documentState::put;
    constexpr int headerBytes = 32;
    std::vector<uint8_t> bytes{'X', 'S', 'E', 'D'};
    for (uint32_t word : {7, headerBytes, headerBytes + 16 + sharedCount * 8, sharedCount, 2, 0, 0}) {
        put(bytes, word);
    }
    std::vector<uint8_t> params;
    for (int id = 0; id < sharedCount; ++id) {
        uint64_t bits = 0;
        std::memcpy(&bits, &state[id], sizeof(bits));
        put(params, static_cast<uint32_t>(bits));
        put(params, static_cast<uint32_t>(bits >> 32));
    }
    chunk(bytes, "PARM", params);
    chunk(bytes, "UMAP", {});
    return bytes;
}

Module::Ptr loadModule(const char* path) {
    std::string error;
    auto module = Module::create(path, error);
    require(bool(module), std::string(path) + ": " + error);
    return module;
}

IPtr<IComponent> createComponent(const Module& module) {
    const auto& factory = module.getFactory();
    for (const auto& info : factory.classInfos()) {
        if (info.category() == kVstAudioEffectClass) return factory.createInstance<IComponent>(info.ID());
    }
    return {};
}

struct Runtime {
    IPtr<IComponent> component;
    IPtr<IAudioProcessor> processor;
    bool initialized = false;
    bool active = false;
    bool processing = false;
    std::array<float, blockSize> left{}, right{};
    float* channels[2] = {left.data(), right.data()};
    AudioBusBuffers bus{};
    ProcessContext context{};
    ProcessData data{};

    explicit Runtime(const Module& module) : component(createComponent(module)) {
        require(bool(component), "VST3 processor component unavailable");
        processor = U::cast<IAudioProcessor>(component);
        require(bool(processor), "IAudioProcessor unavailable");
    }

    ~Runtime() {
        if (processing) processor->setProcessing(false);
        if (active) component->setActive(false);
        if (initialized) component->terminate();
    }

    void open(HostApplication& host, std::vector<uint8_t>& state, int expectedParameterCount) {
        require(component->initialize(&host) == kResultOk, "component initialize failed");
        initialized = true;
        SpeakerArrangement stereo = SpeakerArr::kStereo;
        require(processor->setBusArrangements(nullptr, 0, &stereo, 1) == kResultOk,
                "stereo bus arrangement failed");
        require(component->activateBus(kAudio, kOutput, 0, true) == kResultOk &&
                component->activateBus(kEvent, kInput, 0, true) == kResultOk, "bus activation failed");
        ProcessSetup setup{kRealtime, kSample32, blockSize, sampleRate};
        require(processor->setupProcessing(setup) == kResultOk, "setupProcessing failed");
        MemoryStream stream(state.data(), state.size());
        require(component->setState(&stream) == kResultOk, "common XSED7 state rejected");
        MemoryStream readback;
        require(component->getState(&readback) == kResultOk && readback.getSize() >= TSize(40 + expectedParameterCount * 8),
                "VST3 state readback failed");
        const auto* header = reinterpret_cast<const uint8_t*>(readback.getData());
        require(std::memcmp(readback.getData(), "XSED\7\0\0\0", 8) == 0 &&
                std::memcmp(readback.getData() + 32, "PARM", 4) == 0 &&
                xs::documentState::u32(header + 16) == uint32_t(expectedParameterCount) &&
                xs::documentState::u32(header + 36) == uint32_t(expectedParameterCount * 8) &&
                std::memcmp(readback.getData() + 40, state.data() + 40, sharedCount * 8) == 0,
                "VST3 state readback differed in revision schema or common parameter bits");
        require(component->setActive(true) == kResultOk, "component activation failed");
        active = true;
        require(processor->setProcessing(true) == kResultOk, "setProcessing failed");
        processing = true;

        bus.numChannels = 2;
        bus.channelBuffers32 = channels;
        data.processMode = kRealtime;
        data.symbolicSampleSize = kSample32;
        data.numSamples = blockSize;
        data.numOutputs = 1;
        data.outputs = &bus;
        data.processContext = &context;
        context.state = ProcessContext::kPlaying | ProcessContext::kTempoValid |
                        ProcessContext::kProjectTimeMusicValid | ProcessContext::kBarPositionValid |
                        ProcessContext::kTimeSigValid | ProcessContext::kContTimeValid;
        context.sampleRate = sampleRate;
        context.tempo = tempo;
        context.timeSigNumerator = 4;
        context.timeSigDenominator = 4;
    }

    void prepare(int block, IEventList* notes, IParameterChanges* parameters) {
        context.projectTimeSamples = int64(block) * blockSize;
        context.continousTimeSamples = context.projectTimeSamples;
        context.projectTimeMusic = double(context.projectTimeSamples) * tempo / (60. * sampleRate);
        context.barPositionMusic = 4. * std::floor(context.projectTimeMusic / 4.);
        data.inputEvents = notes;
        data.inputParameterChanges = parameters;
        bus.silenceFlags = 0;
    }
};

struct Input {
    EventList notes{32};
    std::array<ParameterChanges, 32> edits;
    bool automate;

    explicit Input(const Scene& scene) : automate(scene.workload == Workload::CutoffRamp) {
        for (int note = 0; scene.workload != Workload::Idle && note < scene.notes; ++note) {
            Event event{};
            event.type = Event::kNoteOnEvent;
            event.noteOn.pitch = int16(48 + note);
            event.noteOn.noteId = note + 1;
            event.noteOn.velocity = float(.55 + .04 * (note % 8));
            require(notes.addEvent(event) == kResultOk, "could not add fixture note");
        }
        if (automate) {
            for (int block = 0; block < int(edits.size()); ++block) {
                int32 queueIndex = 0;
                auto* queue = edits[block].addParameterData(xs::hostId(cutoffParam), queueIndex);
                require(queue != nullptr, "cutoff automation queue unavailable");
                for (int offset : {0, blockSize - 1}) {
                    const int phase = block * blockSize + offset;
                    const double value = .12 + .70 * (2048 - std::abs(phase - 2048)) / 2048.;
                    int32 pointIndex = 0;
                    require(queue->addPoint(offset, value, pointIndex) == kResultOk, "cutoff point rejected");
                }
            }
        }
    }

    void prepare(Runtime& runtime, int block) {
        auto* automation = automate ? &edits[block % edits.size()] : nullptr;
        runtime.prepare(block, block == 0 ? &notes : nullptr, automation);
    }
};

uint64_t cpuTime100ns() {
    FILETIME created{}, exited{}, kernel{}, user{};
    require(GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user) != 0,
            "GetProcessTimes failed");
    auto ticks = [](const FILETIME& value) {
        return (uint64_t(value.dwHighDateTime) << 32) | value.dwLowDateTime;
    };
    return ticks(kernel) + ticks(user);
}

uint64_t cpuCycles() {
    ULONG64 cycles = 0;
    require(QueryProcessCycleTime(GetCurrentProcess(), &cycles) != 0, "QueryProcessCycleTime failed");
    return cycles;
}

#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
int processThreads(std::vector<DWORD>* ids = nullptr) {
#else
int processThreads() {
#endif
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    require(snapshot != INVALID_HANDLE_VALUE, "thread snapshot failed");
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    const DWORD pid = GetCurrentProcessId();
    int threads = 0;
    if (Thread32First(snapshot, &entry)) {
        do {
            if (entry.th32OwnerProcessID == pid) {
                ++threads;
#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
                if (ids) ids->push_back(entry.th32ThreadID);
#endif
            }
        } while (Thread32Next(snapshot, &entry));
    }
    CloseHandle(snapshot);
    require(threads > 0, "current process absent from thread snapshot");
    return threads;
}

using Pcm = std::vector<float>;

Pcm capture(const Module& module, HostApplication& host, const Scene& scene, Input& input,
            std::vector<uint8_t>& state, int expectedParameterCount) {
    Runtime runtime(module);
    runtime.open(host, state, expectedParameterCount);
    Pcm pcm;
    pcm.reserve(2 * (warmBlocks + timedBlocks) * blockSize);
    for (int block = 0; block < warmBlocks + timedBlocks; ++block) {
        input.prepare(runtime, block);
        require(runtime.processor->process(runtime.data) == kResultOk, "PCM replay callback failed");
        if (scene.workload == Workload::Idle) require((runtime.bus.silenceFlags & 3u) == 3u, "idle silence flag missing");
        for (int sample = 0; sample < blockSize; ++sample) {
            pcm.push_back(runtime.left[sample]);
            pcm.push_back(runtime.right[sample]);
        }
    }
    return pcm;
}

uint32_t floatBits(float value) {
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

bool comparePcm(const Scene& scene, const Pcm& baseline, const Pcm& candidate, std::ostream& csv) {
    require(baseline.size() == candidate.size(), "PCM length differs");
    bool pass = true;
    for (size_t channel = 0; channel < 2; ++channel) {
        size_t mismatches = 0;
        int64_t firstMismatch = -1;
        double maxError = 0., errorSquares = 0., basePeak = 0., candidatePeak = 0.;
        for (size_t i = channel; i < baseline.size(); i += 2) {
            const float base = baseline[i], next = candidate[i];
            require(std::isfinite(base) && std::isfinite(next), "nonfinite VST3 PCM");
            basePeak = std::max(basePeak, std::abs(double(base)));
            candidatePeak = std::max(candidatePeak, std::abs(double(next)));
            if (floatBits(base) != floatBits(next)) {
                if (firstMismatch == -1) firstMismatch = int64_t(i / 2);
                ++mismatches;
            }
            const double error = std::abs(double(next) - double(base));
            maxError = std::max(maxError, error);
            errorSquares += error * error;
        }
        if (scene.workload == Workload::Idle) require(basePeak == 0. && candidatePeak == 0., "idle output was not silent");
        else require(basePeak > 1.e-8 && candidatePeak > 1.e-8, "silent benchmark output channel");
        const bool channelPass = scene.tolerance == 0. ? mismatches == 0 : maxError <= scene.tolerance;
        pass &= channelPass;
        csv << scene.name << ',' << (channel == 0 ? "left" : "right") << ',' << baseline.size() / 2
            << ',' << mismatches << ',' << firstMismatch << ',' << maxError << ','
            << std::sqrt(errorSquares / (baseline.size() / 2)) << ',' << scene.tolerance << ','
            << basePeak << ',' << candidatePeak << ',' << channelPass << '\n';
    }
    if (scene.unison > 1) {
        auto isStereo = [](const Pcm& pcm) {
            for (size_t i = 0; i < pcm.size(); i += 2) {
                if (pcm[i] != pcm[i + 1]) return true;
            }
            return false;
        };
        require(isStereo(baseline) && isStereo(candidate), "unison scene did not yield distinct stereo channels");
    }
    return pass;
}

void writePcm(const fs::path& path, const Pcm& pcm) {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(pcm.data()), std::streamsize(pcm.size() * sizeof(float)));
    require(bool(file), "PCM write failed: " + path.string());
}

#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
struct ActivationThread {
    DWORD tid = 0;
    std::unique_ptr<void, decltype(&CloseHandle)> handle{nullptr, &CloseHandle};
    ULONG64 before = 0, after = 0;
    bool haveBefore = false, haveAfter = false;
};
struct CallbackTrace {
    LARGE_INTEGER qpcBegin{}, qpcEnd{};
    ULONG64 threadCycles = 0;
    bool qpcValid = false, cyclesValid = false;
};
#endif

struct Measurement {
#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
    std::array<CallbackTrace, timedBlocks> traces{};
    std::vector<ActivationThread> newThreads;
    LARGE_INTEGER qpcHz{};
    DWORD pid = 0, tid = 0;
    int expectedHelpers = 0;
#endif
    std::array<double, timedBlocks> callbackUs{};
    uint64_t process100ns = 0, processCycles = 0;
    int inactiveThreads = 0, activeThreads = 0;
};

Measurement timeScene(const Module& module, HostApplication& host, Input& input,
                      std::vector<uint8_t>& state, int expectedParameterCount, int expectedHelpers) {
    Runtime runtime(module);
    Measurement result;
#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
    std::vector<DWORD> inactive, active;
    result.inactiveThreads = processThreads(&inactive);
    runtime.open(host, state, expectedParameterCount);
    result.activeThreads = processThreads(&active);
    for (const auto id : active) {
        if (std::find(inactive.begin(), inactive.end(), id) != inactive.end()) continue;
        auto& entry = result.newThreads.emplace_back();
        entry.tid = id;
        entry.handle.reset(OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, id));
    }
#else
    result.inactiveThreads = processThreads();
    runtime.open(host, state, expectedParameterCount);
    result.activeThreads = processThreads();
#endif
    require(result.activeThreads >= result.inactiveThreads + expectedHelpers,
            "requested candidate helper was not observed during activation");
    for (int block = 0; block < warmBlocks; ++block) {
        input.prepare(runtime, block);
        require(runtime.processor->process(runtime.data) == kResultOk, "warm-up callback failed");
    }

#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
    result.pid = GetCurrentProcessId();
    result.tid = GetCurrentThreadId();
    result.expectedHelpers = expectedHelpers;
    if (!QueryPerformanceFrequency(&result.qpcHz)) result.qpcHz.QuadPart = 0;
    HANDLE thread = GetCurrentThread();
    for (auto& entry : result.newThreads) {
        entry.haveBefore = entry.handle && QueryThreadCycleTime(entry.handle.get(), &entry.before);
    }
#endif
    const auto cycleStart = cpuCycles();
    const auto timeStart = cpuTime100ns();
    bool ok = true;
#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
    // Keep formatting, disk I/O, and thread discovery outside the measured loop.
    // Thread cycles bracket the QPC interval. They are not elapsed CPU microseconds.
    for (int block = 0; block < timedBlocks; ++block) {
        input.prepare(runtime, warmBlocks + block);
        auto& trace = result.traces[block];
        ULONG64 before = 0, after = 0;
        const bool haveBefore = QueryThreadCycleTime(thread, &before) != 0;
        const auto fallbackStart = WallClock::now();
        const bool haveBegin = QueryPerformanceCounter(&trace.qpcBegin) != 0;
        const auto status = runtime.processor->process(runtime.data);
        const bool haveEnd = QueryPerformanceCounter(&trace.qpcEnd) != 0;
        const auto fallbackEnd = WallClock::now();
        const bool haveAfter = QueryThreadCycleTime(thread, &after) != 0;
        trace.qpcValid = haveBegin && haveEnd && result.qpcHz.QuadPart > 0 &&
                         trace.qpcEnd.QuadPart >= trace.qpcBegin.QuadPart;
        trace.cyclesValid = haveBefore && haveAfter && after >= before;
        if (trace.cyclesValid) trace.threadCycles = after - before;
        result.callbackUs[block] = trace.qpcValid
            ? (trace.qpcEnd.QuadPart - trace.qpcBegin.QuadPart) * 1.e6 / result.qpcHz.QuadPart
            : std::chrono::duration<double, std::micro>(fallbackEnd - fallbackStart).count();
        ok &= status == kResultOk;
    }
#else
    for (int block = 0; block < timedBlocks; ++block) {
        input.prepare(runtime, warmBlocks + block);
        const auto start = WallClock::now();
        const auto status = runtime.processor->process(runtime.data);
        result.callbackUs[block] = std::chrono::duration<double, std::micro>(WallClock::now() - start).count();
        ok &= status == kResultOk;
    }
#endif
    result.process100ns = cpuTime100ns() - timeStart;
    result.processCycles = cpuCycles() - cycleStart;
#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
    for (auto& entry : result.newThreads) {
        entry.haveAfter = entry.handle && QueryThreadCycleTime(entry.handle.get(), &entry.after);
    }
#endif
    require(ok, "timed callback failed");
    require(result.processCycles > 0, "process cycle counter did not advance");
    return result;
}

void reportTiming(const Scene& scene, int pair, int order, const char* version,
                  const Measurement& timing, std::ostream& trials, std::ostream& callbacks) {
    auto sorted = timing.callbackUs;
    std::sort(sorted.begin(), sorted.end());
    const double budgetUs = 1.e6 * blockSize / sampleRate;
    const auto overruns = std::count_if(sorted.begin(), sorted.end(), [=](double us) { return us > budgetUs; });
    const double medianUs = (sorted[sorted.size() / 2 - 1] + sorted[sorted.size() / 2]) / 2.;
    trials << scene.name << ',' << pair << ',' << order << ',' << version << ',' << scene.notes << ','
           << scene.unison << ',' << sampleRate << ',' << blockSize << ',' << warmBlocks << ',' << timedBlocks << ','
           << timing.process100ns << ',' << timing.processCycles << ','
           << std::accumulate(sorted.begin(), sorted.end(), 0.) / sorted.size() << ',' << medianUs << ','
           << sorted[(95 * sorted.size() + 99) / 100 - 1] << ',' << sorted.back() << ',' << overruns << ','
           << timing.inactiveThreads << ',' << timing.activeThreads << '\n';
    for (size_t i = 0; i < timing.callbackUs.size(); ++i) {
        callbacks << scene.name << ',' << pair << ',' << order << ',' << version << ',' << i << ','
                  << timing.callbackUs[i] << '\n';
    }
}
#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
void reportDiagnostics(const Scene& scene, int pair, int order, const char* version,
                       const Measurement& result, std::ostream& callbacks, std::ostream& threads) {
    for (size_t block = 0; block < result.traces.size(); ++block) {
        const auto& trace = result.traces[block];
        callbacks << scene.name << ',' << pair << ',' << order << ',' << version << ',' << block
                  << ',' << result.callbackUs[block] << ',' << result.expectedHelpers << ',' << result.pid
                  << ',' << result.tid << ',' << result.qpcHz.QuadPart << ',';
        if (trace.qpcValid) callbacks << trace.qpcBegin.QuadPart;
        callbacks << ',';
        if (trace.qpcValid) callbacks << trace.qpcEnd.QuadPart;
        callbacks << ',';
        if (trace.cyclesValid) callbacks << trace.threadCycles;
        callbacks << '\n';
    }
    for (const auto& entry : result.newThreads) {
        threads << scene.name << ',' << pair << ',' << order << ',' << version << ',' << result.expectedHelpers
                << ',' << result.pid << ',' << entry.tid << ',';
        if (entry.haveBefore && entry.haveAfter && entry.after >= entry.before) threads << entry.after - entry.before;
        threads << '\n';
    }
}
#endif
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 5, "usage: xsynth_native_host_ab BASELINE_DLL CANDIDATE_DLL OUTPUT_DIR CANDIDATE_HELPERS");
        const std::string helpers = argv[4];
        require(helpers == "0" || helpers == "1", "candidate helper count must be 0 or 1");
        const int candidateHelpers = helpers == "1" ? 1 : 0;
        const char* environmentHelpers = std::getenv("XSYNTH_WORKERS");
        require(environmentHelpers && helpers == environmentHelpers, "set XSYNTH_WORKERS before launching the host");
        require(std::fegetround() == FE_TONEAREST && (_mm_getcsr() & 0x6000) == 0,
                "nearest x87 and MXCSR rounding required");
        DWORD_PTR available = 0, system = 0;
        require(GetProcessAffinityMask(GetCurrentProcess(), &available, &system) != 0, "process affinity query failed");
        require(candidateHelpers == 0 || (available & (available - 1)) != 0,
                "one-helper mode requires affinity to at least two logical CPUs");
        std::cout << "runner priority_class=" << GetPriorityClass(GetCurrentProcess())
                  << " audio_thread_priority=" << GetThreadPriority(GetCurrentThread())
                  << " process_affinity=0x" << std::hex << available
                  << " system_affinity=0x" << system << " mxcsr=0x" << _mm_getcsr() << std::dec
                  << " baseline_helpers=0 candidate_helpers=" << candidateHelpers << '\n';
        std::cout << "baseline DLL=" << argv[1] << "\ncandidate DLL=" << argv[2] << '\n';

        const fs::path out = argv[3];
        fs::create_directories(out / "pcm");
        std::ofstream audio(out / "pcm.csv"), trials(out / "trials.csv"), callbacks(out / "callbacks.csv");
        require(audio && trials && callbacks, "could not open benchmark CSVs");
        audio << std::setprecision(17)
              << "scene,channel,frames,bit_mismatches,first_mismatch_frame,max_abs_error,rms_error,abs_tolerance,baseline_peak,candidate_peak,pass\n";
        trials << std::setprecision(17)
               << "scene,pair,order,version,note_ons,unison,sample_rate,block,warm_blocks,timed_blocks,process_cpu_100ns,process_cycles,mean_callback_us,median_callback_us,p95_callback_us,max_callback_us,overruns,threads_before_activation,threads_active\n";
        callbacks << std::setprecision(17) << "scene,pair,order,version,timed_block,callback_us\n";
#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
        std::ofstream diagnostics(out / "diagnostics.csv"), threads(out / "activation-threads.csv");
        require(diagnostics && threads, "could not open diagnostic CSVs");
        diagnostics << std::setprecision(17)
                    << "scene,pair,order,version,timed_block,callback_us,helpers,pid,tid,qpc_frequency,qpc_start,qpc_end,thread_cycles\n";
        threads << "scene,pair,order,version,helpers,pid,new_tid,thread_cycles\n";
        std::cout << "Instrumented diagnostic timing; unavailable QPC or cycle samples are blank.\n";
#endif
        HostApplication host;
        const std::array<Module::Ptr, 2> modules{loadModule(argv[1]), loadModule(argv[2])};
        constexpr const char* versions[] = {"baseline", "candidate"};
        bool allPcmPassed = true;
        for (const auto& scene : scenes) {
#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
            if (std::strcmp(scene.name, "poly-32") && std::strcmp(scene.name, "unison-4x8")) continue;
#endif
            auto state = sharedState(scene);
            Input input(scene);
            const auto baseline = capture(*modules[0], host, scene, input, state, sharedCount);
            const auto candidate = capture(*modules[1], host, scene, input, state, xs::Count);
            const bool pcmPassed = comparePcm(scene, baseline, candidate, audio);
            allPcmPassed &= pcmPassed;
            writePcm(out / "pcm" / (std::string(scene.name) + "-baseline.f32le"), baseline);
            writePcm(out / "pcm" / (std::string(scene.name) + "-candidate.f32le"), candidate);
            for (int pair = 0; pair < pairs; ++pair) {
                for (int order = 0; order < 2; ++order) {
                    const int version = (pair + order) % 2;
                    const auto timing = timeScene(*modules[version], host, input, state,
                                                  version == 0 ? sharedCount : xs::Count,
                                                  version == 0 ? 0 : candidateHelpers);
                    reportTiming(scene, pair + 1, order + 1, versions[version], timing, trials, callbacks);
#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
                    reportDiagnostics(scene, pair + 1, order + 1, versions[version], timing, diagnostics, threads);
#endif
                }
            }
#ifdef XSYNTH_CALLBACK_DIAGNOSTICS
            diagnostics.flush();
            threads.flush();
            require(diagnostics && threads, "diagnostic CSV write failed");
#endif
            audio.flush();
            trials.flush();
            callbacks.flush();
            require(audio && trials && callbacks, "CSV write failed");
            std::cout << scene.name << " stereo PCM gate=" << (pcmPassed ? "PASS" : "FAIL")
                      << ", timing pairs=" << pairs << std::endl;
        }
        return allPcmPassed ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
