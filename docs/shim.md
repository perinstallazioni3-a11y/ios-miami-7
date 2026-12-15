# shim/

The boot shim. The phone's bootloader (Qualcomm's ABL) only boots Android boot images with a Linux kernel in them.
The shim is a small program that looks like a Linux kernel to ABL. It finds XNU and the Apple device tree in the boot
image's ramdisk and starts XNU the way Apple's iBoot would. It runs before XNU, with the MMU off at first.

It is built with `./build.sh` (an `aarch64-linux-gnu` GCC), which wraps it in a boot image (header v2, like the
stock one) together with the payload made by `tools/mkpayload.py`. The result, `shim/out/shim-boot.img`, is what
goes to the `boot_b` partition (guide step 4).

## Files

| File | What it does |
|---|---|
| `start.S` | Entry point. An arm64 Linux image header, so ABL treats the shim as a kernel; ABL enters at EL1, MMU and data cache off, with the address of the Linux device tree in x0. |
| `shim.c` | The main program: checks the CPU features XNU needs (16K pages, the GIC's system registers), asks the firmware which PSCI calls it offers, and runs the boot steps. |
| `mmu.c`, `mmu.h` | A simple page table with XNU's 16K pages (VA = PA, 64 GB), so the shim can run with caches on. Leaves out the memory Qualcomm's protection units guard, where even a speculative read faults. |
| `loader.c`, `loader.h` | Does iBoot's job: finds the payload in the ramdisk, copies XNU's segments to their place in memory, puts the Apple device tree and the boot arguments (the boot-args, the memory map, the screen) where XNU looks for them, and jumps to XNU. `mkpayload.py` has already done the work that needs a PC (the kernel's relocations, the device tree). |
| `fdt.c`, `fdt.h` | Just enough reading of the Linux device tree to find where ABL put the ramdisk. |
| `console.c`, `console.h`, `font.h` | A text console on the screen ABL left on, for the shim's own messages (only with `SHIM_SCREEN=1`, or on an error). |
| `gen_font.py` | Makes `font.h` from a Linux console font (PSF). |
| `ufs.c`, `ufs.h` | An early test of the phone's storage (UFS) from the shim, before XNU had a driver: reads what ABL left in the controller's registers. |
| `host_test.c` | Draws the console's layout on the PC into a picture (`out/host.ppm`), to check it without a phone. |
| `shim.ld` | The linker script: where the shim's code and data go. |
| `build.sh` | Builds the shim and the boot image. |

## Build options

These are not boot-args: they are set when the boot image is built. The boot-args are in [boot-args.md](boot-args.md).

| Option | Default | What it does |
| --- | --- | --- |
| `SHIM_SCREEN=1 ./build.sh ...` | 0 | the shim's red loader screen and its lines on every boot. By default the shim draws nothing, except on an error |

`tools/mkpayload.py` options, also set when the image is made:

| Option | What it does |
| --- | --- |
| `--cmdline '...'` | the boot-args ([boot-args.md](boot-args.md)) |
| `--logo FILE` | Apple's boot logo (`applelogo@3x~iphone.im4p` from the IPSW), shown from the start of the boot |
| `--gpufw FILE` | your phone's own `a630_sqe.fw` (vendor partition); the GPU starts (`veuxgpu=4`) only with it |
| `--zapfw FILE` | your phone's own `a615_zap.mdt` (vendor partition, with its `.bNN` files next to it), for the zap shader (`veuxzap`) |
| `--adspfw FILE` | your phone's own `image/adsp.mdt` (modem partition, with its `.bNN` files next to it); the ADSP starts only with it |
| `--flashlight` | tells iOS the camera has a flash, so Control Center shows its flashlight button. It lights the torch only with `userland/veuxtorch` loaded into SpringBoard, which the root build no longer installs |
| `--serial TEXT` | the serial number iOS reads (Settings > General > About). Default `VEUX00000000`, made up. The model number (MQA52), region (LL/A) and regulatory model (A1901) are an iPhone X's, like the rest of the identity iOS sees |
| `--ramdisk FILE` | a root image in memory, booted with `rd=md0` instead of `rd=ufsroot0` |
