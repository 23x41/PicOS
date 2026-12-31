/* maker: makes small games in Lua. This is the editor, and what surrounds it: the list of
 * games, the guide, and packing a game into one file. game.c plays them.
 *
 * maker [GAME]          a folder in /mnt/gamemaker, or a .picgame file to take apart
 * maker play GAME       plays a folder or a .picgame file
 *
 * A game is a folder with game.lua, sprites.png (from paint) and song.mod (from tracker).
 * A .picgame file is a .tar with those.
 *
 * Licensed under GPL-2.0-or-later. */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <linux/kd.h> /* these two must follow sys/wait.h */
#include <linux/keyboard.h>

#include "../screen/audio.h"
#include "../screen/screen.h"
#include "kit.h"
#include "maker.h"

#define GAMES "/mnt/gamemaker"
#define SHARED "/usr/share/gamemaker"
#define SAID "/tmp/maker-said"
enum { COLS = 80, ROWS = 30, LINES = ROWS - 3, MARGIN = 5, WIDE = COLS - MARGIN, UNDO = 60, LARGEST = 512 << 10, PART = 4 << 20 };
enum { PAPER, INK, FAINT, PANEL, WRONG, NUMBER, STRING, GOOD, OWN, CHOSEN, KEYWORD, PALE, HERE };

static const char *const parts[] = { "game.lua", "sprites.png", "song.mod" };

/* ---- Files ---- */

char *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    char *data = f ? malloc(PART + 1) : NULL;
    struct stat s;
    if (!data || fstat(fileno(f), &s) || !S_ISREG(s.st_mode) || s.st_size > PART) {
        if (f) fclose(f);
        free(data);
        return NULL;
    }
    *size = fread(data, 1, PART, f);
    data[*size] = 0;
    fclose(f);
    char *fit = realloc(data, *size + 1);
    return fit ? fit : data;
}

/* Beside the old one first, so that a full disc never costs it */
static int write_file(const char *path, const char *data, size_t size)
{
    char fresh[PATH_MAX];
    snprintf(fresh, sizeof fresh, "%s.new", path);
    FILE *f = fopen(fresh, "wb");
    if (!f) return 0;
    int ok = fwrite(data, 1, size, f) == size;
    ok &= !fclose(f);
    if (ok && !rename(fresh, path)) return 1;
    remove(fresh);
    return 0;
}

static int pack(const char *folder, const char *file)
{
    char *all = NULL, path[PATH_MAX];
    size_t size, length = 0;
    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof path, "%s/%s", folder, parts[i]);
        char *data = read_file(path, &size);
        if (!data) { if (i) continue; else return 0; }
        size_t room = (size + 511) & ~511;
        char *more = realloc(all, length + 512 + room + 1024);
        if (!more) { free(all); free(data); return 0; }
        all = more;
        char *head = all + length;
        memset(head, 0, 512 + room + 1024); /* two empty blocks end a .tar */
        strcpy(head, parts[i]);
        strcpy(head + 100, "0000644");
        strcpy(head + 108, "0000000");
        strcpy(head + 116, "0000000");
        snprintf(head + 124, 12, "%011o", (unsigned)size);
        strcpy(head + 136, "00000000000");
        memset(head + 148, ' ', 8);
        head[156] = '0';
        memcpy(head + 257, "ustar\00000", 8);
        unsigned sum = 0;
        for (int k = 0; k < 512; k++) sum += (unsigned char)head[k];
        snprintf(head + 148, 7, "%06o", sum);
        memcpy(head + 512, data, size);
        length += 512 + room;
        free(data);
    }
    int ok = write_file(file, all, length + 1024);
    free(all);
    return ok;
}

/* Only the three files a game has, whatever else is in there */
static int unpack(const char *file, const char *folder)
{
    char path[PATH_MAX];
    size_t size;
    int found = 0;
    char *all = read_file(file, &size);
    for (size_t at = 0; all && at + 512 <= size && all[at];) {
        char number[13] = { 0 };
        memcpy(number, all + at + 124, 12);
        unsigned long length = strtoul(number, NULL, 8);
        if (length > size - at - 512) break;
        for (int i = 0; i < 3; i++)
            if (!strncmp(all + at, parts[i], 100)) {
                snprintf(path, sizeof path, "%s/%s", folder, parts[i]);
                if (write_file(path, all + at + 512, length) && !i) found = 1;
            }
        at += 512 + ((length + 511) & ~511ul);
    }
    free(all);
    return found;
}

