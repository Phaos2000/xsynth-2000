"""Inject serial-region probes and replace main only in a disposable Windows diagnostic checkout.

For production a4d9301, use --production and compile only that checkout's DLL.
The diagnostic host is always built from an instrumented audited checkout and reads
an exported schema count to apply the right VST3 round-trip contract to either DLL.
The baseline is the audited 146efe0 engine. Run with --check on the source checkout
to validate anchors. Run without --check on a separate full checkout, then use the
native A/B workflow's existing build commands for plugin and host, passing the
diagnostic checkout to the host's XSYNTH_CANDIDATE_SOURCE. Launch with workers=0
and actual instrumented module file, new output directory, and optionally one scene.

Separate, identically warmed replays isolate one inclusive region each. The first
pass starts at visit 1 and the second 128 visits later (prime stride 257). A full
callback is timed every visit. Treat zero samples as unmeasured. For short functions
compare the measured clock floor and consistency across phases. Calls and elapsed
time include compiler layout changes, probe branches, preemption and counter reads.
Nested regions overlap. The rates are estimates; use the clean A/B for latency and CPU.
"""
import argparse
import hashlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
EXPORTS = r'''
// Private serial diagnostic ABI. All three calls run on the host processing thread.
extern "C" __declspec(dllexport) int XsynthProfileStateCount() { return xs::Count; }
extern "C" __declspec(dllexport) void XsynthProfileBegin(unsigned region, unsigned stride, unsigned phase) {
    xs::serial_profile::state = {};
    xs::serial_profile::state.stride = stride;
    xs::serial_profile::state.countdown = phase;
    xs::serial_profile::state.region = static_cast<xs::serial_profile::Region>(region);
}
extern "C" __declspec(dllexport) void XsynthProfileEnd(xs::serial_profile::Result* output) {
    *output = xs::serial_profile::state.result;
    xs::serial_profile::state.region = xs::serial_profile::Region::Count;
}
extern "C" __declspec(dllexport) uint64_t XsynthProfileClockFloor() {
    std::array<uint64_t,257> times{};
    for (auto& t : times) {
        const auto begin = xs::serial_profile::Clock::now();
        t = xs::serial_profile::ns(xs::serial_profile::Clock::now() - begin);
    }
    std::sort(times.begin(),times.end());
    return times[times.size()/2];
}
'''


def insert_once(source, anchor, addition, *, before=False):
    if source.count(anchor) != 1:
        raise ValueError(f"Expected exactly one source anchor: {anchor!r}. Check the selected revision.")
    return source.replace(anchor, addition + anchor if before else anchor + addition)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkout", type=Path)
    parser.add_argument("--check", action="store_true", help="validate the complete plan without writing files")
    parser.add_argument("--production", action="store_true", help="instrument the production DLL only; use the audited diagnostic host for both DLLs")
    args = parser.parse_args()
    root = args.checkout.resolve()
    if not args.check and root in HERE.parents:
        parser.error("Use a separate checkout for the instrumented build, or --check for read-only validation.")
    port = root / "expansion" / "port"
    host = root / "expansion" / "ci" / "native-host-ab" / "NativeHostAB.cpp"
    engine = port / "ExpandedEngine.h"
    distortion = port / "Distortion.h"
    network = port / "DualVcf.h"
    plugin = port / "Plugin.cpp"
    header = port / "SerialProfile.h"
    if header.exists():
        parser.error(f"Diagnostic header exists: {header}. Use a fresh checkout.")
    changes = {p: p.read_text(encoding="utf-8") for p in (engine, distortion, network, plugin)}
    if not args.production:
        changes[host] = host.read_text(encoding="utf-8")
    changes[header] = (HERE / "SerialProfile.h").read_text(encoding="utf-8")
    changes[distortion] = insert_once(changes[distortion], "#pragma once", '\n#include "SerialProfile.h"')
    probes = [
        (plugin, "tresult PLUGIN_API process(ProcessData &data) override {", "Callback"),
        (engine, "void prepare() {", "Prepare"),
        (engine, "float nextScalar() {", "ScalarFrame"),
        (engine, "float finishOutput() {", "Output"),
        (engine, "float lfo(int index=0) {", "Lfo"),
        (engine, "template<bool Sharing> float renderVoicePath(Voice &v,Voice*common){", "Voice"),
        (engine, "float oscillator(Voice &v,int o,float hz,float phaseMod,float shape,bool &wrapped,int path=0,bool silent=false,const Voice*noteState=nullptr) {", "Oscillator"),
        (engine, "void updateFilterControl(Voice&v,float lfoSample,const float*destinations,float envSource1,float envSource2){", "FilterControl"),
        (engine, "float filter(Voice &v,float input,const Voice*shared=nullptr) {", "FilterA"),
        (engine, "if(routeCount==0&&v.controlDestinations==0&&v.control&&!v.firstSample&&v.choicesGeneration==choicesGeneration){", "ShortControlUnrouted"),
        (network, "float networkSample(Voice&v,float input,const Voice*shared=nullptr){", "FilterNetwork"),
        (distortion, "inline double adaaValue(double x,double x0,const Configuration&p){", "FoldAdaa"),
        (distortion, "inline double oversampled(double x,const Configuration&p,History&s){", "FoldOversampled"),
    ]
    for path, anchor, name in probes:
        if args.production and name == "FilterControl":
            anchor = anchor.replace("const float*destinations", "const std::array<float,DestinationCount>&destinations")
        changes[path] = insert_once(changes[path], anchor,
            f"\n    ::xs::serial_profile::Scope profileScope(::xs::serial_profile::Region::{name});")
    anchor = ("std::array<float,DestinationCount> destinations{},continuous{};" if args.production
              else "std::array<float,2*DestinationCount> destinations{};")
    changes[engine] = insert_once(changes[engine], anchor, """
    ::xs::serial_profile::Scope fullControlScope(routeCount == 0 && v.controlDestinations == 0
        ? ::xs::serial_profile::Region::FullControlUnrouted
        : ::xs::serial_profile::Region::FullControlRoutedOrTail);
    """, before=True)
    changes[plugin] += EXPORTS
    if not args.production:
        main_anchor = "int main(int argc, char** argv) {"
        if changes[host].count(main_anchor) != 1:
            raise ValueError("Unique benchmark main not found")
        changes[host] = changes[host].split(main_anchor)[0] + (HERE / "SerialProfileHost.inc").read_text(encoding="utf-8")
    for path, source in changes.items():
        data = source.encode("utf-8")
        if not args.check:
            path.write_bytes(data)
        print(f"{path}  {hashlib.sha256(data).hexdigest()}")


if __name__ == "__main__":
    main()
