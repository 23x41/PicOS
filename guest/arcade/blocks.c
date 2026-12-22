/* Falling blocks: fill whole rows to clear them.
 *
 * Licensed under GPL-2.0-or-later. */
#include <stdio.h>
#include <string.h>

#include "kit.h"

enum { COLS = 10, ROWS = 20, CELL = 9, LEFT = (W - COLS * CELL) / 2, TOP = 10 };

/* Each shape's four cells in a 4 x 4 square, for its four turns */
static const unsigned short shapes[7][4] = {
    { 0x0F00, 0x2222, 0x00F0, 0x4444 }, { 0x6600, 0x6600, 0x6600, 0x6600 }, { 0x4E00, 0x4640, 0x0E40, 0x4C40 },
    { 0x6C00, 0x4620, 0x06C0, 0x8C40 }, { 0xC600, 0x2640, 0x0C60, 0x4C80 }, { 0x8E00, 0x6440, 0x0E20, 0x44C0 },
    { 0x2E00, 0x4460, 0x0E80, 0xC440 } };
static const unsigned char colours[7] = { CYAN, YELLOW, PURPLE, GREEN, RED, BLUE, ORANGE };

static unsigned char field[ROWS][COLS], bag[7];
static int shape, turn, px, py, next, in_bag, score, rows_done, level;

/* Korobeiniki, a Russian folk song: notes above A3 (or -1), then eighths */
static const signed char tune[][2] = {
    { 19, 2 }, { 14, 1 }, { 15, 1 }, { 17, 2 }, { 15, 1 }, { 14, 1 }, { 12, 2 }, { 12, 1 }, { 15, 1 }, { 19, 2 }, { 17, 1 }, { 15, 1 },
    { 14, 3 }, { 15, 1 }, { 17, 2 }, { 19, 2 }, { 15, 2 }, { 12, 2 }, { 12, 4 },
    { -1, 1 }, { 17, 2 }, { 20, 1 }, { 24, 2 }, { 22, 1 }, { 20, 1 }, { 19, 3 }, { 15, 1 }, { 19, 2 }, { 17, 1 }, { 15, 1 },
    { 14, 2 }, { 14, 1 }, { 15, 1 }, { 17, 2 }, { 19, 2 }, { 15, 2 }, { 12, 2 }, { 12, 4 } };

static float pitch(int note)
{
    float f = 220;
    while (note-- > 0) f *= 1.0594631f;
    return f;
}

static int cell(int s, int t, int x, int y) { return shapes[s][t] >> (15 - y * 4 - x) & 1; }

static int fits(int t, int x, int y)
{
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 4; i++)
            if (cell(shape, t, i, j)
             && (x + i < 0 || x + i >= COLS || y + j >= ROWS || (y + j >= 0 && field[y + j][x + i]))) return 0;
    return 1;
}

static int draw_one(void) /* every shape once, in any order, before one comes again */
{
    if (!in_bag) for (; in_bag < 7; in_bag++) bag[in_bag] = in_bag;
    int at = kit_random(in_bag), s = bag[at];
    bag[at] = bag[--in_bag];
    return s;
}

static int new_shape(void)
{
    shape = next;
    next = draw_one();
    turn = 0;
    px = 3;
    py = -1;
    return fits(turn, px, py);
}

static void block(int x, int y, int colour)
{
    box(x, y, CELL - 1, CELL - 1, colour);
    box(x, y, CELL - 1, 1, WHITE);
    box(x, y, 1, CELL - 1, WHITE);
}

static void draw(const char *message)
{
    char line[40];
    for (int y = 0; y < H; y++) memset(canvas + y * W, y / 3 % 2 ? NAVY : BLACK, W);
    box(LEFT - 3, TOP - 3, COLS * CELL + 5, ROWS * CELL + 5, GREY);
    box(LEFT - 1, TOP - 1, COLS * CELL + 1, ROWS * CELL + 1, BLACK);
    for (int y = 0; y < ROWS; y++)
        for (int x = 0; x < COLS; x++)
            if (field[y][x]) block(LEFT + x * CELL, TOP + y * CELL, field[y][x]);
    int landing = py;
    while (fits(turn, px, landing + 1)) landing++;
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 4; i++) {
            if (cell(shape, turn, i, j) && landing + j >= 0) box(LEFT + (px + i) * CELL + 2, TOP + (landing + j) * CELL + 2, 4, 4, DARK);
            if (cell(shape, turn, i, j) && py + j >= 0) block(LEFT + (px + i) * CELL, TOP + (py + j) * CELL, colours[shape]);
            if (cell(next, 0, i, j)) block(238 + i * CELL, 36 + j * CELL, colours[next]);
        }
    text(238, 12, "Next", GREY);
    text(12, 12, "Score", GREY);
    snprintf(line, sizeof line, "%d", score);
    text(12, 28, line, WHITE);
    text(12, 52, "Best", GREY);
    snprintf(line, sizeof line, "%d", best_score("blocks"));
    text(12, 68, line, WHITE);
    text(12, 92, "Level", GREY);
    snprintf(line, sizeof line, "%d", level + 1);
    text(12, 108, line, WHITE);
    text(238, 92, "Rows", GREY);
    snprintf(line, sizeof line, "%d", rows_done);
    text(238, 108, line, WHITE);
    if (message) {
        box(40, 70, 240, 56, NAVY);
        middle(78, message, YELLOW);
        middle(100, "Enter plays, Esc leaves", WHITE);
    }
}

