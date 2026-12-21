# esp32-2068

A standalone Timex/Sinclair 2068 with a TS-Pico, running on an Elecrow CrowPanel Advanced 7" ESP32-P4.

![The TS2068 emulator on the CrowPanel, running the TS-Pico ROM, with the side menu and a Bluetooth keyboard connected](docs/images/ts2068-p4.jpg)

The emulator runs on one P4 core; the real TS-Pico MicroPython firmware runs on the other. See [PLAN.md](PLAN.md) for the architecture and phases.

## Features

### The TS2068

- **Fuse's Z80 core**, which passes Fuse's core tests (1,356 of 1,356) and zexdoc and zexall (67 of 67 each, undocumented flags included).
- **Fuse's TS2068**: the SCLD, paging and memory contention, at the real timing: 3.528 MHz, 58,688 T-states a frame, 60.11 Hz. After up to 3,000 frames the registers, T-state count and screen match Fuse exactly, with the stock, TS-Pico and test ROMs, and with OS-64 as a DOCK cartridge.
- **The AY-3-8912 and the beeper**, through Fuse's sound code, sample for sample the same as Fuse. Mono, 44.1 kHz, out of the panel's speaker outputs.
- **Every video mode the SCLD has**, drawn as the beam goes, so changes mid-frame show:

  | Mode | What it is |
  |---|---|
  | Standard | 256×192, 32×24 attributes, the display file at 4000h |
  | Second screen | the same, from a second display file at 6000h, for flipping between two screens |
  | Hi-color | 256×192 with an attribute for every 8×1 pixels, not 8×8 |
  | 64 columns | 512×192, in one of eight ink and paper pairs |

- **A sharp picture**: the screen and a 4-pixel border at exactly 3×, 792×600, filling the panel's height. In 64-column mode each pair of pixels becomes left, blend, right.
- **ROMs**: it starts with the TS-Pico's ROM 2.5 (`TSPICO-25.ROM`). **Load ROM** boots any other from `/TS2068/ROMS` on the card: a 32K ROM, or a 16K HOME ROM with its EXROM.
- **DOCK cartridges** from `/TS2068/DOCK`: `.dck` files, or a cartridge's ROM as it is (8K to 64K).
- **Snapshots** in SZX, Fuse's format: save one to `/TS2068/SNAPS` in about a third of a second, load one in less. Snapshots saved by Fuse load too. With a PicoVideo board fitted, a snapshot keeps the board as well: its palette in SZX's ULAplus chunk, which Fuse reads, and its registers, font, screen and mode 9 pages in chunks of its own.

### The TS-Pico

- **The real firmware**, the TS-Pico's own MicroPython (v2.5.8, a pinned submodule) with its ROM 2.5, unmodified, on the P4's second core. It talks to the emulated machine through the same ports, 0Eh and 0Fh, as on a real TS-Pico.
- **The tape is the SD card**: `LOAD`, `SAVE`, `VERIFY` and `MERGE` go to TAP files in `/TAP`.
- **Its `tpi:` commands**: `CAT` and `dir`, folders (`cd`, `md`), mounting a TAP by name, number or wildcard (`LOAD "tpi:game.tap"`), moving through a tape (`ffw`, `rew`), new and appended TAPs, `info` and `help`.
- **Native files and streams**: `f:` files, and `OPEN #`, `PRINT #` and `INPUT #` to them.
- **The virtual printer**: after `SAVE "tpi:picopt"`, `LPRINT`, `LLIST` and `COPY` go to the card.
- **Checked against the real thing**: in the firmware's own test sessions, the bytes on the bus are the same as with Fuse or ZEsarUX and a TS-Pico, for 2,451 and 2,160 frames, recorded with v2.5.8 and ROM 2.5.
- **Firmware updates from the card**: put new `.py` or `.mpy` files in `/TS2068/TS`, and they replace the firmware at the next start. The old copy is kept.
- **Not on the P4:** the TS-Pico's flash ROM slots, booting from them, and ZX Spectrum mode (`tpi:zx48`) aren't wired up; **Load ROM** and **Cartridge** in the menu do that job. Neither are its cassette mode and real printer, which need hardware the panel doesn't have.

