/* Terminal windows for the PicOS desktop. They understand what Linux's own text screen
 * does (TERM=linux), so programs look the same here as there.
 *
 * Licensed under GPL-2.0-or-later. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include "desktop.h"

enum { WIDEST = 106, LINES = 400, PLAIN = SNOW }; /* a colour pair: letter | behind << 4 */

struct cell { unsigned char ch, colour; };
struct state { int x, y, front, back, bold, reverse, graphics, direct; };
struct terminal {
    struct cell lines[LINES][WIDEST]; /* a ring: old lines, then the screen */
    int base, old, cols, rows, scrolled;
    struct state now, saved;
    int top, bottom, wrap_next, hide_cursor, arrows, no_wrap, insert, origin;
    enum { TEXT, ESCAPE, CSI, OSC, CHARSET, SKIP } mode;
    int part[16], parts, question, osc, letter, more;
    pid_t child;
    int wait, over;
};

static struct cell *line(struct terminal *t, int row) { return t->lines[(t->base + row + LINES) % LINES]; }

static int colour_now(const struct terminal *t)
{
    int front = t->now.front, back = t->now.back;
    if (t->now.bold && front < 8) front += 8;
    return t->now.reverse ? back | front << 4 : front | back << 4;
}

static void blank(struct terminal *t, int row, int from, int to)
{
    struct cell *l = line(t, row);
    for (int x = from; x < to && x < WIDEST; x++) l[x] = (struct cell){ ' ', t->now.front | t->now.back << 4 };
}

static void scroll_up(struct terminal *t, int from)
{
    if (from == 0 && t->bottom == t->rows - 1) { /* the whole screen: keep the line that goes */
        t->base = (t->base + 1) % LINES;
        if (t->old < LINES - t->rows) t->old++;
        if (t->scrolled && t->scrolled < t->old) t->scrolled++;
    } else for (int y = from; y < t->bottom; y++) memcpy(line(t, y), line(t, y + 1), sizeof *t->lines);
    blank(t, t->bottom, 0, WIDEST);
}

static void scroll_down(struct terminal *t, int from)
{
    for (int y = t->bottom; y > from; y--) memcpy(line(t, y), line(t, y - 1), sizeof *t->lines);
    blank(t, from, 0, WIDEST);
}

static void down(struct terminal *t)
{
    if (t->now.y == t->bottom) scroll_up(t, t->top);
    else if (t->now.y < t->rows - 1) t->now.y++;
}

static void up(struct terminal *t)
{
    if (t->now.y == t->top) scroll_down(t, t->top);
    else if (t->now.y) t->now.y--;
}

static void put(struct terminal *t, int ch)
{
    if (t->wrap_next && !t->no_wrap) {
        t->now.x = 0;
        down(t);
    }
    t->wrap_next = 0;
    struct cell *l = line(t, t->now.y);
    if (t->insert) memmove(l + t->now.x + 1, l + t->now.x, (t->cols - t->now.x - 1) * sizeof *l);
    l[t->now.x] = (struct cell){ ch, colour_now(t) };
    if (t->now.x == t->cols - 1) t->wrap_next = 1;
    else t->now.x++;
}

static void go(struct terminal *t, int x, int y)
{
    t->wrap_next = 0;
    t->now.x = x < 0 ? 0 : x >= t->cols ? t->cols - 1 : x;
    t->now.y = y < 0 ? 0 : y >= t->rows ? t->rows - 1 : y;
}

static void reset(struct terminal *t)
{
    t->now = t->saved = (struct state){ .front = PLAIN };
    t->top = t->wrap_next = t->hide_cursor = t->arrows = t->no_wrap = t->insert = t->origin = 0;
    t->bottom = t->rows - 1;
    for (int y = 0; y < t->rows; y++) blank(t, y, 0, WIDEST);
}

static void answer(struct window *w, const char *text, int n)
{
    /* The other end may be busy. Dropping keys beats hanging the desktop. */
    if (w->fd >= 0 && write(w->fd, text, n) < 0) { }
}

static int nearest(int r, int g, int b)
{
    int best = 0, least = 1 << 30;
    for (int i = 0; i < 16; i++) {
        int x = r - colours[i * 3], y = g - colours[i * 3 + 1], z = b - colours[i * 3 + 2], d = 3 * x * x + 5 * y * y + 2 * z * z;
        if (d < least) { least = d; best = i; }
    }
    return best;
}

