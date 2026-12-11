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
static uint16_t slot_addr(int slot)
{
    if (slot >= 0 && slot < RAM_INVENTORY_SLOTS) return (uint16_t)(RAM_INVENTORY_STORE + slot);
    if (slot == 16) return RAM_INVENTORY_B;
    if (slot == 17) return RAM_INVENTORY_A;
    return 0;
}
void ages_swap_any(int slot1, int slot2)
{
    if (slot1 == slot2) return;
    uint16_t a1 = slot_addr(slot1), a2 = slot_addr(slot2);
    if (!a1 || !a2) return;
    uint8_t v1 = emu_read(a1), v2 = emu_read(a2);
    if (v1 == 0 && v2 == 0) return;
    emu_write(a1, v2);
    emu_write(a2, v1);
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
