// GPL-2.0-or-later. Preset library: index, search, faceted filters, sort, favourites,
// recent list and the user library file. UI thread / background scan only; Windows-free.
// Design: preset manager design doc (sections 3, 7, 8).
#pragma once
#include "PresetMeta.h"
#include <filesystem>
#include <fstream>
#include <cstdlib>
#include <map>
#include <set>
namespace xs::presets {
enum class Source { Factory, User };
enum class Scope { All, Factory, User };
enum class Sort { Name, Category, Author, DateAdded, Recent };
inline constexpr const char *UserPack = "User";
inline constexpr const char *FactoryPack = "Xsynth 2000 Factory";
inline constexpr const char *LegacyPack = "Legacy";  // hidden until picked in the PACK facet
inline constexpr size_t MaxRecent = 32;

struct Entry {
  Meta meta;
  Source source = Source::User;
  std::string path;   // user: path relative to the library folder, '/' separated; factory: empty
  int factoryIndex = -1;
  // Pack facet: the factory pack, or "User" / "User / <subfolder>".
  std::string pack() const {
    if (source == Source::Factory) return meta.pack.empty() ? "Factory" : meta.pack;
    auto slash = path.rfind('/');
    return slash == std::string::npos ? UserPack : std::string(UserPack) + " / " + path.substr(0, slash);
  }
};

struct Query {
  std::string text;
  Scope scope = Scope::All;
  bool favouritesOnly = false;
  int category = -1;                 // -1 = any
  std::set<std::string> authors;     // OR inside the group; empty = any
  std::set<std::string> packs;       // OR inside the group; empty = any
  std::set<std::string> tags;        // AND: every selected tag must be present
  Sort sort = Sort::Name;
};

// Search text: every word must match. a:word author, #word tag, c:word category; plain
// words match name, author, tags, category, notes and pack. Case-insensitive substrings.
struct Term { char field = 0; std::string word; };
inline std::vector<Term> parseSearch(const std::string &text) {
  std::vector<Term> terms; std::string w;
  auto flush = [&] {
    if (w.empty()) return;
    Term t; auto l = lower(w);
    if (l.size() > 2 && l[1] == ':' && (l[0] == 'a' || l[0] == 'c')) { t.field = l[0]; t.word = l.substr(2); }
    else if (l.size() > 1 && l[0] == '#') { t.field = '#'; t.word = l.substr(1); }
    else t.word = l;
    if (!t.word.empty()) terms.push_back(t);
    w.clear();
  };
  for (char c : text) { if (c == ' ' || c == '\t') flush(); else w += c; }
  flush(); return terms;
}
// Every term must hit: plain words search name, author, tags, category and `rest` (notes,
// pack); a:author, #tag and c:category search one field. Shared with the arp browser.
inline bool matchTerms(const std::vector<Term> &terms, const std::string &name, const std::string &author, const std::string &category,
                       const std::vector<std::string> &tags, const std::string &rest) {
  auto has = [](const std::string &hay, const std::string &w) { return lower(hay).find(w) != std::string::npos; };
  for (auto &t : terms) {
    bool tagHit = std::any_of(tags.begin(), tags.end(), [&](const std::string &x) { return has(x, t.word); });
    bool ok = t.field == 'a' ? has(author, t.word) : t.field == 'c' ? has(category, t.word) : t.field == '#' ? tagHit
            : has(name, t.word) || has(author, t.word) || tagHit || has(category, t.word) || has(rest, t.word);
    if (!ok) return false;
  }
  return true;
}

class Library {
public:
  std::vector<Entry> entries;
  std::set<std::string> favourites;  // by preset id
  std::vector<std::string> recent;   // by preset id, most recent first
  std::string author;                // remembered author for the save sheet
  std::string folder;                // library folder override; empty = default

  bool isFavourite(const Entry &e) const { return !e.meta.id.empty() && favourites.count(e.meta.id); }
  void setFavourite(const Entry &e, bool on) { if (e.meta.id.empty()) return; if (on) favourites.insert(e.meta.id); else favourites.erase(e.meta.id); }
  void touch(const std::string &id) {
    if (id.empty()) return;
    recent.erase(std::remove(recent.begin(), recent.end(), id), recent.end());
    recent.insert(recent.begin(), id); if (recent.size() > MaxRecent) recent.resize(MaxRecent);
  }

