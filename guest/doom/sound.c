/* Sound for Doom on PicOS: effects and OPL music, mixed in a thread and written
 * to /dev/dsp (the kernel's OSS interface to the Sound Blaster 16).
 *
 * Also implements the parts of Chocolate Doom's opl.h that its music player
 * uses, on top of DOSBox's OPL emulator.
 *
 * Licensed under GPL-2.0-or-later, like the rest of doomgeneric. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/soundcard.h>
#include <unistd.h>

#include "dbopl.h"
#include "deh_str.h"
#include "i_sound.h"
#include "m_misc.h"
#include "opl.h"
#include "opl_queue.h"
#include "w_wad.h"
#include "z_zone.h"

enum { RATE = 22050, FRAMES = 512, CHANNELS = 16 };

int use_libsamplerate;           /* settings Doom's config file expects */
float libsamplerate_scale = 1;

static int dsp = -1;
static pthread_t mixer;
static volatile int running;

static int audio_open(void);
static void audio_close(void);

/* ---- Effects ---- */

struct effect { const unsigned char *data; unsigned length, rate; };
static struct { const struct effect *fx; unsigned long long at, step; int left, right; } channels[CHANNELS];
static pthread_mutex_t effects_lock = PTHREAD_MUTEX_INITIALIZER;

static void mix_effects(int *mix)
{
    int c, i;
    pthread_mutex_lock(&effects_lock);
    for (c = 0; c < CHANNELS; c++) {
        for (i = 0; i < FRAMES && channels[c].fx; i++) {
            unsigned pos = channels[c].at >> 16;
            if (pos >= channels[c].fx->length) {
                channels[c].fx = NULL;
                break;
            }
            int s = channels[c].fx->data[pos] - 128;
            mix[i * 2] += s * channels[c].left;
            mix[i * 2 + 1] += s * channels[c].right;
            channels[c].at += channels[c].step;
        }
    }
    pthread_mutex_unlock(&effects_lock);
}

static struct effect *load_effect(sfxinfo_t *sfx)
{
    static struct effect silence;
    if (!sfx->driver_data) {
        struct effect *fx = &silence;
        int size = W_LumpLength(sfx->lumpnum);
        const unsigned char *d = W_CacheLumpNum(sfx->lumpnum, PU_STATIC);
        /* Header: format 3, rate, length. The first and last 16 samples are padding. */
        if (size > 8 && d[0] == 3 && d[1] == 0) {
            unsigned length = d[4] | d[5] << 8 | d[6] << 16 | (unsigned)d[7] << 24;
            if (length > 48 && length <= (unsigned)size - 8) {
                fx = malloc(sizeof *fx);
                fx->data = d + 8 + 16;
                fx->length = length - 32;
                fx->rate = d[2] | d[3] << 8;
            }
        }
        sfx->driver_data = fx;
    }
    return sfx->driver_data;
}

static void sfx_params(int c, int vol, int sep)
{
    if (c < 0 || c >= CHANNELS) return;
    pthread_mutex_lock(&effects_lock);
    channels[c].left = (254 - sep) * vol / 127;
    channels[c].right = sep * vol / 127;
    pthread_mutex_unlock(&effects_lock);
}

static int sfx_start(sfxinfo_t *sfx, int c, int vol, int sep)
{
    struct effect *fx = load_effect(sfx);
    if (c < 0 || c >= CHANNELS || !fx->length) return -1;
    pthread_mutex_lock(&effects_lock);
    channels[c].fx = fx;
    channels[c].at = 0;
    channels[c].step = ((unsigned long long)fx->rate << 16) / RATE;
    pthread_mutex_unlock(&effects_lock);
    sfx_params(c, vol, sep);
    return c;
}

static void sfx_stop(int c)
{
    if (c < 0 || c >= CHANNELS) return;
    pthread_mutex_lock(&effects_lock);
    channels[c].fx = NULL;
    pthread_mutex_unlock(&effects_lock);
}

