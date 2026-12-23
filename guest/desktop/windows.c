/* The desktop's small windows: questions, the calculator, and settings.
 *
 * Licensed under GPL-2.0-or-later. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "desktop.h"

/* ---- Questions ---- */

struct question {
    char lines[6][64], labels[3][16], text[200];
    int line_count, label_count, typing, down;
    void (*done)(void *data, int button, const char *text);
    void *data;
};

static void question_draw(struct window *w, int x, int y)
{
    struct question *q = w->data;
    for (int i = 0; i < q->line_count; i++) print(x + 14, y + 12 + i * 18, q->lines[i], BLACK);
    if (q->typing) {
        int at = y + 14 + q->line_count * 18, room = (inside_w(w) - 40) / 8;
        const char *text = q->text;
        for (int over = width_of(text) / 8 - room; over > 0; over--) next_letter(&text); /* the end stays in sight */
        fill(x + 12, at, inside_w(w) - 24, 22, WHITE);
        frame(x + 12, at, inside_w(w) - 24, 22, SLATE, SNOW);
        print(x + 16, at + 3, text, BLACK);
        fill(x + 16 + width_of(text), at + 3, 2, 16, PLUM);
    }
    for (int i = 0; i < q->label_count; i++)
        button(x + inside_w(w) - (q->label_count - i) * 96, y + inside_h(w) - 34, 86, 24, q->labels[i], q->down == i);
}

static void answered(struct window *w, int which)
{
    struct question *q = w->data;
    window_close(w); /* first, as the answer may open another window */
    if (q->done) q->done(q->data, which, q->typing ? q->text : NULL);
}

static void question_key(struct window *w, int code, int ch, int held)
{
    struct question *q = w->data;
    size_t n = strlen(q->text);
    redraw();
    if (code == KEY_ENTER || code == KEY_KPENTER) answered(w, q->down < 0 ? 0 : q->down);
    else if (code == KEY_ESC) answered(w, q->label_count - 1);
    else if (code == KEY_TAB || (!q->typing && (code == KEY_LEFT || code == KEY_RIGHT)))
        q->down = ((q->down < 0 ? 0 : q->down) + (code == KEY_LEFT || (held & SHIFT) ? q->label_count - 1 : 1)) % q->label_count;
    else if (q->typing && code == KEY_BACKSPACE && n) {
        while (--n && (q->text[n] & 0xC0) == 0x80) { }
        q->text[n] = 0;
    } else if (q->typing && ch >= 32 && ch != 127 && !(held & (CONTROL | ALT)) && n < sizeof q->text - 5) to_utf8(ch, q->text + n);
}

static void question_mouse(struct window *w, int what, int x, int y)
{
    struct question *q = w->data;
    int on = -1;
    for (int i = 0; i < q->label_count; i++) {
        int left = inside_w(w) - (q->label_count - i) * 96;
        if (x >= left && x < left + 86 && y >= inside_h(w) - 34 && y < inside_h(w) - 10) on = i;
    }
    if (what == WHEEL) return;
    if (what == RELEASE && on >= 0) return answered(w, on);
    if (q->down != on) redraw();
    q->down = on;
}

static int question_close(struct window *w)
{
    answered(w, ((struct question *)w->data)->label_count - 1);
    return 0;
}

static void question_gone(struct window *w) { free(w->data); }

void ask(const char *title, const char *question, const char *buttons, const char *text,
         void (*done)(void *data, int button, const char *text), void *data)
{
    static const struct kind kind = { .draw = question_draw, .key = question_key, .mouse = question_mouse, .close = question_close,
                                      .gone = question_gone, .fixed = 1, .modal = 1 };
    struct question *q = calloc(1, sizeof *q);
    if (!q) return;
    int wide = 0, column = 0;
    /* Break the question into lines at spaces, as the letters allow. */
    while (*question && q->line_count < 6) {
        char *l = q->lines[q->line_count];
        size_t n = strcspn(question, "\n"), most = sizeof q->lines[0] - 5;
        if (n > most) {
            for (n = most; n > 20 && question[n] != ' '; n--) { }
            while (n > 20 && (question[n] & 0xC0) == 0x80) n--;
        }
        memcpy(l, question, n);
        question += n;
        if (*question == '\n' || *question == ' ') question++;
        column = width_of(l);
        if (column > wide) wide = column;
        q->line_count++;
    }
    for (; *buttons && q->label_count < 3; q->label_count++) {
        size_t n = strcspn(buttons, "|");
        snprintf(q->labels[q->label_count], sizeof q->labels[0], "%.*s", (int)n, buttons);
        buttons += n + (buttons[n] == '|');
    }
    q->typing = text != NULL;
    if (text) snprintf(q->text, sizeof q->text, "%s", text);
    q->down = -1;
    q->done = done;
    q->data = data;
    wide += 28;
    if (wide < 330) wide = 330;
    if (!window_open(&kind, title, I_PENGUIN, wide, q->line_count * 18 + (text ? 28 : 0) + 60, q)) free(q);
}

