/* SPDX-License-Identifier: GPL-3.0-only */
/* VERBATIM: an FM-1 firmware on Dinghy. A TMS5100, the Speak & Spell's speech chip, with a word on every key: about
 * 600 words in memory, coded the way the chip reads them. Hold HOME and 27 new words are drawn at random; play them in
 * any order and the FM-1 says them, then bend the chip until the words come out as gibberish. Not for notes.
 *
 *   HOME  the 27 words, as they sit on the keys (three columns of nine). Knobs: PITCH, SPEED, MELODY, VIBRATO.
 *         Hold HOME: 27 new words. ALGORITHM: the DECK they are drawn from. SELECT: the last key's word, by hand
 *   EDIT  THROAT (THROAT, MOUTH, VOICING, BITS); EDIT again: BEND (GLITCH, STUTTER, BACKWARDS, BUZZ)
 *   ENV   how a key says its word: ATTACK, RELEASE, MODE (ONE SHOT, GATE, FREEZE, LOOP), SING (the vowel fills the note)
 *   FX    GRAIN DELAY (TIME, PITCH, FEEDBACK, MIX); FX again: GRAIN CLOUD (SIZE, DENSITY, SHIMMER, MIX)
 *   LFO   TARGET (PITCH, SPEED, THROAT, GLITCH), RATE, DEPTH, SHAPE. LFO again: on / off
 *   ARP   ARP again: OFF, WORDS (the held words one after another), NOTES (on this page the keys are notes: the words
 *         are sung on them, one after another). PATTERN, RATE, RANGE, GATE (NOTES: GLIDE). Hold ARP: LATCH
 *   SEQ   32 steps of words (a sentence), and MOTION (4 lanes of recorded knob moves). RATE, GATE, LENGTH, MOTION
 *   GLO   KEY (the keys set it here), SCALE (the notes the ARP sings on), TEMPO, SWING; GLO again: MIDI CH, SYNC
 *   SEL   SAY IT AGAIN: the last words you played, again. Hold SEL: the same words, the other way round
 *   OCT   the voice an octave down or up (-2 .. +2)
 *   PLAY  the transport (the SEQ, the motion lanes)   REC  record words into the SEQ; with PLAY, knob moves
 *   PRESETS the voices.  SAVE the voice into a USER slot, and the words on the keys
 *
 * The files: verbatim.h (the chip, the voice, the ARP and SEQ, the grains, the limiter; the audio interrupt), this file
 * (the words on the keys, the voices, the motion lanes, the pages). platform.c and the kit_*.h are Dinghy's. */
#include <stdint.h>
#define APP_NAME "VERBATIM"
static void app_idle(void);
static void clock_rt(uint32_t st);
#define LCD_IDLE app_idle                       /* while the screen's DMA runs: MIDI in */
#define MIDI_RT_HOOK(st) clock_rt(st)           /* clock and transport as they arrive: kit_clock.h */
#define LCD_MIRROR 1                            /* FM-1 Mirror: kit_mirror.h */
#define CV_MAX (240u * 150u)
#define BACKUP_TAG0 'V'
#define BACKUP_TAG1 'B'
#include "platform.c"
#if BOARD_SMK37
#include "smk_wheel.h"
#endif

#include "kit_clock.h"
#include "verbatim.h"

static void live_note(uint32_t on, uint32_t note, uint32_t vel);
static void live_panic(void);
static void midi_program(uint32_t p);
static void midi_cc(uint32_t n, uint32_t v);
#define MIDI_NOTE(on, note, vel) live_note(on, note, vel)
#define MIDI_PANIC() live_panic()
#define MIDI_PROGRAM(p) midi_program(p)
#define MIDI_CC(n, v) midi_cc(n, v)
#include "kit_midi.h"

static void app_audio(int32_t *out, uint32_t frames)
{
    clock_audio(frames);
    verbatim_block(out, frames);
    int32_t vol = midi_vol_q15();
    for (uint32_t i = 0; i < 2u * frames; i++) out[i] = (out[i] * (vol >> 2)) >> 13;
}

#include "kit_mirror.h"
#define BACKUP_STOP() (live_panic(), clock_stop())
#include "kit_backup.h"

/* ---------------------------------------------------------------------------------------------- settings
 * How you play, not the voice: the deck, the words on the keys, the tempo... SAVE keeps them with the MIDI settings. */
#define LONG_MS 700u
#define SET_VER 2u
#define NKEYS 27u
static struct {
    uint8_t ver, ch, sync_int, tempo, deck;
    int8_t octave;                              /* OCT- / OCT+ */
    uint8_t key, scale;                         /* GLO: the key (0 = C) and the scale the ARP's NOTES are sung in */
    uint16_t keymap[NKEYS];                     /* the word on each key */
    uint8_t swing, pad2;                        /* GLO: SWING (0 .. 100) */
} set;

