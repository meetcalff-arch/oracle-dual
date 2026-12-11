#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t  health, max_health;           // quarter hearts
    uint16_t rupees;
    uint8_t  slot_b, slot_a;               // item ids
    uint8_t  storage[16];                  // item ids
    uint8_t  group, room;
    bool     plausible;                    // false on title screen / before a save is loaded
} AgesState;

// Reads the game's RAM through emu_read() and decodes it.
void ages_poll(AgesState *s);

// Short display name for an item id, or NULL if unknown (caller shows hex).
const char *ages_item_name(uint8_t id);
