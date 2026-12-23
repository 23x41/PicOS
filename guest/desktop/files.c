/* The desktop's file window: look around, open, rename, copy and delete.
 *
 * Licensed under GPL-2.0-or-later. */
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "desktop.h"

enum { ROW = 18, HEAD = 54, MOST = 2000 };
struct file { char *name; int folder, runs; long long size; };
struct files {
    char folder[PATH_MAX], about[NAME_MAX + 1]; /* about: the file a question is about, as the list may change meanwhile */
    struct file *list;
    int count, chosen, top, down, pulling;
    struct timespec changed;
};
static char clipboard[PATH_MAX]; /* what Copy took */

static const struct { const char *label; int x, w; } tools[] = {
    { "Up", 6, 40 }, { "New folder", 50, 92 }, { "Rename", 146, 60 }, { "Copy", 210, 48 }, { "Paste", 262, 52 }, { "Delete", 318, 60 }, { "Write here", 382, 92 } };
enum { UP, NEW, RENAME, COPY, PASTE, DELETE, WRITE, TOOLS };

static int shown_rows(struct window *w) { return (inside_h(w) - HEAD - 4) / ROW; }

static int order(const void *a, const void *b)
{
    const struct file *x = a, *y = b;
    if (x->folder != y->folder) return y->folder - x->folder;
    int by_name = strcasecmp(x->name, y->name);
    return by_name ? by_name : strcmp(x->name, y->name);
}

static void join(char *out, const char *folder, const char *name)
{
    size_t n = strlen(folder);
    if (n + strlen(name) + 2 > PATH_MAX) { out[0] = 0; return; } /* too long: opening "" fails cleanly */
    memcpy(out, folder, n);
    if (n && folder[n - 1] != '/') out[n++] = '/';
    strcpy(out + n, name);
}

static void forget(struct files *f)
{
    for (int i = 0; i < f->count; i++) free(f->list[i].name);
    free(f->list);
    f->list = NULL;
    f->count = 0;
}

static void keep_in_sight(struct window *w)
{
    struct files *f = w->data;
    int rows = shown_rows(w);
    if (f->chosen >= f->count) f->chosen = f->count - 1;
    if (f->chosen >= 0 && f->chosen < f->top) f->top = f->chosen;
    if (f->chosen >= f->top + rows) f->top = f->chosen - rows + 1;
    if (f->top > f->count - rows) f->top = f->count - rows;
    if (f->top < 0) f->top = 0;
}

/* Reads the folder again, with the file called `name` chosen */
static void load(struct window *w, const char *name)
{
    struct files *f = w->data;
    struct stat s;
    char path[PATH_MAX], wanted[NAME_MAX + 1] = "";
    if (name) snprintf(wanted, sizeof wanted, "%s", name); /* it may be one of the names freed below */
    DIR *dir = opendir(f->folder);
    forget(f);
    f->chosen = 0;
    if (dir && !fstat(dirfd(dir), &s)) f->changed = s.st_mtim;
    f->list = malloc(MOST * sizeof *f->list);
    for (struct dirent *d; f->list && dir && f->count < MOST && (d = readdir(dir));) {
        if (d->d_name[0] == '.') continue; /* hidden ones are for the terminal */
        join(path, f->folder, d->d_name);
        if (stat(path, &s) && lstat(path, &s)) continue;
        struct file *n = &f->list[f->count];
        *n = (struct file){ strdup(d->d_name), S_ISDIR(s.st_mode), S_ISREG(s.st_mode) && (s.st_mode & 0111), S_ISREG(s.st_mode) ? s.st_size : -1 };
        if (n->name) f->count++;
    }
    if (dir) closedir(dir);
    if (f->list) qsort(f->list, f->count, sizeof *f->list, order);
    for (int i = 0; i < f->count; i++) if (!strcmp(f->list[i].name, wanted)) f->chosen = i;
    snprintf(w->title, sizeof w->title, "%.79s", f->folder);
    keep_in_sight(w);
    redraw();
}

static const struct entry *opener(const char *name)
{
    const char *ending = strrchr(name, '.');
    if (!ending || !ending[1]) return NULL;
    for (int i = 0; i < entry_count; i++) {
        char copy[64], *rest = copy, *kind;
        snprintf(copy, sizeof copy, "%s", entries[i].kinds);
        while ((kind = strsep(&rest, ","))) if (!strcasecmp(kind, ending + 1)) return &entries[i];
    }
    return NULL;
}

