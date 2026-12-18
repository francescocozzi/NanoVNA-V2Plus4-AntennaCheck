# NanoVNA V2 Plus4 — Antenna Check firmware (IZ7KHR)

Alternative firmware for the **NanoVNA V2 Plus4** (NanoRFE/HCXQS, S-A-A-2),
and for the **S-A-A-2 / NanoVNA V2_2** with the 2.8" screen,
based on the open source NanoVNA V2 firmware (edy555 et al., OwOComm) and meant
for field work on amateur radio antennas: SWR dip, 2:1 bandwidth, band presets,
lengthen/shorten hint.

**[User guide (wiki)](https://github.com/francescocozzi/NanoVNA-V2Plus4-AntennaCheck/wiki)** ·
**[Web flasher](https://francescocozzi.github.io/NanoVNA-V2Plus4-AntennaCheck/)** ·
**[Releases](https://github.com/francescocozzi/NanoVNA-V2Plus4-AntennaCheck/releases)**

> ⚠️ Experimental project, not affiliated with NanoRFE/HCXQS. Use at your own risk.
> The instrument's bootloader and system layer are never touched:
> to go back to the official firmware, just load it again from the bootloader.

## Screenshots
All captured from the instrument over USB with `tools/nanovna_screenshot.py`.

<table>
<tr>
<td><img src="docs/images/antenna-check.png" width="400" alt="Antenna Check screen"></td>
<td><img src="docs/images/main-menu.png" width="400" alt="Main menu"></td>
</tr>
<tr>
<td><b>Antenna Check</b> on 70 cm, with a VHF/UHF whip screwed directly on
port 1: SWR at the target, impedance, 2:1 width, SWR at the band edges and the
SWR chart of the band. Here the resonance is below the band, so the hint says
SHORTEN. A whip without a ground plane reads very differently as you move it.</td>
<td><b>Main menu</b>, the first screen at power-on, with the band in use
and the calibration status.</td>
</tr>
<tr>
<td><img src="docs/images/calwiz-intro.png" width="400" alt="Calibration wizard, intro"></td>
<td><img src="docs/images/calwiz-open.png" width="400" alt="Calibration wizard, OPEN step"></td>
</tr>
<tr>
<td><b>Calibration wizard</b>, intro: the range to calibrate (current sweep,
HF + 6 m or all ham bands).</td>
<td>One page per standard, with the port to use.</td>
</tr>
<tr>
<td><img src="docs/images/calwiz-done.png" width="400" alt="Calibration wizard, done"></td>
<td><img src="docs/images/tune-mode.png" width="400" alt="Tune Mode"></td>
</tr>
<tr>
<td>Last page: save to slot 0 (loaded at power-on), 1 or 2.</td>
<td><b>Tune Mode</b>: one frequency, measured live, for adjusting a tuner or
trimming a whip. The bar keeps the best SWR seen.</td>
</tr>
<tr>
<td><img src="docs/images/multi-band-scan.png" width="400" alt="Multi-band Scan"></td>
<td><img src="docs/images/chart-swr.png" width="400" alt="SWR chart"></td>
</tr>
<tr>
<td><b>Multi-band Scan</b> of the VHF/UHF group with the same whip: the best
SWR in each band and where; an arrow marks a minimum on the band edge.</td>
<td><b>SWR chart</b> of 70 cm: the band shaded, the 2:1 line, the marker
with frequency, SWR, Z and return loss on the left.</td>
</tr>
<tr>
<td><img src="docs/images/chart-smith.png" width="400" alt="Smith chart"></td>
<td><img src="docs/images/chart-rx.png" width="400" alt="R + jX chart"></td>
</tr>
<tr>
<td><b>Smith chart</b>: short on the left, open on the right, the 2:1 circle in green.</td>
<td><b>R + jX chart</b>: R in yellow, X in blue; the scale adapts.</td>
</tr>
<tr>
<td><img src="docs/images/cable-check.png" width="400" alt="Cable Check"></td>
<td><img src="docs/images/keypad.png" width="400" alt="Number pad"></td>
</tr>
<tr>
<td><b>Cable Check</b> on a 16 cm RG-178 pigtail, far end open.</td>
<td><b>Number pad</b>, here for Tune Mode's frequency.</td>
</tr>
</table>

## Using it
The instrument starts on a **main menu**: the keys UP / OPEN / DOWN follow
the order of the jog (left, push, right), and a tap on a row opens it. The classic NanoVNA screens (Smith chart with traces and
markers, the original menus, time domain) are gone, to make room for the
antenna tools. Saved calibrations and the USB protocol are unchanged, so PC
programs such as NanoVNA-QT still work.

- **Antenna Check**: main menu &rarr; Antenna Check. `BAND` keys change band, the jog
  moves the target frequency, a tap on the chart puts the target there,
  MENU or a jog press goes back to the main menu.
- **Multi-band Scan**: main menu &rarr; Multi-band Scan. It scans every band of
  the group on its own; GROUP switches HF / VHF/UHF / OTHER (CB, airband,
  MURS, marine VHF, PMR, GMRS/FRS) / LoRa/ADS-B (433, 868, 915, 978, 1090 MHz),
  SCAN starts again, OPEN
  (or a second tap on a row) opens that band in Antenna Check.
- **Charts**: main menu &rarr; Charts. SWR, Smith and R + jX over the band
  plus half its width on each side. The jog or a tap moves the marker, CHART
  (or a jog press) switches chart, the band is shared with Antenna Check.
- **Cable Check**: main menu &rarr; Cable Check, far end open or shorted. The
  length comes from the delay (2-52 MHz sweep, 2-12 MHz for cables over about
  100 m) and the velocity factor of the coax chosen with COAX, so it is only as
  good as that VF. TABLE measures the one-way loss on every band; on short
  cables the loss is too small to read.
- **Coax Test**: main menu &rarr; Coax Test. Far end open, MEASURE; shorted,
  MEASURE. Z0 = sqrt(Zopen x Zshort) needs neither length nor VF, but the
  cable must be at least about 30 cm. Set your length with the jog for the VF;
  USE VF makes it Cable Check's Custom coax.
- **Number pad**: tap the frequency in Tune Mode, the TARGET row in Antenna
  Check or the length row in Coax Test. OK (or a jog press) takes the value if
  it is within the limits shown; CANCEL (or a long press) keeps the old one.
- **Remembered at power-off**: the IARU region, the band, the chart, the scan group, the coax
  type and Custom VF, the Coax Test length, Tune Mode's frequency and step.
  They are written to flash when you get back to the main menu, and only if
  something changed.
- **Tune Mode**: main menu &rarr; Tune Mode. `-` / `+` or the jog change the
  frequency, STEP (or a jog press) the step, a tap on the bar clears the best
  SWR. It starts on the Antenna Check target.
- **Calibration**: main menu &rarr; Calibrate, or tap the calibration status
  (NO CAL / CAL OK / CAL RANGE) at the top right of Antenna Check.
  Calibrate HF + 6 m or all ham bands and save to slot 0: Antenna Check then
  reuses that calibration on every band. CAL RANGE means the band is outside
  the saved calibration.
- **Settings**: touch calibration, screen upside down, IARU region (band
  edges and presets of region 1, 2 or 3), messages, about (with QR codes of the user guide and of the
  support page), and Firmware update
  (press twice) to enter the bootloader for flashing.

## Status
- [x] Working base on the Plus4 with the current bootloader (official firmware 20251215)
- [x] 18-bit display of recent panels
- [x] Band presets for IARU Region 1, 2 or 3 (Settings), plus CB, airband, MURS, marine VHF, PMR, GMRS/FRS, LoRa 433/868/915 and ADS-B 978/1090 (the service list follows NanoVNA-DipStick)
- [x] Antenna Check screen (SWR at target, dip, R+jX, 2:1 bandwidth, SWR at band edges, SWR chart)
- [x] Lengthen/shorten hint (approximate percentage: assumes resonance ~ 1/length)
- [x] Guided calibration wizard (OPEN, SHORT, LOAD, optional THRU, save to a slot)
- [x] USB screenshot on the 18-bit panel
- [x] Main menu in the style of NanoVNA-DipStick, classic screens removed
- [x] Tune Mode (one frequency live: SWR, R+jX, |Z|, phase, return loss, Q, series L or C, SWR meter)
- [x] Multi-band Scan (best SWR and where in every band of a group: HF, VHF/UHF or other services)
- [x] SWR, Smith and R+jX charts with a marker
- [x] Cable Check (length, far end, loss per band) and Coax Test (Z0, velocity factor)
- [x] Number pad: Tune Mode frequency, Antenna Check target, Coax Test length
- [x] Settings kept across power-off: IARU region, band, chart, scan group, coax type and Custom VF, Coax Test length, Tune Mode frequency and step
- [x] Interface languages: English and Italian, one binary per language

## Web flasher
**<https://francescocozzi.github.io/NanoVNA-V2Plus4-AntennaCheck/>** loads
the firmware from the browser (Chrome or Edge on a computer, through Web
Serial): choose the model and the release, put the instrument in update mode,
connect, flash. It refuses an image built for the other model: the board is
read from the word at offset 0x800 of the image (`BOARD_REVISION_MAGIC`), and
from the instrument itself when its firmware is running. It also loads a
`.bin` from disk, the official firmware included.

The site is `flasher/index.html` plus the `.bin` files of the releases,
published by `.github/workflows/flasher.yml` at every release (from master: a release starts a run there)
(`tools/build_flasher_site.py` builds it; pre-releases are listed as test builds).

## V2_2 (2.8") build
The S-A-A-2 V2_2 has the open source bootloader (application at 0x08004000)
and no closed system layer: the sweep runs in this firmware, with the original
NanoVNA V2 code. The pages have a second layout for 320x240 and the 5x7 font
(`SCR_SMALL` in `screen.hpp`); long texts are wrapped there. **Not yet tried on
the instrument.**

    make clean
    make BOARDNAME=board_v2_2 \
      EXTRA_CFLAGS="-DSWEEP_POINTS_MAX=201 -DSAVEAREA_MAX=7" \
      LDSCRIPT=./gd32f303cc_with_bootloader.ld SRCLIBDIR=$PWD/libopencm3/lib

Run `make clean` when switching board: the objects are shared. The settings
of the official firmware are not compatible: after the first flash, do the
touch and instrument calibrations again.

## Building
You need **Arm GNU Toolchain 16.2.Rel1** (`arm-none-eabi`, with newlib).
On macOS: `brew install --cask gcc-arm-embedded`. The Homebrew formula
`arm-none-eabi-gcc` does not include newlib and is not enough. Other GCC versions
build the firmware, but the binary changes: 16.2.Rel1 is the one verified on the instrument.

    git clone --recursive https://github.com/francescocozzi/NanoVNA-V2Plus4-AntennaCheck.git
    cd NanoVNA-V2Plus4-AntennaCheck
    make -C libopencm3 TARGETS=stm32/f1 SRCLIBDIR=$PWD/libopencm3/lib
    make BOARDNAME=board_v2_plus4 \
      EXTRA_CFLAGS="-DSWEEP_POINTS_MAX=201 -DSAVEAREA_MAX=6 -DDISPLAY_ST7796 -DDISPLAY_RGB666" \
      LDSCRIPT=./plus4_app8000.ld SRCLIBDIR=$PWD/libopencm3/lib

This produces `binary.bin`, in English. Add `UI_LANG=it` for Italian
(after `make clean`, or the language change rebuilds what it needs by itself).

## Languages
Every text on screen is in a language file: `lang/en.txt` (English, the
master: every key the firmware uses) and `lang/it.txt` (Italian). Each line is
`KEY = text`; the comment above a key in `en.txt` says where the text appears
and, where room is short, how much room there is (`[max N px]`).

To add a language, copy `lang/en.txt` to `lang/xx.txt`, translate the texts
and build with `UI_LANG=xx`. `tools/lang_gen.py` runs at every build and
stops it when a text:

- is wider than its room on screen, measured with the display font;
- has placeholders (`%s`, `%d`, `%.1f`...) different from English, in number,
  type or order;
- uses a letter the display font does not have.

A key missing from the file stays in English, with a warning. The font has
ASCII plus à è é ì ò ù À È É Ì Ò Ù; other letters need new glyphs in
`Font7x13b.c` and `Font5x7.c` (the 2.8" font) and an entry in `ACCENTS` in `tools/lang_gen.py`. Texts with
placeholders are measured without what fills them, so look at those pages
on the instrument: `tools/nanovna_screenshot.py` captures them over USB.

## Flashing
The [web flasher](https://francescocozzi.github.io/NanoVNA-V2Plus4-AntennaCheck/) is the easiest way.
Ready-made binaries are on the [Releases](https://github.com/francescocozzi/NanoVNA-V2Plus4-AntennaCheck/releases)
page. This is unofficial firmware: use it at your own risk, and keep the
firmware file your instrument came with (from its maker) to go back to it the
same way.

1. Put the instrument in the bootloader (white screen): switch it off, hold
   **JOG LEFT** and switch it on again; or, with this firmware already running,
   **Settings &rarr; Firmware update**, pressed twice.
2. Load the firmware:

       pip install pyserial progress
       python3 bootload_firmware.py -s /dev/cu.usbmodemXXXX -f binary.bin

The calibrations saved in the instrument and the touch calibration stay as
they are.

To check what is running: `python3 tools/nanovna_diag.py`.
To save the screen as PNG (only pyserial needed):
`python3 tools/nanovna_screenshot.py screen.png`.

**Do not use `gd32f303cc_with_bootloader_plus4.ld` with an ST-Link programmer**:
it links at 0x08000000 and would overwrite the bootloader and the system layer.

## Technical notes
See [docs/PLATFORM-NOTES.md](docs/PLATFORM-NOTES.md): Plus4 memory map,
interface with the VNA-R system layer, reserved RAM, display.

## License
GPL v3 or later, like the original code (see `COPYING`).

If this firmware is useful to you, you can [buy me a coffee](https://buymeacoffee.com/francoz).
The original README of the upstream project is in `README.upstream.md`.

Credits: edy555 (original NanoVNA), OwOComm / gabriel-tenma-white (NanoVNA V2),
DiSlord, NanoRFE/HCXQS. User interface idea inspired by NanoVNA-DipStick by HamRadioDude.