static int ends(const char *name, const char *ending)
{
    size_t a = strlen(name), b = strlen(ending);
    return a > b && !strcasecmp(name + a - b, ending);
}

static void name_of(const char *path, char *name, size_t room) /* "/x/Fish.picgame" and "/x/Fish/" are "Fish" */
{
    char copy[PATH_MAX];
    snprintf(copy, sizeof copy, "%s", path);
    for (size_t n = strlen(copy); n > 1 && copy[n - 1] == '/';) copy[--n] = 0;
    char *slash = strrchr(copy, '/');
    snprintf(name, room, "%s", slash ? slash + 1 : copy);
    if (ends(name, ".picgame")) name[strlen(name) - 8] = 0;
}

/* ---- The screen ---- */

static unsigned char page[WIDE_WIDTH * WIDE_HEIGHT] __attribute__((aligned(4)));
static unsigned char down[768];
static int keyboard;
static char message[COLS + 1];
static int message_colour;

static void open_screen(void)
{
    static const unsigned char colours[][3] = {
        { 16, 20, 42 }, { 230, 233, 247 }, { 110, 120, 155 }, { 34, 41, 77 }, { 240, 80, 80 }, { 245, 160, 80 }, { 240, 215, 110 },
        { 110, 210, 120 }, { 100, 215, 230 }, { 55, 85, 165 }, { 245, 140, 190 }, { 163, 171, 207 }, { 26, 32, 62 } };
    static unsigned char all[768];
    int mouse;
    memcpy(all, colours, sizeof colours);
    screen_open_wide("maker");
    screen_palette(all);
    screen_files(&keyboard, &mouse);
    memset(down, 0, sizeof down);
}

static void fill(int column, int row, int n, int colour)
{
    for (int y = row * 16; y < row * 16 + 16; y++) memset(page + y * WIDE_WIDTH + column * 8, colour, n * 8);
}

static void letter(int column, int row, int ch, int colour)
{
    const unsigned char *shape = screen_font() + (unsigned char)ch * 32;
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 8; x++)
            if (shape[y] >> (7 - x) & 1) page[(row * 16 + y) * WIDE_WIDTH + column * 8 + x] = colour;
}

static void say(int column, int row, int colour, const char *words)
{
    for (; *words && column < COLS; words++) letter(column++, row, *words, colour);
}

static void show(void) { screen_draw_wide(page, 0, WIDE_HEIGHT); }

__attribute__((format(printf, 2, 3))) static void tell(int colour, const char *form, ...)
{
    va_list more;
    va_start(more, form);
    vsnprintf(message, sizeof message, form, more);
    va_end(more);
    message_colour = colour;
}

static void bars(const char *title, const char *keys)
{
    fill(0, 0, COLS, PANEL);
    say(1, 0, INK, title);
    fill(0, ROWS - 2, COLS, PAPER);
    say(1, ROWS - 2, message_colour, message);
    fill(0, ROWS - 1, COLS, PANEL);
    say(1, ROWS - 1, PALE, keys);
}

/* ---- Keys ---- */

enum { SHIFT = 1, CONTROL = 2 };

static int typed(int code, int held) /* by the console's own key map; plain ASCII only, which is all Lua needs */
{
    static const char pad[] = "789-456+1230.";
    static int caps;
    if (code == KEY_CAPSLOCK) caps = !caps;
    if (code == KEY_KPSLASH) return '/';
    if (code == KEY_KPASTERISK) return '*';
    if (code >= KEY_KP7 && code <= KEY_KPDOT) return pad[code - KEY_KP7];
    struct kbentry e = { (held & SHIFT ? 1 : 0) | (down[KEY_RIGHTALT] ? 2 : 0), code, 0 };
    if (code > 127 || held & CONTROL || down[KEY_LEFTALT] || ioctl(keyboard, KDGKBENT, &e)) return 0;
    int type = KTYP(e.kb_value), ch = KVAL(e.kb_value);
    if (type != KT_LATIN && type != KT_LETTER) return 0;
    if (type == KT_LETTER && caps) ch ^= 32;
    return ch >= 32 && ch < 127 ? ch : 0;
}

