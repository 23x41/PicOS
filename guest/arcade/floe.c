/* Penguin Floe: a 3D game in the style of the early 1990s. A penguin walks a maze
 * of ice, brings lost chicks home, and drives off seals, walruses and skuas with
 * snowballs. Pictures, sounds and levels are all made by this file.
 *
 * Licensed under GPL-2.0-or-later. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kit.h"

enum { CELLS = 7, N = CELLS * 4 + 1, VIEW = 168, T = 64, THINGS = 160 };
enum { FLOOR, ICE, ROCK, SHIP, EXIT, DOOR };                                   /* what a tile is */
enum { SEAL, WALRUS, SKUA, FISH, SNOW, CHICK, BALL, ICICLE, HEAP, KINDS };     /* what a thing is */
enum { R_ICE, R_SNOW, R_BROWN, R_COAT, R_ORANGE, R_RED, R_WOOD, R_STONE, R_YELLOW, R_SKY, R_GREEN, RAMPS };
#define C(ramp, shade) (FREE + (ramp) * 16 + (shade))
#define PI 3.14159265f

static const struct { int life, bite; float speed; int worth; } beasts[] = { { 2, 8, 2.3f, 50 }, { 6, 18, 1.4f, 150 }, { 2, 7, 1.9f, 100 } };

static unsigned char map[N][N], seen[N][N], walls[6][T][T], ground[T][T], pictures[KINDS][T][T], sky[512][VIEW / 2];
static short steps[N][N];              /* how far each tile is from the penguin */
static float open_[N][N], stay[N][N];  /* doors: how far open, and for how long */
static struct thing { int kind, life, awake; float x, y, vx, vy, wait, hurt; } things[THINGS];
static int count;

static float px, py, angle, warmth, throwing, flash, message_left, bob;
static int balls, score, level, chicks, chicks_home;
static const char *message;

/* ---- Pictures ---- */

static int noise_at(int x, int y)
{
    unsigned n = x * 374761393u + y * 668265263u;
    n = (n ^ n >> 13) * 1274126177u;
    return (n ^ n >> 16) & 255;
}

static int limit(int v, int low, int high) { return v < low ? low : v > high ? high : v; }

/* A ball seen from the front, lit from the top left */
static void oval(int kind, float cx, float cy, float rx, float ry, int ramp, int light)
{
    for (int y = 0; y < T; y++)
        for (int x = 0; x < T; x++) {
            float dx = (x - cx) / rx, dy = (y - cy) / ry, d = dx * dx + dy * dy;
            if (d < 1) pictures[kind][y][x] = C(ramp, limit(light + (-dx - dy * 1.5f) * 2.5f - d * 2, 1, 15));
        }
}

static void eyes(int kind, float x1, float x2, float y, float r)
{
    oval(kind, x1, y, r, r, R_COAT, 1);
    oval(kind, x2, y, r, r, R_COAT, 1);
    pictures[kind][(int)(y - r / 2)][(int)(x1 - r / 2)] = pictures[kind][(int)(y - r / 2)][(int)(x2 - r / 2)] = WHITE;
}

