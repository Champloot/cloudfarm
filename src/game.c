// chain: a typing game. A long path snakes across the screen to your house;
// a chain of animals crawls along it. Type an animal to take it out of the
// chain - that's the only way. What you type in a row, quickly, can make a
// combo: three of a kind (beasts, birds, fish, bugs, others), or a secret -
// animals that belong together, like the swan, the crayfish and the pike.
// Secrets you find go in your book.

#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <locale.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "screen.h"
#include "sound.h"
#include "words.h"

static double gclock;                  // seconds of play
#define WLEN 24

// ---------------------------------------------------------------- typing

static char buf[WLEN + 8];
static int blen;
static double typo_until;
static char msg[120];
static double msg_until;

static double frand_(void) { return rand() / ((double)RAND_MAX + 1); }
static void clear_buf(void) { blen = 0; buf[0] = '\0'; }
static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_until = gclock + 4;
}

// ---------------------------------------------------------------- kinds and combos
//
// Only typing takes an animal out of the chain. What you type in a row,
// quickly (each word within COMBO_SECS of the last, no typo between), can
// make a combo:
//   three of a kind: a pack of beasts, a flock of birds, a school of fish,
//   a swarm of bugs, a nest of others - each does something;
//   a secret: animals that belong together - a fable, a rhyme. You find
//   them by knowing, or by chance; found ones go in your book.

static const char *const KIND_NAME[NKINDS] = {"beasts", "birds", "fish", "bugs", "others"};
static int kind_pair(int k) { return k == K_BIRD ? B_BLUE : k == K_FISH ? B_GREY : k == K_BUG ? B_GREEN : k == K_OTHER ? B_PURPLE : B_ORANGE; }

enum { E_STOP, E_SLOW, E_BACK, E_FRONT, E_KIND, E_ROW };
typedef struct { const char *name, *what; int effect; double arg; } Effect;
static const Effect TRIPLES[NKINDS] = {         // three of a kind in a row
    {"a pack", "the chain rolls back", E_BACK, 1.5},
    {"a flock", "the chain stands still", E_STOP, 2},
    {"a school", "the chain goes slow", E_SLOW, 4},
    {"a swarm", "the two nearest your house are gone", E_FRONT, 2},
    {"a nest", "the chain stands still", E_STOP, 2},
};
typedef struct { const char *name, *what; const char *members[6]; int effect; double arg; } Combo;
static const Combo COMBOS[] = {
    {"the swan, the crayfish and the pike", "they pull three ways: the chain stands still", {"swan", "crayfish", "pike"}, E_STOP, 5},
    {"the crow and the fox", "the fox gets the cheese: the three nearest your house are gone", {"crow", "fox"}, E_FRONT, 3},
    {"the tortoise and the hare", "slow and steady: the chain goes at half speed", {"tortoise", "hare"}, E_SLOW, 8},
    {"the ant and the grasshopper", "winter comes: every bug on the path is gone", {"ant", "grasshopper"}, E_KIND, K_BUG},
    {"the owl and the pussy-cat", "they sail away: the chain rolls back", {"owl", "cat"}, E_BACK, 3},
    {"the lion and the mouse", "the mouse gnaws the net: the five nearest your house are gone", {"lion", "mouse"}, E_FRONT, 5},
    {"the old lady who swallowed a fly", "she swallows the whole front row", {"fly", "spider", "bird", "cat", "dog"}, E_ROW, 0},
};
#define NCOMBOS ((int)(sizeof COMBOS / sizeof *COMBOS))
#define COMBO_SECS 3.5
static int found[32];                  // secrets found, saved

static int animal_index(const char *w) {
    for (int i = 0; i < NANIMALS; i++) if (!strcmp(ANIMALS[i].word, w)) return i;
    return -1;
}
static int combo_size(const Combo *c) { int n = 0; while (n < 6 && c->members[n]) n++; return n; }
static int found_count(void) { int n = 0; for (int i = 0; i < NCOMBOS; i++) n += found[i]; return n; }

