#!/usr/bin/env python3
"""Reads CHANGELOG.md for the automatic releases.
  release.py version               the newest version that has an app
  release.py notes <signed|test>   the text for its release page"""
import pathlib, re, sys

root = pathlib.Path(__file__).resolve().parent.parent
log = (root / "CHANGELOG.md").read_text()
found = list(re.finditer(r"^## (\S+) \(build (\d+)\)$", log, re.M))
if not found: sys.exit("CHANGELOG.md has no version like: ## 0.0.2-a (build 1)")
builds = [int(m[2]) for m in found]
if any(a <= b for a, b in zip(builds, builds[1:])): sys.exit("Each new version needs a higher build number")
version = found[0][1]
if not re.fullmatch(r"\d+\.\d+\.\d+(-[0-9A-Za-z.]+)?", version): sys.exit(f"Strange version number: {version}")
news = re.split(r"^## ", log[found[0].end():], maxsplit=1, flags=re.M)[0].strip()
if not news: sys.exit(f"Write what is new in {version} first")

if sys.argv[1:] == ["version"]:
    print(version)
elif len(sys.argv) == 3 and sys.argv[1] == "notes" and sys.argv[2] in ("signed", "test"):
    repo = "https://github.com/lollipopps-Dev/RocsU-Native"
    signing = "" if sys.argv[2] == "signed" else (
        "\n> [!NOTE]\n> This version has a temporary signature. If Android refuses to update, uninstall the old version first.\n")
    print(f"""**RocsU Native {version}**, made by **Lollipopps-Dev**

RocsU Native is a free, open-source Android app in development for ARM64 handhelds. Its goal is to take a Wii U game \
you dumped from your own console, translate its code once on your device, and run it directly on your handheld's processor.

> [!IMPORTANT]
> This is an early test version. No commercial game runs yet.

## What's new

{news}

## How to install

1. Download `rocsu-native-{version}.apk` below.
2. Open it on your device. If Android asks, allow installing from this source.
3. Open **RocsU Native**.

**Needs:** Android 13 or newer, an ARM64 device and Vulkan. The target devices are the AYN Thor Pro and Max.
{signing}
## Credits

- **Lollipopps-Dev**: creator and lead developer
- Thank you to **xbyak_aarch64** (Fujitsu), **puff** (Mark Adler, zlib) and **Cemu**, whose code is used here
- Inspired by **Peanuts Native**. **decaf-emu** and **XenonRecomp** were used for research

Full list and licenses: [THIRD_PARTY.md]({repo}/blob/v{version}/THIRD_PARTY.md). RocsU Native is under the \
[GPL-3.0]({repo}/blob/v{version}/LICENSE), and its source code is attached to this release.

RocsU Native has no games, keys, firmware or Nintendo code in it. It is an independent fan project, not affiliated \
with or endorsed by Nintendo.

**Made With Love By Lollipopps-Dev!**""")
else:
    sys.exit(__doc__)
