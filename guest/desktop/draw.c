/* Drawing for the PicOS desktop: shapes, letters, icons and backgrounds.
 *
 * Licensed under GPL-2.0-or-later. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../screen/screen.h"
#include "artwork.h"
#include "desktop.h"
#include "font_6x10.h" /* from the Linux kernel */

unsigned char scene[SW * SH] __attribute__((aligned(4)));
unsigned char colours[768] = {
    14, 14, 28, 190, 60, 72, 58, 158, 92, 232, 146, 48, 48, 38, 88, 124, 56, 112, 44, 150, 176, 190, 206, 236,
    88, 98, 146, 238, 112, 104, 128, 222, 134, 255, 236, 190, 130, 152, 208, 218, 162, 194, 128, 228, 238, 244, 246, 255 };

static int left, top, right = SW, bottom = SH; /* where drawing is allowed */

void clip(int x, int y, int w, int h)
{
    left = x < 0 ? 0 : x;
    top = y < 0 ? 0 : y;
    right = x + w > SW ? SW : x + w;
    bottom = y + h > SH ? SH : y + h;
}

void clip_none(void) { clip(0, 0, SW, SH); }

void fill(int x, int y, int w, int h, int colour)
{
    int x2 = x + w > right ? right : x + w, y2 = y + h > bottom ? bottom : y + h;
    if (x < left) x = left;
    if (y < top) y = top;
    for (; y < y2 && x < x2; y++) memset(scene + y * SW + x, colour, x2 - x);
}

void frame(int x, int y, int w, int h, int light, int dark)
{
    fill(x, y, w, 1, light);
    fill(x, y, 1, h, light);
    fill(x, y + h - 1, w, 1, dark);
    fill(x + w - 1, y, 1, h, dark);
}

static void glyph(int x, int y, const unsigned char *shape, int w, int h, int front, int back)
{
    if (x >= right || y >= bottom || x + w <= left || y + h <= top) return;
    int whole = x >= left && x + w <= right;
    for (int row = 0; row < h; row++) {
        if (y + row < top || y + row >= bottom) continue;
        unsigned char *to = scene + (y + row) * SW + x;
        int bits = shape[row];
        if (back == CLEAR && !bits) continue;
        for (int col = 0; col < w; col++, bits <<= 1) {
            if (!whole && (x + col < left || x + col >= right)) continue;
            if (bits & 128) to[col] = front;
            else if (back != CLEAR) to[col] = back;
        }
    }
}

void letter(int x, int y, int ch, int front, int back) { glyph(x, y, screen_font() + (ch & 255) * 32, 8, 16, front, back); }
void small_letter(int x, int y, int ch, int front, int back) { glyph(x, y, font_6x10 + (ch & 255) * 10, 6, 10, front, back); }

/* ---- Letters: the screen's fonts have the 256 of the first PCs ---- */

static const unsigned short high[128] = {
    0xC7, 0xFC, 0xE9, 0xE2, 0xE4, 0xE0, 0xE5, 0xE7, 0xEA, 0xEB, 0xE8, 0xEF, 0xEE, 0xEC, 0xC4, 0xC5,
    0xC9, 0xE6, 0xC6, 0xF4, 0xF6, 0xF2, 0xFB, 0xF9, 0xFF, 0xD6, 0xDC, 0xA2, 0xA3, 0xA5, 0x20A7, 0x192,
    0xE1, 0xED, 0xF3, 0xFA, 0xF1, 0xD1, 0xAA, 0xBA, 0xBF, 0x2310, 0xAC, 0xBD, 0xBC, 0xA1, 0xAB, 0xBB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x3B1, 0xDF, 0x393, 0x3C0, 0x3A3, 0x3C3, 0xB5, 0x3C4, 0x3A6, 0x398, 0x3A9, 0x3B4, 0x221E, 0x3C6, 0x3B5, 0x2229,
    0x2261, 0xB1, 0x2265, 0x2264, 0x2320, 0x2321, 0xF7, 0x2248, 0xB0, 0x2219, 0xB7, 0x221A, 0x207F, 0xB2, 0x25A0, 0xA0 };

