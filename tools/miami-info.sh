#!/usr/bin/env bash
# miami-info.sh: raccoglie i dati del touch dal Motorola Edge 30 Neo. Non flasha e non cancella nulla.
#   bash miami-info.sh        col telefono gia' nella recovery di LineageOS
# Risultato: miami-dati.txt (da incollare in chat) e miami-completo/ (resta sul PC).
set -u
command -v adb >/dev/null && command -v python3 >/dev/null ||
	{ echo "Servono adb e python3 (sudo apt install adb python3)"; exit 1; }
D=miami-completo; mkdir -p "$D"; rm -f "$D"/*

echo "[1/2] cerco il telefono"
echo "Sul telefono, se non l'hai gia' fatto: Advanced -> Enable ADB (tasti volume e Power)."
echo 'NON scegliere "Factory reset" o "Format data": cancellerebbe iOS.'
ok=0
for _ in $(seq 1 100); do
	adb devices | grep -qE '[[:space:]](recovery|device)$' && { ok=1; break; }
	sleep 3
done

sh_() { timeout 60 adb shell "$1" 2>&1 | tr -d '\r'; }
if [ $ok = 1 ]; then
	echo "[2/2] leggo (sola lettura)"
	timeout 20 adb root >/dev/null 2>&1; sleep 3; timeout 30 adb wait-for-any-device 2>/dev/null
	sh_ 'id; uname -a; getprop ro.lineage.version' >"$D/sistema.txt"
	sh_ 'dmesg' >"$D/dmesg.txt"
	sh_ 'mount -t debugfs debugfs /sys/kernel/debug 2>/dev/null; cat /sys/kernel/debug/gpio' >"$D/gpio.txt"
	sh_ 'for f in /sys/kernel/debug/pinctrl/*/pinmux-pins /sys/kernel/debug/pinctrl/*/pinconf-pins; do echo "== $f"; cat $f; done' >"$D/pinctrl.txt"
	sh_ 'cat /sys/kernel/debug/regulator/regulator_summary' >"$D/regulator.txt"
	sh_ 'for n in $(find /proc/device-tree/ -type d -iname "*goodix*"); do echo "== $n"; for p in $n/*; do [ -f $p ] && echo "${p##*/}: $(od -An -tx1 -N64 $p | tr "\n" " ")"; done; done' >"$D/dt-touch.txt"
	sh_ 'lsmod; ls /sys/bus/spi/devices; for d in /sys/bus/spi/devices/*; do echo "$d $(cat $d/modalias)"; done; cat /proc/bus/input/devices' >"$D/driver.txt"
	# log di iOS: ultimi 1025 blocchi da 4 KiB di userdata
	dev=$(sh_ 'readlink -f /dev/block/by-name/userdata || readlink -f /dev/block/bootdevice/by-name/userdata' | tail -1)
	bytes=$(sh_ "blockdev --getsize64 $dev" | tail -1)
	if [[ $dev == /dev/block/* && $bytes =~ ^[0-9]+$ ]]; then
		timeout 120 adb exec-out "dd if=$dev bs=4096 skip=$((bytes / 4096 - 1025)) count=1025 2>/dev/null" >"$D/ios-log.bin"
	fi
else
	{ echo "adb non vede il telefono. Controlla cavo e Enable ADB, poi rilancia. Stato:"; adb devices; exit 1; }
fi

python3 - "$D" <<'PY'
import os, re, struct, sys
d = sys.argv[1]
def read(n):
    p = os.path.join(d, n)
    return open(p, errors='replace').read() if os.path.exists(p) else ''
def clean(t):
    t = re.sub(r'(?im)^.*(serial|imei|meid|iccid|imsi|\buid\b|\bmac\b|wifimac|btmac|unlock_data|cid_prov).*$', '[riga rimossa]', t)
    t = re.sub(r'\b(?:[0-9a-fA-F]{2}[:-]){5}[0-9a-fA-F]{2}\b', '[mac]', t)
    return re.sub(r'\b\d{14,20}\b', '[numero]', t)
def pick(t, rx, n):
    return '\n'.join([l for l in t.splitlines() if re.search(rx, l, re.I)][-n:])
ios = 'non letto'
p = os.path.join(d, 'ios-log.bin')
if os.path.exists(p):
    b = open(p, 'rb').read()
    if len(b) > 4096 and b[:8].rstrip(b'\0') in (b'VEUXLOG', b'SWEETLOG'):
        _, _, size, total, _ = struct.unpack_from('<8sIIQQ', b, 0)
        ring = b[4096:4096 + size]
        s = total % size if size and total > size else 0
        ios = (ring[s:] + ring[:s] if total > size else ring[:total]).decode('utf-8', 'replace')
        open(os.path.join(d, 'ios-log.txt'), 'w').write(ios)
    else:
        ios = 'intestazione del log non trovata'
pins = r'(gpio|pin )\s*(0|1|2|3|21|22|134|135|136)\b'
parts = [
 ('sistema', read('sistema.txt')[-400:]),
 ('iOS: righe touch', pick(ios, r'VEUX TOUCH|veuxtouch|boot.?args|panic', 80)),
 ('iOS: GPU e CPU', pick(ios, r'VEUX (GPU|HKGPU)', 80) + '\n' + pick(ios, r'VEUX CPUFREQ', 3)),
 ('iOS: ultime righe', '\n'.join(ios.splitlines()[-25:])),
 ('linux: dmesg touch', pick(read('dmesg.txt'), r'goodix|brl|gtp|touch|spi', 50)),
 ('linux: gpio', pick(read('gpio.txt'), pins, 20)),
 ('linux: pinctrl', pick(read('pinctrl.txt'), pins, 30)),
 ('linux: regolatori', pick(read('regulator.txt'), r'touch|goodix|ts_|avdd|iovdd|gpio13[56]', 20)),
 ('device tree touch', read('dt-touch.txt')[:2500]),
 ('driver', pick(read('driver.txt'), r'goodix|brl|spi|touch|_ts', 25)),
]
out = ''.join(f'===== {t} =====\n{clean(x).strip() or "(vuoto)"}\n' for t, x in parts)
out = '\n'.join(l[:220] for l in out.splitlines())
open('miami-dati.txt', 'w').write(out + '\n')
PY
echo "Fatto: incolla in chat il contenuto di miami-dati.txt ($(wc -l <miami-dati.txt) righe)."
echo "Per uscire dalla recovery tieni premuto Power."
