// dye: a dyer's workshop. People come in and ask for cloth of a colour,
// in words. You spoon natural dyes into the vat and hold the cloth in it:
// the longer it stays, the nearer it gets to the vat's colour. Dip it in
// yellow, then in blue, and it comes out green, as real cloth does.
//
// The colour is light that the dyes take away: each spoon absorbs some red,
// some green, some blue (Beer-Lambert), so mixing works like real dyes.

#define _POSIX_C_SOURCE 200809L
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "raylib.h"
#include "sound.h"

// ---------------------------------------------------------------- colour

typedef struct { float r, g, b; } A3;          // absorbance: how much of each light is taken
static A3 add(A3 a, A3 b) { return (A3){a.r + b.r, a.g + b.g, a.b + b.b}; }
static A3 scale(A3 a, float k) { return (A3){a.r * k, a.g * k, a.b * k}; }

static float to_srgb(float c) { return c <= 0.0031308f ? 12.92f * c : 1.055f * powf(c, 1 / 2.4f) - 0.055f; }
static Color shade(A3 a) {                      // what white cloth looks like with it
    float r = expf(-a.r), g = expf(-a.g), b = expf(-a.b);
    return (Color){(unsigned char)(to_srgb(r) * 255), (unsigned char)(to_srgb(g) * 255), (unsigned char)(to_srgb(b) * 255), 255};
}

typedef struct { float L, a, b; } Lab;
static float lab_f(float t) { return t > 0.008856f ? cbrtf(t) : 7.787f * t + 16 / 116.0f; }
static Lab lab(A3 a) {
    float r = expf(-a.r), g = expf(-a.g), b = expf(-a.b);
    float X = (0.4124f * r + 0.3576f * g + 0.1805f * b) / 0.9505f;
    float Y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    float Z = (0.0193f * r + 0.1192f * g + 0.9505f * b) / 1.089f;
    float fx = lab_f(X), fy = lab_f(Y), fz = lab_f(Z);
    return (Lab){116 * fy - 16, 500 * (fx - fy), 200 * (fy - fz)};
}
static float delta_e(A3 x, A3 y) {
    Lab p = lab(x), q = lab(y);
    return sqrtf((p.L - q.L) * (p.L - q.L) + (p.a - q.a) * (p.a - q.a) + (p.b - q.b) * (p.b - q.b));
}

// ---------------------------------------------------------------- the dyes

typedef struct { const char *name, *what; A3 spoon; int price; } Dye;
static const Dye dyes[] = {
    {"weld",    "yellow",          {0.03f, 0.10f, 0.95f}, 1},
    {"madder",  "red",             {0.06f, 0.85f, 0.65f}, 2},
    {"indigo",  "blue",            {0.95f, 0.45f, 0.10f}, 3},
    {"logwood", "purple",          {0.45f, 0.95f, 0.30f}, 2},
    {"walnut",  "brown",           {0.28f, 0.45f, 0.70f}, 1},
    {"iron",    "darkens", {0.30f, 0.30f, 0.28f}, 1},
};
#define NDYES ((int)(sizeof dyes / sizeof *dyes))

#define TAU 2.5f       // seconds for the cloth to get most of the way to the vat

// ---------------------------------------------------------------- words for a colour

static void describe(A3 a, char *out, size_t n) {
    Lab c = lab(a);
    float C = sqrtf(c.a * c.a + c.b * c.b), h = atan2f(c.b, c.a) * 180 / PI;
    if (h < 0) h += 360;
    const char *hue;
    if (C < 10) hue = c.L > 70 ? "grey" : c.L > 40 ? "grey" : "charcoal";
    else if (h < 20 || h >= 345) hue = c.L > 65 ? "pink" : "crimson";
    else if (h < 50) hue = c.L < 50 ? "rust" : "red";
    else if (h < 72) hue = c.L < 55 ? "brown" : "orange";
    else if (h < 84) hue = c.L < 55 ? "ochre" : "amber";
    else if (h < 105) hue = c.L < 62 ? "ochre" : "yellow";
    else if (h < 160) hue = c.L < 45 ? "olive" : "green";
    else if (h < 220) hue = "teal";
    else if (h < 285) hue = "blue";
    else hue = c.L > 60 ? "lilac" : "violet";
    if (h >= 65 && h < 110) c.L -= 10;           // yellows look lighter than they are
    const char *light = c.L > 78 ? "pale " : c.L > 64 ? "light " : c.L < 35 ? "very dark " : c.L < 48 ? "deep " : "";
    const char *sat = C >= 10 && C < 22 ? "muted " : "";
    snprintf(out, n, "%s%s%s", light, sat, hue);
}

