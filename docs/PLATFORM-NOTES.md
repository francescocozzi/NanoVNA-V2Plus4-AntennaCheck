# Note sulla piattaforma NanoVNA V2 Plus4

Base: nanovna-v2/NanoVNA2-firmware (commit 2021-09).

## Build
Toolchain verificata: Arm GNU Toolchain 16.2.Rel1 (arm-none-eabi-gcc 16.2.1).
Il Makefile non usa le regole genlink di libopencm3 per gli script scritti a mano:
in un clone nuovo rigeneravano `plus4_app8000.ld` come script generico a 0x08000000.
Dopo ogni build: SP = 0x2000BA10, magic 0xdeadbabf a offset 0x800, fine immagine < 0x08024800.

    make -C libopencm3 TARGETS=stm32/f1 SRCLIBDIR=$PWD/libopencm3/lib
    make BOARDNAME=board_v2_plus4 \
      EXTRA_CFLAGS="-DSWEEP_POINTS_MAX=201 -DSAVEAREA_MAX=6 -DDISPLAY_ST7796 -DDISPLAY_RGB666" \
      LDSCRIPT=./plus4_app8000.ld SRCLIBDIR=$PWD/libopencm3/lib

## Flash
    python3 bootload_firmware.py -s /dev/cu.usbmodemUSB_DFU1 -f binary.bin

## Note sulla piattaforma (ricavate dal firmware NanoRFE 20251215)
- 0x08000000-0x08007FFF: bootloader + livello di sistema VNA-R (syscall @0x08000151). Non toccare.
- App linkata a 0x08008000 (lo script chiede 0x08004000, il bootloader rimappa).
- Tabella .start a base+0x800: magic 0xdeadbabf, 23 puntatori (voci 3 e 20 = NULL come nel 2025).
- RAM: lasciare libera la cima sopra 0x2000BA10 (altrimenti il bootloader non avvia l'app).
- Area salvataggi: da 0x08024800 (config 2 KB + 6 slot da 18 KB).
- Display: pannello a 18 bit (3A=66) con la sequenza di init del 2025; conversione RGB565->RGB888 con replica dei bit.
- Lettura del display (screenshot USB): 3 byte per pixel (R, G, B a 6 bit). Ogni avvio di una lettura (0x2E) e' fragile:
  con una lettura per riga circa 1 riga su 5 tornava come la lettura precedente spostata di 4 pixel; riletture immediate,
  NOP prima di CASET e finestre corte peggiorano. Si fa una sola lettura per tutto lo schermo, a PCLK/16, inviata riga per riga.
- ATTENZIONE: gd32f303cc_with_bootloader_plus4.ld del repo linka a 0x08000000: NON usarlo.
- Il linker script del repo con ST-Link sovrascriverebbe bootloader e livello di sistema.
