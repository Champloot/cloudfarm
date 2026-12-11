// potion: a typing game like Potion Craft, where words are the ingredients.
// The potion sits in the cauldron's map. Every word you pour in moves it:
// the first letter sets the way it starts (find it on the letter wheel),
// the last letter the way it ends, and the length how far it goes. Walls
// stop it, bones (x) ruin it. Bring it to the star and it's brewed.
// Only real nouns for things count, each once per potion, and the
// cauldron holds so many letters.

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
    {"first potion", "the first letter on the wheel is where it goes, the length is how far.", 40, {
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
    {"the wall", "go up and over the wall. a wall stops the potion where it hits.", 44, {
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
    {"bones", "an x ruins the potion. thread between them.", 44, {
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
    {"the winding road", "down, up, down.", 60, {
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
    {"in the nest", "the way in is from below, through the gap.", 60, {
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

// ---------------------------------------------------------------- the dictionary

static char **dict;
static int ndict;

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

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
    qsort(dict, ndict, sizeof *dict, cmp_str);
}

static int lower_bound(const char *s) {
    int lo = 0, hi = ndict;
    while (lo < hi) { int m = (lo + hi) / 2; if (strcmp(dict[m], s) < 0) lo = m + 1; else hi = m; }
    return lo;
}
static int is_prefix(const char *s) { int i = lower_bound(s); return i < ndict && !strncmp(dict[i], s, strlen(s)); }
static int is_word(const char *s) { int i = lower_bound(s); return i < ndict && !strcmp(dict[i], s); }

// ---------------------------------------------------------------- the path a word makes
// The map in "steps": a column is 1 wide, a row 2 tall (cells are twice as tall as wide).

#define STEP 2.5          // how far a letter goes
#define DT 0.25           // path resolution
#define NUDGE 0.45        // how much each letter pulls its way
#define MAXPTS 512

typedef struct { float x, y; } Pt;
enum { END_OK, END_WALL, END_BONES };
typedef struct { Pt p[MAXPTS]; int n; int end; } Path;

static float letter_angle(int c) { return (float)((c - 'a') * 2 * PI / 26); }   // a up, clockwise

static int map_at(int lv, float x, float y) {
    int c = (int)floorf(x + 0.5f), r = (int)floorf((y + 1) / 2);
    if (c < 0 || c >= MW || r < 0 || r >= MH) return '#';
    return levels[lv].rows[r][c];
}

static void make_path(int lv, Pt from, const char *w, Path *out) {
    int n = (int)strlen(w);
    out->n = 0;
    out->end = END_OK;
    out->p[out->n++] = from;
    if (!n) return;
    // the first letter is the way it goes; every letter nudges it toward its own
    float a0 = letter_angle(w[0]);
    Pt p = from;
    int per = (int)(STEP / DT);
    for (int l = 0; l < n; l++) {
        float al = letter_angle(w[l]);
        float vx = sinf(a0) + NUDGE * sinf(al), vy = -cosf(a0) - NUDGE * cosf(al);
        float vl = sqrtf(vx * vx + vy * vy);
        vx /= vl; vy /= vl;
        for (int i = 0; i < per; i++) {
            if (out->n >= MAXPTS) return;
            Pt q = {p.x + vx * DT, p.y + vy * DT};
            int m = map_at(lv, q.x, q.y);
            if (m == '#') { out->end = END_WALL; return; }
            p = q;
            out->p[out->n++] = p;
            if (m == 'x') { out->end = END_BONES; return; }
        }
    }
}

// ---------------------------------------------------------------- state

#define MAXWORDS 64
static int level, solved[32];
static Pt start_pt;
static struct { char w[16]; Pt from; int end; } poured[MAXWORDS];
static int npoured, ink_used;
static Pt pos;
static int ruined, brewed;
static char buf[16];
static int blen;
static double typo_t = -10, gclock;
static char msg[160];
static double msg_t = -10;
static Path anim;               // the last word, being poured
static double anim_t = 1;       // 0..1 along it

static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_t = gclock;
}

static int on_star(Pt p) { return map_at(level, p.x, p.y) == '*'; }

static void start(int lv) {
    level = lv;
    npoured = ink_used = ruined = brewed = 0;
    blen = 0; buf[0] = 0;
    anim_t = 1;
    for (int r = 0; r < MH; r++)
        for (int c = 0; c < MW; c++)
            if (levels[lv].rows[r][c] == 'S') start_pt = (Pt){(float)c, (float)(r * 2)};
    pos = start_pt;
    msg[0] = 0;
}

static int used(const char *w) {
    for (int i = 0; i < npoured; i++) if (!strcmp(poured[i].w, w)) return 1;
    return 0;
}

static void pour(void) {
    if (brewed) return;
    if (ruined) { say("the potion is ruined: tab takes the last word back, ctrl+r starts over"); play(S_TYPO, 1); return; }
    if (blen < 3) return;
    if (!is_word(buf)) { say("\"%s\" isn't a thing", buf); play(S_TYPO, 1); typo_t = gclock; return; }
    if (used(buf)) { say("\"%s\" is already in this potion", buf); play(S_TYPO, 1); typo_t = gclock; return; }
    if (ink_used + blen > levels[level].ink) { say("the cauldron is too full for \"%s\"", buf); play(S_TYPO, 1); typo_t = gclock; return; }
    make_path(level, pos, buf, &anim);
    anim_t = 0;
    memcpy(poured[npoured].w, buf, sizeof buf);
    poured[npoured].from = pos;
    poured[npoured].end = anim.end;
    npoured++;
    ink_used += blen;
    pos = anim.p[anim.n - 1];
    blen = 0; buf[0] = 0;
    if (anim.end == END_BONES) ruined = 1;
}

static void undo(void) {
    if (!npoured || brewed) return;
    npoured--;
    ink_used -= (int)strlen(poured[npoured].w);
    pos = poured[npoured].from;
    ruined = 0;
    anim_t = 1;
    say("took \"%s\" back", poured[npoured].w);
}

static void finish_pour(void) {           // the potion has arrived
    if (anim.end == END_BONES) { say("bones! the potion is ruined. tab takes it back"); play(S_HIT, 0.6); }
    else if (on_star(pos)) {
        brewed = 1;
        if (!solved[level]) solved[level] = 1;
        play(S_CATCH, 1.3);
        say(level + 1 < NLEVELS ? "brewed! enter for the next order" : "brewed! that was the last order");
    }
    else if (anim.end == END_WALL) { say("it hit a wall and stopped"); play(S_HIT, 1); }
    else play(S_CATCH, 0.8);
}

static void key(int ch) {
    if (ch == 27) { quit = 1; return; }
    if (ch == 18) { start(level); say("a fresh cauldron"); return; }
    if (anim_t < 1) return;
    if (brewed) {
        if (ch == '\n' && level + 1 < NLEVELS) start(level + 1);
        return;
    }
    if (ch == 9) { undo(); return; }
    if (ch == '\n') { pour(); return; }
    if (ch == 127) { if (blen) buf[--blen] = 0; return; }
    if (ch == 23) { blen = 0; buf[0] = 0; return; }
    ch = tolower(ch);
    if (ch < 'a' || ch > 'z' || blen >= 12) return;
    buf[blen] = (char)ch; buf[blen + 1] = 0;
    if (!is_prefix(buf)) { buf[blen] = 0; typo_t = gclock; play(S_TYPO, 1); return; }
    blen++;
    play(S_KEY, 1 + blen * 0.04);
}

static void tick(double dt) {
    if (anim_t < 1) {
        double len = anim.n * DT;
        anim_t += dt * 40 / (len > 1 ? len : 1);
        if (anim_t >= 1) { anim_t = 1; finish_pour(); }
    }
}

// ---------------------------------------------------------------- drawing

#define MX 2
#define MY 1

static void map_cell(Pt p, int *r, int *c) { *c = (int)floorf(p.x + 0.5f); *r = (int)floorf((p.y + 1) / 2); }

static void draw_path(const Path *P, int upto, attr_t a) {
    for (int i = 1; i < upto && i < P->n; i++) {
        int r, c;
        map_cell(P->p[i], &r, &c);
        int m = levels[level].rows[r][c];
        if (m == '*') cell(MY + r, MX + c, 0xB7, COLOR_PAIR(B_GREEN));
        else cell(MY + r, MX + c, 0xB7, a);
    }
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
    Path P;
    int done = npoured - (anim_t < 1);           // the one being poured is drawn as it goes
    for (int i = 0; i < done; i++) {
        make_path(level, poured[i].from, poured[i].w, &P);
        draw_path(&P, P.n, COLOR_PAIR(C_MANA) | A_DIM);
    }
    Pt here = pos;
    if (anim_t < 1) {
        int k = (int)(anim_t * anim.n);
        if (k >= anim.n) k = anim.n - 1;
        draw_path(&anim, k, COLOR_PAIR(C_MANA));
        here = anim.p[k];
    } else if (blen && !brewed && !ruined) {   // where this word would take it
        make_path(level, pos, buf, &P);
        int ok = is_word(buf) && !used(buf) && ink_used + blen <= L->ink;
        draw_path(&P, P.n, ok ? COLOR_PAIR(C_TYPED) | A_BOLD : DIM);
        int r, c;
        map_cell(P.p[P.n - 1], &r, &c);
        if (P.end == END_BONES) cell(MY + r, MX + c, 'x', COLOR_PAIR(C_TYPO) | A_BOLD | A_REVERSE);
        else if (P.end == END_WALL) cell(MY + r, MX + c, '!', COLOR_PAIR(C_TYPO) | A_BOLD);
        else cell(MY + r, MX + c, 'o', ok ? COLOR_PAIR(C_TYPED) | A_BOLD : DIM);
    }
    int r, c;
    map_cell(here, &r, &c);
    attr_t pa = ruined && anim_t >= 1 ? COLOR_PAIR(C_DANGER) | A_BOLD : COLOR_PAIR(C_GOLD) | A_BOLD;
    if (brewed) pa = COLOR_PAIR(C_TYPED) | A_BOLD;
    cell(MY + r, MX + c, 0x25CF, pa);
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
    put(cy + 9, cx - 15, "length:       how far", DIM);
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
    // the cauldron: letters used, and what this word would take
    put(y + 1, MX, "cauldron", COLOR_PAIR(C_TEXT));
    int bw = 40, used_c = ink_used * bw / L->ink, more = (ink_used + blen) * bw / L->ink;
    for (int i = 0; i < bw; i++) {
        attr_t a = i < used_c ? COLOR_PAIR(C_MANA) : i < more ? COLOR_PAIR(C_GOLD) : COLOR_PAIR(C_TRACK);
        cell(y + 1, MX + 9 + i, i < more ? 0x2588 : 0xB7, a);
    }
    snprintf(line, sizeof line, "%d/%d letters", ink_used + blen, L->ink);
    put(y + 1, MX + 11 + bw, line, ink_used + blen > L->ink ? COLOR_PAIR(C_TYPO) : DIM);
    // the words in it
    int x = MX;
    put(y + 2, x, "in it:", DIM);
    x += 7;
    if (!npoured) put(y + 2, x, "nothing yet", DIM);
    for (int i = 0; i < npoured && x < W - 14; i++) {
        attr_t a = poured[i].end == END_BONES ? COLOR_PAIR(C_DANGER) : COLOR_PAIR(C_MANA);
        put(y + 2, x, poured[i].w, a);
        x += (int)strlen(poured[i].w) + 2;
    }
    // what is being typed
    int iy = y + 4;
    put(iy, MX, ">", COLOR_PAIR(C_TEXT) | A_BOLD);
    int typo = gclock - typo_t < 0.3;
    attr_t ba = is_word(buf) ? (used(buf) ? COLOR_PAIR(C_DIM) | A_BOLD : COLOR_PAIR(C_TYPED) | A_BOLD) : COLOR_PAIR(C_TEXT) | A_BOLD;
    put(iy, MX + 2, buf, typo ? COLOR_PAIR(C_TYPO) | A_BOLD : ba);
    if (blen >= 3 && is_word(buf) && !used(buf)) put(iy, MX + 4 + blen, "enter to pour", DIM);
    else if (blen && !is_word(buf)) put(iy, MX + 4 + blen, "...", DIM);
    if (msg[0] && (brewed || ruined || gclock - msg_t < 4)) {
        attr_t a = brewed ? COLOR_PAIR(C_GOLD) | A_BOLD : ruined ? COLOR_PAIR(C_DANGER) : COLOR_PAIR(C_TEXT);
        put(iy + 1, MX, msg, a);
    }
    put(H - 1, MX, "enter pour  tab take back  ctrl+w clear  ctrl+r start over  esc quit", DIM);
    cursor_y = iy;
    cursor_x = MX + 2 + blen;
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
