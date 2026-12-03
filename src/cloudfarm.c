// cloudfarm: an idle typing game in the terminal.
//
// Corn bushes shoot words up (one on the right at first, up to 5 bought); they fall into 4 piles (the smallest pile
// first) and stack. A pile is a stack: only its top word can be typed.
// Each word gives clouds (☁). A cow walks from the left towards the corn;
// solve the sum in its bubble (type the answer) to send it back to the start. If it gets there, it eats
// the corn and no words come for a while.
// Shop items start with a colon, so they never clash with words.
// Type ":golem" to buy a golem, then a pile number to put it there (one golem
// per pile). It takes the bottom word off the pile into its hands and types it,
// slowly; nothing can knock that word out. Two digits ("13") move a golem
// from pile 1 to 3, with the word it holds.
// ":upgrade", then a pile number: that golem types faster (3 levels each).
// ":sun" (once) makes words come faster. ":bush" buys one more bush.
// ":crow" puts a crow on a bush: it caws at the cow every few seconds and
// sends it back; it flies off when the cow comes too close.

#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <ncurses.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "words.h"

#define CLOUD "\xe2\x98\x81"   // ☁ in UTF-8

// ---------------------------------------------------------------- config

static struct {
    double spawn_min, spawn_max, word_base, word_per_letter, fly_secs;
    double cow_speed, cow_push, cow_back_speed, cow_first_delay, cow_rest;
    double eat_secs, wilt_secs, shoo_value;
    double golem_cost, golem_growth, golem_pause;
    double golem_secs[4];        // seconds per letter at level 0..3
    double upgrade_cost[4];      // [1..3]: price of level 1..3
    double sun_cost, sun_mult;
    double crow_cost, crow_growth, crow_every_min, crow_every_max, crow_stop, crow_scare, crow_back_min, crow_back_max;
    double bush_cost, bush_growth;
    double pile_cost, pile_growth, pile_cap;
    double autosave_secs;
    double streak_first, streak_max, streak_loss;   // steps 2, 4, 8 ... 1024; a typo: -streak_loss words
    double shield_words;                            // at the top step: a shield every N words
    double streak_on;                               // 0: no streak, typos cost nothing (for now)
    double cow_enter;                               // columns/s while the cow walks in from the edge
    double early_words, early_min, early_max;       // the first N words are this long
    double boss_at, boss_cps, boss_growth, boss_reward, boss_loss, speed;
} cfg = {
    .spawn_min = 2, .spawn_max = 5, .word_base = 0, .word_per_letter = 2, .fly_secs = 0.9,
    .cow_speed = 2, .cow_push = 20, .cow_back_speed = 40,
    .cow_first_delay = 10, .cow_rest = 4,
    .eat_secs = 3, .wilt_secs = 60, .shoo_value = 0,
    .golem_cost = 125, .golem_growth = 1.15, .golem_pause = 0,
    .golem_secs = {2, 1, 0.5, 0.25}, .upgrade_cost = {0, 300, 600, 900},
    .sun_cost = 1500, .sun_mult = 2,   // suns: 1500, 3000, 4500 ...; each +100% words
    .crow_cost = 40, .crow_growth = 2, .crow_every_min = 10, .crow_every_max = 10, .crow_stop = 2, .crow_scare = 0.125,
    .crow_back_min = 60, .crow_back_max = 120,
    .bush_cost = 35, .bush_growth = 10,
    .pile_cost = 60, .pile_growth = 10, .pile_cap = 8,
    .autosave_secs = 30,
    .streak_first = 2, .streak_max = 1024, .streak_loss = 0, .shield_words = 10, .streak_on = 1, .cow_enter = 10,
    .early_words = 100, .early_min = 3, .early_max = 6,
    .boss_at = 200, .boss_cps = 3, .boss_growth = 1.1, .boss_reward = 5, .boss_loss = 0.25, .speed = 1,
};

static void cfg_set(const char *key, double v) {
    if (!strcmp(key, "spawn_every")) { cfg.spawn_min = cfg.spawn_max = v; return; }   // a fixed pause
    static const struct { const char *k; double *p; } keys[] = {
        {"spawn_min", &cfg.spawn_min}, {"spawn_max", &cfg.spawn_max}, {"word_base", &cfg.word_base},
        {"word_per_letter", &cfg.word_per_letter},
        {"crow_cost", &cfg.crow_cost}, {"crow_growth", &cfg.crow_growth},
        {"crow_every_min", &cfg.crow_every_min}, {"crow_every_max", &cfg.crow_every_max}, {"crow_stop", &cfg.crow_stop}, {"crow_scare", &cfg.crow_scare},
        {"bush_cost", &cfg.bush_cost}, {"bush_growth", &cfg.bush_growth},
        {"pile_cost", &cfg.pile_cost}, {"pile_growth", &cfg.pile_growth}, {"pile_cap", &cfg.pile_cap},
        {"crow_back_min", &cfg.crow_back_min}, {"crow_back_max", &cfg.crow_back_max},
        {"fly_secs", &cfg.fly_secs}, {"cow_speed", &cfg.cow_speed},
 {"cow_push", &cfg.cow_push},
        {"cow_back_speed", &cfg.cow_back_speed}, {"cow_first_delay", &cfg.cow_first_delay},
        {"cow_rest", &cfg.cow_rest}, {"eat_secs", &cfg.eat_secs},
        {"wilt_secs", &cfg.wilt_secs}, {"shoo_value", &cfg.shoo_value},
        {"golem_cost", &cfg.golem_cost}, {"golem_growth", &cfg.golem_growth},
        {"autosave_secs", &cfg.autosave_secs}, {"golem_pause", &cfg.golem_pause},
        {"streak_first", &cfg.streak_first}, {"streak_max", &cfg.streak_max},
        {"streak_loss", &cfg.streak_loss}, {"shield_words", &cfg.shield_words},
        {"streak_on", &cfg.streak_on}, {"cow_enter", &cfg.cow_enter},
        {"early_words", &cfg.early_words},
        {"boss_at", &cfg.boss_at}, {"boss_cps", &cfg.boss_cps}, {"boss_growth", &cfg.boss_growth},
        {"boss_reward", &cfg.boss_reward}, {"boss_loss", &cfg.boss_loss}, {"speed", &cfg.speed}, {"early_min", &cfg.early_min}, {"early_max", &cfg.early_max},
        {"golem_secs", &cfg.golem_secs[0]}, {"golem_secs_1", &cfg.golem_secs[1]},
        {"golem_secs_2", &cfg.golem_secs[2]}, {"golem_secs_3", &cfg.golem_secs[3]},
        {"upgrade_1", &cfg.upgrade_cost[1]}, {"upgrade_2", &cfg.upgrade_cost[2]},
        {"upgrade_3", &cfg.upgrade_cost[3]},
        {"sun_cost", &cfg.sun_cost}, {"sun_mult", &cfg.sun_mult},
    };
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++)
        if (!strcmp(key, keys[i].k)) { *keys[i].p = v; return; }
    fprintf(stderr, "cloudfarm.ini: unknown key '%s' (ignored)\n", key);
}

// cloudfarm.ini: "key = number" lines, '#' comments.
// Looked for in $CLOUDFARM_INI, then the current folder, then next to the binary.
static void cfg_load(void) {
    char path[PATH_MAX];
    const char *env = getenv("CLOUDFARM_INI");
    FILE *f = NULL;
    if (env) f = fopen(env, "r");
    if (!f) f = fopen("cloudfarm.ini", "r");
    if (!f) {
        ssize_t n = readlink("/proc/self/exe", path, sizeof path - 32);
        if (n > 0) {
            path[n] = '\0';
            char *slash = strrchr(path, '/');
            if (slash) { strcpy(slash + 1, "cloudfarm.ini"); f = fopen(path, "r"); }
        }
    }
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char *h = strchr(line, '#');
        if (h) *h = '\0';
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *k = line, *v = eq + 1;
        while (isspace((unsigned char)*k)) k++;
        char *e = k + strlen(k);
        while (e > k && isspace((unsigned char)e[-1])) *--e = '\0';
        char *end;
        double d = strtod(v, &end);
        if (end == v || !*k) continue;
        cfg_set(k, d);
    }
    fclose(f);
}

// ---------------------------------------------------------------- state

#define NPILES 4          // at most; one at first, the rest are bought (":pile")
#define PMAX 48
#define WORD_LEN 24
#define MAXFLY 16

typedef struct { char text[WORD_LEN]; } Brick;
typedef struct {
    Brick b[PMAX];
    int n;
    int golem;              // 0 or 1: one golem per pile
    int level;              // the golem's upgrades, 0..3
    char held[WORD_LEN];    // the word in the golem's hands ("" = none)
    int held_n;             // letters of it typed
    double prog;            // 0..1 of the next letter
    double take_at;         // when the golem takes the next word (it pauses first)
    int lock;               // 1 + the word you are typing (it may be under the top now), 0 none
} Pile;
typedef struct { char text[WORD_LEN]; double born; int pile, from; } Flyer;   // from: the bush
typedef struct { char text[24]; int x, y; double born; int golem; } Pop;

static struct {
    double clouds, total;
    long words, shoos, eaten, typos, by_golem, lost;
    long heap;                  // words that fell off the piles: at boss_at, a boss
    long bosses, boss_wins;
    long streak, best_streak;   // your clean words; a typo takes a part of it away
    int shield;                 // 0/1: takes one typo (earned at the top step)
    long shield_prog;           // words towards the next shield
} st;

