// dye: a dyer's workshop. People come in and ask for cloth of a colour,
// by name. You spoon natural dyes into the vat and hold the cloth in it:
// the longer it stays, the nearer it gets to the vat's colour. Dip it in
// yellow, then in blue, and it comes out green, as real cloth does.
//
// There are some sixty colours, each a hue at a lightness, and the greys:
// "dark crimson" is always the same colour. When a customer takes a cloth
// as the colour they asked for, the colour and how you made it go into the
// notebook (the best try is kept), and it can be made again at once.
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
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
// in the browser the save lives in localStorage
EM_JS(void, web_save, (const char *s), { try { localStorage.setItem("dyers-notebook", UTF8ToString(s)); } catch (e) {} });
EM_JS(char *, web_load, (void), {
    var s = null;
    try { s = localStorage.getItem("dyers-notebook"); } catch (e) {}
    if (s === null) return 0;
    var n = lengthBytesUTF8(s) + 1, p = _malloc(n);
    stringToUTF8(s, p, n);
    return p;
});
#endif

// ---------------------------------------------------------------- colour

typedef struct { float r, g, b; } A3;          // absorbance: how much of each light is taken
static A3 add(A3 a, A3 b) { return (A3){a.r + b.r, a.g + b.g, a.b + b.b}; }
static A3 scale(A3 a, float k) { return (A3){a.r * k, a.g * k, a.b * k}; }
static int blank(A3 a) { return a.r + a.g + a.b < 0.01f; }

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
static float lab_dist(Lab p, Lab q) { return sqrtf((p.L - q.L) * (p.L - q.L) + (p.a - q.a) * (p.a - q.a) + (p.b - q.b) * (p.b - q.b)); }
static float delta_e(A3 x, A3 y) { return lab_dist(lab(x), lab(y)); }

static void lab_to_rgb(float L, float a, float b, float *r, float *g, float *bl) {
    float fy = (L + 16) / 116, fx = fy + a / 500, fz = fy - b / 200;
    #define FINV(t) ((t) * (t) * (t) > 0.008856f ? (t) * (t) * (t) : ((t) - 16 / 116.0f) / 7.787f)
    float X = 0.9505f * FINV(fx), Y = FINV(fy), Z = 1.089f * FINV(fz);
    *r = 3.2406f * X - 1.5372f * Y - 0.4986f * Z;
    *g = -0.9689f * X + 1.8758f * Y + 0.0415f * Z;
    *bl = 0.0557f * X - 0.2040f * Y + 1.0570f * Z;
}

// ---------------------------------------------------------------- the dyes

typedef struct { const char *name, *what; A3 spoon; int price; } Dye;
static const Dye dyes[] = {
    {"weld",    "-> yellow",      {0.012f, 0.040f, 0.380f}, 1},
    {"madder",  "-> red",         {0.024f, 0.340f, 0.260f}, 1},
    {"indigo",  "-> blue",        {0.380f, 0.180f, 0.040f}, 2},
    {"logwood", "-> purple",      {0.180f, 0.380f, 0.120f}, 1},
    {"walnut",  "-> brown",       {0.112f, 0.180f, 0.280f}, 1},
    {"iron",    "darker, greyer", {0.120f, 0.120f, 0.112f}, 1},
};
#define NDYES ((int)(sizeof dyes / sizeof *dyes))
#define TAU 1.6f       // seconds for the cloth to get most of the way to the vat

// ---------------------------------------------------------------- the colours there are names for
// A hue family and a lightness. Greys are their own family.

#define NHUE 11
static const struct { const char *name; float h; } hues[NHUE] = {
    {"crimson", 12}, {"red", 35}, {"orange", 58}, {"amber", 76}, {"yellow", 93}, {"lime", 112},
    {"green", 145}, {"teal", 195}, {"blue", 250}, {"violet", 300}, {"plum", 335},
};
#define GREY NHUE
#define NLEV 5
static const char *lev_name[NLEV] = {"pale ", "light ", "", "deep ", "dark "};
static const float lev_L[NLEV] = {83, 70, 58, 46, 34};
static const char *grey_name[NLEV] = {"pale grey", "light grey", "grey", "slate", "charcoal"};

typedef struct { int hue, lev; } Cell;         // hue GREY: a grey

static int cell_of(Lab c, Cell *out) {
    if (c.L >= 90 || c.L < 28) return 0;
    int lev = c.L >= 76 ? 0 : c.L >= 64 ? 1 : c.L >= 52 ? 2 : c.L >= 40 ? 3 : 4;
    float C = sqrtf(c.a * c.a + c.b * c.b);
    if (C < 12) { *out = (Cell){GREY, lev}; return 1; }
    float h = atan2f(c.b, c.a) * 180 / PI;
    if (h < 0) h += 360;
    int best = 0;
    float bd = 999;
    for (int i = 0; i < NHUE; i++) {
        float d = fabsf(h - hues[i].h);
        if (d > 180) d = 360 - d;
        if (d < bd) { bd = d; best = i; }
    }
    *out = (Cell){best, lev};
    return 1;
}

static void cell_name(Cell c, char *out, size_t n) {
    if (c.hue == GREY) snprintf(out, n, "%s", grey_name[c.lev]);
    else snprintf(out, n, "%s%s", lev_name[c.lev], hues[c.hue].name);
}

static void name_of(A3 a, char *out, size_t n) {
    Cell c;
    Lab l = lab(a);
    if (blank(a)) snprintf(out, n, "white");
    else if (!cell_of(l, &c)) snprintf(out, n, l.L >= 90 ? "almost white" : "almost black");
    else cell_name(c, out, n);
}

// The catalogue: for every cell some dyeing can reach, the reachable colour
// nearest the cell's middle. Made the same way every time (its own random numbers).

#define MAXCAT 128
typedef struct { Cell cell; A3 col; char name[40]; int sp[NDYES]; } Shade;   // sp: a vat that makes it
static Shade cat[MAXCAT];
static int ncat;

// every simple vat: up to 8 spoons of each, at most 3 dyes, at most 14 spoons in all
#define MAXSP 8
static int vat_ok(const int *c) {
    int kinds = 0, total = 0;
    for (int d = 0; d < NDYES; d++) { kinds += c[d] > 0; total += c[d]; }
    return total && kinds <= 3 && total <= 14;
}
static int next_vat(int *c) {                       // counts through them all; 0 when done
    for (int d = 0; d < NDYES; d++) { if (++c[d] <= MAXSP) return 1; c[d] = 0; }
    return 0;
}
static A3 vat_of(const int *c) {
    A3 v = {0, 0, 0};
    for (int d = 0; d < NDYES; d++) v = add(v, scale(dyes[d].spoon, (float)c[d]));
    return v;
}
static int spoons_of(const int *c) { int t = 0; for (int d = 0; d < NDYES; d++) t += c[d]; return t; }

