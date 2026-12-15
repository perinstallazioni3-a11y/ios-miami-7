# Boot-args

The kernel reads its options (boot-args) from the `--cmdline` given to `tools/mkpayload.py` when the boot image is
made (guide step 4). Changing them needs a new boot image only, not a new kernel build.

## The standard line

```
debug=0xc serial=3 cpus=8 keepsyms=1 -enable_kprintf_spam -noprogress
```

Everything else is a kernel default; a boot-arg on the line wins.

| Boot-arg | Default | What it does |
| --- | --- | --- |
| `veuxdefaults=0` | 1 | do not append the default boot-args: veuxmetal=1 metal_ws=1 metal_procs=com.apple.WebKit.GPU veuxfbflip=1 veuxmodem=1 veuxwlan=2 rd=ufsroot0 ufsrw=1 rootrw=1 veuxfb_noconsole=1 veuxtouchrawx=8640 veuxtouchrawy=19200 veuxrtcoffset=1642597748 veuxgpu=4 veuxzap=1 ufslogsecs=1 veuxcharge=2 metal_all=1 unentitled_ios_sim_launch=1 ignition_level=1 wdt_test=no_user_checkin launchd_unsecure_cache=1 wdt=-1

## Apple's boot-args in the standard line

What Apple's own boot-args do, as far as this port uses them (their full meaning is Apple's).

| Boot-arg | What it does |
| --- | --- |
| `debug=0xc` | debug flags: keep going after some errors, and print more on a panic |
| `serial=3` | kernel text goes to the console (here: the log, and the screen with `veuxconsole=1`) |
| `cpus=N` | how many CPU cores to start: `8` = all (two Cortex-A78, six Cortex-A55); `6` = the A55s only |
| `keepsyms=1` | keep the kernel's symbol names, so a panic shows function names |
| `-enable_kprintf_spam` | let all kernel messages through, without rate limits |
| `-noprogress` | no Apple progress bar at boot |
| `rd=ufsroot0` | the root filesystem is the disk `ufsroot0`: the `userdata` partition (see `ufsroot`) |
| `unentitled_ios_sim_launch=1` | relaxes a launch check for programs without the expected entitlement |
| `ignition_level=1` | how much of iOS's boot preparation (libignition) runs; 1 skips the cryptex and boot-object steps this phone cannot do |
| `wdt_test=no_user_checkin` | the watchdog does not wait for iOS's daemons to check in |
| `wdt=-1` | watchdog off |
| `launchd_unsecure_cache=1` | launchd accepts its unsigned service cache |

## Our boot-args (veux)

Values are numbers unless said otherwise; "default" is the value when the boot-arg is absent.

### Log

| Boot-arg | Default | What it does |
| --- | --- | --- |
| `veuxconsole=1` | 0 | draw kernel and iOS boot text on the screen (and the early boot markers). A panic always draws |
| `veuxdebug=1` | 0 | debugging: the log also gets one line per event (programs started, AppleKeyStore calls, IOKit lookups, touches, graphics surfaces; temperatures every minute instead of every 10), the process traces below on their default lists, and the log written to the disk every second. |
| `veuxlog=0` | 1 | do not keep the kernel log at the end of `userdata` (read it with `tools/veux-log-pull.sh`) |
| `ufslogsecs=N` | 10 (1 with `veuxdebug=1`) | write the log to the disk every N seconds. 1 shows the last line before a freeze |
| `veuxfb_noconsole=0` | 1 | keep drawing kernel text over iOS's own screen |

### Input

| Boot-arg | Default | What it does |
| --- | --- | --- |
| `veuxtouchrawx=N veuxtouchrawy=N` | 8640, 19200 | the touch controller's coordinate range |
| `veuxtouch=0` | 1 | no touch |
| `veuxtouchdelay=N` | 3 | seconds after boot before touch starts |
| `veuxkeys=0` | 1 | no buttons (Power, Volume) |
| `veuxtorchlevel=N` | 48 | torch brightness, 1–127 (Volume up + Volume down toggles the torch) |
| `veuxhidtest=N` | 0 | press Home every N seconds (to test input without touching the phone) |
| `veuxtapwake=0` | 1 | no tap to wake |
| `veuxtouchforce`, `veuxtouchirq`, `veuxtouchgpi`, `veuxtouchstep`, `veuxtouchsmmu`, `veuxtouchbb` | — | touch driver bring-up switches; leave them unset |

