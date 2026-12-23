/* The desktop's writing window, for plain text. Inside, a letter is one byte: its place in
 * the screen's fonts. Files are UTF-8. A file with letters the fonts lack can only be read,
 * so that saving never loses anything.
 *
 * Licensed under GPL-2.0-or-later. */
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "desktop.h"

enum { HEAD = 32, LEFT = 8, UNDO = 24, LARGEST = 1 << 20, TAB = 4 };
struct copy { unsigned char *text; int size, at; };
struct page {
    char path[PATH_MAX];
    unsigned char *text;
    int size, room, at, from; /* the cursor, and where the selection starts */
    int *lines, line_count, line_room, top, goal; /* where each line on screen starts; the column up and down aim for */
    int changed, only_read, returns, down, pulling, closing, leaving, typing;
    struct copy undo[UNDO];
    int undos;
};
static unsigned char *clipboard;
static int clip_size;

static const struct { const char *label; int x, w; } tools[] = {
    { "Save", 6, 50 }, { "Save as", 60, 66 }, { "Undo", 134, 50 }, { "Cut", 192, 42 }, { "Copy", 238, 50 }, { "Paste", 292, 54 } };
enum { SAVE, SAVE_AS, TAKE_BACK, CUT, COPY, PASTE, TOOLS };

static int columns(struct window *w) { return (inside_w(w) - LEFT * 2 - 10) / 8; }
static int rows(struct window *w) { return (inside_h(w) - HEAD - 6) / 16; }
static int step(int ch, int column) { return ch == '\t' ? TAB - column % TAB : 1; }

static void name_window(struct window *w)
{
    struct page *p = w->data;
    const char *name = strrchr(p->path, '/');
    snprintf(w->title, sizeof w->title, "%s%.60s%s", p->changed ? "* " : "", name ? name + 1 : "New page", p->only_read ? " (only to read)" : "");
}

/* Works out where lines start, breaking long ones at spaces */
static void layout(struct window *w)
{
    struct page *p = w->data;
    int most = columns(w), at = 0;
    p->line_count = 0;
    for (;;) {
        if (p->line_count == p->line_room) {
            int *more = realloc(p->lines, (p->line_room * 2 + 256) * sizeof *more);
            if (!more) return;
            p->lines = more;
            p->line_room = p->line_room * 2 + 256;
        }
        p->lines[p->line_count++] = at;
        int column = 0, space = -1, i = at;
        while (i < p->size && p->text[i] != '\n') {
            column += step(p->text[i], column);
            if (column > most && i > at && p->text[i] != ' ') break; /* spaces may hang over the edge */
            if (p->text[i] == ' ' || p->text[i] == '\t') space = i;
            i++;
        }
        if (i >= p->size) return;
        at = p->text[i] == '\n' ? i + 1 : space >= at ? space + 1 : i;
    }
}

static int line_of(const struct page *p, int at)
{
    int low = 0, high = p->line_count - 1;
    while (low < high) {
        int middle = (low + high + 1) / 2;
        if (p->lines[middle] <= at) low = middle;
        else high = middle - 1;
    }
    return low;
}

static int column_of(const struct page *p, int at)
{
    int column = 0;
    for (int i = p->lines[line_of(p, at)]; i < at; i++) column += step(p->text[i], column);
    return column;
}

static int line_end(const struct page *p, int line) { return line + 1 < p->line_count ? p->lines[line + 1] - 1 : p->size; }

static int place(const struct page *p, int line, int column)
{
    if (line < 0) return 0;
    if (line >= p->line_count) return p->size;
    int i = p->lines[line], end = line_end(p, line);
    for (int c = 0; i < end; i++) {
        c += step(p->text[i], c);
        if (c > column) break;
    }
    return i;
}

static void in_sight(struct window *w)
{
    struct page *p = w->data;
    int line = line_of(p, p->at), n = rows(w);
    if (line < p->top) p->top = line;
    if (line >= p->top + n) p->top = line - n + 1;
    if (p->top > p->line_count - 1) p->top = p->line_count - 1;
    if (p->top < 0) p->top = 0;
}

