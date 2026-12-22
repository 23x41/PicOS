/* gameboy FILE.gb: plays Game Boy games on PicOS, using the Peanut-GB core.
 * Arrows, X is A, Z is B, Enter is Start, Space is Select. P pauses, Esc quits.
 * The game's own saves go to /mnt/gameboy. */
#include <errno.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "sound.h"
#define ENABLE_SOUND 1
#define PEANUT_GB_12_COLOUR 1
#include "peanut_gb.h"
#include "../screen/audio.h"
#include "../screen/screen.h"

enum { RATE = 22050, LEFT = (SCREEN_WIDTH - LCD_WIDTH) / 2, TOP = (SCREEN_HEIGHT - LCD_HEIGHT) / 2 };

static unsigned char *rom, *ram, *saved;
static size_t rom_size, ram_size;
static char save_path[300];
static unsigned char picture[SCREEN_WIDTH * SCREEN_HEIGHT] __attribute__((aligned(4)));

static uint8_t rom_read(struct gb_s *gb, const uint_fast32_t at) { (void)gb; return at < rom_size ? rom[at] : 0xFF; }
static uint8_t ram_read(struct gb_s *gb, const uint_fast32_t at) { (void)gb; return at < ram_size ? ram[at] : 0xFF; }
static void ram_write(struct gb_s *gb, const uint_fast32_t at, const uint8_t v) { (void)gb; if (at < ram_size) ram[at] = v; }

static void save(void)
{
    char fresh[310];
    FILE *f;
    if (!ram_size || !memcmp(ram, saved, ram_size)) return;
    /* Write a new file and swap it in, so a crash never leaves half a save. */
    snprintf(fresh, sizeof fresh, "%s.new", save_path);
    if (!(f = fopen(fresh, "wb"))) return;
    int whole = fwrite(ram, 1, ram_size, f) == ram_size;
    if (!fclose(f) && whole && !rename(fresh, save_path)) memcpy(saved, ram, ram_size);
}

static void failed(struct gb_s *gb, const enum gb_error_e error, const uint16_t at)
{
    (void)gb;
    save();
    screen_close();
    fprintf(stderr, "gameboy: the game crashed (error %d at %04x)\n", error, at);
    exit(1);
}

static void draw_line(struct gb_s *gb, const uint8_t *pixels, const uint_fast8_t line)
{
    unsigned char *to = picture + (TOP + line) * SCREEN_WIDTH + LEFT;
    (void)gb;
    for (int x = 0; x < LCD_WIDTH; x++) to[x] = 1 + (pixels[x] & 3) + (pixels[x] >> 4 & 3) * 4;
}

static void palette(void)
{
    /* Four shades each for the two kinds of moving things and the background */
    static const unsigned char shades[3][4][3] = {
        { { 255, 246, 226 }, { 240, 150, 90 }, { 150, 60, 50 }, { 30, 16, 30 } },
        { { 255, 246, 226 }, { 110, 180, 230 }, { 40, 90, 160 }, { 16, 16, 40 } },
        { { 224, 240, 208 }, { 144, 184, 128 }, { 60, 104, 88 }, { 16, 28, 36 } } };
    unsigned char colours[768] = { 0 };
    memcpy(colours + 3, shades, sizeof shades);
    screen_palette(colours);
}

static long long now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000LL + t.tv_nsec;
}

static unsigned char *load(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    unsigned char *data = NULL;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    if (n > 0 && n <= 8 << 20 && (data = malloc(n))) *size = fread(data, 1, n, f);
    fclose(f);
    return data;
}

int main(int argc, char **argv)
{
    static struct gb_s gb;
    static const short keys[][2] = {
        { KEY_X, JOYPAD_A }, { KEY_Z, JOYPAD_B }, { KEY_LEFTCTRL, JOYPAD_A }, { KEY_LEFTALT, JOYPAD_B },
        { KEY_SPACE, JOYPAD_SELECT }, { KEY_ENTER, JOYPAD_START }, { KEY_KPENTER, JOYPAD_START },
        { KEY_UP, JOYPAD_UP }, { KEY_DOWN, JOYPAD_DOWN }, { KEY_LEFT, JOYPAD_LEFT }, { KEY_RIGHT, JOYPAD_RIGHT } };
    const long long frame = 1000000000LL * 70224 / 4194304;

    if (argc != 2) {
        fprintf(stderr, "Usage: gameboy FILE.gb\nArrows, X = A, Z = B, Enter = Start, Space = Select, P = pause, Esc = quit\n");
        return 1;
    }
    if (!(rom = load(argv[1], &rom_size)) || rom_size < 0x8000) {
        fprintf(stderr, "gameboy: %s: %s\n", argv[1], rom ? "too short for a game" : errno ? strerror(errno) : "not a game");
        return 1;
    }
    sound_reset();
    switch (gb_init(&gb, rom_read, ram_read, ram_write, failed, NULL)) {
    case GB_INIT_NO_ERROR: break;
    case GB_INIT_CARTRIDGE_UNSUPPORTED: fprintf(stderr, "gameboy: this kind of cartridge is not supported\n"); return 1;
    default: fprintf(stderr, "gameboy: %s is damaged, or not a Game Boy game\n", argv[1]); return 1;
    }
    if (rom[0x143] == 0xC0) {
        fprintf(stderr, "gameboy: this game needs a Game Boy Color\n");
        return 1;
    }
    if (gb_get_save_size_s(&gb, &ram_size)) ram_size = 0;
    ram = calloc(1, ram_size + 1);
    saved = calloc(1, ram_size + 1);
    if (ram_size) {
        const char *name = strrchr(argv[1], '/');
        size_t size = 0;
        mkdir("/mnt/gameboy", 0755);
        snprintf(save_path, sizeof save_path, "/mnt/gameboy/%s.sav", name ? name + 1 : argv[1]);
        unsigned char *old = load(save_path, &size);
        if (old) memcpy(ram, old, size < ram_size ? size : ram_size);
        memcpy(saved, ram, ram_size);
        free(old);
    }
    gb_init_lcd(&gb, draw_line);

    screen_open("gameboy");
    palette();
    audio_open(RATE, 0);
    long long next = now();
    long frames = 0, sound_done = 0;
    for (int playing = 1, paused = 0; playing;) {
        int code, pressed;
        while ((code = screen_key(&pressed))) {
            if (code == KEY_ESC || code == KEY_F10) playing = 0;
            if (code == KEY_P && pressed) paused = !paused;
            for (unsigned i = 0; i < sizeof keys / sizeof *keys; i++)
                if (keys[i][0] == code) {
                    if (pressed) gb.direct.joypad &= ~keys[i][1]; else gb.direct.joypad |= keys[i][1];
                }
        }
        if (!paused) {
            short sound[800];
            gb_run_frame(&gb);
            long total = (long long)++frames * RATE * 70224 / 4194304;
            sound_make(sound, total - sound_done, RATE);
            audio_play(sound, total - sound_done);
            sound_done = total;
            if (frames % 300 == 0) save();
        }
        next += frame;
        long long early = next - now();
        if (early < -100000000LL) next = now(); /* far behind: do not race to catch up */
        if (early > -frame || frames % 4 == 0) screen_draw(picture);
        if (early > 0) nanosleep(&(struct timespec){ 0, early }, NULL);
    }
    save();
    audio_close();
    return 0;
}
