// ship: a desktop companion. A strip at the bottom of the screen with a little
// ship on it. Your typing, anywhere on the computer, is the wind: every key
// you press blows into the sails. Stop typing and it's calm. When the ship
// gets to an island you trade, pick where to go next, and buy upgrades.
//
// The keys: ship never looks at which key you pressed, only that you pressed
// one. It reads /dev/input on Linux, so you have to be in the "input" group.
// Without that it counts only the keys pressed in its own window.

#define _DEFAULT_SOURCE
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

// the keyboard, anywhere: keyboard.c (linux/input.h and raylib.h can't share a file)
int keys_open(int *denied);
int keys_poll(void);

// ---------------------------------------------------------------- the world

enum { FISH, SALT, TEA, WOOL, SPICE, IRON, NGOODS };
static const char *goods[NGOODS] = {"fish", "salt", "tea", "wool", "spice", "iron"};

typedef struct { const char *name; float x, y; int makes, wants; } Island;
static const Island islands[] = {
    {"Vela",   10, 20, FISH,  TEA},
    {"Corvo",  30, 12, SALT,  FISH},
    {"Mora",   28, 34, TEA,   IRON},
    {"Tesk",   50, 24, WOOL,  SALT},
    {"Ulla",   52,  6, IRON,  SPICE},
    {"Brin",   70, 36, SPICE, WOOL},
    {"Saro",   74, 14, FISH,  IRON},
    {"Kell",   92, 26, SALT,  SPICE},
};
#define NISLANDS ((int)(sizeof islands / sizeof *islands))
#define NROUTES 3

static unsigned hash(unsigned a, unsigned b) {
    unsigned h = a * 2654435761u ^ (b + 0x9e3779b9u) * 40503u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return h;
}

static int price(int isl, int g) {              // what a good costs here (to buy or to sell)
    if (islands[isl].makes == g) return 4 + hash(isl, g) % 3;
    if (islands[isl].wants == g) return 18 + hash(isl, g) % 6;
    return 9 + hash(isl, g) % 6;
}

static float dist(int a, int b) { return hypotf(islands[a].x - islands[b].x, islands[a].y - islands[b].y); }
static int storms(int a, int b) { return (int)(hash(a < b ? a : b, (a < b ? b : a) + 100) % 5) * 10; }   // % chance

static void routes(int from, int out[NROUTES]) {   // the nearest islands
    int n = 0;
    for (int k = 0; k < NROUTES; k++) {
        int best = -1;
        for (int i = 0; i < NISLANDS; i++) {
            if (i == from) continue;
            int taken = 0;
            for (int j = 0; j < n; j++) if (out[j] == i) taken = 1;
            if (!taken && (best < 0 || dist(from, i) < dist(from, best))) best = i;
        }
        out[n++] = best;
    }
}

// ---------------------------------------------------------------- the ship

#define WIND_PER_MILE 20.0f   // keys it takes to sail a mile
#define DRAIN 2.0f            // wind the sails take a second, at least
#define GUST 15.0f            // ...and a second's worth of every this much wind saved up
#define DRIFT 0.012f          // miles a second with no wind
#define WIND_MAX 600.0f       // how much wind can be saved up

static float wind;                       // keys saved up
static long total_keys;
static int gold = 30, hold_cap = 6, sails, hull;
static int cargo[NGOODS];
static int at = 0, to = -1;              // docked at `at`, or sailing from `at` to `to`
static float done;                       // miles sailed of this voyage
static float storm_at = -1;              // where on this voyage the storm hits, -1 if none
static double gclock;
static char msg[200];
static double msg_t = -100;
static int kpm_hist[60], kpm_slot;       // keys in each of the last 60 seconds
static double kpm_t;
static int counting_here;                // no /dev/input: count only keys typed in this window

static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_t = gclock;
}

static int held(void) { int n = 0; for (int g = 0; g < NGOODS; g++) n += cargo[g]; return n; }
static float mile_wind(void) { return WIND_PER_MILE / (1 + 0.25f * sails); }
static int upgrade_cost(int lvl) { return 40 + 40 * lvl * lvl; }

static void blow(int n) {
    total_keys += n;
    wind += n;
    if (wind > WIND_MAX) wind = WIND_MAX;
    kpm_hist[kpm_slot] += n;
}

static void set_sail(int dest) {
    if (to >= 0) return;
    to = dest;
    done = 0;
    storm_at = -1;
    int chance = storms(at, dest);
    if (rand() % 100 < chance) storm_at = dist(at, dest) * (0.2f + 0.6f * (rand() % 100) / 100.0f);
    say("off to %s", islands[dest].name);
    play(S_CATCH, 0.7);
}

