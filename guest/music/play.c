/* play [FILE or FOLDER ...]: a music player for PicOS, with a spectrum.
 *
 * Tracker music (MOD, XM, S3M, IT) through libxmp-lite, MP3 through libmpg123,
 * MIDI through midi.c.
 * Without a name it plays /mnt/music, then the songs that come with PicOS. */
#include <dirent.h>
#include <math.h>
#include <mpg123.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>
#include <xmp.h>

#include "../screen/audio.h"
#include "midi.h"

enum { RATE = 22050, FRAMES = 512, BANDS = 32, HEIGHT = 12 };

static char **songs;
static int count, screen;
static struct termios before;
static float level[BANDS];

static int is_song(const char *name)
{
    static const char *const kinds[] = { ".mod", ".xm", ".s3m", ".it", ".mp3", ".mid", ".midi" };
    size_t n = strlen(name);
    for (unsigned i = 0; i < sizeof kinds / sizeof *kinds; i++)
        if (n > strlen(kinds[i]) && !strcasecmp(name + n - strlen(kinds[i]), kinds[i])) return 1;
    return 0;
}

static void add(const char *path)
{
    songs = realloc(songs, (count + 1) * sizeof *songs);
    songs[count++] = strdup(path);
}

static void add_folder(const char *folder)
{
    struct dirent **names;
    int n = scandir(folder, &names, NULL, alphasort);
    for (int i = 0; i < n; i++) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%s", folder, names[i]->d_name);
        if (is_song(path)) add(path);
        free(names[i]);
    }
    if (n >= 0) free(names);
}

static void tidy(void)
{
    if (!screen) return;
    tcsetattr(0, TCSAFLUSH, &before);
    printf("\33[0m\33[?25h\33[2J\33[H");
    fflush(stdout);
    screen = 0;
}

static void on_signal(int sig) { tidy(); _exit(128 + sig); }

/* ---- One song, of either kind ---- */

static xmp_context module;
static mpg123_handle *mp3;
static int midi;
static char title[80], kind[80];

/* Song names come from files, and could hold codes that upset the terminal. */
static void copy_text(char *to, const char *from, size_t size)
{
    size_t n = 0;
    for (; *from && n + 1 < size; from++)
        if ((unsigned char)*from >= ' ' && (unsigned char)*from < 127) to[n++] = *from;
    while (n && to[n - 1] == ' ') n--;
    to[n] = 0;
}

static int song_open(const char *path)
{
    const char *name = strrchr(path, '/');
    size_t n = strlen(path);

    title[0] = 0;
    if (n > 4 && !strcasecmp(path + n - 4, ".mp3")) {
        long rate;
        int channels, encoding, wrong;
        mpg123_id3v1 *v1;
        mpg123_id3v2 *v2;
        if (!(mp3 = mpg123_new(NULL, &wrong))) return 0;
        mpg123_param(mp3, MPG123_ADD_FLAGS, MPG123_QUIET | MPG123_FORCE_STEREO, 0);
        mpg123_param(mp3, MPG123_FORCE_RATE, RATE, 0);
        mpg123_format_none(mp3);
        mpg123_format(mp3, RATE, MPG123_STEREO, MPG123_ENC_SIGNED_16);
        if (mpg123_open(mp3, path) || mpg123_getformat(mp3, &rate, &channels, &encoding)) {
            mpg123_delete(mp3);
            mp3 = NULL;
            return 0;
        }
        if (!mpg123_id3(mp3, &v1, &v2) && v2 && v2->title && v2->title->p) copy_text(title, v2->title->p, sizeof title);
        strcpy(kind, "MP3");
    } else if (midi_open(path, RATE)) {
        midi = 1;
        strcpy(title, midi_title());
        strcpy(kind, "MIDI");
    } else {
        struct xmp_module_info info;
        module = xmp_create_context();
        if (xmp_load_module(module, path) || xmp_start_player(module, RATE, 0)) {
            xmp_free_context(module);
            module = NULL;
            return 0;
        }
        /* Old songs put each channel in one ear only: bring the two sides closer. */
        xmp_set_player(module, XMP_PLAYER_MIX, 50);
        xmp_get_module_info(module, &info);
        copy_text(title, info.mod->name, sizeof title);
        copy_text(kind, info.mod->type, sizeof kind - 20);
        snprintf(kind + strlen(kind), 20, ", %d channels", info.mod->chn);
    }
    if (!title[0]) copy_text(title, name ? name + 1 : path, sizeof title);
    return 1;
}

/* Fills the buffer; 0 at the end of the song. */
static int song_read(short *out)
{
    if (module) return !xmp_play_buffer(module, out, FRAMES * 4, 1);
    if (midi) return midi_read(out, FRAMES);
    size_t done = 0;
    int result = mpg123_read(mp3, (void *)out, FRAMES * 4, &done);
    memset((char *)out + done, 0, FRAMES * 4 - done);
    return done || result == MPG123_NEW_FORMAT;
}

static void song_time(int *at, int *length)
{
    if (module) {
        struct xmp_frame_info info;
        xmp_get_frame_info(module, &info);
        *at = info.time / 1000;
        *length = info.total_time / 1000;
    } else if (midi) midi_time(at, length);
    else {
        *at = mpg123_tell(mp3) / RATE;
        *length = mpg123_length(mp3) / RATE;
        if (*length < 0) *length = 0;
    }
}

static void song_skip(int seconds)
{
    int at, length;
    song_time(&at, &length);
    at += seconds;
    if (at < 0) at = 0;
    if (module) xmp_seek_time(module, at * 1000);
    else if (midi) midi_seek(at);
    else mpg123_seek(mp3, (off_t)at * RATE, SEEK_SET);
}

