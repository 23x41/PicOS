/* The PicOS desktop: windows, a taskbar and a Start menu, with mouse or keys alone.
 * Text programs run in terminal windows; games take the whole screen and then give it back.
 *
 * Everything is drawn from the back to the front into `scene`; the screen code then
 * sends only what changed to the video card.
 *
 * Licensed under GPL-2.0-or-later. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h> /* before linux/keyboard.h, which defines some of its names */
#include <linux/kd.h>
#include <linux/keyboard.h>

#include "../screen/screen.h"
#include "desktop.h"

enum { MOST = 24, ICON_W = 84, ICON_H = 62, ROW = 20, MENU_W = 208, PAGE_W = 296 };

int wheel, background;
struct entry entries[80];
int entry_count;

static struct window *windows[MOST]; /* from the back to the front */
static int count, dirty = 1, leaving, mouse_x = SW / 2, mouse_y = SH / 2, buttons, held;
static char keys_down[768];
static int caps, console = -1;

/* What the mouse button holds on to until it is let go */
static enum { NOTHING, MOVING, SIZING, INSIDE } grip;
static struct window *gripped;
static int grip_x, grip_y;

void redraw(void) { dirty = 1; }

static double seconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* ---- Windows ---- */

static struct window *front(void)
{
    for (int i = count - 1; i >= 0; i--) if (!windows[i]->hidden && !windows[i]->dead) return windows[i];
    return NULL;
}

int window_top(const struct window *w) { return front() == w; }
int inside_w(const struct window *w) { return w->w - 2 * EDGE; }
int inside_h(const struct window *w) { return w->h - TITLE - EDGE; }

static void raise_window(struct window *w)
{
    int i = 0;
    while (i < count && windows[i] != w) i++;
    if (i == count) return;
    memmove(windows + i, windows + i + 1, (count - i - 1) * sizeof *windows);
    windows[count - 1] = w;
    w->hidden = 0;
    dirty = 1;
}

struct window *window_open(const struct kind *kind, const char *title, int icon, int w, int h, void *data)
{
    static int step, born;
    if (count == MOST) return NULL;
    struct window *n = calloc(1, sizeof *n);
    if (!n) return NULL;
    snprintf(n->title, sizeof n->title, "%s", title);
    n->kind = kind;
    n->born = born++;
    n->icon = icon;
    n->fd = -1;
    n->data = data;
    n->w = w + 2 * EDGE;
    n->h = h + TITLE + EDGE;
    int room_x = SW - n->w, room_y = SH - BAR - n->h;
    n->x = kind->modal ? room_x / 2 : (room_x > 100 ? 96 : room_x > 0 ? room_x / 2 : 0) + step * 18;
    n->y = kind->modal ? room_y / 2 : 14 + step * 18;
    if (n->x > room_x) n->x = room_x > 0 ? room_x : 0;
    if (n->y > room_y) n->y = room_y > 0 ? room_y : 0;
    if (!kind->modal) step = (step + 1) % 6;
    windows[count++] = n;
    if (kind->resize) kind->resize(n);
    dirty = 1;
    return n;
}

void window_close(struct window *w)
{
    w->dead = 1; /* it goes at the end of the main loop's turn, when nobody is using it */
    if (gripped == w) grip = NOTHING;
    dirty = 1;
}

void window_ask_close(struct window *w)
{
    if (!w->kind->close || w->kind->close(w)) window_close(w);
}

static void sweep(void)
{
    for (int i = 0; i < count; i++) {
        struct window *w = windows[i];
        if (!w->dead) continue;
        memmove(windows + i, windows + i + 1, (--count - i) * sizeof *windows);
        if (w->kind->gone) w->kind->gone(w);
        free(w);
        i--;
    }
}

