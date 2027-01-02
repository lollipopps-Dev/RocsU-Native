# Code from other projects

Thank you to everyone below. RocsU Native itself is GPL-3.0 (see `LICENSE`).

## Part of RocsU Native

| Project | Files here | Version | License | Changed? |
| --- | --- | --- | --- | --- |
| [Cemu](https://github.com/cemu-project/Cemu) | `core/ppc/estimate.cpp` (the tables and maths for `fres` and `frsqrte`) | commit f1e764e | MPL-2.0 (`third_party/MPL-2.0.txt`). The file stays under MPL-2.0 | Yes, listed at the top of the file |
| [Cemu](https://github.com/cemu-project/Cemu) | `runtime/gfx/tiling.cpp`, `runtime/gfx/tiling.h` (where the points of a picture are in memory; from `src/Cafe/HW/Latte/LatteAddrLib` and `src/Cafe/OS/libs/gx2/GX2_Surface.cpp`) | commit f1e764e | MPL-2.0 (`third_party/MPL-2.0.txt`). The files stay under MPL-2.0 | Yes, listed at the top of the files |
| [Cemu](https://github.com/cemu-project/Cemu) | `core/os/sound.cpp` (when voices move on, end and call the program, and how they are mixed; from `src/Cafe/OS/libs/snd_core` and `snd_user`) | commit f1e764e | MPL-2.0 (`third_party/MPL-2.0.txt`). The file stays under MPL-2.0 | Yes, listed at the top of the file |
| [Cemu](https://github.com/cemu-project/Cemu) | `core/os/gx2_state.h` (which registers belong to a graphics state; from `src/Cafe/OS/libs/gx2/GX2_ContextState.cpp`) | commit f1e764e | MPL-2.0 (`third_party/MPL-2.0.txt`). The file stays under MPL-2.0 | Yes, listed at the top of the file |
| [xbyak_aarch64](https://github.com/fujitsu/xbyak_aarch64) by Fujitsu | `third_party/xbyak_aarch64/` | commit 77ea846 | Apache-2.0 (`LICENSE` in that folder) | No; only the needed files are kept |
| [libadrenotools](https://github.com/bylaws/libadrenotools) by Billy Laws | `third_party/libadrenotools/` | commit 8fae8ce | BSD-2-Clause (`LICENSE` in that folder) | Yes: only the part that opens a driver is left; `CMakeLists.txt` is ours. `kgsl.h` is not included |
| [linkernsbypass](https://github.com/bylaws/liblinkernsbypass) by Billy Laws | `third_party/libadrenotools/lib/linkernsbypass/` | commit aa39758 | BSD-2-Clause (`LICENSE` in that folder) | No |
| [puff](https://github.com/madler/zlib/tree/v1.3.1/contrib/puff) by Mark Adler, from zlib | `third_party/puff/` | zlib 1.3.1 | zlib license (in `puff.h`) | No |
| [zlib](https://github.com/madler/zlib) by Jean-loup Gailly and Mark Adler | `third_party/zlib/`, used by `core/os/zip.cpp` | 1.3.1 | zlib license (`third_party/zlib/LICENSE`) | No. Its functions get other names when they are built (`Z_PREFIX`) |

## Used only by the tests

Downloaded or installed when the tests run. Not stored here and not part of the app.

| Project | Used for | License |
| --- | --- | --- |
| [wut-tools](https://github.com/devkitPro/wut-tools) (with [fmt](https://github.com/fmtlib/fmt), [excmd](https://github.com/exjam/excmd)) | `elf2rpl` makes our test RPX; `readrpl` checks our reader | GPL-2.0 (fmt: MIT; excmd: see its repository) |
| [Cemu](https://github.com/cemu-project/Cemu) | Its paired-single interpreter and its picture layouts, compared with ours | MPL-2.0 |
| [decaf-emu](https://github.com/decaf-emu/decaf-emu) | Its picture layouts (`libgpu`), compared with ours (`scripts/compare_tiling.sh`) | GPL-3.0-or-later |
| [ZArchive](https://github.com/Exzap/ZArchive) by Exzap (with [zstd](https://github.com/facebook/zstd)) | Makes `.wua` files to check our own reader | MIT-0 (zstd: BSD-3-Clause) |
| [LLVM](https://llvm.org) 18 | Its compiler for AMD's R700 chips made the test shaders in `tests/shaders/*.inc` from our own C code | Apache-2.0 with LLVM exceptions |
| [QEMU](https://www.qemu.org) | Checks our interpreter; runs ARM64 code on a PC | GPL-2.0 |

The system functions in `core/os/` are our own code, except for `sound.cpp` and `gx2_state.h` (see above). How they behave was learned from Cemu's `src/Cafe/OS/libs` (coreinit, proc_ui, nn_act, nn_save, nn_temp, nn_ac, nn_olv, nn_fp, nn_boss, nn_ndm, nsysnet, nlibcurl, sysapp, zlib125, vpad, padscore, mic, gx2, erreula, swkbd; commit f1e764e, MPL-2.0; the numbers of the touch screen from `src/input/emulated/VPADController.cpp`, and the directions of its motion axes from `src/input/motion/MotionSample.h`),
and the layout of their data from the headers of [wut](https://github.com/devkitPro/wut) (zlib license). How the GX2R functions hand out memory was also learned from decaf-emu (`src/libdecaf/src/cafe/libraries/gx2`, commit e6c528a, GPL-3.0-or-later).
`runtime/gfx/` is our own code too, except for `tiling.cpp` and `tiling.h` (see above). The registers and commands of the graphics chip were learned from Cemu's `src/Cafe/HW/Latte` and AMD's public R600/R700 guides.
How shapes are written back to memory (stream out, in `gpu.cpp` and `core/os/gx2.cpp`) was learned from Cemu's `LatteStreamoutGPU.cpp`, `LatteDecompilerEmitGLSL.cpp` and `GX2_Streamout.cpp` (commit f1e764e, MPL-2.0).
The shader translator (`shader.cpp`, `shader_ops.def`) is our own code as well. How shaders behave was learned from the same guides, Cemu's `LegacyShaderDecompiler`
and decaf-emu's `src/libgpu/src/spirv` (commit e6c528a, GPL-3.0-or-later).
The `.wua` layout in `core/loader/wua.cpp` was learned from ZArchive's headers; `core/loader/zstd.cpp` was written from RFC 8878.
The import section layout in `tests/homebrew/` follows the format wut-tools uses.