// ---------------------------------------------------------------- levels

typedef struct { const char *title, *hint; int count; double speed, intro, combo_chance; } Level;
static const Level LEVELS[] = {
    {"the path", "type an animal to take it out of the chain. three of a kind in a row, quickly, do something.",
     30, 2.5, 0.3, 0.15},
    {"faster", "some animals belong together: type them one after another and see. found ones go in your book.",
     45, 3.2, 0.35, 0.2},
    {"faster still", "a gap stops everything in front of it, until the back closes it.",
     60, 4.0, 0.4, 0.2},
};
#define NLEVELS ((int)(sizeof LEVELS / sizeof *LEVELS))
static int solved[32];                 // saved

// ---------------------------------------------------------------- the chain

#define MAXB 96
#define CONNECT 2                      // a path's turn down to the next row, in columns
typedef struct { int on, len, kind; double s; char word[WLEN]; } Bead;   // s: its front, along the path

enum { PLAY, WON, LOST };
static struct {
    int level, state, book;
    Bead b[MAXB]; int n;               // front (nearest your house) first
    int spawned, caught, gone, combos;
    double stop_until, slow_until, back_until, back_speed;
    struct { int animal; double at; } typed[8]; int nt;   // what you typed in a row
    const char *pending[8]; int npend;  // animals that come next (a secret slipped in)
    char flash[120]; double flash_at;   // the last combo, big
} g;

// the path: rows from the top, left to right, then right to left ...
static int path_top(void) { return 4; }
static int path_rows(void) { return (H - 9 - path_top()) / 2; }
static int path_x0(void) { return 2; }
static int path_x1(void) { return W - 3; }
static int row_len(void) { return path_x1() - path_x0() + 1; }
static int path_per(void) { return row_len() + CONNECT; }
static double path_len(void) { return path_rows() * path_per() - CONNECT - 6; }   // 6: your house
static double back_of(const Bead *b) { return b->s - b->len; }
static int bead_row(const Bead *b) {
    int r = (int)floor((b->s - b->len / 2.0) / path_per());
    return r < 0 ? 0 : r >= path_rows() ? path_rows() - 1 : r;
}

static int on_path(const char *w) {
    for (int i = 0; i < g.n; i++) if (!strcmp(g.b[i].word, w)) return 1;
    for (int i = 0; i < g.npend; i++) if (!strcmp(g.pending[i], w)) return 1;
    return 0;
}

// now and then a secret's animals come in together, in any order
static void maybe_slip_in_a_secret(void) {
    if (g.npend || frand_() >= LEVELS[g.level].combo_chance) return;
    for (int tries = 0; tries < 10; tries++) {
        const Combo *c = &COMBOS[rand() % NCOMBOS];
        int n = combo_size(c), clash = 0;
        for (int i = 0; i < n; i++) clash |= on_path(c->members[i]);
        if (clash) continue;
        for (int i = 0; i < n; i++) g.pending[g.npend++] = c->members[i];
        for (int i = n - 1; i > 0; i--) { int j = rand() % (i + 1); const char *t = g.pending[i]; g.pending[i] = g.pending[j]; g.pending[j] = t; }
        return;
    }
}

static void spawn(double front) {                  // a new one at the back
    if (g.n >= MAXB) return;
    maybe_slip_in_a_secret();
    const char *w = NULL;
    if (g.npend) {
        w = g.pending[0];
        memmove(g.pending, g.pending + 1, sizeof g.pending[0] * (size_t)--g.npend);
    } else
        for (int tries = 0; tries < 200; tries++) {
            w = ANIMALS[rand() % NANIMALS].word;
            if (strlen(w) <= 8 && !on_path(w)) break;
        }
    int ai = animal_index(w);
    Bead *b = &g.b[g.n++];
    memset(b, 0, sizeof *b);
    snprintf(b->word, WLEN, "%s", w);
    b->on = 1;
    b->len = (int)strlen(w) + 2;
    b->kind = ai >= 0 ? ANIMALS[ai].kind : K_BEAST;
    b->s = front;
    g.spawned++;
}

