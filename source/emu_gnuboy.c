// gnuboy backend for emu.h.
// gnuboy is a much lighter Game Boy Color core than SameBoy, which is what the
// 3DS needs to hold 60 fps. The core itself lives unmodified in gnuboy/.
// This file provides the small "system layer" gnuboy expects (video buffer,
// audio buffer, input) and maps it onto the interface in emu.h.
//
// NOTE: gnuboy's own headers also contain an "emu.h". This file is in source/,
// so the quoted include below finds source/emu.h first.
#include "emu.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "defs.h"
#include "fb.h"
#include "pcm.h"
#include "hw.h"
#include "regs.h"
#include "lcd.h"
#include "cpu.h"
#include "mem.h"
#include "rtc.h"
#include "sound.h"
#include "loader.h"
#include "rc.h"
#include "sys.h"
#include "exports.h"

// --------------------------------------------------------------- video output
struct fb fb;
static uint32_t pix[EMU_W * EMU_H];   // 0x00RRGGBB

// ------------------------------------------------------------- audio output
struct pcm pcm;
#define PCM_BYTES 2048                // stereo bytes gnuboy fills before asking us to flush
static byte pcm_buf[PCM_BYTES];

#define RING_FRAMES 8192
static int16_t ring[RING_FRAMES * 2];
static size_t r_head, r_tail, r_count;

static void ring_push(int16_t l, int16_t r)
{
    if (r_count == RING_FRAMES) {     // full: drop the oldest frame
        r_head = (r_head + 1) % RING_FRAMES;
        r_count--;
    }
    ring[r_tail * 2] = l;
    ring[r_tail * 2 + 1] = r;
    r_tail = (r_tail + 1) % RING_FRAMES;
    r_count++;
}

// gnuboy produces unsigned 8-bit stereo; the 3DS audio wants signed 16-bit.
static void drain_pcm(void)
{
    for (int i = 0; i + 1 < pcm.pos; i += 2)
        ring_push((int16_t)((pcm_buf[i] - 128) << 8), (int16_t)((pcm_buf[i + 1] - 128) << 8));
    pcm.pos = 0;
}

// ---------------------------------------------------------------- sys.h hooks
void vid_begin(void) {}
void vid_end(void) {}
void vid_init(void) {}
void vid_preinit(void) {}
void vid_close(void) {}
void vid_setpal(int i, int r, int g, int b) { (void)i; (void)r; (void)g; (void)b; }
void vid_settitle(char *title) { (void)title; }

void pcm_init(void) {}
int  pcm_submit(void) { drain_pcm(); return 1; }
void pcm_close(void) {}
void pcm_pause(int dopause) { (void)dopause; }

void ev_poll(int wait) { (void)wait; }
void sys_checkdir(char *path, int wr) { (void)path; (void)wr; }
void sys_sleep(int us) { (void)us; }
void sys_sanitize(char *s) { (void)s; }
void sys_initpath(char *exe) { (void)exe; }
int  sys_elapsed(struct timeval *prev) { (void)prev; return 0; }
void joy_init(void) {}
void joy_poll(void) {}
void joy_close(void) {}
void kb_init(void) {}
void kb_poll(void) {}
void kb_close(void) {}

rcvar_t vid_exports[]  = { RCV_END };
rcvar_t joy_exports[]  = { RCV_END };
rcvar_t pcm_exports[]  = { RCV_END };
rcvar_t menu_exports[] = { RCV_END };

// -------------------------------------------------- hooks the core expects
void die(char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    exit(1);
}
void doevents(void) {}
int load_rom_and_rc(char *rom) { (void)rom; return -1; }

// gnuboy's own emu.c is not built (its names clash with emu.h), so the few
// pieces other core files rely on are provided here.
static int paused;
rcvar_t emu_exports[] = { RCV_END };
void emu_pause(int dopause) { paused = dopause; }
int  emu_paused(void) { return paused; }
void emu_step(void) { cpu_emulate(cpu.lcdc); }
void emu_reset(void)
{
    hw_reset();
    lcd_reset();
    cpu_reset();
    mbc_reset();
    sound_reset();
    mem_mapbootrom();
}