static Pile piles[NPILES];
static int npiles = 1;
static Flyer fly[MAXFLY];
static int nfly;
static Pop pops[16];
static int ngolems;
static int sun;            // bought once

#define MAX_LEVEL 3
static int upgrading;      // "upgrade" typed, waits for a pile number

static struct {
    int on, eating;
    double x;           // left edge of the sprite, in columns
    double back;        // columns still to go back
    double next_at;     // when it comes out (when !on)
    double eat_until;
    int eats;           // the bush being eaten
    double stop_until;  // a crow cawed: it stands still till then
    char sum[40];       // the sum in its bubble: "(3 + 4) * 2"
    char answer[12];    // "14"
} cow;

// Corn bushes: [0] on the right, from the start; each bought one stands
// further left, so the cow meets the newest first. Each one wilts on its
// own after it's eaten. A bush may have a crow on top: it caws at the cow
// (sends it back); when the cow gets within crow_scare of the width, it
// flies off and comes back 1-2 minutes later.
#define MAXBUSH 5
typedef struct {
    double wilt_until, next_spawn;
    int crow, crow_here;
    double next_caw;      // when it may caw again
    double cawed_at;      // for the "CAW!" on screen
    double left_at;       // for the flying-off picture
    double back_at;       // when it comes back (when !crow_here)
} Bush;
static Bush bush[MAXBUSH];
static int nbush = 1;
static int crowing;       // a crow was bought and waits for a bush number
static double last_save;
static char buf[WORD_LEN];
static int blen;
static int placing;       // a golem was bought and waits for a pile number
static int moving;        // ":move" typed: two pile numbers follow
static int move_from;     // 1..4: the first of them
static double typo_until;
static char msg[160];
static double msg_until;
static volatile sig_atomic_t quit;
static char save_path[PATH_MAX];

static double gclock;      // game time: stops while you fight a boss

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}

static void say(double t, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_until = t + 4;
}

static double golem_price(void) { return ceil(cfg.golem_cost * pow(cfg.golem_growth, ngolems)); }

// numbers: 12, 1.2k, 3.4M ...
static const char *num(double v) {
    static char ring[8][32];
    static int k;
    char *s = ring[k++ & 7];
    static const char *suf[] = {"", "k", "M", "B", "T", "Qa", "Qi"};
    int i = 0;
    while (v >= 10000 && i < 6) { v /= 1000; i++; }
    if (i == 0) snprintf(s, 32, "%.0f", floor(v));
    else if (fabs(v - round(v)) < 0.05) snprintf(s, 32, "%.0f%s", round(v), suf[i]);   // 10k, not 10.0k
    else snprintf(s, 32, "%.1f%s", v, suf[i]);
    return s;
}

// ---------------------------------------------------------------- save

static void save_init(void) {
    const char *env = getenv("CLOUDFARM_SAVE");
    if (env) { snprintf(save_path, sizeof save_path, "%s", env); return; }
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    char dir[PATH_MAX - 32];
    if (xdg && *xdg) snprintf(dir, sizeof dir, "%s/typed_stories", xdg);
    else if (home) snprintf(dir, sizeof dir, "%s/.local/share/typed_stories", home);
    else { snprintf(save_path, sizeof save_path, "cloudfarm.sav"); return; }
    for (char *p = dir + 1; *p; p++)
        if (*p == '/') { *p = '\0'; mkdir(dir, 0755); *p = '/'; }
    mkdir(dir, 0755);
    snprintf(save_path, sizeof save_path, "%s/cloudfarm.sav", dir);
}

static void save(void) {
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", save_path);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "clouds %.3f\ntotal %.3f\nwords %ld\nshoos %ld\neaten %ld\ntypos %ld\nby_golem %ld\nlost %ld\nsun %d\nbushes %d\npiles %d\nstreak %ld\nbest_streak %ld\nshield %d\nshield_prog %ld\nheap %ld\nbosses %ld\nboss_wins %ld\n",
            st.clouds, st.total, st.words, st.shoos, st.eaten, st.typos, st.by_golem, st.lost, sun, nbush, npiles, st.streak, st.best_streak, st.shield, st.shield_prog, st.heap, st.bosses, st.boss_wins);
    for (int b = 0; b < nbush; b++) if (bush[b].crow) fprintf(f, "crow_on %d\n", b + 1);
    for (int p = 0; p < NPILES; p++) {
        fprintf(f, "pile %d %d", p + 1, piles[p].golem);
        for (int i = 0; i < piles[p].n; i++) fprintf(f, " %s", piles[p].b[i].text);
        fputc('\n', f);
        if (piles[p].held[0]) fprintf(f, "held %d %s %d\n", p + 1, piles[p].held, piles[p].held_n);
        if (piles[p].golem && piles[p].level) fprintf(f, "level %d %d\n", p + 1, piles[p].level);
    }
    if (fclose(f) == 0) rename(tmp, save_path);
}

static void load(void) {
    FILE *f = fopen(save_path, "r");
    if (!f) return;
    char line[2048], k[64];
    double v;
    int extra = 0, old_upgrade = 0, have_npiles = 0;
    while (fgets(line, sizeof line, f)) {
        int p, g, off;
        if (sscanf(line, "pile %d %d%n", &p, &g, &off) == 2 && p >= 1 && p <= NPILES) {
            Pile *pl = &piles[p - 1];
            if (g > 0) { pl->golem = 1; ngolems++; extra += g - 1; }   // old saves: several per pile
            char *s = strtok(line + off, " \t\r\n");
            for (; s && pl->n < PMAX; s = strtok(NULL, " \t\r\n"))
                snprintf(pl->b[pl->n++].text, WORD_LEN, "%s", s);
            continue;
        }
        char w[WORD_LEN];
        int hn;
        if (sscanf(line, "level %d %d", &p, &hn) == 2 && p >= 1 && p <= NPILES) {
            piles[p - 1].level = hn < 0 ? 0 : hn > MAX_LEVEL ? MAX_LEVEL : hn;
            continue;
        }
        if (sscanf(line, "held %d %23s %d", &p, w, &hn) == 3 && p >= 1 && p <= NPILES) {
            snprintf(piles[p - 1].held, WORD_LEN, "%s", w);
            piles[p - 1].held_n = hn < 0 ? 0 : hn;
            continue;
        }
        if (sscanf(line, "%63s %lf", k, &v) != 2) continue;
        if (!strcmp(k, "clouds")) st.clouds = v;
        else if (!strcmp(k, "total")) st.total = v;
        else if (!strcmp(k, "words")) st.words = (long)v;
        else if (!strcmp(k, "shoos")) st.shoos = (long)v;
        else if (!strcmp(k, "eaten")) st.eaten = (long)v;
        else if (!strcmp(k, "typos")) st.typos = (long)v;
        else if (!strcmp(k, "by_golem")) st.by_golem = (long)v;
        else if (!strcmp(k, "streak")) st.streak = (long)v;
        else if (!strcmp(k, "best_streak")) st.best_streak = (long)v;
        else if (!strcmp(k, "shield")) st.shield = v != 0;
        else if (!strcmp(k, "heap")) st.heap = (long)v;
        else if (!strcmp(k, "bosses")) st.bosses = (long)v;
        else if (!strcmp(k, "boss_wins")) st.boss_wins = (long)v;
        else if (!strcmp(k, "shield_prog")) st.shield_prog = (long)v;
        else if (!strcmp(k, "lost")) st.lost = (long)v;
        else if (!strcmp(k, "upgrade")) old_upgrade = v != 0;   // old saves: one upgrade for all
        else if (!strcmp(k, "sun")) sun = v < 0 ? 0 : (int)v;
        else if (!strcmp(k, "crow")) { if (v) bush[0].crow = bush[0].crow_here = 1; }   // old saves: one crow
        else if (!strcmp(k, "piles")) have_npiles = v < 1 ? 1 : v > NPILES ? NPILES : (int)v;
        else if (!strcmp(k, "bushes")) nbush = v < 1 ? 1 : v > MAXBUSH ? MAXBUSH : (int)v;
        else if (!strcmp(k, "crow_on") && v >= 1 && v <= MAXBUSH) bush[(int)v - 1].crow = bush[(int)v - 1].crow_here = 1;
    }
    fclose(f);
    if (have_npiles) npiles = have_npiles;
    else for (int p = 0; p < NPILES; p++)               // old saves: as many piles as are in use
        if (piles[p].n || piles[p].golem) npiles = p + 1;
    for (int p = 0; p < npiles && extra > 0; p++)       // spare golems go to free piles
        if (!piles[p].golem) { piles[p].golem = 1; ngolems++; extra--; }
    for (int p = 0; p < NPILES; p++)
        if (piles[p].golem && old_upgrade && !piles[p].level) piles[p].level = 1;
    for (int p = 0; p < NPILES; p++)                    // a word held with no golem goes back
        if (!piles[p].golem && piles[p].held[0]) {
            if (piles[p].n < PMAX) snprintf(piles[p].b[piles[p].n++].text, WORD_LEN, "%s", piles[p].held);
            piles[p].held[0] = '\0';
        }
}

// ---------------------------------------------------------------- layout
//
//   row 0        top line
//   sky          words fly here, piles grow up from the shelf
//   shelf        ▀▀▀ under each pile
//   shelf+1      pile numbers and golems
//   ...          the cow's bubble and the cow, the corn on the right
//   ground       the ground line
//   ground+1     shop line
//   H-1          what you type