static void fill_screen(struct window *w)
{
    if (w->kind->fixed) return;
    w->filled = !w->filled;
    if (w->filled) {
        w->bx = w->x; w->by = w->y; w->bw = w->w; w->bh = w->h;
        w->x = -EDGE; w->y = 0; w->w = SW + 2 * EDGE; w->h = SH - BAR + EDGE;
    } else {
        w->x = w->bx; w->y = w->by; w->w = w->bw; w->h = w->bh;
    }
    if (w->kind->resize) w->kind->resize(w);
    dirty = 1;
}

/* ---- The Start menu ---- */

struct item { char label[48]; int icon, page, entry; void (*run)(void); };
static struct item first[24];
static char pages[12][24];
static int items, page_count, menu_open, chosen, second_chosen = -1; /* -1: the keys are in the first column */

static void open_files(void) { files_open("/mnt"); }
static void open_write(void) { write_open(NULL); }
static void open_terminal(void) { terminal_open("Terminal", NULL, 0); }

void leave_desktop(void)
{
    for (int i = count - 1; i >= 0; i--) {
        struct window *w = windows[i];
        if (!w->dead && !write_may_leave(w)) return; /* it asked something */
    }
    leaving = 1;
}

static void add_item(const char *label, int icon, int page, void (*run)(void))
{
    if (items == sizeof first / sizeof *first) return;
    snprintf(first[items].label, sizeof first[items].label, "%s", label);
    first[items].icon = icon;
    first[items].page = page;
    first[items++].run = run;
}

/* The text menu knows which programs there are: "page, label, command, how, endings, folders", with tabs between. */
static void read_menu(void)
{
    static const struct { const char *page; int icon; } known[] = {
        { "Games", I_GAME }, { "Music", I_MUSIC }, { "Make", I_PAINT }, { "Programs", I_SUMS }, { "Network", I_TERMINAL } };
    char line[512];
    FILE *list = popen("menu --list", "r");
    items = page_count = entry_count = 0;
    add_item("Files", I_FOLDER, -1, open_files);
    add_item("Write", I_PAGE, -1, open_write);
    add_item("Terminal", I_TERMINAL, -1, open_terminal);
    add_item("Calculator", I_SUMS, -1, sums_open);
    add_item("Settings and help", I_GEAR, -1, settings_open);
    while (list && fgets(line, sizeof line, list) && entry_count < (int)(sizeof entries / sizeof *entries)) {
        char *part[6] = { 0 }, *at = line;
        line[strcspn(line, "\n")] = 0;
        for (int i = 0; i < 6 && at; i++) part[i] = strsep(&at, "\t");
        if (!part[5]) continue;
        struct entry *e = &entries[entry_count++];
        snprintf(e->page, sizeof e->page, "%s", part[0]);
        snprintf(e->label, sizeof e->label, "%s", part[1]);
        snprintf(e->command, sizeof e->command, "%s", part[2]);
        e->full = strchr(part[3], 'f') != NULL;
        e->wait = strchr(part[3], 'w') != NULL;
        snprintf(e->kinds, sizeof e->kinds, "%s", part[4]);
        snprintf(e->folders, sizeof e->folders, "%s", part[5]);
        int p = 0;
        while (p < page_count && strcmp(pages[p], e->page)) p++;
        if (p == page_count) {
            if (p == sizeof pages / sizeof *pages) { entry_count--; continue; }
            snprintf(pages[page_count++], sizeof *pages, "%s", e->page);
            int icon = I_TERMINAL;
            for (unsigned i = 0; i < sizeof known / sizeof *known; i++) if (!strcmp(known[i].page, e->page)) icon = known[i].icon;
            add_item(e->page, icon, p, NULL);
        }
    }
    if (list) pclose(list);
    add_item("Back to the text menu", I_PENGUIN, -1, leave_desktop);
}

static int page_entries(int page, int *out)
{
    int n = 0;
    for (int i = 0; i < entry_count && n < 20; i++) if (page >= 0 && !strcmp(entries[i].page, pages[page])) out[n++] = i;
    return n;
}