void tell(const char *title, const char *message) { ask(title, message, "OK", NULL, NULL, NULL); }

/* ---- The calculator ---- */

struct sums { char shown[32]; double kept; char waiting; int fresh, typed, wrong, down; }; /* fresh: the next digit starts a new number */
static const char sum_keys[] = "C<%/789*456-123+0.r="; /* r is the square root */
enum { WIDE = 44, HIGH = 32 };

static void sums_show(struct sums *s, double value)
{
    s->wrong = !isfinite(value);
    if (s->wrong) strcpy(s->shown, "No result");
    else snprintf(s->shown, sizeof s->shown, "%.12g", value == 0 ? 0 : value);
    s->fresh = 1;
}

static void sums_press(struct sums *s, char c)
{
    double now = atof(s->shown);
    size_t n = strlen(s->shown);
    redraw();
    if (c == 'C' || s->wrong) {
        *s = (struct sums){ .shown = "0", .fresh = 1, .down = s->down };
        if (c == 'C') return;
    }
    if ((c >= '0' && c <= '9') || c == '.') {
        if (s->fresh) { strcpy(s->shown, c == '.' ? "0" : ""); n = strlen(s->shown); }
        s->fresh = 0;
        s->typed = 1;
        if (n < 15 && (c != '.' || !strchr(s->shown, '.'))) { s->shown[n] = c; s->shown[n + 1] = 0; }
        if (s->shown[0] == '0' && s->shown[1] && s->shown[1] != '.') memmove(s->shown, s->shown + 1, strlen(s->shown));
    } else if (c == '<') {
        if (s->fresh || n < 2) { strcpy(s->shown, "0"); s->fresh = 1; }
        else s->shown[n - 1] = 0;
    } else if (c == 'r') sums_show(s, sqrt(now));
    else if (c == '%') sums_show(s, s->waiting == '+' || s->waiting == '-' ? s->kept * now / 100 : now / 100);
    else {
        if (s->waiting && (s->typed || c == '=')) {
            double a = s->kept;
            now = s->waiting == '+' ? a + now : s->waiting == '-' ? a - now : s->waiting == '*' ? a * now : a / now;
        }
        sums_show(s, now);
        s->kept = now;
        s->waiting = c == '=' ? 0 : c;
        s->typed = 0;
    }
    if (c == '%' || c == 'r') s->typed = 1;
}

static void sums_draw(struct window *w, int x, int y)
{
    struct sums *s = w->data;
    fill(x + 8, y + 8, inside_w(w) - 16, 28, BLACK);
    print(x + inside_w(w) - 16 - width_of(s->shown), y + 14, s->shown, LIME);
    if (s->waiting) letter(x + 14, y + 14, s->waiting, TEAL, CLEAR);
    for (int i = 0; i < 20; i++) {
        char label[4] = { sum_keys[i] };
        if (label[0] == 'r') strcpy(label, "\u221A");
        if (label[0] == '<') strcpy(label, "\u2190");
        button(x + 8 + i % 4 * (WIDE + 4), y + 44 + i / 4 * (HIGH + 4), WIDE, HIGH, label, s->down == i);
    }
}

static void sums_key(struct window *w, int code, int ch, int held)
{
    if (code == KEY_ENTER || code == KEY_KPENTER) ch = '=';
    if (code == KEY_BACKSPACE) ch = '<';
    if (code == KEY_ESC || code == KEY_DELETE || ch == 'c') ch = 'C';
    if (ch == ',') ch = '.';
    if (ch && ch < 128 && strchr(sum_keys, ch)) sums_press(w->data, ch);
}

static void sums_mouse(struct window *w, int what, int x, int y)
{
    struct sums *s = w->data;
    int col = (x - 8) / (WIDE + 4), row = (y - 44) / (HIGH + 4);
    redraw();
    s->down = -1;
    if (what == PRESS || what == DOUBLE) {
        if (x < 8 || y < 44 || col > 3 || row > 4) return;
        s->down = row * 4 + col;
        sums_press(s, sum_keys[s->down]);
    }
}

static void sums_gone(struct window *w) { free(w->data); }

void sums_open(void)
{
    static const struct kind kind = { .draw = sums_draw, .key = sums_key, .mouse = sums_mouse, .gone = sums_gone, .fixed = 1 };
    struct sums *s = calloc(1, sizeof *s);
    if (!s) return;
    *s = (struct sums){ .shown = "0", .fresh = 1, .down = -1 };
    if (!window_open(&kind, "Calculator", I_SUMS, 4 * (WIDE + 4) + 12, 5 * (HIGH + 4) + 48, s)) free(s);
}

