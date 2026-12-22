#include <stdint.h>
void sound_reset(void);
uint8_t audio_read(uint16_t address);
void audio_write(uint16_t address, uint8_t value);
void sound_make(short *out, int frames, int rate); /* stereo */