static void compact(void) {
    int k = 0;
    for (int i = 0; i < g.n; i++) if (g.b[i].on) g.b[k++] = g.b[i];
    g.n = k;
}

static int touching(int i) { return i + 1 < g.n && back_of(&g.b[i]) - g.b[i + 1].s < 0.05; }   // i and the one behind it

// what a combo does
static void effect(int e, double arg) {
    const Level *L = &LEVELS[g.level];
    switch (e) {
    case E_STOP: g.stop_until = fmax(g.stop_until, gclock + arg); break;
    case E_SLOW: g.slow_until = fmax(g.slow_until, gclock + arg); break;
    case E_BACK: g.back_until = gclock + arg; g.back_speed = 2.5 * L->speed; break;
    case E_FRONT: for (int i = 0; i < g.n && i < (int)arg; i++) { g.b[i].on = 0; g.gone++; } break;
    case E_KIND: for (int i = 0; i < g.n; i++) if (g.b[i].kind == (int)arg) { g.b[i].on = 0; g.gone++; } break;
    case E_ROW: {
        int r = g.n ? bead_row(&g.b[0]) : -1;
        for (int i = 0; i < g.n; i++) if (bead_row(&g.b[i]) == r) { g.b[i].on = 0; g.gone++; }
        break;
    }
    }
    compact();
}

// you typed an animal: does what you typed in a row make a combo?
static void check_combo(void) {
    for (int c = 0; c < NCOMBOS; c++) {            // a secret: its animals, the last ones you typed, any order
        int n = combo_size(&COMBOS[c]);
        if (g.nt < n) continue;
        int all = 1;
        for (int m = 0; m < n && all; m++) {
            int here = 0;
            for (int k = g.nt - n; k < g.nt; k++) if (!strcmp(ANIMALS[g.typed[k].animal].word, COMBOS[c].members[m])) here = 1;
            all = here;
        }
        if (!all) continue;
        int fresh = !found[c];
        found[c] = 1;
        snprintf(g.flash, sizeof g.flash, "%s%s! %s", fresh ? "a secret: " : "", COMBOS[c].name, COMBOS[c].what);
        g.flash_at = gclock;
        g.combos++;
        g.nt = 0;
        play(S_CATCH, 0.7); play(S_CATCH, 1.5);
        effect(COMBOS[c].effect, COMBOS[c].arg);
        return;
    }
    if (g.nt >= 3) {                               // three of a kind
        int k = ANIMALS[g.typed[g.nt - 1].animal].kind;
        if (ANIMALS[g.typed[g.nt - 2].animal].kind == k && ANIMALS[g.typed[g.nt - 3].animal].kind == k) {
            snprintf(g.flash, sizeof g.flash, "%s of %s! %s", TRIPLES[k].name, KIND_NAME[k], TRIPLES[k].what);
            g.flash_at = gclock;
            g.combos++;
            g.nt = 0;
            play(S_CATCH, 1.3);
            effect(TRIPLES[k].effect, TRIPLES[k].arg);
        }
    }
}

static void start(int level) {
    memset(&g, 0, sizeof g);
    g.level = level;
    g.state = PLAY;
    msg[0] = '\0';
    clear_buf();
}