static char *put_num(char *p, int32_t v, int sign)
{
    char tmp[12];
    uint32_t n = 0, u = (uint32_t)(v < 0 ? -v : v);
    if (v < 0) *p++ = '-';
    else if (sign && v > 0) *p++ = '+';
    do { tmp[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n) *p++ = tmp[--n];
    *p = 0;
    return p;
}

static char *put_str(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    *p = 0;
    return p;
}
/* ---- KEY and SCALE (GLO), BUOY's and ORRERY's scales: an ARP note is the key's note snapped into the scale */
#include "scale.h"
#define SCALE_DEFAULT 1u                        /* MAJOR */
static const char *const pc_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static void scale_apply(void) { scale_select(set.scale); scale_now.transpose = (int8_t)set.key; }
static int32_t snap_pitch(int32_t note) { return scale_step_pitch(scale_note_step(note)); }   /* (Q8) */
static int32_t key_offset(void) { return ((int32_t)set.key + 6) % 12 - 6; }   /* the key from C, -6 .. +5 */
#define SING_LOW 41                             /* the lowest key sings F2 (87 Hz): the chip's own voice sits near A2 */

static const char *word_name(uint32_t w) { return w < NWORDS ? word_names + word_name_off[w] : "?"; }

/* ---------------------------------------------------------------------------------------------- the decks
 * ALGORITHM: where HOLD HOME draws the words from. ALL: any word. SENTENCE: each column of nine keys is a sentence
 * (THE / GREEN / PARROT / EATS / A / TINY / MOON / SLOWLY / BECAUSE), each key drawn from the kind of word its place
 * asks for. SPELL: the alphabet and SPELL (in order; HOLD HOME mixes them up). NUMBERS: 27 of the numbers, counting
 * up. The rest: a kind of words each. */
enum { D_ALL, D_SENTENCE, D_SPELL, D_NUMBERS };
static uint32_t rnd_ui = 0x9E3779B9u;
static uint16_t spell_word;                     /* the word SPELL */

static uint32_t pick(uint32_t kinds, const uint16_t *avoid, uint32_t navoid)   /* a word of these kinds, not yet taken */
{
    uint32_t count = 0;
    for (uint32_t w = 0; w < NWORDS; w++) if (!kinds || (kinds >> word_kind[w] & 1u)) count++;
    for (uint32_t tries = 0; tries < 40u && count; tries++) {
        uint32_t r = (rnd_next(&rnd_ui) << 8 | (rnd_next(&rnd_ui) & 255u)) % count, w = 0;
        for (w = 0; w < NWORDS; w++) if (!kinds || (kinds >> word_kind[w] & 1u)) { if (!r) break; r--; }
        uint32_t taken = 0;
        for (uint32_t i = 0; i < navoid; i++) if (avoid[i] == w) taken = 1;
        if (!taken || tries == 39u) return w;
    }
    return 0;
}

static void deal(uint8_t ordered)               /* 27 words from the deck onto the keys */
{
    uint16_t m[NKEYS];
    uint32_t d = set.deck % NDECKS;
    rnd_ui ^= fm1_ms * 2654435761u;             /* (how long HOME was held, to the millisecond: a new draw each time) */
    if (d == D_SPELL) {
        uint32_t n = 0;
        for (uint32_t w = 0; w < NWORDS && n < 26u; w++) if (word_kind[w] == K_LETTER) m[n++] = (uint16_t)w;
        m[n++] = spell_word;
        if (!ordered)
            for (uint32_t i = NKEYS - 1u; i > 0; i--) { uint32_t j = rnd_next(&rnd_ui) % (i + 1u); uint16_t t = m[i]; m[i] = m[j]; m[j] = t; }
    } else {
        for (uint32_t k = 0; k < NKEYS; k++)
            m[k] = (uint16_t)pick(d == D_SENTENCE ? sentence_kinds[k % 9u] : deck_kinds[d], m, k);
        if (d == D_NUMBERS)                     /* (counting up) */
            for (uint32_t i = 1; i < NKEYS; i++) { uint16_t t = m[i]; int32_t j = (int32_t)i - 1; while (j >= 0 && m[j] > t) { m[j + 1] = m[j]; j--; } m[j + 1] = t; }
    }
    for (uint32_t k = 0; k < NKEYS; k++) set.keymap[k] = m[k];
}

/* ---------------------------------------------------------------------------------------------- the voice
 * Every setting of a voice is one byte in pat.v[]: the pages, SAVE, the motion lanes all work on it by number. */
enum {
    PR_PITCH = 0, PR_SPEED, PR_MELODY, PR_VIBRATO,
    PR_THROAT, PR_MOUTH, PR_VOICING, PR_BITS,
    PR_GLITCH, PR_STUTTER, PR_BACKWARDS, PR_BUZZ,
    PR_ATK, PR_REL, PR_MODE, PR_SING,
    PR_GD_TIME, PR_GD_PITCH, PR_GD_FB, PR_GD_MIX,
    PR_GC_SIZE, PR_GC_DENSITY, PR_GC_SHIMMER, PR_GC_MIX,
    PR_LFO_TGT, PR_LFO_RATE, PR_LFO_DEPTH, PR_LFO_SHAPE, PR_LFO_ON,
    PR_ARP_PAT, PR_ARP_RATE, PR_ARP_OCT, PR_ARP_GATE, PR_ARP_ON, PR_ARP_LATCH,
    PR_GLIDE, PR_LEVEL,
    NPARAM
};
static const char *const echo_time_names[] = {"1/16", "1/8", "1/8 D", "1/4", "1/4 D", "1/2"};
static const uint16_t echo_quarters_q8[] = {64, 128, 192, 256, 384, 512};
#define ECHO_TIMES 6u
typedef struct { uint8_t lo, hi, step; } pdef_t;
static pdef_t pdef[NPARAM];
static void pdef_set(uint32_t id, uint32_t n, uint8_t lo, uint8_t hi, uint8_t step)
{
    for (uint32_t k = 0; k < n; k++) { pdef[id + k].lo = lo; pdef[id + k].hi = hi; pdef[id + k].step = step; }
}
static void pdef_init(void)
{
    pdef_set(0, NPARAM, 0, 100, 2);             /* (a percentage, unless said otherwise) */
    pdef_set(PR_PITCH, 1, 0, 48, 1);            /* (24: as spoken) */
    pdef_set(PR_MOUTH, 1, 0, 16, 1);            /* (8: as spoken) */
    pdef_set(PR_THROAT, 1, 0, 48, 1);           /* (24: 8 kHz) */
    pdef_set(PR_BUZZ, 1, 0, BUZZES - 1, 1);
    pdef_set(PR_MODE, 1, 0, MODES - 1, 1);
    pdef_set(PR_GD_TIME, 1, 0, ECHO_TIMES - 1, 1);
    pdef_set(PR_GD_PITCH, 1, 0, GRAIN_PITCHES - 1, 1);
    pdef_set(PR_LFO_TGT, 1, 0, LFO_TARGETS - 1, 1);
    pdef_set(PR_LFO_SHAPE, 1, 0, LFO_SHAPES - 1, 1);
    pdef_set(PR_LFO_ON, 1, 0, 1, 1);
    pdef_set(PR_ARP_PAT, 1, 0, ARP_PATTERNS - 1, 1);
    pdef_set(PR_ARP_RATE, 1, 0, ARP_RATES - 1, 1);
    pdef_set(PR_ARP_OCT, 1, 1, 3, 1);
    pdef_set(PR_ARP_GATE, 1, 5, 100, 5);
    pdef_set(PR_ARP_ON, 1, 0, 2, 1);            /* (OFF, WORDS, NOTES) */
    pdef_set(PR_ARP_LATCH, 1, 0, 1, 1);
}
static uint8_t param_discrete(uint8_t id) { return pdef[id].hi - pdef[id].lo < 25u; }

typedef struct { uint8_t v[NPARAM]; uint8_t pad[64 - NPARAM]; } patch_t;
static patch_t pat;

#define FACTORY 9u
#define USERS 8u
static const char *const factory_names[FACTORY] = {
    "VERBATIM", "ROBOT", "WHISPER", "GIANT", "CHIPMUNK", "BROKEN TOY", "CATHEDRAL", "MIRROR", "SINGER"
};
/* a factory voice: the defaults, then these settings changed (number, value; 0xFF ends it) */
static const uint8_t factory_diff[FACTORY][40] = {
    {0xFF},
    {PR_VOICING, 100, PR_MELODY, 0, PR_BUZZ, BZ_SAW, PR_PITCH, 22, PR_GD_MIX, 30, PR_GD_FB, 30, PR_GD_TIME, 1, 0xFF},
    {PR_VOICING, 0, PR_SPEED, 40, PR_GC_SIZE, 70, PR_GC_MIX, 50, PR_GC_DENSITY, 80, PR_LEVEL, 90, 0xFF},
    {PR_THROAT, 10, PR_PITCH, 13, PR_SPEED, 32, PR_SING, 60, PR_GD_PITCH, GP_DOWN, PR_GD_MIX, 34, PR_GD_FB, 30, PR_GD_TIME, 3,
     PR_GC_SIZE, 80, PR_GC_MIX, 30, 0xFF},
    {PR_THROAT, 40, PR_PITCH, 36, PR_SPEED, 66, PR_MELODY, 70, 0xFF},
    {PR_GLITCH, 34, PR_STUTTER, 40, PR_BITS, 40, PR_BUZZ, BZ_PULSE, 0xFF},
    {PR_MELODY, 100, PR_SING, 80, PR_MODE, MODE_FREEZE, PR_ATK, 30, PR_REL, 60, PR_GC_SIZE, 100, PR_GC_MIX, 64, PR_GC_DENSITY, 100, PR_GC_SHIMMER, 34,
     PR_LFO_ON, 1, PR_LFO_TGT, LT_PITCH, PR_LFO_RATE, 40, PR_LFO_DEPTH, 6, 0xFF},
    {PR_BACKWARDS, 100, PR_GD_PITCH, GP_REVERSE, PR_GD_MIX, 50, PR_GD_FB, 40, PR_GD_TIME, 2, PR_GC_MIX, 24, PR_BUZZ, BZ_5220, 0xFF},
    {PR_BUZZ, BZ_5220, PR_SING, 100, PR_GLIDE, 50, PR_VIBRATO, 40, PR_ARP_ON, 2, PR_ARP_LATCH, 1, PR_ARP_RATE, 4, PR_ATK, 6,
     PR_REL, 30, PR_GC_MIX, 40, PR_GC_SIZE, 60, PR_GC_SHIMMER, 20, 0xFF},
};

static struct { uint32_t magic; patch_t user[USERS]; } store;
#define PRESET_MAGIC 0x33425256u                /* "VRB3" (singing: the voices' layout changed) */
#define PRESET_BLOB 0u
static uint8_t preset, last_user = FACTORY;

static void preset_name(uint8_t p, char *b)
{
    if (p < FACTORY) { put_str(b, factory_names[p]); return; }
    put_str(b, "USER ");
    b[5] = (char)('1' + p - FACTORY);
    b[6] = 0;
}

static int patch_ok(const patch_t *s)           /* a voice read from flash, checked value by value */
{
    for (uint32_t i = 0; i < NPARAM; i++) if (s->v[i] < pdef[i].lo || s->v[i] > pdef[i].hi) return 0;
    return 1;
}

static void defaults_into(patch_t *p)
{
    for (uint32_t k = 0; k < sizeof p->pad; k++) p->pad[k] = 0;
    for (uint32_t k = 0; k < NPARAM; k++) p->v[k] = 0;
    p->v[PR_PITCH] = 24; p->v[PR_SPEED] = 50; p->v[PR_MELODY] = 50; p->v[PR_VIBRATO] = 0; p->v[PR_LEVEL] = 80;
    p->v[PR_GLIDE] = 40;
    p->v[PR_THROAT] = 24; p->v[PR_MOUTH] = 8; p->v[PR_VOICING] = 50; p->v[PR_BITS] = 100;
    p->v[PR_BUZZ] = BZ_5100;
    p->v[PR_ATK] = 0; p->v[PR_REL] = 10; p->v[PR_MODE] = MODE_ONESHOT; p->v[PR_SING] = 0;
    p->v[PR_GD_TIME] = 2; p->v[PR_GD_PITCH] = GP_UNISON; p->v[PR_GD_FB] = 30; p->v[PR_GD_MIX] = 0;
    p->v[PR_GC_SIZE] = 40; p->v[PR_GC_DENSITY] = 50; p->v[PR_GC_SHIMMER] = 0; p->v[PR_GC_MIX] = 20;
    p->v[PR_LFO_TGT] = LT_PITCH; p->v[PR_LFO_RATE] = 50; p->v[PR_LFO_DEPTH] = 10; p->v[PR_LFO_SHAPE] = LS_SINE;
    p->v[PR_ARP_PAT] = AP_UP; p->v[PR_ARP_RATE] = RATE_8TH; p->v[PR_ARP_OCT] = 1; p->v[PR_ARP_GATE] = 90;
}

static void factory_patch(uint8_t i, patch_t *p)
{
    defaults_into(p);
    const uint8_t *d = factory_diff[i % FACTORY];
    for (uint32_t k = 0; k + 1u < sizeof factory_diff[0] && d[k] != 0xFF; k += 2)
        if (d[k] < NPARAM) p->v[d[k]] = d[k + 1];
}

static void preset_load(uint8_t p)
{
    if (p >= FACTORY + USERS) p = 0;
    preset = p;
    patch_t next;
    if (p < FACTORY) factory_patch(p, &next);
    else { next = store.user[p - FACTORY]; if (!patch_ok(&next)) factory_patch(p % FACTORY, &next); }
    pat = next;
    if (p >= FACTORY) last_user = p;
}

static void presets_init(void)
{
    if (blob_load(PRESET_BLOB, &store, sizeof store) < 0 || store.magic != PRESET_MAGIC) {
        store.magic = PRESET_MAGIC;
        for (uint32_t i = 0; i < USERS; i++) factory_patch((uint8_t)i, &store.user[i]);
    }
    for (uint32_t i = 0; i < USERS; i++) if (!patch_ok(&store.user[i])) factory_patch((uint8_t)i, &store.user[i]);
}

static void midi_program(uint32_t p) { preset_load((uint8_t)(p % (FACTORY + USERS))); }

/* ------------------------------------------------------------------------------------- the derived settings */
static uint32_t blocks_of(uint32_t ms) { uint32_t b = ms * 2756u / 1000u; return b ? b : 1u; }
static uint32_t lfo_mhz(void)                   /* 0.02 .. 10 Hz, in thousandths */
{
    uint32_t e = pat.v[PR_LFO_RATE] * 9u * 768u / 100u, oct = e / 768u;
    return ((20u * (exp2_q30[e % 768u] >> 14)) >> 16) << oct;
}
static uint32_t bpm_now(void) { uint32_t b = (clock_bpm10() + 5u) / 10u; return b < 30u ? 30u : b > 300u ? 300u : b; }
enum { MO_OFF, MO_HALF, MO_ONE, MO_DOUBLE, MO_BACK, MOTION_SPEEDS };
static const char *const motion_names[MOTION_SPEEDS] = {"OFF", "HALF", "AS RECORDED", "DOUBLE", "BACKWARDS"};
static struct { uint8_t rate, gate, motion, pad; } seqset = {RATE_8TH, 90, MO_ONE, 0};   /* (RATE: arp_div's) */
static uint32_t echo_samples(void)
{
    uint32_t s = 2646000u / bpm_now() * echo_quarters_q8[pat.v[PR_GD_TIME] % ECHO_TIMES] >> 8;
    return s > GD_N - 9000u ? GD_N - 9000u : s;
}
static uint32_t speed_pct(void)                 /* SPEED: 25 .. 400 % (two octaves either way of 100 %, 50 the middle) */
{
    return (100u * pitch_hz_q8(69 * 256 + ((int32_t)pat.v[PR_SPEED] - 50) * 12 * 256 / 25) + 56320u) / 112640u;
}
static uint32_t chip_khz10(void)                /* THROAT: the chip's clock, in tenths of a kHz */
{
    return (80u * pitch_hz_q8(69 * 256 + ((int32_t)pat.v[PR_THROAT] - 24) * 256 / 2) + 56320u) / 112640u;
}
static uint32_t bits_a_frame(void)              /* BITS: a voiced frame's bits, the low ones dropped */
{
    uint32_t d8 = (100u - pat.v[PR_BITS]) * 256u / 100u, n = 1u;   /* (REPEAT) */
    static const uint8_t fb[12] = {4, 5, 5, 5, 4, 4, 4, 4, 4, 3, 3, 3};
    for (uint32_t i = 0; i < 12u; i++) n += fb[i] - ((d8 * (fb[i] - 1u) + 128u) >> 8);
    return n;
}
static uint32_t rel_index(void) { return pat.v[PR_REL] * 85u / 100u; }

static void sound_publish(void)
{
    uint32_t bpm = bpm_now();
    pitch_off = ((int32_t)pat.v[PR_PITCH] - 24) * 256 + set.octave * 12 * 256;
    frame_q8 = (int32_t)(282240u * 100u / speed_pct());
    melody_q8 = pat.v[PR_MELODY] * 512 / 100;
    level_q15 = pat.v[PR_LEVEL] * 327;
    throat_q8 = ((int32_t)pat.v[PR_THROAT] - 24) * 128;   /* (half a semitone a step: an octave either way) */
    mouth = (int32_t)pat.v[PR_MOUTH] - 8;
    voicing = pat.v[PR_VOICING];
    drop_q8 = (100u - pat.v[PR_BITS]) * 256u / 100u;
    glitch_q16 = pat.v[PR_GLITCH] * pat.v[PR_GLITCH] * 3u;
    stutter_q16 = pat.v[PR_STUTTER] * pat.v[PR_STUTTER] * 3u;
    backwards_q16 = pat.v[PR_BACKWARDS] >= 100u ? 65535u : pat.v[PR_BACKWARDS] * 655u;
    buzz = pat.v[PR_BUZZ];
    atk_step = pat.v[PR_ATK] ? (int32_t)(32767u / blocks_of(time_ms[pat.v[PR_ATK] * 70u / 100u])) : Q15;
    if (!atk_step) atk_step = 1;
    rel_fall = (int32_t)fall_q24[rel_index()];
    mode = pat.v[PR_MODE];
    sing_amt = pat.v[PR_SING];
    vib_depth_q8 = pat.v[PR_VIBRATO] * 154 / 100;   /* (to 0.6 of a semitone either way) */
    glide_k = pat.v[PR_GLIDE] ? 65536u * 3u / (blocks_of(time_ms[pat.v[PR_GLIDE] * 60u / 100u]) + 3u) : 65536u;
    lfo_inc = lfo_mhz() * 97392u / 1000u;
    lfo_on_now = pat.v[PR_LFO_ON];
    lfo_depth_q15 = pat.v[PR_LFO_DEPTH] * 327;
    lfo_target = pat.v[PR_LFO_TGT];
    lfo_shape = pat.v[PR_LFO_SHAPE];
    gd_len = echo_samples();
    gd_pitch = pat.v[PR_GD_PITCH];
    gd_fb_q15 = pat.v[PR_GD_FB] * 300;          /* (to 0.92: long, but it fades) */
    gd_mix_q15 = pat.v[PR_GD_MIX] * 400;
    gc_size = pat.v[PR_GC_SIZE];
    gc_density = pat.v[PR_GC_DENSITY];
    gc_shimmer_q16 = pat.v[PR_GC_SHIMMER] * 655u;
    gc_mix_q15 = pat.v[PR_GC_MIX] * 450;
    arp_on = pat.v[PR_ARP_ON] != 0;
    arp_notes = pat.v[PR_ARP_ON] == 2u;
    arp_pattern = pat.v[PR_ARP_PAT];
    arp_rate = pat.v[PR_ARP_RATE];
    arp_octaves = pat.v[PR_ARP_OCT];
    arp_gate_q8 = pat.v[PR_ARP_GATE] * 256u / 100u;
    seq_rate = seqset.rate % ARP_RATES;
    for (uint32_t k = 0; k < NKEYS; k++) key_word[k] = set.keymap[k];
    seq_gate_q8 = seqset.gate * 256u / 100u;
    seq_xp = key_offset() * 256;
    swing_pct = set.swing;
    fx_bpm = bpm;
}

/* ---------------------------------------------------------------------------------------------- playing
 * A key says its word (through the ARP when it is on). The words played by hand are remembered for SAY IT AGAIN. */
static uint8_t held_key[HELD_MAX], held_n;
static uint8_t rec_on;
static uint8_t last_key;                        /* the last key played (SELECT changes its word) */
static uint8_t edit2;                           /* EDIT: the BEND page */

static void held_publish(void)
{
    held_pub.n = 0;
    for (uint8_t i = 0; i < held_n; i++) {
        held_pub.key[i] = held_key[i];
        held_pub.pitch[i] = (int16_t)(pat.v[PR_ARP_ON] == 2u ? snap_pitch(SING_LOW + held_key[i]) : key_offset() * 256);
    }
    held_pub.n = held_n;
    held_seq++;
}
static void held_add(uint8_t key)
{
    for (uint8_t i = 0; i < held_n; i++) if (held_key[i] == key) return;
    if (held_n < HELD_MAX) held_key[held_n++] = key;
    held_publish();
}
static void held_remove(uint8_t key)
{
    for (uint8_t i = 0; i < held_n; i++)
        if (held_key[i] == key) { for (uint8_t j = i; j + 1u < held_n; j++) held_key[j] = held_key[j + 1u]; held_n--; break; }
    held_publish();
}

static uint32_t down_map;                       /* the keys down (a bit each) */
static void arp_take(uint8_t on, uint8_t key)
{
    uint32_t was_down = down_map >> key & 1u;
    if (on && pat.v[PR_ARP_LATCH] && !down_map) { held_n = 0; held_publish(); }
    if (on) down_map |= 1u << key; else down_map &= ~(1u << key);
    if (on) held_add(key);
    else if (was_down && !pat.v[PR_ARP_LATCH]) held_remove(key);
}
static void arp_unlatch(void)
{
    uint8_t keep[HELD_MAX], n = 0;
    for (uint8_t i = 0; i < held_n; i++) if (down_map >> held_key[i] & 1u) keep[n++] = held_key[i];
    for (uint8_t i = 0; i < n; i++) held_key[i] = keep[i];
    held_n = n;
    held_publish();
}

/* SAY IT AGAIN: the words played by hand; a pause of 3 seconds starts a new sentence */
#define SAID_MAX 16u
static uint16_t said[SAID_MAX];
static uint8_t said_n, again_n, again_pos, again_back;
static uint32_t said_at, again_at;
static void remember(uint32_t word)
{
    if (fm1_ms - said_at > 3000u) said_n = 0;
    said_at = fm1_ms;
    if (said_n == SAID_MAX) { for (uint32_t i = 1; i < SAID_MAX; i++) said[i - 1u] = said[i]; said_n--; }
    said[said_n++] = (uint16_t)word;
}
static void say_again(uint8_t back) { again_n = said_n; again_pos = 0; again_back = back; again_at = 0; said_at = fm1_ms; }

static void seq_record(uint32_t key);
static uint32_t as_note;                        /* the keys pressed as notes (ARP NOTES, on its page), a bit each */
static void play_key(uint8_t on, uint8_t key, uint8_t on_arp_page)   /* a key: a word (or into the ARP), or a note */
{
    key %= NKEYS;
    uint32_t word = set.keymap[key], ch_out = midi_out_ch(), note = 53u + key;
    if (on) as_note = (as_note & ~(1u << key)) | (uint32_t)(pat.v[PR_ARP_ON] == 2u && on_arp_page) << key;
    if (as_note >> key & 1u) {                  /* NOTES: the key is a note for the ARP to sing on */
        note = (uint32_t)((snap_pitch(SING_LOW + key) + 128) >> 8);
        if (on) midi_send(0x90u | ch_out, note, 100u); else midi_send(0x80u | ch_out, note, 0);
        arp_take(on, key);
        return;
    }
    if (on) midi_send(0x90u | ch_out, note, 100u);
    else midi_send(0x80u | ch_out, note, 0);
    if (on) { last_key = key; again_n = 0; }
    if (pat.v[PR_ARP_ON] == 1u) arp_take(on, key);
    else ev_send(on ? EV_ON : EV_OFF, word, 0);
    if (on) remember(word);
    if (on && rec_on) seq_record(key);
}

static void all_off(void)
{
    held_n = 0;
    down_map = 0;
    held_publish();
    ev_send(EV_ALL_OFF, 0, 0);
    again_n = 0;
}

static const char *message;
static uint32_t message_at;
static void say(const char *text) { message = text; message_at = fm1_ms; }

/* ---------------------------------------------------------------------------------------------------- SEQ */
static uint8_t rec_fresh;
static void seq_record(uint32_t key)            /* (key: NKEYS for a rest) */
{
    uint8_t v = key < NKEYS ? (uint8_t)(key + 1u) : 0;
    if (clk_run && seq.n && seq_step_pub >= 0) { seq.key[seq_step_pub % seq.n] = v; return; }
    if (rec_fresh) { seq.n = 0; rec_fresh = 0; }
    if (seq.n < SEQ_MAX) { seq.key[seq.n] = v; seq.n++; }
}

/* ---------------------------------------------------------------------------------------------- MOTION
 * Four lanes, each one setting's moves over the loop (the SEQ's length, or two bars with no SEQ): 64 points, played
 * back in straight lines between them (a setting of a few choices: from choice to choice). A knob turned with REC on
 * and PLAY running is written into a lane (its own, or a free one); turned without REC, the lane lets go of it until
 * the loop comes round again. */
#define LANES 4u
#define PTS 64u
static struct { uint8_t id, suspended, pad[2]; uint8_t pt[PTS]; } lane[LANES] = {{0xFF}, {0xFF}, {0xFF}, {0xFF}};
static uint8_t writing = 0xFF;
static uint32_t writing_at, write_last;
static int32_t motion_pos_prev = -1;

static uint32_t motion_loop_ticks(void) { return seq.n ? seq.n * (uint32_t)arp_div[seq_rate % ARP_RATES] : 192u; }
static int32_t motion_pos(void)
{
    if (!clk_run || seqset.motion == MO_OFF) return -1;
    uint32_t L = motion_loop_ticks(), t = clk_tick;
    if (seqset.motion == MO_HALF) L *= 2u;
    if (seqset.motion == MO_DOUBLE) t *= 2u;
    int32_t p = (int32_t)((t % L) * PTS * 256u / L);
    return seqset.motion == MO_BACK ? (int32_t)(PTS * 256u) - 1 - p : p;
}
static uint32_t lanes_used(void) { uint32_t n = 0; for (uint32_t i = 0; i < LANES; i++) n += lane[i].id != 0xFF; return n; }

static void motion_touch(uint8_t id, uint8_t before)
{
    int32_t pos = motion_pos();
    uint32_t i;
    for (i = 0; i < LANES; i++) if (lane[i].id == id) break;
    if (!(rec_on && pos >= 0)) {
        if (i < LANES && pos >= 0) lane[i].suspended = 1;
        return;
    }
    if (i == LANES) {
        for (i = 0; i < LANES; i++) if (lane[i].id == 0xFF) break;
        if (i == LANES) { say("MOTION: 4 LANES FULL (HOLD REC: CLEAR)"); return; }
        lane[i].id = id;
        for (uint32_t k = 0; k < PTS; k++) lane[i].pt[k] = before;
    }
    if (writing != i) write_last = (uint32_t)pos >> 8;
    writing = (uint8_t)i;
    writing_at = fm1_ms;
    lane[i].suspended = 0;
}

static void motion_clear(void)
{
    for (uint32_t i = 0; i < LANES; i++) { lane[i].id = 0xFF; lane[i].suspended = 0; }
    writing = 0xFF;
}

static void motion_poll(uint32_t now)
{
    int32_t pos = motion_pos();
    if (pos < 0) { writing = 0xFF; motion_pos_prev = -1; return; }
    uint8_t wrapped = motion_pos_prev >= 0 && (seqset.motion == MO_BACK ? pos > motion_pos_prev : pos < motion_pos_prev);
    motion_pos_prev = pos;
    if (wrapped) for (uint32_t i = 0; i < LANES; i++) lane[i].suspended = 0;
    if (writing != 0xFF && (!rec_on || now - writing_at > 500u)) writing = 0xFF;
    uint32_t at = (uint32_t)pos >> 8;
    if (writing != 0xFF) {
        uint8_t v = pat.v[lane[writing].id];
        uint32_t k = write_last;
        for (uint32_t n = 0; n < PTS && k != at; n++) { k = seqset.motion == MO_BACK ? (k + PTS - 1u) % PTS : (k + 1u) % PTS; lane[writing].pt[k] = v; }
        lane[writing].pt[at] = v;
        write_last = at;
    }
    for (uint32_t i = 0; i < LANES; i++) {
        if (lane[i].id == 0xFF || lane[i].suspended || i == writing) continue;
        int32_t a = lane[i].pt[at], b = lane[i].pt[(at + 1u) % PTS], f = pos & 255;
        if (seqset.motion == MO_BACK) b = lane[i].pt[(at + PTS - 1u) % PTS], f = 255 - f;
        int32_t v = a + (((b - a) * f + 128) >> 8);
        if (param_discrete(lane[i].id)) v = f < 128 ? a : b;
        uint8_t id = lane[i].id;
        pat.v[id] = (uint8_t)clampi(v, pdef[id].lo, pdef[id].hi);
    }
}

/* ---------------------------------------------------------------------------------------------- MIDI in
 * A note says the word of the key it falls on: F3 is the first key, and every 27 notes the keys come round again. */
static void live_note(uint32_t on, uint32_t note, uint32_t vel)
{
    (void)vel;
    uint8_t key = (uint8_t)(((int32_t)(note & 127u) - 53 + 27 * 5) % 27);
    if (pat.v[PR_ARP_ON] == 1u) arp_take((uint8_t)on, key);
    else ev_send(on ? EV_ON : EV_OFF, set.keymap[key], 0);
    if (on) { last_key = key; remember(set.keymap[key]); }
    if (on && rec_on) seq_record(key);
}
static void live_panic(void) { all_off(); }
static void midi_cc(uint32_t n, uint32_t v)
{
    uint32_t pct = v * 100u / 127u;
    if (n == 1u) { pat.v[PR_LFO_DEPTH] = (uint8_t)pct; if (v) pat.v[PR_LFO_ON] = 1; }   /* the mod wheel */
    if (n == 20u) pat.v[PR_PITCH] = (uint8_t)(v * 48u / 127u);
    if (n == 21u) pat.v[PR_SPEED] = (uint8_t)pct;
    if (n == 22u) pat.v[PR_MELODY] = (uint8_t)pct;
    if (n == 23u) pat.v[PR_THROAT] = (uint8_t)(v * 48u / 127u);
    if (n == 24u) pat.v[PR_MOUTH] = (uint8_t)(v * 16u / 127u);
    if (n == 25u) pat.v[PR_VOICING] = (uint8_t)pct;
    if (n == 26u) pat.v[PR_BITS] = (uint8_t)pct;
    if (n == 27u) pat.v[PR_GLITCH] = (uint8_t)pct;
    if (n == 28u) pat.v[PR_STUTTER] = (uint8_t)pct;
    if (n == 80u && v >= 64u) { deal(0); say("NEW WORDS"); }                   /* CC 80: new words */
}

/* -------------------------------------------------------------------------------------------- the screen
 * As LOOPHEADS, BUOY, PLUMB, SWELL, LARSEN, SKIRL, ORRERY (VERBATIM takes its pages from ORRERY): IBM Plex Mono, the
 * title and the battery on top, the SOUND LINE under it on every page, a picture, the four knobs numbered underneath,
 * a hint at the bottom. VERBATIM's colours: the green of an old display for the chip, amber for what it says now. */
#include "ui_font.h"
#include "verbatim_boot_logo.h"

#define C_BG RGB(14, 20, 17)
#define C_INK RGB(226, 232, 220)
#define C_INK_DIM RGB(112, 120, 112)
#define C_GREEN RGB(108, 214, 90)
#define C_GREEN_DIM RGB(48, 100, 44)
#define C_AMBER RGB(255, 186, 72)
#define C_AMBER_DIM RGB(130, 88, 30)
#define C_BLACKKEY RGB(140, 196, 210)
#define C_RED RGB(255, 92, 72)
#define C_OFF RGB(132, 142, 136)
#define C_RULE RGB(36, 50, 42)
#define C_GRAPH RGB(24, 36, 30)
#define UI_LEFT 15u
#define UI_WIDTH 210u
#define UI_FOOTER_Y 218u
#define UI_BATTERY_WIDTH 27u
#define LINE_Y 46u
#define PIC_Y 66u
#define PIC_H 64u
#define ROW_Y 136u
#define ROW_H 19u
#define BOOT_LOGO_MS 1800u

enum { P_HOME, P_FX, P_EDIT, P_ENV, P_LFO, P_ARP, P_SEQ, P_GLO };
static uint32_t deal_at = 0x80000000u;          /* HOLD HOME: the words spin for a moment */
#define DEAL_MS 450u

static void ui_text(uint32_t x, uint32_t y, uint32_t width, const felucca_font_t *font, const char *text, uint16_t color, int align)
{
    draw_text_box_bg(x, y, width, font, text, color, align, C_BG);
}
static void ui_divider(uint32_t y, uint16_t color) { lcd_fill(UI_LEFT, y, UI_WIDTH, 1, color); }
static void ui_footer(const char *hint, uint16_t color) { ui_text(UI_LEFT, UI_FOOTER_Y, UI_WIDTH, &UI_SMALL, hint, color, 1); }

static void ui_row(uint32_t knob, const char *label, const char *value, uint16_t value_colour)
{
    char n[3] = {(char)('1' + knob), ' ', 0};
    cv_begin(UI_WIDTH, UI_BODY.h, C_BG);
    if (*label || *value) {
        int32_t x = cv_text(0, 0, &UI_BODY, n, C_OFF, C_BG);
        if (*label) x = cv_text(x, 0, &UI_BODY, label, C_INK, C_BG);
        int32_t w = text_w(&UI_BODY, value);
        if (w <= (int32_t)UI_WIDTH - x) cv_text((int32_t)UI_WIDTH - w, 0, &UI_BODY, value, value_colour, C_BG);
        else cv_text((int32_t)UI_WIDTH - text_w(&UI_SMALL, value), ((int32_t)UI_BODY.h - (int32_t)UI_SMALL.h) / 2, &UI_SMALL, value, value_colour, C_BG);
    }
    cv_blit(UI_LEFT, ROW_Y + knob * ROW_H);
}

#if !BOARD_SMK37
static uint8_t read_battery_level(uint32_t now)
{
    static uint32_t last_read;
    static int32_t average;
    static uint8_t level = UINT8_MAX;
    if (now - last_read >= 250u) {
        last_read = now;
        int32_t raw = fm1_adc_read(FM1_ADC_BATT);
        if (raw > 0) {
            average = average ? average + (raw * 16 - average) / 4 : raw * 16;
            level = average >= 591 * 16 ? 3 : average >= 561 * 16 ? 2 : average >= 531 * 16 ? 1 : 0;
        }
    }
    return level;
}

static void draw_battery(uint8_t level)
{
    uint16_t outline = level == UINT8_MAX ? C_RULE : C_OFF;
    cv_begin(UI_BATTERY_WIDTH, 12, C_BG);
    cv_rect(0, 0, 24, 12, outline);
    cv_rect(1, 1, 22, 10, C_BG);
    cv_rect(24, 4, 3, 4, outline);
    if (level != UINT8_MAX)
        for (uint32_t i = 0; i < level; i++) cv_rect(3 + i * 6, 3, 5, 6, C_GREEN);
    cv_blit(UI_LEFT + UI_WIDTH - UI_BATTERY_WIDTH, 17);
}
#endif

static void draw_boot_logo(void)
{
    lcd_fill(0, 0, 240, 240, C_BG);
    uint32_t run = 0, remaining = 0;
    uint16_t color = 0;
    for (uint32_t y = 0; y < BOOT_LOGO_HEIGHT; y += cv_h) {
        cv_begin(BOOT_LOGO_WIDTH, BOOT_LOGO_HEIGHT - y, C_BG);
        uint16_t *pixel = cv_px;
        uint32_t pixels = cv_w * cv_h;
        while (pixels) {
            if (!remaining) {
                remaining = boot_logo_runs[run++];
                color = swap16(boot_logo_runs[run++]);
            }
            uint32_t count = remaining < pixels ? remaining : pixels;
            remaining -= count;
            pixels -= count;
            while (count--) *pixel++ = color;
        }
        cv_blit(BOOT_LOGO_X, BOOT_LOGO_Y + y);
    }
    ui_text(UI_LEFT, 214, UI_WIDTH, &UI_SMALL, "v" APP_VER, C_OFF, 1);
}

static void fmt(char *b, int32_t v, const char *unit) { put_str(put_num(b, v, 0), unit); }
static void fmt_ms(char *b, uint32_t ms)
{
    if (ms < 1000u) { fmt(b, (int32_t)ms, " MS"); return; }
    char *p = put_num(b, (int32_t)(ms / 1000u), 0);
    if (ms < 10000u && ms % 1000u) { *p++ = '.'; *p++ = (char)('0' + ms % 1000u / 100u); }
    put_str(p, " S");
}
static void fmt_hz(char *b, uint32_t mhz)
{
    char *p;
    if (mhz < 1000u) { p = put_str(b, "0."); *p++ = (char)('0' + mhz / 100u); *p++ = (char)('0' + mhz / 10u % 10u); put_str(p, " HZ"); return; }
    p = put_num(b, (int32_t)(mhz / 1000u), 0);
    *p++ = '.'; *p++ = (char)('0' + mhz % 1000u / 100u);
    put_str(p, " HZ");
}
static void cv_disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    for (int32_t dy = -r; dy <= r; dy++)
        for (int32_t dx = -r; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r + r / 2) cv_pset(cx + dx, cy + dy, c);
}
static uint32_t isqrt32(uint32_t v)
{
    uint32_t r = 0, b = 1u << 30;
    while (b > v) b >>= 2;
    while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
    return r;
}
static uint16_t blend(uint16_t a, uint16_t b, int32_t t)   /* RGB565: a .. b, t 0 .. 256 */
{
    t = clampi(t, 0, 256);
    int32_t ra = a >> 11, ga = (a >> 5) & 63, ba = a & 31, rb = b >> 11, gb = (b >> 5) & 63, bb = b & 31;
    return (uint16_t)(((ra + (rb - ra) * t / 256) << 11) | ((ga + (gb - ga) * t / 256) << 5) | (ba + (bb - ba) * t / 256));
}