static void storm(void) {
    storm_at = -1;
    int lose = 0, n = held();
    if (n) lose = (n * (35 - 10 * hull) + 99) / 100;
    if (lose < 0) lose = 0;
    for (int k = 0; k < lose; k++) {
        int g;
        do g = rand() % NGOODS; while (!cargo[g]);
        cargo[g]--;
    }
    if (lose) say("a storm! %d crate%s went overboard", lose, lose == 1 ? "" : "s");
    else say("a storm! nothing to lose, though");
    play(S_HIT, 0.7);
}

static void tick(double dt) {
    if (gclock - kpm_t >= 1) {                     // keys a minute
        kpm_t = gclock;
        kpm_slot = (kpm_slot + 1) % 60;
        kpm_hist[kpm_slot] = 0;
    }
    if (to < 0) return;
    float speed = DRIFT;
    if (wind > 0) {
        float use = (DRAIN + wind / GUST) * (float)dt;
        if (use > wind) use = wind;
        wind -= use;
        speed = DRIFT + use / (float)dt / mile_wind();
    }
    done += speed * (float)dt;
    if (storm_at >= 0 && done >= storm_at) storm();
    if (done >= dist(at, to)) {
        at = to;
        to = -1;
        say("ashore at %s", islands[at].name);
        play(S_CATCH, 1.2);
    }
}

static void typed_here(int c) { (void)c; if (counting_here) blow(1); }

static int keys_a_minute(void) { int n = 0; for (int i = 0; i < 60; i++) n += kpm_hist[i]; return n; }

// ---------------------------------------------------------------- actions (keys or clicks)

enum { A_BUY = 100, A_SELL = 200, A_SAIL = 300, A_UP = 400 };

static void act(int a) {
    if (a >= A_BUY && a < A_BUY + NGOODS && to < 0) {
        int g = a - A_BUY, p = price(at, g);
        if (held() >= hold_cap) { say("the hold is full"); play(S_TYPO, 1); return; }
        if (gold < p) { say("not enough gold"); play(S_TYPO, 1); return; }
        gold -= p; cargo[g]++;
        play(S_KEY, 1.1);
    } else if (a >= A_SELL && a < A_SELL + NGOODS && to < 0) {
        int g = a - A_SELL;
        if (!cargo[g]) { say("no %s aboard", goods[g]); play(S_TYPO, 1); return; }
        gold += price(at, g); cargo[g]--;
        play(S_KEY, 1.3);
    } else if (a >= A_SAIL && a < A_SAIL + NROUTES && to < 0) {
        int r[NROUTES];
        routes(at, r);
        set_sail(r[a - A_SAIL]);
    } else if (a >= A_UP && a < A_UP + 3 && to < 0) {
        int *lvl = a == A_UP ? &hold_cap : a == A_UP + 1 ? &sails : &hull;
        int l = a == A_UP ? (hold_cap - 6) / 3 : *lvl;
        if (a == A_UP + 2 && hull >= 3) { say("the hull can't get any better"); return; }
        int c = upgrade_cost(l);
        if (gold < c) { say("that takes %d gold", c); play(S_TYPO, 1); return; }
        gold -= c;
        if (a == A_UP) hold_cap += 3; else (*lvl)++;
        play(S_CATCH, 1.4);
        say(a == A_UP ? "a bigger hold" : a == A_UP + 1 ? "better sails: the same wind goes further" : "a stronger hull: storms take less");
    }
}

static void key(int ch) {
    if (ch == 27) { quit = 1; return; }
    if (ch >= '1' && ch <= '6') act(A_BUY + ch - '1');
    const char *shifted = "!@#$%^";
    const char *s = strchr(shifted, ch);
    if (s && ch) act(A_SELL + (int)(s - shifted));
    if (ch >= '7' && ch < '7' + NROUTES) act(A_SAIL + ch - '7');
    if (counting_here) return;                       // typing here is the wind: letters are not orders
    if (ch >= 'a' && ch < 'a' + NROUTES) act(A_SAIL + ch - 'a');
    if (ch == 'u') act(A_UP);
    if (ch == 'i') act(A_UP + 1);
    if (ch == 'o') act(A_UP + 2);
}

// ---------------------------------------------------------------- clickable bits

#define MAXBTN 64
typedef struct { int y, x0, x1, act; } Button;
static Button btn[MAXBTN];
static int nbtn;

