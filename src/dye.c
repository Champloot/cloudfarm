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
    {"weld",    "-> yellow",          {0.03f, 0.10f, 0.95f}, 1},
    {"madder",  "-> red",             {0.06f, 0.85f, 0.65f}, 2},
    {"indigo",  "-> blue",            {0.95f, 0.45f, 0.10f}, 3},
    {"logwood", "-> purple",          {0.45f, 0.95f, 0.30f}, 2},
    {"walnut",  "-> brown",           {0.28f, 0.45f, 0.70f}, 1},
    {"iron",    "darker, greyer", {0.30f, 0.30f, 0.28f}, 1},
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

#define MAXSTEPS 12
#define MAXNOTES 64
#define MAXTRAIL 2000
typedef struct { unsigned char sp[NDYES]; float dur; int lye; } Step;   // one dip, or lye
typedef struct { A3 col; char desc[40]; char recipe[200]; int match; Step st[MAXSTEPS]; int nst; } Note;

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
static float quality = 1;        // lye wears the cloth: it pays less
static char steps[MAXSTEPS][64]; // what was done to this cloth
static int nsteps;
static Step st[MAXSTEPS];        // the same, to do again
static int hover_dye = -1;
static Note notes[MAXNOTES];     // the notebook: newest first
static int nnotes, show_notes, notes_scroll;
static Lab trail[MAXTRAIL];      // where this cloth has been on the colour map
static int ntrail;
static double trail_t;

static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_t = gclock;
}

static float frand(void) { return rand() / (float)RAND_MAX; }

static void fresh_cloth(void) {
    fab = (A3){0, 0, 0};
    quality = 1;
    nsteps = 0;
    ntrail = 0;
    trail[ntrail++] = lab(fab);
}

