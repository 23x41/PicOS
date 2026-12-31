/* The game maker: maker.c is its editor, game.c plays the games.
 *
 * Licensed under GPL-2.0-or-later. */
#ifndef PICOS_MAKER_H
#define PICOS_MAKER_H

#include <stddef.h>

int maker(int count, char **words); /* the whole command */
/* Never returns. With `to_editor`, the name of a file, mistakes go there instead of on the screen. */
void game_play(const char *folder, const char *name, const char *to_editor);
char *read_file(const char *path, size_t *size); /* NULL when it cannot, or is larger than 4 MB; ends in a zero */

/* From paint and view */
enum { PAINT_COLOURS = 40 };
void paint_colour(int index, int which);                       /* sets one of the palette's colours */
unsigned char *picture_load(const char *path, int *w, int *h); /* red, green, blue, alpha; to free, or NULL */

/* From the tracker */
int song_load(const char *path);
void song_play(int on); /* from the start, over and over; or silence */

#endif
