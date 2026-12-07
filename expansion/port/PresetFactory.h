// GPL-2.0-or-later. Factory presets embedded in the plugin.
//
// Bank file (assets/FactoryPresets.xsfb, built by tools/pack_factory_presets.py from
// presets/factory/**/*.XseDev and embedded as an RCDATA resource):
//   char[4] "XSFB", u32 version (1), u32 count, u32 reserved (0),
//   then count x { u32 length, length bytes (one .XseDev document), zero pad to 4 }.
// Little-endian. Each document carries its META (EDT sub-chunk) and any USER
// wavetables, so a factory preset loads exactly like a user file.
//
// The 50 historical records (FactoryData.h) become the hidden "Legacy" pack.
// Windows-free.
#pragma once
#include "PresetLibrary.h"
#include <fstream>
#include <string_view>
#include <random>
namespace xs::presets {
inline constexpr uint32_t BankVersion = 1;
inline constexpr size_t MaxBankDocument = 8519680;   // == table::MaxStateBytes
inline constexpr uint32_t MaxBankPresets = 4096;
struct BankSlice { const uint8_t *data = nullptr; size_t size = 0; };

// Splits a bank into its documents. Empty when the frame is malformed (all or nothing).
inline std::vector<BankSlice> parseBank(const uint8_t *b, size_t n) {
  if (!b || n < 16 || std::memcmp(b, "XSFB", 4) || le32(b + 4) != BankVersion || le32(b + 12) != 0) return {};
  uint32_t count = le32(b + 8); if (count > MaxBankPresets) return {};
  std::vector<BankSlice> out; size_t at = 16;
  for (uint32_t i = 0; i < count; ++i) {
    if (n - at < 4) return {};
    size_t len = le32(b + at); at += 4;
    if (len > n - at || len > MaxBankDocument) return {};
    out.push_back({b + at, len}); at += len;
    while (at % 4) { if (at >= n || b[at] != 0) return {}; ++at; }
  }
  if (at != n) return {};
  return out;
}
inline std::vector<uint8_t> buildBank(const std::vector<std::vector<uint8_t>> &documents) {
  std::vector<uint8_t> b = {'X', 'S', 'F', 'B'};
  auto put = [&](uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i))); };
  put(BankVersion); put(uint32_t(documents.size())); put(0);
  for (auto &d : documents) { put(uint32_t(d.size())); b.insert(b.end(), d.begin(), d.end()); while (b.size() % 4) b.push_back(0); }
  return b;
}
// Browser entries for the embedded bank. factoryIndex = position in the bank. A document
// without readable META is skipped (the packer refuses those, so this is belt and braces).
inline std::vector<Entry> bankEntries(const std::vector<BankSlice> &bank) {
  std::vector<Entry> out;
  for (size_t i = 0; i < bank.size(); ++i) {
    Entry e; e.source = Source::Factory; e.factoryIndex = int(i);
    if (!peekMeta(bank[i].data, bank[i].size, e.meta) || e.meta.name.empty()) continue;
    if (e.meta.pack.empty()) e.meta.pack = FactoryPack;
    if (e.meta.author.empty()) e.meta.author = "Phaos";
    out.push_back(std::move(e));
  }
  return out;
}

// RANDOM selects the embedded factory seed, even during the editable WIP
// phase when the browser presents only user copies. Category filtering and
// the seeded selection are independent of the current browser filters.
inline const BankSlice *randomFactorySeed(const std::vector<BankSlice> &bank, const std::string &category, uint64_t seed) {
  std::vector<int> pool;
  for (const auto &e : bankEntries(bank))
    if (category.empty() || CategoryNames[int(e.meta.category)] == category) pool.push_back(e.factoryIndex);
  if (pool.empty()) return nullptr;
  std::mt19937_64 r(seed);
  return &bank[size_t(pool[size_t(r() % pool.size())])];
}

