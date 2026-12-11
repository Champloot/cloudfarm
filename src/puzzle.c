// ---------------------------------------------------------------- puzzles
//
// Turn-based puzzles, like chess problems, with words. Included into
// cloudfarm.c (it uses its screen, sounds and typing buffer).
//
// A board of 3 lanes and 8 columns; your house is on the left. Animals stand
// in cells: a word, a colour (orange, grey, green), small or big, some fast.
// Your turn: you have ink, letters to spend. Typing an animal's word catches
// every animal with that word and costs its letters; a spell costs its
// letters too (spaces are free); a typo burns one. "go" ends your turn
// (free). Their turn: each awake animal steps one cell toward your house,
// a fast one two. A small one stepping into a big one is crushed (caught);
// a big one stepping onto a small one crushes it. One in your house: lost.
// Empty board: solved. Stars for how little ink you spent.
//
// Spells (one by one, as you solve):
//   sleep          the nearest big one falls asleep: it doesn't move again
//   group <colour> every animal of that colour becomes one word:
//                  orange: fox, grey: rat, green: frog

#define PZ_LANES 3
#define PZ_COLS 8
#define PZ_MAX 16
enum { PC_ORANGE, PC_GREY, PC_GREEN };
static const char *const PZ_COLOUR[] = {"orange", "grey", "green"};
static const char *const PZ_GROUP_WORD[] = {"fox", "rat", "frog"};
enum { SP_SLEEP = 1, SP_GROUP = 2 };

typedef struct { int on, lane, col, colour, big, fast, asleep; char word[WLEN]; double caught_at; } PzAnimal;

// A level: ink a turn, the ink of a neat solution (par), the spells it gives,
// and its animals: "lane col word flags", flags: o g e (colour), B big, F fast.
typedef struct { const char *title, *hint; int ink, par, spells; const char *animals[PZ_MAX]; } PzLevel;
static const PzLevel PZ_LEVELS[] = {
    {"catch", "type an animal's word to catch it. each letter costs ink. go ends your turn.",
     10, 6, 0, {"1 5 fox o", "0 7 owl g"}},
    {"not enough ink", "you can't catch them all in one turn. who gets to your house first?",
     8, 16, 0, {"2 1 raccoon g", "0 2 badger g", "1 4 cat o"}},
    {"crushed", "a small one that steps into a big one is crushed. let them walk.",
     6, 10, 0, {"0 2 weasel o", "1 4 bear gB", "1 5 hare oF"}},
    {"sleep", "new spell: sleep. the nearest big one falls asleep and stays put.",
     6, 14, SP_SLEEP, {"0 1 crow g", "1 2 bison gB", "1 3 wasp o", "1 4 gnat e"}},
    {"group", "new spell: group orange. every orange one becomes a fox, and one word catches them all.",
     11, 14, SP_GROUP, {"0 1 weasel o", "1 1 squirrel o", "2 1 chipmunk o"}},
    {"both", "sleep and group. there is a neat way.",
     11, 19, SP_SLEEP | SP_GROUP, {"0 1 squirrel o", "2 1 lemming o", "1 2 bison gB", "1 3 marmot o"}},
};
#define PZ_NLEVELS ((int)(sizeof PZ_LEVELS / sizeof *PZ_LEVELS))

enum { PZ_PLAY, PZ_WON, PZ_LOST };
static struct {
    int on, level, state, ink, turn, spent, typos;
    PzAnimal a[PZ_MAX];
    char msg[120]; double msg_at;
    double turn_until;                 // the chess clock (cfg.puzzle_clock > 0)
} pz;

static int pz_on(void) { return pz.on; }

static void pz_say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(pz.msg, sizeof pz.msg, fmt, ap);
    va_end(ap);
    pz.msg_at = gclock;
}

static int pz_letters(const char *s) { int n = 0; for (; *s; s++) n += *s != ' '; return n; }   // spaces are free

static void pz_new_turn(void) {
    pz.ink = PZ_LEVELS[pz.level].ink;
    pz.turn++;
    if (cfg.puzzle_clock > 0) pz.turn_until = gclock + cfg.puzzle_clock;
}

