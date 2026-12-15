#!/usr/bin/env python3
"""Pack an xnu kernel Mach-O + ADT into the payload the veux shim boots.

  mkpayload.py KERNEL ADT OUT [--cmdline "..."] [--ramdisk IMAGE]

The kernel is linked as a PIE with LC_DYLD_CHAINED_FIXUPS. Nobody else
(no kmutil, no iBoot) resolves those for us, and xnu only rebases static
kernelcaches itself, so the chains are walked here and every pointer is
rewritten to its unslid target. The shim then only copies flat segments.

Payload layout (little endian, all offsets from payload start):
  0x000  char  magic[8] = "VEUXXNU"
  0x008  u32   version = 1, nsegs
  0x010  u64   virt_base      kernel VA that maps to phys_base
  0x018  u64   entry_va       LC_UNIXTHREAD pc
  0x020  u64   adt_off, adt_size
  0x030  u64   kernel_end_va  end of the highest segment (page aligned)
  0x038  u64   phys_base      kernel-managed RAM (same values as the ADT's dram-base/size)
  0x040  u64   mem_size
  0x048  char  cmdline[608]
  0x2a8  seg[nsegs] { u64 vmaddr, vmsize, file_off(in payload), file_size }

--ramdisk appends IMAGE as one more segment right after the kernel and moves
kernel_end past it, so the shim needs no changes: the image lands below the
ADT and boot_args, inside topOfKernelData (never handed to the VM), and the
ADT gets /chosen/memory-map "RAMDisk" = <phys, size> for IOFindBSDRoot to
turn into md0 (boot with rd=md0).
"""
import argparse, os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import adt  # noqa: E402

LC_SEGMENT_64, LC_UNIXTHREAD, LC_DYLD_CHAINED_FIXUPS = 0x19, 0x5, 0x80000034
PAGE = 0x4000
BOOT_LINE_LENGTH = 608
CMDLINE = 0x48
SEG_TABLE = CMDLINE + BOOT_LINE_LENGTH	# 0x2a8


def parse_macho(buf):
    magic, cputype, cpusub, ftype, ncmds, sizeofcmds, flags, _ = struct.unpack_from('<8I', buf, 0)
    assert magic == 0xfeedfacf, 'not a 64-bit Mach-O'
    segs, entry, fixups = [], None, None
    off = 32
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', buf, off)
        if cmd == LC_SEGMENT_64:
            name = buf[off + 8:off + 24].split(b'\0')[0].decode()
            vmaddr, vmsize, fileoff, filesize = struct.unpack_from('<4Q', buf, off + 24)
            segs.append(dict(name=name, vmaddr=vmaddr, vmsize=vmsize, fileoff=fileoff, filesize=filesize))
        elif cmd == LC_UNIXTHREAD:
            flavor, count = struct.unpack_from('<II', buf, off + 8)
            # arm_thread_state64: x0..x28, fp, lr, sp, pc, cpsr
            entry, = struct.unpack_from('<Q', buf, off + 16 + 32 * 8)
        elif cmd == LC_DYLD_CHAINED_FIXUPS:
            fixups = struct.unpack_from('<II', buf, off + 8)	# dataoff, datasize
        off += size
    return dict(cputype=cputype, cpusub=cpusub & 0xff, segs=segs, entry=entry, fixups=fixups)


def apply_chained_fixups(buf, m):
    """Rewrite every chained rebase in buf (the whole file) to its plain target VA."""
    if not m['fixups']:
        return 0
    data_off, _ = m['fixups']
    _, starts_off, _, _, imports_count, _, _ = struct.unpack_from('<7I', buf, data_off)
    assert imports_count == 0, 'kernel has binds; only rebases are supported'
    image_base = m['segs'][0]['vmaddr']		# __TEXT, holds the mach header
    seg_count, = struct.unpack_from('<I', buf, data_off + starts_off)
    nfix = 0
    for i in range(seg_count):
        seg_info, = struct.unpack_from('<I', buf, data_off + starts_off + 4 + 4 * i)
        if not seg_info:
            continue
        base = data_off + starts_off + seg_info
        size, page_size, fmt, seg_offset, max_valid, page_count = struct.unpack_from('<IHHQIH', buf, base)
        starts = struct.unpack_from('<%dH' % page_count, buf, base + 22)
        seg = m['segs'][i]
        for p, start in enumerate(starts):
            if start == 0xffff:
                continue
            assert not start & 0x8000, 'DYLD_CHAINED_PTR_START_MULTI not supported'
            loc = seg['fileoff'] + p * page_size + start
            while True:
                raw, = struct.unpack_from('<Q', buf, loc)
                target, nxt, stride = decode(raw, fmt, image_base)
                struct.pack_into('<Q', buf, loc, target)
                nfix += 1
                if not nxt:
                    break
                loc += nxt * stride
    return nfix


