# Architecture

How RocsU Native is planned to work. **Built so far:** `core/` and `tools/`, tested on Linux only, and a small `android/` app that tests the core on the device. The rest is a plan. Facts about other projects were
checked in their source code on 2026-12-28 unless marked otherwise.

## The big picture

```
 BUILD (once per game, on the device)
 dump folder ─▶ RPX reader ─▶ translate every instruction ─▶ ARM64 code file (private to the app)
 code/ content/ meta/

 PLAY
 ARM64 code file ─▶ loader ─▶ game runs ─┬─▶ Cafe OS functions (threads, files, input, sound)
                                         └─▶ GX2 ─▶ Vulkan (shaders: Latte ─▶ SPIR-V, saved after first use)
```

| Word | Meaning |
| --- | --- |
| RPX / RPL | The Wii U's program file / library file |
| Cafe OS | The Wii U's operating system. `coreinit` is its core library |
| GX2 / Latte | The Wii U's graphics functions / its graphics chip |
| SPIR-V | The shader format Vulkan reads |
| Interpreter | Runs instructions one at a time. Slow, simple, good for checking |

## Parts

| Folder (planned) | Job | Runs on Linux? |
| --- | --- | --- |
| `core/loader` | Read RPX/RPL, unpack sections, link imports | Yes |
| `core/ppc` | Decode PowerPC; the interpreter | Yes |
| `core/translator` | Make ARM64 code, save it, load it | Yes (its output runs under QEMU) |
| `core/os` | Our versions of the Cafe OS functions | Yes |
| `runtime/gfx` | GX2, textures, shaders, Vulkan | Yes, with a software Vulkan driver |
| `tools/` | Command-line versions, for tests | Yes |
| `android/` | App: game picker, build screen, controls, logs | No |

## Main decisions