static void make_pictures(void)
{
    static const unsigned char bright[RAMPS][3] = {
        { 150, 215, 255 }, { 245, 250, 255 }, { 190, 130, 90 }, { 120, 135, 165 }, { 255, 160, 50 }, { 240, 80, 70 },
        { 200, 140, 80 }, { 165, 170, 185 }, { 255, 230, 110 }, { 90, 140, 255 }, { 90, 255, 170 } };
    for (int r = 0; r < RAMPS; r++)
        for (int s = 0; s < 16; s++) {
            float k = powf(s / 15.f, 1.1f);
            kit_colour(C(r, s), 10 + (bright[r][0] - 10) * k, 18 + (bright[r][1] - 18) * k, 42 + (bright[r][2] - 42) * k);
        }
    kit_colours();

    for (int y = 0; y < T; y++)
        for (int x = 0; x < T; x++) {
            int n = noise_at(x, y), soft = noise_at(x / 4, y / 4), row = y / 16, bx = (x + (row & 1) * 16) & 31, by = y & 15;
            int edge = bx == 0 || by == 0, shine = bx == 1 || by == 1;
            walls[ICE][y][x] = C(R_ICE, edge ? 5 : shine ? 15 : 11 + (soft > 170) - (soft < 60) - (n > 235) * 2 + ((bx + by) % 23 == 5) * 2);
            int crack = abs((x + (noise_at(0, y / 6) & 15)) % 32 - 16) < 1 || (y + (noise_at(x / 6, 1) & 7)) % 22 == 0;
            walls[ROCK][y][x] = y < 9 + (noise_at(x / 5, 3) & 7) ? C(R_SNOW, 13 - (n > 200)) : C(R_STONE, crack ? 3 : 8 + soft / 80 - (n > 200));
            int plank = y % 13 == 0, nail = y % 13 == 6 && (x % 32 == 3 || x % 32 == 28);
            walls[SHIP][y][x] = plank ? C(R_WOOD, 3) : nail ? C(R_STONE, 13) : C(R_WOOD, 8 + noise_at(x / 9, y / 2) / 85 + (y % 13 == 1) * 2);
            float dx = (x - 31.5f) / 20, dy = (y - 63) / 44.f;
            int inside = dx * dx + dy * dy < 1, rim = !inside && dx * dx + dy * dy < 1.35f;
            walls[EXIT][y][x] = inside ? C(R_ORANGE, 5 + (y / 6) + (n > 200)) : rim ? C(R_SNOW, 15 - (n > 180) * 2)
                              : C(R_SNOW, edge ? 6 : 11 + (soft > 150));
            int frame = x < 5 || x > 58 || y < 5 || y > 58, bar = abs(x - 32) < 1;
            walls[DOOR][y][x] = frame ? C(R_STONE, 10 - (n > 200) + (x == 0 || y == 0) * 3) : bar ? C(R_WOOD, 2)
                              : (x - 26) * (x - 26) + (y - 34) * (y - 34) < 9 ? C(R_YELLOW, 14) : C(R_WOOD, 9 + noise_at(x / 2, y / 11) / 90);
            ground[y][x] = C(R_SNOW, 11 + (soft > 190) - (soft < 40) - (n > 240) * 2);
        }

    for (int x = 0; x < 512; x++) {
        /* Stars, a curtain of northern light, and hills. 512 columns go all the way round. */
        float a = x * 2 * PI / 512, curtain = 34 + 9 * sinf(a * 3) + 5 * sinf(a * 7 + 1), hill = 73 - 5 * sinf(a * 5 + 2) - 3 * sinf(a * 13) - 2 * sinf(a * 29);
        for (int y = 0; y < VIEW / 2; y++) {
            float glow = y < curtain ? 1 - (curtain - y) / 28 : 1 - (y - curtain) / 5;
            glow *= 0.55f + 0.45f * sinf(a * 40 + 3 * sinf(a * 9));
            int n = noise_at(x, y + 500);
            sky[x][y] = y > hill ? C(R_SNOW, 5 + (y - (int)hill) / 4) : n > 253 ? C(R_SNOW, 9 + n % 2 * 6) : glow > 0.08f ? C(R_GREEN, (int)(glow * 9))
                      : C(R_SKY, y / 20);
        }
    }

    memset(pictures, 0, sizeof pictures);
    /* Leopard seal */
    oval(SEAL, 32, 52, 25, 11, R_STONE, 8); oval(SEAL, 32, 40, 14, 17, R_STONE, 9); oval(SEAL, 32, 45, 9, 13, R_SNOW, 11);
    oval(SEAL, 32, 27, 11, 10, R_STONE, 10); oval(SEAL, 32, 32, 7, 5, R_SNOW, 11); oval(SEAL, 32, 29, 2.5f, 2, R_COAT, 1);
    oval(SEAL, 10, 57, 9, 4, R_STONE, 6); oval(SEAL, 54, 57, 9, 4, R_STONE, 6); eyes(SEAL, 27, 37, 24, 2.2f);
    for (int i = 0; i < 26; i++) { /* spots */
        int x = 14 + noise_at(i, 9) % 37, y = 36 + noise_at(i, 10) % 24;
        if (pictures[SEAL][y][x] >= C(R_STONE, 0) && pictures[SEAL][y][x] <= C(R_STONE, 15)) oval(SEAL, x, y, 2, 1.5f, R_COAT, 4);
    }
    /* Walrus */
    oval(WALRUS, 32, 46, 30, 18, R_BROWN, 8); oval(WALRUS, 32, 30, 19, 18, R_BROWN, 9); oval(WALRUS, 9, 57, 9, 6, R_BROWN, 6); oval(WALRUS, 55, 57, 9, 6, R_BROWN, 6);
    for (int y = 36; y < 58; y++) for (int x = 0; x < 4 - (y - 36) / 7; x++)
        pictures[WALRUS][y][24 + x] = pictures[WALRUS][y][39 - x] = C(R_SNOW, 15 - x * 2);
    oval(WALRUS, 26, 33, 8, 7, R_BROWN, 12); oval(WALRUS, 38, 33, 8, 7, R_BROWN, 12); oval(WALRUS, 32, 28, 4, 3, R_COAT, 2); eyes(WALRUS, 24, 40, 20, 2.6f);
    for (int i = 0; i < 12; i++) pictures[WALRUS][31 + i % 3 * 3][(i < 6 ? 21 : 34) + i % 6 + i % 2 * 2] = C(R_COAT, 2);
    /* Skua */
    oval(SKUA, 12, 24, 13, 5, R_BROWN, 6); oval(SKUA, 52, 24, 13, 5, R_BROWN, 6); oval(SKUA, 5, 28, 6, 3, R_SNOW, 10); oval(SKUA, 59, 28, 6, 3, R_SNOW, 10);
    oval(SKUA, 32, 32, 11, 13, R_BROWN, 9); oval(SKUA, 32, 20, 8, 8, R_BROWN, 11); oval(SKUA, 32, 25, 3, 5, R_COAT, 5); eyes(SKUA, 28, 36, 18, 2);
    oval(SKUA, 28, 46, 2, 4, R_ORANGE, 8); oval(SKUA, 36, 46, 2, 4, R_ORANGE, 8);
    /* Fish, snowballs, chick */
    oval(FISH, 30, 54, 15, 7, R_SKY, 12); oval(FISH, 32, 57, 11, 3, R_SNOW, 13); oval(FISH, 48, 50, 5, 5, R_SKY, 9); oval(FISH, 48, 58, 5, 5, R_SKY, 9);
    oval(FISH, 21, 52, 1.8f, 1.8f, R_COAT, 1);
    oval(SNOW, 22, 57, 8, 7, R_SNOW, 12); oval(SNOW, 42, 57, 8, 7, R_SNOW, 12); oval(SNOW, 32, 57, 8, 7, R_SNOW, 13); oval(SNOW, 27, 47, 8, 7, R_SNOW, 13);
    oval(SNOW, 38, 47, 8, 7, R_SNOW, 13); oval(SNOW, 32, 38, 7, 7, R_SNOW, 14);
    oval(CHICK, 25, 61, 5, 3, R_ORANGE, 11); oval(CHICK, 39, 61, 5, 3, R_ORANGE, 11); oval(CHICK, 32, 48, 14, 14, R_STONE, 10); oval(CHICK, 32, 51, 9, 10, R_SNOW, 13);
    oval(CHICK, 32, 32, 10, 9, R_COAT, 3); oval(CHICK, 28, 32, 5, 5, R_SNOW, 13); oval(CHICK, 36, 32, 5, 5, R_SNOW, 13); oval(CHICK, 32, 35, 2.5f, 3, R_ORANGE, 11);
    eyes(CHICK, 28, 36, 31, 1.8f);
    oval(BALL, 32, 32, 9, 9, R_SNOW, 13);
    oval(ICICLE, 32, 32, 4, 14, R_ICE, 14);
    /* What a beast leaves when it has had enough */
    oval(HEAP, 32, 60, 24, 8, R_SNOW, 12); oval(HEAP, 28, 55, 13, 8, R_SNOW, 13);
}