static void toggle_menu(void)
{
    menu_open = !menu_open;
    chosen = 0;
    second_chosen = -1;
    dirty = 1;
}

static void menu_places(int *y, int *page_y, int *n, int *list)
{
    *y = SH - BAR - items * ROW - 8;
    *n = page_entries(first[chosen].page, list);
    *page_y = *y + chosen * ROW;
    if (*page_y + *n * ROW + 8 > SH - BAR) *page_y = SH - BAR - *n * ROW - 8;
}

static void draw_menu(void)
{
    int y, page_y, n, list[20];
    menu_places(&y, &page_y, &n, list);
    fill(0, y, MENU_W, items * ROW + 8, SNOW);
    frame(0, y, MENU_W, items * ROW + 8, WHITE, SLATE);
    for (int i = 0; i < items; i++) {
        int at = y + 4 + i * ROW, on = i == chosen;
        if (on) fill(3, at, MENU_W - 6, ROW, second_chosen < 0 ? PLUM : SLATE);
        icon(8, at + 2, first[i].icon, 1);
        print(30, at + 2, first[i].label, on ? WHITE : BLACK);
        if (first[i].page >= 0) letter(MENU_W - 16, at + 2, 16, on ? WHITE : SLATE, CLEAR);
    }
    if (!n) return;
    fill(MENU_W, page_y, PAGE_W, n * ROW + 8, SNOW);
    frame(MENU_W, page_y, PAGE_W, n * ROW + 8, WHITE, SLATE);
    for (int i = 0; i < n; i++) {
        int at = page_y + 4 + i * ROW;
        if (i == second_chosen) fill(MENU_W + 3, at, PAGE_W - 6, ROW, PLUM);
        print_within(MENU_W + 12, at + 2, PAGE_W - 16, entries[list[i]].label, i == second_chosen ? WHITE : BLACK);
    }
}

/* Does the folder hold a file with one of these endings (as "gb,mod")? */
static int holds(const char *folder, const char *kinds)
{
    char pattern[400], *at = pattern, copy[64], *rest = copy, *kind;
    snprintf(copy, sizeof copy, "%s", kinds);
    at += sprintf(at, "ls");
    while ((kind = strsep(&rest, ",")) && at - pattern < 200) at += snprintf(at, 150, " %.60s/*.%s", folder, kind);
    sprintf(at, " 2>/dev/null | grep -q .");
    return system(pattern) == 0;
}

static void run_entry(const struct entry *e)
{
    if (!e->kinds[0]) return run_command(e->label, e->command, e->full, e->wait);
    char copy[128], *rest = copy, *folder;
    snprintf(copy, sizeof copy, "%s", e->folders);
    while ((folder = strsep(&rest, ","))) if (holds(folder, e->kinds)) return files_open(folder);
    char message[200];
    snprintf(message, sizeof message, "There is nothing to open yet.\nFiles ending in %s go in /mnt.", e->kinds);
    tell(e->label, message);
}

static void menu_do(void)
{
    int list[20], n = page_entries(first[chosen].page, list), at = second_chosen;
    if (first[chosen].page >= 0 && at < 0) { second_chosen = n ? 0 : -1; dirty = 1; return; }
    menu_open = 0;
    dirty = 1;
    if (at >= 0 && at < n) run_entry(&entries[list[at]]);
    else if (first[chosen].run) first[chosen].run();
}

static void menu_key(int code)
{
    int list[20], n = page_entries(first[chosen].page, list);
    int *at = second_chosen < 0 ? &chosen : &second_chosen, most = second_chosen < 0 ? items : n;
    dirty = 1;
    if (code == KEY_UP) *at = (*at + most - 1) % most;
    else if (code == KEY_DOWN) *at = (*at + 1) % most;
    else if (code == KEY_HOME) *at = 0;
    else if (code == KEY_END) *at = most - 1;
    else if (code == KEY_ENTER || code == KEY_KPENTER || code == KEY_SPACE) menu_do();
    else if (code == KEY_RIGHT && n && second_chosen < 0) second_chosen = 0;
    else if (code == KEY_LEFT) second_chosen = -1;
    else if (code == KEY_ESC) {
        if (second_chosen >= 0) second_chosen = -1;
        else menu_open = 0;
    }
}