static const char *const COW[] = {
    "            ^__^",
    "    _______/(oo)",
    "/\\/(       /(__)",
    "   | w----||    ",
    "   ||     ||    ",
};
static const char *const COW_LEGS2 = "   /\\     /\\    ";
static const char *const COW_EAT[] = {
    "                ",
    "    _______     ",
    "/\\/(       \\    ",
    "   | w----||(oo)",
    "   ||     ||(__)",
};
#define COW_W 16
#define COW_H 5

static const char *const CORN[] = {
    "  \\|/  ",
    " (@@@) ",
    " (@@@) ",
    " \\(@)/ ",
    "   |   ",
    "   |   ",
};
static const char *const CORN_DEAD[] = {
    "       ",
    "       ",
    "    ,  ",
    "   _|  ",
    "  / |\\ ",
    "   |   ",
};
#define CORN_W 7
#define CORN_H 6

static int W, H;

static int ground(void) { return H - 3; }
static int shelf(void) { return ground() - COW_H - 6; }   // labels, golem progress, a gap, 3 rows of bubble
// at most pile_cap words in a pile (and as many as fit on the screen)
static int pile_max(void) {
    int m = shelf() - 2;
    if (m > (int)cfg.pile_cap) m = (int)cfg.pile_cap;
    return m < 1 ? 1 : m > PMAX ? PMAX : m;
}
static int pile_cx(int p) { return W * (2 * p + 1) / (2 * npiles); }
// [0] at the right edge; the 5 bushes spread evenly over the right half,
// each bought one further left, the last one at the middle of the screen
static int corn_x(int b) {
    int right = W - 2 - CORN_W, mid = W / 2;
    return right - (int)lround((right - mid) * b / (double)(MAXBUSH - 1));
}
static int alive(int b, double t) { return b < nbush && t >= bush[b].wilt_until; }
static int pile_y(int i) { return shelf() - 1 - i; }      // row of the i-th word from the bottom

// ---------------------------------------------------------------- game

static void pop(const char *text, int x, int y, int golem, double t) {
    for (int p = 0; p < 16; p++)
        if (pops[p].born == 0 || t - pops[p].born > 1) {
            snprintf(pops[p].text, sizeof pops[p].text, "%s", text);
            pops[p].x = x; pops[p].y = y; pops[p].born = t; pops[p].golem = golem;
            return;
        }
}

// a word gives more the longer it is
static double word_value(const char *w) { return cfg.word_base + cfg.word_per_letter * (double)strlen(w); }

// The streak goes in steps of powers of two: 2, 4, 8 ... up to 1024.
// The step you have reached is also the bonus in percent: 8 words +8%,
// 64 words +64%, 1024 words +1024%. The next step is the goal. A typo
// takes streak_loss words away (1).
static long streak_step(long n) {        // the step reached, 0 if none
    long s = 0;
    for (long k = (long)cfg.streak_first; k <= (long)cfg.streak_max && n >= k; k *= 2) s = k;
    return s;
}
static long streak_goal(long n) {        // the next step (the top one once it's reached)
    long k = (long)cfg.streak_first;
    while (k <= n && k * 2 <= (long)cfg.streak_max) k *= 2;
    return k;
}
static double streak_bonus(long n) { return streak_step(n) / 100.0; }

static void earn(const char *w, int x, int y, int by_golem, double t) {
    char s[32];
    double v = word_value(w);
    (void)by_golem;
    if (cfg.streak_on) {                 // every word harvested: corn experience grows
        st.streak++;
        if (st.streak > st.best_streak) st.best_streak = st.streak;
        if (st.streak == streak_step(st.streak))
            say(t, "corn experience %ld: words give +%ld%% now", st.streak, st.streak);
        // at the top step every few words earn a shield against one typo (one at a time)
        if (cfg.streak_loss > 0 && st.streak >= (long)cfg.streak_max && !st.shield && ++st.shield_prog >= (long)cfg.shield_words) {
            st.shield = 1;
            st.shield_prog = 0;
            say(t, "a shield! it takes your next typo");
        }
    }
    if (cfg.streak_on) v = round(v * (1 + streak_bonus(st.streak)));   // your streak pays for golems' words too
    snprintf(s, sizeof s, "+%s" CLOUD, num(v));
    pop(s, x, y, by_golem, t);
    st.clouds += v;
    st.total += v;
    st.words++;
    if (by_golem) st.by_golem++;
}

// you typed word i of pile p (the top one, or the one you had started
// before another word landed on it)
static void collect(int p, int i, double t) {
    Pile *pl = &piles[p];
    if (i < 0 || i >= pl->n) return;
    earn(pl->b[i].text, pile_cx(p) - 2, pile_y(i), 0, t);
    memmove(&pl->b[i], &pl->b[i + 1], (size_t)(pl->n - i - 1) * sizeof *pl->b);
    pl->n--;
    pl->lock = 0;
}

static int word_in_play(const char *s) {
    for (int p = 0; p < NPILES; p++)
        for (int i = 0; i < piles[p].n; i++)
            if (!strcmp(piles[p].b[i].text, s)) return 1;
    for (int p = 0; p < NPILES; p++) if (!strcmp(piles[p].held, s)) return 1;
    for (int i = 0; i < nfly; i++) if (!strcmp(fly[i].text, s)) return 1;
    return 0;
}

static int heading(int p) {           // words on the pile + words flying to it
    int n = piles[p].n;
    for (int i = 0; i < nfly; i++) if (fly[i].pile == p) n++;
    return n;
}

static void spawn_word(double t, int from) {
    if (nfly >= MAXFLY) return;
    const char *s = NULL;
    int early = st.words < (long)cfg.early_words;   // the first words: 5..8 letters
    for (int tries = 0, skips = 0; tries < 30 && !s; tries++) {
        const char *c = WORDS[rand() % NWORDS];
        int len = (int)strlen(c);
        if (early && (len < (int)cfg.early_min || len > (int)cfg.early_max) && skips++ < 2000) { tries--; continue; }
        if (!word_in_play(c)) s = c;
    }
    if (!s) return;
    // the smallest pile; ties: a random one of them
    int best = INT_MAX, pick = 0, ties = 0;
    for (int p = 0; p < npiles; p++) {
        int h = heading(p);
        if (h < best) { best = h; pick = p; ties = 1; }
        else if (h == best && rand() % ++ties == 0) pick = p;
    }
    Flyer *f = &fly[nfly++];
    snprintf(f->text, sizeof f->text, "%s", s);
    f->born = t;
    f->pile = pick;
    f->from = from;
}

static void land(int i, double t) {
    Flyer f = fly[i];
    fly[i] = fly[--nfly];
    Pile *pl = &piles[f.pile];
    if (f.pile >= npiles) return;
    if (pl->n >= pile_max()) {        // full: the bottom word falls out
        st.lost++;
        st.heap++;                    // to the heap of lost words
        say(t, "pile %d is full: \"%s\" at the bottom is gone", f.pile + 1, pl->b[0].text);
        pop("*poof*", pile_cx(f.pile) + 8, pile_y(0), 0, t);   // beside the pile, not over it
        memmove(&pl->b[0], &pl->b[1], (size_t)(pl->n - 1) * sizeof *pl->b);
        pl->n--;
        if (pl->lock) pl->lock--;     // what you were typing moved down (or fell out)
    }
    Brick *b = &pl->b[pl->n++];
    snprintf(b->text, sizeof b->text, "%s", f.text);
}

// the base speed times the number of bushes that are up: with 3 bushes up
// it walks 3 times as fast, with 4 of 5 eaten as if there were just one
static double cow_speed(double t) {
    (void)t;
    return cfg.cow_speed;           // it doesn't speed up
}

static int rnd(int lo, int hi) { return lo + rand() % (hi - lo + 1); }

// a new sum for the cow's bubble: + - * /, brackets, small numbers, the
// answer a whole number from 0 up
static void new_sum(void) {
    char old[12];
    snprintf(old, sizeof old, "%s", cow.answer);
    do {
        int a, b, c, r;
        switch (rand() % 8) {
        case 0: a = rnd(2, 30); b = rnd(2, 30); r = a + b; snprintf(cow.sum, sizeof cow.sum, "%d + %d", a, b); break;
        case 1: a = rnd(5, 40); b = rnd(1, a); r = a - b; snprintf(cow.sum, sizeof cow.sum, "%d - %d", a, b); break;
        case 2: a = rnd(2, 9); b = rnd(2, 9); r = a * b; snprintf(cow.sum, sizeof cow.sum, "%d * %d", a, b); break;
        case 3: b = rnd(2, 9); r = rnd(2, 9); a = b * r; snprintf(cow.sum, sizeof cow.sum, "%d / %d", a, b); break;
        case 4: a = rnd(1, 9); b = rnd(1, 9); c = rnd(2, 5); r = (a + b) * c; snprintf(cow.sum, sizeof cow.sum, "(%d + %d) * %d", a, b, c); break;
        case 5: a = rnd(4, 12); b = rnd(1, a - 1); c = rnd(2, 5); r = (a - b) * c; snprintf(cow.sum, sizeof cow.sum, "(%d - %d) * %d", a, b, c); break;
        case 6: a = rnd(2, 9); b = rnd(2, 9); c = rnd(1, a * b); r = a * b - c; snprintf(cow.sum, sizeof cow.sum, "%d * %d - %d", a, b, c); break;
        default: b = rnd(2, 5); c = rnd(2, 6); a = b * c; r = rnd(1, 9); snprintf(cow.sum, sizeof cow.sum, "%d / %d + %d", a, b, r); r += c; break;
        }
        snprintf(cow.answer, sizeof cow.answer, "%d", r);
    } while (!strcmp(cow.answer, old));
}