static void tick(double dt) {
    if (g.state != PLAY || g.book) return;
    const Level *L = &LEVELS[g.level];
    double P = path_len(), v = L->speed;
    if ((g.n == 0 || g.b[0].s < L->intro * P) && g.spawned < L->count) v *= 10;   // it rolls in fast at first
    if (gclock < g.slow_until) v *= 0.5;
    if (g.nt && gclock - g.typed[g.nt - 1].at > COMBO_SECS) g.nt = 0;   // too slow: the run is over
    if (gclock < g.back_until) {                   // back: the whole chain rolls back
        for (int i = 0; i < g.n; i++) g.b[i].s = fmax(g.b[i].s - g.back_speed * dt, (double)g.b[i].len);
    } else if (gclock >= g.stop_until) {           // the back part is pushed; in front of a gap it waits
        int first = g.n - 1;
        while (first > 0 && touching(first - 1)) first--;
        for (int i = first; i < g.n; i++) g.b[i].s += v * dt;
    }
    for (int i = g.n - 2; i >= 0; i--) {           // nothing overlaps: the back pushes the front on
        double min = g.b[i + 1].s + g.b[i].len;
        if (g.b[i].s < min) g.b[i].s = min;
    }
    if (g.spawned < L->count && (g.n == 0 || back_of(&g.b[g.n - 1]) >= 0))
        spawn(g.n ? back_of(&g.b[g.n - 1]) : 0);
    if (g.n && g.b[0].s >= P) {
        g.state = LOST;
        say("the %s got into your house. retry", g.b[0].word);
        play(S_HIT, 1);
    } else if (!g.n && g.spawned >= L->count) {
        g.state = WON;
        solved[g.level] = 1;
        say("solved! %d typed, %d combos", g.caught, g.combos);
        play(S_CATCH, 1.4);
    }
}

// ---------------------------------------------------------------- what you type

enum { T_WORD, T_BOOK, T_RETRY, T_NEXT, T_PREV };
typedef int (*TargetFn)(const char *s, int kind, int arg, void *ctx);

static int targets(TargetFn f, void *ctx) {
    if (f("book", T_BOOK, 0, ctx)) return 1;
    if (g.book) return 0;
    if (f("retry", T_RETRY, 0, ctx)) return 1;
    if (g.state != PLAY) {
        if (g.level + 1 < NLEVELS && (g.state == WON || solved[g.level]) && f("next", T_NEXT, 0, ctx)) return 1;
        if (g.level > 0 && f("prev", T_PREV, 0, ctx)) return 1;
        return 0;
    }
    for (int i = 0; i < g.n; i++) if (back_of(&g.b[i]) > -0.5 && f(g.b[i].word, T_WORD, i, ctx)) return 1;
    return 0;
}

typedef struct { const char *p; int kind, arg; } Hit;
static int prefix_fn(const char *s, int kind, int arg, void *ctx) { (void)kind; (void)arg; const char *p = ((Hit *)ctx)->p; return !strncmp(s, p, strlen(p)); }
static int longer_fn(const char *s, int kind, int arg, void *ctx) { (void)kind; (void)arg; const char *p = ((Hit *)ctx)->p; return strlen(s) > strlen(p) && !strncmp(s, p, strlen(p)); }
static int exact_fn(const char *s, int kind, int arg, void *ctx) {
    Hit *h = ctx;
    if (strcmp(s, h->p)) return 0;
    h->kind = kind; h->arg = arg;
    return 1;
}

static void act(int kind, int arg) {
    switch (kind) {
    case T_WORD: {                                 // out of the chain: a gap
        int ai = animal_index(g.b[arg].word);
        if (g.nt && gclock - g.typed[g.nt - 1].at > COMBO_SECS) g.nt = 0;
        if (g.nt == 8) { memmove(g.typed, g.typed + 1, sizeof g.typed[0] * 7); g.nt = 7; }
        g.typed[g.nt].animal = ai >= 0 ? ai : 0;
        g.typed[g.nt].at = gclock;
        g.nt++;
        g.b[arg].on = 0;
        compact();
        g.caught++;
        play(S_CATCH, 1);
        check_combo();
        break;
    }
    case T_BOOK: g.book = !g.book; break;
    case T_RETRY: start(g.level); return;
    case T_NEXT: start(g.level + 1); return;
    case T_PREV: start(g.level - 1); return;
    }
    clear_buf();
}