static void land(void)
{
    static const int worth[] = { 0, 100, 300, 500, 800 };
    int cleared = 0;
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 4; i++)
            if (cell(shape, turn, i, j) && py + j >= 0) field[py + j][px + i] = colours[shape];
    for (int y = ROWS - 1; y >= 0; y--) {
        if (memchr(field[y], 0, COLS)) continue;
        memmove(field[1], field[0], y * COLS);
        memset(field[0], 0, COLS);
        cleared++;
        y++;
    }
    score += worth[cleared] * (level + 1);
    rows_done += cleared;
    level = rows_done / 10;
    if (cleared) beep(SQUARE, 330, 330 * (cleared + 1), 0.3f, 0.35f); else beep(NOISE, 3000, 500, 0.08f, 0.3f);
}

void play_blocks(void)
{
    float fall = 0, shift = 0, note_left = 0;
    int playing = 0, paused = 0, note = 0;
    const char *message = "Falling blocks";

    next = draw_one();
    new_shape();
    for (;;) {
        draw(paused ? "Paused" : message);
        float passed = kit_frame(50);
        if (hit[KEY_ESC] || hit[KEY_F10]) return;
        if (!playing || paused) {
            if (hit[KEY_ENTER] || (paused && hit[KEY_P])) {
                if (!paused) {
                    memset(field, 0, sizeof field);
                    score = rows_done = level = 0;
                    new_shape();
                }
                playing = 1;
                paused = 0;
                message = NULL;
            }
            continue;
        }
        if (hit[KEY_P]) paused = 1;

        if ((note_left -= passed) <= 0) {
            float length = tune[note][1] * 0.2f;
            if (tune[note][0] >= 0) beep(SOFT, pitch(tune[note][0]), pitch(tune[note][0]), length, 0.3f);
            if (tune[note][0] >= 0) beep(SQUARE, pitch(tune[note][0]) / 4, pitch(tune[note][0]) / 4, length / 2, 0.08f);
            note_left += length;
            note = (note + 1) % (sizeof tune / sizeof *tune);
        }

        /* Sideways: at once, then again and again while the key is down */
        int way = held[KEY_RIGHT] - held[KEY_LEFT];
        if (hit[KEY_LEFT] || hit[KEY_RIGHT]) shift = -0.13f;
        else if (way && (shift += passed) > 0.04f) shift = 0; else way = 0;
        if (hit[KEY_LEFT]) way = -1;
        if (hit[KEY_RIGHT]) way = 1;
        if (way && fits(turn, px + way, py)) px += way;

        int spin = (hit[KEY_UP] || hit[KEY_X]) - hit[KEY_Z];
        if (spin) {
            static const signed char tries[][2] = { { 0, 0 }, { -1, 0 }, { 1, 0 }, { 0, -1 }, { -2, 0 }, { 2, 0 } };
            for (int i = 0; i < 6; i++)
                if (fits((turn + spin) & 3, px + tries[i][0], py + tries[i][1])) {
                    turn = (turn + spin) & 3;
                    px += tries[i][0];
                    py += tries[i][1];
                    beep(SQUARE, 500, 600, 0.04f, 0.12f);
                    break;
                }
        }

        float wait = 0.8f;
        for (int i = 0; i < level && i < 18; i++) wait *= 0.82f;
        if (held[KEY_DOWN] && wait > 0.04f) wait = 0.04f;
        fall += passed;
        int landed = 0;
        if (hit[KEY_SPACE]) {
            while (fits(turn, px, py + 1)) { py++; score += 2; }
            landed = 1;
        } else while (fall > wait && !landed) {
            fall -= wait;
            if (fits(turn, px, py + 1)) { py++; score += held[KEY_DOWN]; } else landed = 1;
        }
        if (landed) {
            fall = 0;
            land();
            if (!new_shape()) {
                playing = 0;
                beep(SQUARE, 300, 60, 0.8f, 0.4f);
                message = keep_score("blocks", score) ? "A new best score!" : "Game over";
            }
        }
    }
}