static const char *who[] = {"a tailor", "the miller's wife", "an old sailor", "the abbey", "a young knight",
                            "a travelling player", "the baker", "a bride's mother", "the harbourmaster", "a painter"};
static const char *cloth[] = {"wool", "linen", "silk", "felt"};
static const char *what_for[] = {"a winter coat", "a wedding shawl", "new sails", "an altar cloth", "a banner",
                                 "a costume", "an apron", "ribbons", "a cloak", "curtains"};

// ---------------------------------------------------------------- state

static A3 vat, fab, fab_start, target;
static int spoons[NDYES];
static int dipping, coins = 20, served, earned;
static float dip_t;
static double gclock;
static char order_text[200], target_words[64];
static int pay;
static char msg[160];
static double msg_t = -100;
static float best_match;         // shown after a delivery
static int delivered;            // the order is done, waiting for the next person
static double delivered_t;

static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_t = gclock;
}

static float frand(void) { return rand() / (float)RAND_MAX; }

static void new_order(void) {
    // make a colour by actually dyeing: then it can be made
    for (int tries = 0; tries < 500; tries++) {
        A3 f = {0, 0, 0};
        int steps = 1 + rand() % 2;
        for (int s = 0; s < steps; s++) {
            A3 v = {0, 0, 0};
            int kinds = 1 + (rand() % 3 == 0);
            for (int k = 0; k < kinds; k++) {
                int d = rand() % (NDYES - 1);
                v = add(v, scale(dyes[d].spoon, (float)(1 + rand() % 3)));
            }
            if (rand() % 5 == 0) v = add(v, dyes[NDYES - 1].spoon);
            float t = 1 + frand() * 6;
            f = add(f, scale(v, 1 - expf(-t / TAU)));
        }
        Lab c = lab(f);
        if (c.L > 25 && c.L < 88) { target = f; break; }
    }
    describe(target, target_words, sizeof target_words);
    snprintf(order_text, sizeof order_text, "%s wants %s %s for %s.",
             who[rand() % 10], target_words, cloth[rand() % 4], what_for[rand() % 10]);
    order_text[0] = (char)(order_text[0] - 'a' + 'A');
    pay = 14 + rand() % 10;
    fab = (A3){0, 0, 0};
    delivered = 0;
}

static float match(void) {                  // 0..1
    float e = delta_e(fab, target);
    float m = 1 - (e - 2) / 28;
    return m < 0 ? 0 : m > 1 ? 1 : m;
}

// ---------------------------------------------------------------- actions

static void add_dye(int d) {
    if (delivered) return;
    if (coins < dyes[d].price) { say("not enough coins for %s", dyes[d].name); play(S_TYPO, 1); return; }
    coins -= dyes[d].price;
    spoons[d]++;
    vat = add(vat, dyes[d].spoon);
    play(S_KEY, 0.6 + d * 0.08);
}

static void empty_vat(void) {
    vat = (A3){0, 0, 0};
    memset(spoons, 0, sizeof spoons);
    play(S_HIT, 1.4);
    say("fresh water in the vat");
}

static void new_cloth(void) {
    if (delivered) return;
    if (coins < 2) { say("a new cloth is 2 coins"); play(S_TYPO, 1); return; }
    coins -= 2;
    fab = (A3){0, 0, 0};
    say("a fresh white cloth");
    play(S_KEY, 0.9);
}

