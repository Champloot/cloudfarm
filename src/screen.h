// screen.h: a grid of character cells, like a terminal, painted with raylib.
//
// Each cell is a glyph of a monospace font (DejaVu Sans Mono) on a coloured
// background; block characters are painted as rectangles so they join up.
// A cell can be drawn a fraction of a column to the right (dx) for smooth
// motion; what it covered is painted first, so nothing leaves a gap.
// Included once into the game, which provides key(), say() and quit.

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include "raylib.h"

typedef unsigned attr_t;
#define COLOR_PAIR(n) ((attr_t)(n) & 0xffu)
#define A_BOLD      0x100u
#define A_DIM       0x200u
#define A_REVERSE   0x400u
#define A_UNDERLINE 0x800u
#define MAXCOLS 400
#define MAXROWS 160

typedef struct { int ch; attr_t a; float dx; int under_ch; attr_t under; } Cell;
static Cell grid[MAXROWS][MAXCOLS];
static int W = 100, H = 30;
static int cursor_x = -1, cursor_y = -1;
static float draw_dx;                  // what cell() gives the cells it writes
static struct { Color fg, bg; int has_bg; } pal[64];
static Font font, font_bold;
static float cell_w, cell_h;
static int font_px = 20;
static const Color SCREEN_BG = {16, 18, 20, 255}, TEXT_FG = {214, 214, 206, 255};
static void set_pair(int n, Color fg, Color bg, int has_bg) { pal[n].fg = fg; pal[n].bg = bg; pal[n].has_bg = has_bg; }

// what the game provides
static void key(int ch);
static void say(const char *fmt, ...);
static int quit;

// colours: text on the screen (C_), and boxes, text on a colour (B_)
enum { C_TEXT, C_DIM, C_TYPED, C_TYPO, C_DANGER, C_GOLD, C_MANA, C_TRACK,
       B_ORANGE, B_GREY, B_GREEN, B_BLUE, B_PURPLE, B_HOME, B_HIT, B_PAINT };
#define DIM (COLOR_PAIR(C_DIM) | A_DIM)

// ---- drawing into the grid

static void clear_screen(void) { memset(grid, 0, sizeof grid); cursor_x = cursor_y = -1; }

static void cell(int y, int x, int ch, attr_t a) {
    if (y < 0 || y >= H || x < 0 || x >= W) return;
    Cell *g = &grid[y][x];
    if (draw_dx != 0 && g->dx == 0) { g->under_ch = g->ch; g->under = g->a; }
    g->ch = ch;
    g->a = a;
    g->dx = draw_dx;
}
static void put(int y, int x, const char *s, attr_t a) {      // ASCII
    for (; *s; s++, x++) cell(y, x, (unsigned char)*s, a);
}
static void putu(int y, int x, const char *s, attr_t a) {     // UTF-8
    while (*s) {
        int n = 0, cp = GetCodepointNext(s, &n);
        cell(y, x++, cp, a);
        s += n > 0 ? n : 1;
    }
}
static inline void hline(int y, int x, int n, const char *ch, attr_t a) { for (int i = 0; i < n; i++) putu(y, x + i, ch, a); }
static inline void fill_box(int y, int x, int w, int h, int pair, const char *label) {
    attr_t a = COLOR_PAIR(pair);
    for (int r = 0; r < h; r++)
        for (int c = 0; c < w; c++) cell(y + r, x + c, ' ', a);
    if (label) {
        int lx = x + (w - (int)strlen(label)) / 2;
        put(y, lx < x ? x : lx, label, a | A_BOLD);
    }
}

// ---- the window

