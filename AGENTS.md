# Agents working on this repository

iOS 16 on the Xiaomi Redmi Note 11 Pro 5G (`veux`, SM6375): the XNU patches (`xnu/patches/`), the boot shim
(`shim/`), the tools (`tools/`) and the kernel build workflow (`.github/workflows/xnu.yml`). Only what was used to
boot the phone lives here.

## Rules

- `README.md` is the guide: what works, then the steps to replicate the build. Keep it exactly what ran on the phone.
  `notes.md` is the dated diary of what worked on the phone. Driver-development detail goes in commit messages.
- Only sources in git: nothing compiled, no vendor files (firmware, IPSWs, DMGs, kernelcaches, device trees from
  Android or Apple, or anything built from them), no personal data (serial numbers, IMEI, accounts).
- Never wipe or flash anything without asking the user first, except test boot images to `boot_b` and slot
  switches, which the user allowed.
- Only claim what a log, capture or pushed doc shows. "Builds", "host-tested" and "seen on the phone" are three
  different statements.
- Three build workflows run on each patch push (`xnu.yml`, `xnu-intel-cache.yml`, `xnu-arm.yml`). A new push
  cancels the `xnu` and `xnu-arm` runs still going; `xnu-intel-cache` is never cancelled (it fills its compiler
  cache), a new run of it waits. So do not push patch changes while a kernel you are waiting for is still building:
  keep them, and push them together once it is built. Use the first kernel that builds, then cancel the other runs
  of that commit except `xnu-intel-cache` (`ci-wait.sh` does it). A commit that changes only a workflow file says
  `[skip ci]`.

## iOSOnAnd tracker

This port's per-phone status is on the iOSOnAnd tracker (https://hackios.appaiproxy.com/device/redmi-note-11-pro-5g),
repo NMattyy/IOS-veux, phone `redmi-note-11-pro-5g`.
Follow the `iosonand-tracker` skill (`.claude/skills/iosonand-tracker/SKILL.md`; latest at https://hackios.appaiproxy.com/SKILL.md):
- keep `cli.mjs` outside the repo (`~/.local/share/iosonand/cli.mjs`) and read/verify its sha256 before running;
- ask the user once how tracker updates and release posts should go (`auto`, `ask`, `off` in
  `~/.config/iosonand/agent-prefs.json`) and update after a phone boot or release as they chose;
- always ask and show the file and caption before uploading any image or video (`--photo`, `media-upload`,
  `update` with files), even when updates are set to `auto`;
- never include personal data, vendor files or keys, and only claim what a log, capture or pushed doc shows.