/* --- values as words */
static void fmt_param(char *b, uint8_t id)
{
    uint8_t v = pat.v[id];
    switch (id) {
    case PR_PITCH: if (v == 24u) put_str(b, "AS SPOKEN"); else put_str(put_num(b, (int32_t)v - 24, 1), " SEMI"); return;
    case PR_SPEED: fmt(b, (int32_t)speed_pct(), "%"); return;
    case PR_MELODY: put_str(b, v == 0u ? "FLAT" : v == 50u ? "AS SPOKEN" : v >= 100u ? "SING-SONG" : ""); if (*b) return; fmt(b, v, "%"); return;
    case PR_THROAT: { uint32_t k = chip_khz10(); char *p = put_num(b, (int32_t)(k / 10u), 0); *p++ = '.'; *p++ = (char)('0' + k % 10u); put_str(p, " KHZ"); return; }
    case PR_MOUTH: if (v == 8u) put_str(b, "AS SPOKEN"); else put_num(b, (int32_t)v - 8, 1); return;
    case PR_VOICING: put_str(b, v == 0u ? "WHISPER" : v == 50u ? "AS SPOKEN" : v >= 100u ? "ALL BUZZ" : ""); if (*b) return; fmt(b, v, v < 50u ? "% BUZZ" : "% BUZZ"); return;
    case PR_BITS: fmt(b, (int32_t)bits_a_frame(), " BITS"); return;
    case PR_GLITCH: case PR_STUTTER: if (!v) put_str(b, "OFF"); else fmt(b, v, "%"); return;
    case PR_BACKWARDS: put_str(b, !v ? "NEVER" : v >= 100u ? "ALWAYS" : ""); if (*b) return; fmt(b, v, "% OF WORDS"); return;
    case PR_BUZZ: put_str(b, buzz_names[v % BUZZES]); return;
    case PR_ATK: if (!v) put_str(b, "AT ONCE"); else fmt_ms(b, time_ms[v * 70u / 100u]); return;
    case PR_REL: fmt_ms(b, time_ms[rel_index()]); return;
    case PR_MODE: put_str(b, mode_names[v % MODES]); return;
    case PR_SING: if (!v) put_str(b, "OFF: SPOKEN"); else fmt(b, v, "% OF A NOTE"); return;
    case PR_VIBRATO: if (!v) put_str(b, "OFF"); else fmt(b, v, "%"); return;
    case PR_GLIDE: if (!v) put_str(b, "OFF"); else fmt_ms(b, time_ms[v * 60u / 100u]); return;
    case PR_GD_TIME: put_str(b, echo_time_names[v % ECHO_TIMES]); return;
    case PR_GD_PITCH: put_str(b, grain_pitch_names[v % GRAIN_PITCHES]); return;
    case PR_GD_FB: case PR_GC_SHIMMER: if (!v) put_str(b, "OFF"); else fmt(b, v, "%"); return;
    case PR_LFO_TGT: put_str(b, lfo_target_names[v % LFO_TARGETS]); return;
    case PR_LFO_RATE: fmt_hz(b, lfo_mhz()); return;
    case PR_LFO_SHAPE: put_str(b, lfo_shape_names[v % LFO_SHAPES]); return;
    case PR_ARP_PAT: put_str(b, arp_pattern_names[v % ARP_PATTERNS]); return;
    case PR_ARP_RATE: put_str(b, arp_rate_names[v % ARP_RATES]); return;
    case PR_ARP_OCT: fmt(b, v, v == 1u ? " OCTAVE" : " OCTAVES"); return;
    default: fmt(b, v, "%"); return;
    }
}
static const char *param_label(uint8_t id)
{
    static const char *const label[NPARAM] = {
        "PITCH", "SPEED", "MELODY", "VIBRATO", "THROAT", "MOUTH", "VOICING", "BITS", "GLITCH", "STUTTER", "BACKWARDS",
        "BUZZ", "ATTACK", "RELEASE", "MODE", "SING", "TIME", "PITCH", "FEEDBACK", "MIX", "SIZE", "DENSITY", "SHIMMER",
        "MIX", "TARGET", "RATE", "DEPTH",
        "SHAPE", "LFO", "PATTERN", "RATE", "RANGE", "GATE", "ARP", "LATCH", "GLIDE", "LEVEL"};
    return id < NPARAM ? label[id] : "";
}

