/* paint [PICTURE] draws, and view PICTURE ... shows PNG, JPEG, GIF and BMP files.
 *
 * Licensed under GPL-2.0-or-later. The file formats are read and written by the
 * stb libraries by Sean Barrett and others, which are in the public domain. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "kit.h"
#include "maker.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_MAX_DIMENSIONS 8192
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb_image_write.h"
#pragma GCC diagnostic pop

/* Loads a picture at w x h or smaller, keeping its shape; the rest is `behind`. */
static unsigned char *load_scaled(const char *name, int w, int h, int grow, int behind)
{
    int iw, ih, parts;
    if (!stbi_info(name, &iw, &ih, &parts) || (long long)iw * ih > 40000000) return NULL;
    unsigned char *in = stbi_load(name, &iw, &ih, &parts, 4);
    if (!in) return NULL;
    unsigned char *out = malloc(w * h * 3);
    float scale = fmaxf((float)iw / w, (float)ih / h);
    if (!grow && scale < 1) scale = 1;
    if (grow && scale < 1) scale = 1 / floorf(1 / scale); /* small ones grow by whole steps, to stay sharp */
    int ow = iw / scale, oh = ih / scale, left = (w - ow) / 2, top = (h - oh) / 2;
    if (!grow) left = top = 0;
    memset(out, behind, w * h * 3);
    for (int y = 0; y < oh && y < h; y++)
        for (int x = 0; x < ow && x < w; x++) {
            int x1 = x * scale, y1 = y * scale, x2 = (x + 1) * scale, y2 = (y + 1) * scale, n = 0, sum[3] = { 0 };
            if (x2 <= x1) x2 = x1 + 1;
            if (y2 <= y1) y2 = y1 + 1;
            for (int j = y1; j < y2 && j < ih; j++)
                for (int i = x1; i < x2 && i < iw; i++, n++) {
                    unsigned char *p = in + (j * iw + i) * 4;
                    for (int c = 0; c < 3; c++) sum[c] += (p[c] * p[3] + behind * (255 - p[3])) / 255;
                }
            for (int c = 0; c < 3 && n; c++) out[((y + top) * w + x + left) * 3 + c] = sum[c] / n;
        }
    stbi_image_free(in);
    return out;
}

unsigned char *picture_load(const char *path, int *w, int *h)
{
    int parts;
    if (!stbi_info(path, w, h, &parts) || (long long)*w * *h > 4000000) return NULL;
    return stbi_load(path, w, h, &parts, 4);
}

/* ---- view ---- */

/* 6 x 7 x 6 colours, with each pixel's error passed on to its neighbours */
static void show(unsigned char *in)
{
    static float ahead[2][(W + 2) * 3];
    static const int steps[3] = { 5, 6, 5 };
    memset(ahead, 0, sizeof ahead);
    for (int y = 0; y < H; y++) {
        float *now = ahead[y & 1], *below = ahead[~y & 1];
        memset(below, 0, sizeof ahead[0]);
        for (int x = 0; x < W; x++) {
            int level[3];
            for (int c = 0; c < 3; c++) {
                float want = in[(y * W + x) * 3 + c] + now[(x + 1) * 3 + c];
                int l = want * steps[c] / 255 + 0.5f;
                level[c] = l < 0 ? 0 : l > steps[c] ? steps[c] : l;
                float miss = want - level[c] * 255.f / steps[c];
                now[(x + 2) * 3 + c] += miss * 0.4375f;
                below[x * 3 + c] += miss * 0.1875f;
                below[(x + 1) * 3 + c] += miss * 0.3125f;
                below[(x + 2) * 3 + c] += miss * 0.0625f;
            }
            canvas[y * W + x] = level[0] * 42 + level[1] * 6 + level[2];
        }
    }
}

void play_view(void)
{
    int at = 0, fresh = 1;
    if (!kit_file) kit_fail("Usage: view PICTURE ...   (PNG, JPEG, GIF or BMP)");
    for (int i = 0; i < 252; i++) kit_colour(i, i / 42 * 51, i / 6 % 7 * 42.5f, i % 6 * 51);
    kit_colours();
    for (;;) {
        if (fresh) {
            unsigned char *in = load_scaled(kit_files[at], W, H, 1, 0);
            memset(canvas, 0, sizeof canvas);
            if (in) show(in);
            else {
                const char *name = strrchr(kit_files[at], '/');
                middle(76, name ? name + 1 : kit_files[at], 251);
                middle(98, "cannot be shown", 210);
            }
            free(in);
            fresh = 0;
        }
        kit_frame(30);
        if (hit[KEY_ESC] || hit[KEY_Q] || hit[KEY_F10]) return;
        if ((hit[KEY_RIGHT] || hit[KEY_SPACE]) && kit_files[at + 1]) { at++; fresh = 1; }
        if (hit[KEY_LEFT] && at) { at--; fresh = 1; }
    }
}

