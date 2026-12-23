/* The screen, keyboard and mouse for games on PicOS. See screen.c. */
#ifndef PICOS_SCREEN_H
#define PICOS_SCREEN_H

enum { SCREEN_WIDTH = 320, SCREEN_HEIGHT = 200, WIDE_WIDTH = 640, WIDE_HEIGHT = 480 };

void screen_open(const char *program);         /* exits with a message if it cannot */
void screen_close(void);                       /* also happens by itself on exit */
void screen_palette(const unsigned char *rgb); /* 256 colours, 3 bytes each */
void screen_draw(const void *pixels);          /* one byte per pixel, 4-byte aligned */

/* The same in 640 x 480 with 16 colours, drawing only the rows from top up to bottom.
 * After screen_close, either kind can be opened again. */
void screen_open_wide(const char *program);
void screen_draw_wide(const void *pixels, int top, int bottom);

/* To wait for keys and the mouse with poll; -1 when missing. */
void screen_files(int *keys, int *mouse);

/* The text screen's own letters: 256 of 32 bytes, 8 wide, of which 16 rows are used. */
const unsigned char *screen_font(void);

/* Next key event as a code from linux/input-event-codes.h, or 0 if there is none. */
int screen_key(int *pressed);

/* Next mouse movement; 0 if there is none. Buttons: 1 left, 2 right, 4 middle. */
int screen_mouse(int *right, int *down, int *buttons);

/* How far the wheel turned since last asked, down being positive. Only after screen_open_wide. */
int screen_wheel(void);

#endif
