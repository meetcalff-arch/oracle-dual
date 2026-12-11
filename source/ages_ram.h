// Work-RAM addresses the bottom screen reads from Oracle of Ages (US).
//
// !! These are written from memory of the oracles-disasm sources and have NOT
// !! been checked against a running game. Source of truth: include/wram.s in
// !! https://github.com/Stewmath/oracles-disasm (search for the w* names below).
// !! Turn on the DBG panel in the app to see the raw values and compare them
// !! with what the game shows on the top screen.
#pragma once

#define RAM_INVENTORY_B       0xC680  // wInventoryB: item id on the B button
#define RAM_INVENTORY_A       0xC681  // wInventoryA: item id on the A button
#define RAM_INVENTORY_STORE   0xC682  // wInventoryStorage: 16 item ids
#define RAM_INVENTORY_SLOTS   16

#define RAM_LINK_HEALTH       0xC6A2  // quarter hearts
#define RAM_LINK_MAX_HEALTH   0xC6A3  // quarter hearts
#define RAM_RUPEES            0xC6A5  // wNumRupees: 2 bytes, BCD, low byte first

#define RAM_ACTIVE_ROOM       0xCC2C  // wActiveRoom
#define RAM_ACTIVE_GROUP      0xCC2D  // wActiveGroup (0 = present, 1 = past overworld)