/* Waits for a key to go down. */
static int next_key(int *ch, int *held)
{
    for (;;) {
        int pressed, code = screen_key(&pressed);
        if (!code) {
            struct pollfd wait = { keyboard, POLLIN, 0 };
            if (poll(&wait, 1, -1) < 0 && errno != EINTR) exit(1);
            if (wait.revents & (POLLHUP | POLLERR)) exit(1);
            continue;
        }
        if (code < (int)sizeof down) down[code] = pressed;
        if (!pressed || code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT || code == KEY_LEFTCTRL || code == KEY_RIGHTCTRL) continue;
        *held = (down[KEY_LEFTSHIFT] || down[KEY_RIGHTSHIFT] ? SHIFT : 0) | (down[KEY_LEFTCTRL] || down[KEY_RIGHTCTRL] ? CONTROL : 0);
        *ch = typed(code, *held);
        return code == KEY_KPENTER ? KEY_ENTER : code;
    }
}

/* One line, typed at the bottom. 0 when it was left with Esc. */
static int prompt(const char *question, char *answer, int room, int for_name)
{
    int ch, held;
    for (;;) {
        fill(0, ROWS - 2, COLS, CHOSEN);
        say(1, ROWS - 2, INK, question);
        int at = strlen(question) + 2, n = strlen(answer);
        say(at, ROWS - 2, STRING, answer);
        if (at + n < COLS) letter(at + n, ROWS - 2, '_', INK);
        show();
        int code = next_key(&ch, &held);
        message[0] = 0;
        if (code == KEY_ESC) return 0;
        if (code == KEY_ENTER && n) return 1;
        if (code == KEY_BACKSPACE && n) answer[n - 1] = 0;
        if (!ch || n >= room - 1 || (for_name && !isalnum(ch) && !(n && strchr(" -_", ch)))) continue;
        answer[n] = ch;
        answer[n + 1] = 0;
    }
}

/* ---- Other programs ---- */

/* Runs one of arcade's own programs, which gets the screen to itself. */
static void run(const char *const *words)
{
    screen_close();
    pid_t child = fork();
    if (!child) {
        execv("/proc/self/exe", (char *const *)words);
        _exit(127);
    }
    while (child > 0 && waitpid(child, NULL, 0) < 0 && errno == EINTR) { }
    open_screen();
}

/* ---- The text ---- */

static char folder[PATH_MAX], name[NAME_MAX + 1];
static char *code_text, *clip;
static int size, room, at, from, top, left_edge, goal, changed, typing, clip_size;
static struct { char *text; int size, at; } undo[UNDO];
static int undos;

static int line_start(int i) { while (i > 0 && code_text[i - 1] != '\n') i--; return i; }
static int line_end(int i) { while (i < size && code_text[i] != '\n') i++; return i; }

static int line_number(int i)
{
    int n = 0;
    for (const char *c = code_text, *end = code_text + i; (c = memchr(c, '\n', end - c)); c++) n++;
    return n;
}

static int start_of(int line)
{
    int i = 0;
    while (line-- > 0 && i < size) i = line_end(i) + (line_end(i) < size);
    return i;
}

static int width(char c, int column) { return c == '\t' ? 4 - column % 4 : 1; }

static int column_of(int i)
{
    int column = 0;
    for (int k = line_start(i); k < i; k++) column += width(code_text[k], column);
    return column;
}

static int place(int line, int column)
{
    int i = start_of(line), end = line_end(i);
    for (int c = 0; i < end && (c += width(code_text[i], c)) <= column; i++) { }
    return i;
}

static void remember(void)
{
    char *copy = malloc(size + 1);
    if (!copy) return;
    memcpy(copy, code_text, size);
    if (undos == UNDO) {
        free(undo[0].text);
        memmove(undo, undo + 1, --undos * sizeof *undo);
    }
    undo[undos].text = copy;
    undo[undos].size = size;
    undo[undos++].at = at;
}

/* Replaces what is chosen. Letter after letter counts as one change for undo. */
static void put(const char *text, int n, int as_typing)
{
    int a = at < from ? at : from, b = at > from ? at : from;
    if (a == b && !n) return;
    if (size - (b - a) + n > LARGEST) return tell(WRONG, "This is as long as a game can be.");
    if (!as_typing || !typing || a != b) remember();
    typing = as_typing;
    if (size + n + 1 > room) {
        char *more = realloc(code_text, (size + n) * 2 + 1024);
        if (!more) return tell(WRONG, "There is no memory left for that.");
        code_text = more;
        room = (size + n) * 2 + 1024;
    }
    memmove(code_text + a + n, code_text + b, size - b);
    if (n) memcpy(code_text + a, text, n);
    size += n - (b - a);
    at = from = a + n;
    changed = 1;
}

