#include <3ds.h>
#include <citro2d.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "ages.h"
#include "emu.h"

#define DATA_DIR   "sdmc:/3ds/oracle-dual"
#define BOOT_PATH  DATA_DIR "/cgb_boot.bin"
#define VISIT_PATH DATA_DIR "/visited.bin"

#define TEX_W 256
#define TEX_H 256
#define TOP_W 400
#define SCR_H 240
#define AUTOSAVE_FRAMES 3600

static unsigned g_us_emu, g_us_up;
static C3D_Tex g_tex;
static Tex3DS_SubTexture g_sub_full, g_sub_crop;
static C2D_Image g_img_full, g_img_crop;
static uint8_t g_morton[64];

static void init_game_texture(void)
{
    C3D_TexInit(&g_tex, TEX_W, TEX_H, GPU_RGBA8);
    C3D_TexSetFilter(&g_tex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&g_tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    memset(g_tex.data, 0, g_tex.size);
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++)
            g_morton[y * 8 + x] = (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) |
                                  ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3);
    g_sub_full = (Tex3DS_SubTexture){EMU_W, EMU_H, 0.0f, 1.0f, EMU_W / (float)TEX_W, 1.0f - EMU_H / (float)TEX_H};
    g_sub_crop = (Tex3DS_SubTexture){EMU_W, 128, 0.0f, 1.0f, EMU_W / (float)TEX_W, 1.0f - 128 / (float)TEX_H};
    g_img_full = (C2D_Image){&g_tex, &g_sub_full};
    g_img_crop = (C2D_Image){&g_tex, &g_sub_crop};
}
static void upload_frame(const uint32_t *src)
{
    uint32_t *dst = (uint32_t *)g_tex.data;
    for (int y = 0; y < EMU_H; y++) {
        uint32_t row_base = (uint32_t)(y >> 3) * (TEX_W >> 3);
        int ty = (y & 7) << 3;
        const uint32_t *s = src + y * EMU_W;
        for (int x = 0; x < EMU_W; x++) {
            uint32_t p = s[x];
            uint32_t r = (p >> 16) & 0xFF, g = (p >> 8) & 0xFF, b = p & 0xFF;
            dst[((row_base + (x >> 3)) << 6) + g_morton[ty + (x & 7)]] = (r << 24) | (g << 16) | (b << 8) | 0xFF;
        }
    }
    C3D_TexFlush(&g_tex);
}

typedef struct { const char *name; float sx, sy; bool crop; } ViewMode;
static const ViewMode g_modes[] = {
    {"Fit", 5.0f / 3, 5.0f / 3, false}, {"Fit, no HUD", 1.875f, 1.875f, true},
    {"Stretch", 2.5f, 5.0f / 3, false}, {"1.5x", 1.5f, 1.5f, false},
};
#define MODE_COUNT ((int)(sizeof g_modes / sizeof g_modes[0]))
static int g_mode = 0;

static void draw_game(void)
{
    const ViewMode *m = &g_modes[g_mode];
    float w = EMU_W * m->sx, h = (m->crop ? 128 : EMU_H) * m->sy;
    C2D_DrawImageAt(m->crop ? g_img_crop : g_img_full, (TOP_W - w) / 2, (SCR_H - h) / 2, 0.0f, NULL, m->sx, m->sy);
}

#define MAX_TEXTS 140
static C2D_TextBuf g_tbuf;
static C2D_Text g_texts[MAX_TEXTS];
static int g_ntext;

static void txt(float x, float y, float scale, u32 color, const char *fmt, ...)
{
    if (g_ntext >= MAX_TEXTS) return;
    char s[64]; va_list ap; va_start(ap, fmt); vsnprintf(s, sizeof s, fmt, ap); va_end(ap);
    C2D_Text *t = &g_texts[g_ntext++];
    C2D_TextParse(t, g_tbuf, s); C2D_TextOptimize(t);
    C2D_DrawText(t, C2D_WithColor, x, y, 0.5f, scale, scale, color);
}
enum { TAB_QUEST = 0, TAB_ITEMS = 1 };
enum { ACT_B, ACT_A, ACT_TAB_QUEST, ACT_TAB_ITEMS, ACT_START, ACT_SETTINGS };

typedef struct { int x, y, w, h; const char *label; int action; } Btn;
static const Btn g_btns[] = {
    {198, 100, 50, 50, NULL,    ACT_B},
    {258,  86, 50, 50, NULL,    ACT_A},
    {  8, 208, 72, 26, "QUEST", ACT_TAB_QUEST},
    { 84, 208, 72, 26, "ITEMS", ACT_TAB_ITEMS},
    {194, 208, 52, 26, "MENU",  ACT_START},
    {250, 208, 56, 26, "SET",   ACT_SETTINGS},
};
#define BTN_COUNT ((int)(sizeof g_btns / sizeof g_btns[0]))

static int g_tab = TAB_ITEMS, g_sel_slot = 0;
static bool g_settings = false;
static int g_hold[EMU_BUTTON_COUNT];
static uint8_t g_visited[2][256];

static u32 col(int r, int g, int b) { return C2D_Color32(r, g, b, 0xFF); }
static void rect(float x, float y, float w, float h, u32 c) { C2D_DrawRectSolid(x, y, 0.4f, w, h, c); }
static void rect_outline(float x, float y, float w, float h, float t, u32 c)
{
    rect(x, y, w, t, c); rect(x, y + h - t, w, t, c);
    rect(x, y, t, h, c); rect(x + w - t, y, t, h, c);
}

