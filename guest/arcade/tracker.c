/* tracker [SONG.mod]: writes music. It edits ordinary four-channel MOD files, and
 * new songs start with PicOS's own instruments, which are made here.
 *
 * Licensed under GPL-2.0-or-later. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "kit.h"
#include "maker.h"

enum { ROWS = 64, CHANNELS = 4, SAMPLES = 31, PATTERNS = 100, RATE = 22050, MOST = 131070 };

static struct sample { char name[23]; int length, volume, loop, loop_length; signed char *data; int tune; } samples[SAMPLES + 1];
static struct cell { unsigned short period; unsigned char sample, effect, value; } cells[PATTERNS][ROWS][CHANNELS];
static unsigned char order[128];
static int order_length;
static char title[21], path[256];

static const short periods[36] = { 856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453, 428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226,
                                   214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113 };

/* ---- Instruments of our own ---- */

static float noise(int i) { unsigned n = i * 374761393u; n = (n ^ n >> 13) * 1274126177u; return ((n ^ n >> 16) & 0xFFFF) / 32768.f - 1; }

static float voice(int kind, float t, int i)
{
    const float P = 6.2831853f;
    float sum = 0;
    switch (kind) {
    case 1: for (int k = 1; k < 7; k++) sum += sinf(P * 259 * k * t) / k * expf(-t * (k * 3 + 3)); return sum * 0.6f;
    case 2: return sinf(P * i / 64) * 0.8f + sinf(P * i / 32) * 0.2f;
    case 3: return sinf(P * 518 * t + 2 * expf(-t * 6) * sinf(P * 1813 * t)) * 0.8f * expf(-t * 3.5f);
    case 4: return i % 32 < 8 ? 0.6f : -0.2f;
    case 5: return sinf(P * (45 * t + 4 * (1 - expf(-t * 30)))) * expf(-t * 12);
    case 6: return (noise(i) * 0.8f + sinf(P * 190 * t) * 0.4f) * expf(-t * 18);
    case 7: return (noise(i) - noise(i + 1)) * 0.6f * expf(-t * 60);
    default: return sinf(P * i / 32 + 1.5f * sinf(P * i / 32));
    }
}

static void own_instruments(void)
{
    static const struct { const char *name; int length, volume, loops; } kit[] = {
        { "pluck", 8286, 48, 0 }, { "round bass", 64, 56, 1 }, { "ice bell", 9944, 34, 0 }, { "reed", 32, 26, 1 },
        { "kick", 2070, 64, 0 }, { "snare", 1656, 44, 0 }, { "hat", 496, 22, 0 }, { "horn", 32, 34, 1 } };
    for (int k = 0; k < 8; k++) {
        struct sample *s = &samples[k + 1];
        strcpy(s->name, kit[k].name);
        s->length = kit[k].length;
        s->volume = kit[k].volume;
        s->loop_length = kit[k].loops ? s->length : 2;
        s->data = calloc(1, s->length);
        for (int i = 0; i < s->length; i++) {
            float v = voice(k + 1, i / 8287.f, i) * 110;
            s->data[i] = v > 127 ? 127 : v < -127 ? -127 : v;
        }
    }
}

/* ---- Files ---- */

static int load(const char *name)
{
    static unsigned char head[1084], pattern[1024];
    FILE *f = fopen(name, "rb");
    int count = 0, ok = 0;

    if (!f) return 0;
    if (fread(head, 1, 1084, f) != 1084) goto done;
    if (memcmp(head + 1080, "M.K.", 4) && memcmp(head + 1080, "M!K!", 4) && memcmp(head + 1080, "FLT4", 4) && memcmp(head + 1080, "4CHN", 4)) goto done;
    memcpy(title, head, 20);
    for (int i = 0; i < 128; i++) if ((order[i] = head[952 + i]) >= count) count = order[i] + 1;
    order_length = head[950];
    if (order_length < 1 || order_length > 128 || count > PATTERNS) goto done;
    for (int p = 0; p < count; p++) {
        if (fread(pattern, 1, 1024, f) != 1024) goto done;
        for (int i = 0; i < ROWS * CHANNELS; i++) {
            unsigned char *b = pattern + i * 4;
            cells[p][i / CHANNELS][i % CHANNELS] = (struct cell){ (b[0] & 15) << 8 | b[1], (b[0] & 0x10) | b[2] >> 4, b[2] & 15, b[3] };
        }
    }
    for (int k = 1; k <= SAMPLES; k++) {
        unsigned char *b = head + 20 + (k - 1) * 30;
        struct sample *s = &samples[k];
        memcpy(s->name, b, 22);
        s->length = (b[22] << 8 | b[23]) * 2;
        s->tune = b[24] & 15;
        s->volume = b[25] > 64 ? 64 : b[25];
        s->loop = (b[26] << 8 | b[27]) * 2;
        s->loop_length = (b[28] << 8 | b[29]) * 2;
        s->data = calloc(1, s->length + 1);
        s->length = fread(s->data, 1, s->length, f) & ~1; /* some files are cut short */
        if (s->loop + s->loop_length > s->length) s->loop_length = s->length - s->loop;
        if (s->loop_length < 2) { s->loop = 0; s->loop_length = 2; }
    }
    ok = 1;
done:
    fclose(f);
    return ok;
}

