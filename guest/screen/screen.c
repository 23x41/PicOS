/* The screen, keyboard and mouse for games on PicOS: a Linux text console on VGA
 * hardware with no framebuffer driver. Switches the VGA to mode 13h (320x200, 256
 * colours) by programming its registers, reads raw keys from the console, and puts
 * the text screen back on exit. Must run as root.
 *
 * Licensed under GPL-2.0-or-later. */
#include <errno.h>
#include <fcntl.h>
#include <linux/kd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/io.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <termios.h>
#include <unistd.h>

#include "screen.h"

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
static const char *program;
static int tty = -1, mouse = -1, text_kbmode, active;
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

void screen_close(void)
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
    screen_close();
    _exit(128 + sig);
}

static void fail(const char *what)
{
    fprintf(stderr, "%s: %s: %s\n", program, what, strerror(errno));
    exit(1);
}

void screen_open(const char *name)
{
    static const int fatal[] = { SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT };
    struct termios raw;
    unsigned i;
    int mem;

    program = name;
    tty = open("/dev/tty", O_RDWR | O_NONBLOCK);
    if (tty < 0 || ioctl(tty, KDGKBMODE, &text_kbmode)) {
        fprintf(stderr, "%s: run this on the PicOS screen, not a serial line\n", name);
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
    atexit(screen_close);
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
    mouse = open("/dev/input/mice", O_RDONLY | O_NONBLOCK); /* missing is fine */
}

const unsigned char *screen_font(void) { return font; }

void screen_palette(const unsigned char *rgb)
{
    int i;
    outb(0, 0x3C8);
    for (i = 0; i < 768; i++) outb(rgb[i] >> 2, 0x3C9);
}

void screen_draw(const void *pixels)
{
    const unsigned *frame = pixels;
    int i;
    /* Emulated video memory is slow, so write only what changed. */
    for (i = 0; i < PIXELS / 4; i++)
        if (frame[i] != shown[i]) vram[i] = shown[i] = frame[i];
}

int screen_key(int *pressed)
{
    unsigned char c, more[2];
    while (read(tty, &c, 1) == 1) {
        *pressed = !(c & 0x80);
        if (c & 0x7F) return c & 0x7F;
        /* Codes above 127 follow in two more bytes. */
        if (read(tty, more, 2) == 2) return (more[0] & 0x7F) << 7 | (more[1] & 0x7F);
    }
    return 0;
}

int screen_mouse(int *right, int *down, int *buttons)
{
    signed char packet[3];
    if (mouse < 0 || read(mouse, packet, 3) != 3) return 0;
    *buttons = packet[0] & 7;
    *right = packet[1];
    *down = -packet[2];
    return 1;
}
