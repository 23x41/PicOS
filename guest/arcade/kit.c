/* What PicOS's own small games and tools share. See kit.h.
 *
 * Licensed under GPL-2.0-or-later. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/soundcard.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "../screen/audio.h"
#include "../screen/screen.h"
#include "kit.h"
#include "maker.h"
#include "small_font.h" /* from the Linux kernel */

enum { RATE = 22050, VOICES = 6 };

unsigned char canvas[W * H] __attribute__((aligned(4)));
unsigned char rgb[768], held[768], hit[768];
int mouse_right, mouse_buttons, mouse_x, mouse_y;
char *kit_file, **kit_files;
void (*kit_mixer)(float *out, int frames);

static struct voice { int kind, left, length; float pitch, after, at, loud; } voices[VOICES];
static double before;

static double seconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

void kit_colour(int i, int r, int g, int b)
{
    rgb[i * 3] = r < 0 ? 0 : r > 255 ? 255 : r;
    rgb[i * 3 + 1] = g < 0 ? 0 : g > 255 ? 255 : g;
    rgb[i * 3 + 2] = b < 0 ? 0 : b > 255 ? 255 : b;
}

void kit_colours(void) { screen_palette(rgb); }

void kit_open(const char *name)
{
    static const unsigned char basic[][3] = {
        { 0, 0, 0 }, { 255, 255, 255 }, { 150, 160, 175 }, { 50, 56, 72 }, { 225, 60, 60 }, { 245, 140, 40 }, { 250, 215, 70 },
        { 80, 200, 90 }, { 70, 205, 225 }, { 60, 105, 225 }, { 160, 80, 215 }, { 250, 150, 185 }, { 14, 24, 52 } };
    srand(time(NULL));
    screen_open(name);
    memcpy(rgb, basic, sizeof basic);
    kit_colours();
    audio_open(RATE, 0);
    before = seconds();
}

void kit_fail(const char *why)
{
    screen_close();
    fprintf(stderr, "%s\n", why);
    exit(1);
}

int kit_random(int below) { return (unsigned)rand() / 7 % below; }

static void make_sound(short *out, int frames)
{
    static unsigned noise = 1;
    static float last, more[RATE / 5 * 2];
    memset(more, 0, frames * 2 * sizeof *more);
    if (kit_mixer) kit_mixer(more, frames);
    for (int i = 0; i < frames; i++) {
        float sum = 0;
        for (int v = 0; v < VOICES; v++) {
            struct voice *s = &voices[v];
            if (!s->left) continue;
            float done = 1 - (float)s->left-- / s->length, value;
            s->at += (s->pitch + (s->after - s->pitch) * done) / RATE;
            if (s->at >= 1) {
                s->at -= (int)s->at;
                noise = noise * 1103515245 + 12345;
                last = (noise >> 16 & 255) / 127.5f - 1;
            }
            if (s->kind == SQUARE) value = s->at < 0.5f ? 0.6f : -0.6f;
            else if (s->kind == NOISE) value = last;
            else value = s->at < 0.5f ? s->at * 4 - 1 : 3 - s->at * 4;
            sum += value * s->loud * (1 - done) * (done < 0.02f ? done * 50 : 1);
        }
        for (int side = 0; side < 2; side++) {
            float both = sum + more[i * 2 + side];
            out[i * 2 + side] = (both > 1 ? 1 : both < -1 ? -1 : both) * 20000;
        }
    }
}

void beep(int kind, float pitch, float after, float length, float loudness)
{
    struct voice *use = voices;
    for (int v = 1; v < VOICES; v++) if (voices[v].left < use->left) use = &voices[v];
    *use = (struct voice){ kind, length * RATE, length * RATE, pitch, after, 0, loudness };
}

float kit_frame(int fps)
{
    static double sound_until;
    static short sound[RATE / 5 * 2];
    int code, down, right, below, buttons;

    screen_draw(canvas);
    double due = before + 1.0 / fps, now = seconds();
    if (now < due) {
        nanosleep(&(struct timespec){ 0, (due - now) * 1e9 }, NULL);
        now = seconds();
    }
    float passed = now - before;
    before = now;

    /* Keep a little sound ahead, so a slow frame does not leave a gap. */
    if (sound_until < now) sound_until = now;
    int frames = (now + 0.09 - sound_until) * RATE;
    if (frames > RATE / 5) frames = RATE / 5;
    if (frames > 0) {
        make_sound(sound, frames);
        audio_play(sound, frames);
        sound_until += (double)frames / RATE;
    }

    memset(hit, 0, sizeof hit);
    while ((code = screen_key(&down))) {
        if (code == KEY_KPENTER) code = KEY_ENTER;
        if (code < (int)sizeof held) {
            if (down && !held[code]) hit[code] = 1;
            held[code] = down;
        }
    }
    mouse_right = 0;
    while (screen_mouse(&right, &below, &buttons)) {
        mouse_right += right;
        mouse_x += right;
        mouse_y += below;
        mouse_buttons = buttons;
    }
    mouse_x = mouse_x < 0 ? 0 : mouse_x > W - 1 ? W - 1 : mouse_x;
    mouse_y = mouse_y < 0 ? 0 : mouse_y > H - 1 ? H - 1 : mouse_y;
    return passed > 0.1f ? 0.1f : passed;
}