/* ---- Levels ---- */

static struct thing *add(int kind, float x, float y)
{
    if (count == THINGS) return NULL;
    things[count] = (struct thing){ .kind = kind, .x = x, .y = y, .life = kind <= SKUA ? beasts[kind].life : 1, .wait = 1 };
    return &things[count++];
}

static int solid(int x, int y)
{
    if (x < 0 || y < 0 || x >= N || y >= N) return 1;
    return map[y][x] == DOOR ? open_[y][x] < 0.8f : map[y][x] != FLOOR;
}

static void put_near(int kind, int cell)
{
    for (;;) { /* beside the middle, where a pillar may stand */
        int x = cell % CELLS * 4 + 1 + kit_random(3), y = cell / CELLS * 4 + 1 + kit_random(3), used = 0;
        for (int i = 0; i < count; i++) used |= things[i].x == x + 0.5f && things[i].y == y + 0.5f;
        if (map[y][x] == FLOOR && used < 1 + (kit_random(20) == 0)) {
            add(kind, x + 0.5f, y + 0.5f);
            return;
        }
    }
}

static void make_level(void)
{
    static const signed char dx[4] = { 1, 0, -1, 0 }, dy[4] = { 0, 1, 0, -1 };
    enum { ALL = CELLS * CELLS };
    unsigned char links[ALL] = { 0 }, joined[ALL] = { 0 };
    int path[ALL], far[ALL], n = 0, wall = kit_random(3) ? ICE : ROCK;

    memset(open_, 0, sizeof open_);
    memset(stay, 0, sizeof stay);
    memset(seen, 0, sizeof seen);
    count = chicks_home = 0;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) map[y][x] = x % 4 && y % 4 ? FLOOR : noise_at(x / 8 + level * 9, y / 8) % 3 ? wall : 1 + noise_at(x / 8, y / 8 + level) % 3;

    /* A path that reaches every room, then some shortcuts */
    joined[path[n++] = 0] = 1;
    while (n) {
        int at = path[n - 1], ways[4], w = 0;
        for (int d = 0; d < 4; d++) {
            int x = at % CELLS + dx[d], y = at / CELLS + dy[d];
            if (x >= 0 && y >= 0 && x < CELLS && y < CELLS && !joined[y * CELLS + x]) ways[w++] = d;
        }
        if (!w) { n--; continue; }
        int d = ways[kit_random(w)], to = at + dx[d] + dy[d] * CELLS;
        links[at] |= 1 << d;
        links[to] |= 1 << (d + 2) % 4;
        joined[path[n++] = to] = 1;
    }
    for (int at = 0; at < ALL; at++)
        for (int d = 0; d < 2; d++) {
            int x = at % CELLS + dx[d], y = at / CELLS + dy[d];
            if (x >= CELLS || y >= CELLS || (!(links[at] >> d & 1) && kit_random(100) >= 22)) continue;
            links[at] |= 1 << d;
            links[y * CELLS + x] |= 1 << (d + 2);
            int mx = at % CELLS * 4 + 2 + dx[d] * 2, my = at / CELLS * 4 + 2 + dy[d] * 2, kind = kit_random(10);
            map[my][mx] = kind < 3 ? DOOR : FLOOR;
            if (kind > 6) { /* the whole side is open */
                map[my + dx[d]][mx + dy[d]] = FLOOR;
                map[my - dx[d]][mx - dy[d]] = FLOOR;
            }
        }
    for (int at = 1; at < ALL; at++) if (kit_random(5) == 0) map[at / CELLS * 4 + 2][at % CELLS * 4 + 2] = 1 + kit_random(3);

    /* The igloo goes as far away as can be, on a side without a way through. */
    memset(far, -1, sizeof far);
    far[0] = 0;
    path[0] = 0;
    n = 1;
    for (int i = 0; i < n; i++)
        for (int d = 0; d < 4; d++) {
            int to = path[i] + dx[d] + dy[d] * CELLS;
            if (links[path[i]] >> d & 1 && far[to] < 0) { far[to] = far[path[i]] + 1; path[n++] = to; }
        }
    int home = n - 1;
    while (links[path[home]] == 15) home--;
    int at = path[home], d = 0;
    while (links[at] >> d & 1) d++;
    map[at / CELLS * 4 + 2 + dy[d] * 2][at % CELLS * 4 + 2 + dx[d] * 2] = EXIT;

    chicks = limit(1 + level, 2, 6);
    for (int i = 0; i < chicks; i++) put_near(CHICK, path[ALL / 3 + (i * 2 + 1) * (ALL - ALL / 3) / (chicks * 2)]);
    int beasts_here = limit(4 + level * 2, 0, 34);
    for (int i = 0; i < beasts_here; i++) {
        int dice = kit_random(10 + limit(level, 0, 6));
        put_near(dice < 7 ? SEAL : dice < 10 ? SKUA : WALRUS, path[3 + kit_random(ALL - 3)]);
    }
    for (int i = 0; i < 9; i++) put_near(FISH, path[1 + kit_random(ALL - 1)]);
    for (int i = 0; i < 12; i++) put_near(SNOW, path[1 + kit_random(ALL - 1)]);

    px = py = 2.5f;
    angle = links[0] & 1 ? 0 : PI / 2;
    steps[0][0] = -1;
}

