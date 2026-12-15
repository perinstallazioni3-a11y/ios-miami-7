#!/usr/bin/env python3
"""
Check the phone's usbmux (xnu step 0031, boot-arg veuxusbmux=1) from the computer, through the computer's usbmuxd:
list the devices it sees, open a connection to lockdownd (port 62078) on the phone and ask it QueryType and a few
values that need no pairing. Needs only usbmuxd running (no libimobiledevice).

  tools/usbmux-test.py            (list, then lockdownd on the first device)
  tools/usbmux-test.py --list     (list only)

Prints no identifiers of the phone (no serial, no UDID): only the values asked below.
"""
import plistlib
import socket
import struct
import sys

SOCK = "/var/run/usbmuxd"


def mux_msg(s, tag, d):
    body = plistlib.dumps(d)
    s.sendall(struct.pack("<IIII", 16 + len(body), 1, 8, tag) + body)
    hdr = b""
    while len(hdr) < 16:
        part = s.recv(16 - len(hdr))
        if not part:
            raise SystemExit("usbmuxd closed the connection")
        hdr += part
    length = struct.unpack("<IIII", hdr)[0]
    data = b""
    while len(data) < length - 16:
        data += s.recv(length - 16 - len(data))
    return plistlib.loads(data)


def base(kind):
    return {"MessageType": kind, "ClientVersionString": "veux-usbmux-test", "ProgName": "veux-usbmux-test"}


def lockdown(s, req):
    body = plistlib.dumps(req)
    s.sendall(struct.pack(">I", len(body)) + body)
    n = struct.unpack(">I", s.recv(4))[0]
    data = b""
    while len(data) < n:
        data += s.recv(n - len(data))
    return plistlib.loads(data)


def main():
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(SOCK)
    devs = mux_msg(s, 1, base("ListDevices")).get("DeviceList", [])
    print(f"usbmuxd sees {len(devs)} device(s)")
    for d in devs:
        p = d.get("Properties", {})
        print(f"  id {d.get('DeviceID')}: {p.get('ConnectionType')}, product {p.get('ProductID', 0):#06x}")
    s.close()
    if "--list" in sys.argv or not devs:
        return
    dev = devs[0]["DeviceID"]
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(SOCK)
    s.settimeout(10)
    port = 62078
    r = mux_msg(s, 2, dict(base("Connect"), DeviceID=dev, PortNumber=((port & 0xff) << 8) | (port >> 8)))
    print(f"connect to lockdownd (62078): result {r.get('Number')} (0 = connected)")
    if r.get("Number") != 0:
        return
    print("QueryType:", lockdown(s, {"Label": "veux", "Request": "QueryType"}).get("Type"))
    for key in ("ProductType", "ProductVersion", "DeviceClass"):
        print(f"{key}:", lockdown(s, {"Label": "veux", "Request": "GetValue", "Key": key}).get("Value"))


if __name__ == "__main__":
    main()
