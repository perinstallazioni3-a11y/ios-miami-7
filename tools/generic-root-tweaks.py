#!/usr/bin/env python3
"""Generic changes that let a plain iOS 16 root (tools/mkiosroot.sh) boot on a phone that is not an iPhone.

  sudo generic-root-tweaks.py [options] MOUNTED_ROOT

MOUNTED_ROOT is the HFS+ image mounted read-write (Linux: `fsck.hfsplus -fy IMG`, then
`mount -t hfsplus -o loop,force IMG DIR`). Run as root: it writes root- and mobile-owned files. Idempotent.
Nothing here is specific to one phone: a phone's own pieces go in through the options
(tools/minimal-build-ios-root.sh passes them on: TWEAKS="...").

Always applied (what every port needs; found on veux, see tools/veux-root-tweaks.py, which keeps veux's own):
  launchd.plist   _PanicOnCrash -> _PanicOnCrasX: a daemon that crashes on hardware it cannot find must not
                  panic the system
  containers      /private/var/containers/{Bundle,Data/System,Shared/SystemGroup,Temp} (on an iPhone they are
                  on the data volume)
  migration       LastSystemVersion = this build: DataMigration does not run for an hour on every boot
  SpringBoard     BKNoWatchdogs (slow CPU paths are not killed), no cloud-configuration UI
  Setup           skipped (SetupDone, mini-buddies off)
  activation      mobileactivationd's data ark seeded "Activated" (the device tree's /chosen security status
                  decides the rest; see tools/mkadt.py)
  MediaToolbox    StartRecorderServer=false (its camera prewarm needs a GPU's OpenGL: mediaserverd crash loop)

Options:
  --build B --version V     the root's build and version (default: read from its SystemVersion.plist)
  --keep-commcenter         keep CommCenter (default: removed; without a modem service it crash-loops and Setup
                            waits on it)
  --hal-plugin DIR          install an AudioServerPlugIn bundle into /System/Library/Audio/Plug-Ins/HAL
                            (repeatable). Without any, Apple's VirtualAudio is moved aside (mediaserverd crashes
                            with no audio device at all); with one, it is left on
  --insert-dylib LABEL=FILE put FILE into /usr/lib/port and load it into launchd job LABEL
                            (DYLD_INSERT_LIBRARIES; repeatable)
  --run-at-boot FILE        put FILE into /usr/local/bin and run it once at boot as root, its output on
                            /dev/console (repeatable)
  --system-apps             move the removable system apps from /private/var/staged_system_apps into /Applications
                            (data migration would install them; it is skipped)
  --overlay DIR             copy DIR's tree over the root, owned root:wheel (repeatable)
"""
import argparse, glob, os, plistlib, shutil, sys

MOBILE = 501
LAUNCHD = 'System/Library/xpc/launchd.plist'


def load(path):
    with open(path, 'rb') as f:
        return plistlib.load(f)


def save(path, data, uid, gid, mode, fmt=plistlib.FMT_BINARY):
    with open(path, 'wb') as f:
        plistlib.dump(data, f, fmt=fmt)
    os.chown(path, uid, gid)
    os.chmod(path, mode)


def merge_pref(root, name, values):
    path = os.path.join(root, 'private/var/mobile/Library/Preferences', name + '.plist')
    data = load(path) if os.path.exists(path) else {}
    data.update(values)
    save(path, data, MOBILE, MOBILE, 0o600)
    print('pref', name, sorted(values))


def own_tree(path, exec_names=()):
    for d, dirs, files in os.walk(path):
        os.lchown(d, 0, 0)
        os.chmod(d, 0o755)
        for f in files:
            p = os.path.join(d, f)
            os.lchown(p, 0, 0)
            if not os.path.islink(p):
                os.chmod(p, 0o755 if (f in exec_names or os.access(p, os.X_OK)) else 0o644)


class Launchd:
    def __init__(self, root):
        self.path = os.path.join(root, LAUNCHD)
        self.st = os.stat(self.path)
        self.plist = load(self.path)

    def jobs(self):
        return self.plist['LaunchDaemons']

    def save(self):
        save(self.path, self.plist, self.st.st_uid, self.st.st_gid, self.st.st_mode & 0o7777)


