// cloudfarm: a game about a mountain that makes clouds.
//
// Inside the mountain corn grows under holes that let the sun in. Ripe
// cobs fly to a shelf and stack up. You (and later your golems) pick them
// up by yourself; with a full basket you go to the cauldron and cook:
// keep the pointer in the red zone that rolls along the bar (l / r or the
// arrows), and the corn turns into clouds (☁). Bats steal cobs from the
// shelf; an owl on a perch scares them off at night.
//
// In the temple ("temple") you pray for plans and blessings: type its
// name, pay in clouds. Things from plans are built at home from ore,
// wood and reed, and those come from trips, where you type: the mine
// (speed), the forest (reaction, and maybe an owl), the swamp (memory).
//
// Commands start with ':'.

#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "raylib.h"
#include "words.h"

#define CLOUD "\xe2\x98\x81"   // ☁

// ---------------------------------------------------------------- the screen
//
// The game draws into a grid of character cells, like a terminal, and raylib
// paints the grid in a window: each cell is a glyph of a monospace font on
// a coloured background; block characters (█ ▀ ░ ▓) are painted as
// rectangles so they join up with no gaps.

typedef unsigned attr_t;
#define COLOR_PAIR(n) ((attr_t)(n) & 0xffu)
#define A_BOLD      0x100u
#define A_DIM       0x200u
#define A_REVERSE   0x400u
#define A_UNDERLINE 0x800u
#define MAXCOLS 400
#define MAXROWS 160
typedef struct { int ch; attr_t a; float dx; int under_ch; attr_t under; } Cell;   // dx: drawn this many columns to the right (smooth motion); under: what it covers
static Cell grid[MAXROWS][MAXCOLS];
static int cursor_x = -1, cursor_y = -1;
static float draw_dx;                  // what cell() gives the cells it writes
static struct { Color fg, bg; int has_bg; } pal[64];
static Font font, font_bold;
static float cell_w, cell_h;
static int font_px = 20;
static const Color SCREEN_BG = {16, 18, 20, 255}, TEXT_FG = {214, 214, 206, 255};
static void set_pair(int n, Color fg, Color bg, int has_bg) { pal[n].fg = fg; pal[n].bg = bg; pal[n].has_bg = has_bg; }

// ---------------------------------------------------------------- config

static struct {
    // the mountain
    double grow_min, grow_max;      // seconds for a stalk to grow a cob
    double day_secs, night_secs, night_grow;
    double shelves, fly_secs;       // the rack: shelves the cobs fly to
    double basket, basket_add;      // cobs you carry; + per basket
    double walk_speed, gravity, jump_h;   // you: columns a second; rows a second^2; rows
    double golem_speed, pick_secs;  // a golem: columns a second; seconds to take a cob
    double cob_value;               // clouds a cob gives, cooked perfectly
    double cook_secs, field_w, field_h, ptr_speed;
    double cauldron_mult, fire_mult;
    double bat_min, bat_max, bat_fly, owl_scare;
    // golems
    double golem_batch, golem_cook, golem_quality, backpack_add;
    // the piano
    double piano_boost, piano_decay, piano_hit, note_speed, note_every, note_lead;
    // trips
    double trip_secs;
    double mine_every, mine_life, mine_max;
    double forest_every, forest_slow, forest_fast, owl_chance;
    double swamp_show, swamp_letter, swamp_answer, swamp_easy;   // (the old swamp; unused)
    double swamp_secs, swamp_slow, swamp_fast;   // the swamp: seconds; pads float at slow..fast columns a second
    double lily_float, lily_warn, lily_under;    // a lily: up, shaking, under the water (seconds)
    double frog_reach, log_chance;               // how far to the side you can jump; this share are logs
    double owl_start;
    double rare_chance, epic_chance, legend_chance;   // a thing on a trip: rare, epic, legendary
    double rare_mult, epic_mult, legend_mult;         // x the loot
    double letters_per;                                // a word gives 1 + (length - 1) / letters_per
    // the forest: a hunt
    double forest_danger;                 // this share of things are beasts that charge at you
    double hit_loss, stun_secs;           // a beast that reaches you: wood lost, seconds you can't type
    double letter_slow;                   // each letter you type of a thing: x its speed
    double combo_step, combo_max, combo_secs;   // each catch in a row: +step to x loot (up to max); a pause this long ends it
    double volume;                        // 0: no sound
    double lives, wave_prep, speaker_ammo, speaker_every;   // waves: hearts, seconds to get ready; (speakers: unused)
    double acorns_start, wall_cost, trap_cost, mud_cost, wind_cost;   // the forest: acorns you get, what towers cost
    double wall_secs, mud_mult, wind_every, wind_push;   // a wall holds them this long; mud: x speed; wind: every s, columns back
    double dark_frac, dark_every;
    double pace_target, pace_gain, pace_loss, pace_min, pace_max;
    double puzzle_clock;                  // puzzles: seconds a turn, 0: no clock   // the forest keeps up with you: see forest_pace         // a dark wave (every dark_every-th): the far side is dark, letters show one by one
    double fast_mult, armor_mult;         // x the speed of a fast one, of an armoured one
    // other
    double goal, autosave_secs, speed;
} cfg = {
    .grow_min = 3, .grow_max = 3,
    .day_secs = 300, .night_secs = 300, .night_grow = 0.5,
    .shelves = 4, .fly_secs = 0.6,
    .basket = 5, .basket_add = 3, .walk_speed = 16, .gravity = 70, .jump_h = 5.3,
    .golem_speed = 10, .pick_secs = 0.5,
    .cob_value = 5, .cook_secs = 10, .field_w = 36, .field_h = 9, .ptr_speed = 22,
    .cauldron_mult = 1.5, .fire_mult = 0.8, .bat_min = 12, .bat_max = 22, .bat_fly = 3.5, .owl_scare = 0.8,
    .golem_batch = 5, .golem_cook = 6, .golem_quality = 0.6, .backpack_add = 3,
    .piano_boost = 1, .piano_decay = 1, .piano_hit = 3, .note_speed = 20, .note_every = 0.7, .note_lead = 3,
    .trip_secs = 40,
    .mine_every = 1.35, .mine_life = 6.4, .mine_max = 4,
    .forest_every = 1.2, .forest_slow = 3.5, .forest_fast = 6, .owl_chance = 0.08,
    .swamp_show = 1.2, .swamp_letter = 0.15, .swamp_answer = 5, .swamp_easy = 0.6,
    .swamp_secs = 90, .swamp_slow = 1.8, .swamp_fast = 3.5,
    .lily_float = 5, .lily_warn = 1.5, .lily_under = 2, .frog_reach = 6, .log_chance = 0.35,
    .owl_start = 1,
    .rare_chance = 0.18, .epic_chance = 0.06, .legend_chance = 0.015,
    .rare_mult = 2, .epic_mult = 3, .legend_mult = 5, .letters_per = 3,
    .forest_danger = 0.3, .hit_loss = 3, .stun_secs = 1, .letter_slow = 0.85,
    .combo_step = 0.25, .combo_max = 3, .combo_secs = 4, .volume = 0.5,
    .lives = 3, .wave_prep = 6, .speaker_ammo = 5, .speaker_every = 1,
    .acorns_start = 5, .wall_cost = 3, .trap_cost = 4, .mud_cost = 5, .wind_cost = 6,
    .wall_secs = 6, .mud_mult = 0.75, .wind_every = 5, .wind_push = 12, .dark_frac = 0.4, .dark_every = 5,
    .puzzle_clock = 0, .pace_target = 0.45, .pace_gain = 0.25, .pace_loss = 0.8, .pace_min = 0.5, .pace_max = 6, .fast_mult = 1.6, .armor_mult = 0.6,
    .goal = 10000, .autosave_secs = 30, .speed = 1,
};

// Things to build. Their plan is prayed for in the temple (clouds, once);
// each one built at home costs ore, wood and reed, x growth for every one
// already built.
enum { HOLE, BASKET, GOLEM, BACKPACK, CAULDRON, FIRE, PERCH, PIANO, NITEMS };
typedef struct {
    const char *name, *what;
    double plan;
    double ore, wood, reed;
    double growth;
    int max;
    int has_plan, n;
} Item;
static Item items[NITEMS] = {
    [HOLE]     = {"hole",     "a hole for the sun: one more stalk of corn", 30, 3, 0, 0, 1.5, 6, 0, 0},
    [BASKET]   = {"basket",   "carry more cobs at once",                     20, 0, 3, 3, 1.5, 5, 0, 0},
    [GOLEM]    = {"golem",    "picks cobs up and cooks them by itself",      80, 4, 3, 0, 1.6, 3, 0, 0},
    [BACKPACK] = {"backpack", "golems carry 3 more cobs each",              60, 2, 4, 2, 1.6, 4, 0, 0},
    [CAULDRON] = {"cauldron", "a bigger cauldron: more clouds a cob",        60, 5, 0, 2, 2.0, 3, 0, 0},
    [FIRE]     = {"fire",     "a hotter fire: cooking takes 20% less time",  70, 4, 3, 0, 1.7, 4, 0, 0},
    [PERCH]    = {"perch",    "a perch for the owl: it scares bats off at night", 40, 0, 4, 0, 1.0, 1, 0, 0},
    [PIANO]    = {"piano",    "play it: everything goes faster",            150, 2, 6, 4, 1.0, 1, 0, 0},
};

// Recipes: what you cook, each a stage of the cooking game. porridge: a red
// zone rolls along a bar (a / d). stew: a red square wanders over a field
// (wasd). popcorn: the square sits, then jumps. zone: its width (columns; on
// the field half as many rows high). speed: columns a second it moves, or
// jumps a second. value: x clouds. reed: a cob needs.
enum { R_PORRIDGE, R_STEW, R_POPCORN, NRECIPES };
typedef struct {
    const char *name, *what;
    double plan, value, zone, speed, reed;
    int has;
} Recipe;
static Recipe recipes[NRECIPES] = {
    [R_PORRIDGE] = {"porridge", "corn. the red zone on a bar",                       0, 1, 9, 9, 0, 1},
    [R_STEW]     = {"stew",     "corn and a reed a cob. a square on a field: x2",  60, 2, 7, 11, 1, 0},
    [R_POPCORN]  = {"popcorn",  "corn. the square jumps about: x3",               150, 3, 6, 0.8, 0, 0},
};

// Blessings: prayed for in the temple, paid in clouds, work at once.
enum { FEET, HANDS, SOIL, NBLESS };
typedef struct {
    const char *name, *prayer, *what;
    double cost, growth, step;      // step: what one level gives
    int max, n;
} Blessing;
static Blessing bless[NBLESS] = {
    [FEET]  = {"feet",  "feet",   "you walk %.0f%% faster",              40, 2, 0.25, 5, 0},
    [HANDS] = {"hands", "hands", "the red zone in the cauldron is %.0f wider", 50, 2, 2, 4, 0},
    [SOIL]  = {"soil",  "soil",  "corn grows %.0f%% faster",            60, 2, 0.2, 5, 0},
};

static void cfg_set(const char *key, double v) {
    static const struct { const char *k; double *p; } keys[] = {
#define K(x) {#x, &cfg.x}
        K(grow_min), K(grow_max), K(day_secs), K(night_secs), K(night_grow), K(shelves),
        K(fly_secs), K(basket), K(basket_add), K(walk_speed), K(gravity), K(jump_h), K(golem_speed), K(pick_secs), K(cob_value),
        K(cook_secs), K(field_w), K(field_h), K(ptr_speed), K(cauldron_mult), K(fire_mult), K(bat_min),
        K(bat_max), K(bat_fly), K(owl_scare), K(golem_batch), K(golem_cook), K(golem_quality), K(backpack_add),
        K(piano_boost), K(piano_decay), K(piano_hit), K(note_speed), K(note_every), K(note_lead),
        K(trip_secs), K(mine_every), K(mine_life), K(mine_max), K(forest_every), K(forest_slow),
        K(forest_fast), K(owl_chance), K(swamp_show), K(swamp_letter), K(swamp_answer), K(swamp_easy), K(swamp_secs), K(swamp_slow), K(swamp_fast), K(lily_float), K(lily_warn), K(lily_under), K(frog_reach), K(log_chance), K(owl_start), K(rare_chance), K(epic_chance), K(legend_chance), K(rare_mult), K(epic_mult), K(legend_mult), K(letters_per), K(forest_danger), K(hit_loss), K(stun_secs), K(letter_slow), K(combo_step), K(combo_max), K(combo_secs), K(volume), K(lives), K(wave_prep), K(speaker_ammo), K(speaker_every), K(acorns_start), K(wall_cost), K(trap_cost), K(mud_cost), K(wind_cost), K(wall_secs), K(mud_mult), K(wind_every), K(wind_push), K(dark_frac), K(dark_every), K(puzzle_clock), K(pace_target), K(pace_gain), K(pace_loss), K(pace_min), K(pace_max), K(fast_mult), K(armor_mult), K(goal), K(autosave_secs), K(speed),
#undef K
    };
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++)
        if (!strcmp(key, keys[i].k)) { *keys[i].p = v; return; }
    const char *dot = strchr(key, '.');           // hole.plan, golem.ore, feet.cost ...
    if (dot) {
        size_t n = (size_t)(dot - key);
        const char *f = dot + 1;
        for (int i = 0; i < NITEMS; i++)
            if (strlen(items[i].name) == n && !strncmp(key, items[i].name, n)) {
                if (!strcmp(f, "plan")) { items[i].plan = v; return; }
                if (!strcmp(f, "ore")) { items[i].ore = v; return; }
                if (!strcmp(f, "wood")) { items[i].wood = v; return; }
                if (!strcmp(f, "reed")) { items[i].reed = v; return; }
                if (!strcmp(f, "growth")) { items[i].growth = v; return; }
                if (!strcmp(f, "max")) { items[i].max = (int)v; return; }
            }
        for (int i = 0; i < NRECIPES; i++)
            if (strlen(recipes[i].name) == n && !strncmp(key, recipes[i].name, n)) {
                if (!strcmp(f, "plan")) { recipes[i].plan = v; return; }
                if (!strcmp(f, "value")) { recipes[i].value = v; return; }
                if (!strcmp(f, "zone")) { recipes[i].zone = v; return; }
                if (!strcmp(f, "speed")) { recipes[i].speed = v; return; }
                if (!strcmp(f, "reed")) { recipes[i].reed = v; return; }
            }
        for (int i = 0; i < NBLESS; i++)
            if (strlen(bless[i].name) == n && !strncmp(key, bless[i].name, n)) {
                if (!strcmp(f, "cost")) { bless[i].cost = v; return; }
                if (!strcmp(f, "growth")) { bless[i].growth = v; return; }
                if (!strcmp(f, "step")) { bless[i].step = v; return; }
                if (!strcmp(f, "max")) { bless[i].max = (int)v; return; }
            }
    }
    fprintf(stderr, "cloudfarm.ini: unknown key '%s' (ignored)\n", key);
}

// cloudfarm.ini: "key = number" lines, '#' comments. Looked for in
// $CLOUDFARM_INI, then the current folder, then next to the binary.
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

#define WLEN 24
#define MAXHOLES 6
#define MAXSHELVES 4
#define SLOTS 6                       // places for a cob on a shelf
#define MAXCOBS (MAXSHELVES * SLOTS)
#define MAXBATS 6
#define MAXGOLEMS 3

static struct {
    double clouds, total;
    double ore, wood, reed;
    int carried;                  // cobs in your basket
    int owl;                      // the owl is tamed (it needs a perch to help)
    int won;
    int recipe;                   // what you cook next
    double time;                  // game time played: day and night go by it
    long cobs, cooked, stolen, scared, trips, typos;
    double best_wpm[4];           // by place
    int best_streak[4];
    int best_wave;                // the forest
    double pace;                  // the forest: the pace you held last time
    unsigned char known[256];     // animals you have caught (by their place in ANIMALS): the start of a bestiary
} st;

typedef struct { double grown; double need; int ripe; } Stalk;
// A cob on a shelf of the rack, in one of its places (slots).
typedef struct { int on, id, shelf, slot; double flew_at; int from; } Cob;
typedef struct { int on; double x, y, x0, y0, t0; int cob; int leaving; int scared; } Bat;

// A golem: walks under a cob, reaches up for it (long arms), carries a
// batch to the cauldron and cooks it by itself.
enum { W_IDLE, W_PICK, W_BACK, W_COOK };
typedef struct { int state; double x; int load; double until; int target; double taking; } Worker;

// You: a platformer. h is how high your feet are above the floor (rows),
// vh how fast you go up. Shelves are platforms you jump through from below.
static struct { double x, h, vh; int ground; double drop_h; } hero;

static Stalk stalks[MAXHOLES];
static Cob cobs[MAXCOBS];
static int next_id = 1;
static Bat bats[MAXBATS];
static Worker golems[MAXGOLEMS];
static double next_bat;

// the cauldron: you cooking
static struct {
    int on, load, recipe;
    double left;                      // seconds of cooking left
    double px, py;                    // the cursor (columns, rows of the field)
    double zx, zy, vx, vy, turn_at;   // the red square: its middle, its speed
    double in, total;                 // seconds in the square / in all
    double done_at, result;
} cook;

// the piano
static struct {
    int on;
    double music;
    double next_note;
    struct { char ch; double x; int on; } notes[16];
    int hits, misses;
} piano;

