// GPL-2.0-or-later. MORPH modulator M0: model, MRPH payload, exactness, and
// processor-layer behaviour against the real engine (bit-exact when inert).
#include "Core.h"
#include "Morph.h"
#include "InitState.h"
#include <chrono>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
static void check(bool ok, const char *m) { if(!ok) throw std::runtime_error(m); }
using namespace xs;
using morph::Kind;

static xs::State patch() {
  auto s = defaults(); s[VoiceMode] = 1; s[Voices] = 3 / 5.; s[21] = .4; s[22] = .3; s[XDepth] = .2; s[DistMode] = .1; s[DistDrive] = .3;
  return s;
}
template<class E> static void init(E &e, const xs::State &s, int rate) {
  e.setAssets(&table::factoryBank()); e.state = s; e.reset(rate); e.transport(120, true, 0, true, true);
}
// Render `frames` stereo frames with a chord, a wheel sweep and some automation.
// `host` routes every write; ticks the runtime when given.
template<class E, class W, class T> static std::vector<float> render(E &e, int frames, W write, T tick) {
  std::vector<float> out; out.reserve(frames * 2);
  for(int n = 0; n < 4; ++n) e.note(48 + 5 * n, true, .6f + .1f * n, n + 1);
  for(int f = 0; f < frames; ++f) {
    if(f % morph::TickSamples == 0) { write(31, std::min(1., f / double(frames))); tick(f); }
    if(f % 97 == 5) write(21, .2 + .6 * ((f * 13) % 101) / 100.);
    if(f == frames / 2) for(int n = 0; n < 4; ++n) e.note(48 + 5 * n, false, 0, n + 1);
    e.next(); out.push_back(e.outputLeft()); out.push_back(e.outputRight());
  }
  return out;
}

