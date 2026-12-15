#!/usr/bin/env python3
"""Apply the VEUX bring-up changes to an iOS root made by tools/mkiosroot.sh.

  sudo veux-root-tweaks.py [--system-apps] [--veuxsh VEUXSH] [--audio VEUXAUDIO_DRIVER]
                          [--bluetool VEUXBLUETOOL] [--arcturus ARCTURUSENGINE_BUNDLE] MOUNTED_ROOT

MOUNTED_ROOT is the HFS+ image mounted read-write (Linux: run
`fsck.hfsplus -fy` on the image, then `mount -t hfsplus -o loop,force`).
Run as root (it writes root/mobile owned files). Idempotent. This is what
turned the plain mkiosroot.sh output into the images that reach the home
screen (image versions v8-v14 in abujcec/ios-port-veux NOTES.md):

  launchd.plist   _PanicOnCrash -> _PanicOnCrasX (a crashing daemon must not
                  panic the system); the cellular CommCenter job removed (no
                  baseband); CommCenter-noncellular kept (auto-lock needs it)
  containers      /private/var/containers/{Bundle,Data/System,Shared/SystemGroup,Temp}
                  (on iOS they live on the data volume)
  migration       LastSystemVersion so DataMigration does not run for an hour
                  on every boot
  audio           VirtualAudio HAL plug-in disabled (mediaserverd crash with no audio
                  device at all); with --audio DIR instead: VeuxAudio.driver
                  (userland/veuxaudio: the iPhone X's "Speaker", "Hawking" and
                  "Actuator") put in /System/Library/Audio/Plug-Ins/HAL and
                  VirtualAudio left on, so iOS plays its haptics on the Actuator
                  (-> /dev/veux-haptic -> the AW8624 motor)
  MediaToolbox    StartRecorderServer=false (camera filter prewarm calls a
                  NULL OpenGL function without a GPU -> mediaserverd crash loop)
  SpringBoard     no cloud-configuration UI
  Setup           skipped: SetupDone, SetupFinishedAllSteps, SetupVersion 11,
                  mini-buddy flags off
  system apps     only with --system-apps: the removable system apps (Calendar, Notes, Weather, Clock...)
                  moved from /private/var/staged_system_apps to /Applications,
                  owned root:wheel: data migration would install them, but
                  it is skipped (above), so they never appeared
  veuxsh          only with --veuxsh FILE: the USB command server (userland/veuxsh) in /usr/local/bin,
                  a root daemon kept alive; it listens on 192.168.7.2:5142 only with boot-arg veuxsh=1
  bluetool        only with --bluetool FILE: veuxbluetool (userland/veuxbluetool) as /usr/sbin/BlueTool,
                  Apple's kept as /usr/sbin/BlueTool.apple: bluetoothd's boot/init scripts answered as
                  done (Apple's are for Broadcom chips; the kernel has already started the WCN3990)
  arcturus        only with --arcturus DIR: ArcturusEngine.bundle (userland/veuxarcturus), the Adreno 619's
                  Metal plug-in, in /System/Library/Extensions; iOS loads it only when the kernel has
                  boot-arg veuxmetal=1 (without it iOS draws in software, as before)
  activation      mobileactivationd data ark seeded; the actual Activated state
                  comes from its Hactivation branch, selected by the /chosen
                  security-status properties in tools/mkadt.py
"""
import glob, os, plistlib, shutil, sys

BUILD, VERSION = '20H392', '16.7.16'
MOBILE = 501


def load(path):
    with open(path, 'rb') as f:
        return plistlib.load(f)


def save(path, data, uid, gid, mode, fmt=plistlib.FMT_BINARY):
    with open(path, 'wb') as f:
        plistlib.dump(data, f, fmt=fmt)
    os.chown(path, uid, gid)
    os.chmod(path, mode)


def merge_pref(root, name, values):
    """Merge keys into /var/mobile/Library/Preferences/NAME.plist (mobile, 0600)."""
    path = os.path.join(root, 'private/var/mobile/Library/Preferences', name + '.plist')
    data = load(path) if os.path.exists(path) else {}
    data.update(values)
    save(path, data, MOBILE, MOBILE, 0o600)
    print('pref', name, sorted(values))