// a trip outside
enum { PLACE_NONE, PLACE_MINE, PLACE_FOREST, PLACE_SWAMP };
#define MAXTHINGS 24
enum { COMMON, RARE, EPIC, LEGEND };
// the forest: lane, fast or armoured (type it twice); tail: letters the speakers
// have done for you, from the end
// spelling ones: K_GAPS shows some letters as _, K_SHUFFLE has them mixed up;
// a speaker helps them instead (shows a letter, puts one in place)
enum { K_PLAIN, K_FAST, K_ARMOR, K_GAPS, K_SHUFFLE };   // (K_GAPS: unused, the dark does it now)
typedef struct {
    char word[WLEN]; double x, y, born, speed, life, hit_at; int on, owl, rare, beast, lane, kind, armor, tail;
    unsigned hidden;                  // (unused)
    char order[WLEN];                 // the order its letters come out of the dark
    int fixed; char shown[WLEN];      // K_SHUFFLE: the first `fixed` letters in place, then shown mixed up
} Thing;
static struct {
    int place;
    double until, next;
    Thing things[MAXTHINGS];
    int got;
    int owl_found;
    char sw[WLEN]; double sw_born; int sw_on; double sw_next; int sw_rare;
    struct { char s[32]; double x, y, at; int rare; } pops[8]; int npop;   // "+3 wood" over what you caught
    char missed[WLEN]; double missed_at;      // a typo on a sunk word: it's gone, show what it was
    int finished; double finished_at;
    double started, chars;                    // for words a minute: letters of the words you caught
    int streak, best_streak; double last_catch;   // catches in a row
    double stun_until, hit_at;                // a beast got you
    int record;                               // a new best speed this time
    // the forest: waves down three lanes, a speaker at the start of each
    int wave, to_spawn, lives, spawned;
    double prep_until, spawn_next;
    struct { int type; double hp, next, fired_at; } tw[3][2];   // towers: two places in each lane
    int acorns;
    int dark;                                 // this wave is a dark one
    double pace, pace_peak;                   // x speed and how often they come: it follows you
    // the swamp: you hop over pads to the far bank, take reed, hop back
    int fl, fpad, carry; double fx, fo;       // your lane (-1 the near bank, SW_LANES the far one), pad, x on it
    double lane_v[4], lane_next[4];           // each lane's speed (+ right, - left), next pad
    struct { int on, rare; double x, back_at; char word[WLEN]; } reeds[5];
    double splash_at;
    char swallow[WLEN]; double swallow_until;  // the forest: the rest of a word just caught, typed on by habit
} trip;

static int in_temple;
static int typing;                    // at home: enter opens the command line
static double gclock;
static char buf[WLEN + 8];
static int blen;
static double typo_until;
static char msg[200];
static double msg_until;
static volatile sig_atomic_t quit;
static char save_path[PATH_MAX];
static int W, H;

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}
static double frand(double lo, double hi) { return lo + (hi - lo) * (rand() / (double)RAND_MAX); }

static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_until = gclock + 4;
}

static const char *num(double v) {
    static char ring[8][32];
    static int k;
    char *s = ring[k++ & 7];
    static const char *suf[] = {"", "k", "M", "B"};
    int i = 0;
    while (v >= 10000 && i < 3) { v /= 1000; i++; }
    if (i == 0) snprintf(s, 32, "%.0f", floor(v));
    else if (fabs(v - round(v)) < 0.05) snprintf(s, 32, "%.0f%s", round(v), suf[i]);
    else snprintf(s, 32, "%.1f%s", v, suf[i]);
    return s;
}

static int holes(void) { return 1 + items[HOLE].n; }
static double boost(void) { return piano.music > 0 ? 1 + cfg.piano_boost : 1; }
static double cauldron(void) { return pow(cfg.cauldron_mult, items[CAULDRON].n); }
static int capacity(void) { return (int)(cfg.basket + cfg.basket_add * items[BASKET].n); }
static double feet(void) { return 1 + bless[FEET].step * bless[FEET].n; }
static double zone_w(void) { return recipes[cook.recipe].zone + bless[HANDS].step * bless[HANDS].n; }
static double cook_time(double secs) { return secs * pow(cfg.fire_mult, items[FIRE].n); }
static int golem_cap(void) { return (int)(cfg.golem_batch + cfg.backpack_add * items[BACKPACK].n); }
static double soil(void) { return 1 + bless[SOIL].step * bless[SOIL].n; }
static int puzzle_stars[32];          // puzzles: your best stars for each, saved
static int chain_done[32];            // chain levels solved, saved
static int ch_on(void);
static void ch_open(void);
static void ch_key(int ch);
static int pz_on(void);
static void pz_open(void);
static void pz_key(int ch);
static int at_home(void) { return !trip.place && !in_temple && !piano.on && !pz_on() && !ch_on(); }

// ---------------------------------------------------------------- sound
//
// Made here, no files: a click for a letter (higher for each next letter),
// a chime for a catch, a thud when a beast gets you, a buzz for a typo.

enum { S_KEY, S_CATCH, S_HIT, S_TYPO, NSOUNDS };
static Sound sounds[NSOUNDS];
static int sound_ok;

static Sound make_sound(int kind) {
    int rate = 22050, n = kind == S_KEY ? rate / 30 : kind == S_CATCH ? rate / 5 : kind == S_HIT ? rate / 4 : rate / 8;
    short *d = MemAlloc((unsigned)n * sizeof *d);
    for (int i = 0; i < n; i++) {
        double t = (double)i / rate, k = (double)i / n, v;
        double env = (1 - k) * (1 - k);
        if (kind == S_KEY) v = sin(2 * PI * 1200 * t) * env + 0.3 * frand(-1, 1) * env;
        else if (kind == S_CATCH) v = (sin(2 * PI * (k < 0.4 ? 660 : 990) * t) + 0.5 * sin(2 * PI * 1320 * t)) * 0.6 * (1 - k);
        else if (kind == S_HIT) v = (sin(2 * PI * (90 - 40 * k) * t) + 0.5 * frand(-1, 1)) * env;
        else v = (fmod(t * 140, 1) < 0.5 ? 0.5 : -0.5) * (1 - k);
        d[i] = (short)(fmax(-1, fmin(1, v)) * 12000);
    }
    Wave w = {(unsigned)n, (unsigned)rate, 16, 1, d};
    Sound s = LoadSoundFromWave(w);
    MemFree(d);
    return s;
}

static void sound_open(void) {
    if (cfg.volume <= 0) return;
    InitAudioDevice();
    if (!IsAudioDeviceReady()) return;
    for (int i = 0; i < NSOUNDS; i++) sounds[i] = make_sound(i);
    SetMasterVolume((float)cfg.volume);
    sound_ok = 1;
}

static void play(int kind, double pitch) {
    if (!sound_ok) return;
    SetSoundPitch(sounds[kind], (float)pitch);
    PlaySound(sounds[kind]);
}

// ---------------------------------------------------------------- save

static void save_init(void) {
    const char *env = getenv("CLOUDFARM_SAVE");
    if (env) { snprintf(save_path, sizeof save_path, "%s", env); return; }
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    char dir[PATH_MAX - 32];
    if (xdg && *xdg) snprintf(dir, sizeof dir, "%s/cloudfarm", xdg);
    else if (home) snprintf(dir, sizeof dir, "%s/.local/share/cloudfarm", home);
    else { snprintf(save_path, sizeof save_path, "cloudfarm.sav"); return; }
    for (char *p = dir + 1; *p; p++)
        if (*p == '/') { *p = '\0'; mkdir(dir, 0755); *p = '/'; }
    mkdir(dir, 0755);
    snprintf(save_path, sizeof save_path, "%s/mountain.sav", dir);
}

static void save(void) {
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", save_path);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "clouds %.3f\ntotal %.3f\nore %.0f\nwood %.0f\nreed %.0f\ncarried %d\nowl %d\nwon %d\n"
               "cobs %ld\ncooked %ld\nstolen %ld\nscared %ld\ntrips %ld\ntypos %ld\ntime %.1f\n",
            st.clouds, st.total, st.ore, st.wood, st.reed, st.carried, st.owl, st.won,
            st.cobs, st.cooked, st.stolen, st.scared, st.trips, st.typos, st.time);
    for (int i = 0; i < NITEMS; i++) fprintf(f, "item %s %d %d\n", items[i].name, items[i].has_plan, items[i].n);
    for (int i = 0; i < NBLESS; i++) fprintf(f, "bless %s %d\n", bless[i].name, bless[i].n);
    for (int i = 0; i < NRECIPES; i++) fprintf(f, "recipe %s %d\n", recipes[i].name, recipes[i].has);
    fprintf(f, "dish %d\n", st.recipe);
    for (int i = 1; i < 4; i++) fprintf(f, "best %d %.1f %d\n", i, st.best_wpm[i], st.best_streak[i]);
    fprintf(f, "bestwave %d\n", st.best_wave);
    fprintf(f, "pace %.3f\n", st.pace);
    for (int i = 0; i < 32; i++) if (puzzle_stars[i]) fprintf(f, "puzzle %d %d\n", i, puzzle_stars[i]);
    for (int i = 0; i < 32; i++) if (chain_done[i]) fprintf(f, "chain %d\n", i);
    for (int i = 0; i < NANIMALS && i < 256; i++) if (st.known[i]) fprintf(f, "known %s\n", ANIMALS[i]);
    fprintf(f, "font %d\n", font_px);
    if (fclose(f) == 0) rename(tmp, save_path);
}

static void load(void) {
    FILE *f = fopen(save_path, "r");
    if (!f) return;
    char line[256], k[64];
    double v;
    while (fgets(line, sizeof line, f)) {
        int p, n;
        if (sscanf(line, "item %63s %d %d", k, &p, &n) == 3) {
            for (int i = 0; i < NITEMS; i++)
                if (!strcmp(k, items[i].name)) { items[i].has_plan = p != 0; items[i].n = n < 0 ? 0 : n > items[i].max ? items[i].max : n; }
            continue;
        }
        if (sscanf(line, "puzzle %d %d", &p, &n) == 2) { if (p >= 0 && p < 32) puzzle_stars[p] = n; continue; }
        if (sscanf(line, "chain %d", &p) == 1) { if (p >= 0 && p < 32) chain_done[p] = 1; continue; }
        if (sscanf(line, "known %63s", k) == 1) {
            for (int i = 0; i < NANIMALS && i < 256; i++) if (!strcmp(k, ANIMALS[i])) st.known[i] = 1;
            continue;
        }
        double bw;
        if (sscanf(line, "best %d %lf %d", &p, &bw, &n) == 3) {
            if (p > 0 && p < 4) { st.best_wpm[p] = bw; st.best_streak[p] = n; }
            continue;
        }
        if (sscanf(line, "recipe %63s %d", k, &n) == 2) {
            for (int i = 0; i < NRECIPES; i++)
                if (!strcmp(k, recipes[i].name)) recipes[i].has = n != 0 || i == R_PORRIDGE;
            continue;
        }
        if (sscanf(line, "bless %63s %d", k, &n) == 2) {
            for (int i = 0; i < NBLESS; i++)
                if (!strcmp(k, bless[i].name)) bless[i].n = n < 0 ? 0 : n > bless[i].max ? bless[i].max : n;
            continue;
        }
        if (sscanf(line, "%63s %lf", k, &v) != 2) continue;
#define L(name, field) else if (!strcmp(k, name)) field
        if (0) ;
        L("clouds", st.clouds) = v; L("total", st.total) = v;
        L("ore", st.ore) = v; L("wood", st.wood) = v; L("reed", st.reed) = v;
        L("carried", st.carried) = (int)v; L("owl", st.owl) = v != 0; L("won", st.won) = v != 0;
        L("cobs", st.cobs) = (long)v; L("cooked", st.cooked) = (long)v; L("stolen", st.stolen) = (long)v;
        L("scared", st.scared) = (long)v; L("trips", st.trips) = (long)v; L("typos", st.typos) = (long)v;
        L("time", st.time) = v;
        L("bestwave", st.best_wave) = (int)v;
        L("pace", st.pace) = v;
        L("font", font_px) = (int)v;
        L("dish", st.recipe) = v >= 0 && v < NRECIPES ? (int)v : 0;
#undef L
    }
    fclose(f);
}

// ---------------------------------------------------------------- layout
//
//   0       ☁ 120 / 10k   ore 3  wood 2  reed 0   corn 2/5   ☀ day 4:12
//   1..3    the ceiling, with holes for the sun over the stalks
//   4..     bats, the owl on its perch, the cooking bar
//   g-16..  the rack: 4 shelves, 4 rows apart, cobs on them
//   g-6..   the cauldron (left), the rack (middle), stalks (right)
//   g       the floor
//   g+1     things to build (plans from the temple)
//   g+2     places to go
//   H-1     what you type

static int ground(void) { return H - 4; }
#define CAULDRON_X 1
#define CAULDRON_W 18
#define RACK_X 22
#define SLOT_W 5
#define COB_W 4
#define SHELF_GAP 4                   // rows between shelves: you are 3 rows tall
#define HERO_W 3
#define HERO_H 3
#define STALK_W 7
static int nshelves(void) { int n = (int)cfg.shelves; return n < 1 ? 1 : n > MAXSHELVES ? MAXSHELVES : n; }
static int rack_w(void) { return SLOTS * SLOT_W + 1; }
static int shelf_h(int k) { return SHELF_GAP * (k + 1); }          // above the floor
static int slot_x(int s) { return RACK_X + 1 + s * SLOT_W; }
static int cob_row(const Cob *c) { return ground() - shelf_h(c->shelf) - 1; }
static int stalk_x(int i) {                       // the left edge of a stalk; close together, right of the rack
    int x0 = RACK_X + rack_w() + 4, step = (W - 2 - x0 - STALK_W) / (MAXHOLES - 1);
    if (step > STALK_W + 1) step = STALK_W + 1;
    return x0 + i * step;
}
static int is_night(void) { return fmod(st.time, cfg.day_secs + cfg.night_secs) >= cfg.day_secs; }
static double phase_left(void) {
    double t = fmod(st.time, cfg.day_secs + cfg.night_secs);
    return t < cfg.day_secs ? cfg.day_secs - t : cfg.day_secs + cfg.night_secs - t;
}
static int home_x(int golem) { return CAULDRON_X + CAULDRON_W - 4 + 2 * golem; }
static int near_cauldron(void) { return hero.h < 0.01 && hero.x < CAULDRON_X + CAULDRON_W; }

// ---------------------------------------------------------------- the mountain

static Cob *find_cob(int id) {
    for (int i = 0; i < MAXCOBS; i++) if (cobs[i].on && cobs[i].id == id) return &cobs[i];
    return NULL;
}
static int landed(const Cob *c) { return gclock - c->flew_at >= cfg.fly_secs; }
static int cobs_landed(void) {
    int n = 0;
    for (int i = 0; i < MAXCOBS; i++) n += cobs[i].on && landed(&cobs[i]);
    return n;
}

// a ripe cob flies to a free place on a random shelf; with the rack full it waits on its stalk
static int drop_cob(int st_i) {
    int busy[MAXSHELVES][SLOTS] = {{0}}, free_n = 0;
    for (int i = 0; i < MAXCOBS; i++) if (cobs[i].on) busy[cobs[i].shelf][cobs[i].slot] = 1;
    for (int k = 0; k < nshelves(); k++) for (int l = 0; l < SLOTS; l++) free_n += !busy[k][l];
    if (!free_n) return 0;
    int pick = rand() % free_n, k = 0, l = 0;
    for (k = 0; k < nshelves(); k++) {
        for (l = 0; l < SLOTS; l++) if (!busy[k][l] && pick-- == 0) break;
        if (l < SLOTS) break;
    }
    Cob *c = NULL;
    for (int i = 0; i < MAXCOBS && !c; i++) if (!cobs[i].on) c = &cobs[i];
    c->on = 1;
    c->id = next_id++;
    c->shelf = k;
    c->slot = l;
    c->flew_at = gclock;
    c->from = st_i;
    stalks[st_i].ripe = 0;
    stalks[st_i].grown = 0;
    stalks[st_i].need = frand(cfg.grow_min, cfg.grow_max);
    return 1;
}

static int has_owl(void) { return st.owl && items[PERCH].n > 0; }
static int owl_on_guard(void) { return has_owl() && is_night(); }   // in the day it sleeps
static int owl_x(void) { return CAULDRON_X + 5; }

static void send_bat(void) {
    int ids[MAXCOBS], n = 0;
    for (int i = 0; i < MAXCOBS; i++) if (cobs[i].on && landed(&cobs[i])) ids[n++] = cobs[i].id;
    if (!n) return;
    for (int b = 0; b < MAXBATS; b++) {
        if (bats[b].on) continue;
        Bat *t = &bats[b];
        memset(t, 0, sizeof *t);
        t->on = 1;
        t->cob = ids[rand() % n];
        t->x0 = rand() % 2 ? 0 : W - 4;
        t->y0 = 5;
        t->t0 = gclock;
        t->scared = owl_on_guard() && frand(0, 1) < cfg.owl_scare;
        return;
    }
}

static void bat_leave(Bat *t) { t->leaving = 1; t->t0 = gclock; t->x0 = t->x; t->y0 = t->y; }

