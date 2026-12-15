# NanoVNA V2 Plus4 platform notes

Base: nanovna-v2/NanoVNA2-firmware (commit 2021-09).

## Build
Verified toolchain: Arm GNU Toolchain 16.2.Rel1 (arm-none-eabi-gcc 16.2.1).
The Makefile does not use libopencm3's genlink rules for hand-written linker scripts:
in a fresh clone they regenerated `plus4_app8000.ld` as a generic script at 0x08000000.
After every build check: SP = 0x2000BA10, magic 0xdeadbabf at offset 0x800, image end < 0x08024800.

    make -C libopencm3 TARGETS=stm32/f1 SRCLIBDIR=$PWD/libopencm3/lib
    make BOARDNAME=board_v2_plus4 \
      EXTRA_CFLAGS="-DSWEEP_POINTS_MAX=201 -DSAVEAREA_MAX=6 -DDISPLAY_ST7796 -DDISPLAY_RGB666" \
      LDSCRIPT=./plus4_app8000.ld SRCLIBDIR=$PWD/libopencm3/lib

## Flash
    python3 bootload_firmware.py -s /dev/cu.usbmodemUSB_DFU1 -f binary.bin

## Platform notes (derived from the NanoRFE 20251215 firmware)
- 0x08000000-0x08007FFF: bootloader + VNA-R system layer (syscall @0x08000151). Do not touch.
- App linked at 0x08008000 (the script asks for 0x08004000, the bootloader remaps it).
- `.start` table at base+0x800: magic 0xdeadbabf, 23 pointers (entries 3 and 20 = NULL, as in 2025).
- RAM: keep the top above 0x2000BA10 free (otherwise the bootloader does not start the app).
- Save area: from 0x08024800 (2 KB config + 6 slots of 18 KB).
- Display: 18-bit panel (3A=66) with the 2025 init sequence; RGB565->RGB888 conversion with bit replication.
- Display readback (USB screenshot): 3 bytes per pixel (R, G, B, 6 bits each). Every start of a read (0x2E) is fragile:
  with one read per row, about 1 row in 5 came back as the previous read shifted by 4 pixels; immediate re-reads,
  a NOP before CASET and short windows make it worse. A single read covers the whole screen, at PCLK/16, sent row by row.
- WARNING: the repo's gd32f303cc_with_bootloader_plus4.ld links at 0x08000000: NEVER use it.
- With an ST-Link, the repo's linker script would overwrite the bootloader and the system layer.

## V2_2 (2.8") notes
- Open source bootloader; application at 0x08004000, 112 KB (`gd32f303cc_with_bootloader.ld`), save area from 0x08020000 (2 KB config + 7 slots).
- No VNA-R system layer: `BOARD_REVISION` 2 takes the `BOARD_REVISION < 4` paths of main2.cpp (sweep in the application).
- `BOARD_REVISION_MAGIC` 0xdeadbabb at offset 0x800 (Plus4: 0xdeadbabf). The web flasher tells the images apart by it.
- ILI9341 320x240, 16 bit, 5x7 font (`Font5x7.c`, with the same accented letters at 0x80-0x8b as `Font7x13b.c`).
- `tools/lang_gen.py` measures the texts with the 4" font only; on 2.8" the long texts are wrapped (`scr_text_wrap`, `scr_para`).
- genlink.py (libopencm3) needs a `python` command: without it `-mcpu=` stays empty.