/* Points at what is under the mouse; 0 when that is outside the menu. */
static int menu_point(void)
{
    int y, page_y, n, list[20], was = chosen * 100 + second_chosen;
    menu_places(&y, &page_y, &n, list);
    if (mouse_x < MENU_W && mouse_y >= y && mouse_y < SH - BAR) {
        int i = (mouse_y - y - 4) / ROW;
        if (i >= 0 && i < items) { chosen = i; second_chosen = -1; }
    } else if (n && mouse_x >= MENU_W && mouse_x < MENU_W + PAGE_W && mouse_y >= page_y && mouse_y < page_y + n * ROW + 8) {
        int i = (mouse_y - page_y - 4) / ROW;
        if (i >= 0 && i < n) second_chosen = i;
    } else return 0;
    if (was != chosen * 100 + second_chosen) dirty = 1;
    return 1;
}

/* ---- Icons on the desktop ---- */

static const struct { const char *label; int icon; void (*run)(void); const char *command; } shortcuts[] = {
    { "Files", I_FOLDER, open_files, NULL }, { "Write", I_PAGE, open_write, NULL }, { "Terminal", I_TERMINAL, open_terminal, NULL },
    { "Paint", I_PAINT, NULL, "paint" }, { "Floe", I_PENGUIN, NULL, "arcade floe" }, { "Doom", I_GAME, NULL, "doom" },
    { "Settings", I_GEAR, settings_open, NULL } };
enum { SHORTCUTS = sizeof shortcuts / sizeof *shortcuts };
static int picked = -1;

static void open_shortcut(int i)
{
    if (shortcuts[i].run) shortcuts[i].run();
    else run_command(shortcuts[i].label, shortcuts[i].command, 1, 0);
}

/* ---- Drawing ---- */

enum { TASK_W = 96, TASK_X = 84, CLOCK_W = 56 };

static int task_list(struct window **list) /* in the order they were opened, so that they stay where they are */
{
    int n = 0;
    for (int i = 0; i < count; i++) {
        struct window *w = windows[i];
        if (w->dead || w->kind->modal) continue;
        int at = n++;
        while (at && list[at - 1]->born > w->born) { list[at] = list[at - 1]; at--; }
        list[at] = w;
    }
    return n;
}

static int task_width(int n)
{
    int room = (SW - TASK_X - CLOCK_W - 8) / (n ? n : 1);
    return room < TASK_W ? room : TASK_W;
}

static void draw_window(struct window *w)
{
    int top = window_top(w);
    fill(w->x, w->y, w->w, w->h, SNOW);
    frame(w->x, w->y, w->w, w->h, WHITE, BLACK);
    frame(w->x + 1, w->y + 1, w->w - 2, w->h - 2, SNOW, SLATE);
    fill(w->x + 2, w->y + 2, w->w - 4, TITLE - 3, top ? PLUM : SLATE);
    icon(w->x + 5, w->y + 3, w->icon, 1);
    print_within(w->x + 26, w->y + 3, w->w - 26 - 62, w->title, top ? WHITE : SNOW);
    int x = w->x + w->w - 20;
    button(x, w->y + 4, 16, 15, "x", 0);
    if (!w->kind->modal) {
        if (!w->kind->fixed) {
            button(x - 18, w->y + 4, 16, 15, "", 0);
            frame(x - 14, w->y + 7, 8, 8, BLACK, BLACK);
            fill(x - 14, w->y + 8, 8, 1, BLACK);
        }
        button(x - (w->kind->fixed ? 18 : 36), w->y + 4, 16, 15, "", 0);
        fill(x - (w->kind->fixed ? 14 : 32), w->y + 14, 8, 2, BLACK);
    }
    clip(w->x + EDGE, w->y + TITLE, inside_w(w), inside_h(w));
    w->kind->draw(w, w->x + EDGE, w->y + TITLE);
    clip_none();
    if (!w->kind->fixed && !w->filled) /* the corner to pull */
        for (int i = 0; i < 3; i++) for (int j = 0; j <= i * 3; j++) fill(w->x + w->w - 4 - j, w->y + w->h - 4 - (i * 3 - j), 1, 1, SLATE);
}

