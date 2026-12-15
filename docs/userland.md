# userland/

Programs that run on the phone, inside iOS. Each folder has its source and a `build.sh` that builds it for iOS 16
arm64 on Linux, with LLVM's clang and lld and the public iPhoneOS SDK (`SDK=path to iPhoneOS16.x.sdk`, from
github.com/theos/sdks, never committed). The output goes to the folder's `out/` (not in git).

Some are installed by the root build (`tools/build-ios-root.sh`); the others are tests, put on the phone by hand with
veuxsh when needed: `tools/veuxsh.py put /private/var/veux/NAME 755 < out/NAME`, then `tools/veuxsh.py run ...`.

## In the root

| Folder | What it is | Installed by |
|---|---|---|
| `veuxaudio` | `VeuxAudio.driver`, an audio (HAL) plug-in with the iPhone X's built-in devices ("Speaker", "Hawking", "Actuator"). iOS plays its vibrations as audio on the "Actuator", and this driver sends them to the veux's vibration motor (`/dev/veux-haptic`). | `AUDIO=1` (default) |
| `veuxbluetool` | Stands in for `/usr/sbin/BlueTool`. bluetoothd asks BlueTool to run its start-up scripts, which are for Apple's Broadcom chips; here the kernel has already started the veux's Qualcomm chip, so they are answered as done. Apple's BlueTool is kept as `BlueTool.apple`. | `BLUETOOL=1` (default) |
| `veuxsh` | A command server over the USB network (192.168.7.2:5142): iOS has no shell, so the commands are built in (process list, run a program, copy a file in or out, reboot). It listens only with boot-arg `veuxsh=1`: anyone with the phone and a cable would have root. PC side: `tools/veuxsh.py`. | `VEUXSH=1` |

## Tests and tools (put on the phone with veuxsh)

| Folder | What it does |
|---|---|
| `veuxarcturus` | Builds HakiOS's Arcturus engine (the Adreno driver in user space) for the veux's Adreno 619 (`a619.patch`, fetched at a pinned commit into `out/`). It makes the Metal plug-in `ArcturusEngine.bundle` (installed in `/System/Library/Extensions` by the root build, `ARCTURUS=1` by default, or copied there with veuxsh onto a root that has it; used only with boot-arg `veuxmetal=1`) and test programs: `veux-arcturus-cp` (the first stages of Arcturus's hardware probe: copies, fills, many command buffers), `veux-arcturus-probe` (the whole probe). `build.sh` also builds `veuxmtl` and `veuxca`. |
| `veuxmtl` | Metal's basic test: finds the GPU through Metal, makes a buffer, has the GPU fill it and checks it. Run as `veuxm` with `veuxmetal=1 metal_procs=veuxm`. |
| `veuxca` | CoreAnimation's test ("ca" = CoreAnimation): CoreAnimation draws a small scene (a red background, a green square, a blue rounded square) with the GPU through Metal, and the pixels are checked. It tells apart "the GPU cannot draw iOS's interface" from "it draws but the picture does not reach the screen". Run like `veuxmtl`. |
| `veuxgputest` | The first GPU test: one command buffer through the kernel's GPU services (VeuxGPU, then HakiosGPU), the GPU writes a known word into a buffer, the program reads it back. |
| `veuxhkcopy` | One GPU copy (CP_MEMCPY) through HakiosGPU with buffers made as Arcturus makes them: it found why Arcturus's copies did not finish. |
| `veuxbtscan` | Bluetooth checks: `veuxbtscan` (CoreBluetooth's state and a 25 s scan, counts and signal only) and `veuxbtmgr` (what Settings' Bluetooth switch sees; `on`/`off` sets it). |
| `veuxdisp` | How iOS sees the display: CoreAnimation's displays (size, modes, scale, orientation, UUID) and backboardd's main screen. Used to compare software and Metal (k90: the same, apart from the UUID). Built by hand: `clang -target arm64-apple-ios16.0 -isysroot $SDK -fuse-ld=lld -fobjc-arc -framework Foundation -framework QuartzCore -Wl,-adhoc_codesign -o out/veuxdisp veuxdisp.m`. |
| `veuxrd` | Reads files off the phone through veuxsh's `run`, past `cat`'s 1 MiB: `veuxrd -l DIR` lists every file with its size, `veuxrd PATH OFFSET LEN` prints a piece. Used to copy iOS's own logs to the PC (they stay outside the repo). Built like `veuxdisp`, from C. |
| `veuxtorch` | `libveuxtorch.dylib`: makes Control Center's flashlight button light the veux's torch, loaded into SpringBoard. No longer installed by the root build; the torch works with Volume up + Volume down. |