static void crow_tick(double t);

// a random pause before a bush's next word; the sun makes it shorter
static double spawn_pause(void) {
    double p = cfg.spawn_min + (cfg.spawn_max - cfg.spawn_min) * (rand() / (double)RAND_MAX);
    return p / (1 + sun * (cfg.sun_mult - 1));   // 1 sun x2, 2 suns x3 ...
}

static void tick(double t, double dt) {
    crow_tick(t);
    // flying words land
    for (int i = 0; i < nfly; i++)
        if (t - fly[i].born >= cfg.fly_secs) { land(i, t); i--; }

    // each bush shoots words, unless it was eaten (or is being eaten)
    for (int b = 0; b < nbush; b++) {
        if (!alive(b, t) || (cow.eating && cow.eats == b)) { bush[b].next_spawn = t + 1; continue; }
        if (t >= bush[b].next_spawn) {
            spawn_word(t, b);
            bush[b].next_spawn = t + spawn_pause();
        }
    }

    // a golem takes the bottom word into its hands and types it
    for (int p = 0; p < NPILES; p++) {
        Pile *pl = &piles[p];
        if (!pl->golem) continue;
        if (!pl->held[0]) {
            if (!pl->n) { pl->prog = 0; pl->take_at = 0; continue; }
            // you are typing the top word: the golem waits until you finish or erase it
            // it takes the bottom word; if that's the one you are typing, it waits
            if (pl->lock == 1) { pl->prog = 0; pl->take_at = 0; continue; }
            // a pause before it takes the word
            if (!pl->take_at) pl->take_at = t + cfg.golem_pause;
            if (t < pl->take_at) continue;
            pl->take_at = 0;
            snprintf(pl->held, WORD_LEN, "%s", pl->b[0].text);
            memmove(&pl->b[0], &pl->b[1], (size_t)(pl->n - 1) * sizeof *pl->b);
            pl->n--;
            if (pl->lock) pl->lock--;     // the word you are typing moved down one
            pl->held_n = 0;
            pl->prog = 0;
        }
        pl->prog += dt / cfg.golem_secs[pl->level];
        while (pl->prog >= 1) {
            pl->prog -= 1;
            if (++pl->held_n >= (int)strlen(pl->held)) {
                earn(pl->held, pile_cx(p) + 4, shelf() + 1, 1, t);
                pl->held[0] = '\0';
                pl->prog = 0;
                break;
            }
        }
    }

    // the cow
    if (!cow.on) {
        if (t >= cow.next_at && alive(0, t)) {
            cow.on = 1; cow.eating = 0; cow.x = -COW_W; cow.back = 0;   // just behind the left edge
            cow.stop_until = 0;
            new_sum();
        }
    } else if (cow.eating) {
        if (t >= cow.eat_until) {
            int b = cow.eats;
            cow.eating = 0;
            bush[b].wilt_until = t + cfg.wilt_secs;
            st.eaten++;
            if (b == 0) {                  // the last bush on the right: the cow goes home, fed
                cow.on = 0;
                cow.next_at = bush[b].wilt_until + cfg.cow_rest;
                say(t, "the cow ate the corn on the right. it regrows in %.0fs", cfg.wilt_secs);
            } else say(t, "the cow ate bush %d and walks on!", b + 1);
        }
    } else if (cow.back > 0) {
        double m = cfg.cow_back_speed * dt;
        if (m > cow.back) m = cow.back;
        cow.x -= m;
        cow.back -= m;
        if (cow.x < -COW_W / 2) { cow.x = -COW_W / 2; cow.back = 0; }   // half behind the edge at most
    } else {
        double before = cow.x + COW_W;   // the nose
        double v = cow_speed(t);
        if (cow.x < 0 && v < cfg.cow_enter) v = cfg.cow_enter;   // walks in quickly, then its own pace
        if (t < cow.stop_until) v = 0;    // a crow cawed: it stands still for a moment
        cow.x += v * dt;
        for (int b = nbush - 1; b >= 0; b--)   // a living bush the nose just reached: eat it
            if (alive(b, t) && before <= corn_x(b) && cow.x + COW_W >= corn_x(b)) {
                cow.x = corn_x(b) - COW_W;
                cow.eating = 1;
                cow.eats = b;
                cow.eat_until = t + cfg.eat_secs;
                break;
            }
    }
}

static int crow_x(int b) { return corn_x(b) + 1; }   // on top of its bush

static void crow_tick(double t) {
    double nose = cow.x + COW_W;
    for (int b = 0; b < nbush; b++) {
        Bush *k = &bush[b];
        if (!k->crow) continue;
        int close = cow.on && nose > crow_x(b) - W * cfg.crow_scare;
        if (!k->crow_here) {
            if (t < k->back_at) continue;
            if (close) { k->back_at = t + 5; continue; }   // not while the cow is right there
            k->crow_here = 1;
            k->next_caw = t + 1;
            say(t, "the crow of bush %d is back", b + 1);
            continue;
        }
        if (close) {                                     // too close: off it goes
            k->crow_here = 0;
            k->left_at = t;
            k->back_at = t + cfg.crow_back_min + (cfg.crow_back_max - cfg.crow_back_min) * (rand() / (double)RAND_MAX);
            say(t, "the crow of bush %d flew off. back in a minute or two", b + 1);
            continue;
        }
        if (cow.on && !cow.eating && nose > 0 && t >= k->next_caw) {   // the cow is on screen: CAW
            cow.stop_until = t + cfg.crow_stop;                        // it stops for 2 s
            k->cawed_at = t;
            k->next_caw = t + cfg.crow_every_min + (cfg.crow_every_max - cfg.crow_every_min) * (rand() / (double)RAND_MAX);
        }
    }
}

static double pile_price(void) { return ceil(cfg.pile_cost * pow(cfg.pile_growth, npiles - 1)); }
static int ncrows(void) { int n = 0; for (int b = 0; b < MAXBUSH; b++) n += bush[b].crow; return n; }
static int free_bush(void) { for (int b = 0; b < nbush; b++) if (!bush[b].crow) return b; return -1; }
static double crow_price(void) { return ceil(cfg.crow_cost * pow(cfg.crow_growth, ncrows())); }
static double bush_price(void) { return ceil(cfg.bush_cost * pow(cfg.bush_growth, nbush - 1)); }

// ---------------------------------------------------------------- typing

// the next upgrade of the golem at pile p, 0 if none (no golem or the top level)
static double upgrade_price(int p) {
    return piles[p].golem && piles[p].level < MAX_LEVEL ? cfg.upgrade_cost[piles[p].level + 1] : 0;
}
static double cheapest_upgrade(void) {
    double best = 0;
    for (int p = 0; p < NPILES; p++) {
        double c = upgrade_price(p);
        if (c > 0 && (best == 0 || c < best)) best = c;
    }
    return best;
}

// What can be typed now: the top word of each pile (and a word you had
// started before another landed on it), the cow's phrase, the shop.
enum { T_WORD, T_SHOO, T_GOLEM, T_UPGRADE, T_SUN, T_CROW, T_BUSH, T_PILE, T_MOVE };
typedef int (*TargetFn)(const char *s, int kind, int idx, void *ctx);

// The shop opens in order: a bush, then a crow, a golem, a place, the sun.
// Each one shows up once you have bought the one before it.
static int show_crow(void)  { return (nbush > 1 || ncrows() > 0) && ncrows() == 0; }   // one crow
static int show_golem(void) { return ncrows() > 0 || ngolems > 0 || nbush > 2; }
static int show_pile(void)  { return ngolems > 0 || npiles > 1; }
static int show_sun(void)   { return npiles > 1 || sun; }
static double sun_price(void) { return cfg.sun_cost * (sun + 1); }   // 1500, 3000, 4500 ...

static int each_target(TargetFn f, void *ctx) {
    for (int p = 0; p < npiles; p++) {
        Pile *pl = &piles[p];
        if (pl->n && f(pl->b[pl->n - 1].text, T_WORD, p * PMAX + pl->n - 1, ctx)) return 1;
        if (pl->lock && pl->lock < pl->n && f(pl->b[pl->lock - 1].text, T_WORD, p * PMAX + pl->lock - 1, ctx)) return 1;
    }
    if (cow.on && !cow.eating && f(cow.answer, T_SHOO, 0, ctx)) return 1;
    if (ngolems && npiles > 1 && f(":move", T_MOVE, 0, ctx)) return 1;
    if (show_golem() && ngolems < npiles && f(":golem", T_GOLEM, 0, ctx)) return 1;
    if (show_pile() && npiles < NPILES && f(":pile", T_PILE, 0, ctx)) return 1;
    if (cheapest_upgrade() > 0 && f(":upgrade", T_UPGRADE, 0, ctx)) return 1;
    if (nbush < MAXBUSH && f(":bush", T_BUSH, 0, ctx)) return 1;
    if (show_crow() && free_bush() >= 0 && f(":crow", T_CROW, 0, ctx)) return 1;
    return show_sun() && f(":sun", T_SUN, 0, ctx);
}