static int button(int y, int x, const char *label, attr_t a, int action) {
    put(y, x, label, a);
    int n = (int)strlen(label);
    if (nbtn < MAXBTN) btn[nbtn++] = (Button){y, x, x + n, action};
    return x + n;
}

static void click(int right) {
    Vector2 m = GetMousePosition();
    int x = (int)(m.x / cell_w), y = (int)(m.y / cell_h);
    for (int i = 0; i < nbtn; i++)
        if (btn[i].y == y && x >= btn[i].x0 && x < btn[i].x1) {
            int a = btn[i].act;
            if (right && a >= A_BUY && a < A_BUY + NGOODS) a = a - A_BUY + A_SELL;
            act(a);
            return;
        }
}

// ---------------------------------------------------------------- drawing

#define SEA 5          // the row of the waterline

static void draw_ship(int x, int y, int filled) {
    // y is the waterline
    if (filled) {
        put(y - 3, x + 3, "|\\", COLOR_PAIR(C_TEXT) | A_BOLD);
        put(y - 2, x + 3, "|)\\", COLOR_PAIR(C_TEXT) | A_BOLD);
        put(y - 1, x + 3, "|__)", COLOR_PAIR(C_TEXT) | A_BOLD);
    } else {
        put(y - 3, x + 3, "|", COLOR_PAIR(C_TEXT) | A_BOLD);
        put(y - 2, x + 3, "||", COLOR_PAIR(C_TEXT) | A_BOLD);
        put(y - 1, x + 3, "|_", COLOR_PAIR(C_TEXT) | A_BOLD);
    }
    put(y, x, "\\_______/", COLOR_PAIR(C_GOLD) | A_BOLD);
}

static void draw_island(int x, int y, const char *name) {
    const char *art[] = {"      _/\\_      ", "   __/ .. \\__   ", "__/ ^  ||  ^ \\__"};
    for (int i = 0; i < 3; i++)
        for (int k = 0; art[i][k]; k++)
            if (art[i][k] != ' ' && x + k >= 0 && x + k < W) cell(y - 2 + i, x + k, art[i][k], COLOR_PAIR(C_TYPED));
    int nx = x + 8 - (int)strlen(name) / 2;
    if (nx >= 0 && nx < W) put(y - 3, nx, name, COLOR_PAIR(C_TEXT) | A_BOLD);
}

static void draw_sea(float offset, int windy) {
    for (int x = 0; x < W; x++) {
        int k = (int)floorf(x + offset * 6);
        int c = (k % 7 == 0 || k % 11 == 0) ? '~' : (k % 3 == 0 ? '-' : ' ');
        cell(SEA, x, c == ' ' ? '~' : c, COLOR_PAIR(B_BLUE));
        if ((k * 7) % 13 == 0) cell(SEA - 1, x, '~', COLOR_PAIR(C_MANA) | A_DIM);
    }
    if (windy)                                      // gusts in the sky
        for (int i = 0; i < W / 25; i++) {
            int x = (int)(hash(i, 7) % (unsigned)W) - (int)(gclock * 18 + i * 9) % W;
            while (x < 0) x += W;
            put(1 + i % 2, x, "- -", COLOR_PAIR(C_TRACK));
        }
}