  enum Facet { None, CategoryFacet, AuthorFacet, PackFacet };
  bool matches(const Entry &e, const Query &q, const std::vector<Term> &terms, Facet skip = None) const {
    if (q.scope == Scope::Factory && e.source != Source::Factory) return false;
    if (q.scope == Scope::User && e.source != Source::User) return false;
    if (q.favouritesOnly && !isFavourite(e)) return false;
    if (skip != CategoryFacet && q.category >= 0 && int(e.meta.category) != q.category) return false;
    if (skip != AuthorFacet && !q.authors.empty() && !q.authors.count(e.meta.author)) return false;
    if (skip != PackFacet && !q.packs.empty() && !q.packs.count(e.pack())) return false;
    if (skip != PackFacet && e.source == Source::Factory && e.meta.pack == LegacyPack && !q.packs.count(LegacyPack)) return false;
    for (auto &t : q.tags)
      if (std::none_of(e.meta.tags.begin(), e.meta.tags.end(), [&](const std::string &x) { return lower(x) == lower(t); })) return false;
    return matchTerms(terms, e.meta.name, e.meta.author, CategoryNames[int(e.meta.category)], e.meta.tags, e.meta.notes + "\n" + e.pack());
  }

  // Indices into entries, filtered and sorted. The browser list and the header arrows use this.
  std::vector<int> results(const Query &q) const {
    auto terms = parseSearch(q.text); std::vector<int> out;
    for (int i = 0; i < int(entries.size()); ++i) if (matches(entries[size_t(i)], q, terms)) out.push_back(i);
    auto name = [&](int i) { return lower(entries[size_t(i)].meta.name); };
    auto rank = [&](int i) { auto f = std::find(recent.begin(), recent.end(), entries[size_t(i)].meta.id); return f == recent.end() ? recent.size() : size_t(f - recent.begin()); };
    std::stable_sort(out.begin(), out.end(), [&](int a, int b) {
      const auto &x = entries[size_t(a)].meta, &y = entries[size_t(b)].meta;
      switch (q.sort) {
      case Sort::Category: if (x.category != y.category) return x.category < y.category; break;
      case Sort::Author: if (lower(x.author) != lower(y.author)) return lower(x.author) < lower(y.author); break;
      case Sort::DateAdded: if (x.created != y.created) return x.created > y.created; break;
      case Sort::Recent: if (rank(a) != rank(b)) return rank(a) < rank(b); break;
      case Sort::Name: break;
      }
      return name(a) < name(b);
    });
    return out;
  }

  // Facet counts: each group is counted with every other filter applied but its own,
  // so the numbers say what you would get by picking that row.
  std::array<int, size_t(Category::Count)> categoryCounts(const Query &q) const {
    std::array<int, size_t(Category::Count)> n{}; auto terms = parseSearch(q.text);
    for (auto &e : entries) if (matches(e, q, terms, CategoryFacet)) ++n[size_t(e.meta.category)];
    return n;
  }
  std::map<std::string, int> authorCounts(const Query &q) const {
    std::map<std::string, int> n; auto terms = parseSearch(q.text);
    for (auto &e : entries) if (!e.meta.author.empty() && matches(e, q, terms, AuthorFacet)) ++n[e.meta.author];
    return n;
  }
  std::map<std::string, int> packCounts(const Query &q) const {
    std::map<std::string, int> n; auto terms = parseSearch(q.text);
    for (auto &e : entries) if (matches(e, q, terms, PackFacet)) ++n[e.pack()];
    return n;
  }
  int find(const std::string &id) const {
    if (id.empty()) return -1;
    for (int i = 0; i < int(entries.size()); ++i) if (entries[size_t(i)].meta.id == id) return i;
    return -1;
  }

