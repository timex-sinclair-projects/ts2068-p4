# osd: the side panel's menu, above the on-screen keyboard (PLAN.md
# Phase 3, "OSD"), on a thread of its own.
#
#   import osd
#   osd.start()                  # starts the machine (emu.start) if need be
#
# The rows and taps are ts2068.osd() and ts2068.osd_tap() (platform/
# p4_osd.c), in a proportional font, with taps in pixels; the files and
# settings are emu.py's. The main page:
#
#   <the ROM>
#   <the cartridge, if one is in>
#   Load ROM          a ROM from /TS2068/ROMS, kept as the setting
#   Cartridge         one from /TS2068/DOCK, or eject it; the machine
#                     restarts with it, and it's kept as the setting
#   Load snapshot     from /TS2068/SNAPS
#   Save snapshot     to SNAPS, as SNAPnnn.szx, the next number free
#   Machine           Reset: the machine started again from the
#                     settings; fit or remove a PicoVideo board
#                     (machine/picovideo.h), kept as the setting, which
#                     restarts it
#   Keyboard          pair a Bluetooth keyboard, or forget it (btkbd.py);
#                     show or hide the on-screen keys
#   Vol  ----o----    a slider: tap it or drag along it
#
# A list page shows seven names at a time, with Back, up and down. The
# bottom row is the status line; the keyboard's progress shows there as it
# changes. The on-screen keyboard is hidden unless the "keyboard" setting
# asks for it, and always while a Bluetooth keyboard is connected; hidden,
# the rows grow to fill the side panel (ts2068.side_keyboard). The
# Bluetooth keyboard's volume keys move the volume 5 at a time, and mute
# goes to 0 and back.

import os
import time
import _thread

import btkbd
import emu
import ts2068

ROWS = 10
CHARS = 40                              # ts2068.osd keeps this many
PLAIN, INVERSE, BUTTON, SLIDER = 0, 1, 2, 3
SMALL = 16                              # added: the small size in tall rows
LIST_ROWS = 7                           # rows 1-7 of a list page
_VOLUME = "Vol\t%d"                       # a slider (p4_osd.h)
SLIDER_X0, SLIDER_X1 = 54, 214          # its track: P4_OSD_SLIDER_X0, _X1
SAVE_AFTER = 1000                       # ms the volume stays put before it's saved

_page = None                            # "main", "roms", "dock", "snaps" or "kbd"
_items = []
_top = 0
_status = ""
_running = False
_volume = None                          # as set; settings.json may lag
_volume_moved = None                    # ticks when it last moved, unsaved
_unmuted = None                         # the volume before mute
_keyboard = False                       # the on-screen one wanted


def _row(r, text, style=PLAIN):
    ts2068.osd(r, text[:CHARS], style)


def _say(text):
    global _status
    _status = text
    _row(ROWS - 1, text, PLAIN + SMALL)


def _main():
    global _page
    _page = "main"
    s = emu.settings()
    _row(0, s["rom"], INVERSE)
    _row(1, s["dock"] and "Cartridge: " + s["dock"], PLAIN + SMALL)
    _row(2, "Load ROM", BUTTON)
    _row(3, "Cartridge", BUTTON)
    _row(4, "Load snapshot", BUTTON)
    _row(5, "Save snapshot", BUTTON)
    _row(6, "Machine", BUTTON)
    _row(7, "Keyboard", BUTTON)
    _row(8, _VOLUME % _volume, SLIDER)
    _say(_status)


def _list(page, title, items):
    global _page, _items, _top
    _page, _items, _top = page, items, 0
    _row(0, title, INVERSE)
    _show_list()


def _show_list():
    for i in range(LIST_ROWS):
        n = _top + i
        if n < len(_items):
            _row(1 + i, _items[n], BUTTON)
        else:
            _row(1 + i, "(none)" if n == 0 else "")
    _row(8, "< Back\tUp\tDown")
    _say("%d-%d of %d" % (_top + 1 if _items else 0,
                          min(_top + LIST_ROWS, len(_items)), len(_items)))


def _roms():
    """What can be booted: 32K files, and 16K HOME ROMs named *-0.* whose
    *-1.* EXROM is there too. -> [(name, exrom or None)]"""
    names = emu.roms()
    out = []
    with emu._Card():
        for n in names:
            size = os.stat(emu.DIR + "/ROMS/" + n)[6]
            if size == 0x8000:
                out.append((n, None))
            elif size == 0x4000 and "-0." in n and n.replace("-0.", "-1.") in names:
                out.append((n, n.replace("-0.", "-1.")))
    return out


def _next_snap_name():
    have = set(n.upper() for n in emu.snapshots())
    for i in range(1, 1000):
        n = "SNAP%03d.SZX" % i
        if n not in have:
            return n
    raise OSError("SNAPS is full")


