#!/bin/sh
# Build the APKs: assembleMobileDebug (phones, tablets), assembleQuestDebug (headset), assembleDebug (both).
# Needs JDK 21, the Android SDK with NDK 28.2, and the sources in deps/ (OpenXR-SDK for Quest only):
#   git clone --depth 1 -b release-3.4.22 https://github.com/libsdl-org/SDL deps/SDL
#   git clone --depth 1 -b release-1.1.65 https://github.com/KhronosGroup/OpenXR-SDK deps/OpenXR-SDK
# Install: adb install -r android/app/build/outputs/apk/<flavor>/debug/app-<flavor>-debug.apk
set -e
cd "$(dirname "$0")"
export ANDROID_HOME="${ANDROID_HOME:-$HOME/Library/Android/sdk}"
[ -n "$JAVA_HOME" ] || { [ -x /usr/libexec/java_home ] && JAVA_HOME=$(/usr/libexec/java_home -v 21) && export JAVA_HOME; }
[ $# -gt 0 ] || set -- assembleDebug
exec ../deps/SDL/android-project/gradlew -p . "$@"