  // User library file (favourites, recent, remembered author, folder override).
  std::string saveSettings() const {
    using json::Value; auto o = Value::object(); o.set("format", Value::num(1));
    auto f = Value::array(); for (auto &id : favourites) f.items.push_back(Value::str(id)); o.set("favourites", f);
    auto r = Value::array(); for (auto &id : recent) r.items.push_back(Value::str(id)); o.set("recent", r);
    o.set("author", Value::str(author)); o.set("folder", Value::str(folder));
    return json::write(o);
  }
  bool loadSettings(const std::string &text) {
    json::Value o; if (!json::parse(text, o) || o.kind != json::Value::Kind::Object) return false;
    favourites.clear(); recent.clear();
    if (auto *f = o.get("favourites"); f && f->kind == json::Value::Kind::Array)
      for (auto &x : f->items) if (x.kind == json::Value::Kind::String && validUuid(x.text)) favourites.insert(x.text);
    if (auto *r = o.get("recent"); r && r->kind == json::Value::Kind::Array)
      for (auto &x : r->items) if (x.kind == json::Value::Kind::String && validUuid(x.text) && recent.size() < MaxRecent) recent.push_back(x.text);
    author = clean(o.string("author"), MaxAuthorChars); folder = o.string("folder");
    return true;
  }
};

// Next/previous preset within the current list, wrapping. -1 when the list is empty.
// When the current preset is not in the list, +1 goes to the first and -1 to the last.
inline int step(const std::vector<int> &list, int current, int direction) {
  if (list.empty()) return -1;
  auto at = std::find(list.begin(), list.end(), current);
  if (at == list.end()) return direction > 0 ? list.front() : list.back();
  int i = int(at - list.begin()) + (direction > 0 ? 1 : -1), n = int(list.size());
  return list[size_t((i % n + n) % n)];
}

// ---- Scanning a user folder (background thread). ----
struct CachedFile { uint64_t size = 0; int64_t mtime = 0; Meta meta; };
using ScanCache = std::map<std::string, CachedFile>; // key: relative path

inline Meta metaFromFileName(const std::filesystem::path &file) {
  Meta m; m.name = clean(file.stem().u8string(), MaxNameChars); return m;
}
inline bool isPresetFile(const std::filesystem::path &p) {
  auto e = lower(p.extension().u8string()); return e == ".xsedev";
}
// Rebuilds the user entries from disk, reading only files that changed since `cache`.
inline std::vector<Entry> scanUser(const std::filesystem::path &root, ScanCache &cache) {
  namespace fs = std::filesystem; std::vector<Entry> out; ScanCache next; std::error_code ec;
  if (!fs::is_directory(root, ec)) { cache.clear(); return out; }
  for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
    if (it.depth() > 4) { it.disable_recursion_pending(); continue; }
    if (!it->is_regular_file(ec) || !isPresetFile(it->path())) continue;
    auto rel = fs::relative(it->path(), root, ec).generic_u8string(); if (ec) { ec.clear(); continue; }
    CachedFile file; file.size = it->file_size(ec); if (ec) { ec.clear(); continue; }
    file.mtime = int64_t(it->last_write_time(ec).time_since_epoch().count()); if (ec) { ec.clear(); continue; }
    auto hit = cache.find(rel);
    if (hit != cache.end() && hit->second.size == file.size && hit->second.mtime == file.mtime) file.meta = hit->second.meta;
    else {
      // Seeks over the wavetable chunks: only the header, chunk headers and EDT are read.
      std::ifstream in(it->path(), std::ios::binary);
      auto read = [&](uint64_t at, size_t n, uint8_t *dest) { in.clear(); in.seekg(std::streamoff(at)); return bool(in.read(reinterpret_cast<char *>(dest), std::streamsize(n))); };
      if (!in || !findMeta(file.size, read, file.meta)) file.meta = metaFromFileName(it->path());
    }
    next[rel] = file;
    Entry e; e.meta = file.meta; e.source = Source::User; e.path = rel; out.push_back(std::move(e));
  }
  cache = std::move(next); return out;
}

// Index cache file: { "format":1, "files": { "<rel>": {"size":n,"mtime":n,"meta":{...}} } }
inline std::string saveCache(const ScanCache &cache) {
  using json::Value; auto o = Value::object(); o.set("format", Value::num(1)); auto files = Value::object();
  for (auto &[rel, f] : cache) { auto v = Value::object(); v.set("size", Value::num(double(f.size))); v.set("mtime", Value::str(std::to_string(f.mtime))); v.set("meta", toJson(f.meta)); files.set(rel, v); }
  o.set("files", files); return json::write(o);
}
inline ScanCache loadCache(const std::string &text) {
  ScanCache cache; json::Value o;
  if (!json::parse(text, o, size_t(64) << 20)) return cache;
  auto *files = o.get("files"); if (!files || files->kind != json::Value::Kind::Object) return cache;
  for (auto &[rel, v] : files->members) {
    auto *s = v.get("size"); auto *t = v.get("mtime"); auto *m = v.get("meta"); CachedFile f;
    if (!s || !t || !m || s->kind != json::Value::Kind::Number || t->kind != json::Value::Kind::String || !fromJson(*m, f.meta)) continue;
    char *stop = nullptr; long long mt = std::strtoll(t->text.c_str(), &stop, 10); if (!stop || *stop || t->text.empty()) continue;
    f.size = uint64_t(s->number); f.mtime = int64_t(mt); cache[rel] = f;
  }
  return cache;
}
} // namespace xs::presets
