// GPL-2.0-or-later. Preset metadata and library tests: JSON, META chunk, limits,
// based-on, search/filter/sort/facets, favourites, settings, scan cache. No Windows.
#include "PresetLibrary.h"
#include <cstdio>
#include <iostream>
#include <stdexcept>
using namespace xs::presets;
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }

static std::string id(int n) { std::array<uint8_t, 16> b{}; b[15] = uint8_t(n); b[0] = 0xA0; return uuidFromBytes(b); }
static Entry factory(const char *name, Category c, std::vector<std::string> tags, int n, const char *pack = "Xsynth 2000 Factory", const char *author = "Phaos") {
  Entry e; e.source = Source::Factory; e.meta.name = name; e.meta.author = author; e.meta.category = c; e.meta.tags = tags;
  e.meta.id = id(n); e.meta.pack = pack; e.meta.created = "2026-12-" + std::to_string(10 + n); return e;
}
// "\x80EDT" editor container payload (EditorData.h layout) holding the given sub-chunks.
static std::vector<uint8_t> editPayload(const std::vector<std::pair<std::string, std::vector<uint8_t>>> &subs, uint16_t version = 1) {
  std::vector<uint8_t> b; auto put = [&](uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i))); };
  put(1); put(uint32_t(subs.size()));
  for (auto &[name, p] : subs) { b.insert(b.end(), name.begin(), name.end()); b.push_back(uint8_t(version)); b.push_back(uint8_t(version >> 8)); b.push_back(0); b.push_back(0);
    put(uint32_t(p.size())); b.insert(b.end(), p.begin(), p.end()); while (b.size() % 4) b.push_back(0); }
  return b;
}
static const std::string EDT = std::string("\x80") + "EDT";
// Minimal XSED container with the given chunks, laid out like encodeDocument().
static std::vector<uint8_t> container(const std::vector<std::pair<std::string, std::vector<uint8_t>>> &chunks) {
  std::vector<uint8_t> b = {'X', 'S', 'E', 'D'}; b.resize(32, 0);
  auto put = [&](uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i))); };
  for (auto &[name, p] : chunks) { b.insert(b.end(), name.begin(), name.end()); put(uint32_t(p.size())); b.insert(b.end(), p.begin(), p.end()); while (b.size() % 4) b.push_back(0); }
  uint32_t n = uint32_t(chunks.size()); for (int i = 0; i < 4; ++i) b[20 + i] = uint8_t(n >> (8 * i));
  return b;
}