static void complete(void) {
    Hit h = {buf, -1, -1};
    if (targets(exact_fn, &h)) act(h.kind, h.arg);
}

static void key(int ch) {
    if (ch == 27) { if (g.book) g.book = 0; else quit = 1; clear_buf(); return; }
    if (ch == 127 || ch == 8) { if (blen) buf[--blen] = '\0'; return; }
    if (ch == 23 || ch == 21) { clear_buf(); return; }
    if (ch == '\n' || ch == '\r') { if (blen) complete(); return; }
    if (ch < 32 || ch > 126 || blen >= WLEN + 6) return;
    ch = tolower(ch);
    if (ch == ' ' && blen == 0) return;
    buf[blen] = (char)ch;
    buf[blen + 1] = '\0';
    if (!targets(prefix_fn, &(Hit){buf, 0, 0})) {  // a typo: the letter doesn't go in, and the run is over
        buf[blen] = '\0';
        typo_until = gclock + 0.2;
        if (g.nt > 1) say("a typo: the run is broken");
        g.nt = 0;
        play(S_TYPO, 1);
        return;
    }
    blen++;
    play(S_KEY, 1 + 0.05 * (blen < 12 ? blen : 12));
    if (!targets(longer_fn, &(Hit){buf, 0, 0})) complete();
}

// ---------------------------------------------------------------- drawing

static void draw_book(void) {
    char s[200];
    int y = 4;
    snprintf(s, sizeof s, "your book: %d of %d secrets found      (book or esc: close)", found_count(), NCOMBOS);
    put(y, 4, s, A_BOLD);
    y += 2;
    for (int c = 0; c < NCOMBOS; c++) {
        if (found[c]) {
            put(y, 6, COMBOS[c].name, COLOR_PAIR(C_GOLD) | A_BOLD);
            char m[80] = "";
            for (int i = 0; i < combo_size(&COMBOS[c]); i++) { strcat(m, i ? " + " : ""); strcat(m, COMBOS[c].members[i]); }
            put(y + 1, 8, m, A_BOLD);
            put(y + 1, 10 + (int)strlen(m), COMBOS[c].what, DIM);
        } else {
            snprintf(s, sizeof s, "? %d animals that belong together", combo_size(&COMBOS[c]));
            put(y, 6, s, DIM);
        }
        y += found[c] ? 3 : 2;
    }
    y += 1;
    put(y++, 4, "three of a kind in a row, quickly:", A_BOLD);
    for (int k = 0; k < NKINDS; k++) {
        fill_box(y, 6, 8, 1, kind_pair(k), KIND_NAME[k]);
        snprintf(s, sizeof s, "%s: %s", TRIPLES[k].name, TRIPLES[k].what);
        put(y++, 16, s, DIM);
    }
}

