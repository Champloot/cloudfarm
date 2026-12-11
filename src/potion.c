// potion: a typing game like Potion Craft, where words are the ingredients.
// The potion sits on the cauldron's map; ingredients (words) wait on the
// shelf. Type one and the potion moves as you type: the first letter sets
// the way it goes (find it on the letter wheel), every letter nudges it a
// little toward its own place on the wheel. A typo jerks it toward the
// wrong letter. Walls stop it, bones (x) ruin it. Bring it to the green.

#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <locale.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "screen.h"
#include "sound.h"

// ---------------------------------------------------------------- levels

#define MW 60
#define MH 18
typedef struct { const char *title, *hint; int ink; const char *rows[MH]; } Level;
static const Level levels[] = {
    {"first potion", "pick an ingredient: the numbers show where each word on the shelf would land.", 52, {
        "############################################################",
        "#..........................................................#",
        "#..........................................................#",
        "#.............................................*****........#",
        "#............................................*******.......#",
        "#.............................................*****........#",
        "#..........................................................#",
        "#..........................................................#",
        "#..........................................................#",
        "#..........................................................#",
        "#..........................................................#",
        "#..........................................................#",
        "#..........................................................#",
        "#..........................................................#",
        "#....S.....................................................#",
        "#..........................................................#",
        "#..........................................................#",
        "############################################################",
    }},
    {"the wall", "go up and over the wall. a wall stops the potion where it hits.", 58, {
        "############################################################",
        "#..........................................................#",
        "#..........................................................#",
        "#..........................................................#",
        "#...........................###............................#",
        "#...........................###............................#",
        "#...........................###............................#",
        "#...........................###............................#",
        "#...........................###............................#",
        "#...........................###............................#",
        "#...........................###............................#",
        "#...........................###............................#",
        "#...........................###...............*****........#",
        "#...........................###..............*******.......#",
        "#.....S.....................###...............*****........#",
        "#...........................###............................#",
        "#...........................###............................#",
        "############################################################",
    }},
    {"bones", "an x ruins the potion. thread between them.", 58, {
        "############################################################",
        "#..........................................................#",
        "#..........................................................#",
        "#..........................................................#",
        "#.....................................x....................#",
        "#...................x...................x..................#",
        "#.....................x....................................#",
        "#.............................x.................*****......#",
        "#....S......................................x..*******.....#",
        "#.............................x.................*****......#",
        "#...................x......................................#",
        "#.....................x.................x..................#",
        "#.....................................x....................#",
        "#..........................................................#",
        "#..........................................................#",
        "#..........................................................#",
        "#..........................................................#",
        "############################################################",
    }},
    {"the winding road", "down, up, down.", 80, {
        "############################################################",
        "#..............###...........................###...........#",
        "#..............###...........................###...........#",
        "#....S.........###...........................###...........#",
        "#..............###...........................###...........#",
        "#..............###.............###...........###...........#",
        "#..............###.............###...........###...........#",
        "#..............###.............###...........###...........#",
        "#..............###.............###...........###...........#",
        "#..............###.............###...........###...........#",
        "#..............###.............###...........###...........#",
        "#..............###.............###...........###...........#",
        "#..............###.............###...........###...........#",
        "#..............................###..................***....#",
        "#..............................###.................*****...#",
        "#..............................###..................***....#",
        "#..............................###.........................#",
        "############################################################",
    }},
    {"in the nest", "the way in is from below, through the gap.", 80, {
        "############################################################",
        "#.....................###..................................#",
        "#.....................###..................................#",
        "#.....S...............###..................................#",
        "#.....................###..................................#",
        "#.....................###..................................#",
        "#.....................###...............xxxxxxxxxxxxxxx....#",
        "#.....................###...............x.............x....#",
        "#.....................###...............x.....***.....x....#",
        "#.....................###...............x....*****....x....#",
        "#.......................................x.....***.....x....#",
        "#.......................................x.............x....#",
        "#.......................................x.............x....#",
        "#.......................................xxxxxx...xxxxxx....#",
        "#..........................................................#",
        "#..........................................................#",
        "#..........................................................#",
        "############################################################",
    }},
};
#define NLEVELS ((int)(sizeof levels / sizeof *levels))

// ---------------------------------------------------------------- the words
// assets/words.txt: nouns for things, the most common first. The shelf takes
// from the common ones.

#define POOL 1800
static char **dict;
static int ndict;

