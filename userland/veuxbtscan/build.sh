#!/bin/bash
# Builds the Bluetooth checks for iOS 16 arm64 with an iPhoneOS SDK (SDK=..., never committed):
#   veuxbtscan  CoreBluetooth's state and an LE scan of 25 s (counts and RSSI only)
#   veuxbtmgr   BluetoothManager's view (Settings' toggle): available, powered, enabled; "on"/"off" sets it
# Both are signed ad hoc with bt.entitlements (bluetoothd's client entitlements) by the ipsw tool when it is there.
set -e
cd "$(dirname "$0")"
SDK=${SDK:-$HOME/ios-veux/sdk/iPhoneOS16.5.sdk}
mkdir -p out
CC=(clang -target arm64-apple-ios16.0 -isysroot "$SDK" -fuse-ld=lld -O2 -Wall -fobjc-arc -framework Foundation -Wl,-adhoc_codesign)
"${CC[@]}" -framework CoreBluetooth -o out/veuxbtscan veuxbtscan.m
"${CC[@]}" -o out/veuxbtmgr veuxbtmgr.m
if command -v ipsw >/dev/null; then
	for b in veuxbtscan veuxbtmgr; do
		ipsw macho sign --ad-hoc --id com.veux.$b --ent bt.entitlements --output out/$b.s out/$b </dev/null >/dev/null
		mv out/$b.s out/$b
	done
fi
echo out/veuxbtscan out/veuxbtmgr