int from_font(int ch) { return ch < 128 ? ch : high[ch & 127]; }

int to_font(int u)
{
    static const unsigned short others[][2] = {
        { 0x2190, 27 }, { 0x2191, 24 }, { 0x2192, 26 }, { 0x2193, 25 }, { 0x25B2, 30 }, { 0x25BC, 31 }, { 0x25B6, 16 }, { 0x25BA, 16 },
        { 0x25C0, 17 }, { 0x25C4, 17 }, { 0x2022, 7 }, { 0x25CF, 7 }, { 0x25CB, 9 }, { 0x2666, 4 }, { 0x25C6, 4 }, { 0x2665, 3 }, { 0x2663, 5 },
        { 0x2660, 6 }, { 0x266A, 13 }, { 0x266B, 14 }, { 0x263A, 1 }, { 0x2592, 177 } };
    if (u >= 0 && u < 128) return u;
    for (int i = 0; i < 128; i++) if (high[i] == u) return i + 128;
    for (unsigned i = 0; i < sizeof others / sizeof *others; i++) if (others[i][0] == u) return others[i][1];
    return -1;
}

int next_letter(const char **text)
{
    const unsigned char *s = (const unsigned char *)*text;
    int more = *s >= 0xF0 && *s < 0xF8 ? 3 : *s >= 0xE0 && *s < 0xF0 ? 2 : *s >= 0xC2 && *s < 0xE0 ? 1 : 0, u = *s;
    if (!u) return 0;
    if (more) {
        u &= 0x3F >> more;
        for (int i = 1; i <= more; i++) {
            if ((s[i] & 0xC0) != 0x80) { *text += 1; return 0xFFFD; }
            u = u << 6 | (s[i] & 0x3F);
        }
    } else if (u >= 128) u = 0xFFFD;
    *text += 1 + more;
    return u;
}

int to_utf8(int u, char *out)
{
    int n = 0;
    if (u < 0x80) out[n++] = u;
    else if (u < 0x800) { out[n++] = 0xC0 | u >> 6; out[n++] = 0x80 | (u & 63); }
    else if (u < 0x10000) { out[n++] = 0xE0 | u >> 12; out[n++] = 0x80 | (u >> 6 & 63); out[n++] = 0x80 | (u & 63); }
    else { out[n++] = 0xF0 | u >> 18; out[n++] = 0x80 | (u >> 12 & 63); out[n++] = 0x80 | (u >> 6 & 63); out[n++] = 0x80 | (u & 63); }
    out[n] = 0;
    return n;
}

int width_of(const char *text)
{
    int n = 0;
    while (next_letter(&text)) n += 8;
    return n;
}

void print_within(int x, int y, int w, const char *text, int colour)
{
    int room = w / 8, u, cut = width_of(text) / 8 > room;
    for (int i = 0; i < room && (u = next_letter(&text)); i++, x += 8) {
        int ch = to_font(u);
        letter(x, y, cut && i >= room - 2 ? '.' : ch < 0 ? '?' : ch, colour, CLEAR);
    }
}

void print(int x, int y, const char *text, int colour) { print_within(x, y, SW * 2, text, colour); }

void button(int x, int y, int w, int h, const char *label, int down)
{
    fill(x, y, w, h, down ? SKY : SNOW);
    frame(x, y, w, h, down ? SLATE : WHITE, down ? WHITE : SLATE);
    print(x + (w - width_of(label)) / 2 + down, y + (h - 16) / 2 + down, label, BLACK);
}

/* ---- Icons: a hexadecimal digit is a colour ---- */