static boolean sfx_playing(int c) { return c >= 0 && c < CHANNELS && channels[c].fx; }

static int sfx_lump(sfxinfo_t *sfx)
{
    char name[9];
    if (sfx->link) sfx = sfx->link;
    M_snprintf(name, sizeof name, "ds%s", DEH_String(sfx->name));
    return W_GetNumForName(name);
}

/* ---- Music: what i_oplmusic.c needs from opl.h ---- */

static Chip chip;
static opl_callback_queue_t *queue;
static uint64_t now, paused_for; /* microseconds */
static int paused;
static pthread_mutex_t music_lock; /* recursive: callbacks schedule callbacks */

static void mix_music(int *mix)
{
    static Bit32s mono[FRAMES];
    static unsigned remainder;
    unsigned done = 0, i, n;

    pthread_mutex_lock(&music_lock);
    while (queue && done < FRAMES) {
        opl_callback_t callback;
        void *data;

        n = FRAMES - done;
        if (!paused && !OPL_Queue_IsEmpty(queue)) {
            uint64_t due = OPL_Queue_Peek(queue) + paused_for;
            uint64_t wait = due > now ? ((due - now) * RATE + OPL_SECOND - 1) / OPL_SECOND : 0;
            if (wait < n) n = wait;
        }
        if (n) {
            Chip__GenerateBlock2(&chip, n, mono);
            for (i = 0; i < n; i++) {
                mix[(done + i) * 2] += mono[i];
                mix[(done + i) * 2 + 1] += mono[i];
            }
            /* Keep the division's remainder, or the tempo drifts. */
            uint64_t t = (uint64_t)n * OPL_SECOND + remainder;
            now += t / RATE;
            remainder = t % RATE;
            if (paused) paused_for += t / RATE;
            done += n;
        }
        while (!paused && !OPL_Queue_IsEmpty(queue) && now >= OPL_Queue_Peek(queue) + paused_for)
            if (OPL_Queue_Pop(queue, &callback, &data)) callback(data);
    }
    pthread_mutex_unlock(&music_lock);
}

int OPL_Init(unsigned int port)
{
    (void)port;
    if (!audio_open()) return 0;
    pthread_mutex_lock(&music_lock);
    DBOPL_InitTables();
    Chip__Chip(&chip);
    Chip__Setup(&chip, RATE);
    queue = OPL_Queue_Create();
    OPL_InitRegisters();
    pthread_mutex_unlock(&music_lock);
    return 1;
}

void OPL_Shutdown(void)
{
    pthread_mutex_lock(&music_lock);
    if (queue) OPL_Queue_Destroy(queue);
    queue = NULL;
    pthread_mutex_unlock(&music_lock);
    audio_close();
}

void OPL_WriteRegister(int reg, int value)
{
    pthread_mutex_lock(&music_lock);
    Chip__WriteReg(&chip, reg, value);
    pthread_mutex_unlock(&music_lock);
}

void OPL_InitRegisters(void)
{
    int r;
    for (r = OPL_REGS_LEVEL; r <= OPL_REGS_LEVEL + OPL_NUM_OPERATORS; r++) OPL_WriteRegister(r, 0x3F);
    for (r = OPL_REGS_ATTACK; r <= OPL_REGS_WAVEFORM + OPL_NUM_OPERATORS; r++) OPL_WriteRegister(r, 0);
    for (r = 1; r < OPL_REGS_LEVEL; r++) OPL_WriteRegister(r, 0);
    OPL_WriteRegister(OPL_REG_WAVEFORM_ENABLE, 0x20);
    OPL_WriteRegister(OPL_REG_FM_MODE, 0x40);
}

void OPL_SetCallback(uint64_t us, opl_callback_t callback, void *data)
{
    pthread_mutex_lock(&music_lock);
    if (queue) OPL_Queue_Push(queue, callback, data, now - paused_for + us);
    pthread_mutex_unlock(&music_lock);
}

