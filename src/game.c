// chain: a typing game like a marble shooter (Zuma). A long path snakes
// across the screen to your house; a chain of animals crawls along it. You
// hold an animal: type the word of one on the path and yours goes into the
// chain in front of it. Three in a row of a colour (or three birds, or
// three fish) pop. Two animals from a fable side by side: a secret.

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

static void clear_buf(void) { blen = 0; buf[0] = '\0'; }
static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_until = gclock + 4;
}

// ---------------------------------------------------------------- the rules
//
// You hold an animal (and see the next one; space swaps them). Type the word
// of an animal on the path: yours flies there and goes into the chain just
// in front of it (on your house's side). Three or more in a row of one
// colour pop - or three birds, or three fish. A pop leaves a gap; if the two
// across it match, the front part is pulled back, and when it meets the
// back they may pop too: a chain reaction. Two secrets: put the right two
// animals side by side and something happens; found ones go in your book.

enum { CL_ORANGE, CL_BLUE, CL_GREY, NCOLOURS };
static const char *const COLOUR_NAME[NCOLOURS] = {"orange", "blue", "grey"};
static int colour_pair(int c) { return c == CL_ORANGE ? B_ORANGE : c == CL_BLUE ? B_BLUE : B_GREY; }

enum { E_STOP, E_SLOW, E_BACK, E_FRONT };
typedef struct { const char *name, *what; const char *a, *b; int effect; double arg; } Secret;
static const Secret SECRETS[] = {
    {"the crow and the fox", "the fox gets the cheese: the three nearest your house are gone", "crow", "fox", E_FRONT, 3},
    {"the tortoise and the hare", "slow and steady: the chain goes at half speed", "tortoise", "hare", E_SLOW, 8},
};
#define NSECRETS ((int)(sizeof SECRETS / sizeof *SECRETS))
static int found[32];                  // secrets found, saved

static int found_count(void) { int n = 0; for (int i = 0; i < NSECRETS; i++) n += found[i]; return n; }

// ---------------------------------------------------------------- levels

typedef struct { const char *title, *hint; int count; double speed, intro; } Level;
static const Level LEVELS[] = {
    {"the path", "type an animal on the path: yours goes in front of it. three of a colour in a row pop.",
     30, 2.0, 0.3},
    {"birds and fish", "three birds in a row pop too, and three fish. space swaps what you hold.",
     45, 2.6, 0.35},
    {"faster", "a pop leaves a gap; if the two across it match, they come together: another pop.",
     60, 3.2, 0.4},
};
#define NLEVELS ((int)(sizeof LEVELS / sizeof *LEVELS))
static int solved[32];                 // saved

// ---------------------------------------------------------------- the chain

#define MAXB 128
#define CONNECT 2                      // a path's turn down to the next row, in columns
typedef struct { int on, len, kind, colour, animal; double s; char word[WLEN]; } Bead;   // s: its front, along the path

