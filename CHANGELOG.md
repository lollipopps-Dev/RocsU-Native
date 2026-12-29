# What's new in RocsU Native

Made by **Lollipopps-Dev**.

The newest version is at the top. When a new version is added here and all tests pass, GitHub publishes it by itself.
Heading format: `## version (build number)`. The build number goes up by one every time.

## 0.0.2-c (build 3)

RocsU Native has its real look, and the four steps every game will go through: pick, build, run and save a log.
**Games cannot run yet.** Our own small test programs can.

- A new design. Every game is a stone with its own shape and colour. It starts as a rough rock, is cut while the game is
  built, and ends as a finished gem
- Pick a game folder with a browser made for gamepads. Folders with a Wii U game in them are gold
- Build a program once, with real progress, and run it as often as you like
- Cancel a build or a running program at any time, and try again
- Save the log in Documents/RocsU Logs, or share it
- Clear messages for dumps that are still encrypted, disc images, and wrong folders
- "Get our test programs" puts two small Wii U programs of our own on your device, so you can try it all
- Everything works with only a gamepad: A selects, B goes back or cancels

**New permission:** Android's own folder picker cannot be finished with a gamepad, so RocsU Native asks once for file access.
It reads the games you pick, and only writes its own test programs and logs.

**Tested:** 0.0.2-b passed all its tests on an AYN Thor Max. The screens of this version were tried with gamepad buttons in
an Android emulator on a PC. There, programs ran without the translated code, because that needs an ARM64 device.
**Not tested:** this version has not been run on a handheld yet.

## 0.0.2-b (build 2)

The app can now test the whole translator on your device. It still **cannot open or play games**.

- New "Run all tests" button. It runs the same tests we use on Linux, and shows each result
- It translates and runs a small Wii U program of our own, and checks that the answer is the same as on Linux
- If a test crashes, the app stays open and the report says which test it was
- The report can be shared as text when all tests are done

**Important:** if you have 0.0.2-a, uninstall it first. It had a temporary signature. From this version on, updates
install normally.

**Tested:** 0.0.2-a passed on an AYN Thor Max, so Android does let the app run code it makes. All tests in this version pass on Linux,
where a program imitates an ARM64 chip.
**Not tested:** this version has not been run on a handheld yet.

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
