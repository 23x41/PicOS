/* Plays MIDI files. They hold only notes, so the instruments are made here: two
 * waves, one bending the other (FM), with settings for each of General MIDI's 16
 * families of instruments, and noise for drums.
 *
 * Licensed under GPL-2.0-or-later. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "midi.h"

enum { VOICES = 40, TABLE = 1024 };

struct event { unsigned tick, order; unsigned char status, a, b; unsigned tempo; };
static struct event *events;
static int count, room, next_event, rate, ticks_per_beat, seconds_long;
static double *when; /* seconds, for each event */
static double now;
static char title[80];
static float sine[TABLE];

/* How each family sounds: the second wave's pitch against the first, how strongly it
 * bends, how fast that and the loudness fade (per second), attack, what is left while held, level */
static const struct tone { float ratio, bend, bend_fade, fade, attack, hold, level; } tones[16] = {
    { 1, 1.6f, 2.5f, 1.3f, 0.003f, 0, 1 },        /* pianos */
    { 3.5f, 2, 4, 2, 0.002f, 0, 0.8f },           /* bells, vibraphones */
    { 1, 1, 0, 0, 0.01f, 1, 0.55f },              /* organs */
    { 1, 1.8f, 3, 1.6f, 0.003f, 0, 1 },           /* guitars */
    { 1, 1.4f, 4, 1.1f, 0.004f, 0.2f, 1.4f },     /* basses */
    { 1, 1.1f, 0, 0, 0.09f, 1, 0.55f },           /* strings */
    { 1, 0.9f, 0, 0, 0.12f, 1, 0.5f },            /* choirs, ensembles */
    { 1, 2, 1, 0, 0.03f, 1, 0.6f },               /* brass */
    { 2, 1.3f, 0, 0, 0.03f, 1, 0.55f },           /* reeds */
    { 1, 0.25f, 0, 0, 0.05f, 1, 0.75f },          /* flutes */
    { 1, 2.4f, 0, 0, 0.005f, 1, 0.45f },          /* synth leads */
    { 0.5f, 1.2f, 0, 0, 0.25f, 1, 0.45f },        /* synth pads */
    { 2.7f, 1.5f, 0.6f, 0.3f, 0.1f, 0.6f, 0.45f }, /* effects */
    { 3, 1.6f, 6, 2.2f, 0.002f, 0, 0.9f },        /* sitar, banjo */
    { 1.4f, 2, 8, 4, 0.002f, 0, 0.9f },           /* struck things */
    { 7.1f, 4, 0, 0.8f, 0.05f, 0.3f, 0.25f } };   /* noises */

static struct voice {
    int on, held, channel, note, drum, age;
    float at, at2, step, bend, loud, attack, level;
    const struct tone *tone;
} voices[VOICES];
static struct { int program, volume, expression, pan, wheel, pedal; } channels[16];
static int age;
static unsigned noise = 1;

/* ---- The file ---- */

static int add(unsigned tick, int status, int a, int b, unsigned tempo)
{
    if (count == room) {
        struct event *more = room < 4000000 ? realloc(events, (room = room ? room * 2 : 4096) * sizeof *events) : NULL;
        if (!more) return 0;
        events = more;
    }
    events[count] = (struct event){ tick, count, status, a, b, tempo };
    count++;
    return 1;
}

static int in_order(const void *a, const void *b)
{
    const struct event *x = a, *y = b;
    if (x->tick != y->tick) return x->tick < y->tick ? -1 : 1;
    return x->order < y->order ? -1 : 1;
}

static unsigned number(const unsigned char **p, const unsigned char *end) /* 7 bits a byte */
{
    unsigned v = 0;
    for (int i = 0; i < 4 && *p < end; i++) {
        unsigned char c = *(*p)++;
        v = v << 7 | (c & 127);
        if (!(c & 128)) break;
    }
    return v;
}

static void read_track(const unsigned char *p, const unsigned char *end)
{
    unsigned tick = 0;
    int status = 0;
    while (p < end) {
        tick += number(&p, end);
        if (p >= end) return;
        if (*p & 0x80) status = *p++;
        if (status == 0xFF) {
            if (end - p < 2) return;
            int kind = *p++;
            unsigned size = number(&p, end);
            if (size > (unsigned)(end - p) || kind == 0x2F) return;
            if (kind == 0x51 && size == 3 && !add(tick, 0xFF, 0, 0, p[0] << 16 | p[1] << 8 | p[2])) return;
            if (kind == 3 && !title[0]) for (unsigned i = 0, n = 0; i < size && n + 1 < sizeof title; i++) if (p[i] >= ' ' && p[i] < 127) title[n++] = p[i], title[n] = 0;
            p += size;
            status = 0;
        } else if (status == 0xF0 || status == 0xF7) {
            unsigned size = number(&p, end);
            if (size > (unsigned)(end - p)) return;
            p += size;
            status = 0;
        } else if (status >= 0x80 && status < 0xF0) {
            int two = (status & 0xE0) != 0xC0;
            if (end - p < 1 + two) return;
            if (!add(tick, status, p[0] & 127, two ? p[1] & 127 : 0, 0)) return;
            p += 1 + two;
        } else return;
    }
}

