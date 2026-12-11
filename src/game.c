// chain: a typing game, like a marble shooter (Zuma) with words.
//
// A long path snakes across the screen, row by row, to your house at its
// end. A chain of animals crawls along it, pushed from the back; each one
// has a colour and a word. Type a word and that animal leaves the chain:
// a gap. The part in front stops; the back keeps coming and closes it. If
// the two animals across the gap are the same colour, the front part is
// pulled back to them at once. When a gap closes with three or more of one
// colour in a row, they pop - and the new gap may close the same way: a
// chain reaction. Only animals you type give mana; mana buys spells:
//   stop          the chain stands still a while
//   back          the chain rolls back a bit
//   paint <word>  that animal takes the colour of the one next to it
// The head of the chain in your house: lost. All of them gone: solved.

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

// ---------------------------------------------------------------- levels

enum { CC_ORANGE, CC_GREY, CC_GREEN, CC_BLUE, CC_PURPLE, NCOLOURS };
static const char *const COLOUR[] = {"orange", "grey", "green", "blue", "purple"};
static int colour_pair(int c) { return c == CC_GREY ? B_GREY : c == CC_GREEN ? B_GREEN : c == CC_BLUE ? B_BLUE : c == CC_PURPLE ? B_PURPLE : B_ORANGE; }

typedef struct { const char *title, *hint; int colours, count; double speed, intro; } Level;
static const Level LEVELS[] = {
    {"three colours", "type an animal to take it out. when a gap closes, three of a colour in a row pop.",
     3, 30, 2.5, 0.3},
    {"four colours", "take out the one between two of a colour: they come together and pop. mana buys spells.",
     4, 45, 3.2, 0.35},
    {"faster", "use stop and back when it gets close. paint <word> makes a three.",
     4, 60, 4.0, 0.4},
};
#define NLEVELS ((int)(sizeof LEVELS / sizeof *LEVELS))
#define STOP_COST 3
#define BACK_COST 5
#define PAINT_COST 2
#define MANA_MAX 10
static int solved[32];                 // saved

// ---------------------------------------------------------------- the chain

#define MAXB 96
#define CONNECT 2                      // a path's turn down to the next row, in columns
typedef struct { int on, len, colour; double s; char word[WLEN]; } Bead;   // s: its front, along the path

enum { PLAY, WON, LOST };
static struct {
    int level, state;
    Bead b[MAXB]; int n;               // front (nearest your house) first
    int spawned, caught, popped, combo, best_combo, mana;
    double stop_until, back_until, last_pop;
} g;

// the path: rows from the top, left to right, then right to left ...
static int path_top(void) { return 4; }
static int path_rows(void) { return (H - 7 - path_top()) / 2; }
static int path_x0(void) { return 2; }
static int path_x1(void) { return W - 3; }
static int row_len(void) { return path_x1() - path_x0() + 1; }
static double path_len(void) { return path_rows() * (row_len() + CONNECT) - CONNECT - 6; }   // 6: your house
static double back_of(const Bead *b) { return b->s - b->len; }

static int word_used(const char *w) {
    for (int i = 0; i < g.n; i++) if (!strcmp(g.b[i].word, w)) return 1;
    return 0;
}

static void spawn(double front) {                  // a new one at the back
    if (g.n >= MAXB) return;
    Bead *b = &g.b[g.n++];
    memset(b, 0, sizeof *b);
    const char *w = ANIMALS[0];
    for (int tries = 0; tries < 200; tries++) {
        w = ANIMALS[rand() % NANIMALS];
        if (strlen(w) >= 3 && strlen(w) <= 7 && !word_used(w)) break;
    }
    snprintf(b->word, WLEN, "%s", w);
    b->on = 1;
    b->len = (int)strlen(w) + 2;
    b->colour = rand() % LEVELS[g.level].colours;
    b->s = front;
    g.spawned++;
}

static void compact(void) {
    int k = 0;
    for (int i = 0; i < g.n; i++) if (g.b[i].on) g.b[k++] = g.b[i];
    g.n = k;
}

static int touching(int i) { return i + 1 < g.n && back_of(&g.b[i]) - g.b[i + 1].s < 0.05; }   // i and the one behind it

// a gap just closed between i and i+1: three or more of a colour in a row pop
static int check_pop(int i) {
    if (i < 0 || i + 1 >= g.n || g.b[i].colour != g.b[i + 1].colour) return 0;
    int c = g.b[i].colour, a = i, z = i + 1;
    while (a > 0 && touching(a - 1) && g.b[a - 1].colour == c) a--;
    while (z + 1 < g.n && touching(z) && g.b[z + 1].colour == c) z++;
    if (z - a + 1 < 3) return 0;
    for (int k = a; k <= z; k++) g.b[k].on = 0;
    int n = z - a + 1;
    g.popped += n;
    g.combo = gclock - g.last_pop < 2.5 ? g.combo + 1 : 1;
    if (g.combo > g.best_combo) g.best_combo = g.combo;
    g.last_pop = gclock;
    if (g.combo > 1) say("%d %s popped!  combo x%d", n, COLOUR[c], g.combo);
    else say("%d %s popped!", n, COLOUR[c]);
    play(S_CATCH, 1 + 0.15 * g.combo);
    compact();
    return 1;
}

