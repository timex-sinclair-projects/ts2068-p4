// ts2068: the emulated TS2068 (machine/) as a MicroPython module: the
// Phase 2 benchmark, and the machine running in real time on the panel.
//
//   import ts2068
//   ts2068.bench(home_rom, exrom)    # starts on core 0, returns at once
//   ts2068.status()                  # -> dict; state "done" when finished
//
//   ts2068.run(home_rom, exrom)      # real time on core 0, drawn on the panel,
//                                    # with sound and the on-screen keyboard
//   ts2068.run(home, ex, False, False, True, True)   # and the TS-Pico: ports
//                                    # 0Eh/0Fh to the firmware via p4bridge
//   ts2068.run_status()              # -> dict of frame timings
//   ts2068.volume(10)                # 0-100
//   ts2068.dock(dck)                 # a DOCK cartridge (.dck bytes), or None:
//                                    # while stopped; run() boots with it
//   ts2068.stop()
//   ts2068.snapshot()                # -> SZX bytes (machine/szx.c)
//   ts2068.load_snapshot(data)       # after run(), running or stopped
//   ts2068.keys(rows)                # hold keys (8 half-rows); keys() releases
//   ts2068.peek(addr, n), ts2068.poke(addr, data)   # HOME RAM, for scripts
//   ts2068.screen_text()             # -> the screen as 24 lines of text
//   ts2068.pico_trace(n)             # keep the next n TS-Pico bus frames;
//   ts2068.pico_trace()              # -> them, 3 bytes each
//   ts2068.osd(row, text, style=0)   # the side panel's menu rows (osd.py)
//   ts2068.osd_tap()                 # -> (row, x) of a tap, or None
//   ts2068.display_check()           # -> pixels differing from the machine
//
// The benchmark boots the ROM, types the fixed BASIC loop
// (test/machine/basic_loop.c), and times every frame with nothing else
// running: no display, no audio, no TS-Pico. Frames from `start` to the
// end are the measured window; the BASIC loop runs through all of it.
// At the end it reports an FNV-1a hash of the 48K of HOME RAM, which a
// host run of the same frames (run_ts2068 --bench --ram) must match.

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"

#include "py/mphal.h"

#include "py/runtime.h"

#include "basic_loop.h"
#include "machine.h"
#include "p4bridge.h"
#include "p4_audio.h"
#include "p4_display.h"

_Static_assert(P4_DISPLAY_LINE_RGB == TS2068_LINE_RGB && P4_DISPLAY_LINE_WIDE == TS2068_LINE_WIDE,
               "ts2068_render_line's flags, as the display takes them");
#include "p4_keyboard.h"
#include "p4_osd.h"
#include "p4_touch.h"
#include "z80_core.h"

#define BENCH_CORE 0
#define BENCH_PRIORITY 5
#define BENCH_STACK 4096
#define FRAME_BUDGET_US 16635           // one 60.1145 Hz frame
#define SAMPLE_RATE 44100
#define ROM_FONT 0x3d00                 // the HOME ROM's character set
#define HIST_BUCKETS 20                 // 1 ms each; the last takes the rest

static struct {
    volatile enum { IDLE, RUNNING, DONE } state;
    volatile uint32_t frame;
    uint32_t frames, start;
    uint64_t boot_us, window_us;        // frames before `start`, and from it
    uint32_t min_us, max_us, over_budget;
    uint32_t hist[HIST_BUCKETS];
    uint32_t ram_hash;
    ts2068_state_t cpu;
} b;

// run(): see below
static struct {
    volatile bool running, stop;
    bool demo, sound;
    volatile uint32_t frame;
    uint32_t late;
    uint64_t emu_us, display_us;
    uint32_t emu_max, display_max, work_max;
    int64_t started;
    uint64_t audio_wait_us, touch_us;
    uint32_t pico_waits, pico_wait_max; // IN (0Eh) over 1 ms, and the longest
    uint64_t pico_wait_us;
} r;
static uint8_t font[96 * 8];             // the ROM's, for screen_text()
static uint8_t injected[8] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
static bool machine_ready;              // run() has initialised the machine
static bool picovideo_wanted;           // picovideo(): from the next run()