def tweak_launchd(ld, keep_commcenter):
    renamed = 0
    for job in ld.jobs().values():
        if '_PanicOnCrash' in job:
            job['_PanicOnCrasX'] = job.pop('_PanicOnCrash')
            renamed += 1
    removed = []
    if not keep_commcenter:
        removed = [k for k, j in ld.jobs().items() if j.get('Label') == 'com.apple.CommCenter']
        for k in removed:
            del ld.jobs()[k]
    print(f'launchd.plist: {renamed} _PanicOnCrash renamed, {len(removed)} CommCenter jobs removed')


def containers(root):
    base = os.path.join(root, 'private/var/containers')
    for sub, uid in (('Bundle', 33), ('Data/System', 0), ('Shared/SystemGroup', 0), ('Temp', 0)):
        d = os.path.join(base, sub)
        if not os.path.isdir(d):
            os.makedirs(d)
            os.chown(d, uid, uid)
            os.chmod(d, 0o755)
            print('mkdir', d)


def activation(root, build, version):
    c = None
    for meta in glob.glob(os.path.join(root, 'private/var/containers/Data/System/*',
                                       '.com.apple.mobile_container_manager.metadata.plist')):
        if load(meta).get('MCMMetadataIdentifier') == 'com.apple.mobileactivationd':
            c = os.path.dirname(meta)
    if c is None:
        print('warning: no mobileactivationd system container in the image; data ark skipped')
        return
    d = os.path.join(c, 'Library/internal')
    os.makedirs(d, exist_ok=True)
    os.chown(d, MOBILE, MOBILE)
    os.chmod(d, 0o755)
    save(os.path.join(d, 'data_ark.plist'), {
        '-ActivationState': 'Activated', '-BrickState': False,
        '-BuildVersion': build, '-ProductVersion': version,
        '-DataMigrationCompleted': True, '-PreSydroDataMigrationCompleted': True,
    }, MOBILE, MOBILE, 0o600)
    print('data ark', d)


def audio(root, plugins):
    src = os.path.join(root, 'Library/Audio/Plug-Ins/HAL/VirtualAudio.plugin')
    aside = os.path.join(root, 'Library/Audio/Plug-Ins/HAL.disabled')
    hal = os.path.join(root, 'System/Library/Audio/Plug-Ins/HAL')
    for p in plugins:
        os.makedirs(hal, exist_ok=True)
        dst = os.path.join(hal, os.path.basename(p.rstrip('/')))
        if os.path.exists(dst):
            shutil.rmtree(dst)
        shutil.copytree(p, dst, symlinks=True)
        own_tree(dst)
        print('HAL plug-in installed:', os.path.basename(dst))
    if plugins:
        moved = os.path.join(aside, 'VirtualAudio.plugin')
        if os.path.exists(moved) and not os.path.exists(src):
            shutil.move(moved, os.path.dirname(src))
            print('VirtualAudio.plugin put back')
    elif os.path.exists(src):
        os.makedirs(aside, exist_ok=True)
        shutil.move(src, aside)
        print('VirtualAudio.plugin moved aside (no HAL plug-in given)')
    for conf in glob.glob(os.path.join(root, 'System/Library/Frameworks/MediaToolbox.framework/*/'
                                       'SubServerConfiguration.plist')):
        st = os.stat(conf)
        data = load(conf)
        data['StartRecorderServer'] = False
        save(conf, data, st.st_uid, st.st_gid, st.st_mode & 0o7777, plistlib.FMT_XML)
        print('StartRecorderServer off', os.path.relpath(conf, root))


def insert_dylibs(root, ld, pairs):
    d = os.path.join(root, 'usr/lib/port')
    for pair in pairs:
        label, _, f = pair.partition('=')
        if not label or not f:
            sys.exit(f'--insert-dylib wants LABEL=FILE, not {pair!r}')
        os.makedirs(d, exist_ok=True)
        dst = os.path.join(d, os.path.basename(f))
        shutil.copyfile(f, dst)
        os.chown(dst, 0, 0)
        os.chmod(dst, 0o755)
        inside = '/usr/lib/port/' + os.path.basename(f)
        jobs = [j for j in ld.jobs().values() if j.get('Label') == label]
        for job in jobs:
            env = job.setdefault('EnvironmentVariables', {})
            have = [x for x in env.get('DYLD_INSERT_LIBRARIES', '').split(':') if x and x != inside]
            env['DYLD_INSERT_LIBRARIES'] = ':'.join(have + [inside])
        print(f'{inside} loaded into {label}: {len(jobs)} job(s)' + ('' if jobs else ' (NO such job)'))