static void pz_start(int level) {
    const PzLevel *L = &PZ_LEVELS[level];
    memset(pz.a, 0, sizeof pz.a);
    pz.on = 1;
    pz.level = level;
    pz.state = PZ_PLAY;
    pz.turn = 0;
    pz.spent = pz.typos = 0;
    pz.msg[0] = '\0';
    for (int i = 0; i < PZ_MAX && L->animals[i]; i++) {
        PzAnimal *a = &pz.a[i];
        char flags[16] = "";
        if (sscanf(L->animals[i], "%d %d %23s %15s", &a->lane, &a->col, a->word, flags) < 3) continue;
        a->on = 1;
        a->colour = strchr(flags, 'g') ? PC_GREY : strchr(flags, 'e') ? PC_GREEN : PC_ORANGE;
        a->big = strchr(flags, 'B') != NULL;
        a->fast = strchr(flags, 'F') != NULL;
    }
    clear_buf();
    pz_new_turn();
}

static int pz_first_unsolved(void) {
    for (int i = 0; i < PZ_NLEVELS; i++) if (!puzzle_stars[i]) return i;
    return 0;
}
static void pz_open(void) { pz_start(pz_first_unsolved()); }

static int pz_left(void) { int n = 0; for (int i = 0; i < PZ_MAX; i++) n += pz.a[i].on; return n; }
static PzAnimal *pz_at(int lane, int col) {
    for (int i = 0; i < PZ_MAX; i++) if (pz.a[i].on && pz.a[i].lane == lane && pz.a[i].col == col) return &pz.a[i];
    return NULL;
}

static void pz_catch(PzAnimal *a) { a->on = 0; a->caught_at = gclock; }

static void pz_check_won(void) {
    if (pz.state != PZ_PLAY || pz_left()) return;
    const PzLevel *L = &PZ_LEVELS[pz.level];
    int stars = pz.spent <= L->par ? 3 : pz.spent <= L->par + 4 ? 2 : 1;
    if (stars > puzzle_stars[pz.level]) puzzle_stars[pz.level] = stars;
    pz.state = PZ_WON;
    pz_say("solved in %d turns, %d ink (a neat way: %d)", pz.turn, pz.spent, L->par);
    play(S_CATCH, 1.4);
}

// their turn: the nearest to your house moves first
static void pz_their_turn(void) {
    int order[PZ_MAX], n = 0;
    for (int i = 0; i < PZ_MAX; i++) if (pz.a[i].on) order[n++] = i;
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && pz.a[order[j]].col < pz.a[order[j - 1]].col; j--) { int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
    for (int k = 0; k < n; k++) {
        PzAnimal *a = &pz.a[order[k]];
        if (!a->on || a->asleep) continue;
        for (int step = 0; step < (a->fast ? 2 : 1) && a->on; step++) {
            int to = a->col - 1;
            if (to < 0) {                          // it got in
                pz.state = PZ_LOST;
                pz_say("the %s got into your house. retry", a->word);
                play(S_HIT, 1);
                return;
            }
            PzAnimal *b = pz_at(a->lane, to);
            if (!b) { a->col = to; continue; }
            if (!a->big && b->big) { pz_catch(a); pz_say("the %s ran into the %s: crushed!", a->word, b->word); play(S_CATCH, 0.8); break; }
            if (a->big && !b->big) { pz_catch(b); a->col = to; pz_say("the %s crushed the %s!", a->word, b->word); play(S_CATCH, 0.8); continue; }
            break;                                 // same size: it waits behind
        }
    }
    pz_check_won();
}

// ---- what you can type

enum { PZT_WORD, PZT_SLEEP, PZT_GROUP, PZT_GO, PZT_RETRY, PZT_NEXT, PZT_PREV };
typedef int (*PzFn)(const char *s, int kind, int arg, void *ctx);