static int extended(struct terminal *t, int *i) /* 38;5;n and 38;2;r;g;b */
{
    static const unsigned char steps[6] = { 0, 95, 135, 175, 215, 255 };
    if (*i + 2 < t->parts && t->part[*i + 1] == 5) {
        int n = t->part[*i += 2] & 255;
        if (n < 16) return n;
        if (n >= 232) return nearest(8 + (n - 232) * 10, 8 + (n - 232) * 10, 8 + (n - 232) * 10);
        n -= 16;
        return nearest(steps[n / 36], steps[n / 6 % 6], steps[n % 6]);
    }
    if (*i + 4 < t->parts && t->part[*i + 1] == 2) {
        *i += 4;
        return nearest(t->part[*i - 2] & 255, t->part[*i - 1] & 255, t->part[*i] & 255);
    }
    *i = t->parts;
    return -1;
}

static void looks(struct terminal *t)
{
    struct state *s = &t->now;
    for (int i = 0, c; i < t->parts; i++) {
        int p = t->part[i];
        if (p == 0) { s->front = PLAIN; s->back = s->bold = s->reverse = 0; }
        else if (p == 1) s->bold = 1;
        else if (p == 2) { s->bold = 0; s->front = SLATE; }
        else if (p == 21 || p == 22) s->bold = 0;
        else if (p == 7) s->reverse = 1;
        else if (p == 27) s->reverse = 0;
        else if (p == 10) s->direct = 0;
        else if (p == 11 || p == 12) s->direct = 1;
        else if (p >= 30 && p < 38) s->front = p - 30;
        else if (p == 38) { if ((c = extended(t, &i)) >= 0) s->front = c; }
        else if (p == 39) s->front = PLAIN;
        else if (p >= 40 && p < 48) s->back = p - 40;
        else if (p == 48) { if ((c = extended(t, &i)) >= 0) s->back = c; }
        else if (p == 49) s->back = 0;
        else if (p >= 90 && p < 98) s->front = p - 82;
        else if (p >= 100 && p < 108) s->back = p - 92;
    }
}

static void modes(struct terminal *t, int on)
{
    for (int i = 0; i < t->parts; i++) {
        int p = t->part[i];
        if (!t->question) { if (p == 4) t->insert = on; }
        else if (p == 1) t->arrows = on;
        else if (p == 6) { t->origin = on; go(t, 0, on ? t->top : 0); }
        else if (p == 7) t->no_wrap = !on;
        else if (p == 25) t->hide_cursor = !on;
    }
}

static void sequence(struct window *w, struct terminal *t, int ch)
{
    int p = t->part[0], n = p ? p : 1, x = t->now.x, y = t->now.y;
    char text[40];
    struct cell *l = line(t, y);
    if (n > WIDEST) n = n > 9999 ? 9999 : n;
    switch (ch) {
    case '@': if (n > t->cols - x) n = t->cols - x;
        memmove(l + x + n, l + x, (t->cols - x - n) * sizeof *l); blank(t, y, x, x + n); break;
    case 'P': if (n > t->cols - x) n = t->cols - x;
        memmove(l + x, l + x + n, (t->cols - x - n) * sizeof *l); blank(t, y, t->cols - n, t->cols); break;
    case 'X': blank(t, y, x, x + n < t->cols ? x + n : t->cols); break;
    case 'A': go(t, x, y >= t->top && y - n < t->top ? t->top : y - n); break;
    case 'B': case 'e': go(t, x, y <= t->bottom && y + n > t->bottom ? t->bottom : y + n); break;
    case 'C': case 'a': go(t, x + n, y); break;
    case 'D': go(t, x - n, y); break;
    case 'E': go(t, 0, y + n); break;
    case 'F': go(t, 0, y - n); break;
    case 'G': case '`': go(t, n - 1, y); break;
    case 'd': go(t, x, n - 1 + (t->origin ? t->top : 0)); break;
    case 'H': case 'f': go(t, t->parts > 1 && t->part[1] ? t->part[1] - 1 : 0, n - 1 + (t->origin ? t->top : 0)); break;
    case 'J':
        if (p == 0) blank(t, y, x, WIDEST);
        if (p == 1) blank(t, y, 0, x + 1);
        for (int i = p == 0 ? y + 1 : 0; i < (p == 1 ? y : t->rows); i++) blank(t, i, 0, WIDEST);
        if (p == 3) t->old = t->scrolled = 0;
        break;
    case 'K': blank(t, y, p == 0 ? x : 0, p == 1 ? x + 1 : WIDEST); break;
    case 'L': if (y < t->top || y > t->bottom) break;
        for (int i = 0; i < n && i < t->rows; i++) scroll_down(t, y);
        go(t, 0, y); break;
    case 'M': if (y < t->top || y > t->bottom) break;
        for (int i = 0; i < n && i < t->rows; i++) { /* deleted lines are not kept as old ones */
            for (int j = y; j < t->bottom; j++) memcpy(line(t, j), line(t, j + 1), sizeof *t->lines);
            blank(t, t->bottom, 0, WIDEST);
        }
        go(t, 0, y); break;
    case 'S': for (int i = 0; i < n && i < t->rows; i++) scroll_up(t, t->top); break;
    case 'T': for (int i = 0; i < n && i < t->rows; i++) scroll_down(t, t->top); break;
    case 'm': if (!t->question) looks(t); break;
    case 'h': modes(t, 1); break;
    case 'l': modes(t, 0); break;
    case 'r': {
        int top = n - 1, bottom = t->parts > 1 && t->part[1] && t->part[1] <= t->rows ? t->part[1] - 1 : t->rows - 1;
        if (t->question || top >= bottom) break;
        t->top = top;
        t->bottom = bottom;
        go(t, 0, t->origin ? top : 0);
        break; }
    case 's': t->saved = t->now; break;
    case 'u': t->now = t->saved; go(t, t->now.x, t->now.y); break;
    case 'n':
        if (p == 5) answer(w, "\033[0n", 4);
        if (p == 6) answer(w, text, sprintf(text, "\033[%d;%dR", y + 1 - (t->origin ? t->top : 0), x + 1));
        break;
    case 'c': if (!t->question) answer(w, "\033[?6c", 5); break;
    }
}