def decode(raw, fmt, image_base):
    """Return (unslid target VA, next, stride) for one chained pointer."""
    if fmt in (2, 6):		# DYLD_CHAINED_PTR_64 / _64_OFFSET
        assert not raw >> 63, 'bind in kernel'
        target = raw & ((1 << 36) - 1)
        high8 = (raw >> 36) & 0xff
        nxt = (raw >> 51) & 0xfff
        if fmt == 6:
            target += image_base
        return target | (high8 << 56), nxt, 4
    if fmt == 8:		# DYLD_CHAINED_PTR_64_KERNEL_CACHE
        target = raw & ((1 << 30) - 1)
        nxt = (raw >> 51) & 0xfff
        return image_base + target, nxt, 4
    if fmt in (1, 7, 9, 12):	# arm64e variants (stock VMAPPLE kernel only; PAC is not re-signed)
        auth = raw >> 63
        nxt = (raw >> 51) & 0x7ff
        stride = 4 if fmt in (7, 12) else 8
        if auth:
            target = raw & 0xffffffff
        else:
            target = raw & ((1 << 43) - 1)
            target |= ((raw >> 43) & 0xff) << 56
        if fmt in (7, 9, 12) or auth:
            target += image_base
        return target, nxt, stride
    raise ValueError(f'unsupported chained pointer format {fmt}')


def add_ramdisk_to_adt(adt_blob, phys, size):
    """Return the ADT with /chosen/memory-map RAMDisk = <phys, size> (two uintptr_t)."""
    root, _ = adt.parse(adt_blob)
    chosen = next(c for c in root.children if c.name == 'chosen')
    mmap = next(c for c in chosen.children if c.name == 'memory-map')
    assert mmap.prop('RAMDisk') is None, 'ADT already has a RAMDisk'
    mmap.props.append(('RAMDisk', 0, struct.pack('<2Q', phys, size)))
    return adt.serialize(root)


