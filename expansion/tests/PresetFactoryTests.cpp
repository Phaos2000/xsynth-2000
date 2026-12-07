// GPL-2.0-or-later. Embedded factory bank: format, malformed banks, entries from the
// checked-in assets/FactoryPresets.xsfb, and the hidden Legacy pack. No Windows.
#include "Core.h"
#include "PresetFactory.h"
#include "PresetEditorHost.h"
#include <fstream>
#include <iostream>
#include <iterator>
using namespace xs::presets;
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }
#ifndef XS_SOURCE_DIR
#define XS_SOURCE_DIR "."
#endif
static std::vector<uint8_t> doc(const Meta &m) { // XSED header + EDT{META}, as encodeDocument lays it out
  std::vector<uint8_t> b = {'X', 'S', 'E', 'D', 7, 0, 0, 0}; b.resize(32, 0);
  auto put = [](std::vector<uint8_t> &v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back(uint8_t(x >> (8 * i))); };
  auto meta = encodeMeta(m); std::vector<uint8_t> edit; put(edit, 1); put(edit, 1);
  edit.insert(edit.end(), {'M', 'E', 'T', 'A', 1, 0, 0, 0}); put(edit, uint32_t(meta.size())); edit.insert(edit.end(), meta.begin(), meta.end()); while (edit.size() % 4) edit.push_back(0);
  b.insert(b.end(), {0x80, 'E', 'D', 'T'}); put(b, uint32_t(edit.size())); b.insert(b.end(), edit.begin(), edit.end()); b[20] = 1;
  return b;
}
struct Historic { const char *name; const char *notes; };
static const Historic table[] = {{"bell", ""}, {"---- These are the patches", ""}, {"fat_bass", ""}, {"Sync Lead", ""}, {"strings", ""}};

