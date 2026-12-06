// GPL-2.0-or-later. Writes the PLACEHOLDER factory presets used until the real
// factory set is authored: valid documents with metadata, so the embedding
// pipeline (presets/factory -> tools/pack_factory_presets.py -> assets/
// FactoryPresets.xsfb -> RCDATA) can be built and tested end to end.
// Usage: make_placeholder_presets <presets/factory folder>
#include "Core.h"
#include "PresetDocument.h"
#include "PresetLibrary.h"
#include <cstdio>
#include <fstream>
using namespace xs;
using namespace xs::presets;
int main(int argc, char **argv) {
  if (argc < 2) { std::fprintf(stderr, "usage: make_placeholder_presets <folder>\n"); return 2; }
  struct P { const char *file, *name; Category category; std::vector<std::string> tags; double cutoff, resonance; };
  const P list[] = {{"Placeholder Pad", "Placeholder Pad", Category::Pad, {"Warm"}, .35, .2},
                    {"Placeholder Lead", "Placeholder Lead", Category::Lead, {"Bright"}, .7, .35},
                    {"Placeholder Bass", "Placeholder Bass", Category::Bass, {"Dark"}, .25, .45},
                    {"Placeholder Sci-Fi", "Placeholder Sci-Fi", Category::SciFiFx, {"Alien"}, .55, .7}};
  int n = 0;
  for (auto &p : list) {
    State s = defaults(); s[21] = p.cutoff; s[22] = p.resonance; // VCF cutoff / resonance (DestinationParams)
    Meta m; std::array<uint8_t, 16> id{}; id[0] = 'P'; id[1] = 'H'; id[15] = uint8_t(++n); m.id = uuidFromBytes(id);
    m.name = p.name; m.author = "Phaos"; m.category = p.category; m.tags = p.tags; m.pack = FactoryPack;
    m.notes = "Placeholder until the factory set is authored."; m.created = m.modified = "2026-12-06";
    auto bytes = encodePreset(s, table::Document{}, m);
    std::ofstream out(std::string(argv[1]) + "/" + p.file + ".XseDev", std::ios::binary);
    out.write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size()));
    if (!out) return 1;
  }
  std::printf("wrote %d placeholder presets\n", n); return 0;
}
