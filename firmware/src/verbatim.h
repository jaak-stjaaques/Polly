/* SPDX-License-Identifier: GPL-3.0-only */
/* VERBATIM's sound. Everything here runs in the audio interrupt (or is set up for it by the main loop).
 *
 *   THE CHIP       a TMS5100, the Speak & Spell's speech chip, as MAME emulates it: a buzz (the chirp, a pitch period
 *                  long) or a hiss (noise) goes through a 10-stage lattice filter, the throat. Every 25 ms a FRAME sets
 *                  how loud (ENERGY), the pitch, voiced or whispered, and the ten reflection coefficients K1..K10 (the
 *                  shape of the mouth); between frames the chip slides from one to the next. Its own tables (MAME's,
 *                  BSD-3-Clause), its 14-bit lattice arithmetic and its clipped 10-bit output.
 *   THE WORDS      ~600 words as TMS5100 frames (verbatim_words.h, made by tools/encode_words.py). A key says the word
 *                  it has; one voice, as on the chip: a new word cuts the last one off.
 *   PLAYING        PITCH (the voice up or down), SPEED (25 ms a frame, faster or slower: the pitch stays), MELODY (the
 *                  word's own tune: flat, as spoken, sing-song), THROAT (the chip's clock: the formants move, the
 *                  pitch and speed stay), MOUTH (K1..K4 moved: the vowels shift), VOICING (all whisper .. all buzz),
 *                  BITS (fewer bits a frame), and the bends: GLITCH (bits flipped as a frame is read), STUTTER (frames
 *                  read again), BACKWARDS (a word read from its end), BUZZ (what the chip buzzes with).
 *   ENV            ATTACK, RELEASE, MODE (ONE SHOT, GATE, FREEZE: hold the key and the vowel holds, LOOP), DRAWL.
 *   THE GRAINS     in parallel after the voice, two granular effects, each reading short slices (grains) of what
 *                  was said back out of its own memory, a soft window on each:
 *                    GRAIN DELAY  two grains at a time, a TIME (at the tempo) behind: the repeats, re-pitched (an
 *                                 octave down .. up, backwards, or at random), fed back into the memory: with FEEDBACK
 *                                 and an octave up, each repeat climbs another octave.
 *                    GRAIN CLOUD  up to eight grains at a time from anywhere in the last 0.7 s, scattered across
 *                                 the stereo field, some an octave up (SHIMMER), fed back: a reverb made of grains.
 *   THE LIMITER    last: a DC blocker, a smooth peak limiter, clean up to a soft shoulder under the ceiling.
 *
 * Integers only (no FPU): pitches in 1/256 semitone (Q8), levels Q15 (32768 = 1.0). The control rate is a block of
 * 16 frames at 44.1 kHz; the chip runs at its own rate (8 kHz, THROAT moves it) and is read out in between. */
#include "verbatim_tables.h"
#include "verbatim_words.h"

#define SUB 16u
#define Q15 32767
#define QUARTER_TURN 0x40000000u

#ifdef DINGHY_HOST
#define POOL
#else
#define POOL __attribute__((section(".pool")))
#endif

static inline int32_t sinq(uint32_t ph)         /* 2^32 a cycle -> -32767..32767 */
{
    uint32_t i = ph >> 22, f = (ph >> 6) & 0xFFFFu;
    int32_t a = sine1k[i], b = sine1k[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 16);
}
static inline int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int32_t mul15(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 15); }
static inline int32_t softq(int32_t v)          /* tanh-like, Q15 in (+-4.0 = +-131072) -> Q15 out (+-32767) */
{
    v = clampi(v, -131072, 131071) + 131072;
    uint32_t i = (uint32_t)v >> 8, f = (uint32_t)v & 255u;
    int32_t a = soft_tab[i], b = soft_tab[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 8);
}
static uint32_t rnd_next(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return *s >> 16; }   /* 0..65535 */

static uint32_t pitch_hz_q8(int32_t p)          /* a pitch (Q8 semitones, MIDI) -> Hz (Q8) */
{
    p = clampi(p, 0, 127 * 256 + 255);
    uint32_t n = (uint32_t)p >> 8, f = (uint32_t)p & 255u;
    return (uint32_t)(((uint64_t)hz_q8[n] * exp2_q30[f >> 2]) >> 30);
}

/* ============================================================================ the main loop's settings (published) */
enum { MODE_ONESHOT, MODE_GATE, MODE_FREEZE, MODE_LOOP, MODES };
static const char *const mode_names[MODES] = {"ONE SHOT", "GATE", "FREEZE", "LOOP"};
enum { BZ_5100, BZ_5220, BZ_PULSE, BZ_SAW, BUZZES };
static const char *const buzz_names[BUZZES] = {"TMS5100", "TMS5220", "PULSE", "SAW"};
enum { LT_PITCH, LT_SPEED, LT_THROAT, LT_GLITCH, LFO_TARGETS };
static const char *const lfo_target_names[LFO_TARGETS] = {"PITCH", "SPEED", "THROAT", "GLITCH"};
enum { LS_SINE, LS_TRIANGLE, LS_SQUARE, LS_RANDOM, LFO_SHAPES };
static const char *const lfo_shape_names[LFO_SHAPES] = {"SINE", "TRIANGLE", "SQUARE", "RANDOM"};

