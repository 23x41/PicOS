/* The player for home-made games: Lua, with a few words for pictures, sound and keys.
 * What they mean to someone who makes a game is in guide.txt.
 *
 * Games come from strangers as cartridges, so Lua gets no files, programs or compiled code,
 * 32 MB of memory, and is stopped when it no longer gets to its next picture.
 *
 * Licensed under GPL-2.0-or-later. */
#include <ctype.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../screen/audio.h"
#include "../screen/screen.h"
#include "kit.h"
#include "maker.h"
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"

/* The palette: 16 named colours, Paint's own 40, a cube for other pictures, and 20 that a game mixes itself */
enum { PAINTS = 16, CUBE = PAINTS + PAINT_COLOURS, MIXED = CUBE + 6 * 6 * 5, TILE = 16, MEMORY = 32 << 20, PATIENCE = 5 };

static const char *report; /* where the editor wants to read what went wrong; NULL when just playing */
static char printed[200], best_name[16];
static short *sheet;       /* colours of the sprites; -1 is see-through */
static int sheet_w, sheet_h, mixed;
static size_t used;
static time_t frame_began;

static time_t now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec;
}

/* ---- Leaving ---- */

static void tell_editor(const char *wrong)
{
    FILE *f = report ? fopen(report, "w") : NULL;
    if (!f) return;
    fprintf(f, "%c%s\n", wrong ? 'E' : 'P', wrong ? wrong : printed);
    fclose(f);
}

static void leave(const char *wrong)
{
    alarm(0);
    tell_editor(wrong);
    if (wrong && !report) { /* nobody else would show it */
        char line[50];
        kit_mixer = NULL;
        memset(hit, 0, sizeof hit);
        while (!hit[KEY_ENTER] && !hit[KEY_ESC] && !hit[KEY_F10]) {
            box(4, 40, W - 8, 120, NAVY);
            middle(48, "This game has a mistake", YELLOW);
            size_t at = 0, length = strlen(wrong);
            for (int y = 74; y < 130 && at < length; y += 10, at += strlen(line)) {
                snprintf(line, sizeof line, "%s", wrong + at);
                for (char *c = line; *c; c++) if (*c == '\n') *c = ' ';
                small(12, y, line, WHITE);
            }
            middle(138, "Enter goes back", GREY);
            kit_frame(30);
        }
    }
    audio_close();
    exit(wrong != NULL);
}

static void stuck(int sig) /* inside one long call, where the hook below never runs */
{
    screen_close();
    tell_editor("game.lua: this game got stuck");
    _exit(1);
}

static void watch(lua_State *L, lua_Debug *at)
{
    char wrong[120];
    if (now() - frame_began <= PATIENCE) return;
    lua_getinfo(L, "Sl", at);
    snprintf(wrong, sizeof wrong, "%s:%d: this goes on and on, so the next picture never comes", at->short_src, at->currentline);
    leave(wrong);
}

static void *memory(void *data, void *old, size_t before, size_t size)
{
    if (!old) before = 0;
    if (size > before && used + size - before > MEMORY) return NULL;
    void *new = NULL;
    if (!size) free(old);
    else if (!(new = realloc(old, size))) return NULL;
    used += size - before;
    return new;
}

/* ---- Pictures ---- */

static int nearest(const unsigned char *p)
{
    static struct { unsigned key; int best; } known[4096]; /* pictures repeat their colours */
    unsigned key = 1u << 24 | p[0] << 16 | p[1] << 8 | p[2], at = key * 2654435761u >> 20;
    if (known[at].key == key) return known[at].best;
    int best = 0, least = 1 << 30;
    for (int i = 0; i < MIXED; i++) {
        int r = p[0] - rgb[i * 3], g = p[1] - rgb[i * 3 + 1], b = p[2] - rgb[i * 3 + 2], d = r * r * 3 + g * g * 5 + b * b * 2;
        if (d < least) { least = d; best = i; }
    }
    known[at].key = key;
    return known[at].best = best;
}

static void colours(void)
{
    kit_colour(13, 140, 90, 50);
    kit_colour(14, 150, 210, 245);
    kit_colour(15, 30, 110, 60);
    for (int i = 0; i < PAINT_COLOURS; i++) paint_colour(PAINTS + i, i);
    for (int i = 0; i < 180; i++) kit_colour(CUBE + i, i / 30 * 51, i / 5 % 6 * 51, i % 5 * 63.75f);
    kit_colours();
}