static void take_back(void)
{
    if (!undos) return tell(FAINT, "There is nothing to undo.");
    undos--;
    free(code_text);
    code_text = undo[undos].text;
    size = undo[undos].size;
    room = size + 1;
    at = from = undo[undos].at;
    typing = 0;
    changed = 1;
}

static void copy(void)
{
    int a = at < from ? at : from, n = abs(at - from);
    char *new = n ? malloc(n) : NULL;
    if (!new) return;
    memcpy(new, code_text + a, n);
    free(clip);
    clip = new;
    clip_size = n;
}

/* ---- Lua's looks ---- */

static int is_word(const char *const *list, const char *word, int n)
{
    for (; *list; list++) if (!strncmp(*list, word, n) && !(*list)[n]) return 1;
    return 0;
}

static int is_letter(int c) { return isalnum(c) || c == '_'; }

static int long_bracket(int i, int end) /* the level of "[==[", or -1 */
{
    int n = 1;
    if (i >= end || code_text[i] != '[') return -1;
    while (i + n < end && code_text[i + n] == '=') n++;
    return i + n < end && code_text[i + n] == '[' ? n - 1 : -1;
}

/* Colours one line. *inside carries a long comment or string to the next: its level + 1, negative for comments. */
static void look(int i, int end, int *inside, unsigned char *out)
{
    static const char *const keywords[] = { "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if", "in",
        "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while", NULL };
    static const char *const own[] = { "clear", "dot", "box", "frame", "line", "circle", "sprite", "colour", "color", "write", "small",
        "middle", "big", "print", "key", "pressed", "mouse", "beep", "music", "best", "random", "touching", "stop", "start", "update", "draw",
        "WIDTH", "HEIGHT", NULL };
    while (i < end) {
        int began = i, colour = INK, level;
        if (*inside) {
            int n = abs(*inside) - 1;
            colour = *inside < 0 ? FAINT : STRING;
            for (; i < end; i++)
                if (code_text[i] == ']' && i + n + 1 < end && code_text[i + n + 1] == ']' && (int)strspn(code_text + i + 1, "=") == n) {
                    i += n + 2;
                    *inside = 0;
                    break;
                }
        } else if (code_text[i] == '-' && i + 1 < end && code_text[i + 1] == '-') {
            colour = FAINT;
            if ((level = long_bracket(i + 2, end)) >= 0) { *inside = -level - 1; i += level + 4; }
            else i = end;
        } else if ((level = long_bracket(i, end)) >= 0) {
            colour = STRING;
            *inside = level + 1;
            i += level + 2;
        } else if (code_text[i] == '"' || code_text[i] == '\'') {
            colour = STRING;
            for (i++; i < end && code_text[i] != code_text[began]; i++) if (code_text[i] == '\\' && i + 1 < end) i++;
            if (i < end) i++;
        } else if (isdigit((unsigned char)code_text[i])) {
            colour = NUMBER;
            while (i < end && (is_letter((unsigned char)code_text[i]) || (code_text[i] == '.' && code_text[i + 1] != '.'))) i++;
        } else if (is_letter((unsigned char)code_text[i])) {
            while (i < end && is_letter((unsigned char)code_text[i])) i++;
            if (is_word(keywords, code_text + began, i - began)) colour = KEYWORD;
            else if ((!began || code_text[began - 1] != '.') && is_word(own, code_text + began, i - began)) colour = OWN;
        } else i++;
        memset(out, colour, i - began);
        out += i - began;
    }
}