### 1. Make ARM64 code directly; do not ship a compiler
XenonRecomp turns PowerPC into C++ and needs a PC compiler afterwards. Doing that on a handheld means
shipping a large compiler and long, memory-hungry builds. We go PowerPC → a small in-between form → ARM64,
with the [xbyak_aarch64](https://github.com/fujitsu/xbyak_aarch64) library (Apache-2.0). Cemu uses the same
library. *Cost:* we must do our own optimizing, so early code will be slow.

### 2. The interpreter comes first and stays
It has two jobs: a **reference** to compare translated code against, and a **safety net** for code the build
could not find ahead of time (for example, a jump whose target is only known while playing). Every use is
logged, so we can measure how much the "once" in "translate once" really covers.

The translator covers *every* instruction in the program's code. The code falls into blocks. A block starts where a jump may land: a direct jump's target,
the place after a call or an unconditional jump, and everything that the program's relocations point to. Within a block, the program's registers stay in
registers of the device, floats in single precision if they fit exactly. They go back to memory (`State`) before the block can be left, so the system
functions and the interpreter always find them there. If a jump lands inside a block after all (compilers store some jump tables as distances, which are hard to
spot), the interpreter goes on to the next block, and the log counts it. Until 0.0.14-d, every register went to memory after every instruction.

**Thread-local variables:** some games have variables of which every thread gets its own copy. The program says where they are with two numbers (relocations 68 and 78),
and asks `__tls_get_addr` for the address. Every thread gets its copy when it is created (`System::create`), so that asking needs no lock. Cemu makes it at the first question. Only the program's own variables work, not those of another library.

### 3. Memory
Wii U addresses are 32-bit. We reserve a 4 GB range of address space (reserved, not used RAM) and add each
game address to its start. The game's memory stays big-endian; every read and write swaps bytes with ARM64's
`REV` family. Texture and vertex data follow the byte order set by the game's GX2 state.

### 4. Paired singles
A Wii U float register can hold two numbers at once. We store both as 64-bit doubles, as the first version,
because the chip keeps extra precision in places. Special cases (rounding, `ps_madds`, the `psq_l`/`psq_st`
packed formats) follow the public IBM 750CL manual. QEMU cannot check these: a `ps_add` test crashed it.
We check them with hand-worked answers from the manual and by comparing with Cemu's and decaf's interpreters.

### 5. Running the code on Android
The app (`android/`) is plain Java with no extra libraries. It starts `rocsu-cli` in its own process to build and run a game,
so a crash or a cancel never takes the app down. It asks for access to all files, for two reasons: Android's folder picker
cannot be finished with a gamepad, and the process that runs the game needs normal file paths.

**Look:** lapis lazuli, a deep blue stone with flecks of gold. A game is a stone. Its shape comes from the hash of
its program, so no game art is needed. Its colour is one of 16 gems (`Gem.java`), given when its build starts: one that no other
built game has, as long as there are any left. Settings are cards (`Card.java`): a sign, a name and how it is now. A card is only
there if it does something. The second screen explains the selected card. Gold marks the likely next step. Peanuts Native inspired the idea of one strong theme;
no code or art was taken from it.

**Movement:** one clock (`Motion.java`) moves everything, once per screen refresh. It stops when nobody presses anything for a
minute, while a program runs, and when the app is not on screen, because battery use is part of our goal.

**Large programs:** a PowerPC call reaches 32 MB and an ARM64 jump 128 MB. System functions sit in the lowest 32 MB, where an
absolute PowerPC jump reaches them from anywhere. Long translations get relays: copies of the shared jump code.

Generated code is stored in the app's private folder, never on the SD card, where other apps could change it.
Its hash is checked, it is loaded into memory, and memory is never writable and executable in the same mapping.
Cemu's Android fork WatermelonU makes and runs code in its process with a current Android target (35), so
this is possible. **Tested on a Thor Max** in 0.0.2-a: it works.

A build is reused only if the game hash, the translator version and the settings all match.

### 6. Cafe OS: replace, do not translate
Game code (the RPX, and RPLs in the dump) is translated. Nintendo's system libraries are **replaced** by our
own functions, so no console firmware is needed. rpxrecomp shows the other way: it can translate the console's
own libraries, but needs a system dump and decrypted firmware. We will not require that.

The Wii U has three CPU cores with its own thread rules. We start with strict, predictable scheduling and loosen
it only when measured.

There are two ways (`System` in `core/os/system.cpp`):

**In turns** (the tests, and a setting in the app): one host thread plays all three cores. A turn ends at a system function, or after
10,000 jumps back in the translated code: a loop may wait for another thread without calling the system. The jumps are counted in a host register
(one more instruction for each jump back), not with a clock, so a run can be repeated exactly. Tests pass `shuffle=<number>` to get another order. The program's files are two places, `/vol/content` (read only) and
`/vol/save`; paths cannot leave them. Timer functions of the program run on a thread of their own.

**At once** (`at-once`, on in the app): one host thread for each core. The translated code runs freely. System functions run one at a time, under one lock (`enter` and `leave`); the few
that touch nothing shared, such as `memcpy` and `OSGetTime`, are marked `quick` and need no lock. A core without work sleeps until `news()` tells it that a thread became ready or a time was
moved. Work that needs nothing of the system, such as reading a file or copying a picture, is done beside the lock (`aside`), so the other cores go on. `OSSuspendThread` waits until the other core has really stopped (`settle`). Such a run cannot be repeated exactly, so a rare fault is looked for with turns and `shuffle` first.
Ordinary reads and writes get no extra waits for the other cores, as in Cemu's ARM64 translator; the program's own `sync` and `lwarx`/`stwcx.` are translated exactly.

### 7. Graphics
- **Late pictures:** the console's screen refreshes 59.94 times a second, and a late picture waits for the next time. Ours is shown at once, and the beat starts again from it (`vsyncAfter` in `core/os/gx2.cpp`). Pictures in time keep the console's beat
- **Counted points:** a program asks how many points of some drawings can be seen (`GX2QueryBegin`). The chip counts only within one rendering, so `vulkan.cpp` adds up several counters (`Count`). The answer is
  written into the program's memory when its list is done: looked at after every picture, and when the program asks for an answer that is not there yet
- `core/os/gx2.cpp`: GX2 functions write the same kind of command packets as the console into a list. `runtime/gfx/gpu.cpp` reads that
  list, keeps the chip's registers and describes each draw; `runtime/gfx/vulkan.cpp` draws it. So display lists work by themselves, and a
  second "renderer" that only writes down the draws lets ARM64 and PC be compared without a graphics chip.
- **Another graphics driver:** the user can add a `.zip` with one (`Drivers.java`). It is unpacked into the app's private files; only names without folders, `.so` files and `meta.json` are taken.
  `third_party/libadrenotools` then opens Android's Vulkan with it, and `VulkanOptions::library` hands that to the renderer. That library is only loaded when a driver was chosen, because it changes the
  rules of Android's program loader. If the driver cannot be opened or started, the device's own is used, with a NOTE. A file (`driver-tried`) stays until pictures were shown; if it is still there, the app goes back to the device's own.
  Turnip can be tried on a PC without the chip: build Mesa with `-Dvulkan-drivers=freedreno -Dtools=drm-shim`, then run with its `libfreedreno_noop_drm_shim.so` preloaded and `FD_GPU_ID=740`. It prepares shaders and commands, but draws nothing.
- **Crashes:** `app.cpp` (`crashed`) writes the signal, the thread's name and the places in the libraries into the log, then leaves the rest to Android. `Crash.java` adds what Android knows. Neither writes memory or registers: those can be parts of a game.
- The program and the graphics run at the same time. The program's thread only writes commands and hands them over as numbered lists (`Graphics::submit`); the graphics thread carries them out in order.
  A finished picture counts as shown only when its list is done, and `GX2DrawDone` waits for its list, so a program never sees memory change too early. Only the answers to "can this be seen?" may come later: the program gets them from `GX2QueryGetOcclusionResult`, which then waits. If it can read them in a way that we do not see (from a display list, or an answer meant for the chip), `GX2DrawDone` waits for them, too. News about changed memory (`System::touched`) waits in the same lists.
  A program can be at most two pictures ahead.
- A third thread talks to Vulkan (`runtime/gfx/relay.cpp`). `gpu.cpp` puts finished jobs in a row, and everything a job needs is in it: this thread never looks at the program's memory. It may be one picture behind.
  An error therefore comes later than the drawing that caused it; what may be left out is left out there. `settle()` waits until everything is done.
- Anything the renderer does not know stops the program with its name. It never draws something else instead.
- Vulkan 1.3 is needed. A program that draws runs on its own screen (`GameActivity`), in its own Android process, so a crash cannot close the app.
- **Shaders** are the small programs that run on the graphics chip. `runtime/gfx/shader.cpp` translates the console's (Latte, a relative of AMD's R700)
  directly into SPIR-V, the form that Vulkan reads. The plan was to adapt Cemu's translator, which writes GLSL text that a second large library (glslang)
  then turns into SPIR-V. We changed it in 0.0.8-a: one step instead of two is quicker on a handheld, needs no extra library, and is small enough to test
  every calculation. Cemu's and decaf-emu's translators were read to learn how the chip behaves. The list of calculations is `shader_ops.def`.