### The panel

- **A menu** beside the picture: Load ROM, Cartridge, Load snapshot, Save snapshot, Machine (Reset, and fitting a PicoVideo board), Keyboard, and a volume slider. Your choices are kept on the card.
- **A PicoVideo board, if you want one** (off by default): its ULAplus palette of 64 colors from 256, its quad-color mode (mode 3), its 80-column text mode with its loadable font (mode 5, shown across the whole picture), its 64-column mode with attributes (mode 7), writing the second screen through the first's addresses (register 43h), and PicoVideoHDMI's mode 9, 512×192 in 256 colors with two pages.
- **A Bluetooth keyboard** (BLE only). The keys type what they say; Ctrl or Alt is SYMBOL SHIFT, Esc is BREAK, Tab is extended mode, and the arrows, Backspace, Caps Lock, F1 to F4 (EDIT, GRAPHICS, TRUE VIDEO, INV. VIDEO), the keypad and the volume keys all work. It's remembered across firmware updates, and pairs again by itself if it forgets the panel.
- **An on-screen keyboard**, all 40 keys, multitouch so the shifts work; off unless you turn it on from the Keyboard page.
- **Smooth**: the emulator takes about 5 ms of each 16.6 ms frame, and the panel runs at 60.10 Hz, triple-buffered, with no tearing and no late frames in testing.

## Layout

