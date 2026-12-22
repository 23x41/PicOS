/* What PicOS's own small games and tools share: drawing, keys, time, sounds and best scores.
 *
 * Licensed under GPL-2.0-or-later. */
#ifndef PICOS_KIT_H
#define PICOS_KIT_H

#include <linux/input-event-codes.h>

enum { W = 320, H = 200 };
enum { BLACK, WHITE, GREY, DARK, RED, ORANGE, YELLOW, GREEN, CYAN, BLUE, PURPLE, PINK, NAVY, FREE = 16 };

extern unsigned char canvas[W * H];
extern unsigned char rgb[768];  /* the palette; call kit_colours after changing it */
extern unsigned char held[768]; /* keys that are down now */
extern unsigned char hit[768];  /* keys that went down since the last frame */
extern int mouse_right, mouse_buttons, mouse_x, mouse_y;
extern char *kit_file, **kit_files; /* the first name after the command, or NULL; and all of them */
extern void (*kit_mixer)(float *out, int frames); /* adds its own sound, 22050 stereo samples a second */

void kit_open(const char *name);
void kit_colours(void);
void kit_fail(const char *why); /* back to text, with a message */
void kit_colour(int index, int r, int g, int b);
float kit_frame(int fps); /* shows the canvas, waits, reads keys; returns the seconds that passed */
int kit_random(int below);

void box(int x, int y, int w, int h, int colour);
void text(int x, int y, const char *words, int colour); /* 8 x 16 letters with a shadow */
void small(int x, int y, const char *words, int colour); /* 6 x 8 letters, no shadow */
void middle(int y, const char *words, int colour);
void big(int y, const char *words, int colour); /* twice as large, in the middle */

enum { SQUARE, NOISE, SOFT };
void beep(int kind, float pitch, float pitch_after, float seconds, float loudness);

int best_score(const char *game);
int keep_score(const char *game, int score); /* 1 when it is a new best */

void play_blocks(void);
void play_snake(void);
void play_floe(void);
void play_tracker(void);
void play_paint(void);
void play_view(void);

#endif
