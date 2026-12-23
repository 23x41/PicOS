/* The PicOS desktop: what its parts share. See desktop.c.
 *
 * Licensed under GPL-2.0-or-later. */
#ifndef PICOS_DESKTOP_H
#define PICOS_DESKTOP_H

#include <linux/input-event-codes.h>

enum { SW = 640, SH = 480, BAR = 28, TITLE = 22, EDGE = 3 }; /* the screen, taskbar, title bars and window edges */

/* The 16 colours, in the order text programs expect. wallpaper.py has the same list. */
enum { BLACK, RED, GREEN, ORANGE, NAVY, PLUM, TEAL, SNOW, SLATE, CORAL, LIME, MOON, SKY, PINK, ICE, WHITE, CLEAR = -1 };

/* ---- draw.c ---- */

extern unsigned char scene[SW * SH];
extern unsigned char colours[768];

void clip(int x, int y, int w, int h);
void clip_none(void);
void fill(int x, int y, int w, int h, int colour);
void frame(int x, int y, int w, int h, int light, int dark);
void letter(int x, int y, int ch, int front, int back);               /* 8 x 16 */
void small_letter(int x, int y, int ch, int front, int back);         /* 6 x 10 */
void print(int x, int y, const char *utf8, int colour);
void print_within(int x, int y, int w, const char *utf8, int colour); /* cut short with .. */
int width_of(const char *utf8);
void button(int x, int y, int w, int h, const char *label, int down);

int next_letter(const char **utf8);   /* the next letter's Unicode number, or 0 at the end */
int to_utf8(int unicode, char *out);  /* returns the bytes used; adds a 0 */
int to_font(int unicode);             /* its place in the screen's fonts, or -1 */
int from_font(int ch);                /* and back */

enum { I_FOLDER, I_PAGE, I_TERMINAL, I_PAINT, I_PENGUIN, I_GEAR, I_SUMS, I_MUSIC, I_PICTURE, I_GAME, I_TABLE, ICONS };
void icon(int x, int y, int which, int size); /* 16 x 16, times size */

void wallpaper(int which); /* draws it over the whole scene */
extern const char *const wallpapers[];

/* ---- desktop.c: windows ---- */

enum { PRESS, DOUBLE, DRAG, RELEASE, WHEEL };
enum { SHIFT = 1, CONTROL = 2, ALT = 4 };

struct window;
struct kind {
    void (*draw)(struct window *w, int x, int y); /* its inside's top left corner; clipped already */
    void (*key)(struct window *w, int code, int ch, int held); /* ch: the Unicode letter typed, or 0 */
    void (*mouse)(struct window *w, int what, int x, int y); /* inside the window */
    void (*input)(struct window *w);  /* its fd has something to read */
    void (*resize)(struct window *w); /* also called at the start */
    void (*second)(struct window *w); /* once a second */
    int (*close)(struct window *w);   /* 0 to stay open for now */
    void (*gone)(struct window *w);   /* frees what it holds */
    int fixed;                        /* cannot be resized */
    int modal;                        /* nothing else works until it closes */
};
struct window {
    char title[80];
    const struct kind *kind;
    int x, y, w, h;           /* with its edges and title */
    int bx, by, bw, bh;       /* before it filled the screen */
    int filled, hidden, dead, icon, fd, born;
    void *data;
};

struct window *window_open(const struct kind *kind, const char *title, int icon, int inside_w, int inside_h, void *data);
void window_close(struct window *w); /* at once, without asking */
void window_ask_close(struct window *w);
int window_top(const struct window *w); /* is it the one that gets the keys? */
int inside_w(const struct window *w);
int inside_h(const struct window *w);
void redraw(void);
extern int wheel, background;

/* What the Start menu offers, from /usr/share/picos/menu.conf */
struct entry { char page[24], label[48], command[96], kinds[64], folders[128]; int full, wait; };
extern struct entry entries[80];
extern int entry_count;

void run_command(const char *title, const char *command, int full, int wait); /* in a window, or on the whole screen */
void leave_desktop(void);

/* ---- the windows ---- */

void terminal_open(const char *title, const char *command, int wait); /* command NULL: a shell */
void files_open(const char *folder);
void write_open(const char *path); /* NULL: a new page */
int write_may_leave(struct window *w); /* 0 when a page with changes asks what to do first */
void sums_open(void);
void settings_open(void);
void settings_load(void);

/* A question. Buttons are separated by |; the last one is also Esc. With `text` it has a line
 * to type in. `done` gets the number of the button, and the text or NULL. */
void ask(const char *title, const char *question, const char *buttons, const char *text,
         void (*done)(void *data, int button, const char *text), void *data);
void tell(const char *title, const char *message);

#endif
