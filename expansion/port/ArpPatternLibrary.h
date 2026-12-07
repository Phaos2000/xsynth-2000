// GPL-2.0-or-later. UI-thread ARP template catalog. A template contains one
// versioned slot, never the other three slots, transport state or a learned chord.
#pragma once
#include "ArpState.h"
#include "PresetJson.h"
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <set>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace xs::arp::library {
namespace fs = std::filesystem;
namespace json = xs::presets::json;
struct Entry {
  std::string name, category, author;
  std::vector<std::string> tags;
  Pattern pattern;
  bool user = false;
  fs::path file;
};

inline int digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}
inline constexpr char Hex[] = "0123456789ABCDEF";
inline bool validName(const std::string &name) {
  if (name.empty() || name.front() == ' ' || name.back() == ' ') return false;
  unsigned count = 0;
  for (size_t i = 0; i < name.size();) {
    unsigned c = static_cast<unsigned char>(name[i++]);
    if (++count > 24 || c < 32 || c == 127) return false;
    if (c < 128) continue;
    int extra = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
    if (c < 0xc2 || c > 0xf4 || name.size()-i < size_t(extra)) return false;
    unsigned cp = c & (0x7f >> (extra + 1));
    for (int k = 0; k < extra; ++k) {
      unsigned b = static_cast<unsigned char>(name[i++]);
      if ((b & 0xc0) != 0x80) return false;
      cp = (cp << 6) | (b & 0x3f);
    }
    if (cp < 0xa0 || (extra == 2 && cp < 0x800) || (extra == 3 && cp < 0x10000)
        || (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) return false;
  }
  return true;
}

// The display name is the filename's reversible encoding. A rename changes
// exactly one directory entry. Even factory names such as "LINE 13/16" fit.
inline std::string leafName(const std::string &name) {
  std::string out = "P-";
  for (unsigned char c : name) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
        || c == ' ' || c == '-' || c == '_' || c >= 0x80) out += char(c);
    else { out += '%'; out += Hex[c >> 4]; out += Hex[c & 15]; }
  }
  return out + ".xarp";
}
inline std::string displayName(const fs::path &file) {
  auto stem = file.stem().u8string();
  if (stem.compare(0, 2, "P-") != 0) return {};
  std::string name;
  for (size_t i = 2; i < stem.size(); ++i) {
    if (stem[i] != '%') { name += stem[i]; continue; }
    if (i + 2 >= stem.size()) return {};
    int hi = digit(stem[i+1]), lo = digit(stem[i+2]);
    if (hi < 0 || lo < 0) return {};
    name += char(16 * hi + lo);
    i += 2;
  }
  return validName(name) && leafName(name) == file.filename().u8string() ? name : "";
}

inline std::string slotHex(const Pattern &pat) {
  Patch patch;
  patch.slots[0] = pat;
  auto bytes = state::encode(patch);
  std::string out;
  out.reserve(2 * state::PatternBytes);
  for (size_t i = 1; i <= state::PatternBytes; ++i) {
    out += Hex[bytes[i] >> 4];
    out += Hex[bytes[i] & 15];
  }
  return out;
}
inline bool readSlot(const std::string &hex, Pattern &out) {
  if (hex.size() != 2 * state::PatternBytes) return false;
  static const auto empty = state::encode(Patch{});
  auto bytes = empty;
  for (size_t i = 0; i < state::PatternBytes; ++i) {
    int hi = digit(hex[2*i]), lo = digit(hex[2*i+1]);
    if (hi < 0 || lo < 0) return false;
    bytes[1+i] = uint8_t(hi * 16 + lo);
  }
  Patch patch;
  if (!state::decode(bytes.data(), bytes.size(), 1, patch)) return false;
  out = patch.slots[0];
  return true;
}
inline json::Value encodeEntry(const Entry &e, bool includeName) {
  auto v = json::Value::object();
  if (includeName) v.set("name", json::Value::str(e.name));
  v.set("category", json::Value::str(e.category));
  v.set("author", json::Value::str(e.author));
  auto tags = json::Value::array();
  for (const auto &s : e.tags) tags.items.push_back(json::Value::str(s));
  v.set("tags", std::move(tags));
  v.set("arps1", json::Value::str(slotHex(e.pattern)));
  return v;
}
inline bool decodeEntry(const json::Value &v, Entry &e) {
  if (v.kind != json::Value::Kind::Object) return false;
  e.category = v.string("category");
  e.author = v.string("author");
  const auto *tags = v.get("tags");
  if (!validName(e.name) || e.category.empty() || e.category.size() > 96 || e.author.size() > 128
      || !tags || tags->kind != json::Value::Kind::Array || tags->items.size() > 32) return false;
  for (const auto &t : tags->items) {
    if (t.kind != json::Value::Kind::String || t.text.size() > 96) return false;
    e.tags.push_back(t.text);
  }
  return readSlot(v.string("arps1"), e.pattern);
}
inline std::string factoryJson(const std::vector<Entry> &entries) {
  auto array = json::Value::array();
  for (const auto &e : entries) array.items.push_back(encodeEntry(e, true));
  return json::write(array);
}
inline bool readJson(const fs::path &file, size_t maxBytes, json::Value &out) {
  std::ifstream in(file, std::ios::binary | std::ios::ate);
  auto n = in.tellg();
  if (n <= 0 || uint64_t(n) > maxBytes) return false;
  std::string text(size_t(n), '\0');
  in.seekg(0);
  return in.read(text.data(), std::streamsize(text.size())) && json::parse(text, out, maxBytes);
}