/* How far every tile is from the penguin, for beasts to follow */
static void measure(void)
{
    static int was = -1;
    static short queue[N * N];
    int here = (int)py * N + (int)px, n = 1;
    if (here == was && steps[0][0] != -1) return;
    was = here;
    for (int i = 0; i < N * N; i++) steps[i / N][i % N] = 9999;
    steps[here / N][here % N] = 0;
    queue[0] = here;
    for (int i = 0; i < n; i++) {
        int x = queue[i] % N, y = queue[i] / N;
        static const signed char dx[4] = { 1, 0, -1, 0 }, dy[4] = { 0, 1, 0, -1 };
        for (int d = 0; d < 4; d++) {
            int tx = x + dx[d], ty = y + dy[d];
            if ((map[ty][tx] == FLOOR || map[ty][tx] == DOOR) && steps[ty][tx] == 9999) {
                steps[ty][tx] = steps[y][x] + 1;
                queue[n++] = ty * N + tx;
            }
        }
    }
}

/* ---- What happens ---- */

static void say(const char *what) { message = what; message_left = 2.5f; }

static int walk(float *x, float *y, float dx, float dy, float r)
{
    float nx = *x + dx, ny = *y + dy;
    int moved = 0;
#define FREE_AT(ax, ay) (!solid((ax) - r, (ay) - r) && !solid((ax) + r, (ay) - r) && !solid((ax) - r, (ay) + r) && !solid((ax) + r, (ay) + r))
    if (FREE_AT(nx, *y)) { *x = nx; moved = 1; }
    if (FREE_AT(*x, ny)) { *y = ny; moved = 1; }
    /* Caught on the edge of a doorway: slide towards its middle. */
    if (*x != nx && fabsf(dx) > fabsf(dy) && !solid(*x + (dx < 0 ? -1 : 1), *y)) {
        float to = floorf(*y) + 0.5f, by = fminf(fabsf(dx), fabsf(to - *y));
        *y += to > *y ? by : -by;
    }
    if (*y != ny && fabsf(dy) > fabsf(dx) && !solid(*x, *y + (dy < 0 ? -1 : 1))) {
        float to = floorf(*x) + 0.5f, by = fminf(fabsf(dy), fabsf(to - *x));
        *x += to > *x ? by : -by;
    }
    return moved;
}