static void draw_bar(void)
{
    struct window *list[MOST];
    int n = task_list(list), wide = task_width(n);
    char text[16];
    time_t now = time(NULL);
    fill(0, SH - BAR, SW, BAR, SNOW);
    fill(0, SH - BAR, SW, 1, WHITE);
    button(3, SH - BAR + 3, 76, BAR - 6, "", menu_open);
    icon(8, SH - BAR + 6, I_PENGUIN, 1);
    print(28, SH - BAR + 6, "PicOS", BLACK);
    for (int i = 0; i < n; i++) {
        int x = TASK_X + i * wide;
        button(x, SH - BAR + 3, wide - 3, BAR - 6, "", window_top(list[i]));
        if (wide > 60) icon(x + 4, SH - BAR + 6, list[i]->icon, 1);
        print_within(x + (wide > 60 ? 23 : 4), SH - BAR + 6, wide - (wide > 60 ? 28 : 8), list[i]->title, list[i]->hidden ? SLATE : BLACK);
    }
    strftime(text, sizeof text, "%H:%M", localtime(&now));
    print(SW - 48, SH - BAR + 6, text, BLACK);
}

static void draw_all(void)
{
    clip_none();
    wallpaper(background);
    for (int i = 0; i < SHORTCUTS; i++) {
        int y = 8 + i * ICON_H, w = width_of(shortcuts[i].label), x = (ICON_W - w) / 2;
        icon((ICON_W - 32) / 2, y, shortcuts[i].icon, 2);
        if (picked == i) fill(x - 2, y + 35, w + 4, 16, PLUM);
        else for (int j = 0; j < 9; j++) print(x + j % 3 - 1, y + 34 + j / 3, shortcuts[i].label, BLACK); /* readable on snow too */
        print(x, y + 35, shortcuts[i].label, WHITE);
    }
    for (int i = 0; i < count; i++) if (!windows[i]->hidden && !windows[i]->dead) draw_window(windows[i]);
    draw_bar();
    if (menu_open) draw_menu();
}

/* The pointer goes over a copy, so that moving it does not mean drawing everything again. */
static void show(int fresh)
{
    static unsigned char out[SW * SH] __attribute__((aligned(4)));
    static const char *const arrow[17] = {
        "0", "00", "0f0", "0ff0", "0fff0", "0ffff0", "0fffff0", "0ffffff0", "0fffffff0", "0ffffffff0", "0fffff00000", "0ff0ff0", "0f00ff0",
        "00  0ff0", "0   0ff0", "     0ff0", "     000" };
    static int last_y;
    int from = last_y < mouse_y ? last_y : mouse_y, to = (last_y > mouse_y ? last_y : mouse_y) + 17;
    if (fresh) { from = 0; to = SH; }
    if (to > SH) to = SH;
    memcpy(out + from * SW, scene + from * SW, (to - from) * SW);
    for (int row = 0; row < 17 && mouse_y + row < SH; row++)
        for (int col = 0; arrow[row][col] && mouse_x + col < SW; col++)
            if (arrow[row][col] != ' ') out[(mouse_y + row) * SW + mouse_x + col] = arrow[row][col] == '0' ? BLACK : WHITE;
    screen_draw_wide(out, from, to);
    last_y = mouse_y;
}