/* ---- Changing the text ---- */

static void remember(struct page *p)
{
    unsigned char *text = malloc(p->size + 1);
    if (!text) return;
    memcpy(text, p->text, p->size);
    if (p->undos == UNDO) {
        free(p->undo[0].text);
        memmove(p->undo, p->undo + 1, --p->undos * sizeof *p->undo);
    }
    p->undo[p->undos++] = (struct copy){ text, p->size, p->at };
}

/* Replaces the selection. Typing letter after letter counts as one change for Undo. */
static void put(struct window *w, const unsigned char *text, int n, int typing)
{
    struct page *p = w->data;
    int a = p->at < p->from ? p->at : p->from, b = p->at > p->from ? p->at : p->from;
    if (p->only_read || (a == b && !n)) return;
    if (p->size - (b - a) + n > LARGEST) return tell("Write", "This page is full: 1 MB is the most.");
    if (!typing || !p->typing || a != b) remember(p);
    p->typing = typing;
    int size = p->size - (b - a) + n;
    if (size + 1 > p->room) {
        unsigned char *more = realloc(p->text, size * 2 + 1024);
        if (!more) return tell("Write", "There is no memory left for that.");
        p->text = more;
        p->room = size * 2 + 1024;
    }
    memmove(p->text + a + n, p->text + b, p->size - b);
    if (n) memcpy(p->text + a, text, n);
    p->size = size;
    p->at = p->from = a + n;
    p->changed = 1;
    layout(w);
    p->goal = column_of(p, p->at);
    name_window(w);
}

static void take_back(struct window *w)
{
    struct page *p = w->data;
    if (!p->undos) return;
    struct copy *c = &p->undo[--p->undos];
    free(p->text);
    p->text = c->text;
    p->size = c->size;
    p->room = c->size + 1;
    p->at = p->from = c->at;
    p->typing = 0;
    p->changed = 1;
    layout(w);
    name_window(w);
}

static void copy(struct page *p)
{
    int a = p->at < p->from ? p->at : p->from, n = abs(p->at - p->from);
    unsigned char *text = n ? malloc(n) : NULL;
    if (!text) return;
    memcpy(text, p->text + a, n);
    free(clipboard);
    clipboard = text;
    clip_size = n;
}

/* ---- Files ---- */

static int load(struct window *w, const char *path)
{
    struct page *p = w->data;
    struct stat s;
    snprintf(p->path, sizeof p->path, "%s", path);
    FILE *f = fopen(path, "rb");
    if (!f) return errno == ENOENT; /* a new file is fine */
    if (fstat(fileno(f), &s) || !S_ISREG(s.st_mode)) { fclose(f); return 0; }
    int most = s.st_size > LARGEST ? LARGEST : s.st_size;
    char *raw = malloc(most + 1);
    unsigned char *text = malloc(most + 1);
    if (!raw || !text) { free(raw); free(text); fclose(f); return 0; }
    most = fread(raw, 1, most, f);
    fclose(f);
    raw[most] = 0;
    p->only_read = s.st_size > LARGEST || access(path, W_OK);
    int plain = 0, dos = 0;
    for (const char *at = raw; at < raw + most;) {
        if (!*at) { at++; text[p->size++] = 254; p->only_read = 1; continue; }
        int u = next_letter(&at), ch = to_font(u);
        if (u == '\r' && *at == '\n') { dos++; continue; } /* Windows line ends come back when saving */
        if (u == '\n') plain++;
        if (ch < 0 || (ch < 32 && u != '\n' && u != '\t') || (ch < 128 && u >= 128)) { ch = 254; p->only_read = 1; }
        text[p->size++] = ch;
    }
    if (dos && dos != plain) p->only_read = 1; /* a mixture could not be put back */
    p->returns = dos > 0;
    free(raw);
    free(p->text);
    p->text = text;
    p->room = most + 1;
    return 1;
}

