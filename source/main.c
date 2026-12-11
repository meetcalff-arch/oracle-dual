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
    {"Fit",         5.0f / 3, 5.0f / 3, false},
    {"Fit, no HUD", 1.875f,   1.875f,   true},
    {"Stretch",     2.5f,     5.0f / 3, false},
    {"1.5x",        1.5f,     1.5f,     false},
};
#define MODE_COUNT ((int)(sizeof g_modes / sizeof g_modes[0]))
static int g_mode = 0;

static void draw_game(void)
{
    const ViewMode *m = &g_modes[g_mode];
    float w = EMU_W * m->sx;
    float h = (m->crop ? 128 : EMU_H) * m->sy;
    C2D_DrawImageAt(m->crop ? g_img_crop : g_img_full, (TOP_W - w) / 2, (SCR_H - h) / 2, 0.0f, NULL, m->sx, m->sy);
}

#define MAX_TEXTS 128
static C2D_TextBuf g_tbuf;
static C2D_Text g_texts[MAX_TEXTS];
static int g_ntext;

static void txt(float x, float y, float scale, u32 color, const char *fmt, ...)
{
    if (g_ntext >= MAX_TEXTS) return;
    char s[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    C2D_Text *t = &g_texts[g_ntext++];
    C2D_TextParse(t, g_tbuf, s);
    C2D_TextOptimize(t);
    C2D_DrawText(t, C2D_WithColor, x, y, 0.5f, scale, scale, color);
}

static void item_label(uint8_t id, char *out, size_t n)
{
    if (id == 0) { out[0] = '\0'; return; }
    const char *name = ages_item_name(id);
    if (name) snprintf(out, n, "%s", name);
    else snprintf(out, n, "$%02X", id);
}
enum { TAB_ITEMS = 0, TAB_MAP = 1, TAB_QUEST = 2 };
enum { ACT_B, ACT_A, ACT_TAB_ITEMS, ACT_TAB_MAP, ACT_TAB_QUEST, ACT_START, ACT_SETTINGS };

typedef struct { int x, y, w, h; const char *label; int action; } Btn;
static const Btn g_btns[] = {
    {194, 104, 48, 48, NULL,    ACT_B},
    {258,  90, 48, 48, NULL,    ACT_A},
    {  6, 210, 56, 24, "ITEMS", ACT_TAB_ITEMS},
    { 66, 210, 56, 24, "MAP",   ACT_TAB_MAP},
    {126, 210, 56, 24, "QUEST", ACT_TAB_QUEST},
    {196, 210, 56, 24, "MENU",  ACT_START},
    {258, 210, 56, 24, "SET",   ACT_SETTINGS},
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

static void draw_heart(float x, float y, int px, int fill)
{
    static const uint8_t bits[6] = {0x36, 0x7F, 0x7F, 0x3E, 0x1C, 0x08};
    int cols_full = (7 * fill + 3) / 4;
    for (int r = 0; r < 6; r++)
        for (int c = 0; c < 7; c++)
            if (bits[r] & (0x40 >> c))
                rect(x + c * px, y + r * px, px, px, c < cols_full ? col(0xE8, 0x30, 0x40) : col(0x48, 0x38, 0x44));
}

static void draw_rupee_icon(float x, float y)
{
    u32 green = col(0x38, 0xD0, 0x58), light = col(0x88, 0xF8, 0x98);
    rect(x + 4, y, 4, 2, light); rect(x + 2, y + 2, 8, 3, green);
    rect(x, y + 5, 12, 6, green); rect(x + 2, y + 11, 8, 3, green);
    rect(x + 4, y + 14, 4, 2, green); rect(x + 3, y + 4, 2, 6, light);
}

static void draw_bottom(const AgesState *s)
{
    const u32 bg_dark = col(0x1E, 0x24, 0x36), panel_blue = col(0xB8, 0xD8, 0xF8);
    const u32 panel_bord = col(0x58, 0x88, 0xC0), slot_bg = col(0x98, 0xBE, 0xE8);
    const u32 slot_border = col(0x70, 0x9C, 0xD0), orange_sel = col(0xFF, 0x8C, 0x1A);
    const u32 dark_ink = col(0x18, 0x28, 0x40), white = col(0xF4, 0xF6, 0xFA);
    const u32 dim = col(0xA0, 0xB0, 0xC8), tab_idle = col(0x30, 0x3C, 0x54), tab_active = col(0x4A, 0x78, 0xB8);

    rect(0, 0, 320, SCR_H, bg_dark);
    const float px = 6, py = 6, pw = 176, ph = 198;
    rect(px, py, pw, ph, panel_blue);
    rect_outline(px, py, pw, ph, 2, panel_bord);

    if (g_settings) {
        rect(px + 4, py + 4, pw - 8, ph - 8, col(0x14, 0x18, 0x24));
        txt(px + 10, py + 10, 0.50f, orange_sel, "SETTINGS & DEBUG");
        txt(px + 10, py + 30, 0.45f, white, "View Mode (Tap / R):");
        txt(px + 14, py + 44, 0.48f, col(0x70, 0xD0, 0xFF), "[ %s ]", g_modes[g_mode].name);
        txt(px + 10, py + 68, 0.42f, white, "HP: %u/%u  Rupees: %u", s->health, s->max_health, s->rupees);
        txt(px + 10, py + 84, 0.42f, white, "Slot B: $%02X  Slot A: $%02X", s->slot_b, s->slot_a);
        txt(px + 10, py + 100, 0.42f, white, "Group: %02X   Room: %02X", s->group, s->room);
        txt(px + 10, py + 116, 0.42f, dim,   "Save Valid: %s", s->plausible ? "Yes" : "No");
        txt(px + 10, py + 136, 0.40f, dim,   "Emu: %u us | GPU: %u us", g_us_emu, g_us_up);
        txt(px + 10, py + 172, 0.40f, dim,   "Tap SET again to close");
    } else if (g_tab == TAB_ITEMS) {
        for (int i = 0; i < 16; i++) {
            float cx = px + 8 + (i % 4) * 41, cy = py + 10 + (i / 4) * 46, cw = 37, ch = 41;
            rect(cx, cy, cw, ch, slot_bg);
            rect_outline(cx, cy, cw, ch, 1, slot_border);
            uint8_t id = s->plausible ? s->storage[i] : 0;
            if (id != 0) {
                char lab[16];
                item_label(id, lab, sizeof lab);
                txt(cx + 3, cy + 16, 0.38f, dark_ink, "%s", lab);
                if (id == s->slot_b) { rect(cx + 2, cy + 2, 12, 11, col(0x28, 0x70, 0xD8)); txt(cx + 4, cy + 1, 0.36f, white, "B"); }
                if (id == s->slot_a) {
                    float bx = (id == s->slot_b) ? cx + 16 : cx + 2;
                    rect(bx, cy + 2, 12, 11, col(0x28, 0xA8, 0x48)); txt(bx + 2, cy + 1, 0.36f, white, "A");
                }
            }
            if (i == g_sel_slot) rect_outline(cx - 1, cy - 1, cw + 2, ch + 2, 2, orange_sel);
        }
    } else if (g_tab == TAB_MAP) {
        const float mx = px + 8, my = py + 24, cell = 10;
        const char *era = (s->group == 0) ? "PRESENT" : (s->group == 1) ? "PAST" : "INDOORS";
        txt(px + 10, py + 6, 0.45f, dark_ink, "MAP - %s", era);
        rect(mx - 1, my - 1, 16 * cell + 2, 16 * cell + 2, col(0x20, 0x30, 0x48));
        if (s->plausible && s->group <= 1) {
            for (int i = 0; i < 256; i++) {
                u32 c = g_visited[s->group][i] ? col(0x68, 0xB0, 0x78) : col(0x34, 0x46, 0x60);
                if (i == s->room) c = orange_sel;
                rect(mx + (i & 15) * cell, my + (i >> 4) * cell, cell - 1, cell - 1, c);
            }
        } else {
            txt(mx + 34, my + 70, 0.50f, white, s->plausible ? "No Overworld Map" : "Waiting for Save...");
        }
    } else if (g_tab == TAB_QUEST) {
        txt(px + 10, py + 8, 0.50f, dark_ink, "QUEST STATUS");
        rect(px + 8, py + 26, pw - 16, 2, panel_bord);
        if (s->plausible) {
            const char *era = (s->group == 0) ? "Present" : (s->group == 1) ? "Past" : "Dungeon/Indoors";
            rect(px + 10, py + 36, pw - 20, 34, slot_bg);
            txt(px + 16, py + 40, 0.44f, dark_ink, "Life Energy");
            txt(px + 16, py + 54, 0.48f, col(0xB0, 0x18, 0x28), "%d / %d Hearts", s->health / 4, s->max_health / 4);
            rect(px + 10, py + 76, pw - 20, 34, slot_bg);
            txt(px + 16, py + 80, 0.44f, dark_ink, "Rupee Wallet");
            txt(px + 16, py + 94, 0.48f, col(0x18, 0x78, 0x28), "%u Rupees", s->rupees);
            rect(px + 10, py + 116, pw - 20, 44, slot_bg);
            txt(px + 16, py + 120, 0.44f, dark_ink, "Current Location");
            txt(px + 16, py + 134, 0.44f, dark_ink, "Era: %s", era);
            txt(px + 16, py + 146, 0.44f, dark_ink, "Room ID: $%02X", s->room);
        } else {
            txt(px + 16, py + 50, 0.45f, dark_ink, "Waiting for save file...");
        }
    }
    const float rx = 190;
    if (s->plausible) {
        int hearts = s->max_health / 4;
        for (int i = 0; i < hearts && i < 15; i++) {
            int fill = (int)s->health - i * 4;
            fill = fill < 0 ? 0 : (fill > 4 ? 4 : fill);
            draw_heart(rx + (i % 5) * 24, 10 + (i / 5) * 20, 3, fill);
        }
    } else {
        txt(rx + 6, 16, 0.42f, dim, "No save loaded");
    }

    const float bx = 218, by = 128, ax = 282, ay = 114, rad = 25;
    C2D_DrawCircleSolid(bx, by, 0.4f, rad + 2, col(0x40, 0x60, 0x90));
    C2D_DrawCircleSolid(bx, by, 0.4f, rad, col(0x28, 0x48, 0x78));
    C2D_DrawCircleSolid(bx - 16, by - 16, 0.4f, 9, col(0x38, 0x80, 0xE8));
    txt(bx - 20, by - 23, 0.44f, white, "B");
    if (s->plausible && s->slot_b) {
        char lab[16]; item_label(s->slot_b, lab, sizeof lab);
        txt(bx - 20, by - 6, 0.40f, white, "%s", lab);
    }

    C2D_DrawCircleSolid(ax, ay, 0.4f, rad + 2, col(0x40, 0x80, 0x58));
    C2D_DrawCircleSolid(ax, ay, 0.4f, rad, col(0x24, 0x5E, 0x38));
    C2D_DrawCircleSolid(ax - 16, ay - 16, 0.4f, 9, col(0x38, 0xB8, 0x58));
    txt(ax - 20, ay - 23, 0.44f, white, "A");
    if (s->plausible && s->slot_a) {
        char lab[16]; item_label(s->slot_a, lab, sizeof lab);
        txt(ax - 20, ay - 6, 0.40f, white, "%s", lab);
    }

    rect(rx + 8, 172, 108, 26, col(0x14, 0x18, 0x26));
    rect_outline(rx + 8, 172, 108, 26, 1, col(0x38, 0x48, 0x68));
    draw_rupee_icon(rx + 16, 177);
    if (s->plausible) txt(rx + 36, 176, 0.65f, white, "%03u", s->rupees);
    else txt(rx + 36, 176, 0.65f, dim, "---");

    for (int i = 2; i < BTN_COUNT; i++) {
        const Btn *b = &g_btns[i];
        bool active = (b->action == ACT_TAB_ITEMS && g_tab == TAB_ITEMS && !g_settings) ||
                      (b->action == ACT_TAB_MAP   && g_tab == TAB_MAP   && !g_settings) ||
                      (b->action == ACT_TAB_QUEST && g_tab == TAB_QUEST && !g_settings) ||
                      (b->action == ACT_SETTINGS  && g_settings);
        rect(b->x, b->y, b->w, b->h, active ? tab_active : tab_idle);
        rect_outline(b->x, b->y, b->w, b->h, 1, active ? orange_sel : col(0x50, 0x60, 0x80));
        txt(b->x + 8, b->y + 5, 0.42f, white, "%s", b->label);
    }
}

static void handle_touch(u32 kdown)
{
    if (!(kdown & KEY_TOUCH)) return;
    touchPosition tp;
    hidTouchRead(&tp);
    for (int i = 0; i < BTN_COUNT; i++) {
        const Btn *b = &g_btns[i];
        if (tp.px < b->x || tp.px >= b->x + b->w || tp.py < b->y || tp.py >= b->y + b->h) continue;
        switch (b->action) {
        case ACT_B:         g_hold[EMU_B] = 5; break;
        case ACT_A:         g_hold[EMU_A] = 5; break;
        case ACT_TAB_ITEMS: g_tab = TAB_ITEMS; g_settings = false; break;
        case ACT_TAB_MAP:   g_tab = TAB_MAP;   g_settings = false; break;
        case ACT_TAB_QUEST: g_tab = TAB_QUEST; g_settings = false; break;
        case ACT_START:     g_hold[EMU_START] = 5; break;
        case ACT_SETTINGS:  g_settings = !g_settings; break;
        }
        return;
    }
    if (tp.px >= 6 && tp.px < 182 && tp.py >= 6 && tp.py < 204) {
        if (g_settings) g_mode = (g_mode + 1) % MODE_COUNT;
        else if (g_tab == TAB_ITEMS) {
            int col_i = (tp.px - 14) / 41, row_i = (tp.py - 16) / 46;
            if (col_i >= 0 && col_i < 4 && row_i >= 0 && row_i < 4) g_sel_slot = row_i * 4 + col_i;
        }
    }
}

static void apply_buttons(u32 held)
{
    circlePosition cp;
    hidCircleRead(&cp);
    bool st[EMU_BUTTON_COUNT] = {0};
    st[EMU_RIGHT] = (held & KEY_DRIGHT) || cp.dx > 45;
    st[EMU_LEFT]  = (held & KEY_DLEFT)  || cp.dx < -45;
    st[EMU_UP]    = (held & KEY_DUP)    || cp.dy > 45;
    st[EMU_DOWN]  = (held & KEY_DDOWN)  || cp.dy < -45;
    st[EMU_A]     = held & KEY_A;
    st[EMU_B]     = held & KEY_B;
    st[EMU_START] = held & KEY_START;
    st[EMU_SELECT]= held & KEY_SELECT;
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
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
    ndspChnSetRate(0, EMU_AUDIO_RATE);
    ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
    g_abuf = linearAlloc(NWAVE * WAVE_FRAMES * 4);
    if (!g_abuf) return;
    memset(g_wave, 0, sizeof g_wave);
    for (int i = 0; i < NWAVE; i++) g_wave[i].data_vaddr = g_abuf + i * WAVE_FRAMES * 2;
    g_audio = true;
}

static void audio_pump(bool drop)
{
    if (!g_audio || drop) {
        int16_t tmp[512];
        while (emu_audio_take(tmp, 256) == 256) {}
        return;
    }
    for (int i = 0; i < NWAVE; i++) {
        ndspWaveBuf *w = &g_wave[i];
        if (w->status != NDSP_WBUF_FREE && w->status != NDSP_WBUF_DONE) continue;
        int16_t *buf = (int16_t *)w->data_vaddr;
        size_t n = emu_audio_take(buf, WAVE_FRAMES);
        if (n == 0) break;
        w->nsamples = n;
        DSP_FlushDataCache(buf, n * 4);
        ndspChnWaveBufAdd(0, w);
    }
}

static void track_room(const AgesState *s) { if (s->plausible && s->group <= 1) g_visited[s->group][s->room] = 1; }
static void load_visited(void) { FILE *f = fopen(VISIT_PATH, "rb"); if (!f) return; if (fread(g_visited, 1, sizeof g_visited, f) != sizeof g_visited) memset(g_visited, 0, sizeof g_visited); fclose(f); }
static void save_all(void) { emu_save(); FILE *f = fopen(VISIT_PATH, "wb"); if (f) { fwrite(g_visited, 1, sizeof g_visited, f); fclose(f); } }

static bool find_rom(char *rom, size_t rn, char *sav, size_t sn)
{
    DIR *d = opendir(DATA_DIR);
    if (!d) return false;
    bool ok = false;
    struct dirent *e;
    while ((e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l > 4 && !strcasecmp(e->d_name + l - 4, ".gbc")) {
            snprintf(rom, rn, DATA_DIR "/%s", e->d_name);
            snprintf(sav, sn, DATA_DIR "/%.*s.sav", (int)(l - 4), e->d_name);
            ok = true; break;
        }
    }
    closedir(d);
    return ok;
}

int main(void)
{
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();
    osSetSpeedupEnable(true);

    C3D_RenderTarget *top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget *bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    g_tbuf = C2D_TextBufNew(4096);
    init_game_texture();
    mkdir("sdmc:/3ds", 0777);
    mkdir(DATA_DIR, 0777);

    char rom[256] = "", sav[256] = "";
    const char *error = NULL;
    if (!find_rom(rom, sizeof rom, sav, sizeof sav)) error = "Put your Oracle of Ages .gbc in sdmc:/3ds/oracle-dual/";
    else if (!emu_init(rom, BOOT_PATH, sav)) error = "Could not start: the ROM is not a valid .gbc file";

    bool running = error == NULL;
    if (running) { audio_init(); load_visited(); }
    AgesState st = {0};
    unsigned frame_count = 0;

    while (aptMainLoop()) {
        hidScanInput();
        u32 kdown = hidKeysDown(), held = hidKeysHeld();
        if (running) {
            handle_touch(kdown);
            if (kdown & KEY_R) g_mode = (g_mode + 1) % MODE_COUNT;
            apply_buttons(held);
            bool ff = held & KEY_L;
            int steps = ff ? 4 : 1;
            u64 t0 = svcGetSystemTick(); for (int i = 0; i < steps; i++) emu_run_frame(); g_us_emu = (unsigned)((svcGetSystemTick() - t0) / 268);
            u64 t1 = svcGetSystemTick(); upload_frame(emu_pixels()); g_us_up = (unsigned)((svcGetSystemTick() - t1) / 268);
            ages_poll(&st);
            track_room(&st);
            audio_pump(ff);
            if (++frame_count % AUTOSAVE_FRAMES == 0) save_all();
        } else if (kdown & KEY_START) break;

        g_ntext = 0;
        C2D_TextBufClear(g_tbuf);
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_TargetClear(top, C2D_Color32(0, 0, 0, 0xFF));
        C2D_TargetClear(bot, C2D_Color32(0x1E, 0x24, 0x36, 0xFF));
        C2D_SceneBegin(top);
        if (running) draw_game();
        C2D_SceneBegin(bot);
        if (running) draw_bottom(&st);
        else {
            txt(8, 90, 0.5f, C2D_Color32(0xF0, 0xF0, 0xF0, 0xFF), "%s", error);
            txt(8, 130, 0.5f, C2D_Color32(0x90, 0x90, 0xA0, 0xFF), "Press START to exit");
        }
        C3D_FrameEnd(0);
    }

    if (running) { save_all(); emu_shutdown(); }
    if (g_audio) { ndspExit(); linearFree(g_abuf); }
    C2D_TextBufDelete(g_tbuf);
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 0;
}

