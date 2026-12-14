// lava: pac-man in a tower whose floor is lava. The maze goes up forever, the
// lava comes up after you, faster the longer you live (and faster still when
// you get far ahead, so it never lets go). Dots and ghosts as you know them;
// the lava takes ghosts too. How high can you get?

#define _POSIX_C_SOURCE 200809L
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "raylib.h"
#include "sound.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
EM_JS(void, web_save, (const char *s), { try { localStorage.setItem("lava-tower", UTF8ToString(s)); } catch (e) {} });
EM_JS(char *, web_load, (void), {
    var s = null;
    try { s = localStorage.getItem("lava-tower"); } catch (e) {}
    if (s === null) return 0;
    var n = lengthBytesUTF8(s) + 1, p = _malloc(n);
    stringToUTF8(s, p, n);
    return p;
});
EM_JS(int, page_w, (void), { return Math.round(window.innerWidth * (window.devicePixelRatio || 1)); });
EM_JS(int, page_h, (void), { return Math.round(window.innerHeight * (window.devicePixelRatio || 1)); });
EM_JS(void, page_fit, (void), {
    var c = document.getElementById("canvas");
    c.style.width = window.innerWidth + "px";
    c.style.height = window.innerHeight + "px";
});
#endif

// ---------------------------------------------------------------- the tower
// World rows count up from the bottom. Each chunk is CHUNK rows: a maze of rooms
// on the odd cells, mirrored left to right like pac-man's, with loops in it.

#define MW 21
#define CHUNK 14
#define MAXROWS 24000
static unsigned char wall[MAXROWS][MW];
static unsigned char dot[MAXROWS][MW];       // 1 a dot, 2 a power pellet
static int built;                            // rows made so far

static int rnd(int n) { return rand() % n; }

static void build_chunk(void) {
    int y0 = built;
    if (y0 + CHUNK > MAXROWS) return;
    for (int y = y0; y < y0 + CHUNK; y++)
        for (int x = 0; x < MW; x++) { wall[y][x] = 1; dot[y][x] = 0; }
    // the left half's rooms: columns 1,3,5,7,9 and rows y0+1, y0+3, ... y0+13
    enum { RC = 5, RR = CHUNK / 2 };
    int seen[RR][RC] = {{0}}, stack[RR * RC][2], sp = 0;
    #define ROOM(r, c) wall[y0 + 1 + 2 * (r)][1 + 2 * (c)]
    int r = rnd(RR), c = rnd(RC);
    seen[r][c] = 1; ROOM(r, c) = 0;
    stack[sp][0] = r; stack[sp][1] = c; sp++;
    while (sp) {                                  // a random depth-first maze
        r = stack[sp - 1][0]; c = stack[sp - 1][1];
        int opts[4][2], n = 0;
        int dr[4] = {1, -1, 0, 0}, dc[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; k++) {
            int nr = r + dr[k], nc = c + dc[k];
            if (nr >= 0 && nr < RR && nc >= 0 && nc < RC && !seen[nr][nc]) { opts[n][0] = nr; opts[n][1] = nc; n++; }
        }
        if (!n) { sp--; continue; }
        int k = rnd(n), nr = opts[k][0], nc = opts[k][1];
        wall[y0 + 1 + r + nr][1 + c + nc] = 0;    // the wall between
        ROOM(nr, nc) = 0;
        seen[nr][nc] = 1;
        stack[sp][0] = nr; stack[sp][1] = nc; sp++;
    }
    // loops: most dead ends get a second way out
    for (r = 0; r < RR; r++)
        for (c = 0; c < RC; c++) {
            int y = y0 + 1 + 2 * r, x = 1 + 2 * c, open = 0;
            open += !wall[y + 1 < y0 + CHUNK ? y + 1 : y][x] && y + 1 < y0 + CHUNK;
            open += !wall[y - 1][x] && y - 1 > y0;
            open += !wall[y][x + 1] && x + 1 < 10;
            open += !wall[y][x - 1] && x - 1 > 0;
            if (open <= 1 && rnd(10) < 8) {
                int k = rnd(4);
                for (int t = 0; t < 4; t++, k = (k + 1) % 4) {
                    int wy = y + (k == 0) - (k == 1), wx = x + (k == 2) - (k == 3);
                    if (wy <= y0 || wy >= y0 + CHUNK - 1 + (CHUNK % 2) || wx <= 0 || wx >= 10) continue;
                    if (wall[wy][wx]) { wall[wy][wx] = 0; break; }
                }
            }
        }
    // ways down into the chunk below (the bottom row is the wall between them)
    if (y0 > 0) for (int k = 0; k < 2; k++) wall[y0][1 + 2 * rnd(RC)] = 0;
    // the middle column: a few doors between the halves
    for (r = 0; r < RR; r++) if (rnd(3) == 0 || r == 2) wall[y0 + 1 + 2 * r][10] = 0;
    // mirror the left half onto the right
    for (int y = y0; y < y0 + CHUNK; y++)
        for (int x = 0; x < 10; x++) wall[y][MW - 1 - x] = wall[y][x];
    for (int y = y0; y < y0 + CHUNK; y++) wall[y][0] = wall[y][MW - 1] = 1;
    // dots everywhere open, a power pellet or two
    for (int y = y0; y < y0 + CHUNK; y++)
        for (int x = 0; x < MW; x++) if (!wall[y][x]) dot[y][x] = 1;
    int pr = y0 + 1 + 2 * rnd(RR);
    dot[pr][1] = dot[pr][MW - 2] = 2;
    built += CHUNK;
}