/* ---- Settings ---- */

static const char kept[] = "/mnt/.desktop";
static int volume, set_row;
enum { BAR_X = 120, BAR_W = 200 };

static void keep(void)
{
    FILE *f = fopen(kept, "w");
    if (!f) return;
    fprintf(f, "background %d\n", background);
    fclose(f);
}

void settings_load(void)
{
    FILE *f = fopen(kept, "r");
    if (f) {
        if (fscanf(f, "background %d", &background) != 1 || background < 0 || background > 3) background = 0;
        fclose(f);
    }
}

static void set_volume(int to)
{
    char command[40];
    volume = to < 0 ? 0 : to > 100 ? 100 : to;
    snprintf(command, sizeof command, "volume %d >/dev/null 2>&1", volume);
    if (system(command)) { }
    redraw();
}

static void settings_draw(struct window *w, int x, int y)
{
    static const char *const help[] = { "Alt+F1, or the Windows key", "The Start menu", "Alt+Tab, or Alt+`", "The next window", "Alt+F10", "Fill the screen, and back",
                                        "Alt+Q, or Alt+F4", "Close the window", "Shift+PgUp, or the wheel", "Earlier lines in a terminal" };
    print(x + 14, y + 12, "Volume", set_row == 0 ? PLUM : BLACK);
    if (volume < 0) print(x + BAR_X, y + 12, "No sound card", SLATE);
    else {
        char text[8];
        fill(x + BAR_X, y + 18, BAR_W, 4, SLATE);
        fill(x + BAR_X, y + 18, volume * BAR_W / 100, 4, PLUM);
        button(x + BAR_X - 5 + volume * BAR_W / 100, y + 11, 10, 18, "", 0);
        snprintf(text, sizeof text, "%d", volume);
        print(x + BAR_X + BAR_W + 16, y + 12, text, BLACK);
    }
    print(x + 14, y + 42, "Background", set_row == 1 ? PLUM : BLACK);
    for (int i = 0; wallpapers[i]; i++) {
        int at = y + 42 + i * 20;
        frame(x + BAR_X, at + 2, 12, 12, SLATE, SLATE);
        if (i == background) fill(x + BAR_X + 3, at + 5, 6, 6, PLUM);
        print(x + BAR_X + 20, at, wallpapers[i], BLACK);
    }
    fill(x + 14, y + 130, inside_w(w) - 28, 1, SLATE);
    print(x + 14, y + 138, "Keys", BLACK);
    for (unsigned i = 0; i < sizeof help / sizeof *help; i += 2) {
        print(x + 14, y + 158 + i * 9, help[i], PLUM);
        print(x + 238, y + 158 + i * 9, help[i + 1], BLACK);
    }
    print(x + 14, y + 256, "Files in /mnt are kept. The page around this screen has", SLATE);
    print(x + 14, y + 272, "more settings, and hands the mouse over when you click.", SLATE);
}

static void set_background(int to)
{
    background = (to + 4) % 4;
    keep();
    redraw();
}

static void settings_key(struct window *w, int code, int ch, int held)
{
    int step = code == KEY_RIGHT || code == KEY_KPPLUS ? 1 : code == KEY_LEFT || code == KEY_KPMINUS ? -1 : 0;
    redraw();
    if (code == KEY_ESC) window_close(w);
    else if (code == KEY_UP || code == KEY_DOWN || code == KEY_TAB) set_row = !set_row;
    else if (step && set_row) set_background(background + step);
    else if (step && volume >= 0) set_volume(volume + step * 10);
}

static void settings_mouse(struct window *w, int what, int x, int y)
{
    static int pulling;
    if (what == PRESS || what == DOUBLE) {
        pulling = volume >= 0 && y >= 6 && y < 34 && x > BAR_X - 10 && x < BAR_X + BAR_W + 10;
        if (y >= 42 && y < 122 && x >= BAR_X) set_background((y - 42) / 20);
    }
    if (pulling && what != WHEEL) {
        int to = (x - BAR_X) * 100 / BAR_W;
        volume = to < 0 ? 0 : to > 100 ? 100 : to;
        redraw();
        if (what == RELEASE) { set_volume(volume); pulling = 0; }
    }
}

void settings_open(void)
{
    static const struct kind kind = { .draw = settings_draw, .key = settings_key, .mouse = settings_mouse, .fixed = 1 };
    FILE *f = popen("volume 2>/dev/null", "r");
    if (!f || fscanf(f, "%d", &volume) != 1) volume = -1;
    if (f) pclose(f);
    window_open(&kind, "Settings and help", I_GEAR, 476, 298, NULL);
}