static Font load_font(const char *name, int px) {     // assets/ next to the binary, or here
    static int cps[256];
    int n = 0;
    for (int c = 32; c < 127; c++) cps[n++] = c;
    static const int extra[] = {0xB7, 0xD7, 0x2190, 0x2192, 0x2500, 0x2502, 0x25A0, 0x2605, 0x2665, 0x2022, 0x25CF};
    for (size_t i = 0; i < sizeof extra / sizeof *extra; i++) cps[n++] = extra[i];
    char path[PATH_MAX];
    const char *dirs[] = {GetApplicationDirectory(), "./", NULL};
    for (int i = 0; dirs[i]; i++) {
        snprintf(path, sizeof path, "%sassets/%s", dirs[i], name);
        if (FileExists(path)) {
            Font f = LoadFontEx(path, px * 2, cps, n);   // twice the size, scaled down: sharper
            SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
            return f;
        }
    }
    return GetFontDefault();
}

static void set_font(int px) {
    if (font.texture.id && font.texture.id != GetFontDefault().texture.id) UnloadFont(font);
    if (font_bold.texture.id && font_bold.texture.id != GetFontDefault().texture.id) UnloadFont(font_bold);
    font_px = px;
    font = load_font("DejaVuSansMono.ttf", font_px);
    font_bold = load_font("DejaVuSansMono-Bold.ttf", font_px);
    Vector2 m = MeasureTextEx(font, "M", font_px, 0);
    cell_w = m.x > 1 ? m.x : font_px * 0.6f;
    cell_h = font_px * 1.2f;
}

// 100 x 30 cells if the screen has room, at least 90 x 27
static int (*fit_override)(void);                  // a game with its own window shape
static int fit_window(void) {
    if (fit_override) return fit_override();
    int mon = GetCurrentMonitor(), mw = GetMonitorWidth(mon), mh = GetMonitorHeight(mon) - 80;
    if (mw <= 0 || mh <= 0) { mw = 100000; mh = 100000; }
    if (90 * cell_w > mw || 27 * cell_h > mh) return 0;
    SetWindowMinSize((int)(90 * cell_w), (int)(27 * cell_h));
    int ww = (int)(100 * cell_w), wh = (int)(30 * cell_h);
    if (ww > mw) ww = mw;
    if (wh > mh) wh = mh;
    SetWindowSize(ww, wh);
    return 1;
}

static void zoom(int d) {                          // ctrl + / ctrl -
    int old = font_px, px = font_px + d;
    if (px < 14 || px > 40) return;
    set_font(px);
    if (!fit_window()) { set_font(old); fit_window(); say("the text can't get bigger on this screen"); return; }
    say("text size %d  (ctrl + / ctrl -)", font_px);
}

static void screen_size(void) {
    W = (int)(GetScreenWidth() / cell_w);
    H = (int)(GetScreenHeight() / cell_h);
    if (W > MAXCOLS) W = MAXCOLS;
    if (H > MAXROWS) H = MAXROWS;
}

static void screen_open(const char *title) {
    SetTraceLogLevel(LOG_ERROR);                    // Wayland warns that it cannot place the window: harmless
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
    InitWindow(1100, 660, title);
    SetExitKey(KEY_NULL);                           // esc is for the game
    SetTargetFPS(60);
    if (font_px < 14) font_px = 14;
    if (font_px > 40) font_px = 40;
    set_font(font_px);
    while (!fit_window() && font_px > 14) set_font(font_px - 2);
    Color none = SCREEN_BG, ink = {20, 20, 20, 255};
    set_pair(C_TEXT, TEXT_FG, none, 0);
    set_pair(C_DIM, TEXT_FG, none, 0);
    set_pair(C_TYPED, (Color){120, 220, 110, 255}, none, 0);
    set_pair(C_TYPO, (Color){235, 80, 70, 255}, none, 0);
    set_pair(C_DANGER, (Color){235, 80, 70, 255}, none, 0);
    set_pair(C_GOLD, (Color){255, 210, 80, 255}, none, 0);
    set_pair(C_MANA, (Color){200, 120, 220, 255}, none, 0);
    set_pair(C_TRACK, (Color){90, 92, 96, 255}, none, 0);
    set_pair(B_ORANGE, ink, (Color){235, 140, 50, 255}, 1);
    set_pair(B_GREY, ink, (Color){165, 165, 160, 255}, 1);
    set_pair(B_GREEN, ink, (Color){80, 170, 90, 255}, 1);
    set_pair(B_BLUE, (Color){225, 235, 250, 255}, (Color){50, 90, 170, 255}, 1);
    set_pair(B_PURPLE, ink, (Color){170, 110, 200, 255}, 1);
    set_pair(B_HOME, ink, (Color){90, 190, 80, 255}, 1);
    set_pair(B_HIT, ink, (Color){130, 230, 110, 255}, 1);
    set_pair(B_PAINT, ink, (Color){235, 230, 215, 255}, 1);
    screen_size();
}

