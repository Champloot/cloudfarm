// sixshot: type or die. You and five others at typewriters, the same text
// in front of everyone, a guard with a revolver behind each chair.
// A wrong key isn't typed: you go back to the start of the word, and it's a
// strike. Three strikes and the guard spins the cylinder, with one more
// bullet in it every time. Whoever is last to finish a round gets a spin
// too. Four rounds a night, harder text each round. Live through the night
// and the next one has faster typists.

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

// ---------------------------------------------------------------- words

static char **words;
static int nwords;

static void words_load(void) {
    char path[PATH_MAX];
    const char *dirs[] = {GetApplicationDirectory(), "./", NULL};
    FILE *f = NULL;
    for (int i = 0; dirs[i] && !f; i++) {
        snprintf(path, sizeof path, "%sassets/common.txt", dirs[i]);
        f = fopen(path, "r");
    }
    if (!f) { fprintf(stderr, "sixshot: assets/common.txt not found\n"); exit(1); }
    char line[64];
    int cap = 2048;
    words = malloc(cap * sizeof *words);
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!*line) continue;
        if (nwords == cap) words = realloc(words, (cap *= 2) * sizeof *words);
        words[nwords++] = strdup(line);
    }
    fclose(f);
    if (nwords < 200) { fprintf(stderr, "sixshot: assets/common.txt is too short\n"); exit(1); }
}

#define MAXTEXT 700
static char text[MAXTEXT];
static int tlen;

// round 1: short common words; 2: longer ones; 3: capitals and punctuation; 4: numbers too
static void make_text(int round) {
    int n = 16 + round * 4, pool = round == 1 ? 250 : round == 2 ? 2000 : 1200;
    tlen = 0;
    text[0] = 0;
    int cap_next = round >= 3;
    for (int i = 0; i < n; i++) {
        char w[48];
        if (round >= 4 && rand() % 6 == 0) snprintf(w, sizeof w, "%d", rand() % (rand() % 2 ? 100 : 2100));
        else {
            const char *s;
            do s = words[rand() % pool]; while (round == 2 && strlen(s) < 5 && rand() % 3);
            snprintf(w, sizeof w, "%s", s);
        }
        if (cap_next) { w[0] = (char)toupper((unsigned char)w[0]); cap_next = 0; }
        if (round >= 3 && i < n - 1) {
            int r = rand() % 10;
            if (r == 0) { strcat(w, "."); cap_next = 1; }
            else if (r == 1) strcat(w, ",");
            else if (r == 2 && round >= 4) strcat(w, "?"), cap_next = 1;
        }
        int len = (int)strlen(w);
        if (tlen + len + 2 >= MAXTEXT) break;
        if (tlen) text[tlen++] = ' ';
        memcpy(text + tlen, w, (size_t)len + 1);
        tlen += len;
    }
    if (round >= 3) { text[tlen++] = '.'; text[tlen] = 0; }
}

// ---------------------------------------------------------------- the table

#define NP 6
#define YOU 0
#define SPIN_TIME 1.8
typedef struct {
    const char *name;
    int alive, pos, strikes, bullets, finished, finish_rank;
    double spin_until;          // > 0: the guard is spinning, no typing till then
    int spin_result;            // what the spin will be: 1 bang
    double next_t;              // bots: when the next key goes down
    float cps, err;             // bots: keys a second, chance of a typo a key
    double shot_t;              // when this one was shot (for the flash)
    double typo_t;
} Player;
static Player pl[NP];
static const char *names[NP] = {"you", "Ada", "Bruno", "Cleo", "Dmitri", "Eva"};

enum { ST_COUNT, ST_TYPING, ST_BETWEEN, ST_DEAD, ST_WON };
static int state, night = 1, round_no, best_night, finishers;
static double gclock, state_t;
static int your_keys, your_typos;
static double round_start, your_finish;
static char msg[200];
static double msg_t = -100;
static int quit_asked;

static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_t = gclock;
}

static int word_start(int pos) {
    while (pos > 0 && text[pos - 1] != ' ') pos--;
    return pos;
}

static void new_round(void) {
    round_no++;
    make_text(round_no);
    finishers = 0;
    for (int i = 0; i < NP; i++) {
        Player *p = &pl[i];
        p->pos = 0;
        p->finished = 0;
        p->finish_rank = 0;
        p->spin_until = 0;
        p->strikes = 0;
        if (i != YOU) p->next_t = gclock + 3 + (rand() % 100) / 200.0;
    }
    your_keys = your_typos = 0;
    state = ST_COUNT;
    state_t = gclock;
}

