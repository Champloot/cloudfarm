// ---------------------------------------------------------------- chain
//
// Like a marble shooter (Zuma), with words. Included into cloudfarm.c.
//
// A long path snakes across the screen, row by row, to your house at its
// end. A chain of animals crawls along it, pushed from the back; each one
// has a colour and a word. Type a word and that animal leaves the chain:
// a gap. The part in front stops; the back keeps coming and closes it. If
// the two animals that meet are the same colour, the front part is pulled
// back to them at once. When a gap closes with three or more of one colour
// in a row, they pop - and the new gap may close the same way: a chain
// reaction. Only animals you type give mana; mana buys spells:
//   stop          the chain stands still a while
//   back          the chain rolls back a bit
//   paint <word>  that animal takes the colour of the one before it
// The head of the chain in your house: lost. All of them gone: solved.

#define CH_MAX 96
#define CH_CONNECT 2                   // a path's turn down to the next row, in columns
enum { CC_ORANGE, CC_GREY, CC_GREEN, CC_BLUE, CC_PURPLE, CH_NCOLOURS };
static const char *const CH_COLOUR[] = {"orange", "grey", "green", "blue", "purple"};

typedef struct { int on, len, colour; double s; char word[WLEN]; } ChBead;   // s: its front, along the path

typedef struct { const char *title, *hint; int colours, count; double speed, intro; } ChLevel;
static const ChLevel CH_LEVELS[] = {
    {"three colours", "type an animal to take it out. when a gap closes, three of a colour in a row pop.",
     3, 30, 2.5, 0.3},
    {"four colours", "take out the one between two of a colour: they come together and pop. mana buys spells.",
     4, 45, 3.2, 0.35},
    {"faster", "use stop and back when it gets close. paint <word> makes a three.",
     4, 60, 4.0, 0.4},
};
#define CH_NLEVELS ((int)(sizeof CH_LEVELS / sizeof *CH_LEVELS))
#define CH_STOP_COST 3
#define CH_BACK_COST 5
#define CH_PAINT_COST 2
#define CH_MANA_MAX 10

enum { CH_PLAY, CH_WON, CH_LOST };
static struct {
    int on, level, state;
    ChBead b[CH_MAX]; int n;           // the chain, front (nearest your house) first
    int spawned, caught, popped, combo, best_combo, mana;
    double stop_until, back_until, last_pop;
    char msg[120]; double msg_at;
    double started;
} ch;

static int ch_on(void) { return ch.on; }

static void ch_say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(ch.msg, sizeof ch.msg, fmt, ap);
    va_end(ap);
    ch.msg_at = gclock;
}

// ---- the path: rows from the top, left to right, then right to left ...

static int ch_top(void) { return 4; }
static int ch_rows(void) { return (H - 7 - ch_top()) / 2; }
static int ch_x0(void) { return 2; }
static int ch_x1(void) { return W - 3; }
static int ch_row_len(void) { return ch_x1() - ch_x0() + 1; }
static double ch_path_len(void) { return ch_rows() * (ch_row_len() + CH_CONNECT) - CH_CONNECT - 6; }   // 6: your house

// where along the path s is on the screen: row and x
static void ch_where(double s, int *row, int *x) {
    int per = ch_row_len() + CH_CONNECT, r = (int)floor(s / per);
    if (s < 0) r = 0;
    if (r >= ch_rows()) r = ch_rows() - 1;
    double u = s - r * per;
    if (u < 0) u = 0;
    if (u > ch_row_len() - 1) u = ch_row_len() - 1;     // on a turn: at the row's end
    *row = r;
    *x = r % 2 == 0 ? ch_x0() + (int)u : ch_x1() - (int)u;
}

static double ch_back(const ChBead *b) { return b->s - b->len; }

// ---- the chain

static int ch_word_used(const char *w) {
    for (int i = 0; i < ch.n; i++) if (!strcmp(ch.b[i].word, w)) return 1;
    return 0;
}