static void bats_tick(void) {
    for (int b = 0; b < MAXBATS; b++) {
        Bat *t = &bats[b];
        if (!t->on) continue;
        double k = (gclock - t->t0) / cfg.bat_fly;
        if (t->leaving) {
            k = (gclock - t->t0) / 1.5;
            t->x = t->x0 + (t->x0 < W / 2 ? -1 : 1) * 30 * k;
            t->y = t->y0 - (t->y0 - 4) * k;
            if (k >= 1) t->on = 0;
            continue;
        }
        Cob *c = find_cob(t->cob);
        if (!c) { bat_leave(t); continue; }         // somebody took it first
        double tx = slot_x(c->slot), ty = cob_row(c) - 2;
        t->x = t->x0 + (tx - t->x0) * k;
        t->y = t->y0 + (ty - t->y0) * k + sin(gclock * 6 + b) * 0.6;
        if (t->scared && k > 0.5) { bat_leave(t); st.scared++; say("the owl scared a bat off"); continue; }
        if (k >= 1) { st.stolen++; say("a bat stole a cob"); c->on = 0; bat_leave(t); }
    }
}

// is another golem after this cob
static int cob_taken_by_other(int id, Worker *w) {
    for (int i = 0; i < items[GOLEM].n; i++) if (&golems[i] != w && golems[i].state == W_PICK && golems[i].target == id) return 1;
    return 0;
}

static int pick_target(Worker *w) {               // the nearest cob nobody else is after
    int best = 0;
    double bd = 1e9;
    for (int i = 0; i < MAXCOBS; i++) {
        Cob *c = &cobs[i];
        if (!c->on || !landed(c) || cob_taken_by_other(c->id, w)) continue;
        double d = fabs(slot_x(c->slot) - w->x);
        if (d < bd) { bd = d; best = c->id; }
    }
    return best;
}

static void walk(Worker *w, double tx, double dt) {
    double v = cfg.golem_speed * boost() * dt;
    if (w->x < tx) w->x = fmin(tx, w->x + v); else w->x = fmax(tx, w->x - v);
}

static void golem_tick(Worker *w, int golem, double dt) {
    int cap = golem_cap();
    if (w->x == 0) w->x = home_x(golem);
    switch (w->state) {
    case W_IDLE:                                  // a golem waits for a batch, then takes all it can carry
        if (cobs_landed() >= cfg.golem_batch) w->state = W_PICK, w->target = 0;
        break;
    case W_PICK: {
        Cob *c = w->target ? find_cob(w->target) : NULL;
        if (!c) {
            w->target = pick_target(w);
            w->taking = 0;
            if (!w->target) { w->state = w->load ? W_BACK : W_IDLE; break; }
            c = find_cob(w->target);
        }
        double tx = slot_x(c->slot) - 1;          // under it, and reach up
        if (fabs(w->x - tx) > 0.3) { walk(w, tx, dt); break; }
        w->taking += dt * boost();
        if (w->taking >= cfg.pick_secs) {
            c->on = 0;
            w->load++;
            w->target = 0;
            if (w->load >= cap) w->state = W_BACK;
        }
        break;
    }
    case W_BACK:
        walk(w, home_x(golem), dt);
        if (fabs(w->x - home_x(golem)) < 0.3) { w->state = W_COOK; w->until = gclock + cook_time(cfg.golem_cook) / boost(); }
        break;
    case W_COOK:
        if (gclock >= w->until) {
            double r = w->load * cfg.cob_value * cfg.golem_quality * cauldron();
            st.clouds += r; st.total += r; st.cooked += w->load;
            w->load = 0;
            w->state = W_IDLE;
        }
        break;
    }
}

// ---------------------------------------------------------------- you

static void cook_start(void);

// the platforms under you: the floor, and the shelves where you are over them
static int over_rack(void) { return hero.x + HERO_W > RACK_X && hero.x < RACK_X + rack_w(); }

// dir: -1 / 0 / 1; jump, down: pressed this frame. dt: real seconds
static void hero_tick(int dir, int jump, int down, double dt) {
    double top = ground() - 4 - HERO_H;           // the highest your feet go: your head under the ceiling
    hero.x += dir * cfg.walk_speed * feet() * dt;
    if (hero.x < 0) hero.x = 0;
    if (hero.x > W - HERO_W - 1) hero.x = W - HERO_W - 1;
    if (jump && hero.ground) { hero.vh = sqrt(2 * cfg.gravity * cfg.jump_h); hero.ground = 0; }
    if (down && hero.ground && hero.h > 0.01) { hero.drop_h = hero.h; hero.ground = 0; }   // off the shelf, down
    hero.vh -= cfg.gravity * dt;
    double nh = hero.h + hero.vh * dt;
    if (nh > top) { nh = top; if (hero.vh > 0) hero.vh = 0; }
    hero.ground = 0;
    if (hero.vh <= 0) {                           // falling: land on the first platform on the way
        double land = 0;                          // the floor
        if (over_rack())
            for (int k = 0; k < nshelves(); k++) {
                double p = shelf_h(k);
                if (p <= hero.h + 1e-6 && p >= nh && p != hero.drop_h && p > land) land = p;
            }
        if (nh <= land) { nh = land; hero.vh = 0; hero.ground = 1; }
    }
    if (hero.drop_h && nh < hero.drop_h - 0.5) hero.drop_h = 0;
    hero.h = nh;
    // touch a cob: it's yours, if the basket has room
    int g = ground(), top_row = g - (int)lround(hero.h) - HERO_H, bottom_row = top_row + HERO_H - 1;
    for (int i = 0; i < MAXCOBS; i++) {
        Cob *c = &cobs[i];
        if (!c->on || !landed(c)) continue;
        int y = cob_row(c), x = slot_x(c->slot);
        if (y < top_row || y > bottom_row || hero.x + HERO_W <= x || hero.x >= x + COB_W) continue;
        if (st.carried >= capacity()) { if (gclock > msg_until - 3) say("the basket is full: take it to the cauldron (e)"); continue; }
        c->on = 0;
        st.carried++;
        st.cobs++;
    }
}

static void use_key(void) {                       // e / f: cook, by the cauldron
    if (cook.on) return;
    if (!near_cauldron()) { say("go to the cauldron to cook"); return; }
    if (!st.carried) { say("the basket is empty: get cobs from the rack"); return; }
    Recipe *r = &recipes[st.recipe];
    double reed = ceil(r->reed * st.carried);
    if (st.reed < reed) { say("%s needs %s reed for %d cobs, you have %s", r->name, num(reed), st.carried, num(st.reed)); return; }
    st.reed -= reed;
    cook_start();
}

// ---------------------------------------------------------------- cooking
//
// A red square moves over the field; wasd (or the arrows) move the cursor.
// How it moves is the recipe's: porridge wanders, popcorn jumps, stew goes
// round. Clouds: cobs x value x recipe x (the share of time inside it).

static double zone_hw(void) { return zone_w() / 2; }       // half its width, columns
static double zone_hh(void) { return zone_w() / 4; }       // half its height, rows (a row is two columns tall)
static int on_bar(void) { return cook.recipe == R_PORRIDGE; }   // the first stage: a bar, not a field

static void zone_keep_in(void) {
    double hw = zone_hw(), hh = zone_hh();
    if (cook.zx < hw) { cook.zx = hw; cook.vx = fabs(cook.vx); }
    if (cook.zx > cfg.field_w - hw) { cook.zx = cfg.field_w - hw; cook.vx = -fabs(cook.vx); }
    if (cook.zy < hh) { cook.zy = hh; cook.vy = fabs(cook.vy); }
    if (cook.zy > cfg.field_h - hh) { cook.zy = cfg.field_h - hh; cook.vy = -fabs(cook.vy); }
}

static void cook_start(void) {
    memset(&cook, 0, sizeof cook);
    cook.on = 1;
    cook.recipe = st.recipe;
    cook.load = st.carried;
    cook.left = cook_time(cfg.cook_secs);
    cook.px = cfg.field_w / 2;                    // the cursor in the middle, the square somewhere else
    cook.py = cfg.field_h / 2;
    cook.zx = frand(0, 1) < 0.5 ? zone_hw() : cfg.field_w - zone_hw();
    cook.zy = on_bar() ? cook.py : frand(zone_hh(), cfg.field_h - zone_hh());
    cook.turn_at = gclock + 1;
}

static void cook_finish(void) {
    Recipe *rc = &recipes[cook.recipe];
    double q = cook.total > 0 ? cook.in / cook.total : 0;
    double r = cook.load * cfg.cob_value * rc->value * q * cauldron();
    st.clouds += r; st.total += r; st.cooked += cook.load;
    cook.on = 0;
    cook.result = r;
    cook.done_at = gclock;
    st.carried = 0;
    say("%s of %d cobs, %.0f%% of the time in the square: +%s" CLOUD, rc->name, cook.load, q * 100, num(r));
}

static void cook_tick(double dt) {
    if (!cook.on) return;
    if (!at_home()) return;                       // it waits while you are away
    Recipe *rc = &recipes[cook.recipe];
    double hw = zone_hw(), hh = zone_hh(), sp = rc->speed;
    switch (cook.recipe) {
    case R_PORRIDGE:                              // rolls along the bar, changes its mind now and then
    case R_STEW:                                  // wanders over the field
        if (gclock >= cook.turn_at) {         // never lazy: at least half its speed each way
            cook.vx = (rand() % 2 ? 1 : -1) * frand(0.5, 1) * sp;
            cook.vy = on_bar() ? 0 : (rand() % 2 ? 1 : -1) * frand(0.5, 1) * sp / 2;
            cook.turn_at = gclock + frand(0.6, 1.4);
        }
        cook.zx += cook.vx * dt;
        cook.zy += cook.vy * dt;
        break;
    default:                                      // popcorn: sits, then jumps somewhere else
        if (gclock >= cook.turn_at) {
            cook.zx = frand(hw, cfg.field_w - hw);
            cook.zy = frand(hh, cfg.field_h - hh);
            cook.turn_at = gclock + frand(0.7, 1.3) / sp;
        }
        break;
    }
    zone_keep_in();
    cook.total += dt;
    if (fabs(cook.px - cook.zx) <= hw && (on_bar() || fabs(cook.py - cook.zy) <= hh)) cook.in += dt;
    cook.left -= dt;
    if (cook.left <= 0) cook_finish();
}

static void cook_move(double dx, double dy) {   // wasd held down
    cook.px = fmin(fmax(cook.px + dx, 1), cfg.field_w - 1);   // the cursor is 2 columns wide
    if (!on_bar()) cook.py = fmin(fmax(cook.py + dy, 0.5), cfg.field_h - 0.5);
}

static void mountain_tick(double dt) {
    st.time += dt;
    double grow = dt * boost() * soil() * (is_night() ? cfg.night_grow : 1);
    for (int s = 0; s < holes(); s++) {
        Stalk *k = &stalks[s];
        if (k->need <= 0) k->need = frand(cfg.grow_min, cfg.grow_max);
        if (k->ripe) { drop_cob(s); continue; }
        k->grown += grow;
        if (k->grown >= k->need) { k->ripe = 1; drop_cob(s); }
    }
    if (!next_bat) next_bat = gclock + frand(cfg.bat_min, cfg.bat_max);
    if (gclock >= next_bat) { send_bat(); next_bat = gclock + frand(cfg.bat_min, cfg.bat_max); }
    bats_tick();
    for (int i = 0; i < items[GOLEM].n; i++) golem_tick(&golems[i], i, dt);
    cook_tick(dt);
    if (piano.music > 0 && !piano.on) piano.music -= dt * cfg.piano_decay;
    if (piano.music < 0) piano.music = 0;
    if (!st.won && st.clouds >= cfg.goal) { st.won = 1; say("%s clouds! the goal is reached. the mountain keeps going", num(cfg.goal)); msg_until = gclock + 10; }
}

// ---------------------------------------------------------------- the piano

static void piano_tick(double dt) {
    if (!piano.on) return;
    int hit_x = 8;
    if (gclock >= piano.next_note) {
        for (int i = 0; i < 16; i++)
            if (!piano.notes[i].on) {
                static const char keys[] = "asdfjkl";
                piano.notes[i].on = 1;
                piano.notes[i].ch = keys[rand() % 7];
                piano.notes[i].x = hit_x + cfg.note_speed * cfg.note_lead;   // it reaches the bar in note_lead s
                if (piano.notes[i].x > W - 4) piano.notes[i].x = W - 4;
                break;
            }
        piano.next_note = gclock + cfg.note_every;
    }
    for (int i = 0; i < 16; i++)
        if (piano.notes[i].on) {
            piano.notes[i].x -= cfg.note_speed * dt;
            if (piano.notes[i].x < hit_x - 2) { piano.notes[i].on = 0; piano.misses++; }
        }
}

static void piano_key(int ch) {
    int hit_x = 8, best = -1;
    for (int i = 0; i < 16; i++)
        if (piano.notes[i].on && piano.notes[i].ch == ch && fabs(piano.notes[i].x - hit_x) <= 2.5)
            if (best < 0 || piano.notes[i].x < piano.notes[best].x) best = i;
    if (best >= 0) {
        piano.notes[best].on = 0;
        piano.hits++;
        piano.music += cfg.piano_hit;
        if (piano.music > 60) piano.music = 60;
    } else { piano.misses++; typo_until = gclock + 0.15; }
}

// ---------------------------------------------------------------- trips

// beasts that charge at you in the forest
static const char *const BEASTS[] = {"wolf", "bear", "boar", "lynx", "bison", "moose", "badger", "wasp", "viper", "adder", "snake", "hornet", "wolverine"};
#define NBEASTS ((int)(sizeof BEASTS / sizeof *BEASTS))

// catches in a row: x loot. a typo, a beast that gets you or a pause ends it
static double combo_mult(void) { return fmin(1 + cfg.combo_step * trip.streak, cfg.combo_max); }
static void combo_break(void) { trip.streak = 0; }
static double trip_wpm(void) {
    double secs = (trip.finished ? trip.finished_at : fmin(gclock, trip.until)) - trip.started;
    return secs > 1 ? trip.chars / 5 / (secs / 60) : 0;
}

// a word for the place: a beast, a rock or a plant, not on screen already
static const char *trip_word(void) {
    const char *const *list = trip.place == PLACE_MINE ? ROCKS : trip.place == PLACE_FOREST ? ANIMALS : PLANTS;
    int n = trip.place == PLACE_MINE ? NROCKS : trip.place == PLACE_FOREST ? NANIMALS : NPLANTS;
    int easy = trip.place == PLACE_SWAMP && frand(0, 1) < cfg.swamp_easy;   // the swamp: often a short word
    for (int tries = 0; tries < 200; tries++) {
        const char *w = list[rand() % n];
        if (easy && strlen(w) > 5) continue;
        int beast = 0;
        if (trip.place == PLACE_FOREST) for (int b = 0; b < NBEASTS; b++) if (!strcmp(w, BEASTS[b])) beast = 1;
        if (beast) continue;
        int dup = 0;
        for (int i = 0; i < MAXTHINGS; i++) if (trip.things[i].on && !strcmp(trip.things[i].word, w)) dup = 1;
        if (!dup) return w;
    }
    return list[0];
}

// Things are boxes with their word above: 3 rows (word, box, box), so the
// field is cut into cells (the mine) or lanes (the forest) 4 rows high.
#define TRIP_TOP 3
#define FENCE_X 21                    // the forest: your towers stand left of it, two a lane
#define CELL_W 16
#define CELL_H 4
static int trip_rows(void) { return (H - 5 - TRIP_TOP) / CELL_H; }

static int cell_free(double x, double y, int w) {
    for (int i = 0; i < MAXTHINGS; i++) {
        Thing *t = &trip.things[i];
        if (!t->on || (int)t->y != (int)y) continue;
        if (x < t->x + (int)strlen(t->word) + 4 && t->x < x + w + 4) return 0;
    }
    return 1;
}

// rarity: rarer things give more, but run faster, hide sooner, sink sooner
static int roll_rare(void) {
    double r = frand(0, 1);
    return r < cfg.legend_chance ? LEGEND : r < cfg.legend_chance + cfg.epic_chance ? EPIC
         : r < cfg.legend_chance + cfg.epic_chance + cfg.rare_chance ? RARE : COMMON;
}
static double rare_mult(int r) { return r == LEGEND ? cfg.legend_mult : r == EPIC ? cfg.epic_mult : r == RARE ? cfg.rare_mult : 1; }
static double rare_quick(int r) { return r == LEGEND ? 0.55 : r == EPIC ? 0.7 : r == RARE ? 0.85 : 1; }   // x the time you get
static const char *rare_name(int r) { return r == LEGEND ? "legendary" : r == EPIC ? "epic" : r == RARE ? "rare" : ""; }
static const char *rare_stars(int r) { return r == LEGEND ? "★★★" : r == EPIC ? "★★" : r == RARE ? "★" : ""; }
// a longer word gives more: 1-3 letters 1, 4-6 2, 7-9 3 ... then x rarity
static int word_loot(const char *w, int rare) {
    int n = (int)strlen(w);
    return (int)lround((1 + (n - 1) / (int)(cfg.letters_per > 0 ? cfg.letters_per : 3)) * rare_mult(rare));
}

// the swamp: a word shows a bit longer the longer it is, then sinks