static void draw(void) {
    clear_screen();
    nbtn = 0;
    char line[256];
    // the status line
    int x = 1;
    snprintf(line, sizeof line, "wind %d", (int)wind);
    put(0, x, line, COLOR_PAIR(C_MANA) | A_BOLD);
    x += (int)strlen(line) + 1;
    int bw = 12, f = (int)(wind / WIND_MAX * bw + 0.5f);
    for (int i = 0; i < bw; i++) cell(0, x + i, i < f ? 0x2588 : 0xB7, i < f ? COLOR_PAIR(C_MANA) : COLOR_PAIR(C_TRACK));
    x += bw + 2;
    snprintf(line, sizeof line, "%d keys/min", keys_a_minute());
    put(0, x, line, DIM);
    x += (int)strlen(line) + 3;
    snprintf(line, sizeof line, "gold %d", gold);
    put(0, x, line, COLOR_PAIR(C_GOLD) | A_BOLD);
    x += (int)strlen(line) + 3;
    snprintf(line, sizeof line, "hold %d/%d", held(), hold_cap);
    put(0, x, line, COLOR_PAIR(C_TEXT));
    x += (int)strlen(line) + 1;
    for (int g = 0; g < NGOODS; g++)
        if (cargo[g]) {
            snprintf(line, sizeof line, " %s %d", goods[g], cargo[g]);
            put(0, x, line, DIM);
            x += (int)strlen(line);
        }
    if (counting_here) put(0, W - 44, "no /dev/input: counting only keys typed here", COLOR_PAIR(C_TYPO));

    int shipx = W / 5;
    if (to >= 0) {                                   // at sea
        float d = dist(at, to), left = d - done;
        draw_sea(done, wind > 0);
        float view = (W - shipx) / 6.0f;             // miles that fit ahead of the ship
        if (left < view) draw_island(shipx + 10 + (int)(left * 6), SEA, islands[to].name);
        if (done < 3) draw_island(shipx - 20 - (int)(done * 6), SEA, islands[at].name);
        draw_ship(shipx, SEA, wind > 0);
        int pct = (int)(done / d * 100);
        snprintf(line, sizeof line, "%s -> %s  %d%%  %.1f miles to go", islands[at].name, islands[to].name, pct, left);
        put(SEA + 2, 1, line, COLOR_PAIR(C_TEXT));
        if (wind <= 0) put(SEA + 2, (int)strlen(line) + 4, "calm: type to raise a wind", COLOR_PAIR(C_TRACK));
        else {
            int need = (int)(left * mile_wind());
            float knots = (DRIFT + (DRAIN + wind / GUST) / mile_wind()) * 60;
            snprintf(line, sizeof line, "%.1f miles a minute   about %d more keys to get there", knots, need);
            put(SEA + 2, 45, line, DIM);
        }
        if (storm_at >= 0) put(SEA + 3, 1, storms(at, to) ? "storms on this route" : "", COLOR_PAIR(C_DANGER));
    } else {                                         // in port
        draw_sea(0, wind > 0);
        draw_ship(shipx, SEA, 0);
        draw_island(shipx + 12, SEA, islands[at].name);
        int y = SEA + 1;
        x = 1;
        put(y, x, "market:", DIM);
        x += 8;
        for (int g = 0; g < NGOODS; g++) {
            int p = price(at, g);
            attr_t a = islands[at].makes == g ? COLOR_PAIR(C_TYPED) | A_BOLD : islands[at].wants == g ? COLOR_PAIR(C_GOLD) | A_BOLD : COLOR_PAIR(C_TEXT);
            snprintf(line, sizeof line, "[%d] %s %d", g + 1, goods[g], p);
            x = button(y, x, line, a, A_BUY + g) + 3;
        }
        put(y, x, "(key or click buys, shift+key or right click sells)", DIM);
        y++;
        x = 1;
        put(y, x, "sail to:", DIM);
        x += 9;
        int r[NROUTES];
        routes(at, r);
        for (int k = 0; k < NROUTES; k++) {
            int s = storms(at, r[k]);
            int keys = (int)(dist(at, r[k]) * mile_wind());
            snprintf(line, sizeof line, "[%c] %s ~%d keys", counting_here ? '7' + k : 'a' + k, islands[r[k]].name, keys);
            x = button(y, x, line, COLOR_PAIR(C_TEXT) | A_BOLD, A_SAIL + k);
            if (s) { snprintf(line, sizeof line, " storms %d%%", s); put(y, x, line, COLOR_PAIR(C_DANGER)); x += (int)strlen(line); }
            else { put(y, x, " calm", DIM); x += 5; }
            x += 3;
        }
        y++;
        x = 1;
        put(y, x, "upgrades:", DIM);
        x += 10;
        snprintf(line, sizeof line, counting_here ? "hold +3 %dg" : "[u] hold +3 %dg", upgrade_cost((hold_cap - 6) / 3));
        x = button(y, x, line, COLOR_PAIR(C_TEXT), A_UP) + 3;
        snprintf(line, sizeof line, counting_here ? "sails %dg" : "[i] sails %dg", upgrade_cost(sails));
        x = button(y, x, line, COLOR_PAIR(C_TEXT), A_UP + 1) + 3;
        if (hull < 3) { snprintf(line, sizeof line, counting_here ? "hull %dg" : "[o] hull %dg", upgrade_cost(hull)); x = button(y, x, line, COLOR_PAIR(C_TEXT), A_UP + 2) + 3; }
    }
    if (msg[0] && gclock - msg_t < 6) put(H - 1, W - (int)strlen(msg) - 2, msg, COLOR_PAIR(C_GOLD) | A_BOLD);
}

// ---------------------------------------------------------------- the window: a strip along the bottom

#define ROWS 9
static int windowed;