### Display

| Boot-arg | Default | What it does |
| --- | --- | --- |
| `veuxfb_hz=N` | 10 | without `veuxfbflip` (the default flips every frame): how many times a second the screen is copied |
| `veuxbl=0` | 1 | no brightness control (the brightness stays where the bootloader left it) |
| `veuxbl_svc=0` | 1 | do not publish the brightness service iOS looks for (the slider then does nothing) |
| `veuxbl_curve=N` | 60 | brightness slider curve, 0–100: 0 = linear, 100 = squared |
| `veuxpanelsleep=0` | 1 | the panel stays on (black) with the display off |
| `veuxfbfade=1` | 0 | the old screen-off fade, done by the CPU at about 1 frame a second |
| `veuxfb_native=1` | 0 | show iOS at the panel's real size (1080x2400) instead of as an iPhone X (1125x2436). With it iOS doesn't show anything: only for tests  |
| `veuxfbuuid=1` | 0 | give the display and the touch screen a UUID. With it iOS gets no touch at all: only for tests |

### CPU, temperature, power

| Boot-arg | Default | What it does |
| --- | --- | --- |
| `veuxcpufreq=N` | 2 | 2: the clock follows the load (every 20 ms; a touch holds the top for 1 s; display off: big cores at most the middle row). 1: always the top row (the old default). 0: the bootloader's speeds. The 75/85 C limits apply to 1 and 2 |
| `veuxpsci_off=0` | 1 | power off and reboot by spinning instead of asking the firmware (PSCI) |
| `veuxrtcoffset=N` | 0 | seconds to add to the clock chip's time: see "Date and time" in the [main README](../README.md) |
| `veuxbattery=N` | 2 | battery service: 2 reads the fuel gauge and the charger; 0 always shows 100 %, on power; 1 an older PMIC estimate (uncalibrated) |
| `veuxbattery_secs=N` | 1 | how often (seconds) the battery is read |
| `veuxcharge=N` | 2 | 2 = standard charging, 2 A from an adapter (500 mA from a computer); 3 = also Quick Charge 9 V |

### Graphics (Metal)

The GPU is the Adreno 619; Metal on it is HakiOS's Arcturus engine (`userland/veuxarcturus`), installed as
`/System/Library/Extensions/ArcturusEngine.bundle`. 
Without these boot-args iOS draws in software.