static void swamp_start(void);
static void trip_start(int place) {
    memset(&trip, 0, sizeof trip);
    trip.place = place;
    trip.until = gclock + cfg.trip_secs;
    trip.next = gclock + 0.5;
    trip.sw_next = gclock + 1;
    trip.started = gclock;
    blen = 0; buf[0] = '\0';
    st.trips++;
    if (place == PLACE_SWAMP) swamp_start();
    if (place == PLACE_FOREST) {                  // waves: till you fall, or esc
        trip.until = 1e18;
        trip.lives = (int)cfg.lives;
        trip.prep_until = gclock + cfg.wave_prep + 2;
        trip.acorns = (int)cfg.acorns_start;
        trip.pace = fmax(cfg.pace_min, (st.pace > 0 ? st.pace : 1) * 0.8);   // a bit under where you were
        trip.pace_peak = trip.pace;
    }
}

static const char *place_name(int p) { return p == PLACE_MINE ? "mine" : p == PLACE_FOREST ? "forest" : "swamp"; }
static const char *place_loot(int p) { return p == PLACE_MINE ? "ore" : p == PLACE_FOREST ? "wood" : "reed"; }

static int waves_held(void) { return trip.prep_until ? trip.wave : trip.wave - 1; }   // between waves: all of them

static void trip_end(void) {
    trip.finished = 1;
    trip.finished_at = gclock;
    double w = trip_wpm();
    if (trip.chars > 0 && w > st.best_wpm[trip.place]) { st.best_wpm[trip.place] = w; trip.record = 1; }
    if (trip.best_streak > st.best_streak[trip.place]) st.best_streak[trip.place] = trip.best_streak;
    if (trip.place == PLACE_FOREST && waves_held() > st.best_wave) { st.best_wave = waves_held(); trip.record |= 2; }
    if (trip.place == PLACE_FOREST && trip.pace_peak > 0) st.pace = trip.pace_peak * 0.9;
}

// ---------------------------------------------------------------- the forest
//
// Waves of animals come down three lanes at you. A fast one is short and
// quick; an armoured one is slow, and you type it twice; a mixed-up one has
// its letters shuffled. The far side is dark: letters show one by one as
// an animal comes out of it. Catches give acorns; with acorns you put
// towers in the lanes: type its name and the lane, "mud 2".
//   wall  holds them back a while      mud   the lane goes slow
//   wind  blows the front one back     trap  catches the first one through

static void clear_buf(void);
static void loot(const char *w, int rare, double x, double y);

enum { TW_NONE, TW_WALL, TW_TRAP, TW_MUD, TW_WIND, NTOWERS };
static const char *const TOWER_NAME[NTOWERS] = {"", "wall", "trap", "mud", "wind"};
static double tower_cost(int t) { return t == TW_WALL ? cfg.wall_cost : t == TW_TRAP ? cfg.trap_cost : t == TW_MUD ? cfg.mud_cost : cfg.wind_cost; }
#define TOWER_W 9
static int lane_y(int k) { return TRIP_TOP + 3 + k * 6; }
static int need(const Thing *t) { return (int)strlen(t->word) - t->tail; }   // letters left to type
static int started(const Thing *t) { return blen && blen <= need(t) && !strncmp(t->word, buf, (size_t)blen); }
static int has_tower(int k, int type) { return trip.tw[k][0].type == type || trip.tw[k][1].type == type; }
static int dark_x(void) { return (int)(W - (W - FENCE_X) * cfg.dark_frac); }
static int letters_seen(const Thing *t) {          // out of the dark: how many letters show
    int n = (int)strlen(t->word);
    if (!trip.dark || cfg.dark_frac <= 0) return n;
    double full_x = dark_x() - (n + 4);                       // all of it shows once the whole box is out of the dark
    double k = (W - 1 - t->x) / fmax(1, W - 1 - full_x);
    int seen = 1 + (int)floor((n - 1) * k + 1e-9);            // the first letter from the start
    return seen < 1 ? 1 : seen > n ? n : seen;
}
static int letter_shows(const Thing *t, int c) {
    int seen = letters_seen(t);
    for (int i = 0; i < seen; i++) if (t->order[i] == c) return 1;
    return 0;
}
static double loot_bonus = 1;                     // x the next loot (a mixed-up one is worth more)

static void pop(const char *text, double x, double y, int rare) {
    int k = trip.npop++ % 8;
    snprintf(trip.pops[k].s, sizeof trip.pops[k].s, "%s", text);
    trip.pops[k].x = x; trip.pops[k].y = y; trip.pops[k].at = gclock; trip.pops[k].rare = rare;
}

// The pace follows you: catch them far off and it goes up (they come faster
// and more often), catch them close and it eases off, let one through and
// it drops. It aims at catches about pace_target of the way along the lane.
static void forest_pace(double k) {
    trip.pace = fmin(cfg.pace_max, fmax(cfg.pace_min, trip.pace * k));
    if (trip.pace > trip.pace_peak) trip.pace_peak = trip.pace;
}
static void pace_after_catch(const Thing *t) {
    double left = (t->x - FENCE_X) / (double)(W - FENCE_X);   // 1: caught as it came in, 0: at the fence
    forest_pace(1 + cfg.pace_gain * (left - cfg.pace_target));
}

static int animal_index(const char *w) {
    for (int i = 0; i < NANIMALS && i < 256; i++) if (!strcmp(w, ANIMALS[i])) return i;
    return -1;
}
static int known_count(void) { int n = 0; for (int i = 0; i < NANIMALS && i < 256; i++) n += st.known[i]; return n; }
static void shuffle_fix_one(Thing *t) {           // put the next letter of a mixed-up one in its place
    int k = t->fixed, n = (int)strlen(t->word);
    if (k >= n) return;
    for (int j = k; j < n; j++) if (t->shown[j] == t->word[k]) { char c = t->shown[k]; t->shown[k] = t->shown[j]; t->shown[j] = c; break; }
    t->fixed++;
}

// tab: a hint for an acorn, the nearest mixed-up one gets its next letter in place
static void forest_hint(void) {
    Thing *near = NULL;
    for (int i = 0; i < MAXTHINGS; i++) {
        Thing *t = &trip.things[i];
        if (t->on && t->kind == K_SHUFFLE && strcmp(t->shown, t->word) && (!near || t->x < near->x)) near = t;
    }
    if (!near) return;
    if (trip.acorns < 1) { pop("a hint costs an acorn", near->x, near->y, -1); return; }
    trip.acorns--;
    shuffle_fix_one(near);
    while (near->fixed < (int)strlen(near->word) && near->shown[near->fixed] == near->word[near->fixed]) near->fixed++;
    play(S_KEY, 0.8);
}

// an animal is done: armour comes off first, then it's caught, and you get acorns
static void forest_catch(Thing *t) {
    if (t->armor) {
        t->armor = 0;
        pop("armour off!", t->x, t->y, EPIC);
        play(S_CATCH, 0.7);
        return;
    }
    trip.acorns += t->kind == K_ARMOR || t->kind == K_SHUFFLE ? 2 : 1;
    int ai = animal_index(t->word);
    if (ai >= 0 && !st.known[ai]) { st.known[ai] = 1; pop("new animal!", t->x, t->y + 3, RARE); }
    loot_bonus = t->kind == K_SHUFFLE ? 1.5 : 1;
    loot(t->word, t->rare, t->x, t->y);
    loot_bonus = 1;
    t->on = 0;
}

static void forest_spawn(void) {
    Thing *t = NULL;
    for (int i = 0; i < MAXTHINGS && !t; i++) if (!trip.things[i].on) t = &trip.things[i];
    if (!t) return;
    int n = trip.wave;
    double r = frand(0, 1), armor_p = n >= 2 ? fmin(0.1 * n, 0.35) : 0, fast_p = fmin(0.1 + 0.06 * n, 0.3);
    double mix_p = n >= 3 ? fmin(0.06 * (n - 1), 0.2) : 0;
    int kind = r < armor_p ? K_ARMOR : (r -= armor_p) < fast_p ? K_FAST : (r -= fast_p) < mix_p ? K_SHUFFLE : K_PLAIN;
    const char *w = NULL;
    if (kind == K_SHUFFLE) {                      // mixed up: only one you have caught before, 5 letters or more
        int nk = 0;
        for (int i = 0; i < NANIMALS && i < 256; i++) nk += st.known[i] && strlen(ANIMALS[i]) >= 5;
        if (nk < 3) kind = K_PLAIN;
    }
    for (int tries = 0; tries < 200; tries++) {  // a fast one is short, a mixed-up one long and known; none twice on screen
        w = ANIMALS[rand() % NANIMALS];
        if (kind == K_FAST && strlen(w) > 5) continue;
        if (kind == K_SHUFFLE && (strlen(w) < 5 || animal_index(w) < 0 || !st.known[animal_index(w)])) continue;
        if (kind == K_ARMOR) w = BEASTS[rand() % NBEASTS];
        int dup = 0;
        for (int j = 0; j < MAXTHINGS; j++) if (trip.things[j].on && !strcmp(trip.things[j].word, w)) dup = 1;
        if (!dup) break;
    }
    memset(t, 0, sizeof *t);
    snprintf(t->word, WLEN, "%s", w);
    t->on = 1;
    t->kind = kind;
    t->armor = kind == K_ARMOR;
    t->lane = rand() % 3;
    t->y = lane_y(t->lane);
    t->x = W - 1;
    t->born = gclock;
    t->rare = roll_rare();
    t->speed = frand(cfg.forest_slow, cfg.forest_fast) * (1 + 0.04 * (n - 1)) * sqrt(trip.pace)
             * (kind == K_FAST ? cfg.fast_mult : kind == K_ARMOR ? cfg.armor_mult : kind == K_SHUFFLE ? 0.8 : 1);
    int len = (int)strlen(t->word);
    for (int i = 0; i < len; i++) t->order[i] = (char)i;   // the order its letters show: the first one first
    for (int i = len - 1; i > 1; i--) { int j = 1 + rand() % i; char c = t->order[i]; t->order[i] = t->order[j]; t->order[j] = c; }
    if (kind == K_SHUFFLE) {                      // the first letter stays, the rest mixed up
        memcpy(t->shown, t->word, WLEN);
        t->fixed = 1;
        for (int tries = 0; tries < 20 && !strcmp(t->shown, t->word); tries++)
            for (int i = len - 1; i > 1; i--) { int j = 1 + rand() % i; char c = t->shown[i]; t->shown[i] = t->shown[j]; t->shown[j] = c; }
    }
    trip.spawned++;
}

static void tower_build(int type, int k) {        // "mud 2": type and lane
    double c = tower_cost(type);
    if (trip.acorns < c) return;
    for (int s = 0; s < 2; s++)
        if (!trip.tw[k][s].type) {
            trip.tw[k][s].type = type;
            trip.tw[k][s].hp = cfg.wall_secs;
            trip.tw[k][s].next = gclock + cfg.wind_every;
            trip.acorns -= (int)c;
            play(S_CATCH, 1.2);
            return;
        }
}

static void tower_gone(int k, int type) {
    for (int s = 0; s < 2; s++) if (trip.tw[k][s].type == type) { trip.tw[k][s].type = TW_NONE; return; }
}

static void forest_tick(double dt) {
    if (trip.streak && gclock - trip.last_catch > cfg.combo_secs) combo_break();
    int alive = 0;
    for (int i = 0; i < MAXTHINGS; i++) alive += trip.things[i].on;
    // between waves: get ready
    if (trip.prep_until) {
        if (gclock < trip.prep_until) return;
        trip.prep_until = 0;
        trip.wave++;
        trip.dark = cfg.dark_every > 0 && trip.wave % (int)cfg.dark_every == 0;   // now and then: a dark wave
        trip.to_spawn = 3 + 2 * trip.wave;
        trip.spawn_next = gclock;
    }
    if (trip.to_spawn && gclock >= trip.spawn_next) {
        forest_spawn();
        trip.to_spawn--;
        trip.spawn_next = gclock + fmax(1.6, 4 - 0.2 * trip.wave) / trip.pace * frand(0.7, 1.3);
    }
    if (!trip.to_spawn && !alive) {              // the wave is over
        int bonus = trip.wave;
        st.wood += bonus; trip.got += bonus;
        trip.acorns += 2;
        char s[48];
        snprintf(s, sizeof s, "wave %d done! +%d wood +2 acorns", trip.wave, bonus);
        pop(s, W / 2 - 14, H / 2 - 2, LEGEND);
        trip.prep_until = gclock + cfg.wave_prep;
        trip.dark = 0;
        return;
    }
    // wind: every few seconds the front one in the lane is blown back
    for (int k = 0; k < 3; k++)
        for (int s = 0; s < 2; s++) {
            if (trip.tw[k][s].type != TW_WIND || gclock < trip.tw[k][s].next) continue;
            Thing *front = NULL;
            for (int i = 0; i < MAXTHINGS; i++) {
                Thing *t = &trip.things[i];
                if (t->on && t->lane == k && t->x < W - 4 && (!front || t->x < front->x)) front = t;
            }
            if (!front) continue;
            front->x = fmin(front->x + cfg.wind_push, W - 2);
            front->hit_at = gclock;
            trip.tw[k][s].next = gclock + cfg.wind_every;
            trip.tw[k][s].fired_at = gclock;
            play(S_KEY, 0.5);
        }
    // they come
    for (int i = 0; i < MAXTHINGS; i++) {
        Thing *t = &trip.things[i];
        if (!t->on) continue;
        t->x -= t->speed * dt * (has_tower(t->lane, TW_MUD) ? cfg.mud_mult : 1);
        for (int j = 0; j < MAXTHINGS; j++) {    // no overtaking in a lane
            Thing *u = &trip.things[j];
            if (j == i || !u->on || u->lane != t->lane || u->x > t->x) continue;
            double end = u->x + (double)strlen(u->word) + 6;
            if (t->x < end) t->x = end;
        }
        if (has_tower(t->lane, TW_WALL) && t->x <= FENCE_X + 1) {   // the wall holds it; it wears down
            t->x = FENCE_X + 1;
            for (int s = 0; s < 2; s++)
                if (trip.tw[t->lane][s].type == TW_WALL && (trip.tw[t->lane][s].hp -= dt) <= 0) {
                    trip.tw[t->lane][s].type = TW_NONE;
                    pop("the wall broke!", FENCE_X + 2, t->y, -1);
                }
            continue;
        }
        if (t->x <= FENCE_X + 1) {               // it got through
            if (t->kind == K_SHUFFLE && !has_tower(t->lane, TW_TRAP)) {   // a puzzle, not a threat: it just runs off
                t->on = 0;
                if (started(t)) clear_buf();
                char p[48];
                snprintf(p, sizeof p, "it ran off: %s", t->word);
                pop(p, FENCE_X + 2, t->y, -1);
                continue;
            }
            if (has_tower(t->lane, TW_TRAP)) {    // the trap gets it
                tower_gone(t->lane, TW_TRAP);
                if (started(t)) clear_buf();
                t->armor = 0;
                pop("snap! trapped", FENCE_X + 2, t->y, RARE);
                forest_catch(t);
                continue;
            }
            t->on = 0;
            trip.lives--;
            combo_break();
            forest_pace(cfg.pace_loss);
            trip.hit_at = gclock;
            if (blen && !strncmp(t->word, buf, (size_t)blen)) clear_buf();
            play(S_HIT, 1);
            pop("-1 life", FENCE_X + 2, t->y, -1);
            if (trip.lives <= 0) { trip_end(); return; }
        }
    }
}

// ---------------------------------------------------------------- the swamp
//
// A river of four lanes between two banks. Lilies and logs float along, a
// word on each, lanes going opposite ways. Type a pad in the lane next to
// you, close enough to the side, and you hop onto it; it carries you. Reed
// grows on the far bank: type it to take it, then hop back and type "shore"
// to bring it home. A lily sinks now and then (it shakes first), a log
// floats off the edge: in the water you lose what you carry, and a life.

#define SW_LANES 4
enum { P_LILY, P_LOG };
static int sw_row_far(void) { return TRIP_TOP; }                          // the far bank: 3 rows
static int sw_row(int lane) { return TRIP_TOP + 3 + (SW_LANES - 1 - lane) * 3; }   // lane 0: nearest you
static int sw_row_near(void) { return TRIP_TOP + 3 + SW_LANES * 3; }      // your bank
static int pad_w(const Thing *t) { return (int)strlen(t->word) + (t->kind == P_LOG ? 12 : 4); }
static double lily_cycle(void) { return cfg.lily_float + cfg.lily_warn + cfg.lily_under; }
static double lily_t(const Thing *t) { return fmod(gclock - t->born, lily_cycle()); }
static int pad_under(const Thing *t) { return t->kind == P_LILY && lily_t(t) >= cfg.lily_float + cfg.lily_warn; }
static int pad_shaking(const Thing *t) { double k = lily_t(t); return t->kind == P_LILY && k >= cfg.lily_float && k < cfg.lily_float + cfg.lily_warn; }

static int word_on_screen(const char *w) {
    for (int i = 0; i < MAXTHINGS; i++) if (trip.things[i].on && !strcmp(trip.things[i].word, w)) return 1;
    for (int i = 0; i < 5; i++) if (trip.reeds[i].on && !strcmp(trip.reeds[i].word, w)) return 1;
    return !strcmp(w, "shore");
}
static const char *swamp_word(int maxlen) {
    for (int tries = 0; tries < 200; tries++) {
        const char *w = PLANTS[rand() % NPLANTS];
        if ((int)strlen(w) <= maxlen && !word_on_screen(w)) return w;
    }
    return PLANTS[0];
}

