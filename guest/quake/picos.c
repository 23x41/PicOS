/* Quake's screen, keyboard and mouse on PicOS, using guest/screen.
 *
 * Licensed under GPL-2.0-or-later, like TyrQuake. */
#include <linux/input-event-codes.h>
/* Linux key codes and Quake's share names, so take ours before Quake's. */
static const short linux_keys[][2] = {
    { KEY_ESC, 27 }, { KEY_BACKSPACE, 8 }, { KEY_TAB, 9 }, { KEY_ENTER, 13 }, { KEY_KPENTER, 13 }, { KEY_SPACE, 32 },
    { KEY_PAUSE, 19 }, { KEY_DELETE, 127 }, { KEY_UP, 273 }, { KEY_DOWN, 274 }, { KEY_LEFT, 275 }, { KEY_RIGHT, 276 },
    { KEY_INSERT, 277 }, { KEY_HOME, 278 }, { KEY_END, 279 }, { KEY_PAGEUP, 280 }, { KEY_PAGEDOWN, 281 },
    { KEY_F1, 282 }, { KEY_F2, 283 }, { KEY_F3, 284 }, { KEY_F4, 285 }, { KEY_F5, 286 }, { KEY_F6, 287 },
    { KEY_F7, 288 }, { KEY_F8, 289 }, { KEY_F9, 290 }, { KEY_F10, 291 }, { KEY_F11, 292 }, { KEY_F12, 293 },
    { KEY_RIGHTSHIFT, 303 }, { KEY_LEFTSHIFT, 304 }, { KEY_RIGHTCTRL, 305 }, { KEY_LEFTCTRL, 306 },
    { KEY_RIGHTALT, 307 }, { KEY_LEFTALT, 308 },
};

#include "client.h"
#include "common.h"
#include "console.h"
#include "d_local.h"
#include "host.h"
#include "input.h"
#include "keys.h"
#include "quakedef.h"
#include "screen.h"
#include "sys.h"
#include "vid.h"

#include "../screen/screen.h"

viddef_t vid;
unsigned short d_8to16table[256];
unsigned d_8to24table[256];
cvar_t _windowed_mouse = { "_windowed_mouse", "1" };
void (*VID_SetGammaRamp)(unsigned short ramp[3][256]);

static byte pixels[SCREEN_WIDTH * SCREEN_HEIGHT] __attribute__((aligned(16)));
static short depths[SCREEN_WIDTH * SCREEN_HEIGHT];
static byte surface_cache[2 << 20];
static int opened, mouse_right, mouse_down;

void VID_SetPalette(const byte *palette) { if (opened) screen_palette(palette); }
void VID_ShiftPalette(const byte *palette) { VID_SetPalette(palette); }
void VID_InitColormap(const byte *palette) { (void)palette; }

void VID_Init(const byte *palette)
{
    static qvidmode_t mode = { .width = SCREEN_WIDTH, .height = SCREEN_HEIGHT, .bpp = 8, .min_scale = 1,
                               .resolution = { 1, SCREEN_WIDTH, SCREEN_HEIGHT } };
    vid_windowed_mode = mode;
    vid_modelist = &mode;
    vid_nummodes = 1;
    vid_currentmode = &vid_windowed_mode;
    VID_Mode_SetupViddef(&mode, &vid);
    vid.aspect = 1;
    vid.numpages = 1;
    vid.colormap = host_colormap;
    vid.fullbright = 256 - LittleLong(*((int *)vid.colormap + 2048));
    vid.buffer = vid.conbuffer = pixels;
    vid.rowbytes = vid.conrowbytes = SCREEN_WIDTH;
    d_pzbuffer = depths;
    D_InitCaches(surface_cache, sizeof surface_cache);
    if (COM_CheckParm("-blind")) return; /* for timing without a screen */
    screen_open("quake");
    opened = 1;
    screen_palette(palette);
}

void VID_Shutdown(void)
{
    opened = 0;
    screen_close();
}

void VID_Update(vrect_t *rects)
{
    (void)rects;
    if (opened) screen_draw(pixels);
}

qboolean VID_SetMode(const qvidmode_t *mode, const byte *palette) { (void)mode; (void)palette; return true; }
qboolean VID_CheckAdequateMem(int width, int height) { (void)width; (void)height; return true; }
void VID_GetDesktopRect(vrect_t *rect) { memset(rect, 0, sizeof *rect); }
void VID_LockBuffer(void) {}
void VID_UnlockBuffer(void) {}
void VID_AddCommands(void) {}
void VID_RegisterVariables(void) {}
qboolean window_visible(void) { return true; }
void D_BeginDirectRect(int x, int y, const byte *p, int w, int h) { (void)x; (void)y; (void)p; (void)w; (void)h; }
void D_EndDirectRect(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; }

static int quake_key(int code)
{
    static const char ascii[] = /* indexed by Linux key code, US layout */
        "\0\0" "1234567890-=" "\0\0" "qwertyuiop[]" "\0\0" "asdfghjkl;'`" "\0" "\\zxcvbnm,./";
    for (unsigned i = 0; i < sizeof linux_keys / sizeof *linux_keys; i++)
        if (linux_keys[i][0] == code) return linux_keys[i][1];
    return code < (int)sizeof ascii ? ascii[code] : 0;
}

void VID_ProcessEvents(void)
{
    static const int names[] = { K_MOUSE1, K_MOUSE2, K_MOUSE3 };
    static int held;
    int code, pressed, right, down, buttons;

    if (!opened) return;
    while ((code = screen_key(&pressed)))
        if ((code = quake_key(code))) Key_Event(code, pressed);
    while (opened && screen_mouse(&right, &down, &buttons)) {
        mouse_right += right;
        mouse_down += down;
        for (int i = 0; i < 3; i++)
            if ((buttons ^ held) >> i & 1) Key_Event(names[i], buttons >> i & 1);
        held = buttons;
    }
}

void Sys_SendKeyEvents(void) { VID_ProcessEvents(); }

void IN_Init(void) {}
void IN_Shutdown(void) {}
void IN_Commands(void) {}
void IN_Accumulate(void) {}
void IN_ModeChanged(void) {}
void IN_AddCommands(void) {}
void IN_RegisterVariables(void) { Cvar_RegisterVariable(&_windowed_mouse); }

void IN_Move(usercmd_t *cmd)
{
    float right = mouse_right * sensitivity.value, down = mouse_down * sensitivity.value;
    int look = (in_mlook.state & 1) ^ (int)m_freelook.value;

    mouse_right = mouse_down = 0;
    if ((in_strafe.state & 1) || (lookstrafe.value && look))
        cmd->sidemove += m_side.value * right;
    else
        cl.viewangles[YAW] -= m_yaw.value * right;
    if (look && (right || down)) V_StopPitchDrift();
    if (look && !(in_strafe.state & 1))
        cl.viewangles[PITCH] = qclamp(cl.viewangles[PITCH] + m_pitch.value * down, cl_minpitch.value, cl_maxpitch.value);
    else
        cmd->forwardmove -= m_forward.value * down;
}