static int picture_of(const struct file *f)
{
    static const struct { const char *page; int icon; } looks[] = { { "Games", I_GAME }, { "Music", I_MUSIC }, { "Make", I_PICTURE } };
    if (f->folder) return I_FOLDER;
    const char *ending = strrchr(f->name, '.');
    if (ending && !strcasecmp(ending, ".csv")) return I_TABLE;
    if (ending && !strcasecmp(ending, ".mod")) return I_MUSIC;
    const struct entry *e = opener(f->name);
    for (int i = 0; e && i < 3; i++) if (!strcmp(looks[i].page, e->page)) return looks[i].icon;
    return f->runs ? I_TERMINAL : I_PAGE;
}

/* Puts a name between quotes for the shell; 0 when it does not fit */
static int quote(char *out, size_t room, const char *text)
{
    size_t n = 0;
    for (out[n++] = '\''; *text; text++) {
        if (n + 6 > room) return 0;
        if (*text == '\'') { memcpy(out + n, "'\\''", 4); n += 4; }
        else out[n++] = *text;
    }
    out[n++] = '\'';
    out[n] = 0;
    return 1;
}

static void open_chosen(struct window *w)
{
    struct files *f = w->data;
    char path[PATH_MAX], quoted[PATH_MAX + 100], command[PATH_MAX + 300];
    if (f->chosen < 0 || f->chosen >= f->count) return;
    const struct file *file = &f->list[f->chosen];
    join(path, f->folder, file->name);
    if (file->folder) {
        if (access(path, R_OK | X_OK)) return tell("Files", "That folder cannot be opened.");
        snprintf(f->folder, sizeof f->folder, "%s", path);
        f->top = 0;
        return load(w, NULL);
    }
    if (!quote(quoted, sizeof quoted, path)) return;
    const struct entry *e = opener(file->name);
    if (e) {
        snprintf(command, sizeof command, "%s %s", e->command, quoted);
        return run_command(file->name, command, e->full, e->wait);
    }
    char start[512];
    FILE *in = fopen(path, "rb");
    if (!in) return tell("Files", "That file cannot be opened.");
    size_t n = fread(start, 1, sizeof start, in);
    fclose(in);
    if (file->runs && n > 2 && (!memcmp(start, "#!", 2) || !memcmp(start, "\177ELF", 4))) return run_command(file->name, quoted, 0, 1);
    if (memchr(start, 0, n)) return tell("Files", "PicOS has no program for this kind of file.");
    write_open(path);
}

static void go_up(struct window *w)
{
    struct files *f = w->data;
    char name[NAME_MAX + 1], *slash = strrchr(f->folder, '/');
    if (!slash || !slash[1]) return; /* already at the top */
    snprintf(name, sizeof name, "%s", slash + 1);
    slash[slash == f->folder] = 0;
    load(w, name);
}

/* ---- Changes ---- */

/* Questions block all else, so the window they are about is still there afterwards. */

static int good_name(const char *name) { return name[0] && !strchr(name, '/') && strcmp(name, ".") && strcmp(name, ".."); }

static void failed(const char *what)
{
    char message[200];
    snprintf(message, sizeof message, "%s did not work: %s.", what, strerror(errno));
    tell("Files", message);
}

static void make_folder(void *data, int button, const char *name)
{
    struct window *w = data;
    char path[PATH_MAX];
    if (button) return;
    if (!good_name(name)) return tell("Files", "A name cannot be empty or have a / in it.");
    join(path, ((struct files *)w->data)->folder, name);
    if (mkdir(path, 0755)) return failed("Making the folder");
    load(w, name);
}

static void rename_to(void *data, int button, const char *name)
{
    struct window *w = data;
    struct files *f = w->data;
    char from[PATH_MAX], to[PATH_MAX];
    struct stat s;
    if (button || !strcmp(name, f->about)) return;
    if (!good_name(name)) return tell("Files", "A name cannot be empty or have a / in it.");
    join(from, f->folder, f->about);
    join(to, f->folder, name);
    if (!lstat(to, &s)) return tell("Files", "Something with that name is here already.");
    if (rename(from, to)) return failed("Renaming");
    load(w, name);
}

/* Runs a program with its messages thrown away; 0 when it worked */
static int quietly(const char *const *command)
{
    int status = -1;
    pid_t child = fork();
    if (!child) {
        if (!freopen("/dev/null", "w", stderr)) _exit(1);
        execvp(command[0], (char *const *)command);
        _exit(127);
    }
    if (child > 0) waitpid(child, &status, 0);
    return status;
}