/* The colour in the sheet's top left corner is see-through, as Paint has no other way to say so. */
static void load_sprites(const char *name)
{
    unsigned char *in = picture_load(name, &sheet_w, &sheet_h);
    if (!in || sheet_w > 2048 || sheet_h > 2048 || !(sheet = malloc(sheet_w * sheet_h * sizeof *sheet))) {
        sheet_w = sheet_h = 0;
        free(in);
        return;
    }
    for (int i = 0; i < sheet_w * sheet_h; i++) sheet[i] = in[i * 4 + 3] < 128 || !memcmp(in + i * 4, in, 3) ? -1 : nearest(in + i * 4);
    free(in);
}

static int whole(lua_State *L, int arg) /* a number for the screen; far outside is as good as any */
{
    double v = floor(luaL_checknumber(L, arg));
    return v > 9999 ? 9999 : v > -9999 ? v : -9999; /* also for "not a number" */
}

static int colour(lua_State *L, int arg)
{
    int c = luaL_optinteger(L, arg, WHITE);
    return luaL_argcheck(L, c >= 0 && c < 256, arg, "there is no such colour"), c;
}

static void dot(int x, int y, int c) { if (x >= 0 && y >= 0 && x < W && y < H) canvas[y * W + x] = c; }

static int l_clear(lua_State *L) { memset(canvas, lua_isnoneornil(L, 1) ? BLACK : colour(L, 1), sizeof canvas); return 0; }
static int l_dot(lua_State *L) { dot(whole(L, 1), whole(L, 2), colour(L, 3)); return 0; }
static int l_box(lua_State *L) { box(whole(L, 1), whole(L, 2), whole(L, 3), whole(L, 4), colour(L, 5)); return 0; }

static int l_frame(lua_State *L)
{
    int x = whole(L, 1), y = whole(L, 2), w = whole(L, 3), h = whole(L, 4), c = colour(L, 5);
    if (w < 1 || h < 1) return 0;
    box(x, y, w, 1, c);
    box(x, y + h - 1, w, 1, c);
    box(x, y, 1, h, c);
    box(x + w - 1, y, 1, h, c);
    return 0;
}

static int l_line(lua_State *L)
{
    int x1 = whole(L, 1), y1 = whole(L, 2), x2 = whole(L, 3), y2 = whole(L, 4), c = colour(L, 5);
    int n = abs(x2 - x1) > abs(y2 - y1) ? abs(x2 - x1) : abs(y2 - y1);
    for (int i = 0; i <= n; i++) dot(x1 + (n ? lroundf((float)(x2 - x1) * i / n) : 0), y1 + (n ? lroundf((float)(y2 - y1) * i / n) : 0), c);
    return 0;
}

static int l_circle(lua_State *L)
{
    int x = whole(L, 1), y = whole(L, 2), r = whole(L, 3), c = colour(L, 4);
    for (int j = -r; j <= r; j++) {
        int half = sqrtf((r + 0.5f) * (r + 0.5f) - j * j);
        if (y + j >= 0 && y + j < H) box(x - half, y + j, half * 2 + 1, 1, c);
    }
    return 0;
}

static int l_sprite(lua_State *L)
{
    int n = whole(L, 1) - 1, x = whole(L, 2), y = whole(L, 3), flip = lua_toboolean(L, 4), size = lua_isnoneornil(L, 5) ? 1 : whole(L, 5);
    int across = sheet_w / TILE, down = sheet_h / TILE;
    if (!across || !down) return luaL_error(L, "there are no sprites: draw some with F3");
    if (n < 0 || n >= across * down) return luaL_error(L, "there is no sprite %d: they go from 1 to %d", n + 1, across * down);
    if (size < 1 || size > 12) return luaL_error(L, "a sprite's size goes from 1 to 12");
    const short *from = sheet + n / across * TILE * sheet_w + n % across * TILE;
    for (int j = 0; j < TILE; j++)
        for (int i = 0; i < TILE; i++) {
            int c = from[j * sheet_w + (flip ? TILE - 1 - i : i)];
            if (c < 0) continue;
            if (size == 1) dot(x + i, y + j, c);
            else box(x + i * size, y + j * size, size, size, c);
        }
    return 0;
}

static int mix(lua_State *L) /* the same mixture gives the same colour, so a game may ask each time */
{
    unsigned char want[3];
    for (int i = 0; i < 3; i++) {
        int v = whole(L, i + 1);
        want[i] = v < 0 ? 0 : v > 255 ? 255 : v;
    }
    int at = 0;
    while (at < mixed && memcmp(rgb + (MIXED + at) * 3, want, 3)) at++;
    if (at == mixed) {
        if (MIXED + mixed == 256) return luaL_error(L, "a game can mix %d colours, and this is one more", 256 - MIXED);
        memcpy(rgb + (MIXED + mixed++) * 3, want, 3);
        kit_colours();
    }
    lua_pushinteger(L, MIXED + at);
    return 1;
}

