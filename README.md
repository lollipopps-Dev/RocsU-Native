# RocsU Native

**Your own Wii U games, rebuilt to run natively on Android handhelds.**

![Status: early test](https://img.shields.io/badge/status-early%20test-orange)
![Platform: Android ARM64](https://img.shields.io/badge/platform-Android%20ARM64-3ddc84)
![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-blue)

> [!IMPORTANT]
> RocsU Native is at an early stage. Only test versions are out. One game, Captain Toad: Treasure Tracker, is playable on the one device we test on; see [Game compatibility](#game-compatibility). This page also describes what the project is still being built to do.

## What is RocsU Native?

RocsU Native is a free, open-source Android app in development for ARM64 gaming handhelds. Its goal is to take a Wii U game you dumped from your own console, translate its code once on your device, and then run the result directly on your handheld's processor.

A traditional emulator translates a game while you play. RocsU Native aims to do most of that work before you press Start, to leave more power for the game itself.

The project is inspired by Peanuts Native, which takes a similar approach to Nintendo Switch games.

## How it is designed to work

1. **Pick** a game you dumped from your own Wii U.
2. **Build** it once. RocsU Native translates the game's PowerPC code into ARM64 code.
3. **Play.** Graphics run through Vulkan, and RocsU Native stands in for the Wii U system functions the game expects.

### Why the Wii U is a challenge

| Part | Wii U | Android handheld | What RocsU Native must do |
| --- | --- | --- | --- |
| Processor | PowerPC, 32-bit | ARM64 | Translate every instruction |
| Memory order | Big-endian | Little-endian | Swap bytes when reading and writing |
| Graphics | GX2 | Vulkan | Replay graphics commands |
| Shaders | Latte GPU code | SPIR-V | Translate each shader |
| System | Cafe OS | Android | Recreate the functions games call |

## Planned features

- One-time game builds, made on the device
- An interface that works fully with a gamepad
- Vulkan graphics
- Per-game profiles for fixes and settings
- Support for dual-screen handhelds, with the GamePad view on the second screen
- Exportable logs for clear bug reports

## Game compatibility

| Game | Status |
| --- | --- |
| Captain Toad: Treasure Tracker | Playable on one device, an AYN Thor Max: the first levels, with sound, at 60 pictures a second most of the time. Not finished: moments with new textures still stutter |
| LEGO City Undercover | Runs on the AYN Thor Max with picture and sound, at 60 pictures a second most of the time (0.0.15-d). Errors in the picture can appear after the city has loaded a new part |
| Minecraft: Story Mode | Runs on the AYN Thor Max (0.0.15-d), at 30 pictures a second, for which the game is made. Clothes and some blocks are blurry with the device's own graphics driver. 0.0.15-e should help with the blur and show 60 with pictures made in between, not tested on the device yet |
| SUPER MARIO 3D WORLD | Runs on the AYN Thor Max (0.0.15-d), at 60 pictures a second. Lights look wrong. 0.0.15-e may help, not tested yet |
| Mario Tennis: Ultra Smash | Can be built, but not started: 141 system functions are missing. A video decoder comes next |
| The Legend of Zelda: The Wind Waker HD | Runs on the AYN Thor Max (0.0.15-d), with the keyboard, at 30 pictures a second, for which the game is made, and 60 with pictures made in between. The intro is jittery. 0.0.15-e should help, not tested on the device yet |

Development focuses on one game at a time. Other games may start or stop early: "Check game" in the app says what is missing.

## Target devices

- **First test device:** AYN Thor
- **Processor:** ARM64
- **Graphics:** Vulkan, starting with Snapdragon devices
- **Android:** 13 or newer, with Vulkan 1.3

## Roadmap

- [x] **0.0.1** Translate and run a small homebrew test program (on Linux; not yet on a handheld)
- [x] **0.0.2** First Android app, with game picker, build screen and log export
- [x] **0.0.3** "Check game" report for Captain Toad: Treasure Tracker
- [x] **0.0.9** Boot the game, draw it, reach its menu (seen on a Thor Max)
- [ ] **Next** Play the first level with sound
- [ ] **Next** Improve speed and stability

The roadmap may change as development continues.

## Download

Early test versions are on the [Releases](https://github.com/lollipopps-Dev/RocsU-Native/releases) page. No game can be played properly yet. See [what's new](CHANGELOG.md). From 0.0.7-a on, the app tells you when a newer version is out and can update itself, if you agree. For this it asks GitHub for the newest version; it sends nothing about you, your device or your games, and you can turn it off. Please don't trust builds from other websites.

## Frequently asked questions

**Is RocsU Native an emulator?**
Its main approach is different: game code is translated ahead of time instead of during play. It still has to recreate parts of the Wii U's system and graphics.

**Will it be faster than Cemu?**
That is a goal, not a promise. Results will be shared once there is something real to measure.

**Does it include games?**
No. You must use games dumped from a console you own.

**Can I request a game?**
Not yet. The focus is on getting the first game working.

## Contributing

Feedback, testing and code are welcome. When opening an issue, please include:

- Your device and Android version
- The RocsU Native version
- What you did, what you expected and what happened
- The exported log, when available

**Never upload or link to games, keys, firmware or other copyrighted files.** Issues and pull requests that contain them will be removed.

## Legal

RocsU Native does not include, download or provide games, encryption keys, firmware or Nintendo code. You are responsible for following the laws in your country.

RocsU Native is an independent fan project. It is not affiliated with, endorsed by or sponsored by Nintendo. Wii U and Captain Toad: Treasure Tracker are trademarks of Nintendo.

## Credits

- **Lollipopps-Dev**: creator and lead developer
- **The app's music and sound effects**: made for RocsU Native by our own script, `scripts/make_sounds.py`. No recordings and nobody else's music
- **Peanuts Native**: inspiration for the project, and for the home page: large game covers, tabs, views, settings as cards, the second screen that explains them, and the folder with a small file per game for frontends (no code copied)
- **Cemu** and **decaf-emu**: open-source Wii U projects used for research. Our picture layouts are compared with both
- **XenonRecomp**: research reference for PowerPC recompilation
- **xbyak_aarch64** by Fujitsu (Apache-2.0): writes the ARM64 code
- **libadrenotools** and **linkernsbypass** by Billy Laws (BSD-2-Clause): open a graphics driver that you picked yourself
- **puff** by Mark Adler, from zlib (zlib license): unpacks program files
- **zlib** by Jean-loup Gailly and Mark Adler (zlib license): packs and unpacks data for games that ask the console to do it
- **ZArchive** by Exzap (MIT-0): its description of the `.wua` format
- **Cemu** (MPL-2.0): number tables for two PowerPC instructions, in `core/ppc/estimate.cpp`, and the code that finds the points of shuffled pictures, in `runtime/gfx/tiling.cpp`, the timing and mixing of sound, in `core/os/sound.cpp`, and the list of what a graphics state holds, in `core/os/gx2_state.h`. Its source also taught us how the Wii U's system functions and its graphics chip behave
- **wut** by devkitPro (zlib license): its headers describe the system's data structures

Details and licenses: [THIRD_PARTY.md](THIRD_PARTY.md).

## License

RocsU Native is released under the GNU General Public License v3.0. See the `LICENSE` file for details.

---

**Made With Love By Lollipopps-Dev!**

