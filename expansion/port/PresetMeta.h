// GPL-2.0-or-later. Preset metadata (name, author, based-on, category, tags, notes,
// performance hints, dates) and its META chunk payload. UI thread only; Windows-free.
// Design: preset manager design doc (sections 4-6).
#pragma once
#include "PresetJson.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <stdexcept>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
namespace xs::presets {
inline constexpr int FormatVersion = 1;
inline constexpr size_t MaxNameChars = 24;       // also limited by header pixel fit (fitsHeader)
inline constexpr size_t MaxAuthorChars = 48, MaxNotesChars = 500, MaxHintChars = 48;
inline constexpr size_t MaxTagChars = 16, MaxCustomTags = 8, MaxMetaBytes = 16384;

enum class Category : int { Pad, TextureDrone, SciFiFx, Lead, Bass, KeysPluck, BellMallet, SequenceArp, StringsBrass, PercussionHit, Template, Count };
inline constexpr const char *CategoryNames[] = {"Pad", "Texture / Drone", "Sci-Fi / FX", "Lead", "Bass", "Keys / Pluck",
                                                 "Bell / Mallet", "Sequence / Arp", "Strings / Brass", "Percussion / Hit", "Template"};
inline constexpr const char *CategoryKeys[] = {"pad", "texture", "scifi", "lead", "bass", "keys", "bell", "sequence", "strings", "percussion", "template"};
static_assert(sizeof CategoryNames / sizeof *CategoryNames == size_t(Category::Count));
static_assert(sizeof CategoryKeys / sizeof *CategoryKeys == size_t(Category::Count));

// Curated vocabulary, grouped as in the design (section 5). Order is display order.
struct TagGroup { const char *name; std::vector<const char *> tags; };
inline const std::vector<TagGroup> &curatedTags() {
  static const std::vector<TagGroup> groups = {
      {"Character", {"Dark", "Bright", "Warm", "Cold", "Glassy", "Metallic", "Gritty", "Clean", "Lush", "Thin", "Lo-fi", "Alien", "Organic"}},
      {"Motion", {"Evolving", "Static", "Rhythmic", "Pulsing", "Swelling", "Glitchy", "Slow attack"}},
      {"Mood", {"Cinematic", "Ambient", "Tense", "Dreamy", "Aggressive", "Retro", "Techno", "Synthwave", "IDM"}},
      {"Technique", {"Wavetable", "Morph", "XMOD", "Sync", "Unison", "Raster", "Distortion", "Mono", "Legato", "Arp-friendly"}},
      {"Control", {"Mod wheel", "Aftertouch", "Velocity", "Needs sustain"}}};
  return groups;
}

inline std::string lower(std::string s) { for (auto &c : s) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a'); return s; }
inline bool isCurated(const std::string &tag) {
  auto t = lower(tag);
  for (auto &g : curatedTags()) for (auto *c : g.tags) if (lower(c) == t) return true;
  return false;
}
// Returns the curated spelling for a tag typed in any case, or the trimmed input.
inline std::string canonicalTag(const std::string &tag) {
  auto t = lower(tag);
  for (auto &g : curatedTags()) for (auto *c : g.tags) if (lower(c) == t) return c;
  return tag;
}

// Number of UTF-8 code points; invalid sequences count as one each.
inline size_t utf8Length(const std::string &s) {
  size_t n = 0; for (unsigned char c : s) if ((c & 0xC0) != 0x80) ++n; return n;
}
inline bool validUtf8(const std::string &s) {
  size_t i = 0;
  while (i < s.size()) {
    unsigned char c = s[i]; int extra = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
    if (extra < 0 || i + size_t(extra) >= s.size()) return false;
    for (int k = 1; k <= extra; ++k) if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
    i += size_t(extra) + 1;
  }
  return true;
}
// Trims surrounding spaces, folds control characters to spaces and cuts to maxChars code points.
inline std::string clean(const std::string &in, size_t maxChars, bool allowNewlines = false) {
  std::string s;
  for (unsigned char c : in) s += (c < 0x20 && !(allowNewlines && c == '\n')) ? ' ' : char(c);
  if (!validUtf8(s)) { std::string ascii; for (unsigned char c : s) ascii += c < 0x80 ? char(c) : '?'; s = ascii; }
  size_t a = s.find_first_not_of(' '); if (a == std::string::npos) return {};
  s = s.substr(a, s.find_last_not_of(' ') - a + 1);
  size_t count = 0, i = 0;
  for (; i < s.size(); ++i) if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80 && count++ == maxChars) break;
  return s.substr(0, i);
}

struct Credit { std::string id, name, author; bool empty() const { return id.empty() && name.empty() && author.empty(); } };
struct Hints { std::string modWheel, aftertouch, velocity; };
struct Meta {
  int formatVersion = FormatVersion;
  std::string id;          // random UUID, set once at first save
  std::string name, author;
  Credit basedOn;
  Category category = Category::Template;
  std::vector<std::string> tags;
  std::string notes;
  Hints hints;
  std::string created, modified; // UTC, YYYY-MM-DD
  std::string pack;               // factory pack name; empty for user presets
};

// Applies every limit from the design: lengths, tag count, duplicate tags, canonical spelling.
inline Meta sanitized(Meta m) {
  m.name = clean(m.name, MaxNameChars); m.author = clean(m.author, MaxAuthorChars);
  m.notes = clean(m.notes, MaxNotesChars, true);
  m.hints.modWheel = clean(m.hints.modWheel, MaxHintChars); m.hints.aftertouch = clean(m.hints.aftertouch, MaxHintChars);
  m.hints.velocity = clean(m.hints.velocity, MaxHintChars);
  m.basedOn.name = clean(m.basedOn.name, MaxNameChars); m.basedOn.author = clean(m.basedOn.author, MaxAuthorChars);
  m.pack = clean(m.pack, MaxAuthorChars);
  std::vector<std::string> tags; size_t custom = 0;
  for (auto &raw : m.tags) {
    auto t = canonicalTag(clean(raw, MaxTagChars)); if (t.empty()) continue;
    if (std::any_of(tags.begin(), tags.end(), [&](const std::string &x) { return lower(x) == lower(t); })) continue;
    if (!isCurated(t) && custom++ >= MaxCustomTags) continue;
    tags.push_back(t);
  }
  m.tags = std::move(tags);
  if (int(m.category) < 0 || m.category >= Category::Count) m.category = Category::Template;
  return m;
}

// UUID v4 text from 16 caller-supplied random bytes (the editor uses BCryptGenRandom).
inline std::string uuidFromBytes(std::array<uint8_t, 16> b) {
  b[6] = uint8_t((b[6] & 0x0F) | 0x40); b[8] = uint8_t((b[8] & 0x3F) | 0x80);
  static const char *hex = "0123456789abcdef"; std::string s;
  for (int i = 0; i < 16; ++i) { if (i == 4 || i == 6 || i == 8 || i == 10) s += '-'; s += hex[b[i] >> 4]; s += hex[b[i] & 15]; }
  return s;
}
inline bool validUuid(const std::string &s) {
  if (s.size() != 36) return false;
  for (size_t i = 0; i < 36; ++i) {
    bool dash = i == 8 || i == 13 || i == 18 || i == 23;
    if (dash ? s[i] != '-' : !std::isxdigit(static_cast<unsigned char>(s[i]))) return false;
  }
  return true;
}

// Saving a preset: a new id, the previous preset credited as "based on" unless it was
// the user's own file being overwritten. A factory or other-author source is never lost.
inline Meta derive(const Meta &source, const std::string &newId, const std::string &author, const std::string &today, bool overwriteOwn) {
  Meta m = source;
  if (overwriteOwn) { m.modified = today; return sanitized(m); }
  m.id = newId; m.author = author; m.created = m.modified = today; m.pack.clear();
  if (!source.name.empty() || !source.id.empty())
    m.basedOn = source.basedOn.empty() || source.author != author ? Credit{source.id, source.name, source.author} : source.basedOn;
  return sanitized(m);
}

inline json::Value toJson(const Meta &in) {
  auto m = sanitized(in); using json::Value;
  auto o = Value::object();
  o.set("format", Value::num(m.formatVersion));
  o.set("id", Value::str(m.id)); o.set("name", Value::str(m.name)); o.set("author", Value::str(m.author));
  if (!m.basedOn.empty()) { auto b = Value::object(); b.set("id", Value::str(m.basedOn.id)); b.set("name", Value::str(m.basedOn.name)); b.set("author", Value::str(m.basedOn.author)); o.set("basedOn", b); }
  o.set("category", Value::str(CategoryKeys[int(m.category)]));
  auto t = Value::array(); for (auto &x : m.tags) t.items.push_back(Value::str(x)); o.set("tags", t);
  if (!m.notes.empty()) o.set("notes", Value::str(m.notes));
  auto h = Value::object();
  if (!m.hints.modWheel.empty()) h.set("modWheel", Value::str(m.hints.modWheel));
  if (!m.hints.aftertouch.empty()) h.set("aftertouch", Value::str(m.hints.aftertouch));
  if (!m.hints.velocity.empty()) h.set("velocity", Value::str(m.hints.velocity));
  if (!h.members.empty()) o.set("hints", h);
  if (!m.created.empty()) o.set("created", Value::str(m.created));
  if (!m.modified.empty()) o.set("modified", Value::str(m.modified));
  if (!m.pack.empty()) o.set("pack", Value::str(m.pack));
  return o;
}
// Unknown keys are ignored; wrong types fall back to defaults; limits are re-applied.
inline bool fromJson(const json::Value &o, Meta &out) {
  if (o.kind != json::Value::Kind::Object) return false;
  Meta m;
  if (auto *f = o.get("format")) { if (f->kind != json::Value::Kind::Number || f->number < 1) return false; m.formatVersion = int(f->number); }
  m.id = o.string("id"); if (!m.id.empty() && !validUuid(m.id)) m.id.clear();
  m.name = o.string("name"); m.author = o.string("author");
  if (auto *b = o.get("basedOn")) m.basedOn = {b->string("id"), b->string("name"), b->string("author")};
  auto key = o.string("category");
  for (int i = 0; i < int(Category::Count); ++i) if (key == CategoryKeys[i]) m.category = Category(i);
  if (auto *t = o.get("tags"); t && t->kind == json::Value::Kind::Array)
    for (auto &x : t->items) if (x.kind == json::Value::Kind::String) m.tags.push_back(x.text);
  m.notes = o.string("notes");
  if (auto *h = o.get("hints")) m.hints = {h->string("modWheel"), h->string("aftertouch"), h->string("velocity")};
  m.created = o.string("created"); m.modified = o.string("modified"); m.pack = o.string("pack");
  out = sanitized(m); out.formatVersion = m.formatVersion; return true;
}

// META chunk payload: UTF-8 JSON, at most MaxMetaBytes.
inline std::vector<uint8_t> encodeMeta(const Meta &m) {
  auto text = json::write(toJson(m));
  if (text.size() > MaxMetaBytes) throw std::runtime_error("preset metadata exceeds 16 KiB");
  return {text.begin(), text.end()};
}
inline bool decodeMeta(const uint8_t *p, size_t n, Meta &out) {
  if (n == 0 || n > MaxMetaBytes) return false;
  json::Value v; if (!json::parse(std::string(reinterpret_cast<const char *>(p), n), v, MaxMetaBytes)) return false;
  return fromJson(v, out);
}

// META lives as a sub-chunk of the XSED7 "\x80EDT" editor container (EditorData.h):
//   EDT payload: u32 version(1), u32 count, then {char[4] type, u16 version, u16 0,
//   u32 length, bytes, pad to 4}. META is sub-chunk version 1, UTF-8 JSON.
inline constexpr uint16_t MetaChunkVersion = 1;
inline constexpr size_t MaxEditPeekBytes = 112 * 1024; // == documentState::MaxEditBytes
inline uint32_t le32(const uint8_t *p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
// Finds META inside an EDT payload. False when absent or malformed.
inline bool metaFromEdit(const uint8_t *p, size_t n, Meta &out) {
  if (n < 8 || le32(p) != 1) return false;
  uint32_t count = le32(p + 4); size_t at = 8;
  for (uint32_t c = 0; c < count && c < 64; ++c) {
    if (n - at < 12) return false;
    const uint8_t *type = p + at; uint16_t version = uint16_t(p[at + 4] | (p[at + 5] << 8)); size_t len = le32(p + at + 8); at += 12;
    if (len > n - at) return false;
    if (!std::memcmp(type, "META", 4) && version == MetaChunkVersion) return decodeMeta(p + at, len, out);
    at += len; at = (at + 3) & ~size_t(3); if (at > n) return false;
  }
  return false;
}
// Reads only META from an .XseDev document (header 'XSED', chunk count at byte 20,
// chunks from byte 32, 4-byte aligned). `read(offset, bytes, dest)` fetches bytes, so a
// file reader can skip the large UTBL chunks without reading them.
template <class Read> bool findMeta(uint64_t size, Read &&read, Meta &out) {
  uint8_t head[32];
  if (size < 32 || !read(0, 32, head) || std::memcmp(head, "XSED", 4)) return false;
  uint32_t count = le32(head + 20); uint64_t at = 32;
  for (uint32_t c = 0; c < count && c < 64; ++c) {
    uint8_t ch[8]; if (size - at < 8 || !read(at, 8, ch)) return false;
    uint64_t len = le32(ch + 4); at += 8; if (len > size - at) return false;
    if (!std::memcmp(ch, "\x80" "EDT", 4)) {
      if (len > MaxEditPeekBytes) return false;
      std::vector<uint8_t> edit(static_cast<size_t>(len)); if (len && !read(at, size_t(len), edit.data())) return false;
      return metaFromEdit(edit.data(), edit.size(), out);
    }
    at += len; at = (at + 3) & ~uint64_t(3); if (at > size) return false;
  }
  return false;
}
inline bool peekMeta(const uint8_t *b, size_t size, Meta &out) {
  return findMeta(size, [&](uint64_t at, size_t n, uint8_t *dest) { if (at > size || n > size - at) return false; std::memcpy(dest, b + at, n); return true; }, out);
}
} // namespace xs::presets
