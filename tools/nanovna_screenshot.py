#!/usr/bin/env python3
"""Captures the NanoVNA V2 screen over USB and saves it as PNG.

Usage:  python3 tools/nanovna_screenshot.py [file.png] [port]
Only pyserial is needed: the PNG is written with the standard library.
The instrument must be running the firmware (not the bootloader).
"""
import glob, struct, sys, time, tty, zlib
import serial

out = sys.argv[1] if len(sys.argv) > 1 else time.strftime("nanovna-%Y%m%d-%H%M%S.png")
ports = sys.argv[2:] or sorted(glob.glob('/dev/cu.usbmodem*'))
if not ports:
    sys.exit("No /dev/cu.usbmodem* port found.")

s = serial.Serial(ports[0], timeout=0.2)
tty.setraw(s.fd)
s.read(65536)                     # flush
s.write(bytes(8))                 # protocol to a known state
s.write(bytes([0x20, 0xee, 0x00]))  # write register 0xee: capture
s.timeout = 10
meta = s.read(5)
if len(meta) != 5:
    sys.exit("No answer: is the firmware running? (the bootloader cannot capture)")
w, h, fmt = struct.unpack('<HHB', meta)
if fmt != 16 or not (0 < w <= 1024 and 0 < h <= 1024):
    sys.exit("Unexpected header: %dx%d format %d" % (w, h, fmt))
data = s.read(w * h * 2)
if len(data) != w * h * 2:
    sys.exit("Incomplete data: %d of %d bytes" % (len(data), w * h * 2))

def expand(v, bits):            # 5 or 6 bits -> full 8 bits
    return (v << (8 - bits)) | (v >> (2 * bits - 8))

rows = bytearray()
for y in range(h):
    rows.append(0)              # PNG filter: none
    line = data[y * w * 2:(y + 1) * w * 2]
    for (v,) in struct.iter_unpack('>H', line):
        rows += bytes((expand(v >> 11, 5), expand((v >> 5) & 0x3F, 6), expand(v & 0x1F, 5)))

def chunk(tag, body):
    c = tag + body
    return struct.pack('>I', len(body)) + c + struct.pack('>I', zlib.crc32(c) & 0xffffffff)

png = (b'\x89PNG\r\n\x1a\n'
       + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
       + chunk(b'IDAT', zlib.compress(bytes(rows), 9))
       + chunk(b'IEND', b''))
open(out, 'wb').write(png)
print("Saved %s (%dx%d) from %s" % (out, w, h, ports[0]))
