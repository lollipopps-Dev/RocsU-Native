// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// The sound library. Every 3 ms there is a new piece of sound: voices move on, end or start again, they are mixed, and the program's own sound functions
// (for example for echo) are called. A game that waits for the end of a sound goes on at the right moment. What the TV would get goes to the speaker.
// Adapted from Cemu, src/Cafe/OS/libs/snd_core (ax_voice.cpp, ax_ist.cpp, ax_aux.cpp, ax_mix.cpp) and snd_user, commit f1e764eabd1c14e367659ba1fae3b03383105ed2.
// Changed by RocsU Native: written anew for our threads; a voice is kept apart from what the program sees; a loop in packed sound also sets the two samples
// before it, unless it is a stream; the low pass filter adds the sample before; effects for the GamePad, too.
#include "sound.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include "system.h"

namespace rocsu {
namespace {

constexpr uint32_t VOICE_SIZE = 0x58, STATE = 4, VOLUME = 8, MIXER = 0xC, PRIORITY = 0x1C, CALLBACK = 0x20, VALUE = 0x24, DEPOP = 0x2C, ITD = 0x30, PLACE = 0x34, CALLBACK_EX = 0x48, REASON = 0x4C;
constexpr uint32_t ADPCM = 0, PCM16 = 0xA, PCM8 = 0x19, SAMPLES = 96;  // for one channel of one piece: 32000 in a second
constexpr uint64_t PIECE = TICKS_PER_SECOND * 3 / 1000;
constexpr uint64_t APART = TICKS_PER_SECOND * 17 / 10000;  // 1.7 ms, as in Cemu. After a delay, pieces must not follow each other at once: the program changes its voices in between

void nothing(System&, Thread&) {}
template <uint32_t V> void always(System&, Thread& t) { answer(t, V); }
float real(const Thread& t, int n) { double d; memcpy(&d, &t.s.fpr[1 + n][0], 8); return float(d); }

Sound* sound(System& o) { if (!o.sound || !o.sound->on) o.fail("the program uses sound before AXInit"); return o.sound.get(); }
// The voice that the program means, or null.
Sound::Voice* voice(System& o, uint32_t at) {
  Sound* s = sound(o);
  if (!s || !o.sound->on) return nullptr;
  if (at < s->at || at >= s->at + VOICE_SIZE * Sound::VOICES || (at - s->at) % VOICE_SIZE) { o.fail("a sound voice that does not exist"); return nullptr; }
  return &s->voices[(at - s->at) / VOICE_SIZE];
}
// Between AXUserBegin and AXUserEnd, a thread changes several things that must start together.
void changed(System& o, Thread& t, Sound::Voice& v) { if (!v.protectedBy && o.sound->users.count(t.addr) && !(o.sound->working && t.addr == o.sound->thread)) v.protectedBy = t.addr; }

uint32_t places(uint32_t format, uint32_t bytes) { return format == ADPCM ? bytes * 2 : format == PCM16 ? bytes / 2 : bytes; }
void writePlace(System& o, uint32_t to, const Sound::Play& p) {
  wr16(o.mem, to, uint16_t(p.format)); wr16(o.mem, to + 2, uint16_t(p.loops));
  o.w32(to + 4, p.loop); o.w32(to + 8, p.end); o.w32(to + 12, p.at); o.w32(to + 16, p.start);
}
// The same place in memory, counted from another start.
void rebase(Sound::Play& p, uint32_t start) {
  const uint32_t move = places(p.format, p.start) - places(p.format, start);
  p.loop += move; p.end += move; p.at += move; p.start = start;
}
// A program counts places from any block of its sound, also from the next one: then the place that plays now is before 0. So we play from a start that is
// before everything. Half bytes need 32 bits, so there are two halves of memory. Blocks of packed sound keep their order.
void fromBelow(Sound::Play& p) { rebase(p, p.start & 0x80000007); }

// Places and samples. With ADPCM, every 16 half bytes start with 2 that are not sound.
uint64_t samplesBefore(const Sound::Play& p, uint32_t place) { return p.format == ADPCM ? uint64_t(place / 16) * 14 + std::max(place % 16, 2u) - 2 : place; }
uint32_t placeOf(const Sound::Play& p, uint64_t sample) { return uint32_t(p.format == ADPCM ? sample / 14 * 16 + sample % 14 + 2 : sample); }
// One piece of sound for one voice: it moves on, and perhaps starts again or ends.
void moveOn(Sound::Play& p) {
  const uint64_t way = uint64_t(p.plain ? 0x10000 : p.ratio) * SAMPLES + p.part;
  p.part = uint32_t(way & 0xFFFF);
  uint64_t steps = way >> 16;
  auto left = [&] { return p.at > p.end ? ~0ull : std::max<uint64_t>(1, samplesBefore(p, p.end + 1) - samplesBefore(p, p.at)); };  // behind the end there is nothing that stops it
  if (steps >= left()) {
    if (!p.loops) { p.state = 0; p.at = p.end; return; }
    steps -= left();
    p.at = p.loop;
    steps %= left();
  }
  if (steps) p.at = placeOf(p, samplesBefore(p, p.at) + steps);
}

// The next sample of a voice. `on` becomes false after the last one.
int16_t next(const uint8_t* mem, Sound::Play& p, Sound::Tone& t, bool& on) {
  int32_t v;
  if (p.format == ADPCM) {  // a guess from the two samples before, and a small correction
    if (p.at % 16 < 2) t.scale = mem[p.start + p.at / 16 * 8], p.at = p.at / 16 * 16 + 2;
    const uint8_t two = mem[p.start + p.at / 2];
    const int32_t half = int8_t(p.at & 1 ? two << 4 : two & 0xF0) >> 4;
    const int16_t* guess = &t.guess[2 * (t.scale >> 4 & 7)];
    const int64_t sum = int64_t(guess[0]) * t.one + int64_t(guess[1]) * t.two + int64_t(half) * (1 << (t.scale & 15)) * 2048;
    v = int32_t(std::clamp<int64_t>((sum + 1024) >> 11, -32768, 32767));
    t.two = t.one; t.one = int16_t(v);
  } else if (p.format == PCM16) v = int16_t(rd16(mem, p.start + 2 * p.at));
  else v = int8_t(mem[p.start + p.at]) * 256;
  const uint32_t after = p.at + (p.format == ADPCM && p.at % 16 == 15 ? 3 : 1);
  if (p.at > p.end || after <= p.end) {
    p.at = after;
    if (p.format == ADPCM && after % 16 == 2) t.scale = mem[p.start + after / 16 * 8];  // a new block
  } else if (p.loops) {
    p.at = p.loop;
    if (p.format == ADPCM) { t.scale = t.loopScale; if (!t.stream) t.one = t.loopOne, t.two = t.loopTwo; }
  } else on = false;
  return int16_t(v);
}
void most(std::atomic<uint32_t>& all, uint32_t n) { if (n > all) all = n; }
void louder(Sound::Level& l, float* x, const float* from, bool add, std::atomic<uint32_t>* tooFar) {
  float v = float(l.now) / 32768;
  const float step = float(l.step) / 32768;
  for (uint32_t k = 0; k < SAMPLES; k++) { v = std::clamp(v + step, 0.0f, 2.0f); if (add) x[k] += from[k] * v; else x[k] = from[k] * v; }
  // A program slides the volume for one piece and then sets it. If it is late, the slide must not go around from silent to loudest.
  const int32_t end = int32_t(l.now) + l.step * int32_t(SAMPLES);
  l.now = uint16_t(std::clamp(end, 0, 0xFFFF));
  if (end != l.now) { l.step = 0; if (tooFar) (*tooFar)++; }
}
void mix(System& o, const Sound::Play& from, Sound::Tone& t) {
  Sound& s = *o.sound;
  Sound::Play p = from;
  float x[SAMPLES];
  bool on = true;
  uint64_t part = p.part;
  for (float& v : x) {
    for (part += p.plain ? 0x10000 : p.ratio; part >= 0x10000; part -= 0x10000) { t.before = t.last; t.last = on ? next(o.mem, p, t, on) : 0; }
    v = p.plain ? t.last * 256.0f : (float(t.before) * float(0x10000 - part) + float(t.last) * float(part)) / 256;  // everything is 256 times larger until the end
  }
  float data = 0, loud = 0;
  for (float v : x) data = std::max(data, std::abs(v));
  o.soundCounts.voicePieces++;
  if (p.loops) o.soundCounts.repeating++;
  if (!data) o.soundCounts.zeros++;
  if (!t.volume.now && !t.volume.step) o.soundCounts.noVolume++;
  louder(t.volume, x, x, false, &o.slidTooFar);
  for (float v : x) loud = std::max(loud, std::abs(v));
  most(o.soundCounts.data, uint32_t(data / 256)); most(o.soundCounts.voices, uint32_t(std::min(loud / 256, 1e9f)));
  if (t.filter.on) for (float& v : x) {
    auto& f = t.filter;
    const float in = v, out = f.b0 * in + f.b1 * f.x1 + f.b2 * f.x2 + f.a1 * f.y1 + f.a2 * f.y2;
    v = out;
    f.x2 = f.x1; f.x1 = in; f.y2 = f.y1; f.y1 = std::clamp(out, -8388608.0f, 8388352.0f);
  }
  if (t.low.on) for (float& v : x) v = t.low.before = t.low.a * v + t.low.b * t.low.before;
  for (uint32_t c = 0; c < 6; c++) for (uint32_t b = 0; b < 4; b++) {
    if (Sound::Level& l = t.tv[c][b]; l.now || l.step) louder(l, s.main[0][b][c], x, true, &o.slidTooFar);
    if (c < 4) if (Sound::Level& l = t.pad[c][b]; l.now || l.step) louder(l, s.main[1][b][c], x, true, &o.slidTooFar);
  }
}
void takeOver(Sound::Voice& v) {  // what the program has changed since the last piece
  const Sound::Tone& w = v.wantedTone;
  Sound::Tone& t = v.tone;
  const uint32_t n = v.newTone;
  if (n & Sound::VOLUME) t.volume = w.volume;
  if (n & Sound::PACKED) { std::copy(w.guess, w.guess + 16, t.guess); t.scale = w.scale; t.one = w.one; t.two = w.two; }
  if (n & Sound::PACKED_LOOP) t.loopScale = w.loopScale, t.loopOne = w.loopOne, t.loopTwo = w.loopTwo;
  if (n & Sound::KIND) t.stream = w.stream;
  if (n & Sound::LAST) t.last = w.last, t.before = w.before;
  if (n & Sound::LOW) t.low = w.low; else if (n & Sound::LOW_NUMBERS) t.low.a = w.low.a, t.low.b = w.low.b;
  if (n & Sound::FILTER) t.filter = w.filter; else if (n & Sound::FILTER_NUMBERS) t.filter.b0 = w.filter.b0, t.filter.b1 = w.filter.b1, t.filter.b2 = w.filter.b2, t.filter.a1 = w.filter.a1, t.filter.a2 = w.filter.a2;
  if (n & Sound::TV) std::copy(&w.tv[0][0], &w.tv[0][0] + 24, &t.tv[0][0]);
  if (n & Sound::PAD) std::copy(&w.pad[0][0], &w.pad[0][0] + 16, &t.pad[0][0]);
  v.newTone = 0;
}

// Memory where the program's effects find the sound and leave theirs. They work on the piece before this one, as on the console.
constexpr uint32_t CHANNELS[] = {6, 4}, EFFECT = 6 * SAMPLES * 4, LOUD = 144;
constexpr uint32_t MERGE = 1, FINISH = 2;
uint32_t effect(const Sound& s, uint32_t device, uint32_t turn, uint32_t bus) { return s.effects + EFFECT * (6 * device + 3 * turn + bus); }
uint32_t whole(float v) { return uint32_t(int32_t(std::clamp(v, -2147483000.0f, 2147483000.0f))); }
// After the program's effects: puts everything together, 48000 times in a second instead of 32000.
void merge(System& o) {
  Sound& s = *o.sound;
  for (uint32_t d = 0; d < 2; d++) {
    for (uint32_t b = 0; b < 3; b++) {
      const uint32_t done = effect(s, d, 1 - s.turn, b), fresh = effect(s, d, s.turn, b);
      const float level = float(s.busLevel[d][b]) / 32768;
      for (uint32_t c = 0; c < CHANNELS[d]; c++) for (uint32_t k = 0; k < SAMPLES; k++) {
        const uint32_t at = 4 * (SAMPLES * c + k);
        if (s.bus[d][b]) s.main[d][0][c][k] += float(int32_t(o.r32(done + at))) * 256 * level;
        o.w32(fresh + at, s.bus[d][b] ? uint32_t(int32_t(whole(s.main[d][1 + b][c][k])) >> 8) : 0);
      }
    }
    const float all = float(s.deviceLevel[d]) / 32768;
    if (all != 1) for (uint32_t c = 0; c < CHANNELS[d]; c++) for (float& v : s.main[d][0][c]) v *= all;
    for (uint32_t c = 0; c < CHANNELS[d]; c++) {
      float before = float(s.history[d][c]);
      for (uint32_t k = 0; k < SAMPLES / 2; k++) {
        const float a = s.main[d][0][c][2 * k], b = s.main[d][0][c][2 * k + 1], three[] = {(before * 2 + a) / 3, a, (b * 2 + a) / 3};
        for (uint32_t n = 0; n < 3; n++) o.w32(s.ready + 4 * (LOUD * (6 * d + c) + 3 * k + n), uint32_t(int32_t(whole(three[n])) >> 8));
        before = b;
      }
      s.history[d][c] = int32_t(whole(before));
    }
    for (uint32_t k = 0; k < LOUD * CHANNELS[d]; k++) most(o.soundCounts.mixed, uint32_t(std::abs(int64_t(int32_t(o.r32(s.ready + 4 * (LOUD * 6 * d + k)))))));
  }
  s.turn = 1 - s.turn;
}
void finish(System& o) {
  int16_t out[2 * LOUD];
  int32_t loudest = 0;
  for (uint32_t d = 0; d < 2; d++) {
    int32_t top = 0;
    for (uint32_t k = 0; k < 2 * LOUD; k++) {
      const int32_t v = std::clamp(int32_t(o.r32(o.sound->ready + 4 * (LOUD * (6 * d + (k & 1)) + k / 2))), -32768, 32767);
      top = std::max(top, std::abs(v));
    }
    if (uint32_t(top) > o.loudest[d]) o.loudest[d] = uint32_t(top);
    loudest = std::max(loudest, top);
  }
  o.sound->limiter.run(LOUD, [&](uint32_t c, uint32_t k) { return int32_t(o.r32(o.sound->ready + 4 * (LOUD * c + k))); }, out);
  if (o.sound->limiter.quieter()) o.soundCounts.limited++;
  if (o.sound->playing && !loudest) o.soundCounts.silent++, most(o.soundCounts.silentInARow, ++o.silentNow); else o.silentNow = 0;
  if (o.speaker) o.speaker(out, LOUD);
}

void startPiece(System& o) {
  Sound& s = *o.sound;
  s.pieces++;
  memset(s.main, 0, sizeof s.main);
  uint32_t playing = 0, waiting = 0;
  for (uint32_t n = 0; n < Sound::VOICES; n++) {
    Sound::Voice& v = s.voices[n];
    const uint32_t at = s.at + VOICE_SIZE * n;
    if (!o.r32(at + PRIORITY)) continue;
    if (!v.protectedBy) {
      if (v.newState) { if (v.asked.state == 1 && v.playing.state != 1) o.soundCounts.started++; v.playing.state = v.asked.state; }
      if (v.newPlace & Sound::EVERY) { const Sound::Play was = v.playing; v.playing = v.asked; v.playing.state = was.state; v.playing.ratio = was.ratio; v.playing.part = was.part; v.playing.plain = was.plain; }
      else if (v.newPlace) {  // only a part of it: the sound itself goes on from where it is
        rebase(v.playing, v.asked.start);
        if (v.newPlace & Sound::LOOPS) v.playing.loops = v.asked.loops;
        if (v.newPlace & Sound::LOOP) v.playing.loop = v.asked.loop;
        if (v.newPlace & Sound::END) v.playing.end = v.asked.end;
      }
      if (v.newSpeed) v.playing.ratio = v.asked.ratio, v.playing.plain = v.asked.plain;
      if (v.newPart) v.playing.part = v.asked.part;
      v.newState = v.newSpeed = v.newPart = false; v.newPlace = 0;
      takeOver(v);
    }
    const uint32_t start = v.protectedBy ? v.asked.start : v.playing.start;  // the program may count from another start already
    if (v.playing.state == 1) {
      if (v.playing.format == ADPCM && int32_t(v.playing.at) < 0) o.soundCounts.below++;
      fromBelow(v.playing);
      mix(o, v.playing, v.tone); moveOn(v.playing);
      playing++;
    }
    if (v.protectedBy) waiting++;
    // The program sees how far it is, also while a thread is changing it, but not in place of what the thread has just asked for.
    if (!v.newState) o.w32(at + STATE, v.asked.state = v.playing.state);
    if (!(v.newPlace & Sound::EVERY)) rebase(v.playing, start), v.asked.at = v.playing.at, o.w32(at + PLACE + 12, v.playing.at);
  }
  s.playing = playing;
  most(o.soundCounts.playing, playing); most(o.soundCounts.waiting, waiting);
  // The second GamePad does not exist: its effects get silence.
  memset(o.mem + s.silence, 0, 8 * 144 * 4);
  for (uint32_t d = 0; d < 3; d++) for (uint32_t b = 0; b < 3; b++) {
    if (!s.bus[d][b]) continue;
    s.calls.push_back({s.bus[d][b], s.pointers, s.busValue[d][b], s.busInfo[d > 0], d < 2 ? effect(s, d, 1 - s.turn, b) : s.silence});
  }
  if (s.firstOfPiece) s.calls.push_back({s.firstOfPiece, 0, 0, 0});
  for (uint32_t f : s.everyPiece) s.calls.push_back({f, 0, 0, 0});
  s.calls.push_back({0, MERGE, 0, 0});
  for (uint32_t d = 0; d < 2; d++) if (s.lastMix[d]) s.calls.push_back({s.lastMix[d], s.finalMix[d], 0, 0, s.ready + 4 * LOUD * 6 * d});
  s.calls.push_back({0, FINISH, 0, 0});
}
// Our own thread is always in here, or in a function of the program that comes back here.
void nextPiece(System& o, Thread& t) {
  Sound& s = *o.sound;
  if (!s.on) { s.calls.clear(); s.working = false; return o.wait(t, s.at, "sound", true); }
  if (!s.working) {
    const uint64_t now = o.now();
    if (const uint64_t at = std::max(s.next, s.began + APART); now < at) return o.wait(t, s.at, "the next piece of sound", true, at);
    s.began = now;
    if (s.next + PIECE < now) o.latePieces++;
    if (s.next + 33 * PIECE < now) o.lostPieces += uint32_t((now - s.next) / PIECE), s.next = now + PIECE;  // 0.1 s late: leave some out. Less than that it can catch up, and much of it is not even heard: some sound waits in front of the speaker
    else s.next += PIECE;
    s.working = true;
    startPiece(o);
  }
  while (!s.calls.empty() && !s.calls.front().function) { if (s.calls.front().a == MERGE) merge(o); else finish(o); s.calls.pop_front(); }
  if (s.calls.empty()) { s.working = false; return o.wait(t, s.at, "the next piece of sound", true, std::max(s.next, s.began + APART)); }
  const Sound::Call c = s.calls.front();
  s.calls.pop_front();
  if (c.data) {  // a function before may have changed them
    const uint32_t samples = c.a == s.pointers ? SAMPLES : 144;
    for (uint32_t k = 0; k < 8; k++) o.w32(s.pointers + 4 * k, c.data == s.ready + 4 * LOUD * 6 && k >= 4 ? s.silence : c.data + 4 * samples * k);  // the second GamePad
    for (uint32_t d = 0; d < 2; d++) {
      o.w32(s.finalMix[d], s.pointers);
      wr16(o.mem, s.finalMix[d] + 4, d ? 4 : 6); wr16(o.mem, s.finalMix[d] + 6, 144); wr16(o.mem, s.finalMix[d] + 8, d ? 2 : 1); wr16(o.mem, s.finalMix[d] + 10, d ? 4 : 6);
      o.w32(s.busInfo[d], d ? 4 : 6); o.w32(s.busInfo[d] + 4, SAMPLES);
    }
  }
  t.s.gpr[5] = c.c;
  o.call(t, c.function, c.a, c.b, "rocsuNextSound");
}

void clean(System& o, uint32_t n) {
  Sound& s = *o.sound;
  const uint32_t at = s.at + VOICE_SIZE * n;
  s.voices[n] = {};
  s.voices[n].newState = s.voices[n].newSpeed = s.voices[n].newPart = true;
  s.voices[n].newTone = ~0u;
  o.w32(at + STATE, 0); o.w32(at + MIXER, s.mixer); o.w32(at + CALLBACK, 0); o.w32(at + CALLBACK_EX, 0);
}
void init(System& o, Thread& t) {
  if (o.sound && o.sound->on) return;
  const bool first = !o.sound;
  if (first) o.sound = std::make_shared<Sound>();
  Sound& s = *o.sound;
  if (first) {
    s.at = o.reserve(VOICE_SIZE * Sound::VOICES, 64);
    const uint32_t itd = o.reserve(0x40 * Sound::VOICES, 64);
    for (uint32_t n = 0; n < Sound::VOICES; n++) o.w32(s.at + VOICE_SIZE * n + ITD, itd + 0x40 * n);
    s.silence = o.reserve(8 * 144 * 4, 64);
    s.effects = o.reserve(EFFECT * 12, 64);
    s.ready = o.reserve(4 * LOUD * 12, 64);
    s.pointers = o.reserve(8 * 4, 64);
    for (uint32_t d = 0; d < 2; d++) s.finalMix[d] = o.reserve(16), s.busInfo[d] = o.reserve(16);
  }
  s.on = true;
  s.next = o.now() + PIECE;
  for (uint32_t& level : s.deviceLevel) level = 0x8000;
  for (auto& d : s.busLevel) for (uint32_t& level : d) level = 0x8000;
  memset(s.history, 0, sizeof s.history);
  if (!first) memset(o.mem + s.effects, 0, EFFECT * 12);
  for (uint32_t n = 0; n < Sound::VOICES; n++) {
    o.w32(s.at + VOICE_SIZE * n, n);
    o.w32(s.at + VOICE_SIZE * n + PRIORITY, 0);
    clean(o, n);
    s.free.push_back(n);
  }
  if (!first) return o.wakeAll(s.at);
  const uint32_t stack = o.reserve(0x8000);
  s.thread = o.reserve(0x6A0);
  o.create(s.thread, o.functionAddress("coreinit", "rocsuNextSound"), 0, 0, stack + 0x8000, 0x8000, 14, 1u << t.core | 8);
  o.resumed();
}
void quit(System& o, Thread&) {
  if (!o.sound || !o.sound->on) return;
  Sound& s = *o.sound;
  s.on = false;
  s.mixes = false;
  s.free.clear(); s.users.clear(); s.everyPiece.clear(); s.firstOfPiece = 0;
  for (auto& u : s.used) u.clear();
  for (auto& f : s.lastMix) f = 0;
  for (auto& d : s.bus) for (uint32_t& f : d) f = 0;
}

// --- voices ----------------------------------------------------------------------------------------

void give(System& o, uint32_t n, uint32_t priority, uint32_t function, uint32_t value, bool simple) {  // simple: its function does not want to know the value or the reason
  Sound& s = *o.sound;
  clean(o, n);
  const uint32_t at = s.at + VOICE_SIZE * n;
  o.w32(at + PRIORITY, priority); o.w32(at + (simple ? CALLBACK : CALLBACK_EX), function); o.w32(at + VALUE, value);
  s.used[priority].push_front(n);
}
// The program hears that a sound loses its voice, then another one gets it.
void nextDrop(System& o, Thread& t) {
  Sound& s = *o.sound;
  Sound::Drop& d = s.drops[t.addr];
  if (!d.left.empty()) {
    const Sound::Call c = d.left.front();
    d.left.pop_front();
    t.s.gpr[5] = c.c;
    return o.call(t, c.function, c.a, c.b, "rocsuNextDrop");
  }
  std::erase(s.free, d.voice);
  for (auto& u : s.used) std::erase(u, d.voice);
  give(o, d.voice, d.priority, d.function, d.value, d.simple);
  answer(t, s.at + VOICE_SIZE * d.voice);
  t.s.pc = d.back;
  s.drops.erase(t.addr);
}
template <bool SIMPLE> void acquire(System& o, Thread& t) {
  Sound* s = sound(o);
  if (!s) return;
  const uint32_t priority = arg(t, 0);
  if (!priority || priority > 31) return o.fail("a sound priority that does not exist");
  if (!s->free.empty()) {
    const uint32_t n = s->free.back();
    s->free.pop_back();
    give(o, n, priority, arg(t, 1), arg(t, 2), SIMPLE);
    return answer(t, s->at + VOICE_SIZE * n);
  }
  uint32_t lower = 1;
  while (lower < priority && s->used[lower].empty()) lower++;
  if (lower >= priority) return answer(t, 0);  // all of them are more important
  const uint32_t n = s->used[lower].back(), at = s->at + VOICE_SIZE * n;
  Sound::Drop& d = s->drops[t.addr] = {n, t.s.lr, priority, arg(t, 1), arg(t, 2), SIMPLE, {}};
  if (o.r32(at + STATE)) o.w32(at + DEPOP, 1);
  o.w32(at + REASON, 0);
  if (const uint32_t f = o.r32(at + CALLBACK)) d.left.push_back({f, at, 0, 0});
  if (const uint32_t f = o.r32(at + CALLBACK_EX)) d.left.push_back({f, at, o.r32(at + VALUE), 0});
  nextDrop(o, t);
}
void release(System& o, Thread& t) {
  if (!voice(o, arg(t, 0))) return;
  Sound& s = *o.sound;
  const uint32_t at = arg(t, 0), n = (at - s.at) / VOICE_SIZE, priority = o.r32(at + PRIORITY);
  if (!priority) return;  // it is free already
  std::erase(s.used[priority & 31], n);
  if (o.r32(at + STATE)) o.w32(at + DEPOP, 1);
  clean(o, n);
  o.w32(at + PRIORITY, 0);
  s.free.push_back(n);
}
void setPriority(System& o, Thread& t) {
  if (!voice(o, arg(t, 0))) return;
  Sound& s = *o.sound;
  const uint32_t at = arg(t, 0), n = (at - s.at) / VOICE_SIZE, priority = arg(t, 1), before = o.r32(at + PRIORITY);
  if (!priority || priority > 31 || !before) return o.fail("a sound priority that does not exist");
  std::erase(s.used[before], n);
  s.used[priority].push_front(n);
  o.w32(at + PRIORITY, priority);
}
void setState(System& o, Thread& t) {
  Sound::Voice* v = voice(o, arg(t, 0));
  if (!v || o.r32(arg(t, 0) + STATE) == arg(t, 1)) return;
  o.w32(arg(t, 0) + STATE, v->asked.state = arg(t, 1));
  v->newState = true;
  if (!arg(t, 1)) o.w32(arg(t, 0) + DEPOP, 1);
  changed(o, t, *v);
}
void placeChanged(System& o, Thread& t, Sound::Voice& v, uint32_t what) { v.newPlace |= what; writePlace(o, arg(t, 0) + PLACE, v.asked); changed(o, t, v); }
void setOffsets(System& o, Thread& t) {
  Sound::Voice* v = voice(o, arg(t, 0));
  if (!v) return;
  const uint32_t from = arg(t, 1);
  if (!o.r32(from + 16)) return;  // no sound: the console does nothing
  Sound::Play& p = v->asked;
  p.format = rd16(o.mem, from); p.loops = rd16(o.mem, from + 2) ? 1 : 0;
  p.loop = o.r32(from + 4); p.end = o.r32(from + 8); p.at = o.r32(from + 12); p.start = o.r32(from + 16);
  if (p.format != ADPCM && p.format != PCM16 && p.format != PCM8) return o.fail("a sound format that does not exist: " + std::to_string(p.format));
  placeChanged(o, t, *v, Sound::EVERY);
}
void getOffsets(System& o, Thread& t) { if (Sound::Voice* v = voice(o, arg(t, 0))) { Sound::Play p = v->asked; writePlace(o, arg(t, 1), p); } }
void setLoop(System& o, Thread& t) { if (Sound::Voice* v = voice(o, arg(t, 0))) { v->asked.loops = arg(t, 1) & 0xFFFF ? 1 : 0; placeChanged(o, t, *v, Sound::LOOPS); } }
template <uint32_t Sound::Play::*WHICH, uint32_t NAME> void setOffset(System& o, Thread& t) {
  Sound::Voice* v = voice(o, arg(t, 0));
  if (!v) return;
  rebase(v->asked, arg(t, 2));
  v->asked.*WHICH = arg(t, 1);
  placeChanged(o, t, *v, NAME);
}
// The same without another start.
template <uint32_t Sound::Play::*WHICH, uint32_t NAME> void setOffsetHere(System& o, Thread& t) {
  Sound::Voice* v = voice(o, arg(t, 0));
  if (!v) return;
  v->asked.*WHICH = arg(t, 1);
  placeChanged(o, t, *v, NAME);
}
// Only counts from another start. The sound itself stays where it is.
void setStart(System& o, Thread& t) { if (Sound::Voice* v = voice(o, arg(t, 0))) { rebase(v->asked, arg(t, 1)); writePlace(o, arg(t, 0) + PLACE, v->asked); } }
void checkOffsets(System& o, Thread& t) {  // the sound chip cannot cross these borders in memory
  const uint32_t at = arg(t, 0), format = rd16(o.mem, at);
  auto part = [&](uint32_t which) { const uint32_t n = o.r32(at + which); return (o.r32(at + 16) + (format == PCM16 ? 2 * n : format == ADPCM ? n / 2 : n)) >> 29; };
  answer(t, part(4) == part(8) && part(4) == part(12));
}
void currentOffset(System& o, Thread& t) { if (Sound::Voice* v = voice(o, arg(t, 0))) { Sound::Play p = v->asked; rebase(p, arg(t, 1)); answer(t, p.at); } }
void loopCount(System& o, Thread& t) {
  Sound::Voice* v = voice(o, arg(t, 0));
  if (!v) return;
  const Sound::Play& p = v->asked;
  const uint32_t base = places(p.format, p.start), loop = base + p.loop, end = base + p.end, at = base + p.at;
  const uint64_t length = loop < end && p.ratio ? (uint64_t(end - loop) << 16) / p.ratio : 0;
  if (length && length <= SAMPLES) v->looped += uint32_t(uint64_t(std::max<int64_t>(int64_t(v->before) - loop, 0) + SAMPLES) / length);
  else if (v->before <= end && ((loop > end && at >= loop) || (at < v->before && at >= loop))) v->looped++;
  v->before = at;
  answer(t, v->looped);
}
void setRatio(System& o, Thread& t) {
  Sound::Voice* v = voice(o, arg(t, 0));
  if (!v) return;
  const float ratio = real(t, 0) * 65536;
  v->asked.ratio = ratio > 0 ? uint32_t(std::min(ratio, 524288.0f)) : 0;
  v->newSpeed = true;
  changed(o, t, *v);
  answer(t, 0);
}
void setSource(System& o, Thread& t) {
  Sound::Voice* v = voice(o, arg(t, 0));
  if (!v) return;
  v->asked.ratio = o.r32(arg(t, 1)); v->asked.part = rd16(o.mem, arg(t, 1) + 4);
  v->wantedTone.last = int16_t(rd16(o.mem, arg(t, 1) + 6)); v->wantedTone.before = int16_t(rd16(o.mem, arg(t, 1) + 12)); v->newTone |= Sound::LAST;
  v->newSpeed = v->newPart = true;
  changed(o, t, *v);
}
void setSourceType(System& o, Thread& t) { if (Sound::Voice* v = voice(o, arg(t, 0))) { v->asked.plain = !arg(t, 1); v->newSpeed = true; changed(o, t, *v); } }
// How it sounds. `what` says which part of the tone is new.
Sound::Tone* tone(System& o, Thread& t, uint32_t what) {
  Sound::Voice* v = voice(o, arg(t, 0));
  if (!v) return nullptr;
  v->newTone |= what;
  changed(o, t, *v);
  return &v->wantedTone;
}
int16_t small(System& o, uint32_t at) { return int16_t(rd16(o.mem, at)); }
void setVolume(System& o, Thread& t) {
  Sound::Tone* n = tone(o, t, Sound::VOLUME);
  if (!n) return;
  o.w32(arg(t, 0) + VOLUME, o.r32(arg(t, 1)));
  n->volume = {rd16(o.mem, arg(t, 1)), small(o, arg(t, 1) + 2)};
}
void setKind(System& o, Thread& t) { if (Sound::Tone* n = tone(o, t, Sound::KIND)) n->stream = arg(t, 1) & 0xFFFF; }
void setPacked(System& o, Thread& t) {
  Sound::Tone* n = tone(o, t, Sound::PACKED);
  if (!n) return;
  const uint32_t from = arg(t, 1);
  for (uint32_t k = 0; k < 16; k++) n->guess[k] = small(o, from + 2 * k);
  n->scale = uint8_t(rd16(o.mem, from + 0x22)); n->one = small(o, from + 0x24); n->two = small(o, from + 0x26);
}
void setPackedLoop(System& o, Thread& t) { if (Sound::Tone* n = tone(o, t, Sound::PACKED_LOOP)) n->loopScale = uint8_t(rd16(o.mem, arg(t, 1))), n->loopOne = small(o, arg(t, 1) + 2), n->loopTwo = small(o, arg(t, 1) + 4); }
void lowNumbers(Sound::Tone& n, uint32_t a, uint32_t b) { n.low.a = float(int16_t(a)) / 32767; n.low.b = float(int16_t(b)) / 32767; }
void setLow(System& o, Thread& t) {
  Sound::Tone* n = tone(o, t, Sound::LOW);
  if (!n) return;
  const uint32_t from = arg(t, 1);
  n->low.on = rd16(o.mem, from); n->low.before = small(o, from + 2) * 256.0f;
  lowNumbers(*n, rd16(o.mem, from + 4), rd16(o.mem, from + 6));
}
void setLowNumbers(System& o, Thread& t) { if (Sound::Tone* n = tone(o, t, Sound::LOW_NUMBERS)) lowNumbers(*n, arg(t, 1), arg(t, 2)); }
void filterNumbers(Sound::Tone& n, const uint32_t* v) { float* const to[] = {&n.filter.b0, &n.filter.b1, &n.filter.b2, &n.filter.a1, &n.filter.a2}; for (int k = 0; k < 5; k++) *to[k] = float(int16_t(v[k])) / 16384; }
void setFilter(System& o, Thread& t) {
  Sound::Tone* n = tone(o, t, Sound::FILTER);
  if (!n) return;
  const uint32_t from = arg(t, 1);
  uint32_t v[5];
  for (uint32_t k = 0; k < 5; k++) v[k] = rd16(o.mem, from + 10 + 2 * k);
  n->filter.on = rd16(o.mem, from);
  n->filter.x1 = small(o, from + 2) * 256.0f; n->filter.x2 = small(o, from + 4) * 256.0f; n->filter.y1 = small(o, from + 6) * 256.0f; n->filter.y2 = small(o, from + 8) * 256.0f;
  filterNumbers(*n, v);
}
void setFilterNumbers(System& o, Thread& t) { if (Sound::Tone* n = tone(o, t, Sound::FILTER_NUMBERS)) { uint32_t v[5]; for (int k = 0; k < 5; k++) v[k] = arg(t, 1 + k); filterNumbers(*n, v); } }
void setMixer(System& o, Thread& t) { if (voice(o, arg(t, 0))) o.w32(arg(t, 0) + MIXER, arg(t, 1)); }
void voiceRunning(System& o, Thread& t) { if (voice(o, arg(t, 0))) answer(t, o.r32(arg(t, 0) + STATE) == 1); }
void onlyHeard(System& o, Thread& t) { voice(o, arg(t, 0)); }  // for Wii Remotes: there are none

// --- several changes together ----------------------------------------------------------------------

bool inPiece(System& o, Thread& t) { return o.sound->working && t.addr == o.sound->thread; }
// The same as AXUserBegin and AXUserEnd, for a single voice.
void voiceBegin(System& o, Thread& t) {
  Sound::Voice* v = arg(t, 0) ? voice(o, arg(t, 0)) : nullptr;
  if (!v) return answer(t, uint32_t(-1));
  if (inPiece(o, t)) return answer(t, uint32_t(-2));
  if (v->protectedBy && v->protectedBy != t.addr) return answer(t, uint32_t(-1));
  v->protectedBy = t.addr;
  answer(t, ++v->holds);
}
void voiceEnd(System& o, Thread& t) {
  Sound::Voice* v = arg(t, 0) ? voice(o, arg(t, 0)) : nullptr;
  if (!v) return answer(t, uint32_t(-1));
  if (inPiece(o, t)) return answer(t, uint32_t(-2));
  if (v->protectedBy != t.addr) return answer(t, uint32_t(v->protectedBy ? -1 : -3));
  if (v->holds) v->holds--;
  if (!v->holds && !o.sound->users.count(t.addr)) v->protectedBy = 0;
  answer(t, v->holds);
}
void voiceProtected(System& o, Thread& t) { if (Sound::Voice* v = voice(o, arg(t, 0))) answer(t, v->protectedBy && (inPiece(o, t) || v->protectedBy != t.addr)); }
void userBegin(System& o, Thread& t) { if (sound(o)) answer(t, inPiece(o, t) ? uint32_t(-2) : ++o.sound->users[t.addr]); }
void userEnd(System& o, Thread& t) {
  if (!sound(o)) return;
  Sound& s = *o.sound;
  if (inPiece(o, t)) return answer(t, uint32_t(-2));
  const auto u = s.users.find(t.addr);
  if (u == s.users.end()) return answer(t, uint32_t(-3));
  const uint32_t left = --u->second;
  if (!left) {
    s.users.erase(u);
    for (Sound::Voice& v : s.voices) if (v.protectedBy == t.addr && !v.holds) v.protectedBy = 0;
  }
  answer(t, left);
}
// Is any thread in the middle of its changes? A program asks this in its own sound function and leaves all voices alone when the answer is yes.
// So only being in that function must not count: then no sound would ever start.
void userProtected(System& o, Thread& t) { if (!sound(o)) return; const bool yes = !o.sound->users.empty(); if (yes) o.soundCounts.busy++; answer(t, yes); }

// --- the TV, the GamePad, and functions of the program ----------------------------------------------

uint32_t badDevice(uint32_t device, uint32_t index) { return device > 2 ? uint32_t(-1) : index >= (device == 0 ? 1u : device == 1 ? 2u : 4u) ? uint32_t(-2) : 0; }
void deviceMix(System& o, Thread& t) {
  if (!arg(t, 0)) return answer(t, uint32_t(-4));
  if (!arg(t, 3)) return answer(t, uint32_t(-3));
  if (!voice(o, arg(t, 0))) return;
  const uint32_t device = arg(t, 1), bad = badDevice(device, arg(t, 2));
  if (bad || device == 2 || arg(t, 2)) return answer(t, bad);  // Wii Remotes and the second GamePad do not exist
  const uint32_t from = arg(t, 3);
  if (Sound::Tone* n = tone(o, t, device ? Sound::PAD : Sound::TV)) for (uint32_t c = 0; c < CHANNELS[device]; c++) for (uint32_t b = 0; b < 4; b++)
    (device ? n->pad : n->tv)[c][b] = Sound::Level{rd16(o.mem, from + 16 * c + 4 * b), small(o, from + 16 * c + 4 * b + 2)};
  answer(t, 0);
}
// The older functions for two channels: for each effect, left and right.
template <bool GAMEPAD, uint32_t BUSES> void twoMix(System& o, Thread& t) {
  Sound::Tone* n = tone(o, t, GAMEPAD ? Sound::PAD : Sound::TV);
  if (!n) return;
  const uint32_t from = arg(t, 1);
  if (GAMEPAD) std::fill(&n->pad[0][0], &n->pad[0][0] + 16, Sound::Level{}); else std::fill(&n->tv[0][0], &n->tv[0][0] + 24, Sound::Level{});
  for (uint32_t b = 0; b < BUSES; b++) for (uint32_t c = 0; c < 2; c++) (GAMEPAD ? n->pad : n->tv)[c][b] = Sound::Level{rd16(o.mem, from + 8 * b + 4 * c), small(o, from + 8 * b + 4 * c + 2)};
  answer(t, 0);
}
void deviceMode(System& o, Thread& t) { if (const uint32_t e = badDevice(arg(t, 0), 0)) return answer(t, e); o.w32(arg(t, 1), 0); answer(t, 0); }  // two channels
void setLastMix(System& o, Thread& t) { if (!sound(o)) return; if (arg(t, 0) > 2) return answer(t, uint32_t(-1)); o.sound->lastMix[arg(t, 0)] = arg(t, 1); answer(t, 0); }
void getLastMix(System& o, Thread& t) { if (!sound(o)) return; if (arg(t, 0) > 2) return answer(t, uint32_t(-1)); o.w32(arg(t, 1), o.sound->lastMix[arg(t, 0)]); answer(t, 0); }
uint32_t badBus(const Thread& t) { const uint32_t e = badDevice(arg(t, 0), arg(t, 1)); return e ? e : arg(t, 0) == 2 ? uint32_t(-1) : arg(t, 2) > 2 ? uint32_t(-5) : 0; }
void setBus(System& o, Thread& t) {
  if (!sound(o)) return;
  if (const uint32_t e = badBus(t)) return answer(t, e);
  o.sound->bus[arg(t, 0) + arg(t, 1)][arg(t, 2)] = arg(t, 3); o.sound->busValue[arg(t, 0) + arg(t, 1)][arg(t, 2)] = arg(t, 4);
  answer(t, 0);
}
void getBus(System& o, Thread& t) {
  if (!sound(o)) return;
  if (const uint32_t e = badBus(t)) return answer(t, e);
  if (arg(t, 3)) o.w32(arg(t, 3), o.sound->bus[arg(t, 0) + arg(t, 1)][arg(t, 2)]);
  if (arg(t, 4)) o.w32(arg(t, 4), o.sound->busValue[arg(t, 0) + arg(t, 1)][arg(t, 2)]);
  answer(t, 0);
}
void busVolume(System& o, Thread& t) { if (!sound(o)) return; const uint32_t bad = badBus(t); if (!bad) o.sound->busLevel[arg(t, 0) == 1 ? 1 + arg(t, 1) : 0][arg(t, 2)] = arg(t, 3) & 0xFFFF; answer(t, bad); }  // how loud an effect comes back
void deviceVolume(System& o, Thread& t) {  // how loud the whole TV or GamePad is
  if (!sound(o)) return;
  const uint32_t bad = badDevice(arg(t, 0), arg(t, 1));
  if (!bad && arg(t, 0) < 2) o.sound->deviceLevel[arg(t, 0) + arg(t, 1)] = arg(t, 2) & 0xFFFF;
  answer(t, bad);
}
void setFirst(System& o, Thread& t) { if (sound(o)) answer(t, std::exchange(o.sound->firstOfPiece, arg(t, 0))); }
void addFunction(System& o, Thread& t) {
  if (!sound(o)) return;
  if (!arg(t, 0)) return answer(t, uint32_t(-17));
  if (o.sound->everyPiece.size() >= 64) return answer(t, uint32_t(-15));
  o.sound->everyPiece.push_back(arg(t, 0));
  answer(t, 0);
}
void removeFunction(System& o, Thread& t) {
  if (!sound(o)) return;
  auto& all = o.sound->everyPiece;
  const auto at = std::find(all.begin(), all.end(), arg(t, 0));
  if (!arg(t, 0)) return answer(t, uint32_t(-17));
  if (at == all.end()) return answer(t, uint32_t(-16));
  all.erase(at);
  answer(t, 0);
}

// --- calculations ----------------------------------------------------------------------------------

void lowPass(System& o, Thread& t) {
  const float c = 2 - float(std::cos(float(arg(t, 0)) / 32000.0f * 6.2831855f));
  const uint32_t r = uint16_t(int32_t(-(float(std::sqrt(c * c - 1.0f)) - c) * 32768.0f));
  wr16(o.mem, arg(t, 1), uint16_t(0x7FFF - r)); wr16(o.mem, arg(t, 2), uint16_t(r));
}
// Unpacks sound: 14 samples in 8 bytes. Every sample is a guess from the two before it, and a small correction.
void unpack(System& o, Thread& t) {
  const uint32_t from = arg(t, 0), info = arg(t, 1), to = arg(t, 3);
  const int32_t count = int32_t(arg(t, 2));
  answer(t, 0);
  if (!from || !info || !to || count <= 0) return;
  const uint32_t samples = o.r32(info), loops = rd16(o.mem, info + 0xC), loop = o.r32(info + 0x10), end = o.r32(info + 0x14), rest = samples % 14, halves = samples / 14 * 16 + (rest ? rest + 2 : 0);
  uint32_t at = o.r32(info + 0x18), head = rd16(o.mem, info + 0x3E);
  if (int32_t(samples) <= 0 || loops > 1 || rd16(o.mem, info + 0xE) != ADPCM || loop > end || at > end || o.r32(info + 4) != halves || !o.range(from, uint64_t(halves) / 2 + 8) || !o.range(to, uint64_t(count) * 2)) return;
  int32_t one = int16_t(rd16(o.mem, info + 0x40)), two = int16_t(rd16(o.mem, info + 0x42)), n = 0;
  while (n < count && at < halves) {
    if (at % 16 == 0) { head = o.mem[from + at / 2]; at += 2; }
    const uint32_t pair = info + 0x1C + 4 * (head >> 4 & 7);
    const int32_t byte = o.mem[from + at / 2], half = int8_t(at & 1 ? byte << 4 : byte & 0xF0) >> 4, scale = int16_t(1 << (head & 15));
    const int64_t sum = int64_t(int16_t(rd16(o.mem, pair))) * one + int64_t(int16_t(rd16(o.mem, pair + 2))) * two + int64_t(half) * scale * 2048;
    two = one;
    one = std::clamp(((int32_t(sum) >> 10) + 1) >> 1, -32768, 32767);
    wr16(o.mem, to + 2 * n++, uint16_t(one));
    if (++at <= end) continue;
    if (!loops) break;
    at = loop; head = rd16(o.mem, info + 0x44); one = int16_t(rd16(o.mem, info + 0x46)); two = int16_t(rd16(o.mem, info + 0x48));
  }
  answer(t, uint32_t(n));
}

}  // namespace

const System::Function SOUND_FUNCTIONS[] = {
  {"AXInit", init}, {"AXQuit", quit},
  {"AXIsInit", [](System& o, Thread& t) { answer(t, o.sound && o.sound->on); }}, {"AXAcquireVoice", acquire<true>}, {"AXAcquireVoiceEx", acquire<false>}, {"AXFreeVoice", release}, {"AXSetVoicePriority", setPriority}, {"AXSetVoiceState", setState},
  {"AXSetVoiceOffsets", setOffsets}, {"AXGetVoiceOffsets", getOffsets}, {"AXSetVoiceLoop", setLoop}, {"AXSetVoiceLoopOffsetEx", setOffset<&Sound::Play::loop, Sound::LOOP>}, {"AXSetVoiceEndOffsetEx", setOffset<&Sound::Play::end, Sound::END>},
  {"AXSetVoiceLoopOffset", setOffsetHere<&Sound::Play::loop, Sound::LOOP>}, {"AXSetVoiceEndOffset", setOffsetHere<&Sound::Play::end, Sound::END>}, {"AXSetVoiceSamplesAddr", setStart}, {"AXCheckVoiceOffsets", checkOffsets},
  {"AXVoiceBegin", voiceBegin}, {"AXVoiceEnd", voiceEnd}, {"AXVoiceIsProtected", voiceProtected}, {"AXSetVoiceMix", twoMix<false, 4>}, {"AXSetVoiceDRCMix", twoMix<true, 2>},
  {"AXIsVoiceRunning", voiceRunning}, {"AXSetMasterVolume", nothing, true}, {"AXSetMode", nothing, true},  // the last two are older names that Cemu does not know either: nothing happens
  {"AXRegisterFrameCallback", setFirst}, {"AXRegisterCallback", setFirst}, {"AXSetAuxAReturnVolume", [](System& o, Thread& t) { if (sound(o)) o.sound->busLevel[0][0] = arg(t, 0) & 0xFFFF; }},
  {"AXPrepareEfxData", [](System& o, Thread& t) { o.touched(arg(t, 0), arg(t, 1)); }},
  {"AXRegisterExceedCallback", nothing, true},  // it would hear that a piece of sound took too long
  {"AXGetVoiceCurrentOffsetEx", currentOffset}, {"AXGetVoiceLoopCount", loopCount}, {"AXSetVoiceSrc", setSource}, {"AXSetVoiceSrcType", setSourceType}, {"AXSetVoiceSrcRatio", setRatio},
  {"AXSetVoiceMixerSelect", setMixer}, {"AXSetVoiceVe", setVolume}, {"AXSetVoiceType", setKind}, {"AXSetVoiceAdpcm", setPacked}, {"AXSetVoiceAdpcmLoop", setPackedLoop}, {"AXSetVoiceDeviceMix", deviceMix},
  {"AXSetVoiceBiquad", setFilter}, {"AXSetVoiceBiquadCoefs", setFilterNumbers}, {"AXSetVoiceLpf", setLow}, {"AXSetVoiceLpfCoefs", setLowNumbers}, {"AXSetVoiceRmtOn", onlyHeard}, {"AXSetVoiceRmtIIR", onlyHeard}, {"AXSetVoiceRmtIIRCoefs", onlyHeard},
  {"AXUserBegin", userBegin}, {"AXUserEnd", userEnd}, {"AXUserIsProtected", userProtected},
  {"AXGetDeviceMode", deviceMode}, {"AXRegisterDeviceFinalMixCallback", setLastMix}, {"AXGetDeviceFinalMixCallback", getLastMix}, {"AXRegisterAuxCallback", setBus}, {"AXGetAuxCallback", getBus}, {"AXSetAuxReturnVolume", busVolume}, {"AXSetDeviceVolume", deviceVolume},
  {"AXRegisterAppFrameCallback", addFunction}, {"AXDeregisterAppFrameCallback", removeFunction},
  {"AXSetDefaultMixerSelect", [](System& o, Thread& t) { if (!sound(o)) return; o.sound->mixer = arg(t, 0); answer(t, 0); }},
  {"AXComputeLpfCoefs", lowPass}, {"AXDecodeAdpcmData", unpack},
  // They only change how it sounds, or measure the console's sound chip.
  {"AXSetDeviceCompressor", always<0>, true}, {"AXSetDeviceLinearUpsampler", always<0>, true}, {"AXSetDeviceUpsampleStage", always<0>, true}, {"AXSetPpcLoadLimit", nothing, true}, {"AXInitProfile", nothing, true}, {"AXGetSwapProfile", always<0>, true},
  {"AXSetDRCVSMode", always<0>, true}, {"AXSetDRCVSDownmixBalance", always<0>, true}, {"AXSetDRCVSLC", always<0>, true}, {"AXSetDRCVSOutputGain", always<0>, true}, {"AXSetDRCVSSpeakerPosition", always<0>, true}, {"AXSetDRCVSSurroundDepth", always<0>, true},
  {"AXSetDRCVSSurroundLevelGain", always<0>, true}, {"DRCVS_Process", always<0>, true}, {"DRCVS_SetOutputMode", always<0>, true},
  // Sound for Wii Remotes: there are none.
  {"AXRmtGetSamples", always<0>}, {"AXRmtGetSamplesLeft", always<0>}, {"AXRmtAdvancePtr", always<0>},
  {nullptr, nullptr}};

// --- snd_user: the mixer (MIX). From Cemu's snd_user.cpp; the GamePad, which Cemu leaves out, works like the TV with two speakers ---

namespace {
constexpr uint32_t INPUT = 0x10000000, INPUT_SLIDES = 0x20000000, NEW = 0x40000000, SLIDES = 0x80000000, SILENT = 8;
constexpr int32_t NOTHING = -904;
int32_t panned(int32_t place) { return place >= 127 ? NOTHING : int32_t(std::lround(100 * std::log10((127.0 - std::max(place, 0)) / 127))); }
uint16_t loudness(int32_t tenths) { return tenths <= NOTHING ? 0 : tenths >= 60 ? 0xFF64 : uint16_t(std::min(0x8000 * std::pow(10.0, tenths / 200.0), 65380.0)); }
Sound::Level slide(const Sound::Slide& s) { return {s.now, int16_t((int32_t(s.target) - s.now) / int32_t(SAMPLES))}; }
Sound::Channel* channel(System& o, Thread& t) { return voice(o, arg(t, 0)) ? &o.sound->channels[(arg(t, 0) - o.sound->at) / VOICE_SIZE] : nullptr; }
void mixSide(System& o, Thread& t, uint32_t n, uint32_t pad) {
  Sound& s = *o.sound;
  Sound::Side& x = s.channels[n].side[pad];
  if (!(x.mode & (SLIDES | NEW))) return;
  if (x.mode & SLIDES) for (auto& b : x.volume) for (auto& v : b) v.now = v.target;
  const bool fresh = x.mode & NEW;
  x.mode &= ~(SLIDES | NEW);
  if (fresh) {
    const int32_t front = std::max(panned(127 - x.span), -120);
    for (int c = 0; c < 2; c++) {
      const int32_t here = front + (s.mono && !pad ? 0 : panned(c ? 127 - x.pan : x.pan));
      x.volume[0][c].target = loudness(here + x.fader);
      for (int b = 0; b < 3; b++) x.volume[1 + b][c].target = loudness(here + x.aux[b] + (x.mode >> b & 1 ? 0 : x.fader));  // an effect can come before the fader
    }
    x.mode |= SLIDES;
  }
  Sound::Voice& v = s.voices[n];
  v.newTone |= pad ? Sound::PAD : Sound::TV;
  changed(o, t, v);
  for (uint32_t c = 0; c < (pad ? 4u : 6u); c++) for (uint32_t b = 0; b < 4; b++) (pad ? v.wantedTone.pad : v.wantedTone.tv)[c][b] = c < 2 ? slide(x.volume[b][c]) : Sound::Level{};
}
void mixInput(System& o, Thread& t, uint32_t n) {
  Sound& s = *o.sound;
  Sound::Channel& c = s.channels[n];
  if (!(c.mode & (INPUT | INPUT_SLIDES))) return;
  if (c.mode & INPUT_SLIDES) c.volume.now = c.volume.target;
  const bool fresh = c.mode & INPUT;
  c.mode &= ~(INPUT | INPUT_SLIDES);
  if (fresh) { c.volume.target = c.mode & SILENT ? 0 : loudness(c.input); c.mode |= INPUT_SLIDES; }
  Sound::Voice& v = s.voices[n];
  v.newTone |= Sound::VOLUME;
  changed(o, t, v);
  v.wantedTone.volume = slide(c.volume);
  o.w32(s.at + VOICE_SIZE * n + VOLUME, uint32_t(v.wantedTone.volume.now) << 16 | uint16_t(v.wantedTone.volume.step));
}
void mixInit(System& o, Thread&) { if (sound(o) && !std::exchange(o.sound->mixes, true)) o.sound->channels = {}, o.sound->mono = false; }
void mixUpdate(System& o, Thread& t) {
  if (!sound(o) || !o.sound->mixes) return;
  for (uint32_t n = 0; n < Sound::VOICES; n++) if (o.sound->channels[n].used) { mixInput(o, t, n); mixSide(o, t, n, 0); mixSide(o, t, n, 1); }
}
void mixAssign(System& o, Thread& t) { if (Sound::Channel* c = channel(o, t)) { *c = {}; c->used = true; c->mode = INPUT; } }
void mixInputStart(System& o, Thread& t) { if (Sound::Channel* c = channel(o, t)) { c->used = true; c->input = int16_t(arg(t, 1)); c->mode = (arg(t, 2) & SILENT) | INPUT; } }
void mixInputSet(System& o, Thread& t) { if (Sound::Channel* c = channel(o, t)) { c->input = int16_t(arg(t, 1)); c->mode |= INPUT; } }
void mixDevice(System& o, Thread& t) {  // voice, device, which one, {aux 1 to 3, pan, span, fader, bass}, flags
  Sound::Channel* c = channel(o, t);
  const uint32_t from = arg(t, 3);
  if (!c || badDevice(arg(t, 1), arg(t, 2)) || !o.range(from, 14)) return;
  c->used = true;
  if (arg(t, 1) == 2 || arg(t, 2)) return;  // Wii Remotes and the second GamePad do not exist
  Sound::Side& x = c->side[arg(t, 1)] = {};
  for (uint32_t b = 0; b < 3; b++) x.aux[b] = small(o, from + 2 * b);
  x.pan = small(o, from + 6); x.span = small(o, from + 8); x.fader = small(o, from + 10);
  x.mode = (arg(t, 4) & 15) | NEW;
  mixSide(o, t, uint32_t(c - o.sound->channels.data()), arg(t, 1));
}
void mixAux(System& o, Thread& t) {  // voice, device, which one, which effect, how loud
  Sound::Channel* c = channel(o, t);
  if (!c || badDevice(arg(t, 1), arg(t, 2)) || arg(t, 1) == 2 || arg(t, 2) || arg(t, 3) > 2) return;
  Sound::Side& x = c->side[arg(t, 1)];
  const int16_t v = int16_t(arg(t, 4));
  if (std::exchange(x.aux[arg(t, 3)], v) != v) x.mode |= NEW;
}
template <int16_t Sound::Side::*WHAT> void mixSet(System& o, Thread& t) {  // voice, device, which one, value
  Sound::Channel* c = channel(o, t);
  if (!c || badDevice(arg(t, 1), arg(t, 2)) || arg(t, 1) == 2 || arg(t, 2)) return;
  Sound::Side& x = c->side[arg(t, 1)];
  const int16_t v = int16_t(arg(t, 3));
  if (std::exchange(x.*WHAT, v) != v) x.mode |= NEW;
}
}  // namespace

// --- snd_user: effects -----------------------------------------------------------------------------

const System::Function EFFECT_FUNCTIONS[] = {
  {"MIXInit", mixInit}, {"MIXUpdateSettings", mixUpdate}, {"MIXAssignChannel", mixAssign}, {"MIXReleaseChannel", [](System& o, Thread& t) { if (Sound::Channel* c = channel(o, t)) c->used = false; }},
  {"MIXSetSoundMode", [](System& o, Thread& t) { if (sound(o)) o.sound->mono = !arg(t, 0); }, true},  // one speaker or two; not more
  {"MIXInitInputControl", mixInputStart}, {"MIXSetInput", mixInputSet}, {"MIXInitDeviceControl", mixDevice}, {"MIXSetDeviceAux", mixAux},
  {"MIXSetDeviceFader", mixSet<&Sound::Side::fader>}, {"MIXSetDevicePan", mixSet<&Sound::Side::pan>}, {"MIXSetDeviceSPan", mixSet<&Sound::Side::span>},
  {"AXFXSetHooks", [](System& o, Thread& t) { o.effectMemory[0] = arg(t, 0); o.effectMemory[1] = arg(t, 1); }},  // the program's own functions for memory
  {"AXFXGetHooks", [](System& o, Thread& t) {
    const char* const usual[2][2] = {{"MEMAllocFromDefaultHeap", "rocsuDefaultAlloc"}, {"MEMFreeToDefaultHeap", "rocsuDefaultFree"}};
    for (int k = 0; k < 2; k++) {
      const uint32_t variable = o.data(usual[k][0]);
      o.w32(arg(t, k), o.effectMemory[k] ? o.effectMemory[k] : variable ? o.r32(variable) : o.functionAddress("coreinit", usual[k][1]));
    }
  }},
  // The chorus leaves the sound as it is.
  {"AXFXChorusExpGetMemSize", always<0x1000>, true}, {"AXFXChorusExpInit", always<1>, true}, {"AXFXChorusExpSettingsUpdate", always<1>, true}, {"AXFXChorusExpShutdown", nothing, true}, {"AXFXChorusExpCallback", nothing, true},
  // No echo yet. The program mixes its echo to the sound without echo, so the echo alone must be silent.
  {"AXFXMultiChReverbInit", always<1>, true}, {"AXFXMultiChReverbParametersPreset", always<1>, true}, {"AXFXMultiChReverbSettingsUpdate", always<1>, true}, {"AXFXMultiChReverbShutdown", nothing, true},
  {"AXFXMultiChReverbCallback", [](System& o, Thread& t) {  // channels, settings, {how many channels, how many samples}
    const uint32_t channels = std::min(o.r32(arg(t, 2)), 6u), samples = std::min(o.r32(arg(t, 2) + 4), 144u);
    for (uint32_t c = 0; c < channels; c++) if (const uint32_t at = o.r32(arg(t, 0) + 4 * c); at && o.range(at, 4 * samples)) memset(o.mem + at, 0, 4 * samples);
  }, true},
  {nullptr, nullptr}};

const System::Function SOUND_HELPERS[] = {{"rocsuNextSound", nextPiece}, {"rocsuNextDrop", nextDrop}, {nullptr, nullptr}};

}  // namespace rocsu