// ------------------------------------------------------------- emu.h interface
static char g_sav[256];

static void split_save_path(const char *sav, char *dir, size_t dn, char *name, size_t nn)
{
    const char *slash = strrchr(sav, '/');
    const char *file = slash ? slash + 1 : sav;
    size_t dl = slash ? (size_t)(slash - sav) : 0;
    if (dl >= dn) dl = dn - 1;
    memcpy(dir, sav, dl);
    dir[dl] = 0;
    snprintf(name, nn, "%s", file);
    char *dot = strrchr(name, '.');
    if (dot) *dot = 0;
}

bool emu_init(const char *rom_path, const char *boot_path, const char *sav_path)
{
    (void)boot_path;                       // gnuboy needs no boot ROM
    snprintf(g_sav, sizeof g_sav, "%s", sav_path);

    char dir[256], name[256], cmd[600];
    split_save_path(sav_path, dir, sizeof dir, name, sizeof name);

    init_exports();
    snprintf(cmd, sizeof cmd, "set savedir \"%s\"", dir);
    rc_command(cmd);
    snprintf(cmd, sizeof cmd, "set savename \"%s\"", name);
    rc_command(cmd);

    // Video: 160x144, 32-bit pixels laid out as 0x00RRGGBB.
    memset(&fb, 0, sizeof fb);
    fb.ptr = (byte *)pix;
    fb.w = EMU_W;
    fb.h = EMU_H;
    fb.pelsize = 4;
    fb.pitch = EMU_W * 4;
    fb.indexed = 0;
    fb.cc[0].l = 16; fb.cc[0].r = 0;       // red
    fb.cc[1].l = 8;  fb.cc[1].r = 0;       // green
    fb.cc[2].l = 0;  fb.cc[2].r = 0;       // blue
    fb.enabled = 1;
    fb.dirty = 1;

    // Audio: must be set up before the core is reset (it derives its rate from pcm.hz).
    memset(&pcm, 0, sizeof pcm);
    pcm.hz = EMU_AUDIO_RATE;
    pcm.stereo = 1;
    pcm.buf = pcm_buf;
    pcm.len = PCM_BYTES;
    pcm.pos = 0;

    char *rom = strdup(rom_path);          // the loader frees this itself
    if (!rom || loader_init(rom)) return false;
    emu_reset();
    return true;
}

void emu_save(void) { sram_save(); }

void emu_shutdown(void)
{
    emu_save();
    loader_unload();
}

// One video frame: the body of gnuboy's emu_run() loop.
void emu_run_frame(void)
{
    cpu_emulate(2280);
    while (R_LY > 0 && R_LY < 144)
        emu_step();

    rtc_tick();
    sound_mix();
    drain_pcm();

    if (!(R_LCDC & 0x80))
        cpu_emulate(32832);
    while (R_LY > 0)                       // run through vblank to the next frame
        emu_step();
}

const uint32_t *emu_pixels(void) { return pix; }

uint8_t emu_read(uint16_t addr) { return READB(addr); }
void emu_write(uint16_t addr, uint8_t val) { WRITEB(addr, val); }

void emu_set_button(int button, bool down)
{
    static const byte map[EMU_BUTTON_COUNT] = {
        PAD_RIGHT, PAD_LEFT, PAD_UP, PAD_DOWN,
        PAD_A, PAD_B, PAD_SELECT, PAD_START,
    };
    if (button >= 0 && button < EMU_BUTTON_COUNT) pad_set(map[button], down);
}

size_t emu_audio_take(int16_t *dst, size_t max_frames)
{
    size_t n = 0;
    while (n < max_frames && r_count > 0) {
        dst[n * 2] = ring[r_head * 2];
        dst[n * 2 + 1] = ring[r_head * 2 + 1];
        r_head = (r_head + 1) % RING_FRAMES;
        r_count--;
        n++;
    }
    return n;
}
