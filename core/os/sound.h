// What the sound library remembers. The functions are in sound.cpp.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <vector>

namespace rocsu {

struct Sound {
  static constexpr uint32_t VOICES = 96;  // so many sounds can play at the same time
  struct Play {                           // what a voice does. Places are counted in samples, bytes or half bytes, as its format says
    uint32_t state = 0, loops = 0, format = 0, start = 0, loop = 0, end = 0, at = 0, ratio = 0x10000, part = 0;
    bool plain = false;                   // its speed is not changed
  };
  struct Voice {
    Play asked, playing;                  // what the program wants, and what the sound chip does. They meet once in 3 ms
    bool newState = false, newPlace = false, newSpeed = false, newPart = false;
    uint32_t protectedBy = 0;             // a thread that is still changing it
    uint32_t looped = 0, before = 0;
  };
  std::array<Voice, VOICES> voices;
  std::vector<uint32_t> free;             // the last one is given away first
  std::array<std::deque<uint32_t>, 32> used;  // by priority, the newest first
  uint32_t at = 0;                        // the voices as the program sees them
  bool on = false, working = false;       // working: in the middle of a piece of sound
  uint32_t thread = 0, mixer = 1;
  uint64_t next = 0;
  uint64_t pieces = 0;
  struct Call { uint32_t function, a, b, c; };
  std::deque<Call> calls;                 // functions of the program that belong to this piece
  std::vector<uint32_t> everyPiece;
  uint32_t lastMix[2] = {}, bus[3][3] = {}, busValue[3][3] = {};  // TV, first GamePad, second GamePad
  uint32_t silence = 0, pointers = 0, finalMix[2] = {}, busInfo[2] = {};
  std::map<uint32_t, uint32_t> users;     // threads between AXUserBegin and AXUserEnd, and how often
  struct Drop { uint32_t voice, back, priority, function, value; std::deque<Call> left; };
  std::map<uint32_t, Drop> drops;         // threads that take a voice away from another sound
};

}  // namespace rocsu