void OPL_AdjustCallbacks(float factor)
{
    pthread_mutex_lock(&music_lock);
    if (queue) OPL_Queue_AdjustCallbacks(queue, now - paused_for, factor);
    pthread_mutex_unlock(&music_lock);
}

void OPL_ClearCallbacks(void)
{
    pthread_mutex_lock(&music_lock);
    if (queue) OPL_Queue_Clear(queue);
    pthread_mutex_unlock(&music_lock);
}

void OPL_Lock(void) { pthread_mutex_lock(&music_lock); }
void OPL_Unlock(void) { pthread_mutex_unlock(&music_lock); }
void OPL_SetPaused(int p) { paused = p; }
void OPL_SetSampleRate(unsigned int rate) { (void)rate; }

/* ---- Output ---- */

static void *mixer_main(void *unused)
{
    static int mix[FRAMES * 2];
    static short out[FRAMES * 2];
    int i;
    (void)unused;
    while (running) {
        memset(mix, 0, sizeof mix);
        mix_effects(mix);
        mix_music(mix);
        for (i = 0; i < FRAMES * 2; i++)
            out[i] = mix[i] > 32767 ? 32767 : mix[i] < -32768 ? -32768 : mix[i];
        /* Waits for room. If the browser stops playing for too long, the kernel
         * reports an error: start the card again and go on. */
        if (write(dsp, out, sizeof out) < 0 && errno != EINTR) {
            ioctl(dsp, SNDCTL_DSP_RESET, 0);
            usleep(10000);
        }
    }
    return NULL;
}

/* The kernel starts the Sound Blaster muted. */
static void unmute(void)
{
    int full = 100 | 100 << 8, mixer_dev = open("/dev/mixer", O_RDWR);
    if (mixer_dev < 0) return;
    ioctl(mixer_dev, SOUND_MIXER_WRITE_VOLUME, &full);
    ioctl(mixer_dev, SOUND_MIXER_WRITE_PCM, &full);
    close(mixer_dev);
}

/* Effects and music share this; either can be turned off, so either may open it. */
static int audio_open(void)
{
    int fragments = 4 << 16 | 11; /* 4 buffers of 2 KB: about 0.09 s behind */
    int format = AFMT_S16_LE, stereo = 1, rate = RATE;
    pthread_mutexattr_t recursive;

    if (running) return 1;
    dsp = open("/dev/dsp", O_WRONLY);
    if (dsp < 0) {
        perror("doom: no sound: /dev/dsp");
        return 0;
    }
    ioctl(dsp, SNDCTL_DSP_SETFRAGMENT, &fragments);
    if (ioctl(dsp, SNDCTL_DSP_SETFMT, &format) || format != AFMT_S16_LE
     || ioctl(dsp, SNDCTL_DSP_STEREO, &stereo) || !stereo
     || ioctl(dsp, SNDCTL_DSP_SPEED, &rate)) {
        fprintf(stderr, "doom: no sound: unsupported format\n");
        close(dsp);
        dsp = -1;
        return 0;
    }
    unmute();
    pthread_mutexattr_init(&recursive);
    pthread_mutexattr_settype(&recursive, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&music_lock, &recursive);
    running = 1;
    if (pthread_create(&mixer, NULL, mixer_main, NULL)) {
        running = 0;
        close(dsp);
        dsp = -1;
        return 0;
    }
    return 1;
}

static void audio_close(void)
{
    if (!running) return;
    running = 0;
    pthread_join(mixer, NULL);
    ioctl(dsp, SNDCTL_DSP_RESET, 0);
    close(dsp);
    dsp = -1;
}

static boolean sfx_init(boolean use_prefix) { (void)use_prefix; return audio_open(); }
static void sfx_update(void) { }

static snddevice_t devices[] = { SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER, SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32 };

sound_module_t DG_sound_module = {
    devices, sizeof devices / sizeof *devices,
    sfx_init, audio_close, sfx_lump, sfx_update, sfx_params, sfx_start, sfx_stop, sfx_playing, NULL,
};