int main() {
  // JSON
  {
    json::Value v;
    check(json::parse(R"({"a":[1,2.5,"x\u00e9\ud83d\ude00"],"b":{"c":true,"d":null}})", v), "json parses nested values");
    check(v.get("a")->items[2].text == "x\xC3\xA9\xF0\x9F\x98\x80", "json decodes \\u escapes and surrogate pairs");
    check(json::write(v) == "{\"a\":[1,2.5,\"x\xC3\xA9\xF0\x9F\x98\x80\"],\"b\":{\"c\":true,\"d\":null}}", "json writes back stably");
    for (const char *bad : {"", "{", "[1,]", "{\"a\" 1}", "\"\\x\"", "01x", "[1] 2", "\"\\udc00\"", "\"a\nb\""})
      check(!json::parse(bad, v), bad);
    std::string deep(40, '['); deep += std::string(40, ']'); check(!json::parse(deep, v), "json rejects excessive depth");
  }
  // Limits and cleaning
  {
    Meta m; m.name = "  An Extremely Long Preset Name Indeed  "; m.author = "someone"; m.notes = "line\nnext\ttab";
    m.tags = {"evolving", "EVOLVING", "Alien", "c1", "c2", "c3", "c4", "c5", "c6", "c7", "c8", "c9", ""};
    auto s = sanitized(m);
    check(utf8Length(s.name) == MaxNameChars && s.name == "An Extremely Long Preset", "name cut to 24 characters after trimming");
    check(s.notes == "line\nnext tab", "notes keep newlines, fold other control characters");
    check(s.tags.size() == 2 + MaxCustomTags && s.tags[0] == "Evolving", "tags: canonical spelling, no duplicates, 4 custom max");
    check(utf8Length(clean("\xC3\xA9\xC3\xA9\xC3\xA9", 2)) == 2, "cut counts UTF-8 code points");
    check(clean("\xFF\xFEok", 10) == "??ok", "invalid UTF-8 is replaced, not passed through");
    check(validUuid(id(1)) && id(1)[14] == '4' && !validUuid("not-a-uuid"), "uuid v4 formatting and validation");
  }
  // META round trip and container peek
  {
    Meta m; m.id = id(7); m.name = "Dyson Swarm"; m.author = "Phaos"; m.category = Category::Pad; m.tags = {"Evolving", "Alien", "Morph"};
    m.notes = "Swarm"; m.hints.modWheel = "density + brightness"; m.created = "2026-12-20"; m.pack = "Xsynth 2000 Factory";
    m.basedOn = {id(3), "Older", "Someone"};
    auto payload = encodeMeta(m); Meta back;
    check(decodeMeta(payload.data(), payload.size(), back), "META decodes");
    check(back.name == m.name && back.author == m.author && back.category == m.category && back.tags == m.tags && back.notes == m.notes &&
          back.hints.modWheel == m.hints.modWheel && back.created == m.created && back.pack == m.pack && back.id == m.id &&
          back.basedOn.name == "Older" && back.basedOn.author == "Someone", "META round trip keeps every field");
    auto doc = container({{"PARM", std::vector<uint8_t>(16, 0)}, {"UMAP", {}}, {"UTBL", std::vector<uint8_t>(4000, 7)},
                          {EDT, editPayload({{"DRAW", std::vector<uint8_t>(10, 1)}, {"META", payload}})}});
    Meta peeked; check(peekMeta(doc.data(), doc.size(), peeked) && peeked.name == "Dyson Swarm", "peekMeta finds META inside EDT after other chunks");
    auto topLevel = container({{"PARM", std::vector<uint8_t>(16, 0)}, {"META", payload}}); check(!peekMeta(topLevel.data(), topLevel.size(), peeked), "META only counts inside EDT");
    auto wrongVersion = container({{EDT, editPayload({{"META", payload}}, 2)}}); check(!peekMeta(wrongVersion.data(), wrongVersion.size(), peeked), "unknown META version is skipped");
    auto noMeta = container({{EDT, editPayload({{"DRAW", std::vector<uint8_t>(10, 1)}})}}); check(!peekMeta(noMeta.data(), noMeta.size(), peeked), "EDT without META -> false");
    auto badEdit = doc; badEdit[badEdit.size() - payload.size() - 4] ^= 0xff; Meta scratch; peekMeta(badEdit.data(), badEdit.size(), scratch); // must not crash
    auto none = container({{"PARM", std::vector<uint8_t>(16, 0)}}); check(!peekMeta(none.data(), none.size(), peeked), "no META -> false");
    auto cut = doc; cut.resize(40); check(!peekMeta(cut.data(), cut.size(), peeked), "truncated document -> false");
    std::string junk = "{\"format\":1,\"name\":\"X\",\"category\":\"nope\",\"tags\":[1,\"Dark\"],\"future\":{\"k\":1}}";
    check(decodeMeta(reinterpret_cast<const uint8_t *>(junk.data()), junk.size(), back) && back.category == Category::Template && back.tags == std::vector<std::string>{"Dark"},
          "unknown keys ignored, bad values fall back");
    std::string future = "{\"format\":0}"; check(!decodeMeta(reinterpret_cast<const uint8_t *>(future.data()), future.size(), back), "format below 1 rejected");
  }
  // Based-on
  {
    Meta f; f.id = id(1); f.name = "Dyson Swarm"; f.author = "Phaos"; f.pack = "Xsynth 2000 Factory";
    auto mine = derive(f, id(2), "someone", "2026-12-21", false);
    check(mine.id == id(2) && mine.author == "someone" && mine.pack.empty() && mine.basedOn.id == id(1) && mine.basedOn.author == "Phaos", "save as new credits the source");
    auto again = derive(mine, id(3), "someone", "2026-12-22", false);
    check(again.basedOn.id == id(1), "a copy of my own copy keeps the original credit");
    auto over = derive(mine, id(9), "someone", "2026-12-23", true);
    check(over.id == id(2) && over.modified == "2026-12-23" && over.created == "2026-12-21", "overwriting my own keeps id and created date");
    auto other = derive(mine, id(4), "guest", "2026-12-24", false);
    check(other.basedOn.id == id(2) && other.basedOn.author == "someone", "another author's copy credits the direct source");
  }
  // Library: search, filters, facets, sort, step, favourites
  {
    Library lib;
    lib.entries = {factory("Dyson Swarm", Category::Pad, {"Evolving", "Alien", "Morph"}, 1),
                   factory("Cryo Choir", Category::Pad, {"Evolving", "Cold"}, 2),
                   factory("Ion Tether", Category::Bass, {"Rhythmic", "Alien"}, 3),
                   factory("bell", Category::BellMallet, {}, 4, "Legacy (1999 / DSSI)", "Steve J. Brookes")};
    Entry user; user.meta.name = "My Pad"; user.meta.author = "someone"; user.meta.category = Category::Pad; user.meta.id = id(5); user.path = "Live set/My Pad.XseDev";
    user.meta.tags = {"Evolving"}; user.meta.created = "2026-12-30"; lib.entries.push_back(user);
    auto names = [&](const Query &q) { std::string s; for (int i : lib.results(q)) s += lib.entries[size_t(i)].meta.name + ","; return s; };
    Query q; check(names(q) == "bell,Cryo Choir,Dyson Swarm,Ion Tether,My Pad,", "default sort by name, case-insensitive");
    q.text = "#alien"; check(names(q) == "Dyson Swarm,Ion Tether,", "tag search");
    q.text = "a:brookes"; check(names(q) == "bell,", "author search");
    q.text = "c:pad swarm"; check(names(q) == "Dyson Swarm,", "category + word search, all words must match");
    q.text = "live"; check(names(q) == "My Pad,", "pack/folder text matches");
    q = {}; q.tags = {"Evolving", "Alien"}; check(names(q) == "Dyson Swarm,", "selected tags are AND");
    q = {}; q.authors = {"Phaos", "Steve J. Brookes"}; check(names(q) == "bell,Cryo Choir,Dyson Swarm,Ion Tether,", "authors are OR");
    q = {}; q.scope = Scope::User; check(names(q) == "My Pad,", "user scope");
    q = {}; q.category = int(Category::Pad);
    auto cc = lib.categoryCounts(q); check(cc[size_t(Category::Pad)] == 3 && cc[size_t(Category::Bass)] == 1, "category counts ignore the category filter");
    auto ac = lib.authorCounts(q); check(ac["Phaos"] == 2 && ac["someone"] == 1 && !ac.count("Steve J. Brookes"), "author counts respect the category filter");
    auto pc = lib.packCounts({}); check(pc["User / Live set"] == 1 && pc["Xsynth 2000 Factory"] == 3, "pack facet names user subfolders");
    q = {}; q.sort = Sort::DateAdded; check(names(q) == "My Pad,bell,Ion Tether,Cryo Choir,Dyson Swarm,", "sort by date added, newest first");
    q = {}; q.sort = Sort::Category; check(lib.entries[size_t(lib.results(q).front())].meta.category == Category::Pad, "sort by category");
    lib.touch(id(3)); lib.touch(id(1)); q = {}; q.sort = Sort::Recent; check(names(q).rfind("Dyson Swarm,Ion Tether,", 0) == 0, "recent sort, most recent first");
    lib.setFavourite(lib.entries[1], true); q = {}; q.favouritesOnly = true; check(names(q) == "Cryo Choir,", "favourites only");
    q = {}; q.category = int(Category::Pad); auto list = lib.results(q);
    check(step(list, list.back(), +1) == list.front() && step(list, list.front(), -1) == list.back(), "arrows wrap inside the filtered list");
    check(step(list, 2, +1) == list.front() && step({}, 0, 1) == -1, "arrows from outside the list / empty list");
    auto text = lib.saveSettings(); Library other; check(other.loadSettings(text) && other.favourites == lib.favourites && other.recent == lib.recent, "settings round trip");
    check(!other.loadSettings("[]"), "settings must be an object");
  }
  // Scan + cache on a temporary folder
  {
    namespace fs = std::filesystem;
    auto root = fs::temp_directory_path() / "xsynth-preset-scan-test"; fs::remove_all(root); fs::create_directories(root / "Sub");
    Meta m; m.name = "Scanned"; m.author = "someone"; m.id = id(8); m.category = Category::Lead;
    auto doc = container({{"PARM", std::vector<uint8_t>(8, 0)}, {"UTBL", std::vector<uint8_t>(200000, 3)}, {EDT, editPayload({{"META", encodeMeta(m)}})}});
    { std::ofstream(root / "Sub" / "a.XseDev", std::ios::binary).write(reinterpret_cast<const char *>(doc.data()), std::streamsize(doc.size())); }
    { std::ofstream(root / "Plain Name.xsedev", std::ios::binary) << "XSED-not-really"; }
    { std::ofstream(root / "ignore.txt") << "x"; }
    ScanCache cache; auto found = scanUser(root, cache);
    std::sort(found.begin(), found.end(), [](const Entry &a, const Entry &b) { return a.path < b.path; });
    check(found.size() == 2 && found[0].meta.name == "Plain Name" && found[1].meta.name == "Scanned" && found[1].path == "Sub/a.XseDev" && found[1].pack() == "User / Sub",
          "scan reads META, falls back to the file name, skips other files");
    auto restored = loadCache(saveCache(cache)); check(restored.size() == 2 && restored["Sub/a.XseDev"].meta.category == Category::Lead &&
                                                     restored["Sub/a.XseDev"].mtime == cache["Sub/a.XseDev"].mtime, "cache round trip keeps exact mtime");
    restored["Sub/a.XseDev"].meta.name = "From cache"; auto again = scanUser(root, restored);
    check(std::any_of(again.begin(), again.end(), [](const Entry &e) { return e.meta.name == "From cache"; }), "unchanged files come from the cache");
    fs::remove_all(root);
  }
  if (failures) { std::cerr << failures << " failure(s)\n"; return 1; }
  std::cout << "preset library tests passed\n"; return 0;
}