// A snapshot asked for while the machine runs: the run task takes it
// between frames, then clears op
static struct {
    volatile enum { SNAP_NONE, SNAP_SAVE, SNAP_LOAD } op;
    uint8_t *buf;
    size_t len;
    int result;
} snap;
static esp_timer_handle_t tick;
static TaskHandle_t run_handle;

static uint32_t fnv1a(const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    while (n--) {
        h = (h ^ *p++) * 16777619u;
    }
    return h;
}

static void bench_task(void *arg) {
    (void)arg;
    for (uint32_t i = 0; i < b.frames; i++) {
        basic_loop_frame(i);
        int64_t t0 = esp_timer_get_time();
        ts2068_run_frame();
        uint32_t dt = esp_timer_get_time() - t0;
        if (i < b.start) {
            b.boot_us += dt;
        } else {
            b.window_us += dt;
            if (dt < b.min_us) {
                b.min_us = dt;
            }
            if (dt > b.max_us) {
                b.max_us = dt;
            }
            if (dt > FRAME_BUDGET_US) {
                b.over_budget++;
            }
            uint32_t k = dt / 1000;
            b.hist[k < HIST_BUCKETS ? k : HIST_BUCKETS - 1]++;
        }
        b.frame = i + 1;
    }
    b.ram_hash = fnv1a(ts2068_home_ram(), 0xc000);
    ts2068_get_state(&b.cpu);
    b.state = DONE;
    vTaskDelete(NULL);
}

// bench(home_rom, exrom, frames=2800, start=300)
static mp_obj_t bench(size_t n_args, const mp_obj_t *args) {
    if (b.state == RUNNING || r.running) {
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("already running"));
    }
    mp_buffer_info_t home, ex;
    mp_get_buffer_raise(args[0], &home, MP_BUFFER_READ);
    mp_get_buffer_raise(args[1], &ex, MP_BUFFER_READ);
    if (home.len != 0x4000) {
        mp_raise_ValueError(MP_ERROR_TEXT("HOME ROM: not 16K"));
    }
    ts2068_config_t cfg = {
        .home_rom = home.buf, .exrom = ex.buf, .exrom_size = ex.len,
    };
    if (ts2068_init(&cfg)) {           // copies the ROMs: the buffers may go
        mp_raise_ValueError(MP_ERROR_TEXT("EXROM: not 8K or 16K"));
    }
    memset(&b, 0, sizeof(b));
    b.frames = n_args > 2 ? mp_obj_get_int(args[2]) : 2800;
    b.start = n_args > 3 ? mp_obj_get_int(args[3]) : 300;
    b.min_us = UINT32_MAX;
    b.state = RUNNING;
    if (xTaskCreatePinnedToCore(bench_task, "ts2068", BENCH_STACK, NULL,
        BENCH_PRIORITY, NULL, BENCH_CORE) != pdPASS) {
        b.state = IDLE;
        mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("bench task"));
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(bench_obj, 2, 4, bench);

// run(home_rom, exrom, demo=False, redraw_all=False, sound=True): the
// machine in real time on core 0, each frame drawn on the panel
// (platform/p4_display.c). With sound, each frame's samples go to the
// speakers (platform/p4_audio.c), and waiting for room in the I2S buffers
// paces the frames: the audio clock is the master. Without, an esp_timer
// wakes the task at 60.1145 Hz, and a tick that comes while a frame is
// still running is counted as late. demo=True types the benchmark's BASIC
// loop once the ROM has booted. redraw_all=True converts every line of
// every frame, for measuring the display's worst case. The sound can't be
// turned off once a run has had it (ts2068_sound_init is once only), so
// compare sound=False on a fresh boot. The keyboard is on the screen
// (platform/p4_keyboard.c): the touches are read at the start of each
// frame, unless demo=True, which does its own typing.


// The side panel: the menu rows above, the keyboard below
static int side_draw(uint16_t *fb, int buffer, int shown) {
    int keys = p4_keyboard_draw(fb, buffer, shown);
    int menu = p4_osd_draw(fb, buffer, shown);
    return keys | menu;
}

static void tick_cb(void *arg) {
    (void)arg;
    xTaskNotifyGive(run_handle);
}

static void snap_do(void) {
    if (snap.op == SNAP_SAVE) {
        snap.result = ts2068_szx_save(snap.buf, snap.len);
    } else {
        snap.result = ts2068_szx_load(snap.buf, snap.len);
    }
}