static void save_as(struct window *w);

/* Writes beside the old file first, so that a failure leaves that one whole. */
static int save(struct window *w)
{
    struct page *p = w->data;
    char beside[PATH_MAX + 8], message[200], letter[8];
    struct stat s;
    snprintf(beside, sizeof beside, "%s.new", p->path);
    int old = !stat(p->path, &s);
    FILE *f = fopen(beside, "wb");
    int ok = f != NULL;
    for (int i = 0; ok && i < p->size; i++) {
        if (p->text[i] == '\n' && p->returns) putc('\r', f);
        ok = fwrite(letter, 1, to_utf8(from_font(p->text[i]), letter), f) > 0;
    }
    if (f && old) fchmod(fileno(f), s.st_mode & 07777);
    if (f && fclose(f)) ok = 0;
    if (ok && rename(beside, p->path)) ok = 0;
    if (!ok) {
        snprintf(message, sizeof message, "The page was not saved: %s.", strerror(errno));
        if (f) remove(beside);
        p->closing = p->leaving = 0;
        tell("Write", message);
        return 0;
    }
    p->changed = 0;
    p->typing = 0;
    name_window(w);
    redraw();
    return 1;
}

static void saved_then_close(struct window *w)
{
    struct page *p = w->data;
    int leaving = p->leaving;
    if (!save(w) || !p->closing) return;
    window_close(w);
    if (leaving) leave_desktop();
}

static void over_it(void *data, int button, const char *text)
{
    struct window *w = data;
    if (!button) return saved_then_close(w);
    ((struct page *)w->data)->path[0] = 0;
    save_as(w);
}

static void named(void *data, int button, const char *name)
{
    struct window *w = data;
    struct page *p = w->data;
    char before[PATH_MAX];
    if (button || !name[0]) { p->closing = p->leaving = 0; return; }
    snprintf(before, sizeof before, "%s", p->path);
    if (name[0] == '/') snprintf(p->path, sizeof p->path, "%s", name);
    else snprintf(p->path, sizeof p->path, "/mnt/%s", name);
    if (strcmp(before, p->path) && !access(p->path, F_OK)) {
        ask("Save as", "There is a file with that name already.", "Replace it|Cancel", NULL, over_it, w);
        return;
    }
    saved_then_close(w);
}

static void save_as(struct window *w)
{
    struct page *p = w->data;
    ask("Save as", "Save the page as: (names without a / go in /mnt)", "Save|Cancel", p->path[0] ? p->path : "/mnt/page.txt", named, w);
}

static void keep(struct window *w)
{
    struct page *p = w->data;
    if (p->only_read) {
        p->closing = 0;
        tell("Write", "This file can only be read here, because it is too large, protected, or has letters that Write would lose.");
    } else if (p->path[0]) saved_then_close(w);
    else save_as(w);
}

static void use(struct window *w, int tool)
{
    struct page *p = w->data;
    if (tool == SAVE) keep(w);
    else if (tool == SAVE_AS) { if (p->only_read) keep(w); else save_as(w); }
    else if (tool == TAKE_BACK) take_back(w);
    else if (tool == COPY) copy(p);
    else if (tool == CUT && !p->only_read) { copy(p); put(w, NULL, 0, 0); }
    else if (tool == PASTE) put(w, clipboard, clip_size, 0);
    in_sight(w);
    redraw();
}

/* ---- The window ---- */