static int sees(float x, float y)
{
    float dx = px - x, dy = py - y, d = sqrtf(dx * dx + dy * dy);
    for (float at = 0.2f; at < d; at += 0.2f) if (solid(x + dx * at / d, y + dy * at / d)) return 0;
    return 1;
}

static void hurt(int amount)
{
    warmth -= amount;
    flash = 0.25f;
    beep(SQUARE, 180, 70, 0.2f, 0.4f);
}

static void open_door(int x, int y)
{
    if (x < 0 || y < 0 || x >= N || y >= N || map[y][x] != DOOR) return;
    if (stay[y][x] <= 0) beep(NOISE, 900, 300, 0.35f, 0.2f);
    stay[y][x] = 3;
}

static void move_things(float t)
{
    for (int i = 0; i < count; i++) {
        struct thing *o = &things[i];
        float dx = px - o->x, dy = py - o->y, d = sqrtf(dx * dx + dy * dy) + 0.001f;
        o->hurt -= t;
        o->wait -= t;
        if (o->kind <= SKUA) {
            int view = d < 12 && sees(o->x, o->y);
            if (!o->awake && view) {
                o->awake = 1;
                beep(o->kind == SKUA ? SQUARE : NOISE, o->kind == SKUA ? 900 : 260, o->kind == SKUA ? 1300 : 120, 0.35f, 0.25f);
            }
            if (!o->awake || o->hurt > 0) continue;
            float vx = dx / d, vy = dy / d, speed = beasts[o->kind].speed * t;
            if (o->kind == SKUA && view && d < 4) speed = d < 2.5f ? -speed : 0;
            if (!view || d > 6) { /* follow the way there, tile by tile */
                int x = o->x, y = o->y, bx = x, by = y;
                for (int s = 0; s < 4; s++) {
                    int tx = x + (s == 0) - (s == 1), ty = y + (s == 2) - (s == 3);
                    if (steps[ty][tx] < steps[by][bx]) { bx = tx; by = ty; }
                }
                open_door(bx, by);
                vx = bx + 0.5f - o->x;
                vy = by + 0.5f - o->y;
                float far = sqrtf(vx * vx + vy * vy) + 0.001f;
                vx /= far;
                vy /= far;
            }
            for (int k = 0; k < count; k++) /* do not crowd */
                if (k != i && things[k].kind <= SKUA && fabsf(things[k].x - o->x) + fabsf(things[k].y - o->y) < 0.7f) {
                    vx += (o->x - things[k].x) * 1.5f + (k > i ? 0.2f : -0.2f);
                    vy += (o->y - things[k].y) * 1.5f;
                }
            if (d > 0.8f) walk(&o->x, &o->y, vx * speed, vy * speed, 0.24f);
            if (o->wait <= 0 && d < 1.1f && o->kind != SKUA) {
                hurt(beasts[o->kind].bite);
                o->wait = 1;
            }
            if (o->wait <= 0 && o->kind == SKUA && view && d < 9) {
                struct thing *ice = add(ICICLE, o->x, o->y);
                if (ice) { ice->vx = dx / d * 5; ice->vy = dy / d * 5; }
                beep(SQUARE, 1200, 700, 0.15f, 0.15f);
                o->wait = 1.8f;
            }
        } else if (o->kind == BALL || o->kind == ICICLE) {
            o->x += o->vx * t;
            o->y += o->vy * t;
            if (solid(o->x, o->y)) {
                o->life = 0;
                if (o->kind == BALL) beep(NOISE, 2500, 900, 0.08f, 0.15f);
            } else if (o->kind == ICICLE && d < 0.4f) {
                o->life = 0;
                hurt(beasts[SKUA].bite);
            } else if (o->kind == BALL) for (int k = 0; k < count; k++) {
                struct thing *b = &things[k];
                if (b->kind > SKUA || fabsf(b->x - o->x) + fabsf(b->y - o->y) > 0.55f) continue;
                o->life = 0;
                b->hurt = 0.18f;
                b->awake = 1;
                beep(NOISE, 1500, 300, 0.15f, 0.35f);
                if (--b->life <= 0) {
                    score += beasts[b->kind].worth;
                    beep(SQUARE, 400, 100, 0.35f, 0.25f);
                    b->kind = HEAP;
                    b->life = 1;
                }
                break;
            }
        } else if (d < 0.6f) {
            if (o->kind == FISH && warmth < 100) {
                warmth = fminf(100, warmth + 20);
                o->life = 0;
                say("A fish. That warms you up.");
            }
            if (o->kind == SNOW && balls < 99) {
                balls = limit(balls + 10, 0, 99);
                o->life = 0;
                say("Ten more snowballs");
            }
            if (o->kind == CHICK) {
                chicks_home++;
                score += 200;
                o->life = 0;
                say(chicks_home == chicks ? "That is everyone! Now to the igloo." : "You found a chick!");
                beep(SQUARE, 1200, 1800, 0.25f, 0.25f);
            }
            if (!o->life) beep(SQUARE, 600, 900, 0.1f, 0.2f);
        }
    }
    for (int i = 0; i < count;) if (things[i].life <= 0) things[i] = things[--count]; else i++;
}

