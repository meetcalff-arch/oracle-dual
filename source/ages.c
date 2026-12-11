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
    for (int i = 0; i < RAM_INVENTORY_SLOTS; i++)
        s->storage[i] = emu_read((uint16_t)(RAM_INVENTORY_STORE + i));
    s->room       = emu_read(RAM_ACTIVE_ROOM);
    s->group      = emu_read(RAM_ACTIVE_GROUP);
    s->plausible  = s->max_health >= 4 && s->max_health <= 56 && s->health <= s->max_health;
}

void ages_swap_slot(int inv_index, bool to_a)
{
    if (inv_index < 0 || inv_index >= RAM_INVENTORY_SLOTS) return;
    uint16_t btn_addr = to_a ? RAM_INVENTORY_A : RAM_INVENTORY_B;
    uint16_t inv_addr = (uint16_t)(RAM_INVENTORY_STORE + inv_index);
    uint8_t cur_btn = emu_read(btn_addr);
    uint8_t cur_inv = emu_read(inv_addr);
    if (cur_inv == 0 && cur_btn == 0) return;
    emu_write(btn_addr, cur_inv);
    emu_write(inv_addr, cur_btn);
}

const char *ages_item_name(uint8_t id)
{
    switch (id) {
    case 0x01: return "Shield";
    case 0x02: return "Punch";
    case 0x03: return "Bombs";
    case 0x04: return "Cane";
    case 0x05: return "Sword";
    case 0x06: return "Boomrg";
    case 0x09: return "Hook";
    case 0x0A: return "Flute";
    case 0x0B: return "BigSwd";
    case 0x0C: return "Bmbchu";
    case 0x0E: return "Harp";
    case 0x0F: return "Shootr";
    case 0x13: return "Shovel";
    case 0x14: return "Braclt";
    case 0x15: return "Feathr";
    case 0x19: return "Satchel";
    case 0x1D: return "Potion";
    default:   return 0;
    }
}