| Path | Contents |
|---|---|
| `boards/` | `CROWPANEL_P4_7`, the MicroPython board this is built as (a 4 MB app partition) |
| `usermods/` | The MicroPython modules that join the layers: `ts2068` (the machine on the panel, plus `emu.py`, `osd.py`, `btkbd.py`, `kbdmap.py`, `main.py`), `p4bridge`, and `hosted` (the C6's Bluetooth controller). `usermods/micropython.cmake` is the build's entry point |
| `platform/` | P4 display, audio, touch, on-screen keyboard, menu area (`platform.cmake`) |
| `machine/` | TS2068 machine, SCLD, paging and sound, lifted from Fuse (`machine.cmake`) |
| `z80/` | Fuse's Z80 core (`z80.cmake`); `z80_jls/` is the one not chosen |
| `tspico/` | `p4bridge` queues, and the Python that runs the firmware on the P4 |
| `tools/` | `p4/`: install, card setup, sessions, the release downloads (`make_release.py`) and the web installer (`web_site.py`); `host/`: comparisons against Fuse |
| `web/` | The web installer's page (ESP Web Tools), put on GitHub Pages with a release's image by `.github/workflows/pages.yml` |
| `firmware/` | Submodule: tspico-firmware-build (pinned) |
| `third_party/` | Read-only reference submodules; see [PROVENANCE.md](third_party/PROVENANCE.md) |
| `docs/` | [DECISIONS.md](docs/DECISIONS.md), [NOTES.md](docs/NOTES.md) |
| `test/` | Trace fixtures, Z80 suites, BASIC test programs |

## Installing without building

The easiest way: the **[web installer](https://timex-sinclair-projects.github.io/ts2068-p4/)**. Plug in the panel, press Install in Chrome or Edge, and reset the panel when it's done (the installer leaves it in download mode). The card files are on the same page.

Or by hand: each [release](https://github.com/timex-sinclair-projects/ts2068-p4/releases) has two downloads:

- **`ts2068-p4-VERSION.zip`** holds `ts2068-p4-VERSION.bin`, the board's whole 16 MB flash: MicroPython with the emulator, the TS-Pico firmware, and the menu.
- **`ts2068-p4-sd-VERSION.zip`** is the microSD card: the ROMs (the TS2068's own, and the TS-Pico's, which it starts with), and the TS-Pico's card files.

You need [esptool](https://docs.espressif.com/projects/esptool/) (`pip install esptool`). Plug the panel's **UART** USB-C port into the computer; it shows up as a CH340 serial port (`/dev/cu.wchusbserial*` on a Mac, `/dev/ttyUSB*` on Linux, `COM*` on Windows).

1. Optional, but the only way back to Elecrow's demo: save what's on the board now.
   ```bash
   esptool --chip esp32p4 --port PORT read-flash 0 0x1000000 crowpanel-factory.bin
   ```
2. Write the image. This replaces everything on the flash.
   ```bash
   esptool --chip esp32p4 --port PORT write-flash 0x0 ts2068-p4-VERSION.bin
   ```
3. Unzip the card zip onto a FAT32 microSD card, put it in the panel, and reset it. The TS2068 starts with the TS-Pico's ROM 2.5.

A card set up for an earlier release still boots the ROM its settings name (`TSPICO-23.ROM`, ROM 2.3). To move it to ROM 2.5, copy `TSPICO-25.ROM` from the new card zip into `/TS2068/ROMS` and pick it with **Load ROM**; the choice is kept.

To pick another ROM, use **Load ROM** in the menu; ROM files go in `/TS2068/ROMS` on the card. DOCK cartridges go in `/TS2068/DOCK`, as `.dck` files or the cartridge's ROM as it is (8K to 64K); **Cartridge** in the menu puts one in, or takes it out, and resets the machine.

Writing the whole image wipes the flash, but a paired Bluetooth keyboard comes back: its pairing is kept on the card too.

## Getting the source

```bash
git clone --recurse-submodules https://github.com/timex-sinclair-projects/ts2068-p4.git
```

## Running it

Build MicroPython with our board and modules, flash it, then put our files on the board's flash and the ROMs on its microSD card (docs/NOTES.md has the details):

```bash
cd ~/esp/micropython/ports/esp32
make BOARD_DIR=<repo>/boards/CROWPANEL_P4_7 USER_C_MODULES=<repo>/usermods/micropython.cmake
esptool --chip esp32p4 write-flash 0x10000 build-CROWPANEL_P4_7/micropython.bin
cd <repo>
python3 tools/p4/install.py
python3 tools/p4/sd_roms.py
```

At power-on `main.py` starts the TS2068 from the card's `/TS2068` folder, with the TS-Pico firmware plugged in when the ROM is the 32K TS-Pico one, and puts the menu in the side panel. The on-screen keyboard is off unless you turn it on from the menu's Keyboard page (it's always off while a Bluetooth keyboard is connected); the volume is a slider, and a Bluetooth keyboard's volume keys work too. To boot to the REPL instead, create `/p4/noboot` on the flash.

It needs MicroPython v1.29.0 and ESP-IDF v5.5.2 (docs/DECISIONS.md D3).

The release downloads are made from a build with `uv run --with littlefs-python --with esptool tools/p4/make_release.py`, into `dist/`.

**A Bluetooth keyboard:** tap **Keyboard → Pair a keyboard** in the menu with the keyboard in pairing mode. It's remembered, and reconnects at power-on when a key is pressed. The keys type what they say; Ctrl or Alt is SYMBOL SHIFT, Esc is BREAK, Tab is extended mode. BLE keyboards only: the C6 has no Bluetooth Classic. Pairing has no passkey for now (docs/DECISIONS.md D8).

## License

GPL-2.0-or-later (`LICENSE`), since Fuse's Z80 core was chosen (docs/DECISIONS.md D5). Lifted code keeps its own header and attribution (`third_party/PROVENANCE.md`):

- `machine/`, `z80/`: from Fuse and fuse-tspico, GPL-2.0-or-later.
- `machine/picovideo_font.c`: the PicoVideo board's default font, VileR's "Bm437 ACM VGA 8x8" from The Ultimate Oldschool PC Font Pack, **CC BY-SA 4.0**.
- `z80_jls/`: ESPectrum's Z80_JLS, **GPL-3.0**. Nothing links it by default; a build made with it (`TS2068_CORE=jls`) is GPL-3.0 as a whole.
- The TS-Pico firmware (`firmware`, a submodule) and MicroPython: MIT.
- `platform/p4_osd_font.h`: Aileron Regular, CC0 1.0.