// ---- Legacy pack ----
// Rough category from the historical patch name, so the hidden pack still filters sensibly.
inline Category legacyCategory(const std::string &name) {
  auto n = lower(name);
  auto has = [&](std::initializer_list<const char *> words) { for (auto *w : words) if (n.find(w) != std::string::npos) return true; return false; };
  if (has({"bass", "sub"})) return Category::Bass;
  if (has({"lead", "solo", "sync"})) return Category::Lead;
  if (has({"pad", "string", "choir", "sweep", "warm"})) return Category::Pad;
  if (has({"bell", "chime", "glock"})) return Category::BellMallet;
  if (has({"pluck", "harp", "clav", "key", "organ", "piano", "ep"})) return Category::KeysPluck;
  if (has({"brass", "horn"})) return Category::StringsBrass;
  if (has({"drum", "kick", "snare", "hat", "beat", "perc", "zap"})) return Category::PercussionHit;
  if (has({"noise", "wind", "fx", "space", "alien", "laser"})) return Category::SciFiFx;
  if (has({"default", "init"})) return Category::Template;
  return Category::Template;
}
// P needs .name (const char*). Separator records ("---- ...") are skipped. Historical names keep
// their full length (up to 30 chars; they already fit the header), unlike new names (24).
// factoryIndex = index into the historical table.
template <class P, size_t N> std::vector<Entry> legacyEntries(const P (&presets)[N]) {
  std::vector<Entry> out;
  for (size_t i = 0; i < N; ++i) {
    std::string name = presets[i].name ? presets[i].name : "";
    if (name.empty() || name.rfind("----", 0) == 0) continue;
    Entry e; e.source = Source::Factory; e.factoryIndex = int(i);
    for (auto &ch : name) if (ch == '_') ch = ' ';
    e.meta.name = name; e.meta.author = "Xsynth (historical)"; e.meta.pack = LegacyPack;
    e.meta.category = legacyCategory(name);
    std::array<uint8_t, 16> id{}; id[0] = 'L'; id[1] = 'G'; id[14] = uint8_t(i >> 8); id[15] = uint8_t(i); e.meta.id = uuidFromBytes(id); // stable across builds
    out.push_back(std::move(e));
  }
  return out;
}
// ---- WIP bank (phaos, 2026-12-06) ----
// Until phaos commits the factory set, every factory preset must stay fully editable:
// the embedded bank is copied once into "<library>/Factory (WIP)/" as ordinary user
// files (save over, rename, delete all allowed) and the read-only bank entries are not
// listed. Commit = copy the edited files into presets/factory, repack, set this false.
inline constexpr bool FactoryBankIsWip = true;
inline constexpr const char *WipFolder = "Factory (WIP)";
inline constexpr const char *WipSeededList = "seeded-ids.txt"; // ids already copied once
// Publish a complete copy without replacing an existing path. The portable
// implementation stages in an exclusively created directory and links the
// closed file; Windows production supplies its native atomic move equivalent.
// Unsupported filesystem operations fail closed and leave the seed unmarked.
using SeedWriter = bool (*)(const std::filesystem::path&, const uint8_t*, size_t);
inline bool seedFile(const std::filesystem::path &path, const uint8_t *data, size_t size) {
  namespace fs = std::filesystem; std::error_code ec;
  fs::path dir;
  for (int n = 1; n <= 999; ++n) {
    auto candidate = path; candidate += fs::u8path(".seed-stage-" + std::to_string(n));
    if (fs::create_directory(candidate, ec)) { dir = std::move(candidate); break; }
    if (ec) return false;
  }
  if (dir.empty()) return false;
  auto temp = dir / "data"; bool ok = false;
  {
    std::ofstream out(temp, std::ios::binary);
    if (out) { out.write(reinterpret_cast<const char *>(data), std::streamsize(size)); out.close(); ok = bool(out); }
  }
  if (ok) { fs::create_hard_link(temp, path, ec); ok = !ec; }
  fs::remove_all(dir, ec); // only the staging directory we created
  return ok;
}
inline bool seedIdAt(const std::filesystem::path &path, const std::string &id) {
  namespace fs = std::filesystem; std::error_code ec;
  if (!fs::is_regular_file(path, ec) || ec) return false;
  auto size = fs::file_size(path, ec); if (ec) return false;
  std::ifstream in(path, std::ios::binary); Meta m;
  auto read = [&](uint64_t at, size_t n, uint8_t *dest) { in.clear(); in.seekg(std::streamoff(at)); return bool(in.read(reinterpret_cast<char *>(dest), std::streamsize(n))); };
  return in && findMeta(size, read, m) && m.id == id;
}
// Copies bank presets whose id was never copied before. A preset the user deleted or
// renamed is not brought back. Returns how many files were written. If writing the
// marker failed after publishing, detect the already present id on a later startup
// instead of seeding a duplicate under the next suffix.
inline int seedWip(const std::filesystem::path &root, const std::vector<BankSlice> &bank, std::string (*stem)(const std::string &),
                   SeedWriter write = &seedFile, int limit = 999) {
  namespace fs = std::filesystem; std::error_code ec;
  if (root.empty() || !write) return 0;
  auto dir = root / fs::u8path(WipFolder); fs::create_directories(dir, ec); if (ec) return 0;
  auto list = dir / WipSeededList;
  std::set<std::string> seeded; { std::ifstream in(list); std::string line; while (std::getline(in, line)) if (!line.empty()) seeded.insert(line); }
  int written = 0;
  for (auto &slice : bank) {
    Meta m; if (!peekMeta(slice.data, slice.size, m) || m.id.empty() || seeded.count(m.id)) continue;
    auto base = stem(m.name); bool installed = false;
    for (int n = 1; n <= limit; ++n) {
      auto path = dir / fs::u8path(base + (n == 1 ? "" : " " + std::to_string(n)) + ".XseDev");
      bool exists = fs::exists(path, ec); if (ec) break;
      if (exists) {
        if (seedIdAt(path, m.id)) { installed = true; break; } // recover a missing marker
        continue;
      }
      if (write(path, slice.data, slice.size)) { ++written; installed = true; }
      else if (seedIdAt(path, m.id)) installed = true; // another instance won this name
      break; // if the write failed for another reason, do not guess or mark
    }
    if (!installed) continue;
    std::ofstream marker(list, std::ios::app); marker << m.id << '\n'; marker.close();
    seeded.insert(m.id); // avoid repeat attempts within this call, even if the marker failed
  }
  return written;
}
inline bool isLegacy(const Entry &e) { return e.source == Source::Factory && e.meta.pack == LegacyPack; }
} // namespace xs::presets
