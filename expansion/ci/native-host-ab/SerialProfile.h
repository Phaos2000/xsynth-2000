// GPL-2.0-or-later. Private Windows diagnostic copy only.
#pragma once
#include <array>
#include <chrono>
#include <cstdint>
namespace xs::serial_profile {
enum class Region : unsigned {
    Callback, Voice, Oscillator, FilterA, FilterNetwork, FilterControl,
    FullControlUnrouted, FullControlRoutedOrTail, ShortControlUnrouted, Prepare,
    Lfo, ScalarFrame, FoldAdaa, FoldOversampled, Output, Count
};
inline constexpr std::array<const char*, static_cast<unsigned>(Region::Count)> names{
    "callback", "scalar_voice", "scalar_oscillator", "scalar_filter_a", "scalar_filter_network",
    "filter_control_a", "full_control_unrouted", "full_control_routed_or_tail",
    "short_control_unrouted", "prepare", "lfo", "scalar_frame", "fold_adaa",
    "fold_oversampled", "engine_output"
};
struct Result {
    uint64_t calls{}, samples{}, elapsedNs{};
};
struct State {
    Region region = Region::Count;
    unsigned stride{}, countdown{};
    Result result{};
};
inline thread_local State state;
using Clock = std::chrono::steady_clock;
inline uint64_t ns(Clock::duration duration) {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count());
}
// Exactly one region is enabled in any replay; overlapping inclusive spans from
// different replays must not be added. Thread-local state excludes other threads.
class Scope {
    bool sample = false;
    Clock::time_point start;
public:
    explicit Scope(Region region) {
        if (state.region != region) return;
        ++state.result.calls;
        if (state.countdown-- != 0) return;
        state.countdown = state.stride - 1;
        sample = true;
        start = Clock::now();
    }
    ~Scope() {
        if (!sample) return;
        const auto end = Clock::now();
        state.result.elapsedNs += ns(end - start);
        ++state.result.samples;
    }
};
}
