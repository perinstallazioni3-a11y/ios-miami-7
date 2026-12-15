#!/bin/bash
# Apply the veux tweaks again to a root image build-ios-root.sh made, without making it again (a few minutes instead of
# twenty), then fsck and the sparse image for `fastboot flash userdata`. The tweaks are idempotent; the same
# environment as build-ios-root.sh: AUDIO (default 1), VEUXSH, BLUETOOL (default 1), ARCTURUS (default 1), SYSTEM_APPS, SDK.
#
#   veux-root-update.sh REPO_DIR ROOT.img
#
# ROOT.simg next to it is replaced. The image is the one made on the PC: what iOS wrote on the phone since is not in
# it, and flashing it starts the phone's iOS afresh (the first boot again). Never touches the phone.
set -euo pipefail
[[ $# == 2 ]] || { sed -n '2,10p' "$0"; exit 2; }
[[ $EUID != 0 ]] || { echo "run as your user, not root" >&2; exit 1; }
R=$(realpath "$1"); T=$R/tools; IMG=$(realpath "$2"); SIMG=${IMG%.img}.simg
MNT=/run/veux-iosroot-update
[[ -f $IMG && -f $T/veux-root-tweaks.py ]] || { echo "no $IMG or not the repository: $1" >&2; exit 1; }
cleanup() { if mountpoint -q "$MNT"; then sudo umount "$MNT" || true; fi; }
trap cleanup EXIT
# SDK: unset, the first iPhoneOS16.x.sdk next to the repository (../sdk) or in it (sdk/)
if [[ -z ${SDK:-} ]]; then
  for d in "$R"/../sdk/iPhoneOS16*.sdk "$R"/sdk/iPhoneOS16*.sdk; do [[ -d $d ]] && { export SDK=$d; break; }; done
fi
[[ -n ${SDK:-} ]] || { echo "set SDK to an iPhoneOS16.x.sdk" >&2; exit 1; }
sudo -v
args=()
if [[ ${VEUXSH:-0} == 1 ]]; then "$R/userland/veuxsh/build.sh" >/dev/null; args+=(--veuxsh "$R/userland/veuxsh/out/veuxsh"); fi
if [[ ${BLUETOOL:-1} == 1 ]]; then "$R/userland/veuxbluetool/build.sh" >/dev/null; args+=(--bluetool "$R/userland/veuxbluetool/out/veuxbluetool"); fi
if [[ ${AUDIO:-1} == 1 ]]; then "$R/userland/veuxaudio/build.sh" >/dev/null; args+=(--audio "$R/userland/veuxaudio/out/VeuxAudio.driver"); fi
if [[ ${ARCTURUS:-1} == 1 ]]; then "$R/userland/veuxarcturus/build.sh" >/dev/null; args+=(--arcturus "$R/userland/veuxarcturus/out/ArcturusEngine.bundle"); fi
[[ ${SYSTEM_APPS:-0} == 1 ]] && args+=(--system-apps)
echo "== 1/3 tweaks"
sudo fsck.hfsplus -f -y "$IMG" | tail -1 || true
sudo mkdir -p "$MNT"
sudo mount -t hfsplus -o loop,force "$IMG" "$MNT"
sudo python3 -I "$T/veux-root-tweaks.py" "${args[@]}" "$MNT"
sudo umount "$MNT"
echo "== 2/3 fsck"
sudo fsck.hfsplus -f -y "$IMG" | tail -1 || true
echo "== 3/3 sparse image"
rm -f "$SIMG"
img2simg "$IMG" "$SIMG"
ls -l "$SIMG"
echo "DONE: fastboot -S 512M flash userdata $SIMG"