enum { PLAY, WON, LOST };
static struct {
    int level, state, book;
    Bead b[MAXB]; int n;               // front (nearest your house) first
    Bead hold, next;                   // yours
    int spawned, shots, popped, combo, best_combo;
    double stop_until, slow_until, last_pop;
    char flash[140]; double flash_at;  // the last thing that happened, big
    int shot_at; double shot_t;        // where your last one went (a flash)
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

static Bead new_bead(int animal, int colour) {
    Bead b;
    memset(&b, 0, sizeof b);
    b.on = 1;
    b.animal = animal;
    snprintf(b.word, WLEN, "%s", ANIMALS[animal].word);
    b.len = (int)strlen(b.word) + 2;
    b.kind = ANIMALS[animal].kind;
    b.colour = colour;
    return b;
}

static int colour_on_path(void) {                  // what you get to hold: a colour that's on the path
    if (!g.n) return rand() % NCOLOURS;
    return g.b[rand() % g.n].colour;
}

static void spawn(double front) {                  // a new one at the back
    if (g.n >= MAXB) return;
    g.b[g.n] = new_bead(rand() % NANIMALS, rand() % NCOLOURS);
    g.b[g.n].s = front;
    g.n++;
    g.spawned++;
}

static void compact(void) {
    int k = 0;
    for (int i = 0; i < g.n; i++) if (g.b[i].on) g.b[k++] = g.b[i];
    g.n = k;
}

static int touching(int i) { return i + 1 < g.n && back_of(&g.b[i]) - g.b[i + 1].s < 0.05; }   // i and the one behind it
static int matches_kind(int k) { return k == K_BIRD || k == K_FISH; }
static int same(const Bead *a, const Bead *b) { return a->colour == b->colour || (matches_kind(a->kind) && a->kind == b->kind); }

// what a secret does
static void effect(int e, double arg) {
    switch (e) {
    case E_STOP: g.stop_until = fmax(g.stop_until, gclock + arg); break;
    case E_SLOW: g.slow_until = fmax(g.slow_until, gclock + arg); break;
    case E_FRONT: for (int i = 0; i < g.n && i < (int)arg; i++) g.b[i].on = 0; compact(); break;
    }
}

// a secret: two animals side by side
static int check_secret(int i) {
    if (i < 0 || i + 1 >= g.n || !touching(i)) return 0;
    for (int c = 0; c < NSECRETS; c++) {
        const char *x = g.b[i].word, *y = g.b[i + 1].word;
        if (!((!strcmp(x, SECRETS[c].a) && !strcmp(y, SECRETS[c].b)) || (!strcmp(x, SECRETS[c].b) && !strcmp(y, SECRETS[c].a)))) continue;
        int fresh = !found[c];
        found[c] = 1;
        snprintf(g.flash, sizeof g.flash, "%s%s! %s", fresh ? "a secret: " : "", SECRETS[c].name, SECRETS[c].what);
        g.flash_at = gclock;
        g.b[i].on = g.b[i + 1].on = 0;             // they go, into the story
        compact();
        play(S_CATCH, 0.7); play(S_CATCH, 1.5);
        effect(SECRETS[c].effect, SECRETS[c].arg);
        return 1;
    }
    return 0;
}

// around i: three or more in a row, touching, of a colour (or birds, or fish), pop
static int check_pop(int i) {
    if (i < 0 || i >= g.n) return 0;
    int best_a = i, best_z = i;
    for (int mode = 0; mode < 2; mode++) {         // 0: its colour, 1: its kind (birds, fish)
        if (mode == 1 && !matches_kind(g.b[i].kind)) continue;
        int a = i, z = i;
        #define MATCH(j) (mode ? g.b[j].kind == g.b[i].kind : g.b[j].colour == g.b[i].colour)
        while (a > 0 && touching(a - 1) && MATCH(a - 1)) a--;
        while (z + 1 < g.n && touching(z) && MATCH(z + 1)) z++;
        #undef MATCH
        if (z - a > best_z - best_a) { best_a = a; best_z = z; }
    }
    int n = best_z - best_a + 1;
    if (n < 3) return 0;
    const char *what = g.b[best_a].colour == g.b[best_z].colour && g.b[best_a].colour == g.b[i].colour
                     ? COLOUR_NAME[g.b[i].colour] : g.b[i].kind == K_BIRD ? "birds" : "fish";
    for (int k = best_a; k <= best_z; k++) g.b[k].on = 0;
    g.popped += n;
    g.combo = gclock - g.last_pop < 2.5 ? g.combo + 1 : 1;
    if (g.combo > g.best_combo) g.best_combo = g.combo;
    g.last_pop = gclock;
    snprintf(g.flash, sizeof g.flash, g.combo > 1 ? "%d %s popped!  chain x%d" : "%d %s popped!", n, what, g.combo);
    g.flash_at = gclock;
    play(S_CATCH, 1 + 0.15 * g.combo);
    compact();
    return 1;
}

static void start(int level) {
    memset(&g, 0, sizeof g);
    g.level = level;
    g.state = PLAY;
    g.hold = new_bead(rand() % NANIMALS, rand() % NCOLOURS);
    g.next = new_bead(rand() % NANIMALS, rand() % NCOLOURS);
    g.shot_at = -1;
    msg[0] = '\0';
    clear_buf();
}

// yours goes in just in front of the one at i (on your house's side)
static void shoot(int i) {
    if (g.n >= MAXB) return;
    Bead b = g.hold;
    b.s = g.b[i].s + b.len;
    memmove(&g.b[i + 1], &g.b[i], sizeof g.b[0] * (size_t)(g.n - i));
    g.b[i] = b;
    g.n++;
    for (int k = i; k >= 0; k--) {                 // the ones in front, touching, are pushed on
        if (k + 1 < g.n) {
            double min = g.b[k + 1].s + g.b[k].len;
            if (g.b[k].s < min) g.b[k].s = min;
        }
    }
    g.shots++;
    g.shot_at = i; g.shot_t = gclock;
    g.hold = g.next;
    g.next = new_bead(rand() % NANIMALS, colour_on_path());
    play(S_KEY, 0.7);
    if (check_secret(i) || check_secret(i - 1)) return;
    check_pop(i);
}

static void tick(double dt) {
    if (g.state != PLAY || g.book) return;
    const Level *L = &LEVELS[g.level];
    double P = path_len(), v = L->speed;
    if ((g.n == 0 || g.b[0].s < L->intro * P) && g.spawned < L->count) v *= 10;   // it rolls in fast at first
    if (gclock < g.slow_until) v *= 0.5;
    int gap_before[MAXB];
    for (int i = 0; i + 1 < g.n; i++) gap_before[i] = !touching(i);
    if (gclock >= g.stop_until) {                  // the back part is pushed
        int first = g.n - 1;
        while (first > 0 && touching(first - 1)) first--;
        for (int i = first; i < g.n; i++) g.b[i].s += v * dt;
    }
    for (int i = 0; i + 1 < g.n; i++) {            // a front part whose end matches across the gap is pulled back
        if (touching(i) || !same(&g.b[i], &g.b[i + 1])) continue;
        int a = i;
        while (a > 0 && touching(a - 1)) a--;
        double pull = fmin(3 * L->speed * dt, back_of(&g.b[i]) - g.b[i + 1].s);
        for (int k = a; k <= i; k++) g.b[k].s -= pull;
    }
    for (int i = g.n - 2; i >= 0; i--) {           // nothing overlaps: the back pushes the front on
        double min = g.b[i + 1].s + g.b[i].len;
        if (g.b[i].s < min) g.b[i].s = min;
    }
    for (int i = 0; i + 1 < g.n; i++)              // gaps that closed: maybe a pop, a secret
        if (gap_before[i] && touching(i) && (check_secret(i) || check_pop(i) || check_pop(i + 1))) break;
    if (g.spawned < L->count && (g.n == 0 || back_of(&g.b[g.n - 1]) >= 0))
        spawn(g.n ? back_of(&g.b[g.n - 1]) : 0);
    if (g.n && g.b[0].s >= P) {
        g.state = LOST;
        say("the %s got into your house. retry", g.b[0].word);
        play(S_HIT, 1);
    } else if (!g.n && g.spawned >= L->count) {
        g.state = WON;
        solved[g.level] = 1;
        say("solved! %d shots, %d popped, best chain x%d", g.shots, g.popped, g.best_combo);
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
    for (int i = 0; i < g.n; i++) {                // a word aims at the one nearest your house
        if (back_of(&g.b[i]) <= -0.5) continue;
        int nearer = 0;
        for (int j = 0; j < i && !nearer; j++) nearer = !strcmp(g.b[j].word, g.b[i].word);
        if (!nearer && f(g.b[i].word, T_WORD, i, ctx)) return 1;
    }
    return 0;
}

static int aimed(int i) {                          // is this the one your word aims at
    for (int j = 0; j < i; j++) if (!strcmp(g.b[j].word, g.b[i].word)) return 0;
    return 1;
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
    case T_WORD: shoot(arg); break;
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
    if (ch == ' ' && blen == 0) {                  // swap what you hold and the next one
        if (g.state == PLAY && !g.book) { Bead t = g.hold; g.hold = g.next; g.next = t; play(S_KEY, 1.4); }
        return;
    }
    if (ch < 32 || ch > 126 || blen >= WLEN + 6) return;
    ch = tolower(ch);
    buf[blen] = (char)ch;
    buf[blen + 1] = '\0';
    if (!targets(prefix_fn, &(Hit){buf, 0, 0})) {  // a typo: the letter doesn't go in
        buf[blen] = '\0';
        typo_until = gclock + 0.2;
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
    snprintf(s, sizeof s, "your book: %d of %d secrets found      (book or esc: close)", found_count(), NSECRETS);
    put(y, 4, s, A_BOLD);
    y += 2;
    for (int c = 0; c < NSECRETS; c++) {
        if (found[c]) {
            put(y, 6, SECRETS[c].name, COLOR_PAIR(C_GOLD) | A_BOLD);
            snprintf(s, sizeof s, "%s + %s", SECRETS[c].a, SECRETS[c].b);
            put(y + 1, 8, s, A_BOLD);
            put(y + 1, 10 + (int)strlen(s), SECRETS[c].what, DIM);
            y += 3;
        } else {
            put(y, 6, "? two animals that belong together - a fable. put them side by side.", DIM);
            y += 2;
        }
    }
    y += 1;
    put(y++, 4, "three or more in a row pop:", A_BOLD);
    put(y++, 6, "of one colour: orange, blue or grey", DIM);
    put(y++, 6, "or birds (crow, owl, swan, duck), or fish (pike, carp)", DIM);
}

static void bead_box(int y, int x, const Bead *b, attr_t extra) {
    fill_box(y, x, b->len - 1, 1, colour_pair(b->colour), NULL);
    put(y, x + 1, b->word, COLOR_PAIR(colour_pair(b->colour)) | A_BOLD | extra);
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
    snprintf(s, sizeof s, "secrets %d/%d (book)", found_count(), NSECRETS);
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
        int left = (int)floor(fl), y = top + row * 2, pair = colour_pair(b->colour), n = (int)strlen(b->word);
        draw_dx = (float)(fl - left);
        int mine = g.state == PLAY && blen && !strncmp(b->word, buf, (size_t)blen) && aimed(i) ? blen : 0;
        for (int c = 0; c < b->len - 1; c++)       // a gap of one between them
            if (left + c >= path_x0() && left + c <= path_x1()) cell(y, left + c, ' ', COLOR_PAIR(pair));
        for (int c = 0; c < n; c++) {
            int cx = left + c + (b->len - 1 - n) / 2;
            if (cx < path_x0() || cx > path_x1()) continue;
            char cc[2] = {b->word[c], 0};
            put(y, cx, cc, c < mine ? COLOR_PAIR(B_HIT) | A_BOLD : COLOR_PAIR(pair) | A_BOLD);
        }
        if (mine && b->len > 2) {                  // where yours will go: just in front of it
            int ax = row % 2 == 0 ? left + b->len - 1 : left - 1;
            putu(y - 1 < top ? y + 1 : y - 1, ax, row % 2 == 0 ? "→" : "←", COLOR_PAIR(C_TYPED) | A_BOLD);
        }
        draw_dx = 0;
    }

    // what you hold, the next one; what happened
    int y = top + R * 2;
    put(y, 2, "you hold", A_BOLD);
    bead_box(y, 11, &g.hold, 0);
    put(y, 12 + g.hold.len, "next", DIM);
    bead_box(y, 17 + g.hold.len, &g.next, A_DIM);
    put(y, 18 + g.hold.len + g.next.len, "space: swap", DIM);
    snprintf(s, sizeof s, "shots %d   popped %d   to come %d   %s", g.shots, g.popped, L->count - g.spawned,
             gclock < g.stop_until ? "stopped" : gclock < g.slow_until ? "slow" : "");
    put(y, W - 2 - (int)strlen(s), s, DIM);
    if (g.flash[0] && gclock - g.flash_at < 4) put(y + 1, 2, g.flash, COLOR_PAIR(C_GOLD) | A_BOLD);
    put(y + 2, 2, "type an animal on the path: yours goes in front of it. three in a row pop: a colour, birds, fish", DIM);
    if (msg[0] && g.state != PLAY) put(y + 3, 2, msg, g.state == LOST ? COLOR_PAIR(C_DANGER) | A_BOLD : COLOR_PAIR(C_GOLD) | A_BOLD);
    if (g.state != PLAY)
        put(y + 4, 2, g.state == WON ? (g.level + 1 < NLEVELS ? "next / retry" : "all done! retry / prev") : "retry", A_BOLD);

input:;
    int iy = H - 1;
    put(iy, 1, ">", A_BOLD);
    put(iy, 3, buf, gclock < typo_until ? COLOR_PAIR(C_TYPO) | A_BOLD | A_REVERSE : COLOR_PAIR(C_TYPED) | A_BOLD);
    const char *hint = "book: your secrets  ·  ctrl +/-: text size  ·  esc: quit";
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