/* ---- paint ---- */

enum { PW = 272, PH = 172, PX = 44, PY = 4, COLOURS = PAINT_COLOURS, FIRST = 32, UNDO = 12 };
enum { PENCIL, BRUSH, SPRAY, LINE, RECT, OVAL, FILL, PICK, TOOLS };

static unsigned char picture[PH][PW], before[UNDO][PH][PW], shape[PH][PW];
static int undos, redos, changed;
static char path[256];

void paint_colour(int index, int i)
{
    static const unsigned char greys[8] = { 0, 36, 73, 109, 146, 182, 219, 255 };
    if (i < 8) { kit_colour(index, greys[i], greys[i], greys[i]); return; }
    /* Eight hues, from dark to pale */
    static const unsigned char hue[8][3] = { { 235, 50, 45 }, { 245, 135, 30 }, { 250, 215, 50 }, { 70, 185, 70 }, { 50, 190, 200 }, { 50, 100, 225 }, { 140, 70, 205 }, { 235, 95, 165 } };
    const unsigned char *h = hue[i % 8];
    static const float dark[4] = { 0.45f, 0.72f, 1, 1 };
    int row = i / 8 - 1;
    float d = dark[row], pale = row == 3 ? 0.6f : 0;
    kit_colour(index, h[0] * d + (255 - h[0]) * pale, h[1] * d + (255 - h[1]) * pale, h[2] * d + (255 - h[2]) * pale);
}

static void colours(void)
{
    for (int i = 0; i < COLOURS; i++) paint_colour(FIRST + i, i);
    kit_colours();
}

static int nearest(const unsigned char *p)
{
    int best = 0, least = 1 << 30;
    for (int i = 0; i < COLOURS; i++) {
        const unsigned char *c = rgb + (FIRST + i) * 3;
        int r = p[0] - c[0], g = p[1] - c[1], b = p[2] - c[2], d = r * r * 3 + g * g * 5 + b * b * 2;
        if (d < least) { least = d; best = i; }
    }
    return FIRST + best;
}

static void dot(unsigned char to[PH][PW], int x, int y, int size, int colour)
{
    int r = size / 2;
    for (int j = -r; j <= size - 1 - r; j++)
        for (int i = -r; i <= size - 1 - r; i++)
            if (x + i >= 0 && y + j >= 0 && x + i < PW && y + j < PH && (size < 4 || i * i + j * j <= r * r + 1)) to[y + j][x + i] = colour;
}

static void stroke(unsigned char to[PH][PW], int x1, int y1, int x2, int y2, int size, int colour)
{
    int n = abs(x2 - x1) > abs(y2 - y1) ? abs(x2 - x1) : abs(y2 - y1);
    for (int i = 0; i <= n; i++) dot(to, x1 + (n ? (x2 - x1) * i / n : 0), y1 + (n ? (y2 - y1) * i / n : 0), size, colour);
}

static void round_shape(unsigned char to[PH][PW], int x1, int y1, int x2, int y2, int size, int colour)
{
    float cx = (x1 + x2) / 2.f, cy = (y1 + y2) / 2.f, rx = abs(x2 - x1) / 2.f, ry = abs(y2 - y1) / 2.f;
    int n = (rx + ry) * 4 + 8;
    for (int i = 0; i < n; i++) dot(to, roundf(cx + rx * cosf(i * 6.2831853f / n)), roundf(cy + ry * sinf(i * 6.2831853f / n)), size, colour);
}

static void fill(int x, int y, int colour)
{
    static int stack[PW * PH];
    int old = picture[y][x], n = 0;
    if (old == colour) return;
    picture[y][x] = colour;
    stack[n++] = y * PW + x;
    while (n) {
        int at = stack[--n], ax = at % PW, ay = at / PW;
        for (int d = 0; d < 4; d++) {
            int tx = ax + (d == 0) - (d == 1), ty = ay + (d == 2) - (d == 3);
            if (tx >= 0 && ty >= 0 && tx < PW && ty < PH && picture[ty][tx] == old) { picture[ty][tx] = colour; stack[n++] = ty * PW + tx; }
        }
    }
}

static void remember(void)
{
    if (undos == UNDO) memmove(before[0], before[1], sizeof before[0] * --undos);
    memcpy(before[undos++], picture, sizeof picture);
    redos = 0;
    changed = 1;
}