static void ch_spawn(double front) {               // a new one at the back
    if (ch.n >= CH_MAX) return;
    const ChLevel *L = &CH_LEVELS[ch.level];
    ChBead *b = &ch.b[ch.n++];
    memset(b, 0, sizeof *b);
    const char *w = ANIMALS[0];
    for (int tries = 0; tries < 200; tries++) {
        w = ANIMALS[rand() % NANIMALS];
        if (strlen(w) >= 3 && strlen(w) <= 7 && !ch_word_used(w)) break;
    }
    snprintf(b->word, WLEN, "%s", w);
    b->on = 1;
    b->len = (int)strlen(w) + 2;
    b->colour = rand() % L->colours;
    b->s = front;
    ch.spawned++;
}

static void ch_compact(void) {
    int k = 0;
    for (int i = 0; i < ch.n; i++) if (ch.b[i].on) ch.b[k++] = ch.b[i];
    ch.n = k;
}

static int ch_touching(int i) { return i + 1 < ch.n && ch_back(&ch.b[i]) - ch.b[i + 1].s < 0.05; }   // i and the one behind it

// a gap just closed between i and i+1: three or more of a colour in a row pop
static int ch_check_pop(int i) {
    if (i < 0 || i + 1 >= ch.n || ch.b[i].colour != ch.b[i + 1].colour) return 0;
    int c = ch.b[i].colour, a = i, z = i + 1;
    while (a > 0 && ch_touching(a - 1) && ch.b[a - 1].colour == c) a--;
    while (z + 1 < ch.n && ch_touching(z) && ch.b[z + 1].colour == c) z++;
    if (z - a + 1 < 3) return 0;
    for (int k = a; k <= z; k++) ch.b[k].on = 0;
    int n = z - a + 1;
    ch.popped += n;
    ch.combo = gclock - ch.last_pop < 2.5 ? ch.combo + 1 : 1;
    if (ch.combo > ch.best_combo) ch.best_combo = ch.combo;
    ch.last_pop = gclock;
    if (ch.combo > 1) ch_say("%d %s popped!  combo x%d", n, CH_COLOUR[c], ch.combo);
    else ch_say("%d %s popped!", n, CH_COLOUR[c]);
    play(S_CATCH, 1 + 0.15 * ch.combo);
    ch_compact();
    return 1;
}

static void ch_start(int level) {
    memset(&ch, 0, sizeof ch);
    ch.on = 1;
    ch.level = level;
    ch.state = CH_PLAY;
    ch.started = gclock;
    clear_buf();
}
static void ch_open(void) {
    int level = 0;
    while (level < CH_NLEVELS - 1 && chain_done[level]) level++;
    ch_start(level);
}

