/* Sound output for games and music on PicOS. See audio.c. */
#ifndef PICOS_AUDIO_H
#define PICOS_AUDIO_H

/* 16-bit stereo. With `wait`, audio_play waits for room, which sets the pace;
 * without it, sound that does not fit is dropped, so a game never hangs on it. */
int audio_open(int rate, int wait); /* 0 when there is no sound */
void audio_play(const short *samples, int frames);
void audio_close(void);

#endif