static int is_wall(int x, int y) {
    if (x < 0 || x >= MW || y < 0) return 1;
    while (y >= built && built + CHUNK <= MAXROWS) build_chunk();
    if (y >= built) return 1;
    return wall[y][x];
}

// ---------------------------------------------------------------- movers

typedef struct { float x, y; int dx, dy, want_dx, want_dy; float speed; } Mover;
enum { G_CHASE, G_SCARED, G_EATEN };
typedef struct { Mover m; int alive, mode, kind; Color col; } Ghost;

#define MAXG 24
static Mover pac;
static Ghost ghosts[MAXG];
static int nghosts;
static float lava;                  // the lava's surface, in rows
static float scared_t;              // power pellet time left
static int score, best, best_height, height, dead, eaten_chain;
static double gclock, dead_t;
static int ghost_chunk;             // ghosts are put in chunks up to here

static int at_centre(const Mover *m) { return fabsf(m->x - roundf(m->x)) < 0.001f && fabsf(m->y - roundf(m->y)) < 0.001f; }

// moves m by up to `step` cells; at each cell centre `choose` may turn it
static void move(Mover *m, float step, void (*choose)(Mover *, void *), void *arg) {
    while (step > 1e-5f) {
        if (at_centre(m)) {
            m->x = roundf(m->x); m->y = roundf(m->y);
            if (choose) choose(m, arg);
            int cx = (int)m->x, cy = (int)m->y;
            if ((m->want_dx || m->want_dy) && !is_wall(cx + m->want_dx, cy + m->want_dy)) { m->dx = m->want_dx; m->dy = m->want_dy; }
            if (is_wall(cx + m->dx, cy + m->dy)) { m->dx = m->dy = 0; return; }
            if (!m->dx && !m->dy) return;
        }
        // distance to the next centre along the way
        float tx = m->dx ? (m->dx > 0 ? floorf(m->x) + 1 : ceilf(m->x) - 1) : m->x;
        float ty = m->dy ? (m->dy > 0 ? floorf(m->y) + 1 : ceilf(m->y) - 1) : m->y;
        float d = fabsf(tx - m->x) + fabsf(ty - m->y);
        if (d > step) { m->x += m->dx * step; m->y += m->dy * step; return; }
        m->x = tx; m->y = ty; step -= d;
        // reversing is allowed between centres for pac-man
        (void)0;
    }
}