static void ch_tick(double dt) {
    if (!ch.on || ch.state != CH_PLAY) return;
    const ChLevel *L = &CH_LEVELS[ch.level];
    double P = ch_path_len(), v = L->speed;
    int intro = ch.n == 0 || ch.b[0].s < L->intro * P;
    if (intro && ch.spawned < L->count) v *= 10;          // it rolls in fast at first
    // gaps before: to find the ones that close this tick
    int gap_before[CH_MAX];
    for (int i = 0; i + 1 < ch.n; i++) gap_before[i] = !ch_touching(i);
    if (gclock < ch.back_until) {                         // back: the whole chain rolls back
        for (int i = 0; i < ch.n; i++) ch.b[i].s = fmax(ch.b[i].s - 2.5 * L->speed * dt, (double)ch.b[i].len);
    } else {
        // the back part is pushed (unless stopped); a front part whose end
        // matches the colour across the gap is pulled back to it
        double push = gclock < ch.stop_until ? 0 : v * dt;
        int start = ch.n - 1;
        while (start > 0 && ch_touching(start - 1)) start--;   // the back part: start..n-1
        for (int i = start; i < ch.n; i++) ch.b[i].s += push;
        for (int i = 0; i + 1 < ch.n; i++) {
            if (ch_touching(i) || ch.b[i].colour != ch.b[i + 1].colour) continue;
            int a = i;                                    // the part in front of the gap: ..i
            while (a > 0 && ch_touching(a - 1)) a--;
            double pull = fmin(3 * L->speed * dt, ch_back(&ch.b[i]) - ch.b[i + 1].s);
            for (int k = a; k <= i; k++) ch.b[k].s -= pull;
        }
    }
    for (int i = ch.n - 2; i >= 0; i--) {                 // nothing overlaps: the back pushes the front on
        double min = ch.b[i + 1].s + ch.b[i].len;
        if (ch.b[i].s < min) ch.b[i].s = min;
    }
    // gaps that closed: maybe a pop (then look again: the chain changed)
    for (int i = 0; i + 1 < ch.n; i++)
        if (gap_before[i] && ch_touching(i) && ch_check_pop(i)) break;
    // new ones come in at the back
    if (ch.spawned < L->count && (ch.n == 0 || ch_back(&ch.b[ch.n - 1]) >= 0))
        ch_spawn(ch.n ? ch_back(&ch.b[ch.n - 1]) : 0);
    // the end
    if (ch.n && ch.b[0].s >= P) {
        ch.state = CH_LOST;
        ch_say("the %s got into your house. retry", ch.b[0].word);
        play(S_HIT, 1);
    } else if (!ch.n && ch.spawned >= L->count) {
        ch.state = CH_WON;
        chain_done[ch.level] = 1;
        ch_say("solved! %d typed, %d popped, best combo x%d", ch.caught, ch.popped, ch.best_combo);
        play(S_CATCH, 1.4);
    }
}

// ---- what you type

enum { CHT_WORD, CHT_STOP, CHT_BACK, CHT_PAINT, CHT_RETRY, CHT_NEXT, CHT_PREV };
typedef int (*ChFn)(const char *s, int kind, int arg, void *ctx);

static int ch_targets(ChFn f, void *ctx) {
    if (f("retry", CHT_RETRY, 0, ctx)) return 1;
    if (ch.state != CH_PLAY) {
        if (ch.state == CH_WON && ch.level + 1 < CH_NLEVELS && f("next", CHT_NEXT, 0, ctx)) return 1;
        if (ch.level > 0 && f("prev", CHT_PREV, 0, ctx)) return 1;
        return 0;
    }
    for (int i = 0; i < ch.n; i++) if (f(ch.b[i].word, CHT_WORD, i, ctx)) return 1;
    if (ch.mana >= CH_STOP_COST && f("stop", CHT_STOP, 0, ctx)) return 1;
    if (ch.mana >= CH_BACK_COST && f("back", CHT_BACK, 0, ctx)) return 1;
    if (ch.mana >= CH_PAINT_COST)
        for (int i = 0; i < ch.n; i++) {
            char s[WLEN + 8];
            snprintf(s, sizeof s, "paint %s", ch.b[i].word);
            if (f(s, CHT_PAINT, i, ctx)) return 1;
        }
    return 0;
}

typedef struct { const char *p; int kind, arg; } ChHit;
static int ch_prefix_fn(const char *s, int kind, int arg, void *ctx) { (void)kind; (void)arg; const char *p = ((ChHit *)ctx)->p; return !strncmp(s, p, strlen(p)); }
static int ch_longer_fn(const char *s, int kind, int arg, void *ctx) { (void)kind; (void)arg; const char *p = ((ChHit *)ctx)->p; return strlen(s) > strlen(p) && !strncmp(s, p, strlen(p)); }
static int ch_exact_fn(const char *s, int kind, int arg, void *ctx) {
    ChHit *h = ctx;
    if (strcmp(s, h->p)) return 0;
    h->kind = kind; h->arg = arg;
    return 1;
}

