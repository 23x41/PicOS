/* Doom platform layer for PicOS: a Linux text console on VGA hardware with no
 * framebuffer driver. Switches the VGA to mode 13h (320x200, 256 colours) by
 * programming its registers, reads raw keys from the console, and puts the
 * text screen back on exit. Must run as root.
 *
 * Licensed under GPL-2.0-or-later, like the rest of doomgeneric. */
#include <errno.h>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <linux/kd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/io.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

/* Linux key codes and Doom's share names, so capture ours before Doom's. */
enum {
    LK_ESC = KEY_ESC, LK_MINUS = KEY_MINUS, LK_EQUAL = KEY_EQUAL, LK_BACKSPACE = KEY_BACKSPACE,
    LK_TAB = KEY_TAB, LK_ENTER = KEY_ENTER, LK_KPENTER = KEY_KPENTER, LK_LCTRL = KEY_LEFTCTRL,
    LK_RCTRL = KEY_RIGHTCTRL, LK_LSHIFT = KEY_LEFTSHIFT, LK_RSHIFT = KEY_RIGHTSHIFT,
    LK_LALT = KEY_LEFTALT, LK_RALT = KEY_RIGHTALT, LK_SPACE = KEY_SPACE, LK_F1 = KEY_F1,
    LK_F10 = KEY_F10, LK_F11 = KEY_F11, LK_F12 = KEY_F12, LK_UP = KEY_UP, LK_DOWN = KEY_DOWN,
    LK_LEFT = KEY_LEFT, LK_RIGHT = KEY_RIGHT, LK_PAUSE = KEY_PAUSE,
};
#undef KEY_TAB
#undef KEY_ENTER
#undef KEY_BACKSPACE
#undef KEY_MINUS
#undef KEY_PAUSE
#undef KEY_HOME
#undef KEY_END
#undef KEY_F1
#undef KEY_F2
#undef KEY_F3
#undef KEY_F4
#undef KEY_F5
#undef KEY_F6
#undef KEY_F7
#undef KEY_F8
#undef KEY_F9
#undef KEY_F10
#undef KEY_F11
#undef KEY_F12
#include "doomkeys.h"
#include "doomgeneric.h"
#include "i_system.h"
#include "i_video.h"

enum { SEQ = 5, CRTC = 25, GC = 9, AC = 21, PIXELS = 320 * 200, FONT = 0x8000 };
struct vga { unsigned char misc, seq[SEQ], crtc[CRTC], gc[GC], ac[AC], dac[768]; };

static const struct vga mode13 = {
    .misc = 0x63,
    .seq = { 3, 1, 15, 0, 14 },
    .crtc = { 0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0, 0x41, 0, 0, 0, 0, 0, 0,
              0x9C, 0x0E, 0x8F, 0x28, 0x40, 0x96, 0xB9, 0xA3, 0xFF },
    .gc = { 0, 0, 0, 0, 0, 0x40, 5, 15, 0xFF },
    .ac = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0x41, 0, 15, 0, 0 },
};

static struct vga text_mode;
static struct termios text_termios;
static int tty = -1, text_kbmode, active;
static volatile unsigned *vram;
static unsigned shown[PIXELS / 4];
static unsigned char font[FONT];

static void vga_save(struct vga *v)
{
    int i;
    v->misc = inb(0x3CC);
    for (i = 0; i < SEQ; i++) { outb(i, 0x3C4); v->seq[i] = inb(0x3C5); }
    for (i = 0; i < CRTC; i++) { outb(i, 0x3D4); v->crtc[i] = inb(0x3D5); }
    for (i = 0; i < GC; i++) { outb(i, 0x3CE); v->gc[i] = inb(0x3CF); }
    for (i = 0; i < AC; i++) { inb(0x3DA); outb(i, 0x3C0); v->ac[i] = inb(0x3C1); }
    inb(0x3DA);
    outb(0x20, 0x3C0); /* attribute index bit 5: screen on */
    outb(0, 0x3C7);
    for (i = 0; i < 768; i++) v->dac[i] = inb(0x3C9);
}