// can you hop there from where you are: the next lane, and not too far to the side
static int near_x(double x0, double w) { return trip.fx + 4 > x0 - cfg.frog_reach && trip.fx < x0 + w + cfg.frog_reach; }
static int pad_reachable(const Thing *t) {
    if (!t->on || pad_under(t) || abs(t->lane - trip.fl) != 1) return 0;
    return near_x(t->x, pad_w(t));
}
static int reed_reachable(int i) {
    return trip.reeds[i].on && (trip.fl == SW_LANES - 1 || trip.fl == SW_LANES) && near_x(trip.reeds[i].x, (double)strlen(trip.reeds[i].word) + 4);
}

static Thing *pad_spawn(int lane, double x) {
    Thing *t = NULL;
    for (int i = 0; i < MAXTHINGS && !t; i++) if (!trip.things[i].on) t = &trip.things[i];
    if (!t) return NULL;
    memset(t, 0, sizeof *t);
    t->on = 1;
    t->lane = lane;
    t->kind = frand(0, 1) < cfg.log_chance ? P_LOG : P_LILY;
    snprintf(t->word, WLEN, "%s", swamp_word(6));
    t->born = gclock - frand(0, cfg.lily_float);     // lilies don't all sink together
    t->x = x == -1e9 ? (trip.lane_v[lane] > 0 ? -pad_w(t) : W) : x;
    return t;
}

static void reed_grow(int i) {
    int slot_w = (W - 4) / 5;
    snprintf(trip.reeds[i].word, WLEN, "%s", swamp_word(WLEN - 1));
    trip.reeds[i].rare = roll_rare();
    trip.reeds[i].x = 2 + i * slot_w + frand(0, slot_w - (double)strlen(trip.reeds[i].word) - 5);
    trip.reeds[i].on = 1;
}

static void swamp_start(void) {
    trip.until = gclock + cfg.swamp_secs;
    trip.lives = (int)cfg.lives;
    trip.fl = -1;
    trip.fx = W / 2;
    for (int k = 0; k < SW_LANES; k++) {          // fill the river already
        trip.lane_v[k] = (k % 2 ? 1 : -1) * frand(cfg.swamp_slow, cfg.swamp_fast);
        for (double x = frand(2, 10); x < W - 6;) {
            Thing *t = pad_spawn(k, x);
            if (!t) break;
            x += pad_w(t) + frand(5, 14);
        }
        trip.lane_next[k] = gclock + frand(0.5, 2);
    }
    for (int i = 0; i < 5; i++) reed_grow(i);
}

static void swamp_drown(const char *why) {
    char p[48];
    trip.lives--;
    if (trip.carry) snprintf(p, sizeof p, "%s -%d reed", why, trip.carry);
    else snprintf(p, sizeof p, "%s", why);
    pop(p, trip.fx, sw_row(trip.fl < 0 ? 0 : trip.fl > SW_LANES - 1 ? SW_LANES - 1 : trip.fl), -1);
    trip.carry = 0;
    trip.fl = -1;
    trip.fx = W / 2;
    trip.splash_at = gclock;
    trip.hit_at = gclock;
    clear_buf();
    play(S_HIT, 1);
    if (trip.lives <= 0) trip_end();
}

static void swamp_tick(double dt) {
    for (int k = 0; k < SW_LANES; k++) {          // new pads come in at the edge, with room between
        if (gclock < trip.lane_next[k]) continue;
        double v = trip.lane_v[k], edge = v > 0 ? 1e9 : -1e9;
        for (int i = 0; i < MAXTHINGS; i++) {
            Thing *t = &trip.things[i];
            if (!t->on || t->lane != k) continue;
            if (v > 0) edge = fmin(edge, t->x); else edge = fmax(edge, t->x + pad_w(t));
        }
        if ((v > 0 && edge > 6) || (v < 0 && edge < W - 6)) pad_spawn(k, -1e9);
        trip.lane_next[k] = gclock + frand(1.5, 3.5);
    }
    for (int i = 0; i < MAXTHINGS; i++) {
        Thing *t = &trip.things[i];
        if (!t->on) continue;
        t->x += trip.lane_v[t->lane] * dt;
        if (t->x > W + 2 || t->x + pad_w(t) < -2) { t->on = 0; if (trip.fpad == i && trip.fl == t->lane) trip.fpad = -1; }
    }
    for (int i = 0; i < 5; i++) if (!trip.reeds[i].on && gclock >= trip.reeds[i].back_at) reed_grow(i);
    // you ride your pad: off the edge, or under the water, you're in
    if (trip.fl >= 0 && trip.fl < SW_LANES) {
        Thing *t = trip.fpad >= 0 ? &trip.things[trip.fpad] : NULL;
        if (!t || !t->on) { swamp_drown("splash!"); return; }
        trip.fx = t->x + trip.fo;
        if (pad_under(t)) { swamp_drown("the lily sank!"); return; }
        if (trip.fx < 0 || trip.fx + 4 > W) { swamp_drown("swept away!"); return; }
    }
}

static void swamp_hop(int idx) {                   // onto a pad
    Thing *t = &trip.things[idx];
    trip.chars += (double)strlen(t->word) + 1;
    trip.fl = t->lane;
    trip.fpad = idx;
    double w = pad_w(t);
    trip.fo = fmin(fmax(trip.fx - t->x, 0), w - 4);
    trip.fx = t->x + trip.fo;
    play(S_CATCH, 0.8 + 0.1 * t->lane);
}

static void swamp_take(int i) {                     // reed: hop onto the far bank and take it
    int n = word_loot(trip.reeds[i].word, trip.reeds[i].rare);
    char p[48];
    trip.chars += (double)strlen(trip.reeds[i].word) + 1;
    trip.carry += n;
    snprintf(p, sizeof p, "+%d reed%s%s: take it home", n, trip.reeds[i].rare ? "  " : "", rare_name(trip.reeds[i].rare));
    pop(p, trip.reeds[i].x, sw_row_far() + 3, trip.reeds[i].rare);
    trip.fl = SW_LANES;
    trip.fx = trip.reeds[i].x;
    trip.reeds[i].on = 0;
    trip.reeds[i].back_at = gclock + 4;
    play(S_CATCH, 1.3);
}

static void swamp_home(void) {                      // "shore": onto your bank with what you carry
    trip.chars += 6;
    trip.fl = -1;
    if (trip.carry) {
        char p[40];
        st.reed += trip.carry;
        trip.got += trip.carry;
        snprintf(p, sizeof p, "+%d reed home!", trip.carry);
        pop(p, trip.fx, sw_row_near() - 1, LEGEND);
        trip.carry = 0;
        play(S_CATCH, 1.6);
    }
}

static void trip_tick(double dt) {
    if (!trip.place) return;
    if (trip.finished) {
        if (gclock - trip.finished_at > 4) {
            say("back from the %s with %d %s%s", place_name(trip.place), trip.got, place_loot(trip.place),
                trip.owl_found ? " and an owl!" : "");
            trip.place = PLACE_NONE;
        }
        return;
    }
    if (gclock >= trip.until) { trip_end(); return; }
    if (trip.place == PLACE_MINE) {                 // rocks show up and get covered again
        int alive = 0;
        for (int i = 0; i < MAXTHINGS; i++) {
            Thing *t = &trip.things[i];
            if (t->on && gclock - t->born > t->life) t->on = 0;
            alive += t->on;
        }
        if (gclock >= trip.next && alive < (int)cfg.mine_max)
            for (int i = 0; i < MAXTHINGS; i++)
                if (!trip.things[i].on) {
                    Thing *t = &trip.things[i];
                    snprintf(t->word, WLEN, "%s", trip_word());
                    int cols = (W - 4) / CELL_W, placed = 0;
                    for (int tries = 0; tries < 30 && !placed; tries++) {   // a free cell
                        double x = 3 + (rand() % cols) * CELL_W, y = TRIP_TOP + (rand() % trip_rows()) * CELL_H;
                        if (cell_free(x, y, (int)strlen(t->word))) { t->x = x; t->y = y; placed = 1; }
                    }
                    if (!placed) break;
                    t->on = 1; t->born = gclock;
                    t->rare = roll_rare();
                    t->life = cfg.mine_life * rare_quick(t->rare);
                    trip.next = gclock + cfg.mine_every;
                    break;
                }
    } else if (trip.place == PLACE_FOREST) {
        forest_tick(dt);
    } else {
        swamp_tick(dt);
    }
}

// ---------------------------------------------------------------- typing
//
// At home only commands are typed ("mine", "temple", "hole" ...). In the
// temple, the names of plans and blessings; on trips, the words of the place.

enum { T_CMD, T_TRIP, T_SWAMP, T_PRAY_PLAN, T_PRAY_BLESS, T_PRAY_RECIPE, T_TOWER };
enum { C_TEMPLE, C_MINE, C_FOREST, C_SWAMP, C_PUZZLE, C_CHAIN, C_PIANO, C_ITEM };
typedef int (*TargetFn)(const char *s, int kind, int idx, void *ctx);

static const char *const CMDS[] = {"temple", "mine", "forest", "swamp", "puzzle", "chain", "piano"};

static int buildable(int i) { return items[i].has_plan && items[i].n < items[i].max; }
static int plan_visible(int i) {                 // a perch once you have an owl, a backpack once a golem
    return !items[i].has_plan && (i != PERCH || st.owl) && (i != BACKPACK || items[GOLEM].n);
}
static void plan_prayer(int i, char *out, size_t n) { snprintf(out, n, "%s", items[i].name); }
static double bless_cost(int i) { return ceil(bless[i].cost * pow(bless[i].growth, bless[i].n)); }

static int each_target(TargetFn f, void *ctx) {
    if (trip.place && !trip.finished) {
        if (trip.place == PLACE_SWAMP) {          // pads you can hop to, reed you can reach, your bank
            for (int i = 0; i < MAXTHINGS; i++) if (pad_reachable(&trip.things[i]) && f(trip.things[i].word, T_SWAMP, i, ctx)) return 1;
            for (int i = 0; i < 5; i++) if (reed_reachable(i) && f(trip.reeds[i].word, T_SWAMP, 100 + i, ctx)) return 1;
            if (trip.fl == 0 && f("shore", T_SWAMP, 200, ctx)) return 1;
            return 0;
        }
        for (int i = 0; i < MAXTHINGS; i++) {
            Thing *t = &trip.things[i];
            if (!t->on) continue;
            char w[WLEN];                         // the forest: what the speakers did is done
            snprintf(w, sizeof w, "%.*s", trip.place == PLACE_FOREST ? need(t) : WLEN, t->word);
            if (f(w, T_TRIP, i, ctx)) return 1;
        }
        if (trip.place == PLACE_FOREST)           // towers you can afford, in lanes with room: "mud 2"
            for (int ty = 1; ty < NTOWERS; ty++)
                for (int k = 0; k < 3; k++) {
                    if (trip.acorns < tower_cost(ty) || has_tower(k, ty) || (trip.tw[k][0].type && trip.tw[k][1].type)) continue;
                    char w[16];
                    snprintf(w, sizeof w, "%s %d", TOWER_NAME[ty], k + 1);
                    if (f(w, T_TOWER, ty * 10 + k, ctx)) return 1;
                }
        return 0;
    }
    if (trip.place) return 0;
    char s[64];
    if (in_temple) {
        for (int i = 0; i < NITEMS; i++)
            if (plan_visible(i)) { plan_prayer(i, s, sizeof s); if (f(s, T_PRAY_PLAN, i, ctx)) return 1; }
        for (int i = 0; i < NBLESS; i++)
            if (bless[i].n < bless[i].max && f(bless[i].prayer, T_PRAY_BLESS, i, ctx)) return 1;
        for (int i = 0; i < NRECIPES; i++)
            if (!recipes[i].has && f(recipes[i].name, T_PRAY_RECIPE, i, ctx)) return 1;
        return 0;
    }
    for (int i = 0; i < 6; i++) if (f(CMDS[i], T_CMD, i, ctx)) return 1;
    if (items[PIANO].n && f(CMDS[6], T_CMD, C_PIANO, ctx)) return 1;
    for (int i = 0; i < NITEMS; i++)
        if (buildable(i) && f(items[i].name, T_CMD, C_ITEM + i, ctx)) return 1;
    return 0;
}

static int prefix_fn(const char *s, int kind, int idx, void *ctx) {
    (void)kind; (void)idx;
    return !strncmp(s, (const char *)ctx, strlen((const char *)ctx));
}
static int longer_fn(const char *s, int kind, int idx, void *ctx) {
    (void)kind; (void)idx;
    size_t n = strlen((const char *)ctx);
    return strlen(s) > n && !strncmp(s, (const char *)ctx, n);
}
typedef struct { const char *p; int kind, idx; } Hit;
static int exact_fn(const char *s, int kind, int idx, void *ctx) {
    Hit *h = ctx;
    if (strcmp(s, h->p)) return 0;
    h->kind = kind; h->idx = idx;
    return 1;
}
static int any_prefix(const char *p) { return each_target(prefix_fn, (void *)p); }

static double cost(int i, int res) {             // res: 0 ore, 1 wood, 2 reed
    double base = res == 0 ? items[i].ore : res == 1 ? items[i].wood : items[i].reed;
    return ceil(base * pow(items[i].growth, items[i].n));
}

static void build(int i) {
    Item *it = &items[i];
    double o = cost(i, 0), w = cost(i, 1), r = cost(i, 2);
    if (st.ore < o || st.wood < w || st.reed < r) { say("a %s needs %s ore, %s wood, %s reed", it->name, num(o), num(w), num(r)); return; }
    st.ore -= o; st.wood -= w; st.reed -= r;
    it->n++;
    say("built: %s (%d). %s", it->name, it->n, it->what);
    if (i == HOLE) stalks[holes() - 1].need = frand(cfg.grow_min, cfg.grow_max);
}

static void pray_plan(int i) {
    if (st.clouds < items[i].plan) { say("the plan for a %s costs %s" CLOUD ", you have %s", items[i].name, num(items[i].plan), num(st.clouds)); return; }
    st.clouds -= items[i].plan;
    items[i].has_plan = 1;
    say("the plan for a %s is yours. build it at home: %s", items[i].name, items[i].name);
}

static void pray_bless(int i) {
    double c = bless_cost(i);
    if (st.clouds < c) { say("this blessing costs %s" CLOUD ", you have %s", num(c), num(st.clouds)); return; }
    st.clouds -= c;
    bless[i].n++;
    char what[80];
    snprintf(what, sizeof what, bless[i].what, bless[i].step * bless[i].n * (bless[i].step < 1 ? 100 : 1));
    say("blessed: %s", what);
}

static void pray_recipe(int i) {
    Recipe *r = &recipes[i];
    if (st.clouds < r->plan) { say("the recipe for %s costs %s" CLOUD ", you have %s", r->name, num(r->plan), num(st.clouds)); return; }
    st.clouds -= r->plan;
    r->has = 1;
    say("you can cook %s now: press %d at home, then e at the cauldron", r->name, i + 1);
}

static void clear_buf(void) { blen = 0; buf[0] = '\0'; }

static void loot(const char *w, int rare, double x, double y) {   // a word caught on a trip: ore, wood or reed
    int n = (int)lround(word_loot(w, rare) * loot_bonus);
    trip.chars += (double)strlen(w) + 1;
    play(S_CATCH, 1 + 0.05 * (trip.streak < 10 ? trip.streak : 10));
    if (trip.place == PLACE_FOREST) {             // in a row: more
        n = (int)lround(n * combo_mult());
        trip.streak++;
        if (trip.streak > trip.best_streak) trip.best_streak = trip.streak;
        trip.last_catch = gclock;
    }
    trip.got += n;
    if (trip.place == PLACE_MINE) st.ore += n;
    else if (trip.place == PLACE_FOREST) st.wood += n;
    else st.reed += n;
    char p[40];
    snprintf(p, sizeof p, "+%d %s%s%s", n, place_loot(trip.place), rare ? "  " : "", rare_name(rare));
    pop(p, x, y, rare);
}

static void complete(void) {
    Hit h = {buf, -1, -1};
    if (!each_target(exact_fn, &h)) return;
    switch (h.kind) {
    case T_TOWER: tower_build(h.idx / 10, h.idx % 10); break;
    case T_TRIP: {
        Thing *t = &trip.things[h.idx];
        if (trip.place == PLACE_FOREST) { pace_after_catch(t); forest_catch(t); break; }
        if (t->owl) { st.owl = 1; trip.owl_found = 1; say("you tamed an owl! get a perch for it in the temple"); }
        else loot(t->word, t->rare, t->x, t->y);
        t->on = 0;
        break;
    }
    case T_SWAMP:
        if (h.idx == 200) swamp_home();
        else if (h.idx >= 100) swamp_take(h.idx - 100);
        else swamp_hop(h.idx);
        break;
    case T_PRAY_PLAN: pray_plan(h.idx); break;
    case T_PRAY_BLESS: pray_bless(h.idx); break;
    case T_PRAY_RECIPE: pray_recipe(h.idx); break;
    case T_CMD:
        if (h.idx == C_TEMPLE) in_temple = 1;
        else if (h.idx == C_MINE) trip_start(PLACE_MINE);
        else if (h.idx == C_FOREST) trip_start(PLACE_FOREST);
        else if (h.idx == C_SWAMP) trip_start(PLACE_SWAMP);
        else if (h.idx == C_PUZZLE) pz_open();
        else if (h.idx == C_CHAIN) ch_open();
        else if (h.idx == C_PIANO) { piano.on = 1; piano.next_note = gclock + 0.5; memset(piano.notes, 0, sizeof piano.notes); }
        else build(h.idx - C_ITEM);
        typing = 0;
        break;
    }
    clear_buf();
}

