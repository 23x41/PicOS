/* Plays MIDI files with a small synthesizer. See midi.c. */
#ifndef PICOS_MIDI_H
#define PICOS_MIDI_H

int midi_open(const char *path, int rate);  /* 0 when it is not a MIDI file */
int midi_read(short *out, int frames);      /* stereo; 0 at the end */
void midi_time(int *at, int *length);       /* in seconds */
void midi_seek(int seconds);
const char *midi_title(void);
void midi_close(void);

#endif
