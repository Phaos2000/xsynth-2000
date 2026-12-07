// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace package_host {
namespace fs = std::filesystem;
using Bytes = std::vector<char>;
constexpr int Block = 128;
constexpr int Blocks = 96;
constexpr double Rate = 48000.;

inline void check(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

struct Run {
    bool capture;
    fs::path bundle, preset, evidence;
    Run(int argc, char** argv) {
        check(argc == 5, "expected capture|recall BUNDLE FACTORY_PRESET EVIDENCE_DIRECTORY");
        std::string mode = argv[1];
        check(mode == "capture" || mode == "recall", "expected capture or recall");
        capture = mode == "capture";
        bundle = fs::canonical(argv[2]);
        preset = fs::canonical(argv[3]);
        evidence = fs::canonical(argv[4]);
        check(fs::is_directory(bundle) && fs::is_regular_file(preset) && fs::is_directory(evidence),
              "invalid bundle, preset or evidence directory");
        std::cout << mode << " native_pointer_bits=" << (8 * sizeof(void*))
                  << " bundle=" << bundle << " preset=" << preset << '\n';
    }
};

inline Bytes read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    check(bool(in), "open " + path.string());
    Bytes bytes{std::istreambuf_iterator<char>(in), {}};
    check(!in.bad() && !bytes.empty(), "read " + path.string());
    return bytes;
}
inline void write(const fs::path& path, const Bytes& data) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.close();
    check(bool(out), "write " + path.string());
}
inline void compareOrSave(const Run& run, const std::string& name, const Bytes& bytes) {
    auto path = run.evidence / name;
    if (run.capture) write(path, bytes);
    else check(read(path) == bytes, "fresh-instance mismatch in " + name);
}

// XSED7 host snapshots carry an optional-output-protection instance flag.
// Test both incoming values so the preservation check cannot pass through a
// loader that always resets this setting to its default.
inline size_t protectionOffset(const Bytes& bytes) {
    check(bytes.size() >= 32 && std::memcmp(bytes.data(),"XSED\7\0\0\0",8) == 0, "invalid XSED7 snapshot");
    size_t at = 32;
    while (bytes.size() - at >= 8) {
        const auto* p = reinterpret_cast<const unsigned char*>(bytes.data() + at);
        uint32_t size = uint32_t(p[4]) | (uint32_t(p[5])<<8) | (uint32_t(p[6])<<16) | (uint32_t(p[7])<<24);
        check(size <= bytes.size()-at-8, "invalid snapshot chunk");
        if (p[0] == 0xd0 && std::memcmp(p+1,"RTC",3) == 0) {
            check(size == 4 && p[8] == 1 && p[9] <= 1, "invalid protection flag");
            return at+9;
        }
        at += 8 + size;
        at += (4 - (at % 4)) % 4;
        check(at <= bytes.size(), "invalid snapshot padding");
    }
    throw std::runtime_error("state missing host protection setting");
}

class Audio {
    std::vector<float> samples;
    float peak[2]{};
public:
    void append(const float* left, const float* right) {
        check(left && right, "missing stereo channels");
        for (int i = 0; i < Block; ++i) {
            for (int ch = 0; ch < 2; ++ch) {
                float sample = ch == 0 ? left[i] : right[i];
                check(std::isfinite(sample), "non-finite output");
                peak[ch] = std::max(peak[ch], std::abs(sample));
                samples.push_back(sample);
            }
        }
    }
    void finish(const Run& run, const char* format) {
        check(samples.size() == 2u * Blocks * Block && peak[0] > 1.e-7f && peak[1] > 1.e-7f,
              "insufficient stereo playback");
        Bytes bytes(samples.size() * sizeof(float));
        std::memcpy(bytes.data(), samples.data(), bytes.size());
        compareOrSave(run, std::string(format) + "-stereo.f32", bytes);
        std::cout << "frames=" << samples.size()/2 << " left_peak=" << peak[0]
                  << " right_peak=" << peak[1] << " recall="
                  << (run.capture ? "reference" : "bit-identical") << '\n';
    }
};
}