static int is_prefix_fn(const char *s, int kind, int idx, void *ctx) {
    (void)kind; (void)idx;
    const char *p = ctx;
    return !strncmp(s, p, strlen(p));
}
static int any_prefix(const char *p) { return each_target(is_prefix_fn, (void *)p); }

// something longer than p still starts with p ("pea" -> "peach")
static int longer_fn(const char *s, int kind, int idx, void *ctx) {
    (void)kind; (void)idx;
    const char *p = ctx;
    size_t n = strlen(p);
    return strlen(s) > n && !strncmp(s, p, n);
}
static int has_longer(const char *p) { return each_target(longer_fn, (void *)p); }

typedef struct { const char *p; int kind, idx; } Hit;
static int exact_fn(const char *s, int kind, int idx, void *ctx) {
    Hit *h = ctx;
    if (strcmp(s, h->p)) return 0;
    h->kind = kind; h->idx = idx;
    return 1;
}

// which word of each pile you are typing: it stays yours even if another
// word lands on top of it; a pile's top word becomes yours when you start it
static void update_locks(void) {
    for (int p = 0; p < npiles; p++) {
        Pile *pl = &piles[p];
        if (!blen) { pl->lock = 0; continue; }
        if (pl->lock && pl->lock <= pl->n && !strncmp(pl->b[pl->lock - 1].text, buf, (size_t)blen)) continue;
        pl->lock = pl->n && !strncmp(pl->b[pl->n - 1].text, buf, (size_t)blen) ? pl->n : 0;
    }
}

static void clear_buf(void) { blen = 0; buf[0] = '\0'; update_locks(); }

static int biggest_free_pile(void) {
    int pick = -1;
    for (int p = 0; p < npiles; p++)
        if (!piles[p].golem && (pick < 0 || piles[p].n > piles[pick].n)) pick = p;
    return pick;
}

static void typo(double t);

static void put_crow(int b, double t) {
    if (b < 0 || b >= nbush || bush[b].crow) { typo(t); return; }
    crowing = 0;
    Bush *k = &bush[b];
    k->crow = k->crow_here = 1;
    k->next_caw = t + 1;
    say(t, "a crow sits on bush %d. it caws at the cow every %g-%gs", b + 1, cfg.crow_every_min, cfg.crow_every_max);
}

static void upgrade_golem(int p, double t) {
    double c = upgrade_price(p);
    upgrading = 0;
    if (c <= 0) {
        typo(t);
        say(t, piles[p].golem ? "this golem is at the top level" : "no golem at pile %d", p + 1);
        return;
    }
    if (st.clouds < c) { say(t, "level %d costs %s" CLOUD ", you have %s", piles[p].level + 1, num(c), num(st.clouds)); return; }
    st.clouds -= c;
    piles[p].level++;
    say(t, "golem %d: level %d, a letter every %gs", p + 1, piles[p].level, cfg.golem_secs[piles[p].level]);
}

static void put_golem(int p, double t) {
    if (p < 0) return;
    if (piles[p].golem) { typo(t); say(t, "pile %d has a golem already. press another number", p + 1); msg_until = t + 1e9; return; }
    piles[p].golem = 1;
    placing = 0;
    say(t, "the golem stands at pile %d", p + 1);
}

static void complete(double t) {
    Hit h = {buf, -1, -1};
    if (!each_target(exact_fn, &h)) return;
    if (h.kind == T_WORD) {
        collect(h.idx / PMAX, h.idx % PMAX, t);
    } else if (h.kind == T_PILE) {
        double c = pile_price();
        if (st.clouds >= c) {
            st.clouds -= c;
            Pile *pl = &piles[npiles++];
            memset(pl, 0, sizeof *pl);
            say(t, "a new place for words (%d of %d)", npiles, NPILES);
        } else say(t, "a place costs %s" CLOUD ", you have %s", num(c), num(st.clouds));
    } else if (h.kind == T_SHOO) {
        cow.back = cow.x + COW_W / 2;   // the right answer: all the way back to the start
        st.shoos++;
        st.clouds += cfg.shoo_value;
        st.total += cfg.shoo_value;
        new_sum();
    } else if (h.kind == T_MOVE) {
        moving = 1;
        move_from = 0;
        say(t, "move which golem? press its pile number, then where to");
        msg_until = t + 1e9;
    } else if (h.kind == T_UPGRADE) {
        int only = -1, n = 0;
        for (int p = 0; p < NPILES; p++) if (upgrade_price(p) > 0) { only = p; n++; }
        if (placing) say(t, "first put the golem you have: press a pile number");
        else if (crowing) say(t, "first put the crow on a bush: press its number");
        else if (n == 1) upgrade_golem(only, t);          // one golem to upgrade: no need to ask
        else {
            upgrading = 1;
            move_from = 0;
            say(t, "upgrade which golem? press its pile number");
            msg_until = t + 1e9;
        }
    } else if (h.kind == T_BUSH) {
        double c = bush_price();
        if (st.clouds >= c) {
            st.clouds -= c;
            Bush *k = &bush[nbush++];
            memset(k, 0, sizeof *k);
            k->next_spawn = t + 1;
            say(t, "a new bush (%d of %d). the cow will hurry for it", nbush, MAXBUSH);
        } else say(t, "a bush costs %s" CLOUD ", you have %s", num(c), num(st.clouds));
    } else if (h.kind == T_CROW) {
        double c = crow_price();
        int free_n = 0;
        for (int b = 0; b < nbush; b++) free_n += !bush[b].crow;
        if (placing || upgrading || crowing) say(t, "first finish the last one: press a number");
        else if (st.clouds < c) say(t, "a crow costs %s" CLOUD ", you have %s", num(c), num(st.clouds));
        else {
            st.clouds -= c;
            if (free_n == 1) put_crow(free_bush(), t);   // one bush to sit on: no need to ask
            else { crowing = 1; say(t, "a crow! which bush? press its number (1 is the right one)"); msg_until = t + 1e9; }
        }
    } else if (h.kind == T_SUN) {
        double c = sun_price();
        if (st.clouds >= c) {
            st.clouds -= c;
            sun++;
            say(t, "%d sun%s up: words come %g times faster", sun, sun > 1 ? "s are" : " is", 1 + sun * (cfg.sun_mult - 1));
        } else say(t, "a sun costs %s" CLOUD ", you have %s", num(c), num(st.clouds));
    } else {
        double p = golem_price();
        if (placing) say(t, "first put the golem you have: press a pile number");
        else if (crowing) say(t, "first put the crow on a bush: press its number");
        else if (upgrading) say(t, "first pick a golem to upgrade: press a pile number");
        else if (st.clouds >= p) {
            st.clouds -= p;
            ngolems++;
            move_from = 0;
            int free_n = 0;
            for (int q = 0; q < npiles; q++) free_n += !piles[q].golem;
            if (free_n == 1) put_golem(biggest_free_pile(), t);   // one place free: no need to ask
            else {
                placing = 1;
                say(t, "a golem! which pile? press its number");
                msg_until = t + 1e9;
            }
        } else say(t, "a golem costs %s" CLOUD ", you have %s", num(p), num(st.clouds));
    }
    clear_buf();
}

static void typo(double t) {
    st.typos++;
    typo_until = t + 0.2;
    if (!cfg.streak_on || cfg.streak_loss <= 0) return;   // typos cost nothing: the letter just doesn't go in
    if (st.shield) {                     // the shield takes it, the streak stays
        st.shield = 0;
        say(t, "a typo: the shield took it");
        return;
    }
    long lose = lround(cfg.streak_loss);
    if (lose < 1) lose = 1;
    if (lose > st.streak) lose = st.streak;
    if (lose) say(t, "a typo: streak -%ld (%ld -> %ld)", lose, st.streak, st.streak - lose);
    st.streak -= lose;
    if (st.streak < (long)cfg.streak_max) st.shield_prog = 0;   // off the top step: start over
}

static void boss_key(int ch, double t);
static int boss_active(void);