static volatile int32_t pitch_off = 0;          /* PITCH and OCT (Q8 semitones) */
static volatile int32_t melody_q8 = 256;        /* the word's tune: 0 flat, 256 as spoken, 512 twice as wide */
static volatile int32_t frame_q8 = 1102 * 256;  /* SPEED: a frame's length in output samples (Q8): 25 ms */
static volatile uint32_t sing_amt = 0;          /* SING: 0 off; 1..100: a word holds its vowel to fill that much of its note */
static volatile int32_t vib_depth_q8 = 0;       /* VIBRATO: how wide (Q8 semitones), once a note is held a moment */
/* SINGING: the ARP playing NOTES sets the pitch every word is sung on (the word's own tune flat), GLIDE slides to it */
static volatile uint32_t sing_on;               /* the ARP plays notes and has some: words are sung */
static volatile int32_t sing_target;            /* the ARP's note now (Q8, MIDI) */
static volatile uint32_t glide_k = 65536u;      /* GLIDE: the share of the way a block (Q16; 65536: at once) */
static volatile int32_t sung_pub = -1;          /* (for the screen: the note being sung, Q8) */
static volatile int32_t throat_q8 = 0;          /* THROAT: the chip's clock, in semitones (Q8) from 8 kHz */
static volatile int32_t mouth = 0;              /* MOUTH: K1, K2 moved this many steps (K3, K4 half) */
static volatile int32_t voicing = 50;           /* VOICING: 0 all whisper, 50 as spoken, 100 all buzz */
static volatile uint32_t drop_q8 = 0;           /* BITS: the share of each field's low bits dropped (256: all but one) */
static volatile uint32_t glitch_q16, stutter_q16, backwards_q16;
static volatile uint32_t buzz = BZ_5100;
static volatile int32_t atk_step = 32767, rel_fall = 0;   /* ATTACK (the rise a block, Q15), RELEASE (the fall, Q24) */
static volatile uint32_t mode = MODE_ONESHOT;
static volatile uint32_t lfo_inc, lfo_on_now;
static volatile int32_t lfo_depth_q15, lfo_target, lfo_shape;
enum { GP_DOWN, GP_FOURTH_DOWN, GP_UNISON, GP_FIFTH_UP, GP_UP, GP_REVERSE, GP_RANDOM, GRAIN_PITCHES };
static const char *const grain_pitch_names[GRAIN_PITCHES] = {"OCT DOWN", "5TH DOWN", "UNISON", "5TH UP", "OCT UP", "BACKWARDS", "RANDOM"};
static volatile uint32_t gd_len = 22050;        /* GRAIN DELAY: TIME (samples) */
static volatile uint32_t gd_pitch = GP_UNISON;
static volatile int32_t gd_fb_q15, gd_mix_q15;
static volatile uint32_t gc_size = 40, gc_density = 50;   /* GRAIN CLOUD: SIZE, DENSITY (0..100) */
static volatile uint32_t gc_shimmer_q16;
static volatile int32_t gc_mix_q15;
static volatile int32_t level_q15 = 26000;
static volatile uint32_t fx_bpm = 120;

/* for the screen */
static volatile int32_t word_pub = -1;          /* the word being said (-1: silent) */
static volatile int32_t frame_pub, frames_pub;  /* where in it */
static volatile int32_t k_pub[10];              /* the throat's ten coefficients now (x 512) */
static volatile int32_t energy_pub, voiced_pub, amp_pub;
static volatile uint32_t said_count;            /* words started (the main loop sees a new one) */
static volatile uint32_t voice_busy;            /* a word is being said (SAY IT AGAIN waits for it) */
static volatile int32_t out_lev_pub, lim_pub = Q15;
static volatile uint32_t lfo_ph_pub;
static volatile uint32_t chip_hz_pub = 8000;

/* ======================================================================================= the events (queue) */
enum { EV_OFF, EV_ON, EV_ALL_OFF, EV_SAY };     /* (EV_SAY: once, whole, whatever the MODE) */
typedef struct { uint8_t type, pad; uint16_t word; int16_t pitch; } nev_t;   /* pitch: the note's transposition, Q8 */
#define NQ 64u
static nev_t nq[NQ];
static volatile uint32_t nq_w, nq_r;
static void ev_send(uint8_t type, uint32_t word, int32_t pitch)   /* (the main loop) */
{
    if (nq_w - nq_r >= NQ) return;
    nev_t e = {type, 0, (uint16_t)word, (int16_t)pitch};
    nq[nq_w % NQ] = e;
    nq_w++;
}

/* ============================================================================================ the frames */
typedef struct { uint8_t e, p, k[10]; } lframe_t;   /* table indices; k 0xFF: zero (an unvoiced frame's K5..K10) */
#define KZERO 0xFFu

static const uint8_t *br;
static uint32_t br_pos, br_end;
static uint32_t getbits(uint32_t n)
{
    uint32_t v = 0;
    while (n--) {
        uint32_t bit = br_pos < br_end ? (br[br_pos >> 3] >> (7u - (br_pos & 7u))) & 1u : 0u;
        v = v << 1 | bit;
        br_pos++;
    }
    return v;
}
/* a word -> its frames (as the chip reads them: ENERGY, REPEAT, PITCH, K1..K4, K5..K10 when voiced) */
static uint32_t word_decode(uint32_t w, lframe_t *f, uint32_t max)
{
    if (w >= NWORDS) return 0;
    br = word_bits + word_off[w];
    br_pos = 0;
    br_end = (word_off[w + 1u] - word_off[w]) * 8u;
    lframe_t last = {0, 0, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}};
    uint32_t n = 0;
    while (n < max && br_pos + 4u <= br_end) {
        uint32_t e = getbits(4);
        if (e == 15u) break;
        lframe_t fr = last;
        fr.e = (uint8_t)e;
        if (e) {
            uint32_t rep = getbits(1);
            fr.p = (uint8_t)getbits(5);
            if (!rep)
                for (uint32_t i = 0; i < (fr.p ? 10u : 4u); i++) fr.k[i] = (uint8_t)getbits(tms_k_bits[i]);
            if (!fr.p) for (uint32_t i = 4; i < 10u; i++) fr.k[i] = KZERO;
            last = fr;
        }
        f[n++] = fr;
    }
    return n;
}

