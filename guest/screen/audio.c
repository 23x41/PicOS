/* Sound output for games and music on PicOS, through the kernel's /dev/dsp. */
#include <errno.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/soundcard.h>
#include <unistd.h>

#include "audio.h"

static int dsp = -1;

int audio_open(int rate, int wait)
{
    int fragments = 6 << 16 | 11; /* 6 buffers of 2 KB */
    int format = AFMT_S16_LE, stereo = 1, full = 100 | 100 << 8;
    int mixer = open("/dev/mixer", O_RDWR);

    dsp = open("/dev/dsp", O_WRONLY | (wait ? 0 : O_NONBLOCK));
    if (dsp < 0) return 0;
    ioctl(dsp, SNDCTL_DSP_SETFRAGMENT, &fragments);
    if (ioctl(dsp, SNDCTL_DSP_SETFMT, &format) || format != AFMT_S16_LE
     || ioctl(dsp, SNDCTL_DSP_STEREO, &stereo) || !stereo || ioctl(dsp, SNDCTL_DSP_SPEED, &rate)) {
        audio_close();
        return 0;
    }
    if (mixer >= 0) { /* the kernel starts the Sound Blaster muted */
        ioctl(mixer, SOUND_MIXER_WRITE_VOLUME, &full);
        ioctl(mixer, SOUND_MIXER_WRITE_PCM, &full);
        close(mixer);
    }
    return 1;
}

void audio_play(const short *samples, int frames)
{
    const char *at = (const char *)samples;
    int left = frames * 4;

    while (dsp >= 0 && left > 0) {
        int n = write(dsp, at, left);
        if (n > 0) {
            at += n;
            left -= n;
        } else if (n < 0 && errno == EAGAIN) {
            return; /* full: drop the rest */
        } else if (n < 0 && errno != EINTR) {
            ioctl(dsp, SNDCTL_DSP_RESET, 0); /* the card stopped: start it again */
            return;
        }
    }
}

void audio_close(void)
{
    if (dsp >= 0) close(dsp);
    dsp = -1;
}
