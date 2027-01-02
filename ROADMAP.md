# Roadmap

Same goals and order as the [README](README.md#roadmap). README's 0.0.1 to 0.0.3 keep their meaning but are split
into small steps, and its "Next" items get numbers. **Now: 0.0.1 is done on Linux (2026-12-28). 0.0.2-a passed on a Thor Max (2026-12-28). So did 0.0.2-b. 0.0.2-c could not open the user's games on the Thor. 0.0.2-d fixes that for `.wua` files and needs a run on the Thor. The user's real game then built on the Thor with 0.0.2-e or later (2026-12-29), but cannot run: system functions are missing. 0.0.3-a is done on Linux. 0.0.3-b gave its report for Captain Toad on the Thor (2026-12-29). The user chose to go on (2026-12-29). 0.0.5 is done on Linux (2026-12-29), and its app passed all 13 tests on the Thor Max. 0.0.4 is only partly shown: see below. 0.0.6 passed on the Thor Max (2026-12-29). The user asked for updates from inside the app: 0.0.7-a. 0.0.7-b, the first graphics, passed on the Thor Max (2026-12-29), and so did updating from inside the app. The user asked for a new look of settings and updates: 0.0.7-c. It passed on the Thor Max too (2026-12-29). 0.0.8 is split: 0.0.8-a, shaders, drew the right pictures on the Thor Max (2026-12-29) but failed one test there; 0.0.8-b fixes that. 0.0.8-c, textures, passed on the Thor Max (2026-12-30), so 0.0.8 is done. 0.0.9 is split: 0.0.9-a lets Captain Toad go past its start, and on the Thor it came through `GX2Init` but stopped while it set up its threads (2026-12-30). 0.0.9-b fixed that, and came to the console's window for error messages (109,539 system calls). 0.0.9-c adds it.** Steps without a mark are not started.

Rules: do one step at a time. **Pass** means every part of the test passes. If a step fails, fix it or change the plan
together; do not skip it. 🐧 = tested on Linux. 📱 = you test it on the Thor.

**Goal:** games that run badly on Cemu run better and use less battery on RocsU Native, on a Thor Pro or up.

## 0.0.0: Measure Cemu first

No code. This tells us whether the goal is reachable, before months of work. It can run beside 0.0.1.

| Step | Do | Pass if | Fail if |
| --- | --- | --- | --- |
| **0.0.0** 📱 | On your Thor Max, play your own games in a Cemu build for Android. Same scene for 10 minutes, twice, same settings. Write down frame rate, stutters, CPU and graphics load, battery used | We have numbers for Captain Toad and at least one slow game, and one slow game is held back by the **CPU**, not graphics | Every slow game is held back by graphics. **Then the speed goal needs a rethink** |

## 0.0.1: Translate and run a small homebrew test program

All on Linux. "Homebrew" means a small program we write ourselves, with no Nintendo code.

| Step | Build | Pass if | Fail if |
| --- | --- | --- | --- |
| ✅ **0.0.1-a** 🐧 | Project skeleton, `LICENSE` file, automatic tests, check for forbidden files | One command builds for x86-64 and ARM64 and runs a sample test on both; adding a fake `test.rpx` is caught | Either build or the check fails |
| ✅ **0.0.1-b** 🐧 | RPX reader | Reads our homebrew RPX; sections, imports and start address match a second tool (`readrpl`). 10,000 damaged files give a clean error | Any mismatch, crash or hang |
| ✅ **0.0.1-c** 🐧 | Interpreter: whole numbers, memory, jumps | Results equal QEMU's PowerPC for every supported instruction, 1,000 random inputs each | One wrong register or byte |
| ✅ **0.0.1-d** 🐧 | Interpreter: floats and paired singles | Normal floats equal QEMU. Paired singles equal hand-worked answers and Cemu's or decaf's interpreter; differences are explained using the manual | An unexplained difference |
| ✅ **0.0.1-e** 🐧 | Translator: whole numbers, memory, jumps | ARM64 result equals the interpreter's for the 0.0.1-c tests, plus 10,000 random short programs | One difference |
| ✅ **0.0.1-f** 🐧 | Translator: floats and paired singles | Same check with the 0.0.1-d tests | One difference |
| ✅ **0.0.1-g** 🐧 | Find functions, save the code file, load it in a new process | The homebrew RPX is translated, saved, reloaded and **prints the expected text and checksum**. The same input gives an identical file twice | Wrong output, or a silent switch to the interpreter |

**Results.** Tested on Linux, with ARM64 code under QEMU. **Not tested on a handheld.**

- 166 instructions, 1,000 random cases each: the interpreter gives the same answers as QEMU's PowerPC.
- 26 paired-single instructions, 20,000 cases each: the same answers as Cemu, except where Cemu rounds `ps_madd` twice
  and turns tiny `ps_mul` results into zero.
- 208 instructions, 1,000 cases each, and 10,000 random programs: translated code equals the interpreter.
- Our homebrew RPX prints the expected text and checksum, with no use of the interpreter.

Known gaps, on purpose for now:
- QEMU's `fnmadd` family breaks the manual's rounding rule in two of four rounding modes. We follow the manual.
- Not modelled: most float status flags, "flush tiny numbers to zero" mode (FPSCR NI), float instructions that also set CR1.
- What the chip does with NaN in `psq_st` is a guess. `fres` and `frsqrte` use Cemu's tables, not a real console.
- The code is **slow and large** (about 5 times the PowerPC size): every register goes through memory. Speed comes later.

## 0.0.2: First Android app

| Step | Build | Pass if | Fail if |
| --- | --- | --- | --- |
| ✅ **0.0.2-a** 📱 | Tiny app: device facts, plus "can it run code we generate?" | On your Thor it shows model, Android, memory and Vulkan version, and generated code returns the right number | Android refuses to run it. **Then we stop and rethink** |
| ✅ **0.0.2-b** 📱 | The translator inside the app | The Thor passes the same tests as Linux, and the homebrew prints the same checksum | Any difference |
| ⏳ **0.0.2-c** 📱 | Game picker, build screen, log export, all usable by gamepad | Without touching the screen: pick the homebrew folder, build, run, export the log. Cancel and retry both work | Any step needs touch, or the app crashes |

**Results of 0.0.2-a.** Tested on a Thor Max: generated code gives the right answer. Android 13 (API 33), chip QCS8550,
15,255 MB of memory, Adreno 740, Vulkan 1.3.128, 4,096-byte memory pages.

**Results of 0.0.2-b.** Tested on a Thor Max: all 12 tests passed.

**Results of 0.0.2-c.** Failed on a Thor: the folder with games was refused as "disc image or archive". 0.0.2-d must pass the
same test, and open a `.wua` file. The user also asked for a moving, smooth design; how smooth it is must be judged on the Thor.

**Results of 0.0.2-d.** On the user's Thor a real `.wua` file opened. Building it failed with "a call is too far away", because
the game has more than 16 MB of code. 0.0.2-e fixes that.

How 0.0.2-b tests: the app starts the same test programs as Linux, each in its own process. A handheld has no QEMU, so the
interpreter is compared with fingerprints of QEMU's answers, made when the app is built. The comparison with readrpl and
the forbidden-file test stay on Linux.

## 0.0.3: "Check game" report for Captain Toad

| Step | Build | Pass if | Fail if |
| --- | --- | --- | --- |
| **0.0.3-a** 🐧 | Report tool: file hashes, functions found, unknown instructions, Cafe OS functions needed and missing | Correct on homebrew with one unknown instruction and one missing function planted | A planted problem is missed |
| **0.0.3-b** 📱 | The same report in the app, on your own dump | Finishes on Captain Toad and exports a log with no game data in it. An encrypted dump gives a clear message | Crash, or game data in the log |

**Result on the Thor Max (2026-12-29, version 0.0.3):** Captain Toad has 15,408 functions and 1,395,234 instructions found, about 98% of
its code section, and **no unknown instructions**. It uses 359 system functions: 1 ready, 358 missing. The biggest groups are coreinit (the
basics) 123, gx2 (graphics) 122 and snd_core (sound) 61. The other 52 are controllers, saves, microphone, sound effects, app switching and
accounts. Super Mario 3D World also builds, and misses 548. The numbers count places in the code, not how often a function runs. Not checked
in this run: the message for an encrypted dump.

**Decision point:** the report shows the real size of the remaining work. We review everything below before going on.

## Next: Boot the game and draw its first frame

| Step | Build | Pass if | Fail if |
| --- | --- | --- | --- |
| **0.0.4** 📱 | Translate all of Captain Toad (not run yet) | Build finishes on the Thor; every unknown instruction is listed; two builds are identical. Time, size and memory are recorded | Crash, out of memory, or an unlisted gap |
| **0.0.5** 🐧 | Cafe OS basics: memory, threads, locks, timers, files | Homebrew tests for each pass 100 times in a row | One failure or freeze |
| ✅ **0.0.6** 📱 | Start the game without graphics | The log shows the game reaching its first graphics setup call (`GX2Init`), 10 starts out of 10 | Crash or freeze before that |
| ✅ **0.0.7-a** 📱 | Updates from inside the app; the rock moves with the D-pad (asked for by the user) | On the Thor, the app finds the next release and installs it over itself; games and builds stay | It finds nothing, or the update fails |
| ✅ **0.0.7** 🐧📱 | GX2 on Vulkan: clear the screen, draw a triangle (released as 0.0.7-b) | Homebrew image matches the reference on Linux and Thor; no Vulkan validation errors | Wrong image or any error |
| ✅ **0.0.7-c** 📱 | The update as a card over almost the whole screen; a different rock color for each built game; settings and the game page as cards (asked for by the user) | On the Thor: the update opens by itself; no two of up to 16 built games have the same color; every card can be reached with the D-pad and is explained on the second screen | A repeat, or a card that cannot be reached |
| ✅ **0.0.8-a** 🐧📱 | Shader translation | Each homebrew shader gives valid SPIR-V and the expected image, on Linux and the Thor | Any wrong image or invalid shader |
| ✅ **0.0.8-c** 🐧📱 | Textures, with the console's shuffled layouts | Test textures match exactly; shaders that read them give the expected image | Any mismatch or invalid shader |
| **0.0.9-a** 🐧📱 | The last 107 system functions of Captain Toad: sound without hearing it, graphics states, copies. What cannot be drawn yet is left out and listed | Homebrew tests pass on Linux; on the Thor the game goes past `GX2Init`, and the log lists what is missing in its pictures | It stops without a reason in the log |
| **0.0.9** 📱 | **Captain Toad's first frame** | A recognizable picture that matches your console, 5 starts out of 5 | Black or garbage screen |

**0.0.4, what is shown so far:** on the user's Thor Max the whole of Captain Toad builds, and Check game lists no unknown instructions.
Still open: two identical builds of the real game (shown only for our own programs), and time, size and memory written down.

**0.0.6, how it is tested:** the app's "Try to start" starts the game 10 times and stops at `GX2Init`. On Linux, `tests/homebrew/boot.c` does the
same with our own program (10 of 10), and three programs that never get there must be explained in the log.
**Result on the Thor Max (2026-12-29):** Captain Toad reached `GX2Init` 10 times out of 10, each time after 293 calls to 34 system functions in 0.03 seconds.
No instruction was outside the build; 103 rare cases went to the interpreter. That covers only the first moments of the game.
Sound (`snd_core`, 61 functions) is still missing. The game does not need it before the graphics.

**Result of 0.0.7 on Linux (2026-12-29):** `tests/homebrew/triangle.c` draws 240 pictures: a cleared screen, a turning triangle, and a still picture with depth,
a hidden back side, cut-off and mixed colors. The still picture matches `tests/make_triangle.py`, which calculates it without any of our C++ code, on two
software Vulkan drivers (Mesa's lavapipe and SwiftShader): the largest difference is 1 of 255. Khronos' checker, with its test for missing waits switched on, had no complaint.
A triangle that is one point too narrow and an unknown shader were both refused. Translated ARM64 code under QEMU gives exactly the same drawing commands as the interpreter.
**Result on the Thor Max (2026-12-29):** "Test the graphics" says PASSED, and the triangle turned smoothly. The checker runs only on Linux.
Known limits: only pictures laid out line by line (real games use a shuffled layout), no textures, no stencil, lines or points; the GamePad's picture is made but not shown.

**Result of 0.0.7-c on the Thor Max (2026-12-29):** the user says that everything works.

**Result of 0.0.8-a on Linux (2026-12-29):** 32,512 answers of translated shaders are all right, and the picture of three lit cubes matches the calculated one. The Android emulator (SwiftShader) gives the same. `test_shader` draws every calculation of the graphics chip that is
supported, `tests/homebrew/cube.c` is a program with real, compiled shaders. Shaders that read textures or do rare things are refused by name.

**Result of 0.0.8-a on the Thor Max (2026-12-29):** both pictures right, 19 of 20 tests passed. **Failed:** 8 of 32,512 shader answers. All 8 are
1 / square root of minus zero, where Adreno's driver forgets the sign. 0.0.8-b works that case out itself. 610 more answers with endless numbers or
"not a number" differ from what we expect of the console; 0.0.8-b lists which ones. Captain Toad now misses 122 system functions.
Seen in the same log, for later: Minecraft: Story Mode cannot be opened ("relocation type 68").

**Result of 0.0.8-c on Linux (2026-12-30):** where the points of shuffled pictures are was compared with Cemu and decaf-emu: 99,991 pictures, 137,660,416 points, no difference.
`test_texture draw` reads every supported format, shape and way of reading with shaders: 86,627 answers, all right, no complaint of Vulkan's checker.
`tests/homebrew/textured.c` shuffles its pictures with its own code, also reads a picture that it drew itself, and matches the calculated picture. All 12 mistakes
planted on purpose were found. Damaged shaders found one real mistake (comparing with a 3D texture), now refused.
Known limits, each refused by name: smoothed edges (AA), lists of 1D or cube textures, borders in other colors than black and white, reading a drawing in another size
or format, reading its smaller sizes. Drawing is still only on 8-bit colors, and shapes made of four corners ("quads") are missing.

**Result of 0.0.8-c on the Thor Max (2026-12-30):** the user says that everything passed. The log was not seen, so which of the answers with endless numbers
or "not a number" differ from the console is still open.

**Result of 0.0.9-a on Linux (2026-12-30):** `tests/homebrew/sound.c` checks when sound moves on, repeats, ends and calls the program, 10 of 10 runs. `tests/homebrew/states.c`
draws with two graphics states, copies, strips, quads and lines, and matches the calculated picture, without a complaint of Vulkan's checker. 7 mistakes planted on purpose were all found.
A real game now runs with `skip`: a draw that we cannot do yet is left out, counted and listed by name. Our own test programs stay strict.
Known limits: nothing can be heard; geometry shaders, stream out, tessellation, whole-number colors,
smoothed edges and drawing on a part of a picture are left out; time that the graphics chip measures is not real.

**0.0.9-c on a Thor (2026-12-30):** Captain Toad made 5 or 6 pictures and about 522,000 system calls, then froze in a loop without system calls. All 14 things left out
were in color format 19 (10 bits per color). 0.0.9-d ends turns inside of loops and draws on 22 color formats: on Linux each one is cleared, drawn on, mixed, read and shown, and compared with
a calculation. 5 of them (with a sign) cannot be mixed by the software chip, so that part is not tested.

**Result of 0.0.5 (2026-12-29, Linux):** `tests/homebrew/system.c` tests memory, threads, locks, timers and files. 100 of 100 runs passed with
the interpreter on a PC, and 100 of 100 translated under QEMU. Every run lets the threads take turns in another order. Of 12 bugs planted on
purpose, 11 were found; the test was extended for the last one. The same test is in the app, not run on a Thor yet. All 123 coreinit
functions and variables that Captain Toad uses exist; none of them has been used by a real game yet.
Known limits: a
thread that holds a lock does not get the priority of the one waiting for it; file reads are never in the background.

## Next: Reach the title screen and menu

**0.0.9-d on a Thor Max (2026-12-30):** no freeze. 56 seconds, 2,483 pictures (about 44 per second), 60,837 draws, 371,696 left out: mostly polygon offset, several color buffers, parts of
pictures, formats that Adreno cannot mix (32 bits with a point, depth), shaders that read uniform blocks at a calculated place, and points. 0.0.9-e has all of these.

**Done on Linux for 0.0.9-e (2026-12-30):** several pictures at a time, stencil, polygon offset, depth only. Every size and layer of a picture is a drawing of its own,
and is put together when a shader reads the whole picture; reading what is being painted on works the same way (`textures_drawn`, "drawn parts"). With `skip`, smoothed edges (AA) are drawn with one value
for each point, as Cemu does, and the log says so. The controls: all buttons and both sticks (`tests/run_pad.sh`); leaving a game is now + and - held for a second, or "back".
Not tested on a handheld. Still left out: geometry shaders, stream out, polygons drawn as lines or points, one color for several pictures, shaders that read a smoothed picture.

**0.0.9-e on a Thor Max (2026-12-30):** 81 seconds, 2,325 pictures (about 29 per second, with much more drawn in each), 338,366 draws, 67,778 left out, all for one reason: the game uses the same
memory for several pictures, one after the other, and an old picture was in the way of the new one. In 0.0.9-f the newest picture counts. Tested on Linux: a large and a small picture take turns in the same memory.
The user also asked for a menu in the game (Back button): it is in 0.0.9-f. Frame rate, picture quality and frame generation are for later, as the user said, and so is putting a save backup back.

**0.0.9-f on the Thor Max (2026-12-30, Captain Toad):** Tested by the user: the game is on the screen, the controls work, and the first challenge was finished. Failed: the colors (too much contrast)
and the speed (it feels like a quarter of the right speed). Both are worked on in 0.0.10: the change to sRGB for the screen, and no more reading of all picture memory after every batch.
**0.0.10 on the Thor Max (2026-12-30):** about 29 pictures in a second; 11,973 of 559,085 drawings left out. The user says: still too slow, and no sound. Nothing was said about the colors.
One picture took 34 ms, one step after the other: game code 8, reading shapes 5, graphics commands 6.5, drawing 4, waiting for the chip 3, idle 5.5. It must be under 16.7.
**0.0.11:** the graphics have their own thread, so these times overlap, and there is sound. Tested on Linux only.
**0.0.11 on the Thor Max (2026-12-30):** about 45 pictures in a second, colors right. **Failed: completely silent.** It also jitters, and heavy scenes are slow; 30,513 of 1,012,470 drawings left out.
**0.0.12** is therefore still about sound and speed: the answer of `AXUserIsProtected`, the driver's shaders kept between runs, and unchanged vertices kept in the chip's memory. Tested on Linux only. The steps after it move by one number.
**0.0.12 on the Thor Max (2026-12-31):** sound is heard for the first time, and the first level can be played. **Failed:** in the level the sound goes on and off, and there are only about 29 pictures in a second.
The game's thread needs about 17 ms for a picture and the graphics thread about 27 (startup: 17 in all). Kept shaders work, but were not the main brake. 10,226 of 1,901,745 drawings left out.
**0.0.13:** the game's sound thread gets its turn first, volumes stop at their goal, the drawing is split over two threads (`runtime/gfx/relay.cpp`), and Android is told how long pictures take. The user also asked for
sound effects and lobby music in the app. Tested on Linux only. The steps after it move by one number.
**0.0.13 on the Thor Max (2026-12-31):** the frame rate is steady, except when something happens (getting a gem, pulling a plant). **Failed:** sound for 1 to 2 seconds, then 15 to 20 seconds of silence. The log: 17 to 20 ms for a picture, almost no late pieces of sound, no slide too far, up to 204% loud before cutting. The user asked for two more versions of 0.0.13:
- **0.0.13-b, only sound:** places in packed sound that lie before the start they are counted from were read from empty memory, which made streamed music silent. A change of only the end or the loop no longer moves the place that plays. Also the volume of the whole TV and GamePad, and a limiter (`core/os/limiter.h`). Test: `tests/homebrew/stream.c`, no sample missing. Tested on Linux only.
- **0.0.13-c, only frame drops:** ways of drawing (Vulkan pipelines) are prepared by two helper threads, graphics memory is used again, Android is asked for 11 ms instead of 14, and the log names the slowest pictures and their reasons. Test: `cube-later` in `tests/run_picture.sh`. Tested on Linux only. **Result on the Thor Max (2026-12-31):** the user says that the music is great. The pictures still drop a little when a level starts and when entering the water in level 2. Coins are transparent from some viewpoints: reason not known. 5 minutes used 1% of the battery, in the silent modes for performance and fan.
- **0.0.13-d, starting a level:** of the slowest picture (272 ms), 220 ms were waiting for shaders. Translated shaders and ways of drawing are remembered for the next run and prepared when the game starts. Test: the runs `second`, `damaged` and `crashed` in `tests/run_picture.sh`. Tested on Linux only. Next suspects in the log: new textures (up to 46 ms in one picture) and reading files.
- **0.0.14, what only a Wii U has:** touch on the game's picture, a microphone that hears a button of the user as blowing, and a page to choose every button. Tests: `pad_interpreter` and `pad_translated`. Tested on Linux and in an Android emulator, not on a device.
- **0.0.14-b, motion and vibration:** Android's sensors become the GamePad's force, turning and axes; the program's vibration goes to the device or the controller. Tests: the same two, with directions that a real GamePad gave (Cemu's notes in `MotionSample.h`). Touch and motion passed on a Thor Max (2026-12-31); vibration was not felt yet, and nobody knows how often the game uses it. Still missing: the compass, and the GamePad's own picture on the second screen (later).
- **0.0.14-c, heavy scenes:** the user saw 30 pictures a second in a heavy scene, where a Cemu build for Android on the same device keeps 60. A late picture is now shown at once and the screen's beat starts again from it; descriptor sets are kept; remembered ways of drawing are prepared before the start. Tests: `late_interpreter`, `late_translated`, `picture_cube`. Not tested on a device. **Next:** the log of that scene decides. If the game's own thread is too slow, its three cores must run at the same time on three of the device's cores. The user also asked for a choice of graphics driver (Turnip), as a version of its own.
- **0.0.14-d, repair:** on the Thor Max, 0.0.14-c fell from 60 to 29 pictures a second in level 1. The moved beat had forgotten the lost time, and `GX2WaitForVsync` then waited a full refresh after every late picture. Now at most one picture stays owed and is made up. Tests: `late_*`, with all three ways of waiting. Not tested on a device. **Next:** 0.0.14-e.
- **0.0.14-e, faster translated code:** the program's registers stay in the device's registers within a block of code. Tests: all `translator_*` tests, with longer random programs and with missing entries. Five planted mistakes were found by them; a sixth only removed a check that is there for safety. Not tested on a device. **Next:** 0.0.14-f, by the user's wish without waiting for that log.
- **0.0.14-f, all cores at once, and a choice of graphics driver:** both can be switched off. Tests: `at_once_*` (every test program again with the three cores at the same time, on both processors), with `cores.c`, where the cores fight over numbers, locks, messages and timers. The driver page was tried in an Android emulator, with files that are damaged, empty or not a real driver. Not tested on a device, and no real driver was loaded. The user says that the transparent coins were their own mistake: closed. **Next:** the log of level 1 and of the heavy scene, with each switch on and off, and a comparison with Cemu in the same performance mode.
  **Tested on the Thor Max:** two runs of about a minute stay at 60 pictures a second, one in each way; in turns it fell to 56 for moments. The two extra cores do less than 2 ms of work for each picture. A Turnip build ("T31 v2", which calls itself PurpleVK 27.0.0-devel) was loaded and crashed before the first picture, while remembered ways of drawing were prepared.
- **0.0.14-g, reports of crashes:** the place of a crash in the log, the log as a file, a simpler icon. Mesa's own Turnip 26.3.2 does not crash with our programs on Linux without a chip, so the reason must come from the device. **Next:** that report. Then the textures: one picture of 75 to 82 ms, most of it for 12 new textures.
- **0.0.14-h, frontends, sounds, a page for the Wii U's controls, thread-local variables:** the user says that Captain Toad now stays at 60 almost all the time, also with the added driver. Tests: `thread_variables` and `rpx_damaged` for the variables; the rest in an Android emulator with made-up files. **Next:** the four frontends on the Thor Max
- **0.0.14-i, LEGO City Undercover and Minecraft: Story Mode, first step:** the logs of the user named 110 and 69 missing functions; all exist now. Mario Tennis: Ultra Smash could not be built ("label is too far"). Tests: `translator_far`, `translator_far_jump`, `more_*` (files, threads, sound, graphics memory, news from the graphics chip), `counted_points`. **Next:** the user builds LEGO City again and sends the log.
- **0.0.14-j, LEGO City Undercover smoother, Minecraft: Story Mode further:** on the Thor Max, LEGO City (0.0.14-i) runs with picture and sound, at 43 to 60 pictures a second, with stops of up to 358 ms while shaders are prepared. Its log also showed 54,656 drawings left out (shadows drawn as several pictures in one tall texture). Now: these shadows; new shaders no longer stop a picture in places that the game draws on every few pictures; locks and "can this be seen?" without our own lock; cleared pictures, finer waiting and earlier sending for the graphics chip; its own time in the log. Minecraft stopped at a shader in a buffer of the library ("GX2R"). Tests: `picture_textured` (drawn in two halves, such shaders), `textures_drawn` (three depth pictures in one), `at_once_cores` (two cores at a new lock). Planted mistakes were found. **Next:** the log of both games.
- **0.0.14-k, processor and graphics chip at the same time:** logs of 0.0.14-j from the Thor Max. LEGO City: no drawing left out any more, 59 pictures a second in quiet places, 43 in busy ones, where "telling the chip" (8.8 ms) and the chip (14.2 ms) took turns; 293 pieces of sound left out while all cores waited for a copy of a picture (38 ms). Now: answers to "can this be seen?" are waited for only when the program reads them, an idle chip gets a part of the picture early, copies in memory are done by the core that asks. Minecraft: 30,158 drawings left out (polygon mode "filled" misread), then a stop at special state 5 (depth to color; what it does was learned from Cemu). Tests: `textures_drawn` (depth copied to colors), `picture_states`, `counted_points`, `speaker`. With `graphics=checked`, pictures are sent in as many parts as possible. **Next:** new logs, and the names of Mario Tennis' 190 missing functions, which "Try to start" now writes.
- **0.0.15, SUPER MARIO 3D WORLD, first step:** the log of the user named 162 missing functions; all exist now, two of them (`ACPMiiWrap`, `ACPMiiUnwrap`) only to stop the run by name. New: a second kind of heap, zlib, snd_user's mixer, pictures in plain rows, alarms with a tag, a core for one thread alone, and everything for the internet, which answers like a console without a cable. Programs that ask for the console's font get ours. Tests: `extra.c` in `more_*`, and the mixer in `sound_*`. Planted mistakes were found, one only after the test was made stricter. Not tested with the game or on a device. **Next:** the logs of all four games.
- **0.0.15-b, after the logs of five games:** 0.0.15 on the Thor Max. Captain Toad: good. LEGO City: 60 most of the time, 53 and lower in a heavy scene, with short stops: all cores waited while one read a file (24 ms) or was in a long system function (44 ms). SUPER MARIO 3D WORLD: crashed after 11 seconds in the shader compiler of an added driver (T31 v2); Mesa's Turnip 26.3.2 compiles our single calculations without that error. Minecraft: runs, but textures look like one of their smallest sizes, and the loading sign stays. Now: files are read without the lock of the system functions, an index for the folders of a .wua, helpers with a lower priority, memory for uploads that was not open to the processor after it had been a texture's, the 23 missing functions of The Wind Waker HD. The log has the game's name, and names the longest system functions, the textures of a picture and the shaders in a crash. Tests: `wua` (four readers, looking up by name), `extra.c` in `more_*`. **Next:** the logs of Minecraft, LEGO City, SUPER MARIO 3D WORLD with the device's own driver, and The Wind Waker HD.
- **0.0.15-c, the keyboard, and what the logs of 0.0.15-b showed:** The Wind Waker HD stopped at `SwkbdCreate` after 35 pictures. New: the library `swkbd` (Android's keyboard, in a box of the app); large reads and writes in threads of their own, so that the other threads on the same core go on (`System::besides`); tables with 32 bit numbers as 16 bit ones where the chip cannot mix them (607,101 drawings in SUPER MARIO 3D WORLD); effects of up to 6 vertices are never left out, also with a depth test; notes about shaders survive updates, because only a part of `gpu.h` counts for their version. Tests: `extra_*`, `picture_textured`. **Next:** logs from the Thor Max. When The Wind Waker HD works: the video decoder (H.264) for Mario Tennis: Ultra Smash, approved by the user on 2027-01-01.
- **0.0.15-d, 60 from games made for 30, stream out, LEGO City's copies:** 0.0.15-c on the Thor Max: The Wind Waker HD runs, with the keyboard, at 30. LEGO City stops for 165 to 215 ms at the start of cutscenes. New: a picture made between two of the game (`runtime/gfx/steps`, compute shaders); stream out with vertex shaders run on the processor (`evaluate.cpp`); a picture read with other points; offsets for one side; `OSBlockMove` and the `DC` functions without the lock of the system functions (4,399 copies for one picture in LEGO City); helpers that hurry when something is missing. Slow pictures in the log name the system functions that took the time. Tests: `smooth_motion`, `shaders_on_processor`, `picture_states`, `picture_textured`, `picture_cube`, `at_once_cores`. Planted mistakes were found, one only after a new test. A fairer lock between the cores was tried, did not help in the test and was taken out again. **Next:** logs of the four games; then the video decoder for Mario Tennis: Ultra Smash.
  **Still open:** the cause of Minecraft's blur (its textures are read sharp, at the largest size); the short flash in SUPER MARIO 3D WORLD; whether LEGO City's stops are gone.
- **0.0.15-e, a faster reader, the GamePad's window, and what the user saw in 0.0.15-d:** on the Thor Max: SUPER MARIO 3D WORLD and LEGO City at 60; The Wind Waker HD 60 with Smooth motion, but jittery in the intro (39 ms to read 6,046 drawings); Minecraft at 30, because Smooth motion had been turned off for all games. New: what the registers say about textures, shaders and vertices is remembered (on Linux 7.5 to 1.2 ms for 1,000 drawings); layouts are read tile by tile; the hand-over between two threads without a lock; Smooth motion counts how steady the pace is; a second window for the GamePad's picture, which never holds up the first; no anisotropy with "nearest" filters; vertices behind the end of their buffer, whole 256-byte blocks, squares in stream out; no turned screen; a list of the flat drawings in the log when the user stops, to find LEGO City's loading icon. Tests: `smooth_motion`, `picture_cube`, `picture_textured`, `picture_states`, `texture_layouts`, `at_once_cores`. **Next:** the logs; then the video decoder for Mario Tennis: Ultra Smash.
  **Still open:** SUPER MARIO 3D WORLD's lights, if this did not help; LEGO City's errors after loading, and its icon.

**Decided by the user (2027-01-01):** 0.0.15 is **SUPER MARIO 3D WORLD**, the fourth game. The GamePad's picture on the second screen came in 0.0.15-e.

**Decided by the user (2026-12-31):** the next game is **LEGO City Undercover**. It takes the place of "the slow game" in 0.0.17. First step: its "Check game" report, which names every system function that is still missing.
Minecraft: Story Mode is a second candidate; it stopped at thread-local variables until 0.0.14-h.

**Decided by the user (2026-12-30):** 0.0.9-f is the last small version of 0.0.9. If the first frame is not there by then, all the rest goes into 0.0.10, and 0.0.10 is only
released when the game can be seen and moves with the controls.

| Step | Build | Pass if | Fail if |
| --- | --- | --- | --- |
| **0.0.10** 📱 | Everything still missing for: the game can be seen and moves with the controls | The game is on the screen, not black, and reacts to buttons and sticks. You reach the menu and move in it by gamepad, 5 out of 5; no freeze in 5 minutes | Black screen, freeze, crash or no input |

## Next: Play the first level with sound

| Step | Build | Pass if | Fail if |
| --- | --- | --- | --- |
| **0.0.11** 📱 | Sound | Menu music and effects play for 5 minutes at the right speed without constant crackling | Silent, wrong speed or constant crackling |
| **0.0.14** 📱 | First level, touch input, saving | You finish the first level from start to star; the save is still there after a restart | Level cannot be finished, or save lost |
| **0.0.15-e** 📱, not tested on the device | GamePad view on the second screen | The right picture on both screens, touch lands in the right place, still works after sleep and wake | Wrong screen, wrong touch or a crash |

## Next: Improve speed and stability

| Step | Build | Pass if | Fail if |
| --- | --- | --- | --- |
| **0.0.16** 📱 | Measure, then fix the slowest parts | 30 minutes in the first levels: no crash, 60 fps average on a second play, power use and slow frames compared with Cemu on the same Thor and published **even if we lose** | Crash, or below 60 fps |

## Next: Prove the goal

| Step | Build | Pass if | Fail if |
| --- | --- | --- | --- |
| **0.0.17** 📱 | LEGO City Undercover, taken to the same scene | Compared with Cemu in that scene: higher average frame rate, fewer slow frames **and** less battery used, in 3 runs out of 3 | Any of the three is not better. We publish the numbers either way |

0.0.17 is really a repeat of 0.0.3 to 0.0.16 for a harder game, and gets split into steps when we reach it.
After 0.0.16 we also decide whether a public alpha is ready.

## Biggest risks

| # | Risk | Why it matters | What we do |
| --- | --- | --- | --- |
| 1 | **The game already runs in other ways** | Cemu's Android fork WatermelonU reports Captain Toad at full speed on another handheld. Peanuts Native reports the *Switch* version at 60 fps on a Thor | Decided: success is slow games running better with less battery use. Captain Toad is only the first step |
| 2 | **The goal may be out of reach for some games** | We only have an advantage where the CPU or stutter is the problem. If graphics is the limit, translation does not help | Measure first (0.0.0); choose the second game from those numbers |
| 3 | **Size of the work** | Cemu's Cafe OS and graphics parts alone are about 150,000 lines. Translating the CPU is the smaller part | One game only; adapt Cemu code; decision point after 0.0.3 |
| 4 | **Graphics** | Shaders, texture layouts and Adreno driver bugs cause faults that are hard to trace | Homebrew image tests before the game |
| 5 | **Slow testing loop** | Only you can run the game. Claude cannot see it or have its files | Very good logs, and small steps |
| 6 | **Code we cannot find in advance** | Jumps decided while playing can point to code the build missed | Interpreter safety net, counted in the log |
| 7 | **Small math errors** | Slightly wrong paired-single math can break physics much later, and QEMU cannot check it | Manual-based tests, two other interpreters |
| 8 | **Threads and timing** | Three cores and big-endian code cause rare freezes | Strict scheduling first; repeat tests |
| 9 | **Android limits** | Rules on running generated code, memory and heat can change | Tested early, in 0.0.2-a |
| 10 | **Legal** | Licenses can be mixed up, and Nintendo has acted against emulator projects | License table, no game files, no keys. Not legal advice |
| 11 | **Little speed gain** | An emulator also reuses translated code after first use. The WatermelonU release notes say a CPU translator improvement did not change Captain Toad | Promise nothing; measure in 0.0.16 |
