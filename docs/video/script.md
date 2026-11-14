# Video: a TS2068 on an ESP32-P4: script and shot list

About 10:45, voice-over. Read it at about **110 words a minute**: slower than
feels natural. The gaps are where the machine does what the video is about,
so don't fill them.

**The files** (in `video/`, which isn't committed; rebuild them with the
commands at the end):

| File | What it is |
|---|---|
| `showcase-insert.mp4` | 1:19 of the demo, captured from the emulator's own code on the Mac (`run_ts2068`, the same C as the panel), 1920×1080 at 60 fps, every TS2068 pixel exactly 2×4 screen pixels. Its sound is the demo's AY tune, as the panel plays it |
| `score.wav` | An original score for the whole 10:45, synthesised from oscillators and noise (nothing sampled, nothing to clear), in A minor, the demo tune's key. It's silent from 0:00 to 0:30 and from 1:40 to 3:20, where the panel or the insert plays the AY, so the two never overlap. 48 kHz stereo at -19 LUFS: talk straight over it. Its one drop is at 7:00 |
| `cues.json` | The score's cue sheet: move a section's `t` if your edit runs differently, and render it again |
| `events.jsonl` | When each scene starts in the insert, read from the program itself |

The insert's sound is at -19 LUFS too, so the voice sits over both at the
same level.

**Timecodes** are the finished video's, ±3 seconds. The real cue is the
picture, not the clock. The insert's own times are given as `[insert 0:17]`.

**The demo** is `demo/showcase.tap` (`make -C demo`): copy it to the card's
`TAP` folder, then `LOAD "tpi:showcase.tap"` and `LOAD ""`. SPACE skips the
tour to the game; at GAME OVER, SPACE plays again and D runs the tour again.
BREAK (CAPS SHIFT and SPACE) stops the music and restarts the machine, at
any point.

---

## Shot list

| # | Time | Picture | Source | Notes |
|---|---|---|---|---|
| 1 | 0:00 | The panel, dark, on the desk. Power goes in; the TS2068 copyright screen appears, then the side menu | Camera, locked off, 3/4 angle | One take, no cut: the boot is the point |
| 2 | 0:10 | Hands on the Bluetooth keyboard typing `LOAD "tpi:showcase.tap"`, then `LOAD ""` | Camera, over the shoulder | Get the panel and the keys in one frame |
| 3 | 0:20 | The demo's title, stripes wiping in, the AY tune starting | Camera, push in slowly to the panel | Record the panel's sound with a mic close to its speaker |
| 4 | 0:30 | Title card: "A TS2068 on an ESP32-P4" | Edit | Over shot 3 continuing |
| 5 | 0:35 | The CrowPanel's back and edges: the P4 module, the microSD slot, USB-C | Camera, macro, slow slides | Panel switched on so the front glows past the edge |
| 6 | 0:55 | A real TS2068, or a photo of one | Camera or still | If you have one, beside the panel |
| 7 | 1:10 | The panel running the TS-Pico ROM, side menu visible | Camera, straight on | Exposure for the screen (see filming notes) |
| 8 | 1:25 | A diagram: two cores, emulator on core 0, TS-Pico firmware on core 1 | Edit (graphic) | Simple boxes; PLAN.md's diagram is the source |
| 9 | 1:40 | The 64-column scene | Insert 0:05.7 to 0:17.5 | Full frame: let viewers read it |
| 10 | 1:52 | Hi-color | Insert 0:17.5 to 0:27.6 | |
| 11 | 2:02 | Two screens, flipping faster | Insert 0:27.6 to 0:39.1 | |
| 12 | 2:13 | Three voices | Insert 0:39.1 to 0:49.2 | |
| 13 | 2:23 | STARFALL card, then the game playing itself to GAME OVER | Insert 0:49.2 to 1:19.3 | The insert's game is the autoplay build |
| 14 | 2:53 | You playing Starfall on the panel: hands on the keyboard, the screen | Camera, two angles to cut between | Play until you lose; keep the reaction |
| 15 | 3:20 | The menu: tap **Load snapshot**, the list, a game loads | Camera, close on the side panel | Touch is the point: show the finger |
| 16 | 3:35 | `CAT` on the TS-Pico: the card's TAP folder listed | Camera, straight on | Type it on camera |
| 17 | 3:55 | `LOAD "tpi:..."` and `LOAD ""` of one of the test TAPs, loading | Camera | Pick something with a loading screen |
| 18 | 4:15 | **Save snapshot** from the menu, then the file on the card in a computer's file browser | Camera, then screen recording | Optional; cut first if long |
| 19 | 4:40 | Menu: **Cartridge**, then `OS-64.ROM`; the machine restarts into OS-64 | Camera, close on the side panel, then wide | One take |
| 20 | 5:00 | OS-64's 64-column screen; type a little | Camera, straight on | |
| 21 | 5:25 | Menu: **Cartridge**, **Eject**: back to BASIC | Camera | |
| 22 | 5:40 | The diagram again, then the repo's `machine/` folder | Edit, screen recording | |
| 23 | 6:10 | Terminal: `make -C test/machine compare` scrolling to its last line | Screen recording | Big font; dark theme |
| 24 | 6:40 | Terminal: `compare_frames.py --timing` reporting 2,451 of 2,451 frames | Screen recording | **The drop lands here** (see 7:00) |
| 25 | 7:15 | The panel close-up, macro on the pixels: the 3× scaling | Camera, macro | Show the hi-res scene's blended middle column |
| 26 | 7:35 | The panel, writing to flash: no blinking | Camera | Any snapshot save will do |
| 27 | 8:00 | `test/basic/q10probe.tap` running on the panel: its columns of numbers | Camera | |
| 28 | 8:45 | Chrome: the web installer page, Install, the port picker, the progress, "Installation complete" | Screen recording, plus the panel in a corner | Speed the progress up 4× |
| 29 | 9:30 | Pressing the panel's reset; it boots | Camera | |
| 30 | 9:40 | Unzipping the card files onto a microSD card; the card going in | Camera, then screen recording | |
| 31 | 10:00 | The GitHub repo page, scrolling past the photo | Screen recording | |
| 32 | 10:20 | Wide: the panel on the desk running the demo's title again, keyboard beside it | Camera, slow pull out | End on it; hold 5 seconds after the last word |

