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
  and drives everything through `gui/ui/model.h`; `gui/fake/fake_model.c` is the made-up model used by the
  simulator; the board uses `player/library.c` (microSD), `player/bt.c` (Bluetooth) and `player/model_board.c`
  (playback).
- `gui/sim`: PC simulator. `make` (headless) writes `shots/*.png` + `shots/hoja.png`: review UI changes here
  first. `make ventana [ZOOM=1..4]` opens the interactive emulator (`ventana.c`, plain Xlib, shown through WSLg;
  the mouse is the finger, Esc/q quits).
- `player/`: board firmware (ST7789 over SPI1 48 MHz + DMA2 Stream3, GT911 bit-banged I2C, USB DFU/bridge from
  `common/`). `make flash` is button-free. Flash budget 384 KB (sector 7 reserved); at -O2 it is ~303 KB.
- Fonts (`gui/fonts`, uncompressed for speed): Noto Sans Latin-1 + DejaVu hearts, falling back to Font Awesome
  icon fonts `sym_*` that contain only the LV_SYMBOL_* used by ui.c. Using a new symbol means regenerating them
  (command in each file's "Opts:" header). Montserrat fonts are disabled.
- Bluetooth is real: `player/bt.c` implements `bt_*` of `model.h` by talking to the ESP32 firmware
  (`firmware/esp32_bt_tono`, ESP32-A2DP library) over the same UART as the USB bridge. Protocol (documented at the
  top of `bt.c`): lines `$...*XX` (XOR checksum, NMEA style), `$S` state and `$D` device from the ESP32, `$F` scan,
  `$K,<mac>` connect, `$X` disconnect, `$V,<0-100>` volume from the STM32; everything else on that UART (human log
  lines, esptool) is ignored. Keep both ends in step. The ESP32 remembers the last headset (NVS) and reconnects to it
  on boot. To save battery `bt.c` holds the ESP32 in reset (EN = PC0) after 60 s with no headset and no scan, and wakes
  it on "Buscar" or a tap on a known headset; the library needs about 10 s after boot before it scans or connects.
- Volume: slider on Reproduciendo and on the Cascos tab, and the VOL buttons, all through `player_set_volume()`.
- The bridge counts any PC use of the serial port (bytes, baud change, DTR/RTS) as host activity; `bt.c` sends
  nothing and does not restore the baud until the PC has been quiet, otherwise esptool cannot flash the ESP32.
- Playback is real and the MP3 is decoded on the ESP32, not the STM32 (the STM32 has ~20 KB of RAM free):
  `model_board.c` reads the file from the microSD and sends its bytes over the same UART (`$N` new song, `$M,<len>` +
  raw bytes, `$E` end of file, `$A` pause, `$Q` stop), paced by the ESP32's `$P,<n>,<limit>,<second>,<ended>` line
  (every 100 ms); the ESP32 decodes with minimp3 (`esp32_bt_tono/minimp3.h`, vendored, CC0), resamples to 44.1 kHz and
  feeds A2DP. Position and end of track come from the ESP32. No headset connected means no playback. The UART runs at
  921600 baud for this (`ESP_BAUD` in `bt.c`, `Serial.begin` in the sketch, `monitor.py`): keep the three equal.
  ESP32 RAM is tight: about 47 KB free while playing; the buffer sizes in the sketch are what fits.
- Shuffle is a no-repeat permutation computed on the fly (`perm()` in `model_board.c`, no memory): every song
  plays once per round and "previous" walks back the same order.
- The I2S nets (I2S_BCK/WS/SD) are unused. Not done yet: cover art from the SD.

## Hardware bring-up facts

- USB-C D+/D- go to the STM32 only (USB FS). The ESP32 is programmed through the STM32 (bridge mode).
- BOOT0 is pulled to GND by R17 (10k), and SW3 "BOOT" pulls it to 3V3. A blank STM32 therefore does NOT enumerate on USB
  until it is put in DFU mode: hold BOOT, press and release RESET, release BOOT. It then appears as "STM32 BOOTLOADER"
  (VID 0483, PID DF11).
- WSL does not see USB devices unless they are attached with `usbipd`. Query Windows instead (`powershell.exe Get-PnpDevice`).
  usbipd-win is installed and both IDs (0483:df11, 1209:0001) are bound; the bus id depends on the USB port
  (`usbipd list`; 1-7 or 4-7 so far). Keep `usbipd attach --wsl --busid <id> --auto-attach` running so the board
  follows mode changes. The attach fails with "device busy" while Windows has the board's microSD disk mounted, and
  while the board is attached to WSL Windows does not see that disk (`usbipd detach --busid <id>` gives it back).
  udev rules in `/etc/udev/rules.d/50-stm32-dfu.rules` give user access to both IDs.
- Opening the bridge's serial port can reset the ESP32: the bridge pulls EN low while RTS = 1 and DTR = 0, which is
  how Windows opens a COM port and what pyserial passes through on Linux unless RTS is dropped before DTR (see
  `esp32_bt_tono/monitor.py`).
- Display flex: pin 1 (GND) goes to the end towards the USB-C edge on every display connector; contacts face the PCB
  (FH12 contacts are on the bottom); J3/J4 or J8/J9 depending on which way the flex folds.
- With no battery the BQ24075 holds VBAT at ~4.2 V, so VBAT_SENSE reads 4.2 V on USB alone.
- Fallback: Tag-Connect TC2030 J6 (SWD) and J7 (ESP32 UART).