static void dict_load(void) {
    char path[PATH_MAX];
    const char *dirs[] = {GetApplicationDirectory(), "./", NULL};
    FILE *f = NULL;
    for (int i = 0; dirs[i] && !f; i++) {
        snprintf(path, sizeof path, "%sassets/words.txt", dirs[i]);
        f = fopen(path, "r");
    }
    if (!f) { fprintf(stderr, "potion: assets/words.txt not found\n"); exit(1); }
    char line[64];
    int cap = 8192;
    dict = malloc(cap * sizeof *dict);
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!*line) continue;
        if (ndict == cap) dict = realloc(dict, (cap *= 2) * sizeof *dict);
        dict[ndict++] = strdup(line);
    }
    fclose(f);
    if (!ndict) { fprintf(stderr, "potion: assets/words.txt is empty\n"); exit(1); }
}

// ---------------------------------------------------------------- moving
// The map in "steps": a column is 1 wide, a row 2 tall (cells are twice as tall as wide).

#define STEP 2.5          // how far a letter goes
#define TYPO_STEP 2.0     // how far a typo jerks it
#define DT 0.25           // path resolution
#define NUDGE 0.45        // how much each letter pulls its way

typedef struct { float x, y; } Pt;
enum { END_OK, END_WALL, END_BONES };

static float letter_angle(int c) { return (float)((c - 'a') * 2 * PI / 26); }   // a up, clockwise

static int level;
static int map_at(float x, float y) {
    int c = (int)floorf(x + 0.5f), r = (int)floorf((y + 1) / 2);
    if (c < 0 || c >= MW || r < 0 || r >= MH) return '#';
    return levels[level].rows[r][c];
}

// a stretch of path: from p, `len` long, going (vx, vy); adds points to out, returns how it ended
static int go(Pt *p, float vx, float vy, float len, Pt *out, int *n, int max) {
    float vl = sqrtf(vx * vx + vy * vy);
    vx /= vl; vy /= vl;
    for (int i = 0; i < (int)(len / DT); i++) {
        if (*n >= max) return END_OK;
        Pt q = {p->x + vx * DT, p->y + vy * DT};
        int m = map_at(q.x, q.y);
        if (m == '#') return END_WALL;
        *p = q;
        out[(*n)++] = q;
        if (m == 'x') return END_BONES;
    }
    return END_OK;
}

// the step of one letter of a word that started with `first`
static int letter_step(Pt *p, int first, int c, Pt *out, int *n, int max) {
    float a0 = letter_angle(first), al = letter_angle(c);
    return go(p, sinf(a0) + NUDGE * sinf(al), -cosf(a0) - NUDGE * cosf(al), STEP, out, n, max);
}

// where the letters `s` would take it, from p, in a word that started with `first`
#define MAXPV 512
typedef struct { Pt p[MAXPV]; int n, end; } Path;
static void preview(Pt p, int first, const char *s, Path *P) {
    P->n = 0;
    P->end = END_OK;
    for (; *s && P->end == END_OK; s++) P->end = letter_step(&p, first, *s, P->p, &P->n, MAXPV);
}

// ---------------------------------------------------------------- state

#define NSHELF 9
#define MAXQ 8192
#define MAXWORDS 64
static int solved[32];
static Pt q[MAXQ];              // every point the potion has gone through, and will
static unsigned char qtypo[MAXQ];
static int qn, qhead;           // the potion is at q[qhead], heading for q[qn - 1]
typedef struct { int qi, ink; } WordStart;
static WordStart wstart[MAXWORDS];   // where each word began, for taking it back
static int nwords;
static char shelf[NSHELF][16];
static char used_w[MAXWORDS][16];
static int nused;
static char buf[16];
static int blen, ink_used, typos;
static int ruined, ruin_at, brewed, done_word;      // done_word: a word finished, check when the potion gets there
static double typo_t = -10, gclock;
static char msg[160];
static double msg_t = -10;

static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_t = gclock;
}

static Pt here(void) { return q[qn - 1]; }

static int on_shelf_ok(const char *w) {
    int n = (int)strlen(w);
    if (n < 3 || n > 10) return 0;
    for (int i = 0; i < nused; i++) if (!strcmp(used_w[i], w)) return 0;
    for (int i = 0; i < NSHELF; i++) {
        if (!shelf[i][0]) continue;
        if (shelf[i][0] == w[0]) return 0;           // one word a letter: they point different ways
    }
    return 1;
}

static void refill(int i) {
    shelf[i][0] = 0;
    int pool = ndict < POOL ? ndict : POOL;
    for (int tries = 0; tries < 5000; tries++) {
        const char *w = dict[rand() % pool];
        if (on_shelf_ok(w)) { snprintf(shelf[i], sizeof shelf[i], "%s", w); return; }
    }
}