static void draw_sprite_12(float x, float y, const char *rows[12], u32 c1, u32 c2, u32 c3)
{
    u32 out = col(0x18, 0x20, 0x2C);
    for (int r = 0; r < 12; r++)
        for (int c = 0; c < 12; c++) {
            char ch = rows[r][c];
            if (ch != '.') rect(x + c * 2, y + r * 2, 2, 2, (ch == '#') ? out : (ch == '1') ? c1 : (ch == '2') ? c2 : c3);
        }
}
static void draw_item_icon(uint8_t id, float x, float y)
{
    if (id == 0) return;
    if (id == 0x05 || id == 0x0B) {
        static const char *s[12] = {".........##.","........#11#",".......#121#","......#121#.",".....#121#..","..##.#21#...","..#3##1#....","...#33#.....","..#333#.....",".#22#3#.....","#22#........","###........."};
        draw_sprite_12(x, y, s, (id == 0x0B) ? col(0xE8, 0x58, 0x48) : col(0x88, 0xC8, 0xF8), col(0xFF, 0xFF, 0xFF), col(0xD8, 0x98, 0x28)); return;
    }
    if (id == 0x01) {
        static const char *s[12] = {"..########..",".#11111111#.","#1222222221#","#1233223321#","#1222332221#","#1233223321#","#1222222221#",".#12222221#.",".#11222211#.","..#112211#..","...#1111#...","....####...."};
        draw_sprite_12(x, y, s, col(0xD8, 0x98, 0x28), col(0x38, 0x78, 0xD8), col(0xE8, 0x30, 0x40)); return;
    }
    if (id == 0x03 || id == 0x0C) {
        static const char *s[12] = {".......##...","......#33#..",".....#2#....","....###.....","..##111##...",".#1221111#..","#122111111#.","#111111111#.","#111111111#.",".#1111111#..","..#######...","............"};
        draw_sprite_12(x, y, s, col(0x30, 0x50, 0x88), col(0x88, 0xC0, 0xF8), col(0xFF, 0x98, 0x20)); return;
    }
    if (id == 0x19) {
        static const char *s[12] = {"....####....","...#1221#...","....####....","..##1111##..",".#12211111#.","#1221133111#","#1111333311#","#1111133111#",".#11111111#.","..########..","............","............"};
        draw_sprite_12(x, y, s, col(0xC8, 0x80, 0x38), col(0xF0, 0xC0, 0x78), col(0x38, 0xB8, 0x48)); return;
    }
    if (id == 0x0E) {
        static const char *s[12] = {"..###..###..",".#111##111#.","#1213333121#","#11#3333#11#",".#1#3333#1#.",".#1#3333#1#.","..#133331#..","..#113311#..","...#1111#...","....#11#....",".....##.....","............"};
        draw_sprite_12(x, y, s, col(0x38, 0x88, 0xE8), col(0x98, 0xD8, 0xFF), col(0xF0, 0xC0, 0x30)); return;
    }
    if (id == 0x04) {
        static const char *s[12] = {"......####..",".....#1221#.",".....#121#..",".....####...","....#33#....","...#33#.....","..#33#......",".#33#.......","#33#........","##..........","............","............"};
        draw_sprite_12(x, y, s, col(0xE8, 0x30, 0x40), col(0xFF, 0xA8, 0xB8), col(0xD8, 0x98, 0x28)); return;
    }
    if (id == 0x09 || id == 0x06 || id == 0x0D) {
        static const char *s[12] = {"....#####...","...#12221#..","..#12###1#..",".#12#...##..",".#12#.......",".#12#.......",".#12#.......",".#12#.......","..#1#.......","...#........","............","............"};
        draw_sprite_12(x, y, s, col(0xD8, 0x88, 0x30), col(0xF8, 0xD8, 0x78), col(0x38, 0x78, 0xD8)); return;
    }
    if (id == 0x15 || id == 0x14 || id == 0x13 || id == 0x0F) {
        static const char *s[12] = {".......###..","......#121#.",".....#1221#.","....#1221#..","...#1221#...","..#1221#....",".#1331#.....","#33##.......","##..........","............","............","............"};
        draw_sprite_12(x, y, s, col(0xB0, 0xD0, 0xF8), col(0xFF, 0xFF, 0xFF), col(0xD8, 0x98, 0x28)); return;
    }
    const char *nm = ages_item_name(id);
    rect(x + 2, y + 5, 20, 14, col(0x48, 0x68, 0x98));
    if (nm) txt(x + 3, y + 6, 0.34f, col(0xFF, 0xFF, 0xFF), "%.4s", nm);
    else    txt(x + 4, y + 6, 0.36f, col(0xFF, 0xFF, 0xFF), "%02X", id);
}
static void draw_heart(float x, float y, int px, int fill)
{
    static const uint8_t bits[6] = {0x36, 0x7F, 0x7F, 0x3E, 0x1C, 0x08};
    int cols_full = (7 * fill + 3) / 4;
    for (int r = 0; r < 6; r++)
        for (int c = 0; c < 7; c++)
            if (bits[r] & (0x40 >> c))
                rect(x + c * px, y + r * px, px, px, c < cols_full ? col(0xE8, 0x28, 0x38) : col(0xC8, 0xC0, 0xB8));
}

