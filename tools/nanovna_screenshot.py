#!/usr/bin/env python3
"""Cattura lo schermo del NanoVNA V2 via USB e lo salva in PNG.

Uso:  python3 tools/nanovna_screenshot.py [file.png] [porta]
Serve solo pyserial: il PNG e' scritto con la libreria standard.
Lo strumento deve essere acceso con il firmware (non in bootloader).
"""
import glob, struct, sys, time, tty, zlib
import serial

out = sys.argv[1] if len(sys.argv) > 1 else time.strftime("nanovna-%Y%m%d-%H%M%S.png")
ports = sys.argv[2:] or sorted(glob.glob('/dev/cu.usbmodem*'))
if not ports:
    sys.exit("Nessuna porta /dev/cu.usbmodem* trovata.")

s = serial.Serial(ports[0], timeout=0.2)
tty.setraw(s.fd)
s.read(65536)                     # svuota
s.write(bytes(8))                 # protocollo in stato noto
s.write(bytes([0x20, 0xee, 0x00]))  # scrittura del registro 0xee: cattura
s.timeout = 10
meta = s.read(5)
if len(meta) != 5:
    sys.exit("Nessuna risposta: il firmware gira? (in bootloader non c'e' cattura)")
w, h, fmt = struct.unpack('<HHB', meta)
if fmt != 16 or not (0 < w <= 1024 and 0 < h <= 1024):
    sys.exit("Intestazione inattesa: %dx%d formato %d" % (w, h, fmt))
data = s.read(w * h * 2)
if len(data) != w * h * 2:
    sys.exit("Dati incompleti: %d di %d byte" % (len(data), w * h * 2))

def expand(v, bits):            # 5 o 6 bit -> 8 bit pieni
    return (v << (8 - bits)) | (v >> (2 * bits - 8))

rows = bytearray()
for y in range(h):
    rows.append(0)              # filtro PNG: nessuno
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
print("Salvato %s (%dx%d) da %s" % (out, w, h, ports[0]))