/* --- the SOUND LINE, on every page: the voice's name, the deck, the output level */
static void draw_sound_line(void)
{
    char b[32];
    cv_begin(UI_WIDTH, 16, C_BG);
    preset_name(preset, b);
    int32_t x = cv_text(0, 1, &UI_SMALL, b, C_INK, C_BG);
    const char *d = deck_names[set.deck % NDECKS];
    if (x + 8 + text_w(&UI_SMALL, d) < (int32_t)UI_WIDTH - 34) cv_text(x + 8, 1, &UI_SMALL, d, C_GREEN, C_BG);
    int32_t w = 26, x0 = (int32_t)UI_WIDTH - w, lv = clampi(out_lev_pub * w / 20000, 0, w);
    cv_rect(x0, 6, w, 5, C_GRAPH);
    cv_rect(x0, 6, lv, 5, lim_pub < 24000 ? C_RED : C_GREEN_DIM);
    cv_rect(x0 + 12000 * w / 20000, 3, 1, 11, C_OFF);
    cv_blit(UI_LEFT, LINE_Y);
}

/* --- HOME: the words on the keys, three columns of nine (keys 1-9, 10-18, 19-27: in SENTENCE, three sentences).
 * A black key's word in blue, the word being said in amber on green, the keys held lit. */