static void ch_do(int kind, int arg) {
    switch (kind) {
    case CHT_WORD:                                 // out of the chain: a gap
        ch.b[arg].on = 0;
        ch_compact();
        ch.caught++;
        if (ch.mana < CH_MANA_MAX) ch.mana++;
        play(S_CATCH, 1);
        break;
    case CHT_STOP: ch.mana -= CH_STOP_COST; ch.stop_until = gclock + 3; ch_say("stop! the chain stands still"); play(S_KEY, 0.6); break;
    case CHT_BACK: ch.mana -= CH_BACK_COST; ch.back_until = gclock + 2; ch_say("back! the chain rolls back"); play(S_KEY, 0.5); break;
    case CHT_PAINT: {                              // the colour of the one in front, or else behind
        ChBead *b = &ch.b[arg];
        int from = arg > 0 && ch_touching(arg - 1) ? arg - 1 : arg + 1 < ch.n && ch_touching(arg) ? arg + 1 : -1;
        ch.mana -= CH_PAINT_COST;
        if (from < 0) { ch_say("the %s has nobody next to it", b->word); break; }
        b->colour = ch.b[from].colour;
        ch_say("the %s is %s now", b->word, CH_COLOUR[b->colour]);
        play(S_KEY, 0.8);
        if (!ch_check_pop(arg > 0 ? arg - 1 : arg)) ch_check_pop(arg);
        break;
    }
    case CHT_RETRY: ch_start(ch.level); return;
    case CHT_NEXT: ch_start(ch.level + 1); return;
    case CHT_PREV: ch_start(ch.level - 1); return;
    }
    clear_buf();
}

static void ch_complete(void) {
    ChHit h = {buf, -1, -1};
    if (ch_targets(ch_exact_fn, &h)) ch_do(h.kind, h.arg);
}

static void ch_key(int ch_) {
    if (ch_ == 27) { ch.on = 0; clear_buf(); return; }
    if (ch_ == 127 || ch_ == 8) { if (blen) buf[--blen] = '\0'; return; }
    if (ch_ == 23 || ch_ == 21) { clear_buf(); return; }
    if (ch_ == '\n' || ch_ == '\r') { if (blen) ch_complete(); return; }
    if (ch_ < 32 || ch_ > 126 || blen >= WLEN + 6) return;
    ch_ = tolower(ch_);
    if (ch_ == ' ' && blen == 0) return;
    buf[blen] = (char)ch_;
    buf[blen + 1] = '\0';
    if (!ch_targets(ch_prefix_fn, &(ChHit){buf, 0, 0})) {   // a typo
        buf[blen] = '\0';
        typo_until = gclock + 0.2;
        st.typos++;
        play(S_TYPO, 1);
        return;
    }
    blen++;
    play(S_KEY, 1 + 0.05 * (blen < 12 ? blen : 12));
    if (!ch_targets(ch_longer_fn, &(ChHit){buf, 0, 0})) ch_complete();
}

// ---- drawing

static int ch_pair(int c) { return c == CC_GREY ? B_ROCK : c == CC_GREEN ? B_PLANT : c == CC_BLUE ? B_SUNK : c == CC_PURPLE ? B_GOLEM : B_BEAST; }

