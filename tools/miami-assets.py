#!/usr/bin/env python3
"""Trova (o estrae dall'IPSW) i due file iOS che servono, senza programmi esterni.

  miami-assets.py [--dir CARTELLA_EXTRA ...]

Produce:
  research/ipsw-x/d22ap.adt            device tree dell'iPhone X, tolto dal suo involucro IM4P
  research/ipsw-x/applelogo.im4p       logo Apple mostrato all'avvio

Dove cerca (profondita' massima 4, cartelle nascoste escluse): ~/veux, ~/Downloads, la home, la cartella
corrente e le --dir. Accetta:
  - gli IPSW iPhone10,3 (meglio 16.7.16 / 20H392): ne legge DeviceTree.d22ap.im4p e applelogo@3x~iphone.im4p;
  - oppure i due file gia' estratti (DeviceTree.d22ap.im4p, applelogo@3x~iphone.im4p);
  - oppure un d22ap.adt gia' pronto.
"""
import os, sys, zipfile, shutil

OUT = "research/ipsw-x"
DT_NAME = "DeviceTree.d22ap.im4p"
LOGO_NAME = "applelogo@3x~iphone.im4p"


def tlv(b, o):
    tag = b[o]; o += 1
    n = b[o]; o += 1
    if n & 0x80:
        k = n & 0x7F
        n = int.from_bytes(b[o:o + k], "big"); o += k
    return tag, o, o + n


def im4p_payload(data):
    tag, s, e = tlv(data, 0)
    if tag != 0x30:
        sys.exit("non e' un file IM4P")
    items, o = [], s
    while o < e:
        t, s2, e2 = tlv(data, o)
        items.append((t, s2, e2)); o = e2
    if len(items) < 4 or data[items[0][1]:items[0][2]] != b"IM4P":
        sys.exit("non e' un file IM4P")
    payload = data[items[3][1]:items[3][2]]
    if any(t == 0x30 for t, _, _ in items[4:]) or payload[:3] == b"bvx":
        sys.exit("il device tree e' compresso: serve il programma 'ipsw' (ipsw img4 im4p extract)")
    return payload


def walk(roots, maxdepth=4):
    seen = set()
    for r in roots:
        r = os.path.abspath(os.path.expanduser(r))
        if not os.path.isdir(r):
            continue
        base = r.rstrip(os.sep).count(os.sep)
        for d, dirs, files in os.walk(r):
            if d.count(os.sep) - base >= maxdepth:
                dirs[:] = []
            dirs[:] = [x for x in dirs if not x.startswith(".") and x not in ("node_modules", "snap")]
            for f in files:
                p = os.path.join(d, f)
                if p not in seen:
                    seen.add(p); yield p


def main():
    extra = [a for a in sys.argv[2:]] if len(sys.argv) > 2 and sys.argv[1] == "--dir" else []
    roots = ["~/veux", "~/Downloads", "~", ".", *extra]
    os.makedirs(OUT, exist_ok=True)
    adt, logo = os.path.join(OUT, "d22ap.adt"), os.path.join(OUT, "applelogo.im4p")
    dt_data = logo_data = None
    if os.path.exists(adt) and os.path.exists(logo):
        print("File iOS gia' pronti in", OUT); return
    ipsws = []
    for p in walk(roots):
        n = os.path.basename(p)
        if n == DT_NAME and dt_data is None:
            dt_data = open(p, "rb").read(); print("trovato", p)
        elif n == LOGO_NAME and logo_data is None:
            logo_data = open(p, "rb").read(); print("trovato", p)
        elif n.lower().endswith(".ipsw") and "iPhone10,3" in n:
            ipsws.append(p)
        elif n == "d22ap.adt" and not os.path.exists(adt) and os.path.abspath(p) != os.path.abspath(adt):
            shutil.copy(p, adt); print("trovato", p)
    ipsws.sort(key=lambda p: ("20H392" not in p, p))
    for z in ipsws:
        if dt_data and logo_data:
            break
        try:
            with zipfile.ZipFile(z) as zf:
                names = {os.path.basename(n): n for n in zf.namelist()}
                if dt_data is None and DT_NAME in names:
                    dt_data = zf.read(names[DT_NAME]); print("estratto dall'IPSW", z)
                if logo_data is None and LOGO_NAME in names:
                    logo_data = zf.read(names[LOGO_NAME])
        except zipfile.BadZipFile:
            print("IPSW incompleto o rovinato, lo salto:", z)
    if not os.path.exists(adt):
        if dt_data is None:
            sys.exit(MISSING)
        open(adt, "wb").write(im4p_payload(dt_data))
        if b"compatible" not in open(adt, "rb").read(512):
            os.remove(adt); sys.exit("il device tree estratto non sembra valido")
    if logo_data is None:
        sys.exit(MISSING)
    open(logo, "wb").write(logo_data)
    print("Pronti:", adt, logo)


MISSING = """Non trovo i file iOS. Mettine uno di questi in ~/veux/ (o in ~/Downloads):
  1) l'IPSW dell'iPhone X, "iPhone10,3,iPhone10,6_16.7.16_20H392_Restore.ipsw" (da ipsw.me, iPhone X, 16.7.16), oppure
  2) i due file estratti dall'IPSW: DeviceTree.d22ap.im4p e applelogo@3x~iphone.im4p (cartella Firmware/all_flash).
Poi rilancia lo script."""

if __name__ == "__main__":
    main()