- An instruction the translator does not know stops the program with its name, never with a wrong picture.
- The tests do not only trust our own reading of the chip: `scripts/make_test_shaders.py` lets LLVM, which has its own compiler for the R700, make shaders
  from C, and the answers must be those of the same C code on the processor.
- The final form of a shader depends on settings seen only during play. Shaders are therefore translated on
  first use (saving them for the next start comes later). Expect stutter on a first play.
- **Texture layout ("tiling"):** Wii U textures are shuffled in memory. `runtime/gfx/tiling.cpp` (adapted from Cemu, MPL-2.0) knows where every point is;
  `scripts/compare_tiling.sh` compares it with Cemu and decaf-emu. `texture.cpp` turns the chip's registers and the shuffled memory into plain pictures for Vulkan.
- **When memory changes:** a program must tell the console when it has written something for the graphics chip (`DCFlushRange`, `GX2Invalidate`). We listen to that and read
  the memory again then. In between, 64 small places of each picture are looked at once per picture on the screen, and all of it about once a second, in case we missed something.
- **Colors for the screen:** the program says if the TV gets sRGB. If the finished picture is not sRGB itself, its numbers are changed on the way, as the console does.
- **Parts of pictures:** a game can paint on one size or one layer of a picture. Each of them is a picture of its own for us, named by its address (`partOf`). When a shader reads the whole
  picture, the drawn parts are copied into it first, but only those that changed.
- **Controls:** Android's buttons and sticks go into `core/os/pad.h` from the screen's thread. The game reads them there as the Wii U's GamePad. A press that is shorter than the game's checks still counts once. A finger on the picture becomes a place on the GamePad's touch screen; the last place stays, as on the console. The microphone hears silence, or a noise made by us while the user holds the button for blowing. Android's motion sensors are turned into the GamePad's axes in `Pad::feel` (its y axis points down), and vibration comes back as a line of bits, 120 for a second, that the app's own thread hands to the motor.
- **Graphics states:** a game keeps several sets of settings in its memory. While one is in use, `gpu.cpp` writes every changed register into it, as the console's chip does.
- **What we cannot draw yet** ends the run with its name. For real games, the option `skip` leaves it out instead, counts it, and lists it at the end: nothing is hidden.
- **Kept shapes:** `Gpu::mesh` gives vertices and indices that stay the same a number, and the renderer keeps them in the chip's memory. They are made again when the program says that it changed that memory; a few times in a second we also look ourselves.
  With `graphics=checked`, every kept shape is made again and compared.