void box(int x, int y, int w, int h, int colour)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > W) w = W - x;
    if (y + h > H) h = H - y;
    for (int i = 0; i < h && w > 0; i++) memset(canvas + (y + i) * W + x, colour, w);
}

static void letters(int x, int y, const char *words, int colour, int size)
{
    for (; *words; words++, x += 8 * size) {
        const unsigned char *shape = screen_font() + (unsigned char)*words * 32;
        for (int row = 0; row < 16; row++)
            for (int col = 0; col < 8; col++)
                if (shape[row] >> (7 - col) & 1) box(x + col * size, y + row * size, size, size, colour);
    }
}

void text(int x, int y, const char *words, int colour)
{
    letters(x + 1, y + 1, words, BLACK, 1);
    letters(x, y, words, colour, 1);
}

void small(int x, int y, const char *words, int colour)
{
    for (; *words && x < W - 5; words++, x += 6)
        for (int row = 0; row < 8; row++)
            for (int col = 0; col < 6; col++)
                if (small_font[(unsigned char)*words * 8 + row] >> (7 - col) & 1 && x + col >= 0 && y + row >= 0 && y + row < H)
                    canvas[(y + row) * W + x + col] = colour;
}

void middle(int y, const char *words, int colour) { text((W - (int)strlen(words) * 8) / 2, y, words, colour); }

void big(int y, const char *words, int colour)
{
    int x = (W - (int)strlen(words) * 16) / 2;
    letters(x + 2, y + 2, words, BLACK, 2);
    letters(x, y, words, colour, 2);
}

static struct { char game[16]; int best; } known[4]; /* so that drawing does not read files */

int best_score(const char *game)
{
    char path[100];
    int best = 0, i = 0;
    for (; i < 3 && known[i].game[0]; i++) if (!strcmp(known[i].game, game)) return known[i].best;
    snprintf(known[i].game, sizeof known[i].game, "%s", game);
    known[i].best = 0;
    snprintf(path, sizeof path, "/mnt/games/%s.best", game);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    if (fscanf(f, "%d", &best) != 1 || best < 0) best = 0;
    fclose(f);
    return known[i].best = best;
}

int keep_score(const char *game, int score)
{
    char path[100];
    if (score <= best_score(game)) return 0;
    for (int i = 0; i < 4; i++) if (!strcmp(known[i].game, game)) known[i].best = score;
    mkdir("/mnt/games", 0755);
    snprintf(path, sizeof path, "/mnt/games/%s.best", game);
    FILE *f = fopen(path, "w");
    if (f) {
        fprintf(f, "%d\n", score);
        fclose(f);
    }
    return 1;
}

/* volume [0 to 100]: shows or sets it. "volume start" is for boot, when the sound
 * card is still muted: it sets the last volume chosen. */
static int volume(const char *wanted)
{
    static const char kept[] = "/mnt/.volume";
    int level = 100, both, mixer = open("/dev/mixer", O_RDWR), start = wanted && !strcmp(wanted, "start");
    char *end = "";
    if (mixer < 0) {
        if (!start) fprintf(stderr, "volume: there is no sound card\n");
        return !start;
    }
    if (start) {
        FILE *f = fopen(kept, "r");
        if (f && fscanf(f, "%d", &level) != 1) level = 100;
        if (f) fclose(f);
    } else if (wanted) level = strtol(wanted, &end, 10);
    else {
        ioctl(mixer, SOUND_MIXER_READ_VOLUME, &both);
        printf("%d\n", both & 255);
        return 0;
    }
    if (*end || level < 0 || level > 100) {
        fprintf(stderr, "Usage: volume [0 to 100]\n");
        return 1;
    }
    both = level | level << 8;
    ioctl(mixer, SOUND_MIXER_WRITE_VOLUME, &both);
    if (start) {
        both = 100 | 100 << 8;
        ioctl(mixer, SOUND_MIXER_WRITE_PCM, &both);
    } else {
        FILE *f = fopen(kept, "w");
        if (f) {
            fprintf(f, "%d\n", level);
            fclose(f);
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    static const struct { const char *name; void (*play)(void); } programs[] = {
        { "floe", play_floe }, { "blocks", play_blocks }, { "snake", play_snake },
        { "tracker", play_tracker }, { "paint", play_paint }, { "view", play_view } };
    /* One program with several names, like BusyBox: "paint x" is "arcade paint x". */
    char *name = strrchr(argv[0], '/') ? strrchr(argv[0], '/') + 1 : argv[0];
    if (!strcmp(name, "arcade") && argc > 1) {
        name = *++argv;
        argc--;
    }
    kit_files = argv + 1;
    kit_file = argv[1];
    if (!strcmp(name, "volume")) return volume(kit_file);
    if (!strcmp(name, "maker")) return maker(argc, argv);
    for (unsigned i = 0; i < sizeof programs / sizeof *programs; i++)
        if (!strcmp(name, programs[i].name)) {
            kit_open(name);
            programs[i].play();
            audio_close();
            return 0;
        }
    fprintf(stderr, "Usage: arcade floe, blocks, snake, tracker, paint, view or maker\n");
    return 1;
}