static void ghost_choose(Mover *m, void *arg) {
    Ghost *g = arg;
    int cx = (int)m->x, cy = (int)m->y, best_k = -1;
    float best_d = 1e9f;
    int ddx[4] = {0, -1, 0, 1}, ddy[4] = {1, 0, -1, 0};
    float tx = pac.x, ty = pac.y;
    if (g->kind == 1) { tx += pac.dx * 4; ty += pac.dy * 4; }     // pinky aims ahead
    if (g->mode == G_EATEN) { tx = m->x; ty = pac.y + 24; }        // eaten: the eyes fly off up the tower
    for (int k = 0; k < 4; k++) {
        int nx = cx + ddx[k], ny = cy + ddy[k];
        if (is_wall(nx, ny)) continue;
        if (ddx[k] == -m->dx && ddy[k] == -m->dy && (m->dx || m->dy)) continue;   // no turning back
        if (ny < lava + 0.5f) continue;                                          // not into the lava
        float d = (nx - tx) * (nx - tx) + (ny - ty) * (ny - ty);
        if (g->mode == G_SCARED) d = -d + rnd(20);
        if (g->kind == 3 && rnd(3) == 0) d = (float)rnd(400);                    // clyde wanders
        if (d < best_d) { best_d = d; best_k = k; }
    }
    if (best_k < 0) { m->want_dx = -m->dx; m->want_dy = -m->dy; return; }
    m->want_dx = ddx[best_k]; m->want_dy = ddy[best_k];
}

static const Color GCOL[4] = {{230, 60, 60, 255}, {250, 150, 200, 255}, {80, 210, 230, 255}, {250, 170, 70, 255}};

static void spawn_ghosts(void) {               // a ghost or two in every new chunk above
    while (ghost_chunk + CHUNK < built && ghost_chunk < MAXROWS - CHUNK) {
        ghost_chunk += CHUNK;
        int n = 1 + (ghost_chunk > 60) + (ghost_chunk > 200 && rnd(2));
        for (int i = 0; i < n; i++) {
            int slot = -1;
            for (int k = 0; k < MAXG; k++) if (!ghosts[k].alive) { slot = k; break; }
            if (slot < 0) return;
            int y = ghost_chunk + 1 + 2 * rnd(CHUNK / 2), x = 1 + 2 * rnd(10);
            if (is_wall(x, y)) continue;
            Ghost *g = &ghosts[slot];
            memset(g, 0, sizeof *g);
            g->alive = 1;
            g->kind = rnd(4);
            g->col = GCOL[g->kind];
            g->m = (Mover){(float)x, (float)y, 0, 0, 0, 0, 0};
            if (slot >= nghosts) nghosts = slot + 1;
        }
    }
}

// ---------------------------------------------------------------- the run

static void save(void);

static void new_run(void) {
    built = 0;
    nghosts = 0;
    memset(ghosts, 0, sizeof ghosts);
    for (int k = 0; k < 4; k++) build_chunk();
    pac = (Mover){9, 1, 0, 0, 0, 0, 6.5f};
    if (is_wall(9, 1)) for (int x = 1; x < MW - 1; x++) if (!is_wall(x, 1)) { pac.x = (float)x; break; }
    dot[1][(int)pac.x] = 0;
    lava = -5;
    scared_t = 0;
    score = height = dead = eaten_chain = 0;
    ghost_chunk = CHUNK;                          // no ghosts in the first chunk
}

static void die(void) {
    if (dead) return;
    dead = 1;
    dead_t = gclock;
    play(S_HIT, 0.5);
    if (score > best) best = score;
    if (height > best_height) best_height = height;
    save();
}

