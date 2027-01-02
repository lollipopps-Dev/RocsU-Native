# RocsU Native: rules for Claude

A free, open-source (GPL-3.0) Android app for ARM64 handhelds. It translates a Wii U game the
user dumped themselves into ARM64 code once, on the device, then runs it. First device: AYN Thor.
First game: Captain Toad: Treasure Tracker.

**Goal (set by the user):** games that run badly on Cemu run better, and use less battery, on RocsU Native.
Compare with a Cemu build for Android on the same device, game, scene and settings. Captain Toad is the
first game to get *working*; it cannot prove the speed goal, because it reportedly already runs well.

**Devices:** Thor Pro and up (Snapdragon 8 Gen 2, 12 GB RAM or more). The user tests on a Thor Max (16 GB),
so say "not tested" for the Pro's 12 GB. Do not spend time on the Lite or Base.

**Read first:** [README.md](README.md) (the promise to users), [ARCHITECTURE.md](ARCHITECTURE.md)
(how it works, and why), [ROADMAP.md](ROADMAP.md) (what to do next). If they disagree, stop and ask.

**Status:** the user approved the plan on 2026-12-28. 0.0.1 is done on Linux. Current step: see ROADMAP.md.

## Never

- Never add, download, link to or ask for games, keys, firmware or Nintendo code. This includes
  leaked SDK files.
- Never commit anything made *from* a game: translated code, shaders, assets, saves, memory dumps,
  or listings of game code. Logs may hold function names, addresses, counts and hashes, not game data.
- Never handle decryption. RocsU Native accepts only a dump that is already decrypted.
- Never ask the user to send game files. The user runs game tests on their device and shares the log.
- Never use `git add -f` to get past `.gitignore`.

## Reusing code

The user has approved adapting Cemu's graphics and system code, with credit.

1. Read the license of the exact file, not only the repository's.
2. Check it against the table in ARCHITECTURE.md. Not in the table: ask first.
3. Keep the original notices. Cemu files stay under MPL-2.0, even inside this GPL project.
4. In the same commit, add it to `THIRD_PARTY.md` (project, link, commit, files, license, changes)
   and to the README credits.
5. Copying is not the only form of reuse: a close port of someone's code needs the same credit.

## Working

- One milestone step at a time, in ROADMAP.md order. A step is done only when its test passes.
- The translator is a C++20 library with no Android code in it. It must build and pass its tests on Linux.
- Every PowerPC instruction gets a test in the same commit as its code.
- An unknown instruction or system function is logged by name and stops the run. Never fake success
  silently. A deliberate stub is listed in the log as a stub.
- Fix causes. A workaround for one game goes in that game's profile with a comment saying why.
- Do not work on speed before something is correct and measured.

## Talking to the user

- The user is a beginner. Use short sentences and explain a technical word the first time.
- Give exact steps for anything the user must do on the device.
- Label every result as one of: **Tested** (say where: Linux, or which device), **Not tested**, **Failed**
  (show the error). "It compiles" is not "it works". Code run under QEMU is not tested on a handheld.
- Ask before changing scope, adding a big dependency or changing a milestone's test.

## Git

Commit and push only to the branch given for the session. Open a pull request only when asked.
Never put an AI model name in the repository's code or documents.
Commits are made under the user's name, without `Co-Authored-By` or `Claude-Session` lines (the user's wish, 2027-01-01). Before the
first commit of a session: `git config user.name lollipopps-Dev` and
`git config user.email 373649777+lollipopps-Dev@users.noreply.github.com`. Never use the user's private email address.

## Releases

The user wants every update released to the public by itself (2026-12-28). `.github/workflows/release.yml` does it: a push
whose newest version in `CHANGELOG.md` is not released yet is tested, built, tagged and published.
So **adding a version there publishes it**. Every release is the latest one, never a pre-release (2026-12-29). Give it a higher build number and an honest "what's new" in simple words, with
what is Tested and Not tested. Never commit the signing key: it is in the GitHub secrets, and a release stops if it
is missing or wrong. The version after 0.0.2-a must say: uninstall 0.0.2-a first, because its signature was temporary. Always credit Lollipopps-Dev as the creator.

## Commands

- Everything (builds for PC and ARM64, runs all tests on both, about a minute the first time): `scripts/test.sh`
- Android app, into `build/rocsu.apk`: `scripts/build_app.sh` (needs `ANDROID_HOME`; versions are in the script)
- One test: `ctest --test-dir build/arm64 -R translator_fast_path --output-on-failure` (or `build/pc`)
- Look inside a program: `build/pc/rocsu-cli info file.rpx`
- How fast drawings are read: build without sanitizers, then `rocsu-cli slow homebrew/crowd.rpx messages graphics=none`
- Paired singles against Cemu: `scripts/compare_with_cemu.sh`. Picture layouts against Cemu and decaf-emu: `scripts/compare_tiling.sh` (after every change of `tiling.cpp`)
- After changing `tests/shaders/*.h`: `scripts/make_test_shaders.py` (needs clang, opt and llc 18; the results are committed)
- After changing `runtime/gfx/steps/*.comp`: `scripts/make_steps.sh` (needs glslang-tools; the result is committed)
- Before every commit: `scripts/check_forbidden.sh`

Tests that must stay strict: a new instruction goes in `core/ppc/opcodes.def`, the interpreter and the translator;
the random tests then pick it up by themselves. If the generated code changes, raise `TRANSLATOR_VERSION`.
After changing the translator, plant a bug once and see a test fail.
A new shader calculation goes in `runtime/gfx/shader_ops.def`, `shader.cpp` and the rules in `tests/test_shader.cpp`.
