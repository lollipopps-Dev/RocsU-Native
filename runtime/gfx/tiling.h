// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// Where the points of a Wii U picture are in memory. The chip shuffles them ("tiling"), so that neighbours are close together and all memory chips are busy.
// Adapted from Cemu, src/Cafe/HW/Latte/LatteAddrLib and src/Cafe/OS/libs/gx2/GX2_Surface.cpp, commit f1e764eabd1c14e367659ba1fae3b03383105ed2.
// Changed by RocsU Native: one place for all sizes, only what we use, sizes checked, refusing instead of guessing.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace rocsu::gfx {

enum class Shape : uint32_t { Line, Flat, Solid, Cube, Lines, Flats, FlatSmooth, FlatsSmooth };  // 1D, 2D, 3D, cube, lists of 1D and 2D, 2D with smoothed edges
constexpr bool isMacro(uint32_t mode) { return mode >= 4 && mode < 16; }  // tiles of tiles
constexpr bool isThick(uint32_t mode) { return mode == 3 || mode == 7 || mode == 11 || mode == 13 || mode == 15; }  // four layers together
constexpr bool isPacked(uint32_t format) { return (format & 0x3F) >= 0x31 && (format & 0x3F) <= 0x35; }  // BC1 to BC5: blocks of 4x4 points

struct Surface {  // a picture as the program describes it. Format: GX2's number, mode: how it is shuffled
  Shape shape = Shape::Flat;
  uint32_t width = 1, height = 1, depth = 1, levels = 1, format = 0, smooth = 0, mode = 0, swizzle = 0;
  bool forDepth = false, forScreen = false, forColor = false;  // GX2's uses 4, 8 and 2
};
struct Level {  // one size of the picture (0: the full one). Counted in elements: points, or blocks of 4x4 points
  uint32_t mode = 0, bits = 0, pitch = 0, height = 0, depth = 0, size = 0, align = 1, pitchAlign = 1, heightAlign = 1;
};
uint32_t bitsOf(uint32_t format);  // for each element. 0: not a format for pictures
bool levelOf(const Surface& s, uint32_t level, Level& out);  // false: a size or format that does not exist

struct Layout { uint32_t size = 0, smallerSize = 0, align = 0, pitch = 0; std::array<uint32_t, 13> offsets{}; };
bool layoutOf(Surface& s, Layout& out);                    // GX2CalcSurfaceSizeAndAlignment. Also chooses the mode, if the program leaves it to the console
uint32_t offsetOfLevel(const Surface& s, uint32_t level, uint32_t swizzle);  // from the start of the smaller sizes, for level 1 and up

// A name for one layer of one size: the address where it starts. Good enough to tell parts of pictures from each other. 0: there is no such part.
uint32_t partOf(const Surface& s, uint32_t image, uint32_t smaller, uint32_t level, uint32_t layer, uint32_t swizzle);

uint32_t elementAt(const Level& l, uint32_t x, uint32_t y, uint32_t layer, uint32_t swizzle, bool isDepth);  // in bytes. swizzle: bits 8-10 of the address
// Copies `width` x `height` elements of one layer into plain rows. False: some of them are outside of `size`.
bool unshuffle(const Level& l, uint32_t width, uint32_t height, uint32_t layer, uint32_t swizzle, bool isDepth, const uint8_t* from, uint64_t size, uint8_t* to);
// The other way round: from plain rows to `size` bytes of memory.
bool shuffle(const Level& l, uint32_t width, uint32_t height, uint32_t layer, uint32_t swizzle, bool isDepth, const uint8_t* from, uint8_t* to, uint64_t size);

}  // namespace rocsu::gfx