static void tick(float dt) {
    if (dead) return;
    // the lava: faster with time, and faster when you're far ahead of it
    float gap = pac.y - lava;
    float speed = 0.55f + (float)gclock * 0.004f + (gap > 16 ? (gap - 16) * 0.35f : 0);
    lava += speed * dt;
    if (scared_t > 0) { scared_t -= dt; if (scared_t <= 0) for (int i = 0; i < nghosts; i++) if (ghosts[i].mode == G_SCARED) ghosts[i].mode = G_CHASE; }

    move(&pac, pac.speed * dt, NULL, NULL);
    int px = (int)roundf(pac.x), py = (int)roundf(pac.y);
    if (py >= 0 && py < built && dot[py][px]) {
        if (dot[py][px] == 2) {
            scared_t = 6;
            eaten_chain = 0;
            for (int i = 0; i < nghosts; i++) if (ghosts[i].alive && ghosts[i].mode != G_EATEN) { ghosts[i].mode = G_SCARED; ghosts[i].m.dx *= -1; ghosts[i].m.dy *= -1; }
            score += 50;
            play(S_CATCH, 0.8);
        } else { score += 10; play(S_KEY, 1.4 + (py % 2) * 0.1); }
        dot[py][px] = 0;
    }
    if (py > height) { score += (py - height) * 5; height = py; }
    if (pac.y < lava + 0.3f) { die(); return; }

    spawn_ghosts();
    for (int i = 0; i < nghosts; i++) {
        Ghost *g = &ghosts[i];
        if (!g->alive) continue;
        float sp = g->mode == G_SCARED ? 3.5f : g->mode == G_EATEN ? 11 : 5.2f + fminf((float)gclock * 0.01f, 1.2f);
        if (g->m.y > pac.y + 30) continue;                     // far above: asleep till you come
        move(&g->m, sp * dt, ghost_choose, g);
        if (g->m.y < lava + 0.2f) { g->alive = 0; continue; }  // the lava takes them too
        if (g->mode == G_EATEN && g->m.y > pac.y + 14) g->mode = G_CHASE;   // back to haunting, higher up
        float dx = g->m.x - pac.x, dy = g->m.y - pac.y;
        if (dx * dx + dy * dy < 0.45f) {
            if (g->mode == G_SCARED) {
                g->mode = G_EATEN;
                eaten_chain++;
                score += 200 << (eaten_chain - 1 > 3 ? 3 : eaten_chain - 1);
                play(S_CATCH, 1.4);
            } else if (g->mode == G_CHASE) { die(); return; }
        }
    }
}

// ---------------------------------------------------------------- drawing (a 630 x 840 layout, scaled to the window)

#define CELL 30
#define CW (MW * CELL)
#define CH 840
static Font font;
static float cam;                   // the world row at the middle of the screen

static float sy(float wy) { return CH / 2.0f - (wy - cam) * CELL; }     // world row -> screen y (centre of cell)
static float sx(float wx) { return wx * CELL + CELL / 2.0f; }

static void text(const char *s, float x, float y, float size, Color c) { DrawTextEx(font, s, (Vector2){x, y}, size, 0, c); }
static void text_mid(const char *s, float y, float size, Color c) {
    Vector2 m = MeasureTextEx(font, s, size, 0);
    text(s, (CW - m.x) / 2, y, size, c);
}

static const Color BG = {10, 8, 24, 255}, WALL = {40, 50, 160, 255}, WALL_HI = {90, 110, 240, 255}, DOT = {250, 220, 180, 255};