static void new_night(int n) {
    night = n;
    round_no = 0;
    for (int i = 0; i < NP; i++) {
        Player *p = &pl[i];
        memset(p, 0, sizeof *p);
        p->name = names[i];
        p->alive = 1;
        p->shot_t = -100;
        p->typo_t = -100;
        if (i != YOU) {                              // wpm: night 1 around 30-55, faster each night
            float wpm = 28 + (float)(rand() % 28) + (n - 1) * 7;
            p->cps = wpm * 5 / 60;
            p->err = 0.015f + (rand() % 30) / 1000.0f;
        }
    }
    new_round();
}

static int alive_count(void) { int n = 0; for (int i = 0; i < NP; i++) n += pl[i].alive; return n; }

static void spin(int i, const char *why) {
    Player *p = &pl[i];
    if (p->bullets < 5) p->bullets++;
    p->strikes = 0;
    p->spin_until = gclock + SPIN_TIME;
    p->spin_result = rand() % 6 < p->bullets;
    if (i == YOU) say("%s: the guard loads a bullet and spins. %d in 6.", why, p->bullets);
    play(S_TYPO, 0.5);
}

static void spin_done(int i) {
    Player *p = &pl[i];
    p->spin_until = 0;
    if (p->next_t < gclock) p->next_t = gclock + 0.3;
    if (p->spin_result) {
        p->alive = 0;
        p->shot_t = gclock;
        play(S_HIT, i == YOU ? 0.5 : 0.8);
        if (i == YOU) { state = ST_DEAD; state_t = gclock; if (night - 1 > best_night) best_night = night - 1; }
        else say("BANG. %s is out.", p->name);
    } else {
        play(S_KEY, 0.4);
        if (i == YOU) say("click. keep typing.");
    }
}

static void strike(int i) {
    Player *p = &pl[i];
    p->pos = word_start(p->pos);
    p->typo_t = gclock;
    if (++p->strikes >= 3) spin(i, "three strikes");
}

static void finish(int i) {
    Player *p = &pl[i];
    p->finished = 1;
    p->finish_rank = ++finishers;
    if (i == YOU) { your_finish = gclock; play(S_CATCH, 1.2); }
}

// ---------------------------------------------------------------- your keys

static void key(int ch) {
    if (ch == 27) { if (state == ST_TYPING && !quit_asked) { quit_asked = 1; say("esc again to quit"); return; } quit = 1; return; }
    quit_asked = 0;
    if (state == ST_DEAD) { if (ch == '\n') new_night(1); return; }
    if (state == ST_WON) { if (ch == '\n') new_night(night + 1); return; }
    if (state != ST_TYPING) return;
    Player *p = &pl[YOU];
    if (!p->alive || p->finished || p->spin_until > 0) return;
    if (ch < 32 || ch > 126) return;
    your_keys++;
    if (ch == text[p->pos]) {
        p->pos++;
        play(S_KEY, 1 + (rand() % 10) / 100.0);
        if (p->pos >= tlen) finish(YOU);
    } else {
        your_typos++;
        play(S_TYPO, 1);
        strike(YOU);
    }
}

// ---------------------------------------------------------------- time

static void tick(void) {
    if (state == ST_COUNT && gclock - state_t >= 3) { state = ST_TYPING; state_t = round_start = gclock; }
    if (state == ST_BETWEEN && gclock - state_t >= 4) {
        if (alive_count() == 1) { state = ST_WON; state_t = gclock; if (night > best_night) best_night = night; play(S_CATCH, 1.5); }
        else if (round_no >= 4) { state = ST_WON; state_t = gclock; if (night > best_night) best_night = night; play(S_CATCH, 1.5); }
        else new_round();
    }
    if (state != ST_TYPING && state != ST_BETWEEN) return;
    for (int i = 0; i < NP; i++) {
        Player *p = &pl[i];
        if (!p->alive) continue;
        if (p->spin_until > 0 && gclock >= p->spin_until) { spin_done(i); if (state == ST_DEAD) return; continue; }
        if (state != ST_TYPING || i == YOU || p->finished || p->spin_until > 0) continue;
        while (gclock >= p->next_t && !p->finished && p->spin_until == 0) {
            // a little slower on capitals, digits and punctuation, and now and then a pause
            char c = text[p->pos];
            double gap = 1.0 / p->cps * (0.6 + (rand() % 80) / 100.0);
            if (!islower((unsigned char)c) && c != ' ') gap *= 1.6;
            if (rand() % 60 == 0) gap += 0.6;
            p->next_t += gap;
            float err = p->err * (islower((unsigned char)c) || c == ' ' ? 1 : 2.5f);
            if ((rand() % 10000) / 10000.0f < err) { strike(i); continue; }
            if (++p->pos >= tlen) finish(i);
        }
    }
    if (state != ST_TYPING) return;
    // the round ends when only one living typist hasn't finished: that one spins
    int left = 0, last = -1, busy = 0;
    for (int i = 0; i < NP; i++) {
        if (pl[i].spin_until > 0) busy = 1;
        if (pl[i].alive && !pl[i].finished) { left++; last = i; }
    }
    if (busy) return;
    if (alive_count() == 1 && pl[YOU].alive) {          // everyone else is shot
        state = ST_WON; state_t = gclock;
        if (night > best_night) best_night = night;
        play(S_CATCH, 1.5);
        return;
    }
    if (left <= 1 && alive_count() > 1) {
        if (last >= 0) {
            pl[last].finished = 1;
            spin(last, "last to finish");
            if (last != YOU) say("%s is last. the guard spins.", pl[last].name);
        }
        state = ST_BETWEEN;
        state_t = gclock;
    }
}

