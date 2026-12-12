# NanoVNA V2 Plus4 — Antenna Check firmware (IZ7KHR)

Firmware alternativo per il **NanoVNA V2 Plus4** (NanoRFE/HCXQS, S-A-A-2),
basato sul firmware open source NanoVNA V2 (edy555 et al., OwOComm) e pensato
per l'uso sul campo con le antenne radioamatoriali: dip SWR, banda a 2:1,
preset di banda, suggerimento allunga/accorcia.

> ⚠️ Progetto sperimentale, non affiliato a NanoRFE/HCXQS. Usalo a tuo rischio.
> Il bootloader e il livello di sistema dello strumento non vengono toccati:
> per tornare al firmware ufficiale basta ricaricarlo dal bootloader.

## Stato
- [x] Base funzionante sul Plus4 con bootloader attuale (firmware ufficiale 20251215)
- [x] Display a 18 bit dei pannelli recenti
- [x] Preset bande radioamatoriali (menu HAM BANDS, limiti IARU Regione 1)
- [x] Schermata Antenna Check (SWR al target, dip, R+jX, banda 2:1, SWR ai bordi, grafico SWR)
- [x] Suggerimento allunga/accorcia (percentuale indicativa: presume risonanza ~ 1/lunghezza)
- [ ] Wizard di calibrazione guidato
- [x] Screenshot USB sul pannello a 18 bit

## Compilazione
Serve la toolchain **Arm GNU Toolchain 16.2.Rel1** (`arm-none-eabi`, con newlib).
Su macOS: `brew install --cask gcc-arm-embedded`. La formula Homebrew
`arm-none-eabi-gcc` non include newlib e non basta. Con altre versioni di GCC il
firmware compila, ma il binario cambia: quella verificata sullo strumento è la 16.2.Rel1.

    git clone --recursive https://github.com/francescocozzi/NanoVNA-V2Plus4-AntennaCheck.git
    cd NanoVNA-V2Plus4-AntennaCheck
    make -C libopencm3 TARGETS=stm32/f1 SRCLIBDIR=$PWD/libopencm3/lib
    make BOARDNAME=board_v2_plus4 \
      EXTRA_CFLAGS="-DSWEEP_POINTS_MAX=201 -DSAVEAREA_MAX=6 -DDISPLAY_ST7796 -DDISPLAY_RGB666" \
      LDSCRIPT=./plus4_app8000.ld SRCLIBDIR=$PWD/libopencm3/lib

Produce `binary.bin`.

## Caricamento
1. Spegni lo strumento, tieni premuto **JOG LEFT** e riaccendilo (schermo bianco = bootloader).
2. Carica il firmware:

       pip install pyserial progress
       python3 bootload_firmware.py -s /dev/cu.usbmodemXXXX -f binary.bin

Per verificare cosa sta girando: `python3 tools/nanovna_diag.py`.
Per salvare lo schermo in PNG (serve solo pyserial):
`python3 tools/nanovna_screenshot.py schermo.png`.

**Non usare `gd32f303cc_with_bootloader_plus4.ld` con un programmatore ST-Link**:
linka a 0x08000000 e sovrascriverebbe bootloader e livello di sistema.

## Note tecniche
Vedi [docs/PLATFORM-NOTES.md](docs/PLATFORM-NOTES.md): mappa della memoria del Plus4,
interfaccia con il livello di sistema VNA-R, RAM riservata, display.

## Licenza
GPL v3 o successiva, come il codice originale (vedi `COPYING`).
Il README originale del progetto upstream è in `README.upstream.md`.

Crediti: edy555 (NanoVNA originale), OwOComm / gabriel-tenma-white (NanoVNA V2),
DiSlord, NanoRFE/HCXQS. Idea dell'interfaccia ispirata a NanoVNA-DipStick di HamRadioDude.