def launchd(root):
    path = os.path.join(root, 'System/Library/xpc/launchd.plist')
    st = os.stat(path)
    plist = load(path)
    jobs = plist['LaunchDaemons']
    renamed = 0
    for job in jobs.values():
        if '_PanicOnCrash' in job:
            job['_PanicOnCrasX'] = job.pop('_PanicOnCrash')
            renamed += 1
    # Only the cellular job goes: CommCenter-noncellular (loaded when the device tree has no baseband node, as ours)
    # stays. Without any CommCenter, SpringBoard's failed CoreTelephony lookups reset its idle timer and auto-lock
    # never fires (the Pixel 3 port's finding; on veux the user saw no auto-lock, 13/12/2026).
    removed = [k for k, j in jobs.items() if j.get('Label') == 'com.apple.CommCenter' and 'noncellular' not in k]
    for k in removed:
        del jobs[k]
    # lskdd (FairPlay key services) exits with -42660 about once a second here once the network is up, and launchd
    # restarts it at once (ThrottleInterval 0): two processes spawned a second for good (k117, 13/12/2026).
    # fairplayd.H2 and wifip2pd exit every 10 s here (no Secure Enclave; no AWDL interface), and launchd starts them
    # again each time (k121, 13/12/2026). The Pixel 3 port dropped fairplayd too: with it, Photos hung on checkpointd.
    lskdd = '/System/Library/LaunchDaemons/com.apple.lskdd.plist'
    dropped = jobs.pop(lskdd, None) is not None
    for extra in ('com.apple.fairplayd.H2', 'com.apple.wifip2pd'):
        jobs.pop(f'/System/Library/LaunchDaemons/{extra}.plist', None)
    save(path, plist, st.st_uid, st.st_gid, st.st_mode & 0o7777)
    print(f'launchd.plist: {renamed} _PanicOnCrash renamed, {len(removed)} CommCenter jobs removed'
          f'{", lskdd, fairplayd.H2 and wifip2pd removed" if dropped else ""}')


def containers(root):
    base = os.path.join(root, 'private/var/containers')
    for sub, uid in (('Bundle', 33), ('Data/System', 0), ('Shared/SystemGroup', 0), ('Temp', 0)):
        d = os.path.join(base, sub)
        if not os.path.isdir(d):
            os.makedirs(d)
            os.chown(d, uid, uid)
            os.chmod(d, 0o755)
            print('mkdir', d)


def find_container(root, kind, identifier):
    for meta in glob.glob(os.path.join(root, 'private/var/containers', kind, '*',
                                       '.com.apple.mobile_container_manager.metadata.plist')):
        if load(meta).get('MCMMetadataIdentifier') == identifier:
            return os.path.dirname(meta)
    return None


def activation(root):
    c = find_container(root, 'Data/System', 'com.apple.mobileactivationd')
    if c is None:
        print('warning: no mobileactivationd system container in the image; skipped data ark')
        return
    d = os.path.join(c, 'Library/internal')
    os.makedirs(d, exist_ok=True)
    os.chown(d, MOBILE, MOBILE)
    os.chmod(d, 0o755)
    save(os.path.join(d, 'data_ark.plist'), {
        '-ActivationState': 'Activated', '-BrickState': False,
        '-BuildVersion': BUILD, '-ProductVersion': VERSION,
        '-DataMigrationCompleted': True, '-PreSydroDataMigrationCompleted': True,
    }, MOBILE, MOBILE, 0o600)
    print('data ark', d)


def audio(root, driver=None):
    src = os.path.join(root, 'Library/Audio/Plug-Ins/HAL/VirtualAudio.plugin')
    dst_dir = os.path.join(root, 'Library/Audio/Plug-Ins/HAL.disabled')
    if driver:
        hal = os.path.join(root, 'System/Library/Audio/Plug-Ins/HAL')
        os.makedirs(hal, exist_ok=True)
        dst = os.path.join(hal, os.path.basename(driver.rstrip('/')))
        if os.path.exists(dst):
            shutil.rmtree(dst)
        shutil.copytree(driver, dst)
        for d, dirs, files in os.walk(dst):
            os.chown(d, 0, 0)
            os.chmod(d, 0o755)
            for f in files:
                os.chown(os.path.join(d, f), 0, 0)
                os.chmod(os.path.join(d, f), 0o755 if f == 'VeuxAudio' else 0o644)
        disabled = os.path.join(dst_dir, 'VirtualAudio.plugin')
        if os.path.exists(disabled) and not os.path.exists(src):
            shutil.move(disabled, os.path.dirname(src))
        print(f'audio: {os.path.basename(dst)} installed, VirtualAudio left on')
    elif os.path.exists(src):
        os.makedirs(dst_dir, exist_ok=True)
        shutil.move(src, dst_dir)
        print('VirtualAudio.plugin disabled')
    for conf in glob.glob(os.path.join(root, 'System/Library/Frameworks/MediaToolbox.framework/*/SubServerConfiguration.plist')):
        st = os.stat(conf)
        data = load(conf)
        data['StartRecorderServer'] = False
        save(conf, data, st.st_uid, st.st_gid, st.st_mode & 0o7777, plistlib.FMT_XML)
        print('StartRecorderServer off', os.path.relpath(conf, root))