static void start(int lv) {
    level = lv;
    qn = qhead = nwords = nused = blen = ink_used = typos = ruined = brewed = done_word = 0;
    buf[0] = 0;
    for (int r = 0; r < MH; r++)
        for (int c = 0; c < MW; c++)
            if (levels[lv].rows[r][c] == 'S') q[qn++] = (Pt){(float)c, (float)(r * 2)};
    memset(shelf, 0, sizeof shelf);
    for (int i = 0; i < NSHELF; i++) refill(i);
    msg[0] = 0;
}

static int matches(const char *prefix) {        // shelf words that start so
    int n = 0;
    for (int i = 0; i < NSHELF; i++) if (shelf[i][0] && !strncmp(shelf[i], prefix, strlen(prefix))) n++;
    return n;
}

static void typo(int c) {
    typo_t = gclock;
    typos++;
    ink_used++;
    play(S_TYPO, 1);
    if (blen == 0 && nwords < MAXWORDS) wstart[nwords++] = (WordStart){qn, ink_used - 1};   // a jerk before any word: undo-able too
    Pt p = here();
    float a = letter_angle(c);
    int from = qn;
    int end = go(&p, sinf(a), -cosf(a), TYPO_STEP, q, &qn, MAXQ);
    for (int i = from; i < qn; i++) qtypo[i] = 1;
    if (end == END_BONES) { ruined = 1; ruin_at = qn - 1; }
    if (blen == 0) done_word = 1;                    // landing in the green by a typo counts too
}

static void type_letter(int c) {
    buf[blen] = (char)c; buf[blen + 1] = 0;
    if (!matches(buf)) { buf[blen] = 0; typo(c); return; }
    if (blen == 0 && nwords < MAXWORDS) wstart[nwords++] = (WordStart){qn, ink_used};
    blen++;
    ink_used++;
    play(S_KEY, 1 + blen * 0.04);
    Pt p = here();
    int from = qn;
    int end = letter_step(&p, buf[0], c, q, &qn, MAXQ);
    for (int i = from; i < qn; i++) qtypo[i] = 0;
    if (end == END_BONES) { ruined = 1; ruin_at = qn - 1; }
    for (int i = 0; i < NSHELF; i++)
        if (!strcmp(shelf[i], buf)) {               // the whole word: it's in
            if (nused < MAXWORDS) memcpy(used_w[nused++], buf, sizeof buf);
            shelf[i][0] = 0;
            refill(i);
            blen = 0; buf[0] = 0;
            done_word = 1;
            play(S_CATCH, 0.8);
            break;
        }
}

static void undo(void) {
    if (!nwords || brewed) return;
    nwords--;
    qn = wstart[nwords].qi;
    if (qhead >= qn) qhead = qn - 1;
    ink_used = wstart[nwords].ink;
    blen = 0; buf[0] = 0;
    ruined = done_word = 0;
    say("took it back");
}

static int on_star(Pt p) { return map_at(p.x, p.y) == '*'; }

static void key(int ch) {
    if (ch == 27) { quit = 1; return; }
    if (ch == 18) { start(level); say("a fresh cauldron"); return; }
    if (brewed) {
        if (ch == '\n' && level + 1 < NLEVELS) start(level + 1);
        return;
    }
    if (ch == 9) { undo(); return; }
    if (ruined) return;
    if (ch == 127 || ch == 23) return;               // what's poured is poured: tab takes a word back
    ch = tolower(ch);
    if (ch < 'a' || ch > 'z') return;
    if (ink_used >= levels[level].ink) { say("the cauldron is full: tab takes a word back, ctrl+r starts over"); play(S_TYPO, 1); return; }
    type_letter(ch);
}

static void tick(double dt) {
    static double acc;
    acc += dt * 45 / DT;                            // points a second
    while (acc >= 1 && qhead < qn - 1) { qhead++; acc -= 1; }
    if (qhead >= qn - 1) acc = 0;
    if (ruined && qhead >= ruin_at && ruined == 1) { ruined = 2; say("bones! the potion is ruined. tab takes the last word back"); play(S_HIT, 0.6); }
    if (done_word && qhead >= qn - 1 && !ruined) {
        done_word = 0;
        if (blen == 0 && on_star(here())) {
            brewed = 1;
            solved[level] = 1;
            play(S_CATCH, 1.3);
            say(level + 1 < NLEVELS ? "brewed! enter for the next order" : "brewed! that was the last order");
        }
    }
}

