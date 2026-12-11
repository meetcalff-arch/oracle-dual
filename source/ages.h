#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t  health, max_health;
    uint16_t rupees;
    uint8_t  slot_b, slot_a;
    uint8_t  storage[16];
    uint8_t  group, room;
    bool     plausible;
} AgesState;

void ages_poll(AgesState *s);
void ages_swap_slot(int inv_index, bool to_a);
const char *ages_item_name(uint8_t id);
