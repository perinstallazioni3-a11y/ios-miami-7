#!/bin/bash
# Build libveuxtorch.dylib for iOS 16 (arm64) on Linux: LLVM clang + ld64.lld and the public
# iOS SDK (theos/sdks iPhoneOS16.5.sdk). SDK=path to it.
set -euo pipefail
cd "$(dirname "$0")"
SDK=${SDK:?set SDK to an iPhoneOS16.x.sdk}
mkdir -p out
clang -target arm64-apple-ios16.0 -isysroot "$SDK" -fuse-ld=lld -dynamiclib -O2 -Wall \
	-fobjc-arc -framework Foundation -lobjc -Wl,-adhoc_codesign \
	-install_name /usr/lib/veux/libveuxtorch.dylib -o out/libveuxtorch.dylib veuxtorch.m
echo "out/libveuxtorch.dylib"
