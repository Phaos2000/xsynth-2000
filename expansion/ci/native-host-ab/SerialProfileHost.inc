// GPL-2.0-or-later. Replaces main only in the generated diagnostic harness.
#include "SerialProfile.h"
namespace {
void profileScene(const Module& module, HostApplication& host, const Scene& scene,
                  HMODULE loaded, std::ostream& csv) {
    namespace sp = xs::serial_profile;
    auto begin = reinterpret_cast<void(*)(unsigned,unsigned,unsigned)>(GetProcAddress(loaded,"XsynthProfileBegin"));
    auto end = reinterpret_cast<void(*)(sp::Result*)>(GetProcAddress(loaded,"XsynthProfileEnd"));
    auto clockFloor = reinterpret_cast<uint64_t(*)()>(GetProcAddress(loaded,"XsynthProfileClockFloor"));
    require(begin && end && clockFloor, "audited diagnostic exports absent");
    auto count = reinterpret_cast<int(*)()>(GetProcAddress(loaded,"XsynthProfileStateCount"));
    const int expectedCount = count ? count() : xs::Count; // first audited diagnostic predates this export
    require(expectedCount == xs::Count || expectedCount == sharedCount, "unknown diagnostic component schema");
    auto state = sharedState(scene);
    const auto floor = clockFloor();
    uint64_t referenceHash = 0;
    for (unsigned index = 0; index < sp::names.size(); ++index) {
        const auto region = static_cast<sp::Region>(index);
        const unsigned stride = region == sp::Region::Callback ? 1 : 257;
        for (unsigned pass = 0; pass < 2; ++pass) {
            Runtime runtime(module);
            runtime.open(host, state, expectedCount);
            Input input(scene);
            for (int i = 0; i < warmBlocks; ++i) {
                input.prepare(runtime,i);
                require(runtime.processor->process(runtime.data) == kResultOk, "profile warmup failed");
            }
            uint64_t hash = UINT64_C(14695981039346656037);
            begin(index,stride,pass ? stride/2 : 0);
            for (int i = 0; i < timedBlocks; ++i) {
                input.prepare(runtime,warmBlocks+i);
                require(runtime.processor->process(runtime.data) == kResultOk, "profile callback failed");
                for (int j = 0; j < blockSize; ++j) {
                    for (const auto value : {runtime.left[j],runtime.right[j]}) {
                        require(std::isfinite(value), "nonfinite profile output");
                        hash ^= floatBits(value);
                        hash *= UINT64_C(1099511628211);
                    }
                }
            }
            sp::Result result;
            end(&result);
            if (index == 0 && pass == 0) referenceHash = hash;
            require(hash == referenceHash, "instrumented replays produced different PCM");
            if (region == sp::Region::Callback)
                require(result.calls == timedBlocks && result.samples == timedBlocks, "wrong DLL/thread for callback probes");
            const double sampledMean = result.samples ? double(result.elapsedNs)/result.samples : 0.;
            csv << scene.name << ',' << sp::names[index] << ',' << pass+1 << ',' << timedBlocks
                << ',' << stride << ',' << result.calls << ',' << result.samples << ',' << result.elapsedNs
                << ',' << floor << ',' << sampledMean << ',' << sampledMean*result.calls/timedBlocks
                << ',' << std::hex << hash << std::dec << '\n';
        }
    }
    csv.flush();
    require(bool(csv), "profile CSV write failed");
    std::cout << scene.name << " completed" << std::endl;
}
}
int main(int argc,char** argv) {
    try {
        require(argc == 3 || argc == 4, "usage: xsynth_native_host_ab INSTRUMENTED_DLL NEW_OUTPUT_DIR [EXACT_SCENE]");
        const char* workers = std::getenv("XSYNTH_WORKERS");
        require(workers && std::strcmp(workers,"0") == 0, "XSYNTH_WORKERS=0 required");
        require(std::fegetround()==FE_TONEAREST && (_mm_getcsr() & 0x6000)==0, "nearest rounding required");
        const auto dll = fs::canonical(argv[1]);
        const fs::path out = fs::absolute(argv[2]);
        fs::create_directories(out);
        require(!fs::exists(out/"regions.csv"), "regions.csv already exists");
        std::ofstream csv(out/"regions.csv");
        require(bool(csv), "profile CSV open failed");
        csv << std::setprecision(17) << "scene,region,pass,callbacks,stride,invocations,timed_samples,elapsed_ns,empty_pair_median_ns,mean_sample_ns,estimated_inclusive_ns_per_callback,pcm_float_word_fnv1a64\n";
        HostApplication host;
        auto module = loadModule(dll.string().c_str());
        HMODULE loaded = GetModuleHandleW(dll.c_str());
        require(loaded != nullptr, "instrumented module is not loaded at supplied DLL path");
        bool found = false;
        for (const auto& scene : scenes) {
            if (argc == 4 && std::strcmp(argv[3],scene.name) != 0) continue;
            profileScene(*module,host,scene,loaded,csv);
            found = true;
        }
        require(found, "scene not found");
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