---

## The script

### 0:00 — the panel boots

[Silence for the first ten seconds: just the boot. Let the copyright line
appear and sit.]

This is a Timex Sinclair 2068.

[pause, two seconds]

Or rather: it's a seven-inch touch panel, pretending to be one, very
carefully.

### 0:10 — typing LOAD

It's loading from an SD card, through a TS-Pico, a modern SD-card interface
for the 2068. Except that there's no TS-Pico here either. That's emulated
too, running its own real firmware.

[let the title wipe in and the music start before speaking again]

### 0:30 — title card; the board

The board is Elecrow's CrowPanel Advanced, built round Espressif's ESP32-P4:
two RISC-V cores at three hundred and sixty megahertz, thirty-two megabytes
of RAM, a microSD slot, and a 1024 by 600 screen.

### 0:55 — the 2068

The 2068 was Timex's American take on the ZX Spectrum, from 1983. Same Z80,
same BASIC at heart, but with a proper sound chip, new screen modes, a
cartridge slot, and more ROM. The things the 2068 added are what this
project had to get right.

### 1:10 — the TS-Pico ROM running

The P4 has two cores, so each gets a job. Core zero is the 2068: a Z80, the
memory paging, the video chip and the sound chip, sixty times a second. Core
one runs MicroPython, and inside it, the TS-Pico's firmware, unchanged. The
two talk through a model of the TS-Pico's bus, byte by byte, the way the
real one does.

[the diagram]

To show what the 2068 can do that a Spectrum can't, I wrote a demo for it.

### 1:40 — 64 columns  `[insert 0:05.7]`

[let the first line type out before speaking]

First, five hundred and twelve by one ninety-two. Sixty-four columns of text,
from two display files at once, taking turns across each line.

[pause while the color pairs cycle]

### 1:52 — hi-color  `[insert 0:17.5]`

Next, hi-color. On a Spectrum, color comes in eight-by-eight blocks, which
is where color clash comes from. Here it's eight by one: a color for every
line of every character. Look at the title: several colors inside each
letter.

### 2:02 — two screens  `[insert 0:27.6]`

The 2068 also has a second screen. Draw on the hidden one, flip with a single
instruction.

[let it flip; say nothing until it is flipping every frame]

That's thirty flips a second now, and no tearing.

### 2:13 — three voices  `[insert 0:39.1]`

And all of it has had a soundtrack: the AY sound chip, three voices. Tune,
bass, and a chord that's really one voice running through three notes very
fast.

[let the bars move for three seconds]

### 2:23 — STARFALL  `[insert 0:49.2]`

Then a game, because a demo should end with one. Catch the stars.

[the game plays itself here; leave it]

### 2:48 — GAME OVER  `[insert 1:14.3]`

That was the demo playing itself, for the camera.

### 2:53 — playing it on the panel

This is me, on a Bluetooth keyboard that the panel pairs with from its own
menu.

[at least five seconds of play with no voice]

I'm better at writing it than playing it.

### 3:20 — the menu: snapshots

The strip down the side is the emulator's menu. It loads ROMs, saves and
restores the whole machine as a snapshot in the format Fuse uses, resets,
pairs the keyboard, and sets the volume.

### 3:35 — CAT on the TS-Pico

The card is laid out the way a real TS-Pico's is, so anything you already
have works.

[CAT lists the folder: let it fill the screen]

### 3:55 — loading a TAP

Mount a tape file by name, LOAD, and it loads at the speed the firmware
sends it.

[let the load run; talk again when the program appears]

### 4:15 — saving a snapshot  (cut first if long)

A snapshot goes to the same card, in a folder of its own, so you can take it
to a computer and open it in Fuse.

### 4:40 — the DOCK: OS-64

The newest piece is the cartridge slot, the DOCK. Cartridges go on the card
as files. Pick one from the menu and the machine restarts with it plugged in.