static void run_task(void *arg) {
    (void)arg;
    while (!r.stop) {
        if (snap.op != SNAP_NONE) {
            __sync_synchronize();       // see buf and len as they were set
            snap_do();
            __sync_synchronize();       // and the caller, the result
            snap.op = SNAP_NONE;
        }
        if (!r.sound) {
            uint32_t n = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
            if (n == 0) {
                continue;
            }
            r.late += n - 1;
        }
        if (r.demo) {
            basic_loop_frame(r.frame);
        } else {
            int64_t t = esp_timer_get_time();
            p4_touch_point_t points[P4_TOUCH_MAX];
            uint8_t rows[8];
            int n = p4_touch_read(points, P4_TOUCH_MAX);
            p4_keyboard_touch(points, n, rows);
            for (int i = 0; i < 8; i++) {
                rows[i] &= injected[i];
            }
            p4_osd_touch(points, n);
            ts2068_set_keyboard(rows);
            r.touch_us += esp_timer_get_time() - t;
        }
        int64_t t0 = esp_timer_get_time();
        ts2068_run_frame();
        int64_t t1 = esp_timer_get_time();
        p4_display_ts2068(ts2068_render_line);
        int64_t t2 = esp_timer_get_time();
        uint32_t emu = t1 - t0, display = t2 - t1;
        r.emu_us += emu;
        r.display_us += display;
        if (emu > r.emu_max) {
            r.emu_max = emu;
        }
        if (display > r.display_max) {
            r.display_max = display;
        }
        if (t2 - t0 > r.work_max) {
            r.work_max = t2 - t0;
        }
        if (r.sound) {
            int count;
            const int16_t *samples = ts2068_sound_samples(&count);
            r.audio_wait_us += p4_audio_write(samples, count);
        }
        r.frame++;
    }
    if (r.sound) {
        p4_audio_stop();
    } else {
        esp_timer_stop(tick);
    }
    r.running = false;
    vTaskDelete(NULL);
}

// Ports 0Eh/0Fh, from the run task on core 0, to the firmware on core 1.
// The ops are the same numbers on both sides (machine.h, p4bridge.h).
// pico_trace(n): every frame is kept, 3 bytes each (op, value, reply), as
// tools/p4/pack_frames.py packs a trace, until n are
static uint8_t *trace;
static uint32_t trace_max, trace_n;

static uint8_t tspico_frame(uint8_t op, uint8_t value, void *ctx) {
    uint8_t b;
    if (op != TS2068_TSPICO_IN_DATA) {
        b = p4bridge_frame(op, value);
    } else {
        int64_t t = esp_timer_get_time();
        b = p4bridge_frame(op, value);
        uint32_t dt = esp_timer_get_time() - t;
        if (dt > 1000) {
            r.pico_waits++;
            r.pico_wait_us += dt;
            if (dt > r.pico_wait_max) {
                r.pico_wait_max = dt;
            }
        }
    }
    if (trace_n < trace_max) {
        uint8_t *p = trace + 3 * trace_n;
        p[0] = op;
        p[1] = value;
        p[2] = b;
        trace_n++;
    }
    return b;
}