| Boot-arg | Default | What it does |
| --- | --- | --- |
| `veuxmetal=1` | 0 | the kernel names Arcturus as the GPU's Metal plug-in (IOAcceleratorES `MetalPluginName`) |
| `metal_ws=1` | 0 | backboardd (the window server) draws iOS's interface with Metal; needs `veuxmetal=1` |
| `metal_procs=LIST` | — | the other processes (comma separated) the plug-in shows its device to. |
| `metal_fps=1` | 0 | the plug-in logs frame timings |
| `veuxbbpair=0` | 1 | do not restart SpringBoard when backboardd crashes |
| `veuxgpumhz=N` | 532 | the GPU's clock in MHz (266-650; the GX rail stays at the bootloader's 800 mV) |
| `veuxgpugov=0` | 1 | 1: the GPU clock follows its load (266-900 MHz as the chip's speed bin allows, the GX rail voted to the RPM). 0: fixed at `veuxgpumhz` |
| `veuxgpuboost=0` | 1 | never above 650 MHz (the rail not raised) |
| `veuxgpucleanall=1` | 0 | clean every buffer the GPU used after every wait |
| `veuxgpuseedskip=0` | 1 | clean surfaces at every submit even when the CPU has not written them |
| `veuxfbthread=0` | 1 | copy frames to the panel from the vsync timer instead of their own thread |
| `veuxfbgpuwait=0` | 1 | copy a frame without waiting for the GPU first (artifacts) |
| `veuxfbcopythreads=N` | 4 | threads sharing the copy to the panel (1-8) |
| `veuxfbinval=0` | 1 | the copy does not make its source rows good first |
| `veuxfbpoll=0` | 1 | SwapWait polls wait until the frame is shown instead of answering at once |
| `veuxfbwait=0` | 1 | the display's SwapWait answers at once instead of waiting until the frame is on the panel |
| `veuxfbflip=1` | 0 | the display shows backboardd's frames directly from a 22-buffer scanout pool (16 MiB each from 0xd0400000), with no CPU copy |
| `veuxpoolzero=1` | 0 | clear a scanout-pool buffer at every take, not only on first use |
| `veuxgpupoolid=0` | 1 | map scanout-pool surfaces into the GPU's tables instead of using their physical address (they then take GPU address space) |
| `veuxgpupoolclean=1` | 0 | clean scanout-pool surfaces' caches at submit, as other surfaces |
| `veuxgpumapskip=0` | 1 | clean GPU buffers the program never mapped too |
| `veuxgpugemclean=0` | 1 | do not clean Arcturus's own buffers. With this the GPU stopped within two minutes: do not use |
| `veuxgpugembig=N` | 0 | do not clean Arcturus's own buffers of N MB or more (not tried yet) |

### Wifi, Modem and Bluetooth

| Boot-arg | Default | What it does |
| --- | --- | --- |
| `veuxbb=0` | 1 | no stand-in AppleBaseband for CommCenter |
| `veuxdspwait=1` | 0 | the ADSP at a fixed 120 s and the modem at 180 s |

### Storage

| Boot-arg | Default | What it does |
| --- | --- | --- |
| `ufsroot=NAME` | userdata | which partition becomes the disk `ufsroot0` |
| `ufsrw=0`, `rootrw=0` | 1 | the disk read-only, the root filesystem mounted read-only (iOS needs both writable) |
| `ufscache=1`, `ufswait=1` | 0 | UFS driver bring-up switches; leave them unset |

### USB

| Boot-arg | Default | What it does |
| --- | --- | --- |
| `veuxlockdown=0` | 1 | never publish AppleUSBCableType=USBHost (lockdownd's USB launch event) |
| `veuxusbmux=1` | 0 | show as an iPhone (05ac:12a8) with usbmux beside the USB network; `tools/usbmux-test.py` on the computer |

### Audio
| Boot-arg | Default | What it does |
| --- | --- | --- |
| `veuxaudio=1` | 0 | open the audio DSP's APR channel and ask its core service |

### Development and tests

These are for working on the port; a normal boot does not need them.

| Boot-arg | Default | What it does |
| --- | --- | --- |
| `veuxgpu=N` | 4 with `--gpufw`, else 2 | GPU steps: 0 nothing; 1 only read its state; 2 power its always-on side; 3 also the rest (the GPU core answers); 4 also start it, with `mkpayload.py --gpufw` and your phone's own `a630_sqe.fw` (seen on k68: the command processor runs, copies and fills work); 6 also tries to leave the GPU's trusted mode (stalls a CPU: the register is protected) |
| `veuxgpustop=N` | — | with `veuxgpu=4`, stop before stage N of the GPU start (1 SMMU read, 2 SMMU setup, 3 buffers, 4 GPU registers, 5 start, 6 first command) |
| `veuxgpummu=0` | 1 | with `veuxgpu=4`, 1: the GPU's addresses through page tables (RAM at its own addresses, programs' buffers from 0x4000_0000) instead of bypass; a test write logs "mmu test" |
| `veuxsptp=0` | 1 | with `veuxgpu=4`: leaves the GPU's shader blocks (SP/TP) unpowered; with them off no shader runs |
| `veuxzap=0` | 1 | with `veuxgpu=4` and `mkpayload.py --zapfw`, 1: loads the zap shader and takes the GPU out of its secure mode. Without it shaders run but nothing they write reaches memory (seen on k68: with it, Arcturus's compute test writes all its words) |
| `veuxvib=0` | 1 | 1: vibration motor (AW8624): 12 s after boot one 0.3 s buzz, then `/dev/veux-haptic` for iOS's haptics (felt on the phone on 10/12/2026) |
| `veuxadsp=0` | 1 | 1: start the audio DSP (sensors go through it) when `mkpayload.py --adspfw` gave your phone's own `adsp.mdt`; without it nothing starts |
| `veuxspk=1` | 0 | 15 s after boot: scan the speaker amplifiers' I2C bus (gpio25/26) and read their chip ids; writes nothing |
| `veuxmodem=1` | 1 (default) | start the modem from the phone's own `modem_a` partition (read only), as soon as the ADSP is up (about a minute after boot; `veuxdspwait=1`: 180 s) |
| `veuxefs=0` | 1 | with the modem: its EFS (`modem_fs1`, `modem_fs2`) blank in RAM instead of read from the phone's own `modemst1`/`modemst2` (xnu 0034; read-only, in RAM, never written back). With blank copies the modem takes the whole phone to Qualcomm's crash dump mode |
| `veuxsimtag=N` | 2 | the modem's single-SIM tag (Xiaomi's rmtfs request 0x7): 2 dual SIM, 1 single SIM (xnu 0025) |
| `veuxmsslow=1` | 0 | 1.5 s before every packet to the modem, so each step reaches the disk log before the modem goes on (to find where it stops) |
| `veuxrmtfspa=ADDR` | 0xc6000000 | with the modem: where the rmtfs shared buffer goes when no contiguous memory below 4 GiB is free (the modem uses 32-bit addresses) |
| `veuxtftpblk=N` | 1024 | the largest TFTP block given to the modem (8-4096) |
| `veuxwlan=1` | 0 | with the modem: drive the WLAN firmware's WLFW service when it comes up (host caps, MSA, board data from modem_a, mission mode) |
| `veuxwlan=2` | 2 (default) | also the radio and iOS's Wi-Fi: copy engines, scans, the station (WPA2 in the kernel), en0 and wifid's calls. Ready about 3 minutes after boot (the modem starts first). k117: joins a WPA2 network from Settings |
| `veuxwlanactive=1` | 0 | with `veuxwlan=2`: active scans (probe requests). k119: no more networks than passive, and Bluetooth much worse |
| `veuxwlanfloor=-N` | -80 | with `veuxwlan=2`: the weakest signal (dBm) wifid is told is worth joining |
| `veuxwlanwatch=N` | 0 | with `veuxwlan=2`: stop driving the radio after N seconds (0: never) |
| `veuxwlan_nch=N` | 13 | with `veuxwlan=2`: how many channels a scan covers (the 2.4 GHz ones first; above 13, 5 GHz, untested here) |
| `veuxpdp=0` | 1 | do not publish the AppleIPAppender stand-in (CommCenter then crashes in its packet-data helper) |
| `veuxwlanmsa=1` | 0 | with `veuxwlan=1`: assign the MSA region to the modem and WLAN through TrustZone (mainline does not on SM6375) |
| `veuxtorch=N` | 0 | torch tests 30 s after boot: 1 lights it for 3 s; 2 only scans the camera bus |
| `veuxrpm=N` | 0 | RPM memory reads: 1 and 2 freeze the phone (still being studied) |
| `veuxusb=N` | 2 | USB: 0 off; 1 report its state; 2 also start the USB device (network and live log) |
| `veuxusblog=0` | 1 | no USB log lines |
| `veuxbt=0` | 1 | no Bluetooth. 1: its supplies through the RPM, the firmware and NVM from the phone's own `bluetooth_a` partition (read only), then the controller handed to iOS |
| `veuxbtdelay=N` | 0 | Bluetooth: wait N more seconds after its supplies are on |
| `veuxrpmdelay=N` | 3 | seconds before the RPM requests for the Bluetooth supplies ; 30 was the old timing |
| `veuxsample=LIST` | with `veuxdebug=1` SpringBoard,backboardd, else off | every 2 minutes, log where the threads of these processes are (comma separated; `-` = off) |
| `veuxscan=LIST` | backboardd,SpringBoard | when one of these crashes on an assertion, log the text found in its memory (`-` = off) |
| `veuxiolog=LIST` | with `veuxdebug=1` backboardd,SpringBoard, else off | log the IOKit lookups these processes make (`-` = off) |
| `veuxnull=LIST` | with `veuxdebug=1` backboardd,SpringBoard, else off | log what these processes write to /dev/null (`-` = off) |

Options that are set when the boot image is made (the shim's and `tools/mkpayload.py`'s) are in
[shim.md](shim.md).