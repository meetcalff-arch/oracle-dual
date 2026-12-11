// Thin interface between the 3DS front-end (main.c) and a Game Boy Color core.
// Only emu_sameboy.c knows about SameBoy, so another core can be swapped in by
// writing a new file that implements these functions.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EMU_W 160
#define EMU_H 144
#define EMU_AUDIO_RATE 32000

enum {
    EMU_RIGHT, EMU_LEFT, EMU_UP, EMU_DOWN,
    EMU_A, EMU_B, EMU_SELECT, EMU_START,
    EMU_BUTTON_COUNT
};

// boot_path must be a CGB boot ROM. Returns false if anything fails to load.
bool emu_init(const char *rom_path, const char *boot_path, const char *sav_path);
void emu_shutdown(void);

// Runs the core until one video frame is finished.
void emu_run_frame(void);

// EMU_W*EMU_H pixels, 0x00RRGGBB.
const uint32_t *emu_pixels(void);

// Reads one byte of Game Boy address space (used for the bottom-screen HUD).
uint8_t emu_read(uint16_t addr);

void emu_set_button(int button, bool down);

// Pops up to max_frames stereo frames (L,R int16 interleaved). Returns frames popped.
size_t emu_audio_take(int16_t *dst, size_t max_frames);

// Writes the battery save (SRAM) to disk.
void emu_save(void);