// how far a reachable colour is from what a cell should look like: right lightness,
// right hue, as strong as it gets up to a point
static float cell_score(Cell c, Lab l) {
    float dl = fabsf(l.L - lev_L[c.lev]);
    if (dl > 4) return 1e9f;
    float C = sqrtf(l.a * l.a + l.b * l.b);
    if (c.hue == GREY) return dl + C * 2;
    if (C < 15) return 1e9f;
    float h = atan2f(l.b, l.a) * 180 / PI;
    if (h < 0) h += 360;
    float dh = fabsf(h - hues[c.hue].h);
    if (dh > 180) dh = 360 - dh;
    return dl + dh * 0.6f + fabsf(C - 34) * 0.4f;
}

// The catalogue: for every cell, a simple vat held to the end that looks most like its name.
// So every colour has a recipe that gets it exactly: whole spoons, and patience.
static void make_catalogue(void) {
    static A3 best[NHUE + 1][NLEV];
    static int bestsp[NHUE + 1][NLEV][NDYES];
    static float bests[NHUE + 1][NLEV];
    for (int h = 0; h <= NHUE; h++) for (int l = 0; l < NLEV; l++) bests[h][l] = 1e9f;
    int c[NDYES] = {0};
    while (next_vat(c)) {
        if (!vat_ok(c)) continue;
        A3 f = vat_of(c);
        Lab l = lab(f);
        Cell cell;
        if (!cell_of(l, &cell)) continue;
        float sc = cell_score(cell, l) + spoons_of(c) * 0.25f;     // the simpler, the better
        if (sc < bests[cell.hue][cell.lev]) { bests[cell.hue][cell.lev] = sc; best[cell.hue][cell.lev] = f; memcpy(bestsp[cell.hue][cell.lev], c, sizeof c); }
    }
    ncat = 0;
    for (int h = 0; h <= NHUE; h++)
        for (int l = 0; l < NLEV; l++) {
            if (bests[h][l] > 1e8f || ncat >= MAXCAT) continue;   // nothing reaches it: not a colour here
            Shade *s = &cat[ncat++];
            s->cell = (Cell){h, l};
            s->col = best[h][l];
            memcpy(s->sp, bestsp[h][l], sizeof s->sp);
            cell_name(s->cell, s->name, sizeof s->name);
        }
}

// ---------------------------------------------------------------- state

#define MAXSTEPS 12
#define MAXTRAIL 2000
typedef struct { unsigned char sp[NDYES]; float dur; int lye; } Step;   // one dip, or lye
typedef struct { float best; A3 col; char recipe[240]; Step st[MAXSTEPS]; int nst; } Page;

static A3 vat, fab, fab_start;
static int spoons[NDYES];
static int dipping, coins = 30, served;
static float dip_t;
static double gclock;
static int order;                // which colour is asked for
static char order_text[200];
static int pay;
static char msg[160];
static double msg_t = -100;
static float last_match;         // shown after a delivery
static int delivered;            // the order is done, waiting for the next person
static float quality = 1;        // lye wears the cloth: it pays less
static char steps[MAXSTEPS][64]; // what was done to this cloth
static Step st[MAXSTEPS];        // the same, to do again
static int nsteps;
static Page book[MAXCAT];        // the notebook: a page for each colour, empty till someone takes it
static int show_book, book_sel = -1;
static Lab trail[MAXTRAIL];      // where this cloth has been on the colour map
static int ntrail;
static double trail_t;
static int hover_dye = -1;
static double lifted_t = -10;     // when the cloth last came out: it drips a while

#define ACCEPT 0.8f              // a customer takes the cloth as their colour from here

static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_t = gclock;
}

static void fresh_cloth(void) {
    fab = (A3){0, 0, 0};
    quality = 1;
    nsteps = 0;
    ntrail = 0;
    trail[ntrail++] = lab(fab);
}

static const char *who[] = {"a tailor", "the miller's wife", "an old sailor", "the abbey", "a young knight",
                            "a travelling player", "the baker", "a bride's mother", "the harbourmaster", "a painter",
                            "the mayor's cook", "a shy apprentice", "a puppeteer", "the lighthouse keeper", "a widow in a hurry",
                            "two quarrelling sisters", "a bookbinder", "the duke's falconer", "a schoolteacher", "a retired pirate"};
#define NWHO ((int)(sizeof who / sizeof *who))
static const char *cloth[] = {"wool", "linen", "silk", "felt"};
static const char *what_for[] = {"a winter coat", "a wedding shawl", "new sails", "an altar cloth", "a banner",
                                 "a costume", "an apron", "ribbons", "a cloak", "curtains",
                                 "a kite", "a puppet's dress", "a book cover", "a hood for the falcon", "a tablecloth",
                                 "a scarf for the cat", "the town flag", "a quilt", "a lucky sock", "a tent"};
#define NWHAT ((int)(sizeof what_for / sizeof *what_for))

static int known(int i) { return book[i].best > 0; }

// days: five customers each; dyes come to the shop one by one
#define PER_DAY 5
static const int unlock_day[NDYES] = {1, 1, 1, 3, 2, 4};     // weld madder indigo logwood walnut iron
static int day = 1, today, day_earned, show_dayend, screen_title = 1, started, seen;   // seen: customers so far
static const char *tip;
static int unlocked(int d) { return day >= unlock_day[d]; }
static int makeable(int i) {                    // with the dyes in the shop today
    for (int d = 0; d < NDYES; d++) if (cat[i].sp[d] && !unlocked(d)) return 0;
    return 1;
}
static int find_colour(const char *name) { for (int i = 0; i < ncat; i++) if (!strcmp(cat[i].name, name)) return i; return -1; }

static void new_order(void) {
    tip = NULL;
    order = -1;
    int lesson = seen++;
    // the first customers teach the trade
    if (lesson == 0 && (order = find_colour("pale blue")) >= 0)
        tip = "Click indigo twice, then hold SPACE (or the mouse on the vat) until the cloth stops changing. Then deliver.";
    else if (lesson == 1 && (order = find_colour("pale green")) >= 0)
        tip = "Dyes mix: yellow weld and blue indigo make green. Point at a jar to see on the map where a spoon would lead.";
    else if (lesson == 2 && (order = find_colour("pale red")) >= 0)
        tip = "Accepted colours go into your notebook (N): next time one click makes them again.";
    if (order < 0) {
        // colours not in the notebook yet come more often; only what today's dyes can make
        int w[MAXCAT], sum = 0;
        for (int i = 0; i < ncat; i++) sum += w[i] = !makeable(i) ? 0 : book[i].best >= 0.999f ? 1 : known(i) ? 2 : 5;
        int r = rand() % sum;
        order = 0;
        while (r >= w[order]) r -= w[order++];
    }
    snprintf(order_text, sizeof order_text, "%s wants %s %s for %s.",
             who[rand() % NWHO], cat[order].name, cloth[rand() % 4], what_for[rand() % NWHAT]);
    order_text[0] = (char)(order_text[0] - 'a' + 'A');
    pay = 12 + rand() % 6 + cat[order].cell.lev * 3;
    fresh_cloth();
    delivered = 0;
    book_sel = order;
}