// pico_trace(n): start keeping the next n frames (0 stops and frees);
// pico_trace(): the frames kept so far, as bytes
static mp_obj_t pico_trace(size_t n_args, const mp_obj_t *args) {
    if (n_args == 0) {
        uint32_t n = trace_n;
        return mp_obj_new_bytes(trace, 3 * n);
    }
    uint32_t n = mp_obj_get_int(args[0]);
    trace_max = 0;                      // the run task stops adding
    __sync_synchronize();
    heap_caps_free(trace);
    trace = NULL;
    trace_n = 0;
    if (n) {
        trace = heap_caps_malloc(3 * n, MALLOC_CAP_SPIRAM);
        if (!trace) {
            mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("pico_trace"));
        }
        __sync_synchronize();
        trace_max = n;
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(pico_trace_obj, 0, 1, pico_trace);

static mp_obj_t run(size_t n_args, const mp_obj_t *args) {
    if (r.running || b.state == RUNNING) {
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("already running"));
    }
    mp_buffer_info_t home, ex;
    mp_get_buffer_raise(args[0], &home, MP_BUFFER_READ);
    mp_get_buffer_raise(args[1], &ex, MP_BUFFER_READ);
    if (home.len != 0x4000) {
        mp_raise_ValueError(MP_ERROR_TEXT("HOME ROM: not 16K"));
    }
    esp_err_t err = p4_display_init();
    if (err != ESP_OK) {
        mp_raise_msg_varg(&mp_type_OSError, MP_ERROR_TEXT("display: %s"),
            esp_err_to_name(err));
    }
    if (!tick) {
        const esp_timer_create_args_t targs = { .callback = tick_cb, .name = "ts2068" };
        if (esp_timer_create(&targs, &tick) != ESP_OK) {
            mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("timer"));
        }
    }
    ts2068_config_t cfg = {
        .home_rom = home.buf, .exrom = ex.buf, .exrom_size = ex.len,
    };
    if (n_args > 5 && mp_obj_is_true(args[5])) {
        if (!p4bridge_init()) {
            mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("p4bridge"));
        }
        cfg.tspico = tspico_frame;
    }
    bool sound = n_args <= 4 || mp_obj_is_true(args[4]);
    if (sound && (err = p4_audio_init(SAMPLE_RATE)) != ESP_OK) {
        mp_raise_msg_varg(&mp_type_OSError, MP_ERROR_TEXT("audio: %s"),
            esp_err_to_name(err));
    }
    if ((err = p4_touch_init()) != ESP_OK) {
        mp_raise_msg_varg(&mp_type_OSError, MP_ERROR_TEXT("touch: %s"),
            esp_err_to_name(err));
    }
    if (ts2068_init(&cfg)) {
        mp_raise_ValueError(MP_ERROR_TEXT("EXROM: not 8K or 16K"));
    }
    if (ts2068_set_picovideo(picovideo_wanted)) {
        mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("PicoVideo"));
    }
    machine_ready = true;
    memcpy(font, (const uint8_t *)home.buf + ROM_FONT, sizeof(font));
    p4_keyboard_init((const uint8_t *)home.buf + ROM_FONT);
    p4_osd_init();
    p4_display_set_side(side_draw);
    if (sound && ts2068_sound_init(SAMPLE_RATE)) {
        mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("sound"));
    }
    memset(&r, 0, sizeof(r));
    r.sound = sound;
    r.demo = n_args > 2 && mp_obj_is_true(args[2]);
    p4_display_redraw_all(n_args > 3 && mp_obj_is_true(args[3]));
    r.running = true;
    if (sound) {
        p4_audio_start();
    }
    if (xTaskCreatePinnedToCore(run_task, "ts2068", BENCH_STACK, NULL,
        BENCH_PRIORITY, &run_handle, BENCH_CORE) != pdPASS) {
        r.running = false;
        mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("run task"));
    }
    r.started = esp_timer_get_time();
    if (!sound) {
        esp_timer_start_periodic(tick, FRAME_BUDGET_US);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(run_obj, 2, 6, run);

// dock(data): insert a .dck cartridge, or eject with None. Only while
// stopped: run() then boots with it, as a TS2068 powered on with a
// cartridge in. machine/ copies it into one allocation (PSRAM).
static mp_obj_t dock(mp_obj_t data) {
    if (r.running || b.state == RUNNING) {
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("stop() first"));
    }
    if (data == mp_const_none) {
        ts2068_dock_eject();
        return mp_const_none;
    }
    mp_buffer_info_t d;
    mp_get_buffer_raise(data, &d, MP_BUFFER_READ);
    int err = ts2068_dock_insert(d.buf, d.len);
    if (err == TS2068_DCK_MEMORY) {
        mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("cartridge"));
    } else if (err) {
        mp_raise_ValueError(MP_ERROR_TEXT("cartridge: not a .dck file"));
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(dock_obj, dock);

// A PicoVideo board (machine/picovideo.h): picovideo(on) fits it or not
// from the next run(), the board's power with the machine's; picovideo()
// says whether it's fitted now.
static mp_obj_t picovideo(size_t n_args, const mp_obj_t *args) {
    if (n_args) {
        picovideo_wanted = mp_obj_is_true(args[0]);
        return mp_const_none;
    }
    return mp_obj_new_bool(machine_ready && ts2068_picovideo());
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(picovideo_obj, 0, 1, picovideo);

static mp_obj_t volume(mp_obj_t percent) {
    p4_audio_volume(mp_obj_get_int(percent));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(volume_obj, volume);

static mp_obj_t stop(void) {
    if (r.running) {
        r.stop = true;
        while (r.running) {
            mp_hal_delay_ms(10);
        }
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(stop_obj, stop);

// Between frames: by the run task while it runs, here when stopped
static int snap_request(int op, uint8_t *buf, size_t len) {
    if (!machine_ready) {
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("run() first"));
    }
    snap.buf = buf;
    snap.len = len;
    __sync_synchronize();               // before the other core sees op
    snap.op = op;
    if (r.running) {
        while (snap.op != SNAP_NONE && r.running) {
            mp_hal_delay_ms(1);
        }
    }
    __sync_synchronize();
    if (snap.op != SNAP_NONE) {         // stopped, or it stopped first
        snap_do();
        snap.op = SNAP_NONE;
    }
    return snap.result;
}

// snapshot() -> the machine as an SZX file, uncompressed (about 48K; with a
// PicoVideo board up to 260K, its mode 9 pages saved only if used)
static mp_obj_t snapshot(void) {
    vstr_t v;
    vstr_init_len(&v, ts2068_szx_size());
    v.len = snap_request(SNAP_SAVE, (uint8_t *)v.buf, v.len);
    return mp_obj_new_bytes_from_vstr(&v);
}
static MP_DEFINE_CONST_FUN_OBJ_0(snapshot_obj, snapshot);

// load_snapshot(data): restore an SZX file, compressed or not, into the
// machine run() set up (the ROMs are run()'s)
static mp_obj_t load_snapshot(mp_obj_t data) {
    mp_buffer_info_t b;
    mp_get_buffer_raise(data, &b, MP_BUFFER_READ);
    int err = snap_request(SNAP_LOAD, b.buf, b.len);
    if (err) {
        static const char *const why[] = {
            "not a TS2068 SZX file", "corrupt", "needs a DOCK, or too old",
            "a compressed page didn't inflate",
        };
        mp_raise_msg_varg(&mp_type_ValueError, MP_ERROR_TEXT("snapshot: %s"),
            err >= -4 ? why[-err - 1] : "?");
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(load_snapshot_obj, load_snapshot);

// For scripts and tests (tools/p4/session.py): HOME RAM read and written
// from core 1 while the machine runs, as a debugger would, and the screen
// read back as text in the ROM's character set (font, copied by run())

static uint8_t *ram_at(mp_int_t addr, size_t n) {
    if (!machine_ready || addr < 0x4000 || addr + n > 0x10000) {
        mp_raise_ValueError(MP_ERROR_TEXT("HOME RAM is 4000h-FFFFh"));
    }
    return ts2068_home_ram() + addr - 0x4000;
}

// peek(addr, n=1) -> bytes
static mp_obj_t peek(size_t n_args, const mp_obj_t *args) {
    size_t n = n_args > 1 ? mp_obj_get_int(args[1]) : 1;
    return mp_obj_new_bytes(ram_at(mp_obj_get_int(args[0]), n), n);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(peek_obj, 1, 2, peek);

// poke(addr, data)
static mp_obj_t poke(mp_obj_t addr, mp_obj_t data) {
    mp_buffer_info_t b;
    mp_get_buffer_raise(data, &b, MP_BUFFER_READ);
    mp_int_t a = mp_obj_get_int(addr);
    memcpy(ram_at(a, b.len), b.buf, b.len);
    ts2068_home_ram_written(a, b.len);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(poke_obj, poke);

// screen_text() -> the 24 lines of the display file (the first screen) as
// text: each cell matched against the ROM font, plain or inverse; '?' for
// a cell that isn't a character
static mp_obj_t screen_text(void) {
    if (!machine_ready) {
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("not started"));
    }
    const uint8_t *scr = ts2068_home_ram();
    vstr_t v;
    vstr_init(&v, 24 * 33);
    for (int row = 0; row < 24; row++) {
        for (int col = 0; col < 32; col++) {
            uint8_t cell[8];
            for (int p = 0; p < 8; p++) {
                cell[p] = scr[((row & 0x18) << 8) | (p << 8) | ((row & 7) << 5) | col];
            }
            char ch = '?';
            for (int c = 0; c < 96 && ch == '?'; c++) {
                const uint8_t *g = font + 8 * c;
                bool plain = true, inverse = true;
                for (int p = 0; p < 8; p++) {
                    plain &= cell[p] == g[p];
                    inverse &= cell[p] == (uint8_t)~g[p];
                }
                if (plain || inverse) {
                    ch = 0x20 + c;
                }
            }
            vstr_add_byte(&v, ch);
        }
        vstr_add_byte(&v, '\n');
    }
    return mp_obj_new_str_from_vstr(&v);
}
static MP_DEFINE_CONST_FUN_OBJ_0(screen_text_obj, screen_text);

// keys(rows): keys held as if touched, for scripts and tests: 8 bytes, a
// half-row each as the machine reads it (0 bits down); keys() lets go
static mp_obj_t keys(size_t n_args, const mp_obj_t *args) {
    if (n_args == 0) {
        memset(injected, 0xff, sizeof(injected));
    } else {
        mp_buffer_info_t b;
        mp_get_buffer_raise(args[0], &b, MP_BUFFER_READ);
        if (b.len != 8) {
            mp_raise_ValueError(MP_ERROR_TEXT("8 half-rows"));
        }
        memcpy(injected, b.buf, 8);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(keys_obj, 0, 1, keys);

// osd(row, text, style=0): a row of the side panel's menu area; style 0
// plain, 1 inverse, 2 a button, plus 16 for the small size in tall rows
// (platform/p4_osd.h)
static mp_obj_t osd(size_t n_args, const mp_obj_t *args) {
    p4_osd_text(mp_obj_get_int(args[0]), mp_obj_str_get_str(args[1]),
        n_args > 2 ? mp_obj_get_int(args[2]) : P4_OSD_PLAIN);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(osd_obj, 2, 3, osd);

// side_keyboard(on): the on-screen keyboard shown (True) or hidden, for
// a physical one. Hidden, the menu's rows grow to fill the side panel.
static mp_obj_t side_keyboard(mp_obj_t on_in) {
    if (mp_obj_is_true(on_in)) {
        p4_osd_tall(0);                 // short rows first, then the keys
        p4_keyboard_show(1);
    } else {
        p4_keyboard_show(0);            // keys gone first, then tall rows
        p4_osd_tall(1);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(side_keyboard_obj, side_keyboard);

// osd_tap() -> (row, x) of the last tap in the menu area not yet taken,
// x in pixels from its left edge, or None
static mp_obj_t osd_tap(void) {
    int row, x;
    if (!p4_osd_tap(&row, &x)) {
        return mp_const_none;
    }
    mp_obj_t t[2] = { MP_OBJ_NEW_SMALL_INT(row), MP_OBJ_NEW_SMALL_INT(x) };
    return mp_obj_new_tuple(2, t);
}
static MP_DEFINE_CONST_FUN_OBJ_0(osd_tap_obj, osd_tap);

// display_check() -> pixels on the panel that differ from the machine's
// screen; call after stop()
static mp_obj_t display_check(void) {
    if (r.running) {
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("running"));
    }
    return MP_OBJ_NEW_SMALL_INT(p4_display_check(ts2068_render_line));
}
static MP_DEFINE_CONST_FUN_OBJ_0(display_check_obj, display_check);

static void store(mp_obj_t d, qstr k, mp_obj_t v) {
    mp_obj_dict_store(d, MP_OBJ_NEW_QSTR(k), v);
}

// status() -> dict: state, frame, frames, start; boot_us and window_us
// (time spent in frames before and from `start`), min_us, max_us,
// over_budget, hist (1 ms buckets); when done, ram_hash, pc, frame_tstate.
// ram_internal: whether the emulated RAM is in the P4's internal memory.
// z80: which Z80 core this image has ("fuse" or "jls").
static mp_obj_t status(void) {
    static const qstr states[] = { MP_QSTR_idle, MP_QSTR_running, MP_QSTR_done };
    mp_obj_t d = mp_obj_new_dict(0);
    store(d, MP_QSTR_state, MP_OBJ_NEW_QSTR(states[b.state]));
    store(d, MP_QSTR_z80, mp_obj_new_str(z80_core_name, strlen(z80_core_name)));
    store(d, MP_QSTR_frame, mp_obj_new_int_from_uint(b.frame));
    store(d, MP_QSTR_frames, mp_obj_new_int_from_uint(b.frames));
    store(d, MP_QSTR_start, mp_obj_new_int_from_uint(b.start));
    store(d, MP_QSTR_boot_us, mp_obj_new_int_from_ull(b.boot_us));
    store(d, MP_QSTR_window_us, mp_obj_new_int_from_ull(b.window_us));
    store(d, MP_QSTR_min_us, mp_obj_new_int_from_uint(b.min_us));
    store(d, MP_QSTR_max_us, mp_obj_new_int_from_uint(b.max_us));
    store(d, MP_QSTR_over_budget, mp_obj_new_int_from_uint(b.over_budget));
    mp_obj_t hist[HIST_BUCKETS];
    for (int i = 0; i < HIST_BUCKETS; i++) {
        hist[i] = mp_obj_new_int_from_uint(b.hist[i]);
    }
    store(d, MP_QSTR_hist, mp_obj_new_list(HIST_BUCKETS, hist));
    store(d, MP_QSTR_ram_internal, mp_obj_new_bool(esp_ptr_internal(ts2068_home_ram())));
    if (b.state == DONE) {
        store(d, MP_QSTR_ram_hash, mp_obj_new_int_from_uint(b.ram_hash));
        store(d, MP_QSTR_pc, MP_OBJ_NEW_SMALL_INT(b.cpu.pc));
        store(d, MP_QSTR_frame_tstate, mp_obj_new_int_from_uint(b.cpu.frame_tstate));
    }
    return d;
}
static MP_DEFINE_CONST_FUN_OBJ_0(status_obj, status);

// run_status() -> dict: running, frame, elapsed_us (since run), late
// (ticks that found the last frame still running); per frame, the mean
// and max time in us to run the machine (emu_) and to render and draw its
// screen (display_), and work_max for both; the
// panel's refreshes; frames drawn, unchanged (nothing to draw) and
// replaced (drawn over before the panel showed them); TS2068 lines
// converted in all, and the mean and max time of a frame that was drawn.
// With sound: samples written, underruns (the I2S ran dry), and the mean
// and max wait for room in its buffers (audio_wait_us, audio_wait_max).
// The keyboard: keys (the keys down now, bit row * 10 + column from the
// top left), the mean and max time to read the touches (touch_us,
// touch_max), the GT911's reports and I2C errors.
static mp_obj_t run_status(void) {
    mp_obj_t d = mp_obj_new_dict(0);
    uint32_t n = r.frame ? r.frame : 1;
    p4_display_stats_t s;
    p4_display_get_stats(&s);
    store(d, MP_QSTR_running, mp_obj_new_bool(r.running));
    store(d, MP_QSTR_frame, mp_obj_new_int_from_uint(r.frame));
    store(d, MP_QSTR_elapsed_us, mp_obj_new_int_from_ll(
        r.started ? esp_timer_get_time() - r.started : 0));
    store(d, MP_QSTR_late, mp_obj_new_int_from_uint(r.late));
    store(d, MP_QSTR_emu_us, mp_obj_new_int_from_uint(r.emu_us / n));
    store(d, MP_QSTR_emu_max, mp_obj_new_int_from_uint(r.emu_max));
    store(d, MP_QSTR_display_us, mp_obj_new_int_from_uint(r.display_us / n));
    store(d, MP_QSTR_display_max, mp_obj_new_int_from_uint(r.display_max));
    store(d, MP_QSTR_work_max, mp_obj_new_int_from_uint(r.work_max));
    store(d, MP_QSTR_refreshes, mp_obj_new_int_from_uint(s.refreshes));
    store(d, MP_QSTR_drawn, mp_obj_new_int_from_uint(s.drawn));
    store(d, MP_QSTR_unchanged, mp_obj_new_int_from_uint(s.unchanged));
    store(d, MP_QSTR_replaced, mp_obj_new_int_from_uint(s.replaced));
    store(d, MP_QSTR_lines, mp_obj_new_int_from_ull(s.lines));
    store(d, MP_QSTR_strips, mp_obj_new_int_from_uint(s.strips));
    store(d, MP_QSTR_draw_us, mp_obj_new_int_from_uint(s.drawn ? s.draw_us_total / s.drawn : 0));
    store(d, MP_QSTR_draw_max, mp_obj_new_int_from_uint(s.draw_us_max));
    store(d, MP_QSTR_flip_max, mp_obj_new_int_from_uint(s.flip_us_max));
    p4_touch_stats_t t;
    p4_touch_get_stats(&t);
    store(d, MP_QSTR_keys, mp_obj_new_int_from_ull(p4_keyboard_down()));
    store(d, MP_QSTR_touch_us, mp_obj_new_int_from_uint(r.touch_us / n));
    store(d, MP_QSTR_touch_max, mp_obj_new_int_from_uint(t.read_us_max));
    store(d, MP_QSTR_touch_reports, mp_obj_new_int_from_uint(t.reports));
    store(d, MP_QSTR_touch_errors, mp_obj_new_int_from_uint(t.errors));
    store(d, MP_QSTR_pico_waits, mp_obj_new_int_from_uint(r.pico_waits));
    store(d, MP_QSTR_pico_wait_us, mp_obj_new_int_from_ull(r.pico_wait_us));
    store(d, MP_QSTR_pico_wait_max, mp_obj_new_int_from_uint(r.pico_wait_max));
    if (r.sound) {
        p4_audio_stats_t a;
        p4_audio_get_stats(&a);
        store(d, MP_QSTR_samples, mp_obj_new_int_from_ull(a.samples));
        store(d, MP_QSTR_underruns, mp_obj_new_int_from_uint(a.underruns));
        store(d, MP_QSTR_audio_wait_us, mp_obj_new_int_from_uint(r.audio_wait_us / n));
        store(d, MP_QSTR_audio_wait_max, mp_obj_new_int_from_uint(a.wait_us_max));
    }
    return d;
}
static MP_DEFINE_CONST_FUN_OBJ_0(run_status_obj, run_status);

static const mp_rom_map_elem_t ts2068_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_ts2068) },
    { MP_ROM_QSTR(MP_QSTR_bench), MP_ROM_PTR(&bench_obj) },
    { MP_ROM_QSTR(MP_QSTR_status), MP_ROM_PTR(&status_obj) },
    { MP_ROM_QSTR(MP_QSTR_run), MP_ROM_PTR(&run_obj) },
    { MP_ROM_QSTR(MP_QSTR_run_status), MP_ROM_PTR(&run_status_obj) },
    { MP_ROM_QSTR(MP_QSTR_volume), MP_ROM_PTR(&volume_obj) },
    { MP_ROM_QSTR(MP_QSTR_picovideo), MP_ROM_PTR(&picovideo_obj) },
    { MP_ROM_QSTR(MP_QSTR_dock), MP_ROM_PTR(&dock_obj) },
    { MP_ROM_QSTR(MP_QSTR_snapshot), MP_ROM_PTR(&snapshot_obj) },
    { MP_ROM_QSTR(MP_QSTR_load_snapshot), MP_ROM_PTR(&load_snapshot_obj) },
    { MP_ROM_QSTR(MP_QSTR_keys), MP_ROM_PTR(&keys_obj) },
    { MP_ROM_QSTR(MP_QSTR_peek), MP_ROM_PTR(&peek_obj) },
    { MP_ROM_QSTR(MP_QSTR_poke), MP_ROM_PTR(&poke_obj) },
    { MP_ROM_QSTR(MP_QSTR_screen_text), MP_ROM_PTR(&screen_text_obj) },
    { MP_ROM_QSTR(MP_QSTR_pico_trace), MP_ROM_PTR(&pico_trace_obj) },
    { MP_ROM_QSTR(MP_QSTR_osd), MP_ROM_PTR(&osd_obj) },
    { MP_ROM_QSTR(MP_QSTR_osd_tap), MP_ROM_PTR(&osd_tap_obj) },
    { MP_ROM_QSTR(MP_QSTR_side_keyboard), MP_ROM_PTR(&side_keyboard_obj) },
    { MP_ROM_QSTR(MP_QSTR_stop), MP_ROM_PTR(&stop_obj) },
    { MP_ROM_QSTR(MP_QSTR_display_check), MP_ROM_PTR(&display_check_obj) },
};
static MP_DEFINE_CONST_DICT(ts2068_globals, ts2068_globals_table);

const mp_obj_module_t ts2068_module = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t *)&ts2068_globals,
};

MP_REGISTER_MODULE(MP_QSTR_ts2068, ts2068_module);