static void draw(void)
{
    static unsigned char colours[LARGEST];
    char title[COLS + 1], where[24];
    int here = line_number(at), column = column_of(at), inside = 0, a = at < from ? at : from, b = at > from ? at : from;
    if (here < top) top = here;
    if (here >= top + LINES) top = here - LINES + 1;
    if (column < left_edge) left_edge = column > 10 ? column - 10 : 0;
    if (column >= left_edge + WIDE) left_edge = column - WIDE + 10;
    memset(page, PAPER, sizeof page);
    code_text[size] = 0; /* there is always room for it */

    int i = 0;
    for (int line = 0; line < top + LINES; line++) {
        int end = line_end(i), row = line - top + 1;
        look(i, end, &inside, colours);
        if (line >= top) {
            char number[8];
            if (line == here) fill(MARGIN, row, WIDE, HERE);
            snprintf(number, sizeof number, "%4d", (line + 1) % 10000);
            say(0, row, line == here ? PALE : FAINT, number);
            for (int k = i, c = 0; k <= end; k++) {
                int wide = k < end ? width(code_text[k], c) : 1, x = c - left_edge;
                for (int w = 0; w < wide && k >= a && k < b; w++) if (x + w >= 0 && x + w < WIDE) fill(MARGIN + x + w, row, 1, CHOSEN);
                if (k < end && x >= 0 && x < WIDE && code_text[k] != '\t') letter(MARGIN + x, row, code_text[k], colours[k - i]);
                if (k == at && x >= 0 && x < WIDE)
                    for (int y = 0; y < 16; y++) memset(page + (row * 16 + y) * WIDE_WIDTH + (MARGIN + x) * 8, NUMBER, 2);
                c += wide;
            }
        }
        if (end >= size) break;
        i = end + 1;
    }
    snprintf(title, sizeof title, "%.50s%s", name, changed ? " *" : "");
    bars(title, "F1 Guide   F3 Sprites   F4 Song   F5 Play   F7 Pack   Ctrl+S Save   Esc Leave");
    snprintf(where, sizeof where, "%d:%d", here + 1, column + 1);
    say(COLS - 1 - strlen(where), 0, PALE, where);
    show();
}

/* ---- The guide ---- */

static void guide(void)
{
    size_t length;
    char *all = read_file(SHARED "/guide.txt", &length);
    int first = 0, count = 0, ch, held;
    if (!all) return tell(WRONG, "The guide is missing.");
    for (size_t i = 0; i < length; i++) count += all[i] == '\n';
    for (;;) {
        memset(page, PAPER, sizeof page);
        const char *line = all;
        for (int i = 0; line && i < first + ROWS - 2; i++) {
            const char *next = strchr(line, '\n');
            if (i >= first) /* titles start with "# ", and examples with four spaces */
                for (int c = 0; line + c < (next ? next : all + length) && c < COLS - 2; c++)
                    letter(1 + c, 1 + i - first, line[c] == '#' && !c ? ' ' : line[c],
                           line[0] == '#' ? STRING : !strncmp(line, "    ", 4) ? OWN : INK);
            line = next ? next + 1 : NULL;
        }
        message[0] = 0;
        bars("The guide", "Up, Down, Page Up, Page Down move   Esc goes back");
        show();
        int code = next_key(&ch, &held);
        if (code == KEY_ESC || code == KEY_F1 || code == KEY_F10) break;
        if (code == KEY_UP) first--;
        if (code == KEY_DOWN) first++;
        if (code == KEY_PAGEUP) first -= ROWS - 4;
        if (code == KEY_PAGEDOWN || code == KEY_SPACE) first += ROWS - 4;
        if (code == KEY_HOME) first = 0;
        if (first > count - ROWS + 4) first = count - ROWS + 4;
        if (first < 0) first = 0;
    }
    free(all);
}

/* ---- What the keys do ---- */

static int save(void)
{
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/game.lua", folder);
    if (!write_file(path, code_text, size)) {
        tell(WRONG, "It could not be saved: %s", strerror(errno));
        return 0;
    }
    changed = 0;
    typing = 0;
    return 1;
}

static void play(void)
{
    const char *words[] = { "maker", "play", folder, "--to-editor", NULL };
    size_t length;
    int line = 0;
    if (!save()) return;
    remove(SAID);
    run(words);
    char *said = read_file(SAID, &length);
    if (!said) return tell(WRONG, "The game ended by itself.");
    said[strcspn(said, "\n")] = 0;
    if (said[0] == 'E') {
        const char *what = said + 1;
        if (sscanf(what, "game.lua:%d:", &line) == 1 && line > 0) {
            at = from = start_of(line - 1);
            while (at < size && code_text[at] == ' ') from = ++at;
            what = strchr(what + 9, ':') + 1;
            tell(WRONG, "Line %d:%s", line, what);
        } else tell(WRONG, "%s", what);
    } else if (length > 2) tell(GOOD, "Printed: %s", said + 1);
    else message[0] = 0;
    free(said);
}

static void open_with(const char *program, const char *file)
{
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/%s", folder, file);
    const char *words[] = { program, path, NULL };
    if (save()) run(words);
}