- **Kept shaders:** the driver's finished shaders are saved next to the build (`<build>.gpu`), with a fingerprint against damage. They stay on the device.
- **The sound thread goes first:** a thread that is woken by the sound (and one woken by that thread) gets turns until it waits again, for at most 2 ms. Pieces of sound are at least 1.7 ms apart, as in Cemu, so that the program can answer in between.
- **The app's own sounds** come from `scripts/make_sounds.py`: sine waves and noise, no recordings. `Sounds.java` plays them.
- **Sound:** `core/os/sound.cpp` has its own thread of the console, which makes a piece of sound every 3 ms, moves voices on and calls the program. It unpacks, resamples, filters and mixes them (32,000 samples in a second), runs the program's effects one piece later as on the console, and makes 48,000 samples in a second.
  A program may count the places of a voice from any block of its sound, also from one that comes later. Places are therefore turned into places from the start of memory before they are used (`fromBelow`).
  `core/os/speaker.h` keeps 50 ms of finished sound waiting for the device's speaker, and plays it up to half a percent faster or slower to keep that amount. The app plays it with Android's AAudio. Only the TV's sound is played.
- **New ways of drawing** (Vulkan pipelines) are prepared by two helper threads, because a driver can need many milliseconds for one. Until one is ready, a drawing with a depth test, on a picture that the program also drew on in the last picture, is left out. Everything else waits (`comesAgain` in `vulkan.cpp`). Tests that compare pictures wait always.
- **Notes for the next run** (`notes.h`): translated shaders in `<build>.gpu.shaders`, and all ways of drawing in `<build>.gpu.ways`. The next run prepares them all in the background, after whatever is needed at once. The files are only right for the same source files (CMake makes a fingerprint), every piece has a check number, and a run that dies while it tries the ways out loses them, so a crash cannot come again and again. They are made from the game and stay on the device.
- **Reading what was drawn:** a drawing stays in the graphics chip's memory. If a program reads that place as a texture, it gets the drawing, as long as the
  console's memory there has not changed. Reading it in another size or format is refused by name for now.

### 8. Game files
Input is a decrypted dump folder with `code/`, `content/` and `meta/`, or a `.wua` file, Cemu's archive of such a folder.
**Check game** (`core/loader/report.cpp`) follows the program from its known starts and lists the instructions and system
functions we do not have. `core/os/system.cpp` is the one table of system functions that exist, so the report and Run always agree.
The font RocsU Cut is our own, drawn by `design/font/make_font.py`.

A `.wua` file is packed, not encrypted: `core/loader/wua.cpp` reads it and `zstd.cpp` unpacks it. Both are our own code.
For now only the program and its name are taken out. Encrypted files and disc images are refused with a clear message.
Keys are never needed or read.

### Updates of the app itself

**The menu of a running game** lives in the game's process (`GameMenu`, `GameActivity`), on the second screen if there is one. The game can rest: its thread stops between two turns, and its clock
stands still (`System::pause`). While it rests, or runs, the window may go away and come back (`VulkanRenderer::newWindow`): that is how the screens change places, and how the user can leave the app for a moment.
Filters and the speed display are Android layers on top of the picture. They are not part of the game's picture.

**Frontends** (`Frontends.java`, `Launch.java`): a frontend lists files, so every built game gets a small text file in the folder RocsU-Games: our name, and the game's SHA-256. ES-DE and iisu
get an entry in their own lists, after a copy was kept; Daijisho and Cocoon import one JSON file. All of them start the activity `Launch` with a file's path or address. It has no intent filter, because
Android 15 compares a request with the filter and refuses what does not match. It passes the game on to the lobby, which can only start what is on its shelf and built.

The app asks GitHub for the newest release when it opens (at most once an hour) and compares build numbers. The release notes
must therefore contain "(build N)"; `scripts/release.py` writes it. The download must match the size and SHA-256 that GitHub gives,
and be this app with a higher build number. Android then asks the user, and only accepts our signature. This is the only use of the internet.

