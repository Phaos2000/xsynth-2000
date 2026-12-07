// GPL-2.0-or-later. MORPH B is a scalar snapshot of A, not a second document.
// Prove that a generated patch is representable at B before preview or KEEP.
#pragma once
#include "MutateGuard.h"
#include "ArpState.h"
#include "WaveBake.h"

namespace xs::mutate {
enum class BConflict { None, OscSource, RomTable, UserTable, Routing, Structure, DiscretePolicy, SeedMorph, ArpPattern, Overlay, EngineEffect, Unavailable };
inline const char *bConflictText(BConflict r) {
  switch (r) {
  case BConflict::OscSource: return "B NEEDS SAME OSC SOURCES - USE PATCH";
  case BConflict::RomTable: return "B NEEDS SAME ROM TABLE - USE PATCH";
  case BConflict::UserTable: return "B NEEDS SAME USER TABLE - USE PATCH";
  case BConflict::Routing: return "B KEEPS A ROUTING - USE PATCH";
  case BConflict::Structure: return "B KEEPS A STRUCTURE - USE PATCH";
  case BConflict::DiscretePolicy: return "B SWITCH POLICY DIFFERS - USE PATCH";
  case BConflict::SeedMorph: return "SEED HAS OWN MORPH - USE PATCH";
  case BConflict::ArpPattern: return "B KEEPS A ARP PATTERN - USE PATCH";
  case BConflict::Overlay: return "B CANNOT HOLD THIS SOUND - USE PATCH";
  case BConflict::EngineEffect: return "B CHANGES LINKED CONTROLS - USE PATCH";
  case BConflict::Unavailable: return "B COULD NOT BE CHECKED - USE PATCH";
  default: return "";
  }
}
struct BTransfer { BConflict conflict = BConflict::None; Patch kept, audition; };

// Only canonical audio matters (not the table's name, slot number, or pointer).
inline bool sameUserAudio(const std::shared_ptr<const table::UserTable> &a,
                          const std::shared_ptr<const table::UserTable> &b) {
  if (a == b) return true;
  if (!a || !b) return false;
  const auto &x = a->playback, &y = b->playback;
  return x.length == y.length && x.frames == y.frames && x.rootBin == y.rootBin &&
         x.pcm == y.pcm && x.positions == y.positions;
}
inline bool oscillatorSelector(int id) {
  return id >= OscSourceFirst && id < PositionRouteFirst && (id - OscSourceFirst) % 6 < 3;
}
inline bool routeSelector(int id) {
  return matrixSource(id) || matrixDestination(id) || expandedDestination(id) || sourceExtension(id) || arpSourceExtension(id) ||
         (id >= DetuneRouteFirst && id < PreFourLfoCount) ||
         (id >= PositionRouteFirst && id < RasterFirst) ||
         (id >= BFilterRouteFirst && id < PreDistortionCount) ||
         (id >= SustainRouteFirst && id < PitchLimit) ||
         (id >= LfoTargetFirst && id < PreMorphCount);
}
inline bool sameActiveRoutes(const Patch &a, const Patch &b) {
  for (int slot = 0; slot < MatrixSlots; ++slot) {
    const auto active = [&](const Patch &p) {
      const int source = effectiveSource(p.state, slot);
      const int dest = effectiveRouteDestination(routeDestination(p.state, slot), p.doc.matrixTargets[slot]);
      if (!source || p.state[matrixId(slot, 2)] == .5 || !matrixSourceAllowed(dest, source))
        return std::pair<int,int>{0, 0};
      return std::pair<int,int>{source, renderDestination(p.state, dest)};
    };
    if (active(a) != active(b)) return false;
  }
  return true;
}
// Prepare the scalar endpoints on a real engine before checking a snapshot.
// Setting the LFO phase can also clear the corresponding run mode.
inline std::unique_ptr<Engine> bEngine(const Patch &p) {
  auto e = std::make_unique<Engine>();
  e->state = p.state; e->setAssets(&table::factoryBank(), &p.doc, 0); e->reset(48000);
  for (int id = 0; id < Count; ++id) if (!table::bake::performance(id)) e->set(id, p.state[id]);
  return e;
}
inline bool hasOverlayParam(const morph::Set &set, int id) {
  for (const auto &overlay : set.overlays) if (overlay.find(id) >= 0) return true;
  return false;
}
inline BTransfer morphBTransfer(const Patch &origin, const Patch &candidate) try {
  BTransfer out;
  const auto reject = [&](BConflict why) { BTransfer r; r.conflict = why; return r; };
  // ARPS is an essential document-wide payload, not a scalar snapshot.
  // Treat absent ARPS as the default patch. Compare canonical bytes, not
  // pointer identity, so independently loaded identical patterns are valid.
  if (candidate.doc.arp != origin.doc.arp) {
    const arp::Patch empty{};
    if (arp::state::encode(candidate.doc.arp ? *candidate.doc.arp : empty) !=
        arp::state::encode(origin.doc.arp ? *origin.doc.arp : empty))
      return reject(BConflict::ArpPattern);
  }
  // A seed with its own dynamic snapshot set is not a single B sound.
  // A-derived MUTATE/BREED candidates share the origin's set and can replace B.
  if (candidate.doc.morph && !candidate.doc.morph->empty()) {
    if (candidate.doc.morph != origin.doc.morph) return reject(BConflict::SeedMorph);
    for (int id = MorphFirst; id < MorphEnd; ++id)
      if (candidate.state[id] != origin.state[id]) return reject(BConflict::SeedMorph);
    for(int id:{int(MorphSourceExtension),int(MorphYSourceExtension)})
      if(candidate.state[id] != origin.state[id])return reject(BConflict::SeedMorph);
  }
  for (int o = 0; o < 2; ++o) {
    int source = discrete(oscParam(o, 0), origin.state[oscParam(o, 0)]);
    if (source != discrete(oscParam(o, 0), candidate.state[oscParam(o, 0)])) return reject(BConflict::OscSource);
    if (source == 1 && discrete(oscParam(o, 1), origin.state[oscParam(o, 1)]) !=
                       discrete(oscParam(o, 1), candidate.state[oscParam(o, 1)])) return reject(BConflict::RomTable);
    if (source == 2) {
      int x = discrete(oscParam(o, 2), origin.state[oscParam(o, 2)]);
      int y = discrete(oscParam(o, 2), candidate.state[oscParam(o, 2)]);
      if (!sameUserAudio(origin.doc.slots[size_t(x)], candidate.doc.slots[size_t(y)])) return reject(BConflict::UserTable);
    }
  }
  for (int id = 0; id < Count; ++id) {
    if (morph::kind(id) != morph::Kind::Excluded || oscillatorSelector(id) || routeSelector(id) ||
        (id >= MorphFirst && id < MorphEnd)||morphSourceExtension(id)) continue;
    if (stepped(id, origin.state[id]) != stepped(id, candidate.state[id])) return reject(BConflict::Structure);
  }
  out.kept = origin;
  auto set = origin.doc.morph ? *origin.doc.morph : morph::Set{};
  auto &b = set.overlays[0]; b = {};
  for (int id = 0; id < Count; ++id)
    if (morph::kind(id) != morph::Kind::Excluded && origin.state[id] != candidate.state[id] &&
        !b.put(id, candidate.state[id])) return reject(BConflict::Overlay);
  out.kept.doc.morph = std::make_shared<const morph::Set>(set);
  // Preserve the existing first-snapshot setup: when no source was selected,
  // the wheel drives A > B. All other A settings and C/D overlays stay intact.
  if (effectiveMorphSource(out.kept.state,MorphSource) == morph::Off) {
    out.kept.state[MorphSource] = double(morph::Wheel) / (MorphHostSourceCount - 1);
    out.kept.state[MorphDepth] = 1;
  }
  // Existing live phase overlays can be replayed on a patch restore, clearing
  // a nonzero LFO run mode. Fail closed for this linked-control case rather
  // than relying on a particular previous runtime/overlay traversal order.
  for (int lfo = 0; lfo < 4; ++lfo) {
    int phase = lfoParam(lfo, 5), run = lfoFeature(lfo, 4);
    if ((origin.state[run] != 0 || candidate.state[run] != 0) &&
        (hasOverlayParam(set, phase) ||
         (origin.doc.morph && hasOverlayParam(*origin.doc.morph, phase))))
      return reject(BConflict::EngineEffect);
  }
  // Use the real processor morph runtime and real Engine::set. In particular
  // HOLD A or a latched discrete choice can prevent B reaching the desired
  // parameter; linked controls may cause side effects. Never change policy.
  auto desiredEngine = bEngine(candidate);
  const State desired = desiredEngine->state;
  const bool desiredLegacy = desiredEngine->usingLegacy();
  desiredEngine.reset();
  auto endpoint = bEngine(out.kept);
  auto runtime = std::make_unique<morph::Runtime>();
  runtime->install(set, out.kept.state.data(), *endpoint);
  runtime->setAudition(1);
  runtime->tick(*endpoint, morph::Inputs{}, true);
  // A dormant route selector can still choose expanded rather than legacy
  // engine. Equal audible-route lists alone are not enough to claim parity.
  if (endpoint->usingLegacy() != desiredLegacy) return reject(BConflict::EngineEffect);
  for (int id = 0; id < Count; ++id) {
    if (oscillatorSelector(id) || routeSelector(id) || (id >= MorphFirst && id < MorphEnd)||morphSourceExtension(id)) continue;
    if (stepped(id, endpoint->state[id]) != stepped(id, desired[id]))
      return reject(morph::kind(id) == morph::Kind::Discrete ? BConflict::DiscretePolicy : BConflict::EngineEffect);
  }
  // Compare actual endpoint routes, ignoring a dormant selector in an inactive
  // route, and respecting document-stored LFMX and shape/position aliases.
  out.audition = {endpoint->state, origin.doc};
  if (!sameActiveRoutes(out.audition, {desired, candidate.doc})) return reject(BConflict::Routing);
  // A flattened B preview uses A's exact resources and the proven endpoint:
  // no live wheel/EG or a different seed's MRPH set can move the preview away.
  out.audition.doc.morph.reset();
  auto flat = bEngine(out.audition);
  if (flat->state != out.audition.state || flat->usingLegacy() != desiredLegacy)
    return reject(BConflict::EngineEffect);
  return out;
} catch (...) {
  BTransfer r; r.conflict = BConflict::Unavailable; return r;
}
} // namespace xs::mutate
