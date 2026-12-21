# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

Euterpe: a hardware project, a Bluetooth MP3 player (STM32F412RET6 + ESP32-WROOM-32E, 2.8" ST7789V/GT911 touch
display, microSD, BQ24075 charger, TPS63031 3V3). It is a 4-layer 84 × 54 mm KiCad 9 PCB fabricated and assembled by
JLCPCB, plus a 3D-printed case. The only firmware so far is the board test in `firmware/test_pantalla/`. README.md (in Spanish) has the fab order options,
the button behaviour and the first-programming procedure. Code, comments and commit messages are in Spanish.

## Everything is generated from Python: `scripts/parts.py` is the source of truth

Do not hand-edit `Euterpe.kicad_sch` / `Euterpe.kicad_pcb`. They are outputs.

- `parts.py`: every component (ref, value, symbol, footprint, LCSC code, pin→net map, placement) and the board, display,
  battery and FPC-slot dimensions. Coordinates are mm **seen from the display side (front)**, origin top-left of the
  84 × 54 board. Components sit on side `'C'` (the back, towards the battery); generators mirror X so that it becomes
  KiCad TOP (F.Cu). The display side (KiCad B) carries no SMD parts. Passives get LCSC codes from `LCSC_PASSIVE`.
- `gen_sch.py` → schematic (net-label style, UUIDs derived from refs so the schematic and PCB stay linked) and `.kicad_pro`.
- `gen_pcb.py` → placed, unrouted PCB (outline, FPC slot, antenna keepout, 3D models).
- `route.py [prepare|finish|all]` → net classes and JLCPCB rules, In1 = GND plane, In2 = 3V3 plane, a hand-drawn
  TPS63031 loop, plane vias next to each pad (`fanout.place_vias`), DSN export → Freerouting → SES import → outer
  GND pours, then `fanout.py` and `close_gaps.py` as separate processes to fix what the DRC report still lists as
  unconnected. `all` takes about 1–2 h.
  **`gen_pcb.py` and `route.py prepare/all` overwrite the PCB and delete its routing.** The known-good routed board is
  kept in `rutado/Euterpe_FINAL_rutado.kicad_pcb`. Copy it back if a run goes wrong.
- `fab_jlcpcb.py` → `fabricacion/`: Gerbers + drill + zip, BOM (merged by LCSC code, since JLCPCB rejects a code that
  appears on several lines), CPL, a BOM↔CPL parity check, then `check_jlc_rotation.py --fix`, then the schematic PDF.
- `check_jlc_rotation.py <dir> [--fix]` compares each KiCad footprint with JLCPCB's EasyEDA footprint (cached JSON per
  LCSC code in `scripts/jlc_footprints/`), works out the rotation and origin offset, rewrites the CPL and checks pad by
  pad. A new part needs its EasyEDA JSON in that cache.
- `gen_models.py` (display/battery VRML), `gen_case.py` (case STLs in `carcasa_stl/` + VRML in `3d/`, built with
  `manifold3d`; `CARCASA=kawaii` selects the old theme), `render_all.py` (PNGs in `renders/` via kicad-cli).
- Helpers: `sexp.py` (KiCad S-expression read/write that keeps quoting), `wrl.py` (VRML/STL writer, 1 VRML unit = 2.54 mm).

Full regeneration order (README "Regenerar todo"):
```
python scripts/gen_sch.py
python scripts/route.py all
python scripts/fab_jlcpcb.py
python scripts/gen_models.py; python scripts/gen_case.py
python scripts/render_all.py
```

## Environment: the scripts expect Windows KiCad 9

The scripts that `import pcbnew` (gen_pcb, route, fanout, close_gaps, render_all, check_jlc_rotation) must run under
KiCad 9's bundled Python. Paths are hardcoded for Windows: `C:\Program Files\KiCad\9.0\bin\kicad-cli.exe` and
`python.exe`, the Freerouting jar in `route.py` (`FR`), and the BOM translator in `fab_jlcpcb.py`
(`~\.claude\skills\bom\scripts\translate_bom_pnp.py`). This checkout lives in WSL, which has no `kicad-cli` or
`pcbnew`. Run the scripts through the Windows KiCad (`/mnt/c/Program Files/KiCad/...`) or adjust the paths. They
call `wx.DisableAsserts()` so KiCad's assert dialogs do not block unattended runs.

## Checks the design must keep passing

