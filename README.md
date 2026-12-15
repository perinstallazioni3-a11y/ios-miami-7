# iOS 16 on the Redmi Note 11 Pro 5G (`veux`)

iOS 16.7.16 (iPhone X - build 20H392) on the Xiaomi Redmi Note 11 Pro 5G (`veux`, 2201116SG / 2201116SR, Snapdragon 695 5G / SM6375).

## How does it work
- A small boot shim, flashed in place of Android's boot image;
- A XNU kernel patched for this phone and built by GitHub Actions;
- An iOS root filesystem, written to the `userdata` partition.

Based on [abujcec/ios-port-veux](https://github.com/abujcec/ios-port-veux), which is built on ios-sweet: this repository
holds the parts of it that boot this phone, plus our fixes.

The repository holds sources only. Nothing built goes into git, and nothing from Apple or Xiaomi either:
no IPSWs, DMGs, device trees, boot images, or logs from the phone.

## What works
| What | State |
| --- | --- |
| Boot to the lock screen and the Home Screen | Works; the first boot of a new root takes ~15-25 min.<br> Then it boots in about a minute |
| CPU | Works; all 8 cores enabled with a governor and termal limits |
| GPU (Adreno 619), Metal | In progress: Metal on by default in every app (`veuxmetal=0` disables it).<br> It uses HakiOS's Arcturus engine rendering about 26 fps. The GPU clock governor is enabled but not yet tested |
| Wi-Fi, Modem | In progress: on by default (`veuxmodem=0` disables it).<br> The modem boots from the phone's own partition and Wi-Fi joins 2.4 GHz WPA2 networks;<br> 5 GHz Wifi and Cellular not yet seen |
| Bluetooth (Qualcomm WCN39xx) | Works: on by default (`veuxbt=0` turns it off)<br> Not stable when using Wi-Fi |
| Display | Works; auto-brightness does not work |
| Touch (Goodix GT9896) | Works |
| Buttons (Power, Volume up, Volume down) | Work |
| Battery level, Charging | Battery level and charger state work; standard charging should work, not yet seen; fast charging doesn't work |
| Camera | Not working |
| Sound, Mic | In progress: Bluetooth audio play; the speaker's DSP channel is opened, but not yet seen; mic isn't implemented |
| Vibration (AW8624) | Working: iOS haptics on by default (root built with `AUDIO=0` disables it) |
| Sensors | Not working: the ADSP answers with no sensors (its registry over FastRPC isn't implemented) |
| USB | In progress: Right now, USB is only used to read the log directly from iOS using veuxsh (`veuxsh=0` and root built with `VEUXSH=0` disables it) |

## The guide

You need:

- A veux with an **unlocked bootloader** (Xiaomi's unlock erases the phone once);
- A Linux PC (tested: Fedora 45, x86_64) with ~45 GB free, a USB cable and sudo;
- A GitHub account (the kernel builds on GitHub's free macOS runners);
- About 2 hours, most of it waiting.

> **This erases Android.** Step 6 overwrites `userdata` (all your data) and slot b's `boot`. To go back, flash a ROM
> again (see "Back to Android"). Nothing here touches the modem, `persist` or the bootloader.

### 1. Host tools
Tools that you will need in the process:

```sh
sudo dnf install android-tools hfsplus-tools rsync gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu \
    python3 7zip cmake gcc-c++ fuse3 fuse3-devel bzip2-devel zlib-devel git
```

Also install [blacktop/ipsw](https://github.com/blacktop/ipsw) (tested 3.1.756) and the [GitHub CLI](https://cli.github.com/),
then sign in with `gh auth login`.

**apfs-fuse:** distribution packages are usually too old to read iOS 16 because they lack LZBITMAP. With an old one,
the root ends up with tens of thousands of empty files and never gets past the Apple logo. Build the current one:

```sh
mkdir ~/iOS-port
cd ~/iOS-port
git clone --recursive https://github.com/sgan81/apfs-fuse.git /research/apfs-fuse && cd /research/apfs-fuse

git checkout 66b86bd
sed -i '0,/#include/s//#include <cstdint>\n#include/' ApfsLib/PList.h      # GCC 13+

mkdir build && cd build
cmake -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Release ..     # CMake 4
make -j"$(nproc)" && install -m755 apfs-fuse ~/.local/bin/apfs-fuse
command -v apfs-fuse        # must print ~/.local/bin/apfs-fuse
```

### 2. Preparing iOS files

Download the original iPhone X (iPhone10,3) **iOS 16.7.16 (20H392)** IPSW:

```sh
cd ~/iOS-port
mkdir -p /ipsw && cd /ipsw
ipsw download ipsw --device iPhone10,3 --build 20H392

unzip -j PATH/TO/iPhone10,3,iPhone10,6_16.7.16_20H392_Restore.ipsw \
    087-86698-044.dmg 087-86593-047.dmg 087-86715-047.dmg Firmware/all_flash/DeviceTree.d22ap.im4p \
    'Firmware/all_flash/applelogo@3x~iphone.im4p'
```

The three DMGs are the OS, the SystemOS cryptex and the AppOS cryptex. If your IPSW uses other names,
`BuildManifest.plist` lists them. `DeviceTree.d22ap.im4p` is the iPhone X device tree, and
`applelogo@3x~iphone.im4p` is the Apple logo shown while the phone starts.

### 3. Fork, and build the kernel with GitHub Actions

Fork this repository on GitHub. Keep the fork public as public repositories get free macOS minutes. Then:

```sh
git clone https://github.com/YOU/IOS-veux ~/iOS-port && cd ~/iOS-port

gh workflow run xnu.yml -R YOU/IOS-veux --ref main
gh run list -R YOU/IOS-veux -w xnu.yml -L 1      # ~15 minutes; wait for "completed success"

gh run download RUN_ID -R YOU/IOS-veux -n veux-kernel -D ci/veux-kernel
file ci/veux-kernel/kernel.development.veux.unstripped   # "Mach-O 64-bit arm64 executable"
```

A push to `main` that changes `xnu/patches/` also starts a build in each of the three workflows; any of them gives the
same `veux-kernel` artifact. Starting a new run of a workflow cancels its run in progress. Compiling takes:

| Workflow | Compiling | Notes |
| --- | --- | --- |
| `xnu.yml` | ~15 min | Intel; always gets a machine |
| `xnu-intel-cache.yml` | ~8.5 min once its cache is filled | Intel; the first run fills the cache (~15 min) |
| `xnu-arm.yml` | ~5–7 min | Apple Silicon; GitHub sometimes has no arm64 machine free, and the run is cancelled after 15 minutes of waiting |

Use the kernel of whichever finishes first.

### 4. The boot image

```sh
# Linux device tree of veux (Mu-Silicium's copy)
cd ~/iOS-port
mkdir -p dtb/boot_unpacked
curl -L -o dtb/boot_unpacked/dtb https://github.com/Project-Silicium/Mu-Silicium/raw/e51cd877/Resources/DTBs/veux.dtb

# Apple device tree, from the iPhone X one
mkdir -p research/ipsw-x
ipsw img4 im4p extract ~/veux/ipsw/DeviceTree.d22ap.im4p -o research/ipsw-x/d22ap.adt
python3 /IOS-veux/tools/mkadt.py /IOS-veux/shim/out/veux.adt --highmem

# kernel + device tree + boot-args (--cmdline) -> shim boot image
python3 /IOS-veux/tools/mkpayload.py ci/veux-kernel/kernel.development.veux.unstripped /IOS-veux/shim/out/veux.adt /IOS-veux/shim/out/payload.bin \
    --logo /ipsw/applelogo@3x~iphone.im4p \
    --gpufw /gpu-fw/a630_sqe.fw --zapfw /gpu-fw/a615_zap.mdt \
    --adspfw /modem-fw/image/adsp.mdt \
    --cmdline 'debug=0xc serial=3 cpus=8 keepsyms=1 -enable_kprintf_spam -noprogress'

(cd /IOS-veux/shim && ./build.sh ../IOS-veux/shim/out/payload.bin)      # -> /IOS-veux/shim/out/shim-boot.img (~22 MB)
python3 /IOS-veux/tools/unpack_bootv2.py /IOS-veux/shim/out/shim-boot.img /IOS-veux/shim/out/check && cmp /IOS-veux/shim/out/check/ramdisk /IOS-veux/shim/out/payload.bin
```

The GPU firmware is your phone's own, from its vendor partition ([docs/shim.md](docs/shim.md)), never from this repository. The ADSP firmware is your phone's own too, from its modem partition, never from this repository. 

What works is on by default.<br>
All the boot-args are in [docs/boot-args.md](docs/boot-args.md).

### 5. The iOS root

```sh
cd ~/iOS-port/IOS-veux
SDK=~/iOS-port/sdk/iPhoneOS16.5.sdk SIZE=43000M SYSTEM_APPS=1 bash tools/build-ios-root.sh . \
    ~/iOS-port/ipsw/087-86698-044.dmg ~/iOS-port/ipsw/087-86593-047.dmg ~/iOS-port/ipsw/087-86715-047.dmg ~/iOS-port/ipsw/out
```

Run it as your normal user, **not** with `sudo` in front; it asks for the password itself. The script:

1. builds an HFS+ image of `SIZE` (default 20 GB) from the three DMGs;
2. applies the veux tweaks
3. checks for empty files;
4. runs fsck;
5. writes the sparse image.

A good run ends with:

```
empty regular files: <a few hundred>; dyld .symbols: 592101376 bytes
fsck -n: only the known journaled volume-header false positive (accepted)
DONE: fastboot -S 512M flash userdata .../ios16-root.simg
```

If the empty-file check fails, you are using the old `apfs-fuse` (see step 1). 
Only Linux has produced a working root so far.

### 6. Flash and boot

Put the phone in fastboot (hold Power + Volume down), then:

<b>Flash the iOS root:</b>

```sh
fastboot -S 512M flash userdata ~/veux/out/ios16-root.simg     # ~5 min, ERASES userdata
```

Fastboot usually stops answering after this flash. Hold Power + Volume down until the fastboot screen comes back, then:

<b>Flash the shim:</b>

```sh
fastboot set_active b # On slot b, so we don't touch the exiting boot image and its eventual recovery.
fastboot flash boot_b ~/veux/IOS-veux/shim/out/shim-boot.img
fastboot reboot
```

- **The first boot of a new root stays on the Apple logo for about 20–25 minutes** while iOS builds its app database.
  Leave the phone alone.
- Later boots reach the lock screen in about a minute.
- Touch starts 3 s into iOS's boot.
- To get back to fastboot at any time, hold Power + Volume down.

### 7. Reading the kernel log

The kernel keeps its log at the end of the `userdata` partition, and the next iOS boot overwrites it. To read it,
boot the phone into any recovery that gives adb a root shell before iOS starts again, then run:

```sh
cd ~/veux/IOS-veux && tools/veux-log-pull.sh logs/boot.txt      # read-only
```

By default the phone shows no kernel text on the screen (a panic still does), and the log keeps only one-time lines
and errors.

### Date and time

The kernel takes the time from the phone's clock chip (the PMIC RTC). Android never writes the real date there: it
keeps its own offset. So the time is wrong by a fixed amount until you add that offset as a boot-arg. Get it once,
from OrangeFox recovery, with the PC's clock set right:

```sh
echo veuxrtcoffset=$(( $(date -u +%s) - $(adb shell cat /sys/class/rtc/rtc0/since_epoch | tr -d '\r') ))
```

Add the printed `veuxrtcoffset=...` to the `--cmdline` in step 4 and rebuild the boot image. The offset stays right
until the clock chip loses power (a fully drained battery).

### Troubleshooting

| Symptom | Fix |
| --- | --- |
| `fastboot boot` answers "unknown command" | normal on veux: flash to `boot_b` instead |
| The phone goes black and shows up on the PC as Qualcomm `05c6:900e` | crash dump mode: hold Power + Volume down until fastboot |
| Fastboot hangs after flashing `userdata` | Power + Volume down, then continue |
| Apple logo forever, on later boots too | the root has empty files: rebuild it with the new apfs-fuse (step 1) |
| Only Settings, App Store, Safari, Phone and Photos on the Home Screen | rebuild the root with `SYSTEM_APPS=1` (step 5) |
| iOS shows only 20 GB of storage | rebuild the root with `SIZE=43000M` (step 5) |
| Phone slow | use `cpus=8` (step 4); |
| `fastboot flash userdata` with the raw `.img` ends in `std::bad_alloc` | flash the `.simg` |

### Back to Android

Flash a complete ROM again, as its install guide says:

1. Run `fastboot -w`;
2. Sideload the ROM zip with a recovery.

## Credits

- abujcec, for ios-port-veux (the shim, the XNU patches, the root tools), built on dipa-studio's ios-sweet;
- ilikewindows-lol (ios-moonstone), for the software-I2C touch approach on SM6375;
- sgan81 for apfs-fuse, and blacktop for ipsw;
- Project-Silicium, for Mu-Silicium and the veux DTB.

iOS & XNU belongs to Apple and is not distributed here.
MIT licence ([LICENSE](LICENSE)).
