#!/usr/bin/env python3
"""Send one command to veuxsh on the phone (userland/veuxsh, over the USB network) and print the answer.

  tools/veuxsh.py ps
  tools/veuxsh.py run /usr/local/bin/veuxgputest
  tools/veuxsh.py put /private/var/veux/prog 755 < prog      (the file on standard input)
  tools/veuxsh.py reboot fastboot

The phone needs boot-arg veuxsh=1 and the USB network up (tools-local usb-net.sh or an nmcli profile with
192.168.7.1/24 on the phone's interface).
"""
import socket
import sys

HOST, PORT = '192.168.7.2', 5142

if len(sys.argv) < 2:
    sys.exit(__doc__)
cmd = ' '.join(sys.argv[1:])
with socket.create_connection((HOST, PORT), timeout=10) as s:
    s.sendall(cmd.encode() + b'\n')
    if sys.argv[1] == 'put':
        while chunk := sys.stdin.buffer.read(65536):
            s.sendall(chunk)
    s.shutdown(socket.SHUT_WR)
    s.settimeout(60)
    try:
        while data := s.recv(65536):
            sys.stdout.buffer.write(data)
            sys.stdout.flush()
    except (ConnectionResetError, TimeoutError):
        pass   # reboot: the phone goes away mid-answer