static void draw(struct window *w, int x, int y)
{
    struct page *p = w->data;
    int n = rows(w), a = p->at < p->from ? p->at : p->from, b = p->at > p->from ? p->at : p->from, here = line_of(p, p->at);
    for (int i = 0; i < TOOLS; i++) button(x + tools[i].x, y + 5, tools[i].w, 22, tools[i].label, p->down == i);
    fill(x + 3, y + HEAD, inside_w(w) - 6, inside_h(w) - HEAD - 3, WHITE);
    for (int row = 0; row < n && p->top + row < p->line_count; row++) {
        int line = p->top + row, end = line + 1 < p->line_count ? p->lines[line + 1] : p->size, column = 0, at = y + HEAD + 2 + row * 16;
        for (int i = p->lines[line]; i < end; i++) {
            int wide = step(p->text[i], column), chosen = i >= a && i < b, ch = p->text[i];
            if (chosen) fill(x + LEFT + column * 8, at, wide * 8, 16, PLUM);
            if (ch != '\n' && ch != '\t' && ch != ' ') letter(x + LEFT + column * 8, at, ch, chosen ? WHITE : BLACK, CLEAR);
            column += wide;
        }
        if (line == here && window_top(w)) fill(x + LEFT + column_of(p, p->at) * 8 - 1, at, 2, 16, CORAL);
    }
    if (p->line_count > n) {
        int high = n * 16, size = high * n / p->line_count;
        if (size < 12) size = 12;
        fill(x + inside_w(w) - 12, y + HEAD + 2, 8, high, SNOW);
        fill(x + inside_w(w) - 12, y + HEAD + 2 + (long long)(high - size) * p->top / (p->line_count - 1), 8, size, SLATE);
    }
}

static void move(struct window *w, int to, int held)
{
    struct page *p = w->data;
    p->at = to < 0 ? 0 : to > p->size ? p->size : to;
    if (!(held & SHIFT)) p->from = p->at;
    p->typing = 0;
}

static int word(const struct page *p, int at, int way)
{
    if (way < 0) {
        while (at > 0 && p->text[at - 1] <= ' ') at--;
        while (at > 0 && p->text[at - 1] > ' ') at--;
    } else {
        while (at < p->size && p->text[at] > ' ') at++;
        while (at < p->size && p->text[at] <= ' ') at++;
    }
    return at;
}

static void key(struct window *w, int code, int ch, int held)
{
    struct page *p = w->data;
    int line = line_of(p, p->at), control = held & CONTROL, sideways = 1;
    redraw();
    if (control && code == KEY_S) return use(w, SAVE);
    if (control && code == KEY_Z) return use(w, TAKE_BACK);
    if (control && code == KEY_X) return use(w, CUT);
    if (control && code == KEY_C) return use(w, COPY);
    if (control && code == KEY_V) return use(w, PASTE);
    if (control && code == KEY_A) { p->from = 0; p->at = p->size; return; }
    switch (code) {
    case KEY_LEFT: move(w, control ? word(p, p->at, -1) : p->at - 1, held); break;
    case KEY_RIGHT: move(w, control ? word(p, p->at, 1) : p->at + 1, held); break;
    case KEY_HOME: move(w, control ? 0 : p->lines[line], held); break;
    case KEY_END: move(w, control ? p->size : line_end(p, line), held); break;
    case KEY_UP: move(w, place(p, line - 1, p->goal), held); sideways = 0; break;
    case KEY_DOWN: move(w, place(p, line + 1, p->goal), held); sideways = 0; break;
    case KEY_PAGEUP: move(w, place(p, line - rows(w) + 1, p->goal), held); sideways = 0; break;
    case KEY_PAGEDOWN: move(w, place(p, line + rows(w) - 1, p->goal), held); sideways = 0; break;
    case KEY_BACKSPACE:
        if (p->at == p->from && p->at) p->from = p->at - 1;
        put(w, NULL, 0, p->typing);
        break;
    case KEY_DELETE:
        if (p->at == p->from && p->at < p->size) p->from = p->at + 1;
        put(w, NULL, 0, 0);
        break;
    case KEY_ENTER: case KEY_KPENTER: put(w, (const unsigned char *)"\n", 1, 0); break;
    case KEY_TAB: put(w, (const unsigned char *)"\t", 1, 1); break;
    default: {
        int c = to_font(ch);
        if (c < 32 || c == 127 || control || (held & ALT)) return;
        put(w, &(unsigned char){ c }, 1, 1); }
    }
    if (sideways) p->goal = column_of(p, p->at);
    in_sight(w);
}