// ---------------------------------------------------------------- drawing

static void draw_text_box(int y0, int x0, int w) {
    // word-wrapped; what you typed green, the next letter underlined
    Player *p = &pl[YOU];
    int x = x0, y = y0, i = 0;
    while (i < tlen) {
        int j = i;
        while (j < tlen && text[j] != ' ') j++;
        if (x + (j - i) > x0 + w) { x = x0; y += 2; }
        for (int k = i; k <= j && k < tlen; k++) {
            attr_t a = COLOR_PAIR(C_TEXT);
            if (k < p->pos) a = COLOR_PAIR(C_TYPED);
            else if (k == p->pos && p->alive && !p->finished) {
                a = COLOR_PAIR(C_TEXT) | A_BOLD | A_UNDERLINE;
                if (gclock - p->typo_t < 0.35) a = COLOR_PAIR(C_TYPO) | A_BOLD | A_REVERSE;
                cursor_y = y; cursor_x = x;
            } else a = COLOR_PAIR(C_TEXT) | A_DIM;
            cell(y, x++, text[k] == ' ' ? ' ' : text[k], a);
        }
        i = j + 1;
    }
}

static void draw_player(int y, int i) {
    Player *p = &pl[i];
    char line[128];
    attr_t na = i == YOU ? COLOR_PAIR(C_GOLD) | A_BOLD : COLOR_PAIR(C_TEXT) | A_BOLD;
    if (!p->alive) na = COLOR_PAIR(C_TRACK);
    put(y, 2, p->name, na);
    // the bar
    int bw = 46, f = tlen ? p->pos * bw / tlen : 0;
    for (int k = 0; k < bw; k++) {
        attr_t a = !p->alive ? COLOR_PAIR(C_TRACK) : k < f ? (i == YOU ? COLOR_PAIR(C_TYPED) : COLOR_PAIR(C_TEXT)) : COLOR_PAIR(C_TRACK);
        cell(y, 10 + k, k < f ? 0x2588 : 0xB7, a);
    }
    // strikes and the gun
    int x = 10 + bw + 2;
    for (int k = 0; k < 3; k++) cell(y, x + k * 2, 0x25CF, k < p->strikes ? COLOR_PAIR(C_DANGER) | A_BOLD : COLOR_PAIR(C_TRACK));
    x += 8;
    for (int k = 0; k < 6; k++) cell(y, x + k, k < p->bullets ? 0x25A0 : 0xB7, k < p->bullets ? COLOR_PAIR(C_GOLD) : COLOR_PAIR(C_TRACK));
    x += 8;
    if (!p->alive) put(y, x, "shot", COLOR_PAIR(C_DANGER) | (gclock - p->shot_t < 1 ? A_REVERSE | A_BOLD : 0));
    else if (p->spin_until > 0) {
        const char *spinner = "|/-\\";
        snprintf(line, sizeof line, "the guard spins %c", spinner[(int)(gclock * 12) % 4]);
        put(y, x, line, COLOR_PAIR(C_DANGER) | A_BOLD);
    } else if (p->finished && p->finish_rank) { snprintf(line, sizeof line, "done #%d", p->finish_rank); put(y, x, line, COLOR_PAIR(C_TYPED)); }
    else if (gclock - p->typo_t < 0.4) put(y, x, "typo!", COLOR_PAIR(C_TYPO) | A_BOLD);
}