static void draw_rupee_icon(float x, float y)
{
    u32 red = col(0xD8, 0x28, 0x38), hi = col(0xFF, 0x88, 0x98), rim = col(0x68, 0x18, 0x20);
    rect(x + 4, y, 4, 2, rim); rect(x + 2, y + 2, 8, 3, red);
    rect(x, y + 5, 12, 6, red); rect(x + 2, y + 11, 8, 3, red);
    rect(x + 4, y + 14, 4, 2, rim); rect(x + 3, y + 4, 2, 6, hi);
}

static void draw_bottom(const AgesState *s)
{
    const u32 bg_cream = col(0xE8, 0xE4, 0xDA), bg_trim = col(0xD4, 0xCE, 0xC0);
    const u32 card_white = col(0xF8, 0xF9, 0xFC), stone_edge = col(0xB4, 0xBC, 0xC8);
    const u32 stone_inner = col(0xDC, 0xE2, 0xEC), tile_bg = col(0xE2, 0xE8, 0xF2);
    const u32 tile_edge = col(0xC0, 0xCA, 0xDA), gold_trim = col(0xD8, 0xA0, 0x28);
    const u32 ink_dark = col(0x28, 0x30, 0x40), ink_muted = col(0x68, 0x72, 0x84);
    const u32 white = col(0xFF, 0xFF, 0xFF), tab_bg = col(0xF4, 0xF0, 0xE6);

    rect(0, 0, 320, SCR_H, bg_cream);
    rect(0, 204, 320, 36, bg_trim);
    const float px = 8, py = 6, pw = 182, ph = 194;
    rect(px, py, pw, ph, card_white);
    rect_outline(px, py, pw, ph, 2, stone_edge);
    rect_outline(px + 3, py + 3, pw - 6, ph - 6, 1, stone_inner);

    if (g_settings) {
        txt(px + 22, py + 12, 0.48f, ink_dark, "SETTINGS / DEBUG");
        rect(px + 14, py + 28, pw - 28, 1, stone_edge);
        txt(px + 14, py + 36, 0.42f, ink_muted, "Top Screen Mode (Tap / R):");
        rect(px + 14, py + 50, pw - 28, 22, tile_bg);
        rect_outline(px + 14, py + 50, pw - 28, 22, 1, gold_trim);
        txt(px + 22, py + 54, 0.46f, ink_dark, "%s", g_modes[g_mode].name);
        txt(px + 14, py + 82, 0.40f, ink_dark, "HP: %u/%u   Rupees: %u", s->health, s->max_health, s->rupees);
        txt(px + 14, py + 98, 0.40f, ink_dark, "Slot B: $%02X  Slot A: $%02X", s->slot_b, s->slot_a);
        txt(px + 14, py + 114, 0.40f, ink_dark, "Group: %02X   Room: %02X", s->group, s->room);
        txt(px + 14, py + 170, 0.38f, ink_muted, "Tap SET again to close");
    } else if (g_tab == TAB_ITEMS) {
        rect(px + 56, py + 8, 70, 15, tile_bg);
        rect_outline(px + 56, py + 8, 70, 15, 1, stone_edge);
        txt(px + 72, py + 9, 0.40f, ink_dark, "ITEMS");
        for (int i = 0; i < 16; i++) {
            float cx = px + 11 + (i % 4) * 41, cy = py + 28 + (i / 4) * 40, cw = 37, ch = 36;
            rect(cx, cy, cw, ch, tile_bg);
            rect_outline(cx, cy, cw, ch, 1, tile_edge);
            uint8_t id = s->plausible ? s->storage[i] : 0;
            if (id != 0) draw_item_icon(id, cx + 6, cy + 6);
            if (i == g_sel_slot) rect_outline(cx - 1, cy - 1, cw + 2, ch + 2, 2, gold_trim);
        }
    } else if (g_tab == TAB_QUEST) {
        rect(px + 56, py + 8, 70, 15, tile_bg);
        rect_outline(px + 56, py + 8, 70, 15, 1, stone_edge);
        txt(px + 70, py + 9, 0.40f, ink_dark, "QUEST");
        if (s->plausible) {
            const char *era = (s->group == 0) ? "Present" : (s->group == 1) ? "Past" : "Dungeon / Indoors";
            rect(px + 12, py + 34, pw - 24, 38, tile_bg); rect_outline(px + 12, py + 34, pw - 24, 38, 1, tile_edge);
            txt(px + 18, py + 38, 0.38f, ink_muted, "LIFE ENERGY");
            txt(px + 18, py + 52, 0.46f, col(0xC8, 0x24, 0x34), "%d / %d Hearts", s->health / 4, s->max_health / 4);
            rect(px + 12, py + 80, pw - 24, 38, tile_bg); rect_outline(px + 12, py + 80, pw - 24, 38, 1, tile_edge);
            txt(px + 18, py + 84, 0.38f, ink_muted, "RUPEE WALLET");
            txt(px + 18, py + 98, 0.46f, col(0x24, 0x80, 0x38), "%u Rupees", s->rupees);
            rect(px + 12, py + 126, pw - 24, 52, tile_bg); rect_outline(px + 12, py + 126, pw - 24, 52, 1, tile_edge);
            txt(px + 18, py + 130, 0.38f, ink_muted, "LOCATION");
            txt(px + 18, py + 144, 0.42f, ink_dark, "Era: %s", era);
            txt(px + 18, py + 158, 0.42f, ink_dark, "Room ID: $%02X", s->room);
        } else txt(px + 22, py + 60, 0.44f, ink_muted, "Waiting for save file...");
    }
    const float rx = 198;
    if (s->plausible) {
        int hearts = s->max_health / 4;
        for (int i = 0; i < hearts && i < 15; i++) {
            int fill = (int)s->health - i * 4;
            fill = fill < 0 ? 0 : (fill > 4 ? 4 : fill);
            draw_heart(rx + (i % 5) * 23, 10 + (i / 5) * 19, 3, fill);
        }
    } else txt(rx + 6, 16, 0.40f, ink_muted, "No save loaded");

    const float bx = 223, by = 125, ax = 283, ay = 111, rad = 25;
    C2D_DrawCircleSolid(bx, by, 0.4f, rad + 2, col(0x98, 0xA0, 0xB0));
    C2D_DrawCircleSolid(bx, by, 0.4f, rad, white);
    if (s->plausible && s->slot_b) draw_item_icon(s->slot_b, bx - 12, by - 12);
    C2D_DrawCircleSolid(bx - 16, by - 16, 0.4f, 8, col(0x38, 0x80, 0xE8));
    txt(bx - 19, by - 22, 0.40f, white, "B");

    C2D_DrawCircleSolid(ax, ay, 0.4f, rad + 2, col(0x98, 0xA0, 0xB0));
    C2D_DrawCircleSolid(ax, ay, 0.4f, rad, white);
    if (s->plausible && s->slot_a) draw_item_icon(s->slot_a, ax - 12, ay - 12);
    C2D_DrawCircleSolid(ax - 16, ay - 16, 0.4f, 8, col(0x38, 0xA8, 0x48));
    txt(ax - 19, ay - 22, 0.40f, white, "A");

    txt(rx + 6, 155, 0.34f, ink_muted, "Tap slot -> tap A/B");
    draw_rupee_icon(rx + 28, 173);
    if (s->plausible) txt(rx + 46, 172, 0.68f, ink_dark, "%03u", s->rupees);
    else txt(rx + 46, 172, 0.68f, ink_muted, "---");

    for (int i = 2; i < BTN_COUNT; i++) {
        const Btn *b = &g_btns[i];
        bool active = (b->action == ACT_TAB_QUEST && g_tab == TAB_QUEST && !g_settings) ||
                      (b->action == ACT_TAB_ITEMS && g_tab == TAB_ITEMS && !g_settings) ||
                      (b->action == ACT_SETTINGS  && g_settings);
        rect(b->x, b->y, b->w, b->h, active ? white : tab_bg);
        rect_outline(b->x, b->y, b->w, b->h, active ? 2 : 1, active ? gold_trim : stone_edge);
        txt(b->x + 10, b->y + 6, 0.42f, active ? col(0x28, 0x68, 0xB8) : ink_dark, "%s", b->label);
    }
}

