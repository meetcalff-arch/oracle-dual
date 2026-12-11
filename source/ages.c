#include "ages.h"

#include "ages_ram.h"
#include "emu.h"

static unsigned bcd(uint8_t v) { return (v >> 4) * 10u + (v & 0x0F); }

void ages_poll(AgesState *s)
{
    s->health     = emu_read(RAM_LINK_HEALTH);
    s->max_health = emu_read(RAM_LINK_MAX_HEALTH);
    s->rupees     = (uint16_t)(bcd(emu_read(RAM_RUPEES)) + 100u * bcd(emu_read(RAM_RUPEES + 1)));
    s->slot_b     = emu_read(RAM_INVENTORY_B);
    s->slot_a     = emu_read(RAM_INVENTORY_A);
    for (int i = 0; i < RAM_INVENTORY_SLOTS; i++) s->storage[i] = emu_read((uint16_t)(RAM_INVENTORY_STORE + i));
    s->room       = emu_read(RAM_ACTIVE_ROOM);
    s->group      = emu_read(RAM_ACTIVE_GROUP);

    // 3 hearts (12) up to 14 hearts (56), health never above max.
    s->plausible = s->max_health >= 4 && s->max_health <= 56 && s->health <= s->max_health;
}

// Best-recollection names for the first item ids. Verify against
// constants/items.s in oracles-disasm; unknown ids are shown as hex.
const char *ages_item_name(uint8_t id)
{
    switch (id) {
    case 0x00: return "-";
    case 0x01: return "Shield";
    case 0x02: return "Punch";
    case 0x03: return "Bombs";
    case 0x04: return "Cane";
    case 0x05: return "Sword";
    case 0x06: return "Boomrg";
    case 0x07: return "Rod";
    case 0x08: return "Magnet";
    default:   return 0;
    }
}