/* ---- The mouse ---- */

static void tell_window(struct window *w, int what)
{
    if (w->kind->mouse) w->kind->mouse(w, what, mouse_x - w->x - EDGE, mouse_y - w->y - TITLE);
}

static void mouse_pressed(int twice)
{
    struct window *top = front();
    if (menu_open) {
        if (menu_point()) { menu_do(); return; }
        menu_open = 0;
        dirty = 1;
        if (mouse_y >= SH - BAR && mouse_x < TASK_X) return;
    }
    if (top && top->kind->modal && (mouse_x < top->x || mouse_y < top->y || mouse_x >= top->x + top->w || mouse_y >= top->y + top->h)) return;
    if (mouse_y >= SH - BAR) {
        struct window *list[MOST];
        int n = task_list(list), i = (mouse_x - TASK_X) / task_width(n);
        if (mouse_x < TASK_X) toggle_menu();
        else if (i < n) {
            if (window_top(list[i])) { list[i]->hidden = 1; dirty = 1; }
            else raise_window(list[i]);
        }
        return;
    }
    for (int i = count - 1; i >= 0; i--) {
        struct window *w = windows[i];
        if (w->hidden || w->dead || mouse_x < w->x || mouse_y < w->y || mouse_x >= w->x + w->w || mouse_y >= w->y + w->h) continue;
        raise_window(w);
        gripped = w;
        grip_x = mouse_x - w->x;
        grip_y = mouse_y - w->y;
        int from_right = w->w - grip_x;
        if (grip_y < TITLE) {
            int button = from_right <= 21 ? 0 : from_right <= 39 ? 1 : from_right <= 57 ? 2 : 3;
            if (w->kind->fixed && button) button = button == 1 ? 2 : 3;
            if (w->kind->modal && button) button = 3;
            if (button == 0) window_ask_close(w);
            else if (button == 1) fill_screen(w);
            else if (button == 2) w->hidden = 1;
            else if (twice) fill_screen(w);
            else if (!w->filled) grip = MOVING;
        } else if (!w->kind->fixed && !w->filled && from_right < 12 && w->h - grip_y < 12) {
            grip = SIZING;
            grip_x = w->w - grip_x;
            grip_y = w->h - grip_y;
        } else if (grip_x >= EDGE && from_right > EDGE && w->h - grip_y > EDGE) {
            grip = INSIDE;
            tell_window(w, twice ? DOUBLE : PRESS);
        }
        return;
    }
    picked = mouse_x < ICON_W && (mouse_y - 8) / ICON_H < SHORTCUTS && mouse_y >= 8 ? (mouse_y - 8) / ICON_H : -1;
    dirty = 1;
    if (twice && picked >= 0) open_shortcut(picked);
}

static void mouse_moved(void)
{
    struct window *w = gripped;
    if (menu_open) menu_point();
    if (grip == MOVING) {
        w->x = mouse_x - grip_x;
        w->y = mouse_y - grip_y < 0 ? 0 : mouse_y - grip_y;
        if (w->y > SH - BAR - TITLE) w->y = SH - BAR - TITLE;
        dirty = 1;
    } else if (grip == SIZING) {
        int wide = mouse_x - w->x + grip_x, high = mouse_y - w->y + grip_y;
        w->w = wide < 220 ? 220 : wide > SW ? SW : wide;
        w->h = high < 110 ? 110 : high > SH - BAR ? SH - BAR : high;
        if (w->kind->resize) w->kind->resize(w);
        dirty = 1;
    } else if (grip == INSIDE) tell_window(w, DRAG);
}

