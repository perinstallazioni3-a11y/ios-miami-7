#!/usr/bin/env python3
"""Decode an iBootIm image (iBoot's boot logo format): lzss, grey+alpha or argb."""
import struct, sys

def lzss(src, fill):
    N, F, TH = 4096, 18, 2
    buf = bytearray([fill]) * N
    r = N - F
    out = bytearray()
    i = 0
    flags = 0
    while i < len(src):
        flags >>= 1
        if not (flags & 0x100):
            flags = src[i] | 0xff00
            i += 1
            if i >= len(src):
                break
        if flags & 1:
            c = src[i]; i += 1
            out.append(c); buf[r] = c; r = (r + 1) & (N - 1)
        else:
            if i + 1 >= len(src):
                break
            a, b = src[i], src[i + 1]; i += 2
            pos = a | ((b & 0xf0) << 4)
            ln = (b & 0x0f) + TH
            for k in range(ln + 1):
                c = buf[(pos + k) & (N - 1)]
                out.append(c); buf[r] = c; r = (r + 1) & (N - 1)
    return bytes(out)

def decode(data):
    assert data[:8] == b'iBootIm\0', 'not an iBootIm'
    comp, fmt = data[12:16][::-1], data[16:20][::-1]
    w, h = struct.unpack_from('<HH', data, 20)
    bpp = {b'grey': 2, b'argb': 4}[fmt]
    assert comp == b'lzss', comp
    for fill in (0x20, 0x00):
        px = lzss(data[0x40:], fill)
        if len(px) >= w * h * bpp:
            return fmt.decode(), w, h, px[:w * h * bpp], fill
    raise SystemExit('size mismatch: %d vs %d' % (len(px), w * h * bpp))

if __name__ == '__main__':
    fmt, w, h, px, fill = decode(open(sys.argv[1], 'rb').read())
    print(fmt, w, h, len(px), 'fill', hex(fill))
    if len(sys.argv) > 2:
        with open(sys.argv[2], 'wb') as f:  # PGM preview of the grey channel
            f.write(b'P5 %d %d 255\n' % (w, h))
            f.write(bytes(px[i * 2] for i in range(w * h)) if fmt == 'grey' else bytes(px[i * 4 + 1] for i in range(w * h)))
