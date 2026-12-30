#!/bin/bash
# Builds the Android app into build/rocsu.apk. Needs ANDROID_HOME (platform 35, NDK 28.2.13676358, CMake 3.22.1) and Gradle 8.13+,
# and what scripts/test.sh needs: the app carries our homebrew program and fingerprints of QEMU's answers.
set -e -o pipefail
cd "$(dirname "$0")/.."
scripts/get_wut_tools.sh
scripts/get_zarchive.sh
h=build/host; t=build/device-tests
cmake -S . -B $h -G Ninja > /dev/null
cmake --build $h --target test_qemu homebrew > /dev/null
rm -rf $t; mkdir -p $t
cp $h/homebrew/hello.rpx $h/homebrew/hello.expected $t/
cp $h/homebrew/system.rpx $h/homebrew/boot.rpx $h/homebrew/triangle.rpx $h/homebrew/cube.rpx $h/homebrew/textured.rpx $h/homebrew/states.rpx $h/homebrew/sound.rpx $h/homebrew/mix.rpx tests/homebrew/system.expected tests/homebrew/triangle.expected tests/homebrew/cube.expected tests/homebrew/textured.expected tests/homebrew/states.expected tests/homebrew/sound.expected tests/homebrew/mix.expected $t/
python3 tests/make_triangle.py $t/triangle.ppm; python3 tests/make_cube.py $t/cube.ppm; python3 tests/make_textured.py $t/textured.ppm; python3 tests/make_states.py $t/states.ppm
rm -rf build/system-files; mkdir -p build/system-files; tests/make_system_files.sh build/system-files; cp build/system-files/game.wua $t/system.wua
cp $h/homebrew/cancel-large.rpx $t/cancel.rpx
$h/test_qemu emit 1000 | qemu-ppc -cpu 750cl_v2.0 $h/homebrew/ppc_runner | $h/test_qemu expected 1000 > $t/qemu.expected
[ "$(wc -l < $t/qemu.expected)" -gt 100 ]
gradle -q -p android :app:assembleRelease
mkdir -p build
cp android/app/build/outputs/apk/release/app-release.apk build/rocsu.apk
ls -l build/rocsu.apk