static void start(int level) {
    memset(&g, 0, sizeof g);
    g.level = level;
    g.state = PLAY;
    msg[0] = '\0';
    clear_buf();
}

static void tick(double dt) {
    if (g.state != PLAY) return;
    const Level *L = &LEVELS[g.level];
    double P = path_len(), v = L->speed;
    if ((g.n == 0 || g.b[0].s < L->intro * P) && g.spawned < L->count) v *= 10;   // it rolls in fast at first
    int gap_before[MAXB];
    for (int i = 0; i + 1 < g.n; i++) gap_before[i] = !touching(i);
    if (gclock < g.back_until) {                   // back: the whole chain rolls back
        for (int i = 0; i < g.n; i++) g.b[i].s = fmax(g.b[i].s - 2.5 * L->speed * dt, (double)g.b[i].len);
    } else {
        // the back part is pushed (unless stopped); a front part whose end
        // matches the colour across the gap is pulled back to it
        double push = gclock < g.stop_until ? 0 : v * dt;
        int first = g.n - 1;
        while (first > 0 && touching(first - 1)) first--;   // the back part: first..n-1
        for (int i = first; i < g.n; i++) g.b[i].s += push;
        for (int i = 0; i + 1 < g.n; i++) {
            if (touching(i) || g.b[i].colour != g.b[i + 1].colour) continue;
            int a = i;
            while (a > 0 && touching(a - 1)) a--;
            double pull = fmin(3 * L->speed * dt, back_of(&g.b[i]) - g.b[i + 1].s);
            for (int k = a; k <= i; k++) g.b[k].s -= pull;
        }
    }
    for (int i = g.n - 2; i >= 0; i--) {           // nothing overlaps: the back pushes the front on
        double min = g.b[i + 1].s + g.b[i].len;
        if (g.b[i].s < min) g.b[i].s = min;
    }
    for (int i = 0; i + 1 < g.n; i++)              // gaps that closed: maybe a pop
        if (gap_before[i] && touching(i) && check_pop(i)) break;
    if (g.spawned < L->count && (g.n == 0 || back_of(&g.b[g.n - 1]) >= 0))
        spawn(g.n ? back_of(&g.b[g.n - 1]) : 0);
    if (g.n && g.b[0].s >= P) {
        g.state = LOST;
        say("the %s got into your house. retry", g.b[0].word);
        play(S_HIT, 1);
    } else if (!g.n && g.spawned >= L->count) {
        g.state = WON;
        solved[g.level] = 1;
        say("solved! %d typed, %d popped, best combo x%d", g.caught, g.popped, g.best_combo);
        play(S_CATCH, 1.4);
    }
}

// ---------------------------------------------------------------- what you type

enum { T_WORD, T_STOP, T_BACK, T_PAINT, T_RETRY, T_NEXT, T_PREV };
typedef int (*TargetFn)(const char *s, int kind, int arg, void *ctx);

