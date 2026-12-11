// Oracle of Ages dual-screen player for the Nintendo 3DS.
// Top screen: the game. Bottom screen: hearts, rupees, equipped items,
// inventory, overworld map and touch buttons, all read from the game's RAM.
//
// Not compiled or run by the author: build it with devkitARM + libctru + citro2d.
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

#define DATA_DIR  "sdmc:/3ds/oracle-dual"
#define BOOT_PATH DATA_DIR "/cgb_boot.bin"
#define VISIT_PATH DATA_DIR "/visited.bin"

#define TEX_W 256
#define TEX_H 256
#define TOP_W 400
#define SCR_H 240

#define AUTOSAVE_FRAMES 3600
static unsigned g_us_emu, g_us_up;

// ---------------------------------------------------------------- game texture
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

    // Texture memory is stored bottom-up, so image row 0 lives at the top v (1.0).
    g_sub_full = (Tex3DS_SubTexture){EMU_W, EMU_H, 0.0f, 1.0f, EMU_W / (float)TEX_W, 1.0f - EMU_H / (float)TEX_H};
    // 160x128: the playfield without Oracle's own status bar.
    g_sub_crop = (Tex3DS_SubTexture){EMU_W, 128, 0.0f, 1.0f, EMU_W / (float)TEX_W, 1.0f - 128 / (float)TEX_H};
    g_img_full = (C2D_Image){&g_tex, &g_sub_full};
    g_img_crop = (C2D_Image){&g_tex, &g_sub_crop};
}

// Writes the emulator frame into the swizzled (8x8 Morton tiled) texture.
// If the picture shows up upside-down on hardware, drop the (TEX_H - 1 - y) flip.
static void upload_frame(const uint32_t *src)
{
    uint32_t *dst = (uint32_t *)g_tex.data;
    for (int y = 0; y < EMU_H; y++) {
        int dy = y;
        uint32_t row_base = (uint32_t)(dy >> 3) * (TEX_W >> 3);
        int ty = (dy & 7) << 3;
        const uint32_t *s = src + y * EMU_W;
        for (int x = 0; x < EMU_W; x++) {
            uint32_t p = s[x];
            uint32_t r = (p >> 16) & 0xFF, g = (p >> 8) & 0xFF, b = p & 0xFF;
            dst[((row_base + (x >> 3)) << 6) + g_morton[ty + (x & 7)]] = (r << 24) | (g << 16) | (b << 8) | 0xFF;
        }
    }
    C3D_TexFlush(&g_tex);
}

// ----------------------------------------------------------------- view modes
typedef struct { const char *name; float sx, sy; bool crop; } ViewMode;
static const ViewMode g_modes[] = {
    {"Fit",           5.0f / 3, 5.0f / 3, false},  // 267x240
    {"Fit, no HUD",   1.875f,   1.875f,   true},   // 300x240, bottom screen has the HUD
    {"Stretch",       2.5f,     5.0f / 3, false},  // 400x240
    {"1.5x",          1.5f,     1.5f,     false},  // 240x216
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

// ----------------------------------------------------------------------- text
#define MAX_TEXTS 96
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
    const char *name = ages_item_name(id);
    if (name) snprintf(out, n, "%s", name);
    else snprintf(out, n, "$%02X", id);
}

// ------------------------------------------------------------------ bottom UI
enum { ACT_B, ACT_A, ACT_START, ACT_SELECT, ACT_VIEW, ACT_DBG };
typedef struct { int x, y, w, h; const char *label; int action; } Btn;
static const Btn g_btns[] = {
    {  6,  50, 150, 38, NULL,   ACT_B},
    {164,  50, 150, 38, NULL,   ACT_A},
    {170, 214,  36, 20, "MENU", ACT_START},
    {208, 214,  36, 20, "MAP",  ACT_SELECT},
    {246, 214,  36, 20, "VIEW", ACT_VIEW},
    {284, 214,  32, 20, "DBG",  ACT_DBG},
};
#define BTN_COUNT ((int)(sizeof g_btns / sizeof g_btns[0]))

static bool g_dbg = false;
static int g_hold[EMU_BUTTON_COUNT];  // frames left for touch-synthesized presses
static uint8_t g_visited[2][256];     // overworld rooms seen, per group (0 present, 1 past)

static u32 col(int r, int g, int b) { return C2D_Color32(r, g, b, 0xFF); }

static void rect(float x, float y, float w, float h, u32 c) { C2D_DrawRectSolid(x, y, 0.4f, w, h, c); }