static void key(int ch, double t) {
    if (boss_active()) { boss_key(ch, t); return; }
    if (ch == 27) {                    // esc: clear; a golem waiting goes to the biggest pile
        clear_buf();
        move_from = 0;
        if (moving) { moving = 0; msg_until = 0; }
        if (upgrading) { upgrading = 0; msg_until = 0; }
        if (crowing) put_crow(free_bush(), t);
        if (placing) put_golem(biggest_free_pile(), t);
        return;
    }
    if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) { if (blen) buf[--blen] = '\0'; update_locks(); return; }
    if (ch == 23 || ch == 21) { clear_buf(); return; }   // ctrl+w, ctrl+u
    if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) { if (blen) complete(t); return; }   // "pea", not "peach"
    if (blen == 0 && crowing && ch >= '1' && ch <= '0' + MAXBUSH) { put_crow(ch - '1', t); return; }
    // pile numbers, only when something asked for one (digits are also answers)
    if (blen == 0 && (placing || upgrading || moving) && ch >= '1' && ch <= '0' + npiles) {
        int p = ch - '1';
        if (placing) put_golem(p, t);
        else if (upgrading) upgrade_golem(p, t);
        else if (!move_from) {
            if (piles[p].golem) { move_from = p + 1; say(t, "move a golem from pile %d to... (a pile number)", p + 1); msg_until = t + 1e9; }
            else typo(t);
        } else {
            int from = move_from - 1;
            move_from = 0;
            moving = 0;
            if (from == p) msg_until = 0;
            else if (piles[p].golem) { typo(t); say(t, "pile %d has a golem already", p + 1); }
            else {                       // the golem walks over with the word in its hands
                Pile *a = &piles[from], *b = &piles[p];
                b->golem = 1; a->golem = 0;
                b->level = a->level; a->level = 0;
                memcpy(b->held, a->held, WORD_LEN); b->held_n = a->held_n; b->prog = a->prog;
                a->held[0] = '\0'; a->held_n = 0; a->prog = 0;
                say(t, "a golem went from pile %d to %d", from + 1, p + 1);
            }
        }
        return;
    }
    if (ch < 32 || ch > 126 || blen >= WORD_LEN - 1) return;
    ch = tolower(ch);
    if (ch == ' ' && blen == 0) return;
    buf[blen] = (char)ch;
    buf[blen + 1] = '\0';
    if (!any_prefix(buf)) {          // a typo: the letter doesn't go in
        buf[blen] = '\0';
        typo(t);
        return;
    }
    blen++;
    update_locks();
    // done as soon as it matches, unless it may still grow into something
    // longer: "pea" waits, you may be typing "peach"; Enter takes "pea"
    if (!has_longer(buf)) complete(t);
}

// ---------------------------------------------------------------- drawing

enum { C_CLOUD = 1, C_CORN, C_TOP, C_BRICK, C_TYPED, C_GOLEM, C_COW, C_DANGER, C_DIM, C_TYPO, C_GROUND, C_FLY, C_CROW };
#define DIM (COLOR_PAIR(C_DIM) | A_DIM)

static void put(int y, int x, const char *s, attr_t a) {   // ASCII, clipped
    if (y < 0 || y >= H) return;
    attron(a);
    for (; *s; s++, x++) if (x >= 0 && x < W) mvaddch(y, x, (unsigned char)*s);
    attroff(a);
}

static void putu(int y, int x, const char *s, attr_t a) {  // UTF-8, must start on screen
    if (y < 0 || y >= H || x < 0 || x >= W) return;
    attron(a);
    mvaddstr(y, x, s);
    attroff(a);
}

static void sprite(int y, int x, const char *s, attr_t a) { // spaces are transparent
    if (y < 0 || y >= H) return;
    attron(a);
    for (; *s; s++, x++) if (*s != ' ' && x >= 0 && x < W) mvaddch(y, x, (unsigned char)*s);
    attroff(a);
}

static void hline_u(int y, int x, int n, const char *ch, attr_t a) {
    for (int i = 0; i < n; i++) putu(y, x + i, ch, a);
}

// a word with what you typed and what a golem typed highlighted
static void word_at(int y, int x, const char *w, int golem, attr_t base) {
    int mine = blen && !strncmp(w, buf, (size_t)blen) ? blen : 0;
    for (int i = 0; w[i]; i++) {
        char c[2] = {w[i], 0};
        attr_t a = base;
        if (i < mine) a = COLOR_PAIR(C_TYPED) | A_BOLD | A_UNDERLINE;
        else if (i < golem) a = COLOR_PAIR(C_GOLEM) | A_BOLD;
        put(y, x + i, c, a);
    }
}

// ╭────────╮
// │ go home│
// ╰──────┬─╯   the tail points down to the cow's head
static void bubble(int y, int x, const char *text, attr_t a) {
    int len = (int)strlen(text), w = len + 4;
    if (x + w > W) x = W - w;
    if (x < 0) x = 0;
    putu(y, x, "╭", a); hline_u(y, x + 1, w - 2, "─", a); putu(y, x + w - 1, "╮", a);
    putu(y + 1, x, "│", a); putu(y + 1, x + w - 1, "│", a);
    put(y + 1, x + 1, " ", a); put(y + 1, x + w - 2, " ", a);
    put(y + 1, x + 2, text, a | A_BOLD);
    putu(y + 2, x, "╰", a); hline_u(y + 2, x + 1, w - 2, "─", a); putu(y + 2, x + w - 1, "╯", a);
    putu(y + 2, x + w - 3, "┬", a);
}

// "name 100☁ (n)" in the shop line; returns where the next one goes
static int shop_item(int row, int x, const char *name, double price, int n) {
    int afford = st.clouds >= price;
    word_at(row, x, name, 0, afford ? A_BOLD : DIM);
    x += (int)strlen(name) + 1;
    put(row, x, num(price), afford ? COLOR_PAIR(C_CLOUD) | A_BOLD : DIM);
    x += (int)strlen(num(price));
    putu(row, x, CLOUD, afford ? COLOR_PAIR(C_CLOUD) : DIM);
    x += 1;
    if (n) {
        char s[16];
        snprintf(s, sizeof s, " (%d)", n);
        put(row, x, s, DIM);
        x += (int)strlen(s);
    }
    return x + 4;
}

static void boss_draw(double t);