static void vga_load(const struct vga *v)
{
    int i;
    outb(v->misc, 0x3C2);
    outb(0, 0x3C4); outb(1, 0x3C5); /* hold the sequencer in reset */
    for (i = 1; i < SEQ; i++) { outb(i, 0x3C4); outb(v->seq[i], 0x3C5); }
    outb(0, 0x3C4); outb(3, 0x3C5);
    outb(0x11, 0x3D4); outb(v->crtc[0x11] & 0x7F, 0x3D5); /* unlock CRTC 0-7 */
    for (i = 0; i < CRTC; i++) { outb(i, 0x3D4); outb(v->crtc[i], 0x3D5); }
    for (i = 0; i < GC; i++) { outb(i, 0x3CE); outb(v->gc[i], 0x3CF); }
    for (i = 0; i < AC; i++) { inb(0x3DA); outb(i, 0x3C0); outb(v->ac[i], 0x3C0); }
    inb(0x3DA);
    outb(0x20, 0x3C0);
    outb(0, 0x3C8);
    for (i = 0; i < 768; i++) outb(v->dac[i], 0x3C9);
}

/* The text font lives in plane 2 of video memory, which graphics overwrite. Open
 * that plane at 0xA0000. Call it from text mode (from mode 13h, addresses still
 * step by four), and load a full mode afterwards. */
static void open_font_plane(void)
{
    outw(0x0402, 0x3C4); /* write plane 2 only */
    outw(0x0704, 0x3C4); /* plain addressing */
    outw(0x0204, 0x3CE); /* read plane 2 */
    outw(0x0005, 0x3CE); /* plain reads and writes */
    outw(0x0406, 0x3CE); /* at 0xA0000 */
    outw(0xFF08, 0x3CE); /* all bits */
    outw(0x0001, 0x3CE); /* data from us, not set/reset */
    outw(0x0003, 0x3CE); /* no rotate */
}

static void restore_console(void)
{
    if (!active) return;
    active = 0;
    vga_load(&text_mode);
    open_font_plane();
    for (int i = 0; i < FONT; i++) ((volatile unsigned char *)vram)[i] = font[i];
    vga_load(&text_mode);
    ioctl(tty, KDSETMODE, KD_TEXT); /* the kernel redraws its text here */
    ioctl(tty, KDSKBMODE, text_kbmode);
    tcsetattr(tty, TCSAFLUSH, &text_termios);
}

static void on_signal(int sig)
{
    restore_console();
    _exit(128 + sig);
}

/* doomgeneric reports quitting and fatal errors but never exits by itself. */
static void leave(void) { exit(0); }

static void fail(const char *what)
{
    fprintf(stderr, "doom: %s: %s\n", what, strerror(errno));
    exit(1);
}

void DG_Init(void)
{
    static const int fatal[] = { SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT };
    struct termios raw;
    unsigned i;
    int mem;

    tty = open("/dev/tty", O_RDWR | O_NONBLOCK);
    if (tty < 0 || ioctl(tty, KDGKBMODE, &text_kbmode)) {
        fprintf(stderr, "doom: run this on the PicOS screen, not a serial line\n");
        exit(1);
    }
    if (iopl(3)) fail("VGA ports (are you root?)");
    if ((mem = open("/dev/mem", O_RDWR | O_SYNC)) < 0) fail("/dev/mem");
    vram = mmap(NULL, 0x10000, PROT_READ | PROT_WRITE, MAP_SHARED, mem, 0xA0000);
    if (vram == MAP_FAILED) fail("VGA memory");
    close(mem);
    tcgetattr(tty, &text_termios);
    vga_save(&text_mode);

    active = 1;
    atexit(restore_console);
    for (i = 0; i < sizeof fatal / sizeof *fatal; i++) signal(fatal[i], on_signal);

    raw = text_termios;
    cfmakeraw(&raw);
    raw.c_oflag = text_termios.c_oflag; /* messages still need normal line ends */
    tcsetattr(tty, TCSAFLUSH, &raw);
    ioctl(tty, KDSKBMODE, K_MEDIUMRAW);
    ioctl(tty, KDSETMODE, KD_GRAPHICS); /* keeps the kernel off the VGA */
    open_font_plane();
    for (i = 0; i < FONT; i++) font[i] = ((volatile unsigned char *)vram)[i];
    vga_load(&mode13);
    for (i = 0; i < PIXELS / 4; i++) vram[i] = 0;
}