static void take(struct window *w, struct terminal *t, int c)
{
    static const unsigned char lines[] = "\004\261\t\f\r\n\370\361#\v\331\277\332\300\305~\304\304\304_\303\264\301\302\263\363\362\343\330\234\372"; /* ` to ~ */
    /* Control characters work anywhere, even in the middle of a sequence. */
    if (c < 32 && t->mode != OSC) {
        t->more = 0;
        if (c == '\r') go(t, 0, t->now.y);
        else if (c == '\n' || c == '\v' || c == '\f') { t->wrap_next = 0; down(t); }
        else if (c == '\b') go(t, t->now.x - 1, t->now.y);
        else if (c == '\t') go(t, (t->now.x | 7) + 1, t->now.y);
        else if (c == 14 || c == 15) t->now.graphics = c == 14;
        else if (c == 24 || c == 26) t->mode = TEXT;
        else if (c == 27) t->mode = ESCAPE;
        return;
    }
    switch (t->mode) {
    case TEXT:
        if (t->now.direct) { put(t, c); return; }
        if (t->more && (c & 0xC0) == 0x80) {
            t->letter = t->letter << 6 | (c & 63);
            if (--t->more) return;
            int ch = to_font(t->letter);
            if (ch >= 0 || t->letter < 0x300 || t->letter > 0x36F) put(t, ch < 0 ? 254 : ch); /* accents of their own are left out */
            return;
        }
        t->more = 0;
        if (c >= 0xC2 && c < 0xF5) {
            t->more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
            t->letter = c & (0x3F >> t->more);
        } else if (c != 127) put(t, t->now.graphics && c >= '`' && c <= '~' ? lines[c - '`'] : c);
        return;
    case ESCAPE:
        t->mode = TEXT;
        if (c == '[') {
            t->mode = CSI;
            memset(t->part, 0, sizeof t->part);
            t->parts = 1;
            t->question = 0;
        } else if (c == ']') { t->mode = OSC; t->osc = 0; }
        else if (c == '(' || c == ')') { t->mode = CHARSET; t->osc = c; }
        else if (c == '%' || c == '#') t->mode = SKIP;
        else if (c == '7') t->saved = t->now;
        else if (c == '8') { t->now = t->saved; go(t, t->now.x, t->now.y); }
        else if (c == 'D') down(t);
        else if (c == 'E') { go(t, 0, t->now.y); down(t); }
        else if (c == 'M') { t->wrap_next = 0; up(t); }
        else if (c == 'c') reset(t);
        return;
    case CSI:
        if (c >= '0' && c <= '9') {
            int *p = &t->part[t->parts - 1];
            if (*p < 100000) *p = *p * 10 + c - '0';
        } else if (c == ';' || c == ':') { if (t->parts < 16) t->parts++; }
        else if (c >= '<' && c <= '?') t->question = 1;
        else if (c >= 0x40) { t->mode = TEXT; sequence(w, t, c); }
        return;
    case OSC: /* titles and colours: read past them */
        if (t->osc == 0 && c == 'R') { t->mode = TEXT; return; }
        if (t->osc == 0) t->osc = c == 'P' ? 8 : -1;
        if (t->osc > 0 && --t->osc == 0) t->mode = TEXT;
        if (c == 7 || c == 27) t->mode = c == 27 ? ESCAPE : TEXT;
        return;
    case CHARSET:
        if (t->osc == '(') t->now.graphics = c == '0';
        t->mode = TEXT;
        return;
    case SKIP: t->mode = TEXT; return;
    }
}