/* ============================================================================================ the voice */
static struct {
    lframe_t fr[WORD_FRAMES_MAX];
    uint32_t n;
    int32_t idx;                                /* the frame the chip slides to */
    uint32_t t_q16;                             /* how far it has slid (65536: there) */
    lframe_t a, b;                              /* from, to (a glitch already in b) */
    uint8_t inhibit, active, gate, ended, rising, stutters, vowel, once;
    uint32_t len, elapsed;                      /* SING: the note's length (output samples; 0: as long as the key is held) */
    int32_t mean_semi;                          /* the word's middle pitch (Q8 semitones from 110 Hz) */
    int32_t xp;                                 /* this note's transposition (Q8) */
    int32_t amp;                                /* the envelope, Q15 */
    uint32_t word;
} vc;
static uint32_t v_rnd = 0x13572468u;
static uint32_t mode_now;                       /* MODE, or ONE SHOT for a word said once */

static void frame_load(lframe_t *dst, int32_t i)    /* frame i into the chip; GLITCH may flip a bit as it is read */
{
    *dst = vc.fr[clampi(i, 0, (int32_t)vc.n - 1)];
    if (glitch_q16 && rnd_next(&v_rnd) < glitch_q16) {
        uint32_t r = rnd_next(&v_rnd), field = r % 12u, bit = (r >> 4);
        if (field == 0u) { dst->e ^= (uint8_t)(1u << (bit % 4u)); if (dst->e == 15u) dst->e = 14; }
        else if (field == 1u) dst->p ^= (uint8_t)(1u << (bit % 5u));
        else {
            uint32_t k = field - 2u, b = tms_k_bits[k];
            if (dst->k[k] == KZERO) dst->k[k] = (uint8_t)(bit % (1u << b));
            else dst->k[k] ^= (uint8_t)(1u << (bit % b));
        }
    }
}

static void voice_start(uint32_t word, int32_t xp)
{
    uint32_t n = word_decode(word, vc.fr, WORD_FRAMES_MAX);
    if (!n) return;
    if (backwards_q16 && rnd_next(&v_rnd) < backwards_q16)   /* BACKWARDS: the word read from its end */
        for (uint32_t i = 0; i < n / 2u; i++) { lframe_t t = vc.fr[i]; vc.fr[i] = vc.fr[n - 1u - i]; vc.fr[n - 1u - i] = t; }
    vc.n = n;
    int32_t sum = 0, cnt = 0, loud = -1;
    vc.vowel = 0;
    for (uint32_t i = 0; i < n; i++)
        if (vc.fr[i].p && vc.fr[i].e) {
            sum += tms_semi[vc.fr[i].p];
            cnt++;
            if (vc.fr[i].e > loud) { loud = vc.fr[i].e; vc.vowel = (uint8_t)i; }
        }
    vc.mean_semi = cnt ? sum / cnt : 0;
    vc.xp = xp;
    vc.word = word;
    if (!vc.active || vc.amp < 300) {           /* (from silence: from nothing) */
        vc.a.e = 0;
        vc.a.p = vc.fr[0].p;
        for (uint32_t i = 0; i < 10u; i++) vc.a.k[i] = vc.fr[0].k[i];
    } else vc.a = vc.b;                         /* (over the last word: the throat slides on) */
    vc.idx = 0;
    frame_load(&vc.b, 0);
    vc.inhibit = 0;
    vc.t_q16 = 0;
    vc.active = vc.gate = vc.rising = 1;
    vc.ended = 0;
    vc.stutters = 0;
    vc.once = 0;
    vc.amp = atk_step >= Q15 ? Q15 : vc.amp;
    vc.len = 0;
    vc.elapsed = 0;
    said_count++;
}

static uint32_t vib_age;                        /* blocks since the word or the note began (the vibrato waits) */
static void voice_on(uint32_t word, int32_t xp) { voice_start(word, xp); vib_age = 0; }
static void voice_off(uint32_t word) { if (vc.word == word) vc.gate = 0; }
static void voice_all_off(void) { vc.gate = 0; if (!vc.once && (mode == MODE_LOOP || mode == MODE_GATE)) vc.ended = 1; }

static void frame_next(void)                    /* the chip reaches its frame: on to the next one */
{
    int32_t next = vc.idx + 1;
    if (stutter_q16 && vc.stutters < 12u && vc.idx > 0 && rnd_next(&v_rnd) < stutter_q16) {
        next = vc.idx - (int32_t)(rnd_next(&v_rnd) % 3u);   /* STUTTER: this frame, or one or two back, again */
        if (next < 0) next = 0;
        vc.stutters++;
    }
    if (next >= (int32_t)vc.n) {
        if (mode_now == MODE_LOOP && vc.gate) { next = 0; vc.stutters = 0; }
        else { vc.ended = 1; return; }          /* (the end: the last frame holds while it fades) */
    }
    vc.a = vc.b;
    vc.idx = next;
    frame_load(&vc.b, next);
    /* as the chip: no sliding from voiced to unvoiced or back, or out of silence */
    vc.inhibit = (vc.a.p == 0) != (vc.b.p == 0) || vc.a.e == 0;
}

/* ---- a field's index as the knobs have it: BITS drops its low bits; MOUTH moves K1..K4 */
static uint32_t drop_bits(uint32_t idx, uint32_t bits)
{
    uint32_t d = (drop_q8 * (bits - 1u) + 128u) >> 8;
    if (!d) return idx;
    return ((idx >> d) << d) | (1u << (d - 1u));
}
static int32_t k_value(const lframe_t *f, uint32_t i)
{
    uint32_t ix = f->k[i];
    if (ix == KZERO) return 0;
    uint32_t bits = tms_k_bits[i], top = (1u << bits) - 1u;
    ix = drop_bits(ix, bits);
    if (i < 4u && mouth) {
        int32_t m = i < 2u ? mouth : mouth / 2;
        ix = (uint32_t)clampi((int32_t)ix + m, 0, (int32_t)top);
    }
    if (ix > top) ix = top;
    return tms_k[tms_k_off[i] + ix];
}
static int32_t e_value(const lframe_t *f) { return f->e ? tms_energy[drop_bits(f->e, 4) & 15u] : 0; }
static int32_t p_semi(const lframe_t *f)        /* the frame's pitch, semitones from 110 Hz (Q8); unvoiced: the middle */
{
    if (!f->p) return vc.mean_semi;
    uint32_t p = drop_bits(f->p, 5);
    return tms_semi[p > 31u ? 31u : p];
}