void DG_DrawFrame(void)
{
    const unsigned *frame = (const unsigned *)DG_ScreenBuffer;
    int i;

    if (palette_changed) {
        palette_changed = 0;
        outb(0, 0x3C8);
        for (i = 0; i < 256; i++) {
            outb(colors[i].r >> 2, 0x3C9);
            outb(colors[i].g >> 2, 0x3C9);
            outb(colors[i].b >> 2, 0x3C9);
        }
    }
    /* Emulated video memory is slow, so write only what changed. */
    for (i = 0; i < PIXELS / 4; i++)
        if (frame[i] != shown[i]) vram[i] = shown[i] = frame[i];
}

uint32_t DG_GetTicksMs(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000u + t.tv_nsec / 1000000;
}

void DG_SleepMs(uint32_t ms) { usleep(ms * 1000); }

void DG_SetWindowTitle(const char *title) { (void)title; }

static unsigned char doom_key(int code)
{
    static const char ascii[] = /* indexed by Linux key code, US layout */
        "\0\0" "1234567890" "\0\0\0\0" "qwertyuiop[]" "\0\0" "asdfghjkl;'`" "\0" "\\zxcvbnm,./";
    switch (code) {
    case LK_ESC: return KEY_ESCAPE;
    case LK_ENTER: case LK_KPENTER: return KEY_ENTER;
    case LK_TAB: return KEY_TAB;
    case LK_BACKSPACE: return KEY_BACKSPACE;
    case LK_MINUS: return KEY_MINUS;
    case LK_EQUAL: return KEY_EQUALS;
    case LK_UP: return KEY_UPARROW;
    case LK_DOWN: return KEY_DOWNARROW;
    case LK_LEFT: return KEY_LEFTARROW;
    case LK_RIGHT: return KEY_RIGHTARROW;
    case LK_LCTRL: case LK_RCTRL: return KEY_FIRE;
    case LK_SPACE: return KEY_USE;
    case LK_LSHIFT: case LK_RSHIFT: return KEY_RSHIFT;
    case LK_LALT: case LK_RALT: return KEY_LALT;
    case LK_PAUSE: return KEY_PAUSE;
    case LK_F11: return KEY_F11;
    case LK_F12: return KEY_F12;
    }
    if (code >= LK_F1 && code <= LK_F10) return KEY_F1 + code - LK_F1;
    return code < (int)sizeof ascii ? ascii[code] : 0;
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    unsigned char c;
    while (read(tty, &c, 1) == 1) {
        if ((*key = doom_key(c & 0x7F))) {
            *pressed = !(c & 0x80);
            return 1;
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    static char *with_wad[64];
    int i, n = 0;

    /* Doom keeps settings and saved games in the current folder. /mnt lasts. */
    mkdir("/mnt/doom", 0755);
    if (chdir("/mnt/doom")) perror("doom: /mnt/doom, so games will not be kept");

    /* Default to the bundled game data unless told otherwise. */
    for (i = 0; i < argc && n < 60; i++) with_wad[n++] = argv[i];
    for (i = 1; i < argc; i++) if (!strcmp(argv[i], "-iwad")) break;
    if (i >= argc) {
        with_wad[n++] = "-iwad";
        with_wad[n++] = "/usr/share/doom/doom1.wad";
    }
    I_AtExit(leave, 1); /* registered first, so it runs last */
    doomgeneric_Create(n, with_wad);
    for (;;) doomgeneric_Tick();
}