static void delete(void *data, int button, const char *text)
{
    struct window *w = data;
    struct files *f = w->data;
    char path[PATH_MAX];
    if (button) return;
    join(path, f->folder, f->about);
    int bad = quietly((const char *const[]){ "rm", "-rf", "--", path, NULL }), at = f->chosen;
    load(w, NULL);
    f->chosen = at;
    keep_in_sight(w);
    if (bad) tell("Files", "Not everything could be deleted.");
}

static void paste(struct window *w)
{
    struct files *f = w->data;
    char to[PATH_MAX], name[NAME_MAX + 1];
    struct stat s;
    const char *from = strrchr(clipboard, '/');
    size_t inside = strlen(clipboard);
    if (!from) return tell("Files", "Nothing was copied yet.");
    if (lstat(clipboard, &s)) return tell("Files", "What was copied is no longer there.");
    if (S_ISDIR(s.st_mode) && !strncmp(f->folder, clipboard, inside) && (!f->folder[inside] || f->folder[inside] == '/'))
        return tell("Files", "A folder cannot be copied into itself.");
    /* "note.txt", "note 2.txt", "note 3.txt": nothing is ever written over */
    const char *ending = strrchr(from + 1, '.');
    int stem = ending && ending != from + 1 ? ending - from - 1 : (int)strlen(from + 1);
    snprintf(name, sizeof name, "%s", from + 1);
    join(to, f->folder, name);
    for (int i = 2; !lstat(to, &s); i++) {
        snprintf(name, sizeof name, "%.*s %d%s", stem, from + 1, i, from + 1 + stem);
        join(to, f->folder, name);
    }
    int bad = quietly((const char *const[]){ "cp", "-a", "--", clipboard, to, NULL });
    load(w, name);
    if (bad) tell("Files", "Not everything could be copied. Is there room?");
}

static void use(struct window *w, int tool)
{
    struct files *f = w->data;
    const char *name = f->chosen >= 0 && f->chosen < f->count ? f->list[f->chosen].name : NULL;
    char text[PATH_MAX];
    redraw();
    if (name) snprintf(f->about, sizeof f->about, "%s", name);
    if (tool == UP) go_up(w);
    else if (tool == NEW) ask("New folder", "What should it be called?", "Make it|Cancel", "", make_folder, w);
    else if (tool == PASTE) paste(w);
    else if (tool == WRITE) {
        char at[PATH_MAX];
        snprintf(text, sizeof text, "%.200s/page.txt", f->folder);
        snprintf(at, sizeof at, "%s", text);
        for (int i = 2; !access(at, F_OK); i++) snprintf(at, sizeof at, "%.200s/page %d.txt", f->folder, i);
        write_open(at);
    } else if (!name) tell("Files", "Choose a file first.");
    else if (tool == RENAME) ask("Rename", "The new name:", "Rename|Cancel", name, rename_to, w);
    else if (tool == COPY) join(clipboard, f->folder, name);
    else if (tool == DELETE) {
        snprintf(text, sizeof text, "Delete %.100s%s? It cannot be brought back.", name, f->list[f->chosen].folder ? " and all in it" : "");
        ask("Delete", text, "Delete|Cancel", NULL, delete, w);
    }
}

/* ---- The window ---- */

static void draw(struct window *w, int x, int y)
{
    struct files *f = w->data;
    int rows = shown_rows(w), wide = inside_w(w);
    char text[32];
    for (int i = 0; i < TOOLS; i++) button(x + tools[i].x, y + 5, tools[i].w, 22, tools[i].label, f->down == i);
    print(x + 30, y + 33, "Name", SLATE);
    print(x + wide - 60, y + 33, "Size", SLATE);
    fill(x + 4, y + HEAD - 3, wide - 8, inside_h(w) - HEAD - 1, WHITE);
    for (int i = 0; i < rows && f->top + i < f->count; i++) {
        const struct file *file = &f->list[f->top + i];
        int at = y + HEAD + i * ROW, on = f->top + i == f->chosen, colour = on ? WHITE : BLACK;
        if (on) fill(x + 6, at - 1, wide - 12 - (f->count > rows ? 10 : 0), ROW, window_top(w) ? PLUM : SLATE);
        icon(x + 9, at, picture_of(file), 1);
        print_within(x + 30, at, wide - 30 - 100, file->name, colour);
        if (file->size < 0) continue;
        if (file->size < 10000) snprintf(text, sizeof text, "%lld", file->size);
        else if (file->size < 10240000) snprintf(text, sizeof text, "%lld KB", file->size / 1024);
        else snprintf(text, sizeof text, "%lld MB", file->size / 1048576);
        print(x + wide - 24 - width_of(text), at, text, on ? WHITE : SLATE);
    }
    if (!f->count) print(x + 30, y + HEAD + 4, "Nothing here yet", SLATE);
    if (f->count > rows) {
        int high = rows * ROW, size = high * rows / f->count;
        if (size < 12) size = 12;
        fill(x + wide - 14, y + HEAD, 8, high, SNOW);
        fill(x + wide - 14, y + HEAD + (high - size) * f->top / (f->count - rows), 8, size, SLATE);
    }
}

