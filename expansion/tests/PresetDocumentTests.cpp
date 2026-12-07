// GPL-2.0-or-later. Preset metadata inside a real XSED7 document: META rides in
// the "\x80EDT" editor container, survives encode/decode with wavetables and
// DRAW data, is found by peekMeta/scanUser without decoding the patch, is
// dropped after DRAW when the budget is tight, and never breaks a load.
#include "Core.h"
#include "PresetDocument.h"
#include "PresetLibrary.h"
#include "PresetFactory.h"
#include "FactoryData.h"
#include <iterator>
#ifndef XS_SOURCE_DIR
#define XS_SOURCE_DIR "."
#endif
#include <iostream>
#include <stdexcept>
using namespace xs;
using namespace xs::presets;
#ifdef XS_PRESET_PORTABLE_STUBS
#include "Morph.h"
// Linux-only stand-ins for DocumentAssets.cpp (Windows SHA-256). CI links the real one.
namespace xs { namespace documentState {
std::array<uint8_t, 32> contentHash(int n, int frames, const std::vector<float> &samples) {
  std::array<uint8_t, 32> h{}; uint64_t x = 1469598103934665603ull ^ uint64_t(n) ^ (uint64_t(frames) << 20);
  for (float f : samples) { uint32_t v; std::memcpy(&v, &f, 4); x = (x ^ v) * 1099511628211ull; }
  for (int i = 0; i < 32; ++i) { x = (x ^ uint64_t(i)) * 1099511628211ull; h[size_t(i)] = uint8_t(x >> 56); }
  return h;
}
}}
namespace xs { namespace table {
std::shared_ptr<const UserTable> prepareUser(std::vector<float> samples, int length, int frames, std::string name, uint32_t sourceRate, uint32_t transforms, std::vector<float> positions) {
  auto t = std::make_shared<UserTable>(); t->playback.length = length; t->playback.frames = frames; t->playback.pcm = std::move(samples); t->playback.positions = std::move(positions);
  t->name = std::move(name); t->sourceRate = sourceRate; t->transforms = transforms; return t;
}
}}
namespace xs { namespace morph {
std::vector<uint8_t> encodePayload(const Set &s) { return s.empty() ? std::vector<uint8_t>{} : encode(s); }
bool decodePayload(const uint8_t *p, size_t n, uint16_t version, std::shared_ptr<const Set> &out) {
  Set s; if (!decode(p, n, version, s)) { out.reset(); return false; }
  out = s.empty() ? nullptr : std::make_shared<const Set>(s); return true;
}
}}
#endif
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }

static Meta sample() {
  Meta m; m.id = "0f8fad5b-d9cb-469f-a165-70867728950e"; m.name = "Dyson Swarm"; m.author = "Phaos"; m.category = Category::Pad;
  m.tags = {"evolving", "dark"}; m.notes = "Wheel opens the swarm. Ünïcode ok."; m.created = "2026-12-06"; m.modified = "2026-12-06"; return m;
}
static table::Document withTable(float level) {
  table::Document doc; std::vector<float> pcm(256 * 3); for (size_t i = 0; i < pcm.size(); ++i) pcm[i] = level * float(std::sin(double(i) * 0.05));
  doc.slots[3] = table::prepareUser(pcm, 256, 3, "Swarm", 0, 0, {0.f, .3f, 1.f}); return doc;
}