static const char *const icons[ICONS][16] = {
    [I_FOLDER] = { "................", "................", "..33333.........", ".3bbbbb3........", ".3bbbbbb333333..", ".3bbbbbbbbbbbb3.", ".33333333333333.",
        ".3bbbbbbbbbbbb3.", ".3bbbbbbbbbbbb3.", ".3bbbbbbbbbbbb3.", ".3bbbbbbbbbbbb3.", ".3bbbbbbbbbbbb3.", ".3bbbbbbbbbbbb3.", ".33333333333333.", "................", "................" },
    [I_PAGE] = { "..8888888888....", "..8fffffff888...", "..8fffffff8f88..", "..8fffffff8888..", "..8ffffffffff8..", "..8f88888888f8..", "..8ffffffffff8..",
        "..8f88888888f8..", "..8ffffffffff8..", "..8f88888888f8..", "..8ffffffffff8..", "..8f888888fff8..", "..8ffffffffff8..", "..8ffffffffff8..", "..888888888888..", "................" },
    [I_TERMINAL] = { "................", ".77777777777777.", ".7cccccccccccc7.", ".70000000000007.", ".70a00000000007.", ".700a0000000007.", ".7000a000000007.",
        ".700a0000000007.", ".70a00ffff00007.", ".70000000000007.", ".70000000000007.", ".70000000000007.", ".77777777777777.", "................", "................", "................" },
    [I_PAINT] = { "................", ".....33333......", "...33bbbbb33....", "..3bbb11bbbb3...", ".3baabb1bbccb3..", ".3baabbbbbccbb3.", ".3bbbbbbbbbbbb3.",
        ".3bb99bbbbb333..", ".3bb99bbbb3.....", "..3bbbbbbb3.....", "..3bbb66bbb3....", "...3bb66bbbb3...", "....33bbbbb3....", "......33333.....", "................", "................" },
    [I_PENGUIN] = { ".....000000.....", "....00000000....", "...0000000000...", "...00ff00ff00...", "...00f0ff0f00...", "...00ff33ff00...", "....00333300....",
        "...0000330000...", "..000ffffff000..", ".000ffffffff000.", ".000ffffffff000.", ".000ffffffff000.", "..00ffffffff00..", "...00ffffff00...", "..3333.00.3333..", "................" },
    [I_GEAR] = { "................", "......8888......", "..88..8888..88..", ".88888888888888.", "..888888888888..", "...8888008888...", ".8888800008888..",
        ".88880000008888.", ".88880000008888.", ".8888800008888..", "...8888008888...", "..888888888888..", ".88888888888888.", "..88..8888..88..", "......8888......", "................" },
    [I_SUMS] = { "..888888888888..", "..877777777778..", "..87aaaaaaaa78..", "..87aaaaaaaa78..", "..877777777778..", "..87ff7ff79978..", "..87ff7ff79978..",
        "..877777777778..", "..87ff7ff73378..", "..87ff7ff73378..", "..877777777778..", "..87ff7ff73378..", "..87ff7ff73378..", "..877777777778..", "..888888888888..", "................" },
    [I_MUSIC] = { "................", "......dddddddd..", "......dddddddd..", "......d......d..", "......d......d..", "......d......d..", "......d......d..",
        "......d......d..", "......d......d..", "...dddd...dddd..", "..ddddd..ddddd..", "..ddddd..ddddd..", "...ddd....ddd...", "................", "................", "................" },
    [I_PICTURE] = { "................", ".88888888888888.", ".8eeeeeeeeeeee8.", ".8eeeeeeeebbee8.", ".8eeeeeeeebbee8.", ".8eee2eeeeeeee8.", ".8ee222eeeeeee8.",
        ".8e22222ee2eee8.", ".8222222222222e8", ".82222222222228.", ".82222222222228.", ".82222222222228.", ".88888888888888.", "................", "................", "................" },
    [I_GAME] = { "................", "................", "................", "...5555555555...", "..5dddddddddd5..", ".5ddfddddddadd5.", ".5dfffdddd9ddb5.",
        ".5ddfddddddcdd5.", ".5dddddddddddd5.", ".5ddd555555ddd5.", ".5dd5......5dd5.", "..55........55..", "................", "................", "................", "................" },
    [I_TABLE] = { "................", ".88888888888888.", ".82222222222228.", ".88888888888888.", ".82ff8fff8fff28.", ".88888888888888.", ".82ff8fff8fff28.",
        ".88888888888888.", ".82ff8fff8fff28.", ".88888888888888.", ".82ff8fff8fff28.", ".88888888888888.", "................", "................", "................", "................" },
};

