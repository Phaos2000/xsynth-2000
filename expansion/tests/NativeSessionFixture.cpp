// SPDX-License-Identifier: GPL-2.0-or-later
// A synthetic session for the native package hosts. No factory assets are used.
#include "Core.h"
#include "Morph.h"
#include "ArpState.h"
#include "PresetDocument.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace xs;
constexpr int UserSlot = 5; // USER 6 on the panel
constexpr int PatternSlot = 2; // slot C
constexpr int FrameLength = 64;
constexpr int Frames = 3;
constexpr int Cutoff = 21;
using Bytes = std::vector<uint8_t>;

void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct Fixture {
    State state = defaults();
    table::Document assets;
    Fixture() {
        // Three different periodic shapes, exactly representable on all architectures.
        std::vector<float> samples;
        for (int frame = 0; frame < Frames; ++frame) {
            for (int i = 0; i < FrameLength; ++i) {
                int triangle = 16 - std::abs(i - 32);
                int square = (i < 32) ? 12 : -12;
                int saw = i - 32;
                samples.push_back((frame == 0 ? triangle : frame == 1 ? square : saw) / 64.f);
            }
        }
        assets.slots[UserSlot] = table::prepareUser(std::move(samples), FrameLength, Frames,
            "Native Session Table", 48000, 0, {0.f, .25f, 1.f});
        state[7] = 0.; // oscillator A only
        state[oscParam(0,0)] = 1.; // USER
        state[oscParam(0,2)] = UserSlot / double(table::UserSlots-1);
        state[oscParam(0,3)] = .25;
        state[oscParam(0,4)] = .5; // linear sampling
        state[oscParam(0,5)] = 0.; // STEP frame selection
        state[23] = .65;
        state[Cutoff] = .44;

        auto pattern = std::make_shared<arp::Patch>();
        pattern->keepSettings = true;
        auto& slot = pattern->slots[PatternSlot];
        slot.length = 4;
        slot.steps[0].note = 7;
        slot.steps[1].on = false;
        slot.steps[2].note = -5;
        slot.steps[2].vel = 72;
        slot.steps[3].ratch = 2;
        assets.arp = pattern;
        require(assets.arpNames[PatternSlot].set("Synthetic Four"), "slot label rejected");
        state[ArpState] = .5; // ON
        state[ArpSlot] = PatternSlot / 3.;
        state[ArpRate] = 1.; // fastest named division, audible within the host test
        state[ArpRestart] = 0.; // key restart
        auto morph = std::make_shared<morph::Set>();
        require(morph->overlays[0].put(Cutoff, .83), "MORPH destination rejected");
        assets.morph = morph;
        state[MorphSource] = 0.;
        state[MorphPosition] = .75;
        state[MorphGlide] = 0.;

        presets::Meta meta;
        meta.name = "Native Session Fixture";
        meta.author = "Xsynth test suite";
        meta.id = "00000000-0000-4000-8000-000000000010";
        meta.category = presets::Category::SequenceArp;
        presets::setMeta(assets,meta);
    }
};

void verify(const Bytes& bytes, const Fixture& expected) {
    State state;
    table::Document actual;
    require(decodeDocument(bytes.data(),bytes.size(),state,actual), "XSED7 decode failed");
    require(state == expected.state, "PARM mismatch (oscillator, ARP slot or MORPH controls)");
    for (size_t i = 0; i < table::UserSlots; ++i)
        require(bool(actual.slots[i]) == (i == UserSlot), "UMAP slot identity mismatch");
    const auto& got = *actual.slots[UserSlot];
    const auto& want = *expected.assets.slots[UserSlot];
    require(got.name == want.name && got.sourceRate == want.sourceRate &&
            got.transforms == want.transforms, "UTBL metadata mismatch");
    const auto& wave = got.playback;
    require(wave.length == FrameLength && wave.frames == Frames &&
            wave.positions == want.playback.positions && wave.pcm == want.playback.pcm,
            "UTBL frame map or canonical PCM mismatch");
    require(actual.arp && arp::state::encode(*actual.arp) == arp::state::encode(*expected.assets.arp),
            "ARPS changed");
    require(actual.arpNames[PatternSlot].text() == expected.assets.arpNames[PatternSlot].text(),
            "ARPN changed");
    require(actual.morph && morph::encode(*actual.morph) == morph::encode(*expected.assets.morph),
            "MRPH changed");
    require(actual.meta && *actual.meta == *expected.assets.meta, "META changed");
    std::cout << "Verified PARM, USER 6 (64 samples x 3 frames), ARP C, ARPN, MRPH and META\n";
}
}

int main(int argc, char** argv) {
    try {
        require(argc == 3, "usage: native_session_fixture generate|verify PATH");
        const Fixture expected;
        const std::string command = argv[1];
        if (command == "generate") {
            Bytes data = xs::encodeDocument(expected.state,expected.assets);
            verify(data,expected);
            std::ofstream out(argv[2],std::ios::binary);
            out.write(reinterpret_cast<const char*>(data.data()),data.size());
            out.close();
            require(bool(out), "cannot write fixture");
        } else {
            require(command == "verify", "unknown command");
            std::ifstream in(argv[2],std::ios::binary);
            require(bool(in), "cannot open saved processor state");
            Bytes bytes{std::istreambuf_iterator<char>(in), {}};
            require(!in.bad(), "cannot read saved processor state");
            verify(bytes,expected);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