int main() {
  try {
    State s = defaults();
    // Both released host grids (/13) and the private 300-param integration
    // checkpoint (/15) must yield the same source identities on both axes.
    for(int count:{int(PreMatrixLineCount),int(LfoFeaturesEnd),int(ArpEnd),int(Count)}){
      const int n=count==ArpEnd||count==Count?MorphUiSourceCount:MorphHostSourceCount;
      for(int k=0;k<n;++k){
        auto before=defaults();
        int y=n-1-k;
        if(count==ArpEnd){before[MorphSource]=k/15.;before[MorphYSource]=y/15.;}
        else{auto change=[&](int p,double v){before[p]=v;};writeMorphSource(change,MorphSource,k);writeMorphSource(change,MorphYSource,y);}
        auto bytes=encodeDocument(before,{});
        // PARM is first: cut its appended scalars and update the XSED7 header.
        bytes.erase(bytes.begin()+40+count*8,bytes.begin()+40+Count*8);
        auto putAt=[&](size_t at,uint32_t v){for(int i=0;i<4;++i)bytes[at+i]=uint8_t(v>>(8*i));};
        putAt(12,uint32_t(bytes.size()));putAt(16,count);putAt(36,count*8);
        State after;table::Document doc;
        check(decodeDocument(bytes.data(),bytes.size(),after,doc),"historical MORPH selector schema decodes");
        check(effectiveMorphSource(after,MorphSource)==k&&effectiveMorphSource(after,MorphYSource)==y,"historical MORPH identity after reload");
        if(count<=LfoFeaturesEnd)check(after[MorphSource]==before[MorphSource]&&after[MorphYSource]==before[MorphYSource]&&after[MorphSourceExtension]==0&&after[MorphYSourceExtension]==0,"released /13 MORPH values exactly preserved");
        if(count==Count)check(after==before,"current ARP MORPH state roundtrips exactly");
      }
    }
    // 1. Round trip through the real document codec, next to a USER wavetable.
    {
      auto doc = withTable(.5f); setMeta(doc, sample());
      auto bytes = encodeDocument(s, doc);
      State back; table::Document assets;
      check(decodeDocument(bytes.data(), bytes.size(), back, assets), "document with META decodes");
      Meta m; check(getMeta(assets, m) && m.name == "Dyson Swarm" && m.author == "Phaos" && m.category == Category::Pad && m.tags.size() == 2 && m.notes == sample().notes, "META round trip through encodeDocument/decodeDocument");
      check(assets.slots[3] && assets.slots[3]->name == "Swarm" && assets.slots[3]->playback.positions == std::vector<float>({0.f, .3f, 1.f}), "wavetable and its adaptive frame map still load beside META");
      Meta peeked; check(peekMeta(bytes.data(), bytes.size(), peeked) && peeked.id == sample().id, "peekMeta finds META in a real document");
      // Chunk count stays inside what shipped versions accept (META adds no top-level chunk).
      uint32_t chunks = uint32_t(bytes[20]) | (uint32_t(bytes[21]) << 8); check(chunks == 4, "PARM + UMAP + UTBL + EDT only");
    }
    // Integration's LFO modifier routing lives in its own LFMX chunk and
    // must survive a preset manager save, scan and reload beside USER + META.
    {
      auto doc = withTable(.5f);
      doc.matrixTargets[0] = LfoModifierDestinationFirst;
      doc.matrixTargets[MatrixSlots - 1] = DestinationCount - 1;
      auto bytes = encodePreset(s, doc, sample());
      State back; table::Document assets; Meta m;
      check(decodeDocument(bytes.data(), bytes.size(), back, assets) && back == s &&
            assets.matrixTargets == doc.matrixTargets && assets.slots[3] && getMeta(assets, m) &&
            m.id == sample().id && peekMeta(bytes.data(), bytes.size(), m) && m.id == sample().id,
            "LFMX + USER + META survive preset save/scan/reload");
    }
    // ARP targets are essential global matrix routes. They share the exact
    // LFMX payload format, but the old decoder rejects these out-of-range IDs.
    {
      auto doc = withTable(.5f);
      doc.matrixTargets[0] = LfoModifierDestinationFirst;
      doc.matrixTargets[1] = ArpGateDestination;
      doc.matrixTargets[2] = ArpChanceDestination;
      doc.matrixTargets[3] = ArpAccentDestination;
      doc.matrixTargets[4] = DistMixDestination;
      doc.matrixTargets[5] = DistOutputDestination;
      doc.matrixTargets[6] = DistDriveDestination;
      doc.matrixTargets[7] = VcfBKeytrackDestination;
      doc.matrixTargets[8] = ArpRateDestination;
      doc.matrixTargets[9] = ArpSwingDestination;
      doc.matrixTargets[10] = UnisonWidthDestination;
      doc.matrixTargets[11] = AmpVolumeDestination;
      auto bytes = encodePreset(s, doc, sample());
      State back;table::Document assets;Meta m;
      check(decodeDocument(bytes.data(),bytes.size(),back,assets)&&back==s&&assets.matrixTargets==doc.matrixTargets
            &&assets.slots[3]&&getMeta(assets,m),"ARP, DIST and VCF B targets share preset document without scalar changes");
      constexpr size_t tagSize=2+MatrixSlots;bool found=false;
      for(size_t at=32;at+8<=bytes.size();){
        const size_t len=uint32_t(bytes[at+4])|(uint32_t(bytes[at+5])<<8)|(uint32_t(bytes[at+6])<<16)|(uint32_t(bytes[at+7])<<24);
        if(std::memcmp(bytes.data()+at,"LFMX",4)==0){
          found=true;
          check(len==tagSize&&bytes[at+8]==1&&bytes[at+9]==MatrixSlots,"LFMX wire shape changed");
          for(int invalid:{47,64,72,int(RouteDestinationCount),255}){
            auto corrupted=bytes;corrupted[at+11]=uint8_t(invalid);
            const State old=back;const auto oldTargets=assets.matrixTargets;
            check(!decodeDocument(corrupted.data(),corrupted.size(),back,assets)&&back==old&&assets.matrixTargets==oldTargets,"invalid matrix target accepted or partial restore");
          }
        }
        at+=8+len;
      }
      check(found,"essential LFMX chunk omitted");
      doc.matrixTargets[1]=64;
      bool rejected=false;try{(void)encodeDocument(s,doc);}catch(const std::exception&){rejected=true;}
      check(rejected,"encoder allowed parameter-encoded LFO route in document override");
    }
    {
      auto doc=withTable(.5f);
      for(int slot=0;slot<MatrixSlots;++slot)doc.matrixTargets[slot]=uint8_t(84+slot%6);
      State back;table::Document assets;
      auto encoded=encodeDocument(s,doc);
      check(decodeDocument(encoded.data(),encoded.size(),back,assets)&&back==s&&assets.matrixTargets==doc.matrixTargets&&assets.slots[3],
            "LFO2-4 direct depth document lost a lane or changed the parameter bank");
      auto preset=encodePreset(s,doc,sample());Meta meta;
      check(decodeDocument(preset.data(),preset.size(),back,assets)&&back==s&&assets.matrixTargets==doc.matrixTargets&&getMeta(assets,meta),
            "LFO2-4 depth targets lost on preset round-trip");
    }
    // 2. No META: nothing is written and nothing is invented.
    {
      auto doc = withTable(.4f); auto bytes = encodeDocument(s, doc);
      State back; table::Document assets; Meta m;
      check(decodeDocument(bytes.data(), bytes.size(), back, assets) && !assets.meta && !getMeta(assets, m) && !peekMeta(bytes.data(), bytes.size(), m), "document without META");
      table::Document empty; auto plain = encodeDocument(s, empty); setMeta(empty, sample()); auto meta = encodeDocument(s, empty);
      check(meta.size() > plain.size() && decodeDocument(meta.data(), meta.size(), back, assets) && getMeta(assets, m), "META alone creates the EDT container");
    }
    // 3. Invalid META (bad UTF-8, too large, wrong JSON) never stops the patch loading.
    {
      table::Document doc; doc.meta = std::make_shared<const std::string>(std::string("{\"name\":\"\xff\xfe\"}"));
      auto bytes = encodeDocument(s, doc); State back; table::Document assets; Meta m;
      check(decodeDocument(bytes.data(), bytes.size(), back, assets) && !assets.meta, "invalid UTF-8 META is dropped, patch loads");
      doc.meta = std::make_shared<const std::string>(std::string("not json"));
      bytes = encodeDocument(s, doc);
      check(decodeDocument(bytes.data(), bytes.size(), back, assets) && assets.meta && !getMeta(assets, m), "unparseable META loads the patch, getMeta says no");
      doc.meta = std::make_shared<const std::string>(std::string(MaxMetaBytes + 1, 'x'));
      bytes = encodeDocument(s, doc);
      check(decodeDocument(bytes.data(), bytes.size(), back, assets) && !assets.meta, "oversized META is never written");
    }
    // 4. Budget: optional DRAW is dropped before META.
    {
      table::Document doc; setMeta(doc, sample());
      auto draw = std::make_shared<table::DrawDocument>(); doc.draw = draw;
      std::vector<documentState::EditItem> items = documentState::collectEdit(doc);
      bool hasMeta = false; for (auto &i : items) if (!std::memcmp(i.type, "META", 4)) hasMeta = !i.essential && i.dropRank < 100 && i.version == 1;
      check(hasMeta, "META is optional and ranked to survive longer than DRAW (100)");
      items.push_back({{'D', 'R', 'A', 'W'}, 1, false, 100, std::vector<uint8_t>(4000, 1)});
      documentState::EncodeNotes notes; auto metaBytes = doc.meta->size();
      auto p = documentState::encodeEdit(items, 8 + 12 + ((metaBytes + 3) & ~size_t(3)) + 16, &notes);
      Meta m; check(notes.dropped.size() == 1 && notes.dropped[0] == "DRAW" && metaFromEdit(p.data(), p.size(), m) && m.name == "Dyson Swarm", "tight budget drops DRAW, keeps META");
    }
    // 5. Library scan reads META from a saved file, skipping the wavetable bytes.
    {
      namespace fs = std::filesystem; auto root = fs::temp_directory_path() / "xsynth-preset-doc-test"; fs::remove_all(root); fs::create_directories(root);
      auto doc = withTable(.3f); Meta m = sample(); m.name = "On Disk"; setMeta(doc, m); auto bytes = encodeDocument(s, doc);
      { std::ofstream(root / "x.XseDev", std::ios::binary).write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size())); }
      ScanCache cache; auto found = scanUser(root, cache);
      check(found.size() == 1 && found[0].meta.name == "On Disk" && found[0].meta.author == "Phaos", "scanUser reads META from a real document");
      fs::remove_all(root);
    }
    // 6. Every embedded factory preset loads through the real decoder with its metadata.
    {
      std::ifstream in(std::string(XS_SOURCE_DIR) + "/assets/FactoryPresets.xsfb", std::ios::binary);
      std::vector<uint8_t> bank((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      auto slices = parseBank(bank.data(), bank.size()); int ok = 0;
      for (const auto &sl : slices) {
        State back; table::Document assets; Meta m;
        check(sl.size >= 32 && le32(sl.data + 16) == xs::Count, "embedded factory preset uses the current parameter schema");
        if (decodeDocument(sl.data, sl.size, back, assets) && getMeta(assets, m) && !m.name.empty()) ++ok;
      }
      check(!slices.empty() && ok == int(slices.size()), "every factory bank preset decodes with metadata");
      auto legacy = legacyEntries(factory::Presets); bool all = !legacy.empty();
      for (auto &e : legacy) all = all && isLegacy(e) && e.factoryIndex >= 0 && e.factoryIndex < factory::Count && std::string(factory::Presets[e.factoryIndex].name).rfind("----", 0) != 0;
      check(all, "historical records become the Legacy pack (separators skipped)");
    }
  } catch (const std::exception &e) { std::cerr << "exception: " << e.what() << '\n'; ++failures; }
  if (failures) { std::cerr << failures << " preset document check(s) failed\n"; return 1; }
  std::cout << "preset document tests passed\n"; return 0;
}