static void key(int ch) {
    if (pz_on()) { pz_key(ch); return; }
    if (ch_on()) { ch_key(ch); return; }
    if (piano.on) {
        if (ch == 27) { piano.on = 0; say("you played %d notes: music for %.0fs", piano.hits, piano.music); piano.hits = piano.misses = 0; }
        else if (ch >= 'a' && ch <= 'z') piano_key(ch);
        return;
    }
    if (trip.place && trip.finished) return;
    if (trip.place && gclock < trip.stun_until) return;   // knocked down: you can't type for a moment
    // at home the keys move you (see the main loop); enter opens the command line
    if (at_home() && !typing) {
        if (ch == '\n' && !cook.on) typing = 1;
        return;
    }
    if (ch == 27) {
        clear_buf();
        if (trip.place) trip_end();
        else if (in_temple) in_temple = 0;
        else typing = 0;
        return;
    }
    if (ch == 127 || ch == 8) { if (blen) buf[--blen] = '\0'; return; }
    if (ch == 23 || ch == 21) { clear_buf(); return; }
    if (ch == '\n' || ch == '\r') { if (blen) complete(); else if (at_home()) typing = 0; return; }
    if (ch == 9) { if (trip.place == PLACE_FOREST && !trip.finished) forest_hint(); return; }
    if (ch < 32 || ch > 126 || blen >= WLEN + 6) return;
    ch = tolower(ch);
    if (ch == ' ' && blen == 0) return;
    buf[blen] = (char)ch;
    buf[blen + 1] = '\0';
    if (!any_prefix(buf)) {
        buf[blen] = '\0';
        st.typos++;
        typo_until = gclock + 0.2;
        if (trip.place) play(S_TYPO, 1);
        if (trip.place == PLACE_FOREST) combo_break();
        return;
    }
    blen++;
    if (trip.place) play(S_KEY, 1 + 0.07 * (blen < 12 ? blen : 12));
    if (trip.place == PLACE_FOREST)               // every letter: what you aim at slows down
        for (int i = 0; i < MAXTHINGS; i++) {
            Thing *t = &trip.things[i];
            if (t->on && !strncmp(t->word, buf, (size_t)blen)) { t->speed *= cfg.letter_slow; t->hit_at = gclock; }
        }
    if (!each_target(longer_fn, buf)) complete();
}

// ---------------------------------------------------------------- drawing

enum { C_CLOUD = 1, C_CORN, C_SUN, C_TYPED, C_GOLEM, C_BAT, C_DANGER, C_DIM, C_TYPO, C_ROCK, C_GREEN, C_WATER, C_OWL,
       B_HERO, B_CORN, B_STALK, B_BAT, B_GOLEM, B_POT, B_SOUP, B_OWL, B_BEAST, B_ROCK, B_PLANT, B_SUNK, B_BEAST_BAD, B_HIT, B_LOG, B_BANK, B_WATER, B_DARK };
#define DIM (COLOR_PAIR(C_DIM) | A_DIM)