void icon(int x, int y, int which, int size)
{
    for (int row = 0; row < 16; row++)
        for (int col = 0; col < 16; col++) {
            int c = icons[which][row][col];
            if (c != '.') fill(x + col * size, y + row * size, size, size, c <= '9' ? c - '0' : c - 'a' + 10);
        }
}

/* ---- Backgrounds ---- */

const char *const wallpapers[] = { "Penguin", "Northern lights", "Snowfall", "Plain", NULL };

static int mixed(int x, int y, float share) /* 1 for that share of the pixels, evenly spread */
{
    static const unsigned char order[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    return share * 16 > order[y & 3][x & 3] + 0.5f;
}

/* The waves only change from column to column. Working them out for every pixel took seconds in the browser. */
struct column { int hill; float edge, deep, glow; };

static void make_columns(struct column *c)
{
    for (int x = 0; x < SW; x++, c++) {
        c->hill = 372 + 14 * sinf(x * 0.011f) + 6 * sinf(x * 0.031f + 1);
        c->edge = 90 + 40 * sinf(x * 0.012f) + 18 * sinf(x * 0.037f + 2);
        c->deep = 110 + 40 * sinf(x * 0.021f + 1);
        c->glow = 0.55f + 0.3f * sinf(x * 0.09f + sinf(x * 0.02f) * 3);
    }
}

static void snow_ground(unsigned char *at, int x, int y, int hill)
{
    if (y >= hill) *at = mixed(x / 2, y / 2, (y - hill) / 160.f) ? SKY : SNOW;
}

void wallpaper(int which)
{
    static unsigned char kept[SW * SH];
    static int made = -1;
    static struct column columns[SW];
    if (which != made) {
        srand(23);
        make_columns(columns);
        for (int y = 0; y < SH; y++)
            for (int x = 0; x < SW; x++) {
                unsigned char *at = &kept[y * SW + x];
                if (which == 0) {
                    int i = (y / 3 > 149 ? 149 : y / 3) * 214 + x / 3;
                    *at = i & 1 ? artwork[i / 2] >> 4 : artwork[i / 2] & 15;
                } else if (which == 1) {
                    float edge = columns[x].edge, deep = columns[x].deep;
                    float glow = y < edge ? 1 - (edge - y) / 24 : 1 - (y - edge) / deep;
                    glow *= columns[x].glow;
                    *at = mixed(x / 2, y / 2, y / 700.f) ? NAVY : BLACK;
                    if (rand() % 900 == 0) *at = rand() % 2 ? WHITE : SLATE;
                    if (glow > 0 && mixed(x / 2, y / 2, glow)) *at = y > edge + deep * 0.45f ? PLUM : y > edge + deep * 0.2f ? TEAL : LIME;
                    snow_ground(at, x, y, columns[x].hill);
                } else if (which == 2) {
                    *at = mixed(x / 2, y / 2, y / 420.f) ? SKY : SLATE;
                    snow_ground(at, x, y, columns[x].hill);
                } else *at = NAVY;
            }
        for (int i = 0; which == 2 && i < 420; i++) {
            int x = rand() % (SW - 3), y = rand() % (SH - 3), size = 1 + rand() % 3;
            for (int j = 0; j < size * size; j++) kept[(y + j / size) * SW + x + j % size] = WHITE;
        }
        made = which;
    }
    memcpy(scene, kept, sizeof kept);
}
