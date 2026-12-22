/* The screen, keyboard and mouse for games on PicOS. See screen.c. */
#ifndef PICOS_SCREEN_H
#define PICOS_SCREEN_H

enum { SCREEN_WIDTH = 320, SCREEN_HEIGHT = 200 };

void screen_open(const char *program);         /* exits with a message if it cannot */
void screen_close(void);                       /* also happens by itself on exit */
void screen_palette(const unsigned char *rgb); /* 256 colours, 3 bytes each */
void screen_draw(const void *pixels);          /* one byte per pixel, 4-byte aligned */

/* The text screen's own letters: 256 of 32 bytes, 8 wide, of which 16 rows are used. */
const unsigned char *screen_font(void);

/* Next key event as a code from linux/input-event-codes.h, or 0 if there is none. */
int screen_key(int *pressed);

/* Next mouse movement; 0 if there is none. Buttons: 1 left, 2 right, 4 middle. */
int screen_mouse(int *right, int *down, int *buttons);

#endif