static uint8_t is_black(uint32_t k) { uint32_t pc = (5u + k) % 12u; return pc == 1u || pc == 3u || pc == 6u || pc == 8u || pc == 10u; }
static uint32_t keys_down_now;
#define GRID_Y 62u
#define GRID_ROW 16
static void draw_home(void)
{
    cv_begin(UI_WIDTH, 9 * GRID_ROW, C_BG);
    uint8_t spinning = fm1_ms - deal_at < DEAL_MS;
    int32_t speaking = word_pub;
    uint32_t col_w = UI_WIDTH / 3u;
    for (uint32_t k = 0; k < NKEYS; k++) {
        int32_t x = (int32_t)((k / 9u) * col_w), y = (int32_t)(k % 9u) * GRID_ROW;
        uint32_t w = set.keymap[k];
        if (spinning && (fm1_ms - deal_at) < DEAL_MS * (k % 9u + 3u) / 12u) { uint32_t h = (k + 1u) * 2654435761u ^ (fm1_ms / 40u) * 2246822519u; h ^= h >> 15; h *= 2654435761u; w = (h >> 8) % NWORDS; }
        uint8_t now = !spinning && speaking >= 0 && (uint32_t)speaking == w && k == last_key;
        uint8_t down = keys_down_now >> k & 1u;
        uint16_t c = spinning ? C_GREEN_DIM : down ? C_GREEN : is_black(k) ? C_BLACKKEY : C_INK;
        if (now) { cv_rect(x, y, (int32_t)col_w - 4, GRID_ROW - 1, C_GREEN_DIM); cv_text(x + 2, y + 2, &UI_SMALL, word_name(w), C_AMBER, C_GREEN_DIM); }
        else {
            cv_rect(x, y + 6, 2, 3, is_black(k) ? C_BLACKKEY : C_RULE);
            cv_text(x + 5, y + 2, &UI_SMALL, word_name(w), c, C_BG);
        }
    }
    cv_blit(UI_LEFT, GRID_Y);
}

static void param_row(uint32_t knob, uint8_t id, uint16_t colour)
{
    char v[24];
    fmt_param(v, id);
    ui_row(knob, param_label(id), v, colour);
}

/* --- EDIT THROAT: the word, and the throat as the chip has it now: ten bars, K1 .. K10 (up: plus, down: minus) */
static int32_t last_word = -1;
static void draw_throat_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t w = word_pub >= 0 ? word_pub : last_word;
    uint8_t live = word_pub >= 0;
    cv_text(0, 0, &UI_LARGE, w >= 0 ? word_name((uint32_t)w) : "...", live ? C_AMBER : C_INK_DIM, C_BG);
    cv_text(0, 26, &UI_SMALL, !live ? "SILENT" : energy_pub == 0 ? "A PAUSE" : voiced_pub ? "BUZZ" : "HISS", live ? C_GREEN : C_OFF, C_BG);
    char b[16];
    uint32_t k10 = chip_hz_pub / 100u;
    char *p = put_num(b, (int32_t)(k10 / 10u), 0); *p++ = '.'; *p++ = (char)('0' + k10 % 10u); put_str(p, " KHZ");
    cv_text(0, 40, &UI_SMALL, b, C_OFF, C_BG);
    int32_t x0 = 112, bw = 8, mid = PIC_H / 2;
    cv_rect(x0 - 2, mid, 10 * (bw + 2) + 2, 1, C_RULE);
    for (int32_t i = 0; i < 10; i++) {
        int32_t v = k_pub[i], h = clampi(v * (mid - 4) / 512, -(mid - 4), mid - 4);
        uint16_t c = live ? (i < 4 ? C_GREEN : C_BLACKKEY) : C_GREEN_DIM;
        if (h > 0) cv_rect(x0 + i * (bw + 2), mid - h, bw, h, c);
        else if (h < 0) cv_rect(x0 + i * (bw + 2), mid + 1, bw, -h, c);
        else cv_rect(x0 + i * (bw + 2), mid - 1, bw, 2, C_GRAPH);
    }
    cv_text(x0, PIC_H - 12, &UI_SMALL, "K1", C_OFF, C_BG);
    cv_text((int32_t)UI_WIDTH - text_w(&UI_SMALL, "K10"), PIC_H - 12, &UI_SMALL, "K10", C_OFF, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- EDIT BEND: the word as its frames (a column each: how loud; green buzz, blue hiss), where the chip is */
static lframe_t view_fr[WORD_FRAMES_MAX];
static uint32_t view_n, view_word = 0xFFFFu;
static void draw_bend_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t w = word_pub >= 0 ? word_pub : last_word;
    if (w < 0) w = set.keymap[last_key];
    if ((uint32_t)w != view_word) { view_n = word_decode((uint32_t)w, view_fr, WORD_FRAMES_MAX); view_word = (uint32_t)w; }
    cv_text(0, 0, &UI_SMALL, word_name((uint32_t)w), word_pub >= 0 ? C_AMBER : C_INK_DIM, C_BG);
    char b[24];
    fmt(b, (int32_t)view_n, " FRAMES");
    cv_text((int32_t)UI_WIDTH - text_w(&UI_SMALL, b), 0, &UI_SMALL, b, C_OFF, C_BG);
    int32_t base = PIC_H - 2, H = PIC_H - 18, cw = view_n ? (int32_t)UI_WIDTH / (int32_t)view_n : 1;
    if (cw > 8) cw = 8;
    cv_rect(0, base, (int32_t)UI_WIDTH, 1, C_RULE);
    for (uint32_t i = 0; i < view_n; i++) {
        int32_t e = view_fr[i].e, h = e * H / 14;
        uint8_t cur = word_pub >= 0 && frame_pub == (int32_t)i;
        uint16_t c = cur ? C_AMBER : view_fr[i].p ? C_GREEN : C_BLACKKEY;
        if (h) cv_rect((int32_t)i * cw, base - h, cw - 1, h, c);
    }
    cv_blit(UI_LEFT, PIC_Y);
}

static int8_t knob_param(uint8_t page, uint32_t k);
static void draw_edit_rows(void)
{
    for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)knob_param(P_EDIT, k), edit2 ? C_AMBER : C_GREEN);
}

/* --- ENV: a word as a key says it: how loud over two seconds (the attack, the word, the release) */
static void draw_env_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t W = (int32_t)UI_WIDTH, base = PIC_H - 2, H = PIC_H - 16;
    uint32_t atk_ms = pat.v[PR_ATK] ? time_ms[pat.v[PR_ATK] * 70u / 100u] : 0, word_ms = 600u * 100u / speed_pct();
    uint32_t fall = fall_q24[rel_index()];
    int64_t a = 0;
    cv_rect(0, base, W, 1, C_RULE);
    uint8_t m = pat.v[PR_MODE];
    for (int32_t x = 0; x < W; x++) {
        uint32_t t_ms = (uint32_t)x * 2000u / (uint32_t)W;
        uint32_t end = m == MODE_ONESHOT || m == MODE_FREEZE ? word_ms + (m == MODE_FREEZE ? 600u : 0u) : 900u;
        if (t_ms < end) a = t_ms < atk_ms ? (int64_t)((t_ms << 16) / (atk_ms ? atk_ms : 1u)) << 8 : (int64_t)1 << 24;
        else for (uint32_t k = 0; k < 26u; k++) a = (a * fall) >> 24;   /* (a pixel: 9.5 ms, 26 blocks) */
        int32_t h = (int32_t)((a * H) >> 24);
        uint16_t c = t_ms < end ? C_GREEN : C_GREEN_DIM;
        if (m == MODE_LOOP && t_ms < end && (t_ms / (word_ms ? word_ms : 1u)) % 2u) c = C_BLACKKEY;
        if (m == MODE_FREEZE && t_ms > word_ms / 3u && t_ms < word_ms / 3u + 600u) c = C_AMBER;
        if (h) cv_rect(x, base - h, 1, h, blend(C_GRAPH, c, 120 + h * 136 / H));
    }
    static const char *const hint[MODES] = {"THE WHOLE WORD", "AS LONG AS YOU HOLD", "HOLD: THE VOWEL HOLDS", "HOLD: AGAIN AND AGAIN"};
    cv_text(0, 0, &UI_SMALL, hint[m % MODES], C_INK, C_BG);
    cv_text(W - text_w(&UI_SMALL, "2 S"), 0, &UI_SMALL, "2 S", C_OFF, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- FX: GRAIN DELAY: the word, then its repeats a TIME apart, as grains (a window each), each as loud as FEEDBACK
 * leaves it and as high as PITCH takes it (BACKWARDS: the grain leans the other way; RANDOM: anywhere) */
static void cv_grain(int32_t x, int32_t base, int32_t w, int32_t h, int8_t lean, uint16_t c)
{
    for (int32_t i = 0; i < w; i++) {
        uint32_t ph = (2u * (uint32_t)i + 1u) * (0x7FFFFFFFu / (uint32_t)w);
        int32_t a = (int32_t)hann[ph >> 24];
        if (lean > 0) a = a * (i + 1) / w;      /* (backwards: rising to its end) */
        int32_t y = a * h / 32767;
        if (y) cv_rect(x + i, base - y, 1, y, c);
    }
}
static uint8_t fx2;                             /* FX: the GRAIN CLOUD page */
static void draw_fx_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t W = (int32_t)UI_WIDTH;
    if (!fx2) {
        int32_t base = PIC_H - 6, step = 16 + pat.v[PR_GD_TIME] * 7, x = 0, h = 30, lift = 0;
        uint8_t pi = pat.v[PR_GD_PITCH];
        static const int8_t lift_px[GRAIN_PITCHES] = {-4, -2, 0, 3, 6, 0, 0};
        cv_rect(0, PIC_H - 5, W, 1, C_RULE);
        cv_rect(x, base - h, 6, h, C_INK);      /* (the word) */
        x += step;
        int32_t mix = pat.v[PR_GD_MIX], fall = 11000 + pat.v[PR_GD_FB] * 210;   /* (how each repeat falls, Q15) */
        h = 26;
        for (uint32_t k = 0; k < 14u && x < W - 10 && h > 2; k++) {
            int32_t l = pi == GP_RANDOM ? (int32_t)((k * 2654435761u + 12345u) >> 29) - 3 : lift_px[pi];
            lift = clampi(lift + l, -8, 26);
            uint16_t c = k & 1u ? C_BLACKKEY : C_GREEN;
            if (!mix) c = C_GRAPH; else if (mix < 50) c = blend(C_GRAPH, c, 110 + mix * 3);
            cv_grain(x - 6, base - 8 - lift, 18, h, pi == GP_REVERSE, c);
            x += step;
            if (!pat.v[PR_GD_FB]) break;        /* (no feedback: one repeat) */
            h = h * fall >> 15;
        }
        cv_text(0, 0, &UI_SMALL, mix ? "THE WORD, THEN ITS GRAINS" : "MIX: OFF", C_OFF, C_BG);
    } else {
        /* GRAIN CLOUD: the last 0.7 s, now on the right; the grains sounding now, where in it they read (amber: an
         * octave up), as big as their window; under them, how the cloud is set: SIZE wide, DENSITY many */
        int32_t base = PIC_H - 6;
        cv_rect(0, PIC_H - 5, W, 1, C_RULE);
        uint32_t span = 2000u + pat.v[PR_GC_SIZE] * 290u, n = 3u + pat.v[PR_GC_DENSITY] / 6u;
        int32_t gw = 4 + pat.v[PR_GC_SIZE] / 8;
        for (uint32_t k = 0; k < n; k++) {
            uint32_t r = (k + 7u) * 2654435761u;
            int32_t x = W - 4 - (int32_t)((r >> 8) % (span * (uint32_t)W / 32768u + 1u)) - gw;
            uint8_t up = ((r >> 3) & 127u) < pat.v[PR_GC_SHIMMER] * 128u / 100u;
            cv_grain(x, base - (up ? 26 : (int32_t)(r >> 27) % 14), gw, 12, 0, up ? C_AMBER_DIM : C_GREEN_DIM);
        }
        uint32_t live = gc_live;
        for (uint32_t k = 0; k < GC_G; k++) {
            if (!(live >> k & 1u)) continue;
            grain_t g = gc_g[k];
            uint32_t back = (gc_w - (g.pos >> 16)) & (GC_N - 1u);
            int32_t x = W - 6 - (int32_t)(back * (uint32_t)W / GC_N), w = win_at(g.ph);
            uint8_t up = g.inc > 100000u;
            cv_disc(x, base - 10 - (up ? 26 : 0), 1 + w * 4 / 32767, up ? C_AMBER : C_INK);
        }
        cv_text(0, 0, &UI_SMALL, pat.v[PR_GC_MIX] ? "0.7 S AGO" : "MIX: OFF", C_OFF, C_BG);
        cv_text(W - text_w(&UI_SMALL, "NOW"), 0, &UI_SMALL, "NOW", C_OFF, C_BG);
    }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- LFO: its shape, a dot where it is */
static int32_t lfo_shape_at(uint32_t ph, uint8_t shape)
{
    switch (shape) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM: { uint32_t s = (ph >> 29) * 2654435761u; return (int32_t)(s >> 16) - 32768; }
    default: return sinq(ph);
    }
}
static void draw_lfo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint8_t shape = pat.v[PR_LFO_SHAPE];
    int32_t mid = PIC_H / 2, depth = pat.v[PR_LFO_ON] ? pat.v[PR_LFO_DEPTH] : 0, prev = mid, amp = depth ? 4 + depth * 24 / 100 : 14;
    uint16_t c = depth ? C_INK : C_INK_DIM;
    for (uint32_t x = 0; x < UI_WIDTH; x++) {
        int32_t y = mid - lfo_shape_at(x * (0xFFFFFFFFu / UI_WIDTH), shape) * amp / 32768;
        if (x) cv_line((int32_t)x - 1, prev, (int32_t)x, y, c);
        prev = y;
    }
    uint32_t ph = lfo_ph_pub;
    int32_t x = (int32_t)((ph >> 16) * UI_WIDTH >> 16);
    cv_disc(x, mid - lfo_shape_at(ph, shape) * amp / 32768, 3, C_GREEN);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- ARP: the held words in the order the ARP says them, the one being said lit */