static void cell(int y, int x, int ch, attr_t a) {
    if (y < 0 || y >= H || x < 0 || x >= W || y >= MAXROWS || x >= MAXCOLS) return;
    Cell *g = &grid[y][x];
    if (draw_dx != 0 && g->dx == 0) { g->under_ch = g->ch; g->under = g->a; }   // a moving thing over the water: keep the water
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
static void hline_u(int y, int x, int n, const char *ch, attr_t a) { for (int i = 0; i < n; i++) putu(y, x + i, ch, a); }

// A box filled with colour (a stand-in for a picture), with an optional
// label in its top row.
static void fill_box(int y, int x, int w, int h, int pair, const char *label) {
    attr_t a = COLOR_PAIR(pair);
    for (int r = 0; r < h; r++)
        for (int c = 0; c < w; c++) cell(y + r, x + c, ' ', a);
    if (label) {
        int lx = x + (w - (int)strlen(label)) / 2;
        put(y, lx < x ? x : lx, label, a | A_BOLD);
    }
}

// a word with what you typed so far highlighted
static void word_at(int y, int x, const char *w, attr_t base) {
    int mine = blen && !strncmp(w, buf, (size_t)blen) ? blen : 0;
    for (int i = 0; w[i]; i++) {
        char c[2] = {w[i], 0};
        put(y, x + i, c, i < mine ? COLOR_PAIR(C_TYPED) | A_BOLD | A_UNDERLINE : base);
    }
}

static void top_line(void) {
    char s[200];
    putu(0, 1, CLOUD, COLOR_PAIR(C_CLOUD) | A_BOLD);
    snprintf(s, sizeof s, " %s / %s", num(st.clouds), num(cfg.goal));
    put(0, 2, s, COLOR_PAIR(C_CLOUD) | A_BOLD);
    int x = 4 + (int)strlen(s);
    snprintf(s, sizeof s, "ore %s  wood %s  reed %s", num(st.ore), num(st.wood), num(st.reed));
    put(0, x, s, A_BOLD);
    x += (int)strlen(s) + 3;
    snprintf(s, sizeof s, "corn %d/%d", st.carried, capacity());
    put(0, x, s, COLOR_PAIR(C_CORN) | A_BOLD);
    x += (int)strlen(s) + 3;
    int left = (int)phase_left();
    snprintf(s, sizeof s, "%s %d:%02d", is_night() ? "night" : "day", left / 60, left % 60);
    putu(0, x, is_night() ? "☾" : "☀", COLOR_PAIR(is_night() ? C_WATER : C_SUN) | A_BOLD);
    put(0, x + 2, s, is_night() ? COLOR_PAIR(C_WATER) | A_BOLD : COLOR_PAIR(C_SUN) | A_BOLD);
    x += (int)strlen(s) + 5;
    if (piano.music > 0) { snprintf(s, sizeof s, "x%.0f music %.0fs", boost(), piano.music); putu(0, x, "♪", COLOR_PAIR(C_GOLEM) | A_BOLD); put(0, x + 2, s, COLOR_PAIR(C_GOLEM) | A_BOLD); }
}

static void input_line(const char *hint) {
    int iy = H - 1;
    put(iy, 1, ">", A_BOLD);
    put(iy, 3, buf, gclock < typo_until ? COLOR_PAIR(C_TYPO) | A_BOLD | A_REVERSE : COLOR_PAIR(C_TYPED) | A_BOLD);
    if (gclock < msg_until) hint = msg;
    int hx = W - (int)strlen(hint) - 1;
    if (hx < 3 + blen + 3) hx = 3 + blen + 3;
    putu(iy, hx, hint, DIM);
    if (typing || !at_home()) { cursor_y = iy; cursor_x = 3 + blen; }
}

static void draw_mountain(void) {
    int g = ground(), night = is_night();
    // the ceiling: three rows of rock, a hole over each stalk
    for (int y = 1; y <= 3; y++) hline_u(y, 0, W, "▓", COLOR_PAIR(C_ROCK) | (night ? A_DIM : 0));
    for (int s = 0; s < holes(); s++) {
        int x = stalk_x(s) + STALK_W / 2;
        for (int y = 1; y <= 3; y++) put(y, x - 2, "     ", 0);
        putu(2, x, night ? "☾" : "☀", night ? COLOR_PAIR(C_WATER) | A_BOLD : COLOR_PAIR(C_SUN) | A_BOLD);
    }
    // stalks: a green stem, the cob grows on it (a yellow box getting wider)
    for (int s = 0; s < holes(); s++) {
        int x = stalk_x(s);
        double k = stalks[s].need > 0 ? stalks[s].grown / stalks[s].need : 0;
        fill_box(g - 7, x + 3, 1, 7, B_STALK, NULL);
        int w = (int)ceil(k * 5);
        if (w > 0) fill_box(g - 6, x + 1, w > 5 ? 5 : w, 2, B_CORN, NULL);
    }
    // what you cook: 1 2 3 choose
    for (int i = 0; i < NRECIPES; i++) {
        char s[40];
        snprintf(s, sizeof s, "%c %d %s", i == st.recipe ? '>' : ' ', i + 1, recipes[i].has ? recipes[i].name : "?");
        put(g - 10 + i, CAULDRON_X + 1, s, i == st.recipe ? COLOR_PAIR(C_CORN) | A_BOLD : DIM);
    }
    // the cauldron: red on top while it cooks
    int busy = cook.on;
    for (int i = 0; i < items[GOLEM].n; i++) busy |= golems[i].state == W_COOK;
    fill_box(g - 6, CAULDRON_X + 1, CAULDRON_W - 2, 6, B_POT, "cauldron");
    if (busy) fill_box(g - 6, CAULDRON_X + 1, CAULDRON_W - 2, 1, B_SOUP, "cooking");
    // the owl on its perch: awake at night, asleep in the day
    if (items[PERCH].n) {
        int x = owl_x();
        put(8, x, "=======", COLOR_PAIR(C_ROCK) | A_BOLD);
        if (st.owl) fill_box(5, x + 1, 5, 3, B_OWL, night ? "owl" : "zzz");
    }
    // the rack: posts and shelves, cobs on them
    for (int y = g - shelf_h(nshelves() - 1); y < g; y++) { putu(y, RACK_X - 1, "▐", COLOR_PAIR(C_ROCK)); putu(y, RACK_X + rack_w(), "▌", COLOR_PAIR(C_ROCK)); }
    for (int k = 0; k < nshelves(); k++) hline_u(g - shelf_h(k), RACK_X, rack_w(), "▀", COLOR_PAIR(C_ROCK) | A_BOLD);
    for (int i = 0; i < MAXCOBS; i++) {
        Cob *c = &cobs[i];
        if (!c->on) continue;
        int x = slot_x(c->slot), y = cob_row(c);
        double k = (gclock - c->flew_at) / cfg.fly_secs;
        if (k < 1) {                               // flying from its stalk
            double x0 = stalk_x(c->from) + 1, y0 = g - 6;
            fill_box((int)lround(y0 + (y - y0) * k - 4 * sin(k * 3.14159)), (int)lround(x0 + (x - x0) * k), COB_W, 1, B_CORN, NULL);
            continue;
        }
        int hunted = 0;
        for (int b = 0; b < MAXBATS; b++) if (bats[b].on && !bats[b].leaving && bats[b].cob == c->id) hunted = 1;
        fill_box(y, x, COB_W, 1, hunted ? B_BAT : B_CORN, NULL);
    }
    // the floor; golems, then you
    hline_u(g, 0, W, "▀", COLOR_PAIR(C_ROCK));
    for (int i = 0; i < items[GOLEM].n; i++) {
        Worker *gm = &golems[i];
        int x = (int)lround(gm->x ? gm->x : home_x(i));
        fill_box(g - 3, x, 5, 3, B_GOLEM, gm->state == W_COOK ? "cook" : "golem");
        if (gm->load) { char s[8]; snprintf(s, sizeof s, "%d", gm->load); fill_box(g - 4, x + 2, 1, 1, B_CORN, s); }
    }
    {
        int x = (int)lround(hero.x), y = g - (int)lround(hero.h) - HERO_H;
        fill_box(y, x, HERO_W, HERO_H, B_HERO, "you");
        if (st.carried) {
            char s[16];
            snprintf(s, sizeof s, "%d/%d", st.carried, capacity());
            fill_box(y - 1, x, (int)strlen(s), 1, st.carried >= capacity() ? B_SOUP : B_CORN, s);
        }
        if (near_cauldron() && st.carried && !cook.on) put(g - 7, CAULDRON_X + 3, "e: cook", COLOR_PAIR(C_TYPED) | A_BOLD);
    }
    // bats: red squares
    for (int b = 0; b < MAXBATS; b++)
        if (bats[b].on) fill_box((int)lround(bats[b].y), (int)lround(bats[b].x), 4, 2, B_BAT, "bat");
    // cooking: the field, over the stalks
    if (cook.on) {
        char s[100];
        int fw = (int)cfg.field_w, fh = (int)cfg.field_h, x = W - fw - 3, y = 5;
        double hw = zone_hw(), hh = zone_hh();
        snprintf(s, sizeof s, "%s: %d cobs   %s   %.0fs", recipes[cook.recipe].name, cook.load, on_bar() ? "a / d" : "wasd", cook.left > 0 ? cook.left : 0);
        putu(y, x, s, A_BOLD);
        if (on_bar()) {
            for (int r = 0; r < 2; r++)
                for (int i = 0; i < fw; i++) {
                    int in = fabs(i + 0.5 - cook.zx) <= hw;
                    putu(y + 2 + r, x + i, in ? "█" : "░", in ? COLOR_PAIR(C_DANGER) | A_BOLD : DIM);
                }
            int pin = fabs(cook.px - cook.zx) <= hw;
            putu(y + 4, x + (int)lround(cook.px - 0.5), "▲", pin ? COLOR_PAIR(C_TYPED) | A_BOLD : COLOR_PAIR(C_CORN) | A_BOLD);
            double q = cook.total > 0 ? cook.in / cook.total : 0;
            snprintf(s, sizeof s, "in the red %.0f%%", q * 100);
            put(y + 5, x, s, DIM);
        } else {
        int cx = (int)floor(cook.px - 1), cy = (int)cook.py;
        int pin = fabs(cook.px - cook.zx) <= hw && fabs(cook.py - cook.zy) <= hh;
        for (int r = 0; r < fh; r++)
            for (int i = 0; i < fw; i++) {
                if ((i == cx || i == cx + 1) && r == cy) { putu(y + 1 + r, x + i, "█", pin ? COLOR_PAIR(C_TYPED) | A_BOLD : COLOR_PAIR(C_CORN) | A_BOLD); continue; }
                int in = fabs(i + 0.5 - cook.zx) <= hw && fabs(r + 0.5 - cook.zy) <= hh;
                putu(y + 1 + r, x + i, in ? "█" : "░", in ? COLOR_PAIR(C_DANGER) | A_BOLD : DIM);
            }
        double q = cook.total > 0 ? cook.in / cook.total : 0;
        snprintf(s, sizeof s, "in the red %.0f%%", q * 100);
        put(y + 1 + fh, x, s, DIM);
        }
    } else if (gclock - cook.done_at < 1.5 && cook.result > 0) {
        char s[32];
        snprintf(s, sizeof s, "+%s" CLOUD, num(cook.result));
        putu(g - 8 - (int)((gclock - cook.done_at) * 2), CAULDRON_X + 5, s, COLOR_PAIR(C_CLOUD) | A_BOLD);
    }
}

// things to build (you have their plans), then places to go
static void shop_lines(void) {
    int g = ground(), x = 1;
    for (int i = 0; i < NITEMS; i++) {
        if (!buildable(i)) continue;
        char s[32], tail[60] = "";
        snprintf(s, sizeof s, "%s", items[i].name);
        const char *names[3] = {"ore", "wood", "reed"};
        for (int r = 0; r < 3; r++)
            if (cost(i, r) > 0) { char p[20]; snprintf(p, sizeof p, " %s %s", num(cost(i, r)), names[r]); strncat(tail, p, sizeof tail - strlen(tail) - 1); }
        int len = (int)strlen(s) + (int)strlen(tail) + 3;
        if (x + len > W) break;
        int can = st.ore >= cost(i, 0) && st.wood >= cost(i, 1) && st.reed >= cost(i, 2);
        word_at(g + 1, x, s, can ? A_BOLD : DIM);
        put(g + 1, x + (int)strlen(s), tail, can ? COLOR_PAIR(C_CLOUD) | A_BOLD : DIM);
        x += len;
    }
    x = 1;
    for (int i = 0; i < 7; i++) {
        if (i == 6 && !items[PIANO].n) break;
        word_at(g + 2, x, CMDS[i], i == 0 ? COLOR_PAIR(C_OWL) | A_BOLD : DIM);
        x += (int)strlen(CMDS[i]) + 3;
    }
}

// the temple: type the name of a plan or a blessing
static void draw_temple(void) {
    int y = 3;
    put(y, 4, "the temple. type a name to pray for it.  esc: go home", DIM);
    static const char *const ART[] = {"      /\\      ", "     /  \\     ", "    /____\\    ", "    |    |    ", "    | [] |    "};
    for (int r = 0; r < 5; r++) put(y + r, W - 20, ART[r], COLOR_PAIR(C_OWL) | A_BOLD);
    y += 2;
    put(y++, 4, "plans (built at home from ore, wood and reed):", A_BOLD);
    char s[160], p[64];
    for (int i = 0; i < NITEMS; i++) {
        if (items[i].has_plan) continue;
        if (!plan_visible(i)) continue;
        plan_prayer(i, p, sizeof p);
        int can = st.clouds >= items[i].plan;
        word_at(y, 6, p, can ? A_BOLD : DIM);
        snprintf(s, sizeof s, "%s" CLOUD, num(items[i].plan));
        putu(y, 18, s, can ? COLOR_PAIR(C_CLOUD) | A_BOLD : DIM);
        put(y++, 28, items[i].what, DIM);
    }
    y++;
    put(y++, 4, "blessings (at once):", A_BOLD);
    for (int i = 0; i < NBLESS; i++) {
        char what[80];
        if (bless[i].n >= bless[i].max) {
            snprintf(what, sizeof what, bless[i].what, bless[i].step * bless[i].n * (bless[i].step < 1 ? 100 : 1));
            snprintf(s, sizeof s, "%s: %s (all of it)", bless[i].prayer, what);
            put(y++, 6, s, DIM);
            continue;
        }
        int can = st.clouds >= bless_cost(i);
        word_at(y, 6, bless[i].prayer, can ? A_BOLD : DIM);
        snprintf(s, sizeof s, "%s" CLOUD, num(bless_cost(i)));
        putu(y, 18, s, can ? COLOR_PAIR(C_CLOUD) | A_BOLD : DIM);
        snprintf(what, sizeof what, bless[i].what, bless[i].step * (bless[i].n + 1) * (bless[i].step < 1 ? 100 : 1));
        snprintf(s, sizeof s, "%s  (%d/%d)", what, bless[i].n, bless[i].max);
        put(y++, 28, s, DIM);
    }
    int any = 0;
    for (int i = 0; i < NRECIPES; i++) any |= !recipes[i].has;
    if (!any) return;
    y++;
    put(y++, 4, "recipes (cook them at the cauldron):", A_BOLD);
    for (int i = 0; i < NRECIPES; i++) {
        if (recipes[i].has) continue;
        int can = st.clouds >= recipes[i].plan;
        word_at(y, 6, recipes[i].name, can ? A_BOLD : DIM);
        snprintf(s, sizeof s, "%s" CLOUD, num(recipes[i].plan));
        putu(y, 18, s, can ? COLOR_PAIR(C_CLOUD) | A_BOLD : DIM);
        put(y++, 28, recipes[i].what, DIM);
    }
}

static void draw_piano(void) {
    int y = H / 2, hit_x = 8;
    put(y - 4, 4, "the piano: press the note as it reaches the bar.  esc: stop", DIM);
    for (int x = 2; x < W - 2; x++) { put(y - 1, x, "-", DIM); put(y + 1, x, "-", DIM); }
    put(y - 1, hit_x - 1, "|||", COLOR_PAIR(C_GOLEM) | A_BOLD);
    put(y + 1, hit_x - 1, "|||", COLOR_PAIR(C_GOLEM) | A_BOLD);
    for (int i = 0; i < 16; i++)
        if (piano.notes[i].on) { char c[2] = {piano.notes[i].ch, 0}; put(y, (int)lround(piano.notes[i].x), c, A_BOLD | COLOR_PAIR(C_CORN)); }
    char s[80];
    snprintf(s, sizeof s, "hits %d  misses %d  music %.0fs (everything x%.0f while it lasts)", piano.hits, piano.misses, piano.music, 1 + cfg.piano_boost);
    put(y + 3, 4, s, A_BOLD);
}

// a thing on a trip: its word on top (what you type), a box under it;
// a rare one: its word in its colour, stars in the box
static int rare_pair(int r) { return r == LEGEND ? B_CORN : r == EPIC ? B_GOLEM : B_SUNK; }
static attr_t rare_attr(int r) {
    return r == LEGEND ? COLOR_PAIR(C_SUN) | A_BOLD : r == EPIC ? COLOR_PAIR(C_GOLEM) | A_BOLD : COLOR_PAIR(C_WATER) | A_BOLD;
}
static void thing_at(int y, int x, const char *word, int pair, attr_t word_attr, int rare) {
    if (rare && !(word_attr & A_DIM)) word_attr = rare_attr(rare);
    word_at(y, x + 1, word, word_attr);
    int w = (int)strlen(word) + 2;
    fill_box(y + 1, x, w, 2, pair, NULL);
    if (rare) {
        attr_t a = COLOR_PAIR(pair) | A_BOLD;
        int n = rare == LEGEND ? 3 : rare == EPIC ? 2 : 1;
        putu(y + 1, x + (w - n) / 2, rare_stars(rare), a);
    }
}

static void draw_trip(void) {
    char s[120];
    double left = trip.until - gclock;
    if (trip.place == PLACE_FOREST) {
        snprintf(s, sizeof s, "the forest   wave %d   wood: %d   %.0f wpm   pace x%.1f   esc: go home", trip.wave, trip.got, trip_wpm(), trip.pace);
        put(1, 2, s, A_BOLD);
        for (int i = 0; i < (int)cfg.lives; i++) putu(1, (int)strlen(s) + 4 + 2 * i, "♥", i < trip.lives ? COLOR_PAIR(C_DANGER) | A_BOLD : DIM);
    } else if (trip.place == PLACE_SWAMP) {
        snprintf(s, sizeof s, "the swamp   reed home: %d   carrying: %d   %.0fs   %.0f wpm   esc: go home", trip.got, trip.carry, left > 0 ? left : 0, trip_wpm());
        put(1, 2, s, A_BOLD);
        for (int i = 0; i < (int)cfg.lives; i++) putu(1, (int)strlen(s) + 4 + 2 * i, "♥", i < trip.lives ? COLOR_PAIR(C_DANGER) | A_BOLD : DIM);
    } else {
        snprintf(s, sizeof s, "the %s   %s: %d   %.0fs   %.0f wpm   esc: go home", place_name(trip.place), place_loot(trip.place), trip.got, left > 0 ? left : 0, trip_wpm());
        put(1, 2, s, A_BOLD);
    }
    if (trip.place == PLACE_MINE) {                   // rocks: grey boxes, they fade before they go
        for (int i = 0; i < MAXTHINGS; i++) {
            Thing *t = &trip.things[i];
            if (!t->on) continue;
            int fading = gclock - t->born > t->life - 1;
            thing_at((int)t->y, (int)t->x, t->word, B_ROCK, fading ? DIM : A_BOLD, t->rare);
        }
    } else if (trip.place == PLACE_FOREST) {          // three lanes, your towers at the start of each
        int hurt = gclock - trip.hit_at < 0.6, dx0 = trip.dark ? dark_x() : W;
        for (int k = 0; k < 3; k++) {
            int y = lane_y(k);
            for (int r = 0; r < 3; r++)                  // the dark on the far side
                for (int x = dx0; x < W; x++) cell(y + r, x, ' ', COLOR_PAIR(B_DARK));
            hline_u(y + 3, FENCE_X, W - FENCE_X - 1, "─", DIM);
            char num[2] = {(char)('1' + k), 0};
            put(y + 1, 0, num, A_BOLD);
            // two places for towers
            for (int sl = 0; sl < 2; sl++) {
                int x = 1 + sl * (TOWER_W + 1), ty = trip.tw[k][sl].type;
                if (!ty) { put(y + 1, x + 2, ".....", DIM); continue; }
                int pair = ty == TW_WALL ? B_ROCK : ty == TW_TRAP ? B_BEAST_BAD : ty == TW_MUD ? B_LOG : B_SUNK;
                fill_box(y, x, TOWER_W, 3, pair, TOWER_NAME[ty]);
                double q = ty == TW_WALL ? trip.tw[k][sl].hp / cfg.wall_secs          // what is left of the wall
                         : ty == TW_WIND ? 1 - (trip.tw[k][sl].next - gclock) / cfg.wind_every : -1;   // how soon it blows
                if (q >= 0) {
                    int n = (int)lround((TOWER_W - 2) * fmax(0, fmin(1, q)));
                    for (int c = 0; c < TOWER_W - 2; c++) putu(y + 2, x + 1 + c, c < n ? "■" : "·", COLOR_PAIR(pair) | A_BOLD);
                }
                if (ty == TW_WIND && gclock - trip.tw[k][sl].fired_at < 0.3)
                    for (int c = FENCE_X + 2; c < W - 2; c += 3) putu(y + 2, c, "≈", COLOR_PAIR(C_WATER) | A_BOLD);
                if (ty == TW_MUD) for (int c = FENCE_X + 2; c < dx0; c += 4) put(y + 2, c, ".", COLOR_PAIR(C_ROCK) | A_BOLD);
            }
            int wall = has_tower(k, TW_WALL);
            for (int r = 0; r < 3; r++)
                putu(y + r, FENCE_X, wall ? "█" : "┊", hurt ? COLOR_PAIR(C_DANGER) | A_BOLD : wall ? COLOR_PAIR(C_ROCK) | A_BOLD : DIM);
        }
        // an animal: a box 3 rows high, its word inside on the middle row. Typed
        // letters green; out of the dark its letters show one by one (·). It moves smoothly.
        for (int i = 0; i < MAXTHINGS; i++) {
            Thing *t = &trip.things[i];
            if (!t->on) continue;
            int x = (int)floor(t->x), y = (int)t->y, n = (int)strlen(t->word);
            draw_dx = (float)(t->x - x);
            int pair = t->kind == K_ARMOR && t->armor ? B_ROCK : t->kind == K_FAST ? B_BAT : t->kind == K_SHUFFLE ? B_OWL : B_BEAST;
            fill_box(y, x, n + 4, 3, pair, NULL);
            if (!t->rare && t->kind == K_SHUFFLE) put(y, x + 1, "mixed up", COLOR_PAIR(pair) | A_DIM);
            if (t->rare) {
                char lab[64];                     // stars, and the name if it fits
                int ns = t->rare == LEGEND ? 3 : t->rare == EPIC ? 2 : 1;
                if (ns + 1 + (int)strlen(rare_name(t->rare)) <= n + 2) snprintf(lab, sizeof lab, "%s %s", rare_stars(t->rare), rare_name(t->rare));
                else snprintf(lab, sizeof lab, "%s", rare_stars(t->rare));
                fill_box(y, x, n + 4, 1, rare_pair(t->rare), NULL);
                putu(y, x + 1, lab, COLOR_PAIR(rare_pair(t->rare)) | A_BOLD);
            }
            if (t->kind == K_ARMOR && t->armor) { put(y + 1, x, "[", COLOR_PAIR(pair) | A_BOLD); put(y + 1, x + n + 3, "]", COLOR_PAIR(pair) | A_BOLD); }
            int got = started(t) ? blen : 0;
            char show[WLEN * 2];                  // what the box says: the word, or mixed up
            memcpy(show, t->word, WLEN);          // same size: plain copies
            show[WLEN - 1] = '\0';
            if (t->kind == K_SHUFFLE) {           // what you typed in place, then the letters left, as shown
                char rest[WLEN];
                memcpy(rest, t->shown, WLEN);
                rest[WLEN - 1] = '\0';
                for (int c = 0; c < got; c++) { char *q = strchr(rest, t->word[c]); if (q) memmove(q, q + 1, strlen(q)); }
                snprintf(show, sizeof show, "%.*s%s", got, t->word, rest);
            }
            for (int c = 0; c < n; c++) {
                int seen = c < got || letter_shows(t, c);
                char ch[2] = {c < got ? t->word[c] : seen ? show[c] : '.', 0};
                attr_t a = c < got ? COLOR_PAIR(B_HIT) | A_BOLD
                         : t->kind == K_SHUFFLE && c < t->fixed ? COLOR_PAIR(pair) | A_BOLD | A_UNDERLINE
                         : seen ? COLOR_PAIR(pair) | A_BOLD : COLOR_PAIR(pair) | A_DIM;
                put(y + 1, x + 2 + c, ch, a);
            }
            if (t->kind == K_FAST) put(y + 1, x + n + 4, "<<", COLOR_PAIR(C_BAT) | A_BOLD);
            draw_dx = 0;
        }
        // the towers you can put in: name + lane
        {
            int y = lane_y(2) + 4, x = 2;
            char p[48];
            snprintf(p, sizeof p, "acorns %d   towers:", trip.acorns);
            put(y, x, p, COLOR_PAIR(C_CORN) | A_BOLD);
            x += (int)strlen(p) + 2;
            static const char *const what[NTOWERS] = {"", "holds them", "catches one", "slows the lane", "blows one back"};
            for (int ty = 1; ty < NTOWERS; ty++) {
                int can = trip.acorns >= tower_cost(ty);
                snprintf(p, sizeof p, "%s %.0f", TOWER_NAME[ty], tower_cost(ty));
                put(y, x, p, can ? A_BOLD : DIM);
                put(y + 1, x, what[ty], DIM);
                x += 16;
            }
            put(y + 2, 2, "type a tower and a lane: mud 2", DIM);
        }
        if (trip.prep_until && !trip.finished) {
            char p[128];
            int next = trip.wave + 1, dark = cfg.dark_every > 0 && next % (int)cfg.dark_every == 0;
            snprintf(p, sizeof p, "wave %d in %.0f s: %s", next, ceil(trip.prep_until - gclock), dark ? "a dark wave! words come out of the dark letter by letter" : "put in towers");
            put(TRIP_TOP, W / 2 - (int)strlen(p) / 2, p, COLOR_PAIR(C_SUN) | A_BOLD);
        }
        // the combo: x loot, and how long it lasts
        if (trip.streak) {
            char c[48];
            double k = 1 - (gclock - trip.last_catch) / cfg.combo_secs;
            snprintf(c, sizeof c, "x%.2f  %d in a row", combo_mult(), trip.streak);
            put(1, W - 34, c, COLOR_PAIR(C_CORN) | A_BOLD);
            int n = (int)lround(12 * (k > 0 ? k : 0));
            for (int i = 0; i < 12; i++) putu(2, W - 34 + i, i < n ? "█" : "░", i < n ? COLOR_PAIR(C_CORN) : DIM);
        }
    } else {                                          // the river: banks, lanes of water, pads, you
        int far = sw_row_far(), near = sw_row_near();
        fill_box(far, 0, W, 3, B_BANK, NULL);
        fill_box(near, 0, W, 3, B_BANK, NULL);
        for (int k = 0; k < SW_LANES; k++)
            for (int r = 0; r < 3; r++)
                for (int x = 0; x < W; x++) {         // water, a ripple here and there drifting with the lane
                    int d = x - (int)(gclock * trip.lane_v[k]);
                    cell(sw_row(k) + r, x, ((d % 13 + 13) % 13 == (r * 5) % 13) ? '~' : ' ', COLOR_PAIR(B_WATER));
                }
        // reed on the far bank
        for (int i = 0; i < 5; i++) {
            if (!trip.reeds[i].on) continue;
            const char *w = trip.reeds[i].word;
            int n = (int)strlen(w), x = (int)trip.reeds[i].x, can = reed_reachable(i);
            int mine = can && blen && !strncmp(w, buf, (size_t)blen) ? blen : 0;
            fill_box(far, x, n + 4, 3, B_PLANT, NULL);
            if (trip.reeds[i].rare) { fill_box(far, x, n + 4, 1, rare_pair(trip.reeds[i].rare), NULL); putu(far, x + 1, rare_stars(trip.reeds[i].rare), COLOR_PAIR(rare_pair(trip.reeds[i].rare)) | A_BOLD); }
            for (int c = 0; c < n; c++) { char ch[2] = {w[c], 0}; put(far + 1, x + 2 + c, ch, c < mine ? COLOR_PAIR(B_HIT) | A_BOLD : can ? COLOR_PAIR(B_PLANT) | A_BOLD : COLOR_PAIR(B_PLANT) | A_DIM); }
            put(far + 2, x + 1, "reed", COLOR_PAIR(B_PLANT) | A_DIM);
        }
        // the pads: what you can hop to is bright, the rest dim; a lily shakes, then sinks
        for (int i = 0; i < MAXTHINGS; i++) {
            Thing *t = &trip.things[i];
            if (!t->on) continue;
            int x = (int)floor(t->x), y = sw_row(t->lane), n = (int)strlen(t->word), w = pad_w(t);
            draw_dx = (float)(t->x - x);
            if (pad_under(t)) { put(y + 1, x + 1, "~ ~ ~", COLOR_PAIR(C_WATER) | A_BOLD); draw_dx = 0; continue; }
            int shake = pad_shaking(t) && ((int)(gclock * 8) & 1);
            int pair = t->kind == P_LOG ? B_LOG : shake ? B_SUNK : B_PLANT;
            fill_box(y, x, w, 3, pair, NULL);
            int can = pad_reachable(t), mine = can && blen && !strncmp(t->word, buf, (size_t)blen) ? blen : 0;
            int wx = x + (w - n) / 2;
            for (int c = 0; c < n; c++) {
                char ch[2] = {t->word[c], 0};
                put(y + 1, wx + c, ch, c < mine ? COLOR_PAIR(B_HIT) | A_BOLD : can ? COLOR_PAIR(pair) | A_BOLD : COLOR_PAIR(pair) | A_DIM);
            }
            if (pad_shaking(t)) put(y + 2, x + 1, "!", COLOR_PAIR(pair) | A_BOLD);
            draw_dx = 0;
        }
        // your bank: "shore" when you can hop back
        {
            int can = trip.fl == 0, mine = can && blen && !strncmp("shore", buf, (size_t)blen) ? blen : 0;
            int x = (int)trip.fx - 1;
            if (can)
                for (int c = 0; c < 5; c++) { char ch[2] = {"shore"[c], 0}; put(near + 1, x + c, ch, c < mine ? COLOR_PAIR(B_HIT) | A_BOLD : COLOR_PAIR(B_BANK) | A_BOLD); }
        }
        // you: a green box on top of where you stand
        if (!trip.finished) {
            int y = trip.fl < 0 ? near : trip.fl >= SW_LANES ? far : sw_row(trip.fl);
            int x = (int)floor(trip.fx);
            draw_dx = (float)(trip.fx - x);
            fill_box(y, x, 4, 1, gclock - trip.splash_at < 0.8 ? B_BEAST_BAD : B_HERO, "you");
            if (trip.carry) { char c[16]; snprintf(c, sizeof c, "%d", trip.carry); fill_box(y, x + 4, (int)strlen(c), 1, B_CORN, c); }
            draw_dx = 0;
        }
        if (trip.fl == SW_LANES && !trip.finished) put(near + 3, 2, "now hop back over the river and type shore", COLOR_PAIR(C_CORN) | A_BOLD);
        else if (trip.fl == -1 && !trip.carry && !trip.finished) put(near + 3, 2, "hop over the river to the reed: type a bright pad next to you", DIM);
    }
    for (int i = 0; i < 8; i++) {                    // what you just got, floating up
        double k = gclock - trip.pops[i].at;
        if (!trip.pops[i].s[0] || k > 1.2) continue;
        int r = trip.pops[i].rare;
        putu((int)lround(trip.pops[i].y - k * 2), (int)trip.pops[i].x, trip.pops[i].s,
             r < 0 ? COLOR_PAIR(C_DANGER) | A_BOLD : r ? rare_attr(r) : COLOR_PAIR(C_TYPED) | A_BOLD);
    }
    if (trip.finished) {
        snprintf(s, sizeof s, "going home with %d %s%s", trip.got, place_loot(trip.place), trip.owl_found ? " and an owl" : "");
        put(H / 2, W / 2 - (int)strlen(s) / 2, s, COLOR_PAIR(C_TYPED) | A_BOLD | A_REVERSE);
        snprintf(s, sizeof s, "%.0f words a minute%s (best %.0f)", trip_wpm(), trip.record & 1 ? "  new record!" : "", st.best_wpm[trip.place]);
        put(H / 2 + 2, W / 2 - (int)strlen(s) / 2, s, trip.record & 1 ? COLOR_PAIR(C_SUN) | A_BOLD : A_BOLD);
        if (trip.place == PLACE_FOREST) {
            snprintf(s, sizeof s, "you held %d waves%s (best %d)   best run %d in a row", waves_held(),
                     trip.record & 2 ? "  new record!" : "", st.best_wave, trip.best_streak);
            put(H / 2 + 3, W / 2 - (int)strlen(s) / 2, s, DIM);
            snprintf(s, sizeof s, "animals you know: %d of %d", known_count(), NANIMALS);
            put(H / 2 + 4, W / 2 - (int)strlen(s) / 2, s, DIM);
        }
    }
}

#include "puzzle.c"
#include "chain.c"

static void draw(void) {
    memset(grid, 0, sizeof grid);
    cursor_x = cursor_y = -1;
    if (W < 90 || H < 27) { put(0, 0, "make the window bigger, please", A_BOLD); return; }
    top_line();
    const char *hint = typing ? "type a command  ·  enter / esc: back to walking"
                              : "a d: walk  ·  space: jump  ·  s: down  ·  1 2 3: recipe  ·  e: cook  ·  enter: a command";
    if (pz_on()) { draw_puzzle(); hint = "type words and spells  ·  go: end your turn  ·  esc: home"; }
    else if (ch_on()) { draw_chain(); hint = "type an animal: out of the chain  ·  three of a colour pop  ·  esc: home"; }
    else if (piano.on) { draw_piano(); hint = "the piano"; }
    else if (trip.place) { draw_trip(); hint = trip.place == PLACE_FOREST ? "type the animals  ·  [armoured]: twice  ·  a tower: mud 2  ·  tab: a hint (1 acorn)  ·  esc"
                                                                             : trip.place == PLACE_SWAMP ? "type a bright pad: hop  ·  reed on the far bank  ·  shore: home  ·  esc"
                                                                             : "type the words  ·  esc: go home"; }
    else if (in_temple) { draw_temple(); hint = "type a name  ·  esc: go home"; }
    else {
        draw_mountain();
        shop_lines();
        if (cook.on) hint = on_bar() ? "a / d (or the arrows): keep the pointer in the red zone" : "wasd (or the arrows): keep the cursor in the red square";
    }
    input_line(hint);
}

// ---------------------------------------------------------------- main

// ---------------------------------------------------------------- the window

// a font file: assets/ next to the binary, or in the current folder
static Font load_font(const char *name, int px) {
    static int cps[512];
    int n = 0;
    for (int c = 32; c < 127; c++) cps[n++] = c;
    static const int extra[] = {0xB7, 0xD7, 0x2190, 0x2192, 0x2500, 0x2501,   // blocks (█ ▀ ▄ ░ ▒ ▓) are painted, not drawn from the font
                                0x25B2, 0x2600, 0x2601, 0x263E, 0x266A, 0x2022, 0x203F, 0x2605, 0x250A, 0x2665, 0x25A0};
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

static void set_font(int px) {                    // load the fonts at px, and size the cells to them
    if (font.texture.id && font.texture.id != GetFontDefault().texture.id) UnloadFont(font);
    if (font_bold.texture.id && font_bold.texture.id != GetFontDefault().texture.id) UnloadFont(font_bold);
    font_px = px;
    font = load_font("DejaVuSansMono.ttf", font_px);
    font_bold = load_font("DejaVuSansMono-Bold.ttf", font_px);
    Vector2 m = MeasureTextEx(font, "M", font_px, 0);
    cell_w = m.x > 1 ? m.x : font_px * 0.6f;
    cell_h = font_px * 1.2f;
}

// the window: 100 x 30 cells if the screen has room, at least 90 x 27
static int fit_window(int grow) {
    int mon = GetCurrentMonitor(), mw = GetMonitorWidth(mon), mh = GetMonitorHeight(mon) - 80;
    if (mw <= 0 || mh <= 0) { mw = 100000; mh = 100000; }
    if (90 * cell_w > mw || 27 * cell_h > mh) return 0;
    SetWindowMinSize((int)(90 * cell_w), (int)(27 * cell_h));
    int ww = (int)(100 * cell_w), wh = (int)(30 * cell_h);
    if (!grow && GetScreenWidth() > ww) ww = GetScreenWidth();
    if (ww > mw) ww = mw;
    if (wh > mh) wh = mh;
    if (ww < (int)(90 * cell_w)) ww = (int)(90 * cell_w);
    if (wh < (int)(27 * cell_h)) wh = (int)(27 * cell_h);
    SetWindowSize(ww, wh);
    return 1;
}

static void say(const char *fmt, ...);
static void zoom(int d) {                         // ctrl + / ctrl -: bigger or smaller text
    int old = font_px, px = font_px + d;
    if (px < 14 || px > 40) return;
    set_font(px);
    if (!fit_window(1)) { set_font(old); fit_window(1); say("the text can't get bigger on this screen"); return; }
    say("text size %d  (ctrl + / ctrl -)", font_px);
}

static void screen_size(void) {
    W = (int)(GetScreenWidth() / cell_w);
    H = (int)(GetScreenHeight() / cell_h);
    if (W > MAXCOLS) W = MAXCOLS;
    if (H > MAXROWS) H = MAXROWS;
}

static void screen_open(void) {
    const char *px = getenv("CLOUDFARM_FONT_PX");
    if (px) font_px = atoi(px);
    SetTraceLogLevel(LOG_ERROR);                   // Wayland warns that it cannot place the window: harmless
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
    InitWindow(1100, 660, "cloudfarm");
    SetExitKey(KEY_NULL);                          // esc is for the game
    SetTargetFPS(60);
    if (font_px < 14) font_px = 14;
    if (font_px > 40) font_px = 40;
    set_font(font_px);
    while (!fit_window(1) && font_px > 14) set_font(font_px - 2);   // too big for this screen: smaller
    // colours: text-only pairs (fg on the screen), and boxes (fg on bg)
    Color none = SCREEN_BG;
    set_pair(0, TEXT_FG, none, 0);
    set_pair(C_CLOUD, (Color){120, 210, 230, 255}, none, 0);
    set_pair(C_CORN, (Color){240, 200, 60, 255}, none, 0);
    set_pair(C_SUN, (Color){255, 210, 80, 255}, none, 0);
    set_pair(C_TYPED, (Color){120, 220, 110, 255}, none, 0);
    set_pair(C_GOLEM, (Color){200, 120, 220, 255}, none, 0);
    set_pair(C_BAT, (Color){230, 80, 70, 255}, none, 0);
    set_pair(C_DANGER, (Color){235, 80, 70, 255}, none, 0);
    set_pair(C_DIM, TEXT_FG, none, 0);
    set_pair(C_TYPO, (Color){235, 80, 70, 255}, none, 0);
    set_pair(C_ROCK, (Color){120, 118, 112, 255}, none, 0);
    set_pair(C_GREEN, (Color){110, 190, 90, 255}, none, 0);
    set_pair(C_WATER, (Color){90, 140, 220, 255}, none, 0);
    set_pair(C_OWL, (Color){240, 220, 160, 255}, none, 0);
    Color ink = {20, 20, 20, 255};
    set_pair(B_HERO, ink, (Color){90, 190, 80, 255}, 1);
    set_pair(B_CORN, ink, (Color){240, 200, 60, 255}, 1);
    set_pair(B_STALK, ink, (Color){50, 130, 50, 255}, 1);
    set_pair(B_BAT, (Color){250, 240, 240, 255}, (Color){200, 50, 50, 255}, 1);
    set_pair(B_GOLEM, ink, (Color){170, 110, 200, 255}, 1);
    set_pair(B_POT, ink, (Color){130, 130, 135, 255}, 1);
    set_pair(B_SOUP, ink, (Color){210, 70, 50, 255}, 1);
    set_pair(B_OWL, ink, (Color){235, 230, 215, 255}, 1);
    set_pair(B_BEAST, ink, (Color){235, 140, 50, 255}, 1);
    set_pair(B_ROCK, ink, (Color){165, 165, 160, 255}, 1);
    set_pair(B_PLANT, ink, (Color){80, 170, 90, 255}, 1);
    set_pair(B_SUNK, (Color){220, 230, 250, 255}, (Color){40, 70, 140, 255}, 1);
    set_pair(B_BEAST_BAD, (Color){250, 240, 240, 255}, (Color){170, 45, 40, 255}, 1);
    set_pair(B_HIT, ink, (Color){130, 230, 110, 255}, 1);
    set_pair(B_LOG, (Color){250, 235, 210, 255}, (Color){125, 85, 50, 255}, 1);
    set_pair(B_BANK, (Color){200, 220, 180, 255}, (Color){45, 75, 40, 255}, 1);
    set_pair(B_WATER, (Color){90, 130, 190, 255}, (Color){24, 44, 78, 255}, 1);
    set_pair(B_DARK, (Color){60, 60, 70, 255}, (Color){6, 6, 9, 255}, 1);
    screen_size();
    sound_open();
}

// keys pressed this frame, from raylib's queue: a tap shorter than a frame is not lost
static unsigned char was_pressed[512];
static int pressed(int k) { return k > 0 && k < 512 && was_pressed[k]; }

// keys: typed letters come as characters; backspace, enter, esc as keys
static void read_keys(void) {
    memset(was_pressed, 0, sizeof was_pressed);
    for (int k; (k = GetKeyPressed()) != 0;) if (k > 0 && k < 512) was_pressed[k] = 1;
    int ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    int c;
    while ((c = GetCharPressed()) != 0) if (c >= 32 && c < 127 && !ctrl) key(c);
    if (pressed(KEY_ESCAPE)) key(27);
    if (pressed(KEY_TAB)) key(9);
    if (pressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) key(127);
    if (pressed(KEY_ENTER) || pressed(KEY_KP_ENTER)) key('\n');
    if (ctrl && (pressed(KEY_W) || pressed(KEY_U))) key(23);
    if (ctrl && pressed(KEY_C)) quit = 1;
    if (ctrl && (pressed(KEY_EQUAL) || pressed(KEY_KP_ADD))) zoom(2);
    if (ctrl && (pressed(KEY_MINUS) || pressed(KEY_KP_SUBTRACT))) zoom(-2);
}

static void paint_cell(int x, int y, int ch, attr_t at, float dx) {
    int p = (int)(at & 0xff);
    Color fg = pal[p].fg, bg = pal[p].bg;
    int has_bg = pal[p].has_bg;
    if (at & A_REVERSE) { Color t = fg; fg = has_bg ? bg : SCREEN_BG; bg = t; has_bg = 1; }
    if (at & A_DIM) fg.a = 130;
    if ((at & A_BOLD) && !has_bg) { fg.r = (unsigned char)(fg.r + (255 - fg.r) / 5); fg.g = (unsigned char)(fg.g + (255 - fg.g) / 5); fg.b = (unsigned char)(fg.b + (255 - fg.b) / 5); }
    float px = (x + dx) * cell_w, py = y * cell_h;
    float x0 = floorf(px), y0 = floorf(py), x1 = floorf(px + cell_w), y1 = floorf(py + cell_h);
    Rectangle r = {x0, y0, x1 - x0, y1 - y0};   // edge to edge: no gaps, no overlaps
    if (has_bg) DrawRectangleRec(r, bg);
    if (!ch || ch == ' ') return;
    switch (ch) {                                  // blocks: rectangles, no gaps
    case 0x2588: DrawRectangleRec(r, fg); return;
    case 0x2580: DrawRectangleRec((Rectangle){r.x, r.y, r.width, floorf(r.height / 2)}, fg); return;
    case 0x2584: DrawRectangleRec((Rectangle){r.x, r.y + floorf(r.height / 2), r.width, r.height - floorf(r.height / 2)}, fg); return;
    case 0x258C: DrawRectangleRec((Rectangle){r.x, r.y, floorf(r.width / 2), r.height}, fg); return;
    case 0x2590: DrawRectangleRec((Rectangle){r.x + floorf(r.width / 2), r.y, r.width - floorf(r.width / 2), r.height}, fg); return;
    case 0x2591: fg.a = fg.a / 4; DrawRectangleRec(r, fg); return;
    case 0x2592: fg.a = fg.a / 2; DrawRectangleRec(r, fg); return;
    case 0x2593: fg.a = fg.a * 3 / 4; DrawRectangleRec(r, fg); return;
    }
    Font *f = (at & A_BOLD) && font_bold.texture.id ? &font_bold : &font;
    DrawTextCodepoint(*f, ch, (Vector2){px, py + (cell_h - font_px) / 2}, font_px, fg);
    if (at & A_UNDERLINE) DrawRectangle((int)px, (int)(py + cell_h - 2), (int)ceilf(cell_w), 2, fg);
}

// two passes: the still cells (and what lies under moving ones), then the moving cells on top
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

static void on_signal(int sig) { (void)sig; quit = 1; }

int main(int argc, char **argv) {
    setlocale(LC_ALL, "");
    setlocale(LC_NUMERIC, "C");          // "0.5" in the ini, whatever the locale
    cfg_load();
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
    if (cfg.owl_start) st.owl = 1;                 // for now the owl is there from the start
    hero.x = CAULDRON_X + CAULDRON_W + 2;
    hero.ground = 1;

    struct sigaction sa = {0};
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);

    screen_open();

    double real_prev = now(), last_save = 0;
    gclock = 1;
    while (!quit && !WindowShouldClose()) {
        screen_size();
        read_keys();
        double rt = now(), dt = rt - real_prev;
        real_prev = rt;
        if (dt > 0.5) dt = 0.5;
        dt *= cfg.speed;
        gclock += dt;
        mountain_tick(dt);              // the mountain works while you are away, too
        piano_tick(dt);
        trip_tick(dt);
        pz_tick();
        ch_tick(dt);
        if (at_home()) {                // keys held down: you walk, or the pointer glides
            int keys = !typing;
            int dir = keys ? (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) - (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) : 0;
            double rdt = dt / cfg.speed;
            if (cook.on) {
                if (keys) dir += IsKeyDown(KEY_R) - IsKeyDown(KEY_L);
                int up = keys ? (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN)) - (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP)) : 0;
                dir = dir > 0 ? 1 : dir < 0 ? -1 : 0;
                double k = (dir && up) ? 0.7071 : 1;     // as fast on a slant
                cook_move(dir * k * cfg.ptr_speed * rdt, up * k * cfg.ptr_speed / 2 * rdt);
                hero_tick(0, 0, 0, rdt);
            } else {
                for (int i = 0; keys && i < NRECIPES; i++)
                    if (pressed(KEY_ONE + i)) {
                        if (recipes[i].has) { st.recipe = i; say("next you cook %s: %s", recipes[i].name, recipes[i].what); }
                        else say("pray for the recipe %s in the temple", recipes[i].name);
                    }
                int jump = keys && (pressed(KEY_SPACE) || pressed(KEY_W) || pressed(KEY_UP));
                int down = keys && (pressed(KEY_S) || pressed(KEY_DOWN));
                hero_tick(dir, jump, down, rdt);
                if (keys && (pressed(KEY_E) || pressed(KEY_F))) use_key();
            }
        }
        if (blen && !pz_on() && !ch_on() && !any_prefix(buf)) clear_buf();
        draw();
        screen_paint();
        if (gclock - last_save > cfg.autosave_secs) { save(); last_save = gclock; }
    }
    if (sound_ok) CloseAudioDevice();
    CloseWindow();
    save();
    printf("saved: %s " CLOUD ", ore %s, wood %s, reed %s\n", num(st.clouds), num(st.ore), num(st.wood), num(st.reed));
    return 0;
}