static void draw_chain(void) {
    const ChLevel *L = &CH_LEVELS[ch.level];
    char s[160];
    snprintf(s, sizeof s, "chain %d of %d: %s", ch.level + 1, CH_NLEVELS, L->title);
    put(1, 2, s, A_BOLD);
    int x = (int)strlen(s) + 4;
    for (int i = 0; i < CH_NLEVELS; i++) {
        snprintf(s, sizeof s, "%d%s", i + 1, chain_done[i] ? "★" : "·");
        putu(1, x, s, i == ch.level ? A_BOLD | A_UNDERLINE : chain_done[i] ? COLOR_PAIR(C_SUN) | A_BOLD : DIM);
        x += 5;
    }
    put(2, 2, L->hint, DIM);

    // the path
    int top = ch_top(), R = ch_rows();
    for (int r = 0; r < R; r++) {
        int y = top + r * 2;
        hline_u(y, ch_x0(), ch_row_len(), "·", DIM);
        if (r + 1 < R) put(y + 1, r % 2 == 0 ? ch_x1() : ch_x0(), "|", DIM);
    }
    {                                              // your house, at the end
        int row, hx;
        ch_where(ch_path_len() + 3, &row, &hx);
        fill_box(top + row * 2, (row % 2 == 0 ? ch_x1() - 5 : ch_x0()), 6, 1, B_HERO, "home");
    }
    // the chain
    for (int i = ch.n - 1; i >= 0; i--) {
        ChBead *b = &ch.b[i];
        if (ch_back(b) < -0.5) continue;           // not on the path yet
        // its row: where its middle is; then its cells along that row, left to right on screen
        int per = ch_row_len() + CH_CONNECT, row = (int)floor((b->s - b->len / 2.0) / per);
        if (row < 0) row = 0;
        if (row >= R) row = R - 1;
        double ub = ch_back(b) - row * per, uf = b->s - row * per;
        double fl = row % 2 == 0 ? ch_x0() + ub : ch_x1() - uf + 1;   // its left edge, in columns
        int left = (int)floor(fl);                // near a turn it goes round the corner: cut off at the row's ends
        int y = top + row * 2, pair = ch_pair(b->colour), n = (int)strlen(b->word);
        draw_dx = (float)(fl - left);
        for (int c = 0; c < b->len - 1; c++)          // a gap of one between them, so the same colours don't run together
            if (left + c >= ch_x0() && left + c <= ch_x1()) cell(y, left + c, ' ', COLOR_PAIR(pair));
        int mine = ch.state == CH_PLAY && blen && !strncmp(b->word, buf, (size_t)blen) ? blen : 0;
        int paint = ch.state == CH_PLAY && blen > 6 && !strncmp(buf, "paint ", 6) && !strncmp(b->word, buf + 6, (size_t)(blen - 6)) ? blen - 6 : 0;
        for (int c = 0; c < n; c++) {
            char cc[2] = {b->word[c], 0};
            int cx = left + c + (b->len - 1 - n) / 2;
            if (cx < ch_x0() || cx > ch_x1()) continue;
            put(y, cx, cc, c < mine ? COLOR_PAIR(B_HIT) | A_BOLD : c < paint ? COLOR_PAIR(B_OWL) | A_BOLD : COLOR_PAIR(pair) | A_BOLD);
        }
        draw_dx = 0;
    }

    // mana, spells, counts
    int y = top + R * 2;
    put(y, 2, "mana", A_BOLD);
    for (int i = 0; i < CH_MANA_MAX; i++) putu(y, 7 + i, i < ch.mana ? "■" : "·", i < ch.mana ? COLOR_PAIR(C_GOLEM) | A_BOLD : DIM);
    snprintf(s, sizeof s, "stop %d   back %d   paint <word> %d", CH_STOP_COST, CH_BACK_COST, CH_PAINT_COST);
    put(y, 19, s, A_BOLD);
    snprintf(s, sizeof s, "typed %d   popped %d   to come %d   %s", ch.caught, ch.popped, L->count - ch.spawned,
             gclock < ch.stop_until ? "stopped" : gclock < ch.back_until ? "rolling back" : "");
    put(y, W - 2 - (int)strlen(s), s, DIM);
    if (ch.msg[0] && (gclock - ch.msg_at < 4 || ch.state != CH_PLAY))
        put(y + 1, 2, ch.msg, ch.state == CH_LOST ? COLOR_PAIR(C_DANGER) | A_BOLD : ch.state == CH_WON ? COLOR_PAIR(C_SUN) | A_BOLD : COLOR_PAIR(C_CORN) | A_BOLD);
    if (ch.state != CH_PLAY)
        put(y + 2, 2, ch.state == CH_WON ? (ch.level + 1 < CH_NLEVELS ? "next / retry / esc" : "all done! retry / esc") : "retry / esc", A_BOLD);
}