def add_logo_to_adt(adt_blob, logo_path):
    """Return the ADT with /veux-fbcon boot-logo = <u32 w, u32 h, one brightness byte per pixel>,
    from Apple's boot logo (applelogo@3x~iphone.im4p of the user's own IPSW, or its payload)."""
    import ibootim
    data = open(logo_path, 'rb').read()
    if data[:8] != b'iBootIm\0':
        data, _ = adt.im4p_payload(data)
    fmt, w, h, px, _ = ibootim.decode(data)
    if fmt == 'grey':	# pairs (grey, mask); the apple is where the mask is 0
        img = bytes((px[2 * i] * (255 - px[2 * i + 1])) // 255 for i in range(w * h))
    else:		# argb
        img = bytes((px[4 * i + 1] * px[4 * i]) // 255 for i in range(w * h))
    root, _ = adt.parse(adt_blob)

    def find(n):
        if n.name == 'veux-fbcon':
            return n
        for c in n.children:
            r = find(c)
            if r:
                return r
    fb = find(root)
    assert fb is not None, 'ADT has no veux-fbcon node'
    fb.props.append(('boot-logo', 0, struct.pack('<II', w, h) + img))
    return adt.serialize(root)


def add_gpu_sqe_to_adt(adt_blob, fw_path):
    """Return the ADT with /chosen veux-gpu-sqe = the Adreno SQE microcode (a630_sqe.fw from
    the phone's own vendor partition; it is never committed). Used by veuxgpu=4."""
    data = open(fw_path, 'rb').read()
    assert 8 <= len(data) <= 256 * 1024, 'unexpected SQE firmware size'
    root, _ = adt.parse(adt_blob)
    chosen = next(c for c in root.children if c.name == 'chosen')
    chosen.props.append(('veux-gpu-sqe', 0, data))
    return adt.serialize(root)


def join_mdt(mdt_path):
    """The split Qualcomm firmware (NAME.mdt: ELF header, program headers and hash; NAME.bNN: one
    file per segment) joined back into one ELF image, each segment at its file offset, as Linux's
    qcom_mdt_load reads it."""
    import struct
    mdt = open(mdt_path, 'rb').read()
    assert mdt[:4] == b'\x7fELF' and mdt[4] == 1, 'expected a 32-bit ELF .mdt'
    phoff, = struct.unpack_from('<I', mdt, 0x1c)
    phentsize, phnum = struct.unpack_from('<HH', mdt, 0x2a)
    segs = [struct.unpack_from('<8I', mdt, phoff + i * phentsize) for i in range(phnum)]
    size = max(len(mdt), max(off + fsz for _, off, _, _, fsz, _, _, _ in segs))
    out = bytearray(size)
    out[:len(mdt)] = mdt
    base = mdt_path[:-4]
    for i, (_, off, _, _, fsz, _, _, _) in enumerate(segs):
        if fsz == 0:
            continue
        part = '%s.b%02d' % (base, i)
        data = open(part, 'rb').read()
        assert len(data) == fsz, part + ': size differs from its program header'
        out[off:off + fsz] = data
    return bytes(out)


def add_gpu_zap_to_adt(adt_blob, mdt_path):
    """Return the ADT with /chosen veux-gpu-zap = the GPU zap shader (a615_zap.mdt/.bNN from the
    phone's own vendor partition, joined; never committed). veux_gpu.c has TrustZone load it."""
    data = join_mdt(mdt_path)
    assert len(data) <= 256 * 1024, 'unexpected zap firmware size'
    root, _ = adt.parse(adt_blob)
    chosen = next(c for c in root.children if c.name == 'chosen')
    chosen.props.append(('veux-gpu-zap', 0, data))
    return adt.serialize(root)


def add_adsp_fw_to_adt(adt_blob, mdt_path):
    """Return the ADT with /chosen veux-adsp-fw = the ADSP firmware (image/adsp.mdt/.bNN from the
    phone's own modem partition, joined; never committed). veuxadsp=1 has TrustZone start it."""
    data = join_mdt(mdt_path)
    assert len(data) <= 64 * 1024 * 1024, 'unexpected ADSP firmware size'
    root, _ = adt.parse(adt_blob)
    chosen = next(c for c in root.children if c.name == 'chosen')
    chosen.props.append(('veux-adsp-fw', 0, data))
    return adt.serialize(root)


# Synthetic identity, not any real device's: iBoot fills these from the phone's syscfg on an
# iPhone. XNU publishes serial-number as IOPlatformSerialNumber (IOPlatformExpert.cpp);
# MobileGestalt reads it and the others for Settings > General > About. Model and region are
# an iPhone X's (iPhone10,3, A1901), which is the userland identity the ADT already gives.
DEFAULT_SERIAL = 'VEUX00000000'
IDENTITY = {
    'model-number': 'MQA52',
    'region-info': 'LL/A',
    'regulatory-model-number': 'A1901',
}


def add_identity_to_adt(adt_blob, serial):
    """Return the ADT with root serial-number, mlb-serial-number, model-number, region-info and
    regulatory-model-number, each only if the ADT does not have it already."""
    root, _ = adt.parse(adt_blob)
    have = {name for name, _, _ in root.props}
    props = dict(IDENTITY)
    props['serial-number'] = serial
    props['mlb-serial-number'] = serial
    for name, value in props.items():
        if name not in have:
            root.props.append((name, 0, value.encode() + b'\0'))
    return adt.serialize(root)


def add_flashlight_to_adt(adt_blob):
    """Return the ADT with /product/camera flash = 1, as the iPhone X's own tree has it.
    MobileGestalt's camera-flash comes from it, and Control Center shows its flashlight button
    only with it. The light itself is the kernel's (sysctl kern.veux_torch)."""
    root, _ = adt.parse(adt_blob)
    product = next((c for c in root.children if c.name == 'product'), None)
    if product is None:
        print('warning: no /product node, no flashlight', file=sys.stderr)
        return adt_blob
    camera = next((c for c in product.children if c.name == 'camera'), None)
    if camera is None:
        camera = adt.Node()
        camera.props.append(('name', 0, b'camera\0'))
        product.children.append(camera)
    if camera.prop('flash') is None:
        camera.props.append(('flash', 0, struct.pack('<I', 1)))
    return adt.serialize(root)


def adt_dram(adt_blob):
    """Kernel-managed RAM <base, size> from the ADT's /chosen dram-base/dram-size."""
    root, _ = adt.parse(adt_blob)
    chosen = next(c for c in root.children if c.name == 'chosen')
    return (struct.unpack('<Q', chosen.prop('dram-base'))[0],
            struct.unpack('<Q', chosen.prop('dram-size'))[0])


def build(kernel_path, adt_path, cmdline, ramdisk_path=None, logo_path=None, gpufw_path=None,
          serial=DEFAULT_SERIAL, flashlight=False, zapfw_path=None, adspfw_path=None):
    buf = bytearray(open(kernel_path, 'rb').read())
    m = parse_macho(buf)
    nfix = apply_chained_fixups(buf, m)
    segs = [s for s in m['segs'] if s['vmsize']]
    text = m['segs'][0]
    assert text['name'] == '__TEXT' and text['fileoff'] == 0
    # virt_base: 32MB (16K-granule L2 block) below the mach header, so start.s's
    # block mapping that starts at the header's block begins exactly at phys_base.
    virt_base = text['vmaddr'] & ~(0x2000000 - 1)
    kernel_end = max(s['vmaddr'] + s['vmsize'] for s in segs)
    kernel_end = (kernel_end + PAGE - 1) & ~(PAGE - 1)

    adt_blob = open(adt_path, 'rb').read()
    if logo_path:
        adt_blob = add_logo_to_adt(adt_blob, logo_path)
    if gpufw_path:
        adt_blob = add_gpu_sqe_to_adt(adt_blob, gpufw_path)
    if zapfw_path:
        adt_blob = add_gpu_zap_to_adt(adt_blob, zapfw_path)
    if adspfw_path:
        adt_blob = add_adsp_fw_to_adt(adt_blob, adspfw_path)
    adt_blob = add_identity_to_adt(adt_blob, serial)
    if flashlight:
        adt_blob = add_flashlight_to_adt(adt_blob)
    # The ADT decides where the kernel's RAM is (mkadt.py --highmem).
    PHYS_BASE, MEM_SIZE = adt_dram(adt_blob)
    pieces = [(s['vmaddr'], s['vmsize'], buf[s['fileoff']:s['fileoff'] + s['filesize']]) for s in segs]
    ramdisk = None
    if ramdisk_path:
        image = open(ramdisk_path, 'rb').read()
        rd_size = (len(image) + PAGE - 1) & ~(PAGE - 1)
        rd_va = kernel_end
        kernel_end = rd_va + rd_size
        rd_pa = rd_va - virt_base + PHYS_BASE
        pieces.append((rd_va, rd_size, image))
        adt_blob = add_ramdisk_to_adt(adt_blob, rd_pa, rd_size)
        ramdisk = (hex(rd_pa), hex(rd_size))

    hdr_size = SEG_TABLE + 32 * len(pieces)
    out = bytearray(hdr_size)
    seg_table = []
    for vmaddr, vmsize, data in pieces:
        off = len(out)
        out += data
        out += b'\0' * (-len(out) & 0xf)
        seg_table.append((vmaddr, vmsize, off, len(data)))
    adt_off = len(out)
    out += adt_blob
    out += b'\0' * (-len(out) & 0xf)

    struct.pack_into('<8sII', out, 0, b'VEUXXNU', 1, len(pieces))
    struct.pack_into('<7Q', out, 0x10, virt_base, m['entry'], adt_off, len(adt_blob), kernel_end,
                     PHYS_BASE, MEM_SIZE)
    cl = cmdline.encode()[:BOOT_LINE_LENGTH - 1]
    out[CMDLINE:CMDLINE + len(cl)] = cl
    for i, t in enumerate(seg_table):
        struct.pack_into('<4Q', out, SEG_TABLE + 32 * i, *t)
    info = dict(cputype=hex(m['cputype']), cpusub=m['cpusub'], fixups=nfix, virt_base=hex(virt_base),
                entry=hex(m['entry']), kernel_end=hex(kernel_end), ramdisk=ramdisk, size=len(out),
                segs=[(s['name'], hex(s['vmaddr']), hex(s['vmsize'])) for s in segs])
    return bytes(out), info


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('kernel'); ap.add_argument('adt'); ap.add_argument('out')
    ap.add_argument('--cmdline', default='debug=0xc serial=3 cpus=1 keepsyms=1')
    ap.add_argument('--ramdisk', help='root image for md0 (boot with rd=md0)')
    ap.add_argument('--logo', help="Apple's boot logo (applelogo@3x~iphone.im4p from the IPSW), drawn at boot")
    ap.add_argument('--gpufw', help="the phone's a630_sqe.fw (vendor partition), for veuxgpu=4")
    ap.add_argument('--zapfw', help="the phone's a615_zap.mdt (vendor partition; its .bNN files next to "
                    "it): the GPU zap shader TrustZone loads, so the GPU leaves secure mode")
    ap.add_argument('--adspfw', help="the phone's image/adsp.mdt (modem partition; its .bNN files next to "
                    "it): the ADSP firmware TrustZone starts with veuxadsp=1")
    ap.add_argument('--serial', default=DEFAULT_SERIAL,
                    help='serial number iOS shows in Settings > General > About (default %(default)s, synthetic)')
    ap.add_argument('--flashlight', action='store_true',
                    help="tell iOS the camera has a flash: Control Center's flashlight button. It lights the torch only with "
                         "userland/veuxtorch loaded into SpringBoard, which the root build no longer installs")
    a = ap.parse_args()
    blob, info = build(a.kernel, a.adt, a.cmdline, a.ramdisk, a.logo, a.gpufw, a.serial, a.flashlight, a.zapfw, a.adspfw)
    open(a.out, 'wb').write(blob)
    for k, v in info.items():
        if k != 'segs':
            print(f'{k}: {v}')
    for s in info['segs']:
        print('  ', *s)
