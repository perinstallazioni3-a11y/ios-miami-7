# tools/

Programs that run on the PC (Linux): they make the boot image and the iOS root, read the phone's log and talk to the
phone. None of them changes the phone by itself unless its description says so; flashing is always a separate
`fastboot` command (see the guide in the [main README](../README.md)).

## Boot image

| Tool | What it does |
|---|---|
| `mkadt.py` | Makes the Apple device tree (ADT) XNU boots with: the iPhone X's nodes iOS looks for, with the veux's own hardware (memory, CPUs, screen, storage) filled in. Output: `shim/out/veux.adt`. |
| `mkpayload.py` | Packs XNU, the ADT, the boot-args (`--cmdline`) and optional extras (Apple logo, GPU/ADSP firmware from your phone) into the payload the shim boots. It also does the work that needs a PC: the kernel's relocations. Options: [shim.md](shim.md#build-options). |
| `adt.py` | Reads and prints an Apple device tree (`adt.py dump FILE`), raw or wrapped in IM4P, to compare with a real iPhone's. |
| `ibootim.py` | Decodes an iBoot logo image (iBootIm: LZSS, grey or ARGB), to look at Apple's boot logo. |
| `unpack_bootv2.py` | Unpacks an Android boot image (header v0-v2) into kernel, ramdisk and header: used to check the shim's image (`cmp` of the ramdisk with the payload). |

## iOS root

| Tool | What it does |
|---|---|
| `build-ios-root.sh` | Builds the iOS 16.7.16 root for veux from Apple's IPSW: runs `mkiosroot.sh`, then `veux-root-tweaks.py`, checks for empty files, runs fsck and makes the sparse image for `fastboot flash userdata`. Options as environment variables (`SIZE`, `SYSTEM_APPS`, `AUDIO`, `BLUETOOL`, `VEUXSH`, `SDK`), described at the top of the script. |
| `mkiosroot.sh` | Joins the IPSW's three disk images (the OS and its two cryptexes, SystemOS and AppOS) into one case-sensitive HFS+ image. Needs a recent `apfs-fuse` (guide step 1). |
| `veux-root-tweaks.py` | The changes that make the plain root boot on veux: daemons that must not panic the system, CommCenter removed (no modem yet), containers, data migration and Setup skipped, activation, and the optional pieces: the vibration driver (`--audio`), BlueTool's stand-in (`--bluetool`), veuxsh (`--veuxsh`), the system apps (`--system-apps`). Each change is explained at the top of the file. |
| `veux-root-update.sh` | Applies the tweaks again to a root `build-ios-root.sh` already made (minutes instead of twenty), then fsck and the sparse image. Same options. |
| `minimal-build-ios-root.sh`, `generic-root-tweaks.py` | A generic version of the two above for other phones: only the changes every port needs, a phone's own pieces passed in as options. Not used for veux. |

## On the phone

| Tool | What it does |
|---|---|
| `veux-log-pull.sh` | Reads the kernel's persistent log from the end of `userdata`, from a recovery with an adb root shell, and decodes it with `veux-log.py`. Read only. |
| `veux-log.py` | Decodes the persistent log area (a ring of blocks) into text. |
| `veuxsh.py` | The PC side of veuxsh (`userland/veuxsh`): sends one command to the phone over the USB network and prints the answer (`ps`, `run PROGRAM`, `put PATH MODE < FILE`, `cat`, `reboot fastboot`, ...). Needs boot-arg `veuxsh=1`. |
