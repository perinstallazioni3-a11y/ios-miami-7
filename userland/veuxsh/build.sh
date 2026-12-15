#!/bin/bash
# Builds veuxsh (the USB command server, see veuxsh.c) for iOS 16 arm64 with an iPhoneOS SDK (SDK=..., never committed).
set -e
cd "$(dirname "$0")"
SDK=${SDK:-$HOME/ios-veux/sdk/iPhoneOS16.5.sdk}
mkdir -p out
clang -target arm64-apple-ios16.0 -isysroot "$SDK" -fuse-ld=lld -O2 -Wall -Wextra -framework IOKit -framework CoreFoundation \
	-Wl,-adhoc_codesign -o out/veuxsh veuxsh.c
echo out/veuxsh
