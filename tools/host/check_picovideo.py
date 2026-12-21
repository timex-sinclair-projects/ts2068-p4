#!/usr/bin/env python3
"""Check the PicoVideo board's ULAplus palette and mode 7 on the host
(machine/picovideo.h): run test/basic/picovideo.asm's two programs in
run_ts2068 with --picovideo, and without, and look at the pictures.

    make -C test/machine picovideo

No reference emulator has ULAplus for the TS2068, so the colours are
checked against what the program set, by PicoVideo 4.6's rules
(coreV/displayProc80.c): ink and paper from the palette's table picked
by the attribute's bits 6-7, the border from table 0's paper.
"""

import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
RUN = os.path.join(ROOT, "test", "machine", "run_ts2068")
ROMS = os.path.join(ROOT, "third_party", "fuse-tspico", "roms")
BASIC = os.path.join(ROOT, "test", "basic")

PLUS_INK, PLUS_PAPER, BORDER_COLOR = 0xE0, 0x1C, 0x03
FUSE = [(0, 0, 0), (0, 0, 0xc0), (0xc0, 0, 0), (0xc0, 0, 0xc0),
        (0, 0xc0, 0), (0, 0xc0, 0xc0), (0xc0, 0xc0, 0), (0xc0, 0xc0, 0xc0)]


