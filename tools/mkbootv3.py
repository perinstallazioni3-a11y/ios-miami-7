#!/usr/bin/env python3
"""Boot image v3 senza mkbootimg (il pacchetto Ubuntu/Debian e' rotto: manca il modulo gki).

  mkbootv3.py KERNEL RAMDISK OUT [--cmdline STR]
  mkbootv3.py --verify IMAGE PAYLOAD      controlla che PAYLOAD sia dentro il ramdisk di IMAGE

Formato (boot_img_hdr_v3, tutto little endian, pagine da 4096):
  0x00 "ANDROID!"  0x08 kernel_size  0x0c ramdisk_size  0x10 os_version  0x14 header_size(4096)
  0x18 reserved[4]  0x28 header_version(3)  0x2c cmdline[1536]  poi kernel e ramdisk, ognuno allineato a 4096.
"""
import argparse, struct, sys

PAGE = 4096


def pad(b):
    return b + b"\0" * (-len(b) % PAGE)


def os_version(a, b, c, year, month):
    return ((a << 14 | b << 7 | c) << 11) | ((year - 2000) << 4) | month


def build(kernel, ramdisk, cmdline):
    cmd = cmdline.encode()
    if len(cmd) >= 1536:
        sys.exit("cmdline troppo lunga")
    hdr = b"ANDROID!" + struct.pack("<IIII4II", len(kernel), len(ramdisk), os_version(15, 0, 0, 2025, 9),
                                    PAGE, 0, 0, 0, 0, 3)
    hdr += cmd.ljust(1536, b"\0")
    assert len(hdr) <= PAGE
    return pad(hdr) + pad(kernel) + pad(ramdisk)


def parse(img):
    if img[:8] != b"ANDROID!":
        sys.exit("non e' un boot image Android")
    ksz, rsz, osv, hsz = struct.unpack_from("<IIII", img, 8)
    ver = struct.unpack_from("<I", img, 0x28)[0]
    if ver != 3 or hsz != PAGE:
        sys.exit("header version %d, atteso 3" % ver)
    koff = PAGE
    roff = koff + len(pad(b"\0" * ksz))
    return img[koff:koff + ksz], img[roff:roff + rsz]


if __name__ == "__main__":
    if len(sys.argv) > 1 and sys.argv[1] == "--verify":
        _, _, image, payload = sys.argv
        _, rd = parse(open(image, "rb").read())
        pl = open(payload, "rb").read()
        if pl not in rd:
            sys.exit("ERRORE: il payload non e' nel ramdisk dell'immagine")
        print("Immagine ok: %s (payload %d MB nel ramdisk)" % (image, len(pl) >> 20))
        sys.exit(0)
    ap = argparse.ArgumentParser()
    ap.add_argument("kernel"); ap.add_argument("ramdisk"); ap.add_argument("out")
    ap.add_argument("--cmdline", default="console=null")
    a = ap.parse_args()
    open(a.out, "wb").write(build(open(a.kernel, "rb").read(), open(a.ramdisk, "rb").read(), a.cmdline))