static void draw_arp_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint32_t n = held_n, oct = pat.v[PR_ARP_OCT], len = n * oct;
    if (pat.v[PR_ARP_ON] == 2u) {               /* NOTES: the notes in the order it sings them, the one now in amber */
        uint8_t srt[HELD_MAX];
        for (uint32_t i = 0; i < n; i++) srt[i] = held_key[i];
        if (pat.v[PR_ARP_PAT] != AP_ORDER)
            for (uint32_t i = 1; i < n; i++) { uint8_t t = srt[i]; int32_t j = (int32_t)i - 1; while (j >= 0 && srt[j] > t) { srt[j + 1] = srt[j]; j--; } srt[j + 1] = t; }
        if (!n) cv_text(0, 2, &UI_SMALL, "HOLD NOTES HERE (HOLD ARP: LATCH)", C_OFF, C_BG);
        int32_t x = 0, y = 0;
        for (uint32_t i = 0; i < len && n; i++) {
            int32_t pq = snap_pitch(SING_LOW + srt[i % n]) + (int32_t)(i / n) * 3072, nn = (pq + 128) >> 8;
            char b[8];
            put_num(put_str(b, pc_names[nn % 12]), nn / 12 - 1, 0);
            int32_t tw = text_w(&UI_SMALL, b);
            if (x + tw > (int32_t)UI_WIDTH) { x = 0; y += 14; if (y > 14) break; }
            cv_text(x, y, &UI_SMALL, b, arp_step_pub == (int32_t)i ? C_AMBER : i / n ? C_BLACKKEY : C_INK, C_BG);
            x += tw + 8;
        }
        int32_t sp = sung_pub;                  /* the note being sung, sliding (GLIDE): a line on a two-octave staff */
        int32_t lo = (SING_LOW + 12 * set.octave) * 256, base = PIC_H - 2;
        for (int32_t o = 0; o <= 2; o++) cv_rect(0, base - o * 14, (int32_t)UI_WIDTH, 1, C_RULE);
        if (sp >= 0) {
            int32_t yy = base - clampi((sp - lo) * 28 / (24 * 256), 0, 30);
            cv_rect(0, yy - 1, (int32_t)UI_WIDTH, 3, C_AMBER);
            cv_text((int32_t)UI_WIDTH - text_w(&UI_SMALL, "SUNG"), yy - 14 < 30 ? yy + 3 : yy - 14, &UI_SMALL, "SUNG", C_AMBER, C_BG);
        } else cv_text(0, base - 26, &UI_SMALL, n ? "PLAY A WORD OR THE SEQ" : "", C_OFF, C_BG);
    } else if (!pat.v[PR_ARP_ON]) cv_text(0, 20, &UI_SMALL, "ARP: WORDS, ARP AGAIN: NOTES", C_GREEN, C_BG);
    else if (!n) cv_text(0, 20, &UI_SMALL, "HOLD SOME KEYS", C_OFF, C_BG);
    else {
        uint8_t srt[HELD_MAX];
        for (uint32_t i = 0; i < n; i++) srt[i] = held_key[i];
        if (pat.v[PR_ARP_PAT] != AP_ORDER)
            for (uint32_t i = 1; i < n; i++) { uint8_t t = srt[i]; int32_t j = (int32_t)i - 1; while (j >= 0 && srt[j] > t) { srt[j + 1] = srt[j]; j--; } srt[j + 1] = t; }
        int32_t x = 0, y = 0;
        for (uint32_t i = 0; i < len && y < PIC_H - 12; i++) {
            const char *s = word_name(set.keymap[srt[i % n] % NKEYS]);
            int32_t tw = text_w(&UI_SMALL, s);
            if (x + tw > (int32_t)UI_WIDTH) { x = 0; y += 15; if (y >= PIC_H - 12) break; }
            uint8_t cur = arp_step_pub == (int32_t)i;
            uint16_t c = cur ? C_AMBER : i / n ? C_BLACKKEY : C_INK;
            cv_text(x, y, &UI_SMALL, s, c, C_BG);
            x += tw + 7;
        }
    }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- SEQ: the sentence on top (a rest: _), the motion lanes under it */
static uint16_t lane_colour(uint8_t id)
{
    if (id <= PR_VIBRATO || id == PR_LEVEL) return C_INK;
    if (id <= PR_BITS) return C_GREEN;
    if (id <= PR_BUZZ) return C_AMBER;
    return C_BLACKKEY;
}
static void draw_seq_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    if (!seq.n) {
        cv_text(0, 2, &UI_SMALL, rec_on ? "PLAY THE WORDS, ONE BY ONE" : "A SENTENCE: REC, THEN KEYS", rec_on ? C_GREEN : C_OFF, C_BG);
        if (!lanes_used()) cv_text(0, 16, &UI_SMALL, "MOTION: PLAY, REC, TURN KNOBS", C_OFF, C_BG);
    } else {
        int32_t x = 0, y = 0;
        for (uint32_t i = 0; i < seq.n; i++) {
            const char *s = seq.key[i] ? word_name(set.keymap[(seq.key[i] - 1u) % NKEYS]) : "_";
            int32_t tw = text_w(&UI_SMALL, s);
            if (x + tw > (int32_t)UI_WIDTH) { x = 0; y += 13; if (y > 22) break; }
            uint8_t cur = seq_step_pub == (int32_t)i;
            cv_text(x, y, &UI_SMALL, s, cur ? C_AMBER : seq.key[i] ? C_INK : C_OFF, C_BG);
            x += tw + 7;
        }
    }
    int32_t ly = 38, lh = 26, W = (int32_t)UI_WIDTH;
    cv_rect(0, ly - 2, W, 1, C_RULE);
    for (uint32_t i = 0; i < LANES; i++) {
        if (lane[i].id == 0xFF) continue;
        const pdef_t *d = &pdef[lane[i].id];
        int32_t span = d->hi - d->lo ? d->hi - d->lo : 1, prev = 0;
        uint16_t c = lane[i].suspended ? C_INK_DIM : lane_colour(lane[i].id);
        for (int32_t x = 0; x < W; x++) {
            uint32_t k = (uint32_t)x * PTS / (uint32_t)W;
            int32_t y = ly + lh - 1 - (lane[i].pt[k] - d->lo) * (lh - 2) / span;
            if (x) cv_line(x - 1, prev, x, y, c);
            prev = y;
        }
    }
    int32_t pos = motion_pos();
    if (pos >= 0 && lanes_used()) cv_rect(pos * W / (int32_t)(PTS * 256u), ly, 1, lh, C_INK);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_seq_rows(void)
{
    char v[16];
    ui_row(0, "RATE", arp_rate_names[seqset.rate % ARP_RATES], C_GREEN);
    fmt(v, seqset.gate, "%");
    ui_row(1, "GATE", v, C_GREEN);
    fmt(v, seq.n, seq.n == 1u ? " WORD" : " WORDS");
    ui_row(2, "LENGTH", seq.n ? v : "2 BARS", C_GREEN);
    ui_row(3, "MOTION", motion_names[seqset.motion % MOTION_SPEEDS], lanes_used() ? C_GREEN : C_OFF);
}

/* --- GLO: the key and the scale: the keyboard, the scale's notes lit (the key in amber); the keys set the key here */
static uint8_t glo2;                            /* GLO: the MIDI page */
static void draw_glo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    if (glo2) {
        cv_text(0, 0, &UI_SMALL, "MIDI IN: A NOTE SAYS ITS KEY'S WORD", C_OFF, C_BG);
        cv_text(0, 16, &UI_SMALL, "MIDI OUT: THE KEYS (ARP NOTES: SUNG)", C_OFF, C_BG);
        cv_blit(UI_LEFT, PIC_Y);
        return;
    }
    int32_t x = cv_text(0, 0, &UI_LARGE, pc_names[set.key % 12u], C_AMBER, C_BG);
    cv_text(x + 8, 4, &UI_SMALL, scales[scale_now.scale].name, C_INK, C_BG);
    int32_t ww = 12, y = 26, kh = 36, wx = 0;
    for (uint32_t k = 0; k < NKEYS; k++) if (!is_black(k)) {
        uint32_t pc = (5u + k) % 12u;
        uint16_t c = pc == set.key % 12u ? C_AMBER : scale_contains((uint8_t)pc) ? C_GREEN : C_INK_DIM;
        cv_rect(wx, y, ww, kh, c);
        wx += ww + 1;
    }
    wx = 0;
    for (uint32_t k = 0; k < NKEYS; k++) {
        uint32_t pc = (5u + k) % 12u;
        if (is_black(k)) {
            uint16_t c = pc == set.key % 12u ? C_AMBER : scale_contains((uint8_t)pc) ? C_GREEN_DIM : C_GRAPH;
            cv_rect(wx - 5, y, 9, 22, C_BG); cv_rect(wx - 4, y, 7, 21, c);
        } else wx += ww + 1;
    }
    cv_blit(UI_LEFT, PIC_Y);
}
static void draw_glo_rows(void)
{
    char v[24];
    if (glo2) {
        if (set.ch) fmt(v, set.ch, "");
        ui_row(0, "MIDI CH", set.ch ? v : "OMNI", C_INK);
        ui_row(1, "SYNC", set.sync_int ? "INTERNAL" : "AUTO", C_INK);
        ui_row(2, "", "", C_INK);
        ui_row(3, "", "", C_INK);
        return;
    }
    ui_row(0, "KEY", pc_names[set.key % 12u], C_AMBER);
    const char *sn = scales[scale_now.scale].name;
    uint32_t len = 0;
    while (sn[len]) len++;
    ui_row(1, len > 12u ? "" : "SCALE", sn, C_INK);
    fmt(v, (int32_t)bpm_now(), clk_ext() ? " MIDI" : " BPM");
    ui_row(2, "TEMPO", v, C_INK);
    if (set.swing) fmt(v, set.swing, "%");
    ui_row(3, "SWING", set.swing ? v : "STRAIGHT", set.swing ? C_AMBER : C_INK);
}

/* ------------------------------------------------------------------------------------- knobs and keys */
static int32_t step_clamp(int32_t v, int32_t d, int32_t lo, int32_t hi)
{
    v += d;
    return v < lo ? lo : v > hi ? hi : v;
}

static void param_turn(uint8_t id, int32_t d)   /* a knob on a setting of the voice: the motion lanes hear it */
{
    if (!d || id >= NPARAM) return;
    uint8_t before = pat.v[id];
    pat.v[id] = (uint8_t)step_clamp(before, d * pdef[id].step, pdef[id].lo, pdef[id].hi);
    if (id == PR_LFO_DEPTH && d > 0) pat.v[PR_LFO_ON] = 1;
    motion_touch(id, before);
}

static int8_t knob_param(uint8_t page, uint32_t k)   /* the setting a knob turns on a page (-1: not a voice's) */
{
    switch (page) {
    case P_HOME: return (int8_t)(PR_PITCH + k);
    case P_FX: return (int8_t)((fx2 ? PR_GC_SIZE : PR_GD_TIME) + k);
    case P_EDIT: return (int8_t)((edit2 ? PR_GLITCH : PR_THROAT) + k);
    case P_ENV: return (int8_t)(PR_ATK + k);
    case P_LFO: return (int8_t)(PR_LFO_TGT + k);
    case P_ARP: return (int8_t)(k == 3u && pat.v[PR_ARP_ON] == 2u ? PR_GLIDE : PR_ARP_PAT + k);
    default: return -1;
    }
}