/* ============================================================================================= the chip */
static int32_t lx[10];                          /* the lattice's lower row (b1..b10) */
static uint32_t pc_q8, period_q8 = 73u * 256u;  /* the pitch counter, the period (chip samples, Q8) */
static uint32_t chip_rng = 0x1FFFu;
static int32_t ch_e, ch_k[10], ch_mix;          /* this block's energy, coefficients, buzz share (Q8) */
static inline int32_t wrap14(int32_t v) { return ((v + 16384) & 32767) - 16384; }
static inline int32_t mm(int32_t k, int32_t b) { return (k * wrap14(b)) >> 9; }   /* (as the chip: a 10 x 14-bit multiply) */

static int32_t chip_sample(void)
{
    /* the buzz: the chirp (or PULSE, SAW) once a pitch period; the hiss: a 13-bit LFSR, +-64 */
    uint32_t pi = pc_q8 >> 8;
    int32_t v;
    switch (buzz) {
    case BZ_5220: v = tms_chirp_later[pi < 51u ? pi : 51u]; break;
    case BZ_PULSE: v = pi < 2u ? 120 : pi < 4u ? -70 : 0; break;
    case BZ_SAW: v = 52 - (int32_t)(pc_q8 * 104u / (period_q8 ? period_q8 : 1u)); break;
    default: v = tms_chirp[pi < 51u ? pi : 51u]; break;
    }
    pc_q8 += 256u;
    if (pc_q8 >= period_q8) pc_q8 -= period_q8;
    if (pc_q8 >= period_q8) pc_q8 = 0;
    for (uint32_t i = 0; i < 20u; i++) {        /* (the chip shifts it 20 times a sample) */
        uint32_t bit = ((chip_rng >> 12) ^ (chip_rng >> 3) ^ (chip_rng >> 2) ^ chip_rng) & 1u;
        chip_rng = (chip_rng << 1 | bit) & 0x1FFFu;
    }
    int32_t h = (chip_rng & 1u) ? -64 : 64;
    int32_t x = (v * ch_mix + h * (256 - ch_mix)) >> 8;
    /* the lattice, as MAME's tms5110 does it */
    int32_t u[11];
    u[10] = (ch_e * (x << 6)) >> 9;
    for (int32_t i = 9; i >= 0; i--) u[i] = u[i + 1] - mm(ch_k[i], lx[i]);
    for (int32_t i = 9; i >= 1; i--) lx[i] = lx[i - 1] + mm(ch_k[i - 1], u[i - 1]);
    lx[0] = u[0];
    for (uint32_t i = 0; i < 10u; i++) lx[i] = wrap14(lx[i]);
    int32_t o = wrap14(u[0]);
    o = clampi(o, -2048, 2047);                 /* (the 10-bit output: clipped) */
    return o << 4;
}

/* ============================================================================================== the LFO */
static uint32_t lfo_ph, lfo_rnd = 0x1234567u;
static int32_t lfo_hold, lfo_prev_half;
static int32_t lfo_value(uint32_t ph)           /* -32767 .. 32767 */
{
    switch (lfo_shape) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM:
        if ((int32_t)(ph >> 31) != lfo_prev_half) { lfo_prev_half = (int32_t)(ph >> 31); lfo_hold = (int32_t)rnd_next(&lfo_rnd) - 32768; }
        return lfo_hold;
    default: return sinq(ph);
    }
}

/* ---- the ARP (in the ISR: on the clock's ticks while it runs, else on its own grid at the tempo) */
enum { AP_UP, AP_DOWN, AP_UPDOWN, AP_RANDOM, AP_ORDER, ARP_PATTERNS };
static const char *const arp_pattern_names[ARP_PATTERNS] = {"UP", "DOWN", "UP DOWN", "RANDOM", "AS PLAYED"};
/* the ARP's and the SEQ's RATE: from a bar to 1/32 (D: dotted, one and a half; T: a triplet), in ticks of 24 a quarter */
static const uint8_t arp_div[] = {96, 72, 48, 36, 24, 18, 16, 12, 8, 6, 4, 3};
static const char *const arp_rate_names[] = {"1 BAR", "1/2 D", "1/2", "1/4 D", "1/4", "1/8 D", "1/4 T", "1/8", "1/8 T",
                                             "1/16", "1/16 T", "1/32"};
#define RATE_8TH 7u                             /* (1/8: where both start) */
#define ARP_RATES (sizeof arp_div)
#define HELD_MAX 16u
/* the held keys, as played (main loop): their place on the keyboard (low to high), their word, their transposition */
static struct { uint8_t key[HELD_MAX]; int16_t pitch[HELD_MAX]; uint8_t n; } held_pub;
/* the word on each key (the main loop copies it in): the ARP and the SEQ say a key's word as it is now, so new words on
 * the keys (HOLD HOME) make a new sentence of the same SEQ */
#define KEYS_N 27u
static volatile uint16_t key_word[KEYS_N];
static volatile uint32_t held_seq;
static volatile uint32_t arp_on, arp_pattern, arp_rate = RATE_8TH, arp_octaves = 1, arp_gate_q8 = 128;
static uint32_t arp_pos, arp_rnd = 0x2545F491u, arp_grid, arp_last_clk = ~0u, arp_gate_left;
static uint8_t arp_note_on;
static uint32_t arp_sounding;
static volatile int32_t arp_step_pub = -1;