// ---------------------------------------------------------------- drawing

#define MX 2
#define MY 1

static void map_cell(Pt p, int *r, int *c) { *c = (int)floorf(p.x + 0.5f); *r = (int)floorf((p.y + 1) / 2); }

static void dot(Pt p, int ch, attr_t a) {
    int r, c;
    map_cell(p, &r, &c);
    if (r < 0 || r >= MH || c < 0 || c >= MW) return;
    if (levels[level].rows[r][c] == '*' && ch == 0xB7) a = COLOR_PAIR(B_GREEN);
    cell(MY + r, MX + c, ch, a);
}

static void draw_map(void) {
    const Level *L = &levels[level];
    for (int r = 0; r < MH; r++)
        for (int c = 0; c < MW; c++) {
            int m = L->rows[r][c];
            if (m == '#') cell(MY + r, MX + c, 0x2588, COLOR_PAIR(C_TRACK));
            else if (m == 'x') cell(MY + r, MX + c, 'x', COLOR_PAIR(C_DANGER) | A_BOLD);
            else if (m == '*') cell(MY + r, MX + c, ' ', COLOR_PAIR(B_GREEN));
            else if (c % 4 == 0 && r % 2 == 0) cell(MY + r, MX + c, 0xB7, COLOR_PAIR(C_TRACK));
        }
    for (int i = 1; i <= qhead; i++)                // where it has been
        dot(q[i], 0xB7, qtypo[i] ? COLOR_PAIR(C_TYPO) : COLOR_PAIR(C_MANA) | A_DIM);
    if (!ruined && !brewed && qhead >= qn - 1) {     // where each word on the shelf would take it
        static Path P;
        for (int pass = 0; pass < 2; pass++)         // the ends on top of the paths
            for (int i = 0; i < NSHELF; i++) {
                const char *w = shelf[i];
                if (!w[0] || strncmp(w, buf, blen)) continue;
                if (blen) preview(here(), buf[0], w + blen, &P);
                else preview(here(), w[0], w, &P);
                if (!P.n) continue;
                if (pass == 0) {
                    for (int k = 0; k < P.n; k++) dot(P.p[k], 0xB7, blen ? COLOR_PAIR(C_TYPED) | A_BOLD : COLOR_PAIR(C_TEXT) | A_DIM);
                } else {
                    attr_t a = P.end == END_BONES ? COLOR_PAIR(C_TYPO) | A_BOLD | A_REVERSE : COLOR_PAIR(C_GOLD) | A_BOLD;
                    dot(P.p[P.n - 1], '1' + i, a);
                }
            }
    }
    attr_t pa = ruined == 2 ? COLOR_PAIR(C_DANGER) | A_BOLD : brewed ? COLOR_PAIR(C_TYPED) | A_BOLD : COLOR_PAIR(C_GOLD) | A_BOLD;
    dot(q[qhead], 0x25CF, pa);
}

static void draw_wheel(void) {
    int left = MX + MW + 2;
    int cx = left + (W - left) / 2, cy = MY + MH / 2;
    float R = 12;
    int first = blen ? buf[0] : 0, last = blen > 1 ? buf[blen - 1] : 0;
    for (int k = 2; k < 10; k++) {                // the two directions, from the middle
        if (first) {
            float a = letter_angle(first);
            cell(cy - (int)lroundf(k * cosf(a) / 2), cx + (int)lroundf(k * sinf(a)), 0xB7, COLOR_PAIR(C_GOLD));
        }
        if (last && last != first) {
            float a = letter_angle(last);
            cell(cy - (int)lroundf(k * cosf(a) / 2), cx + (int)lroundf(k * sinf(a)), 0xB7, COLOR_PAIR(C_MANA));
        }
    }
    cell(cy, cx, 0x25CF, COLOR_PAIR(C_GOLD) | A_BOLD);
    for (int i = 0; i < 26; i++) {
        float a = letter_angle('a' + i);
        int y = cy - (int)lroundf(R * cosf(a) / 2), x = cx + (int)lroundf(R * sinf(a));
        attr_t at = COLOR_PAIR(C_TEXT) | A_BOLD;
        if ('a' + i == first) at = COLOR_PAIR(C_GOLD) | A_BOLD | A_REVERSE;
        else if ('a' + i == last) at = COLOR_PAIR(C_MANA) | A_BOLD | A_REVERSE;
        cell(y, x, 'a' + i, at);
    }
    put(cy + 7, cx - 15, "first letter: where it goes", COLOR_PAIR(C_GOLD));
    put(cy + 8, cx - 15, "every letter: a nudge its way", COLOR_PAIR(C_MANA));
    put(cy + 9, cx - 15, "a typo:       a jerk its way", COLOR_PAIR(C_TYPO));
}