static void mouse(struct window *w, int what, int x, int y)
{
    struct page *p = w->data;
    int tool = -1, n = rows(w);
    for (int i = 0; i < TOOLS; i++) if (y >= 5 && y < 27 && x >= tools[i].x && x < tools[i].x + tools[i].w) tool = i;
    redraw();
    if (what == WHEEL) {
        p->top += wheel * 3;
        if (p->top > p->line_count - n) p->top = p->line_count - n;
        if (p->top < 0) p->top = 0;
        return;
    }
    if (what == PRESS || what == DOUBLE) {
        p->down = tool;
        p->pulling = y < HEAD ? 0 : p->line_count > n && x > inside_w(w) - 15 ? 2 : 1;
    }
    if (p->pulling == 2 && what != RELEASE) {
        int to = (long long)(p->line_count - 1) * (y - HEAD) / (n * 16);
        p->top = to < 0 ? 0 : to > p->line_count - 1 ? p->line_count - 1 : to;
    } else if (p->pulling == 1 && what == DOUBLE) {
        p->from = p->at;
        while (p->from > 0 && p->text[p->from - 1] > ' ') p->from--;
        while (p->at < p->size && p->text[p->at] > ' ') p->at++;
        p->pulling = 0;
    } else if (p->pulling == 1 && what != RELEASE) {
        int line = p->top + (y - HEAD - 2 < 0 ? -1 : (y - HEAD - 2) / 16);
        move(w, place(p, line, (x - LEFT + 4) / 8), what == DRAG ? SHIFT : 0);
        p->goal = column_of(p, p->at);
        in_sight(w);
    }
    if (what == RELEASE) {
        int was = p->down;
        p->down = -1;
        p->pulling = 0;
        if (was >= 0 && was == tool) use(w, was);
    }
}

static void closing(void *data, int button, const char *text)
{
    struct window *w = data;
    struct page *p = w->data;
    int leaving = p->leaving;
    if (button == 0) { p->closing = 1; keep(w); return; }
    p->leaving = 0;
    if (button == 2) return;
    window_close(w);
    if (leaving) leave_desktop();
}

static int ask_first(struct window *w, int leaving)
{
    struct page *p = w->data;
    char question[200];
    if (!p->changed) return 1;
    p->leaving = leaving;
    p->closing = 0;
    const char *name = strrchr(p->path, '/');
    snprintf(question, sizeof question, "Keep the changes to %.80s?", name ? name + 1 : "the new page");
    ask("Write", question, "Save|Drop|Cancel", NULL, closing, w);
    return 0;
}

static int close_page(struct window *w) { return ask_first(w, 0); }

/* The desktop is ending: 0 when a page asks what to do; it then goes on leaving by itself. */
int write_may_leave(struct window *w) { return w->kind->close != close_page || ask_first(w, 1); }

static void resize(struct window *w)
{
    layout(w);
    in_sight(w);
}

static void gone(struct window *w)
{
    struct page *p = w->data;
    for (int i = 0; i < p->undos; i++) free(p->undo[i].text);
    free(p->lines);
    free(p->text);
    free(p);
}

void write_open(const char *path)
{
    static const struct kind kind = { .draw = draw, .key = key, .mouse = mouse, .resize = resize, .close = close_page, .gone = gone };
    struct page *p = calloc(1, sizeof *p);
    if (!p || !(p->text = malloc(1))) { free(p); return; }
    p->room = 1;
    p->down = -1;
    struct window *w = window_open(&kind, "New page", I_PAGE, 500, HEAD + 17 * 16 + 6, p);
    if (!w) { free(p->text); free(p); return; }
    if (path && !load(w, path)) {
        window_close(w);
        tell("Write", "That file cannot be opened.");
        return;
    }
    layout(w);
    name_window(w);
}
