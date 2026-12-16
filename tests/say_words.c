/* SPDX-License-Identifier: GPL-3.0-only */
/* VERBATIM's chip on a computer: say words (by number, or all of them) into a WAV (44.1 kHz, stereo), and check that
 * no word clips the chip's output or the limiter.
 *   cc -O2 -DDINGHY_HOST -Ifirmware/gen -Ifirmware/src -o build/host/say tests/say_words.c
 *   build/host/say out.wav [word ...]          (no words: every word, one after another)  */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static volatile uint32_t clk_run, clk_tick;
#include "verbatim.h"

static void wav_header(FILE *f, uint32_t frames)
{
    uint32_t bytes = frames * 4u, v;
    fwrite("RIFF", 1, 4, f); v = 36 + bytes; fwrite(&v, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    v = 16; fwrite(&v, 4, 1, f); uint16_t s = 1; fwrite(&s, 2, 1, f); s = 2; fwrite(&s, 2, 1, f);
    v = 44100; fwrite(&v, 4, 1, f); v = 44100 * 4; fwrite(&v, 4, 1, f); s = 4; fwrite(&s, 2, 1, f); s = 16; fwrite(&s, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f);
}
static int32_t buf[2 * 256];
static uint32_t total;
static int32_t peak;
static void run(FILE *f, uint32_t frames)
{
    while (frames) {
        uint32_t n = frames < 256u ? frames : 256u;
        memset(buf, 0, sizeof buf);
        verbatim_block(buf, n);
        for (uint32_t i = 0; i < 2u * n; i++) {
            int32_t v = buf[i];
            if (v > peak) peak = v;
            if (-v > peak) peak = -v;
            int16_t o = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            fwrite(&o, 2, 1, f);
        }
        total += n;
        frames -= n;
    }
}
int main(int argc, char **argv)
{
    FILE *f = fopen(argc > 1 ? argv[1] : "say.wav", "wb");
    int report = argc > 2 && !strcmp(argv[2], "report");
    wav_header(f, 0);
    rev_mix_q15 = 0; echo_mix_q15 = 0; echo_fb_q15 = 0;
    uint32_t nw = argc > 2 && !report ? (uint32_t)(argc - 2) : NWORDS, worst = 0, worst_w = 0;
    for (uint32_t i = 0; i < nw; i++) {
        uint32_t w = argc > 2 && !report ? (uint32_t)atoi(argv[2 + i]) : i, t = 0;
        ev_send(EV_SAY, w, 0);
        run(f, 64);
        while (voice_busy && t < 44100u * 3u) { run(f, 256); t += 256; }
        run(f, 4410);
        if (report) printf("%u\t%s\t%.3f\t%d\n", w, word_names + word_name_off[w], t / 44100.0, peak);
        if ((uint32_t)peak > worst) { worst = (uint32_t)peak; worst_w = w; }
        peak = 0;
    }
    fseek(f, 0, SEEK_SET);
    wav_header(f, total);
    fclose(f);
    printf("%u words, %.1f s, loudest %u (word %u %s)\n", nw, total / 44100.0, worst, worst_w, word_names + word_name_off[worst_w]);
    return 0;
}