static void new_order(void) {
    // make a colour by actually dyeing: then it can be made
    for (int tries = 0; tries < 500; tries++) {
        A3 f = {0, 0, 0};
        int nst = 1 + rand() % 2;
        for (int s = 0; s < nst; s++) {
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
    fresh_cloth();
    delivered = 0;
}

static float match_of(A3 f) {               // 0..1
    float e = delta_e(f, target);
    float m = 1 - (e - 2) / 28;
    return m < 0 ? 0 : m > 1 ? 1 : m;
}
static float match(void) { return match_of(fab); }

static void vat_recipe(char *out, size_t n) {
    out[0] = 0;
    for (int d = 0; d < NDYES; d++)
        if (spoons[d]) {
            size_t l = strlen(out);
            snprintf(out + l, n - l, "%s%s %d", l ? " + " : "", dyes[d].name, spoons[d]);
        }
    if (!out[0]) snprintf(out, n, "water");
}

static void add_step(const char *fmt, ...) {
    if (nsteps >= MAXSTEPS) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(steps[nsteps++], sizeof steps[0], fmt, ap);
    va_end(ap);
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
    fresh_cloth();
    say("a fresh white cloth");
    play(S_KEY, 0.9);
}

static void lye(void) {                     // takes some colour out, and wears the cloth
    if (delivered) return;
    if (fab.r + fab.g + fab.b < 0.01f) { say("the cloth is white already"); return; }
    if (quality <= 0.41f) { say("the cloth is too worn for more lye"); play(S_TYPO, 1); return; }
    if (coins < 1) { say("lye is 1 coin"); play(S_TYPO, 1); return; }
    coins -= 1;
    fab = scale(fab, 0.65f);
    quality -= 0.15f;
    if (nsteps < MAXSTEPS) st[nsteps] = (Step){{0}, 0, 1};
    add_step("lye");
    if (ntrail < MAXTRAIL) trail[ntrail++] = lab(fab);
    say("lye: lighter, but the cloth is worn (pays %d%%)", (int)(quality * 100 + 0.5f));
    play(S_HIT, 1.2);
}

static void end_dip(void) {
    if (dip_t < 0.15f) return;
    char r[160];
    vat_recipe(r, sizeof r);
    if (nsteps < MAXSTEPS) {
        st[nsteps] = (Step){{0}, dip_t, 0};
        for (int d = 0; d < NDYES; d++) st[nsteps].sp[d] = (unsigned char)spoons[d];
    }
    add_step("%s, %.1fs", r, dip_t);
}

static void record_note(int match_pct) {
    char rec[200];
    rec[0] = 0;
    for (int i = 0; i < nsteps; i++) {
        if (i) strncat(rec, "; then ", sizeof rec - strlen(rec) - 1);
        strncat(rec, steps[i], sizeof rec - strlen(rec) - 1);
    }
    for (int i = 0; i < nnotes; i++)                  // the same recipe again: move it up
        if (!strcmp(notes[i].recipe, rec)) {
            memmove(notes + i, notes + i + 1, sizeof *notes * (size_t)(nnotes - i - 1));
            nnotes--;
            break;
        }
    memmove(notes + 1, notes, sizeof *notes * (MAXNOTES - 1));
    if (nnotes < MAXNOTES) nnotes++;
    Note *n = &notes[0];
    memset(n, 0, sizeof *n);
    n->col = fab;
    describe(fab, n->desc, sizeof n->desc);
    n->match = match_pct;
    snprintf(n->recipe, sizeof n->recipe, "%s", rec);
    n->nst = nsteps;
    memcpy(n->st, st, sizeof st);
}

static void write_down(void) {
    if (fab.r + fab.g + fab.b < 0.01f) { say("nothing to write down: the cloth is white"); return; }
    if (!nsteps) { say("this one came from the notebook already"); return; }
    record_note(-1);
    say("written down in the notebook");
    play(S_KEY, 1.2);
}

static int recipe_cost(const Note *n) {         // a cloth, and the spoons each dip needed
    int c = 2;
    unsigned char prev[NDYES] = {0};
    for (int i = 0; i < n->nst; i++) {
        const Step *s = &n->st[i];
        if (s->lye) { c += 1; continue; }
        int more = 1;                               // the same vat with spoons added, or a fresh one?
        for (int d = 0; d < NDYES; d++) if (s->sp[d] < prev[d]) more = 0;
        for (int d = 0; d < NDYES; d++) c += (more ? s->sp[d] - prev[d] : s->sp[d]) * dyes[d].price;
        memcpy(prev, s->sp, sizeof prev);
    }
    return c;
}

static void make_again(int i) {
    Note n = notes[i];
    if (delivered) { say("take the next customer first"); play(S_TYPO, 1); return; }
    if (!n.nst) { say("this old note has no steps to follow"); play(S_TYPO, 1); return; }
    int c = recipe_cost(&n);
    if (coins < c) { say("that takes %d coins", c); play(S_TYPO, 1); return; }
    coins -= c;
    fresh_cloth();
    for (int k = 0; k < n.nst; k++) {
        const Step *s = &n.st[k];
        if (s->lye) { fab = scale(fab, 0.65f); quality -= 0.15f; }
        else {
            A3 v = {0, 0, 0};
            for (int d = 0; d < NDYES; d++) v = add(v, scale(dyes[d].spoon, s->sp[d]));
            fab = add(fab, scale(v, 1 - expf(-s->dur / TAU)));
        }
        trail[ntrail++] = lab(fab);
    }
    vat = (A3){0, 0, 0};
    memset(spoons, 0, sizeof spoons);
    nsteps = 0;                                     // a made-again cloth isn't written down twice
    show_notes = 0;
    say("made again from the notebook: %s, %d coins", n.desc, c);
    play(S_CATCH, 1.0);
}

static void deliver(void) {
    if (delivered) return;
    if (fab.r + fab.g + fab.b < 0.01f) { say("the cloth is still white"); play(S_TYPO, 1); return; }
    best_match = match();
    int got = (int)(pay * best_match * quality + 0.5f);
    if (best_match >= 0.95f && quality > 0.99f) got += 5;
    coins += got;
    earned += got;
    served++;
    delivered = 1;
    if (nsteps) record_note((int)(best_match * 100 + 0.5f));   // into the notebook
    const char *word = best_match >= 0.95f ? "perfect!" : best_match >= 0.8f ? "lovely, thank you" :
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
    int over = CheckCollisionPointRec(mouse, r) && !show_notes;
    Color f = fill;
    if (!enabled) f = (Color){70, 58, 48, 255};
    else if (over) f = (Color){(unsigned char)(f.r + (255 - f.r) / 6), (unsigned char)(f.g + (255 - f.g) / 6), (unsigned char)(f.b + (255 - f.b) / 6), 255};
    DrawRectangleRounded(r, 0.25f, 6, f);
    Vector2 m = MeasureTextEx(bold, label, 17, 0);
    text(label, r.x + (r.width - m.x) / 2, r.y + (r.height - m.y) / 2, 17, enabled ? (Color){30, 24, 20, 255} : DIMC, 1);
    return enabled && over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

// the vat and the cloth
#define VX 300
#define VY 350              // the water's surface
#define VW 340
static Rectangle vat_area = {VX - VW / 2, VY - 240, VW, 380};

static void draw_vat(void) {
    float down = dipping ? 1 - expf(-dip_t * 6) : 0;
    float cy = VY - 210 + down * 150;
    DrawRectangle(VX - 140, (int)cy - 10, 280, 10, WOOD);
    Color fc = shade(fab);
    for (int i = 0; i < 190; i++) {
        float h = 200 + 6 * sinf(i * 0.08f + (float)gclock * 1.5f);
        DrawRectangle(VX - 95 + i, (int)cy, 1, (int)h, fc);
    }
    Color lc = shade(scale(vat, 1.3f));
    DrawEllipse(VX, VY, VW / 2, 32, lc);
    if (dipping) {
        float r = fmodf((float)gclock * 60, 60);
        DrawEllipseLines(VX, VY, 100 + r, 14 + r / 4, (Color){255, 255, 255, (unsigned char)(80 - r)});
    }
    DrawRectangle(VX - VW / 2, VY, VW, 130, WOOD);
    DrawEllipse(VX, VY + 130, VW / 2, 30, WOOD_D);
    for (int k = 0; k < 3; k++) DrawRectangle(VX - VW / 2, VY + 20 + k * 42, VW, 6, WOOD_D);
    DrawEllipseLines(VX, VY, VW / 2, 32, WOOD_D);
    text(dipping ? "dipping..." : "hold space or the mouse on the vat to dip", VX - 170, VY + 172, 15, DIMC, 0);
}

// the colour map: round it the hue, out from the middle how strong; lightness on a bar beside it
#define MX 715
#define MY 400
#define MR 105
#define CMAX 80.0f
#define BX 840
#define BTOP 295
#define BH 210
static Texture2D wheel;

static void lab_to_rgb(float L, float a, float b, float *r, float *g, float *bl) {
    float fy = (L + 16) / 116, fx = fy + a / 500, fz = fy - b / 200;
    #define FINV(t) ((t) * (t) * (t) > 0.008856f ? (t) * (t) * (t) : ((t) - 16 / 116.0f) / 7.787f)
    float X = 0.9505f * FINV(fx), Y = FINV(fy), Z = 1.089f * FINV(fz);
    *r = 3.2406f * X - 1.5372f * Y - 0.4986f * Z;
    *g = -0.9689f * X + 1.8758f * Y + 0.0415f * Z;
    *bl = 0.0557f * X - 0.2040f * Y + 1.0570f * Z;
}

static void make_wheel(void) {
    Image im = GenImageColor(2 * MR, 2 * MR, BLANK);
    for (int y = 0; y < 2 * MR; y++)
        for (int x = 0; x < 2 * MR; x++) {
            float dx = (x - MR + 0.5f) / MR, dy = (MR - y - 0.5f) / MR, d = sqrtf(dx * dx + dy * dy);
            if (d > 1) continue;
            float r, g, b;
            lab_to_rgb(68, dx * CMAX, dy * CMAX, &r, &g, &b);
            r = fminf(fmaxf(r, 0), 1); g = fminf(fmaxf(g, 0), 1); b = fminf(fmaxf(b, 0), 1);
            unsigned char al = (unsigned char)(d > 0.97f ? (1 - d) / 0.03f * 255 : 255);
            ImageDrawPixel(&im, x, y, (Color){(unsigned char)(to_srgb(r) * 255), (unsigned char)(to_srgb(g) * 255), (unsigned char)(to_srgb(b) * 255), al});
        }
    wheel = LoadTextureFromImage(im);
    UnloadImage(im);
}

static Vector2 on_map(Lab c) {
    float x = c.a / CMAX, y = c.b / CMAX, d = sqrtf(x * x + y * y);
    if (d > 1) { x /= d; y /= d; }
    return (Vector2){MX + x * MR, MY - y * MR};
}
static float on_bar(float L) { return BTOP + (100 - L) / 100 * BH; }

static void draw_map(void) {
    DrawTexture(wheel, MX - MR, MY - MR, (Color){255, 255, 255, 150});
    DrawCircleLines(MX, MY, MR, WOOD_D);
    DrawCircleLines(MX, MY, MR / 2, (Color){255, 255, 255, 30});
    text("colour map", MX - MR, BTOP - 22, 15, DIMC, 0);
    // lightness bar
    for (int i = 0; i < BH; i++) {
        float L = 100 - i * 100.0f / BH;
        float r, g, b;
        lab_to_rgb(L, 0, 0, &r, &g, &b);
        unsigned char v = (unsigned char)(to_srgb(fminf(fmaxf(g, 0), 1)) * 255);
        DrawRectangle(BX, BTOP + i, 18, 1, (Color){v, v, v, 255});
    }
    DrawRectangleLines(BX, BTOP, 18, BH, WOOD_D);
    text("light", BX - 6, BTOP + BH + 4, 13, DIMC, 0);
    // where this vat would take the cloth, if held in long enough
    Lab now = lab(fab);
    if (!delivered && vat.r + vat.g + vat.b > 0.001f) {
        A3 base = dipping ? fab_start : fab;
        float t0 = dipping ? dip_t : 0;
        for (int i = 0; i <= 24; i++) {
            float t = t0 + i * 0.4f;
            A3 f = add(base, scale(vat, 1 - expf(-t / TAU)));
            Lab c = lab(f);
            Vector2 p = on_map(c);
            DrawCircleV(p, i == 24 ? 4 : 2, (Color){255, 255, 255, (unsigned char)(i == 24 ? 200 : 110)});
            if (i % 3 == 0) DrawCircle(BX + 25, (int)on_bar(c.L), 1.5f, (Color){255, 255, 255, 110});
        }
    }
    // pointing at a jar: where the vat would lead with one more spoon of it
    if (hover_dye >= 0 && !delivered) {
        A3 v = add(vat, dyes[hover_dye].spoon);
        for (int i = 1; i <= 24; i++) {
            A3 f = add(fab, scale(v, 1 - expf(-i * 0.4f / TAU)));
            Lab c = lab(f);
            DrawCircleV(on_map(c), i == 24 ? 5 : 2.5f, i == 24 ? GOLDC : (Color){240, 200, 90, 170});
            if (i % 3 == 0) DrawCircle(BX + 25, (int)on_bar(c.L), 2, (Color){240, 200, 90, 170});
        }
    }
    // the cloth's trail
    for (int i = 1; i < ntrail; i++) DrawLineEx(on_map(trail[i - 1]), on_map(trail[i]), 2, (Color){30, 24, 20, 220});
    // the order: a ring; your cloth: a dot (shapes, not only colours)
    Lab t = lab(target);
    Vector2 tp = on_map(t);
    DrawRing(tp, 9, 13, 0, 360, 24, (Color){20, 16, 12, 255});
    DrawRing(tp, 10, 12, 0, 360, 24, GOLDC);
    Vector2 yp = on_map(now);
    DrawCircleV(yp, 7, (Color){20, 16, 12, 255});
    DrawCircleV(yp, 5, INK);
    // on the bar: the order to the left, you to the right
    float ty = on_bar(t.L), yy = on_bar(now.L);
    DrawTriangle((Vector2){BX - 12, ty - 6}, (Vector2){BX - 12, ty + 6}, (Vector2){BX - 2, ty}, GOLDC);
    DrawTriangle((Vector2){BX + 30, yy - 6}, (Vector2){BX + 20, yy}, (Vector2){BX + 30, yy + 6}, INK);
}

static void draw_notes(void) {
    DrawRectangle(0, 0, CW, CH, (Color){0, 0, 0, 170});
    Rectangle p = {60, 40, CW - 120, CH - 80};
    DrawRectangleRounded(p, 0.03f, 6, (Color){236, 226, 206, 255});
    Color ink = {50, 38, 30, 255};
    text("the dyer's notebook", p.x + 24, p.y + 16, 24, ink, 1);
    text("every cloth delivered or written down, and how it was made.  n or esc to close", p.x + 24, p.y + 48, 15, (Color){120, 100, 80, 255}, 0);
    if (!nnotes) { text("nothing yet: deliver a cloth and it's written down here.", p.x + 24, p.y + 100, 18, ink, 0); return; }
    int per = 7;
    if (notes_scroll > nnotes - 1) notes_scroll = nnotes - 1;
    if (notes_scroll < 0) notes_scroll = 0;
    for (int i = notes_scroll, k = 0; i < nnotes && k < per; i++, k++) {
        float y = p.y + 84 + k * 70;
        DrawRectangleRounded((Rectangle){p.x + 24, y, 80, 56}, 0.15f, 6, shade(notes[i].col));
        char line[256];
        if (notes[i].match >= 0) snprintf(line, sizeof line, "%s   (%d%% of the order)", notes[i].desc, notes[i].match);
        else snprintf(line, sizeof line, "%s", notes[i].desc);
        text(line, p.x + 120, y + 4, 18, ink, 1);
        // the recipe, cut to fit
        char r[100];
        snprintf(r, sizeof r, "%s", notes[i].recipe);
        if (strlen(notes[i].recipe) > 95) strcpy(r + 92, "...");
        text(r, p.x + 120, y + 30, 15, (Color){90, 72, 58, 255}, 0);
        if (notes[i].nst) {                         // make it again
            Rectangle b = {p.x + p.width - 190, y + 10, 166, 36};
            int over = CheckCollisionPointRec(mouse, b), c = recipe_cost(&notes[i]), ok = coins >= c && !delivered;
            DrawRectangleRounded(b, 0.25f, 6, !ok ? (Color){200, 190, 175, 255} : over ? (Color){250, 215, 120, 255} : GOLDC);
            snprintf(line, sizeof line, "make again %dc", c);
            Vector2 ms = MeasureTextEx(bold, line, 16, 0);
            text(line, b.x + (b.width - ms.x) / 2, b.y + 9, 16, ok ? (Color){40, 30, 22, 255} : (Color){140, 125, 110, 255}, 1);
            if (over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) make_again(i);
        }
    }
    if (nnotes > per) text("scroll for more", p.x + p.width - 170, p.y + p.height - 30, 14, (Color){120, 100, 80, 255}, 0);
}

static void draw(void) {
    ClearBackground(BG);
    char line[256];
    // top: the order
    DrawRectangleRounded((Rectangle){20, 16, CW - 40, 92}, 0.15f, 6, (Color){60, 47, 38, 255});
    text(order_text, 36, 28, 22, INK, 1);
    snprintf(line, sizeof line, "pays up to %d coins        coins: %d        served: %d", pay, coins, served);
    text(line, 36, 66, 18, DIMC, 0);

    draw_vat();

    // right: the colour asked for, yours, and how close
    float rx = 600;
    text("asked for", rx, 124, 16, DIMC, 0);
    DrawRectangleRounded((Rectangle){rx, 146, 150, 90}, 0.08f, 6, shade(target));
    DrawRing((Vector2){rx + 140, 156}, 4, 7, 0, 360, 16, GOLDC);
    text(target_words, rx, 242, 16, INK, 1);
    text("your cloth", rx + 165, 124, 16, DIMC, 0);
    DrawRectangleRounded((Rectangle){rx + 165, 146, 150, 90}, 0.08f, 6, shade(fab));
    DrawCircle((int)rx + 305, 156, 5, INK);
    char mine[64];
    describe(fab, mine, sizeof mine);
    text(fab.r + fab.g + fab.b < 0.01f ? "white" : mine, rx + 165, 242, 16, INK, 1);
    float m = delivered ? best_match : match();
    snprintf(line, sizeof line, "%d%%", (int)(m * 100 + 0.5f));
    text(line, rx + 335, 150, 40, m >= 0.8f ? GOLDC : INK, 1);
    text(delivered ? "delivered" : "match", rx + 338, 196, 16, DIMC, 0);
    if (quality < 0.99f) { snprintf(line, sizeof line, "cloth worn: pays %d%%", (int)(quality * 100 + 0.5f)); text(line, rx + 335, 220, 14, (Color){235, 120, 90, 255}, 0); }

    hover_dye = -1;
    for (int d = 0; d < NDYES && !show_notes; d++)
        if (CheckCollisionPointRec(mouse, (Rectangle){36 + d * 175, 580, 160, 76})) hover_dye = d;
    draw_map();

    // far right: the vat and the buttons
    float bx = 885, by = 290;
    text("in the vat:", bx, by, 15, DIMC, 0);
    int any = 0;
    for (int d = 0; d < NDYES; d++)
        if (spoons[d]) {
            snprintf(line, sizeof line, "%s x%d", dyes[d].name, spoons[d]);
            by += 20;
            text(line, bx, by, 16, INK, 0);
            any = 1;
        }
    if (!any) { by += 20; text("clear water", bx, by, 16, INK, 0); }
    float y0 = 410;
    if (button((Rectangle){bx, y0, 95, 34}, "empty", (Color){170, 150, 120, 255}, 1)) empty_vat();
    if (button((Rectangle){bx + 100, y0, 95, 34}, "lye 1c", (Color){200, 170, 150, 255}, !delivered)) lye();
    if (button((Rectangle){bx, y0 + 40, 95, 34}, "cloth 2c", (Color){210, 200, 180, 255}, !delivered && coins >= 2)) new_cloth();
    if (button((Rectangle){bx + 100, y0 + 40, 95, 34}, "notebook", (Color){190, 175, 150, 255}, 1)) { show_notes = 1; notes_scroll = 0; }
    if (!delivered) {
        if (button((Rectangle){bx, y0 + 80, 95, 38}, "write down", (Color){190, 175, 150, 255}, nsteps > 0)) write_down();
        if (button((Rectangle){bx + 100, y0 + 80, 95, 38}, "deliver", GOLDC, 1)) deliver();
    } else if (button((Rectangle){bx, y0 + 80, 195, 38}, "next customer", GOLDC, 1)) new_order();

    // bottom: the dye jars
    text("dyes: a click adds a spoon (point at one to see where it leads). more spoons: deeper. longer dip: closer to the vat.", 36, 556, 15, DIMC, 0);
    for (int d = 0; d < NDYES; d++) {
        float jx = 36 + d * 175, jy = 580;
        Rectangle r = {jx, jy, 160, 76};
        int over = CheckCollisionPointRec(mouse, r) && !show_notes;
        DrawRectangleRounded(r, 0.2f, 6, over ? (Color){84, 66, 54, 255} : (Color){66, 52, 42, 255});
        DrawCircle((int)jx + 34, (int)jy + 38, 24, shade(scale(dyes[d].spoon, 1.6f)));
        DrawCircleLines((int)jx + 34, (int)jy + 38, 24, WOOD_D);
        text(dyes[d].name, jx + 68, jy + 12, 19, INK, 1);
        snprintf(line, sizeof line, "%dc  %s", dyes[d].price, dyes[d].what);
        text(line, jx + 68, jy + 40, 14, DIMC, 0);
        if (over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) add_dye(d);
    }

    if (msg[0] && gclock - msg_t < 4) {
        Vector2 ms = MeasureTextEx(bold, msg, 18, 0);
        text(msg, CW - ms.x - 30, 530, 18, GOLDC, 1);
    }
    if (show_notes) draw_notes();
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
    for (int i = nnotes - 1; i >= 0; i--)             // oldest first, so loading keeps the order
    {
        fprintf(f, "note %.4f %.4f %.4f %d|%s|%s|", notes[i].col.r, notes[i].col.g, notes[i].col.b, notes[i].match, notes[i].desc, notes[i].recipe);
        for (int k = 0; k < notes[i].nst; k++) {
            const Step *t = &notes[i].st[k];
            if (t->lye) fprintf(f, "L;");
            else {
                for (int d = 0; d < NDYES; d++) fprintf(f, "%d%c", t->sp[d], d < NDYES - 1 ? ',' : '@');
                fprintf(f, "%.2f;", t->dur);
            }
        }
        fprintf(f, "\n");
    }
    fclose(f);
}

static void load(void) {
    FILE *f = fopen(save_path, "r");
    if (!f) return;
    char line[1024];
    int n;
    double v;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "coins %d", &n) == 1) coins = n;
        else if (sscanf(line, "served %d", &n) == 1) served = n;
        else if (sscanf(line, "volume %lf", &v) == 1) sound_volume = v;
        else if (!strncmp(line, "note ", 5)) {
            Note nt = {0};
            int mt;
            char *bar1 = strchr(line, '|'), *bar2 = bar1 ? strchr(bar1 + 1, '|') : NULL;
            if (!bar2 || sscanf(line + 5, "%f %f %f %d", &nt.col.r, &nt.col.g, &nt.col.b, &mt) != 4) continue;
            nt.match = mt;
            *bar2 = 0;
            snprintf(nt.desc, sizeof nt.desc, "%s", bar1 + 1);
            bar2[1 + strcspn(bar2 + 1, "\r\n")] = 0;
            char *bar3 = strchr(bar2 + 1, '|');
            if (bar3) {
                *bar3 = 0;
                for (char *q = strtok(bar3 + 1, ";"); q && nt.nst < MAXSTEPS; q = strtok(NULL, ";")) {
                    Step t = {{0}, 0, 0};
                    if (*q == 'L') t.lye = 1;
                    else {
                        int v[6];
                        float du;
                        if (sscanf(q, "%d,%d,%d,%d,%d,%d@%f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &du) != 7) continue;
                        for (int d = 0; d < NDYES && d < 6; d++) t.sp[d] = (unsigned char)v[d];
                        t.dur = du;
                    }
                    nt.st[nt.nst++] = t;
                }
            }
            snprintf(nt.recipe, sizeof nt.recipe, "%s", bar2 + 1);
            memmove(notes + 1, notes, sizeof *notes * (MAXNOTES - 1));
            notes[0] = nt;
            if (nnotes < MAXNOTES) nnotes++;
        }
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
    make_wheel();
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

        if (IsKeyPressed(KEY_ESCAPE)) { if (show_notes) show_notes = 0; else break; }
        if (IsKeyPressed(KEY_N)) { show_notes = !show_notes; notes_scroll = 0; }
        if (show_notes) {
            notes_scroll -= (int)GetMouseWheelMove();
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !CheckCollisionPointRec(mouse, (Rectangle){60, 40, CW - 120, CH - 80})) show_notes = 0;
        }
        int want_dip = !delivered && !show_notes && (IsKeyDown(KEY_SPACE) ||
                       (IsMouseButtonDown(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mouse, vat_area)));
        if (want_dip && !dipping) { dipping = 1; dip_t = 0; fab_start = fab; play(S_HIT, 1.6); }
        if (!want_dip && dipping) { dipping = 0; end_dip(); }
        if (dipping) {
            dip_t += dt;
            fab = add(fab_start, scale(vat, 1 - expf(-dip_t / TAU)));
            if (gclock - trail_t > 0.05 && ntrail < MAXTRAIL) { trail[ntrail++] = lab(fab); trail_t = gclock; }
        }
        if (IsKeyPressed(KEY_ENTER) && !show_notes) { if (delivered) new_order(); else deliver(); }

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