// keys pressed this frame, from raylib's queue: a tap shorter than a frame is not lost
static void (*any_char)(int c);                    // every character typed here, any language
static unsigned char was_pressed[512];
static int pressed(int k) { return k > 0 && k < 512 && was_pressed[k]; }

static void read_keys(void) {
    memset(was_pressed, 0, sizeof was_pressed);
    for (int k; (k = GetKeyPressed()) != 0;) if (k > 0 && k < 512) was_pressed[k] = 1;
    int ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    int c;
    while ((c = GetCharPressed()) != 0) {
        if (any_char) any_char(c);
        if (c >= 32 && c < 127 && !ctrl) key(c);
    }
    if (pressed(KEY_ESCAPE)) key(27);
    if (pressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) key(127);
    if (pressed(KEY_ENTER) || pressed(KEY_KP_ENTER)) key('\n');
    if (pressed(KEY_TAB)) key(9);
    if (ctrl && pressed(KEY_R)) key(18);
    if (ctrl && (pressed(KEY_W) || pressed(KEY_U))) key(23);
    if (ctrl && pressed(KEY_C)) quit = 1;
    if (ctrl && (pressed(KEY_EQUAL) || pressed(KEY_KP_ADD))) zoom(2);
    if (ctrl && (pressed(KEY_MINUS) || pressed(KEY_KP_SUBTRACT))) zoom(-2);
}

// ---- painting

static void paint_cell(int x, int y, int ch, attr_t at, float dx) {
    int p = (int)(at & 0xff);
    Color fg = pal[p].fg, bg = pal[p].bg;
    int has_bg = pal[p].has_bg;
    if (at & A_REVERSE) { Color t = fg; fg = has_bg ? bg : SCREEN_BG; bg = t; has_bg = 1; }
    if (at & A_DIM) fg.a = 130;
    float px = (x + dx) * cell_w, py = y * cell_h;
    float x0 = floorf(px), y0 = floorf(py), x1 = floorf(px + cell_w), y1 = floorf(py + cell_h);
    Rectangle r = {x0, y0, x1 - x0, y1 - y0};      // edge to edge: no gaps, no overlaps
    if (has_bg) DrawRectangleRec(r, bg);
    if (!ch || ch == ' ') return;
    if (ch == 0x2588) { DrawRectangleRec(r, fg); return; }
    Font *f = (at & A_BOLD) && font_bold.texture.id ? &font_bold : &font;
    DrawTextCodepoint(*f, ch, (Vector2){px, py + (cell_h - font_px) / 2}, font_px, fg);
    if (at & A_UNDERLINE) DrawRectangle((int)px, (int)(py + cell_h - 2), (int)ceilf(cell_w), 2, fg);
}

// two passes: the still cells (and what lies under moving ones), then the moving ones
static void screen_paint(void) {
    BeginDrawing();
    ClearBackground(SCREEN_BG);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            Cell *c = &grid[y][x];
            if (c->dx == 0) paint_cell(x, y, c->ch, c->a, 0);
            else paint_cell(x, y, c->under_ch, c->under, 0);
        }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (grid[y][x].dx != 0) paint_cell(x, y, grid[y][x].ch, grid[y][x].a, grid[y][x].dx);
    if (cursor_x >= 0 && fmod(GetTime(), 1.0) < 0.6)   // a blinking cursor
        DrawRectangle((int)(cursor_x * cell_w), (int)(cursor_y * cell_h + 2), 2, (int)cell_h - 4, TEXT_FG);
    EndDrawing();
}