### 9. Target: AYN Thor Pro and up
Both have a Snapdragon 8 Gen 2 (Adreno 740). The Pro has 12 GB of RAM and the Max 16 GB (from press listings;
0.0.2-a checks the Max). Tests run on a Max, so memory use must be measured and kept low enough for a Pro.
The Lite and Base are not targets. We still ask Vulkan what it supports, and do not assume a memory page size
of 4 KB, since newer Android versions can use 16 KB.

### 10. Where a gain over Cemu can come from
The goal is that games which run badly on Cemu run better and use less battery here. A game can be slow for
different reasons, and translating ahead of time helps with only some of them:

| Why the game is slow on Cemu | Can we do better? |
| --- | --- |
| Pauses while CPU code is translated during play | Yes, this is our clearest advantage |
| The CPU work itself is too heavy | Maybe. We have minutes, not milliseconds, to optimize. We must prove it |
| Pauses while shaders are made | A little, by saving them. Cemu saves them too |
| The graphics chip is the limit | Not from translation. We adapt Cemu's graphics code, so expect about the same |
| Cemu has a bug in that game | Only if we fix that bug ourselves |

So we measure Cemu first (step 0.0.0) and choose the second game from the first two rows.

## What we learned from other projects

| Project | License checked | What it teaches us | Can we reuse code? |
| --- | --- | --- | --- |
| [Peanuts Native](https://github.com/igawa6/peanuts-native) | GPL-3.0-or-later; whole APK GPL-3.0 only; some parts MIT | App flow, build steps, logs, second screen, profiles. **Its translator does not help:** Switch games are already ARM64, so it only patches code | Yes, per file, with notices |
| [Cemu](https://github.com/cemu-project/Cemu) | MPL-2.0 | The best reference: Cafe OS, GX2, shaders, tiling, and a PowerPC → ARM64 translator | Yes. Its files stay MPL-2.0. No source file was found marked "Incompatible With Secondary Licenses", which would forbid mixing with GPL |
| [decaf-emu](https://github.com/decaf-emu/decaf-emu) | GPL-3.0-or-later; bundled parts vary | Clear interpreter, direct SPIR-V shaders, PowerPC tests. Last commit 2023 | Yes, with notices |
| [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) | MIT; its bundled GNU disassembler has its own license | Finding functions and jump tables; its known limits. Xbox 360 has different vector instructions | Yes for MIT files; check `thirdparty/` separately |
| [rpxrecomp](https://github.com/sunryze-git/rpxrecomp) | GPL-2.0-or-later | **Closest to us**: a Wii U recompiler for Linux PCs. It lists 3 of 7 games reaching gameplay; Captain Toad is not listed | Yes (used under version 3), with notices |
| [WatermelonU](https://github.com/SapphireRhodonite/Cemu) | MPL-2.0 (Cemu fork) | Cemu on Android with dual screen; ARM64 fixes | Yes, as for Cemu |
| [wut](https://github.com/devkitPro/wut) | zlib | Community-made headers naming Cafe OS functions; toolkit for homebrew | Yes |
| [libadrenotools](https://github.com/bylaws/libadrenotools), with [linkernsbypass](https://github.com/bylaws/liblinkernsbypass) | BSD-2-Clause; its `kgsl.h` has another license | Opens a graphics driver that the user picked | Yes (approved by the user on 2026-12-31), without `kgsl.h` |
| [CafeRecomp](https://github.com/hardkiller2565123123/CafeRecomp) | Mixed: MPL-2.0 and GPL-3.0 parts | Another PC Wii U recompiler | Reference only for now |
| [nWiiURecomp](https://github.com/BlackLineInteractive/nWiiURecomp) | **None usable**: its LICENSE file only says "404: Not Found" | Another PC Wii U recompiler | **No** |

This is a careful reading, not legal advice. Compatible licenses still need credit: see the rules in CLAUDE.md.

## How we test

| Level | Where | What it proves |
| --- | --- | --- |
| Instruction tests | Linux | Interpreter matches QEMU (normal instructions) or the manual (paired singles) |
| Comparison tests | Linux, with ARM64 code under QEMU | Translated code gives the same registers and memory as the interpreter |
| Our own homebrew | Linux, then Thor | The parts work together, with no Nintendo files |
| Real game | **Only on the user's Thor** | The game works. The log comes back; game files never do |

Checked in this project's Linux container: PowerPC code with paired singles can be assembled, normal PowerPC and
ARM64 programs run under QEMU, generated ARM64 code can be made and run, and 4 GB can be reserved.
**Not checked when this was planned:** anything on a Thor, building an Android app, building a Wii U homebrew file.