static void deliver(void) {
    if (delivered) return;
    if (fab.r + fab.g + fab.b < 0.01f) { say("the cloth is still white"); play(S_TYPO, 1); return; }
    best_match = match();
    int got = (int)(pay * best_match + 0.5f);
    if (best_match >= 0.95f) got += 5;
    coins += got;
    earned += got;
    served++;
    delivered = 1;
    delivered_t = gclock;
    const char *word = best_match >= 0.95f ? "perfect! a tip as well" : best_match >= 0.8f ? "lovely, thank you" :
                       best_match >= 0.5f ? "hm, close enough" : "that's not what I asked for";
    say("\"%s\"  +%d coins", word, got);
    play(best_match >= 0.8f ? S_CATCH : S_HIT, best_match >= 0.8f ? 1.2 : 0.9);
}

// ---------------------------------------------------------------- drawing (on a 1100 x 680 canvas)

#define CW 1100
#define CH 680
static Font font, bold;
static Vector2 mouse;              // on the canvas

static void text(const char *s, float x, float y, float size, Color c, int b) {
    DrawTextEx(b ? bold : font, s, (Vector2){x, y}, size, 0, c);
}

static const Color BG = {44, 34, 28, 255}, WOOD = {92, 64, 44, 255}, WOOD_D = {66, 46, 32, 255},
                   INK = {236, 226, 206, 255}, DIMC = {160, 145, 125, 255}, GOLDC = {240, 200, 90, 255};