static float match_of(A3 f) {               // 0..1: 100% within a hair
    float e = delta_e(f, cat[order].col);
    float m = 1 - (e - 3) / 27;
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

static void add_step(Step s, const char *fmt, ...) {
    if (nsteps >= MAXSTEPS) return;
    st[nsteps] = s;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(steps[nsteps++], sizeof steps[0], fmt, ap);
    va_end(ap);
}

// ---------------------------------------------------------------- actions

static void add_dye(int d) {
    if (delivered || !unlocked(d)) return;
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
    if (blank(fab)) { say("the cloth is white already"); return; }
    if (quality <= 0.41f) { say("the cloth is too worn for more lye"); play(S_TYPO, 1); return; }
    if (coins < 1) { say("lye is 1 coin"); play(S_TYPO, 1); return; }
    coins -= 1;
    fab = scale(fab, 0.65f);
    quality -= 0.15f;
    add_step((Step){{0}, 0, 1}, "lye");
    if (ntrail < MAXTRAIL) trail[ntrail++] = lab(fab);
    say("lye: lighter, but the cloth is worn (pays %d%%)", (int)(quality * 100 + 0.5f));
    play(S_HIT, 1.2);
}

static void end_dip(void) {
    if (dip_t < 0.15f) return;
    char r[160];
    vat_recipe(r, sizeof r);
    Step s = {{0}, dip_t, 0};
    for (int d = 0; d < NDYES; d++) s.sp[d] = (unsigned char)spoons[d];
    add_step(s, "%s, %.1fs", r, dip_t);
}

static int recipe_cost(const Page *p) {         // a cloth, and the spoons each dip needed
    int c = 2;
    unsigned char prev[NDYES] = {0};
    for (int i = 0; i < p->nst; i++) {
        const Step *s = &p->st[i];
        if (s->lye) { c += 1; continue; }
        int more = 1;                               // the same vat with spoons added, or a fresh one?
        for (int d = 0; d < NDYES; d++) if (s->sp[d] < prev[d]) more = 0;
        for (int d = 0; d < NDYES; d++) c += (more ? s->sp[d] - prev[d] : s->sp[d]) * dyes[d].price;
        memcpy(prev, s->sp, sizeof prev);
    }
    return c;
}

static void make_again(int i) {
    const Page *p = &book[i];
    if (delivered) { say("take the next customer first"); play(S_TYPO, 1); return; }
    if (!known(i) || !p->nst) return;
    int c = recipe_cost(p);
    if (coins < c) { say("that takes %d coins", c); play(S_TYPO, 1); return; }
    coins -= c;
    fresh_cloth();
    for (int k = 0; k < p->nst; k++) {
        const Step *s = &p->st[k];
        if (s->lye) { fab = scale(fab, 0.65f); quality -= 0.15f; }
        else {
            A3 v = {0, 0, 0};
            for (int d = 0; d < NDYES; d++) v = add(v, scale(dyes[d].spoon, s->sp[d]));
            fab = add(fab, scale(v, 1 - expf(-s->dur / TAU)));
        }
        trail[ntrail++] = lab(fab);
    }
    nsteps = p->nst;                                // the recipe goes with the cloth
    memcpy(st, p->st, sizeof st);
    int k = 0;                                      // and the words of its steps
    const char *q = p->recipe;
    while (k < nsteps && *q) {
        const char *e = strstr(q, "; then ");
        size_t len = e ? (size_t)(e - q) : strlen(q);
        if (len >= sizeof steps[0]) len = sizeof steps[0] - 1;
        memcpy(steps[k], q, len);
        steps[k][len] = 0;
        k++;
        q = e ? e + 7 : q + strlen(q);
    }
    vat = (A3){0, 0, 0};
    memset(spoons, 0, sizeof spoons);
    show_book = 0;
    say("made %s from the notebook, %d coins", cat[i].name, c);
    play(S_CATCH, 1.0);
}

static void save(void);
static void next_customer(void) {
    if (today >= PER_DAY) { show_dayend = 1; return; }
    new_order();
    save();
}
static void send_away(void) {
    if (delivered) return;
    today++;
    say("\"oh. never mind, then.\"");
    play(S_HIT, 0.8);
    delivered = 1;
    last_match = 0;
    next_customer();
}
static void new_day(void) {
    day++;
    today = day_earned = 0;
    show_dayend = 0;
    if (coins < 15) { coins = 15; say("the guild lends you a few coins to buy dye"); }
    vat = (A3){0, 0, 0};
    memset(spoons, 0, sizeof spoons);
    for (int d = 0; d < NDYES; d++) if (unlock_day[d] == day) say("new at the shop: %s (%s)", dyes[d].name, dyes[d].what);
    new_order();
    save();
}

static void deliver(void) {
    if (delivered) return;
    if (blank(fab)) { say("the cloth is still white"); play(S_TYPO, 1); return; }
    float m = match();
    if (m < 0.5f) { say("\"that's not %s at all. I'll wait.\"", cat[order].name); play(S_TYPO, 1); return; }
    last_match = m;
    int got = (int)(pay * m * quality + 0.5f);
    if (m >= 0.999f && quality > 0.99f) got += 5;
    coins += got;
    served++;
    today++;
    day_earned += got;
    delivered = 1;
    Page *p = &book[order];
    int newpage = !known(order);
    if (m >= ACCEPT && m > p->best + 0.004f && nsteps) {     // it is their colour: into the notebook
        p->best = m;
        p->col = fab;
        p->nst = nsteps;
        memcpy(p->st, st, sizeof st);
        p->recipe[0] = 0;
        for (int i = 0; i < nsteps; i++) {
            if (i) strncat(p->recipe, "; then ", sizeof p->recipe - strlen(p->recipe) - 1);
            strncat(p->recipe, steps[i], sizeof p->recipe - strlen(p->recipe) - 1);
        }
        say(newpage ? "\"yes, that's %s.\"  +%d coins, a new page in the notebook" : "\"yes, that's %s.\"  +%d coins, a better recipe noted",
            cat[order].name, got);
    } else if (m >= ACCEPT) say("\"yes, that's %s.\"  +%d coins", cat[order].name, got);
    else say("\"close, but it isn't %s.\"  +%d coins, nothing noted", cat[order].name, got);
    play(m >= ACCEPT ? S_CATCH : S_HIT, m >= ACCEPT ? 1.2 : 0.9);
    save();
}

// ---------------------------------------------------------------- drawing (on a 1100 x 680 canvas)

#define CW 1100
#define CH 680
static Font font, bold;
static Vector2 mouse;              // on the canvas

static void text(const char *s, float x, float y, float size, Color c, int b) {
    DrawTextEx(b ? bold : font, s, (Vector2){x, y}, size, 0, c);
}

// words wrapped into a width; returns the y under the last line
static float text_wrap(const char *s, float x, float y, float w, float size, Color c) {
    char line[256] = "";
    const char *p = s;
    while (*p) {
        const char *e = p;
        while (*e && *e != ' ') e++;
        char tryl[256];
        snprintf(tryl, sizeof tryl, "%s%s%.*s", line, line[0] ? " " : "", (int)(e - p), p);
        if (line[0] && MeasureTextEx(font, tryl, size, 0).x > w) {
            text(line, x, y, size, c, 0);
            y += size * 1.3f;
            snprintf(line, sizeof line, "%.*s", (int)(e - p), p);
        } else memcpy(line, tryl, sizeof line);
        p = *e ? e + 1 : e;
    }
    if (line[0]) { text(line, x, y, size, c, 0); y += size * 1.3f; }
    return y;
}

static const Color BG = {44, 34, 28, 255}, WOOD = {92, 64, 44, 255}, WOOD_D = {66, 46, 32, 255},
                   INK = {236, 226, 206, 255}, DIMC = {160, 145, 125, 255}, GOLDC = {240, 200, 90, 255},
                   PAPER = {236, 226, 206, 255}, PAGE_INK = {50, 38, 30, 255}, PDIM = {120, 100, 80, 255};

static int button(Rectangle r, const char *label, Color fill, int enabled, int on_book) {
    int top = screen_title ? 3 : show_dayend ? 2 : show_book ? 1 : 0;
    int over = CheckCollisionPointRec(mouse, r) && top == on_book;
    Color f = fill;
    if (!enabled) f = on_book ? (Color){205, 195, 180, 255} : (Color){70, 58, 48, 255};
    else if (over) f = (Color){(unsigned char)(f.r + (255 - f.r) / 6), (unsigned char)(f.g + (255 - f.g) / 6), (unsigned char)(f.b + (255 - f.b) / 6), 255};
    DrawRectangleRounded(r, 0.25f, 6, f);
    Vector2 m = MeasureTextEx(bold, label, 17, 0);
    text(label, r.x + (r.width - m.x) / 2, r.y + (r.height - m.y) / 2, 17, enabled ? (Color){30, 24, 20, 255} : (on_book ? PDIM : DIMC), 1);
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
    float since = (float)(gclock - lifted_t);
    if (!dipping && since < 1.5f && !blank(vat))       // drips from the hem
        for (int i = 0; i < 6; i++) {
            float t = fmodf(since * 1.6f + i * 0.37f, 1.0f), x = VX - 80 + (float)((i * 53) % 170);
            float y = cy + 200 + t * (VY - cy - 200);
            Color dc = lc;
            dc.a = (unsigned char)(255 * (1 - since / 1.5f));
            DrawCircle((int)x, (int)y, 3, dc);
        }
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
#define CMAX 50.0f
#define BX 840
#define BTOP 295
#define BH 210
static Texture2D wheel;

static void make_wheel(void) {
    const int Q = 4, R = MR * Q;                       // drawn finer than shown, for sharp screens
    Image im = GenImageColor(2 * R, 2 * R, BLANK);
    for (int y = 0; y < 2 * R; y++)
        for (int x = 0; x < 2 * R; x++) {
            float dx = (x - R + 0.5f) / R, dy = (R - y - 0.5f) / R, d = sqrtf(dx * dx + dy * dy);
            if (d > 1) continue;
            float r, g, b;
            lab_to_rgb(68, dx * CMAX, dy * CMAX, &r, &g, &b);
            r = fminf(fmaxf(r, 0), 1); g = fminf(fmaxf(g, 0), 1); b = fminf(fmaxf(b, 0), 1);
            unsigned char al = (unsigned char)(d > 0.97f ? (1 - d) / 0.03f * 255 : 255);
            ImageDrawPixel(&im, x, y, (Color){(unsigned char)(to_srgb(r) * 255), (unsigned char)(to_srgb(g) * 255), (unsigned char)(to_srgb(b) * 255), al});
        }
    wheel = LoadTextureFromImage(im);
    GenTextureMipmaps(&wheel);
    SetTextureFilter(wheel, TEXTURE_FILTER_TRILINEAR);
    UnloadImage(im);
}

static Vector2 on_map(Lab c) {
    float x = c.a / CMAX, y = c.b / CMAX, d = sqrtf(x * x + y * y);
    if (d > 1) { x /= d; y /= d; }
    return (Vector2){MX + x * MR, MY - y * MR};
}
static float on_bar(float L) { return BTOP + (100 - L) / 100 * BH; }

static void draw_path(A3 base, A3 v, float t0, Color c) {    // where vat v takes cloth base
    for (int i = 1; i <= 24; i++) {
        A3 f = add(base, scale(v, 1 - expf(-(t0 + i * 0.4f) / TAU)));
        Lab l = lab(f);
        Color cc = c;
        if (i < 24) cc.a = (unsigned char)(c.a * 0.6f);
        DrawCircleV(on_map(l), i == 24 ? 4.5f : 2, cc);
        if (i % 3 == 0) DrawCircle(BX + 25, (int)on_bar(l.L), 1.8f, cc);
    }
}

static void draw_map(void) {
    DrawTexturePro(wheel, (Rectangle){0, 0, (float)wheel.width, (float)wheel.height}, (Rectangle){MX - MR, MY - MR, 2 * MR, 2 * MR}, (Vector2){0, 0}, 0, (Color){255, 255, 255, 150});
    DrawCircleLines(MX, MY, MR, WOOD_D);
    DrawCircleLines(MX, MY, MR / 2, (Color){255, 255, 255, 30});
    text("colour map", MX - MR, BTOP - 22, 15, DIMC, 0);
    for (int i = 0; i < BH; i++) {                   // lightness bar
        float L = 100 - i * 100.0f / BH, r, g, b;
        lab_to_rgb(L, 0, 0, &r, &g, &b);
        unsigned char v = (unsigned char)(to_srgb(fminf(fmaxf(g, 0), 1)) * 255);
        DrawRectangle(BX, BTOP + i, 18, 1, (Color){v, v, v, 255});
    }
    DrawRectangleLines(BX, BTOP, 18, BH, WOOD_D);
    text("light", BX - 6, BTOP + BH + 4, 13, DIMC, 0);
    if (!delivered && !blank(vat)) draw_path(dipping ? fab_start : fab, vat, dipping ? dip_t : 0, (Color){255, 255, 255, 190});
    if (hover_dye >= 0 && !delivered) draw_path(fab, add(vat, dyes[hover_dye].spoon), 0, GOLDC);
    for (int i = 1; i < ntrail; i++) DrawLineEx(on_map(trail[i - 1]), on_map(trail[i]), 2, (Color){30, 24, 20, 220});
    // the order: a ring; your cloth: a dot (shapes, not only colours)
    Lab t = lab(cat[order].col), now = lab(fab);
    Vector2 tp = on_map(t), yp = on_map(now);
    DrawRing(tp, 9, 13, 0, 360, 24, (Color){20, 16, 12, 255});
    DrawRing(tp, 10, 12, 0, 360, 24, GOLDC);
    DrawCircleV(yp, 7, (Color){20, 16, 12, 255});
    DrawCircleV(yp, 5, INK);
    float ty = on_bar(t.L), yy = on_bar(now.L);
    DrawTriangle((Vector2){BX - 12, ty - 6}, (Vector2){BX - 12, ty + 6}, (Vector2){BX - 2, ty}, GOLDC);
    DrawTriangle((Vector2){BX + 30, yy - 6}, (Vector2){BX + 20, yy}, (Vector2){BX + 30, yy + 6}, INK);
}

// ---------------------------------------------------------------- the notebook: every colour on a wheel

#define NBX 330
#define NBY 360
static Vector2 book_pos(int i, float *rad) {
    Cell c = cat[i].cell;
    if (c.hue == GREY) {                              // greys: a small ring in the middle, light to dark
        float a = (-90 + c.lev * 72) * PI / 180;
        *rad = 10;
        return (Vector2){NBX + 30 * cosf(a), NBY + 30 * sinf(a)};
    }
    float ring = 72 + c.lev * 37;                     // pale inside, dark outside
    float a = (-90 + c.hue * 360.0f / NHUE) * PI / 180;
    *rad = 11 + c.lev * 1.5f;
    return (Vector2){NBX + ring * cosf(a), NBY + ring * sinf(a)};
}

static void draw_book(void) {
    DrawRectangle(0, 0, CW, CH, (Color){0, 0, 0, 170});
    Rectangle p = {30, 24, CW - 60, CH - 48};
    DrawRectangleRounded(p, 0.03f, 6, PAPER);
    int nk = 0, np = 0;
    for (int i = 0; i < ncat; i++) { nk += known(i); np += book[i].best >= 0.999f; }
    text("the dyer's notebook", p.x + 24, p.y + 16, 24, PAGE_INK, 1);
    char line[256];
    snprintf(line, sizeof line, "%d of %d colours known, %d made perfectly.  n or esc to close", nk, ncat, np);
    text(line, p.x + 24, p.y + 48, 15, PDIM, 0);
    text("pale in the middle, dark outside, greys at the heart", p.x + 24, p.y + p.height - 28, 13, PDIM, 0);
    for (int h = 0; h < NHUE; h++) {                  // hue names round the outside
        float a = (-90 + h * 360.0f / NHUE) * PI / 180;
        Vector2 m = MeasureTextEx(font, hues[h].name, 14, 0);
        text(hues[h].name, NBX + 262 * cosf(a) - m.x / 2, NBY + 250 * sinf(a) - 7, 14, PDIM, 0);
    }
    int hover = -1;
    for (int i = 0; i < ncat; i++) {
        float r;
        Vector2 q = book_pos(i, &r);
        if (CheckCollisionPointCircle(mouse, q, r + 3)) hover = i;
        if (known(i)) {
            DrawCircleV(q, r + 1.5f, PAGE_INK);
            DrawCircleV(q, r, shade(book[i].col));
            if (book[i].best >= 0.999f) DrawRing(q, r + 2.5f, r + 4.5f, 0, 360, 24, (Color){200, 150, 40, 255});
        } else DrawRing(q, r - 1.5f, r, 0, 360, 24, (Color){180, 165, 145, 255});
        if (i == order && !delivered) DrawRing(q, r + 5, r + 7, 0, 360, 24, (Color){170, 90, 50, 255});
        if (i == book_sel) DrawRing(q, r + 3, r + 5, 0, 360, 24, PAGE_INK);
    }
    if (hover >= 0 && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) book_sel = hover;
    int show = hover >= 0 ? hover : book_sel;
    // the page of the colour pointed at, or picked
    float x = 660, y = 110;
    if (show < 0) { text_wrap("point at a colour, or click to pick it.", x, y, 360, 17, PAGE_INK); return; }
    text(cat[show].name, x, y, 24, PAGE_INK, 1);
    y += 38;
    if (show == order && !delivered) { text("the colour asked for now", x, y, 15, (Color){170, 90, 50, 255}, 1); y += 24; }
    if (!known(show)) {
        DrawRing((Vector2){x + 40, y + 40}, 30, 34, 0, 360, 32, (Color){180, 165, 145, 255});
        text_wrap("not in the notebook yet. it goes in when a customer who asked for it takes your cloth as theirs.",
                  x + 90, y + 10, 270, 15, PDIM);
        return;
    }
    DrawRectangleRounded((Rectangle){x, y, 120, 80}, 0.1f, 6, shade(book[show].col));
    snprintf(line, sizeof line, "%d%%", (int)(book[show].best * 100 + 0.5f));
    text(line, x + 140, y + 4, 34, book[show].best >= 0.999f ? (Color){200, 150, 40, 255} : PAGE_INK, 1);
    text(book[show].best >= 0.999f ? "perfect" : "your best so far", x + 140, y + 46, 15, PDIM, 0);
    y += 100;
    text("how:", x, y, 15, PDIM, 0);
    y = text_wrap(book[show].recipe, x, y + 22, 360, 16, PAGE_INK) + 10;
    snprintf(line, sizeof line, "make again  %dc", recipe_cost(&book[show]));
    if (button((Rectangle){x, y, 200, 38}, line, GOLDC, !delivered && coins >= recipe_cost(&book[show]), 1)) make_again(show);
}

static void draw_dayend(void) {
    DrawRectangle(0, 0, CW, CH, (Color){0, 0, 0, 170});
    Rectangle p = {290, 150, 520, 330};
    DrawRectangleRounded(p, 0.05f, 6, PAPER);
    char line[200];
    snprintf(line, sizeof line, "the end of day %d", day);
    text(line, p.x + 30, p.y + 26, 26, PAGE_INK, 1);
    int nk = 0, np = 0;
    for (int i = 0; i < ncat; i++) { nk += known(i); np += book[i].best >= 0.999f; }
    snprintf(line, sizeof line, "earned today: %d coins", day_earned);
    text(line, p.x + 30, p.y + 80, 18, PAGE_INK, 0);
    snprintf(line, sizeof line, "coins: %d", coins);
    text(line, p.x + 30, p.y + 108, 18, PAGE_INK, 0);
    snprintf(line, sizeof line, "the notebook: %d of %d colours, %d perfect", nk, ncat, np);
    text(line, p.x + 30, p.y + 136, 18, PAGE_INK, 0);
    float y = p.y + 180;
    for (int d = 0; d < NDYES; d++)
        if (unlock_day[d] == day + 1) {
            snprintf(line, sizeof line, "tomorrow a trader brings %s (%s)", dyes[d].name, dyes[d].what);
            text(line, p.x + 30, y, 17, (Color){170, 90, 50, 255}, 1);
            y += 26;
        }
    if (nk == ncat) { text("every colour is in your notebook. well dyed!", p.x + 30, y, 17, (Color){200, 150, 40, 255}, 1); y += 26; }
    if (button((Rectangle){p.x + 30, p.y + p.height - 64, 200, 40}, "open the shop", GOLDC, 1, 2)) new_day();
}

static void new_game(void);
static void draw_title(void) {
    DrawRectangle(0, 0, CW, CH, BG);
    // a line of cloths, gently moving
    for (int i = 0; i < ncat; i++) {
        if (cat[i].cell.lev != 2 && cat[i].cell.hue != GREY) continue;
        if (cat[i].cell.hue == GREY) continue;
        int k = cat[i].cell.hue;
        float x = 95 + k * 85, y = 120 + 8 * sinf((float)gclock * 1.3f + k * 0.7f);
        DrawRectangle((int)x - 2, 106, 64, 6, WOOD);
        DrawRectangle((int)x, (int)y, 60, 150, shade(cat[i].col));
    }
    const char *t = "Dyer's Notebook";
    Vector2 m = MeasureTextEx(bold, t, 64, 0);
    text(t, (CW - m.x) / 2, 320, 64, INK, 1);
    const char *sub = "a small game about colour, cloth and patience";
    m = MeasureTextEx(font, sub, 20, 0);
    text(sub, (CW - m.x) / 2, 398, 20, DIMC, 0);
    char line[100];
    if (started) snprintf(line, sizeof line, "continue (day %d)", day);
    else snprintf(line, sizeof line, "open the shop");
    if (button((Rectangle){CW / 2 - 130, 450, 260, 46}, line, GOLDC, 1, 3)) { screen_title = 0; if (!started) { started = 1; new_order(); } }
    if (started && button((Rectangle){CW / 2 - 130, 506, 260, 36}, "start over (erases progress)", (Color){150, 130, 110, 255}, 1, 3)) new_game();
    snprintf(line, sizeof line, "sound: %s (M)", sound_volume > 0 ? "on" : "off");
    if (button((Rectangle){CW / 2 - 80, 556, 160, 32}, line, (Color){120, 100, 85, 255}, 1, 3)) sound_volume = sound_volume > 0 ? 0 : 0.5;
    text("a game by Champloot", 24, CH - 30, 14, DIMC, 0);
    text("fonts: DejaVu", CW - 140, CH - 30, 14, DIMC, 0);
}

static void draw(void) {
    DrawRectangle(0, 0, CW, CH, BG);
    char line[256];
    DrawRectangleRounded((Rectangle){20, 12, CW - 40, 100}, 0.15f, 6, (Color){60, 47, 38, 255});
    text(order_text, 36, 22, 22, INK, 1);
    int nk = 0;
    for (int i = 0; i < ncat; i++) nk += known(i);
    snprintf(line, sizeof line, "pays up to %d    coins %d    day %d, customer %d of %d    notebook %d/%d",
             pay, coins, day, today + (delivered ? 0 : 1) > PER_DAY ? PER_DAY : today + (delivered ? 0 : 1), PER_DAY, nk, ncat);
    text(line, 36, 54, 17, DIMC, 0);
    if (tip && !delivered) text(tip, 36, 82, 15, GOLDC, 0);
    if (!delivered && button((Rectangle){CW - 150, 20, 114, 28}, "send away", (Color){150, 130, 110, 255}, 1, 0)) send_away();

    draw_vat();

    float rx = 600;
    text("asked for", rx, 124, 16, DIMC, 0);
    DrawRectangleRounded((Rectangle){rx, 146, 150, 90}, 0.08f, 6, shade(cat[order].col));
    DrawRing((Vector2){rx + 140, 156}, 4, 7, 0, 360, 16, GOLDC);
    text(cat[order].name, rx, 242, 16, INK, 1);
    text("your cloth", rx + 165, 124, 16, DIMC, 0);
    DrawRectangleRounded((Rectangle){rx + 165, 146, 150, 90}, 0.08f, 6, shade(fab));
    DrawCircle((int)rx + 305, 156, 5, INK);
    char mine[64];
    name_of(fab, mine, sizeof mine);
    text(mine, rx + 165, 242, 16, INK, 1);
    float m = delivered ? last_match : match();
    snprintf(line, sizeof line, "%d%%", (int)(m * 100 + 0.5f));
    text(line, rx + 335, 150, 40, m >= ACCEPT ? GOLDC : INK, 1);
    text(delivered ? "delivered" : m >= ACCEPT ? "they'd take it" : "match", rx + 338, 196, 15, DIMC, 0);
    if (quality < 0.99f) { snprintf(line, sizeof line, "cloth worn: pays %d%%", (int)(quality * 100 + 0.5f)); text(line, rx + 335, 220, 14, (Color){235, 120, 90, 255}, 0); }

    hover_dye = -1;
    for (int d = 0; d < NDYES && !show_book && !show_dayend; d++)
        if (unlocked(d) && CheckCollisionPointRec(mouse, (Rectangle){36 + d * 175, 580, 160, 76})) hover_dye = d;
    draw_map();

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
    if (button((Rectangle){bx, y0, 95, 34}, "empty", (Color){170, 150, 120, 255}, 1, 0)) empty_vat();
    if (button((Rectangle){bx + 100, y0, 95, 34}, "lye 1c", (Color){200, 170, 150, 255}, !delivered, 0)) lye();
    if (button((Rectangle){bx, y0 + 40, 95, 34}, "cloth 2c", (Color){210, 200, 180, 255}, !delivered && coins >= 2, 0)) new_cloth();
    if (button((Rectangle){bx + 100, y0 + 40, 95, 34}, "notebook", (Color){190, 175, 150, 255}, 1, 0)) { show_book = 1; book_sel = order; }
    if (!delivered) {
        if (known(order)) {
            snprintf(line, sizeof line, "noted %dc", recipe_cost(&book[order]));
            if (button((Rectangle){bx, y0 + 80, 95, 38}, line, (Color){190, 175, 150, 255}, coins >= recipe_cost(&book[order]), 0)) make_again(order);
            if (button((Rectangle){bx + 100, y0 + 80, 95, 38}, "deliver", GOLDC, 1, 0)) deliver();
        } else if (button((Rectangle){bx, y0 + 80, 195, 38}, "deliver", GOLDC, 1, 0)) deliver();
    } else if (button((Rectangle){bx, y0 + 80, 195, 38}, today >= PER_DAY ? "close the shop" : "next customer", GOLDC, 1, 0)) next_customer();

    text("dyes: a click adds a spoon (point at one to see where it leads). more spoons: deeper. longer dip: closer to the vat.", 36, 556, 15, DIMC, 0);
    for (int d = 0; d < NDYES; d++) {
        float jx = 36 + d * 175, jy = 580;
        Rectangle r = {jx, jy, 160, 76};
        int over = d == hover_dye;
        if (!unlocked(d)) {
            DrawRectangleRounded(r, 0.2f, 6, (Color){54, 43, 36, 255});
            DrawCircleLines((int)jx + 34, (int)jy + 38, 24, (Color){90, 74, 62, 255});
            text("?", jx + 29, jy + 26, 22, (Color){110, 94, 80, 255}, 1);
            snprintf(line, sizeof line, "arrives on day %d", unlock_day[d]);
            text(line, jx + 68, jy + 28, 13, (Color){120, 104, 90, 255}, 0);
            continue;
        }
        DrawRectangleRounded(r, 0.2f, 6, over ? (Color){84, 66, 54, 255} : (Color){66, 52, 42, 255});
        DrawCircle((int)jx + 34, (int)jy + 38, 24, shade(scale(dyes[d].spoon, 4.0f)));
        DrawCircleLines((int)jx + 34, (int)jy + 38, 24, WOOD_D);
        text(dyes[d].name, jx + 68, jy + 12, 19, INK, 1);
        snprintf(line, sizeof line, "%dc  %s", dyes[d].price, dyes[d].what);
        text(line, jx + 68, jy + 40, 14, DIMC, 0);
        if (over && !show_dayend && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) add_dye(d);
    }

    if (msg[0] && gclock - msg_t < 5) {
        Vector2 ms = MeasureTextEx(bold, msg, 18, 0);
        text(msg, CW - ms.x - 30, 530, 18, GOLDC, 1);
    }
    if (show_book) draw_book();
    if (show_dayend) draw_dayend();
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
    char *buf = NULL;
    size_t len = 0;
    FILE *f = open_memstream(&buf, &len);
    if (!f) return;
    fprintf(f, "dyes 2\ncoins %d\nserved %d\nvolume %.2f\n", coins, served, sound_volume);
    if (started) fprintf(f, "started 1\nday %d\ntoday %d\nearned %d\nseen %d\n", day, today, day_earned, seen);
    for (int i = 0; i < ncat; i++) {
        const Page *p = &book[i];
        if (!known(i)) continue;
        fprintf(f, "page %.4f %.4f %.4f %.4f|%s|%s|", p->best, p->col.r, p->col.g, p->col.b, cat[i].name, p->recipe);
        for (int k = 0; k < p->nst; k++) {
            const Step *t = &p->st[k];
            if (t->lye) fprintf(f, "L;");
            else {
                for (int d = 0; d < NDYES; d++) fprintf(f, "%d%c", t->sp[d], d < NDYES - 1 ? ',' : '@');
                fprintf(f, "%.2f;", t->dur);
            }
        }
        fprintf(f, "\n");
    }
    fclose(f);
#ifdef __EMSCRIPTEN__
    web_save(buf);
#else
    FILE *o = fopen(save_path, "w");
    if (o) { fputs(buf, o); fclose(o); }
#endif
    free(buf);
}

static void load(void) {
    char *text_in = NULL;
#ifdef __EMSCRIPTEN__
    text_in = web_load();
#else
    FILE *in = fopen(save_path, "r");
    if (in) {
        fseek(in, 0, SEEK_END);
        long n = ftell(in);
        fseek(in, 0, SEEK_SET);
        text_in = calloc((size_t)n + 1, 1);
        if (text_in && fread(text_in, 1, (size_t)n, in) != (size_t)n) text_in[0] = 0;
        fclose(in);
    }
#endif
    if (!text_in || !text_in[0]) { free(text_in); return; }
    FILE *f = fmemopen(text_in, strlen(text_in), "r");
    if (!f) { free(text_in); return; }
    char line[1024];
    int n, same_dyes = 0;            // pages written with other dyes would make other colours
    double v;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strcmp(line, "dyes 2")) same_dyes = 1;
        if (sscanf(line, "coins %d", &n) == 1) coins = n;
        else if (sscanf(line, "started %d", &n) == 1) started = n;
        else if (sscanf(line, "day %d", &n) == 1 && n >= 1) day = n;
        else if (sscanf(line, "today %d", &n) == 1) today = n;
        else if (sscanf(line, "earned %d", &n) == 1) day_earned = n;
        else if (sscanf(line, "seen %d", &n) == 1) seen = n;
        else if (sscanf(line, "served %d", &n) == 1) served = n;
        else if (sscanf(line, "volume %lf", &v) == 1) sound_volume = v;
        else if (!strncmp(line, "page ", 5) && same_dyes) {
            Page p = {0};
            char *b1 = strchr(line, '|'), *b2 = b1 ? strchr(b1 + 1, '|') : NULL, *b3 = b2 ? strchr(b2 + 1, '|') : NULL;
            if (!b3 || sscanf(line + 5, "%f %f %f %f", &p.best, &p.col.r, &p.col.g, &p.col.b) != 4) continue;
            *b2 = *b3 = 0;
            int idx = -1;                              // the page belongs to the colour of that name
            for (int i = 0; i < ncat; i++) if (!strcmp(cat[i].name, b1 + 1)) idx = i;
            if (idx < 0) continue;
            snprintf(p.recipe, sizeof p.recipe, "%s", b2 + 1);
            for (char *q = strtok(b3 + 1, ";"); q && p.nst < MAXSTEPS; q = strtok(NULL, ";")) {
                Step t = {{0}, 0, 0};
                if (*q == 'L') t.lye = 1;
                else {
                    int s[6];
                    float du;
                    if (sscanf(q, "%d,%d,%d,%d,%d,%d@%f", &s[0], &s[1], &s[2], &s[3], &s[4], &s[5], &du) != 7) continue;
                    for (int d = 0; d < NDYES && d < 6; d++) t.sp[d] = (unsigned char)s[d];
                    t.dur = du;
                }
                p.st[p.nst++] = t;
            }
            book[idx] = p;
        }
    }
    fclose(f);
    free(text_in);
    if (coins < 10) coins = 10;            // never stuck without dye money
    if (today > PER_DAY) today = PER_DAY;
}