static int save(void)
{
    static unsigned char head[1084], pattern[1024];
    char fresh[300];
    int count = 0, ok = 1;

    memset(head, 0, sizeof head);
    memcpy(head, title, 20);
    for (int k = 1; k <= SAMPLES; k++) {
        unsigned char *b = head + 20 + (k - 1) * 30;
        struct sample *s = &samples[k];
        memcpy(b, s->name, 22);
        b[22] = s->length / 2 >> 8; b[23] = s->length / 2; b[24] = s->tune; b[25] = s->volume;
        b[26] = s->loop / 2 >> 8; b[27] = s->loop / 2; b[28] = s->loop_length / 2 >> 8; b[29] = s->loop_length ? s->loop_length / 2 : 1;
    }
    head[950] = order_length;
    head[951] = 127;
    memcpy(head + 952, order, 128);
    memcpy(head + 1080, "M.K.", 4);
    for (int i = 0; i < 128; i++) if (order[i] >= count) count = order[i] + 1;

    mkdir("/mnt/music", 0755);
    snprintf(fresh, sizeof fresh, "%s.new", path); /* so a full disc never costs the old song */
    FILE *f = fopen(fresh, "wb");
    if (!f) return 0;
    ok &= fwrite(head, 1, 1084, f) == 1084;
    for (int p = 0; p < count; p++) {
        for (int i = 0; i < ROWS * CHANNELS; i++) {
            struct cell c = cells[p][i / CHANNELS][i % CHANNELS];
            unsigned char *b = pattern + i * 4;
            b[0] = (c.sample & 0x10) | c.period >> 8; b[1] = c.period; b[2] = c.sample << 4 | c.effect; b[3] = c.value;
        }
        ok &= fwrite(pattern, 1, 1024, f) == 1024;
    }
    for (int k = 1; k <= SAMPLES; k++) if (samples[k].length) ok &= fwrite(samples[k].data, 1, samples[k].length, f) == (size_t)samples[k].length;
    ok &= !fclose(f);
    return ok && !rename(fresh, path);
}

/* ---- Playing ---- */

static struct channel {
    const struct sample *sample;
    float at, period, base, target, shake;
    int volume, glide, depth, speed;
    struct cell cell;
} channels[CHANNELS];
static int playing, whole_song, place, row, tick, speed = 6, tempo = 125, left_in_tick, next_place, next_row;

static float tuned(int period, const struct sample *s) { return period * powf(2, -(s->tune > 7 ? s->tune - 16 : s->tune) / 96.f); }

static void trigger(struct channel *c, struct cell now)
{
    c->cell = now;
    if (now.sample && now.sample <= SAMPLES) {
        c->volume = samples[now.sample].volume;
        if (now.period || !c->sample) c->sample = &samples[now.sample];
    }
    if (now.period && c->sample) {
        c->target = tuned(now.period, c->sample);
        if ((now.effect != 3 && now.effect != 5) || !c->base) {
            c->base = c->target;
            c->at = now.effect == 9 ? now.value * 256 : 0;
            c->shake = 0;
        }
    }
    c->period = c->base;
    switch (now.effect) {
    case 3: if (now.value) c->glide = now.value; break;
    case 4: if (now.value >> 4) c->speed = now.value >> 4; if (now.value & 15) c->depth = now.value & 15; break;
    case 11: next_place = now.value; next_row = 0; break;
    case 12: c->volume = now.value > 64 ? 64 : now.value; break;
    case 13: if (next_place < 0) next_place = place + 1; next_row = (now.value >> 4) * 10 + (now.value & 15); break;
    case 15: if (now.value >= 32) tempo = now.value; else if (now.value) speed = now.value; break;
    }
}