static void draw_heart(float x, float y, int px, int fill /*0..4*/)
{
    static const uint8_t bits[6] = {0x36, 0x7F, 0x7F, 0x3E, 0x1C, 0x08};
    int cols_full = (7 * fill + 3) / 4;  // how many of the 7 columns are red
    for (int r = 0; r < 6; r++)
        for (int c = 0; c < 7; c++)
            if (bits[r] & (0x40 >> c))
                rect(x + c * px, y + r * px, px, px, c < cols_full ? col(0xE8, 0x30, 0x40) : col(0x3A, 0x22, 0x2C));
}

static void draw_bottom(const AgesState *s)
{
    const u32 white = col(0xF0, 0xF0, 0xF0), dim = col(0x90, 0x90, 0xA0), panel = col(0x28, 0x2A, 0x3A);

    // Hearts + rupees
    if (s->plausible) {
        int hearts = s->max_health / 4;
        for (int i = 0; i < hearts && i < 14; i++) {
            int fill = (int)s->health - i * 4;
            fill = fill < 0 ? 0 : (fill > 4 ? 4 : fill);
            draw_heart(6 + (i % 7) * 22, 6 + (i / 7) * 20, 3, fill);
        }
        txt(176, 4, 0.5f, dim, "Rupees");
        txt(176, 18, 0.9f, white, "%u", s->rupees);
    } else {
        txt(6, 14, 0.6f, dim, "Waiting for a save file...");
    }

    // Equipped items (tap to press the button)
    for (int i = 0; i < 2; i++) {
        const Btn *b = &g_btns[i];
        uint8_t id = i == 0 ? s->slot_b : s->slot_a;
        char lab[16];
        item_label(id, lab, sizeof lab);
        rect(b->x, b->y, b->w, b->h, panel);
        txt(b->x + 6, b->y + 2, 0.5f, dim, i == 0 ? "B" : "A");
        txt(b->x + 28, b->y + 8, 0.7f, white, "%s", lab);
    }

    if (g_dbg) {
        rect(6, 100, 160, 112, col(0x10, 0x10, 0x18));
        txt(10, 102, 0.45f, white, "HP %02X/%02X  RUP %u", s->health, s->max_health, s->rupees);
        txt(10, 118, 0.45f, white, "B:%02X  A:%02X", s->slot_b, s->slot_a);
        txt(10, 134, 0.45f, white, "group %02X  room %02X", s->group, s->room);
        txt(10, 150, 0.45f, white, "plausible: %d", s->plausible);
        txt(10, 166, 0.45f, dim, "View: %s", g_modes[g_mode].name);
        txt(10, 182, 0.45f, dim, "emu %u us  up %u us", g_us_emu, g_us_up);
    } else {
        // 4x4 inventory
        for (int i = 0; i < 16; i++) {
            int cx = 6 + (i % 4) * 38, cy = 100 + (i / 4) * 29;
            rect(cx, cy, 36, 27, panel);
            uint8_t id = s->storage[i];
            if (id) {
                char lab[16];
                item_label(id, lab, sizeof lab);
                txt(cx + 3, cy + 6, 0.42f, white, "%s", lab);
            }
        }
    }

    // Overworld map (16x16 rooms)
    const int mx = 170, my = 100, cell = 7;
    rect(mx - 1, my - 1, 16 * cell + 2, 16 * cell + 2, col(0x10, 0x10, 0x18));
    if (s->plausible && s->group <= 1) {
        for (int i = 0; i < 256; i++) {
            u32 c = g_visited[s->group][i] ? col(0x4A, 0x6A, 0x9A) : col(0x20, 0x24, 0x34);
            if (i == s->room) c = col(0xFF, 0xD8, 0x30);
            rect(mx + (i & 15) * cell, my + (i >> 4) * cell, cell - 1, cell - 1, c);
        }
    } else {
        txt(mx + 24, my + 44, 0.5f, dim, s->plausible ? "Indoors" : "");
    }

    // Buttons
    for (int i = 2; i < BTN_COUNT; i++) {
        const Btn *b = &g_btns[i];
        rect(b->x, b->y, b->w, b->h, panel);
        txt(b->x + 3, b->y + 3, 0.4f, white, "%s", b->label);
    }
}