def _tap_main(row, x):
    global _roms_found
    if row == 2:
        _roms_found = _roms()
        _list("roms", "Load ROM", [n for n, _ in _roms_found])
    elif row == 3:
        cart = emu.settings()["dock"]
        _list("dock", "Cartridge", (["Eject " + cart] if cart else []) + emu.docks())
    elif row == 4:
        _list("snaps", "Load snapshot", emu.snapshots())
    elif row == 5:
        name = _next_snap_name()
        _say("Saving...")
        emu.save_snapshot(name)
        _say("Saved " + name)
    elif row == 6:
        _list("machine", "Machine", ["Reset",
              "Remove PicoVideo" if emu.settings()["picovideo"] else "Fit PicoVideo"])
    elif row == 7:
        name = btkbd.saved()
        _list("kbd", "Keyboard", ["Pair a keyboard"] + (["Forget " + name] if name else []) +
              ["Hide on-screen keys" if _keyboard else "Show on-screen keys"])
    elif row == 8:
        if x < SLIDER_X0 - 12:          # the label: not the track
            return
        x = min(max(x, SLIDER_X0), SLIDER_X1)
        _set_volume((x - SLIDER_X0) * 100 // (SLIDER_X1 - SLIDER_X0))


def _set_volume(v):
    """The volume now, and on the slider; saved once it stays put"""
    global _volume, _volume_moved
    v = min(max(v, 0), 100)
    if v == _volume:
        return
    _volume = v
    _volume_moved = time.ticks_ms()
    ts2068.volume(v)
    if _page == "main":
        _row(8, _VOLUME % v, SLIDER)
    _say("Volume %d" % v)


def _volume_key(k):
    global _unmuted
    if k == "mute":
        if _volume:
            _unmuted = _volume
            _set_volume(0)
        else:
            _set_volume(_unmuted or 10)
    else:
        _unmuted = None
        _set_volume((_volume or 0) + (5 if k == "up" else -5))


def _tap_list(row, x):
    global _top, _keyboard
    if row == 8:
        if x < 88:
            _main()
        elif x < 134:
            _top = max(0, _top - LIST_ROWS)
            _show_list()
        elif _top + LIST_ROWS < len(_items):
            _top += LIST_ROWS
            _show_list()
        return
    n = _top + row - 1
    if not 1 <= row <= LIST_ROWS or n >= len(_items):
        return
    if _page == "machine":
        item = _items[n]
        if item == "Reset":
            _say("Resetting...")
            emu.start()
            _main()
            _say("Reset")
            return
        on = item.startswith("Fit")
        _say("Restarting...")
        emu.save(picovideo=on)
        emu.start()
        _main()
        _say("PicoVideo " + ("fitted" if on else "removed"))
        return
    if _page == "kbd":
        item = _items[n]
        _main()
        if item.endswith("on-screen keys"):
            _keyboard = item.startswith("Show")
            emu.save(keyboard=_keyboard)
            _say("On-screen keys " + ("shown" if _keyboard else "hidden"))
            return
        if n == 0:
            btkbd.pair()
        else:
            btkbd.forget()
        _say(btkbd.status())
    elif _page == "dock":
        name = _items[n]
        if name.startswith("Eject ") and n == 0 and emu.settings()["dock"]:
            name = ""
        _say("Starting with " + name if name else "Ejecting...")
        emu.save(dock=name)
        emu.start()
        _main()
        _say("Started with " + name if name else "Ejected")
    elif _page == "roms":
        name, exrom = _roms_found[n]
        _say("Starting " + name)
        changes = {"rom": name}
        if exrom:
            changes["exrom"] = exrom
        emu.save(**changes)
        emu.start()
        _main()
        _say("Started " + name)
    else:
        _say("Loading " + _items[n])
        emu.load_snapshot(_items[n])
        _main()
        _say("Loaded " + _items[n])


def _loop():
    global _volume_moved
    kbd = btkbd.status()
    shown = None
    while True:
        if btkbd.status() != kbd:
            kbd = btkbd.status()
            _say(kbd)
        want = _keyboard and not btkbd.connected()
        if want != shown:
            shown = want
            ts2068.side_keyboard(shown)
        for k in btkbd.volume_keys():
            _volume_key(k)
        btkbd.tick()
        if _volume_moved is not None and time.ticks_diff(time.ticks_ms(), _volume_moved) > SAVE_AFTER:
            _volume_moved = None
            try:
                emu.save(volume=_volume)
            except Exception as e:
                _say("Error: %s" % e)
        tap = ts2068.osd_tap()
        if tap:
            try:
                (_tap_main if _page == "main" else _tap_list)(*tap)
            except Exception as e:
                _say("Error: %s" % e)
        else:
            time.sleep_ms(30)


def start():
    """Start the machine if it isn't running, and the menu once"""
    global _running, _volume, _keyboard
    if not ts2068.run_status()["running"]:
        emu.start()
    s = emu.settings()
    _volume, _keyboard = s["volume"], s["keyboard"]
    _main()
    if not _running:
        _running = True
        _thread.stack_size(16 * 1024)
        _thread.start_new_thread(_loop, ())