static volatile uint32_t arp_notes;             /* the ARP plays NOTES (the pitch words are sung on), not words */
static void arp_fire(void)
{
    uint8_t n = held_pub.n;
    if (arp_note_on) { voice_off(arp_sounding); arp_note_on = 0; }
    if (!n) return;
    uint8_t idx[HELD_MAX];                      /* the held keys, low to high (or as played) */
    for (uint8_t i = 0; i < n; i++) idx[i] = i;
    if (arp_pattern != AP_ORDER)
        for (uint8_t i = 1; i < n; i++) { uint8_t t = idx[i]; int8_t j = (int8_t)i - 1;
            while (j >= 0 && held_pub.key[idx[j]] > held_pub.key[t]) { idx[j + 1] = idx[j]; j--; } idx[j + 1] = t; }
    uint32_t oct = arp_octaves ? arp_octaves : 1u, len = n * oct, i;
    switch (arp_pattern) {
    case AP_DOWN: i = len - 1u - arp_pos % len; break;
    case AP_UPDOWN: { uint32_t per = len > 1u ? 2u * len - 2u : 1u, p = arp_pos % per; i = p < len ? p : per - p; break; }
    case AP_RANDOM: i = rnd_next(&arp_rnd) % len; break;
    default: i = arp_pos % len; break;
    }
    arp_pos++;
    uint8_t k = idx[i % n];
    arp_step_pub = (int32_t)i;
    if (arp_notes) {                            /* NOTES: no word, a new note to sing on (RANGE: an octave up) */
        sing_target = held_pub.pitch[k] + (int32_t)(i / n) * 3072;
        vib_age = 0;
        return;
    }
    arp_sounding = key_word[held_pub.key[k] % KEYS_N];
    voice_on(arp_sounding, held_pub.pitch[k] + (int32_t)(i / n) * 3072);   /* (RANGE: the same words an octave up) */
    arp_note_on = 1;
}

/* ---- the SEQ: 32 steps, a key each (0 = a rest; else the key + 1): it says the key's word as it is now */
#define SEQ_MAX 32u
static struct { uint8_t key[SEQ_MAX]; uint8_t n; } seq;   /* (the main loop writes; the ISR reads) */
static volatile uint32_t seq_rate = RATE_8TH, seq_gate_q8 = 160;
static volatile int32_t seq_xp;                 /* GLO: the keys transpose the SEQ (Q8) */
static volatile int32_t seq_step_pub = -1;
static volatile uint32_t swing_pct;             /* GLO: SWING, 0 .. 100: every second step of the SEQ and the ARP comes up to a third of a step late */
static uint8_t seq_note_on;
static uint32_t seq_sounding, seq_gate_left, seq_last_step = ~0u;

static void seq_arp_block(uint32_t n)
{
    uint32_t bpm = fx_bpm ? fx_bpm : 120u;
    uint32_t step_frames = 110250u * arp_div[arp_rate % ARP_RATES] / bpm;   /* 44100 x 60 / 24 / bpm x ticks */
    uint8_t tick = 0;
    if (clk_run) {
        uint32_t t = clk_tick / arp_div[arp_rate % ARP_RATES];
        if (t != arp_last_clk) { arp_last_clk = t; tick = 1; arp_grid = 0; } else arp_grid += n;
    } else {
        arp_last_clk = ~0u;
        arp_grid += n;
        if (arp_grid >= step_frames) { arp_grid -= step_frames; if (arp_grid >= step_frames) arp_grid = 0; tick = 1; }
    }
    static uint8_t had_notes;
    uint8_t notes = held_pub.n != 0 && arp_on;
    if (notes && !had_notes) { arp_pos = 0; if (!clk_run) arp_grid = 0; arp_fire(); arp_gate_left = step_frames * arp_gate_q8 >> 8; tick = 0;
                               if (arp_note_on) vc.len = arp_gate_left; }
    sing_on = notes && arp_notes;
    if (!notes && had_notes && arp_note_on) { voice_off(arp_sounding); arp_note_on = 0; arp_step_pub = -1; }
    had_notes = notes;
    static uint32_t arp_wait;                   /* SWING: an off-beat step waiting its turn (frames; 0: none) */
    uint32_t swing_frames = step_frames * swing_pct / 300u;
    if (notes && tick) {
        if (swing_frames && (arp_pos & 1u)) arp_wait = swing_frames;
        else { arp_fire(); arp_gate_left = step_frames * arp_gate_q8 >> 8; if (arp_note_on) vc.len = arp_gate_left; }
    } else if (arp_wait) {
        if (arp_wait > n) arp_wait -= n;
        else { arp_wait = 0; if (notes) { arp_fire(); arp_gate_left = (step_frames - swing_frames) * arp_gate_q8 >> 8; if (arp_note_on) vc.len = arp_gate_left; } }
    }
    if (arp_note_on) { if (arp_gate_left > n) arp_gate_left -= n; else { voice_off(arp_sounding); arp_note_on = 0; } }

    /* the SEQ (SWING: an odd step waits up to a third of a step, and is that much shorter) */
    static uint32_t seq_wait, seq_wait_s;
    if (clk_run && seq.n) {
        uint32_t per = arp_div[seq_rate % ARP_RATES], abs = clk_tick / per, s = abs % seq.n;
        uint32_t step_len = 110250u * per / bpm, sw = (abs & 1u) ? step_len * swing_pct / 300u : 0u;
        uint8_t play = 0;
        if (abs != seq_last_step) {
            seq_last_step = abs;
            if (seq_note_on) { voice_off(seq_sounding); seq_note_on = 0; }
            if (sw) { seq_wait = sw; seq_wait_s = s; } else play = 1;
        } else if (seq_wait) {
            if (seq_wait > n) seq_wait -= n; else { seq_wait = 0; s = seq_wait_s; play = 1; }
        }
        if (play) {
            seq_step_pub = (int32_t)s;
            if (seq.key[s] && seq.key[s] <= KEYS_N) {
                seq_sounding = key_word[seq.key[s] - 1u];
                voice_on(seq_sounding, seq_xp);
                seq_note_on = 1;
                seq_gate_left = (step_len - sw) * seq_gate_q8 >> 8;
                vc.len = seq_gate_left;             /* (SING fills the step) */
            }
        }
        if (seq_note_on) { if (seq_gate_left > n) seq_gate_left -= n; else { voice_off(seq_sounding); seq_note_on = 0; } }
    } else {
        if (seq_note_on) { voice_off(seq_sounding); seq_note_on = 0; }
        seq_step_pub = -1;
        seq_last_step = ~0u;
        seq_wait = 0;
    }
}