static void handle_touch(u32 kdown, bool plausible)
{
    if (!(kdown & KEY_TOUCH)) return;
    touchPosition tp; hidTouchRead(&tp);
    for (int i = 0; i < BTN_COUNT; i++) {
        const Btn *b = &g_btns[i];
        if (tp.px < b->x || tp.px >= b->x + b->w || tp.py < b->y || tp.py >= b->y + b->h) continue;
        switch (b->action) {
        case ACT_B:         if (plausible) ages_swap_slot(g_sel_slot, false); break;
        case ACT_A:         if (plausible) ages_swap_slot(g_sel_slot, true);  break;
        case ACT_TAB_QUEST: g_tab = TAB_QUEST; g_settings = false; break;
        case ACT_TAB_ITEMS: g_tab = TAB_ITEMS; g_settings = false; break;
        case ACT_START:     g_hold[EMU_START] = 5; break;
        case ACT_SETTINGS:  g_settings = !g_settings; break;
        }
        return;
    }
    if (tp.px >= 8 && tp.px < 190 && tp.py >= 6 && tp.py < 200) {
        if (g_settings) g_mode = (g_mode + 1) % MODE_COUNT;
        else if (g_tab == TAB_ITEMS) {
            int col_i = (tp.px - 19) / 41, row_i = (tp.py - 34) / 40;
            if (col_i >= 0 && col_i < 4 && row_i >= 0 && row_i < 4) g_sel_slot = row_i * 4 + col_i;
        }
    }
}
static void apply_buttons(u32 held)
{
    circlePosition cp; hidCircleRead(&cp);
    bool st[EMU_BUTTON_COUNT] = {0};
    st[EMU_RIGHT] = (held & KEY_DRIGHT) || cp.dx > 45; st[EMU_LEFT] = (held & KEY_DLEFT) || cp.dx < -45;
    st[EMU_UP] = (held & KEY_DUP) || cp.dy > 45; st[EMU_DOWN] = (held & KEY_DDOWN) || cp.dy < -45;
    st[EMU_A] = held & KEY_A; st[EMU_B] = held & KEY_B;
    st[EMU_START] = held & KEY_START; st[EMU_SELECT] = held & KEY_SELECT;
    for (int i = 0; i < EMU_BUTTON_COUNT; i++) {
        if (g_hold[i] > 0) { st[i] = true; g_hold[i]--; }
        emu_set_button(i, st[i]);
    }
}

#define NWAVE 4
#define WAVE_FRAMES 1024
static ndspWaveBuf g_wave[NWAVE];
static int16_t *g_abuf;
static bool g_audio;

