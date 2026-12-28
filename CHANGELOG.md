# What's new in RocsU Native

Made by **Lollipopps-Dev**.

The newest version is at the top. When a new version is added here and all tests pass, GitHub publishes it by itself.
Heading format: `## version (build number)`. The build number goes up by one every time.

## 0.0.2-a (build 1)

The first Android app. It is a small test, and it **cannot open or play games yet**.

- Shows your device, chip, Android version, memory, graphics chip and Vulkan version
- Checks if Android lets the app run code that it made itself. RocsU Native cannot work without this
- "Share this report" button, so you can send your result
- If the check makes the app close, the app tells you the next time you open it

**Tested:** the same check passes on Linux, where a program imitates an ARM64 chip.
**Not tested:** the app itself has not been run on a handheld yet.

## 0.0.1 (no app)

The core of the project, tested on Linux only. There was no download for this version.

- Reads Wii U program files
- Translates PowerPC code into ARM64 code, saves it and runs it
- Runs a small Wii U test program of our own, with the right result