static void song_close(void)
{
    if (module) {
        xmp_end_player(module);
        xmp_release_module(module);
        xmp_free_context(module);
    }
    if (mp3) mpg123_delete(mp3);
    if (midi) midi_close();
    midi = 0;
    module = NULL;
    mp3 = NULL;
}

/* ---- The picture ---- */

static void spectrum(const short *sound)
{
    static float re[FRAMES], im[FRAMES];
    for (int i = 0; i < FRAMES; i++) {
        int j = 0; /* i with its bits in reverse */
        for (int bit = 1; bit < FRAMES; bit *= 2) j = j * 2 | !!(i & bit);
        re[j] = (sound[i * 2] + sound[i * 2 + 1]) * (0.5f - 0.5f * cosf(6.2831853f * i / FRAMES)) / 65536;
        im[j] = 0;
    }
    for (int size = 2; size <= FRAMES; size *= 2)
        for (int k = 0; k < size / 2; k++) {
            float c = cosf(6.2831853f * k / size), s = -sinf(6.2831853f * k / size);
            for (int a = k; a < FRAMES; a += size) {
                int b = a + size / 2;
                float r = re[b] * c - im[b] * s, i = re[b] * s + im[b] * c;
                re[b] = re[a] - r; im[b] = im[a] - i;
                re[a] += r; im[a] += i;
            }
        }
    for (int band = 0; band < BANDS; band++) {
        /* Each band is a little higher and wider than the last, as we hear it. */
        int from = powf(FRAMES / 2 - 1, (float)band / BANDS), to = powf(FRAMES / 2 - 1, (band + 1.f) / BANDS);
        float peak = 0;
        if (from < band / 2 + 1) from = band / 2 + 1;
        if (to <= from) to = from + 1;
        for (int i = from; i < to && i < FRAMES / 2; i++) {
            float power = re[i] * re[i] + im[i] * im[i];
            if (power > peak) peak = power;
        }
        float now = (log10f(peak + 1e-9f) + 2.5f) / 6 * HEIGHT * 1.4f;
        if (now > HEIGHT) now = HEIGHT;
        level[band] = now > level[band] ? now : level[band] - 0.7f;
        if (level[band] < 0) level[band] = 0;
    }
}

static void draw(int number, int paused)
{
    int at, length;
    song_time(&at, &length);
    printf("\33[H\n  \33[1;36m%-60.60s\33[0m\33[K\n  \33[90m%s, song %d of %d\33[0m\33[K\n\n", title, kind, number + 1, count);
    for (int row = HEIGHT; row > 0; row--) {
        printf("   \33[%dm", row > 10 ? 31 : row > 7 ? 33 : 32);
        for (int band = 0; band < BANDS; band++)
            fputs(level[band] >= row ? "##" : level[band] >= row - 0.5f ? ".." : "  ", stdout);
        printf("\33[0m\33[K\n");
    }
    printf("\n  %d:%02d of %d:%02d %s\33[K\n\n  \33[90mSpace pauses, left and right move, n next, p previous, q quits\33[0m\33[K",
           at / 60, at % 60, length / 60, length % 60, paused ? "(paused)" : "");
    fflush(stdout);
}

int main(int argc, char **argv)
{
    int current = 0, step = 1, played = 0;

    for (int i = 1; i < argc; i++) {
        struct stat info;
        if (!stat(argv[i], &info) && S_ISDIR(info.st_mode)) add_folder(argv[i]); else add(argv[i]);
    }
    if (argc < 2) {
        add_folder("/mnt/music");
        add_folder("/usr/share/music");
    }
    if (!count) {
        fprintf(stderr, "No songs there. play takes MOD, XM, S3M, IT, MP3 and MIDI files.\n");
        return 1;
    }
    if (!audio_open(RATE, 1)) {
        fprintf(stderr, "play: no sound: /dev/dsp\n");
        return 1;
    }
    mpg123_init();
    if (isatty(0) && isatty(1)) {
        struct termios raw;
        tcgetattr(0, &before);
        raw = before;
        raw.c_lflag &= ~(ICANON | ECHO);
        tcsetattr(0, TCSAFLUSH, &raw);
        screen = 1;
        atexit(tidy);
        signal(SIGINT, on_signal);
        signal(SIGTERM, on_signal);
        signal(SIGHUP, on_signal);
        printf("\33[?25l\33[2J");
    }

    while (current >= 0 && current < count) {
        static short sound[FRAMES * 2];
        int paused = 0, turn = 0, playing = 1;
        if (!song_open(songs[current])) {
            if (!screen) fprintf(stderr, "play: cannot play %s\n", songs[current]);
            current += step;
            continue;
        }
        played++;
        if (!screen) printf("%s (%s)\n", title, kind);
        step = 1;
        while (playing) {
            struct pollfd keys = { 0, POLLIN, 0 };
            if (!paused) {
                if (!song_read(sound)) break;
                audio_play(sound, FRAMES);
                if (screen) spectrum(sound);
            }
            if (!screen) continue;
            if (paused || ++turn % 3 == 0) draw(current, paused);
            while (poll(&keys, 1, paused ? 100 : 0) > 0) {
                char k[8];
                int n = read(0, k, sizeof k);
                if (n <= 0 || k[0] == 'q' || (k[0] == 27 && n == 1)) return 0;
                if (k[0] == ' ') paused = !paused;
                if (k[0] == 'n') playing = 0;
                if (k[0] == 'p') { step = current ? -1 : 0; playing = 0; }
                if (n >= 3 && k[0] == 27 && k[2] == 'C') song_skip(5);
                if (n >= 3 && k[0] == 27 && k[2] == 'D') song_skip(-5);
            }
        }
        song_close();
        current += step;
    }
    tidy();
    audio_close();
    if (!played) fprintf(stderr, "play: none of these files could be played\n");
    return !played;
}