static void move_doors(float t)
{
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            if (map[y][x] != DOOR) continue;
            int blocked = fabsf(px - x - 0.5f) < 0.8f && fabsf(py - y - 0.5f) < 0.8f;
            for (int i = 0; i < count && !blocked; i++) blocked = things[i].kind <= SKUA && fabsf(things[i].x - x - 0.5f) < 0.8f && fabsf(things[i].y - y - 0.5f) < 0.8f;
            if (stay[y][x] > 0) {
                if (open_[y][x] < 1) open_[y][x] = fminf(1, open_[y][x] + t * 2.5f); else stay[y][x] -= t;
            } else if (!blocked || open_[y][x] < 0.8f) open_[y][x] = fmaxf(0, open_[y][x] - t * 2.5f);
        }
}

/* ---- The view ---- */

static void draw_view(void)
{
    float dx = cosf(angle), dy = sinf(angle), sx = -dy * 0.66f, sy = dx * 0.66f, depth[W];
    static float light[VIEW / 2 + 1];
    if (!light[1]) for (int i = 1; i <= VIEW / 2; i++) light[i] = VIEW / 2.f / i;

    /* Snow on the ground, row by row */
    for (int y = VIEW / 2; y < VIEW; y++) {
        float away = light[y - VIEW / 2 + 1];
        int shade = away * 0.8f;
        float x1 = px + (dx - sx) * away, y1 = py + (dy - sy) * away;
        int u = (int)(x1 * 65536 * 32), v = (int)(y1 * 65536 * 32), du = sx * 2 * away / W * 65536 * 32, dv = sy * 2 * away / W * 65536 * 32;
        unsigned char *to = canvas + y * W;
        for (int x = 0; x < W; x++, u += du, v += dv) {
            int c = ground[v >> 16 & 63][u >> 16 & 63], s = (c & 15) - shade;
            to[x] = s < 0 ? c & 0xF0 : (c & 0xF0) | s;
        }
    }

    for (int x = 0; x < W; x++) {
        float k = 2.f * x / W - 1, rx = dx + sx * k, ry = dy + sy * k;
        int mx = px, my = py, stepx = rx < 0 ? -1 : 1, stepy = ry < 0 ? -1 : 1, side = 0, tile = 0;
        float ex = fabsf(1 / (rx ? rx : 1e-6f)), ey = fabsf(1 / (ry ? ry : 1e-6f)), d = 0, u = 0;
        float nx = (rx < 0 ? px - mx : mx + 1 - px) * ex, ny = (ry < 0 ? py - my : my + 1 - py) * ey;
        for (;;) {
            if (nx < ny) { d = nx; nx += ex; mx += stepx; side = 0; } else { d = ny; ny += ey; my += stepy; side = 1; }
            if (mx < 0 || my < 0 || mx >= N || my >= N) { tile = ICE; break; }
            seen[my][mx] = 1;
            if (!(tile = map[my][mx])) continue;
            if (tile != DOOR) { u = side ? px + d * rx : py + d * ry; u -= floorf(u); break; }
            /* Doors stand in the middle of their tile, and slide aside. */
            float half = d + (side ? ey : ex) / 2, at = side ? px + half * rx - mx : py + half * ry - my;
            if (at >= 0 && at < 1 && at >= open_[my][mx]) { d = half; u = at - open_[my][mx]; break; }
        }
        if (d < 0.05f) d = 0.05f;
        depth[x] = d;
        int tall = VIEW / d, top = (VIEW - tall) / 2, from = top < 0 ? 0 : top, to = top + tall > VIEW ? VIEW : top + tall;
        int shade = d * 0.7f + side * 2, step = T * 65536 / (tall ? tall : 1), v = (from - top) * step;
        const unsigned char (*picture)[T] = walls[tile];
        int column = u * T, sky_at = (int)((angle + atanf(0.66f * k)) * 512 / (2 * PI) + 5120) & 511;
        unsigned char *p = canvas + x;
        for (int y = 0; y < from; y++, p += W) *p = y < VIEW / 2 ? sky[sky_at][y] : *p;
        for (int y = from; y < to; y++, p += W, v += step) {
            int c = picture[v >> 16 & 63][column & 63] - FREE, s = (c & 15) - shade;
            *p = FREE + (s < 0 ? c & 0xF0 : (c & 0xF0) | s);
        }
    }

    /* Things, the furthest first */
    int order[THINGS], n = 0;
    float away[THINGS];
    for (int i = 0; i < count; i++) {
        float d = (things[i].x - px) * dx + (things[i].y - py) * dy;
        if (d < 0.15f) continue;
        int at = n++;
        while (at && away[at - 1] < d) { away[at] = away[at - 1]; order[at] = order[at - 1]; at--; }
        away[at] = d;
        order[at] = i;
    }
    for (int i = 0; i < n; i++) {
        struct thing *o = &things[order[i]];
        float d = away[i], across = ((o->x - px) * -dy + (o->y - py) * dx) / 0.66f, scale = o->kind == WALRUS ? 0.95f : o->kind == SKUA ? 0.7f : o->kind == SEAL ? 0.75f
              : o->kind == HEAP ? 0.6f : 0.5f;
        int size = VIEW / d * scale, bottom = VIEW / 2 + VIEW / d / 2, left = W / 2 + across / d * W / 2 - size / 2.f, shade = d * 0.6f;
        if (o->kind == BALL || o->kind == ICICLE) bottom -= VIEW / d * 0.2f;
        if (o->kind == SKUA) bottom -= VIEW / d * (0.25f + 0.05f * sinf(bob * 5 + order[i]));
        if (o->kind == SEAL || o->kind == WALRUS || o->kind == CHICK) bottom += VIEW / d * 0.02f * sinf(bob * 7 + order[i]);
        if (size < 1 || size > 2000) continue;
        for (int x = left < 0 ? 0 : left; x < left + size && x < W; x++) {
            if (depth[x] < d) continue;
            int u = (x - left) * T / size;
            for (int y = bottom - size < 0 ? 0 : bottom - size; y < bottom && y < VIEW; y++) {
                int c = pictures[o->kind][(y - bottom + size) * T / size][u];
                if (!c) continue;
                if (o->hurt > 0) { canvas[y * W + x] = WHITE; continue; }
                if (c < FREE) { canvas[y * W + x] = c; continue; }
                int s = ((c - FREE) & 15) - shade;
                canvas[y * W + x] = FREE + ((c - FREE) & 0xF0) + (s < 0 ? 0 : s);
            }
        }
    }
}