static void key(struct window *w, int code, int ch, int held)
{
    struct files *f = w->data;
    int rows = shown_rows(w);
    redraw();
    if (held & CONTROL) {
        if (code == KEY_C) use(w, COPY);
        if (code == KEY_V) use(w, PASTE);
        if (code == KEY_N) use(w, NEW);
        return;
    }
    switch (code) {
    case KEY_UP: if (f->chosen > 0) f->chosen--; break;
    case KEY_DOWN: if (f->chosen < f->count - 1) f->chosen++; break;
    case KEY_PAGEUP: f->chosen = f->chosen > rows ? f->chosen - rows : 0; break;
    case KEY_PAGEDOWN: f->chosen += rows; break;
    case KEY_HOME: f->chosen = 0; break;
    case KEY_END: f->chosen = f->count - 1; break;
    case KEY_ENTER: case KEY_KPENTER: case KEY_RIGHT: open_chosen(w); return;
    case KEY_BACKSPACE: case KEY_LEFT: go_up(w); return;
    case KEY_DELETE: use(w, DELETE); return;
    case KEY_F2: use(w, RENAME); return;
    case KEY_F5: load(w, f->count ? f->list[f->chosen].name : NULL); return;
    default: /* a letter goes to the next name that starts with it */
        for (int i = 1; ch > 32 && ch < 127 && i <= f->count; i++) {
            int at = (f->chosen + i) % f->count;
            if (!strncasecmp(f->list[at].name, (char[]){ ch, 0 }, 1)) { f->chosen = at; break; }
        }
    }
    keep_in_sight(w);
}

static void mouse(struct window *w, int what, int x, int y)
{
    struct files *f = w->data;
    int rows = shown_rows(w), tool = -1, row = f->top + (y - HEAD) / ROW;
    for (int i = 0; i < TOOLS; i++) if (y >= 5 && y < 27 && x >= tools[i].x && x < tools[i].x + tools[i].w) tool = i;
    if (what == WHEEL) {
        f->top += wheel * 3;
        if (f->top > f->count - rows) f->top = f->count - rows;
        if (f->top < 0) f->top = 0;
        return redraw();
    }
    if (what == PRESS || what == DOUBLE) {
        f->down = tool;
        f->pulling = f->count > rows && y >= HEAD && x >= inside_w(w) - 16;
        if (!f->pulling && y >= HEAD && row < f->count) {
            int again = row == f->chosen;
            f->chosen = row;
            if (what == DOUBLE && again) { redraw(); return open_chosen(w); }
        }
    }
    if (f->pulling && what != RELEASE) {
        f->top = (f->count - rows) * (y - HEAD) / (rows * ROW);
        if (f->top > f->count - rows) f->top = f->count - rows;
        if (f->top < 0) f->top = 0;
    }
    if (what == RELEASE) {
        int was = f->down;
        f->down = -1;
        if (was >= 0 && was == tool) use(w, was);
    }
    redraw();
}

static void second(struct window *w) /* others change files too */
{
    struct files *f = w->data;
    struct stat s;
    if (w->hidden || stat(f->folder, &s) || (s.st_mtim.tv_sec == f->changed.tv_sec && s.st_mtim.tv_nsec == f->changed.tv_nsec)) return;
    int top = f->top;
    load(w, f->count ? f->list[f->chosen].name : NULL);
    f->top = top;
    keep_in_sight(w);
}

static void gone(struct window *w)
{
    forget(w->data);
    free(w->data);
}

void files_open(const char *folder)
{
    static const struct kind kind = { .draw = draw, .key = key, .mouse = mouse, .resize = keep_in_sight, .second = second, .gone = gone };
    struct files *f = calloc(1, sizeof *f);
    if (!f) return;
    snprintf(f->folder, sizeof f->folder, "%s", folder);
    f->down = -1;
    struct window *w = window_open(&kind, folder, I_FOLDER, 480, HEAD + 13 * ROW + 4, f);
    if (w) load(w, NULL);
    else free(f);
}