static int button(Rectangle r, const char *label, Color fill, int enabled) {
    int over = CheckCollisionPointRec(mouse, r);
    Color f = fill;
    if (!enabled) f = (Color){70, 58, 48, 255};
    else if (over) f = (Color){(unsigned char)(f.r + (255 - f.r) / 6), (unsigned char)(f.g + (255 - f.g) / 6), (unsigned char)(f.b + (255 - f.b) / 6), 255};
    DrawRectangleRounded(r, 0.25f, 6, f);
    Vector2 m = MeasureTextEx(bold, label, 18, 0);
    text(label, r.x + (r.width - m.x) / 2, r.y + (r.height - m.y) / 2, 18, enabled ? (Color){30, 24, 20, 255} : DIMC, 1);
    return enabled && over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

// the vat and the cloth
#define VX 330
#define VY 350              // the water's surface
#define VW 360
static Rectangle vat_area = {VX - VW / 2, VY - 260, VW, 400};

static void draw_vat(void) {
    float down = dipping ? 1 - expf(-dip_t * 6) : 0;
    // the stick and the cloth
    float cy = VY - 210 + down * 150;
    DrawRectangle(VX - 150, (int)cy - 10, 300, 10, WOOD);
    Color fc = shade(fab);
    // a little wave on the cloth's hem
    for (int i = 0; i < 200; i++) {
        float x = VX - 100 + i;
        float h = 200 + 6 * sinf(i * 0.08f + (float)gclock * 1.5f);
        DrawRectangle((int)x, (int)cy, 1, (int)h, fc);
    }
    // the vat: liquid, then the body over the cloth's lower part
    Color lc = shade(scale(vat, 1.3f));
    DrawEllipse(VX, VY, VW / 2, 34, lc);
    if (dipping) {                                  // ripples
        float r = fmodf((float)gclock * 60, 60);
        DrawEllipseLines(VX, VY, 100 + r, 14 + r / 4, (Color){255, 255, 255, (unsigned char)(80 - r)});
    }
    DrawRectangle(VX - VW / 2, VY, VW, 130, WOOD);
    DrawEllipse(VX, VY + 130, VW / 2, 30, WOOD_D);
    for (int k = 0; k < 3; k++) DrawRectangle(VX - VW / 2, VY + 20 + k * 42, VW, 6, WOOD_D);   // hoops
    DrawEllipseLines(VX, VY, VW / 2, 34, WOOD_D);
    text(dipping ? "dipping..." : "hold space (or the mouse on the vat) to dip", VX - 175, VY + 172, 16, DIMC, 0);
}

static void draw(void) {
    ClearBackground(BG);
    char line[256];
    // top: the order
    DrawRectangleRounded((Rectangle){20, 16, CW - 40, 92}, 0.15f, 6, (Color){60, 47, 38, 255});
    text(order_text, 36, 28, 22, INK, 1);
    snprintf(line, sizeof line, "pays up to %d coins        coins: %d        served: %d", pay, coins, served);
    text(line, 36, 66, 18, DIMC, 0);
    snprintf(line, sizeof line, "coins: %d", coins);

    draw_vat();

    // right: the colour asked for, and yours
    float rx = 640;
    text("asked for", rx, 140, 18, DIMC, 0);
    DrawRectangleRounded((Rectangle){rx, 164, 200, 150}, 0.08f, 6, shade(target));
    text(target_words, rx, 320, 18, INK, 1);
    text("your cloth", rx + 230, 140, 18, DIMC, 0);
    DrawRectangleRounded((Rectangle){rx + 230, 164, 200, 150}, 0.08f, 6, shade(fab));
    char mine[64];
    describe(fab, mine, sizeof mine);
    text(fab.r + fab.g + fab.b < 0.01f ? "white" : mine, rx + 230, 320, 18, INK, 1);
    if (delivered) {
        snprintf(line, sizeof line, "match %d%%", (int)(best_match * 100 + 0.5f));
        text(line, rx, 352, 26, best_match >= 0.8f ? GOLDC : INK, 1);
    }

    // the vat's recipe
    int y = 400;
    text("in the vat:", rx, y, 18, DIMC, 0);
    int x = (int)rx + 110, any = 0;
    for (int d = 0; d < NDYES; d++)
        if (spoons[d]) {
            snprintf(line, sizeof line, "%s x%d", dyes[d].name, spoons[d]);
            text(line, (float)x, (float)y, 18, INK, 0);
            x += (int)MeasureTextEx(font, line, 18, 0).x + 16;
            any = 1;
        }
    if (!any) text("clear water", (float)x, (float)y, 18, INK, 0);

    // buttons on the right
    if (button((Rectangle){rx, 440, 140, 40}, "empty vat", (Color){170, 150, 120, 255}, 1)) empty_vat();
    if (button((Rectangle){rx + 150, 440, 140, 40}, "new cloth 2c", (Color){210, 200, 180, 255}, !delivered && coins >= 2)) new_cloth();
    if (!delivered) { if (button((Rectangle){rx + 300, 440, 140, 40}, "deliver", GOLDC, 1)) deliver(); }
    else if (button((Rectangle){rx + 300, 440, 140, 40}, "next", GOLDC, 1)) new_order();

    // bottom: the dye jars
    text("dyes (click to add a spoon):", 36, 556, 18, DIMC, 0);
    for (int d = 0; d < NDYES; d++) {
        float jx = 36 + d * 175, jy = 584;
        Rectangle r = {jx, jy, 160, 76};
        int over = CheckCollisionPointRec(mouse, r);
        DrawRectangleRounded(r, 0.2f, 6, over ? (Color){84, 66, 54, 255} : (Color){66, 52, 42, 255});
        DrawCircle((int)jx + 34, (int)jy + 38, 24, shade(scale(dyes[d].spoon, 1.6f)));
        DrawCircleLines((int)jx + 34, (int)jy + 38, 24, WOOD_D);
        text(dyes[d].name, jx + 68, jy + 12, 19, INK, 1);
        snprintf(line, sizeof line, "%dc  %s", dyes[d].price, dyes[d].what);
        text(line, jx + 68, jy + 40, 14, DIMC, 0);
        if (over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) add_dye(d);
    }

    if (msg[0] && gclock - msg_t < 4) {
        Vector2 m = MeasureTextEx(bold, msg, 20, 0);
        text(msg, CW - m.x - 30, 515, 20, GOLDC, 1);
    }
}

// ---------------------------------------------------------------- save

static char save_path[PATH_MAX];

static void save_init(void) {
    const char *env = getenv("DYE_SAVE");
    if (env) { snprintf(save_path, sizeof save_path, "%s", env); return; }
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    char dir[PATH_MAX - 16];
    if (xdg && *xdg) snprintf(dir, sizeof dir, "%s/dye", xdg);
    else snprintf(dir, sizeof dir, "%s/.local/share/dye", home ? home : ".");
    char parent[PATH_MAX];
    snprintf(parent, sizeof parent, "%s", dir);
    char *slash = strrchr(parent, '/');
    if (slash) { *slash = '\0'; mkdir(parent, 0755); }
    mkdir(dir, 0755);
    snprintf(save_path, sizeof save_path, "%s/save", dir);
}

static void save(void) {
    FILE *f = fopen(save_path, "w");
    if (!f) return;
    fprintf(f, "coins %d\nserved %d\nvolume %.2f\n", coins, served, sound_volume);
    fclose(f);
}

static void load(void) {
    FILE *f = fopen(save_path, "r");
    if (!f) return;
    char line[128];
    int n;
    double v;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "coins %d", &n) == 1) coins = n;
        else if (sscanf(line, "served %d", &n) == 1) served = n;
        else if (sscanf(line, "volume %lf", &v) == 1) sound_volume = v;
    }
    fclose(f);
    if (coins < 10) coins = 10;            // never stuck without dye money
}