static void all_quiet(void)
{
    memset(voices, 0, sizeof voices);
    for (int c = 0; c < 16; c++) {
        channels[c].program = channels[c].pedal = channels[c].wheel = 0;
        channels[c].volume = 100;
        channels[c].expression = 127;
        channels[c].pan = 64;
    }
}

int midi_open(const char *path, int wanted_rate)
{
    FILE *f = fopen(path, "rb");
    unsigned char *data = malloc(8 << 20);
    size_t size = f && data ? fread(data, 1, 8 << 20, f) : 0;
    if (f) fclose(f);

    midi_close();
    title[0] = 0;
    rate = wanted_rate;
    if (size > 14 && !memcmp(data, "MThd", 4) && !(data[12] & 0x80)) {
        ticks_per_beat = data[12] << 8 | data[13];
        for (size_t at = 14; ticks_per_beat && at + 8 <= size;) {
            const unsigned char *p = data + at;
            unsigned length = (unsigned)p[4] << 24 | p[5] << 16 | p[6] << 8 | p[7];
            if (length > size - at - 8) length = size - at - 8;
            if (!memcmp(p, "MTrk", 4)) read_track(p + 8, p + 8 + length);
            at += 8 + length;
        }
    }
    free(data);
    if (!count || !(when = malloc(count * sizeof *when))) return 0;

    qsort(events, count, sizeof *events, in_order);
    double t = 0, beat = 0.5;
    unsigned tick = 0;
    for (int i = 0; i < count; i++) {
        t += (events[i].tick - tick) * beat / ticks_per_beat;
        tick = events[i].tick;
        when[i] = t;
        if (events[i].status == 0xFF) beat = events[i].tempo / 1e6;
    }
    seconds_long = t + 1;
    for (int i = 0; i < TABLE; i++) sine[i] = sinf(6.2831853f * i / TABLE);
    all_quiet();
    now = 0;
    next_event = 0;
    return 1;
}

void midi_close(void)
{
    free(events);
    free(when);
    events = NULL;
    when = NULL;
    count = room = 0;
}

const char *midi_title(void) { return title; }
void midi_time(int *at, int *length) { *at = now; *length = seconds_long; }

/* ---- Notes ---- */

static float pitch(int note, int wheel) { return 440 * powf(2, (note - 69 + wheel / 4096.f) / 12); }

static void note_on(int c, int note, int force)
{
    struct voice *v = &voices[0];
    for (int i = 0; i < VOICES; i++) { /* a free one, or the one that matters least */
        if (!voices[i].on) { v = &voices[i]; break; }
        if (voices[i].held < v->held || (voices[i].held == v->held && voices[i].age < v->age)) v = &voices[i];
    }
    float loud = force / 127.f;
    *v = (struct voice){ .on = 1, .held = 1, .channel = c, .note = note, .age = ++age, .drum = c == 9, .loud = 1 };
    if (c == 9) {
        v->level = loud * loud * 0.9f;
        v->step = (note <= 36 ? 55 : note >= 41 && note <= 50 ? 60 + (note - 41) * 14 : note == 38 || note == 40 ? 185 : 400) * (float)TABLE / rate;
    } else {
        v->tone = &tones[channels[c].program / 8];
        v->level = loud * loud * v->tone->level * 0.45f;
        v->bend = v->tone->bend * (0.5f + loud * 0.5f) * TABLE / 6.2831853f;
        v->step = pitch(note, channels[c].wheel) * TABLE / rate;
    }
}

static void release(int c, int note)
{
    for (int i = 0; i < VOICES; i++)
        if (voices[i].on && voices[i].channel == c && voices[i].held == 1 && (note < 0 || voices[i].note == note)) voices[i].held = note >= 0 && channels[c].pedal ? 2 : 0;
}