static const char *words(lua_State *L, int arg)
{
    luaL_checkany(L, arg);
    return luaL_tolstring(L, arg, NULL);
}

static int l_write(lua_State *L) { int x = whole(L, 2), y = whole(L, 3), c = colour(L, 4); text(x, y, words(L, 1), c); return 0; }
static int l_small(lua_State *L) { int x = whole(L, 2), y = whole(L, 3), c = colour(L, 4); small(x, y, words(L, 1), c); return 0; }
static int l_middle(lua_State *L) { int y = whole(L, 2), c = colour(L, 3); middle(y, words(L, 1), c); return 0; }
static int l_big(lua_State *L) { int y = whole(L, 2), c = colour(L, 3); big(y, words(L, 1), c); return 0; }

static int l_print(lua_State *L)
{
    printed[0] = 0;
    for (int i = 1, n = lua_gettop(L); i <= n; i++) {
        size_t at = strlen(printed);
        snprintf(printed + at, sizeof printed - at, "%s%s", i > 1 ? "  " : "", luaL_tolstring(L, i, NULL));
        lua_pop(L, 1);
    }
    return 0;
}

/* ---- Keys, sound and the rest ---- */

static int key_code(lua_State *L)
{
    static const struct { const char *name; int code; } keys[] = {
        { "left", KEY_LEFT }, { "right", KEY_RIGHT }, { "up", KEY_UP }, { "down", KEY_DOWN }, { "space", KEY_SPACE }, { "enter", KEY_ENTER },
        { "ctrl", KEY_LEFTCTRL }, { "shift", KEY_LEFTSHIFT }, { "tab", KEY_TAB } };
    static const char letters[] = "qwertyuiop\0\0\0\0asdfghjkl\0\0\0\0\0zxcvbnm", digits[] = "1234567890";
    const char *name = luaL_checkstring(L, 1);
    for (unsigned i = 0; i < sizeof keys / sizeof *keys; i++) if (!strcmp(name, keys[i].name)) return keys[i].code;
    if (name[0] && !name[1]) {
        const char *at = memchr(letters, name[0], sizeof letters - 1);
        if (at) return KEY_Q + (at - letters);
        if ((at = strchr(digits, name[0]))) return KEY_1 + (at - digits);
    }
    return luaL_error(L, "there is no key called \"%s\"", name);
}

static int l_key(lua_State *L) { lua_pushboolean(L, held[key_code(L)]); return 1; }
static int l_pressed(lua_State *L) { lua_pushboolean(L, hit[key_code(L)]); return 1; }

static int l_mouse(lua_State *L)
{
    lua_pushinteger(L, mouse_x);
    lua_pushinteger(L, mouse_y);
    lua_pushboolean(L, mouse_buttons & 1);
    return 3;
}

static float between(float v, float low, float high) { return v > high ? high : v > low ? v : low; }

static int l_beep(lua_State *L)
{
    static const char *const kinds[] = { "square", "noise", "soft", NULL };
    float pitch = between(luaL_checknumber(L, 1), 20, 10000), seconds = between(luaL_optnumber(L, 2, 0.1), 0.01f, 5);
    beep(luaL_checkoption(L, 4, "square", kinds), pitch, between(luaL_optnumber(L, 3, pitch), 20, 10000), seconds, 0.35f);
    return 0;
}

static int l_music(lua_State *L)
{
    song_play(lua_isnoneornil(L, 1) || lua_toboolean(L, 1));
    return 0;
}

static int l_best(lua_State *L)
{
    if (!lua_isnoneornil(L, 1)) keep_score(best_name, between(luaL_checknumber(L, 1), 0, 2e9f));
    lua_pushinteger(L, best_score(best_name));
    return 1;
}

static float side(lua_State *L, int arg, const char *name, float otherwise)
{
    lua_getfield(L, arg, name);
    if (lua_isnil(L, -1) && otherwise < 0) luaL_error(L, "touching needs things with an x and a y");
    float v = lua_isnil(L, -1) ? otherwise : luaL_checknumber(L, -1);
    lua_pop(L, 1);
    return v;
}

static int l_touching(lua_State *L) /* two tables with x and y, and w and h unless they are as large as a sprite */
{
    float at[2][4];
    for (int i = 0; i < 2; i++) {
        luaL_checktype(L, i + 1, LUA_TTABLE);
        at[i][0] = side(L, i + 1, "x", -1);
        at[i][1] = side(L, i + 1, "y", -1);
        at[i][2] = side(L, i + 1, "w", TILE);
        at[i][3] = side(L, i + 1, "h", TILE);
    }
    lua_pushboolean(L, at[0][0] < at[1][0] + at[1][2] && at[1][0] < at[0][0] + at[0][2]
                    && at[0][1] < at[1][1] + at[1][3] && at[1][1] < at[0][1] + at[0][3]);
    return 1;
}