static void ball(int cx, int cy, int rx, int ry, int ramp, int light)
{
    for (int y = cy - ry; y <= cy + ry && y < VIEW; y++)
        for (int x = cx - rx; x <= cx + rx; x++) {
            float a = (float)(x - cx) / rx, b = (float)(y - cy) / ry;
            if (y >= 0 && x >= 0 && x < W && a * a + b * b < 1) canvas[y * W + x] = C(ramp, limit(light + (-a - b * 1.5f) * 2.5f, 0, 15));
        }
}

static void draw_flippers(void)
{
    int sway = sinf(bob * 9) * 3, up = throwing > 0 ? 34 - fabsf(throwing - 0.12f) * 200 : 0;
    ball(70 + sway, 168, 17, 34, R_COAT, 4);
    ball(76 + sway, 172, 10, 26, R_SNOW, 8);
    ball(236 - sway, 166 - up, 17, 36, R_COAT, 4);
    ball(230 - sway, 170 - up, 10, 28, R_SNOW, 8);
    if (balls && throwing <= 0) ball(214 - sway, 146, 13, 13, R_SNOW, 12);
}

static void draw_bar(void)
{
    char words[60];
    box(0, VIEW, W, H - VIEW, NAVY);
    box(0, VIEW, W, 1, CYAN);
    text(6, VIEW + 2, "Warmth", GREY);
    box(6, VIEW + 20, 72, 8, DARK);
    box(6, VIEW + 20, warmth * 72 / 100, 8, warmth > 50 ? ORANGE : warmth > 25 ? YELLOW : RED);
    snprintf(words, sizeof words, "Snow %d", balls);
    text(90, VIEW + 1, words, balls ? WHITE : RED);
    snprintf(words, sizeof words, "Floe %d", level);
    text(90, VIEW + 16, words, GREY);
    snprintf(words, sizeof words, "Chicks %d of %d", chicks_home, chicks);
    text(166, VIEW + 1, words, chicks_home == chicks ? GREEN : YELLOW);
    snprintf(words, sizeof words, "Score %d", score);
    text(166, VIEW + 16, words, WHITE);
}

static void draw_map(void)
{
    enum { S = 5 };
    int left = (W - N * S) / 2, top = (VIEW - N * S) / 2;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++)
            if (seen[y][x]) box(left + x * S, top + y * S, S, S, map[y][x] == FLOOR ? NAVY : map[y][x] == EXIT ? ORANGE : map[y][x] == DOOR ? YELLOW : GREY);
    box(left + px * S - 1, top + py * S - 1, 4, 4, RED);
    box(left + (px + cosf(angle)) * S, top + (py + sinf(angle)) * S, 2, 2, WHITE);
}

static void start(int from)
{
    level = from;
    warmth = 100;
    balls = 25;
    score = 0;
    make_level();
    say("Find the lost chicks");
}