static Font load_font(const char *name, int px) {
    char path[PATH_MAX];
    const char *dirs[] = {GetApplicationDirectory(), "./", NULL};
    for (int i = 0; dirs[i]; i++) {
        snprintf(path, sizeof path, "%sassets/%s", dirs[i], name);
        if (FileExists(path)) {
            Font f = LoadFontEx(path, px, NULL, 0);
            GenTextureMipmaps(&f.texture);
            SetTextureFilter(f.texture, TEXTURE_FILTER_TRILINEAR);
            return f;
        }
    }
    return GetFontDefault();
}

// the bot: for every colour, the simplest vat (fewest spoons, up to 3 dyes) and how near
// a cloth held in it for 6 seconds gets
static int check_catalogue(void) {
    int bad = 0;
    for (int k = 0; k < ncat; k++) {
        float bestm = -1;
        int bestsp[NDYES] = {0}, bestn = 99, c[NDYES] = {0};
        while (next_vat(c)) {
            if (!vat_ok(c)) continue;
            A3 f = scale(vat_of(c), 1 - expf(-6 / TAU));
            float e = delta_e(f, cat[k].col), m = 1 - (e - 3) / 27;
            if (m > 1) m = 1;
            int total = spoons_of(c);
            if (m > bestm + 1e-4f || (m >= bestm - 1e-4f && total < bestn)) { bestm = m; bestn = total; memcpy(bestsp, c, sizeof c); }
        }
        char r[160] = "";
        for (int d = 0; d < NDYES; d++)
            if (bestsp[d]) { size_t l = strlen(r); snprintf(r + l, sizeof r - l, "%s%s %d", l ? " + " : "", dyes[d].name, bestsp[d]); }
        printf("%-14s %3d%%  %s\n", cat[k].name, (int)(bestm * 100 + 0.5f), r);
        if (bestm < 0.995f) bad++;
    }
    printf("%d of %d colours can't be made to 100%% with one vat held 6 seconds\n", bad, ncat);
    for (int dd = 1; dd <= 4; dd++) {                // what each day's dyes can be asked for
        int saved_day = day, n = 0;
        day = dd;
        for (int i = 0; i < ncat; i++) n += makeable(i);
        day = saved_day;
        printf("day %d: %d colours can be ordered\n", dd, n);
    }
    const char *firsts[] = {"pale blue", "pale green", "pale red"};
    for (int i = 0; i < 3; i++) if (find_colour(firsts[i]) < 0) { printf("missing tutorial colour %s\n", firsts[i]); bad++; }
    return bad != 0;
}