static void draw_ghost(float x, float y, Color c, int mode) {
    float r = CELL * 0.42f;
    if (mode == G_SCARED) c = scared_t < 1.5f && (int)(gclock * 8) % 2 ? (Color){240, 240, 255, 255} : (Color){40, 60, 220, 255};
    if (mode != G_EATEN) {
        DrawCircleV((Vector2){x, y - r * 0.15f}, r, c);
        DrawRectangle((int)(x - r), (int)(y - r * 0.15f), (int)(2 * r), (int)(r * 0.95f), c);
        for (int k = 0; k < 3; k++) {                          // the hem
            float hx = x - r + r * 2 / 3 * (k + 0.5f);
            DrawCircleV((Vector2){hx, y + r * 0.8f + 2 * sinf((float)gclock * 12 + k)}, r / 3, c);
        }
    }
    float ex = pac.x > (x - CELL / 2.0f) / CELL ? 2 : -2;
    for (int s = -1; s <= 1; s += 2) {
        DrawCircleV((Vector2){x + s * r * 0.4f, y - r * 0.3f}, r * 0.28f, WHITE);
        DrawCircleV((Vector2){x + s * r * 0.4f + ex, y - r * 0.3f}, r * 0.14f, mode == G_SCARED ? WHITE : (Color){20, 20, 80, 255});
    }
}

static void draw_world(void) {
    DrawRectangle(0, 0, CW, CH, BG);
    int top = (int)ceilf(cam + CH / 2.0f / CELL) + 1, bottom = (int)floorf(cam - CH / 2.0f / CELL) - 1;
    if (bottom < 0) bottom = 0;
    for (int y = bottom; y <= top; y++) {
        is_wall(0, y);                                         // makes sure the rows exist
        if (y >= built) break;
        for (int x = 0; x < MW; x++) {
            float X = sx(x) - CELL / 2.0f, Y = sy(y) - CELL / 2.0f;
            if (wall[y][x]) {
                DrawRectangle((int)X + 3, (int)Y + 3, CELL - 6, CELL - 6, WALL);
                // joins to the walls next door, so they read as one wall
                if (x + 1 < MW && wall[y][x + 1]) DrawRectangle((int)X + CELL - 3, (int)Y + 3, 6, CELL - 6, WALL);
                if (y + 1 < built && wall[y + 1][x]) DrawRectangle((int)X + 3, (int)Y - 3, CELL - 6, 6, WALL);
                DrawRectangleLinesEx((Rectangle){X + 3, Y + 3, CELL - 6, CELL - 6}, 1, (Color){WALL_HI.r, WALL_HI.g, WALL_HI.b, 60});
            } else if (dot[y][x] == 1) DrawCircleV((Vector2){sx(x), sy(y)}, 3, DOT);
            else if (dot[y][x] == 2 && (int)(gclock * 4) % 2) DrawCircleV((Vector2){sx(x), sy(y)}, 8, DOT);
        }
    }
    for (int i = 0; i < nghosts; i++) if (ghosts[i].alive) draw_ghost(sx(ghosts[i].m.x), sy(ghosts[i].m.y), ghosts[i].col, ghosts[i].mode);
    // pac-man
    if (!dead || (int)(gclock * 6) % 2) {
        float a = (pac.dx > 0 ? 0 : pac.dx < 0 ? 180 : pac.dy > 0 ? 270 : pac.dy < 0 ? 90 : 0);
        float mouth = (pac.dx || pac.dy) ? 25 + 20 * sinf((float)gclock * 18) : 25;
        DrawCircleSector((Vector2){sx(pac.x), sy(pac.y)}, CELL * 0.45f, a + mouth, a + 360 - mouth, 32, (Color){250, 230, 40, 255});
    }
    // the lava
    float ly = sy(lava) - CELL / 2.0f;
    if (ly < CH) {
        for (int x = 0; x <= CW; x += 4) {
            float w = 5 * sinf(x * 0.05f + (float)gclock * 3) + 3 * sinf(x * 0.13f - (float)gclock * 5);
            DrawRectangle(x, (int)(ly + w), 4, CH, (Color){230, 70, 20, 255});
            DrawRectangle(x, (int)(ly + w), 4, 5, (Color){255, 200, 60, 255});
        }
        for (int i = 0; i < 9; i++) {                         // bubbles
            float t = fmodf((float)gclock * 0.7f + i * 0.37f, 1);
            DrawCircle((int)(fmodf(i * 97.0f, CW)), (int)(ly + 30 - t * 30), 4 * (1 - t), (Color){255, 170, 40, (unsigned char)(255 * (1 - t))});
        }
        // the glow above it
        for (int k = 0; k < 6; k++) DrawRectangle(0, (int)ly - 12 * (k + 1), CW, 12, (Color){255, 80, 20, (unsigned char)(30 - k * 5)});
    }
}

