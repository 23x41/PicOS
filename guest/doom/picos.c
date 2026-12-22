/* Doom platform layer for PicOS, on top of guest/screen.
 *
 * Licensed under GPL-2.0-or-later, like the rest of doomgeneric. */
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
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
#include "d_event.h"

#include "../screen/screen.h"
#include "net.h"

/* doomgeneric reports quitting and fatal errors but never exits by itself. */
static void leave(void) { exit(0); }

void DG_Init(void) { screen_open("doom"); }

void DG_DrawFrame(void)
{
    if (palette_changed) {
        unsigned char rgb[768];
        palette_changed = 0;
        for (int i = 0; i < 256; i++) {
            rgb[i * 3] = colors[i].r;
            rgb[i * 3 + 1] = colors[i].g;
            rgb[i * 3 + 2] = colors[i].b;
        }
        screen_palette(rgb);
    }
    screen_draw(DG_ScreenBuffer);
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

/* Turning and buttons. Moving the mouse forwards does not walk: that surprises people. */
static void read_mouse(void)
{
    int right, down, buttons, turned = 0, any = 0;
    while (screen_mouse(&right, &down, &buttons)) {
        turned += right;
        any = 1;
    }
    if (any) {
        event_t event = { .type = ev_mouse, .data1 = buttons, .data2 = turned * 8 };
        D_PostEvent(&event);
    }
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    int code;
    while ((code = screen_key(pressed)))
        if ((*key = doom_key(code))) return 1;
    read_mouse();
    return 0;
}

int main(int argc, char **argv)
{
    static char *with_wad[64];
    int i, n = 0;

    /* Doom keeps settings and saved games in the current folder. /mnt lasts. */
    const char *folder = getenv("DOOM_FOLDER") ?: "/mnt/doom";
    mkdir(folder, 0755);
    if (chdir(folder)) perror("doom: games will not be kept");

    /* Default to the bundled game data unless told otherwise. */
    for (i = 0; i < argc && n < 60; i++) with_wad[n++] = argv[i];
    for (i = 1; i < argc; i++) if (!strcmp(argv[i], "-iwad")) break;
    if (i >= argc) {
        with_wad[n++] = "-iwad";
        with_wad[n++] = "/usr/share/doom/doom1.wad";
    }
    argv = net_lobby(&n, with_wad);
    I_AtExit(leave, 1); /* registered first, so it runs last */
    doomgeneric_Create(n, argv);
    for (;;) doomgeneric_Tick();
}