/* ============================================================================================= the grains
 * A grain: a slice of a memory, read from pos (Q16: the whole part is the place in the memory) at inc a sample (Q16:
 * 65536 as recorded, 131072 an octave up, minus: backwards), under a Hann window (ph: 0 .. 2^32 over the grain). */
#define GD_N 65536u                             /* GRAIN DELAY's memory: 1.49 s */
#define GC_N 32768u                             /* GRAIN CLOUD's: 0.74 s */
#define GD_G 2u
#define GC_G 8u
static int16_t gd_buf[GD_N] POOL;
static int16_t gc_buf[GC_N] POOL;
typedef struct { uint32_t pos, inc, ph, ph_inc; int32_t gl, gr; } grain_t;
static grain_t gd_g[GD_G], gc_g[GC_G];
static uint32_t gd_w, gc_w, gd_wait, gc_wait, gd_slot, g_rnd = 0x5EED1234u;
static int32_t gd_lp, gc_lp;
static volatile uint32_t gc_live;               /* (for the screen: the cloud's grains sounding, a bit each) */

static const int32_t grain_inc[5] = {32768, 49097, 65536, 98193, 131072};   /* -12, -5, 0, +7, +12 semitones */

static inline int32_t win_at(uint32_t ph)       /* the Hann window, 0 .. 32767 */
{
    uint32_t i = ph >> 24, f = (ph >> 16) & 255u;
    int32_t a = hann[i], b = hann[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 8);
}
static inline int32_t grain_read(const int16_t *buf, uint32_t mask, uint32_t pos)
{
    uint32_t i = pos >> 16;
    int32_t a = buf[i & mask], b = buf[(i + 1u) & mask], f = (int32_t)((pos >> 1) & 0x7FFFu);
    return a + (((b - a) * f) >> 15);
}
/* one grain's sample (0 when it is over), panned into l, r */
static inline int32_t grain_step(grain_t *g, const int16_t *buf, uint32_t mask, int32_t *l, int32_t *r)
{
    if (!g->ph_inc) return 0;
    int32_t v = (grain_read(buf, mask, g->pos) * win_at(g->ph)) >> 15;
    g->pos += g->inc;
    uint32_t ph = g->ph + g->ph_inc;
    if (ph < g->ph) g->ph_inc = 0;              /* (the window is through: the grain is over) */
    g->ph = ph;
    *l += (v * g->gl) >> 15;
    *r += (v * g->gr) >> 15;
    return v;
}

/* ================================================================================================ the block */
#define MIX_Q15 20000                           /* the voice into the FX */
#define LIM_T 12500                             /* the limiter's threshold, after LEVEL */
#define KNEE 13500                              /* clean below; above it a soft shoulder up to 16000 */
static int32_t out_dc[2], lim_env, lim_g = Q15;
static uint32_t acc_q16;                        /* the chip's samples against the output's */
static int32_t chip_prev, chip_cur, lp_y;

static int32_t lerp(int32_t a, int32_t b, uint32_t t) { return a + (int32_t)(((int64_t)(b - a) * (int32_t)(t >> 1)) >> 15); }

