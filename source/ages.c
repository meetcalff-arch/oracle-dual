#include "ages.h"
#include "ages_ram.h"
#include "emu.h"
static unsigned bcd(uint8_t v) { return (v >> 4) * 10u + (v & 0x0F); }
static uint8_t g_xy_slot[2] = {0, 0}; static int g_xy_active = 0;
void ages_set_xy_active(int slot) { g_xy_active = slot; }
void ages_poll(AgesState *s)
{
    s->health     = emu_read(RAM_LINK_HEALTH);
    s->max_health = emu_read(RAM_LINK_MAX_HEALTH);
    s->rupees     = (uint16_t)(bcd(emu_read(RAM_RUPEES)) + 100u * bcd(emu_read(RAM_RUPEES + 1)));
    s->slot_b     = (g_xy_active == 18) ? g_xy_slot[0] : ((g_xy_active == 19) ? g_xy_slot[1] : emu_read(RAM_INVENTORY_B));
    s->slot_a     = emu_read(RAM_INVENTORY_A);
    s->slot_x     = (g_xy_active == 18) ? emu_read(RAM_INVENTORY_B) : g_xy_slot[0];
    s->slot_y     = (g_xy_active == 19) ? emu_read(RAM_INVENTORY_B) : g_xy_slot[1];
    for (int i = 0; i < RAM_INVENTORY_SLOTS; i++)
        s->storage[i] = emu_read((uint16_t)(RAM_INVENTORY_STORE + i));
    s->room       = emu_read(RAM_ACTIVE_ROOM);
    s->group      = emu_read(RAM_ACTIVE_GROUP);
    s->plausible  = emu_read(0xC2EE) == 0x02 && s->max_health >= 4 && s->max_health <= 56 && s->health <= s->max_health;
}
static uint8_t read_slot(int slot)
{
    if (slot >= 0 && slot < RAM_INVENTORY_SLOTS) return emu_read((uint16_t)(RAM_INVENTORY_STORE + slot));
    if (slot == 16) return emu_read(RAM_INVENTORY_B);
    if (slot == 17) return emu_read(RAM_INVENTORY_A);
    if (slot == 18) return g_xy_slot[0];
    if (slot == 19) return g_xy_slot[1];
    return 0;
}
static void write_slot(int slot, uint8_t val)
{
    if (slot >= 0 && slot < RAM_INVENTORY_SLOTS) emu_write((uint16_t)(RAM_INVENTORY_STORE + slot), val);
    else if (slot == 16) emu_write(RAM_INVENTORY_B, val);
    else if (slot == 17) emu_write(RAM_INVENTORY_A, val);
    else if (slot == 18) g_xy_slot[0] = val;
    else if (slot == 19) g_xy_slot[1] = val;
}
void ages_swap_any(int slot1, int slot2)
{
    if (slot1 == slot2 || slot1 < 0 || slot1 > 19 || slot2 < 0 || slot2 > 19) return;
    uint8_t v1 = read_slot(slot1), v2 = read_slot(slot2);
    if (v1 == 0 && v2 == 0) return;
    write_slot(slot1, v2);
    write_slot(slot2, v1);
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