static void audio_init(void)
{
    if (R_FAILED(ndspInit())) return;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO); ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
    ndspChnSetRate(0, EMU_AUDIO_RATE); ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
    g_abuf = linearAlloc(NWAVE * WAVE_FRAMES * 4);
    if (!g_abuf) return;
    memset(g_wave, 0, sizeof g_wave);
    for (int i = 0; i < NWAVE; i++) g_wave[i].data_vaddr = g_abuf + i * WAVE_FRAMES * 2;
    g_audio = true;
}

static void audio_pump(bool drop)
{
    if (!g_audio) return;
    for (int i = 0; i < NWAVE; i++) {
        ndspWaveBuf *w = &g_wave[i];
        if (w->status != NDSP_WBUF_FREE && w->status != NDSP_WBUF_DONE) continue;
        int16_t *buf = (int16_t *)w->data_vaddr;
        size_t n = emu_audio_take(buf, WAVE_FRAMES);
        if (n == 0) break;
        w->nsamples = n; DSP_FlushDataCache(buf, n * 4); ndspChnWaveBufAdd(0, w);
    }
}

static void track_room(const AgesState *s) { if (s->plausible && s->group <= 1) g_visited[s->group][s->room] = 1; }
static void load_visited(void) { FILE *f = fopen(VISIT_PATH, "rb"); if (!f) return; if (fread(g_visited, 1, sizeof g_visited, f) != sizeof g_visited) memset(g_visited, 0, sizeof g_visited); fclose(f); }
static void save_all(void) { emu_save(); FILE *f = fopen(VISIT_PATH, "wb"); if (f) { fwrite(g_visited, 1, sizeof g_visited, f); fclose(f); } }

static bool find_rom(char *rom, size_t rn, char *sav, size_t sn)
{
    DIR *d = opendir(DATA_DIR);
    if (!d) return false;
    bool ok = false; struct dirent *e;
    while ((e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l > 4 && !strcasecmp(e->d_name + l - 4, ".gbc")) {
            snprintf(rom, rn, DATA_DIR "/%s", e->d_name);
            snprintf(sav, sn, DATA_DIR "/%.*s.sav", (int)(l - 4), e->d_name);
            ok = true; break;
        }
    }
    closedir(d); return ok;
}