static void draw(void) {
    clear_screen();
    if (W < 90 || H < 27) { put(0, 0, "make the window bigger, please", A_BOLD); return; }
    const Level *L = &LEVELS[g.level];
    char s[200];
    snprintf(s, sizeof s, "chain   level %d of %d: %s", g.level + 1, NLEVELS, L->title);
    put(1, 2, s, A_BOLD);
    int x = (int)strlen(s) + 4;
    for (int i = 0; i < NLEVELS; i++) {
        snprintf(s, sizeof s, "%d%s", i + 1, solved[i] ? "★" : "·");
        putu(1, x, s, i == g.level ? A_BOLD | A_UNDERLINE : solved[i] ? COLOR_PAIR(C_GOLD) | A_BOLD : DIM);
        x += 5;
    }
    snprintf(s, sizeof s, "secrets %d/%d (book)", found_count(), NCOMBOS);
    put(1, W - 2 - (int)strlen(s), s, COLOR_PAIR(C_GOLD));
    put(2, 2, L->hint, DIM);
    if (g.book) { draw_book(); goto input; }

    // the path, and your house at its end
    int top = path_top(), R = path_rows(), per = path_per();
    for (int r = 0; r < R; r++) {
        int y = top + r * 2;
        hline(y, path_x0(), row_len(), "·", COLOR_PAIR(C_TRACK));
        if (r + 1 < R) put(y + 1, r % 2 == 0 ? path_x1() : path_x0(), "|", COLOR_PAIR(C_TRACK));
    }
    fill_box(top + (R - 1) * 2, (R - 1) % 2 == 0 ? path_x1() - 5 : path_x0(), 6, 1, B_HOME, "home");

    // the chain: each animal in the row where its middle is; at a turn it goes round the corner
    for (int i = g.n - 1; i >= 0; i--) {
        Bead *b = &g.b[i];
        if (back_of(b) < -0.5) continue;           // not on the path yet
        int row = bead_row(b);
        double ub = back_of(b) - row * per, uf = b->s - row * per;
        double fl = row % 2 == 0 ? path_x0() + ub : path_x1() - uf + 1;   // its left edge, in columns
        int left = (int)floor(fl), y = top + row * 2, pair = kind_pair(b->kind), n = (int)strlen(b->word);
        draw_dx = (float)(fl - left);
        for (int c = 0; c < b->len - 1; c++)       // a gap of one between them
            if (left + c >= path_x0() && left + c <= path_x1()) cell(y, left + c, ' ', COLOR_PAIR(pair));
        int mine = g.state == PLAY && blen && !strncmp(b->word, buf, (size_t)blen) ? blen : 0;
        for (int c = 0; c < n; c++) {
            int cx = left + c + (b->len - 1 - n) / 2;
            if (cx < path_x0() || cx > path_x1()) continue;
            char cc[2] = {b->word[c], 0};
            put(y, cx, cc, c < mine ? COLOR_PAIR(B_HIT) | A_BOLD : COLOR_PAIR(pair) | A_BOLD);
        }
        draw_dx = 0;
    }

    // your run, and how long it lasts; the last combo; a secret you know that's on the path
    int y = top + R * 2;
    put(y, 2, "in a row:", A_BOLD);
    x = 12;
    for (int k = 0; k < g.nt; k++) {
        const Animal *a = &ANIMALS[g.typed[k].animal];
        fill_box(y, x, (int)strlen(a->word) + 2, 1, kind_pair(a->kind), a->word);
        x += (int)strlen(a->word) + 3;
    }
    if (g.nt) {
        double left = COMBO_SECS - (gclock - g.typed[g.nt - 1].at);
        int n = (int)lround(10 * fmax(0, left) / COMBO_SECS);
        for (int i = 0; i < 10; i++) putu(y, x + 1 + i, i < n ? "■" : "·", i < n ? COLOR_PAIR(C_GOLD) | A_BOLD : DIM);
    }
    snprintf(s, sizeof s, "typed %d   combos %d   to come %d   %s", g.caught, g.combos, L->count - g.spawned,
             gclock < g.stop_until ? "stopped" : gclock < g.back_until ? "rolling back" : gclock < g.slow_until ? "slow" : "");
    put(y, W - 2 - (int)strlen(s), s, DIM);
    if (g.flash[0] && gclock - g.flash_at < 4) put(y + 1, 2, g.flash, COLOR_PAIR(C_GOLD) | A_BOLD);
    else
        for (int c = 0; c < NCOMBOS; c++) {        // one you know, all on the path now
            if (!found[c]) continue;
            int all = 1;
            for (int m = 0; m < combo_size(&COMBOS[c]); m++) {
                int here = 0;
                for (int i = 0; i < g.n; i++) if (back_of(&g.b[i]) > -0.5 && !strcmp(g.b[i].word, COMBOS[c].members[m])) here = 1;
                all &= here;
            }
            if (all) { snprintf(s, sizeof s, "on the path: %s", COMBOS[c].name); put(y + 1, 2, s, COLOR_PAIR(C_MANA) | A_BOLD); break; }
        }
    {                                              // the kinds
        int lx = 2;
        for (int k = 0; k < NKINDS; k++) { fill_box(y + 2, lx, 8, 1, kind_pair(k), KIND_NAME[k]); lx += 9; }
        put(y + 2, lx + 1, "three of a kind in a row, quickly: a combo", DIM);
    }
    if (msg[0] && g.state != PLAY) put(y + 3, 2, msg, g.state == LOST ? COLOR_PAIR(C_DANGER) | A_BOLD : COLOR_PAIR(C_GOLD) | A_BOLD);
    if (g.state != PLAY)
        put(y + 4, 2, g.state == WON ? (g.level + 1 < NLEVELS ? "next / retry" : "all done! retry / prev") : "retry", A_BOLD);

input:;
    int iy = H - 1;
    put(iy, 1, ">", A_BOLD);
    put(iy, 3, buf, gclock < typo_until ? COLOR_PAIR(C_TYPO) | A_BOLD | A_REVERSE : COLOR_PAIR(C_TYPED) | A_BOLD);
    const char *hint = "type the animals  ·  book: your secrets  ·  ctrl +/-: text size  ·  esc: quit";
    if (gclock < msg_until && g.state == PLAY) hint = msg;
    int hl = 0;
    for (const char *q = hint; *q; q++) hl += (*q & 0xc0) != 0x80;   // letters, not bytes
    int hx = W - hl - 1;
    if (hx < 3 + blen + 3) hx = 3 + blen + 3;
    putu(iy, hx, hint, DIM);
    cursor_y = iy;
    cursor_x = 3 + blen;
}

