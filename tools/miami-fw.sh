#!/usr/bin/env bash
# Copia dal TUO telefono (recovery di LineageOS, ADB attivo) i due firmware della GPU. Sola lettura.
set -euo pipefail
FW=${FW:-$HOME/veux/gpu}; mkdir -p "$FW"
adb root >/dev/null 2>&1 || true; sleep 3; timeout 30 adb wait-for-any-device
adb shell 'mkdir -p /tmp/v; s=$(getprop ro.boot.slot_suffix); mount -o ro /dev/block/mapper/vendor$s /tmp/v 2>/dev/null || mount /vendor 2>/dev/null; true'
list=$(adb shell 'find /tmp/v /vendor \( -name "a630_sqe.fw" -o -name "a615_zap.*" \) 2>/dev/null' | tr -d '\r')
echo "$list"
for f in $list; do adb pull "$f" "$FW/" >/dev/null; done
# file unico .mbn -> formato .mdt + .bNN che mkpayload si aspetta
if [ ! -f "$FW/a615_zap.mdt" ] && [ -f "$FW/a615_zap.mbn" ]; then
	python3 - "$FW/a615_zap" <<'PY'
import struct, sys
base = sys.argv[1]
d = open(base + '.mbn', 'rb').read()
phoff, = struct.unpack_from('<I', d, 0x1c)
size, num = struct.unpack_from('<HH', d, 0x2a)
for i in range(num):
    _, off, _, _, fsz = struct.unpack_from('<5I', d, phoff + i * size)
    if fsz:
        open('%s.b%02d' % (base, i), 'wb').write(d[off:off + fsz])
open(base + '.mdt', 'wb').write(d)
PY
fi
[ -f "$FW/a630_sqe.fw" ] && [ -f "$FW/a615_zap.mdt" ] || { echo "Firmware non trovato: mandami l'elenco qui sopra."; exit 1; }
echo "Firmware GPU in $FW"