static void pack_it(void)
{
    char file[PATH_MAX];
    snprintf(file, sizeof file, GAMES "/%.200s.picgame", name);
    if (!save()) return;
    if (pack(folder, file)) tell(GOOD, "Packed. To send it: Files (above the screen), Cartridge, next to %.24s.picgame", name);
    else tell(WRONG, "It could not be packed. Is there room in /mnt?");
}

static void find(void)
{
    static char wanted[40];
    if (!prompt("Find:", wanted, sizeof wanted, 0)) return;
    code_text[size] = 0;
    const char *found = at < size ? strstr(code_text + at + 1, wanted) : NULL;
    if (!found) found = strstr(code_text, wanted);
    if (!found) return tell(WRONG, "\"%s\" is not in here.", wanted);
    at = found - code_text;
    from = at + strlen(wanted);
}

static int indent_of(int i)
{
    int n = 0;
    for (i = line_start(i); i + n < size && code_text[i + n] == ' '; n++) { }
    return n;
}

static int opens(int i) /* does the line up to i open a block? */
{
    static const char *const words[] = { "then", "do", "else", "repeat", NULL };
    int began = line_start(i), end = i;
    while (end > began && code_text[end - 1] == ' ') end--;
    if (end == began) return 0;
    if (strchr("{(", code_text[end - 1])) return 1;
    int word = end;
    while (word > began && is_letter((unsigned char)code_text[word - 1])) word--;
    if (is_word(words, code_text + word, end - word)) return 1;
    /* "function name(a, b)", unless it ends on the same line */
    for (int k = began; k + 8 < end; k++)
        if (!strncmp(code_text + k, "function", 8) && code_text[end - 1] == ')' && !memchr(code_text + k, ')', end - 1 - k)) return 1;
    return 0;
}

static void new_line(void)
{
    char text[82] = "\n";
    int n = indent_of(at), here = at - line_start(at);
    if (n > here) n = here;
    if (at == from && opens(at)) n += 2;
    if (n > 80) n = 80;
    memset(text + 1, ' ', n);
    put(text, n + 1, 0);
}

static void type(int ch)
{
    static const char *const closing[] = { "end", "else", "until", "}", NULL };
    put(&(char){ ch }, 1, 1);
    /* A word that closes a block goes back to where the block began. */
    int began = line_start(at), n = indent_of(at), first = began + n;
    if (n >= 2 && first < at && at == line_end(at) && is_word(closing, code_text + first, at - first)) {
        int above = began ? line_start(began - 1) : 0;
        while (above && line_end(above) == above) above = line_start(above - 1);
        if (indent_of(above) + (opens(line_end(above)) ? 2 : 0) != n) return; /* it was moved by hand */
        memmove(code_text + began, code_text + began + 2, size - began - 2);
        size -= 2;
        at = from = at - 2;
    }
}

static void move(int to, int held)
{
    at = to < 0 ? 0 : to > size ? size : to;
    if (!(held & SHIFT)) from = at;
    typing = 0;
}

/* 0 when the editor is done */
static int press(int code, int ch, int held)
{
    int line = line_number(at), sideways = 1;
    message[0] = 0;
    if (held & CONTROL) {
        if (code == KEY_S && save()) tell(GOOD, "Saved.");
        if (code == KEY_Z) take_back();
        if (code == KEY_C || code == KEY_X) copy();
        if (code == KEY_X && at != from) put(NULL, 0, 0);
        if (code == KEY_V) put(clip, clip_size, 0);
        if (code == KEY_A) { from = 0; at = size; }
        if (code == KEY_F) find();
        if (code == KEY_HOME) move(0, held);
        if (code == KEY_END) move(size, held);
        goal = column_of(at);
        return 1;
    }
    switch (code) {
    case KEY_ESC: case KEY_F10:
        if (!changed) return 0;
        tell(STRING, "Keep the changes? Y keeps them, N drops them, any other key goes back.");
        draw();
        code = next_key(&ch, &held);
        message[0] = 0;
        return !(code == KEY_N || (code == KEY_Y && save()));
    case KEY_F1: guide(); break;
    case KEY_F2: if (save()) tell(GOOD, "Saved."); break;
    case KEY_F3: open_with("paint", parts[1]); break;
    case KEY_F4: open_with("tracker", parts[2]); break;
    case KEY_F5: play(); break;
    case KEY_F7: pack_it(); break;
    case KEY_LEFT: move(at - 1, held); break;
    case KEY_RIGHT: move(at + 1, held); break;
    case KEY_HOME: { int first = line_start(at) + indent_of(at); move(at == first ? line_start(at) : first, held); break; }
    case KEY_END: move(line_end(at), held); break;
    case KEY_UP: move(line ? place(line - 1, goal) : 0, held); sideways = 0; break;
    case KEY_DOWN: move(line_end(at) < size ? place(line + 1, goal) : size, held); sideways = 0; break;
    case KEY_PAGEUP: move(place(line > LINES ? line - LINES + 1 : 0, goal), held); sideways = 0; break;
    case KEY_PAGEDOWN: move(place(line + LINES - 1, goal), held); sideways = 0; break;
    case KEY_BACKSPACE:
        if (at == from && at) { /* in the space at the front, two at a time */
            int n = at - line_start(at);
            from = at - (n >= 2 && n % 2 == 0 && n <= indent_of(at) ? 2 : 1);
        }
        put(NULL, 0, typing);
        break;
    case KEY_DELETE:
        if (at == from && at < size) from = at + 1;
        put(NULL, 0, 0);
        break;
    case KEY_ENTER: new_line(); break;
    case KEY_TAB: put("  ", 2, 1); break;
    default: if (ch) type(ch);
    }
    if (sideways) goal = column_of(at);
    return 1;
}