int main() {
  try {
    // ---- classification
    check(morph::kind(21) == Kind::Continuous, "cutoff continuous");
    check(morph::kind(FilterType) == Kind::Discrete, "filter type discrete");
    check(morph::kind(matrixId(0)) == Kind::Excluded && morph::kind(matrixId(0, 1)) == Kind::Excluded, "routing excluded");
    check(morph::kind(matrixId(7, 2)) == Kind::Continuous, "matrix amount continuous");
    check(morph::kind(oscParam(0, 0)) == Kind::Excluded && morph::kind(oscParam(0, 3)) == Kind::Continuous, "osc source excluded, position continuous");
    check(morph::kind(MorphPosition) == Kind::Excluded && morph::kind(31) == Kind::Excluded && morph::kind(Voices) == Kind::Excluded, "performance/self excluded");
    int morphable = 0; for(int i = 0; i < Count; ++i) morphable += morph::kind(i) != Kind::Excluded;

    // ---- defaults and text
    auto d = defaults();
    check(d[MorphPosition] == 0 && morph::sourceIndex(d[MorphSource]) == morph::Wheel && morph::depth(d[MorphDepth]) == 1, "defaults");
    check(std::abs(morph::glideMs(d[MorphGlide]) - 5) < 1e-9, "glide default 5 ms");
    char text[64]; extraText(MorphSource, d[MorphSource], text, sizeof text); check(!std::strcmp(text, "Mod Wheel"), "source text");
    extraText(MorphImpulse, d[MorphImpulse], text, sizeof text); check(!std::strcmp(text, "1/16"), "impulse text");

    // ---- payload
    morph::Set s;
    check(morph::encode(s).empty(), "empty set encodes to nothing");
    s.overlays[0].put(21, .8); s.overlays[0].put(22, .7); s.overlays[0].put(FilterType, 0); s.overlays[1].put(21, .25); s.overlays[2].put(DistDrive, .9);
    check(!s.overlays[0].put(matrixId(0), .5) && !s.overlays[0].put(21, std::nan("")) && !s.overlays[0].put(21, 1.5), "put rejects excluded/invalid");
    auto bytes = morph::encode(s); morph::Set r;
    check(morph::decode(bytes.data(), bytes.size(), 1, r), "decode");
    check(morph::encode(r) == bytes, "round trip bytes");
    check(!morph::decode(bytes.data(), bytes.size() - 1, 1, r) && r.empty(), "truncation rejected");
    check(!morph::decode(bytes.data(), bytes.size(), 2, r) && r.empty(), "unknown version plays A");
    { auto bad = bytes; bad[6] = 0x34; bad[7] = 0x12; morph::decode(bad.data(), bad.size(), 1, r); check(r.overlays[0].count == 2, "out-of-range id dropped alone"); }
    morph::Set full; for(int o = 0; o < 3; ++o) for(int i = 0; i < Count; ++i) full.overlays[o].put(i, .5);
    auto worst = morph::encode(full);
    check(worst.size() <= morph::MaxPayloadBytes, "worst case fits the 8 KiB reservation");
    { // MRPH inside the EDT container: worst case and a sparse set survive a full document round trip; empty writes nothing.
      for(int pass = 0; pass < 3; ++pass) {
        table::Document doc; auto st = patch(); st[MorphPosition] = .37;
        if(pass == 0) doc.morph = std::make_shared<const morph::Set>(full);
        if(pass == 1) { morph::Set m; m.overlays[1].put(21, .8); m.overlays[2].put(XDepth, .1); doc.morph = std::make_shared<const morph::Set>(m); }
        auto bytes = encodeDocument(st, doc);
        State back{}; table::Document got;
        check(decodeDocument(bytes.data(), bytes.size(), back, got), "document with MRPH decodes");
        check(back[MorphPosition] == st[MorphPosition], "morph host params saved in PARM");
        if(pass == 2) { check(!got.morph, "no MRPH when there is no morph"); continue; }
        check(got.morph && morph::encode(*got.morph) == morph::encode(*doc.morph), "MRPH round trip is exact");
      }
    }

    // Malformed sources must not poison either XY axis or retrigger AtNoteOn.
    { struct Fake {
        State state=defaults(); morph::Inputs live;
        void set(int id,double x){state[id]=x;}
        double morphLfo(int i)const{return live.lfo[i];}
        double morphEnvelope(int i)const{return live.eg[i];}
        double arpMod(int i)const{return live.arp[i];}
      } f;
      auto st=defaults();st[MorphSnapshots]=1;st[MorphSource]=double(morph::Velocity)/(MorphHostSourceCount-1);
      st[MorphYSource]=double(morph::Lfo1)/(MorphHostSourceCount-1);st[MorphPosition]=.25;st[MorphYPosition]=.4;
      st[MorphDepth]=1;st[MorphGlide]=0;st[MorphCurve]=0;st[MorphSwitch]=1;
      st[FilterType]=0.;morph::Set m;m.overlays[0].put(21,.8);m.overlays[2].put(FilterType,1.);
      f.state=st;morph::Runtime rt;rt.install(m,st.data(),f);
      auto& in=f.live;in.lfo[0]=.25;rt.noteOn(.73,60,.5,f);rt.tick(f,in,true);
      const auto state=f.state;const auto discrete=state[FilterType];check(discrete==1.,"discrete latch fixture");
      const double bad[]={std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity(),-.1,1.1};
      for(double v:bad){rt.noteOn(v,60,.5,f);rt.tick(f,in,true);check(rt.position()==.25+.73&&rt.positionY()==.4+.25&&f.state==state,"invalid note velocity changed valid morph");}
      for(int pitch:{-1,128}){rt.noteOn(.1,pitch,.5,f);rt.tick(f,in,true);check(f.state==state,"malformed note key changed morph");}
      rt.noteOn(.1,60,bad[0],f);rt.tick(f,in,true);check(f.state==state,"malformed note random changed morph");
      // Invalid notes cannot latch new discrete corners when continuous controls move.
      rt.write(MorphDepth,.5,f);rt.noteOn(bad[0],60,.1,f);rt.tick(f,in,true);
      check(rt.position()==.25&&rt.positionY()==.4&&f.state[FilterType]==discrete,"malformed note relatched a discrete corner");
      rt.write(MorphDepth,1,f);rt.write(MorphSourceExtension,.5,f);
      for(int i=0;i<3;++i){in.arp[0]=in.lfo[0]=bad[i];rt.tick(f,in,true);
        check(rt.position()==.25&&rt.positionY()==.4&&std::isfinite(f.state[21]),"nonfinite source poisoned XY interpolation");}
    }

    // Inspect what a voice trigger sees before there has been another control tick.
    {
      struct Fake {
        State state=defaults(); morph::Inputs live;
        std::array<int,Count> writes{};
        void set(int id,double x){state[id]=x;++writes[id];}
        double morphLfo(int i)const{return live.lfo[i];}
        double morphEnvelope(int i)const{return live.eg[i];}
        double arpMod(int i)const{return live.arp[i];}
      } e;
      auto h=e.state; h[GlideMode]=0; h[23]=.25;
      h[MorphSnapshots]=1.; h[MorphSource]=double(morph::Velocity)/(MorphHostSourceCount-1);
      h[MorphYSourceExtension]=1.; h[MorphDepth]=1.; h[MorphGlide]=0.; h[MorphSwitch]=1.;
      morph::Set set;
      check(set.overlays[0].put(GlideMode,1./3.)&&set.overlays[1].put(GlideMode,2./3.)&&
            set.overlays[2].put(GlideMode,1.)&&set.overlays[2].put(23,.875),"note latch test overlays");
      e.state=h;morph::Runtime rt;rt.install(set,h.data(),e);
      const int volumeWrites=e.writes[23];
      e.live.arp[1]=1.; rt.noteOn(.75,64,.5,e);check(e.state[GlideMode]==1.,"note missed current velocity or live ARP Y at D");
      rt.noteOn(.25,67,.5,e);check(e.state[GlideMode]==2./3.,"second simultaneous note failed to latch C");
      e.live.arp[1]=0.;rt.noteOn(.75,72,.5,e);check(e.state[GlideMode]==1./3.,"third note did not latch B");
      check(rt.position()==0.&&rt.positionY()==0.&&e.writes[23]==volumeWrites,"note advanced continuous control");
      rt.write(MorphCurve,1./3.,e);rt.tick(e,rt.inputs(e));
      check(e.state[GlideMode]==1./3.,"a later tick or curve edit changed a held discrete corner");
      rt.noteOn(.75,72,.5,e);check(e.state[GlideMode]==0.,"new note ignored edited curve");
      rt.write(MorphCurve,0.,e);rt.write(MorphGlide,.5,e);
      const double x=rt.position(),y=rt.positionY();
      rt.noteOn(.05,61,.5,e);check(rt.position()==x&&rt.positionY()==y&&e.state[GlideMode]==1./3.,"gliding note did not latch the held position");
      rt.tick(e,rt.inputs(e));check(rt.position()<x&&e.state[GlideMode]==1./3.,"periodic glide relatched a held switch");
      rt.setAudition(2);rt.noteOn(.99,60,.5,e);check(e.state[GlideMode]==2./3.,"EDIT corner did not bypass the note-source glide");
    }

    // ---- plan: inheritance and exact endpoints
    auto base = patch(); morph::Plan plan; plan.build(s, 4, base.data());
    int rc = plan.rowOf[21], rr = plan.rowOf[22], rd = plan.rowOf[DistDrive];
    check(plan.value[rc][0] == base[21] && plan.value[rc][1] == .8 && plan.value[rc][2] == .25 && plan.value[rc][3] == .25, "cutoff chain");
    check(plan.value[rr][2] == .7 && plan.value[rr][3] == .7 && plan.value[rd][1] == base[DistDrive] && plan.value[rd][3] == .9, "inheritance");
    check(plan.at(rc, 0, 0, 0) == base[21] && plan.at(rc, 1, 1, 0) == .25 && plan.at(rc, 1. / 3, 0, 0) == .8, "exact at points");
    for(int c = 0; c < 4; ++c) check(morph::curve(c, 0) == 0 && morph::curve(c, 1) == 1, "curve endpoints exact");
    int rt = plan.rowOf[FilterType];
    check(plan.at(rt, .3, .3, morph::HoldA) == base[FilterType] && plan.at(rt, .2, .2, morph::AtHalf) == 0 && plan.at(rt, .1, .1, morph::AtHalf) == base[FilterType], "discrete policies");

    // ---- VECTOR XY: corners inherit from A only; bilinear blend exact at the corners
    {
      morph::Plan xy; xy.build(s, 2, base.data(), true);
      check(xy.xy && xy.pointCount == 4 && morph::vector(1) && !morph::vector(2. / 3) && morph::points(2. / 3) == 4 && morph::points(1. / 3) == 3, "vector mode selection");
      for(int r = 0; r < xy.rows; ++r) for(int k = 1; k < 4; ++k)
        check(xy.value[r][k] == (((xy.explicitMask[r] >> k) & 1) ? xy.raw[r][k] : xy.raw[r][0]), "corner inherits from A");
      int c = xy.rowOf[21]; const auto &v = xy.value[c];
      check(xy.atXY(c, 0, 0, 0, 0, 0) == v[0] && xy.atXY(c, 1, 0, 1, 0, 0) == v[1] && xy.atXY(c, 0, 1, 0, 1, 0) == v[2] && xy.atXY(c, 1, 1, 1, 1, 0) == v[3], "exact at corners");
      check(std::abs(xy.atXY(c, .5, .5, .5, .5, 0) - (v[0] + v[1] + v[2] + v[3]) / 4) < 1e-12, "centre is the mean");
      int t = xy.rowOf[FilterType];
      check(xy.atXY(t, .9, .9, .9, .9, morph::HoldA) == xy.value[t][0] && xy.atXY(t, .9, .1, .9, .1, morph::AtHalf) == xy.value[t][1], "discrete nearest corner");
      struct Fake { std::array<double, Count> state{}; void set(int id, double x) { state[id] = x; } } f;
      auto h = base; h[MorphSnapshots] = 1; h[MorphSource] = 0; h[MorphYSource] = 0; h[MorphGlide] = 0; h[MorphPosition] = 1; h[MorphYPosition] = 1; h[MorphCurve] = 0; h[MorphDepth] = 1;
      f.state = h; morph::Runtime rt; morph::Inputs in; rt.install(s, h.data(), f); rt.tick(f, in, true);
      check(rt.isVector() && f.state[21] == v[3] && rt.positionY() == 1, "runtime XY at D");
      rt.setAudition(2); rt.tick(f, in); check(f.state[21] == v[2], "audition corner C");
      rt.setAudition(-1); rt.write(MorphYPosition, 0, f); rt.write(MorphPosition, 0, f); rt.write(MorphYSource, morph::Wheel / double(MorphHostSourceCount - 1), f); // Y from the mod wheel
      in.wheel = .5; rt.tick(f, in);
      check(std::abs(rt.positionY() - .5) < 1e-12 && std::abs(f.state[21] - (v[0] + v[2]) / 2) < 1e-12, "Y source drives the C axis");
      rt.setAudition(morph::MaxPoints + 3); for(int i = 0; i < 20000; ++i) rt.tick(f, in);
      check(std::abs(rt.position() - 1) < 1e-6 && std::abs(rt.positionY() - 1) < 1e-6, "HOLD D glides to the far corner");
    }

    // ---- Reducing the point count immediately restores removed rows to A.
    // Surviving rows retain the old applied position until the next tick.
    {
      struct Fake {
        State state{};
        std::array<int,Count> writes{};
        void set(int id,double v){ state[id] = v; ++writes[id]; }
      } f;
      auto h = base;
      h[MorphSnapshots] = 2. / 3; h[MorphSource] = 0; h[MorphDepth] = 1;
      h[MorphGlide] = 0; h[MorphCurve] = 0; h[MorphPosition] = 1; h[MorphSwitch] = .5;
      morph::Set m; m.overlays[0].put(21, .8);
      m.overlays[1].put(21, .25); m.overlays[1].put(22, .7);
      m.overlays[2].put(FilterType, 1);
      f.state = h; morph::Runtime rt; morph::Inputs in;
      rt.install(m, h.data(), f);
      check(f.state[21] == .25 && f.state[22] == .7 && f.state[FilterType] == 1, "four-point D fixture");
      check(rt.write(22, .17, f) && f.state[22] == .7, "host A edit is remembered while at D");
      const int writes21 = f.writes[21];
      check(rt.write(MorphSnapshots, 0, f), "switch to two points");
      check(f.state[22] == .17 && f.state[FilterType] == h[FilterType], "removed continuous/discrete rows restored A immediately");
      check(f.writes[21] == writes21 && f.state[21] == .25, "surviving row not rewritten until next tick");
      auto pub = f.state; rt.publish(pub);
      check(pub[21] == h[21] && pub[22] == .17 && pub[FilterType] == h[FilterType], "save after reduction retains all host bases");
      rt.tick(f, in); check(f.state[21] == .8, "B now reached on ordinary tick");
      rt.write(MorphSnapshots, 2. / 3, f); rt.tick(f, in);
      check(f.state[21] == .25 && f.state[22] == .7 && f.state[FilterType] == 1, "re-expansion retains dormant overlays");
      morph::Set dOnly; dOnly.overlays[2].put(21, .99);
      rt.install(dOnly, pub.data(), f);
      // The prior published state was in two-point mode; activate D again.
      rt.write(MorphSnapshots, 2. / 3, f); rt.tick(f, in);
      check(rt.isActive() && f.state[21] == .99, "D-only row activation");
      rt.write(MorphSnapshots, 0, f);
      check(!rt.isActive() && f.state[21] == h[21], "removing last row restores A without an active tick");
      pub = f.state; rt.publish(pub); check(pub[21] == h[21], "inactive save is A");
    }

    // ---- engine: inert morph is bit-exact (no set, and a set at position 0)
    for(int fresh = 0; fresh < 2; ++fresh) for(int rate : {48000, 96000}) {
      // fresh = 1: the audit's new-instance laws (HZ cutoff, new drive, shapes, ranges) switched on.
      auto p = patch(); if(fresh) { auto n = newInstanceState(); for(int id = PreAuditCount; id < PreMorphCount; ++id) p[id] = n[id]; }
      const int frames = 6000;
      auto ref = std::make_unique<Engine>(); init(*ref, p, rate);
      auto a = render(*ref, frames, [&](int id, double v) { ref->set(id, v); }, [](int) {});
      for(int withSet = 0; withSet < 2; ++withSet) {
        auto e = std::make_unique<Engine>(); init(*e, p, rate);
        morph::Runtime rt; rt.setSampleRate(rate);
        auto q = p; q[MorphSource] = 0; e->set(MorphSource, 0); // source OFF: knob at 0 => A
        morph::Set m; if(withSet) { m.overlays[0].put(21, .9); m.overlays[0].put(22, .8); m.overlays[0].put(FilterType, 1); }
        rt.install(m, q.data(), *e);
        auto b = render(*e, frames, [&](int id, double v) { if(!rt.write(id, v, *e)) e->set(id, v); },
                        [&](int) { morph::Inputs in; in.wheel = e->state[31]; rt.tick(*e, in); });
        check(a.size() == b.size() && !std::memcmp(a.data(), b.data(), a.size() * sizeof(float)), withSet ? "position 0 not bit-exact" : "no-set not bit-exact");
      }
    }

    // ---- engine: wheel at 100 % reaches B exactly; host values stay published
    {
      auto p = patch(); auto e = std::make_unique<Engine>(); init(*e, p, 48000);
      morph::Runtime rt; rt.setSampleRate(48000); morph::Set m; m.overlays[0].put(21, .9); m.overlays[0].put(XDepth, .65); m.overlays[0].put(FilterType, 1);
      e->set(MorphSwitch, .5); auto q = p; q[MorphSwitch] = .5; rt.install(m, q.data(), *e);
      morph::Inputs in; in.wheel = 1; for(int k = 0; k < 400; ++k) rt.tick(*e, in); // glide settles
      check(e->state[21] == .9 && e->state[XDepth] == .65 && e->state[FilterType] == 1, "B reached exactly");
      check(rt.hostValue(e->state.data(), 21) == p[21], "host value kept for automation");
      auto pub = e->state; rt.publish(pub); check(pub[21] == p[21] && pub[XDepth] == p[XDepth] && pub[FilterType] == p[FilterType], "published state is A");
      check(rt.write(21, .1, *e) && e->state[21] == .9, "host write to morphed id updates A only");
      in.wheel = 0; for(int k = 0; k < 400; ++k) rt.tick(*e, in);
      check(e->state[21] == stepped(21, .1) && e->state[FilterType] == p[FilterType], "back to the new A exactly");
      in.wheel = .5; for(int k = 0; k < 400; ++k) rt.tick(*e, in);
      check(std::abs(e->state[21] - (stepped(21, .1) * .5 + .9 * .5)) < 1e-12, "midpoint interpolation");
      // uninstall restores host values in the engine
      rt.install(morph::Set{}, pub.data(), *e); check(e->state[21] == p[21] && !rt.isActive(), "uninstall restores A");
    }

    // Both XY envelope sources must follow the renderer that produced the previous sample.
    {
      auto p = defaults();
      p[MorphSnapshots] = 1; p[MorphGlide] = 0;
      p[MorphSource] = morph::Eg1 / double(MorphHostSourceCount - 1);
      p[MorphYSource] = morph::Eg2 / double(MorphHostSourceCount - 1);
      p[15] = .25; p[18] = .5; // Slower EG2 attack and release.
      auto e = std::make_unique<Engine>(); init(*e, p, 44100);
      morph::Set m; m.overlays[0].put(21, .25);
      morph::Runtime rt; rt.setSampleRate(44100); rt.install(m, p.data(), *e);
      auto tick = [&] {
        morph::Inputs in; in.eg[0] = e->morphEnvelope(0); in.eg[1] = e->morphEnvelope(1);
        rt.tick(*e, in);
      };
      auto renderTick = [&] { for(int i = 0; i < morph::TickSamples; ++i) e->next(); tick(); };
      auto remaining = [&](int id) { return std::pow(1 - physical(id, p[id]), morph::TickSamples); };
      tick();
      check(e->usingLegacy() && rt.wantsEnvelope() && rt.position() == 0 && rt.positionY() == 0, "silent legacy XY source");
      e->note(60, true, .5f); renderTick();
      const double attack1 = rt.position(), attack2 = rt.positionY();
      check(std::abs(attack1 - (1 - remaining(9))) < 1e-6 && std::abs(attack2 - (1 - remaining(15))) < 1e-6,
            "legacy XY did not follow the two sounding attack envelopes");
      e->note(60, false); renderTick();
      check(std::abs(rt.position() - attack1 * remaining(12)) < 1e-6 &&
            std::abs(rt.positionY() - attack2 * remaining(18)) < 1e-6, "legacy XY did not follow release");
      for(int i = 0; i < 20; ++i) renderTick();
      check(e->usingLegacy() && rt.position() == 0 && rt.positionY() == 0, "inactive legacy EG2 leaked into MORPH");
      e->note(60, true, .5f); renderTick();
      const float before = e->morphEnvelope(0);
      e->set(Velocity1, 1);
      check(before > .8f && e->morphEnvelope(0) == before, "pending expanded handoff lost the last legacy envelope");
      e->next();
      const float after = e->morphEnvelope(0);
      check(!e->usingLegacy() && after > .45f * before && after < .55f * before,
            "expanded EG1 did not take over with the note's velocity sensitivity");
    }

    // ---- audition (EDIT/HOLD): exact snapshot values even with a curve and glide
    {
      auto p = patch(); auto e = std::make_unique<Engine>(); init(*e, p, 48000);
      morph::Runtime rt; rt.setSampleRate(48000); morph::Set m;
      m.overlays[0].put(21, .9); m.overlays[1].put(21, .3); m.overlays[2].put(22, .95);
      auto q = p; q[MorphSnapshots] = 2. / 3; q[MorphCurve] = 1. / 3; q[MorphGlide] = .5; // A>B>C>D, EXP, 125 ms glide
      for(int id : {MorphSnapshots, MorphCurve, MorphGlide}) e->set(id, q[id]);
      rt.install(m, q.data(), *e); morph::Inputs in;
      rt.setAudition(1); rt.tick(*e, in); check(e->state[21] == .9 && e->state[22] == p[22], "audition B exact");
      rt.setAudition(3); rt.tick(*e, in); check(e->state[21] == .3 && e->state[22] == .95, "audition D exact (inherits C)");
      rt.setAudition(-1); for(int k = 0; k < 20000; ++k) rt.tick(*e, in); check(e->state[21] == p[21] && e->state[22] == p[22], "back to live A");
    }
    // ---- impulse HOLD: glide to B over the IMPULSE time (1/16 at 120 bpm = 125 ms), exact at the end, back on release
    {
      auto p = patch(); auto e = std::make_unique<Engine>(); init(*e, p, 48000);
      morph::Runtime rt; rt.setSampleRate(48000); rt.setTempo(120); morph::Set m; m.overlays[0].put(21, .9);
      auto q = p; q[MorphGlide] = 0; q[MorphImpulse] = 6. / 9; for(int id : {MorphGlide, MorphImpulse}) e->set(id, q[id]);
      rt.install(m, q.data(), *e); morph::Inputs in; rt.tick(*e, in);
      check(std::abs(rt.impulseMs() - 125) < 1e-9, "1/16 at 120 bpm = 125 ms");
      rt.setAudition(morph::MaxPoints + 1); const int ticks = 6000 / morph::TickSamples; // 125 ms
      for(int k = 0; k < ticks; ++k) rt.tick(*e, in);
      check(std::abs(rt.position() - (1 - std::exp(-1.))) < .01, "one time constant after 125 ms");
      for(int k = 0; k < 48000 * 3 / morph::TickSamples; ++k) rt.tick(*e, in);
      check(e->state[21] == .9 && rt.position() == 1, "HOLD reaches B exactly");
      rt.setAudition(-1); for(int k = 0; k < ticks; ++k) rt.tick(*e, in);
      check(rt.position() > .3 && rt.position() < .4, "release glides back over the impulse time");
      for(int k = 0; k < 48000 * 3 / morph::TickSamples; ++k) rt.tick(*e, in);
      check(e->state[21] == p[21] && rt.position() == 0, "back to A exactly");
    }
    // ---- M2 sources: velocity / key / note random latched at note-on; EG1 of the newest note
    {
      auto p = patch(); auto e = std::make_unique<Engine>(); init(*e, p, 48000);
      morph::Runtime rt; rt.setSampleRate(48000); morph::Set m; m.overlays[0].put(21, .9);
      auto q = p; q[MorphGlide] = 0; q[MorphDepth] = 1; q[MorphSource] = morph::Velocity / double(MorphHostSourceCount - 1);
      for(int id : {MorphGlide, MorphDepth, MorphSource}) e->set(id, q[id]);
      rt.install(m, q.data(), *e); morph::Inputs in;
      rt.noteOn(.8, 60, .25, *e); rt.tick(*e, in);
      check(std::abs(e->state[21] - (p[21] * .2 + .9 * .8)) < 1e-12, "velocity source: position = note velocity");
      rt.write(MorphSource, morph::KeySource / double(MorphHostSourceCount - 1), *e); rt.noteOn(.8, 127, .25, *e); rt.tick(*e, in);
      check(std::abs(e->state[21] - .9) < 1e-12, "key source: top key reaches B");
      rt.write(MorphSource, morph::NoteRandom / double(MorphHostSourceCount - 1), *e); rt.noteOn(.8, 60, .25, *e); rt.tick(*e, in);
      check(std::abs(e->state[21] - (p[21] * .75 + .9 * .25)) < 1e-12, "note random source latched at note-on");
      rt.write(MorphSource, morph::Eg1 / double(MorphHostSourceCount - 1), *e); check(rt.wantsEnvelope(), "EG source asks for the envelope");
      e->note(60, true, .8f, 1); double peak = 0;
      for(int f = 0; f < 48000 / 4; ++f) {
        if(f % morph::TickSamples == 0) {
          in.eg[0] = e->morphEnvelope(0); in.eg[1] = e->morphEnvelope(1); rt.tick(*e, in);
          const double expect = p[21] + (.9 - p[21]) * std::clamp(double(in.eg[0]), 0., 1.);
          check(std::abs(e->state[21] - expect) < 1e-9, "EG1 drives the position every tick"); peak = std::max(peak, double(in.eg[0]));
        }
        e->next();
      }
      check(peak > .5 && peak <= 1.0001, "EG1 rises during the note");
      e->note(60, false, 0, 1); for(int f = 0; f < 48000 * 8; ++f) e->next();
      in.eg[0] = e->morphEnvelope(0); rt.tick(*e, in);
      check(in.eg[0] < 1e-3 && std::abs(e->state[21] - p[21]) < 1e-3, "after release the morph returns to A");
      std::cout << "M2 sources: velocity, key, note random, EG1 (peak " << peak << ") pass" << std::endl;
    }
    // Fixed-rate morph glides and tick values must be independent of host
    // callback length and variable worker consumption (including short spans).
    {
      struct Fake {State state=defaults();void set(int id,double value){state[id]=value;}};
      auto run=[&](int block,int workerSpan){
        Fake e;auto host=e.state;host[MorphSource]=0;host[MorphGlide]=defaults()[MorphGlide];
        morph::Runtime rt;rt.setSampleRate(48000);morph::Set m;m.overlays[0].put(21,.9);
        rt.install(m,host.data(),e);morph::TickClock clock;morph::Inputs in;
        std::vector<double> trace;constexpr int total=1025;
        for(int begin=0;begin<total;begin+=block){
          int end=std::min(total,begin+block);
          for(int f=begin;f<end;){
            if(f==3||f==109||f==227)rt.write(MorphPosition,f==3?1.:f==109?.2:.8,e);
            check(clock.due()==(f%morph::TickSamples==0),"MORPH tick shifted with host callback");
            if(clock.due())rt.tick(e,in);
            const int toEvent=f<3?3-f:f<109?109-f:f<227?227-f:end-f;
            int n=std::min({end-f,workerSpan,clock.untilTick(),toEvent});
            // ARP cannot see a future effective morph value; its previous
            // cap includes the following tick's sample but not beyond it.
            check(clock.arpSpan()==(f%morph::TickSamples==0?1:morph::TickSamples-f%morph::TickSamples+1),"ARP MORPH cap shifted");
            for(int i=0;i<n;++i)trace.push_back(e.state[21]);
            f+=n;clock.advance(n);
          }
        }
        return trace;
      };
      const auto expected=run(1,1);
      check(expected[0]!=expected[32],"MORPH cadence test did not drive a glide");
      for(int block:{7,17,31,64,127,512})for(int workerSpan:{1,3,16,64})
        check(run(block,workerSpan)==expected,"MORPH stream differed with host/worker partition");
    }
    // ---- cost: morph 16 parameters on a sweeping wheel, 32 voices
    {
      auto p = patch(); p[Voices] = 1; p[VoicesExtension] = .5; // 32 voices
      double times[3] = {1e9, 1e9, 1e9};
      for(int rep = 0; rep < 10; ++rep) for(int withMorph = 0; withMorph < 3; ++withMorph) {
        auto e = std::make_unique<Engine>(); auto q = p; if(withMorph == 2) q[MorphSource] = morph::Eg1 / double(MorphHostSourceCount - 1);
        init(*e, q, 48000); morph::Runtime rt; rt.setSampleRate(48000);
        morph::Set m; const int ids[] = {0, 1, 2, 3, 7, 21, 22, XDepth, DistDrive, 9, 10, 11, 12, 16, Detune, VcfBCutoff};
        if(withMorph) for(int id : ids) m.overlays[0].put(id, .5 + .3 * std::sin(id));
        rt.install(m, q.data(), *e);
        for(int n = 0; n < 32; ++n) e->note(36 + n, true, .8f, n + 1);
        auto t0 = std::chrono::steady_clock::now(); const int frames = 48000 * 2;
        for(int f = 0; f < frames; ++f) {
          if(f % morph::TickSamples == 0) { morph::Inputs in; in.wheel = .5 + .5 * std::sin(f * 6.283 / 24000);
            if(rt.wantsEnvelope()) { in.eg[0] = e->morphEnvelope(0); in.eg[1] = e->morphEnvelope(1); } rt.tick(*e, in); }
          e->next();
        }
        times[withMorph] = std::min(times[withMorph], std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
      }
      std::cout << "cost: 32 voices, 2 s audio: no morph " << times[0] << " s, 16-param wheel morph " << times[1]
                << " s (" << (times[1] / times[0] - 1) * 100 << " % more; morph adds " << (times[1] - times[0]) / 2 * 100 << " % of one core)" << std::endl;
      std::cout << "cost: 16-param EG1 morph (newest-note envelope scan) " << times[2] << " s (adds " << (times[2] - times[0]) / 2 * 100 << " % of one core)" << std::endl;
    }
    std::cout << "PASS morph M0: " << morphable << " morphable ids, worst-case MRPH " << worst.size() << " bytes, bit-exact inert at 48/96 kHz, legacy and new-instance laws" << std::endl;
    return 0;
  } catch(const std::exception &e) { std::cerr << "FAIL " << e.what() << std::endl; return 1; }
}
