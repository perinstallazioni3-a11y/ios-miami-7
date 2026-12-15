#!/bin/bash
# A plain iOS 16 root for any phone port, on Linux: the three disk images of an IPSW into one journaled,
# case-sensitive HFS+ image (tools/mkiosroot.sh), the generic tweaks (tools/generic-root-tweaks.py), an
# empty-file check, fsck, and a sparse image for `fastboot flash userdata`. Nothing of one phone in it:
# veux's own builder is tools/build-ios-root.sh.
#
#   minimal-build-ios-root.sh OS.dmg SYSTEMOS.dmg APPOS.dmg OUT_DIR
#
# The three DMGs are in the IPSW (a zip): the BuildManifest's "OS", "Cryptex1,SystemOS" and
# "Cryptex1,AppOS" entries name them. Environment:
#   SIZE=20G        the HFS+ volume (iOS shows it as the capacity): at most the userdata partition, less what
#                   the port's kernel keeps at its end
#   TWEAKS="..."    more options for generic-root-tweaks.py, e.g. --system-apps --hal-plugin DIR
#                   --insert-dylib LABEL=FILE --run-at-boot FILE --overlay DIR --keep-commcenter
#   NAME=ios-root   the output's name: OUT_DIR/NAME.img and OUT_DIR/NAME.simg
# Run as your user (it calls sudo itself). Needs apfs-fuse that decompresses LZBITMAP (sgan81/apfs-fuse
# >= d24adbe, January 2023; older builds leave tens of thousands of empty files), hfsplus tools, rsync,
# img2simg. Never touches a phone.
set -euo pipefail
[[ $# == 4 ]] || { sed -n '2,20p' "$0"; exit 2; }
[[ $EUID != 0 ]] || { echo "run as your user, not root" >&2; exit 1; }
T=$(dirname "$(realpath "$0")")
OS=$(realpath "$1") SYSOS=$(realpath "$2") APPOS=$(realpath "$3")
mkdir -p "$4"; OUT=$(realpath "$4")
NAME=${NAME:-ios-root}
IMG=$OUT/$NAME.img SIMG=$OUT/$NAME.simg
MNT=/run/ios-root-build-$$   # outside $HOME: desktop indexers keep mounts in $HOME busy
for t in img2simg fsck.hfsplus; do command -v $t >/dev/null || { echo "missing: $t" >&2; exit 1; }; done
[[ ! -e $IMG && ! -e $SIMG ]] || { echo "$IMG or $SIMG exists; move it away first" >&2; exit 1; }
cleanup() { if mountpoint -q "$MNT"; then sudo umount "$MNT" || true; fi; sudo rmdir "$MNT" 2>/dev/null || true; }
trap cleanup EXIT
sudo -v

echo "== 1/5 mkiosroot (${SIZE:-20G}; 10-20 minutes)"
"$T/mkiosroot.sh" "$OS" "$SYSOS" "$APPOS" "$IMG" "${SIZE:-20G}"

echo "== 2/5 generic tweaks"
sudo fsck.hfsplus -f -y "$IMG" | tail -1 || true
sudo mkdir -p "$MNT"
sudo mount -t hfsplus -o loop,force "$IMG" "$MNT"
# shellcheck disable=SC2086
sudo python3 -I "$T/generic-root-tweaks.py" ${TWEAKS:-} "$MNT"

echo "== 3/5 empty-file check (Apple's own empty files and hard links: a few hundred)"
empty=$(sudo find "$MNT" -xdev -type f -size 0 2>/dev/null | wc -l || true)
echo "empty regular files: $empty"
sudo umount "$MNT"
(( empty <= 1000 )) || { echo "too many empty files: the copy lost data (apfs-fuse without LZBITMAP?)" >&2; exit 1; }

echo "== 4/5 fsck"
sudo fsck.hfsplus -f -y "$IMG" | tail -1 || true
set +e
nlog=$(sudo fsck.hfsplus -f -n "$IMG" 2>&1); nrc=$?
set -e
if (( nrc != 0 )); then
  # Linux fsck_hfs always reports "Volume header needs minor repair" on journaled volumes: only that is accepted.
  other=$(grep -v 'Volume header needs minor repair\|found corrupt and needs to be repaired' <<<"$nlog" |
          grep -c 'needs\|Invalid\|Incorrect\|Missing\|Overlapped' || true)
  [[ $nlog == *"Volume header needs minor repair"* && $other == 0 ]] || { echo "$nlog"; echo "fsck FAILED" >&2; exit 1; }
  echo "fsck -n: only the known journaled volume-header report (accepted)"
fi

echo "== 5/5 sparse image"
img2simg "$IMG" "$SIMG"
ls -l "$SIMG"
echo "DONE: $SIMG (fastboot flash userdata; on most phones that erases the user's data)"