def veuxsh(root, binary):
    """The USB command server (userland/veuxsh), as a root daemon kept alive; it only listens with boot-arg veuxsh=1."""
    d = os.path.join(root, 'usr/local/bin')
    os.makedirs(d, exist_ok=True)
    dst = os.path.join(d, 'veuxsh')
    shutil.copyfile(binary, dst)
    os.chown(dst, 0, 0)
    os.chmod(dst, 0o755)
    path = os.path.join(root, 'System/Library/xpc/launchd.plist')
    st = os.stat(path)
    plist = load(path)
    plist['LaunchDaemons']['/System/Library/LaunchDaemons/com.veux.sh.plist'] = {
        'Label': 'com.veux.sh',
        'ProgramArguments': ['/usr/local/bin/veuxsh'],
        'RunAtLoad': True,
        'KeepAlive': True,
        'UserName': 'root',
        'StandardOutPath': '/dev/null',
        'StandardErrorPath': '/dev/null',
    }
    save(path, plist, st.st_uid, st.st_gid, st.st_mode & 0o7777)
    print('veuxsh installed (listens on 192.168.7.2:5142 only with boot-arg veuxsh=1)')


def staged_apps(root):
    src = os.path.join(root, 'private/var/staged_system_apps')
    moved = 0
    for app in sorted(glob.glob(os.path.join(src, '*.app'))):
        dst = os.path.join(root, 'Applications', os.path.basename(app))
        if os.path.exists(dst):
            continue
        shutil.move(app, dst)
        for d, dirs, files in os.walk(dst):
            for n in [d] + [os.path.join(d, x) for x in dirs + files]:
                os.lchown(n, 0, 0)
        moved += 1
    print(f'staged system apps moved to /Applications: {moved}')


def bluetool(root, binary):
    """veuxbluetool in place of /usr/sbin/BlueTool (launchd's com.apple.BlueTool job runs that path)."""
    dst = os.path.join(root, 'usr/sbin/BlueTool')
    keep = dst + '.apple'
    if not os.path.exists(keep):
        os.rename(dst, keep)
    shutil.copyfile(binary, dst)
    os.chown(dst, 0, 0)
    os.chmod(dst, 0o755)
    print('BlueTool replaced by veuxbluetool (Apple\'s kept as BlueTool.apple)')


def arcturus(root, bundle):
    dst = os.path.join(root, 'System/Library/Extensions', os.path.basename(bundle.rstrip('/')))
    if os.path.exists(dst):
        shutil.rmtree(dst)
    shutil.copytree(bundle, dst)
    for d, dirs, files in os.walk(dst):
        os.chown(d, 0, 0)
        os.chmod(d, 0o755)
        for f in files:
            os.chown(os.path.join(d, f), 0, 0)
            os.chmod(os.path.join(d, f), 0o755 if f == 'ArcturusEngine' else 0o644)
    print(f'arcturus: {os.path.basename(dst)} installed (used with boot-arg veuxmetal=1)')


def main():
    args = sys.argv[1:]
    system_apps = '--system-apps' in args
    args = [a for a in args if a != '--system-apps']
    audio_driver = None
    if '--audio' in args:
        i = args.index('--audio')
        audio_driver = args[i + 1]
        del args[i:i + 2]
    veuxsh_bin = None
    if '--veuxsh' in args:
        i = args.index('--veuxsh')
        veuxsh_bin = args[i + 1]
        del args[i:i + 2]
    bluetool_bin = None
    if '--bluetool' in args:
        i = args.index('--bluetool')
        bluetool_bin = args[i + 1]
        del args[i:i + 2]
    arcturus_bundle = None
    if '--arcturus' in args:
        i = args.index('--arcturus')
        arcturus_bundle = args[i + 1]
        del args[i:i + 2]
    if len(args) != 1 or not os.path.isdir(os.path.join(args[0], 'System/Library/xpc')):
        sys.exit(__doc__)
    root = args[0]
    launchd(root)
    containers(root)
    activation(root)
    audio(root, audio_driver)
    if system_apps:
        staged_apps(root)
    if veuxsh_bin:
        veuxsh(root, veuxsh_bin)
    if bluetool_bin:
        bluetool(root, bluetool_bin)
    if arcturus_bundle:
        arcturus(root, arcturus_bundle)
    merge_pref(root, 'com.apple.migration', {
        'LastSystemVersion': BUILD,
        'DMUserDataDisposition': {'SyntheticDidUpgrade': False, 'buildVersion': BUILD}})
    merge_pref(root, 'com.apple.springboard', {
        'FBLaunchWatchdogExceptions': {'com.apple.purplebuddy': 100.0},
        'MCForceShowCloudConfigurationUI': False})
    merge_pref(root, 'com.apple.purplebuddy', {
        'SetupDone': True, 'SetupFinishedAllSteps': True, 'SetupVersion': 11,
        'daemonizeNeedsToRun': False})
    merge_pref(root, 'com.apple.purplebuddy.notbackedup', {
        k: False for k in ('ShouldRunDiagnosticsMiniBuddy', 'ShouldRunHSA2MiniBuddy',
                           'ShouldRunKeychainSyncMiniBuddy', 'ShouldRunMesaMiniBuddy',
                           'ShouldRunPaymentMiniBuddy', 'ShouldRunStandardMiniBuddy',
                           'SilentICDPUpgrade')})
    merge_pref(root, 'com.apple.managedconfiguration.notbackedup', {
        'LockdownActivationIndicatesCloudConfigurationAvailable': False})


if __name__ == '__main__':
    main()