static int pz_targets(PzFn f, void *ctx) {
    const PzLevel *L = &PZ_LEVELS[pz.level];
    if (f("retry", PZT_RETRY, 0, ctx)) return 1;
    if (pz.state == PZ_WON && pz.level + 1 < PZ_NLEVELS && f("next", PZT_NEXT, 0, ctx)) return 1;
    if (pz.level > 0 && pz.state != PZ_PLAY && f("prev", PZT_PREV, 0, ctx)) return 1;
    if (pz.state != PZ_PLAY) return 0;
    if (f("go", PZT_GO, 0, ctx)) return 1;
    for (int i = 0; i < PZ_MAX; i++) {
        if (!pz.a[i].on) continue;
        int dup = 0;                               // one word, once
        for (int j = 0; j < i; j++) if (pz.a[j].on && !strcmp(pz.a[j].word, pz.a[i].word)) dup = 1;
        if (!dup && f(pz.a[i].word, PZT_WORD, i, ctx)) return 1;
    }
    if (L->spells & SP_SLEEP && f("sleep", PZT_SLEEP, 0, ctx)) return 1;
    if (L->spells & SP_GROUP)
        for (int c = 0; c < 3; c++) {
            char s[24];
            snprintf(s, sizeof s, "group %s", PZ_COLOUR[c]);
            if (f(s, PZT_GROUP, c, ctx)) return 1;
        }
    return 0;
}

static int pz_free(int kind) { return kind == PZT_GO || kind == PZT_RETRY || kind == PZT_NEXT || kind == PZT_PREV; }

typedef struct { const char *p; int kind, arg, n; } PzHit;   // n: unused
static int pz_prefix_fn(const char *s, int kind, int arg, void *ctx) {
    (void)arg;
    PzHit *h = ctx;
    if (strncmp(s, h->p, strlen(h->p))) return 0;
    if (!pz_free(kind) && pz_letters(h->p) > pz.ink) return 0;   // can't afford to type that far
    return 1;
}
static int pz_any_fn(const char *s, int kind, int arg, void *ctx) {   // a prefix, ink or not
    (void)kind; (void)arg;
    PzHit *h = ctx;
    return !strncmp(s, h->p, strlen(h->p));
}
static int pz_longer_fn(const char *s, int kind, int arg, void *ctx) {
    (void)kind; (void)arg;
    PzHit *h = ctx;
    return strlen(s) > strlen(h->p) && !strncmp(s, h->p, strlen(h->p));
}
static int pz_exact_fn(const char *s, int kind, int arg, void *ctx) {
    PzHit *h = ctx;
    if (strcmp(s, h->p)) return 0;
    h->kind = kind; h->arg = arg;
    return 1;
}

static void pz_do(int kind, int arg) {
    const char *typed = buf;
    if (!pz_free(kind)) { pz.ink -= pz_letters(typed); pz.spent += pz_letters(typed); }
    switch (kind) {
    case PZT_WORD: {                               // every animal with this word
        char w[WLEN];
        snprintf(w, sizeof w, "%s", pz.a[arg].word);
        int n = 0;
        for (int i = 0; i < PZ_MAX; i++) if (pz.a[i].on && !strcmp(pz.a[i].word, w)) { pz_catch(&pz.a[i]); n++; }
        if (n > 1) pz_say("%d at once!", n);
        play(S_CATCH, 1 + 0.1 * n);
        pz_check_won();
        break;
    }
    case PZT_SLEEP: {                              // the nearest big one that is awake
        PzAnimal *best = NULL;
        for (int i = 0; i < PZ_MAX; i++) {
            PzAnimal *a = &pz.a[i];
            if (a->on && a->big && !a->asleep && (!best || a->col < best->col)) best = a;
        }
        if (best) { best->asleep = 1; pz_say("the %s falls asleep", best->word); }
        else pz_say("nobody big to put to sleep");
        play(S_KEY, 0.6);
        break;
    }
    case PZT_GROUP: {
        int n = 0;
        for (int i = 0; i < PZ_MAX; i++)
            if (pz.a[i].on && pz.a[i].colour == arg) { snprintf(pz.a[i].word, WLEN, "%s", PZ_GROUP_WORD[arg]); n++; }
        pz_say("%d %s ones: they are all %s now", n, PZ_COLOUR[arg], PZ_GROUP_WORD[arg]);
        play(S_KEY, 0.8);
        break;
    }
    case PZT_GO: pz_their_turn(); if (pz.state == PZ_PLAY) pz_new_turn(); break;
    case PZT_RETRY: pz_start(pz.level); return;
    case PZT_NEXT: pz_start(pz.level + 1); return;
    case PZT_PREV: pz_start(pz.level - 1); return;
    }
    clear_buf();
}