def rgb332(c):
    """run_ts2068's GGGRRRBB: each level spread evenly"""
    return ((c >> 2 & 7) * 255 // 7, (c >> 5) * 255 // 7, (c & 3) * 255 // 3)


def font_glyph(code):
    """A character's 8 lines from the board's font at power-on"""
    import re
    with open(os.path.join(ROOT, "machine", "picovideo_font.c")) as f:
        rows = re.findall(r"^  ((?:0x[0-9a-f]{2}, ){8}) /\* ([0-9A-F]{2})h", f.read(), re.M)
    vals = dict((int(c, 16), [int(v, 16) for v in r.split(", ") if v]) for r, c in rows)
    assert len(vals) == 256
    return vals[code]


def run(prog, board, tmp, frames=320, extra=(), raw=False):
    screen = os.path.join(tmp, "screen.ppm")
    ram = os.path.join(tmp, "ram.bin")
    cmd = [RUN, "--rom0", os.path.join(ROMS, "tc2068-0.rom"),
           "--rom1", os.path.join(ROMS, "tc2068-1.rom"), "--frames", str(frames),
           "--screen", screen, "--ram", ram, *extra]
    if prog:
        cmd += ["--call", "0x8000", os.path.join(BASIC, prog)]
    if board:
        cmd.append("--picovideo")
    subprocess.run(cmd, check=True)
    with open(screen, "rb") as f:
        data = f.read()
    if raw:
        with open(ram, "rb") as f:
            return data, f.read()
    header_end = 0
    for _ in range(3):                  # P6, size, depth
        header_end = data.index(b"\n", header_end) + 1
    pix = data[header_end:]
    with open(ram, "rb") as f:
        mem = f.read()

    def px(x, y):
        i = 3 * (y * 640 + x)
        return tuple(pix[i:i + 3])
    return px, mem


def check(name, got, want, failures):
    if got != want:
        failures.append(f"{name}: {got}, want {want}")


def main():
    failures = []
    with tempfile.TemporaryDirectory() as tmp:
        # The palette: x 64 + 2*8*col, y 24 + line; each band is 48 lines
        px, mem = run("picovideo-plus.bin", True, tmp)
        for t in range(4):
            y = 24 + 48 * t + 20
            check(f"table {t} ink", px(64 + 100, y), rgb332(PLUS_INK + t), failures)
            check(f"table {t} paper", px(64 + 400, y), rgb332(PLUS_PAPER + t), failures)
        check("border", px(10, 10), rgb332(BORDER_COLOR), failures)
        check("border right", px(630, 120), rgb332(BORDER_COLOR), failures)
        peek = lambda a: mem[a - 0x4000]
        check("register 7Fh", peek(0x9000), 0x46, failures)
        check("entry 1 read back", peek(0x9001), PLUS_INK, failures)
        check("port 21h", peek(0x9002), 0x5A, failures)

        # Without the board: none of it, the ports read FFh
        px, mem = run("picovideo-plus.bin", False, tmp)
        check("no board: ink", px(64 + 100, 44), FUSE[1], failures)
        check("no board: paper", px(64 + 400, 44), FUSE[2], failures)
        check("no board: border", px(10, 10), FUSE[5], failures)
        check("no board: 7Fh", mem[0x9000 - 0x4000], 0xFF, failures)

        # Mode 7: DF1's 8 pixels red ink, DF2's 8 green paper, by turns
        px, mem = run("picovideo-mode7.bin", True, tmp)
        y = 24 + 100
        for col in (0, 13, 31):
            x = 64 + 16 * col
            check(f"mode 7 column {col} DF1", px(x + 3, y), FUSE[2], failures)
            check(f"mode 7 column {col} DF2", px(x + 11, y), FUSE[4], failures)
        check("mode 7 border, the ROM's white", px(10, 10), FUSE[7], failures)

        # Quad colour: 2-wide pixels, x 64 + 2 * pixel, y 24 + line
        quad = [0x03, 0x1C, 0xE0, 0xFF]
        px, mem = run("picovideo-quad.bin", True, tmp)
        for band in range(4):
            check(f"quad band {band}", px(64 + 50, 24 + 8 * band + 4), rgb332(quad[band]), failures)
        y = 24 + 150
        for col in (0, 20):
            for i, q in enumerate((0, 1, 2, 3, 3, 2, 1, 0)):
                check(f"quad stripes column {col} pixel {i}",
                      px(64 + 16 * col + 2 * i, y), rgb332(quad[q]), failures)
        check("quad border, on a picture line", px(10, 100), rgb332(0x14), failures)
        check("quad: no board", run("picovideo-quad.bin", False, tmp)[0](64 + 50, 28) == rgb332(0x03), False, failures)

        # Through: each column CCh (DF1) then F0h (the board's DF2), black on white
        px, mem = run("picovideo-through.bin", True, tmp)
        ink, paper = FUSE[0], FUSE[7]
        y = 24 + 77
        for col in (0, 31):
            x = 64 + 16 * col
            got = [px(x + i, y) for i in range(16)]
            want = [ink if (0xCC << 8 | 0xF0) & (0x8000 >> i) else paper for i in range(16)]
            check(f"through column {col}", got, want, failures)
        check("through: the 2068's RAM", mem[0], 0xCC, failures)

        # 80 columns: x 8 * column, y 24 + 8 * row + line
        A = font_glyph(ord("A"))
        BOX = [0xFF, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0xFF]
        px, mem = run("picovideo-text80.bin", True, tmp)

        def cell(col, row, glyph, ink, paper):
            for line in range(8):
                got = [px(8 * col + i, 24 + 8 * row + line) for i in range(8)]
                want = [ink if glyph[line] & (0x80 >> i) else paper for i in range(8)]
                check(f"80 columns: column {col} row {row} line {line}", got, want, failures)
        cell(0, 0, A, FUSE[0], FUSE[7])
        cell(1, 0, BOX, FUSE[2], FUSE[7])
        cell(79, 23, BOX, FUSE[2], FUSE[7])
        cell(40, 12, A, FUSE[0], FUSE[7])
        check("80 columns: the border above", px(300, 10), FUSE[7], failures)

        # Mode 9: x 64 + pixel, y 24 + line, a byte a pixel
        def grid(x, y):
            return (y // 12) * 16 + x // 32

        def bands(x, y):
            return 0xFF if x in (0, 511) or y in (0, 191) else (x + 2 * y) & 0xFF
        for show, colour in ((0, grid), (1, bands)):
            px, mem = run(f"picovideo-hi8-{show}.bin", True, tmp, 900)
            for x, y in ((0, 0), (31, 11), (32, 12), (300, 100), (511, 191), (256, 5), (1, 1), (510, 190)):
                check(f"mode 9 page {show} pixel {x},{y}", px(64 + x, 24 + y), rgb332(colour(x, y)), failures)
            check(f"mode 9 page {show}: the border, the 2068's blue", px(10, 100), rgb332(0x02), failures)
            check(f"mode 9 page {show}: 50h, 53h read back", tuple(mem[0x9000 - 0x4000:0x9002 - 0x4000]), (show, 0), failures)

        # Snapshots: run on, or save and load again and run on, the same
        szx = os.path.join(tmp, "board.szx")
        for prog, frames in (("plus", 320), ("quad", 320), ("text80", 320),
                             ("mode7", 320), ("through", 320), ("hi8-1", 900)):
            want = run(f"picovideo-{prog}.bin", True, tmp, frames + 3, raw=True)
            run(f"picovideo-{prog}.bin", True, tmp, frames, ("--save-szx", szx))
            got = run(None, True, tmp, 3, ("--load-szx", szx), raw=True)
            check(f"snapshot of {prog}: the picture, run on", got[0] == want[0], True, failures)
            check(f"snapshot of {prog}: RAM, run on", got[1] == want[1], True, failures)
            size = os.path.getsize(szx)
            pages = 2 if prog == "hi8-1" else 0
            check(f"snapshot of {prog}: its size", size,
                  49327 + 8 + 67 + 8 + 1 + 32 + 2048 + 16384 + pages * (8 + 1 + 512 * 192), failures)
        # Without the board, the snapshot loads and the picture is RAM's
        run("picovideo-quad.bin", True, tmp, 320, ("--save-szx", szx))
        got = run(None, False, tmp, 3, ("--load-szx", szx), raw=True)
        want = run("picovideo-quad.bin", False, tmp, 323, raw=True)
        check("board snapshot without the board: RAM", got[1] == want[1], True, failures)

    for f in failures:
        print("FAIL " + f)
    print("check_picovideo: " + ("FAIL" if failures else "PASS"))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