static void draw(void) {
    clear_screen();
    const Level *L = &levels[level];
    char line[256];
    snprintf(line, sizeof line, "order %d/%d: %s", level + 1, NLEVELS, L->title);
    put(0, MX, line, COLOR_PAIR(C_TEXT) | A_BOLD);
    if (solved[level]) put(0, MX + (int)strlen(line) + 2, "(brewed before)", DIM);
    draw_map();
    draw_wheel();

    int y = MY + MH + 1;
    put(y, MX, L->hint, DIM);
    // the cauldron: letters in it
    put(y + 1, MX, "cauldron", COLOR_PAIR(C_TEXT));
    int bw = 40, used_c = ink_used * bw / L->ink;
    for (int i = 0; i < bw; i++)
        cell(y + 1, MX + 9 + i, i < used_c ? 0x2588 : 0xB7, i < used_c ? COLOR_PAIR(C_MANA) : COLOR_PAIR(C_TRACK));
    snprintf(line, sizeof line, "%d/%d letters", ink_used, L->ink);
    put(y + 1, MX + 11 + bw, line, ink_used >= L->ink ? COLOR_PAIR(C_TYPO) : DIM);
    if (typos) {
        snprintf(line, sizeof line, "typos %d", typos);
        put(y + 1, MX + 26 + bw, line, COLOR_PAIR(C_TYPO));
    }
    // the shelf
    int x = MX, sy = y + 3;
    put(sy - 1, MX, "shelf", DIM);
    for (int i = 0; i < NSHELF; i++) {
        const char *w = shelf[i];
        if (!w[0]) continue;
        int n = (int)strlen(w);
        if (x + n + 3 > W - 1) { x = MX; sy++; }
        int hit = blen && !strncmp(w, buf, blen);
        int off = blen && !hit;
        cell(sy, x, '1' + i, off ? DIM : COLOR_PAIR(C_GOLD) | A_BOLD);
        for (int k = 0; k < n; k++) {
            attr_t a = off ? DIM : COLOR_PAIR(C_TEXT) | A_BOLD;
            if (hit && k < blen) a = COLOR_PAIR(C_TYPED) | A_BOLD;
            cell(sy, x + 2 + k, w[k], a);
        }
        if (hit) { cursor_y = sy; cursor_x = x + 2 + blen; }
        x += n + 5;
    }
    int typo_flash = gclock - typo_t < 0.3;
    if (typo_flash) put(sy + 1, MX, "typo!", COLOR_PAIR(C_TYPO) | A_BOLD);
    if (msg[0] && (brewed || ruined || gclock - msg_t < 4)) {
        attr_t a = brewed ? COLOR_PAIR(C_GOLD) | A_BOLD : ruined ? COLOR_PAIR(C_DANGER) : COLOR_PAIR(C_TEXT);
        put(sy + 2, MX, msg, a);
    }
    put(H - 1, MX, "type a word from the shelf  tab take a word back  ctrl+r start over  esc quit", DIM);
}

// ---------------------------------------------------------------- save

static char save_path[PATH_MAX];

static void save_init(void) {
    const char *env = getenv("POTION_SAVE");
    if (env) { snprintf(save_path, sizeof save_path, "%s", env); return; }
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    char dir[PATH_MAX - 16];
    if (xdg && *xdg) snprintf(dir, sizeof dir, "%s/potion", xdg);
    else snprintf(dir, sizeof dir, "%s/.local/share/potion", home ? home : ".");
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
    srand((unsigned)time(NULL) ^ (unsigned)getpid());
    save_init();
    int pick = -1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--reset")) {
            if (remove(save_path) == 0) printf("progress reset: %s removed\n", save_path);
            else printf("nothing to reset: %s doesn't exist\n", save_path);
            return 0;
        }
        if (!strcmp(argv[i], "--level") && i + 1 < argc) { pick = atoi(argv[++i]) - 1; continue; }
        printf("usage: %s [--level N] [--reset]\n", argv[0]);
        return 0;
    }
    load();
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    screen_open("potion");
    dict_load();
    sound_open();
    int lv = 0;
    while (lv < NLEVELS - 1 && solved[lv]) lv++;
    if (pick >= 0 && pick < NLEVELS) lv = pick;
    start(lv);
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