static void draw(double t) {
    if (boss_active()) { boss_draw(t); return; }
    erase();
    getmaxyx(stdscr, H, W);
    if (W < 60 || H < 22) {
        put(0, 0, "cloudfarm needs a terminal of at least 60x22", A_BOLD);
        refresh();
        return;
    }
    int g = ground(), sh = shelf();
    char s[200];

    // top line
    putu(0, 1, CLOUD, COLOR_PAIR(C_CLOUD) | A_BOLD);
    put(0, 3, num(st.clouds), COLOR_PAIR(C_CLOUD) | A_BOLD);
    // the streak: "streak 23 +16%  (+32% at 32)"
    if (cfg.streak_on) {
        long step = streak_step(st.streak), goal = streak_goal(st.streak);
        int x = 3 + (int)strlen(num(st.clouds)) + 4;
        snprintf(s, sizeof s, "corn xp %ld", st.streak);
        put(0, x, s, step ? COLOR_PAIR(C_TYPED) | A_BOLD : DIM);
        x += (int)strlen(s) + 1;
        if (step) { snprintf(s, sizeof s, "+%ld%%", step); put(0, x, s, COLOR_PAIR(C_TYPED) | A_BOLD | A_REVERSE); x += (int)strlen(s) + 2; }
        if (goal > step) { snprintf(s, sizeof s, "(+%ld%% at %ld)", goal, goal); put(0, x, s, DIM); }
        else if (cfg.streak_loss <= 0) ;   // no typo cost: no shield either
        else if (st.shield) putu(0, x, "◈ shield", COLOR_PAIR(C_CLOUD) | A_BOLD);
        else { snprintf(s, sizeof s, "(shield in %ld)", (long)cfg.shield_words - st.shield_prog); put(0, x, s, DIM); }
    }
    snprintf(s, sizeof s, "heap %ld/%.0f  words %ld  shoos %ld  cow ate %ld  typos %ld",
             st.heap, cfg.boss_at, st.words, st.shoos, st.eaten, st.typos);
    put(0, W - (int)strlen(s) - 1, s, DIM);

    // piles: a shelf, the number and the golems under it, words stacked on it
    int pw = W / npiles - 4;
    if (pw > 18) pw = 18;
    for (int p = 0; p < npiles; p++) {
        Pile *pl = &piles[p];
        int c = pile_cx(p);
        hline_u(sh, c - pw / 2, pw, "▀", COLOR_PAIR(C_GROUND));
        snprintf(s, sizeof s, "%d", p + 1);
        int lx = c - pw / 2;
        attr_t lab = (placing && !pl->golem) || (move_from && !pl->golem) || move_from == p + 1
                   || (moving && !move_from && pl->golem)
                   || (upgrading && upgrade_price(p) > 0)
                   ? COLOR_PAIR(C_TYPED) | A_BOLD | A_REVERSE : DIM;
        put(sh + 1, lx, s, lab);
        if (pl->golem) {
            // ◖•‿•◗ rai|n       the golem, the word in its hands
            //       ━━━━━──     and how far it got
            putu(sh + 1, lx + 2, pl->held[0] ? "◖•‿•◗" : "◖-‿-◗", COLOR_PAIR(C_GOLEM) | A_BOLD);
            for (int l = 0; l < MAX_LEVEL; l++)            // ★★☆ under the golem: its level
                putu(sh + 2, lx + 3 + l, l < pl->level ? "★" : "☆", l < pl->level ? COLOR_PAIR(C_CORN) | A_BOLD : DIM);
            if (pl->held[0]) {
                int len = (int)strlen(pl->held), wx = lx + 8;
                for (int i = 0; i < len; i++) {
                    char ch[2] = {pl->held[i], 0};
                    attr_t a = i < pl->held_n ? COLOR_PAIR(C_GOLEM) | A_BOLD
                             : i == pl->held_n ? A_BOLD | A_UNDERLINE : DIM;
                    put(sh + 1, wx + i, ch, a);
                }
                double done = (pl->held_n + pl->prog) / len;   // 0..1 of the whole word
                double fill = done * len;                     // one cell per letter, half cells too
                for (int i = 0; i < len && wx + i < W; i++) {
                    const char *c2 = fill >= i + 1 ? "━" : fill >= i + 0.5 ? "╸" : "─";
                    putu(sh + 2, wx + i, c2, fill >= i + 0.5 ? COLOR_PAIR(C_GOLEM) | A_BOLD : DIM);
                }
            }
        }
        for (int i = 0; i < pl->n; i++) {
            Brick *b = &pl->b[i];
            int len = (int)strlen(b->text), x = c - (len + 2) / 2, y = pile_y(i);
            if (y < 1) continue;
            int top = i == pl->n - 1;
            attr_t a = top ? COLOR_PAIR(C_TOP) | A_BOLD : COLOR_PAIR(C_BRICK);
            put(y, x, " ", a);
            put(y, x + len + 1, " ", a);
            if (top || i == pl->lock - 1) word_at(y, x + 1, b->text, 0, a);
            else put(y, x + 1, b->text, a);
        }
    }

    // words in the air: an arc from the corn to the top of their pile
    for (int i = 0; i < nfly; i++) {
        Flyer *f = &fly[i];
        double k = (t - f->born) / cfg.fly_secs;
        if (k > 1) k = 1;
        int len = (int)strlen(f->text);
        double x0 = corn_x(f->from) + CORN_W / 2.0 - len / 2.0, y0 = g - CORN_H - 1;
        double x1 = pile_cx(f->pile) - (len + 2) / 2 + 1;
        int above = 0;
        for (int j = 0; j < i; j++) if (fly[j].pile == f->pile) above++;
        double y1 = pile_y(piles[f->pile].n + above);
        double peak = 3;
        int x = (int)lround(x0 + (x1 - x0) * k);
        int y = (int)lround(y0 + (y1 - y0) * k - (y0 - 1 - peak) * sin(k * 3.14159265) * 0.5);
        if (y < 1) y = 1;
        put(y, x, f->text, COLOR_PAIR(C_FLY) | A_BOLD);
    }

    // the sun, once bought: top right, rays turning
    if (sun) {
        int sx = W - 9, sy = 2;
        static const char *const rays[2][3] = {{" \\ | / ", "-     -", " / | \\ "}, {"  \\ /  ", "--   --", "  / \\  "}};
        int f = (int)(t * 1.5) & 1;
        for (int r = 0; r < 3; r++) put(sy + r, sx, rays[f][r], COLOR_PAIR(C_CORN) | A_BOLD);
        putu(sy + 1, sx + 3, "☀", COLOR_PAIR(C_CORN) | A_BOLD);
        if (sun > 1) { char n[16]; snprintf(n, sizeof n, "×%d", sun); putu(sy + 3, sx + 2, n, COLOR_PAIR(C_CORN) | A_BOLD); }
    }

    // ground
    hline_u(g, 0, W, "▔", COLOR_PAIR(C_GROUND));

    // corn: [0] on the right, the bought ones leftwards; a number by each stem
    for (int b = 0; b < nbush; b++) {
        int dead = !alive(b, t), cx = corn_x(b);
        for (int r = 0; r < CORN_H; r++)
            sprite(g - CORN_H + r, cx, dead ? CORN_DEAD[r] : CORN[r], COLOR_PAIR(C_CORN) | (dead ? A_DIM : A_BOLD));
        snprintf(s, sizeof s, "%d", b + 1);
        put(g - 1, cx, s, crowing && !bush[b].crow ? COLOR_PAIR(C_TYPED) | A_BOLD | A_REVERSE : DIM);
        if (dead) {
            snprintf(s, sizeof s, "%.0fs", ceil(bush[b].wilt_until - t));
            put(g - CORN_H + 1, cx + CORN_W / 2 - (int)strlen(s) / 2, s, DIM);   // above the stub
        }
    }

    // crows on top of their bushes, facing the cow
    //  CAW!  <(o)__
    //   )))   (__/
    //         \|/      <- the bush
    for (int b = 0; b < nbush; b++) {
        Bush *k = &bush[b];
        if (!k->crow) continue;
        int x = crow_x(b), y = g - CORN_H - 2;
        attr_t a = COLOR_PAIR(C_CROW) | A_BOLD;
        if (k->crow_here) {
            int caw = t - k->cawed_at < 1.2;
            sprite(y, x, caw ? "<(O)__" : "<(o)__", a);
            sprite(y + 1, x + 1, "(__/", a);
            if (caw) {
                put(y, x - 6, "CAW!", COLOR_PAIR(C_DANGER) | A_BOLD | A_REVERSE);
                put(y + 1, x - 5, ((int)(t * 8) & 1) ? "))) " : " )))", COLOR_PAIR(C_DANGER) | A_BOLD);
            }
        } else {
            double f = (t - k->left_at) / 1.5;        // flying off: up and to the right
            if (f < 1) {
                int fx = x + (int)(f * 30), fy = y - (int)(f * (y - 1));
                sprite(fy, fx, ((int)(t * 6) & 1) ? "\\(o)/" : "_/(o)\\_", a);
            }
        }
    }

    // the cow and its bubble
    if (cow.on) {
        int x = (int)floor(cow.x), y = g - COW_H;
        int goal = corn_x(0);               // red when close to the next living bush
        for (int b = 0; b < nbush; b++) if (alive(b, t) && corn_x(b) >= cow.x + COW_W - 1) goal = corn_x(b);
        double near = (cow.x + COW_W) / (double)goal;
        attr_t a = COLOR_PAIR(near > 0.75 ? C_DANGER : C_COW) | A_BOLD;
        for (int r = 0; r < COW_H; r++) {
            const char *line = cow.eating ? COW_EAT[r] : COW[r];
            if (!cow.eating && r == COW_H - 1 && ((int)(cow.x * 2) & 1) && cow.back <= 0) line = COW_LEGS2;
            sprite(y + r, x, line, a);
        }
        char sum_s[96];                   // "(3 + 4) * 2 = ?", with your digits instead of ?
        int mine = blen && !strncmp(cow.answer, buf, (size_t)blen);
        snprintf(sum_s, sizeof sum_s, "%s = %s", cow.sum, mine ? buf : "?");
        const char *say_s = cow.eating ? "munch munch" : sum_s;
        bubble(y - 3, x + COW_W - (int)strlen(say_s) - 2, say_s, a);
    }

    // +10☁
    for (int p = 0; p < 16; p++)
        if (pops[p].born && t - pops[p].born < 0.9) {
            int y = pops[p].y - (int)((t - pops[p].born) * 3);
            if (y >= 1) putu(y, pops[p].x < 0 ? 0 : pops[p].x, pops[p].text, COLOR_PAIR(pops[p].golem ? C_GOLEM : C_CLOUD) | A_BOLD);
        }

    // the shop line: golem 575☁ (1)   upgrade 1000☁   sun 10000☁
    int row = g + 1, x = 1;
    if (nbush < MAXBUSH) x = shop_item(row, x, ":bush", bush_price(), nbush);
    if (show_crow() && free_bush() >= 0) x = shop_item(row, x, ":crow", crow_price(), ncrows());
    if (show_golem() && ngolems < npiles) x = shop_item(row, x, ":golem", golem_price(), ngolems);
    else if (npiles == NPILES) { put(row, x, "golems 4/4", DIM); x += 14; }
    if (cheapest_upgrade() > 0) x = shop_item(row, x, ":upgrade", cheapest_upgrade(), 0);
    if (show_pile() && npiles < NPILES) x = shop_item(row, x, ":pile", pile_price(), npiles);
    if (show_sun()) x = shop_item(row, x, ":sun", sun_price(), sun);
    if (ngolems && npiles > 1) word_at(row, x, ":move", 0, DIM);

    // the input line
    int iy = H - 1;
    put(iy, 1, ">", A_BOLD);
    put(iy, 3, buf, t < typo_until ? COLOR_PAIR(C_TYPO) | A_BOLD | A_REVERSE : COLOR_PAIR(C_TYPED) | A_BOLD);
    if (move_from) { snprintf(s, sizeof s, "%d→", move_from); putu(iy, 3, s, COLOR_PAIR(C_GOLEM) | A_BOLD); }
    char eh[64];
    Hit ex = {buf, -1, -1};
    if (blen && each_target(exact_fn, &ex)) snprintf(eh, sizeof eh, "enter = %s  ·  or keep typing", buf);
    const char *hint = blen && ex.kind >= 0 ? eh
                     : t < msg_until ? msg
                     : st.words == 0 ? "type the top word of a pile  ·  esc clears  ·  ctrl+c saves and quits"
                                     : "esc clears  ·  ctrl+c saves and quits";
    int hx = W - (int)strlen(hint) - 1;
    if (hx < 3 + blen + 3) hx = 3 + blen + 3;
    putu(iy, hx, hint, placing || moving || upgrading || crowing ? COLOR_PAIR(C_GOLEM) | A_BOLD : DIM);
    move(iy, 3 + blen);
    refresh();
}

// ---------------------------------------------------------------- main

// ---------------------------------------------------------------- the boss
//
// The heap of lost words (fallen off the piles) wakes up at boss_at words.
// It shows a passage; you and it type the same text, it at boss_cps
// letters a second. Get to the end first: the heap is gone and you get
// boss_reward clouds per word in it. Lose: the heap is gone too, and so is
// boss_loss of your clouds. Each next boss is boss_growth faster.

