# Notes

Each entry says what worked on the phone (Redmi Note 11 Pro 5G, veux) and how we got there. The newest entry is at
the top. Logs, photos and images from these boots stay out of git, because they come from Apple's files and from the
phone. Earlier work by abujcec is in [abujcec/ios-port-veux](https://github.com/abujcec/ios-port-veux).

## 13/12/2026 late (k122-k129): defaults, CommCenter, Metal everywhere, governors, panel sleep, tap to wake

- **Default boot-args (k123, step 0022):** what works is on without boot-args: `veuxmetal=1 metal_ws=1
  metal_procs=com.apple.WebKit.GPU veuxfbflip=1 veuxmodem=1 veuxwlan=2` are appended when absent (kern.bootargs on
  k123 showed them); `veuxdefaults=0` adds none.
- **Frames (step 0023):** the display waits only for the GPU work of the surface it shows. k123: 21.4 frames a second;
  the user: the lock animation looks almost 60.
- **CommCenter (k124, step 0024):** it crashed every ~15 s looking for AppleBaseband. A stand-in AppleBaseband (every
  call answered "unsupported") keeps it up: no crash in the whole k124 log.
- **Metal in every app (k124, `metal_all=1`):** 26.1 frames a second over a minute. Apps ended only by iOS (signal 9).
  Freeform's brush strokes are refused (its vertex shader reads buffer 1, never bound: cause not found yet).
- **CPU clock follows the load (k126, step 0028):** it was fixed at the top (2208 MHz on the big cores) even with the
  screen off; the user found the phone empty after a night locked. k126: the small cores 38 % of the time at 288 MHz,
  the big ones 70 % at 691 MHz. The user: smoother in general.
- **Screen off for real (k126, step 0029):** with the display off the AMOLED showed black all night; now DCS display
  off + sleep in, and back. Brightness was then ignored after a wake (the user's video): the panel needs its
  brightness control (0x53 0x20) again, step 0034 (k129).
- **Tap to wake (k126, step 0030):** a tap with the display off presses the power button. The user: it works.
- **YouTube in Safari (k126):** the spinner. The GPU's 1 GiB of addresses was full again with Metal in every app
  (WebKit's textures refused), and mediaserverd aborted (an uncaught exception in a dispatch queue: `std::terminate`
  from `_dispatch_client_callout`; its message not logged). Step 0036 gives the GPU 1.75 GiB (from 256 MiB to 2 GiB,
  still under the A619's 4 GiB limit); k129 logs mediaserverd's own messages.
- **Wallpapers:** PosterBoard asks for a 0x0 `RGhA` IOSurface and gets none (k124-k126); step 0035 logs the keys.
- **Not yet seen:** standard 2 A charging by default (0025), the audio DSP's APR channel (0026, `veuxaudio=1`),
  lockdownd's USB launch event (0027), usbmux as an iPhone on the computer (0031, `veuxusbmux=1`, the user chose
  Apple's vendor ID), the GPU clock following the load up to the chip's speed bin (0032), the USB log keeping the boot's
  first lines (0033).
- **k129 (user):** brightness after a wake, YouTube, wallpapers and Freeform still broken. Found: mediaserverd threw on
  every video because the display's DisplayPipePlaneBaseAlignment was a number, not a dictionary (step 0038); the GPU
  governor never moved (no latch ack: the PLL update is bypassed; step 0040 checks the measured clock); the panel
  loses its Samsung settings in sleep (step 0041 resends the whole on-command); PosterBoard's 0x0 surface (step 0039).
  Step 0037 starts the ADSP and modem on readiness (Wi-Fi sooner); 0042 makes every stable boot-arg a default.
  k130 (0036-0041) flashed at the end of the session, not tested. Steps 0022-0042 are still separate patches: to be
  merged into their components.
- **Sensors:** later (the user). The ADSP answers every sensor lookup with 0 sensors; it needs its registry over FastRPC
  (`sscrpcd` on Android); the proximity sensor (SX933x) is behind the same.

## 13/12/2026 evening (k117-k121): Wi-Fi joins, Safari on Metal, 20 fps, patches merged

- **Wi-Fi joins (k117):** with `veuxwlan=2` the user joined their WPA2 network from Settings (the password typed on
  the phone only): auth, association, the 4-way handshake, keys in, en0 up, and Safari loaded pages. The radio needs
  about 3 minutes after boot (the modem starts first). 2.4 GHz only. Settings lists only the joined network: the radio
  hears 5-7 and wifid reads them all after each scan (k119, k121: logged without names or addresses, -55 to -94 dBm),
  so iOS drops the others; the floor given to wifid (-80 dBm) is the first suspect (`veuxwlanfloor`, not checked yet).
- **Active scans (k119, evening step 46):** no more networks than passive ones, and Bluetooth on the same chip got
  much worse (devices connected late or not at all). Passive again by default (step 49). k121: the user's headphones
  connect, but play no sound while Wi-Fi is joined.
- **Safari on Metal (k117):** pages were black, because ArcturusEngine shows its Metal device only to the window
  server; with `metal_procs=com.apple.WebKit.GPU` they draw, with light artifacts (the user). Cause: the GPU's 1 GiB of
  addresses, shared by every client, ran out ("GPU addresses full", textures refused with 0xe00002be), as each of
  backboardd's frames took 13.9 MB of it. Evening step 45 gives scanout-pool surfaces to the GPU at their physical
  address (the identity range of its tables), so they use none. Not confirmed by the user yet.
- **Zero-copy for every frame (k117):** 717 flips, 0 copies in a minute (the 22-buffer pool from step 42).
- **lskdd (k117):** FairPlay's lskdd exited with -42660 about once a second once the network was up (674 times in
  k117), and launchd restarted it each time. Removed from the phone's launchd.plist (backup
  `launchd.plist.before-lskdd`) and by `tools/veux-root-tweaks.py`; k119: not started once.
- **Auto-lock (k119):** the user: it works.
- **Screen off (evening step 47):** the CPU fade (about 1 frame a second, the user) is gone: black at once.
- **20 fps (k121, evening step 48):** backboardd polls SwapWait (flags bit 31) twice a frame, and each poll slept
  until the frame was shown: 4 ms each, about 8 ms of every frame (k119: 16.3 frames a second). Polls now answer at
  once, as IOMFB does (the Pixel 3 port's 0159). k121: 20.5-20.7 frames a second over a minute of use; polls 1724-2256
  free, 4823-9572 busy. Still: backboardd makes a new 1125x2436 surface every frame (1365-1580 a minute), the
  presenter waited for the GPU on 733-877 frames a minute (7.7-11.5 ms on average), and the latch takes ~4.9 ms. The
  user's video (k119): rows doubled now and then while scrolling, and about 2 s of black before the lock screen
  after a press.
- **Patches merged:** evening steps 0021-0049 went into their components, and Wi-Fi is component 0021 (Wi-Fi and
  networking). The 21 patches give the same tree as k121's source.

## 13/12/2026 afternoon (k109-k116): Wi-Fi scans and iOS's wifid runs, auto-lock, why frames are copied

- **Auto-lock (k110):** the screen dims and turns off by itself once CommCenter-noncellular is back in launchd.plist
  (a live edit on the phone, with a backup; `tools/veux-root-tweaks.py` now keeps that job). CommCenter's SIGSEGVs
  went with step 0034 (an `AppleIPAppender` stand-in, from the Pixel 3 port); its SIGABRT every ~15 s stays, and can
  bring the brightness back up now and then (seen by the user).
- **Zero-copy display (k112):** with `veuxfbflip=1` the display scans out backboardd's own surfaces, scaled by QSEED3
  (149 flips a minute). The user saw no difference on screen, and none in smoothness either: only a quarter of the
  frames came from the 6-buffer pool. k116 (step 0040) showed why: backboardd makes a new 1125x2436 surface for every
  frame (600-840 a minute) and frees each after 1.0-1.6 s, so ~16 are alive at once. Step 0042 makes the pool 22
  buffers, for backboardd only, cleared on first use.
- **GPU (k113):** without cleaning Arcturus's buffers (`veuxgpugemclean=0`, step 0037) the GPU stopped within two
  minutes and backboardd turned the screen off: that cleaning stays.
- **Wi-Fi radio (k113, step 0036):** with `veuxwlan=2` the kernel takes the radio past mission mode, as the Pixel 3
  port does: an identity SMMU bank for the WLAN stream (0x80), copy engines, HTC, WMI READY with a locally
  administered MAC, HTT, then passive 2.4 GHz scans every 10 s: 5-7 networks heard, -58 to -97 dBm. Network names
  are not logged (step 0039: their length only).
- **Wi-Fi for iOS (k116, step 0041):** the Pixel 3 port's station (WPA2 in the kernel), en0 and Apple80211, and a
  `wlan` device-tree node (`mkadt.py`): launchd starts wifid, which queries the driver (power, capabilities,
  channels, RSSI bounds), and configd added a Wi-Fi service for en0 on its own. Not yet tried: the network list in
  Settings and joining (the password is typed on the phone only).
- **Research (docs/research.md):** the speaker path's values from the phone's device tree (audio SMMU stream 0xa1,
  LPASS LPI pins 10-13, amplifiers), what a native USB would take (lockdownd starts on `IOPortTransportState`;
  usbmux in the kernel), and the charging hardware (bq25890, four charge pumps behind USB-PD PPS on an RT1711H,
  bq27z561 gauge).

## 13/12/2026 (k104-k108): the WLAN firmware runs, the display can scan out any buffer

- **Bluetooth (k104):** two boots without Bluetooth. The controller refused a ROM patch segment halfway at 460800 baud ("segment 231 (offset 55890) refused: status 0x3") and the driver gave up. The third k104 boot loaded it at once. Step 0025: up to 3 attempts, each from the power pulses, the retries at 115200.
- **Modem (k103-k104):** the modem asked for nothing after the QRTR hello and its watchdog stopped it at 65 s. The k100 kernel, booted again the same morning, worked, and so did k102. Cause: step 0022 gave WLFW our port 0x4013, which is rmtfs's, and checked it first, so every EFS request was dropped. Step 0026 moves WLFW to 0x4014. k106: EFS, `544_0_d.mbn` (1.7 MB) and the mcfg files over TFTP, 48 services, no watchdog for the 3 minutes watched.
- **Wi-Fi (k107-k108):** step 0027 listens on the modem's servreg notifier. k107: root_pd UP, wlan_pd UNINIT, and the modem never queried our locator. Step 0030 announces the locator as QRTR instance 0x101 (as Linux's pd-mapper does; we said 0x1). k108: the modem asked, read `wlanmdsp.mbn` (3970288 bytes, 3878 blocks), wlan_pd went UP and WLFW appeared. MSA ready after 4 ms, chip 0x150, firmware `WLAN.HL.3.3.2-00445-QCAHLSWMTPLZ-1`, board data `bdwlan.bin` (26328 bytes, 9 segments), cal report, **FW READY at +2.6 s**, copy-engine config, mission mode. Next: the data path (copy engines, HTC/WMI) and a scan, as the Pixel 3's stage 4.
- **GPU (k106, k108):** at submit, 25-31 GB a minute of Arcturus's own buffers are cleaned against 9-14 GB of surfaces the CPU wrote. Step 0028 skipped buffers the program never mapped, but there were none (0 MB): Arcturus maps them all. 13-15 fps.
- **Display (k106, k108):** the bootloader leaves VIG0 alone in use, 1080x2400 from 0x85200000, QSEED3 present (version 0x3000) and off. Step 0029 (`veuxfbscan=1`) pointed VIG0 at a copy of the frame in the free low bank (0xf0000000) for 15 s: the user saw no difference at all. The display fetches from that RAM, so iOS's buffers can be scanned out directly with no CPU copy.
- The user also reports: no auto-lock, and the screen-off fade runs at about 3 frames a second (it is done by the CPU copy).

## 13/12/2026 morning (after k101): Wi-Fi research and the next steps prepared (no phone tests)

Nobody could put the phone in fastboot this night, so nothing was tried on it; k101 stayed up, quiet.

- The Pixel 3 port ([andyleenz/pixel3-ios](https://github.com/andyleenz/pixel3-ios), MIT) runs the same iOS 16.7.16 on the same xnu-8796 and has the same Wi-Fi chip family working through the modem (2.4 GHz, WPA2, Safari). Its stages, and the SM6375 values to use with them, are in [docs/research.md](docs/research.md). So are the display without the CPU copy (one VIG pipe with a scaler is enough on SM6375), audio over the ADSP, and sensors over FastRPC.
- Step 0021: TFTP blocks at most 1024 (the Pixel 3's finding; our modem's standing intents are 128 bytes), and the modem's GLINK intents logged.
- Step 0022: the WLFW handshake (`veuxwlan=1`), after ath10k and the Pixel 3, with SM6375's MSA region (0x86500000, 2 MiB, permissions fixed: not assigned) and the board data read from modem_a by board id.
- k103 (0021-0022) built; k102 is 0047 alone. Not booted.

## 13/12/2026 (k100-k101): the modem past the TFTP check; patches merged again

- **k100 (0045):** with /readwrite writes kept in RAM, the modem passed its TFTP server check (server_check.txt, 5 bytes), wrote mcfg.tmp and read its MCFG files (mbn_hw.dig, mbn_sw.dig, 544_0_d.mbn). A first read of each file is ended by the modem itself (error 9) once it has the size; it then asks again with rsize. A two-block read (544_0_d.mbn, seek 4096, rsize 8192, wsize 10) never ended: the modem acknowledges only a window's last block, and we sent one block per ACK. 65 s later its watchdog stopped it: "dog_hal_common.c:173:DOG detects stalled initialization". The phone stayed on. 0047 sends windows and serves up to 4 reads at once; not yet seen.
- GPU on k100: 20.0 frames a second in one minute (1201 frames), GPU wait 9-11 ms, still 48 MB of caches per submit.
- **k101 (0046):** booted at 05:11 with only `veuxmetal=1 metal_ws=1` (the test script's BA2 was not defined: no veuxsh, no debug log). The screen was turned off from the power key soon after, so no frame statistics. Stable for the night, modem off.
- The steps 0021-0047 went into the 20 component patches (same tree, checked by applying them to the base). The next test step is 0021 again.

## 13/12/2026 (k96-k99): 18 fps, the modem runs, GPU at 532 MHz

- **k96 (0040, 0041):** Bluetooth no longer waits 3 s per step (6 steps were 18 s), so SpringBoard's restart moved from 28 s to 13 s. The panel copy, split over four threads, went from 15 ms to 4.6 ms.
- **k97 (0042):** the caches of a buffer are made good once per GPU use instead of on every wait: 10.3 → 18.0 frames a second (1085 frames in a minute). The user: "slightly smoother".
- **k98 (0043):** the modem crashed because the rmtfs buffer was above 4 GiB (0x1_0795_0000) and the modem uses 32-bit addresses. With the buffer at 0xc6000000 it read its EFS from RAM and ran for 5 minutes without a crash. It published 52 QMI services and opened its data channels (DS, DATA1-4, DATA11). Wi-Fi's service (WLFW) did not appear. The modem wrote /readwrite/server_check.txt 27 times over TFTP; each write was refused (0045 keeps them in RAM).
- **k99 (0044):** GPU clock at 532 MHz (the perf counter shows 585 MHz), no hang, modem and Metal together. GPU wait 11.5 ms per frame (k97: 13-19 ms), 13.2-16.9 fps depending on the minute: the clock is not the limit. 48 MB of caches are still cleaned per submit (0046 skips unchanged surfaces).

## 13/12/2026 (k93-k95): the artifacts gone, backboardd's crash found, where boot time goes

- xnu 0036 named the image of the first backboardd's crash (every boot with Metal since k87): ArcturusEngine itself
  (UUID 4C4C442E-..., our build), at bootTick, the boot progress bar: it kept a pointer to the first Metal device's
  Transport, CoreAnimation closed that device, and the next shader compile called into freed memory. a619.patch now
  clears it when the device is closed. k94 with the new bundle: no backboardd crash, no second SpringBoard restart.
- Frame timing (`metal_fps=1`, k93): the GPU drew a frame in about 8 ms and was busy 25% of the time; the gaps were
  in the display. Its CPU copy to the panel (16 ms) ran inside the vsync timer every second tick, and SwapWait (0032)
  held CoreAnimation until the copy: about 10 frames a second. 0038 moved the copy to its own thread, at each swap:
  k94, the user saw more artifacts. A swap comes when CoreAnimation has handed the frame to the GPU, not when it is
  drawn, and the copy now came first. 0039 waits for every GPU submission made so far before the copy: k95, it
  waited 589 times of 614 in the first minute (15.6 ms on average) and the user saw the artifacts gone. 10.2 frames
  a second; 0041 shares the copy (15 ms on one core) among four threads (not yet seen).
- Boot time, timed from the PC on k95: the bootloader takes about 1 s (the first SpringBoard at 7.6 s of kernel
  time). The Bluetooth bring-up waited 3 s after each of its 6 steps (a debugging aid), so the address, and the
  SpringBoard restart it brings, came at 28 s, and SpringBoard started over. 0040 drops the waits (`veuxbtstep=1`
  keeps them). Arcturus's shader cache is kept across boots in /var/tmp (148 stages found at start): not the cause.
- Modem: k93 (0035) read modemst1 and modemst2 (8 MiB each) into RAM before the start; the modem was authenticated
  and started, then the phone went to crash dump. No line after the start reached the PC or the disk log (written
  every second), so where it stopped is not known; with blank EFS (k91) everything up to the crash took 9 ms.
  Next: the modem without Metal and with `veuxmsslow=1`.
- Settings crashed once on k95 (a call through a null pointer in the shared cache); not looked into yet.
- Root build: `ARCTURUS=1` (default) installs ArcturusEngine.bundle; not yet tried on a whole root build.

## 13/12/2026 (k92): iOS usable on the GPU; the modem's EFS

- k92 (xnu 0031-0034) with `veuxmetal=1 metal_ws=1`, no modem: the user's video shows the lock screen, unlock by
  swipe, Control Center, the Home Screen, Settings opened and scrolled, all drawn by the Adreno 619 through Arcturus.
  The first backboardd crashed early as on every boot (signal 11, in an image outside the shared cache at the same
  offsets as k91's) and the kernel restarted SpringBoard with it (0031): the edge gestures worked from then on.
  SwapWait (0032) is called with the swap id first; it now waits for the panel copy. No Arcturus refusal and no GPU
  address shortage in the log (0033). Still seen: some frames partly black (lock screen to Home) and doubled
  images while scrolling (the camera or the screen: not known). CoreAnimation swapped 348 frames in the first
  minute (5.8 a second, idle included), each panel copy 16 ms: the limit is before the panel; `metal_fps=1` next.
  Boot is longer: two SpringBoard restarts (Bluetooth's, then backboardd's crash). 0036 names the crashing image.
- The power-off menu does not open with the buttons, on Metal or in software (it does from Settings); Volume up +
  Power reaches iOS as two key presses and releases (0xe9, 0x30). After it the apps froze. Not known yet; Volume
  down + Power (no screenshot chord) is the next try.
- Modem: k91 with `veuxmsslow=1`: with both EFS copies blank the modem read one sector of each, asked nothing more
  and took the SoC to crash dump. With the user's permission the kernel now gives it the phone's own modemst1/2,
  read-only, in RAM (0034). k92: reading them at the modem's OPEN took too long (the modem sent OPEN again, then
  crash dump); 0035 reads them before the modem starts.
- CI: xnu-arm takes 6-9 minutes; a patch is pushed only when the awaited build started under 3 minutes ago.
  xnu-intel-cache's running build is never cancelled; GitHub keeps only the newest queued one of its group.

## 13/12/2026 (k88-k91): modem past the SIM tag; Metal's edge gestures

- Modem. k88 (0025): the single-SIM tag (2) accepted; the modem then stopped on its first EFS read, which we refused:
  the iovec's phys_offset is a physical address (0026). k89: both EFS reads (modem_fs1, fs2, blank, in RAM) answered;
  within a second the whole SoC went to Qualcomm's crash dump mode (USB 05c6:900e), and every boot with the modem
  did the same (a boot loop until fastboot). The disk log (slot A recovery) stops after the two reads: the lines
  after never reached the disk. 0029 (`veuxmsslow=1`) slows our replies so the next try shows the last request.
- Display UUIDs (0027, 0028): with an IOMFBUUID on the display (and displayUUID on the touch service) iOS got no
  touch at all, on Metal and in software (k89, k90). Off by default since 0030. `userland/veuxdisp`: CoreAnimation and
  backboardd see the same display in both modes (1125x2436, scale 3, "primary", no UUID).
- Edge gestures on Metal. k91's log: the first backboardd crashed early ("Data/Stack execution not permitted", as
  backboardd[57] did on k87) and launchd started a new one, but SpringBoard stayed. Later that backboardd aborted on a
  render pipeline Arcturus refused (no variant for CoreAnimation's Tc4bA2S1Xhfc_Idst), SpringBoard went with it, and
  after that the gestures worked (the user). SpringBoard's system-gesture touch streams belong to the backboardd it
  met at start: 0031 restarts SpringBoard whenever backboardd ends on a signal. Both backboardd crashes are still open.

## 13/12/2026 (k87): iOS's interface drawn by the GPU

- k87 (0024: 'b3a8' surfaces made BGRA) with `veuxmetal=1 metal_ws=1`: backboardd draws through Metal on the Adreno
  619, CoreAnimation's command buffers committed (256 in the first minutes), no GPU fault or stall. The screen shows
  the interface (the user). Shown: 4.7 frames a second; the framebuffer's copy to the panel 15 ms a frame on average,
  as in software. Sampled, backboardd's threads wait (the plug-in's completion poll, its idle worker, the haptics
  group wait seen before).
- The user: it does not feel slow, and taps work, but the system gestures from the screen's edges do not: no unlock
  (swipe up), no Control Center (swipe down). In software they work. With Metal, backboardd builds the iPhone's own
  display (IOMFB path) instead of software's short one; what differs for the edge gestures is not known yet. Nothing
  about it in backboardd's or SpringBoard's output.

## 13/12/2026 (k86): why the modem stops: the single-SIM tag

- k86 (0021-0023): everything started with the short boot-args (GPU, 2208 MHz, Bluetooth 4.5 s, USB, vibration);
  touch works at once (the user). 0022 read the modem's crash reason from SMEM 421. At ready it held the previous
  run's "SFR Init: wdog or kernel error suspected."; then, right after our answer to rmtfs request 0x7, the
  slave-kernel bits went 0x6 -> 0x107 (fatal) with: "rmts_api.c:1579:get single sim tag on RMTS succeeded but single
  sim tag invalid".
- Request 0x7 is Xiaomi's, not Linux's: the phone's vendor rmt_storage (EvolutionX vendor image, read locally, not
  kept) has rmt_storage_odm_get_single_sim_tag_cb. Its response: result plus an optional byte single_sim_tag (valid
  flag set), 1 when the property ro.miui.singlesim starts with "1", else 2 (also its initial value); on failure
  result 1, error 3. xnu 0025 answers 2 in TLV 0x10 (`veuxsimtag=N` to try another).

## 13/12/2026 (k85): backboardd on Metal swaps 'b3a8' surfaces and draws nothing

- k85 (0021) with `veuxmetal=1 metal_ws=1` and, for backboardd only, CA_ALWAYS_RENDER, CA_DISABLE_DISPLAY_IDLE and
  CA_PRINT_FRAME_INFO in its launchd job (the original launchd.plist kept on the phone as launchd.plist.veux-orig,
  and put back afterwards). Screen black (the user). backboardd opened the GPU (after 148 NotReady answers while the
  GPU started), made its 7 pipelines, committed no command buffer.
- Its IOKit calls against a software-rendered boot (k84m): in software CoreAnimation reads `ignore-IOMFB` and takes a
  short path; on Metal it walks the iPhone's display path (dozens of AppleCLCD properties), makes the screen's two
  surfaces as 'b3a8' (1125x2436, XR colour with an alpha plane, bpr 4544) and swaps them at 19.4 a second. Neither
  the framebuffer nor the plug-in works in that format; HakiOS's MiniIOSurface makes 'b3a8' one plane of BGRA, and
  the ten-bit 'w30r'/'l10r' BGRA. xnu 0024 does the same.

## 13/12/2026: the root build without the test tools and two workarounds

tools/build-ios-root.sh and veux-root-tweaks.py (and veux-root-update.sh) no longer have TORCH, GPUTEST and ARCTURUS
(the programs stay in userland/; put them on the phone with veuxsh when needed), bluetoothd's KeepAlive (Bluetooth
now comes early, xnu 0063) or BKNoWatchdogs (the CPUs run at full speed since veuxcpufreq). Not yet tried on a root
built this way: if bluetoothd ends before the kernel's Bluetooth service exists, launchd starts it again only on
demand. The generic scripts (minimal-build-ios-root.sh, generic-root-tweaks.py) are unchanged.

## 13/12/2026 (k84): CoreAnimation draws through Metal on the GPU

- veuxca (userland/veuxca), run as /private/var/veux/veuxm with `veuxmetal=1 metal_procs=veuxm`: a CARenderer on a
  256x256 BGRA Metal texture drew a red layer, a green 64x64 square and a blue rounded square (radius 24) in one
  command buffer ("com.apple.coreanimation.command-buffer"), with CoreAnimation's own shaders from
  QuartzCore.framework/default.pipelinelib (451 variants, 986 pipelines) compiled by ArcturusEngine. Pixels: red
  52676, green 4096 (exact), blue 8676, other 88 (edges); the corner of the rounded square stays red: "the picture
  is right".
- So the renderer works off screen. backboardd on Metal (k79) committed nothing: the window server never asked
  for a frame. Next: what its render loop waits for (display link / vsync from IOMobileFramebuffer, or the swap).
- k84: Bluetooth's download 4.5 s as on k83; the controller still came after SpringBoard, so SpringBoard was
  restarted once (0063's fallback). The live log starts after the early lines, so the supplies' timing is in the
  disk log only.
- The modem as on k76-k83: rmtfs open of modem_fs1/fs2, ALLOC_BUFF, request 0x7 answered, then silence. 0022
  (pushed) watches its SMP2P bits after ready and logs SMEM 421's crash reason.

## 13/12/2026: the patches regrouped, one per component (0001-0020)

The 63 patches are now 20, one per component; every changed file belongs to one patch, which holds all its changes.
Applied from scratch on the staged base they give the same tree as 0001-0063 (a5629798), the source of k84. The
stage scripts follow their patches (0004 BearSSL, 0005 libpthread, 0006 HFS). The notes below keep the old
numbers; `xnu/patches/README.md` lists them in brackets for each component.

## 13/12/2026 (k83): Bluetooth's download in 4.4 s; its address at boot

- 0060: the UART went to 460800 baud (EDL_SET_BAUDRATE code 7, divider 1) and the ROM patch went in 2901 ms; patch
  and NVM 4447 ms in all. After the NVM the chip answered no HCI_Reset at 460800: it had gone back to 115200, as the
  NVM's UART tag says (bt_nvm_fix); the host followed and HCI_Reset answered. The firmware runs as before.
- 0059: the NVM's address (tag 2) and the controller's: "the same". Published at boot, so neither MobileGestaltHelper
  nor SpringBoard was restarted (0 and 0).

## 13/12/2026: charging slowly; the USB network after a replug

- The user: a 120 W charger gives about 2% in half an hour. On the PC the charger reads `input 4900 mV (type 1),
  limit 500 mA, charge 100-200 mA`: the bq25890 limits the input by what it finds on D+/D-, and the phone with its
  screen on draws about that. With the 120 W charger the type was not read (below). 0061 raises the limit to 2 A
  for every type but a computer's port.
- After the user unplugged the PC's cable and plugged it back (twice), the phone enumerated again (1209:0001) but
  the USB network did not work: the PC's interface counted thousands of receive errors and no packet. A bug of the
  phone's USB device side on a reconnect; not looked at yet.

## 12/12/2026 (k79–k81): Bluetooth headphones play; the Bluetooth address at boot

- The user, k79: Bluetooth headphones connected and played audio (Settings' ringtones), with 0055 (Skywalk
  privileges by entitlement); no bluetoothd crash reported.
- The Control Center toggle stayed dimmed on k79 until SpringBoard was restarted: SpringBoard asks MobileGestalt at
  line 244 of the log, the controller runs at line 1355 (its patch, 56 KB in 231 segments over the UART at 115200,
  and the NVM). 0058 restarts SpringBoard once; 0059 chooses the address in veux_bt_init, before launchd (the NVM's
  tag 2, else a random static one given to the controller later), so the restarts only happen if it changes.
- The touch did not answer at first on the boot after the Metal runs (user); the kernel logged touches from early
  in that boot (line 1200), so the delay was above the driver: not found.

## 12/12/2026 (k79): Metal on the Adreno 619: a GPU blit through MTLCreateSystemDefaultDevice

- Kernel 0057 publishes IOAcceleratorES under HakiosGPU; with boot-arg veuxmetal=1 it names Arcturus's plug-in.
  Metal (iOS 16.7) then opens /System/Library/Extensions/ArcturusEngine.bundle in every process that asks for a
  device (seen in SpringBoard's log), and the plug-in gives a device only to the processes metal_procs= names.
  The root is HFS, mounted read-write: the bundle was put there with `veuxsh put`, without flashing.
- veuxmtl, as `veuxm` (metal_procs=veuxm): device "Adreno 642L (Arcturus Engine 2.0, chip 0x6010900)" (the name is
  now the 619's), a 64 KiB shared buffer, a command queue, a blit fill of 0xAB: command buffer status 4
  (completed), 65536 of 65536 bytes right. SpringBoard, not named, got no device and went on as before.
- Shaders: build.sh now cross-builds Mesa 25.0.7's compiler (Arcturus's tools/mk-mesa.sh, arm64, through an
  xnu-clang wrapper) and links it into the plug-in and the probe. On the phone the probe compiles 10 of 11 fixture
  kernels to the same words as the host; tex_fill.ll comes out different (96 words), not yet looked at. A kernel
  compiled on the phone runs right (1024 of 1024).
- iOS 16.7's QuartzCore default.metallib (taken from the phone), compiled on the PC by Arcturus's sweep: vertex 39 of
  39, fragment 95 of 95, kernel 3 of 7 (the 4 others are tile shaders, which CoreAnimation asks only of a GPU with
  tile support).
- backboardd on Metal (boot-args veuxmetal=1 metal_ws=1, k79): backboardd starts before the GPU is open to programs
  (stages 11 and 12), gets EIO for its submission queue and ends on signal 11; launchd restarts it, 7 times. The one
  started after the GPU was open (pid 275) took the device, read QuartzCore's default.pipelinelib (451 variants,
  986 pipelines), compiled its pipelines and stayed up (minutes; ps). The GPU's ring went from 27 (the kernel's
  own tests) to 0x83 and then stood still while nothing on the screen changed. Whether the screen is right was not
  seen (nobody at the phone). To do: backboardd should not be given the device before the GPU is open (wait,
  or no device), and a look at the screen.
- The plug-in now makes the window server wait (up to 180 s) for the GPU to be open (chip id not 0) instead of
  failing its queue (a619.patch). Second boot with metal_ws=1: one backboardd exit at the start (pid 57, signal 11),
  then backboardd 241 took the device and stayed up. The user, at the phone: nothing shows on the screen. Ring at
  0x83 and still. So CoreAnimation's frames, drawn through the plug-in, do not reach the panel: to find out where
  (the framebuffer's IOSurface as a texture, the swap, or no frame drawn at all). Back on the normal boot-args.
- Why nothing shows (k79, metal_ws=1; the plug-in logs its commits and its load address, a619.patch): backboardd
  makes 7 render pipelines (CoreAnimation's fixed_vert_lph_gen + fixed_frag_lph_cpf, one per pixel format) and then
  commits no command buffer at all. Its threads, sampled (veuxsample's default includes backboardd; symbols from the
  20H392 shared cache with `ipsw dyld a2s`): CA::Render::Server::server_thread and CA::WindowServer::IOMFBServer
  wait idle, the plug-in's fence waiter waits idle, one dispatch block of BKButtonHapticsController waits on a group
  forever (backboardd at 0x100018a58; not drawing). So CoreAnimation is not blocked in the plug-in: it is not asked
  to draw, or chose not to.
  The user pressed the power button and touched the screen: still no commit, ring still at 0x83, no crash. Next:
  CoreAnimation's own code (QuartzCore, 20H392) for what decides whether the Metal renderer draws a display.
- Boot-args are cut at about 620 characters: with all of bootargs.sh, `metal_procs=veuxmtl` arrived as `veuxm`. For
  Metal runs, the Bluetooth trace boot-args (bt_trace, veuxsample, veuxiolog, veuxexitbt) were left out.

## 12/12/2026 (k74–k77): GPU probe clean; the modem uses rmtfs; Bluetooth pairs

- GPU probe on k77: no failures. ycbcr 4096 of 4096: the surface request gave a planar surface's own bytes per row
  (256 for a 64x64 '420f'), not its first plane's (64); found by filling the luma with its coordinates (0053).
  Bicubic is refused by name on the 619 (no cubic filter before the A650), and a depth test with no depth
  attachment is not run, as in Metal: the probe checks both (a619.patch). Probes must be built with the 619's
  fixtures (build.sh's default): the A635's chain shaders hang the GPU until a reboot.
- Bluetooth (user, k75): pairs with a phone and with headphones, and the Control Center toggle works after a
  SpringBoard restart: SpringBoard, like MobileGestaltHelper, asks before the address is published (87 s) and keeps
  the answer; to fix: the address earlier, or a restart from the kernel. With headphones bluetoothd crashed in
  os_channel_get_fd(NULL) ("Configuring A2DP audio device"): Skywalk privilege 12000 refused by our Sandbox
  stand-in; 0055 grants Skywalk privileges by entitlement. Not yet tried with headphones.
- A Skywalk test run as root from veuxsh panicked k75 (nexus.c assertion: a controller with the kernel's
  credential). Run such tests as mobile.
- Modem: allocating the rmtfs buffer in the GLINK poll stopped that thread for good (k75). Made before the modem
  starts (0052), the modem opens /boot/modem_fs1 and modem_fs2 (blank, RAM only) and takes the buffer, then sends
  request 0x7 and stops, refused (k76), unanswered (k77) or answered success with no data (k78, 0056): it
  asks for nothing more (no reads, no locator, no TFTP). Next: what 0x7 expects (a reply TLV?), from a modem firmware
  disassembly or a log of Linux's rmtfs on an SM6375.

## 12/12/2026 (k73): why MobileGestalt said no Bluetooth; services for the modem

- MobileGestalt's `bluetooth` (key XSLlJd/8sMyXO0qtvvUTBQ) is "an address of at least 6 bytes, not all zero", read
  from IODeviceTree /chosen mac-address-bluetooth0, then a bluetooth node, then syscfg BMac. With 0049 the kernel puts
  the controller's address there (seen: 6 bytes, not all zero; the bytes are never printed). Calling MobileGestalt's
  own function gave 1, as root and as mobile, yet MGGetBoolAnswer still said 0: the key goes to MobileGestaltHelper
  (MGSCopyAnswerFromServer), which had answered at boot, before the address existed, and keeps its answer. After a
  SIGKILL of the helper (launchd starts it again), `bluetooth = 1`, and CoreBluetooth's state went from unsupported
  (2) to unauthorized (3). BluetoothManager still says available 0. 0051 makes the kernel restart the helper.
- The modem on k73 (0048: servreg locator and TFTP offered): our NEW_SERVER packets were sent; the modem's receive
  buffers are 128 bytes each. It asked for nothing. A modem without rmtfs waits for its EFS, so 0050 adds rmtfs
  with a blank EFS in RAM only (no partition read or written), and a 3 MiB buffer given to the modem through SCM
  MP_ASSIGN.

## 12/12/2026 (k71): the modem runs; IOSurface planes; Bluetooth's MobileGestalt answer

- Modem (veuxmodem=1, the code of 0023/0025, first time on the phone): firmware read from modem_a (FAT16, 36
  segments, 88 MB into 0x8b800000), TrustZone init image, mem setup, auth and reset all rc 0. SMP2P ready at once;
  GLINK VERSION 1 (features 0x7, agreed 0x1); the modem opens glink_ssr, IPCRTR and SSM_RTR_MODEM_APPS; QRTR v1
  HELLO from node 0; services 0x42 (servreg-notif) instance 0xb401 and 0x2b (ssctl) instance 0x1202. Nothing more in
  a minute, no lookups or data to us: on Linux the modem is served by pd-mapper (servreg locator), tqftpserv
  (wlanmdsp.mbn) and rmtfs; WLFW (0x45, Wi-Fi) needs at least the first two.
- Probe on k71 (0047): 254 ok, 3 FAIL. ycbcr now wraps the two-plane surface; its sampling reads 1792 of 4096
  pixels right (pixel 0 right).
- Bluetooth: MobileGestalt answers `bluetooth = 0` (`bluetooth-le = 1`), with no MobileGestalt cache on the phone.
  The iPhone X's arm-io/uart1/bluetooth node (device_type "bluetooth") added to the ADT (mkadt.py) does not change
  it. bluetoothd's threads, sampled, all wait idle (run loop, kevent, condition waits).

## 12/12/2026 (k70): IOSurface drawn by the GPU; Bluetooth on at boot, not yet usable

- Probe on k70: 252 ok. IOSurface (0046): a BGRA8 texture over an IOSurface, cleared and drawn by the GPU, read back
  through IOSurfaceLock: 4096 of 4096 pixels right. ycbcr failed: every plane's bytes per row read 0, because
  IOSurface.framework reads it at +0x10 of the plane record and VeuxSurface wrote +0x08 (0047).
- The whole test loop ran alone: `veuxsh reboot fastboot` from iOS, flash, boot (tools-local cycle.sh).
- Bluetooth at boot with veuxbluetool: bluetoothd's HCI setup completes normally (HCI_Reset, versions, features, LE
  host support on, local name "iPhone", EIR, scan settings), and it logs state On. But clients get nothing:
  CoreBluetooth answers "unsupported" (state 2) and BluetoothManager (the Settings toggle's framework) "available 0",
  with or without Bluetooth entitlements, and bluetoothd logs nothing for them, though its mach services resolve.
  Next: sample bluetoothd's threads (veuxsample=bluetoothd).

## 12/12/2026 (k69): bluetoothd opens the controller: state On

- BlueTool (launchd's com.apple.BlueTool, asked by bluetoothd over XPC to run its "boot"/"init" scripts) exited 1
  every time: Apple's scripts are for Broadcom/Apple chips. bluetoothd then never opened the transport.
- userland/veuxbluetool stands in for it (installed as /usr/sbin/BlueTool through veuxsh; the root build now does it,
  BLUETOOL=1): every script answered "result 0". After restarting bluetoothd: it connects
  com.apple.uart.sk.bluetooth, logs "Update Dynamic Store with state On value 1", and the kernel counts 90 packets to
  the controller and 97, then 128 (rising ~5 a second) from it. The screen (Settings, Control Center) not yet seen.

## 12/12/2026 (k69): GMEM works: 248 probe checks pass, no hang

- The first hang (framebuffer fetch in GMEM) was the fetch's texture descriptor pointing at GMEM address 0, which
  is right for the A650 family only; Linux's MSM_PARAM_GMEM_BASE is 0x100000 for the other a6xx, the 619 among them.
  a619.patch reads GMEM there.
- Probe on k69 with that: 248 ok, 7 FAIL, no hang. GMEM passes: framebuffer fetch (raster order and barrier), 26-tile
  passes of 1125x2436 (blending, fetch, clears in BGRA8 and RGBA16Float), hardware binning (VSC), GMEM 1.63x faster
  than sysmem for 8 blended full-screen draws. Two 26-tile checks expected the A635's 24 tiles (pixels identical to
  sysmem): the expectation is now 26.
- Left: bicubic (A650+), a depth test without a depth attachment accepted (Arcturus), and the three IOSurface checks
  (our driver had no request 0x7e: patch 0046).

## 12/12/2026 (k69): reboot into fastboot from iOS works

- The vendor DT's active PON is the PM6125's (SID 0, 0x800, qcom,system-reset); the PMK8350's are disabled, which is
  why k63/k64 (SDAM 0x7148 only) came back to iOS. 0045 also writes the PM6125's SOFT_RB_SPARE 0x88f.
- `tools/veuxsh.py reboot fastboot` on k69: 0x88f 0 -> 0x4 (reads 0x4), and `fastboot devices` saw the phone 3 s later.

## 12/12/2026 (k68): Arcturus's hardware probe: compute, textures and draws on the A619

- tools/probe.cpp built for the phone (build.sh: out/veux-arcturus-probe). With upstream's fixtures (compiled by ir3
  for the A635) the first long program, chain160_air, hung the GPU and every later test failed after it.
- The fixtures compiled again for chip 0x06010900 (Mesa 25.0.7 host build, tools/mk-mesa-host.sh; needs meson and
  libdrm-devel). llvm-as 23 writes two things the AIR reader refused: module record 20 (GUIDLIST) and splat vector
  constants as one INTEGER/FLOAT record of the vector's type; a619.patch now reads both.
- With all 75 fixtures for the 619: 164 checks pass before the first hang. Compute: programs of 103-500 units with
  64 preloaded, private and threadgroup memory, pointer phis, indirect dispatch, up to 262144 words. Textures:
  tex_fill (R32Uint, RGBA32Uint, RGBA16Float), tex_copy through isaml, samplers. Draws: tri_flat (one, the pair,
  half viewport), tri_cflat, tri_color, tri_attr in three vertex formats, clears in 7 formats, 6 blend modes and a
  write mask, tri_tex (2D, ASTC LDR and HDR, 3D, 2D array, cube, cube array, 1D array, 1D), depth Less + write.
- Failed without a hang: bicubic (Linux sets the bicubic weights only from the A650 on), and "a depth test with no
  depth attachment" accepted (Arcturus's own check).
- First hang: framebuffer fetch in GMEM (tiled rendering). Everything after it failed with the GPU hung.

## 12/12/2026 (k68): the first shader writes memory

- k68 = the merged series (0037-0044), built by CI. SP/TP powered at boot.
- Without the zap shader fill_id still wrote nothing. Where the stores go:
  - GPU SMMU (0059, gpureg 0x20016/0x20018): FSR 0x400 from boot, unchanged, FAR 0. No fault.
  - GBIF AXI beats (GBIF_PERF_CNT_SEL 0x3cc2 = 46|47<<8|34<<16|35<<24, enable 0x3cc0 = 0xf, counters
    0x3cc4-0x3cc7): end_only + fill_id only, 6 write beats (the fences); the full test with its copies,
    2.67 million. The 1024 stores never leave the GPU.
  - Not the cause (each tried, no change): fd6_emit_restore's static state before the dispatch; 64-bit address
    mode written for SP/TPL1/HLSQ/VFD/VPC from the command stream; the IBO descriptors inside the packet;
    one workgroup, with and without the workgroup id. The descriptor matches turnip's for chips without
    16-bit storage.
  - RBBM_SECVID_TRUST_CNTL (0xf400) read 1: the GPU was still in secure mode (the kernel's write of 0 is ignored).
- k68 with `veuxzap=1` and `mkpayload.py --zapfw a615_zap.mdt`: PAS init/mem setup/auth all rc 0, then
  "after CP_SET_SECURE_MODE 0: rptr=19 secvid_trust=0 hw_fault=0 rbbm_status=0x1", "open to programs: yes".
  On k64 the same step stalled the CP: the zap is a shader and SP/TP were off then.
- Arcturus, all builds (with and without the waitForMe tail): 0 failed. fill_id, 16 groups of 64: 1024 of 1024
  words right. RBBM_STATUS 0x1 after. The waitForMe workaround is out of a619.patch (CP_WAIT_FOR_IDLE ends now);
  the clean build from the repo passes the same way.
- The GPU needs both: SP/TP power (0058) before the zap, then the zap to leave secure mode.

## 11/12/2026 (late night): patches 0037-0059 merged into 0037-0044

The 23 step patches are now 8 component patches; the README table lists each with its old numbers in brackets
(the notes below keep the old numbers). Applied in order on the same base they give the same tree as the steps.
0037 Bluetooth to iOS (0037, 0044), 0038 display fit (0038, 0039), 0039 diagnostics (0041, 0048), 0040 GPU for
programs (0040, 0042, 0045, 0046, 0050, 0053, 0055, 0057, 0058, 0059), 0041 USB device (0043, 0047), 0042 keychain
key wrap (0049), 0043 sensor lookups (0051), 0044 reboot with a reason (0052, 0054, 0056). k67 (0059, the SMMU
window) is built but not yet flashed.

## 11/12/2026 (night, k66): the shader runs; its stores do not land

- 0058 seen: the kernel powers SP/TP at boot (control 0x778001 -> 0x778000), RBBM_STATUS 0x1, end_only completes.
  fill_id still writes 0 of 1024 words with the buffers at 1 GiB: the 4 GiB range was not the cause.
- UCHE perf counters (UCHE_PERFCTR_UCHE_SEL 0xe1c.., counters RBBM_PERFCTR_UCHE 0x476..) across the run:
  WRITE_REQUESTS_SP +0x400 (exactly 1024, one per invocation), READ_REQUESTS_HLSQ +0x14. The program runs and
  stores; the stores reach UCHE but not the buffer.
- gpucc gx_gmu_clk (CBCR 0x1064) was off (0x80000000); turned on by hand, nothing changed for fill_id.
- The SP registers (0xae01) are not readable over AHB at all (Linux reads SP/TP/HLSQ through the crash dumper),
  so the freeze there says nothing about power.

## 11/12/2026 (night, k65): the shader blocks were off

- Through the GMU wrapper (0x0596a000), GMU_GX_SPTPRAC_POWER_CONTROL read 0x778001: Linux's a6xx_sptprac_disable
  value. Written to 0x778000 by hand (veuxsh gpuregw 0x10081): RBBM_STATUS 0xc00001 -> 0x00000001, the first time the
  GPU reads idle. Then Arcturus: copies, fills, 40 in flight, 16 MB at 479 MB/s, and its first compute dispatch
  (end_only) completes; with its original tail (CP_WAIT_FOR_IDLE) too, no hang. fill_id (16 groups of 64) completes
  but writes none of its 1024 words.
- HLSQ_ADDR_MODE_CNTL reads 1 with SP/TP on (it stalled the CPU with them off). SP_ADDR_MODE_CNTL (0xae01) still
  stalls the CPU, as does the wrapper's word 0x10d0 (Linux's SPTPRAC status). Each stall cost a forced restart.
- Linux gives chip 0x06010900 ADRENO_QUIRK_4GB_VA: GPU addresses below 4 GiB. The programs' range was at 256 GiB;
  0058 moves it to 1 GiB and powers SP/TP at init.

## 11/12/2026 (night, k64): Arcturus runs its copies and fills; shaders stop at HLSQ

- With its command buffers ending in CP_WAIT_FOR_ME instead of the idle (veuxarcturus, 558fbdb), HakiOS's Arcturus
  passes every command-processor test on the A619: CP_MEMCPY of 500000 bytes, fills of 4 B to 1 MB, 40 command
  buffers in flight in order, 16 MB copied at 443-468 MB/s (k64, run by hand through veuxsh).
- The first compute dispatch (end_only) does not complete, with or without its idle waits (an experimental build
  with them replaced stopped at the CP_WAIT_FOR_ME after CP_EXEC_CS). RBBM_STATUS then reads 0xe01005: HLSQ_BUSY and
  PC_DCALL_BUSY on, RBBM_STATUS1 0x10000000, STATUS3 0x500000. The same value as the CACHE_FLUSH_TS fence that never
  came back on 10/12: the shader side does not start.
- Idle: RBBM_STATUS 0xc00001 with nothing running, STATUS1/2 0, STATUS3 0x100000, RBBM_SECVID_TRUST_CNTL 1 (secure
  mode). With veuxzap=1 the zap shader loads (TrustZone: init image, mem setup, auth and reset all 0), and
  CP_SET_SECURE_MODE 0 stalls the command processor on that packet (SQE at 0x34). The vendor DT gives the GPU two
  SMMU streams, SID 0 (gfx3d_user) and SID 2 (gfx3d_secure); only SID 0 is set up here.
- reboot fastboot: neither the cold nor the warm PSCI reset (0056) with the reason in IMEM and the PMIC reached
  fastboot.

## 11/12/2026 (night, k61-k63): veuxsh on the phone; Arcturus's hang is CP_WAIT_FOR_IDLE

- New root (VEUXSH=1): `tools/veuxsh.py` reaches the phone over USB (ps, put, run, spawn, dmesg, reboot). Programs
  are replaced in place without rebuilding the root: the system partition is writable.
- Bluetooth: securityd's key wraps succeed (0049); bluetoothd stays up instead of crashing every few seconds.
- GPU: the kernel's CP_MEMCPY works at every size, physical and through the tables (0050, 0053). veuxhkcopy
  (userland/veuxhkcopy, through HakiosGPU like Arcturus) copies 125000 words in 4 packets correctly. The same 16-word
  copy followed by CP_WAIT_MEM_WRITES + CP_WAIT_FOR_IDLE, the two words Arcturus's queue ends every command buffer
  with, never completes, while the copy itself has landed. The GPU does not go idle: RBBM_STATUS reads 0xc00001
  (GPU_BUSY_IGN_AHB, GPU_BUSY_IGN_AHB_CP) with nothing running. 0055 lets veuxsh read and write registers live.
- Clocks: CLOCK_MONOTONIC was 5.3 s behind mach_continuous_time (128.4 s vs 133.8 s). HakiosGPU's deadlines are of
  mach_continuous_time (Arcturus uses it); veuxgputest and veuxhkcopy used CLOCK_MONOTONIC, so their waits ended at
  once. Fixed in both.
- reboot fastboot: the PMIC byte is written and reads back (0 -> 0x4), the IMEM word too, and a cold PSCI reset still
  comes back to iOS. 0056 tries the warm reset.
- Sensors: the ADSP's sensor framework lists only "suid": no accel, gyro, mag, prox, ambient_light, pressure,
  sensor_temperature, not even "registry". On Android the sensors daemon gives the ADSP its registry over FastRPC.

## 11/12/2026 (night, k57): USB works; GPU programs run; Bluetooth's real cause

- USB: with patch 0047 (UTMI clock as pipe clock, VBUS before endpoint 0) the PC enumerates the phone as
  `1209:0001` (CDC-ECM), ping 192.168.7.2 answers (~1 ms), and the live console log arrives on UDP 5140
  (`nc -ul 5140`). A normal boot from boot_b, no `fastboot boot`.
- GPU: the kernel's test with a command buffer behind the tables passes; veuxgputest's submissions finish through
  both services ("GPU wrote memory", "through its page tables"): patch 0045's cache cleaning was the fix. Arcturus's
  first submission (CP_MEMCPY 0x75 of 0x10000 and 0xe848 words, then CP_WAIT_MEM_WRITES and CP_WAIT_FOR_ME) still
  does not finish.
- Bluetooth: the exit backtrace (0048) leads to bluetoothd's fatal-error path with the context "LeSecurityManager
  hit a keychain problem." The log shows securityd's aks_wrap_key (AppleKeyStore selector 10) answered unsupported:
  no keychain item can be written. Patch 0049 adds wrap and unwrap (no SEP here: no real protection).

## 11/12/2026 (night, k55 with the new root): the programs' output, at last

- GPU: with the root's test programs writing to /dev/null, their lines are in the log. Arcturus opens HakiosGPU and
  reads the right chip (619, 0x6010900, 512 KiB GMEM); its first submission (CP_MEMCPY of 500000 bytes, command buffer
  at a translated GPU address) never finishes, and every later one (veuxgputest's, through both services) waits
  behind it. The kernel's own tests never had the CP fetch a command buffer through the tables: patch 0046 adds that
  test and logs the oldest stuck submission.
- USB: the HS PHY's registers were the same before and after patch 0043's sequence (the bootloader leaves it set up).
  What Linux does and we did not: `qcom,select-utmi-as-pipe-clk` (the UTMI clock as the USB 3 pipe clock) and the
  VBUS session before the controller starts: patch 0047.
- Bluetooth: the properties of 0044 are not read; bluetoothd still exits 1 after /product.

## 11/12/2026 (late night): k53: what bluetoothd reads, why the GPU stops

- Bluetooth: bluetoothd reads `local-mac-address` and `transport-encoding` from the service, then `product-id` and
  `boot-ios-diagnostics` from /product, and exits with status 1 (earlier runs, before the service: status 0). The
  iPhone X's own node (arm-io/uart1/bluetooth in the D22 device tree) has the same encoding (3) and speed (3000000),
  plus compatible, device_type, vendor-id, product-id, supported-profiles and coex, which ours lacked: patch 0044.
- GPU: the stuck submission was veuxgputest's CP_MEM_WRITE (`703d8003 ... c0ffee04`), fetched whole (IB1 rem 0), and
  the CP raised an opcode error. The kernel's own identical test works because it cleans the cache first; the
  program's words were still in the CPU's cache, and the GPU read old zeros. Patch 0045.
- USB: this bootloader refuses `fastboot boot` ("unknown command"); veux's HS PHY is a Synopsys femto (vendor device
  tree), not a QUSB2: patch 0043 powers it up. k54 tests it.

## 11/12/2026 (night): k52: bluetoothd finds the service and still leaves; USB needs its PHY

- Bluetooth (k52, `veuxiolog=bluetoothd`, `veuxnull=...,bluetoothd`): before the kernel registers the service,
  bluetoothd matches `marconi-bt` and `bluetooth` by name, finds none, prints "No bluetooth on this device" and exits.
  After it (from the first run 90 s into the boot), it finds `VeuxBluetooth`, reads its address, opens AppleKeyStore,
  reads `IODeviceTree:/product` and exits without a crash or a message; launchd starts it again, 20 times. It never
  opens `com.apple.uart.sk.bluetooth`. Settings has no Bluetooth row; the Control Center button is grey. Patch 0041
  logs exit statuses and the registry properties it reads, to find what it misses.
- GPU (k52): patch 0040 works: both kernel tests passed, then "open to programs". The first program submission
  (veuxgputest's CP_MEM_WRITE through VeuxGPU, submission 3) did not finish and every later one waited behind it. The
  programs' own output never reached the log (launchd sends it to /dev/console); the root tweak now sends it to
  /dev/null, which `veuxnull` keeps. Patch 0042 logs the stuck command buffer as the GPU sees it.
- USB (`veuxusb=2`): ue0 is up on the phone, the controller resets, then endpoint 0's first command times out; the
  ahb2phy clock is off and the QUSB2 PHY unread. abujcec's port enumerated with `fastboot boot`, where the bootloader
  leaves the PHY running; a normal boot from boot_b does not. Next: the same kernel with `fastboot boot`.

## 11/12/2026 (evening): k50 log: Bluetooth stops at iOS, the GPU stops at the first program

- k50 with the new root (bluetoothd KeepAlive true, GPU tests, Arcturus): the Bluetooth firmware runs, the service
  `bluetooth` and `com.apple.uart.sk.bluetooth` are registered, and nothing connects to them. Settings still shows no
  Bluetooth. The root does hold the KeepAlive change (read back from the image). The next boot runs with
  `veuxverbose=1` to show whether bluetoothd starts at all.
- GPU: the kernel's own first command buffer has not finished in k43, k49 and k50, while it did in k40-k45 otherwise.
  The difference is veuxgputest, which got onto the ring first. Patch 0040 keeps programs out until the kernel's test
  has passed. Arcturus now builds with the Adreno 619's tables (userland/veuxarcturus/a619.patch); not yet run.
- Display: k51 (patch 0039) fills the whole height and squeezes only the middle 1105 of 1125 columns. Not yet seen.

## 11/12/2026: iOS vibrates, Bluetooth firmware downloaded

Patches 0020-0078 regrouped into 0020-0036, one per component (the same kernel source, checked by applying the new
series from scratch). The old numbers are in brackets in xnu/patches/README.md; the numbers in the notes below are the
old ones. New patches start at 0037.

Seen on the phone (k40, root built with `AUDIO=1`): iOS's own haptics work. Every touch interaction vibrates
(felt; the log shows `VEUX VIB: play 1` to `play 100` and more). The path: the root's VeuxAudio plug-in
(`userland/veuxaudio`) offers iOS the "Actuator" output; iOS plays its haptic waveforms there; the plug-in writes
them to `/dev/veux-haptic` (xnu 0069), which drives the AW8624 in continuous mode while the samples are loud. The
device tree's `/product/haptics` node (closed-loop) tells iOS the phone has haptics. Felt weak and on every
interaction: the motor is an ERM-like coin, not a Taptic Engine, and the driver only switches it on and off.
Once a write was not acked (`play 5`); the next ones worked.

Bluetooth (k40, `veuxbtfw=1`): the firmware from the phone's `bluetooth_a` partition was sent (ROM patch 231
segments, configuration 6) and the chip answered HCI_Reset with status 0. The version read took a late event as
its answer (fixed in 0071, k41).

### Bluetooth, sensors, audio: what k41 and the Android files show (research, 11/12/2026)

- Bluetooth (k41, 0071): after the firmware download the chip answers Read_Local_Version: HCI version 8
  (Bluetooth 4.2), manufacturer 29 (Qualcomm), subversion 0x2be. The controller runs. Next: hand it to iOS
  (bluetoothd), not started.
- Sensors (k41): the ADSP's sensor service (QMI 0x190) answers the "accel" lookup with result 0 but an empty list:
  no sensor is registered. Android's vendor image starts `sscrpcd sensorspd` (vendor.sensors.sscrpcd.rc): a daemon
  that attaches over FastRPC (the ADSP's `fastrpcglink-apps-dsp` channel, open here already) to the ADSP's sensor
  process and serves it the sensor registry and configuration from `/mnt/vendor/persist/sensors` and
  `/vendor/etc/sensors`. So the likely missing piece is that FastRPC attach plus the file service; not proven.
- Audio: the speakers are a pair of Awinic AW88261 amplifiers (0x34, 0x35) or, on other units, FourSemi FS19xx
  (0x36, 0x37), on the I2C bus of qupv3_se10 (gpio25 SDA, gpio26 SCL); the mixer paths (`sku_holi`) feed them from the
  ADSP's secondary MI2S port, through the ADSP's audio service (its `apr_audio_svc` channel opens here already).
  Step 1 (0072, `veuxspk=1`): which chips answer, read only. Seen on the phone (k45, after two wrong tries on
  GPIO 25/26, another node's pins): the bus is GPIO 4/5, the charger's, and **two AW88261** answer at 0x34 and
  0x35 (chip id 0x2113), with the charger (0x6a) and two chips not yet named (0x4e, 0x66). k45 also registers
  the HakiosGPU service (0074/0076); a program has not used it yet (needs a root with `GPUTEST=1`). HakiOS's legacy redwood port drives the same AW88261
  the same way (MI2S from the ADSP); a reference for the next steps.
- GPU: next is a service programs can draw with: Linux msm DRM requests as IOKit user client selectors over
  veux_gpu.c's map, submit and wait (the HakiosGPU design), then Mesa freedreno for the A619.

## 10/12/2026: vibration felt, Bluetooth answers, GPU page tables

Seen on the phone (k37): the AW8624 motor buzzes at boot (`veuxvib=1`) and the Bluetooth chip powers on and
answers its version request (`veuxrpmbt=1`). The GPU's page tables turn on without freezing (`veuxgpummu=1`) but
the GPU could not yet fetch through them. k38 (0068, TCR2.SEP 7): the GPU now runs through its page tables. The
CP starts, the ring's command buffer writes memory, and a write to an address that only the tables know lands in
its page: "mmu test: map ok, submission 2 done, word at gpu 0x4000005040 (pa 0x155e9d040) = 0xc0ffee05
(TRANSLATED)", no fault (FSR 0x400 = format only). The vibration buzzed again; Bluetooth answered again.

Built, not yet on the phone (for the next test day):
- iOS haptics. The iPhone X plays its vibrations as waveforms on an audio device, "Actuator" (its Taptic
  Engine), when the device tree's `/product/haptics` says closed-loop. Three parts: xnu 0069 (`/dev/veux-haptic`:
  16-bit samples at 48 kHz in, the motor on while the waveform is loud, at most 1.5 s at a time),
  `tools/mkadt.py` (`/product/haptics`: closed-loop, supports-3rd-party-haptics), and
  `userland/veuxaudio` (VeuxAudio.driver, a CoreAudio HAL plug-in with "Speaker", "Hawking" and "Actuator";
  root built with `AUDIO=1`, which also leaves VirtualAudio on). Needs a new root image (userdata flash).
  After hakios-malmo's iOS 16.5 port (pixelpixys/hakios-malmo, branch backup/pre-common-2026-11-24), which did
  the same for an AW86927; our files are written anew. To test: long-press a Home Screen icon (a haptic tap),
  then look for "veuxaudio:" and "VEUX VIB: play" in the log.
- Bluetooth firmware download (xnu 0070, `veuxbtfw=1`): from the phone's `bluetooth_a` partition (read only,
  `image/apbtfw10.tlv`: ROM patch, product 10, download mode 3 = the chip answers no segment; `image/apnv10.bin`:
  configuration, a type-4 file), in 243-byte EDL segments over the UART at 115200. In the configuration only the
  UART tag (17) is changed: speed 3.2 Mbps -> 115200, in-band sleep off. Then HCI Reset and
  Read_Local_Version ("VEUX BT: firmware runs: ..."). The BD address is never read.

Test history:

- 0062 (veuxgpummu=1): stage-1 tables in the GPU's context bank. 1 GiB identity blocks for
  0x0_8000_0000-0x3_ffff_ffff keep the bypass addresses; 4 KiB pages from GPU address
  0x40_0000_0000 for programs' buffers (veux_gpu_map/unmap). Test: CP_MEM_WRITE to a page only
  the tables know ("mmu test ... TRANSLATED").
- 0063 (veuxvib=1): AW8624 vibration motor, i2c bit-banged on gpio0 SDA / gpio1 SCL, address 0x5a,
  reset gpio2. Chip id 0x24, then one 300 ms buzz in continuous mode with the vendor DT parameters
  (f0 0x802, drive level 0x6a). Written from the register map, not from the GPL driver's code.
- k34 (0061): every RPM vote for the BT supplies and both RF clocks acked ("msg#"), but the WCN3990
  still sent no byte after the power pulses. 0064 logs SW_CTRL (gpio69) to tell no power from UART.
- k35 (0062+0063, veuxgpummu=1 veuxvib=1): SoC froze ~20 s after boot, last log line "stage 2 smmu
  bypass write" (log flushed once a second, so the freezing step is unknown); the vibration (25 s)
  never ran. 0065: each translation step logs and waits 1.5 s.
- k36 (10/12/2026): froze ~12 s after the kernel started, before any "VEUX VIB" line: the
  vibration driver wrote TLMM pin registers at 0x400000 + n*0x1000, but on Blair the pins start at
  0x500000 (DT resource 0x400000 + REG_BASE 0x100000, as touch and gauge already use). The
  Bluetooth driver had the same wrong base: its UART pins (61-64) were never muxed, which may be
  why the WCN3990 never answered. 0067 fixes both.
- k37 (0067), on the phone: booted normally and VIBRATED (user felt it). Log: "AW8624 at 0x5a:
  answered, id 0x24", "buzz 300 ms: all writes acked". Bluetooth: SW_CTRL high, and the chip
  answered the EDL version request for the first time: product 0xa, patch 1, rom 513 (0x201),
  soc 0x40020150 (24 bytes). GPU: translation turned on without freezing, but the CP stalled:
  context bank fault FSR 0x402 (translation fault) at FAR 0x105fb4000 = the SQE microcode.
  Cause: TCR2.SEP 0 (sign bit 31) makes every address above 4 GiB fail. 0068 sets SEP 7.

## Wi-Fi, Bluetooth, GPS, motion sensors: what they hang on (research, 10/12/2026)

Read from the phone's own vendor image (local, never committed) and device tree:
- **Motion sensors** (rotation): ST LSM6DSO (accelerometer + gyroscope; InvenSense ICM-4x6xx on other
  units), on I3C bus 1 of the sensor QUP that the **ADSP** owns (address 0x6a, interrupt pin 95,
  VDDIO from an RPM regulator), mounted with x reversed (`orient -x`). Android never touches it from the
  main processor: it asks the ADSP's sensor service (QMI + protobuf over QRTR). Magnetometer AK991x or
  QMC6308, light sensor BU27030, SX933x proximity: the same way.
- **Wi-Fi**: Qualcomm WLAN with its firmware in the **modem** (qca_cld config in vendor; holi WLAN runs
  on the modem's Q6), reached over QMI WLFW and the copy engines.
- **GPS**: the GNSS engine is in the **modem**, reached over QMI LOC.
- **Bluetooth**: WCN chip on GENI UART SE1, its supplies are RPM regulators (patch 0042 gets past the
  clock check; the next log shows how far it goes).

So three things open everything: (1) TrustZone's PAS calls, which load and start the modem (PAS id 4)
and the ADSP (id 1) from their signed firmware (the phone's own modem/dsp partitions) and also load the
GPU's zap shader (id 13); (2) SMEM + GLINK + QRTR + QMI to talk to them; (3) the RPM for regulators.
Patch 0044 asks TrustZone, read-only, which PAS calls and peripherals it supports ("VEUX SCM:").

RPM: the same message-RAM reads that work in the SM6225 port (IOS-spesn, offset 0x6f00) stop the phone
here from offset 0x1000 up, while offsets 0x0-0xffc read fine; Android's own glink-rpm reads 0x6f00.
Cause unknown.

iOS side, planned (not done): rotation as accelerometer events from a HID service of ours (the way the
touch and buttons are published), location by giving locationd fixes from the modem.

## Results on the phone, 10/12/2026 (evening)
- GPU: PLL0 locks, gfx3d at 266 MHz by the perf counter; command buffers go through the ring and the fence
  (CP_MEM_WRITE) comes back ("submission 1 done, fence=1"). CACHE_FLUSH_TS as fence never completes yet.
- TrustZone: all PAS calls are there; the GPU zap shader loads (init image, mem setup, auth and reset all 0).
  After CP_SET_SECURE_MODE 0 the GPU stops writing memory and SECVID_TRUST still reads 1, with the SMMU
  setup unchanged: open, veuxzap off by default.
- Charger (veuxcharge=2): bq25890 takes Xiaomi's settings (4448 mV, 1984 mA, term 256 mA, HVDCP on), reads
  the input (4.9 V from a PC port, 500 mA limit).
- Bluetooth: no panic any more (the serial engine address was truncated to 32 bits), the pulses and the EDL
  request go out (one byte per FIFO word), the chip does not answer: its supplies are RPM regulators.
- The flashlight node (mkpayload --flashlight) makes SpringBoard wait forever on mediaserverd's flashlight
  server at boot: not used until mediaserverd is handled too.
- About: the registry's busy count is released after 60 s (no kernelmanagerd check-in), About is still slow:
  another cause.

## 09/12/2026 (evening): clock, temperatures, torch, all eight cores at full speed, all apps

**Clock.** iOS gets the time from the PM8350 real-time clock (SPMI SID 6, 0x6148, seconds), plus the offset Android
kept for it: `veuxrtcoffset=1642597748` for this phone, valid until the clock loses power. Publishing the "IORTC"
resource also removed a 30 s wait at boot. iOS shows the time 3 hours ahead (time zone), and its Date & Time page
freezes: both left for later.

**Temperatures** (veux_thermal.c): 26 TSENS sensors, logged 60 s after boot and then every 10 minutes. On the phone:
29–35 C idle.

**Torch.** The flash LED driver is a TI LM36011 at I2C 0x64 on the camera bus CCI1 (GPIO 41/42). Its I/O supply is
GPIO 134, which only switches once the pin is claimed for the CPU (eGPIO bit 12). iOS has no torch button here
(Control Center does not show it: it needs the camera stack), so **Volume up + Volume down together** turns the
torch on and off (`veuxtorchlevel=` sets the brightness). On the phone: on and off, no errors.

**CPU: eight cores, top speed** (`cpus=8 veuxcpufreq=1`). With `cpus=6` iOS ran on the six small A55 cores only. The
two A78 cores start with `cpus=8`, but the bootloader leaves them at **691 MHz**, the lowest step, and the A55s at
1516 MHz. The kernel now votes each group's top normal step through the EPSS frequency controller (0xfd91000 /
0xfd92000): **2208 MHz** and **1804 MHz**. If a CPU sensor reaches 75 C it drops to the middle step, at 85 C to the
lowest, and it goes back up under 65 C. On the phone: visibly smoother, CPU sensors 35 -> 41 C in use.

**Display.** Copying a frame into the panel takes 3.3 ms on average (8 ms at most), and iOS drew about 9 frames a
second: the CPU drawing the interface is the limit, not the copy. The bootloader drives the panel through the
display controller's VIG0 pipe (1080x2400, the splash framebuffer at 0x85200000), noted for later.

**All apps, full storage.** Only Settings, App Store, Safari, Phone and Photos appeared. The removable system apps
(Calendar, Notes, Weather, Clock, Mail, Maps and 28 more) ship in `/private/var/staged_system_apps`, and data
migration installs them on first boot; our root skips migration (it ran for an hour on every boot). The root tweaks
now move them to `/Applications`. iOS also showed 20 GB, the size of our volume: the userdata partition is 43083 MiB
on this 64 GB phone (the rest holds Android's partitions), and `build-ios-root.sh` takes `SIZE=43000M`. On the
phone: all apps there, full size shown.

**GPU (in progress).** With `veuxgpu=3` the GPU's GX power domain turns on, its clock runs on the 19.2 MHz crystal and
the GPU answers (RBBM_STATUS 0x1). Starting it (`veuxgpu=4`) loads the GPU microcode (the phone's own `a630_sqe.fw`,
put into the device tree at image time by `mkpayload.py --gpufw`, never committed) and points the GPU at it. Seen on
the phone, one stage at a time (`ufslogsecs=1`):

- The GPU's SMMU blocks GPU accesses that have no mapping, and ignores a write to its global bypass bit. Routing GPU
  stream 0 through context bank 4 with translation off (what Linux does on Qualcomm phones) works: every register
  read back as written. Asking for the secure stream 2 as well made the hardware drop that write.
- The phone still froze as soon as the GPU started reading its microcode (stage 5).
- The GPU is in its trusted mode (RBBM_SECVID_TRUST_CNTL 0x1). Writing that register from the kernel never completes:
  the CPU doing it stalls, iOS keeps running but stays on the Apple logo. It is protected; leaving trusted mode needs
  Qualcomm's zap shader, loaded through TrustZone.
- 10/12/2026, step 8: with Linux's init for this GPU (A619 "holi") before the CP (GBIF_HALT and RBBM_GPR0_CNTL
  cleared, 64-bit addressing for every block) the microcode started with no freeze, and iOS booted normally. The
  CP stayed busy and never read its first packet.
- 10/12/2026, step 9: with the rest of Linux's init before the CP (QoS, UCHE, CP ROQ thresholds, CP_MEM_POOL_SIZE
  128 and others) the CP read and ran its first command, CP_ME_INIT, within 20 ms (read pointer = write pointer = 9)
  and went idle, with no SMMU or CP fault. **The GPU runs commands.**
- 10/12/2026, step 10: a CP_MEM_WRITE of 0xc0ffee01 into the ring page: the CP took it (read pointer 13) and the
  CPU read the word back from memory. **The GPU writes memory.** Still in trusted mode and on the 19.2 MHz crystal:
  the GPU clock (its PLL), a memory bandwidth vote, the zap shader and interrupts come before any drawing.

**Serial number.** `mkpayload.py` now puts a made-up serial (`VEUX00000000`) and an iPhone X's model number, region
and regulatory model into the device tree. With it Settings > General > About opens and shows them, but takes a very
long time to open. Two causes found so far:
- `assetsd` (the Photos library) aborted on every start: tccd could not issue it its Photos sandbox extension
  because our Sandbox policy refused to issue extensions. Patch 0038 issues the placeholder token `invalid`, which
  Apple's own library accepts; with it `assetsd` builds its database and no longer aborts (seen on the phone).
- About still waits: its main thread reads the Wi-Fi MAC address, and SystemConfiguration first waits for IOKit to
  be quiet (`wait_for_IOKit_to_quiesce`). Some service of ours probably stays busy; patch 0042 logs which.
- Settings also crashed once in Core Image, which tries to create an OpenGL ES context (no GPU driver) to draw
  icons.

iOS would still need a Metal driver for the GPU to draw.

**Builds.** Three workflows run on each patch change: `xnu` (Intel), `xnu-intel-cache` (Intel with ccache) and
`xnu-arm` (Apple Silicon). Compiling took 14–15.7 min on Intel, 5.4–7.3 min on Apple Silicon (when GitHub has an
arm64 machine free; three times it did not), and 8.5 min on Intel once the cache was filled (99.9 % of files from
the cache).

## 09/12/2026: battery finished, quieter boot

**Battery works**, and patch 0015 now holds all of it. The level, voltage, current and temperature come from the
bq27z561 gauge. Whether a charger is in, and whether it is charging, comes from the charger itself (TI bq25890 at
0x6a, I2C on GPIO4/5, read-only). The gauge could not tell: near full, or when the phone drew what the charger gave,
its current sat around 0 mA, and at 1 s polling iOS showed "charging" and "not charging" alternating. Everything is
read every second. On the phone: plugging and unplugging show at once and stay stable.

**Quieter boot** (0019). No text on the screen unless `veuxconsole=1`, and a panic still draws.
Per-event log lines only with `veuxverbose=1`. The bootloader's logo stays until iOS draws, or the Apple logo from
the IPSW is shown (`mkpayload.py --logo`). The shim draws nothing on a normal boot (`SHIM_SCREEN=1` brings back its
red screen).

**RPM message RAM.** Offset 0 reads (0xc29fff77). Offset 0x1000, and the GLINK table at 0x6f00, froze the phone,
which then switched itself off. Android's kernel on this phone does talk to the RPM over GLINK, and ios-spes reads
the same table on SM6225, so the cause is open. The probe (0018) now runs only with `veuxrpm=1`.

## 08/12/2026 (late night): brightness, power off, GPU first steps

**Brightness works.** Patch 0014 now holds the whole brightness work, merged from four test steps. The panel takes
its level as DCS 0x51 (0x4–0x7ff, from the vendor device tree), sent through the DSI0 command DMA. iOS only runs its
brightness system when it finds a service with `backlight-control`. Without one, the slider changed nothing, and
backboardd logged a search for `backlight-control` that found nothing. The kernel now publishes `AppleARMBacklight`,
and backboardd sets its `brightness`: `VEUX BL: backboardd sets backlight brightness 803`. At boot, backboardd also
sent 0 nits to the framebuffer, which put the panel at its minimum while the slider showed a third. That value is
now ignored, and the panel starts at the slider's level. A curve (`veuxbl_curve`, default 60) makes the upper half
of the slider visible. On the phone: the slider works, the start level matches, the curve looks right.

**Power off works** (patch 0004, PSCI). With the charger connected, the phone starts again at once. With it
unplugged, it stays off.

**Battery, full on the charger.** At 100% with the charger in, the gauge reported discharging with 0 mA
(`external=0 charging=0 full=1`). A patch that counted "plugged in and full" as charging had no effect and was
removed. The charger's own VBUS status (bq2589x) is needed for that.

**GPU (Adreno 619), steps 1 and 2.** The step 1 probe (patch 0018, read-only) showed everything off after the
bootloader. The GCC branches for the GPU's memory bus were off, as were all GPUCC branches; the CX and GX GDSCs were
collapsed (0x222001). Step 2 (patch 0018) powered the CX GDSC (`hw_ctrl 0x80001fe0 ok`) and the GPUCC ahb, cxo,
cx_snoc_dvm and cx_gmu branches, and iOS booted normally. The two GCC bus branches stayed off when enabled before
the GDSC; patch 0018 enables them after it. The GX side has its own rail (RPM resource `rwgx`). On this SoC it is
raised by a request to the RPM processor over SMD/GLINK, which the kernel does not have yet.

## 08/12/2026 (night): battery level and charging

The battery gauge on veux is a TI bq27z561 at I2C 0x55 on QUP SE0 (GPIO0/1), not a PMIC block. Patch 0015 reads it
over software I2C (read-only) every 30 s and publishes its own percentage, voltage, current and temperature. On the
phone: `VEUX BATTERY: bq27z561, 100% 4414mV 0mA 29.10C external=1 ... full=1`; unplugged it showed `external=0`, and
about 30–40 s after plugging the charger in iOS showed it charging. The charger (TI bq2589x) charges by itself at its
default settings; fast charging (SC8551/LN8000 charge pumps, USB PD) needs a driver we do not have.

Power off from iOS ended in `CPU halted` with the screen still on: XNU had no platform power-off handler. Patch 0004
asks the firmware over PSCI (SYSTEM_OFF / SYSTEM_RESET). Not tested on the phone yet.

## 08/12/2026 (evening): Volume up works; a setting can crash SpringBoard

**Volume up.** The driver used to read PMIC peripheral 0x89 (PMR735A gpio2, the display reset) instead of 0x88
(gpio1, the button), saw an output pin and gave up on it. Patch 0013 reads gpio1: the log shows `mode=0` (an input)
and `VEUX KEYS: key=1 down=1` / `down=0` when the button is pressed.

**SpringBoard crash loop.** After a setting was changed in iOS's Settings, SpringBoard restarted and then crashed on
every start: a null call inside `CI::GLContext::init`, reached from `-[UIImage _imageWithStylePresets:...]` →
`-[CUICatalog imageByStylingImage:...]` → `+[CUIShapeEffectStack sharedCIContext]`. Core Image tries to set up its
OpenGL ES renderer, which does not exist without a GPU driver. A kernel without patch 0013 crashed the same way, so the
patch is not the cause. The saved setting is: flashing the root again (`ios16-root.simg` to `userdata`) fixes it.
Until there is a GPU, avoid changing appearance settings.

## 08/12/2026: touch works

iOS 16.7.16 reaches the Home Screen and touch works, calibrated. Apps open (Settings, the keyboard). Patches
0013.

The touch controller is a Goodix GT9896 at I2C address 0x5d. It sits on serial engine SE8: GPIO19 SDA, GPIO20 SCL,
reset on GPIO21, interrupt on GPIO22, power rails on GPIO51 and GPIO44.

1. **SE8's FIFO is disabled by the firmware** (`GENI_IF_DISABLE_RO` = 1 on this phone's HyperOS-era firmware), so the
   original driver stopped there. abujcec's experiment `veuxtouchfifo=1` hung the touch thread, because it reads
   SE8+0x2008, which is not a GENI register. We removed it.
2. **GPI DMA**, the only transfer mode SE8 has left, was implemented from Linux's `gpi.c` and `i2c-qcom-geni.c`. The
   GPI engine answered its commands, but the phone reset soon after its channels started:
   - the apps SMMU (0xc600000) faults any stream that has no entry (`sCR0.USFCFG`);
   - the boot chain gave UFS (SID 0x60) an entry, but none for the GPI engine's SID 0xd6.

   We found this with a stage-by-stage trace (`veuxtouchstep=1`) and a read-only dump of the SMMU. The GPI path is
   still in the driver (`veuxtouchbb=0`). The SMMU entry that patch 0013 adds has never been tested on the phone.
3. **Software I2C** on GPIO19/20, the approach of
   [ilikewindows-lol/ios-moonstone](https://github.com/ilikewindows-lol/ios-moonstone) (MIT). That port is for the POCO
   X5 5G, also an SM6375 with the same SE8 problem. The GT9896 answered: product ID 9896, firmware 03.03.00.08.
4. **Calibration.** The driver first rejected touch reports as out of range: the GT9896 reports in 1/8 pixel. The
   largest values seen were 8638 × 19198, for the 1080 × 2400 panel. With the range set to 8640 × 19200, touches land
   under the finger. The settings are the boot-args `veuxtouchrawx` / `veuxtouchrawy`; patch 0013 makes this range
   the default.

**Buttons.** Power and Volume down work; Volume up does not yet (fixed in the next entry).

## 07–08/12/2026: to the lock screen

1. **HakiOS through Mu-Silicium UEFI** (the first plan, in [NMattyy/hakios-veux](https://github.com/NMattyy/hakios-veux)).
   The UEFI for veux runs, but on this phone it stops in `TzDxe` with "Out of Resources", or falls into Qualcomm's
   crash dump mode. Paused.
2. **abujcec's ios-port-veux**, which had already reached SpringBoard on its author's veux. We built the kernel with
   GitHub Actions. In that build, the artifact's `kernel.development.veux` is the dSYM file, so we packed the
   `.unstripped` kernel instead. The workflow is now fixed.
3. **The iOS root.** A root built on macOS booted to the Apple logo and stayed there.
4. **Reading the log.** `fastboot boot` does not work on this phone. So OrangeFox went onto slot a, patched into
   Evolution X's `vendor_boot` without the installer's flash of the current slot. The log showed
   that iOS was alive: SpringBoard and backboardd were up, with no crash.
5. **The empty files.** 42,532 files (22 %) of the root were empty. Apple's DMGs were intact: the readers (Fedora's
   2020 apfs-fuse, and the Mac) had failed on the files compressed with LZBITMAP. The current apfs-fuse (sgan81
   66b86bd) reads them, so we rebuilt the root on Linux (`tools/build-ios-root.sh`).
6. **The long first boot.** Symbolicated stack samples showed SpringBoard waiting for `lsd` to rebuild the
   LaunchServices database. Left alone for ~25 minutes, the boot reached the **lock screen**. Later boots on the same
   root get there without the wait.
- RPM message RAM (0x045f0000): the GPU (CP_MEM_TO_MEM, SMMU stream in bypass) reads offsets 0x0 and 0xffc
  like the CPU, and its read at 0x1000 is followed, some 30-60 s later, by the phone switching itself off,
  as the CPU's reads did: the RAM above the first 4 KiB is closed to both bus masters (access control on
  the RAM, not the CPU's path). Android's glink-rpm reads it, so something opens it that we do not do yet.
- ADSP (veuxadsp=1, patches 0051-0055): TrustZone loads and starts it from the phone's own firmware; it makes
  its SMP2P item 443; after we make ours (429, "master-kernel") and ring IPCC client 3 signal 2, it answers
  with entries 'smp2p' = 0, 'slave-kernel' = 0x6 (bit 1: ready, as Linux's qcom_q6v5 waits for),
  'sleepstate_see' = 0. The ADSP is up without the RPM proxy votes.
- The kernel's IO mapping space was 8 MiB (io_submap): mapping the 2 MiB SMEM panicked
  ("kmem_alloc ... 2097152 ... failed with 3"); 256 MiB on veux (0054).
- GLINK with the ADSP (0057, k30): VERSION features 0x7 (agreed 0x1); the ADSP opens IPCRTR, glink_ssr,
  fastrpcglink-apps-dsp, LOOPBACK_CTL_LPASS, apr_audio_svc; QRTR v1 HELLO from node 5; 11 services, among
  them 0x190 (sensors, port 0xe), 0x42 (servreg-notif), 0x2b (ssctl), 0x33, 0x18, 0xf, 0x301, 0x1004.
- Sensors QMI (0058, k31): the "accel" SUID request was refused with QMI error 19 (argument too long): the
  protobuf TLV needs its own 16-bit count (fixed in 0059).
- Auto-lock: with Auto-Lock 1 minute the screen never dims. backboardd sends no dimming key to the backlight
  and no display-off selector to the framebuffer while idle (0056, k30): iOS's idle timer never fires; the
  display drivers are not the cause. Needs a look from userland (assertions, idle timer).
- Modem firmware: modem_a is FAT16 (4096-byte sectors, 16 KiB clusters); /image/modem.mdt + modem.b00-b34
  (95 MB), segments 0x8b800000-0x9b800000 = the mpss_wlan region; wlanmdsp.mbn, bdwlan.102/.104 there too.
- RPM: ios-spes uses its message RAM FIFOs at 0x200 (to RPM) and 0x900 (from RPM), 0x6f8 bytes each: below
  0x1000, the part that reads fine here. 0060 uses them without the table at 0x6f00.
- GPU plan: ios-spes draws the iOS interface on its A610 with HackiOS's RedwoodGPU service (Linux msm DRM
  requests as IOUserClient selectors), Mesa 25 freedreno through redwood-drm, and the EAGL bridge. The A619
  is the same a6xx family: port RedwoodGPU onto veux_gpu.c, cross-build that userland on Linux with the SDK.
