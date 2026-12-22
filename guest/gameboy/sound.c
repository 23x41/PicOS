/* The Game Boy's sound chip: two square waves, a wave table and noise.
 *
 * Written for PicOS from the public hardware documentation (Pan Docs). */
#include <stdint.h>
#include <string.h>

#include "sound.h"

enum { CLOCK = 4194304 };

static uint8_t regs[0x30]; /* 0xFF10-0xFF3F */

static struct channel {
    int on, dac, length, volume, envelope_wait;
    unsigned timer, step; /* clocks into the current step, and which step */
} ch[4];

static int sweep_wait, sweep_on, sweep_from;
static unsigned lfsr, sequencer, sequencer_clocks, clock_rest;
static int filter[2]; /* takes out the constant part, as the real one's capacitor does */

static int frequency(int c) { return regs[c * 5 + 3] | (regs[c * 5 + 4] & 7) << 8; }

static int sweep_next(void)
{
    int change = sweep_from >> (regs[0] & 7);
    int to = regs[0] & 8 ? sweep_from - change : sweep_from + change;
    if (to > 2047) ch[0].on = 0;
    return to;
}

static void trigger(int c)
{
    const uint8_t *r = regs + c * 5;
    ch[c].on = ch[c].dac;
    if (!ch[c].length) ch[c].length = c == 2 ? 256 : 64;
    ch[c].timer = 0;
    ch[c].volume = r[2] >> 4;
    ch[c].envelope_wait = r[2] & 7;
    if (c == 2) ch[c].step = 0;
    if (c == 3) lfsr = 0x7FFF;
    if (c == 0) {
        sweep_from = frequency(0);
        sweep_wait = regs[0] >> 4 & 7;
        sweep_on = (regs[0] & 0x77) != 0;
        if (regs[0] & 7) sweep_next();
    }
}

void sound_reset(void)
{
    static const uint8_t start[] = {
        0x80, 0xBF, 0xF3, 0xFF, 0xBF, 0xFF, 0x3F, 0x00, 0xFF, 0xBF, 0x7F, 0xFF, 0x9F, 0xFF, 0xBF, 0xFF,
        0xFF, 0x00, 0x00, 0xBF, 0x77, 0xF3, 0xF1 };
    memset(regs, 0, sizeof regs);
    memset(ch, 0, sizeof ch);
    memcpy(regs, start, sizeof start);
}