// ----------------------------------------------------------------------- input
static void handle_touch(u32 kdown)
{
    if (!(kdown & KEY_TOUCH)) return;
    touchPosition tp;
    hidTouchRead(&tp);
    for (int i = 0; i < BTN_COUNT; i++) {
        const Btn *b = &g_btns[i];
        if (tp.px < b->x || tp.px >= b->x + b->w || tp.py < b->y || tp.py >= b->y + b->h) continue;
        switch (b->action) {
        case ACT_B:      g_hold[EMU_B] = 5; break;
        case ACT_A:      g_hold[EMU_A] = 5; break;
        case ACT_START:  g_hold[EMU_START] = 5; break;
        case ACT_SELECT: g_hold[EMU_SELECT] = 5; break;
        case ACT_VIEW:   g_mode = (g_mode + 1) % MODE_COUNT; break;
        case ACT_DBG:    g_dbg = !g_dbg; break;
        }
        return;
    }
}

static void apply_buttons(u32 held)
{
    circlePosition cp;
    hidCircleRead(&cp);
    bool st[EMU_BUTTON_COUNT] = {0};
    st[EMU_RIGHT]  = (held & KEY_DRIGHT) || cp.dx > 45;
    st[EMU_LEFT]   = (held & KEY_DLEFT)  || cp.dx < -45;
    st[EMU_UP]     = (held & KEY_DUP)    || cp.dy > 45;
    st[EMU_DOWN]   = (held & KEY_DDOWN)  || cp.dy < -45;
    st[EMU_A]      = held & KEY_A;
    st[EMU_B]      = held & KEY_B;
    st[EMU_START]  = held & KEY_START;
    st[EMU_SELECT] = held & KEY_SELECT;
    for (int i = 0; i < EMU_BUTTON_COUNT; i++) {
        if (g_hold[i] > 0) { st[i] = true; g_hold[i]--; }
        emu_set_button(i, st[i]);
    }
}

// ----------------------------------------------------------------------- audio
#define NWAVE 4
#define WAVE_FRAMES 1024
static ndspWaveBuf g_wave[NWAVE];
static int16_t *g_abuf;
static bool g_audio;

static void audio_init(void)
{
    if (R_FAILED(ndspInit())) return;  // needs dspfirm.cdc; the game still runs silently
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
        int16_t tmp[256 * 2];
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

// ------------------------------------------------------------------- save data
static void track_room(const AgesState *s)
{
    if (s->plausible && s->group <= 1) g_visited[s->group][s->room] = 1;
}

static void load_visited(void)
{
    FILE *f = fopen(VISIT_PATH, "rb");
    if (!f) return;
    if (fread(g_visited, 1, sizeof g_visited, f) != sizeof g_visited) memset(g_visited, 0, sizeof g_visited);
    fclose(f);
}

static void save_all(void)
{
    emu_save();
    FILE *f = fopen(VISIT_PATH, "wb");
    if (f) { fwrite(g_visited, 1, sizeof g_visited, f); fclose(f); }
}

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
            ok = true;
            break;
        }
    }
    closedir(d);
    return ok;
}

// ------------------------------------------------------------------------ main
int main(void)
{
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();
    osSetSpeedupEnable(true);  // New 3DS: 804 MHz + L2 cache (ignored on Old 3DS)

    C3D_RenderTarget *top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget *bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    g_tbuf = C2D_TextBufNew(4096);
    init_game_texture();

    mkdir("sdmc:/3ds", 0777);
    mkdir(DATA_DIR, 0777);

    char rom[256] = "", sav[256] = "";
    const char *error = NULL;
    if (!find_rom(rom, sizeof rom, sav, sizeof sav)) error = "Put your Oracle of Ages .gbc in sdmc:/3ds/oracle-dual/";
    else if (!emu_init(rom, BOOT_PATH, sav)) error = "Could not start: need cgb_boot.bin next to the ROM (and a valid .gbc)";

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

            bool ff = held & KEY_L;  // hold L to fast-forward
            int steps = ff ? 4 : 1;
            u64 t0 = svcGetSystemTick(); for (int i = 0; i < steps; i++) emu_run_frame(); g_us_emu = (unsigned)((svcGetSystemTick() - t0) / 268);
            u64 t1 = svcGetSystemTick(); upload_frame(emu_pixels()); g_us_up = (unsigned)((svcGetSystemTick() - t1) / 268);
            ages_poll(&st);
            track_room(&st);
            audio_pump(ff);

            if (++frame_count % AUTOSAVE_FRAMES == 0) save_all();
        } else if (kdown & KEY_START) {
            break;
        }

        g_ntext = 0;
        C2D_TextBufClear(g_tbuf);
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_TargetClear(top, C2D_Color32(0, 0, 0, 0xFF));
        C2D_TargetClear(bot, C2D_Color32(0x18, 0x1A, 0x26, 0xFF));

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