static void edit(const char *path)
{
    char file[PATH_MAX];
    size_t length;
    int ch, held, going = 1;
    snprintf(folder, sizeof folder, "%s", path);
    name_of(path, name, sizeof name);
    snprintf(file, sizeof file, "%s/game.lua", folder);
    char *text = read_file(file, &length);
    if (!text || length > LARGEST) {
        free(text);
        return tell(WRONG, "There is no game in %.60s", name);
    }
    free(code_text);
    code_text = text;
    size = length;
    room = size + 1;
    while (undos) free(undo[--undos].text);
    at = from = top = left_edge = goal = changed = typing = 0;
    if (!message[0]) tell(GOOD, "F5 plays the game, and F1 explains how to change it.");
    while (going) {
        draw();
        int code = next_key(&ch, &held);
        going = press(code, ch, held);
    }
    message[0] = 0;
}

/* ---- The list of games ---- */

enum { NEW, MINE, TAKE };
static struct entry { int kind; char label[64], path[300]; } entries[200];
static int entry_count;

static int in_order(const void *a, const void *b)
{
    const struct entry *x = a, *y = b;
    return x->kind != y->kind ? x->kind - y->kind : strcasecmp(x->label, y->label);
}

static void look_in(const char *where, const char *as)
{
    DIR *d = opendir(where);
    struct dirent *e;
    struct stat s;
    char path[600];
    while (d && (e = readdir(d)) && entry_count < 200) {
        struct entry *to = &entries[entry_count];
        int packed = ends(e->d_name, ".picgame");
        if (e->d_name[0] == '.' || strlen(e->d_name) > 200) continue;
        snprintf(path, sizeof path, "%s/%s%s", where, e->d_name, packed ? "" : "/game.lua");
        if (stat(path, &s) || !S_ISREG(s.st_mode)) continue;
        to->kind = packed ? TAKE : MINE;
        snprintf(to->path, sizeof to->path, "%s/%s", where, e->d_name);
        name_of(e->d_name, path, 40);
        snprintf(to->label, sizeof to->label, "%s%s", packed ? as : "", path);
        entry_count++;
    }
    if (d) closedir(d);
}

/* Makes a folder that is not there yet, and fills it from a packed game. */
static int take_apart(const char *file, const char *wanted, char *path, size_t path_room)
{
    mkdir(GAMES, 0755);
    for (int n = 1; n < 1000; n++) {
        snprintf(path, path_room, n > 1 ? GAMES "/%.200s %d" : GAMES "/%.200s", wanted, n);
        if (!mkdir(path, 0755)) {
            if (unpack(file, path)) return 1;
            rmdir(path);
            tell(WRONG, "That file has no game in it.");
            return 0;
        }
        if (errno != EEXIST) break;
    }
    tell(WRONG, "There is no room for it in /mnt: %s", strerror(errno));
    return 0;
}