/* ---- The window ---- */

static void draw(struct window *w, int x, int y)
{
    struct terminal *t = w->data;
    int fw = w->filled ? 8 : 6, fh = w->filled ? 16 : 10;
    int left = x + (inside_w(w) - t->cols * fw) / 2, top = y + (inside_h(w) - t->rows * fh) / 2;
    fill(x, y, inside_w(w), inside_h(w), BLACK);
    for (int row = 0; row < t->rows; row++) {
        struct cell *l = line(t, row - t->scrolled);
        for (int col = 0; col < t->cols; col++) {
            int front = l[col].colour & 15, back = l[col].colour >> 4;
            if (row == t->now.y && col == t->now.x && !t->hide_cursor && !t->scrolled && !t->over) {
                front = BLACK;
                back = window_top(w) ? MOON : SLATE;
            } else if (l[col].ch == ' ' && !back) continue;
            if (w->filled) letter(left + col * fw, top + row * fh, l[col].ch, front, back);
            else small_letter(left + col * fw, top + row * fh, l[col].ch, front, back);
        }
    }
    if (t->scrolled) fill(x + inside_w(w) - 4, y + (long)inside_h(w) * (t->old - t->scrolled) / (t->old + t->rows), 3,
                          inside_h(w) * t->rows / (t->old + t->rows) + 2, SKY);
}

static void resize(struct window *w)
{
    struct terminal *t = w->data;
    int cols = inside_w(w) / (w->filled ? 8 : 6), rows = inside_h(w) / (w->filled ? 16 : 10), was = t->rows;
    if (cols > WIDEST) cols = WIDEST;
    if (cols == t->cols && rows == t->rows) return;
    int from = was < rows ? was : rows; /* new lines appear below what is there */
    if (was && rows < was && t->now.y >= rows) { /* the bottom stays in sight */
        int n = t->now.y - rows + 1;
        t->base = (t->base + n) % LINES;
        t->old += n;
        t->now.y -= n;
    } else if (rows > was && was) {
        int n = rows - was < t->old ? rows - was : t->old;
        t->base = (t->base - n + LINES) % LINES;
        t->old -= n;
        t->now.y += n;
        from = was + n;
    }
    t->cols = cols;
    t->rows = rows;
    if (t->old > LINES - rows) t->old = LINES - rows;
    for (int y = from; y < rows; y++) blank(t, y, 0, WIDEST);
    t->top = t->scrolled = 0;
    t->bottom = rows - 1;
    go(t, t->now.x, t->now.y);
    if (w->fd >= 0) ioctl(w->fd, TIOCSWINSZ, &(struct winsize){ rows, cols, 0, 0 });
}

static void say(struct window *w, struct terminal *t, const char *text)
{
    while (*text) take(w, t, (unsigned char)*text++);
}

static void input(struct window *w)
{
    struct terminal *t = w->data;
    unsigned char text[4096];
    ssize_t n;
    for (int turns = 0; turns < 8; turns++) {
        n = read(w->fd, text, sizeof text);
        if (n <= 0) break;
        for (int i = 0; i < n; i++) take(w, t, text[i]);
        redraw();
    }
    if (n > 0 || (n < 0 && (errno == EAGAIN || errno == EINTR))) return;
    /* The program is gone, and so is everything it started. */
    int status = 0;
    close(w->fd);
    w->fd = -1;
    for (int i = 0; i < 40 && !waitpid(t->child, &status, WNOHANG); i++) usleep(5000);
    t->child = 0;
    if (!t->wait && !(WIFEXITED(status) && WEXITSTATUS(status) > 0 && WEXITSTATUS(status) != 130)) { window_close(w); return; }
    t->over = 1;
    t->now = (struct state){ .front = PLAIN, .y = t->now.y };
    say(w, t, "\r\n\033[90mPress Enter to close this window.\033[0m");
    redraw();
}