static void draw(void) {
    draw_world();
    char line[128];
    DrawRectangle(0, 0, CW, 40, (Color){0, 0, 0, 150});
    snprintf(line, sizeof line, "height %d", height);
    text(line, 12, 8, 22, WHITE);
    snprintf(line, sizeof line, "score %d", score);
    text_mid(line, 8, 22, (Color){250, 230, 40, 255});
    snprintf(line, sizeof line, "best %d", best);
    Vector2 m = MeasureTextEx(font, line, 22, 0);
    text(line, CW - m.x - 12, 8, 22, (Color){180, 180, 200, 255});
    float gap = pac.y - lava;
    if (sy(lava) > CH && !dead) {                                  // the lava is below the screen
        snprintf(line, sizeof line, "lava %d below", (int)gap);
        text_mid(line, CH - 34, 20, (Color){255, 140, 60, 255});
    }
    if (dead) {
        DrawRectangle(0, CH / 2 - 110, CW, 220, (Color){0, 0, 0, 190});
        text_mid("you fell into the lava", CH / 2 - 90, 32, (Color){255, 120, 50, 255});
        snprintf(line, sizeof line, "height %d    score %d", height, score);
        text_mid(line, CH / 2 - 30, 24, WHITE);
        snprintf(line, sizeof line, "best height %d    best score %d", best_height, best);
        text_mid(line, CH / 2 + 10, 18, (Color){180, 180, 200, 255});
        if (gclock - dead_t > 0.8) text_mid("enter or space to climb again", CH / 2 + 56, 20, (Color){250, 230, 40, 255});
    }
}

// ---------------------------------------------------------------- save

static char save_path[PATH_MAX];

static void save_init(void) {
    const char *env = getenv("LAVA_SAVE");
    if (env) { snprintf(save_path, sizeof save_path, "%s", env); return; }
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    char dir[PATH_MAX - 16];
    if (xdg && *xdg) snprintf(dir, sizeof dir, "%s/lava", xdg);
    else snprintf(dir, sizeof dir, "%s/.local/share/lava", home ? home : ".");
    char parent[PATH_MAX];
    snprintf(parent, sizeof parent, "%s", dir);
    char *slash = strrchr(parent, '/');
    if (slash) { *slash = '\0'; mkdir(parent, 0755); }
    mkdir(dir, 0755);
    snprintf(save_path, sizeof save_path, "%s/save", dir);
}

static void save(void) {
    char buf[256];
    snprintf(buf, sizeof buf, "best %d\nheight %d\nvolume %.2f\n", best, best_height, sound_volume);
#ifdef __EMSCRIPTEN__
    web_save(buf);
#else
    FILE *f = fopen(save_path, "w");
    if (f) { fputs(buf, f); fclose(f); }
#endif
}

static void load(void) {
    char *text_in = NULL;
#ifdef __EMSCRIPTEN__
    text_in = web_load();
#else
    FILE *in = fopen(save_path, "r");
    if (in) {
        text_in = calloc(512, 1);
        if (text_in && !fread(text_in, 1, 511, in)) text_in[0] = 0;
        fclose(in);
    }
#endif
    if (!text_in) return;
    char *line = strtok(text_in, "\n");
    for (; line; line = strtok(NULL, "\n")) {
        int n; double v;
        if (sscanf(line, "best %d", &n) == 1) best = n;
        else if (sscanf(line, "height %d", &n) == 1) best_height = n;
        else if (sscanf(line, "volume %lf", &v) == 1) sound_volume = v;
    }
    free(text_in);
}