static char knob_msg[40];
static void edit_page(uint8_t page, const int32_t s[4])
{
    for (uint32_t k = 0; k < 4u; k++) {
        if (!s[k]) continue;
        int8_t id = knob_param(page, k);
        if (id >= 0) {
            param_turn((uint8_t)id, s[k]);
            if (page == P_HOME) {               /* (HOME shows the words: the knob's value goes to the hint line) */
                char v[24];
                fmt_param(v, (uint8_t)id);
                put_str(put_str(put_str(knob_msg, param_label((uint8_t)id)), "  "), v);
                say(knob_msg);
            }
            continue;
        }
        if (page == P_SEQ) {
            if (k == 0) seqset.rate = (uint8_t)step_clamp(seqset.rate, s[k], 0, ARP_RATES - 1);
            if (k == 1) seqset.gate = (uint8_t)step_clamp(seqset.gate, s[k] * 5, 5, 100);
            if (k == 2 && seq.n) seq.n = (uint8_t)step_clamp(seq.n, s[k], 1, SEQ_MAX);
            if (k == 3) seqset.motion = (uint8_t)step_clamp(seqset.motion, s[k], 0, MOTION_SPEEDS - 1);
        } else if (glo2) {
            if (k == 0) { set.ch = (uint8_t)step_clamp(set.ch, s[k], 0, 16); midi_ch = set.ch; }
            if (k == 1) { set.sync_int = s[k] > 0; clock_set_sync(set.sync_int); }
        } else {
            if (k == 0) set.key = (uint8_t)((set.key + 120 + s[k]) % 12);
            if (k == 1) set.scale = (uint8_t)(((int32_t)set.scale + (int32_t)SCALE_COUNT * 4 + s[k]) % (int32_t)SCALE_COUNT);
            if (k == 2) { set.tempo = (uint8_t)step_clamp(set.tempo, s[k], 40, 240); clk_tempo = set.tempo; }
            if (k == 3) set.swing = (uint8_t)step_clamp(set.swing, s[k] * 5, 0, 100);
            if (k <= 1) { scale_apply(); held_publish(); }
        }
    }
}

static uint8_t button_page(uint32_t button)
{
    switch (button) {
    case BTN_HOME: return P_HOME;
    case BTN_FX: return P_FX;
    case BTN_EDIT: return P_EDIT;
    case BTN_ENV: return P_ENV;
    case BTN_LFO: return P_LFO;
    case BTN_ARP: return P_ARP;
    case BTN_SEQ: return P_SEQ;
    case BTN_GLO: return P_GLO;
    default: return 0xFF;
    }
}

static const char *page_title(uint8_t page)
{
    switch (page) {
    case P_HOME: return "VERBATIM";
    case P_FX: return fx2 ? "GRAIN CLOUD" : "GRAIN DELAY";
    case P_EDIT: return edit2 ? "EDIT  BEND" : "EDIT  THROAT";
    case P_ENV: return "ENV  A WORD";
    case P_LFO: return pat.v[PR_LFO_ON] ? "LFO  ON" : "LFO  OFF";
    case P_ARP: return !pat.v[PR_ARP_ON] ? "ARP  OFF" : pat.v[PR_ARP_ON] == 2u ? (pat.v[PR_ARP_LATCH] ? "ARP  NOTES  L" : "ARP  NOTES") :
                       pat.v[PR_ARP_LATCH] ? "ARP  WORDS  L" : "ARP  WORDS";
    case P_GLO: return glo2 ? "GLO  MIDI" : "GLO";
    case P_SEQ: return rec_on ? "SEQ  REC" : clk_run ? "SEQ  >" : "SEQ";
    default: return "GLO";
    }
}

static uint16_t title_colour(uint8_t page)
{
    switch (page) {
    case P_HOME: return C_GREEN;
    case P_EDIT: return edit2 ? C_AMBER : C_GREEN;
    case P_FX: return fx2 ? C_AMBER : C_GREEN;
    case P_ARP: return pat.v[PR_ARP_ON] == 2u ? C_AMBER : C_INK;
    case P_SEQ: return rec_on ? C_RED : C_INK;
    default: return C_INK;
    }
}

static void draw_footer(uint8_t page)
{
    switch (page) {
    case P_HOME: ui_footer("HOLD HOME: NEW WORDS", C_OFF); break;
    case P_FX: ui_footer(fx2 ? "FX: THE DELAY" : "FX: THE CLOUD", C_OFF); break;
    case P_EDIT: ui_footer(edit2 ? "EDIT: THE THROAT" : "EDIT: THE BENDS", C_OFF); break;
    case P_ENV: ui_footer("HOW A KEY SAYS ITS WORD", C_OFF); break;
    case P_LFO: ui_footer("LFO: ON / OFF", C_OFF); break;
    case P_ARP: ui_footer(pat.v[PR_ARP_LATCH] ? "HOLD ARP: LATCH OFF" : "ARP: WORDS/NOTES  HOLD: LATCH", C_OFF); break;
    case P_GLO: ui_footer(glo2 ? "GLO: KEY AND SCALE" : "KEYS: THE KEY  GLO: MIDI", C_OFF); break;
    case P_SEQ:
        ui_footer(rec_on ? (clk_run ? "TURN KNOBS: MOTION" : "REC: DONE  SEL: A REST") :
                  seq.n || lanes_used() ? "PLAY, THEN REC: KNOBS" : "REC: RECORD WORDS", rec_on ? C_RED : C_OFF);
        break;
    default: break;
    }
}

#define MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
static uint32_t page_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    MIX(edit2); MIX(fx2); MIX(glo2); MIX(set.octave); MIX(set.key); MIX(set.scale); MIX(set.deck);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    switch (page) {
    case P_HOME:
        for (uint32_t k = 0; k < NKEYS; k++) MIX(set.keymap[k]);
        MIX(word_pub); MIX(last_key); MIX(keys_down_now);
        if (fm1_ms - deal_at < DEAL_MS + 40u) MIX(fm1_ms / 40u);
        break;
    case P_EDIT:
        MIX(word_pub); MIX(last_word); MIX(frame_pub); MIX(voiced_pub); MIX(energy_pub >> 2); MIX(chip_hz_pub / 100u);
        for (uint32_t i = 0; i < 10u; i++) MIX(k_pub[i] >> 4);
        break;
    case P_FX: if (fx2) { MIX(gc_live); MIX(gc_w >> 11); } break;
    case P_LFO: MIX(lfo_ph_pub >> 25); break;
    case P_ARP: MIX(held_seq); MIX(arp_step_pub); MIX(sung_pub >> 4); for (uint32_t i = 0; i < held_n; i++) MIX(set.keymap[held_key[i] % NKEYS]); break;
    case P_SEQ:
        MIX(seq.n); MIX(seq_step_pub); MIX(rec_on); for (uint32_t i = 0; i < seq.n; i++) MIX(set.keymap[(seq.key[i] + 26u) % NKEYS] ^ seq.key[i] << 12);
        MIX(motion_pos() >> 8);
        for (uint32_t i = 0; i < LANES; i++) { MIX(lane[i].id); MIX(lane[i].suspended); if (lane[i].id != 0xFF) for (uint32_t k = 0; k < PTS; k++) MIX(lane[i].pt[k]); }
        break;
    default: break;
    }
    return h;
}

static uint32_t row_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    MIX(edit2); MIX(fx2); MIX(glo2); MIX(set.key); MIX(set.scale);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    if (page == P_SEQ) { MIX(seqset.rate); MIX(seqset.gate); MIX(seq.n); MIX(seqset.motion); MIX(lanes_used()); }
    if (page == P_GLO) { MIX(set.swing); MIX(set.tempo); MIX(set.ch); MIX(set.sync_int); MIX(bpm_now()); MIX(clk_ext()); }
    return h;
}
#undef MIX

static void draw_page(uint8_t page, uint8_t whole)
{
    switch (page) {
    case P_HOME: draw_home(); break;
    case P_FX: draw_fx_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)knob_param(P_FX, k), fx2 ? C_AMBER : C_GREEN); break;
    case P_EDIT: if (edit2) draw_bend_pic(); else draw_throat_pic(); if (whole) draw_edit_rows(); break;
    case P_ENV: draw_env_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_ATK + k), C_GREEN); break;
    case P_LFO: draw_lfo_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_LFO_TGT + k), C_INK); break;
    case P_ARP: draw_arp_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)knob_param(P_ARP, k), pat.v[PR_ARP_ON] == 2u ? C_AMBER : C_GREEN); break;
    case P_SEQ: draw_seq_pic(); if (whole) draw_seq_rows(); break;
    default: draw_glo_pic(); if (whole) draw_glo_rows(); break;
    }
}

static uint32_t idle_ok;
static void app_idle(void) { if (idle_ok) midi_poll(1); }

static void settings_fresh(void)
{
    set.ver = SET_VER; set.ch = 0; set.sync_int = 0; set.tempo = 100; set.deck = D_SENTENCE; set.octave = 0; set.key = 0; set.swing = 0;
    set.scale = SCALE_DEFAULT;
    deal(1);
}