static void step_back(int way) /* swaps with the kept copy, so it works both ways */
{
    if (way < 0 ? !undos : !redos) return;
    if (way < 0) { undos--; redos++; }
    memcpy(shape, picture, sizeof shape);
    memcpy(picture, before[undos], sizeof picture);
    memcpy(before[undos], shape, sizeof shape);
    if (way > 0) { undos++; redos--; }
    changed = 1;
}

static int keep(void)
{
    char fresh[300];
    unsigned char *out = malloc(PW * PH * 3);
    for (int i = 0; i < PW * PH; i++) memcpy(out + i * 3, rgb + picture[i / PW][i % PW] * 3, 3);
    snprintf(fresh, sizeof fresh, "%s.new", path);
    int ok = stbi_write_png(fresh, PW, PH, 3, out, PW * 3) && !rename(fresh, path);
    free(out);
    if (ok) changed = 0;
    return ok;
}

void play_paint(void)
{
    static const char *const names[TOOLS] = { "Pencil", "Brush", "Spray", "Line", "Box", "Oval", "Fill", "Pick" };
    static const short keys[TOOLS] = { KEY_P, KEY_B, KEY_S, KEY_L, KEY_R, KEY_O, KEY_F, KEY_K };
    static const char *const pointer[] = { "#", "##", "#w#", "#ww#", "#www#", "#wwww#", "#ww###", "##w#", "# #w#", "   #" };
    int tool = PENCIL, colour = FIRST, size = 3, x0 = 0, y0 = 0, lx = 0, ly = 0, drawing = 0, asking = 0, was = 0, grid;
    char words[80], said[80] = "";

    colours();
    memset(picture, FIRST + 7, sizeof picture);
    if (kit_file) {
        snprintf(path, sizeof path, "%s", kit_file);
        struct stat there;
        if (!stat(path, &there)) {
            unsigned char *in = load_scaled(path, PW, PH, 0, 255);
            if (!in) kit_fail("paint: this file is not a picture it knows");
            for (int i = 0; i < PW * PH; i++) picture[i / PW][i % PW] = nearest(in + i * 3);
            free(in);
        }
        char *dot = strrchr(path, '.');
        if (!dot || strcasecmp(dot, ".png")) { /* it writes PNG, so do not overwrite other kinds */
            size_t n = dot && dot > strrchr(path, '/') ? (size_t)(dot - path) : strlen(path);
            snprintf(path + n, sizeof path - n, ".png");
        }
    } else for (int n = 1; n < 1000; n++) {
        struct stat there;
        snprintf(path, sizeof path, "/mnt/pictures/picture%d.png", n);
        if (stat(path, &there)) break;
    }
    mkdir("/mnt/pictures", 0755);
    /* The game maker's sprites are 16 x 16 parts of one picture: G shows where they are. */
    grid = kit_file && strstr(kit_file, "sprites.png");
    mouse_x = W / 2;
    mouse_y = H / 2;

    for (;;) {
        kit_frame(50);
        int control = held[KEY_LEFTCTRL] || held[KEY_RIGHTCTRL], any = 0;
        for (int i = 0; i < 768; i++) any |= hit[i];
        if (any) said[0] = 0;
        /* The arrow keys and Space do for a mouse. */
        int fast = held[KEY_LEFTSHIFT] ? 4 : 1;
        mouse_x += (held[KEY_RIGHT] - held[KEY_LEFT]) * fast;
        mouse_y += (held[KEY_DOWN] - held[KEY_UP]) * fast;
        mouse_x = mouse_x < 0 ? 0 : mouse_x > W - 1 ? W - 1 : mouse_x;
        mouse_y = mouse_y < 0 ? 0 : mouse_y > H - 1 ? H - 1 : mouse_y;
        int down = mouse_buttons & 1 || held[KEY_SPACE], x = mouse_x - PX, y = mouse_y - PY, inside = x >= 0 && y >= 0 && x < PW && y < PH;

        if (asking) {
            if (hit[KEY_N] || (hit[KEY_Y] && keep())) return;
            if (any) asking = 0;
        } else if (hit[KEY_ESC] || hit[KEY_F10]) {
            if (!changed) return;
            asking = 1;
        } else if (control) {
            if (hit[KEY_S]) snprintf(said, sizeof said, keep() ? "Saved as %.60s" : "Could not save %.50s", path);
            if (hit[KEY_Z]) step_back(-1);
            if (hit[KEY_Y]) step_back(1);
        } else {
            for (int i = 0; i < TOOLS; i++) if (hit[keys[i]]) tool = i;
            if (hit[KEY_U]) step_back(-1);
            if (hit[KEY_G]) grid = !grid;
            if (hit[KEY_LEFTBRACE] && size > 1) size--;
            if (hit[KEY_RIGHTBRACE] && size < 24) size++;
        }

        if (down && !was && !inside) { /* the buttons and colours */
            if (mouse_x < PX - 2 && mouse_y >= PY && mouse_y < PY + TOOLS * 14) tool = (mouse_y - PY) / 14;
            if (mouse_x < PX - 2 && mouse_y >= 120 && mouse_y < 132) size = mouse_x < 20 ? size - (size > 1) : size + (size < 24);
            if (mouse_x < PX - 2 && mouse_y >= 136 && mouse_y < 148) step_back(-1);
            if (mouse_x < PX - 2 && mouse_y >= 150 && mouse_y < 162) snprintf(said, sizeof said, keep() ? "Saved as %.60s" : "Could not save %.50s", path);
            if (mouse_y >= 180 && mouse_x >= PX && mouse_x < PX + 20 * 13) colour = FIRST + (mouse_x - PX) / 13 + (mouse_y >= 190 ? 20 : 0);
        }
        if (down && !was && inside) {
            if (tool == PICK) colour = picture[y][x];
            else {
                remember();
                drawing = 1;
                x0 = lx = x;
                y0 = ly = y;
                if (tool == FILL) { fill(x, y, colour); drawing = 0; }
            }
        }
        if (drawing && down) {
            if (tool == PENCIL) stroke(picture, lx, ly, x, y, 1, colour);
            if (tool == BRUSH) stroke(picture, lx, ly, x, y, size + 1, colour);
            if (tool == SPRAY) for (int i = 0; i < size * 3; i++) {
                float a = kit_random(628) / 100.f, r = kit_random(100) / 100.f * (size * 2 + 2);
                dot(picture, x + cosf(a) * r, y + sinf(a) * r, 1, colour);
            }
            lx = x;
            ly = y;
        }
        unsigned char (*to)[PW] = picture;
        if (drawing && down) { memcpy(shape, picture, sizeof shape); to = shape; }
        if (drawing && tool >= LINE && tool <= OVAL) {
            if (tool == LINE) stroke(to, x0, y0, lx, ly, size, colour);
            if (tool == RECT) {
                stroke(to, x0, y0, lx, y0, size, colour); stroke(to, lx, y0, lx, ly, size, colour);
                stroke(to, lx, ly, x0, ly, size, colour); stroke(to, x0, ly, x0, y0, size, colour);
            }
            if (tool == OVAL) round_shape(to, x0, y0, lx, ly, size, colour);
        }
        if (!down) drawing = 0;
        was = down;

        memset(canvas, NAVY, sizeof canvas);
        for (int j = 0; j < PH; j++) memcpy(canvas + (PY + j) * W + PX, to[j], PW);
        if (grid) {
            for (int j = 0; j < PH / 16 * 16; j++)
                for (int i = j % 16 ? 15 : 0; i < PW; i += j % 16 ? 16 : 2) if ((i + j) % 2 || !(j % 16)) canvas[(PY + j) * W + PX + i] = FIRST + 4;
            if (inside && y < PH / 16 * 16) {
                snprintf(words, sizeof words, "No %d", y / 16 * (PW / 16) + x / 16 + 1);
                small(4, 166, words, YELLOW);
            }
        }
        for (int i = 0; i < TOOLS; i++) {
            box(2, PY + i * 14, 39, 12, i == tool ? BLUE : DARK);
            small(4, PY + 2 + i * 14, names[i], i == tool ? WHITE : GREY);
        }
        box(2, 120, 39, 12, DARK);
        snprintf(words, sizeof words, "- %2d +", size);
        small(4, 122, words, WHITE);
        box(2, 136, 39, 12, DARK);
        small(4, 138, "Undo", undos ? WHITE : GREY);
        box(2, 150, 39, 12, DARK);
        small(4, 152, "Save", changed ? WHITE : GREY);
        box(8, 180, 26, 17, WHITE);
        box(9, 181, 24, 15, colour);
        for (int i = 0; i < COLOURS; i++) box(PX + i % 20 * 13, 180 + i / 20 * 9, 12, 8, FIRST + i);
        if (asking || said[0]) {
            box(PX, 176, PW, 24, NAVY);
            small(PX + 2, 184, asking ? "Keep this picture? Y keeps, N drops it." : said, YELLOW);
        }
        for (int j = 0; j < 10; j++)
            for (int i = 0; pointer[j][i]; i++)
                if (pointer[j][i] != ' ' && mouse_x + i < W && mouse_y + j < H) canvas[(mouse_y + j) * W + mouse_x + i] = pointer[j][i] == '#' ? BLACK : WHITE;
    }
}