static const char *const PASSAGES[] = {
    "the corn grew tall and the cow grew bold, and every morning the farmer counted the clouds that drifted over the barn like slow white sheep.",
    "a scarecrow once told a crow that the wind was only borrowed. the crow laughed, took the hat, and flew off into the rain with it.",
    "nobody knows where the words come from. some say the corn dreams them, some say the sun drops them, and the cow only says moo.",
    "the golems never sleep. they stand by the piles with their stone hands open, and they type and type until the last word is gone.",
    "when the heap of lost words grows too high, it wakes up. it has no face, only a hunger for letters, and it types faster than rain.",
    "every farmer learns three things: water the roots, mind the cow, and never leave a word on the ground for longer than a night.",
    "the old barn creaks in the wind. inside, the hay smells of summer, the hens argue about nothing, and a lantern swings on its hook.",
    "far past the fields there is a hill where the clouds sleep. at dawn they roll down to the farm, heavy with words that want typing.",
    "the cow does not hate you. the cow simply loves corn more than it loves rules, and it has never once been asked to do math.",
    "if you listen at night you can hear the corn whisper. it counts its kernels, it tells old jokes, and sometimes it hums a lullaby."
};
#define NPASSAGES ((int)(sizeof PASSAGES / sizeof *PASSAGES))

static struct {
    int on;            // 1: counting down, 2: fighting, 3: the result
    const char *text;
    int len, pos;      // your place in the text
    double bpos;       // the boss's place
    double cps, clock, phase_until;
    int won;
    long heap;
} boss;

static int boss_active(void) { return boss.on != 0; }

static void boss_start(void) {
    boss.on = 1;
    boss.text = PASSAGES[rand() % NPASSAGES];
    boss.len = (int)strlen(boss.text);
    boss.pos = 0;
    boss.bpos = 0;
    boss.cps = cfg.boss_cps * pow(cfg.boss_growth, st.bosses);
    boss.clock = 0;
    boss.phase_until = 3;                 // 3, 2, 1...
    boss.heap = st.heap;
    clear_buf();
}

static void boss_end(int won) {
    boss.on = 3;
    boss.won = won;
    boss.phase_until = boss.clock + 4;
    st.bosses++;
    if (won) {
        st.boss_wins++;
        double r = boss.heap * cfg.boss_reward;
        st.clouds += r;
        st.total += r;
    } else st.clouds *= 1 - cfg.boss_loss;
    st.heap = 0;
}

static void boss_tick(double dt) {
    boss.clock += dt;
    if (boss.on == 1 && boss.clock >= boss.phase_until) { boss.on = 2; boss.clock = 0; }
    else if (boss.on == 2) {
        boss.bpos += boss.cps * dt;
        if (boss.bpos >= boss.len) boss_end(0);
    } else if (boss.on == 3 && boss.clock >= boss.phase_until) boss.on = 0;
}

static void boss_key(int ch, double t) {
    if (boss.on != 2) return;
    if (ch < 32 || ch > 126) return;
    if (tolower(ch) == boss.text[boss.pos]) {
        if (++boss.pos >= boss.len) boss_end(1);
    } else { st.typos++; typo_until = t + 0.2; }
}

static void boss_draw(double t) {
    (void)t;
    erase();
    getmaxyx(stdscr, H, W);
    static const char *const FACE[] = {
        "      .-~~~~~~~-.      ",
        "    .'  @     @  '.    ",
        "   /   ~~~~~~~~~   \\   ",
        "  |  THE HEAP WAKES  | ",
        "   \\  ~~~~~~~~~~~  /   ",
        "    '-.._______..-'    ",
    };
    attr_t red = COLOR_PAIR(C_DANGER) | A_BOLD;
    for (int r = 0; r < 6; r++) put(1 + r, W / 2 - 12, FACE[r], red);
    char s[160];
    snprintf(s, sizeof s, "a heap of %ld lost words, typing %.1f letters a second", boss.heap, boss.cps);
    put(8, W / 2 - (int)strlen(s) / 2, s, DIM);

    // the text, wrapped: yours in green, the boss's place in red
    int x0 = 4, wmax = W - 8, y = 10, x = x0;
    for (int i = 0; i < boss.len; i++) {
        if (boss.text[i] == ' ') {           // wrap at a space
            int j = i + 1;
            while (j < boss.len && boss.text[j] != ' ') j++;
            if (x + (j - i) > x0 + wmax) { y++; x = x0; continue; }
        }
        char c[2] = {boss.text[i], 0};
        attr_t a = i < boss.pos ? COLOR_PAIR(C_TYPED) | A_BOLD : A_BOLD;
        if (i == boss.pos) a |= A_UNDERLINE;
        if (i == (int)boss.bpos) a = red | A_REVERSE;
        put(y, x++, c, a);
    }

    // two bars
    int bw = W - 20, yb = y + 3;
    double you = boss.pos / (double)boss.len, it = boss.bpos / boss.len;
    put(yb, 4, "you ", COLOR_PAIR(C_TYPED) | A_BOLD);
    put(yb + 1, 4, "heap", red);
    for (int i = 0; i < bw; i++) {
        putu(yb, 10 + i, i < you * bw ? "█" : "░", i < you * bw ? COLOR_PAIR(C_TYPED) | A_BOLD : DIM);
        putu(yb + 1, 10 + i, i < it * bw ? "█" : "░", i < it * bw ? red : DIM);
    }

    const char *m = NULL;
    if (boss.on == 1) { snprintf(s, sizeof s, "type faster than the heap!   %.0f", ceil(boss.phase_until - boss.clock)); m = s; }
    else if (boss.on == 3 && boss.won) { snprintf(s, sizeof s, "you beat it! +%s" CLOUD, num(boss.heap * cfg.boss_reward)); m = s; }
    else if (boss.on == 3) { snprintf(s, sizeof s, "the heap was faster: -%.0f%% of your clouds", cfg.boss_loss * 100); m = s; }
    if (m) putu(yb + 3, W / 2 - (int)strlen(m) / 2, m, boss.on == 3 && !boss.won ? red : COLOR_PAIR(C_TYPED) | A_BOLD);
    move(H - 1, 0);
    refresh();
}

static void on_signal(int sig) { (void)sig; quit = 1; }

int main(int argc, char **argv) {
    setlocale(LC_ALL, "");          // UTF-8 for ncursesw (☁, ▀, the bubble)...
    setlocale(LC_NUMERIC, "C");     // ...but numbers with a dot: in ru_RU "0.5" would read as 0
    cfg_load();
    for (int i = 0; i < NWORDS; i++) {
        if (!islower((unsigned char)WORDS[i][0])) {   // ':' is for the shop
            fprintf(stderr, "word '%s' must start with a letter\n", WORDS[i]);
            return 1;
        }
    }
    const char *seed = getenv("CLOUDFARM_SEED");
    srand(seed ? (unsigned)atoi(seed) : (unsigned)time(NULL) ^ (unsigned)getpid());

    save_init();
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--reset")) {
            if (remove(save_path) == 0) printf("progress reset: %s removed\n", save_path);
            else printf("nothing to reset: %s doesn't exist\n", save_path);
            return 0;
        }
        fprintf(stderr, "usage: %s [--reset]\n", argv[0]);
        return 2;
    }
    load();

    struct sigaction sa = {0};
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);

    initscr();
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    set_escdelay(25);
    timeout(33);
    if (has_colors()) {
        start_color();
        use_default_colors();
        init_pair(C_CLOUD, COLOR_CYAN, -1);
        init_pair(C_CORN, COLOR_YELLOW, -1);
        init_pair(C_TOP, COLOR_BLACK, COLOR_YELLOW);
        init_pair(C_BRICK, COLOR_YELLOW, COLOR_BLACK);
        init_pair(C_TYPED, COLOR_GREEN, -1);
        init_pair(C_GOLEM, COLOR_MAGENTA, -1);
        init_pair(C_COW, COLOR_WHITE, -1);
        init_pair(C_DANGER, COLOR_RED, -1);
        init_pair(C_DIM, COLOR_WHITE, -1);
        init_pair(C_TYPO, COLOR_RED, -1);
        init_pair(C_GROUND, COLOR_GREEN, -1);
        init_pair(C_FLY, COLOR_YELLOW, -1);
        init_pair(C_CROW, COLOR_BLUE, -1);
    }
    getmaxyx(stdscr, H, W);

    double t = now(), real_prev = t;
    gclock = t;
    for (int b = 0; b < nbush; b++) bush[b].next_spawn = t + 1 + b * cfg.spawn_min / nbush;   // not all at once
    cow.next_at = t + cfg.cow_first_delay;
    last_save = t;
    while (!quit) {
        int ch;
        while ((ch = getch()) != ERR) {
            if (ch == KEY_RESIZE) continue;
            key(ch, gclock);
        }
        double rt = now(), dt = rt - real_prev;
        real_prev = rt;
        if (dt > 0.5) dt = 0.5;
        dt *= cfg.speed;                   // test runs play faster
        if (boss_active()) { boss_tick(dt); draw(gclock); continue; }   // the farm waits
        gclock += dt;
        t = gclock;
        if (st.heap >= (long)cfg.boss_at) { boss_start(); continue; }
        tick(t, dt);
        if (blen && !any_prefix(buf)) clear_buf();   // what you were typing is gone
        draw(t);
        if (t - last_save > cfg.autosave_secs) { save(); last_save = t; }
    }
    endwin();
    if (placing) { int p = biggest_free_pile(); if (p >= 0) piles[p].golem = 1; }   // don't lose a bought golem
    if (crowing && free_bush() >= 0) bush[free_bush()].crow = 1;                     // nor a crow
    save();
    printf("saved: %s " CLOUD ", %ld words typed\n", num(st.clouds), st.words);
    return 0;
}