static void read_mouse(void)
{
    static double last;
    static int last_x, last_y;
    int right, down, now;
    while (screen_mouse(&right, &down, &now)) {
        if (right || down) {
            mouse_x = mouse_x + right < 0 ? 0 : mouse_x + right >= SW ? SW - 1 : mouse_x + right;
            mouse_y = mouse_y + down < 0 ? 0 : mouse_y + down >= SH ? SH - 1 : mouse_y + down;
            mouse_moved();
        }
        if ((now & 1) && !(buttons & 1)) {
            double t = seconds();
            int twice = t - last < 0.45 && abs(mouse_x - last_x) < 5 && abs(mouse_y - last_y) < 5;
            last = twice ? 0 : t;
            last_x = mouse_x;
            last_y = mouse_y;
            grip = NOTHING;
            buttons = now;
            mouse_pressed(twice);
        } else if (!(now & 1) && (buttons & 1)) {
            if (grip == INSIDE) tell_window(gripped, RELEASE);
            grip = NOTHING;
        }
        buttons = now;
    }
    if ((wheel = screen_wheel()))
        for (int i = count - 1; i >= 0; i--) {
            struct window *w = windows[i];
            if (w->hidden || w->dead || mouse_x < w->x || mouse_y < w->y || mouse_x >= w->x + w->w || mouse_y >= w->y + w->h) continue;
            tell_window(w, WHEEL);
            break;
        }
}

/* ---- The keyboard ---- */

/* The letter a key types, by the console's own key map, as a Unicode number */
static int typed(int code)
{
    static const char pad[] = "789-456+1230.";
    if (code == KEY_KPSLASH) return '/';
    if (code == KEY_KPASTERISK) return '*';
    if (code >= KEY_KP7 && code <= KEY_KPDOT) return pad[code - KEY_KP7];
    int shift = keys_down[KEY_LEFTSHIFT] || keys_down[KEY_RIGHTSHIFT], altgr = keys_down[KEY_RIGHTALT];
    struct kbentry e = { shift | altgr << 1 | (held & CONTROL ? 4 : 0), code, 0 };
    if (code > 127 || ioctl(console, KDGKBENT, &e)) return 0;
    int type = KTYP(e.kb_value), value = KVAL(e.kb_value);
    if (type == KT_LETTER && caps) {
        e.kb_table ^= 1;
        ioctl(console, KDGKBENT, &e);
        value = KVAL(e.kb_value);
    }
    return type == KT_LATIN || type == KT_LETTER ? value : 0;
}

static void switch_window(void) /* brings the one at the very back to the front */
{
    for (int i = 0; i < count; i++) if (!windows[i]->dead && !windows[i]->kind->modal) return raise_window(windows[i]);
}

static void read_keys(void)
{
    static int alone; /* the Windows key went down, and nothing else since */
    int code, down;
    while (!leaving && (code = screen_key(&down))) {
        if (code >= (int)sizeof keys_down) continue;
        keys_down[code] = down;
        held = (keys_down[KEY_LEFTSHIFT] || keys_down[KEY_RIGHTSHIFT] ? SHIFT : 0) | (keys_down[KEY_LEFTCTRL] || keys_down[KEY_RIGHTCTRL] ? CONTROL : 0)
             | (keys_down[KEY_LEFTALT] ? ALT : 0);
        struct window *top = front();
        int modal = top && top->kind->modal;
        if (code == KEY_LEFTMETA || code == KEY_RIGHTMETA) {
            if (down) alone = 1;
            else if (alone && !modal) toggle_menu();
            continue;
        }
        alone = 0;
        if (!down) continue;
        if (code == KEY_CAPSLOCK) caps = !caps;
        if (code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT || code == KEY_LEFTCTRL || code == KEY_RIGHTCTRL || code == KEY_LEFTALT
            || code == KEY_RIGHTALT || code == KEY_CAPSLOCK) continue;
        if (!modal) {
            if ((held == ALT && code == KEY_F1) || (held == CONTROL && code == KEY_ESC)) { toggle_menu(); continue; }
            if (held == ALT && (code == KEY_TAB || code == KEY_GRAVE)) { switch_window(); continue; }
            if (held == ALT && code == KEY_F10) { if (top) fill_screen(top); continue; }
            if (held == ALT && (code == KEY_F4 || code == KEY_Q)) { if (top) window_ask_close(top); continue; }
        }
        if (menu_open) menu_key(code);
        else if (top && top->kind->key) top->kind->key(top, code, typed(code), held);
        else if (code == KEY_ENTER && picked >= 0) open_shortcut(picked);
        else if (code == KEY_UP || code == KEY_DOWN) {
            picked = picked < 0 ? 0 : (picked + (code == KEY_UP ? SHORTCUTS - 1 : 1)) % SHORTCUTS;
            dirty = 1;
        }
        sweep(); /* so that the next key does not go to a window that just closed */
    }
}