static void draw(void) {
    clear_screen();
    char line[256];
    snprintf(line, sizeof line, "night %d   round %d/4   %d left alive", night, round_no, alive_count());
    put(0, 2, line, COLOR_PAIR(C_TEXT) | A_BOLD);
    if (best_night) { snprintf(line, sizeof line, "best: %d night%s survived", best_night, best_night == 1 ? "" : "s"); put(0, W - (int)strlen(line) - 2, line, DIM); }
    put(2, 10, "progress", DIM);
    put(2, 58, "strikes", DIM);
    put(2, 66, "bullets", DIM);
    for (int i = 0; i < NP; i++) draw_player(4 + i * 2, i);

    int ty = 4 + NP * 2 + 1;
    hline(ty - 1, 2, W - 4, "\xe2\x94\x80", COLOR_PAIR(C_TRACK));
    if (state == ST_COUNT) {
        int n = 3 - (int)(gclock - state_t);
        snprintf(line, sizeof line, "round %d in %d...", round_no, n < 1 ? 1 : n);
        put(ty + 1, 2, line, COLOR_PAIR(C_GOLD) | A_BOLD);
        const char *what[] = {"", "short words", "longer words", "capitals and punctuation", "numbers too"};
        put(ty + 3, 2, what[round_no], DIM);
    } else draw_text_box(ty + 1, 2, W - 6 < 90 ? W - 6 : 90);

    if (state == ST_DEAD) {
        put(H - 4, 2, "BANG.", COLOR_PAIR(C_DANGER) | A_BOLD | A_REVERSE);
        snprintf(line, sizeof line, "you were shot in round %d of night %d. enter to start over", round_no, night);
        put(H - 4, 9, line, COLOR_PAIR(C_DANGER) | A_BOLD);
    } else if (state == ST_WON) {
        snprintf(line, sizeof line, "you lived through night %d. enter for night %d: they type faster", night, night + 1);
        put(H - 4, 2, line, COLOR_PAIR(C_GOLD) | A_BOLD);
    } else if (state == ST_BETWEEN || pl[YOU].finished) {
        double secs = (pl[YOU].finished ? your_finish : gclock) - round_start;
        int correct = tlen;
        if (pl[YOU].finished && secs > 0) {
            snprintf(line, sizeof line, "your round: %.0f wpm, %d typo%s", correct / 5.0 / (secs / 60), your_typos, your_typos == 1 ? "" : "s");
            put(H - 4, 2, line, COLOR_PAIR(C_TYPED));
        }
    }
    if (msg[0] && gclock - msg_t < 3 && state != ST_DEAD) put(H - 3, 2, msg, COLOR_PAIR(C_DANGER) | A_BOLD);
    put(H - 1, 2, "a wrong key sends you back to the start of the word. 3 strikes: the revolver. esc esc quits", DIM);
}

// ---------------------------------------------------------------- save

static char save_path[PATH_MAX];

static void save_init(void) {
    const char *env = getenv("SIXSHOT_SAVE");
    if (env) { snprintf(save_path, sizeof save_path, "%s", env); return; }
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    char dir[PATH_MAX - 16];
    if (xdg && *xdg) snprintf(dir, sizeof dir, "%s/sixshot", xdg);
    else snprintf(dir, sizeof dir, "%s/.local/share/sixshot", home ? home : ".");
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
    fprintf(f, "best %d\nfont %d\nvolume %.2f\n", best_night, font_px, sound_volume);
    fclose(f);
}

static void load(void) {
    FILE *f = fopen(save_path, "r");
    if (!f) return;
    char line[128];
    int n;
    double v;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "best %d", &n) == 1) best_night = n;
        else if (sscanf(line, "font %d", &n) == 1) font_px = n;
        else if (sscanf(line, "volume %lf", &v) == 1) sound_volume = v;
    }
    fclose(f);
}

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
        printf("usage: %s [--reset]\n", argv[0]);
        return 0;
    }
    load();
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    screen_open("sixshot");
    words_load();
    sound_open();
    new_night(1);
    double last = GetTime();
    while (!quit && !WindowShouldClose()) {
        double now = GetTime(), dt = now - last;
        last = now;
        if (dt > 0.1) dt = 0.1;
        if (IsWindowResized()) screen_size();
        gclock += dt;
        read_keys();
        tick();
        draw();
        screen_paint();
    }
    save();
    sound_close();
    CloseWindow();
    return 0;
}