/* One turn of the game; what it returns is what to say when it has ended. */
static const char *play_turn(float t)
{
    float turn = (held[KEY_RIGHT] - held[KEY_LEFT]) * 2.6f * t, ahead = (held[KEY_UP] | held[KEY_W]) - (held[KEY_DOWN] | held[KEY_S]), aside = held[KEY_D] - held[KEY_A];
    if (held[KEY_LEFTALT] || held[KEY_RIGHTALT]) { aside += held[KEY_RIGHT] - held[KEY_LEFT]; turn = 0; }
    angle += turn + mouse_right * 0.005f;
    if (angle > PI) angle -= 2 * PI;
    if (angle < -PI) angle += 2 * PI;
    if (ahead || aside) {
        float speed = 3.3f * t / sqrtf(ahead * ahead + aside * aside), c = cosf(angle), s = sinf(angle);
        for (int i = 0; i < 2; i++) walk(&px, &py, (c * ahead - s * aside) * speed / 2, (s * ahead + c * aside) * speed / 2, 0.22f);
        bob += t;
    }
    bob += t * 0.2f;

    throwing -= t;
    if ((held[KEY_LEFTCTRL] || held[KEY_RIGHTCTRL] || mouse_buttons & 1) && throwing < -0.05f) {
        throwing = 0.24f;
        struct thing *b = balls ? add(BALL, px + cosf(angle) * 0.3f, py + sinf(angle) * 0.3f) : NULL;
        if (b) {
            b->vx = cosf(angle) * 11;
            b->vy = sinf(angle) * 11;
            balls--;
            beep(NOISE, 700, 2500, 0.1f, 0.2f);
        } else if (!balls) say("No snowballs left. Look for a pile.");
    }
    if (hit[KEY_SPACE] || hit[KEY_E]) {
        int x = px + cosf(angle) * 0.9f, y = py + sinf(angle) * 0.9f;
        open_door(x, y);
        if (map[y][x] == EXIT) {
            if (chicks_home < chicks) say("Not without all the chicks!");
            else {
                score += 500 + (int)warmth * 5;
                level++;
                keep_score("floe-level", level);
                balls = limit(balls + 10, 0, 99);
                warmth = fminf(100, warmth + 30);
                make_level();
                say("Safe at home. On to the next floe!");
                for (int i = 0; i < 4; i++) beep(SQUARE, 523 * (1 + i * 0.25f), 523 * (1 + i * 0.25f), 0.2f + i * 0.15f, 0.2f);
            }
        }
    }
    measure();
    move_doors(t);
    move_things(t);
    if (warmth > 0) return NULL;
    beep(SQUARE, 300, 50, 1.2f, 0.4f);
    return keep_score("floe", score) ? "A new best score!" : "You got too cold";
}

void play_floe(void)
{
    const char *over = "PENGUIN FLOE";
    int playing = 0, paused = 0, show_map = 0;
    char words[60];

    make_pictures();
    start(1);
    for (;;) {
        float t = kit_frame(35);
        if (hit[KEY_F10] || (hit[KEY_ESC] && (!playing || paused))) return;
        if (hit[KEY_ESC] || hit[KEY_P]) paused = playing && !paused;
        if (hit[KEY_TAB] || hit[KEY_M]) show_map = !show_map;
        int far = best_score("floe-level");
        if (paused) { if (hit[KEY_ENTER]) paused = 0; }
        else if (playing) {
            if ((over = play_turn(t))) playing = 0;
        } else {
            angle += t * 0.25f; /* look around behind the title */
            bob += t * 0.3f;
            if (hit[KEY_ENTER] || (hit[KEY_C] && far > 1)) {
                start(hit[KEY_C] ? far : 1);
                playing = 1;
                throwing = 0;
                continue; /* the keys of this frame are used up */
            }
        }

        draw_view();
        if (playing) draw_flippers();
        if (playing && show_map) draw_map();
        if ((flash -= t) > 0) for (int i = 0; i < 5; i++) { box(0, i, W, 1, RED); box(0, VIEW - 1 - i, W, 1, RED); box(i, 0, 1, VIEW, RED); box(W - 1 - i, 0, 1, VIEW, RED); }
        draw_bar();
        if ((message_left -= t) > 0 && playing) middle(6, message, YELLOW);
        if (paused) { big(50, "Paused", WHITE); middle(92, "Enter plays on, Esc leaves", YELLOW); }
        if (!playing) {
            big(18, over, WHITE);
            snprintf(words, sizeof words, "Best score %d", best_score("floe"));
            middle(54, words, CYAN);
            middle(78, "Bring every chick to the igloo", WHITE);
            middle(94, "Arrows walk, Ctrl throws snowballs", WHITE);
            middle(110, "Space opens doors, M shows the map", WHITE);
            snprintf(words, sizeof words, far > 1 ? "Enter starts, C goes on at floe %d" : "Enter starts, Esc leaves", far);
            middle(138, words, YELLOW);
        }
    }
}
