// Title, load, pause and options screens, following the layout of Portal64's menus.
#include "font.h"

enum { S_PLAY, S_TITLE, S_LOAD, S_OPTIONS, S_PAUSE };
static int state = S_TITLE, menuFrom = S_TITLE, sel = 0, tab = 0;

static struct { int invert, tank, sens, accel, dead, smooth, showfps, funnel, depth; } opt;
static void default_options(void)
{
    opt.invert = 0; opt.tank = 0; opt.sens = 3; opt.accel = 2; opt.dead = 1;
    opt.smooth = 1; opt.showfps = 1; opt.funnel = 1; opt.depth = 1;
}

#define ORANGE RGB15(31, 19, 0)
#define WHITE  RGB15(31, 31, 31)
#define GREY   RGB15(15, 15, 16)
#define LINE   RGB15(23, 23, 24)

static void load_font(void)
{
    vramSetBankA(VRAM_A_LCD);
    DC_FlushRange(fontPix, sizeof(fontPix));
    dmaCopy(fontPix, (u8 *)VRAM_A + 0x10000, sizeof(fontPix));
    vramSetBankA(VRAM_A_TEXTURE_SLOT0);
    vramSetBankE(VRAM_E_LCD);
    for (int i = 0; i < 8; i++) VRAM_E[i] = WHITE;
    vramSetBankE(VRAM_E_TEX_PALETTE);
}

// screen pixels to identity-matrix 4.12 coordinates
static inline void uiv(int x, int y, int z) { glVertex3v16(x * 32 - 4096, 4096 - (y * 4096) / 96, z); }

static void rect(int x, int y, int w, int h, int colour, int alpha, int id, int z)
{
    GFX_TEX_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(alpha) | POLY_CULL_NONE | POLY_ID(id));
    GFX_COLOR = colour;
    glBegin(GL_QUADS);
    uiv(x, y, z); uiv(x, y + h, z); uiv(x + w, y + h, z); uiv(x + w, y, z);
}

static int text_width(const char *s, const Glyph *f)
{
    int w = 0;
    for (; *s; s++) w += f[*s - 32].w;
    return w;
}

static void text(int x, int y, const char *s, const Glyph *f, int h, int colour)
{
    GFX_TEX_FORMAT = (5 << 20) | (4 << 23) | (6 << 26) | (0x10000 >> 3);
    GFX_PAL_FORMAT = 0;
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(21));
    GFX_COLOR = colour;
    glBegin(GL_QUADS);
    for (; *s; s++) {
        const Glyph *g = &f[*s - 32];
        int u0 = g->x * 16, v0 = g->y * 16, u1 = (g->x + g->w) * 16, v1 = (g->y + h) * 16;
        GFX_TEX_COORD = TEXTURE_PACK(u0, v0); uiv(x, y, -4085);
        GFX_TEX_COORD = TEXTURE_PACK(u0, v1); uiv(x, y + h, -4085);
        GFX_TEX_COORD = TEXTURE_PACK(u1, v1); uiv(x + g->w, y + h, -4085);
        GFX_TEX_COORD = TEXTURE_PACK(u1, v0); uiv(x + g->w, y, -4085);
        x += g->w;
    }
}
#define SMALL(x, y, s, c) text(x, y, s, fontSmall, 11, c)

static void frame(int x, int y, int w, int h)
{
    rect(x, y, w, 1, LINE, 31, 24, -4075); rect(x, y + h - 1, w, 1, LINE, 31, 24, -4075);
    rect(x, y, 1, h, LINE, 31, 24, -4075); rect(x + w - 1, y, 1, h, LINE, 31, 24, -4075);
}
static void highlight(int x, int y, int w) { rect(x, y - 1, w, 12, ORANGE, 31, 22, -4070); }
// rows that are not ported get a dull bar so their grey label stays readable
static void highlight_row(int x, int y, int w, bool enabled) { rect(x, y - 1, w, 12, enabled ? ORANGE : RGB15(8, 6, 3), 31, 22, -4070); }

static void checkbox(int y, const char *label, int on, int focus, bool enabled)
{
    if (focus) highlight_row(46, y, 176, enabled);
    frame(34, y, 9, 9);
    if (on) rect(37, y + 3, 3, 3, WHITE, 31, 24, -4078);
    SMALL(48, y, label, enabled ? WHITE : GREY);
}

static void slider(int y, const char *label, const char *value, int v, int max, int focus, bool enabled)
{
    if (focus) highlight_row(32, y, 192, enabled);
    SMALL(34, y, label, enabled ? WHITE : GREY);
    if (value) SMALL(160, y, value, enabled ? WHITE : GREY);
    rect(34, y + 15, 188, 1, enabled ? LINE : GREY, 31, 24, -4075);
    for (int i = 0; i <= max; i++) rect(36 + i * 182 / max, y + 18, 1, 2, GREY, 31, 24, -4075);
    rect(34 + v * 182 / max, y + 11, 4, 8, enabled ? WHITE : GREY, 31, 24, -4078);
}

static const char *const tabNames[5] = {"Controls", "Joystick", "Audio", "Video", "Portals"};
static const int tabRows[5] = {1, 5, 3, 5, 3};

