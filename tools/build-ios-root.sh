#!/bin/bash
# Build the iOS 16.7.16 (iPhone X, 20H392) root for veux on Linux: the root that boots to the Home Screen
# (2026-12-08, see README.md).
#
#   build-ios-root.sh REPO_DIR OS.dmg SYSTEMOS.dmg APPOS.dmg OUT_DIR
#
# REPO_DIR is this repository (NMattyy/IOS-veux or your fork).
# Steps: tools/mkiosroot.sh (OS + SystemOS + AppOS -> one journaled case-sensitive HFS+ image),
# tools/veux-root-tweaks.py, an empty-file check, fsck, and the sparse image for `fastboot flash userdata`.
# Output: OUT_DIR/ios16-root.img and OUT_DIR/ios16-root.simg. Never touches the phone.
#
# Run as your normal user (NOT with sudo): the tools call sudo themselves and ask for your password.
# apfs-fuse MUST decompress LZBITMAP (sgan81/apfs-fuse >= d24adbe, January 2023; README.md step 1). Older builds,
# such as Fedora's 2020 snapshot, return I/O errors on about a fifth of the iOS 16 files and the copy ends up
# with tens of thousands of empty files: iOS then never leaves the Apple logo.
set -euo pipefail
[[ $# == 5 ]] || { sed -n '2,15p' "$0"; exit 2; }
[[ $EUID != 0 ]] || { echo "run as your user, not root" >&2; exit 1; }
T=$(realpath "$1")/tools
OS=$(realpath "$2") SYSOS=$(realpath "$3") APPOS=$(realpath "$4")
mkdir -p "$5"; OUT=$(realpath "$5")
IMG=$OUT/ios16-root.img
SIMG=$OUT/ios16-root.simg
MNT=/run/veux-iosroot-build   # outside $HOME: GNOME localsearch indexes mounts in $HOME and keeps them busy

[[ -x $T/mkiosroot.sh && -f $T/veux-root-tweaks.py ]] || { echo "not this repository (no tools/mkiosroot.sh): $1" >&2; exit 1; }
[[ ! -e $IMG && ! -e $SIMG ]] || { echo "$IMG or $SIMG exists; move it away first" >&2; exit 1; }
cleanup() { if mountpoint -q "$MNT"; then sudo umount "$MNT" || true; fi; }
trap cleanup EXIT
echo "apfs-fuse: $(command -v apfs-fuse)"
sudo -v

echo "== 1/5 mkiosroot (OS + SystemOS + AppOS into one ${SIZE:-20G} HFS+ image; about 10-20 minutes)"
# 20G, not the README's 16G: the complete root uses ~12 GB and the volume grows as iOS runs.
# SIZE=... sets the volume size; iOS shows it as the phone's capacity. Up to the userdata partition
# less 16 MiB (the kernel keeps its log in the last 4 MiB + 4 KiB): the kernel prints the partition as
# "VEUX UFS: \"userdata\" ... N MiB". On a 64 GB veux, userdata is 43083 MiB: SIZE=43000M.
"$T/mkiosroot.sh" "$OS" "$SYSOS" "$APPOS" "$IMG" "${SIZE:-20G}"

echo "== 2/5 veux bring-up tweaks"
sudo fsck.hfsplus -f -y "$IMG" | tail -1 || true
sudo mkdir -p "$MNT"
sudo mount -t hfsplus -o loop,force "$IMG" "$MNT"
# SYSTEM_APPS=1: also move the removable system apps (Calendar, Notes, Weather...) into /Applications,
# so they appear on the Home Screen (they are otherwise installed only by data migration, which is skipped).
tweak_args=()
# VEUXSH=1: veuxsh (userland/veuxsh), a root command server on the USB network (192.168.7.2:5142), which only
# listens when the kernel has boot-arg veuxsh=1.
if [[ ${VEUXSH:-0} == 1 ]]; then
  "$(dirname "$T")/userland/veuxsh/build.sh" >/dev/null
  tweak_args+=(--veuxsh "$(dirname "$T")/userland/veuxsh/out/veuxsh")
fi
# BLUETOOL=1 (default): veuxbluetool (userland/veuxbluetool) as /usr/sbin/BlueTool, so that bluetoothd's
# Broadcom scripts are answered as done and it opens the WCN3990 the kernel started. BLUETOOL=0 to leave Apple's.
if [[ ${BLUETOOL:-1} == 1 ]]; then
  "$(dirname "$T")/userland/veuxbluetool/build.sh" >/dev/null
  tweak_args+=(--bluetool "$(dirname "$T")/userland/veuxbluetool/out/veuxbluetool")
fi
# AUDIO=1: VeuxAudio.driver (userland/veuxaudio), the HAL plug-in with the iPhone X's "Actuator": iOS's
# vibrations and feedbacks on the motor (kernel with veuxvib=1). Leaves VirtualAudio on. Seen working on
# the phone 11/12/2026, so on by default; needs SDK= (see userland/veuxaudio/build.sh). AUDIO=0 to leave out.
if [[ ${AUDIO:-1} == 1 ]]; then
  "$(dirname "$T")/userland/veuxaudio/build.sh" >/dev/null
  tweak_args+=(--audio "$(dirname "$T")/userland/veuxaudio/out/VeuxAudio.driver")
fi
# ARCTURUS=1 (default): ArcturusEngine.bundle (userland/veuxarcturus), the Metal plug-in for the Adreno 619, in
# /System/Library/Extensions. iOS uses it only with boot-arg veuxmetal=1 (metal_ws=1 for the interface); without
# them it draws in software as before. Needs SDK= and git (it fetches HakiOS's Arcturus at a pinned commit).
# ARCTURUS=0 to leave out.
if [[ ${ARCTURUS:-1} == 1 ]]; then
  "$(dirname "$T")/userland/veuxarcturus/build.sh" >/dev/null
  tweak_args+=(--arcturus "$(dirname "$T")/userland/veuxarcturus/out/ArcturusEngine.bundle")
fi
sudo python3 -I "$T/veux-root-tweaks.py" ${SYSTEM_APPS:+$([[ $SYSTEM_APPS == 1 ]] && echo --system-apps)} "${tweak_args[@]}" "$MNT"

echo "== 3/5 empty-file check (Apple's own empty files plus hard links: a few hundred)"
# Linux hfsplus cannot look up a few non-ASCII names (Thai Shortcuts examples): ignore find's errors.
empty=$(sudo find "$MNT" -xdev -type f -size 0 2>/dev/null | wc -l || true)
symbols=$(sudo stat -c %s "$MNT/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64.symbols")
echo "empty regular files: $empty; dyld .symbols: $symbols bytes"
sudo umount "$MNT"
if (( empty > 1000 || symbols == 0 )); then
  echo "Too many empty files: the copy lost data (apfs-fuse without LZBITMAP?)" >&2; exit 1
fi

echo "== 4/5 fsck"
sudo fsck.hfsplus -f -y "$IMG" | tail -1 || true
set +e
nlog=$(sudo fsck.hfsplus -f -n "$IMG" 2>&1); nrc=$?
set -e
if (( nrc != 0 )); then
  # fsck_hfs 540.1-Linux always reports "Volume header needs minor repair (1, 0)" on journaled volumes
  # (mkiosroot.sh documents it): accept that and nothing else.
  other=$(grep -v 'Volume header needs minor repair\|found corrupt and needs to be repaired' <<<"$nlog" |
          grep -c 'needs\|Invalid\|Incorrect\|Missing\|Overlapped' || true)
  if [[ $nlog == *"Volume header needs minor repair"* && $other == 0 ]]; then
    echo "fsck -n: only the known journaled volume-header false positive (accepted)"
  else
    echo "$nlog"; echo "fsck FAILED" >&2; exit 1
  fi
fi

echo "== 5/5 sparse image for fastboot"
img2simg "$IMG" "$SIMG"
ls -l "$SIMG"
sha256sum "$SIMG"
echo "DONE: fastboot -S 512M flash userdata $SIMG"