int main(void)
{
    gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(C2D_DEFAULT_MAX_OBJECTS); C2D_Prepare(); osSetSpeedupEnable(true);
    C3D_RenderTarget *top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget *bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    g_tbuf = C2D_TextBufNew(4096); init_game_texture();
    mkdir("sdmc:/3ds", 0777); mkdir(DATA_DIR, 0777);

    char rom[256] = "", sav[256] = "";
    const char *error = NULL;
    if (!find_rom(rom, sizeof rom, sav, sizeof sav)) error = "Put your Oracle of Ages .gbc in sdmc:/3ds/oracle-dual/";
    else if (!emu_init(rom, BOOT_PATH, sav)) error = "Could not start: the ROM is not a valid .gbc file";

    bool running = error == NULL;
    if (running) { audio_init(); load_visited(); }
    AgesState st = {0}; unsigned frame_count = 0;

    while (aptMainLoop()) {
        hidScanInput(); u32 kdown = hidKeysDown(), held = hidKeysHeld();
        if (running) {
            handle_touch(kdown, st.plausible);
            if (kdown & KEY_R) g_mode = (g_mode + 1) % MODE_COUNT;
            apply_buttons(held);
            bool ff = held & KEY_L; int steps = ff ? 4 : 1;
            u64 t0 = svcGetSystemTick(); for (int i = 0; i < steps; i++) emu_run_frame(); g_us_emu = (unsigned)((svcGetSystemTick() - t0) / 268);
            u64 t1 = svcGetSystemTick(); upload_frame(emu_pixels()); g_us_up = (unsigned)((svcGetSystemTick() - t1) / 268);
            ages_poll(&st); track_room(&st); audio_pump(ff);
            if (++frame_count % AUTOSAVE_FRAMES == 0) save_all();
        } else if (kdown & KEY_START) break;

        g_ntext = 0; C2D_TextBufClear(g_tbuf);
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_TargetClear(top, C2D_Color32(0, 0, 0, 0xFF));
        C2D_TargetClear(bot, C2D_Color32(0xE8, 0xE4, 0xDA, 0xFF));
        C2D_SceneBegin(top); if (running) draw_game();
        C2D_SceneBegin(bot);
        if (running) draw_bottom(&st);
        else { txt(8, 90, 0.5f, C2D_Color32(0x28, 0x30, 0x40, 0xFF), "%s", error); txt(8, 130, 0.5f, C2D_Color32(0x68, 0x72, 0x84, 0xFF), "Press START to exit"); }
        C3D_FrameEnd(0);
    }

    if (running) { save_all(); emu_shutdown(); }
    if (g_audio) { ndspExit(); linearFree(g_abuf); }
    C2D_TextBufDelete(g_tbuf); C2D_Fini(); C3D_Fini(); gfxExit();
    return 0;
}
static void draw_heart(float x, float y, int px, int fill)
{
    static const uint8_t bits[6] = {0x36, 0x7F, 0x7F, 0x3E, 0x1C, 0x08};
    int cols_full = (7 * fill + 3) / 4;
    for (int r = 0; r < 6; r++)
        for (int c = 0; c < 7; c++)
            if (bits[r] & (0x40 >> c))
                rect(x + c * px, y + r * px, px, px, c < cols_full ? col(0xE8, 0x28, 0x38) : col(0xC8, 0xC0, 0xB8));
}
static void draw_rupee_icon(float x, float y)
{
    u32 red = col(0xD8, 0x28, 0x38), hi = col(0xFF, 0x88, 0x98), rim = col(0x68, 0x18, 0x20);
    rect(x + 4, y, 4, 2, rim); rect(x + 2, y + 2, 8, 3, red);
    rect(x, y + 5, 12, 6, red); rect(x + 2, y + 11, 8, 3, red);
    rect(x + 4, y + 14, 4, 2, rim); rect(x + 3, y + 4, 2, 6, hi);
}
static void draw_bottom(const AgesState *s)
{
    const u32 bg_cream = col(0xE8, 0xE4, 0xDA), bg_trim = col(0xD4, 0xCE, 0xC0);
    const u32 card_white = col(0xF8, 0xF9, 0xFC), stone_edge = col(0xB4, 0xBC, 0xC8);
    const u32 stone_inner = col(0xDC, 0xE2, 0xEC), tile_bg = col(0xE2, 0xE8, 0xF2);
    const u32 tile_edge = col(0xC0, 0xCA, 0xDA), gold_trim = col(0xD8, 0xA0, 0x28);
    const u32 ink_dark = col(0x28, 0x30, 0x40), ink_muted = col(0x68, 0x72, 0x84);
    const u32 white = col(0xFF, 0xFF, 0xFF), tab_bg = col(0xF4, 0xF0, 0xE6);
    rect(0, 0, 320, SCR_H, bg_cream);
    rect(0, 204, 320, 36, bg_trim);
    const float px = 8, py = 6, pw = 182, ph = 194;
    rect(px, py, pw, ph, card_white);
    rect_outline(px, py, pw, ph, 2, stone_edge);
    rect_outline(px + 3, py + 3, pw - 6, ph - 6, 1, stone_inner);
    if (g_settings) {
        txt(px + 22, py + 12, 0.48f, ink_dark, "SETTINGS / DEBUG");
        rect(px + 14, py + 28, pw - 28, 1, stone_edge);
        txt(px + 14, py + 36, 0.42f, ink_muted, "Top Screen Mode (Tap / R):");
        rect(px + 14, py + 50, pw - 28, 22, tile_bg);
        rect_outline(px + 14, py + 50, pw - 28, 22, 1, gold_trim);
        txt(px + 22, py + 54, 0.46f, ink_dark, "%s", g_modes[g_mode].name);
        txt(px + 14, py + 82, 0.40f, ink_dark, "HP: %u/%u   Rupees: %u", s->health, s->max_health, s->rupees);
        txt(px + 14, py + 98, 0.40f, ink_dark, "Slot B: $%02X  Slot A: $%02X", s->slot_b, s->slot_a);
        txt(px + 14, py + 114, 0.40f, ink_dark, "Group: %02X   Room: %02X", s->group, s->room);
        txt(px + 14, py + 170, 0.38f, ink_muted, "Tap SET again to close");
    } else if (g_tab == TAB_ITEMS) {
        rect(px + 56, py + 8, 70, 15, tile_bg);
        rect_outline(px + 56, py + 8, 70, 15, 1, stone_edge);
        txt(px + 72, py + 9, 0.40f, ink_dark, "ITEMS");
        for (int i = 0; i < 16; i++) {
            float cx = px + 11 + (i % 4) * 41, cy = py + 28 + (i / 4) * 40, cw = 37, ch = 36;
            rect(cx, cy, cw, ch, tile_bg);
            rect_outline(cx, cy, cw, ch, 1, tile_edge);
            uint8_t id = s->plausible ? s->storage[i] : 0;
            if (id != 0) draw_item_icon(id, cx + 6, cy + 6);
            if (i == g_sel_slot) rect_outline(cx - 1, cy - 1, cw + 2, ch + 2, 2, gold_trim);
        }
    } else if (g_tab == TAB_QUEST) {
        rect(px + 56, py + 8, 70, 15, tile_bg);
        rect_outline(px + 56, py + 8, 70, 15, 1, stone_edge);
        txt(px + 70, py + 9, 0.40f, ink_dark, "QUEST");
        if (s->plausible) {
            const char *era = (s->group == 0) ? "Present" : (s->group == 1) ? "Past" : "Dungeon / Indoors";
            rect(px + 12, py + 34, pw - 24, 38, tile_bg); rect_outline(px + 12, py + 34, pw - 24, 38, 1, tile_edge);
            txt(px + 18, py + 38, 0.38f, ink_muted, "LIFE ENERGY");
            txt(px + 18, py + 52, 0.46f, col(0xC8, 0x24, 0x34), "%d / %d Hearts", s->health / 4, s->max_health / 4);
            rect(px + 12, py + 80, pw - 24, 38, tile_bg); rect_outline(px + 12, py + 80, pw - 24, 38, 1, tile_edge);
            txt(px + 18, py + 84, 0.38f, ink_muted, "RUPEE WALLET");
            txt(px + 18, py + 98, 0.46f, col(0x24, 0x80, 0x38), "%u Rupees", s->rupees);
            rect(px + 12, py + 126, pw - 24, 52, tile_bg); rect_outline(px + 12, py + 126, pw - 24, 52, 1, tile_edge);
            txt(px + 18, py + 130, 0.38f, ink_muted, "LOCATION");
            txt(px + 18, py + 144, 0.42f, ink_dark, "Era: %s", era);
            txt(px + 18, py + 158, 0.42f, ink_dark, "Room ID: $%02X", s->room);
        } else txt(px + 22, py + 60, 0.44f, ink_muted, "Waiting for save file...");
    }
    const float rx = 198;
    if (s->plausible) {
        int hearts = s->max_health / 4;
        for (int i = 0; i < hearts && i < 15; i++) {
            int fill = (int)s->health - i * 4;
            fill = fill < 0 ? 0 : (fill > 4 ? 4 : fill);
            draw_heart(rx + (i % 5) * 23, 10 + (i / 5) * 19, 3, fill);
        }
    } else txt(rx + 6, 16, 0.40f, ink_muted, "No save loaded");
    const float bx = 223, by = 125, ax = 283, ay = 111, rad = 25;
    C2D_DrawCircleSolid(bx, by, 0.4f, rad + 3, (g_sel_slot == 16) ? gold_trim : col(0x98, 0xA0, 0xB0));
    C2D_DrawCircleSolid(bx, by, 0.4f, rad, white);
    if (s->plausible && s->slot_b) draw_item_icon(s->slot_b, bx - 12, by - 12);
    C2D_DrawCircleSolid(bx - 16, by - 16, 0.4f, 8, col(0x38, 0x80, 0xE8));
    txt(bx - 19, by - 22, 0.40f, white, "B");
    C2D_DrawCircleSolid(ax, ay, 0.4f, rad + 3, (g_sel_slot == 17) ? gold_trim : col(0x98, 0xA0, 0xB0));
    C2D_DrawCircleSolid(ax, ay, 0.4f, rad, white);
    if (s->plausible && s->slot_a) draw_item_icon(s->slot_a, ax - 12, ay - 12);
    C2D_DrawCircleSolid(ax - 16, ay - 16, 0.4f, 8, col(0x38, 0xA8, 0x48));
    txt(ax - 19, ay - 22, 0.40f, white, "A");
    txt(rx + 6, 155, 0.34f, ink_muted, (g_sel_slot >= 0) ? "Tap target to swap" : "Tap item to select");
    draw_rupee_icon(rx + 28, 173);
    if (s->plausible) txt(rx + 46, 172, 0.68f, ink_dark, "%03u", s->rupees);
    else txt(rx + 46, 172, 0.68f, ink_muted, "---");
    for (int i = 2; i < BTN_COUNT; i++) {
        const Btn *b = &g_btns[i];
        bool active = (b->action == ACT_TAB_QUEST && g_tab == TAB_QUEST && !g_settings) ||
                      (b->action == ACT_TAB_ITEMS && g_tab == TAB_ITEMS && !g_settings) ||
                      (b->action == ACT_SETTINGS  && g_settings);
        rect(b->x, b->y, b->w, b->h, active ? white : tab_bg);
        rect_outline(b->x, b->y, b->w, b->h, active ? 2 : 1, active ? gold_trim : stone_edge);
        txt(b->x + 10, b->y + 6, 0.42f, active ? col(0x28, 0x68, 0xB8) : ink_dark, "%s", b->label);
    }
}
static void select_or_swap(int target, bool plausible)
{
    if (!plausible) return;
    if (g_sel_slot < 0) { g_sel_slot = target; }
    else if (g_sel_slot == target) { g_sel_slot = -1; }
    else { ages_swap_any(g_sel_slot, target); g_sel_slot = -1; }
}
static void handle_touch(u32 kdown, bool plausible)
{
    if (!(kdown & KEY_TOUCH)) return;
    touchPosition tp; hidTouchRead(&tp);
    for (int i = 0; i < BTN_COUNT; i++) {
        const Btn *b = &g_btns[i];
        if (tp.px < b->x || tp.px >= b->x + b->w || tp.py < b->y || tp.py >= b->y + b->h) continue;
        switch (b->action) {
        case ACT_B:         select_or_swap(16, plausible); break;
        case ACT_A:         select_or_swap(17, plausible); break;
        case ACT_TAB_QUEST: g_tab = TAB_QUEST; g_settings = false; g_sel_slot = -1; break;
        case ACT_TAB_ITEMS: g_tab = TAB_ITEMS; g_settings = false; break;
        case ACT_START:     g_hold[EMU_START] = 5; break;
        case ACT_SETTINGS:  g_settings = !g_settings; g_sel_slot = -1; break;
        }
        return;
    }
    if (tp.px >= 8 && tp.px < 190 && tp.py >= 6 && tp.py < 200) {
        if (g_settings) g_mode = (g_mode + 1) % MODE_COUNT;
        else if (g_tab == TAB_ITEMS) {
            int col_i = (tp.px - 19) / 41, row_i = (tp.py - 34) / 40;
            if (col_i >= 0 && col_i < 4 && row_i >= 0 && row_i < 4) select_or_swap(row_i * 4 + col_i, plausible);
        }
    }
}
static void apply_buttons(u32 held)
{
    circlePosition cp; hidCircleRead(&cp);
    bool st[EMU_BUTTON_COUNT] = {0};
    st[EMU_RIGHT] = (held & KEY_DRIGHT) || cp.dx > 45; st[EMU_LEFT] = (held & KEY_DLEFT) || cp.dx < -45;
    st[EMU_UP] = (held & KEY_DUP) || cp.dy > 45; st[EMU_DOWN] = (held & KEY_DDOWN) || cp.dy < -45;
    st[EMU_A] = held & KEY_A; st[EMU_B] = held & KEY_B;
    st[EMU_START] = held & KEY_START; st[EMU_SELECT] = held & KEY_SELECT;
    for (int i = 0; i < EMU_BUTTON_COUNT; i++) {
        if (g_hold[i] > 0) { st[i] = true; g_hold[i]--; }
        emu_set_button(i, st[i]);
    }
}
#define NWAVE 4
#define WAVE_FRAMES 1024
static ndspWaveBuf g_wave[NWAVE];
static int16_t *g_abuf;
static bool g_audio;
static void audio_init(void)
{
    if (R_FAILED(ndspInit())) return;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO); ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
    ndspChnSetRate(0, EMU_AUDIO_RATE); ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
    g_abuf = linearAlloc(NWAVE * WAVE_FRAMES * 4);
    if (!g_abuf) return;
    memset(g_wave, 0, sizeof g_wave);
    for (int i = 0; i < NWAVE; i++) g_wave[i].data_vaddr = g_abuf + i * WAVE_FRAMES * 2;
    g_audio = true;
}
static void audio_pump(bool drop)
{
    if (!g_audio) return;
    for (int i = 0; i < NWAVE; i++) {
        ndspWaveBuf *w = &g_wave[i];
        if (w->status != NDSP_WBUF_FREE && w->status != NDSP_WBUF_DONE) continue;
        int16_t *buf = (int16_t *)w->data_vaddr;
        size_t n = emu_audio_take(buf, WAVE_FRAMES);
        if (n == 0) break;
        w->nsamples = n; DSP_FlushDataCache(buf, n * 4); ndspChnWaveBufAdd(0, w);
    }
    if (drop) { int16_t tmp[512]; while (emu_audio_take(tmp, 256) == 256) {} }
}
static void track_room(const AgesState *s) { if (s->plausible && s->group <= 1) g_visited[s->group][s->room] = 1; }
static void load_visited(void) { FILE *f = fopen(VISIT_PATH, "rb"); if (!f) return; if (fread(g_visited, 1, sizeof g_visited, f) != sizeof g_visited) memset(g_visited, 0, sizeof g_visited); fclose(f); }
static void save_all(void) { emu_save(); FILE *f = fopen(VISIT_PATH, "wb"); if (f) { fwrite(g_visited, 1, sizeof g_visited, f); fclose(f); } }
static bool find_rom(char *rom, size_t rn, char *sav, size_t sn)
{
    DIR *d = opendir(DATA_DIR);
    if (!d) return false;
    bool ok = false; struct dirent *e;
    while ((e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l > 4 && !strcasecmp(e->d_name + l - 4, ".gbc")) {
            snprintf(rom, rn, DATA_DIR "/%s", e->d_name);
            snprintf(sav, sn, DATA_DIR "/%.*s.sav", (int)(l - 4), e->d_name);
            ok = true; break;
        }
    }
    closedir(d); return ok;
}
int main(void)
{
    gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(C2D_DEFAULT_MAX_OBJECTS); C2D_Prepare(); osSetSpeedupEnable(true);
    C3D_RenderTarget *top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget *bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    g_tbuf = C2D_TextBufNew(4096); init_game_texture();
    mkdir("sdmc:/3ds", 0777); mkdir(DATA_DIR, 0777);
    char rom[256] = "", sav[256] = "";
    const char *error = NULL;
    if (!find_rom(rom, sizeof rom, sav, sizeof sav)) error = "Put your Oracle of Ages .gbc in sdmc:/3ds/oracle-dual/";
    else if (!emu_init(rom, BOOT_PATH, sav)) error = "Could not start: the ROM is not a valid .gbc file";
    bool running = error == NULL;
    if (running) { audio_init(); load_visited(); }
    AgesState st = {0}; unsigned frame_count = 0;
    while (aptMainLoop()) {
        hidScanInput(); u32 kdown = hidKeysDown(), held = hidKeysHeld();
        if (running) {
            handle_touch(kdown, st.plausible);
            if (kdown & KEY_R) g_mode = (g_mode + 1) % MODE_COUNT;
            apply_buttons(held);
            bool ff = held & KEY_L; int steps = ff ? 4 : 1;
            u64 t0 = svcGetSystemTick(); for (int i = 0; i < steps; i++) emu_run_frame(); g_us_emu = (unsigned)((svcGetSystemTick() - t0) / 268);
            u64 t1 = svcGetSystemTick(); upload_frame(emu_pixels()); g_us_up = (unsigned)((svcGetSystemTick() - t1) / 268);
            ages_poll(&st); track_room(&st); audio_pump(ff);
            if (++frame_count % AUTOSAVE_FRAMES == 0) save_all();
        } else if (kdown & KEY_START) break;
        g_ntext = 0; C2D_TextBufClear(g_tbuf);
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_TargetClear(top, C2D_Color32(0, 0, 0, 0xFF));
        C2D_TargetClear(bot, C2D_Color32(0xE8, 0xE4, 0xDA, 0xFF));
        C2D_SceneBegin(top); if (running) draw_game();
        C2D_SceneBegin(bot);
        if (running) draw_bottom(&st);
        else { txt(8, 90, 0.5f, C2D_Color32(0x28, 0x30, 0x40, 0xFF), "%s", error); txt(8, 130, 0.5f, C2D_Color32(0x68, 0x72, 0x84, 0xFF), "Press START to exit"); }
        C3D_FrameEnd(0);
    }
    if (running) { save_all(); emu_shutdown(); }
    if (g_audio) { ndspExit(); linearFree(g_abuf); }
    C2D_TextBufDelete(g_tbuf); C2D_Fini(); C3D_Fini(); gfxExit();
    return 0;
}