static void slide(struct channel *c)
{
    int v = c->cell.value, effect = c->cell.effect;
    if (effect == 0 && v) c->period = c->base * powf(2, -(tick % 3 == 1 ? v >> 4 : tick % 3 == 2 ? v & 15 : 0) / 12.f);
    if (effect == 1) c->period = c->base = fmaxf(c->base - v, 113);
    if (effect == 2) c->period = c->base = fminf(c->base + v, 856);
    if (effect == 3 || effect == 5) {
        c->base = c->base < c->target ? fminf(c->base + c->glide, c->target) : fmaxf(c->base - c->glide, c->target);
        c->period = c->base;
    }
    if (effect == 4 || effect == 6) c->period = c->base + sinf(c->shake += c->speed * 0.0982f) * c->depth * 2;
    if (effect == 5 || effect == 6 || effect == 10) {
        c->volume += v >> 4 ? v >> 4 : -(v & 15);
        c->volume = c->volume < 0 ? 0 : c->volume > 64 ? 64 : c->volume;
    }
}

static void next_tick(void)
{
    if (!playing) return;
    if (tick == 0) {
        next_place = next_row = -1;
        for (int c = 0; c < CHANNELS; c++) trigger(&channels[c], cells[order[place]][row][c]);
    } else for (int c = 0; c < CHANNELS; c++) slide(&channels[c]);
}

static void end_tick(void)
{
    if (!playing || ++tick < speed) return;
    tick = 0;
    if (next_place >= 0 || ++row == ROWS) {
        row = next_place >= 0 && next_row < ROWS ? next_row : 0;
        if (whole_song) place = next_place >= 0 ? next_place : place + 1;
        if (place >= order_length) place = 0;
    }
}

static void mix(float *out, int frames)
{
    static const float side[CHANNELS] = { 0.35f, 0.65f, 0.65f, 0.35f };
    for (int i = 0; i < frames; i++) {
        if (left_in_tick-- <= 0) {
            end_tick();
            next_tick();
            left_in_tick = RATE * 2.5f / tempo;
        }
        for (int k = 0; k < CHANNELS; k++) {
            struct channel *c = &channels[k];
            const struct sample *s = c->sample;
            if (!s || c->period < 50 || c->at >= s->length) continue;
            float v = s->data[(int)c->at] / 128.f * c->volume / 64 * 0.7f;
            out[i * 2] += v * (1 - side[k]);
            out[i * 2 + 1] += v * side[k];
            c->at += 3546895 / c->period / RATE;
            if (s->loop_length > 2) while (c->at >= s->loop + s->loop_length) c->at -= s->loop_length;
        }
    }
}

static void play(int song)
{
    playing = !playing || whole_song != song;
    whole_song = song;
    if (song) row = 0;
    tick = left_in_tick = 0;
    if (!playing) for (int c = 0; c < CHANNELS; c++) channels[c].volume = 0;
}

/* For the games of the game maker */
int song_load(const char *name)
{
    if (load(name)) return 1;
    order_length = 0;
    return 0;
}

void song_play(int on)
{
    if (!order_length) return;
    playing = 0;
    place = 0;
    speed = 6;
    tempo = 125;
    memset(channels, 0, sizeof channels);
    if (on) play(1);
    kit_mixer = on ? mix : NULL;
}

/* ---- The screen ---- */

static int channel, field, octave = 1, instrument = 1, changed, asking;
static char note_line[60];

static void name_note(char to[8], int period)
{
    static const char *const names = "C-C#D-D#E-F-F#G-G#A-A#B-";
    int best = 0;
    if (!period) { strcpy(to, "---"); return; }
    for (int i = 1; i < 36; i++) if (abs(periods[i] - period) < abs(periods[best] - period)) best = i;
    snprintf(to, 8, "%.2s%c", names + best % 12 * 2, '1' + best / 12);
}

