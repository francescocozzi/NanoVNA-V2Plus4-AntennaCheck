#!/usr/bin/env python3
"""Legge i registri di identificazione del NanoVNA V2 (protocollo USB binario).
f0 variante, f1 versione protocollo, f2 revisione hardware, f3/f4 versione firmware
(f3 = 0xff significa: in esecuzione c'e' il bootloader, non il firmware)."""
import sys, time, glob, tty
import serial

ports = sys.argv[1:] or glob.glob('/dev/cu.usbmodem*')
if not ports:
    print("Nessuna porta /dev/cu.usbmodem* trovata: il dispositivo non si presenta via USB.")
    sys.exit(1)
for p in ports:
    print("Porta:", p)
    try:
        s = serial.Serial(p, timeout=0.2); tty.setraw(s.fd); s.read(4096)
        s.timeout = 2
        s.write(bytes(8))
        s.write(b"\x10\xf0\x10\xf1\x10\xf2\x10\xf3\x10\xf4")
        r = s.read(5)
        if len(r) != 5:
            print("  nessuna risposta (%d byte): il firmware non risponde" % len(r)); continue
        print("  variante=%d protocollo=%d hw_rev=%d fw=%d.%d" % tuple(r))
        print("  ->", "BOOTLOADER attivo" if r[3] == 0xff else "FIRMWARE in esecuzione")
    except Exception as e:
        print("  errore:", e)