static void draw_options(void)
{
    rect(20, 20, 216, 156, RGB15(3, 3, 4), 21, 20, -4060);
    int x = 24;
    for (int i = 0; i < 5; i++) {
        int w = text_width(tabNames[i], fontSmall) + 8, up = i == tab ? 2 : 0;
        frame(x, 24 - up, w, 14 + up);
        SMALL(x + 4, 26 - up, tabNames[i], i == tab ? WHITE : GREY);
        x += w + 1;
    }
    frame(24, 37, 208, 134);
    if (tab == 0) {
        static const char *const rows[][2] = {
            {"MOVEMENT", 0}, {"Move", "D-pad"}, {"Look", "Stylus / ABXY"}, {"Jump", "SELECT, 2x tap"},
            {"COMBAT", 0}, {"Fire blue portal", "L"}, {"Fire orange portal", "R"}, {"Use item", "SELECT (aim at it)"}};
        int y = 42;
        for (int i = 0; i < 8; i++, y += 13) {
            if (!rows[i][1]) { SMALL(32, y, rows[i][0], LINE); rect(32, y + 11, 192, 1, LINE, 31, 24, -4075); continue; }
            SMALL(34, y, rows[i][0], WHITE);
            SMALL(220 - text_width(rows[i][1], fontSmall), y, rows[i][1], WHITE);
        }
        highlight(150, 154, 74); frame(150, 153, 74, 12); SMALL(160, 154, "Use Defaults", WHITE);
    } else if (tab == 1) {
        checkbox(43, "Inverted", opt.invert, sel == 0, true);
        checkbox(57, "Tank controls", opt.tank, sel == 1, true);
        slider(73, "Sensitivity", 0, opt.sens, 8, sel == 2, true);
        slider(100, "Acceleration", 0, opt.accel, 8, sel == 3, true);
        slider(127, "Deadzone (stylus)", 0, opt.dead, 8, sel == 4, true);
    } else if (tab == 2) {
        slider(45, "Game volume", 0, 8, 8, sel == 0, false);
        slider(73, "Music volume", 0, 4, 8, sel == 1, false);
        slider(101, "Audio language", "English", 0, 4, sel == 2, false);
        SMALL(34, 148, "This build has no sound yet.", GREY);
    } else if (tab == 3) {
        checkbox(43, "Antialiasing", opt.smooth, sel == 0, true);
        checkbox(57, "Show FPS", opt.showfps, sel == 1, true);
        SMALL(34, 73, "Captioning", GREY);
        checkbox(87, "Subtitles (dialog only)", 0, sel == 2, false);
        checkbox(101, "Closed Captions", 0, sel == 3, false);
        slider(117, "Text language", "English", 0, 16, sel == 4, false);
        SMALL(34, 148, "Grey settings are not ported yet.", GREY);
    } else {
        checkbox(43, "Moving portals", 0, sel == 0, false);
        checkbox(57, "Portal funnel", opt.funnel, sel == 1, true);
        slider(75, "Portal render depth", opt.depth ? "1" : "0", opt.depth, 1, sel == 2, true);
    }
}

static void draw_menu(int level)
{
    // UI is drawn with identity matrices over the finished 3D scene
    static const m4x4 I = {{4096,0,0,0, 0,4096,0,0, 0,0,4096,0, 0,0,0,4096}};
    glMatrixMode(GL_PROJECTION); glLoadMatrix4x4(&I);
    glMatrixMode(GL_MODELVIEW); glLoadMatrix4x4(&I);
    if (state == S_OPTIONS) { draw_options(); return; }
    static const char *const title[] = {"NEW GAME", "LOAD GAME", "OPTIONS"};
    static const char *const pause[] = {"RESUME", "RESTART CHAMBER", "LOAD GAME", "OPTIONS", "QUIT TO MENU"};
    if (state == S_LOAD) {
        rect(60, 14, 136, 166, RGB15(3, 3, 4), 21, 20, -4060);
        frame(60, 14, 136, 166);
        SMALL(96, 19, "LOAD GAME", WHITE);
        for (int i = 0; i < NUM_LEVELS; i++) {
            char s[] = "Test chamber 00";
            s[14] = '0' + i;
            if (i == sel) highlight(68, 35 + i * 14, 120);
            SMALL(90, 35 + i * 14, s, WHITE);
        }
        return;
    }
    if (state == S_TITLE) rect(0, 0, 150, 192, RGB15(2, 2, 3), 11, 23, -4060);
    const char *const *items = state == S_TITLE ? title : pause;
    int n = state == S_TITLE ? 3 : 5, y = state == S_TITLE ? 102 : 70;
    if (state == S_PAUSE) {
        rect(0, 0, 256, 192, RGB15(2, 2, 3), 14, 20, -4060);
        char s[] = "Test chamber 00";
        s[14] = '0' + level;
        SMALL(22, 50, s, LINE);
    }
    text(20, state == S_TITLE ? 56 : 18, state == S_TITLE ? "PORTAL64 DS" : "PAUSED", fontBig, 26, WHITE);
    for (int i = 0; i < n; i++, y += 14) {
        if (i == sel) highlight(20, y, 108);
        SMALL(24, y, items[i], WHITE);
    }
}
