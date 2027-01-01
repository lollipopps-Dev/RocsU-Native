// What the sound library remembers. The functions are in sound.cpp.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <vector>
#include "limiter.h"

namespace rocsu {

struct Sound {
  static constexpr uint32_t VOICES = 96;  // so many sounds can play at the same time
  struct Play {                           // what a voice does. Places are counted in samples, bytes or half bytes, as its format says
    uint32_t state = 0, loops = 0, format = 0, start = 0, loop = 0, end = 0, at = 0, ratio = 0x10000, part = 0;
    bool plain = false;                   // its speed is not changed
  };
  struct Level { uint16_t now = 0; int16_t step = 0; };  // 0x8000 is 1. The step is added for every sample
  struct Tone {                           // how a voice sounds
    Level volume;
    int16_t guess[16] = {}; uint8_t scale = 0; int16_t one = 0, two = 0;  // for packed sound (ADPCM): see next() in sound.cpp
    uint8_t loopScale = 0; int16_t loopOne = 0, loopTwo = 0;
    bool stream = false;                  // a loop is not the same sound again, but new sound in the same memory
    int16_t last = 0, before = 0;         // the last two samples, for the places in between
    struct { bool on = false; float before = 0, a = 0, b = 0; } low;                                     // takes high sounds away
    struct { bool on = false; float x1 = 0, x2 = 0, y1 = 0, y2 = 0, b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0; } filter;
    Level tv[6][4], pad[4][4];            // for each channel: how loud directly, and for the three effects
  };
  enum : uint32_t { VOLUME = 1, PACKED = 2, PACKED_LOOP = 4, KIND = 8, LAST = 16, LOW = 32, LOW_NUMBERS = 64, FILTER = 128, FILTER_NUMBERS = 256, TV = 512, PAD = 1024 };
  enum : uint32_t { EVERY = 1, LOOPS = 2, LOOP = 4, END = 8 };  // which part of a place in memory is new
  struct Voice {
    Tone wantedTone, tone; uint32_t newTone = 0;
    Play asked, playing;                  // what the program wants, and what the sound chip does. They meet once in 3 ms
    bool newState = false, newSpeed = false, newPart = false;
    uint32_t newPlace = 0;
    uint32_t protectedBy = 0, holds = 0;  // a thread that is still changing it, and how often it has asked for this voice alone
    uint32_t looped = 0, before = 0;
  };
  std::array<Voice, VOICES> voices;
  std::vector<uint32_t> free;             // the last one is given away first
  std::array<std::deque<uint32_t>, 32> used;  // by priority, the newest first
  uint32_t at = 0;                        // the voices as the program sees them
  bool on = false, working = false;       // working: in the middle of a piece of sound
  uint32_t thread = 0, mixer = 1;
  uint64_t next = 0, began = 0;           // when the next piece is due, and when the last one began
  uint64_t pieces = 0;
  uint32_t playing = 0;                   // voices in the piece that is being made
  struct Call { uint32_t function, a, b, c, data = 0; };  // data: where its sound is, if it gets some. No function: a step of our own, a says which
  std::deque<Call> calls;                 // functions of the program that belong to this piece
  std::vector<uint32_t> everyPiece;
  uint32_t firstOfPiece = 0;              // the older way to ask for that: only one function, before the others
  uint32_t lastMix[3] = {}, bus[3][3] = {}, busValue[3][3] = {}, busLevel[3][3] = {}, deviceLevel[3] = {0x8000, 0x8000, 0x8000};
  Limiter limiter;                        // for the speaker
    // TV, first GamePad, second GamePad. The last mix: TV, GamePads, Wii Remotes (only remembered)
  float main[2][4][6][96] = {};           // for the TV and the GamePad: directly and three effects, 6 or 4 channels
  uint32_t effects = 0, ready = 0, turn = 0;  // memory for the program's effects (this piece and the one before take turns) and for finished sound
  int32_t history[2][6] = {};
  uint32_t silence = 0, pointers = 0, finalMix[2] = {}, busInfo[2] = {};
  std::map<uint32_t, uint32_t> users;     // threads between AXUserBegin and AXUserEnd, and how often
  // snd_user's mixer: volumes in tenths of a decibel (0: as it is), and where a sound comes from. Every change slides for one piece of sound.
  struct Slide { uint16_t now = 0, target = 0; };
  struct Side { uint32_t mode = 0; int16_t aux[3] = {-960, -960, -960}, pan = 64, span = 127, fader = 0; Slide volume[4][2]; };  // for the TV or the GamePad: directly and three effects, left and right
  struct Channel { bool used = false; uint32_t mode = 0; int16_t input = 0; Slide volume; Side side[2]; };
  std::array<Channel, VOICES> channels;
  bool mixes = false, mono = false;      // MIXInit was called; the TV has one speaker
  struct Drop { uint32_t voice, back, priority, function, value; bool simple; std::deque<Call> left; };
  std::map<uint32_t, Drop> drops;         // threads that take a voice away from another sound
};

}  // namespace rocsu