static void pz_complete(void) {
    PzHit h = {buf, -1, -1, 0};
    if (pz_targets(pz_exact_fn, &h)) pz_do(h.kind, h.arg);
}

static void pz_key(int ch) {
    if (ch == 27) { pz.on = 0; clear_buf(); return; }
    if (ch == 127 || ch == 8) { if (blen) buf[--blen] = '\0'; return; }
    if (ch == 23 || ch == 21) { clear_buf(); return; }
    if (ch == '\n' || ch == '\r') { if (blen) pz_complete(); return; }
    if (ch < 32 || ch > 126 || blen >= WLEN + 6) return;
    ch = tolower(ch);
    if (ch == ' ' && blen == 0) return;
    buf[blen] = (char)ch;
    buf[blen + 1] = '\0';
    PzHit h = {buf, -1, -1, 0};
    if (!pz_targets(pz_prefix_fn, &h)) {
        // out of ink for that, or a typo: a typo burns a letter of ink
        int would = pz_targets(pz_any_fn, &(PzHit){buf, 0, 0, 0});   // right letter, but no ink to type it
        buf[blen] = '\0';
        if (would) pz_say("not enough ink for that: %d left. go ends your turn", pz.ink);
        else if (pz.state == PZ_PLAY) {
            typo_until = gclock + 0.2;
            st.typos++;
            if (pz.ink > 0) { pz.ink--; pz.spent++; pz.typos++; }
            play(S_TYPO, 1);
        }
        return;
    }
    blen++;
    play(S_KEY, 1 + 0.05 * (blen < 12 ? blen : 12));
    if (!pz_targets(pz_longer_fn, &(PzHit){buf, 0, 0, 0})) pz_complete();
}

static void pz_tick(void) {
    if (!pz.on || pz.state != PZ_PLAY || cfg.puzzle_clock <= 0) return;
    if (gclock >= pz.turn_until) { clear_buf(); pz_say("time! their turn"); pz_their_turn(); if (pz.state == PZ_PLAY) pz_new_turn(); }
}

// ---- drawing

static int pz_box_pair(const PzAnimal *a) { return a->colour == PC_GREY ? B_ROCK : a->colour == PC_GREEN ? B_PLANT : B_BEAST; }