static void new_game(void) {
    memset(book, 0, sizeof book);
    coins = 30;
    served = today = day_earned = seen = 0;
    day = 1;
    started = 1;
    show_book = show_dayend = 0;
    screen_title = 0;
    vat = (A3){0, 0, 0};
    memset(spoons, 0, sizeof spoons);
    new_order();
    save();
}

static double saved_at;
static int quit_now;

#ifdef __EMSCRIPTEN__
EM_JS(int, page_w, (void), { return Math.round(window.innerWidth * (window.devicePixelRatio || 1)); });
EM_JS(int, page_h, (void), { return Math.round(window.innerHeight * (window.devicePixelRatio || 1)); });
EM_JS(void, page_fit, (void), {
    var c = document.getElementById("canvas");
    c.style.width = window.innerWidth + "px";
    c.style.height = window.innerHeight + "px";
});
#endif

static void frame(void) {
#ifdef __EMSCRIPTEN__
    {
        int w = page_w(), h = page_h();
        if (w != GetScreenWidth() || h != GetScreenHeight()) SetWindowSize(w, h);
        page_fit();
    }
#endif
    float dt = GetFrameTime();
    if (dt > 0.1f) dt = 0.1f;
    gclock += dt;
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
    float k = fminf(sw / CW, sh / CH), ox = (sw - CW * k) / 2, oy = (sh - CH * k) / 2;
    Vector2 m = GetMousePosition();
    mouse = (Vector2){(m.x - ox) / k, (m.y - oy) / k};

    if (IsKeyPressed(KEY_M)) { sound_volume = sound_volume > 0 ? 0 : 0.5; SetMasterVolume((float)sound_volume); }
    if (screen_title) {
        if (IsKeyPressed(KEY_ENTER)) { screen_title = 0; if (!started) { started = 1; new_order(); } }
#ifndef __EMSCRIPTEN__
        if (IsKeyPressed(KEY_ESCAPE)) quit_now = 1;
#endif
    } else if (show_dayend) {
        if (IsKeyPressed(KEY_ENTER)) new_day();
    } else {
        if (IsKeyPressed(KEY_ESCAPE)) { if (show_book) show_book = 0; else { screen_title = 1; save(); } }
        if (IsKeyPressed(KEY_N)) { show_book = !show_book; book_sel = order; }
        if (show_book && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !CheckCollisionPointRec(mouse, (Rectangle){30, 24, CW - 60, CH - 48})) show_book = 0;
        int want_dip = !delivered && !show_book && (IsKeyDown(KEY_SPACE) ||
                       (IsMouseButtonDown(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mouse, vat_area)));
        if (want_dip && !dipping) { dipping = 1; dip_t = 0; fab_start = fab; play(S_HIT, 1.6); }
        if (!want_dip && dipping) { dipping = 0; end_dip(); lifted_t = gclock; }
        if (dipping) {
            dip_t += dt;
            fab = add(fab_start, scale(vat, 1 - expf(-dip_t / TAU)));
            if (gclock - trail_t > 0.05 && ntrail < MAXTRAIL) { trail[ntrail++] = lab(fab); trail_t = gclock; }
        }
        if (IsKeyPressed(KEY_ENTER) && !show_book) { if (delivered) next_customer(); else deliver(); }
    }
    if (started && gclock - saved_at > 20) { save(); saved_at = gclock; }

    // drawn straight onto the screen at its own resolution, the 1100x680 layout scaled to fit
    BeginDrawing();
    ClearBackground(BG);
    BeginMode2D((Camera2D){{ox, oy}, {0, 0}, 0, k});
    if (screen_title) draw_title();
    else draw();
    EndMode2D();
    EndDrawing();
}

