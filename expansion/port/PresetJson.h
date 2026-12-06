// GPL-2.0-or-later. Minimal, bounded JSON value for preset metadata and the user
// library file. UI thread only; never used on the audio path. Windows-free.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <map>
#include <memory>
#include <string>
#include <vector>
namespace xs::presets::json {
struct Value {
  enum class Kind { Null, Bool, Number, String, Array, Object };
  Kind kind = Kind::Null;
  bool boolean = false;
  double number = 0;
  std::string text;
  std::vector<Value> items;
  std::vector<std::pair<std::string, Value>> members; // insertion order kept for stable output
  static Value str(std::string s) { Value v; v.kind = Kind::String; v.text = std::move(s); return v; }
  static Value num(double n) { Value v; v.kind = Kind::Number; v.number = n; return v; }
  static Value flag(bool b) { Value v; v.kind = Kind::Bool; v.boolean = b; return v; }
  static Value array() { Value v; v.kind = Kind::Array; return v; }
  static Value object() { Value v; v.kind = Kind::Object; return v; }
  Value &set(const std::string &key, Value v) {
    for (auto &m : members) if (m.first == key) { m.second = std::move(v); return m.second; }
    members.emplace_back(key, std::move(v)); return members.back().second;
  }
  const Value *get(const std::string &key) const {
    if (kind != Kind::Object) return nullptr;
    for (auto &m : members) if (m.first == key) return &m.second;
    return nullptr;
  }
  std::string string(const std::string &key, const std::string &fallback = {}) const {
    auto *v = get(key); return v && v->kind == Kind::String ? v->text : fallback;
  }
};

inline void escape(std::string &out, const std::string &s) {
  out += '"';
  for (unsigned char c : s) {
    switch (c) {
    case '"': out += "\\\""; break;
    case '\\': out += "\\\\"; break;
    case '\n': out += "\\n"; break;
    case '\r': out += "\\r"; break;
    case '\t': out += "\\t"; break;
    default:
      if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
      else out += char(c);
    }
  }
  out += '"';
}
inline void write(std::string &out, const Value &v) {
  switch (v.kind) {
  case Value::Kind::Null: out += "null"; break;
  case Value::Kind::Bool: out += v.boolean ? "true" : "false"; break;
  case Value::Kind::Number: {
    char b[32];
    if (v.number > -9e15 && v.number < 9e15 && v.number == double(int64_t(v.number))) std::snprintf(b, sizeof b, "%lld", (long long)v.number);
    else std::snprintf(b, sizeof b, "%.17g", v.number);
    out += b; break;
  }
  case Value::Kind::String: escape(out, v.text); break;
  case Value::Kind::Array:
    out += '[';
    for (size_t i = 0; i < v.items.size(); ++i) { if (i) out += ','; write(out, v.items[i]); }
    out += ']'; break;
  case Value::Kind::Object:
    out += '{';
    for (size_t i = 0; i < v.members.size(); ++i) { if (i) out += ','; escape(out, v.members[i].first); out += ':'; write(out, v.members[i].second); }
    out += '}'; break;
  }
}
inline std::string write(const Value &v) { std::string s; write(s, v); return s; }

// Strict RFC 8259 subset parser with depth and size limits. Returns false on any error.
class Parser {
  const char *p, *end;
  int depth = 0;
  static constexpr int MaxDepth = 16;
  void ws() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p; }
  bool lit(const char *s) { size_t n = std::char_traits<char>::length(s); if (size_t(end - p) < n || std::string(p, n) != s) return false; p += n; return true; }
  static void utf8(std::string &o, uint32_t c) {
    if (c < 0x80) o += char(c);
    else if (c < 0x800) { o += char(0xC0 | (c >> 6)); o += char(0x80 | (c & 63)); }
    else if (c < 0x10000) { o += char(0xE0 | (c >> 12)); o += char(0x80 | ((c >> 6) & 63)); o += char(0x80 | (c & 63)); }
    else { o += char(0xF0 | (c >> 18)); o += char(0x80 | ((c >> 12) & 63)); o += char(0x80 | ((c >> 6) & 63)); o += char(0x80 | (c & 63)); }
  }
  bool hex4(uint32_t &c) {
    if (end - p < 4) return false;
    c = 0;
    for (int i = 0; i < 4; ++i) { char h = *p++; c <<= 4;
      if (h >= '0' && h <= '9') c |= h - '0'; else if (h >= 'a' && h <= 'f') c |= h - 'a' + 10; else if (h >= 'A' && h <= 'F') c |= h - 'A' + 10; else return false; }
    return true;
  }
  bool str(std::string &o) {
    if (p >= end || *p != '"') return false;
    ++p;
    while (p < end && *p != '"') {
      unsigned char c = *p++;
      if (c < 0x20) return false;
      if (c != '\\') { o += char(c); continue; }
      if (p >= end) return false;
      char e = *p++;
      switch (e) {
      case '"': o += '"'; break; case '\\': o += '\\'; break; case '/': o += '/'; break;
      case 'b': o += '\b'; break; case 'f': o += '\f'; break; case 'n': o += '\n'; break;
      case 'r': o += '\r'; break; case 't': o += '\t'; break;
      case 'u': {
        uint32_t c1; if (!hex4(c1)) return false;
        if (c1 >= 0xD800 && c1 < 0xDC00) { uint32_t c2; if (!lit("\\u") || !hex4(c2) || c2 < 0xDC00 || c2 > 0xDFFF) return false; c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00); }
        else if (c1 >= 0xDC00 && c1 <= 0xDFFF) return false;
        utf8(o, c1); break;
      }
      default: return false;
      }
    }
    if (p >= end) return false;
    ++p;
    return true;
  }
  bool value(Value &v) {
    ws(); if (p >= end) return false;
    if (*p == '{' || *p == '[') {
      if (++depth > MaxDepth) return false;
      bool object = *p++ == '{'; v.kind = object ? Value::Kind::Object : Value::Kind::Array;
      ws(); if (p < end && *p == (object ? '}' : ']')) { ++p; --depth; return true; }
      for (;;) {
        if (object) {
          ws(); std::string key; if (!str(key)) return false; ws();
          if (p >= end || *p++ != ':') return false;
          Value child; if (!value(child)) return false; v.members.emplace_back(std::move(key), std::move(child));
        } else { Value child; if (!value(child)) return false; v.items.push_back(std::move(child)); }
        ws(); if (p >= end) return false;
        if (*p == ',') { ++p; continue; }
        if (*p == (object ? '}' : ']')) { ++p; --depth; return true; }
        return false;
      }
    }
    if (*p == '"') { v.kind = Value::Kind::String; return str(v.text); }
    if (lit("true")) { v = Value::flag(true); return true; }
    if (lit("false")) { v = Value::flag(false); return true; }
    if (lit("null")) { v = Value{}; return true; }
    const char *start = p;
    if (p < end && *p == '-') ++p;
    if (p >= end || *p < '0' || *p > '9') return false;
    while (p < end && ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' || *p == '+' || *p == '-')) ++p;
    std::string n(start, p); char *stop = nullptr; double d = std::strtod(n.c_str(), &stop);
    if (!stop || *stop) return false;
    v = Value::num(d); return true;
  }
public:
  static bool parse(const std::string &text, Value &out, size_t maxBytes = 1 << 20) {
    if (text.size() > maxBytes) return false;
    Parser q; q.p = text.data(); q.end = text.data() + text.size();
    Value v; if (!q.value(v)) return false; q.ws(); if (q.p != q.end) return false;
    out = std::move(v); return true;
  }
};
inline bool parse(const std::string &text, Value &out, size_t maxBytes = 1 << 20) { return Parser::parse(text, out, maxBytes); }
} // namespace xs::presets::json
