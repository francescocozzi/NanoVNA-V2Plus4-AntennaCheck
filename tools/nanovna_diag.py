#!/usr/bin/env python3
"""Reads the NanoVNA V2 identification registers (binary USB protocol).
f0 variant, f1 protocol version, f2 hardware revision, f3/f4 firmware version
(f3 = 0xff means the bootloader is running, not the firmware)."""
import sys, time, glob, tty
import serial

ports = sys.argv[1:] or glob.glob('/dev/cu.usbmodem*')
if not ports:
    print("No /dev/cu.usbmodem* port found: the device does not show up on USB.")
    sys.exit(1)
for p in ports:
    print("Port:", p)
    try:
        s = serial.Serial(p, timeout=0.2); tty.setraw(s.fd); s.read(4096)
        s.timeout = 2
        s.write(bytes(8))
        s.write(b"\x10\xf0\x10\xf1\x10\xf2\x10\xf3\x10\xf4")
        r = s.read(5)
        if len(r) != 5:
            print("  no answer (%d bytes): the firmware does not respond" % len(r)); continue
        print("  variant=%d protocol=%d hw_rev=%d fw=%d.%d" % tuple(r))
        print("  ->", "BOOTLOADER running" if r[3] == 0xff else "FIRMWARE running")
    except Exception as e:
        print("  error:", e)
