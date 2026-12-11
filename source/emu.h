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

bool emu_init(const char *rom_path, const char *boot_path, const char *sav_path);
void emu_shutdown(void);
void emu_run_frame(void);
const uint32_t *emu_pixels(void);
uint8_t emu_read(uint16_t addr);
void emu_write(uint16_t addr, uint8_t val);
void emu_set_button(int button, bool down);
size_t emu_audio_take(int16_t *dst, size_t max_frames);
void emu_save(void);