// Publish a complete file without replacing another instance's winning save.
inline bool moveNew(const fs::path &from, const fs::path &to, std::error_code &ec) {
#ifdef _WIN32
  if (::MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) { ec.clear(); return true; }
  ec = std::error_code(static_cast<int>(::GetLastError()), std::system_category());
  return false;
#else
  fs::create_hard_link(from, to, ec);
  if (ec) return false;
  if (fs::remove(from, ec)) return true;
  std::error_code unused;
  fs::remove(to, unused);
  return false;
#endif
}
class Catalog {
  fs::path userDir;
  bool fail(const std::string &msg) { error = msg; return false; }

  bool addFactory(const fs::path &file) {
    json::Value root;
    if (!readJson(file, 4u << 20, root) || root.kind != json::Value::Kind::Array || root.items.size() > 4096)
      return fail("Cannot read factory pattern catalog.");
    std::set<std::string> names;
    std::vector<Entry> factory;
    for (const auto &row : root.items) {
      Entry e;
      e.name = row.string("name");
      e.file = file;
      if (!decodeEntry(row, e) || !names.insert(e.name).second)
        return fail("Invalid or duplicate factory pattern.");
      factory.push_back(std::move(e));
    }
    entries = std::move(factory);
    return true;
  }
public:
  std::vector<Entry> entries;
  std::string error;
  bool scan(const fs::path &factoryFile, const fs::path &users) {
    entries.clear();
    error.clear();
    userDir = users;
    std::error_code ec;
    if (!factoryFile.empty() && fs::exists(factoryFile, ec)) addFactory(factoryFile);
    if (ec) return fail(ec.message());
    if (users.empty() || !fs::exists(users, ec)) return ec ? fail(ec.message()) : error.empty();
    size_t factoryCount = entries.size();
    for (fs::directory_iterator it(users, ec), end; !ec && it != end; it.increment(ec)) {
      if (it->path().extension() != ".xarp" || !fs::is_regular_file(it->symlink_status(ec))) continue;
      Entry e;
      e.name = displayName(it->path());
      e.file = it->path();
      e.user = true;
      json::Value v;
      if (!readJson(e.file, 8192, v) || !decodeEntry(v, e)) {
        if (error.empty()) error = "Skipped a damaged user pattern.";
        continue;
      }
      entries.push_back(std::move(e));
    }
    std::sort(entries.begin() + factoryCount, entries.end(), [](const Entry &a,const Entry &b) { return a.name < b.name; });
    return ec ? fail(ec.message()) : error.empty();
  }
  bool saveAs(const Pattern &pattern, const std::string &name, Entry &saved) {
    error.clear();
    if (!validName(name)) return fail("Enter a name of 1 to 24 characters.");
    if (userDir.empty()) return fail("User pattern folder is unavailable.");
    Entry e;
    e.name = name; e.category = "USER"; e.user = true; e.pattern = pattern;
    e.file = userDir / fs::u8path(leafName(name));
    Patch p; p.slots[0] = pattern;
    if (!state::valid(p)) return fail("Invalid pattern.");
    std::string data = json::write(encodeEntry(e, false));
    std::error_code ec;
    fs::create_directories(userDir, ec);
    if (ec) return fail(ec.message());
    // The staging directory is acquired exclusively even across DAW processes.
    static std::atomic<uint64_t> counter{0};
    fs::path stage;
    for (int attempt = 0; attempt < 16; ++attempt) {
      auto t = std::chrono::steady_clock::now().time_since_epoch().count();
      stage = userDir / (".writing-" + std::to_string(t) + "-" + std::to_string(counter.fetch_add(1)));
      if (fs::create_directory(stage, ec)) break;
      if (ec) return fail(ec.message());
      stage.clear();
    }
    if (stage.empty()) return fail("Could not create a temporary pattern file.");
    const auto temp = stage / "new";
    std::ofstream out(temp, std::ios::binary);
    out.write(data.data(), std::streamsize(data.size()));
    out.close();
    bool ok = out && moveNew(temp, e.file, ec);
    std::error_code cleanup;
    fs::remove(temp, cleanup);
    fs::remove(stage, cleanup);
    if (!ok) return fail(ec ? ec.message() : "Could not write the user pattern.");
    saved = std::move(e);
    return true;
  }
  bool rename(const Entry &entry, const std::string &name, Entry &renamed) {
    error.clear();
    if (!entry.user || userDir.empty() || !validName(entry.name) || entry.file != userDir / fs::u8path(leafName(entry.name)))
      return fail("Only a user pattern can be renamed.");
    if (!validName(name)) return fail("Enter a name of 1 to 24 characters.");
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(entry.file, ec))) return fail("User pattern is unavailable.");
    Entry e = entry;
    e.name = name; e.file = userDir / fs::u8path(leafName(name));
    if (e.file != entry.file && !moveNew(entry.file, e.file, ec)) return fail(ec.message());
    renamed = std::move(e);
    return true;
  }
};
} // namespace xs::arp::library