static void draw(void)
{
    char words[80];
    memset(canvas, 0, sizeof canvas);
    box(0, 0, W, 11, NAVY);
    snprintf(words, sizeof words, "%.24s%s", strrchr(path, '/') ? strrchr(path, '/') + 1 : path, changed ? " *" : "");
    small(4, 2, words, WHITE);
    snprintf(words, sizeof words, "Speed %d  Tempo %d", speed, tempo);
    small(W - 6 * strlen(words) - 4, 2, words, GREY);

    small(4, 15, "Order", GREY);
    for (int i = 0; i < 14; i++) {
        int at = place - 6 + i;
        if (at < 0 || at >= order_length) continue;
        if (at == place) box(40 + i * 19, 13, 17, 11, BLUE);
        snprintf(words, sizeof words, "%02d", order[at]);
        small(43 + i * 19, 15, words, at == place ? WHITE : GREY);
    }
    snprintf(words, sizeof words, "Sound %d: %-22.22s  Octave %d", instrument, samples[instrument].name, octave + 1);
    small(4, 28, words, YELLOW);

    box(0, 40 + 8 * 8 - 1, W, 9, DARK);
    for (int i = 0; i < 16; i++) {
        int r = row - 8 + i, y = 40 + i * 8;
        if (r < 0 || r >= ROWS) continue;
        snprintf(words, sizeof words, "%02d", r);
        small(4, y, words, r % 16 == 0 ? ORANGE : r % 4 == 0 ? YELLOW : GREY);
        for (int c = 0; c < CHANNELS; c++) {
            struct cell *cell = &cells[order[place]][r][c];
            int x = 24 + c * 74;
            char note[8], effect[8];
            name_note(note, cell->period);
            if (cell->effect || cell->value) snprintf(effect, sizeof effect, "%X%02X", cell->effect, cell->value); else strcpy(effect, "...");
            if (i == 8 && c == channel && !field) box(x - 1, y - 1, 19, 9, BLUE);
            if (i == 8 && c == channel && field) box(x + 35 + field * 6, y - 1, 7, 9, BLUE);
            small(x, y, note, cell->period ? WHITE : DARK + (i == 8) * (GREY - DARK));
            if (cell->sample) { snprintf(words, sizeof words, "%2d", cell->sample); small(x + 24, y, words, CYAN); }
            small(x + 42, y, effect, cell->effect || cell->value ? GREEN : DARK + (i == 8) * (GREY - DARK));
        }
    }
    box(0, 170, W, 30, NAVY);
    if (asking) small(4, 176, "This song has changes. Y keeps them, N drops them.", YELLOW);
    else if (note_line[0]) small(4, 176, note_line, YELLOW);
    else {
        small(4, 173, "ZSXDC... Q2W3E... notes  Enter song  Space part", WHITE);
        small(4, 182, "[ ] sound  F1 F2 octave  - = place  F5 F6 pattern", GREY);
        small(4, 191, "F7 F8 shorter, longer  Ctrl+S save  Esc leave", GREY);
    }
}

static void enter_note(void)
{
    static const short keys[] = { KEY_Z, KEY_S, KEY_X, KEY_D, KEY_C, KEY_V, KEY_G, KEY_B, KEY_H, KEY_N, KEY_J, KEY_M,
                                  KEY_Q, KEY_2, KEY_W, KEY_3, KEY_E, KEY_R, KEY_5, KEY_T, KEY_6, KEY_Y, KEY_7, KEY_U, KEY_I };
    for (int i = 0; i < 25; i++) {
        int note = octave * 12 + i;
        if (!hit[keys[i]] || note > 35) continue;
        struct cell *c = &cells[order[place]][row][channel], now = { periods[note], instrument, 0, 0 };
        c->period = now.period;
        c->sample = instrument;
        changed = 1;
        trigger(&channels[channel], now);
        if (!playing) row = (row + 1) % ROWS;
    }
}

static void enter_digit(void)
{
    static const short keys[] = { KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9, KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F };
    struct cell *c = &cells[order[place]][row][channel];
    for (int i = 0; i < 16; i++) {
        if (!hit[keys[i]]) continue;
        if (field == 1) c->effect = i;
        if (field == 2) c->value = i << 4 | (c->value & 15);
        if (field == 3) c->value = (c->value & 0xF0) | i;
        changed = 1;
        if (!playing) row = (row + 1) % ROWS;
    }
}