static void choose(void)
{
    static const char *const headings[] = { "", "Your games", "To take apart" };
    char path[PATH_MAX], wanted[31];
    int chosen = 0, first = 0, ch, held;
    for (;;) {
        entry_count = 1;
        entries[0] = (struct entry){ NEW, "New game", "" };
        look_in(GAMES, "");
        look_in(SHARED, "Example: ");
        qsort(entries, entry_count, sizeof *entries, in_order);
        if (chosen >= entry_count) chosen = entry_count - 1;
        memset(page, PAPER, sizeof page);
        /* Where each one goes, headings and empty lines included; then move so that the chosen one is in sight. */
        int rows[200] = { 0 }, row = 0;
        for (int i = 0; i < entry_count; i++) {
            if (i && entries[i].kind != entries[i - 1].kind) row += 2;
            rows[i] = row++;
        }
        if (rows[chosen] < first + 2) first = rows[chosen] < 2 ? 0 : rows[chosen] - 2;
        if (rows[chosen] > first + LINES - 3) first = rows[chosen] - LINES + 3;
        for (int i = 0; i < entry_count; i++) {
            int y = rows[i] - first + 2;
            if (i && entries[i].kind != entries[i - 1].kind && y > 2 && y <= LINES) say(2, y - 1, FAINT, headings[entries[i].kind]);
            if (y < 2 || y >= LINES) continue;
            if (i == chosen) fill(2, y, 60, CHOSEN);
            say(4, y, INK, entries[i].label);
        }
        bars("Make a game", "Up and Down choose   Enter opens   F5 plays   F1 Guide   Esc leaves");
        show();
        int code = next_key(&ch, &held);
        message[0] = 0;
        struct entry *e = &entries[chosen];
        if (code == KEY_ESC || code == KEY_F10) return;
        if (code == KEY_F1) guide();
        if (code == KEY_UP) chosen = (chosen + entry_count - 1) % entry_count;
        if (code == KEY_DOWN) chosen = (chosen + 1) % entry_count;
        if (code == KEY_F5 && e->kind != NEW) {
            const char *words[] = { "maker", "play", e->path, NULL };
            run(words);
        }
        if (code != KEY_ENTER) continue;
        if (e->kind == NEW) {
            wanted[0] = 0;
            if (!prompt("What is it called?", wanted, sizeof wanted, 1)) continue;
            if (!take_apart(SHARED "/new", wanted, path, sizeof path)) continue;
        } else if (e->kind == TAKE) {
            name_of(e->path, path, 200);
            snprintf(wanted, sizeof wanted, "%s", path);
            if (!take_apart(e->path, wanted, path, sizeof path)) continue;
            tell(GOOD, "This is your own copy: change what you like. F5 plays it.");
        } else snprintf(path, sizeof path, "%s", e->path);
        edit(path);
        chosen = 0;
    }
}

/* ---- */

static int play_file(const char *path, const char *to_editor)
{
    char shown[NAME_MAX + 1], apart[] = "/tmp/maker.XXXXXX", part[60];
    int result = 1;
    name_of(path, shown, sizeof shown);
    if (!ends(path, ".picgame")) {
        kit_open("maker");
        game_play(path, shown, to_editor);
    }
    if (!mkdtemp(apart)) return perror("maker"), 1;
    if (!unpack(path, apart)) fprintf(stderr, "maker: there is no game in %s\n", path);
    else {
        pid_t child = fork();
        if (!child) {
            kit_open("maker");
            game_play(apart, shown, to_editor);
        }
        while (child > 0 && waitpid(child, &result, 0) < 0 && errno == EINTR) { }
    }
    for (int i = 0; i < 3; i++) {
        snprintf(part, sizeof part, "%s/%s", apart, parts[i]);
        remove(part);
    }
    rmdir(apart);
    return result != 0;
}

int maker(int count, char **words)
{
    char path[PATH_MAX], wanted[200];
    if (count > 2 && !strcmp(words[1], "play")) return play_file(words[2], count > 3 ? SAID : NULL);
    if (count > 2 || (count == 2 && words[1][0] == '-')) {
        fprintf(stderr, "Usage: maker [GAME], or maker play GAME\n");
        return 1;
    }
    open_screen();
    if (count == 2) {
        snprintf(path, sizeof path, "%s", words[1]);
        if (ends(path, "/game.lua")) path[strlen(path) - 9] = 0;
        if (ends(path, ".picgame")) {
            name_of(path, wanted, sizeof wanted);
            if (take_apart(words[1], wanted, path, sizeof path)) edit(path);
        } else edit(path);
    }
    choose();
    screen_close();
    return 0;
}
