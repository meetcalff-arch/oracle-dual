#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    uint8_t  health, max_health;
    uint16_t rupees;
    uint8_t  slot_b, slot_a, slot_x, slot_y;
    uint8_t  storage[16];
    uint8_t  group, room;
    bool     plausible;
} AgesState;
void ages_poll(AgesState *s);
void ages_swap_any(int slot1, int slot2);
void ages_set_xy_active(int slot);
const char *ages_item_name(uint8_t id);