static int repeated(int key) /* a key that repeats while it is held */
{
    static float down[768];
    if (hit[key]) { down[key] = 0; return 1; }
    if (!held[key] || (down[key] += 0.02f) < 0.35f) return 0;
    down[key] -= 0.05f;
    return 1;
}

static void keep(void)
{
    if (save()) {
        changed = 0;
        snprintf(note_line, sizeof note_line, "Saved as %.45s", path);
    } else strcpy(note_line, "It could not be saved. Is there room in /mnt?");
}

void play_tracker(void)
{
    if (kit_file) {
        snprintf(path, sizeof path, "%s", kit_file);
        FILE *there = fopen(path, "rb");
        if (there) fclose(there);
        if (there && !load(path)) kit_fail("tracker: this is not a MOD file with four channels");
        if (!there) { own_instruments(); order_length = 1; }
        /* Songs that came with PicOS live in memory only: keep a changed one with the other files. */
        if (!strncmp(path, "/usr/", 5)) snprintf(path, sizeof path, "/mnt/music/my-%.200s", strrchr(kit_file, '/') + 1);
    } else {
        own_instruments();
        order_length = 1;
        strcpy(title, "My song");
        for (int n = 1; n < 1000; n++) {
            struct stat there;
            snprintf(path, sizeof path, "/mnt/music/song%d.mod", n);
            if (stat(path, &there)) break;
        }
    }
    kit_mixer = mix;
    for (;;) {
        draw();
        kit_frame(50);
        int control = held[KEY_LEFTCTRL] || held[KEY_RIGHTCTRL], any = 0;
        for (int i = 0; i < 768; i++) any |= hit[i];
        if (any) note_line[0] = 0;
        if (asking) {
            if (hit[KEY_Y]) keep();
            if (hit[KEY_N] || (hit[KEY_Y] && !changed)) return;
            if (any) asking = 0;
            continue;
        }
        if (hit[KEY_ESC] || hit[KEY_F10]) {
            if (!changed) return;
            asking = 1;
            continue;
        }
        if (control) { if (hit[KEY_S]) keep(); continue; }
        if (hit[KEY_ENTER]) play(1);
        if (hit[KEY_SPACE]) play(0);
        if (repeated(KEY_UP)) row = (row + ROWS - 1) % ROWS;
        if (repeated(KEY_DOWN)) row = (row + 1) % ROWS;
        if (repeated(KEY_PAGEUP)) row = (row + ROWS - 16) % ROWS;
        if (repeated(KEY_PAGEDOWN)) row = (row + 16) % ROWS;
        if (hit[KEY_HOME]) row = 0;
        if (hit[KEY_TAB]) { channel = (channel + 1) % CHANNELS; field = 0; }
        if (repeated(KEY_RIGHT) && ++field == 4) { field = 0; channel = (channel + 1) % CHANNELS; }
        if (repeated(KEY_LEFT) && --field < 0) { field = 3; channel = (channel + CHANNELS - 1) % CHANNELS; }
        if (repeated(KEY_LEFTBRACE) && instrument > 1) instrument--;
        if (repeated(KEY_RIGHTBRACE) && instrument < SAMPLES) instrument++;
        if (hit[KEY_F1] && octave) octave--;
        if (hit[KEY_F2] && octave < 2) octave++;
        if (hit[KEY_MINUS] && place) place--;
        if (hit[KEY_EQUAL] && place + 1 < order_length) place++;
        if (repeated(KEY_F5) && order[place]) { order[place]--; changed = 1; }
        if (repeated(KEY_F6) && order[place] + 1 < PATTERNS) { order[place]++; changed = 1; }
        if (hit[KEY_F7] && order_length > 1) {
            memmove(order + place, order + place + 1, 127 - place);
            if (place == --order_length) place--;
            changed = 1;
        }
        if (hit[KEY_F8] && order_length < 128) {
            memmove(order + place + 1, order + place, 127 - place);
            order_length++;
            place++;
            changed = 1;
        }
        if (repeated(KEY_DELETE) || repeated(KEY_BACKSPACE)) {
            struct cell *c = &cells[order[place]][row][channel];
            if (field) c->effect = c->value = 0; else c->period = c->sample = 0;
            changed = 1;
            if (!playing) row = (row + 1) % ROWS;
        }
        if (field) enter_digit(); else enter_note();
    }
}