int main() {
  // 1. Format round trip and malformed banks.
  Meta a; a.name = "Alpha"; a.id = "00000000-0000-4000-8000-000000000001"; a.category = xs::presets::Category::Lead;
  Meta b; b.name = "Beta"; b.id = "00000000-0000-4000-8000-000000000002"; b.author = "Guest"; b.pack = "Guest Pack";
  std::vector<std::vector<uint8_t>> docs = {doc(a), {1, 2, 3}, doc(b)};
  auto bank = buildBank(docs);
  auto slices = parseBank(bank.data(), bank.size());
  check(slices.size() == 3 && slices[1].size == 3 && slices[1].data[2] == 3 && bank.size() % 4 == 0, "bank round trip, documents 4-byte aligned");
  auto bad = bank; bad[0] = 'Y'; check(parseBank(bad.data(), bad.size()).empty(), "bad magic");
  bad = bank; bad[4] = 2; check(parseBank(bad.data(), bad.size()).empty(), "unknown version");
  bad = bank; bad.pop_back(); check(parseBank(bad.data(), bad.size()).empty(), "truncated");
  bad = bank; bad.push_back(0); check(parseBank(bad.data(), bad.size()).empty(), "trailing bytes");
  bad = bank; bad[8] = 0xFF; bad[9] = 0xFF; check(parseBank(bad.data(), bad.size()).empty(), "absurd count");
  bad = bank; bad[16 + 4 + docs[0].size() + 4 + 3] = 9; check(parseBank(bad.data(), bad.size()).empty(), "non-zero padding");
  check(parseBank(nullptr, 0).empty(), "null bank");
  auto entries = bankEntries(slices);
  check(entries.size() == 2 && entries[0].factoryIndex == 0 && entries[1].factoryIndex == 2, "documents without META are skipped, indices kept");
  check(entries[0].meta.pack == FactoryPack && entries[0].meta.author == "Phaos" && entries[1].meta.pack == "Guest Pack" && entries[1].meta.author == "Guest", "factory defaults for pack and author");

  check(randomFactorySeed(slices, "Lead", 7) == &slices[0] &&
        randomFactorySeed(slices, CategoryNames[int(b.category)], 7) == &slices[2], "RANDOM category selects the embedded seed (including during WIP)");
  check(!randomFactorySeed(slices, "not a category", 7) && !randomFactorySeed({}, "", 7), "empty category pool retains the current-patch fallback");
  auto *picked = randomFactorySeed(slices, "", 42);
  check(picked && picked != &slices[1] && picked == randomFactorySeed(slices, "", 42), "RANDOM seed is repeatable and skips malformed META");

  // 2. The checked-in bank (built by tools/pack_factory_presets.py).
  std::ifstream in(std::string(XS_SOURCE_DIR) + "/assets/FactoryPresets.xsfb", std::ios::binary);
  std::vector<uint8_t> real((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  auto realSlices = parseBank(real.data(), real.size()); auto realEntries = bankEntries(realSlices);
  check(!realSlices.empty() && realEntries.size() == realSlices.size(), "checked-in bank parses and every preset has metadata");
  for (auto &e : realEntries) check(!e.meta.name.empty() && validUuid(e.meta.id) && e.meta.pack == FactoryPack && e.meta.author == "Phaos", "factory metadata complete");

  // Embedded factory assets are generated for this exact parameter schema.
  // An older user preset is still accepted by the decoder, but stale
  // generated factory bytes must be rebuilt when Count grows.
  for (const auto &slice : realSlices) {
    xs::State state; xs::table::Document assets;
    check(slice.size >= 32 && le32(slice.data + 16) == xs::Count &&
          xs::decodeDocument(slice.data, slice.size, state, assets),
          "embedded factory preset uses current schema and fully decodes");
  }

  // 3. Legacy pack: separators skipped, names tidied, hidden unless picked.
  auto legacy = legacyEntries(table);
  check(legacy.size() == 4 && legacy[1].meta.name == "fat bass" && legacy[1].factoryIndex == 2, "legacy entries keep their table index");
  check(legacy[0].meta.category == Category::BellMallet && legacy[1].meta.category == Category::Bass && legacy[2].meta.category == Category::Lead && legacy[3].meta.category == Category::Pad, "legacy categories from names");
  check(isLegacy(legacy[0]) && legacy[0].meta.id == legacyEntries(table)[0].meta.id && validUuid(legacy[0].meta.id), "stable legacy ids");
  Library lib; lib.entries = realEntries; for (auto &e : legacy) lib.entries.push_back(e);
  Query q; auto list = lib.results(q);
  check(list.size() == realEntries.size(), "Legacy is hidden by default");
  check(lib.packCounts(q)[LegacyPack] == 4, "PACK facet still offers Legacy");
  q.packs = {LegacyPack}; check(lib.results(q).size() == 4, "picking Legacy shows it");
  q.packs = {LegacyPack, FactoryPack}; check(lib.results(q).size() == 4 + realEntries.size(), "Legacy alongside the factory pack");
  q = {}; q.text = "bass"; check(lib.results(q).size() == size_t(std::count_if(realEntries.begin(), realEntries.end(), [](const Entry &e) { return lower(e.meta.name).find("bass") != std::string::npos || e.meta.category == Category::Bass; })), "search does not reveal hidden Legacy");

  // 4. WIP seeding: editable copies, once per id, deleted ones stay deleted, new ids arrive.
  {
    namespace fs = std::filesystem; auto root = fs::temp_directory_path() / "xsynth-wip-test"; std::error_code ec; fs::remove_all(root, ec);
    Meta c = a; c.name = "Alpha"; c.id = "00000000-0000-4000-8000-000000000003"; // same name, new id
    auto two = buildBank({doc(a), doc(b)}); auto twoSlices = parseBank(two.data(), two.size());
    check(seedWip(root, twoSlices, &safeFileStem) == 2 && fs::exists(root / WipFolder / "Alpha.XseDev") && fs::exists(root / WipFolder / "Beta.XseDev"), "WIP copies written");
    ScanCache cache; auto users = scanUser(root, cache);
    check(users.size() == 2 && users[0].source == Source::User && users[0].pack() == std::string("User / ") + WipFolder, "WIP copies are ordinary user presets");
    fs::remove(root / WipFolder / "Beta.XseDev");
    check(seedWip(root, twoSlices, &safeFileStem) == 0 && !fs::exists(root / WipFolder / "Beta.XseDev"), "a deleted WIP preset is not brought back");
    auto three = buildBank({doc(a), doc(b), doc(c)}); auto threeSlices = parseBank(three.data(), three.size());
    check(seedWip(root, threeSlices, &safeFileStem) == 1 && fs::exists(root / WipFolder / "Alpha 2.XseDev"), "a new bank preset is added without overwriting an edited one");
    auto alpha = root/WipFolder/"Alpha.XseDev";
    auto original = fs::file_size(alpha);
    // A missing marker must not recreate an already installed id at a new suffix.
    fs::remove(root/WipFolder/WipSeededList, ec);
    auto justA = buildBank({doc(a)}); auto aSlices = parseBank(justA.data(), justA.size());
    check(seedWip(root, aSlices, &safeFileStem) == 0 && !fs::exists(root/WipFolder/"Alpha 3.XseDev"), "recover marker from already installed id");
    Meta d = c; d.id = "00000000-0000-4000-8000-000000000004";
    auto justD = buildBank({doc(d)}); auto dSlices = parseBank(justD.data(), justD.size());
    check(seedWip(root, dSlices, &safeFileStem, &seedFile, 2) == 0 && fs::file_size(alpha) == original && seedIdAt(alpha, a.id), "WIP name exhaustion never overwrites");
    auto fail = +[](const fs::path&, const uint8_t*, size_t) { return false; };
    check(seedWip(root, dSlices, &safeFileStem, fail) == 0, "failed atomic publication leaves no seeded id");
    check(seedWip(root, dSlices, &safeFileStem) == 1 && seedIdAt(root/WipFolder/"Alpha 3.XseDev",d.id), "failed publication can retry");
    auto dbytes = doc(d);
    check(!seedFile(alpha, dbytes.data(), dbytes.size()) && seedIdAt(alpha,a.id), "atomic seed publication cannot overwrite an existing file");
    fs::remove_all(root, ec);
  }
  if (failures) { std::cerr << failures << " factory check(s) failed\n"; return 1; }
  std::cout << "preset factory tests passed\n"; return 0;
}