static void verbatim_block(int32_t *out, uint32_t frames)
{
    /* ---- the events from the main loop */
    while (nq_r != nq_w) {
        nev_t e = nq[nq_r % NQ];
        nq_r++;
        switch (e.type) {
        case EV_ON: voice_on(e.word, e.pitch); break;
        case EV_OFF: voice_off(e.word); break;
        case EV_SAY: voice_on(e.word, e.pitch); vc.once = 1; vc.gate = 0; break;
        default: voice_all_off(); break;
        }
    }

    for (uint32_t b = 0; b < frames; b += SUB) {
        uint32_t n = frames - b < SUB ? frames - b : SUB;
        seq_arp_block(n);

        /* ---- the LFO */
        lfo_ph += lfo_inc * n;
        lfo_ph_pub = lfo_ph;
        int32_t lfo = lfo_on_now ? mul15(lfo_value(lfo_ph), lfo_depth_q15) : 0;
        int32_t l_pitch = 0, l_speed = 0, l_throat = 0, l_glitch = 0;
        switch (lfo_target) {
        case LT_PITCH: l_pitch = (lfo * 12 * 256) >> 15; break;        /* (an octave either way) */
        case LT_SPEED: l_speed = lfo; break;
        case LT_THROAT: l_throat = (lfo * 9 * 256) >> 15; break;
        default: l_glitch = lfo; break;
        }
        uint32_t gl_save = glitch_q16;
        if (l_glitch > 0) glitch_q16 = (uint32_t)clampi((int32_t)gl_save + (l_glitch << 1), 0, 65535);

        /* ---- singing: GLIDE to the ARP's note; the vibrato comes in once a note is held a moment */
        static int32_t sung = 57 * 256;
        static uint32_t vib_ph;
        uint32_t sing_now = sing_on;
        if (sing_now) sung += (int32_t)(((int64_t)(sing_target - sung) * glide_k) >> 16);
        sung_pub = sing_now ? sung : -1;
        vib_ph += 8570000u * n / 16u;           /* (5.6 Hz) */
        vib_age++;
        int32_t vib_in = vib_age < 690u ? 0 : vib_age < 1517u ? (int32_t)(vib_age - 690u) * 256 / 827 : 256;   /* (after 0.25 s, over 0.3 s) */
        int32_t vib_now = vib_depth_q8 ? ((sinq(vib_ph) * vib_depth_q8 >> 15) * vib_in) >> 8 : 0;

        /* ---- the voice: on through its frames */
        int32_t e_now = 0;
        if (vc.active) {
            mode_now = vc.once ? MODE_ONESHOT : mode;
            int32_t fl = frame_q8;
            if (l_speed) {                      /* (faster: up to 3 x; slower: down to 0.57 x, Q12) */
                int32_t f12 = l_speed > 0 ? 134217728 / (32768 + l_speed * 2) : (32768 - l_speed * 3 / 4) >> 3;
                fl = (fl >> 4) * f12 >> 8;
            }
            if (fl < 64 * 256) fl = 64 * 256;
            uint32_t dt = (n << 24) / (uint32_t)fl;   /* (Q16 of a frame) */
            vc.elapsed += n;
            uint8_t at_vowel = vc.idx == (int32_t)vc.vowel;
            uint8_t hold = mode_now == MODE_FREEZE && vc.gate && at_vowel;
            if (sing_amt && at_vowel && !vc.once) {   /* SING: the vowel holds till the rest of the word just fits the note */
                if (vc.len) {
                    uint32_t tail = (vc.n - (uint32_t)vc.idx) * (uint32_t)(fl >> 8), want = (uint32_t)(((uint64_t)vc.len * sing_amt) / 100u);
                    if (vc.elapsed + tail < want) hold = 1;
                } else if (vc.gate) hold = 1;   /* (a key: as long as it is held) */
            }
            if (!vc.ended && !hold) {
                vc.t_q16 += dt;
                while (vc.t_q16 >= 65536u && !vc.ended) { vc.t_q16 -= 65536u; frame_next(); }
            }
            if (vc.ended || hold) vc.t_q16 = 65535u;
            const lframe_t *A = &vc.a, *B = &vc.b;
            uint32_t t = vc.t_q16;
            if (vc.inhibit) { if (t < 57344u) B = A; t = 65535u; }   /* (the chip holds, then jumps) */
            e_now = lerp(e_value(A), e_value(B), t);
            for (uint32_t i = 0; i < 10u; i++) { ch_k[i] = lerp(k_value(A, i), k_value(B, i), t); k_pub[i] = ch_k[i]; }
            ch_e = e_now;
            /* the buzz or the hiss: VOICING mixes them */
            uint8_t voiced = (t < 32768u ? A : B)->p != 0;
            int32_t v = voicing;
            ch_mix = voiced ? clampi(v * 512 / 100, 0, 256) : clampi((v - 50) * 512 / 100, 0, 256);
            /* the pitch: the word's tune about its middle (MELODY), moved by PITCH, OCT, the note */
            int32_t sa = p_semi(A), sb = p_semi(B), s = lerp(sa, sb, t);
            s = vc.mean_semi + (int32_t)(((int64_t)(s - vc.mean_semi) * melody_q8) >> 8);
            int32_t midi = 45 * 256 + s + pitch_off + vc.xp + l_pitch + vib_now;
            if (sing_now) midi = sung + pitch_off + l_pitch + vib_now;   /* (sung: on the note, the word's tune flat) */
            uint32_t hz = pitch_hz_q8(clampi(midi, 12 * 256, 112 * 256));
            uint32_t chip_hz = 8000u * pitch_hz_q8(69 * 256 + clampi(throat_q8 + l_throat, -18 * 256, 18 * 256)) / 112640u;
            chip_hz_pub = chip_hz;
            period_q8 = (chip_hz << 16) / (hz ? hz : 1u);   /* (no 64-bit division on the chip: chip_hz < 23 kHz) */
            if (period_q8 < 2u * 256u) period_q8 = 2u * 256u;
            /* the envelope */
            uint8_t releasing = vc.ended || (!vc.gate && (mode_now == MODE_GATE || mode_now == MODE_LOOP));
            if (!releasing) {
                if (vc.rising) { vc.amp += atk_step; if (vc.amp >= Q15) { vc.amp = Q15; vc.rising = 0; } }
            } else {
                vc.rising = 0;
                vc.amp = (int32_t)(((int64_t)vc.amp * (rel_fall >> 9)) >> 15);
                if (vc.amp < 40) { vc.amp = 0; vc.active = 0; }
            }
            frame_pub = vc.idx;
            frames_pub = (int32_t)vc.n;
            energy_pub = e_now;
            voiced_pub = voiced;
            word_pub = vc.active ? (int32_t)vc.word : -1;
            voice_busy = vc.active && !vc.ended;
        } else {
            ch_e = 0;
            word_pub = -1;
            voice_busy = 0;
            energy_pub = 0;
            for (uint32_t i = 0; i < 10u; i++) { k_pub[i] = (k_pub[i] * 7) >> 3; }
        }
        amp_pub = vc.amp;
        glitch_q16 = gl_save;
        uint32_t inc = (chip_hz_pub << 16) / 44100u;
        int32_t amp0 = vc.amp, lvl = level_q15;
        /* the read-out's low-pass: a little under half the chip's rate */
        int32_t x = (int32_t)chip_hz_pub * 45 / 100 * 9;   /* (2 pi fc / 44100, Q16 = fc x 9.34) */
        int32_t x2 = (int32_t)(((int64_t)x * x) >> 16), x3 = (int32_t)(((int64_t)x2 * x) >> 16);
        int32_t lpk = clampi(x - (x2 >> 1) + x3 / 6, 2000, 60000);   /* (1 - e^-x, Q16) */

        /* the grains' settings for this block */
        uint32_t d_len = (uint32_t)clampi((int32_t)gd_len, 2048, (int32_t)GD_N - 9000);
        uint32_t d_grain = d_len / 2u < 1024u ? 1024u : d_len / 2u > 8192u ? 8192u : d_len / 2u;   /* (2 grains overlap) */
        int32_t dfb = gd_fb_q15, dmix = gd_mix_q15;
        uint32_t c_grain = 1300u + gc_size * 110u;               /* 30 .. 280 ms */
        uint32_t c_span = 2000u + gc_size * 290u;                /* grains from the last 45 .. 700 ms */
        uint32_t c_over = 1u + gc_density * 5u / 100u;           /* 1 .. 6 grains at once */
        int32_t cfb = 9000 + (int32_t)gc_size * 165;            /* the cloud's tail: 0.27 .. 0.78 fed back */
        static const int32_t c_gain_tab[7] = {32767, 32767, 26000, 21500, 18500, 16500, 15000};
        int32_t cgain = c_gain_tab[c_over], cmix = gc_mix_q15;
        uint32_t c_shim = gc_shimmer_q16;

        for (uint32_t s = 0; s < n; s++) {
            int32_t y = 0;
            if (vc.active || chip_cur || chip_prev) {
                acc_q16 += inc;
                while (acc_q16 >= 65536u) { acc_q16 -= 65536u; chip_prev = chip_cur; chip_cur = vc.active ? chip_sample() : 0; }
                y = chip_prev + (int32_t)(((int64_t)(chip_cur - chip_prev) * (int32_t)acc_q16) >> 16);
            }
            lp_y += (int32_t)(((int64_t)(y - lp_y) * lpk) >> 16);
            int32_t dry = mul15(mul15(lp_y, amp0), MIX_Q15);
            int32_t o[2] = {dry, dry};
            /* GRAIN DELAY: a grain every half grain, TIME behind, the two in turn (left, right) */
            if (!gd_wait--) {
                gd_wait = d_grain / 2u - 1u;
                grain_t *g = &gd_g[gd_slot ^= 1u];
                uint32_t pi = gd_pitch;
                if (pi == GP_RANDOM) pi = rnd_next(&g_rnd) % 6u;
                g->inc = pi == GP_REVERSE ? (uint32_t)-65536 : (uint32_t)grain_inc[pi % 5u];
                /* (centred: an octave up reads from half a grain further back and ends half a grain nearer, so the
                 * repeats come TIME after, whatever the pitch) */
                int32_t off = (((int32_t)g->inc - 65536) * (int32_t)(d_grain / 2u)) >> 16;
                g->pos = (gd_w - (uint32_t)((int32_t)d_len + off)) << 16;
                g->ph = 0;
                g->ph_inc = 0xFFFFFFFFu / d_grain;
                g->gl = gd_slot ? 31000 : 15000;
                g->gr = gd_slot ? 15000 : 31000;
            }
            int32_t dl = 0, dr = 0, dm = 0;
            for (uint32_t k = 0; k < GD_G; k++) dm += grain_step(&gd_g[k], gd_buf, GD_N - 1u, &dl, &dr);
            gd_lp += (dm - gd_lp) >> 2;         /* (each repeat a little darker) */
            gd_buf[gd_w & (GD_N - 1u)] = (int16_t)softq(dry + mul15(gd_lp, dfb));
            gd_w++;
            /* GRAIN CLOUD: a grain now and then (DENSITY), from anywhere in the span (SIZE), some an octave up */
            if (!gc_wait--) {
                uint32_t per = c_grain / c_over;
                gc_wait = per / 2u + rnd_next(&g_rnd) * per / 65536u;
                for (uint32_t k = 0; k < GC_G; k++) {
                    grain_t *g = &gc_g[k];
                    if (g->ph_inc) continue;
                    uint8_t up = rnd_next(&g_rnd) < c_shim;
                    g->inc = up ? 131072u : (uint32_t)(65536 + (int32_t)(rnd_next(&g_rnd) % 241u) - 120);   /* (or a hair off) */
                    uint32_t lo = up ? c_grain + 256u : 256u, back = lo + rnd_next(&g_rnd) * (c_span > lo ? c_span - lo : 1u) / 65536u;
                    if (back > GC_N - 64u) back = GC_N - 64u;
                    g->pos = (gc_w - back) << 16;
                    g->ph = 0;
                    g->ph_inc = 0xFFFFFFFFu / c_grain;
                    int32_t pan = (int32_t)(rnd_next(&g_rnd) >> 1);   /* 0 .. 32767 */
                    g->gl = 8000 + ((32767 - pan) * 3 >> 2);
                    g->gr = 8000 + (pan * 3 >> 2);
                    break;
                }
            }
            int32_t cl = 0, cr = 0, cm = 0;
            uint32_t live = 0;
            for (uint32_t k = 0; k < GC_G; k++) { cm += grain_step(&gc_g[k], gc_buf, GC_N - 1u, &cl, &cr); if (gc_g[k].ph_inc) live |= 1u << k; }
            gc_live = live;
            gc_lp += ((cm >> 1) - gc_lp) >> 1;  /* (the tail darker as it goes) */
            gc_buf[gc_w & (GC_N - 1u)] = (int16_t)softq(dry + mul15(mul15(gc_lp, cgain), cfb));
            gc_w++;
            o[0] += mul15(dl, dmix) + mul15(mul15(cl, cgain), cmix);
            o[1] += mul15(dr, dmix) + mul15(mul15(cr, cgain), cmix);
            int32_t pk = 0;
            for (uint32_t c = 0; c < 2u; c++) {
                o[c] = mul15(o[c], lvl);
                out_dc[c] += o[c] - (out_dc[c] >> 9);
                o[c] -= out_dc[c] >> 9;
                int32_t a = o[c] < 0 ? -o[c] : o[c];
                if (a > pk) pk = a;
            }
            /* the limiter: the peak at once, the gain down in a third of a millisecond and back up slowly; then
             * clean up to KNEE and a soft shoulder to the ceiling (16000) for what slips by */
            if (pk > lim_env) lim_env = pk; else lim_env -= lim_env >> 13;
            int32_t gt = lim_env > LIM_T ? (int32_t)((uint32_t)LIM_T * 32768u / (uint32_t)lim_env) : Q15;
            lim_g += gt < lim_g ? (gt - lim_g) >> 4 : (gt - lim_g) >> 11;
            for (uint32_t c = 0; c < 2u; c++) {
                int32_t v = mul15(o[c], lim_g), a = v < 0 ? -v : v;
                if (a > KNEE) {
                    int32_t ee = clampi(a - KNEE, 0, 16383);
                    a = KNEE + mul15(softq(ee << 3), 16000 - KNEE);
                    v = v < 0 ? -a : a;
                }
                out[2u * (b + s) + c] += v;
            }
        }
        /* ---- once in a while: the levels */
        static uint32_t win;
        win += n;
        if (win >= 2048u) {
            win = 0;
            out_lev_pub = lim_env;
            lim_pub = lim_g;
        }
    }
}