/* ----------------------------------------------------------------------------------------------- the loop */
#define NBTN 18u
static void app_main(void)
{
    uint32_t held_since[NBTN] = {0};
    uint32_t long_done = 0, was_on_page = 0;
    uint8_t page = P_HOME, drawn_page = 0xFF;
    uint32_t prev_keys = 0, drawn_state = 0, drawn_rows = 0, drawn_footer = ~0u, title_state = ~0u, drawn_line = ~0u;
    uint32_t said_seen = 0, glo_keys = 0;
    uint8_t greeted = 0;
    static char msg[48];
#if !BOARD_SMK37
    uint8_t battery_drawn = UINT8_MAX;
#endif

    pdef_init();
    for (uint32_t w = 0; w < NWORDS; w++) {     /* (the word SPELL, for the SPELL deck) */
        const char *s = word_name(w);
        if (s[0] == 'S' && s[1] == 'P' && s[2] == 'E' && s[3] == 'L' && s[4] == 'L' && !s[5]) spell_word = (uint16_t)w;
    }
    if (settings_load(&set, sizeof set) || set.ver != SET_VER) settings_fresh();
    if (set.ch > 16u) set.ch = 0;
    if (set.tempo < 40u || set.tempo > 240u) set.tempo = 100;
    if (set.deck >= NDECKS) set.deck = D_SENTENCE;
    if (set.octave < -2 || set.octave > 2) set.octave = 0;
    if (set.key > 11u) set.key = 0;
    if (set.swing > 100u) set.swing = 0;
    if (set.scale >= SCALE_COUNT) set.scale = SCALE_DEFAULT;
    scale_apply();
    for (uint32_t k = 0; k < NKEYS; k++) if (set.keymap[k] >= NWORDS) { deal(1); break; }
    set.sync_int &= 1u;
    midi_ch = set.ch;
    clk_tempo = set.tempo;
    clock_set_sync(set.sync_int);
    presets_init();
    preset_load(0);
    sound_publish();

    draw_boot_logo();
    uint32_t boot_started = fm1_ms;
    for (;;) {
        if (mirror_poll()) drawn_page = 0xFF;
        if (backup_poll()) { platform_poll(); continue; }
        platform_poll();
        clock_poll();
        uint32_t now = fm1_ms, rel;
        uint32_t b = fm1_input_edges(&rel);
        uint32_t held_b = fm1_in.buttons;

        /* ---- at power-on, once the logo is up: it says its name */
        if (!greeted && now - boot_started > 300u) {
            greeted = 1;
            uint32_t w = 0;
            for (w = 0; w < NWORDS; w++) { const char *s = word_name(w); if (s[0] == 'V' && s[1] == 'E' && s[2] == 'R' && s[3] == 'B') break; }
            if (w < NWORDS) ev_send(EV_SAY, w, 0);
        }

        /* ---- buttons: pages on press; holds; taps on release */
        for (uint32_t i = 0; i < NBTN; i++) {
            uint32_t bit = 1u << i;
            if (b & bit) {
                held_since[i] = now;
                long_done &= ~bit;
                uint8_t to = button_page(i);
                if (to != 0xFF) {
                    if (page == to) was_on_page |= bit; else was_on_page &= ~bit;
                    page = to;
                }
                if (i == BTN_OCT_DOWN || i == BTN_OCT_UP) {
                    set.octave = (int8_t)step_clamp(set.octave, i == BTN_OCT_UP ? 1 : -1, -2, 2);
                    static const char *const oct_say[5] = {"VOICE: 2 OCTAVES DOWN", "VOICE: AN OCTAVE DOWN", "VOICE: AS SPOKEN",
                                                           "VOICE: AN OCTAVE UP", "VOICE: 2 OCTAVES UP"};
                    say(oct_say[set.octave + 2]);
                }
            }
            if ((held_b & bit) && !(long_done & bit) && now - held_since[i] >= LONG_MS && !(b & bit)) {
                if (i == BTN_HOME) { long_done |= bit; deal(0); deal_at = now; page = P_HOME; say("NEW WORDS"); }
                if (i == BTN_SEQ && page == P_SEQ) { long_done |= bit; seq.n = 0; say("SEQ CLEARED"); }
                if (i == BTN_REC) { long_done |= bit; motion_clear(); say("MOTION CLEARED"); }
                if (i == BTN_ARP) {
                    long_done |= bit;
                    pat.v[PR_ARP_LATCH] = !pat.v[PR_ARP_LATCH];
                    if (pat.v[PR_ARP_LATCH]) { if (!pat.v[PR_ARP_ON]) pat.v[PR_ARP_ON] = 1; say("ARP LATCH: LET GO, IT GOES ON"); }
                    else { arp_unlatch(); say("ARP LATCH OFF"); }
                }
                if (i == BTN_SEL && !(rec_on && !clk_run)) {
                    long_done |= bit;
                    if (said_n) { say_again(1); say("THE OTHER WAY ROUND"); } else say("PLAY SOME WORDS FIRST");
                }
            }
            if ((rel & bit) && !(long_done & bit)) {
                if (i == BTN_EDIT && (was_on_page & bit)) edit2 = !edit2;
                if (i == BTN_FX && (was_on_page & bit)) fx2 = !fx2;
                if (i == BTN_LFO && (was_on_page & bit)) { pat.v[PR_LFO_ON] = !pat.v[PR_LFO_ON]; say(pat.v[PR_LFO_ON] ? "LFO ON" : "LFO OFF"); }
                if (i == BTN_ARP && (was_on_page & bit)) {   /* OFF -> WORDS -> NOTES -> OFF */
                    all_off();
                    pat.v[PR_ARP_ON] = (uint8_t)((pat.v[PR_ARP_ON] + 1u) % 3u);
                    static const char *const arp_say[3] = {"ARP OFF", "ARP: THE HELD WORDS", "ARP NOTES: KEYS HERE ARE NOTES"};
                    say(arp_say[pat.v[PR_ARP_ON]]);
                }
                if (i == BTN_GLO && (was_on_page & bit)) glo2 = !glo2;
                if (i == BTN_PLAY) clock_toggle();
                if (i == BTN_REC) {
                    rec_on = !rec_on;
                    rec_fresh = rec_on && !clk_run;
                    if (rec_on) page = P_SEQ;
                    say(rec_on ? (clk_run ? "REC: TURN KNOBS, PLAY WORDS" : "REC: PLAY THE WORDS") : "RECORDED");
                }
                if (i == BTN_SEL) {
                    if (rec_on && !clk_run) { seq_record(NKEYS); say("A REST"); }
                    else if (said_n) { say_again(0); say("SAY IT AGAIN"); }
                    else say("PLAY SOME WORDS FIRST");
                }
            }
        }
        if (b & (1u << BTN_SAVE)) {             /* SAVE: the voice into a USER slot, and the words and the settings */
            uint8_t slot = preset >= FACTORY ? preset : last_user;
            store.user[slot - FACTORY] = pat;
            store.magic = PRESET_MAGIC;
            ev_send(EV_ALL_OFF, 0, 0);
            int ok = blob_save(PRESET_BLOB, &store, sizeof store) >= 0;
            settings_save(&set, sizeof set);
            preset = last_user = slot;
            char *p = put_str(msg, ok ? "SAVED TO " : "COULD NOT SAVE ");
            preset_name(slot, p);
            say(msg);
        }

        /* ---- encoders: SELECT the last key's word; ALGORITHM the deck; PRESETS a voice */
        int32_t e = fm1_enc_take(ENC_SELECT);
        if (e) {
            uint32_t w = (uint32_t)(((int32_t)set.keymap[last_key] + e + (int32_t)NWORDS * 8) % (int32_t)NWORDS);
            set.keymap[last_key] = (uint16_t)w;
            ev_send(EV_SAY, w, 0);
            char *p = put_num(put_str(msg, "KEY "), last_key + 1, 0);
            put_str(put_str(p, ": "), word_name(w));
            say(msg);
            page = P_HOME;
        }
        e = fm1_enc_take(ENC_ALGORITHM);
        if (e) {
            set.deck = (uint8_t)step_clamp(set.deck, e, 0, NDECKS - 1);
            deal(1);
            deal_at = now;
            page = P_HOME;
            put_str(put_str(msg, "DECK: "), deck_names[set.deck % NDECKS]);
            say(msg);
        }
        e = fm1_enc_take(ENC_PRESETS);
        if (e) {
            all_off();
            preset_load((uint8_t)step_clamp(preset, e, 0, FACTORY + USERS - 1));
            preset_name(preset, msg);
            say(msg);
        }
        int32_t steps[4];
        for (uint32_t k = 0; k < 4; k++) steps[k] = fm1_enc_take(ENC_KNOB1 + k);
        if (steps[0] || steps[1] || steps[2] || steps[3]) edit_page(page, steps);

        /* ---- the keys: each says its word (GLO: the transposition of the SEQ and the ARP) */
        uint32_t keys = fm1_in.notes, down = keys & ~prev_keys, up = prev_keys & ~keys;
        prev_keys = keys;
        keys_down_now = keys;
        for (uint32_t k = 0; k < NKEYS; k++) {
            if (up >> k & 1u) { if (!(glo_keys >> k & 1u)) play_key(0, (uint8_t)k, page == P_ARP); glo_keys &= ~(1u << k); }
            if (down >> k & 1u) {
                if (page == P_GLO) {            /* GLO: the key */
                    glo_keys |= 1u << k;
                    set.key = (uint8_t)((5u + k) % 12u);
                    scale_apply();
                    held_publish();
                    put_str(put_str(put_str(put_str(msg, "KEY "), pc_names[set.key]), " "), scales[scale_now.scale].name);
                    say(msg);
                } else play_key(1, (uint8_t)k, page == P_ARP);
            }
        }

        /* ---- SAY IT AGAIN: the remembered words, one when the last is done */
        if (again_n && !voice_busy && now - again_at > 80u) {
            uint32_t i = again_back ? again_n - 1u - again_pos : again_pos;
            uint32_t w = said[i % SAID_MAX];
            ev_send(EV_SAY, w, key_offset() * 256);
            again_at = now;
            if (++again_pos >= again_n) again_n = 0;
        }

        midi_poll(0);
        motion_poll(now);
        sound_publish();
        if (message && now - message_at > 1500u) message = 0;
        if (said_count != said_seen) { said_seen = said_count; }
        if (word_pub >= 0) last_word = word_pub;

        /* ---- LEDs: the keys held lit, the one speaking glows. SEL: lit while it says it again */
        for (uint32_t k = 0; k < NKEYS; k++) {
            fm1_led_key(KEY_LED(k), keys >> k & 1u);
            uint8_t notes_here = (page == P_ARP && pat.v[PR_ARP_ON] == 2u) || page == P_GLO;
            fm1_led_key_glow(KEY_LED(k), notes_here ? scale_contains((uint8_t)((5u + k) % 12u)) : word_pub >= 0 && k == last_key);
        }
        static uint32_t beat_seen, beat_t;
        if (clk_ui_beat != beat_seen) { beat_seen = clk_ui_beat; beat_t = now; }
        fm1_led_key(BTN_FX, page == P_FX);
        fm1_led_key_glow(BTN_FX, pat.v[PR_GD_MIX] || pat.v[PR_GC_MIX]);
        fm1_led_key(BTN_SEL, again_n != 0);
        fm1_led_key_glow(BTN_SEL, said_n != 0);
        fm1_led_key(BTN_OCT_UP, set.octave > 0);
        fm1_led_key(BTN_OCT_DOWN, set.octave < 0);
        fm1_led_key(BTN_PLAY, clk_run && now - beat_t > 90u);
        fm1_led_key(BTN_REC, rec_on && (now / 300u) % 2u == 0);
        fm1_led_key_glow(BTN_REC, lanes_used() != 0);
        fm1_led_key(BTN_HOME, page == P_HOME || lim_pub < 26000);
        fm1_led_key(BTN_SEQ, page == P_SEQ);
        fm1_led_key_glow(BTN_SEQ, seq.n != 0);
        fm1_led_key(BTN_EDIT, page == P_EDIT);
        fm1_led_key_glow(BTN_EDIT, pat.v[PR_GLITCH] || pat.v[PR_STUTTER] || pat.v[PR_BACKWARDS]);
        fm1_led_key(BTN_ENV, page == P_ENV);
        fm1_led_key(BTN_LFO, page == P_LFO);
        fm1_led_key_glow(BTN_LFO, pat.v[PR_LFO_ON] && pat.v[PR_LFO_DEPTH]);
        fm1_led_key(BTN_ARP, page == P_ARP);
        fm1_led_key_glow(BTN_ARP, pat.v[PR_ARP_ON] != 0);
        fm1_led_key_glow(BTN_GLO, sung_pub >= 0);
        fm1_led_key(BTN_GLO, page == P_GLO);
        fm1_led_key(BTN_SAVE, message && message == msg && now - message_at < 1500u && preset >= FACTORY);

        /* ---- the screen */
        if (drawn_page == 0xFF && now - boot_started < BOOT_LOGO_MS && !b && !keys) continue;
        idle_ok = 1;
        uint8_t whole = page != drawn_page;
        if (whole) {
            lcd_fill(0, 0, 240, 240, C_BG);
            ui_divider(40, C_RULE);
            ui_divider(211, C_RULE);
            drawn_page = page;
            drawn_footer = drawn_line = title_state = ~0u;
#if !BOARD_SMK37
            battery_drawn = UINT8_MAX - 1u;
#endif
        }
        const char *title = page_title(page);
        uint32_t ts = 2166136261u;
        for (const char *c = title; *c; c++) ts = (ts ^ (uint8_t)*c) * 16777619u;
        ts ^= (uint32_t)page << 24 ^ (uint32_t)title_colour(page) * 31u;
        if (ts != title_state) {
            lcd_fill(UI_LEFT, 10, UI_WIDTH - UI_BATTERY_WIDTH - 4u, 26, C_BG);
            ui_text(UI_LEFT, 13, UI_WIDTH - UI_BATTERY_WIDTH - 8u, &UI_LARGE, title, title_colour(page), 0);
            title_state = ts;
        }
        uint32_t ls = (uint32_t)(out_lev_pub >> 9) ^ (uint32_t)preset << 12 ^ (uint32_t)set.deck << 17 ^
                      (uint32_t)(lim_pub < 24000) << 22 ^ (uint32_t)page << 26;
        if (ls != drawn_line) { draw_sound_line(); drawn_line = ls; }
        uint32_t ps = page_state(page), rs = row_state(page);
        if (whole || ps != drawn_state || rs != drawn_rows) {
            draw_page(page, whole || rs != drawn_rows);
            drawn_state = ps;
            drawn_rows = rs;
        }
        uint32_t fs = (uint32_t)(uintptr_t)message ^ message_at * 31u ^ (uint32_t)page << 3 ^ (uint32_t)pat.v[PR_ARP_ON] << 9 ^
                      (uint32_t)rec_on << 10 ^ (uint32_t)edit2 << 11 ^ (uint32_t)glo2 << 13 ^ (uint32_t)fx2 << 12 ^ (uint32_t)clk_run << 16 ^ (uint32_t)(seq.n != 0) << 17 ^
                      lanes_used() << 18 ^ (uint32_t)pat.v[PR_ARP_LATCH] << 21;
        if (fs != drawn_footer) {
            if (message) ui_footer(message, C_INK); else draw_footer(page);
            drawn_footer = fs;
        }
#if !BOARD_SMK37
        uint8_t battery_level = read_battery_level(now);
        if (battery_drawn != battery_level) { draw_battery(battery_level); battery_drawn = battery_level; }
#endif
        idle_ok = 0;
    }
}