// ---------------------------------------------------------------- main

static int started;

static void frame(void) {
#ifdef __EMSCRIPTEN__
    { int w = page_w(), h = page_h(); if (w != GetScreenWidth() || h != GetScreenHeight()) SetWindowSize(w, h); page_fit(); }
#endif
    float dt = GetFrameTime();
    if (dt > 0.05f) dt = 0.05f;
    gclock += dt;
    // steering: arrows or WASD, remembered till the turn is possible
    if (IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_A)) { pac.want_dx = -1; pac.want_dy = 0; started = 1; }
    if (IsKeyDown(KEY_RIGHT) || IsKeyDown(KEY_D)) { pac.want_dx = 1; pac.want_dy = 0; started = 1; }
    if (IsKeyDown(KEY_UP) || IsKeyDown(KEY_W)) { pac.want_dx = 0; pac.want_dy = 1; started = 1; }
    if (IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_S)) { pac.want_dx = 0; pac.want_dy = -1; started = 1; }
    // turning round is allowed any time, as in pac-man
    if (pac.want_dx == -pac.dx && pac.want_dy == -pac.dy && (pac.dx || pac.dy)) { pac.dx = pac.want_dx; pac.dy = pac.want_dy; }
    if (IsKeyPressed(KEY_M)) { sound_volume = sound_volume > 0 ? 0 : 0.5; }
    if (dead && gclock - dead_t > 0.8 && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE))) { new_run(); started = 0; }
    if (started) tick(dt);
    // the camera follows, a little above pac-man so you see where you're going
    float want = pac.y + 4;
    cam += (want - cam) * fminf(1, dt * 6);

    float sw = (float)GetScreenWidth(), shh = (float)GetScreenHeight();
    float k = fminf(sw / CW, shh / CH), ox = (sw - CW * k) / 2, oy = (shh - CH * k) / 2;
    BeginDrawing();
    ClearBackground(BLACK);
    BeginScissorMode((int)ox, (int)oy, (int)(CW * k), (int)(CH * k));
    BeginMode2D((Camera2D){{ox, oy}, {0, 0}, 0, k});
    draw();
    if (!started && !dead) {
        DrawRectangle(0, CH / 2 + 60, CW, 120, (Color){0, 0, 0, 170});
        text_mid("the floor is lava. climb.", CH / 2 + 74, 30, (Color){255, 140, 60, 255});
        text_mid("arrows or WASD to start", CH / 2 + 124, 20, WHITE);
    }
    EndMode2D();
    EndScissorMode();
    EndDrawing();
}

int main(int argc, char **argv) {
    srand((unsigned)time(NULL) ^ (unsigned)getpid());
    save_init();
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--reset")) { remove(save_path); printf("best reset\n"); return 0; }
        printf("usage: %s [--reset]\n", argv[0]);
        return 0;
    }
    load();
    SetTraceLogLevel(LOG_ERROR);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
    InitWindow(CW, CH, "lava tower");
    SetExitKey(KEY_NULL);
    char path[PATH_MAX];
    font = GetFontDefault();
    const char *dirs[] = {GetApplicationDirectory(), "./", NULL};
    for (int i = 0; dirs[i]; i++) {
        snprintf(path, sizeof path, "%sassets/DejaVuSansMono-Bold.ttf", dirs[i]);
        if (FileExists(path)) { font = LoadFontEx(path, 96, NULL, 0); GenTextureMipmaps(&font.texture); SetTextureFilter(font.texture, TEXTURE_FILTER_TRILINEAR); break; }
    }
    sound_open();
    new_run();
    cam = pac.y + 4;
#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop(frame, 0, 1);
#else
    SetTargetFPS(60);
    while (!WindowShouldClose()) frame();
#endif
    save();
    sound_close();
    CloseWindow();
    return 0;
}