static int l_stop(lua_State *L) { leave(NULL); return 0; }

/* ---- Playing ---- */

static void check(lua_State *L, int result)
{
    char wrong[400];
    if (result == LUA_OK) return;
    snprintf(wrong, sizeof wrong, "%s", result == LUA_ERRMEM ? "game.lua: there is no memory left (32 MB is the most)" : luaL_tolstring(L, -1, NULL));
    leave(wrong);
}

static void call(lua_State *L, const char *name, double passed)
{
    if (lua_getglobal(L, name) != LUA_TFUNCTION) { lua_pop(L, 1); return; }
    if (passed >= 0) lua_pushnumber(L, passed);
    check(L, lua_pcall(L, passed >= 0, 0, 0));
}

void game_play(const char *folder, const char *name, const char *to_editor)
{
    static const luaL_Reg libraries[] = { { "_G", luaopen_base }, { "string", luaopen_string }, { "table", luaopen_table },
        { "math", luaopen_math }, { "coroutine", luaopen_coroutine }, { "utf8", luaopen_utf8 } };
    static const char *const missing[] = { "dofile", "loadfile", "load", "collectgarbage" };
    static const luaL_Reg own[] = {
        { "clear", l_clear }, { "dot", l_dot }, { "box", l_box }, { "frame", l_frame }, { "line", l_line }, { "circle", l_circle },
        { "sprite", l_sprite }, { "colour", mix }, { "color", mix }, { "write", l_write }, { "small", l_small }, { "middle", l_middle },
        { "big", l_big }, { "print", l_print }, { "key", l_key }, { "pressed", l_pressed }, { "mouse", l_mouse }, { "beep", l_beep },
        { "music", l_music }, { "best", l_best }, { "touching", l_touching }, { "stop", l_stop } };
    static const char *const names[] = { "black", "white", "grey", "dark", "red", "orange", "yellow", "green", "cyan", "blue", "purple",
        "pink", "navy", "brown", "sky", "forest" };
    char path[400];
    int n = 0;

    report = to_editor;
    n = snprintf(best_name, sizeof best_name, "my-");
    for (; *name && n < (int)sizeof best_name - 1; name++) if (isalnum((unsigned char)*name)) best_name[n++] = *name;
    best_name[n] = 0;
    colours();
    snprintf(path, sizeof path, "%s/sprites.png", folder);
    load_sprites(path);
    snprintf(path, sizeof path, "%s/song.mod", folder);
    song_load(path);
    snprintf(path, sizeof path, "%s/game.lua", folder);
    size_t size;
    char *code = read_file(path, &size);
    if (!code) leave("game.lua: it cannot be read");

    lua_State *L = lua_newstate(memory, NULL);
    if (!L) leave("game.lua: there is no memory left");
    for (unsigned i = 0; i < sizeof libraries / sizeof *libraries; i++) {
        luaL_requiref(L, libraries[i].name, libraries[i].func, 1);
        lua_pop(L, 1);
    }
    for (unsigned i = 0; i < sizeof missing / sizeof *missing; i++) { lua_pushnil(L); lua_setglobal(L, missing[i]); }
    for (unsigned i = 0; i < sizeof own / sizeof *own; i++) lua_register(L, own[i].name, own[i].func);
    for (int i = 0; i < 16; i++) { lua_pushinteger(L, i); lua_setglobal(L, names[i]); }
    lua_getglobal(L, "math");
    lua_getfield(L, -1, "random");
    lua_setglobal(L, "random");
    lua_pop(L, 1);
    lua_pushinteger(L, GREY);
    lua_setglobal(L, "gray");
    lua_pushinteger(L, W);
    lua_setglobal(L, "WIDTH");
    lua_pushinteger(L, H);
    lua_setglobal(L, "HEIGHT");

    signal(SIGALRM, stuck);
    alarm(PATIENCE * 3);
    frame_began = now();
    lua_sethook(L, watch, LUA_MASKCOUNT, 100000);
    check(L, luaL_loadbufferx(L, code, size, "=game.lua", "t"));
    check(L, lua_pcall(L, 0, 0, 0));
    call(L, "start", -1);
    for (float passed = 0.02f; !hit[KEY_ESC] && !hit[KEY_F10]; passed = kit_frame(50)) {
        alarm(PATIENCE * 3);
        frame_began = now();
        call(L, "update", passed > 0.05f ? 0.05f : passed); /* so that nothing jumps through a wall */
        call(L, "draw", -1);
    }
    leave(NULL);
}
