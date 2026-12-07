// GPL-2.0-or-later. ARPS v1, a bounded little-endian payload in XSED7's EDT.
// No native struct padding, pointers or runtime clock state cross the file boundary.
// PARM separately carries host settings, including the active slot.
#pragma once
#include "Arp.h"
#include <cstring>
#include <stdexcept>
#include <vector>

namespace xs::arp::state {

inline constexpr uint16_t Version = 1;
inline constexpr size_t StepBytes = 15;
inline constexpr size_t PatternBytes = 1 + LaneCount * 2 + 5 + 3 * 4 + MaxSteps * StepBytes;
inline constexpr size_t PayloadBytes = 1 + 4 * PatternBytes + UserChords * (1 + chords::MaxNotes);
static_assert(PayloadBytes < 4096, "ARPS must remain a small essential EDT payload");
static_assert(sizeof(float)==4&&std::numeric_limits<float>::is_iec559, "ARPS stores IEEE float32 play settings");

inline bool valid(const Patch &p) {
  for(const auto &pat : p.slots) {
    if(pat.length < 1 || pat.length > MaxSteps) return false;
    for(int l = 0; l < LaneCount; ++l)
      if(pat.laneLen[l] > MaxSteps || int(pat.laneDir[l]) > int(Dir::Random)) return false;
    const auto &play = pat.play;
    if(int(play.order) >= int(Order::Count) || play.octaves < 1 || play.octaves > 4 ||
       int(play.octOrder) > int(OctOrder::Alternate) || int(play.velocity) > int(VelSource::Mix) ||
       !(play.stepBeats >= .0625f && play.stepBeats <= 2.f) ||
       !(play.gate >= .01f && play.gate <= 2.f) ||
       !(play.swing >= .5f && play.swing <= .75f)) return false;
    for(const auto &s : pat.steps) {
      if(s.vel < 1 || s.vel > 127 || s.gate < 1 || s.gate > 200 || s.prob > 100 ||
         int(s.cond) > int(Cond::Hard) || s.a < 1 || s.a > MaxHeld || s.b < 1 || s.b > 8 ||
         (s.cond == Cond::Ratio && s.a > s.b) || s.ratch < 1 || s.ratch > 8 ||
         s.ratchVel < -100 || s.ratchVel > 100 || s.ratchPitch < -12 || s.ratchPitch > 12 ||
         s.ratchProb > 100 || s.nudge < -23 || s.nudge > 23 || s.note < -24 ||
         s.modA < -100 || s.modA > 100 || s.modB < -100 || s.modB > 100) return false;
    }
  }
  for(const auto &u : p.chords) {
    if(u.count == 1 || u.count > chords::MaxNotes || u.intervals[0] != 0) return false;
    for(int i = 1; i < u.count; ++i) if(u.intervals[i] <= u.intervals[i - 1]) return false;
    for(int i = u.count; i < chords::MaxNotes; ++i) if(u.intervals[i] != 0) return false;
  }
  return true;
}

inline std::vector<uint8_t> encode(const Patch &p) {
  if(!valid(p)) throw std::runtime_error("invalid ARP slot or user chord");
  std::vector<uint8_t> b; b.reserve(PayloadBytes);
  auto byte = [&](int v) { b.push_back(uint8_t(v)); };
  auto real = [&](float v) { uint32_t bits; std::memcpy(&bits, &v, 4); for(int i=0;i<4;++i) byte(int((bits>>(8*i))&255)); };
  byte(p.keepSettings ? 1 : 0);
  for(const auto &pat : p.slots) {
    byte(pat.length);
    for(auto l : pat.laneLen) byte(l);
    for(auto d : pat.laneDir) byte(int(d));
    byte(pat.play.valid ? 1 : 0); byte(int(pat.play.order)); byte(pat.play.octaves);
    byte(int(pat.play.octOrder)); byte(int(pat.play.velocity));
    real(pat.play.stepBeats); real(pat.play.gate); real(pat.play.swing);
    for(const auto &s : pat.steps) {
      byte(int(s.on) | (int(s.tie)<<1) | (int(s.accent)<<2) | (int(s.slide)<<3));
      byte(s.vel); byte(s.gate); byte(s.prob); byte(int(s.cond)); byte(s.a); byte(s.b); byte(s.ratch);
      byte(s.ratchVel); byte(s.ratchPitch); byte(s.ratchProb); byte(s.nudge); byte(s.note); byte(s.modA); byte(s.modB);
    }
  }
  for(const auto &u : p.chords) { byte(u.count); for(auto i : u.intervals) byte(i); }
  return b;
}

// Exact length checked before reading; reject malformed data without changing out.
inline bool decode(const uint8_t *data, size_t size, uint16_t version, Patch &out) {
  if(!data || version != Version || size != PayloadBytes) return false;
  const uint8_t *p = data;
  auto byte = [&]() { return *p++; };
  auto signedByte = [&]() { int b = byte(); return int8_t(b < 128 ? b : b - 256); };
  auto real = [&]() { uint32_t bits=0; for(int i=0;i<4;++i) bits|=uint32_t(byte())<<(8*i); float v; std::memcpy(&v,&bits,4); return v; };
  Patch trial;
  uint8_t keep = byte(); if(keep > 1) return false; trial.keepSettings = keep != 0;
  for(auto &pat : trial.slots) {
    pat.length = byte();
    for(auto &l : pat.laneLen) l = byte();
    for(auto &d : pat.laneDir) d = Dir(byte());
    uint8_t active = byte(); if(active > 1) return false; pat.play.valid = active != 0;
    pat.play.order = Order(byte()); pat.play.octaves = byte(); pat.play.octOrder = OctOrder(byte()); pat.play.velocity = VelSource(byte());
    pat.play.stepBeats = real(); pat.play.gate = real(); pat.play.swing = real();
    for(auto &s : pat.steps) {
      const uint8_t flags = byte(); if(flags & 0xf0) return false;
      s.on = flags & 1; s.tie = flags & 2; s.accent = flags & 4; s.slide = flags & 8;
      s.vel = byte(); s.gate = byte(); s.prob = byte(); s.cond = Cond(byte()); s.a = byte(); s.b = byte(); s.ratch = byte();
      s.ratchVel = signedByte(); s.ratchPitch = signedByte(); s.ratchProb = byte(); s.nudge = signedByte();
      s.note = signedByte(); s.modA = signedByte(); s.modB = signedByte();
    }
  }
  for(auto &u : trial.chords) { u.count = byte(); for(auto &i : u.intervals) i = signedByte(); }
  if(p != data + size || !valid(trial)) return false;
  out = trial; return true;
}

} // namespace xs::arp::state
