# Documentation

What is in this repository, folder by folder. The guide (how to build and flash everything) is the
[main README](../README.md); what was tried on the phone and what came of it is in [NOTES.md](../NOTES.md).

| Folder | What it holds | Described in |
|---|---|---|
| `xnu/patches/` | the patches to Apple's XNU kernel for veux, built by GitHub Actions | [xnu/patches/README.md](../xnu/patches/README.md) |
| `shim/` | the boot shim: what the phone's bootloader starts, and what starts XNU | [shim.md](shim.md) |
| `tools/` | the PC's tools: boot image, iOS root, the phone's log, the USB command client | [tools.md](tools.md) |
| `userland/` | programs that run inside iOS: drivers and helpers in the root, and tests | [userland.md](userland.md) |
| `.github/workflows/` | the three kernel builds (`xnu`, `xnu-arm`, `xnu-intel-cache`) | [xnu/patches/README.md](../xnu/patches/README.md) |
| `NOTES.md` | what worked, day by day | [NOTES.md](../NOTES.md)

Every boot-arg (the kernel's options, set when the boot image is made) is in [boot-args.md](boot-args.md).