// ---------------------------------------------------------------- save

static char save_path[PATH_MAX];

static void save_init(void) {
    const char *env = getenv("CHAIN_SAVE");
    if (env) { snprintf(save_path, sizeof save_path, "%s", env); return; }
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    char dir[PATH_MAX - 16];               // room for "/save"
    if (xdg && *xdg) snprintf(dir, sizeof dir, "%s/chain", xdg);
    else snprintf(dir, sizeof dir, "%s/.local/share/chain", home ? home : ".");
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
    for (int i = 0; i < 32; i++) if (solved[i]) fprintf(f, "solved %d\n", i);
    for (int i = 0; i < 32; i++) if (found[i]) fprintf(f, "found %d\n", i);
    fprintf(f, "font %d\nvolume %.2f\n", font_px, sound_volume);
    fclose(f);
}

static void load(void) {
    FILE *f = fopen(save_path, "r");
    if (!f) return;
    char line[128];
    int n;
    double v;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "solved %d", &n) == 1 && n >= 0 && n < 32) solved[n] = 1;
        else if (sscanf(line, "found %d", &n) == 1 && n >= 0 && n < 32) found[n] = 1;
        else if (sscanf(line, "font %d", &n) == 1) font_px = n;
        else if (sscanf(line, "volume %lf", &v) == 1) sound_volume = v;
    }
    fclose(f);
}

// ---------------------------------------------------------------- main

static void on_signal(int sig) { (void)sig; quit = 1; }

int main(int argc, char **argv) {
    setlocale(LC_ALL, "");
    setlocale(LC_NUMERIC, "C");
    const char *seed = getenv("CHAIN_SEED");
    srand(seed ? (unsigned)atoi(seed) : (unsigned)time(NULL) ^ (unsigned)getpid());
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
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    screen_open("chain");
    sound_open();
    int level = 0;                                 // the first one not solved
    while (level < NLEVELS - 1 && solved[level]) level++;
    start(level);
    double last = GetTime();
    while (!quit && !WindowShouldClose()) {
        double now = GetTime(), dt = now - last;
        last = now;
        if (dt > 0.1) dt = 0.1;
        if (IsWindowResized()) screen_size();
        read_keys();
        gclock += dt;
        tick(dt);
        draw();
        screen_paint();
    }
    save();
    sound_close();
    CloseWindow();
    return 0;
}