/* ---- Programs ---- */

static void open_screen(void)
{
    screen_open_wide("desktop");
    screen_palette(colours);
    memset(keys_down, 0, sizeof keys_down);
    held = buttons = 0;
    grip = NOTHING;
    dirty = 1;
}

void run_command(const char *title, const char *command, int full, int wait)
{
    if (!full) return terminal_open(title, command, wait);
    screen_close();
    printf("\033[0m\033[2J\033[H");
    fflush(stdout);
    unsetenv("PICOS_DESKTOP"); /* here it does have the whole screen */
    int result = system(command);
    if (result || wait) {
        printf("\nPress Enter to go back to the desktop.");
        fflush(stdout);
        int c;
        while ((c = getchar()) != '\n' && c != EOF) { }
        clearerr(stdin);
    }
    printf("\033[2J\033[H");
    fflush(stdout);
    setenv("PICOS_DESKTOP", "1", 1);
    open_screen();
}

int main(void)
{
    struct pollfd wait[MOST + 2];
    double shown = 0, ticked = 0;
    int old_x = -1, old_y = -1;

    if ((console = open("/dev/tty", O_RDWR | O_CLOEXEC)) < 0) {
        fprintf(stderr, "desktop: there is no screen here\n");
        return 1;
    }
    signal(SIGPIPE, SIG_IGN);
    read_menu();
    settings_load();
    open_screen();
    setenv("PICOS_DESKTOP", "1", 1);
    while (!leaving) {
        double now = seconds();
        int moved = mouse_x != old_x || mouse_y != old_y;
        if ((dirty || moved) && now - shown >= 0.02) {
            int fresh = dirty;
            dirty = 0;
            if (fresh) draw_all();
            show(fresh);
            old_x = mouse_x;
            old_y = mouse_y;
            shown = seconds();
            moved = 0;
        }
        if (now - ticked >= 1) {
            static int minute = -1;
            ticked = now;
            if (minute != time(NULL) / 60) { minute = time(NULL) / 60; dirty = 1; }
            for (int i = 0; i < count; i++) if (!windows[i]->dead && windows[i]->kind->second) windows[i]->kind->second(windows[i]);
        }
        struct window *asked[MOST];
        int files = 2, n = count;
        screen_files(&wait[0].fd, &wait[1].fd);
        for (int i = 0; i < n; i++) {
            wait[files].fd = windows[i]->fd;
            asked[files++ - 2] = windows[i];
        }
        for (int i = 0; i < files; i++) { wait[i].events = POLLIN; wait[i].revents = 0; }
        poll(wait, files, dirty || moved ? 10 : 1000 - (int)((seconds() - ticked) * 1000) > 0 ? 1000 - (int)((seconds() - ticked) * 1000) : 1);
        for (int i = 2; i < files; i++)
            if (wait[i].revents && wait[i].fd >= 0 && !asked[i - 2]->dead) asked[i - 2]->kind->input(asked[i - 2]);
        sweep();
        read_mouse();
        sweep();
        read_keys();
        sweep();
    }
    for (int i = 0; i < count; i++) windows[i]->dead = 1;
    sweep();
    screen_close();
    return 0;
}