static void draw_puzzle(void) {
    const PzLevel *L = &PZ_LEVELS[pz.level];
    char s[200];
    snprintf(s, sizeof s, "puzzle %d of %d: %s", pz.level + 1, PZ_NLEVELS, L->title);
    put(1, 2, s, A_BOLD);
    int x = (int)strlen(s) + 4;
    for (int i = 0; i < PZ_NLEVELS; i++) {     // your stars so far
        snprintf(s, sizeof s, "%d", i + 1);
        put(1, x, s, i == pz.level ? A_BOLD | A_UNDERLINE : DIM);
        for (int k = 0; k < 3; k++) putu(1, x + 1 + k, k < puzzle_stars[i] ? "★" : "·", k < puzzle_stars[i] ? COLOR_PAIR(C_SUN) | A_BOLD : DIM);
        x += 6;
    }
    put(2, 2, L->hint, DIM);

    // the board
    int top = 4, cw = (W - 8) / PZ_COLS, x0 = 7;
    for (int k = 0; k < PZ_LANES; k++) {
        int y = top + k * 4;
        fill_box(y, 0, 6, 3, B_HERO, k == 1 ? "home" : NULL);
        for (int c = 0; c < PZ_COLS; c++) {
            int cx = x0 + c * cw;
            for (int r = 0; r < 3; r++) for (int i = 0; i < cw - 1; i++) cell(y + r, cx + i, ' ', COLOR_PAIR(B_DARK));
            put(y + 3, cx, "", 0);
        }
    }
    for (int i = 0; i < PZ_MAX; i++) {
        PzAnimal *a = &pz.a[i];
        if (!a->on) continue;
        int y = top + a->lane * 4, cx = x0 + a->col * cw, w = cw - 1, pair = pz_box_pair(a);
        int n = (int)strlen(a->word);
        if (a->big) fill_box(y, cx, w, 3, pair, NULL);
        else fill_box(y + 1, cx, w, 2, pair, NULL);   // a small one: as wide, lower
        const char *tag = a->asleep ? "zzz" : a->big && a->fast ? "BIG fast" : a->big ? "BIG" : a->fast ? "fast" : NULL;
        if (tag) put(a->big ? y : y + 1, cx + 1, tag, COLOR_PAIR(pair) | A_DIM);
        int mine = pz.state == PZ_PLAY && blen && !strncmp(a->word, buf, (size_t)blen) ? blen : 0;
        int wx = cx + (w - n) / 2, wy = y + (a->big ? 1 : 2);
        for (int c = 0; c < n; c++) {
            char ch[2] = {a->word[c], 0};
            put(wy, wx + c, ch, c < mine ? COLOR_PAIR(B_HIT) | A_BOLD : COLOR_PAIR(pair) | A_BOLD);
        }
        if (!a->asleep && pz.state == PZ_PLAY)     // where it goes next
            put(y + 1, cx - 1, a->fast ? "«" : "<", COLOR_PAIR(C_DANGER) | A_BOLD);
    }

    // ink, turn, spells
    int y = top + PZ_LANES * 4;
    put(y, 2, "ink", A_BOLD);
    for (int i = 0; i < L->ink; i++) putu(y, 6 + i, i < pz.ink ? "■" : "·", i < pz.ink ? COLOR_PAIR(C_WATER) | A_BOLD : DIM);
    snprintf(s, sizeof s, "%d of %d     turn %d     spent %d   (a neat way: %d)", pz.ink, L->ink, pz.turn, pz.spent, L->par);
    put(y, 8 + L->ink, s, A_BOLD);
    if (cfg.puzzle_clock > 0 && pz.state == PZ_PLAY) {
        snprintf(s, sizeof s, "%.0f s", ceil(pz.turn_until - gclock));
        put(y, W - 8, s, COLOR_PAIR(C_DANGER) | A_BOLD);
    }
    y += 2;
    if (L->spells) {
        put(y, 2, "spells:", A_BOLD);
        int sx = 10;
        if (L->spells & SP_SLEEP) {
            word_at(y, sx, "sleep", A_BOLD);
            put(y + 1, sx, "5: the nearest big one sleeps", DIM);
            sx += 34;
        }
        if (L->spells & SP_GROUP) {
            put(y, sx, "group orange / grey / green", A_BOLD);
            put(y + 1, sx, "11 / 9 / 10: all that colour become fox / rat / frog", DIM);
        }
        y += 3;
    }
    put(y, 2, "go: end your turn (free)   retry   esc: home   a typo burns a letter of ink", DIM);
    if (pz.msg[0]) put(y + 2, 2, pz.msg, pz.state == PZ_LOST ? COLOR_PAIR(C_DANGER) | A_BOLD : pz.state == PZ_WON ? COLOR_PAIR(C_SUN) | A_BOLD : COLOR_PAIR(C_CORN) | A_BOLD);
    if (pz.state == PZ_WON) {
        int stars = pz.spent <= L->par ? 3 : pz.spent <= L->par + 4 ? 2 : 1;
        snprintf(s, sizeof s, "%s   %s", stars == 3 ? "★★★" : stars == 2 ? "★★·" : "★··", pz.level + 1 < PZ_NLEVELS ? "next / retry" : "all solved! retry");
        putu(y + 3, 2, s, COLOR_PAIR(C_SUN) | A_BOLD);
    }
}
