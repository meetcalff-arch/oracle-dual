// SameBoy backend for emu.h.
// Written against SameBoy's public Core API (Core/gb.h). If your SameBoy
// checkout names something differently, this is the only file to touch.
#include "emu.h"

#include <stdio.h>
#include <string.h>

#include <Core/gb.h>

static GB_gameboy_t gb;
static uint32_t pix[EMU_W * EMU_H];
static char g_sav[256];
static char g_boot[256];
static bool g_frame_done;

// Audio ring buffer (stereo frames).
#define RING_FRAMES 8192
static int16_t ring[RING_FRAMES * 2];
static size_t r_head, r_tail, r_count;

static uint32_t rgb_encode(GB_gameboy_t *g, uint8_t r, uint8_t gr, uint8_t b)
{
    (void)g;
    return ((uint32_t)r << 16) | ((uint32_t)gr << 8) | b;
}

static void boot_cb(GB_gameboy_t *g, GB_boot_rom_t type)
{
    (void)type;
    GB_load_boot_rom(g, g_boot);
}

static void vblank_cb(GB_gameboy_t *g, GB_vblank_type_t type)
{
    (void)g;
    (void)type;
    g_frame_done = true;
}

static void sample_cb(GB_gameboy_t *g, GB_sample_t *s)
{
    (void)g;
    if (r_count == RING_FRAMES) { // full: drop the oldest frame
        r_head = (r_head + 1) % RING_FRAMES;
        r_count--;
    }
    ring[r_tail * 2] = s->left;
    ring[r_tail * 2 + 1] = s->right;
    r_tail = (r_tail + 1) % RING_FRAMES;
    r_count++;
}

bool emu_init(const char *rom_path, const char *boot_path, const char *sav_path)
{
    strncpy(g_boot, boot_path, sizeof g_boot - 1);
    strncpy(g_sav, sav_path, sizeof g_sav - 1);

    FILE *f = fopen(boot_path, "rb");
    if (!f) return false;
    fclose(f);

    GB_init(&gb, GB_MODEL_CGB_E);
    GB_set_boot_rom_load_callback(&gb, boot_cb);
    GB_set_pixels_output(&gb, pix);
    GB_set_rgb_encode_callback(&gb, rgb_encode);
    GB_set_vblank_callback(&gb, vblank_cb);
    GB_set_sample_rate(&gb, EMU_AUDIO_RATE);
    GB_apu_set_sample_callback(&gb, sample_cb);

    if (GB_load_rom(&gb, rom_path) != 0) return false;
    GB_load_battery(&gb, sav_path); // fine if no save exists yet
    GB_reset(&gb);
    return true;
}

void emu_shutdown(void)
{
    emu_save();
    GB_free(&gb);
}

void emu_run_frame(void)
{
    g_frame_done = false;
    while (!g_frame_done) GB_run(&gb);
}

const uint32_t *emu_pixels(void) { return pix; }

uint8_t emu_read(uint16_t addr) { return GB_read_memory(&gb, addr); }

void emu_set_button(int button, bool down)
{
    static const GB_key_t map[EMU_BUTTON_COUNT] = {
        GB_KEY_RIGHT, GB_KEY_LEFT, GB_KEY_UP, GB_KEY_DOWN,
        GB_KEY_A, GB_KEY_B, GB_KEY_SELECT, GB_KEY_START,
    };
    if (button >= 0 && button < EMU_BUTTON_COUNT) GB_set_key_state(&gb, map[button], down);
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

void emu_save(void) { GB_save_battery(&gb, g_sav); }
