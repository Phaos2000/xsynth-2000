// GPL-2.0-or-later. The MUTATE sheet against the real engine: sheet settings -> GenerateSpec
// (toSpec), generate() on the offline render, the result into the controller's tiles.
#include "MutateController.h"
#include "MutateGuard.h"
#include "MutateMorphTarget.h"
#include "NewInstanceDefaults.h"
#include "PresetDocument.h"
#include "PresetFactory.h"
#include <cctype>
#include <cmath>
#include <iostream>
using namespace xs; namespace mc = xs::presets::mutatectl; namespace ms = xs::presets::mutatesheet;
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }
int main() {
  static_assert(int(mutate::Mode::Random) == int(ms::Mode::Random) && int(mutate::Strict::High) == 2, "sheet enums follow the engine");
  for (int i = 0; i < ms::LockCount; ++i) check(std::string(ms::LockNames[i]) == mutate::SectionNames[i], "LOCK chips = mutate::Section order");
  for (double d : {0., .1, .149, .15, .3, .399, .4, .9}) {
    mutate::Candidate c; c.distance = d; std::string w = c.label(); for (auto &ch : w) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    check(std::string(ms::distanceWord(d)) == w, "distance words = Candidate::label()");
  }
  auto init = newInstanceState(); init[24] = 1; init[21] = .6;
  mc::Session<State> s; s.begin(init, "INIT SAW");
  s.sheet.strength = 40; s.sheet.setSeed(7); s.sheet.locks = 1u << mutate::Vcf;
  auto rq = s.start(); rq.count = 3; rq.maxTries = 12; rq.seconds = 20;
  mutate::GenerateSpec g; mc::toSpec(rq, g);
  check(g.count == 3 && g.options.seed == 7 && g.options.strength == .4 && g.guard.strict == mutate::Strict::Mid && !g.guard.tooFar && g.render.note == 48, "spec from the sheet");
  table::Document users; auto r = mutate::generate(init, users, g);
  s.accept(r);
  check(!r.kept.empty() && int(s.sheet.tiles.size()) == int(r.kept.size()) && s.sheet.generations == 1, "real candidates become tiles");
  check(s.sheet.kept == int(r.kept.size()) && s.sheet.tried == r.tried && s.sheet.rejected[4] == r.rejected[mutate::Harsh] && s.sheet.rejected[0] == r.rejected[mutate::Silent], "RESULT readout and GUARD counts");
  static_assert(mutate::Silent == 1 && mutate::TooFar == 7, "GUARD chips 0..6 = Reject 1..7");
  bool envelopes = true; for (auto &t : s.sheet.tiles) for (float v : t.thumb) envelopes = envelopes && v >= 0 && v <= 1 && std::isfinite(v);
  check(envelopes, "thumbnails are 0..1 level envelopes");
  for (int i = 0; i < int(r.kept.size()); ++i) { auto *p = s.candidate(i); check(p && (*p)[21] == init[21], "VCF lock holds"); }
  check(s.sheet.seed == 7 + uint64_t(r.tried), "seed moves on");
  // Two different USER tables in the same numeric slot: a RANDOM seed owns
  // its own table, and the BREED algorithm's fixed structural selectors own A's.
  {
    auto origin = init;
    origin[oscParam(0, 0)] = 1; origin[oscParam(0, 2)] = 4. / 15;
    origin[oscParam(1, 0)] = 1; origin[oscParam(1, 2)] = 4. / 15;
    std::vector<float> pcmA(256), pcmB(256);
    for (size_t i = 0; i < pcmA.size(); ++i) {
      const double phase = 6.283185307179586 * i / pcmA.size();
      pcmA[i] = float(.7 * std::sin(phase));
      pcmB[i] = float(.7 * std::sin(3 * phase));
    }
    table::Document a, b;
    a.slots[4] = table::prepareUser(pcmA, 256, 1, "Test A");
    b.slots[4] = table::prepareUser(pcmB, 256, 1, "Test B");
    // Unreferenced assets remain part of a seed document too.
    b.slots[7] = a.slots[4];
    presets::Meta meta; meta.name = "Synthetic USER seed"; meta.category = presets::Category::Lead;
    meta.id = "00000000-0000-4000-8000-000000000003";
    auto bank = presets::buildBank({presets::encodePreset(origin, b, meta)});
    auto slices = presets::parseBank(bank.data(), bank.size());
    auto *seed = presets::randomFactorySeed(slices, "Lead", 7); mutate::Patch selected;
    check(seed && decodeDocument(seed->data, seed->size, selected.state, selected.doc), "RANDOM selects and decodes a real seed document");
    mutate::GenerateSpec assetSpec; assetSpec.mode = mutate::Mode::Random; assetSpec.count = assetSpec.maxTries = 1; assetSpec.seconds = 20;
    assetSpec.options.locks = (1u << mutate::SectionCount) - 1u;
    assetSpec.guard.silent = assetSpec.guard.clipping = assetSpec.guard.dc = assetSpec.guard.noise = assetSpec.guard.harsh = assetSpec.guard.tooClose = assetSpec.guard.tooFar = false;
    assetSpec.render.hold = .3; assetSpec.render.tail = .2;
    auto expected = mutate::render(origin, b, assetSpec.render);
    auto wrong = mutate::render(origin, a, assetSpec.render);
    check(!expected.empty() && !wrong.empty() && expected != wrong, "real USER audio differs with another document's same slot");
    auto random = mutate::generate(selected.state, selected.doc, assetSpec);
    check(random.kept.size() == 1, "RANDOM keeps synthetic candidate");
    mc::Session<mutate::Patch> session; session.begin({origin, a}, "Source");
    auto capture = [](const mutate::Candidate &candidate) -> mutate::Patch { return candidate; };
    session.accept(random, capture);
    if (auto *candidate = session.audition(0)) {
      check(candidate->state == origin && candidate->doc.slots[4] && candidate->doc.slots[4]->playback.pcm == pcmB &&
            candidate->doc.slots[7], "RANDOM audition uses the selected seed's own full table map");
      check(mutate::render(candidate->state, candidate->doc, assetSpec.render) == expected &&
            random.kept[0].thumb == mutate::thumbnail(expected), "RANDOM guard render and audition use identical real USER audio");
      auto bytes = presets::encodePreset(candidate->state, candidate->doc, meta);
      mutate::Patch loaded;
      check(decodeDocument(bytes.data(), bytes.size(), loaded.state, loaded.doc) &&
            mutate::render(loaded.state, loaded.doc, assetSpec.render) == expected && loaded.doc.slots[7], "RANDOM KEEP SAVE/reload preserves both USER slots and exact rendered audio");
    } else check(false, "RANDOM audition candidate present");
    check(session.origin().state == origin && session.origin().doc.slots[4] == a.slots[4] &&
          mutate::render(session.origin().state, session.origin().doc, assetSpec.render) == wrong, "CANCEL origin retains exact original USER audio");
    // A second generation may use a different document. UNDO must restore the
    // old generation's map, not whatever seed was used most recently.
    auto second = mutate::generate(origin, a, assetSpec); session.accept(second, capture);
    check(session.undo() && session.candidate(0) && session.candidate(0)->doc.slots[4]->playback.pcm == pcmB, "UNDO restores previous generation's assets");
    // MORPH B cannot substitute a different waveform in the same numeric
    // slot, but can reuse identical audio under another slot/name.
    using BC = mutate::BConflict;
    mutate::Patch original{origin, a};
    mutate::Patch different{origin, b};
    check(mutate::morphBTransfer(original, different).conflict == BC::UserTable, "same USER slot, different PCM must not transfer into B");
    mutate::Patch match{origin, b};
    for (int osc = 0; osc < 2; ++osc) match.state[oscParam(osc, 2)] = 7. / 15;
    match.doc.slots[7] = table::prepareUser(pcmA, 256, 1, "Same audio, other slot and name");
    match.state[21] = .3;
    auto compatible = mutate::morphBTransfer(original, match);
    check(compatible.conflict == BC::None && compatible.kept.doc.slots[4] == a.slots[4] &&
          compatible.kept.state[oscParam(0, 2)] == origin[oscParam(0, 2)] &&
          compatible.kept.doc.morph && compatible.kept.doc.morph->overlays[0].find(21) >= 0 &&
          !compatible.audition.doc.morph, "compatible B uses original source, no slot copy, new scalar overlay");
    check(mutate::render(compatible.audition.state, compatible.audition.doc, assetSpec.render) ==
          mutate::render(match.state, match.doc, assetSpec.render), "compatible flattened B preview renders exact desired audio");
    // Drive the stored two-point morph to B through the performance scheduler.
    auto endpoint = compatible.kept.state; endpoint[MorphPosition] = 1;
    auto endpointAudio = mutate::render(endpoint, compatible.kept.doc, assetSpec.render);
    auto previewAudio = mutate::render(compatible.audition.state, compatible.audition.doc, assetSpec.render);
    check(!endpointAudio.empty() && endpointAudio == previewAudio, "saved B rendered by real runtime equals flattened audition audio");
    auto adaptiveA = original, adaptiveB = original;
    std::vector<float> adaptivePCM; for (int frame = 0; frame < 3; ++frame) adaptivePCM.insert(adaptivePCM.end(), pcmA.begin(), pcmA.end());
    adaptiveA.doc.slots[4] = table::prepareUser(adaptivePCM, 256, 3, "Adaptive A", 0, 0, {0.f, .3f, 1.f});
    adaptiveB.doc.slots[4] = table::prepareUser(adaptivePCM, 256, 3, "Adaptive B", 0, 0, {0.f, .7f, 1.f});
    check(mutate::morphBTransfer(adaptiveA, adaptiveB).conflict == BC::UserTable, "same PCM but different adaptive positions not interchangeable");
    auto wrongRoute = match; wrongRoute.doc.matrixTargets[0] = LfoModifierDestinationFirst;
    check(mutate::morphBTransfer(original, wrongRoute).conflict == BC::None, "inactive LFMX does not prohibit compatible B");
    auto routeA = original; routeA.state[matrixId(0)] = .1;
    wrongRoute.state[matrixId(0)] = .1; wrongRoute.state[matrixId(0,2)] = .8;
    check(mutate::morphBTransfer(routeA, wrongRoute).conflict == BC::Routing, "active LFMX routing at B cannot be transferred");
    {
      auto rate = original;
      rate.state[ArpState] = .5;
      rate.state[matrixId(0)] = .2; // EG1 is per voice; ARP timing cannot consume it.
      rate.state[matrixId(0, 2)] = .75;
      rate.doc.matrixTargets[0] = ArpRateDestination;
      auto swing = rate;
      swing.doc.matrixTargets[0] = ArpSwingDestination;
      swing.state[21] = .3;
      auto transfer = mutate::morphBTransfer(rate, swing);
      check(transfer.conflict == BC::None, "two disabled ARP timing routes permit a scalar MORPH B");
      if (transfer.conflict == BC::None) {
        auto preview = mutate::render(transfer.audition.state, transfer.audition.doc, assetSpec.render);
        check(!preview.empty() && preview == mutate::render(swing.state, swing.doc, assetSpec.render),
              "inactive route comparison preserves the candidate audio");
      }
      rate.state[matrixId(0)] = swing.state[matrixId(0)] = 1.; // Constant is allowed by both targets.
      check(mutate::morphBTransfer(rate, swing).conflict == BC::Routing,
            "active Rate and Swing routes still require distinct patches");
    }
    auto fixedVoice = match; fixedVoice.state[VoiceMode] = 1;
    check(mutate::morphBTransfer(original, fixedVoice).conflict == BC::Structure, "voice structure not transferable");
    auto wave = match; wave.state[oscParam(0,0)] = 0;
    check(mutate::morphBTransfer(original, wave).conflict == BC::OscSource, "active source mismatch prohibited");
    auto plainA = original; plainA.state[oscParam(0,0)] = plainA.state[oscParam(1,0)] = 0;
    auto plainB = plainA; plainB.state[oscParam(0,1)] = 1; plainB.state[oscParam(1,2)] = 1;
    check(mutate::morphBTransfer(plainA, plainB).conflict == BC::None, "dormant ROM and USER selectors do not prohibit B");
    mutate::Patch legacyA{defaults(), {}}; auto legacyB = legacyA;
    legacyB.state[21] = .3;
    check(mutate::bEngine(legacyA)->usingLegacy() && mutate::morphBTransfer(legacyA, legacyB).conflict == BC::None,
          "compatible scalar B uses the legacy engine");
    legacyB.state[matrixId(0, 1)] = 1;
    check(!mutate::bEngine(legacyB)->usingLegacy() && mutate::morphBTransfer(legacyA, legacyB).conflict == BC::EngineEffect,
          "dormant route may still change the engine path and must not be accepted");
    auto discreteB = match; discreteB.state[FilterType] = origin[FilterType] == 0 ? 1 : 0;
    auto holdA = original; holdA.state[MorphSwitch] = 0;
    check(mutate::morphBTransfer(holdA, discreteB).conflict == BC::DiscretePolicy, "HOLD A blocks incompatible discrete change");
    holdA.state[MorphSwitch] = .5;
    auto switched = mutate::morphBTransfer(holdA, discreteB);
    check(switched.conflict == BC::None && switched.kept.state[MorphSwitch] == .5 &&
          switched.audition.state[FilterType] == discreteB.state[FilterType], "AT 50% makes same discrete change representable without changing policy");
    auto notePolicy = original; notePolicy.state[MorphSwitch] = 1; notePolicy.state[MorphSnapshots] = 2. / 3;
    notePolicy.state[MorphCurve] = 1. / 3; // exponential at a three-segment B
    const auto nonlinear = mutate::morphBTransfer(notePolicy, discreteB);
    check(nonlinear.conflict == BC::None && nonlinear.audition.state[FilterType] == discreteB.state[FilterType],
          "AT NOTE-ON exact B audition reaches the stored nonlinear intermediate snapshot");
    if (nonlinear.conflict == BC::None) {
      auto playing = nonlinear.kept;
      playing.state[MorphPosition] = 1. / 3;
      playing.state[MorphGlide] = 0;
      auto voice = mutate::bEngine(playing);
      auto runtime = std::make_unique<morph::Runtime>();
      runtime->install(*playing.doc.morph, playing.state.data(), *voice);
      runtime->noteOn(.8, 48, .5, *voice);
      check(voice->state[FilterType] == notePolicy.state[FilterType],
            "EXP at raw position one third latches A on a live note");
      runtime->setAudition(1);
      runtime->noteOn(.8, 48, .5, *voice);
      check(voice->state[FilterType] == discreteB.state[FilterType],
            "EDIT B latches the exact stored filter at the trigger");
    }
    notePolicy.state[MorphCurve] = 0;
    check(mutate::morphBTransfer(notePolicy, discreteB).conflict == BC::None, "AT NOTE-ON linear intermediate B is compatible");
    auto runA = original; runA.state[lfoFeature(0, 4)] = .25; runA.state[MorphSwitch] = .5;
    auto phaseB = runA; phaseB.state[lfoParam(0, 5)] = runA.state[lfoParam(0, 5)] == 0 ? .5 : 0;
    check(mutate::morphBTransfer(runA, phaseB).conflict == BC::EngineEffect, "phase morph must not silently clear the run mode");
    runA.state[lfoFeature(0, 4)] = phaseB.state[lfoFeature(0, 4)] = 0;
    check(mutate::morphBTransfer(runA, phaseB).conflict == BC::None, "phase remains compatible with run off");
    auto existingSet = std::make_shared<morph::Set>(); existingSet->overlays[1].put(21, .8);
    auto withMorph = original; withMorph.doc.morph = existingSet; withMorph.state[MorphSnapshots] = 1. / 3;
    auto sameSetCandidate = withMorph; sameSetCandidate.state[21] = .4;
    auto bWithC = mutate::morphBTransfer(withMorph, sameSetCandidate);
    check(bWithC.conflict == BC::None && bWithC.kept.doc.morph->overlays[1].find(21) >= 0 &&
          bWithC.audition.state[21] == sameSetCandidate.state[21] && !bWithC.audition.doc.morph, "existing C retained while B audition is exact");
    auto seedMorph = match; seedMorph.doc.morph = existingSet;
    check(mutate::morphBTransfer(original, seedMorph).conflict == BC::SeedMorph, "independent dynamic MORPH seed fails closed");
    // ARPS is document-wide: an unrelated saved pattern/chord must never
    // masquerade as a scalar MORPH B endpoint.
    {
      auto arpA = original, arpB = match;
      auto authored = std::make_shared<arp::Patch>();
      authored->slots[1].steps[0].vel = 43;
      arpA.doc.arp = authored;
      arpB.doc.arp = std::make_shared<const arp::Patch>(*authored);
      check(mutate::morphBTransfer(arpA, arpB).conflict == BC::None,
            "separately loaded identical ARPS remains compatible");
      auto changed = std::make_shared<arp::Patch>(*authored);
      changed->slots[1].steps[0].vel = 99;
      arpB.doc.arp = changed;
      check(mutate::morphBTransfer(arpA, arpB).conflict == BC::ArpPattern,
            "different ARPS cannot become MORPH B");
      arpB.doc.arp.reset();
      check(mutate::morphBTransfer(arpA, arpB).conflict == BC::ArpPattern,
            "absence of ARPS cannot replace authored A pattern");
      arpA.doc.arp = std::make_shared<const arp::Patch>();
      check(mutate::morphBTransfer(arpA, arpB).conflict == BC::None,
            "explicit default ARPS and absent ARPS are equivalent");
    }
    // BREED's scalar selection never takes source/table/slot from B, even when
    // partner references the same slot or an entirely different numeric slot.
    auto partner = selected.state; partner[oscParam(1, 2)] = 7. / 15; partner[oscParam(1, 0)] = .5;
    assetSpec.mode = mutate::Mode::Breed; assetSpec.partner = &partner; assetSpec.options.strength = 0; assetSpec.options.locks = 0;
    auto breed = mutate::generate(origin, a, assetSpec);
    check(breed.kept.size() == 1 && breed.kept[0].doc.slots[4] == a.slots[4] && !breed.kept[0].doc.slots[7] &&
          breed.kept[0].state[oscParam(1, 0)] == origin[oscParam(1, 0)] &&
          breed.kept[0].state[oscParam(1, 2)] == origin[oscParam(1, 2)], "BREED leaves A's structural routing and USER assets intact");
    if (!breed.kept.empty()) check(mutate::render(breed.kept[0].state, breed.kept[0].doc, assetSpec.render) == wrong, "BREED renders A's tables rather than the colliding B table");
  }
  if (failures) { std::cerr << failures << " mutate engine check(s) failed\n"; return 1; }
  std::cout << "mutate engine tests passed (" << r.kept.size() << " of " << r.tried << ")\n"; return 0;
}