ERC 0, DRC 0 errors, 0 unconnected, schematic = PCB (kicad-cli `sch erc` / `pcb drc`). JLCPCB rules used: track ≥ 0.2 mm
(power 0.3–0.35), clearance ≥ 0.18 mm, via 0.45/0.25 mm, copper ≥ 0.3 mm from the edge. Assembly must be **Standard**
(the ESP32 module needs it), TOP side only. Edge rails only on the short sides: J1 (USB-C) sticks out of the long bottom
edge, and the side buttons sit flush with the long top edge. J3/J4 and J8/J9 are the same display connector with normal
and mirrored pinout. All four are fitted on purpose.

`analisis/` holds the outputs of the schematic/SPICE analysis tool (only `manifest.json` is tracked).

## Firmware (`firmware/test_pantalla/`)

Bare-metal board test (no HAL/CMSIS): `make` (needs `gcc-arm-none-eabi`), `make flash`, `make informe`. It checks
HSE/LSE, ST7789V ID, GT911 touch, ESP32 (ROM SYNC + MAC read over USART2), microSD over SDIO (read-only), buttons,
VBUS/charger pins and VBAT, and saves a report struct to flash sector 7 (0x08060000), decoded by `informe.py`.
Keep the struct and `informe.py` in step. `usb_dfu_rt.c` exposes a USB DFU-runtime interface (1209:0001): `flash.sh`
sends DFU_DETACH, the firmware resets into the ROM bootloader (magic word at 0x2003FFF0, checked first thing in
Reset_Handler), so flashing needs no buttons. Fallback: hold VOL- while plugging USB-C, or BOOT + RESET.
Any new firmware should keep `usb_dfu_rt.c` so the button-free flow keeps working.

## Music player (`firmware/gui`, `firmware/player`)

- `gui/ui/ui.c`: LVGL 9.6 interface (submodule `firmware/lib/lvgl`, config `gui/lv_conf.h`), 240x320,
  "armour" theme, Spotify-like tabs (Inicio/Biblioteca/Favoritos/Cascos) + mini player + Reproduciendo. It reads
  and drives everything through `gui/ui/model.h`; `gui/fake/fake_model.c` is the made-up library used by both the
  simulator and the board until the SD/MP3/Bluetooth backends exist.
- `gui/sim`: PC simulator. `make` (headless) writes `shots/*.png` + `shots/hoja.png`: review UI changes here
  first. `make ventana [ZOOM=1..4]` opens the interactive emulator (`ventana.c`, plain Xlib, shown through WSLg;
  the mouse is the finger, Esc/q quits).
- `player/`: board firmware (ST7789 over SPI1 48 MHz + DMA2 Stream3, GT911 bit-banged I2C, USB DFU/bridge from
  `common/`). `make flash` is button-free. Flash budget 384 KB (sector 7 reserved); at -O2 it is ~287 KB.
- Fonts (`gui/fonts`, uncompressed for speed): Noto Sans Latin-1 + DejaVu hearts, falling back to Font Awesome
  icon fonts `sym_*` that contain only the LV_SYMBOL_* used by ui.c. Using a new symbol means regenerating them
  (command in each file's "Opts:" header). Montserrat fonts are disabled.
- Next steps not done yet: FatFS + SDIO, MP3 decode, I2S to the ESP32, a UART command protocol to the ESP32
  for scanning/connecting headphones, cover art from the SD.

## Hardware bring-up facts

- USB-C D+/D- go to the STM32 only (USB FS). The ESP32 is programmed through the STM32 (bridge mode).
- BOOT0 is pulled to GND by R17 (10k), and SW3 "BOOT" pulls it to 3V3. A blank STM32 therefore does NOT enumerate on USB
  until it is put in DFU mode: hold BOOT, press and release RESET, release BOOT. It then appears as "STM32 BOOTLOADER"
  (VID 0483, PID DF11).
- WSL does not see USB devices unless they are attached with `usbipd`. Query Windows instead (`powershell.exe Get-PnpDevice`).
  usbipd-win is installed and both IDs (0483:df11, 1209:0001) are bound on bus 1-7; keep
  `usbipd attach --wsl --busid 1-7 --auto-attach --unplugged` running so the board follows mode changes. udev rules in
  `/etc/udev/rules.d/50-stm32-dfu.rules` give user access to both IDs.
- Display flex: pin 1 (GND) goes to the end towards the USB-C edge on every display connector; contacts face the PCB
  (FH12 contacts are on the bottom); J3/J4 or J8/J9 depending on which way the flex folds.
- With no battery the BQ24075 holds VBAT at ~4.2 V, so VBAT_SENSE reads 4.2 V on USB alone.
- Fallback: Tag-Connect TC2030 J6 (SWD) and J7 (ESP32 UART).
