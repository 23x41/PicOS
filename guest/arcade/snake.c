/* A line of penguins: each fish that the first one eats makes the line longer.
 *
 * Licensed under GPL-2.0-or-later. */
#include <stdio.h>
#include <string.h>

#include "kit.h"

enum { CELL = 10, COLS = 30, ROWS = 17, LEFT = 10, TOP = 22, MOST = COLS * ROWS };

static struct { signed char x, y; } line[MOST], fish;
static int length, score;

static int taken(int x, int y, int count)
{
    for (int i = 0; i < count; i++) if (line[i].x == x && line[i].y == y) return 1;
    return 0;
}

static void picture(int x, int y, const char *const *rows)
{
    for (int j = 0; j < CELL; j++)
        for (int i = 0; i < CELL; i++) {
            int c = rows[j][i];
            if (c != ' ') canvas[(y + j) * W + x + i] = c == '#' ? BLACK : c == 'w' ? WHITE : c == 'o' ? ORANGE : c == 'b' ? BLUE : CYAN;
        }
}

static void draw(int moving, const char *message)
{
    static const char *const penguin[] = { "   ####   ", "  ######  ", "  #w##w#  ", "  ##oo##  ", " ######## ", " ##wwww## ",
                                           "###wwww###", " ##wwww## ", "  #wwww#  ", "  oo  oo  " };
    static const char *const catch[] = { "          ", "    bb    ", "b  bbbb   ", "bbbbbbbbb ", " bbbcbb#bb", " bbbbbbbbb", "bbbbbbbb  ",
                                         "b  bbbb   ", "    bb    ", "          " };
    char words[40];
    for (int y = 0; y < ROWS; y++)
        for (int x = 0; x < COLS; x++) box(LEFT + x * CELL, TOP + y * CELL, CELL, CELL, (x + y) % 2 ? FREE : FREE + 1);
    box(0, 0, W, TOP, NAVY);
    box(0, TOP, LEFT, H - TOP, NAVY);
    box(LEFT + COLS * CELL, TOP, LEFT, H - TOP, NAVY);
    box(0, TOP + ROWS * CELL, W, H, NAVY);
    snprintf(words, sizeof words, "Fish %d", score);
    text(10, 3, words, WHITE);
    snprintf(words, sizeof words, "Best %d", best_score("snake"));
    text(W - 10 - 8 * strlen(words), 3, words, GREY);
    if (score || moving) picture(LEFT + fish.x * CELL, TOP + fish.y * CELL, catch);
    for (int i = length - 1; i >= 0; i--) {
        int x = LEFT + line[i].x * CELL, y = TOP + line[i].y * CELL;
        picture(x, y, penguin);
        if (!i) box(x + 2, y, 6, 2, RED); /* the first one has a hat */
    }
    if (message) {
        box(40, 70, 240, 60, NAVY);
        middle(78, message, YELLOW);
        middle(102, "Enter plays, Esc leaves", WHITE);
    }
}

static void new_fish(void)
{
    do {
        fish.x = kit_random(COLS);
        fish.y = kit_random(ROWS);
    } while (taken(fish.x, fish.y, length));
}

static void start(void)
{
    length = 3;
    score = 0;
    for (int i = 0; i < length; i++) {
        line[i].x = 8 - i;
        line[i].y = ROWS / 2;
    }
    new_fish();
}

void play_snake(void)
{
    static const int keys[4] = { KEY_RIGHT, KEY_DOWN, KEY_LEFT, KEY_UP };
    static const signed char dx[4] = { 1, 0, -1, 0 }, dy[4] = { 0, 1, 0, -1 };
    int way = 0, turns[3] = { 0 }, waiting = 0, playing = 0, paused = 0;
    float time = 0;
    const char *message = "Penguin line";

    kit_colour(FREE, 200, 226, 240);
    kit_colour(FREE + 1, 212, 234, 246);
    kit_colours();
    start();
    for (;;) {
        draw(playing, paused ? "Paused" : message);
        float passed = kit_frame(50);
        if (hit[KEY_ESC] || hit[KEY_F10]) return;
        if (!playing || paused) {
            if (hit[KEY_ENTER] || (paused && hit[KEY_P])) {
                if (!paused) {
                    start();
                    way = waiting = 0;
                }
                playing = 1;
                paused = 0;
                message = NULL;
            }
            continue;
        }
        if (hit[KEY_P]) paused = 1;
        /* Remember quick turns, or the second of two would be lost. */
        for (int k = 0; k < 4; k++)
            if (hit[keys[k]] && waiting < 3 && (k & 1) != ((waiting ? turns[waiting - 1] : way) & 1)) turns[waiting++] = k;
        float step = 0.16f - score * 0.002f;
        if (step < 0.06f) step = 0.06f;
        if ((time += passed) < step) continue;
        time -= step;
        if (time > step) time = 0;
        if (waiting) {
            way = turns[0];
            turns[0] = turns[1];
            turns[1] = turns[2];
            waiting--;
        }
        int x = line[0].x + dx[way], y = line[0].y + dy[way], eats = x == fish.x && y == fish.y;
        if (x < 0 || y < 0 || x >= COLS || y >= ROWS || taken(x, y, length - 1)) { /* the last one moves away */
            playing = 0;
            beep(NOISE, 2000, 200, 0.5f, 0.5f);
            message = keep_score("snake", score) ? "A new best score!" : "Bump! The line is broken";
            continue;
        }
        if (eats && length < MOST - 1) length++;
        memmove(line + 1, line, (length - 1) * sizeof *line);
        line[0].x = x;
        line[0].y = y;
        if (eats) {
            score++;
            beep(SQUARE, 440, 880, 0.12f, 0.3f);
            new_fish();
        }
    }
}
