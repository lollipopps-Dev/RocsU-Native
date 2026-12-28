#!/bin/bash
# Builds the Android app into build/rocsu.apk. Needs ANDROID_HOME (platform 35, NDK 28.2.13676358, CMake 3.22.1) and Gradle 8.13+.
set -e
cd "$(dirname "$0")/.."
gradle -q -p android :app:assembleDebug
mkdir -p build
cp android/app/build/outputs/apk/debug/app-debug.apk build/rocsu.apk
ls -l build/rocsu.apk
