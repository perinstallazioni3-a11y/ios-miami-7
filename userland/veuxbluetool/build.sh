#!/bin/bash
# Builds veuxbluetool (see veuxbluetool.c), installed on the phone as /usr/sbin/BlueTool, for iOS 16 arm64 with an
# iPhoneOS SDK (SDK=..., never committed).
set -e
cd "$(dirname "$0")"
SDK=${SDK:-$HOME/ios-veux/sdk/iPhoneOS16.5.sdk}
mkdir -p out
clang -target arm64-apple-ios16.0 -isysroot "$SDK" -fuse-ld=lld -O2 -Wall -Wextra -fblocks -Wl,-adhoc_codesign \
	-o out/veuxbluetool veuxbluetool.c
echo out/veuxbluetool