int main(int argc, char **argv) {
    srand((unsigned)time(NULL) ^ (unsigned)getpid());
    save_init();
    make_catalogue();
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--reset")) {
            if (remove(save_path) == 0) printf("progress reset: %s removed\n", save_path);
            else printf("nothing to reset: %s doesn't exist\n", save_path);
            return 0;
        }
        if (!strcmp(argv[i], "--colours")) {         // the catalogue, for checking
            for (int k = 0; k < ncat; k++) {
                Lab l = lab(cat[k].col);
                Color c = shade(cat[k].col);
                printf("%2d  #%02x%02x%02x  L%3.0f a%4.0f b%4.0f  %s\n", k, c.r, c.g, c.b, l.L, l.a, l.b, cat[k].name);
            }
            return 0;
        }
        if (!strcmp(argv[i], "--check")) return check_catalogue();
        if (!strcmp(argv[i], "--demo")) {            // a save part way in, for screenshots
            day = 3; started = 1; served = 12; coins = 64;
            for (int k = 0; k < ncat; k++) {
                if (!makeable(k) || k % 3 == 1) continue;
                Page *pg = &book[k];
                float t = k % 4 ? 6.0f : 3.0f;
                A3 v = vat_of(cat[k].sp);
                pg->col = scale(v, 1 - expf(-t / TAU));
                float e = delta_e(pg->col, cat[k].col);
                pg->best = fminf(1, 1 - (e - 3) / 27);
                if (pg->best < 0.8f) pg->best = 0.8f;
                pg->nst = 1;
                for (int d = 0; d < NDYES; d++) pg->st[0].sp[d] = (unsigned char)cat[k].sp[d];
                pg->st[0].dur = t;
                char r[160] = "";
                for (int d = 0; d < NDYES; d++)
                    if (cat[k].sp[d]) { size_t l = strlen(r); snprintf(r + l, sizeof r - l, "%s%s %d", l ? " + " : "", dyes[d].name, cat[k].sp[d]); }
                snprintf(pg->recipe, sizeof pg->recipe, "%s, %.1fs", r, t);
            }
            save();
            printf("demo save written to %s\n", save_path);
            return 0;
        }
        printf("usage: %s [--reset] [--colours] [--check]\n", argv[0]);
        return 0;
    }
    load();
    SetTraceLogLevel(LOG_ERROR);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
    InitWindow(CW, CH, "Dyer's Notebook");
    SetExitKey(KEY_NULL);
    font = load_font("DejaVuSansMono.ttf", 96);
    bold = load_font("DejaVuSansMono-Bold.ttf", 96);
    sound_open();
    make_wheel();
    if (started) { if (seen > 0) seen--; new_order(); }   // the same customer comes back in
    else order = find_colour("pale blue") >= 0 ? find_colour("pale blue") : 0;   // something to show behind the title
#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop(frame, 0, 1);
#else
    SetTargetFPS(60);
    while (!WindowShouldClose() && !quit_now) frame();
#endif
    save();
    sound_close();
    CloseWindow();
    return 0;
}