static void key(struct window *w, int code, int ch, int held)
{
    static const struct { int code; const char *text; } special[] = {
        { KEY_INSERT, "\033[2~" }, { KEY_DELETE, "\033[3~" }, { KEY_HOME, "\033[1~" }, { KEY_END, "\033[4~" }, { KEY_PAGEUP, "\033[5~" },
        { KEY_PAGEDOWN, "\033[6~" }, { KEY_F1, "\033[[A" }, { KEY_F2, "\033[[B" }, { KEY_F3, "\033[[C" }, { KEY_F4, "\033[[D" }, { KEY_F5, "\033[[E" },
        { KEY_F6, "\033[17~" }, { KEY_F7, "\033[18~" }, { KEY_F8, "\033[19~" }, { KEY_F9, "\033[20~" }, { KEY_F10, "\033[21~" }, { KEY_F11, "\033[23~" },
        { KEY_F12, "\033[24~" }, { KEY_ENTER, "\r" }, { KEY_KPENTER, "\r" }, { KEY_ESC, "\033" }, { KEY_BACKSPACE, "\177" } };
    struct terminal *t = w->data;
    char text[8];
    const char *send = NULL;
    if (t->over) {
        if (code == KEY_ENTER || code == KEY_KPENTER || code == KEY_ESC) window_close(w);
        return;
    }
    if ((held & SHIFT) && (code == KEY_PAGEUP || code == KEY_PAGEDOWN)) {
        int to = t->scrolled + (code == KEY_PAGEUP ? t->rows / 2 : -t->rows / 2);
        t->scrolled = to < 0 ? 0 : to > t->old ? t->old : to;
        redraw();
        return;
    }
    if (code == KEY_UP || code == KEY_DOWN || code == KEY_LEFT || code == KEY_RIGHT) {
        sprintf(text, "\033%c%c", t->arrows ? 'O' : '[', code == KEY_UP ? 'A' : code == KEY_DOWN ? 'B' : code == KEY_RIGHT ? 'C' : 'D');
        send = text;
    } else if (code == KEY_TAB) send = held & SHIFT ? "\033[Z" : "\t";
    for (unsigned i = 0; i < sizeof special / sizeof *special && !send; i++) if (special[i].code == code) send = special[i].text;
    if (!send && (held & CONTROL) && code == KEY_SPACE) { answer(w, "", 1); return; }
    if (!send && ch) {
        int n = held & ALT ? 1 : 0;
        text[0] = 27;
        to_utf8(ch, text + n);
        send = text;
    }
    if (!send) return;
    if (t->scrolled) { t->scrolled = 0; redraw(); }
    answer(w, send, strlen(send));
}

static void mouse(struct window *w, int what, int x, int y)
{
    struct terminal *t = w->data;
    if (what != WHEEL) return;
    int to = t->scrolled - wheel * 3;
    t->scrolled = to < 0 ? 0 : to > t->old ? t->old : to;
    redraw();
}

static void gone(struct window *w)
{
    struct terminal *t = w->data;
    if (w->fd >= 0) close(w->fd); /* hangs up on what runs there */
    if (t->child) {
        kill(-t->child, SIGHUP);
        for (int i = 0; i < 20 && !waitpid(t->child, NULL, WNOHANG); i++) {
            if (i == 10) kill(-t->child, SIGKILL);
            usleep(10000);
        }
    }
    free(t);
}

void terminal_open(const char *title, const char *command, int wait)
{
    static const struct kind kind = { .draw = draw, .key = key, .mouse = mouse, .input = input, .resize = resize, .gone = gone };
    struct terminal *t = calloc(1, sizeof *t);
    if (!t) return;
    t->wait = wait;
    struct window *w = window_open(&kind, title, I_TERMINAL, 80 * 6 + 4, 25 * 10 + 4, t);
    if (!w) { free(t); return; }
    reset(t);
    w->fd = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC | O_NONBLOCK);
    const char *name = w->fd >= 0 && !grantpt(w->fd) && !unlockpt(w->fd) ? ptsname(w->fd) : NULL;
    if (name) {
        ioctl(w->fd, TIOCSWINSZ, &(struct winsize){ t->rows, t->cols, 0, 0 });
        t->child = fork();
    }
    if (!name || t->child < 0) {
        window_close(w);
        t->child = 0;
        tell(title, "Linux has no room for another terminal.");
        return;
    }
    if (t->child) return;
    setsid();
    int tty = open(name, O_RDWR); /* the first one a new session opens becomes its terminal */
    if (tty < 0) _exit(1);
    ioctl(tty, TIOCSCTTY, 0);
    for (int i = 0; i < 3; i++) dup2(tty, i);
    if (tty > 2) close(tty);
    signal(SIGPIPE, SIG_DFL);
    setenv("TERM", "linux", 1);
    if (command) execl("/bin/sh", "sh", "-c", command, NULL);
    else execl("/bin/sh", "-sh", NULL);
    _exit(127);
}
