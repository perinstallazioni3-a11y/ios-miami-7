#!/bin/bash
# Build VeuxAudio.driver (the HAL plug-in with the iPhone X's "Actuator") for iOS 16 (arm64) on Linux:
# LLVM clang + ld64.lld and the public iOS SDK (theos/sdks iPhoneOS16.5.sdk). SDK=path to it.
# Installed by tools/veux-root-tweaks.py --audio out/VeuxAudio.driver into /System/Library/Audio/Plug-Ins/HAL.
set -euo pipefail
cd "$(dirname "$0")"
SDK=${SDK:?set SDK to an iPhoneOS16.x.sdk}
rm -rf out/VeuxAudio.driver
mkdir -p out/VeuxAudio.driver
clang -target arm64-apple-ios16.0 -isysroot "$SDK" -fuse-ld=lld -bundle -O2 -Wall -Wextra \
	-framework CoreFoundation -Wl,-adhoc_codesign \
	-o out/VeuxAudio.driver/VeuxAudio veuxaudio.c
cp Info.plist out/VeuxAudio.driver/Info.plist
echo "out/VeuxAudio.driver"