[the restart; let OS-64's screen settle]

### 5:00 — OS-64

This is Zebra's OS-64: a cartridge that turns the 2068 into a sixty-four
column machine. It's a good test, because a cartridge doesn't just add
memory. It swaps whole sections of the memory map in and out, while the
program runs.

### 5:25 — eject

And Eject puts it back the way it was.

### 5:40 — how it works

None of the 2068 is written from scratch. The machine comes from Fuse, the
long-running Spectrum emulator, which already had a 2068. I lifted its code
and fitted it to a smaller machine with one big rule: whatever Fuse does,
this does too.

### 6:10 — the comparison

So there's a test that runs the same ROMs in Fuse and in this, and compares
every register, the exact clock cycle within the frame, and the whole screen,
over three thousand frames. The sound is compared too, sample by sample.

### 6:40 — the TS-Pico's bytes

The TS-Pico got the same treatment. Its firmware's own test sessions run on
the panel, and every byte that crosses the bus is recorded and compared with
the same session in Fuse.

[point at the result line]

Two thousand four hundred and fifty-one bus frames. Two thousand four hundred
and fifty-one the same.

### 7:00 — the drop

[STOP TALKING. Let the screen land. At least three seconds.]

### 7:05

The firmware has no idea it isn't on a Pico.

### 7:15 — the pixels

The picture is three times the 2068's size, filling the panel's height. In
the sixty-four column mode a pixel is half as wide, so every pair of them
becomes three screen pixels, with the middle one blended.

### 7:35 — the blink

My favourite bug: every time the firmware wrote to flash, the whole screen
blinked. Writing to flash pauses the chip's caches, and the display needed
them at exactly that moment.

[beat]

The emulator itself uses about five milliseconds of every sixteen and a half.
There's room.

### 8:00 — what isn't known yet

One thing I can't check from here: how the 2068's video chip slows the
processor down when they both want memory. The emulator assumes it's the
Spectrum's pattern, because that's what Fuse assumes. If you own a real
2068, the repository has a short test program. Run it, and send me the
numbers.

### 8:45 — installing it

You don't need to build any of this. There's a web installer: plug the panel
in, open the page in Chrome, press Install.

[speed-ramped progress; let the music carry it]

### 9:30 — reset

When it says it's done, press reset. The installer leaves the board waiting
for more.

### 9:40 — the card

Then unzip the card files onto a microSD card. The ROMs are on it: Timex put
its software in the public domain, and the TS-Pico's is MIT-licensed.

### 10:00 — the repository

It's all on GitHub, under timex-sinclair-projects, called ts2068-p4: the
code, the notes on every decision, and the tests.

### 10:20 — out

A TS2068, a TS-Pico, and a cartridge slot, all on one small panel.

[hold on the picture for five seconds; let the score finish]

---

## Notes to the reader

- **Cut first if long:** the snapshot save at 4:15 (shot 18). After that, the
  "My favourite bug" paragraph at 7:35.
- **Protect:** the line at 6:40 and the silence after it. The rest of the
  video is there to make that number land.
- **The aside, if you want one:** at 2:13, that the demo's tune is original,
  written for this video, so nothing in it can be claimed.
- **Tone:** someone showing a friend something they made, pleased and
  precise, never selling it.
- **Read it slower than feels natural.**

### Check before recording

These are the claims to confirm, since you know them better than the notes
do:

- 1983 for the 2068's release.
- How the TS-Pico is introduced at 0:10. Give it the credit its makers would
  want, and name them if you like.
- The board's price, if you want to say it: the script leaves it out.

## Filming notes

- **Lock the camera to 60 fps and a 1/60 s shutter.** The panel refreshes at
  60.1 Hz; anything else rolls bands through the picture.
- **Expose for the screen**, not the room: two or three stops under what the
  camera wants, then light the desk to match.
- **Fight moiré** by keeping the panel slightly out of the focal plane on
  wide shots, or by angling it a few degrees. The macro shots are the
  exception: there the pixel grid is the subject.
- **The sound:** the panel's speaker is small. For shots 3 and 14, put a mic
  close to it, or lay the insert's audio under the camera picture. The tune is
  the same either way, though it won't be in sync.
- **The insert is 60 fps.** Edit on a 60 fps timeline and nothing is dropped.

## Remaking the files

```bash
make -C demo                    # showcase.tap, for the card
make -C demo autoplay           # showcase-auto.bin, the version that plays itself
make -C test/machine run_ts2068
```

The insert: run the autoplay build in `run_ts2068` for 9,000 frames with
`--video -` into ffmpeg (rawvideo rgb24 640×240 at 60.1145 fps, scaled 2×4
with `flags=neighbor` to 1280×960, padded to 1920×1080), and
`--watch 0xfc00` for the scene log. Then trim from frame 301 (where the demo
starts) to five seconds past GAME OVER, and mux the `--audio` file.

The score: `score.py video/cues.json score-raw.wav` from the
ts-program-demo-video skill's scripts, then a two-pass `loudnorm` to
-19 LUFS, -2 dBTP.