static void run(const struct event *e, int silent)
{
    int c = e->status & 15;
    switch (e->status & 0xF0) {
    case 0x90:
        if (e->b) { if (!silent) note_on(c, e->a, e->b); break; }
        /* fall through: no force means off */
    case 0x80: release(c, e->a); break;
    case 0xB0:
        if (e->a == 7) channels[c].volume = e->b;
        if (e->a == 10) channels[c].pan = e->b;
        if (e->a == 11) channels[c].expression = e->b;
        if (e->a == 64) {
            channels[c].pedal = e->b >= 64;
            if (!channels[c].pedal) for (int i = 0; i < VOICES; i++) if (voices[i].channel == c && voices[i].held == 2) voices[i].held = 0;
        }
        if (e->a == 120 || e->a == 123) release(c, -1);
        break;
    case 0xC0: channels[c].program = e->a; break;
    case 0xE0:
        channels[c].wheel = (e->b << 7 | e->a) - 8192;
        for (int i = 0; i < VOICES; i++)
            if (voices[i].on && voices[i].channel == c && !voices[i].drum) voices[i].step = pitch(voices[i].note, channels[c].wheel) * TABLE / rate;
        break;
    }
}

static void play_voice(struct voice *v, float *out, int frames)
{
    float loud = v->level * channels[v->channel].volume * channels[v->channel].expression / 16129.f, pan = channels[v->channel].pan / 127.f;
    float left = loud * (1.2f - pan) , right = loud * (0.2f + pan);
    if (v->drum) {
        int n = v->note, snare = n == 38 || n == 40 || n == 39 || n == 37, tonal = n <= 36 || (n >= 41 && n <= 50 && n != 42 && n != 44 && n != 46 && n != 49), cymbal = n == 49 || n == 51 || n == 57 || n == 59 || n == 55 || n == 52;
        float fade = exp2f(-(tonal ? 14 : snare ? 20 : cymbal ? 4 : n == 46 ? 9 : 45) / (float)rate), last = 0;
        for (int i = 0; i < frames; i++) {
            noise = noise * 1103515245 + 12345;
            float hiss = (noise >> 16 & 0xFFFF) / 32768.f - 1, high = hiss - last, s;
            last = hiss;
            v->at += v->step;
            if (tonal) v->step *= 1 - 3.f / rate;
            if (v->at >= TABLE) v->at -= TABLE;
            s = tonal ? sine[(int)v->at] : snare ? sine[(int)v->at] * 0.4f + hiss * 0.6f : high * 0.3f;
            out[i * 2] += s * v->loud * left;
            out[i * 2 + 1] += s * v->loud * right;
            v->loud *= fade;
        }
    } else {
        const struct tone *t = v->tone;
        float fade = exp2f(-(v->held ? v->loud > t->hold ? t->fade * 1.5f : 0 : 9 + t->fade) / rate), bend_fade = exp2f(-t->bend_fade * 1.5f / rate), up = 1 / (t->attack * rate);
        for (int i = 0; i < frames; i++) {
            if (v->attack < 1) v->attack += up;
            v->at2 += v->step * t->ratio;
            if (v->at2 >= TABLE) v->at2 -= (int)(v->at2 / TABLE) * TABLE;
            v->at += v->step;
            if (v->at >= TABLE) v->at -= (int)(v->at / TABLE) * TABLE;
            float s = sine[(int)(v->at + sine[(int)v->at2] * v->bend + TABLE * 16) & (TABLE - 1)] * v->loud * (v->attack < 1 ? v->attack : 1);
            out[i * 2] += s * left;
            out[i * 2 + 1] += s * right;
            v->loud *= fade;
            v->bend *= bend_fade;
        }
    }
    if (v->loud < 0.002f) v->on = 0;
}

int midi_read(short *out, int frames)
{
    static float mix[1024];
    int left = frames;

    if (next_event >= count && now > seconds_long + 1) return 0;
    while (left) {
        int part = left > 128 ? 128 : left; /* events are at most this late: 6 ms */
        while (next_event < count && when[next_event] <= now) run(&events[next_event++], 0);
        memset(mix, 0, part * 2 * sizeof *mix);
        for (int i = 0; i < VOICES; i++) if (voices[i].on) play_voice(&voices[i], mix, part);
        for (int i = 0; i < part * 2; i++) {
            float s = mix[i];
            s = s / (1 + fabsf(s) * 0.5f); /* bends loud parts down instead of cutting them */
            *out++ = (s > 1 ? 1 : s < -1 ? -1 : s) * 30000;
        }
        left -= part;
        now += (double)part / rate;
    }
    return 1;
}

void midi_seek(int seconds)
{
    all_quiet();
    now = seconds < seconds_long ? seconds : seconds_long;
    for (next_event = 0; next_event < count && when[next_event] < now; next_event++) run(&events[next_event], 1);
}