static int targets(TargetFn f, void *ctx) {
    if (f("retry", T_RETRY, 0, ctx)) return 1;
    if (g.state != PLAY) {
        if (g.level + 1 < NLEVELS && (g.state == WON || solved[g.level]) && f("next", T_NEXT, 0, ctx)) return 1;
        if (g.level > 0 && f("prev", T_PREV, 0, ctx)) return 1;
        return 0;
    }
    for (int i = 0; i < g.n; i++) if (f(g.b[i].word, T_WORD, i, ctx)) return 1;
    if (g.mana >= STOP_COST && f("stop", T_STOP, 0, ctx)) return 1;
    if (g.mana >= BACK_COST && f("back", T_BACK, 0, ctx)) return 1;
    if (g.mana >= PAINT_COST)
        for (int i = 0; i < g.n; i++) {
            char s[WLEN + 8];
            snprintf(s, sizeof s, "paint %s", g.b[i].word);
            if (f(s, T_PAINT, i, ctx)) return 1;
        }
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
    case T_WORD:                                   // out of the chain: a gap
        g.b[arg].on = 0;
        compact();
        g.caught++;
        if (g.mana < MANA_MAX) g.mana++;
        play(S_CATCH, 1);
        break;
    case T_STOP: g.mana -= STOP_COST; g.stop_until = gclock + 3; say("stop! the chain stands still"); play(S_KEY, 0.6); break;
    case T_BACK: g.mana -= BACK_COST; g.back_until = gclock + 2; say("back! the chain rolls back"); play(S_KEY, 0.5); break;
    case T_PAINT: {                                // the colour of the one in front, or else behind
        Bead *b = &g.b[arg];
        int from = arg > 0 && touching(arg - 1) ? arg - 1 : arg + 1 < g.n && touching(arg) ? arg + 1 : -1;
        g.mana -= PAINT_COST;
        if (from < 0) { say("the %s has nobody next to it", b->word); break; }
        b->colour = g.b[from].colour;
        say("the %s is %s now", b->word, COLOUR[b->colour]);
        play(S_KEY, 0.8);
        if (!check_pop(arg > 0 ? arg - 1 : arg)) check_pop(arg);
        break;
    }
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
    if (ch == 27) { quit = 1; return; }
    if (ch == 127 || ch == 8) { if (blen) buf[--blen] = '\0'; return; }
    if (ch == 23 || ch == 21) { clear_buf(); return; }
    if (ch == '\n' || ch == '\r') { if (blen) complete(); return; }
    if (ch < 32 || ch > 126 || blen >= WLEN + 6) return;
    ch = tolower(ch);
    if (ch == ' ' && blen == 0) return;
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
    put(2, 2, L->hint, DIM);

    // the path, and your house at its end
    int top = path_top(), R = path_rows(), per = row_len() + CONNECT;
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
        int row = (int)floor((b->s - b->len / 2.0) / per);
        if (row < 0) row = 0;
        if (row >= R) row = R - 1;
        double ub = back_of(b) - row * per, uf = b->s - row * per;
        double fl = row % 2 == 0 ? path_x0() + ub : path_x1() - uf + 1;   // its left edge, in columns
        int left = (int)floor(fl), y = top + row * 2, pair = colour_pair(b->colour), n = (int)strlen(b->word);
        draw_dx = (float)(fl - left);
        for (int c = 0; c < b->len - 1; c++)       // a gap of one between them, so the same colours don't run together
            if (left + c >= path_x0() && left + c <= path_x1()) cell(y, left + c, ' ', COLOR_PAIR(pair));
        int mine = g.state == PLAY && blen && !strncmp(b->word, buf, (size_t)blen) ? blen : 0;
        int paint = g.state == PLAY && blen > 6 && !strncmp(buf, "paint ", 6) && !strncmp(b->word, buf + 6, (size_t)(blen - 6)) ? blen - 6 : 0;
        for (int c = 0; c < n; c++) {
            int cx = left + c + (b->len - 1 - n) / 2;
            if (cx < path_x0() || cx > path_x1()) continue;
            char cc[2] = {b->word[c], 0};
            put(y, cx, cc, c < mine ? COLOR_PAIR(B_HIT) | A_BOLD : c < paint ? COLOR_PAIR(B_PAINT) | A_BOLD : COLOR_PAIR(pair) | A_BOLD);
        }
        draw_dx = 0;
    }

    // mana, spells, counts
    int y = top + R * 2;
    put(y, 2, "mana", A_BOLD);
    for (int i = 0; i < MANA_MAX; i++) putu(y, 7 + i, i < g.mana ? "■" : "·", i < g.mana ? COLOR_PAIR(C_MANA) | A_BOLD : DIM);
    snprintf(s, sizeof s, "stop %d   back %d   paint <word> %d", STOP_COST, BACK_COST, PAINT_COST);
    put(y, 19, s, A_BOLD);
    snprintf(s, sizeof s, "typed %d   popped %d   to come %d   %s", g.caught, g.popped, L->count - g.spawned,
             gclock < g.stop_until ? "stopped" : gclock < g.back_until ? "rolling back" : "");
    put(y, W - 2 - (int)strlen(s), s, DIM);
    if (msg[0] && (gclock < msg_until || g.state != PLAY))
        put(y + 1, 2, msg, g.state == LOST ? COLOR_PAIR(C_DANGER) | A_BOLD : g.state == WON ? COLOR_PAIR(C_GOLD) | A_BOLD : COLOR_PAIR(C_GOLD));
    if (g.state != PLAY)
        put(y + 2, 2, g.state == WON ? (g.level + 1 < NLEVELS ? "next / retry" : "all done! retry / prev") : "retry", A_BOLD);

    // what you type
    int iy = H - 1;
    put(iy, 1, ">", A_BOLD);
    put(iy, 3, buf, gclock < typo_until ? COLOR_PAIR(C_TYPO) | A_BOLD | A_REVERSE : COLOR_PAIR(C_TYPED) | A_BOLD);
    const char *hint = "type an animal: out of the chain  ·  three of a colour pop  ·  ctrl +/-: text size  ·  esc: quit";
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