static int fit_strip(void) {
    int mon = GetCurrentMonitor(), mw = GetMonitorWidth(mon), mh = GetMonitorHeight(mon);
    int h = (int)(ROWS * cell_h);
    SetWindowMinSize(200, h);
    if (windowed || mw <= 0) { SetWindowSize((int)(140 * cell_w), h); return 1; }
    SetWindowSize(mw, h);
    SetWindowPosition(0, mh - h);
    return 1;
}

// ---------------------------------------------------------------- save

static char save_path[PATH_MAX];

static void save_init(void) {
    const char *env = getenv("SHIP_SAVE");
    if (env) { snprintf(save_path, sizeof save_path, "%s", env); return; }
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    char dir[PATH_MAX - 16];
    if (xdg && *xdg) snprintf(dir, sizeof dir, "%s/ship", xdg);
    else snprintf(dir, sizeof dir, "%s/.local/share/ship", home ? home : ".");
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
    fprintf(f, "at %d\nto %d\ndone %.3f\nstorm %.3f\nwind %.1f\nkeys %ld\ngold %d\nhold %d\nsails %d\nhull %d\n",
            at, to, done, storm_at, wind, total_keys, gold, hold_cap, sails, hull);
    for (int g = 0; g < NGOODS; g++) fprintf(f, "cargo %d %d\n", g, cargo[g]);
    fprintf(f, "font %d\nvolume %.2f\n", font_px, sound_volume);
    fclose(f);
}

static void load(void) {
    FILE *f = fopen(save_path, "r");
    if (!f) return;
    char line[128];
    int n, m;
    double v;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "at %d", &n) == 1 && n >= 0 && n < NISLANDS) at = n;
        else if (sscanf(line, "to %d", &n) == 1 && n >= -1 && n < NISLANDS) to = n;
        else if (sscanf(line, "done %lf", &v) == 1) done = (float)v;
        else if (sscanf(line, "storm %lf", &v) == 1) storm_at = (float)v;
        else if (sscanf(line, "wind %lf", &v) == 1) wind = (float)v;
        else if (sscanf(line, "keys %d", &n) == 1) total_keys = n;
        else if (sscanf(line, "gold %d", &n) == 1) gold = n;
        else if (sscanf(line, "hold %d", &n) == 1) hold_cap = n;
        else if (sscanf(line, "sails %d", &n) == 1) sails = n;
        else if (sscanf(line, "hull %d", &n) == 1) hull = n;
        else if (sscanf(line, "cargo %d %d", &n, &m) == 2 && n >= 0 && n < NGOODS) cargo[n] = m;
        else if (sscanf(line, "font %d", &n) == 1) font_px = n;
        else if (sscanf(line, "volume %lf", &v) == 1) sound_volume = v;
    }
    fclose(f);
    if (to == at) to = -1;
}

// ---------------------------------------------------------------- main

static void on_signal(int sig) { (void)sig; quit = 1; }

int main(int argc, char **argv) {
    setlocale(LC_ALL, "");
    setlocale(LC_NUMERIC, "C");
    srand((unsigned)time(NULL) ^ (unsigned)getpid());
    save_init();
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--reset")) {
            if (remove(save_path) == 0) printf("progress reset: %s removed\n", save_path);
            else printf("nothing to reset: %s doesn't exist\n", save_path);
            return 0;
        }
        if (!strcmp(argv[i], "--window")) { windowed = 1; continue; }
        printf("usage: %s [--window] [--reset]\n"
               "  --window  an ordinary window instead of a strip along the bottom of the screen\n", argv[0]);
        return 0;
    }
    load();
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    int kb_denied = 0;
    counting_here = keys_open(&kb_denied) == 0;
    if (counting_here)
        fprintf(stderr, "ship: can't read the keyboard from /dev/input%s, so only keys typed in its window count.\n"
                        "      on NixOS: users.users.<you>.extraGroups = [ \"input\" ]; then log in again.\n",
                kb_denied ? " (permission denied)" : "");
    fit_override = fit_strip;
    any_char = typed_here;
    if (!windowed) SetConfigFlags(FLAG_WINDOW_UNDECORATED | FLAG_WINDOW_TOPMOST);
    screen_open("ship");
    sound_open();
    double last = GetTime(), saved = last;
    while (!quit && !WindowShouldClose()) {
        double now = GetTime(), dt = now - last;
        last = now;
        if (dt > 0.25) dt = 0.25;
        if (IsWindowResized()) screen_size();
        blow(keys_poll());
        read_keys();
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) click(0);
        if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) click(1);
        gclock += dt;
        tick(dt);
        draw();
        screen_paint();
        if (now - saved > 10) { save(); saved = now; }
    }
    save();
    sound_close();
    CloseWindow();
    return 0;
}