static Font load_font(const char *name, int px) {
    char path[PATH_MAX];
    const char *dirs[] = {GetApplicationDirectory(), "./", NULL};
    for (int i = 0; dirs[i]; i++) {
        snprintf(path, sizeof path, "%sassets/%s", dirs[i], name);
        if (FileExists(path)) {
            Font f = LoadFontEx(path, px, NULL, 0);
            SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
            return f;
        }
    }
    return GetFontDefault();
}

int main(int argc, char **argv) {
    srand((unsigned)time(NULL) ^ (unsigned)getpid());
    save_init();
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--reset")) {
            if (remove(save_path) == 0) printf("progress reset: %s removed\n", save_path);
            else printf("nothing to reset: %s doesn't exist\n", save_path);
            return 0;
        }
        printf("usage: %s [--reset]\n", argv[0]);
        return 0;
    }
    load();
    SetTraceLogLevel(LOG_ERROR);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
    InitWindow(CW, CH, "dye");
    SetExitKey(KEY_NULL);
    SetTargetFPS(60);
    font = load_font("DejaVuSansMono.ttf", 48);
    bold = load_font("DejaVuSansMono-Bold.ttf", 48);
    sound_open();
    RenderTexture2D canvas = LoadRenderTexture(CW, CH);
    SetTextureFilter(canvas.texture, TEXTURE_FILTER_BILINEAR);
    new_order();
    while (!WindowShouldClose()) {
        float dt = GetFrameTime();
        if (dt > 0.1f) dt = 0.1f;
        gclock += dt;
        // the canvas, scaled to fit the window
        float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
        float k = fminf(sw / CW, sh / CH), ox = (sw - CW * k) / 2, oy = (sh - CH * k) / 2;
        Vector2 m = GetMousePosition();
        mouse = (Vector2){(m.x - ox) / k, (m.y - oy) / k};

        if (IsKeyPressed(KEY_ESCAPE)) break;
        int want_dip = !delivered && (IsKeyDown(KEY_SPACE) ||
                       (IsMouseButtonDown(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mouse, vat_area)));
        if (want_dip && !dipping) { dipping = 1; dip_t = 0; fab_start = fab; play(S_HIT, 1.6); }
        if (!want_dip && dipping) dipping = 0;
        if (dipping) {
            dip_t += dt;
            fab = add(fab_start, scale(vat, 1 - expf(-dip_t / TAU)));
        }
        if (IsKeyPressed(KEY_ENTER)) { if (delivered) new_order(); else deliver(); }

        BeginTextureMode(canvas);
        draw();
        EndTextureMode();
        BeginDrawing();
        ClearBackground(BLACK);
        DrawTexturePro(canvas.texture, (Rectangle){0, 0, CW, -CH}, (Rectangle){ox, oy, CW * k, CH * k}, (Vector2){0, 0}, 0, WHITE);
        EndDrawing();
    }
    save();
    sound_close();
    CloseWindow();
    return 0;
}