def run_at_boot(root, ld, files):
    d = os.path.join(root, 'usr/local/bin')
    for f in files:
        os.makedirs(d, exist_ok=True)
        name = os.path.basename(f)
        dst = os.path.join(d, name)
        shutil.copyfile(f, dst)
        os.chown(dst, 0, 0)
        os.chmod(dst, 0o755)
        label = 'org.port.boot.' + name
        ld.jobs()[f'/System/Library/LaunchDaemons/{label}.plist'] = {
            'Label': label, 'ProgramArguments': ['/usr/local/bin/' + name], 'RunAtLoad': True,
            'UserName': 'root', 'StandardOutPath': '/dev/console', 'StandardErrorPath': '/dev/console'}
        print(f'{name}: run once at boot ({label})')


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


def overlay(root, src):
    for d, dirs, files in os.walk(src):
        rel = os.path.relpath(d, src)
        tgt = os.path.normpath(os.path.join(root, rel))
        os.makedirs(tgt, exist_ok=True)
        for f in files:
            s, t = os.path.join(d, f), os.path.join(tgt, f)
            if os.path.lexists(t):
                os.remove(t)
            shutil.copy2(s, t, follow_symlinks=False)
            os.lchown(t, 0, 0)
    print('overlay copied:', src)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('root')
    ap.add_argument('--build')
    ap.add_argument('--version')
    ap.add_argument('--keep-commcenter', action='store_true')
    ap.add_argument('--hal-plugin', action='append', default=[])
    ap.add_argument('--insert-dylib', action='append', default=[])
    ap.add_argument('--run-at-boot', action='append', default=[])
    ap.add_argument('--system-apps', action='store_true')
    ap.add_argument('--overlay', action='append', default=[])
    a = ap.parse_args()
    root = a.root
    if not os.path.isfile(os.path.join(root, LAUNCHD)):
        sys.exit(f'{root}: no {LAUNCHD}: not a mounted iOS root')
    if os.geteuid() != 0:
        sys.exit('run as root (it writes root- and mobile-owned files)')
    sv = os.path.join(root, 'System/Library/CoreServices/SystemVersion.plist')
    info = load(sv) if os.path.exists(sv) else {}
    build = a.build or info.get('ProductBuildVersion')
    version = a.version or info.get('ProductVersion')
    if not build or not version:
        sys.exit('no build/version: give --build and --version')
    print(f'iOS {version} ({build})')
    ld = Launchd(root)
    tweak_launchd(ld, a.keep_commcenter)
    insert_dylibs(root, ld, a.insert_dylib)
    run_at_boot(root, ld, a.run_at_boot)
    ld.save()
    containers(root)
    activation(root, build, version)
    audio(root, a.hal_plugin)
    if a.system_apps:
        staged_apps(root)
    for o in a.overlay:
        overlay(root, o)
    merge_pref(root, 'com.apple.migration', {
        'LastSystemVersion': build,
        'DMUserDataDisposition': {'SyntheticDidUpgrade': False, 'buildVersion': build}})
    merge_pref(root, 'com.apple.springboard', {
        'BKNoWatchdogs': True,
        'FBLaunchWatchdogExceptions': {'com.apple.purplebuddy': 100.0},
        'MCForceShowCloudConfigurationUI': False})
    merge_pref(root, 'com.apple.purplebuddy', {
        'SetupDone': True, 'SetupFinishedAllSteps': True, 'SetupVersion': 11, 'daemonizeNeedsToRun': False})
    merge_pref(root, 'com.apple.purplebuddy.notbackedup', {
        k: False for k in ('ShouldRunDiagnosticsMiniBuddy', 'ShouldRunHSA2MiniBuddy',
                           'ShouldRunKeychainSyncMiniBuddy', 'ShouldRunMesaMiniBuddy',
                           'ShouldRunPaymentMiniBuddy', 'ShouldRunStandardMiniBuddy', 'SilentICDPUpgrade')})
    merge_pref(root, 'com.apple.managedconfiguration.notbackedup', {
        'LockdownActivationIndicatesCloudConfigurationAvailable': False})


if __name__ == '__main__':
    main()