uint8_t audio_read(uint16_t address)
{
    /* Bits that read as 1 */
    static const uint8_t ones[0x20] = {
        0x80, 0x3F, 0x00, 0xFF, 0xBF, 0xFF, 0x3F, 0x00, 0xFF, 0xBF, 0x7F, 0xFF, 0x9F, 0xFF, 0xBF, 0xFF,
        0xFF, 0x00, 0x00, 0xBF, 0x00, 0x00, 0x70, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    int r = address - 0xFF10;
    if (r < 0 || r >= 0x30) return 0xFF;
    if (r == 0x16) return (regs[r] & 0x80) | 0x70 | ch[0].on | ch[1].on << 1 | ch[2].on << 2 | ch[3].on << 3;
    return regs[r] | (r < 0x20 ? ones[r] : 0);
}

void audio_write(uint16_t address, uint8_t value)
{
    int r = address - 0xFF10, c = r / 5;
    if (r < 0 || r >= 0x30) return;
    if (r == 0x16) {
        if (!(value & 0x80)) {
            memset(regs, 0, 0x16);
            memset(ch, 0, sizeof ch);
        }
        regs[r] = value & 0x80;
        return;
    }
    if (r < 0x16 && !(regs[0x16] & 0x80)) return; /* switched off */
    regs[r] = value;
    if (r >= 0x14) return;
    switch (r % 5) {
    case 0:
        if (c == 2 && !(ch[2].dac = value >> 7)) ch[2].on = 0;
        break;
    case 1:
        ch[c].length = c == 2 ? 256 - value : 64 - (value & 63);
        break;
    case 2:
        if (c != 2 && !(ch[c].dac = (value & 0xF8) != 0)) ch[c].on = 0;
        break;
    case 4:
        if (value & 0x80) trigger(c);
        break;
    }
}

/* 512 times a second: lengths, the sweep and the envelopes take their turns. */
static void sequence(void)
{
    int c;
    if (!(sequencer & 1))
        for (c = 0; c < 4; c++)
            if ((regs[c * 5 + 4] & 0x40) && ch[c].length && !--ch[c].length) ch[c].on = 0;
    if ((sequencer & 3) == 2 && sweep_on && --sweep_wait <= 0) {
        int period = regs[0] >> 4 & 7;
        sweep_wait = period ? period : 8;
        if (period && ch[0].on) {
            int to = sweep_next();
            if (to <= 2047 && (regs[0] & 7)) {
                sweep_from = to;
                regs[3] = to;
                regs[4] = (regs[4] & ~7) | to >> 8;
                sweep_next();
            }
        }
    }
    if (sequencer == 7)
        for (c = 0; c < 4; c++) {
            int e = regs[c * 5 + 2];
            if (c == 2 || !(e & 7) || --ch[c].envelope_wait > 0) continue;
            ch[c].envelope_wait = e & 7;
            if (e & 8 && ch[c].volume < 15) ch[c].volume++;
            if (!(e & 8) && ch[c].volume > 0) ch[c].volume--;
        }
    sequencer = (sequencer + 1) & 7;
}

/* A channel's average level over the next `clocks`, from -15 to 15, times 256.
 * Averaging keeps high notes from turning into false low ones. */
static int run(int c, unsigned clocks)
{
    static const uint8_t duty[4] = { 0x01, 0x81, 0x87, 0x7E };
    struct channel *k = &ch[c];
    unsigned period, left = clocks;
    int sum = 0;

    if (!k->on) return 0;
    if (c == 3) {
        unsigned divide = regs[0x12] & 7;
        period = (divide ? divide * 16 : 8) << (regs[0x12] >> 4);
    } else {
        period = (2048 - frequency(c)) * (c == 2 ? 2 : 4);
    }
    while (left) {
        unsigned n = period > k->timer ? period - k->timer : 1;
        int level;
        if (n > left) n = left;
        if (c == 2) {
            int byte = regs[0x20 + k->step / 2], shift = regs[0x0C] >> 5 & 3;
            level = shift ? ((k->step & 1 ? byte & 15 : byte >> 4) * 2 - 15) >> (shift - 1) : 0;
        } else {
            int high = c == 3 ? !(lfsr & 1) : duty[regs[c * 5 + 1] >> 6] >> k->step & 1;
            level = high ? k->volume : -k->volume;
        }
        sum += level * (int)n;
        left -= n;
        if ((k->timer += n) >= period) {
            k->timer = 0;
            if (c == 3) {
                unsigned bit = (lfsr ^ lfsr >> 1) & 1;
                lfsr = lfsr >> 1 | bit << 14;
                if (regs[0x12] & 8) lfsr = (lfsr & ~0x40) | bit << 6;
            } else {
                k->step = (k->step + 1) & (c == 2 ? 31 : 7);
            }
        }
    }
    return sum * 256 / (int)clocks;
}

void sound_make(short *out, int frames, int rate)
{
    for (; frames--; out += 2) {
        unsigned clocks = (CLOCK + clock_rest) / rate;
        int side[2] = { 0, 0 };
        clock_rest = (CLOCK + clock_rest) % rate;
        if ((sequencer_clocks += clocks) >= CLOCK / 512) {
            sequencer_clocks -= CLOCK / 512;
            sequence();
        }
        for (int c = 0; c < 4; c++) {
            int level = run(c, clocks);
            if (regs[0x15] >> (4 + c) & 1) side[0] += level;
            if (regs[0x15] >> c & 1) side[1] += level;
        }
        side[0] *= (regs[0x14] >> 4 & 7) + 1;
        side[1] *= (regs[0x14] & 7) + 1;
        for (int s = 0; s < 2; s++) {
            int v = side[s] / 5; /* 4 channels * 15 * 256 * 8 / 5 fits in 16 bits */
            filter[s] += (v * 256 - filter[s]) / 256;
            v -= filter[s] / 256;
            out[s] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        }
    }
}
