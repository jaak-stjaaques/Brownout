/* SPDX-License-Identifier: GPL-3.0-only */
/* BROWNOUT: an FM-1 firmware on Dinghy. A key is a chord, and every chord goes through one starved fuzz: BIAS is the
 * voltage it runs on, and around 1 V it breaks. Made for drones. The sound: brownout.h.
 *
 *   HOME  BIAS (0.80 .. 8.00 V), FUZZ, AROUND (how much of the octave goes round the fuzz), BRIGHT
 *   EDIT  WAVE (sine, triangle, saw, square, pulse, morphing; STRING), DETUNE, CHORD, OCTAVE
 *   ENV   ATTACK, DECAY, SUSTAIN, RELEASE
 *   FX    GRIND, SAG, SUB, HALL
 *   ARP   PATTERN, RATE, RING, FEEL (SWELL's picking). ARP again: on / off
 *   SEQ   LENGTH, STEPS, RECORD (chords or notes), GATE. REC records it (SEL: a rest), PLAY plays it; SEQ held: cleared
 *   LFO   TARGET, RATE, DEPTH, SHAPE. LFO again: on / off
 *   GLO   KEY, SCALE, PURE, CONCERT (GLO again: MIDI CH, TEMPO, and how busy the chip is)
 *   SEL   tap: HOLD (the chords go on; tap again to let them go). Hold it: BROWNOUT (the voltage collapses)
 *   SELECT  FALL, how long the collapse takes.  ALGORITHM  FLOOR, how far down it goes.  PRESETS  FEEDBACK.
 *   SAVE  tap: BROWNOUT starts with this sound (and the SEQ). Held: the starting sound
 *
 * The files: brownout.h (the sound; the audio interrupt), scale.h (the scales), this file (the keys, the chords, the
 * sounds, the pages). platform.c and the kit_*.h are Dinghy's. */
#include <stdint.h>
#define APP_NAME "BROWNOUT"
static void app_idle(void);
static void clock_rt(uint32_t st);
#define LCD_IDLE app_idle                       /* while the screen's DMA runs: MIDI in */
#define MIDI_RT_HOOK(st) clock_rt(st)
#define LCD_MIRROR 1                            /* FM-1 Mirror: kit_mirror.h */
#define CV_MAX (240u * 150u)
#define BACKUP_TAG0 'B'
#define BACKUP_TAG1 'O'
#include "platform.c"
#if BOARD_SMK37
#include "smk_wheel.h"
#endif

#include "kit_clock.h"
#include "brownout.h"
#include "scale.h"

static void live_note(uint32_t on, uint32_t note, uint32_t vel);
static void live_panic(void);
static void midi_program(uint32_t p);
static void midi_cc(uint32_t n, uint32_t v);
#define MIDI_NOTE(on, note, vel) live_note(on, note, vel)
#define MIDI_PANIC() live_panic()
#define MIDI_PROGRAM(p) midi_program(p)
#define MIDI_CC(n, v) midi_cc(n, v)
#include "kit_midi.h"

/* how busy the chip is: the time each block took, against the time it lasts. When it gets near the limit the fuzz's
 * oversampling goes from 4 to 2, and if that is not enough three chords become two: duller, but it never crackles */
static volatile uint32_t load_pub;              /* %, the busiest block of the last second or so */
#define BLOCK_TICKS 139320u                     /* 256 frames, in 24ths of a microsecond */
static void load_watch(uint32_t ticks)
{
    static uint32_t top, blocks, hot;
    if (ticks > top) top = ticks;
    if (ticks > BLOCK_TICKS * 80u / 100u) hot += 4u; else if (hot) hot--;
    if (hot > 40u) { hot = 0; if (os_now == 4u) load_step(2, NCH); else if (nch_now > 2u) load_step(2, 2); }
    if (++blocks >= 172u) { blocks = 0; load_pub = top * 100u / BLOCK_TICKS; top = 0; }
}

static void app_audio(int32_t *out, uint32_t frames)
{
#ifndef DINGHY_HOST
    uint32_t t0 = fm1_ticks();
#endif
    clock_audio(frames);
    brownout_block(out, frames);
    int32_t vol = midi_vol_q15();
    for (uint32_t i = 0; i < 2u * frames; i++) out[i] = (out[i] * (vol >> 2)) >> 13;
#ifndef DINGHY_HOST
    load_watch(fm1_ticks() - t0);
#else
    (void)load_watch;
#endif
}

#include "kit_mirror.h"
#define BACKUP_STOP() (live_panic(), clock_stop())
#include "kit_backup.h"

/* ---------------------------------------------------------------------------------------------- settings
 * How you play, not the sound: the key, the scale... SAVE keeps them with the MIDI settings. */
#define LONG_MS 700u
#define PUSH_MS 250u                            /* SEL held this long: BROWNOUT */
#define SET_VER 2u
static struct {
    uint8_t ver, ch, key, scale, pure, tempo;
    int8_t octave, concert;                     /* OCT- / OCT+; CONCERT: the whole instrument, in cents */
} set = {SET_VER, 0, 0, 2, 0, 72, 0, 0};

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

static const char *const pc_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

/* PURE: each degree of the key as a pure interval against the tonic (5-limit; the minor 7th 9:5), in cents */
static const int8_t pure_cents[12] = {0, 12, 4, 16, -14, -2, -10, 2, 14, -16, 18, -12};

static void scale_apply(void)
{
    scale_select(set.scale);
    scale_now.transpose = (int8_t)set.key;
    tune_seq++;
}

/* a pitch -> PURE (the interval against the tonic) and CONCERT */
static int32_t finish_pitch(int32_t p)
{
    int32_t pc = (((p + 128) >> 8) - (SCALE_BASE + set.key) + 1200) % 12;
    if (set.pure && !scales[scale_now.scale].cents[pc]) p += pure_cents[pc] * 256 / 100;
    return p + set.concert * 256 / 100;
}
#if BOARD_SMK37
static int32_t lowest_note(void) { return 29 + 12 * set.octave; }
#else
static int32_t lowest_note(void) { return 29 + 12 * set.octave; }   /* F1 (the lowest key), by OCT- / OCT+: it is a low
                                                                     * instrument, two octaves under the FM-1's own */
#endif

/* ---------------------------------------------------------------------------------------------- the chords
 * What a key plays: how far each note is above it, in half semitones, as near as the scale allows (so the third is
 * minor or major as the scale says). The first SOLID of them go into the fuzz; all of them are in the octave. */
static const struct { const char *name; uint8_t n, solid, at[NNOTE]; } chords[] = {
    {"ONE NOTE", 1, 1, {0}},
    {"OCTAVES", 3, 3, {0, 24, 48}},
    {"FIFTH", 3, 3, {0, 14, 24}},
    {"WIDE FIFTH", 4, 3, {0, 14, 24, 38}},
    {"SUS 2", 4, 3, {0, 14, 24, 28}},
    {"SUS 4", 4, 3, {0, 14, 24, 34}},
    {"TRIAD", 4, 3, {0, 14, 24, 31}},
    {"SEVENTH", 4, 2, {0, 14, 21, 31}},
    {"NINTH", 4, 2, {0, 14, 31, 52}},
    {"CLUSTER", 4, 4, {0, 3, 7, 24}},
};
#define CHORDS (sizeof chords / sizeof chords[0])
static volatile uint32_t chord_now = 6;

static int32_t scale_near(int32_t step, int32_t want)   /* the step nearest to WANT (half semitones) above STEP */
{
    if (!want) return step;
    int32_t root = scale_step_pitch(step), best = step, best_d = 1 << 20;
    for (int32_t s = step + 1; s <= step + 36; s++) {
        int32_t d = scale_step_pitch(s) - root - want * 128;
        if (d > 1024) break;
        if (d < 0) d = -d;
        if (d < best_d) { best_d = d; best = s; }
    }
    return best;
}
static uint32_t chord_notes(int32_t step, uint32_t kind, int32_t pitch[NNOTE], uint8_t *solid)   /* (the audio interrupt too) */
{
    uint32_t c = (kind == 0xFFu ? chord_now : kind) % CHORDS;
    *solid = chords[c].solid;
    int32_t was = step - 1;
    for (uint32_t i = 0; i < chords[c].n; i++) {
        int32_t s = scale_near(step, chords[c].at[i]);
        if (s <= was) s = was + 1;              /* (a scale with wide gaps: always a new note) */
        pitch[i] = finish_pitch(scale_step_pitch(s));
        was = s;
    }
    return chords[c].n;
}

/* ---------------------------------------------------------------------------------------------- the sound
 * Every setting of a sound is one byte in pat.v[]: the pages and SAVE work on it by number. */
enum {
    PR_BIAS = 0, PR_FUZZ, PR_AROUND, PR_BRIGHT,
    PR_WAVE, PR_DETUNE, PR_CHORD, PR_OCTAVE,
    PR_ATK, PR_DEC, PR_SUS, PR_REL,
    PR_GRIND, PR_SAG, PR_SUB, PR_HALL,
    PR_LFO_TGT, PR_LFO_RATE, PR_LFO_DEPTH, PR_LFO_SHAPE, PR_LFO_ON,
    PR_FALL, PR_FLOOR, PR_FEEDBACK,
    PR_PATTERN, PR_RATE, PR_RING, PR_FEEL, PR_ARP_ON,
    NPARAM
};
typedef struct { uint8_t lo, hi, step; } pdef_t;
#define WAVE_STRING 101u                        /* (WAVE: 0 sine, 25 triangle, 50 saw, 75 square, 100 pulse, then this) */
static int32_t wave_pub;                        /* (where the wave is now, Q8: for the readout and the picture) */
static const pdef_t pdef[NPARAM] = {
    {0, 84, 1}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, WAVE_STRING, 3}, {0, 100, 2}, {0, CHORDS - 1, 1}, {0, 100, 2},
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, LFO_TARGETS - 1, 1}, {0, 100, 2}, {0, 100, 2}, {0, LFO_SHAPES - 1, 1}, {0, 1, 1},
    {0, 100, 2}, {0, 28, 1}, {0, 100, 2},
    {0, PATTERNS - 1, 1}, {0, PICK_RATES - 1, 1}, {0, 100, 2}, {0, 100, 2}, {0, 1, 1},
};
/* BIAS: 0.80 .. 2.00 V by 0.05, then by 0.10 up to 8.00 */
static int32_t bias_mv(uint8_t v) { return v <= 24u ? 800 + v * 50 : 2000 + (v - 24) * 100; }
#define VOLT(cv) ((cv) <= 200 ? ((cv) - 80) / 5 : 24 + ((cv) - 200) / 10)   /* (hundredths of a volt) */
static int32_t floor_mv(uint8_t v) { return 600 + v * 50; }

typedef struct { uint8_t v[NPARAM]; uint8_t pad[32 - NPARAM]; } patch_t;
static patch_t pat;
/* the starting sound (0.0.1's MAINS; BRIGHT 78 is its old 60; WAVE 44 its old 55: a triangle leaning most of the way to a saw) */
static const uint8_t defaults[NPARAM] = {
    VOLT(250), 50, 47, 78,
    44, 40, 6, 70,
    12, 50, 100, 62,
    38, 50, 50, 30,
    LT_BIAS, 20, 30, LS_WALK, 0,
    34, 5, 0,
    0, 2, 60, 30, 0,
};

/* ---------------------------------------------------------------------------------------------- the SEQ
 * Steps of chords or single notes, recorded one by one (REC, then the keys; SEL a rest). A step keeps its key, so a new
 * KEY, SCALE or CHORD plays it in the new way. */
enum { SK_CHORD, SK_NOTE, SK_REST };
static const uint8_t seq_beats[] = {1, 2, 4, 8, 16};
static const char *const seq_len_names[] = {"1 BEAT", "2 BEATS", "1 BAR", "2 BARS", "4 BARS"};
#define SEQ_LENS (sizeof seq_beats)
typedef struct { uint8_t note[SEQ_MAX], kind[SEQ_MAX], n, len, rec, gate; } seq_t;
static seq_t seq = {{0}, {0}, 0, 2, SK_CHORD, 100};
static uint8_t rec_on, rec_fresh;
static void seq_record(uint8_t note, uint8_t kind)
{
    if (rec_fresh) { seq.n = 0; rec_fresh = 0; }
    if (seq.n < SEQ_MAX) { seq.note[seq.n] = note; seq.kind[seq.n] = kind; seq.n++; }
}
static int seq_ok(const seq_t *q)
{
    if (q->n > SEQ_MAX || q->len >= SEQ_LENS || q->rec > SK_NOTE || q->gate < 10u || q->gate > 100u) return 0;
    for (uint32_t i = 0; i < q->n; i++) if (q->kind[i] > SK_REST || q->note[i] > 127u) return 0;
    return 1;
}

/* ---------------------------------------------------------------------------------------------- SAVE
 * One sound: SAVE keeps it, with the SEQ and the GLO settings, and BROWNOUT starts with it. Held: the starting sound. */
static struct { uint32_t magic; patch_t pat; seq_t seq; } store;
#define BWN_MAGIC 0x334E5742u                 /* "BWN3" (0.0.3: the new WAVE) */
#define BWN_MAGIC2 0x324E5742u                /* "BWN2": 0.0.2's, its WAVE moved to the place that sounds like it */
#define BWN_BLOB 0u
static int patch_ok(const patch_t *q)           /* a sound read from flash, checked value by value */
{
    for (uint32_t i = 0; i < NPARAM; i++) if (q->v[i] < pdef[i].lo || q->v[i] > pdef[i].hi) return 0;
    return 1;
}
static void starting_sound(void)
{
    for (uint32_t k = 0; k < sizeof pat.pad; k++) pat.pad[k] = 0;
    for (uint32_t k = 0; k < NPARAM; k++) pat.v[k] = defaults[k];
}
static void store_load(void)
{
    starting_sound();
    if (blob_load(BWN_BLOB, &store, sizeof store) < 0 || (store.magic != BWN_MAGIC && store.magic != BWN_MAGIC2)) return;
    if (store.magic == BWN_MAGIC2 && store.pat.v[PR_WAVE] <= 100u) store.pat.v[PR_WAVE] = wave_was[store.pat.v[PR_WAVE]];
    if (patch_ok(&store.pat)) pat = store.pat;
    if (seq_ok(&store.seq)) seq = store.seq;
}
static int store_save(void)
{
    store.magic = BWN_MAGIC;
    store.pat = pat;
    store.seq = seq;
    return blob_save(BWN_BLOB, &store, sizeof store) >= 0;
}
static void midi_program(uint32_t p) { (void)p; }

static void glo_key(uint8_t note)               /* a key on the GLO page: the new KEY; everything moves with it */
{
    set.key = (uint8_t)(note % 12u);
    scale_apply();
}

/* ------------------------------------------------------------------------------------- the derived settings */
static int32_t note_step(int32_t note) { return scale_note_step(note); }   /* a key -> the nearest step of the scale */
static uint32_t bpm_now(void) { uint32_t b = (clock_bpm10() + 5u) / 10u; return b < 30u ? 30u : b > 300u ? 300u : b; }
static uint32_t blocks_of(uint32_t ms) { uint32_t b = ms * 2756u / 1000u; return b ? b : 1u; }
static uint32_t lfo_mhz(void)                   /* 0.02 .. 10 Hz, in thousandths */
{
    uint32_t e = pat.v[PR_LFO_RATE] * 9u * 768u / 100u, oct = e / 768u;
    return ((20u * (exp2_q30[e % 768u] >> 14)) >> 16) << oct;
}

static void sound_publish(void)
{
    static uint8_t was[NPARAM], first = 1;
    static uint32_t string_ms, string_l;
    const uint8_t *v = pat.v;
    if (first || v[PR_BIAS] != was[PR_BIAS]) bias_p = volt_p(bias_mv(v[PR_BIAS]));
    if (first || v[PR_FLOOR] != was[PR_FLOOR]) floor_p = volt_p(floor_mv(v[PR_FLOOR]));
    if (v[PR_WAVE] < WAVE_STRING) {             /* the wave: where WAVE is, and where the LFO moves it */
        static int32_t pq_was = -1;
        static uint32_t wave_ms;
        int32_t pq = v[PR_WAVE] * 256;
        uint8_t moved = v[PR_LFO_ON] && v[PR_LFO_DEPTH] && v[PR_LFO_TGT] == LT_WAVE;
        if (moved) pq = clampi(pq + (int32_t)(((int64_t)lfo_now_pub * (v[PR_LFO_DEPTH] * 25600 / 100)) >> 15), 0, 25600);
        if (first || was[PR_WAVE] == WAVE_STRING) up_make();
        /* (turned: at once; moved by the LFO: every 6 ms at most, like STRING: the redraw between the audio blocks) */
        if (first || was[PR_WAVE] == WAVE_STRING || v[PR_WAVE] != was[PR_WAVE] || (pq != pq_was && fm1_ms - wave_ms >= 6u)) {
            waves_make(pq);
            pq_was = pq;
            wave_ms = fm1_ms;
            wave_pub = pq;
        }
    } else if (fm1_ms - string_ms >= 6u) { string_ms = fm1_ms; string_row(string_l); string_l = (string_l + 1u) % NLV; }
    if (first || v[PR_CHORD] != was[PR_CHORD] || v[PR_DETUNE] != was[PR_DETUNE]) {
        chord_now = v[PR_CHORD];
        detune_q8 = v[PR_DETUNE] * v[PR_DETUNE] * 367 / 1000;   /* (40: 0.35 % either side, 100: 2.2 %) */
        tune_seq++;
    }
    collapse_step = (1u << 30) / blocks_of(collapse_ms[v[PR_FALL]]);
    fuzz_q12 = (int32_t)(exp2_q30[(v[PR_FUZZ] % 50u) * 768u / 50u] >> 19) << (v[PR_FUZZ] / 50u);   /* (0.5 .. 2) */
    around_q15 = v[PR_AROUND] * 32767 / 100;
    bright_q15 = v[PR_BRIGHT] * 32767 / 100;
    oct_q12 = v[PR_OCTAVE] * 4096 / 70;
    grind_q15 = v[PR_GRIND] * 32767 / 100;
    drive_q12 = 6554 + (v[PR_GRIND] > 38u ? (v[PR_GRIND] - 38) * 160 : 0);
    sag_q12 = v[PR_SAG] * 4096 / 50;
    sub_q15 = v[PR_SUB] * 100;
    fb_q15 = v[PR_FEEDBACK] * v[PR_FEEDBACK] * 327 / 100;   /* (a curve: the howl comes in gradually; held lower at the top in the engine) */
    {   /* the howl's tail, after the chords: heard for ~2 s (FEEDBACK low) .. ~5 s (full); -60 dB after 3 .. 7.5 s */
        uint32_t tail = 3000u + 4500u * v[PR_FEEDBACK] / 100u, i = 0;
        while (i < 100u && time_ms[i] < tail) i++;
        fb_tail_fall = (int32_t)fall_q24[i];
    }
    static int16_t hall_was = -1;
    if (v[PR_HALL] != hall_was) {               /* (more HALL: more of it, and longer) */
        hall_was = v[PR_HALL];
        hall_configure(v[PR_HALL] != 0, (uint8_t)(62u + v[PR_HALL] * 38u / 100u), 60, (uint8_t)(v[PR_HALL] * 80u / 100u));
    }
    arp_on = v[PR_ARP_ON];
    arp_pattern = v[PR_PATTERN];
    arp_rate = v[PR_RATE];
    arp_step_frames = 110250u * pick_div[v[PR_RATE] % PICK_RATES] / bpm_now();
    ring_fall = (int32_t)fall_q24[v[PR_RING]];
    feel_q8 = v[PR_FEEL] * 256u / 100u;
    /* the SEQ, for the interrupt: each step's scale step and kind */
    for (uint32_t i = 0; i < SEQ_MAX; i++) {
        uint8_t k = i < seq.n ? seq.kind[i] : SK_REST;
        seq_stepv[i] = (int16_t)(k == SK_REST ? 0 : note_step(seq.note[i]));
        seq_kind[i] = k == SK_REST ? 0xFEu : k == SK_NOTE ? 0u : 0xFFu;
    }
    seq_per = 24u * seq_beats[seq.len % SEQ_LENS];
    seq_gate = seq_per * seq.gate / 100u;
    seq_n = seq.n;
    atk_step = (int32_t)((1u << 30) / blocks_of(time_ms[v[PR_ATK]]));
    dec_fall = (int32_t)fall_q24[v[PR_DEC]];
    sus_q15 = v[PR_SUS] * 32767 / 100;
    rel_fall = (int32_t)fall_q24[v[PR_REL]];
    lfo_inc = lfo_mhz() * 97392u / 1000u;
    lfo_on_now = v[PR_LFO_ON];
    lfo_depth_q15 = v[PR_LFO_DEPTH] * 327;
    lfo_target = v[PR_LFO_TGT];
    lfo_shape = v[PR_LFO_SHAPE];
    for (uint32_t i = 0; i < NPARAM; i++) was[i] = v[i];
    first = 0;
}

/* ---------------------------------------------------------------------------------------------- playing */
static void note_send(uint8_t on, uint8_t note) { ev_send(on ? EV_ON : EV_OFF, note, on ? note_step(note) : 0, 0xFFu); }
static void all_off(void) { ev_send(EV_ALL_OFF, 0, 0, 0); }
static void play(uint8_t on, uint8_t note)
{
    midi_send((on ? 0x90u : 0x80u) | midi_out_ch(), note, on ? 100u : 0u);
    note_send(on, note);
}

static const char *message;
static uint32_t message_at;
static void say(const char *text) { message = text; message_at = fm1_ms; }
static void hold_set(uint8_t on)
{
    hold_on = on;
    say(on ? "HOLD: THE CHORDS GO ON" : "HOLD OFF: THEY END");
}

/* ---------------------------------------------------------------------------------------------- MIDI in */
static void live_note(uint32_t on, uint32_t note, uint32_t vel) { (void)vel; note_send((uint8_t)on, (uint8_t)(note & 127u)); }
static void live_panic(void) { all_off(); }
static void midi_cc(uint32_t n, uint32_t v)
{
    if (n == 1u) { pat.v[PR_LFO_DEPTH] = (uint8_t)(v * 100u / 127u); if (v) pat.v[PR_LFO_ON] = 1; }   /* the mod wheel */
    if (n == 20u) pat.v[PR_BIAS] = (uint8_t)(v * 84u / 127u);
    if (n == 21u) pat.v[PR_FUZZ] = (uint8_t)(v * 100u / 127u);
    if (n == 22u) pat.v[PR_AROUND] = (uint8_t)(v * 100u / 127u);
    if (n == 23u) pat.v[PR_BRIGHT] = (uint8_t)(v * 100u / 127u);
    if (n == 24u) pat.v[PR_FEEDBACK] = (uint8_t)(v * 100u / 127u);
    if (n == 64u && (v >= 64u) != hold_on) hold_set(v >= 64u);                    /* the sustain pedal: HOLD */
    if (n == 80u) brown_on = v >= 64u;                                            /* CC 80: BROWNOUT */
}

/* -------------------------------------------------------------------------------------------- the screen
 * As the family's others: IBM Plex Mono, the title and the battery on top, the SOUND LINE under it on every page, a
 * picture, the four knobs numbered underneath, a hint at the bottom. BROWNOUT's colours: the red of a hot filament for
 * the voltage and what the fuzz gets, amber for the octave that goes round it. */
#include "ui_font.h"
#include "brownout_boot_logo.h"

#define C_BG RGB(18, 16, 18)
#define C_INK RGB(238, 230, 218)
#define C_INK_DIM RGB(122, 112, 108)
#define C_HOT RGB(255, 78, 44)
#define C_HOT_DIM RGB(110, 40, 28)
#define C_AMBER RGB(255, 184, 84)
#define C_OFF RGB(144, 134, 134)
#define C_RULE RGB(56, 44, 46)
#define C_GRAPH RGB(38, 30, 33)
#define C_RED C_HOT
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
static uint8_t glo_page2;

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
        for (uint32_t i = 0; i < level; i++) cv_rect(3 + i * 6, 3, 5, 6, C_AMBER);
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
    if (mhz >= 1000000u) { p = put_num(b, (int32_t)(mhz / 1000000u), 0); *p++ = '.'; *p++ = (char)('0' + mhz % 1000000u / 100000u); put_str(p, " KHZ"); return; }
    p = put_num(b, (int32_t)(mhz / 1000u), 0);
    if (mhz < 100000u) { *p++ = '.'; *p++ = (char)('0' + mhz % 1000u / 100u); }
    put_str(p, " HZ");
}
static char *put_note(char *b, int32_t pitch)   /* "A3" (the nearest note, CONCERT taken out) */
{
    int32_t n = (pitch - set.concert * 256 / 100 + 128) >> 8;
    if (n < 0) n = 0;
    char *p = put_str(b, pc_names[n % 12]);
    return put_num(p, n / 12 - 1, 0);
}

static void cv_disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    for (int32_t dy = -r; dy <= r; dy++)
        for (int32_t dx = -r; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r + r / 2) cv_pset(cx + dx, cy + dy, c);
}
static uint16_t blend(uint16_t a, uint16_t b, int32_t t)   /* RGB565: a .. b, t 0 .. 256 */
{
    t = clampi(t, 0, 256);
    int32_t ra = a >> 11, ga = (a >> 5) & 63, ba = a & 31, rb = b >> 11, gb = (b >> 5) & 63, bb = b & 31;
    return (uint16_t)(((ra + (rb - ra) * t / 256) << 11) | ((ga + (gb - ga) * t / 256) << 5) | (ba + (bb - ba) * t / 256));
}

/* --- values as words */
static char *put_volts(char *b, int32_t mv)     /* "1.10 V" */
{
    char *p = put_num(b, mv / 1000, 0);
    *p++ = '.';
    *p++ = (char)('0' + mv % 1000 / 100);
    *p++ = (char)('0' + mv % 100 / 10);
    return put_str(p, " V");
}
static void fmt_param(char *b, uint8_t id)
{
    uint8_t v = pat.v[id];
    switch (id) {
    case PR_BIAS: put_volts(b, bias_mv(v)); return;
    case PR_FLOOR: put_volts(b, floor_mv(v)); return;
    case PR_FALL: fmt_ms(b, collapse_ms[v]); return;
    case PR_WAVE: {                             /* the shape, or between two: how far to the next; past SQUARE the width */
        static const char *const shape[] = {"SINE", "TRIANGLE", "SAW", "SQUARE", "PULSE 10%"}, *const way[] = {"SIN>TRI ", "TRI>SAW ", "SAW>SQR "};
        if (v == WAVE_STRING) put_str(b, "STRING");
        else if (v % 25u == 0u) put_str(b, shape[v / 25u]);
        else if (v > 75u) fmt(put_str(b, "PULSE "), 50 - (int32_t)(v - 75u) * 40 / 25, "%");
        else fmt(put_str(b, way[v / 25u]), (int32_t)(v % 25u) * 4, "%");
        return;
    }
    case PR_CHORD: put_str(b, chords[v % CHORDS].name); return;
    case PR_ATK: fmt_ms(b, time_ms[v]); return;
    case PR_DEC: case PR_REL: fmt_ms(b, time_ms[v]); return;
    case PR_OCTAVE: case PR_GRIND: case PR_SAG: case PR_SUB: case PR_HALL: case PR_FEEDBACK: if (!v) put_str(b, "OFF"); else fmt(b, v, "%"); return;
    case PR_LFO_TGT: put_str(b, lfo_target_names[v % LFO_TARGETS]); return;
    case PR_LFO_RATE: fmt_hz(b, lfo_mhz()); return;
    case PR_LFO_SHAPE: put_str(b, lfo_shape_names[v % LFO_SHAPES]); return;
    case PR_PATTERN: put_str(b, patterns[v % PATTERNS].name); return;
    case PR_RATE: put_str(b, pick_rate_names[v % PICK_RATES]); return;
    case PR_RING: fmt_ms(b, time_ms[v]); return;
    case PR_FEEL: if (!v) put_str(b, "MACHINE"); else fmt(b, v, "%"); return;
    default: fmt(b, v, "%"); return;
    }
}
static const char *param_label(uint8_t id)
{
    static const char *const labels[NPARAM] = {
        "BIAS", "FUZZ", "AROUND", "BRIGHT", "WAVE", "DETUNE", "CHORD", "OCTAVE", "ATTACK", "DECAY", "SUSTAIN", "RELEASE",
        "GRIND", "SAG", "SUB", "HALL", "TARGET", "RATE", "DEPTH", "SHAPE", "LFO", "FALL", "FLOOR", "FEEDBACK",
        "PATTERN", "RATE", "RING", "FEEL", "ARP",
    };
    return id < NPARAM ? labels[id] : "";
}
static uint32_t sound_notes(int32_t p[NNOTE], uint8_t *solid)   /* the newest chord's notes (none: the lowest C's) */
{
    int32_t k = newest_pub;
    int32_t step = k >= 0 ? ch[k].step : note_step(36);
    return chord_notes(step, k >= 0 ? ch[k].kind : 0xFFu, p, solid);
}

/* --- the SOUND LINE, on every page: FEEDBACK, the ARP, the SEQ, HOLD or BROWNOUT, the chords sounding, the level */
static void draw_sound_line(void)
{
    char b[40], *q = b;
    *q = 0;
    if (pat.v[PR_FEEDBACK]) q = put_str(put_num(put_str(q, "FB "), pat.v[PR_FEEDBACK], 0), "%  ");
    if (pat.v[PR_ARP_ON]) q = put_str(q, "ARP  ");
    if (rec_on) q = put_str(q, "REC  "); else if (clk_run && seq.n) q = put_str(q, "SEQ  ");
    if (q > b && q[-1] == ' ') { q[-2] = 0; }
    cv_begin(UI_WIDTH, 16, C_BG);
    int32_t dots = (int32_t)UI_WIDTH - 52 - (int32_t)NCH * 7;
    for (uint32_t i = 0; i < NCH; i++) cv_disc(dots + 3 + (int32_t)i * 7, 8, 2, chord_pub[i] >= 0 ? C_HOT : C_RULE);
    const char *tag = brown_pub > 1000 ? "BROWNOUT" : hold_on ? "HOLD" : 0;
    uint16_t tc = brown_pub > 1000 ? C_HOT : C_AMBER;
    int32_t room = dots - 6;
    if (tag && text_w(&UI_SMALL, b) + 8 + text_w(&UI_SMALL, tag) > room) cv_text(0, 1, &UI_SMALL, tag, tc, C_BG);
    else {
        int32_t x = b[0] ? cv_text(0, 1, &UI_SMALL, b, C_INK, C_BG) + 10 : 0;
        if (tag) cv_text(x, 1, &UI_SMALL, tag, tc, C_BG);
    }
    int32_t w = 44, x0 = (int32_t)UI_WIDTH - w, lv = clampi(out_lev_pub * w / 20000, 0, w);
    cv_rect(x0, 6, w, 5, C_GRAPH);
    cv_rect(x0, 6, lv, 5, lim_pub < 30000 ? C_HOT : C_HOT_DIM);
    cv_rect(x0 + 14000 * w / 20000, 3, 1, 11, C_OFF);
    cv_blit(UI_LEFT, LINE_Y);
}

/* --- HOME: the voltmeter (the voltage as it is this moment: it sags and drifts) and the sound as it is now */
static void digit(int32_t x, int32_t y, uint32_t d, uint16_t on, uint16_t off)   /* seven segments, 15 x 29 */
{
    static const uint8_t seg[10] = {0x77, 0x24, 0x5D, 0x6D, 0x2E, 0x6B, 0x7B, 0x25, 0x7F, 0x6F};   /* top, tl, tr, mid, bl, br, bottom */
    static const uint8_t box[7][4] = {{2, 0, 11, 3}, {0, 2, 3, 12}, {12, 2, 3, 12}, {2, 13, 11, 3}, {0, 15, 3, 12}, {12, 15, 3, 12}, {2, 26, 11, 3}};
    for (uint32_t i = 0; i < 7u; i++) cv_rect(x + box[i][0], y + box[i][1], box[i][2], box[i][3], seg[d % 10u] >> i & 1u ? on : off);
}
static void draw_home_pic(void)
{
    cv_begin(224, PIC_H, C_BG);
    /* the meter */
    int32_t mv = volt_pub;
    uint16_t on = blend(C_HOT_DIM, C_HOT, 60 + mv * 196 / 4000);
    cv_rect(7, 0, 76, 43, C_RULE);
    cv_rect(8, 1, 74, 41, RGB(28, 12, 12));
    uint32_t cv = (uint32_t)(mv + 5) / 10u;
    uint16_t off = RGB(44, 18, 17);
    digit(13, 7, cv / 100u, on, off);
    cv_rect(31, 33, 3, 3, on);
    digit(37, 7, cv / 10u % 10u, on, off);
    digit(57, 7, cv % 10u, on, off);
    cv_text(74, 26, &UI_SMALL, "V", on, RGB(28, 12, 12));
    /* the newest chord */
    char b[24];
    int32_t k = newest_pub;
    if (k >= 0 && chord_pub[k] >= 0) { char *p = put_note(b, chord_pub[k]); *p++ = ' '; put_str(p, chords[pat.v[PR_CHORD] % CHORDS].name); cv_text(7, 48, &UI_SMALL, b, C_INK, C_BG); }
    else cv_text(7, 48, &UI_SMALL, "PLAY A KEY", C_INK_DIM, C_BG);
    if (pat.v[PR_FEEDBACK]) {
        put_num(put_str(b, "FEEDBACK "), pat.v[PR_FEEDBACK], 0);
        cv_text(224 - 8 - text_w(&UI_SMALL, b), 48, &UI_SMALL, b, C_AMBER, C_BG);
    }
    /* the scope: from an upward crossing, so it stands still */
    int32_t x0 = 92, W = 125, mid = 30, A = 28;
    cv_rect(x0, mid, W, 1, C_RULE);
    uint32_t w = scope_w, st = w - SCOPE_N + 4u, at = st;
    int32_t lo = 0;
    uint8_t low = 0;
    for (uint32_t i = 0; i < SCOPE_N - 2u * (uint32_t)W - 8u; i++) {   /* (the deepest dip, then the way up from it) */
        int32_t v = scope[(st + i) % SCOPE_N];
        if (v < lo) { lo = v; low = 1; at = st + i; }
    }
    if (low) for (uint32_t i = 0; i < 60u; i++) if (scope[(at + i) % SCOPE_N] >= 0) { at += i; break; }
    static int32_t tall = 14000;                /* (a quiet sound is drawn larger, up to twice) */
    int32_t pk = 0, prev = mid;
    for (uint32_t i = 0; i < SCOPE_N; i++) { int32_t v = scope[i]; if (v < 0) v = -v; if (v > pk) pk = v; }
    tall += (clampi(pk, 7000, 14000) - tall) / 8;
    for (int32_t i = 0; i < W; i++) {
        int32_t a = scope[(at + 2u * (uint32_t)i) % SCOPE_N], c = scope[(at + 2u * (uint32_t)i + 1u) % SCOPE_N];
        int32_t y = clampi(mid - a * A / tall, 1, PIC_H - 3), y2 = clampi(mid - c * A / tall, 1, PIC_H - 3);
        if (i) { cv_line(x0 + i - 1, prev, x0 + i, y, on); cv_line(x0 + i - 1, prev + 1, x0 + i, y + 1, on); }
        cv_line(x0 + i, y, x0 + i, y2, on);
        prev = y2;
    }
    cv_blit(8, PIC_Y);
}

static void param_row(uint32_t knob, uint8_t id, uint16_t colour)
{
    char v[24];
    fmt_param(v, id);
    ui_row(knob, param_label(id), v, colour);
}

/* --- EDIT: the wave, and what a key plays: the notes for the fuzz, the notes of the octave */
static void draw_edit_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t W = 70, mid = 32, A = 24, prev = mid;
    cv_rect(0, mid, W, 1, C_RULE);
    for (int32_t x = 0; x <= W; x++) {
        int32_t y = clampi(mid - main_tab[3][(uint32_t)(x * 2048 / W) & 1023u] * A / 16384, 0, PIC_H - 1);
        if (x) cv_line(x - 1, prev, x, y, C_HOT);
        prev = y;
    }
    int32_t p[NNOTE];
    uint8_t solid;
    uint32_t n = sound_notes(p, &solid);
    int32_t x = 84;
    char b[8];
    cv_text(x, 0, &UI_SMALL, "INTO THE FUZZ", C_OFF, C_BG);
    int32_t xx = x;
    for (uint32_t i = 0; i < solid; i++) { put_note(b, p[i]); xx = cv_text(xx, 14, &UI_SMALL, b, C_HOT, C_BG) + 8; }
    cv_text(x, 34, &UI_SMALL, "THE OCTAVE", C_OFF, C_BG);
    xx = x;
    for (uint32_t i = 0; i < n; i++) { put_note(b, p[i] + 3072); xx = cv_text(xx, 48, &UI_SMALL, b, pat.v[PR_OCTAVE] ? C_AMBER : C_RULE, C_BG) + 8; }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- ENV: the envelope's shape */
static void draw_env_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t W = (int32_t)UI_WIDTH, base = PIC_H - 4, top = 18, H = base - top;
    int32_t xa = 2 + pat.v[PR_ATK] * 50 / 100, xd = xa + 4 + pat.v[PR_DEC] * 50 / 100, xr = W - 6 - pat.v[PR_REL] * 60 / 100;
    if (xr < xd + 12) xr = xd + 12;
    int32_t sy = base - pat.v[PR_SUS] * H / 100;
    cv_rect(0, base, W, 1, C_RULE);
    cv_line(0, base, xa, top, C_HOT);
    cv_line(xa, top, xd, sy, C_HOT);
    cv_line(xd, sy, xr, sy, C_HOT);
    cv_line(xr, sy, W - 1, base, C_HOT);
    cv_rect(xr, top, 1, base - top, C_RULE);
    cv_text(0, 0, &UI_SMALL, "EVERY CHORD", C_OFF, C_BG);
    const char *t = "LET GO";
    cv_text(xr - text_w(&UI_SMALL, t) - 3, 0, &UI_SMALL, t, C_OFF, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- FX: GRIND's bend, the SAG (how far under BIAS the voltage is now), the SUB, the HALL */
static void draw_fx_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t pw = 47, gap = 7, top = 14, H = PIC_H - top - 2;
    static const char *const nm[4] = {"GRIND", "SAG", "SUB", "HALL"};
    for (int32_t k = 0; k < 4; k++) {
        int32_t x = k * (pw + gap);
        uint8_t on = pat.v[PR_GRIND + k] != 0;
        cv_text(x, 0, &UI_SMALL, nm[k], on ? C_INK : C_INK_DIM, C_BG);
        cv_rect(x, top, pw, H, C_GRAPH);
    }
    /* GRIND: straight, then bent */
    int32_t prev = 0;
    for (int32_t x = 0; x < pw - 4; x++) {
        int32_t in = (x * 2 - (pw - 5)) * 32767 / (pw - 5), g = grind_q15;
        int32_t t = tab1k(tanh_tab, clampi((((in >> 2) * (drive_q12 >> 2)) >> 10) + 32768, 0, 65535));
        int32_t v = mul15(in, Q15 - g) + mul15(t, g), y = top + H / 2 - v * (H / 2 - 3) / 32768;
        if (x) cv_line(x + 1, prev, x + 2, y, C_HOT);
        prev = y;
    }
    /* SAG: BIAS as a line, the voltage now as a bar */
    int32_t x = pw + gap, set_mv = bias_mv(pat.v[PR_BIAS]), full = H - 8;
    int32_t h = clampi(volt_pub * (full - 6) / (set_mv ? set_mv : 1), 1, full);
    cv_rect(x + 10, top + H - 2 - h, pw - 20, h, C_HOT);
    for (int32_t i = 0; i < pw - 6; i += 4) cv_rect(x + 3 + i, top + H - 2 - (full - 6), 2, 1, C_INK);
    /* SUB: the slow wave under everything */
    x = 2 * (pw + gap);
    int32_t a = pat.v[PR_SUB] * (H / 2 - 3) / 100;
    for (int32_t i = 0; i < pw - 4; i++) {
        int32_t y = top + H / 2 - sinq((uint32_t)i * (0xFFFFFFFFu / (uint32_t)(pw - 5))) * a / 32768;
        cv_rect(x + 2 + i, y - 1, 1, 3, pat.v[PR_SUB] ? C_HOT : C_INK_DIM);
    }
    /* HALL: its echoes, falling away */
    x = 3 * (pw + gap);
    h = pat.v[PR_HALL] * (H - 6) / 100;
    for (int32_t i = 0; i < 9 && h > 0; i++) { cv_rect(x + 3 + i * 5, top + H - 2 - h, 2, h, i ? C_AMBER : C_INK); h = h * 3 / 4; }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- LFO: its shape, a dot where it is (WALK: where it has wandered) */
static int32_t lfo_shape_at(uint32_t ph, uint8_t shp)
{
    switch (shp) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM: { uint32_t s = (ph >> 29) * 2654435761u; return (int32_t)(s >> 16) - 32768; }
    case LS_WALK: {                             /* (a fixed walk to show the shape) */
        int32_t v = 0, w = 0;
        uint32_t r = 0x2545F491u, steps = ph >> 25;
        for (uint32_t i = 0; i <= steps; i++) { v = clampi(v + (int32_t)(rnd_next(&r) >> 4) - 2048, -2400, 2400); w = clampi(w + v, -30000, 30000); }
        return w;
    }
    default: return sinq(ph);
    }
}
static void draw_lfo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint8_t shp = pat.v[PR_LFO_SHAPE];
    int32_t mid = PIC_H / 2, depth = pat.v[PR_LFO_ON] ? pat.v[PR_LFO_DEPTH] : 0, prev = mid, amp = depth ? 4 + depth * 24 / 100 : 14;
    uint16_t c = depth ? C_INK : C_INK_DIM;
    for (uint32_t x = 0; x < UI_WIDTH; x++) {
        int32_t y = mid - lfo_shape_at(x * (0xFFFFFFFFu / UI_WIDTH), shp) * amp / 32768;
        if (x) cv_line((int32_t)x - 1, prev, (int32_t)x, y, c);
        prev = y;
    }
    uint32_t ph = lfo_ph_pub;
    int32_t x = (int32_t)((ph >> 16) * UI_WIDTH >> 16);
    int32_t y = mid - (shp == LS_WALK ? lfo_now_pub : lfo_shape_at(ph, shp)) * amp / 32768;
    cv_disc(x, clampi(y, 3, PIC_H - 4), 3, C_HOT);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- GLO: the key, its scale on a keyboard */
static void draw_glo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t x = cv_text(0, 0, &UI_LARGE, pc_names[set.key % 12u], C_HOT, C_BG);
    cv_text(x + 8, 4, &UI_SMALL, scales[scale_now.scale].name, C_INK, C_BG);
    static const uint8_t white[7] = {0, 2, 4, 5, 7, 9, 11}, black[5] = {1, 3, 6, 8, 10};
    static const uint8_t black_at[5] = {1, 2, 4, 5, 6};
    int32_t ww = 14, y = 26, kh = 34;
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 7u; i++) {
            int32_t kx = (int32_t)(o * 7u + i) * (ww + 1);
            uint8_t in = scale_contains(white[i]), root = white[i] == set.key % 12u;
            cv_rect(kx, y, ww, kh, root ? C_HOT : in ? C_INK : C_INK_DIM);
        }
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 5u; i++) {
            int32_t kx = (int32_t)(o * 7u + black_at[i]) * (ww + 1) - 5;
            uint8_t in = scale_contains(black[i]), root = black[i] == set.key % 12u;
            cv_rect(kx, y, 9, 20, C_BG);
            cv_rect(kx + 1, y, 7, 19, root ? C_HOT : in ? C_AMBER : C_GRAPH);
        }
    if (set.pure) cv_text((int32_t)UI_WIDTH - text_w(&UI_SMALL, "PURE"), 13, &UI_SMALL, "PURE", C_HOT, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- ARP: the six strings, the pattern on them; the thumb's strings red (into the fuzz), the fingers' amber */
static void draw_arp_pic(void)
{
    static uint32_t seen[STRINGS], at[STRINGS];
    uint32_t now = fm1_ms;
    for (uint32_t i = 0; i < STRINGS; i++) if (pick_flash[i] != seen[i]) { seen[i] = pick_flash[i]; at[i] = now; }
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint32_t pi = pat.v[PR_PATTERN] % PATTERNS, len = patterns[pi].len;
    int32_t gap = 8, top = 5, colw = ((int32_t)UI_WIDTH - 40) / (int32_t)len;
    uint8_t on = pat.v[PR_ARP_ON];
    for (uint32_t row = 0; row < STRINGS; row++) {
        uint32_t st = STRINGS - 1u - row;
        int32_t y = top + (int32_t)row * gap;
        uint8_t hot = on && now - at[st] < 140u;
        cv_rect(14, y, (int32_t)UI_WIDTH - 54, 1, hot ? C_INK : C_RULE);
        cv_rect(4, y - 1, 5, 3, st < 3u ? C_HOT_DIM : C_AMBER);   /* (the thumb's strings red, the fingers' amber) */
        if (pi == PAT_WANDER) continue;
        for (uint32_t k = 0; k < len; k++) {
            if (!(patterns[pi].step[k] >> st & 1u)) continue;
            uint8_t cur = on && arp_pos_pub == k;
            cv_disc(22 + (int32_t)k * colw, y, cur ? 3 : 2, cur ? C_INK : st < 3u ? C_HOT : C_AMBER);
        }
    }
    cv_text(0, top + 6 * gap - 1, &UI_SMALL, on ? "THUMB: FUZZ   FINGERS: OCTAVE" : "ARP: START PICKING", on ? C_OFF : C_AMBER, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- SEQ: a box a step: its note, and a chord's name (or a dot for one note) */
static void draw_seq_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    if (!seq.n) {
        cv_text(0, 8, &UI_SMALL, rec_on ? "PLAY THE KEYS, ONE BY ONE" : "EMPTY. REC, THEN PLAY KEYS", rec_on ? C_AMBER : C_OFF, C_BG);
        cv_text(0, 26, &UI_SMALL, "SEL: A REST    HOLD SEQ: CLEAR", C_OFF, C_BG);
    }
    int32_t w = ((int32_t)UI_WIDTH - 3 * 3) / 4, h = 14;
    for (uint32_t i = 0; i < seq.n; i++) {
        int32_t x = (int32_t)(i % 4u) * (w + 3), y = (int32_t)(i / 4u) * (h + 2);
        uint8_t cur = (int32_t)i == seq_step_pub;
        uint16_t bg = cur ? C_HOT_DIM : C_GRAPH;
        cv_rect(x, y, w, h, bg);
        if (cur) cv_rect(x, y + h - 1, w, 1, C_HOT);
        char b[16];
        if (seq.kind[i] == SK_REST) put_str(b, "-");
        else {
            int32_t p[NNOTE];
            uint8_t solid;
            chord_notes(note_step(seq.note[i]), 0, p, &solid);
            char *q = put_note(b, p[0]);
            if (seq.kind[i] == SK_CHORD) put_str(q, "+"); else *q = 0;
        }
        cv_text(x + 3, y + 1, &UI_SMALL, b, seq.kind[i] == SK_CHORD ? C_INK : C_AMBER, bg);
    }
    cv_blit(UI_LEFT, PIC_Y);
}
static void draw_seq_rows(void)
{
    char v[16];
    ui_row(0, "LENGTH", seq_len_names[seq.len % SEQ_LENS], C_HOT);
    fmt(v, seq.n, seq.n == 1u ? " STEP" : " STEPS");
    ui_row(1, "STEPS", seq.n ? v : "EMPTY", C_HOT);
    ui_row(2, "RECORD", seq.rec == SK_NOTE ? "NOTES" : "CHORDS", C_AMBER);
    if (seq.gate >= 100u) put_str(v, "TIED"); else fmt(v, seq.gate, "%");
    ui_row(3, "GATE", v, C_HOT);
}

static void draw_glo_rows(void)
{
    char v[24];
    if (glo_page2) {
        if (set.ch) fmt(v, set.ch, "");
        ui_row(0, "MIDI CH", set.ch ? v : "OMNI", C_INK);
        fmt(v, (int32_t)bpm_now(), clk_ext() ? " MIDI" : " BPM");
        ui_row(1, "TEMPO", v, C_INK);
        fmt(v, (int32_t)load_pub, "%");
        ui_row(2, "LOAD", v, load_pub > 80u ? C_HOT : C_INK);
        ui_row(3, "FUZZ RATE", os_now == 4u ? "4X" : nch_now == NCH ? "2X" : "2X, 2 CHORDS", os_now == 4u ? C_INK : C_AMBER);
        return;
    }
    ui_row(0, "KEY", pc_names[set.key % 12u], C_HOT);
    const char *sn = scales[scale_now.scale].name;
    uint32_t len = 0;
    while (sn[len]) len++;
    ui_row(1, len > 12u ? "" : "SCALE", sn, C_INK);
    ui_row(2, "PURE", set.pure ? "ON" : "OFF", set.pure ? C_AMBER : C_OFF);
    put_str(put_num(v, set.concert, 1), " CENTS");
    ui_row(3, "CONCERT", set.concert ? v : "A = 440", set.concert ? C_AMBER : C_INK);
}

/* ------------------------------------------------------------------------------------- knobs and keys */
static int32_t step_clamp(int32_t v, int32_t d, int32_t lo, int32_t hi)
{
    v += d;
    return v < lo ? lo : v > hi ? hi : v;
}
static void param_turn(uint8_t id, int32_t d)
{
    if (!d || id >= NPARAM) return;
    int32_t v = pat.v[id];
    if (id == PR_WAVE) {                        /* (STRING is one click past SAW, and one click back from it) */
        if (v == WAVE_STRING) { if (d < 0) pat.v[id] = 100; return; }
        if (v < 100 || d < 0) {                 /* (and it stops at each shape on the way: 25, 50, 75) */
            int32_t t = step_clamp(v, d * pdef[id].step, 0, 100);
            for (int32_t k = 25; k <= 75; k += 25) if ((v < k && t > k) || (v > k && t < k)) { t = k; if (d > 0) break; }
            pat.v[id] = (uint8_t)t;
            return;
        }
    }
    pat.v[id] = (uint8_t)step_clamp(v, d * pdef[id].step, pdef[id].lo, pdef[id].hi);
    if (id == PR_LFO_DEPTH && d > 0) pat.v[PR_LFO_ON] = 1;
}
static int8_t knob_param(uint8_t page, uint32_t k)   /* the setting a knob turns on a page (-1: not a sound's) */
{
    switch (page) {
    case P_HOME: return (int8_t)(PR_BIAS + k);
    case P_FX: return (int8_t)(PR_GRIND + k);
    case P_EDIT: return (int8_t)(PR_WAVE + k);
    case P_ENV: return (int8_t)(PR_ATK + k);
    case P_LFO: return (int8_t)(PR_LFO_TGT + k);
    case P_ARP: return (int8_t)(PR_PATTERN + k);
    default: return -1;
    }
}
static void edit_page(uint8_t page, const int32_t s[4])
{
    for (uint32_t k = 0; k < 4u; k++) {
        if (!s[k]) continue;
        int8_t id = knob_param(page, k);
        if (id >= 0) { param_turn((uint8_t)id, s[k]); continue; }
        if (page == P_SEQ) {
            if (k == 0) seq.len = (uint8_t)step_clamp(seq.len, s[k], 0, SEQ_LENS - 1);
            if (k == 1) seq.n = (uint8_t)step_clamp(seq.n, s[k], seq.n ? 1 : 0, seq.n);   /* (it only trims) */
            if (k == 2) seq.rec = s[k] > 0 ? SK_NOTE : SK_CHORD;
            if (k == 3) seq.gate = (uint8_t)step_clamp(seq.gate, s[k] * 5, 10, 100);
            continue;
        }
        if (glo_page2) {
            if (k == 0) { set.ch = (uint8_t)step_clamp(set.ch, s[k], 0, 16); midi_ch = set.ch; }
            if (k == 1) { set.tempo = (uint8_t)step_clamp(set.tempo, s[k], 40, 240); clk_tempo = set.tempo; }
        } else {
            if (k == 0) set.key = (uint8_t)((set.key + 120 + s[k]) % 12);
            if (k == 1) set.scale = (uint8_t)(((int32_t)set.scale + (int32_t)SCALE_COUNT * 4 + s[k]) % (int32_t)SCALE_COUNT);
            if (k == 2) set.pure = s[k] > 0;
            if (k == 3) set.concert = (int8_t)step_clamp(set.concert, s[k], -50, 50);
            scale_apply();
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
    case P_HOME: return "BROWNOUT";
    case P_FX: return "FX";
    case P_EDIT: return "EDIT";
    case P_ENV: return "ENV";
    case P_LFO: return pat.v[PR_LFO_ON] ? "LFO  ON" : "LFO  OFF";
    case P_ARP: return pat.v[PR_ARP_ON] ? "ARP  ON" : "ARP  OFF";
    case P_SEQ: return rec_on ? "SEQ  REC" : clk_run ? "SEQ  PLAY" : "SEQ";
    default: return glo_page2 ? "GLO  2" : "GLO";
    }
}
static void draw_footer(uint8_t page)
{
    switch (page) {
    case P_HOME: ui_footer(hold_on ? "SEL: LET GO  HOLD: BROWNOUT" : "SEL: HOLD  HOLD: BROWNOUT", hold_on ? C_AMBER : C_OFF); break;
    case P_FX: ui_footer("SAG: LOUD PULLS THE VOLTS DOWN", C_OFF); break;
    case P_EDIT: ui_footer("WAVE: SINE .. PULSE, STRING", C_OFF); break;
    case P_ENV: ui_footer("THE ENVELOPE FEEDS THE FUZZ", C_OFF); break;
    case P_LFO: ui_footer("LFO: ON / OFF", C_OFF); break;
    case P_ARP: ui_footer("ARP: ON / OFF", C_OFF); break;
    case P_SEQ: ui_footer(rec_on ? "REC: DONE   SEL: A REST" : seq.n ? "PLAY: PLAY IT   REC: AGAIN" : "REC: RECORD STEPS", rec_on ? C_AMBER : C_OFF); break;
    default: ui_footer(glo_page2 ? "GLO: KEY AND SCALE" : "KEYS: THE KEY  GLO: PAGE 2", C_OFF); break;
    }
}

#define MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
static uint32_t page_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    MIX(set.key); MIX(set.scale); MIX(set.pure); MIX(set.concert); MIX(newest_pub);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    switch (page) {
    case P_HOME:
        MIX(volt_pub / 10); MIX(newest_pub >= 0 ? chord_pub[newest_pub] : -1);
        if (out_lev_pub > 60) MIX(fm1_ms / 40u);
        break;
    case P_FX: MIX(volt_pub / 20); break;
    case P_EDIT: MIX(age_ctr); MIX(wave_pub >> 6); if (pat.v[PR_WAVE] == WAVE_STRING) MIX(fm1_ms / 100u); break;
    case P_LFO: MIX(lfo_ph_pub >> 25); MIX(lfo_now_pub >> 10); break;
    case P_ARP: MIX(arp_pos_pub); for (uint32_t i = 0; i < STRINGS; i++) MIX(pick_flash[i]); MIX(fm1_ms / 50u); break;
    case P_SEQ: MIX(seq.n); MIX(seq_step_pub); MIX(rec_on); for (uint32_t i = 0; i < seq.n; i++) { MIX(seq.note[i]); MIX(seq.kind[i]); } break;
    default: break;
    }
    return h;
}
static uint32_t row_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    MIX(glo_page2); MIX(set.key); MIX(set.concert); MIX(set.pure);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    if (page == P_GLO) { MIX(set.scale); MIX(set.ch); if (glo_page2) { MIX(load_pub); MIX(os_now); MIX(nch_now); MIX(bpm_now()); MIX(clk_ext()); } }
    if (page == P_SEQ) { MIX(seq.len); MIX(seq.n); MIX(seq.rec); MIX(seq.gate); }
    return h;
}
#undef MIX

static void draw_page(uint8_t page, uint8_t whole)
{
    int8_t base = knob_param(page, 0);
    switch (page) {
    case P_HOME: draw_home_pic(); break;
    case P_FX: draw_fx_pic(); break;
    case P_EDIT: draw_edit_pic(); break;
    case P_ENV: draw_env_pic(); break;
    case P_LFO: draw_lfo_pic(); break;
    case P_ARP: draw_arp_pic(); break;
    case P_SEQ: draw_seq_pic(); if (whole) draw_seq_rows(); return;
    default: draw_glo_pic(); if (whole) draw_glo_rows(); return;
    }
    if (!whole || base < 0) return;
    for (uint32_t k = 0; k < 4u; k++) {
        uint8_t id = (uint8_t)(base + (int8_t)k);
        param_row(k, id, id == PR_AROUND || id == PR_OCTAVE || id == PR_HALL ? C_AMBER : page == P_LFO || page == P_ARP ? C_INK : C_HOT);
    }
}

static uint32_t idle_ok;
static void app_idle(void) { if (idle_ok) midi_poll(1); }

/* ----------------------------------------------------------------------------------------------- the loop */
#define NBTN 18u
static void app_main(void)
{
    uint32_t held_since[NBTN] = {0}, was_on_page = 0;
    uint8_t page = P_HOME, drawn_page = 0xFF, sel_browned = 0, long_done = 0;
    uint32_t prev_keys = 0, drawn_state = 0, drawn_rows = 0, drawn_footer = ~0u, title_state = ~0u, drawn_line = ~0u;
    uint8_t key_note[27] = {0};                 /* (the note each key started: OCT may move while it is down) */
    static char msg[48];
#if !BOARD_SMK37
    uint8_t battery_drawn = UINT8_MAX;
#endif

    if (settings_load(&set, sizeof set) || set.ver != SET_VER) {
        set.ver = SET_VER; set.ch = 0; set.key = 0; set.scale = 2; set.pure = 0; set.octave = 0; set.concert = 0; set.tempo = 72;
    }
    if (set.tempo < 40u || set.tempo > 240u) set.tempo = 72;
    clk_tempo = set.tempo;
    if (set.ch > 16u) set.ch = 0;
    if (set.key > 11u) set.key = 0;
    if (set.scale >= SCALE_COUNT) set.scale = 2;
    if (set.octave < -1 || set.octave > 2) set.octave = 0;
    if (set.concert < -50 || set.concert > 50) set.concert = 0;
    set.pure &= 1u;
    midi_ch = set.ch;
    store_load();
    sound_publish();
    scale_apply();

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

        /* ---- buttons: pages on press; holds; taps on release */
        for (uint32_t i = 0; i < NBTN; i++) {
            uint32_t bit = 1u << i;
            if (b & bit) {
                held_since[i] = now;
                uint8_t to = button_page(i);
                if (to != 0xFF) {
                    if (page == to) was_on_page |= bit; else was_on_page &= ~bit;
                    page = to;
                }
                if (i == BTN_OCT_DOWN || i == BTN_OCT_UP) {
                    set.octave = (int8_t)step_clamp(set.octave, i == BTN_OCT_UP ? 1 : -1, -1, 2);
                    char *p = put_str(msg, "OCTAVE ");
                    if (set.octave) put_num(p, set.octave, 1); else put_str(p, "0");
                    say(msg);
                }
                if (i == BTN_SEL) sel_browned = 0;
                if (i == BTN_SEQ || i == BTN_SAVE) long_done &= (uint8_t)~(i == BTN_SEQ ? 1u : 2u);
            }
            /* SEQ held on its page: cleared. SAVE held: the starting sound */
            if (i == BTN_SEQ && (held_b & bit) && !(long_done & 1u) && page == P_SEQ && (was_on_page & bit) && now - held_since[i] >= LONG_MS) {
                long_done |= 1u;
                seq.n = 0;
                rec_on = 0;
                say("SEQ CLEARED");
            }
            if (i == BTN_SAVE && (held_b & bit) && !(long_done & 2u) && now - held_since[i] >= LONG_MS) {
                long_done |= 2u;
                starting_sound();
                say("THE STARTING SOUND (SAVE: KEEP IT)");
            }
            /* SEL held: BROWNOUT, for as long as it is held */
            if (i == BTN_SEL && (held_b & bit) && now - held_since[i] >= PUSH_MS) {
                if (!sel_browned) say("BROWNOUT");
                sel_browned = 1;
                brown_on = 1;
            }
            if (rel & bit) {
                if (i == BTN_GLO && (was_on_page & bit)) glo_page2 = !glo_page2;
                if (i == BTN_LFO && (was_on_page & bit)) { pat.v[PR_LFO_ON] = !pat.v[PR_LFO_ON]; say(pat.v[PR_LFO_ON] ? "LFO ON" : "LFO OFF"); }
                if (i == BTN_ARP && (was_on_page & bit)) { pat.v[PR_ARP_ON] = !pat.v[PR_ARP_ON]; say(pat.v[PR_ARP_ON] ? "ARP: PICKING" : "ARP OFF: WHOLE CHORDS"); }
                if (i == BTN_PLAY) {
                    clock_toggle();
                    if (!seq.n) say("NO SEQ: REC IT ON SEQ");
                }
                if (i == BTN_REC) {
                    rec_on = !rec_on;
                    rec_fresh = rec_on;
                    if (rec_on) page = P_SEQ;
                    say(rec_on ? (seq.rec == SK_NOTE ? "REC: PLAY THE NOTES" : "REC: PLAY THE CHORDS") : "RECORDED");
                }
                if (i == BTN_SEL) {
                    if (sel_browned) { brown_on = 0; sel_browned = 0; say("THE POWER COMES BACK"); }
                    else if (rec_on) { seq_record(0, SK_REST); say("A REST"); }
                    else hold_set(!hold_on);
                }
                if (i == BTN_SAVE && !(long_done & 2u)) {   /* SAVE: this sound, the SEQ and the settings, for the next power-on */
                    int ok = store_save();
                    settings_save(&set, sizeof set);
                    say(ok ? "SAVED: BROWNOUT STARTS WITH THIS" : "COULD NOT SAVE");
                }
            }
        }

        /* ---- encoders: SELECT: FALL; ALGORITHM: FLOOR; PRESETS: FEEDBACK */
        int32_t e = fm1_enc_take(ENC_SELECT);
        if (e) { param_turn(PR_FALL, e); fmt_param(put_str(msg, "BROWNOUT FALL "), PR_FALL); say(msg); }
        e = fm1_enc_take(ENC_ALGORITHM);
        if (e) { param_turn(PR_FLOOR, e); fmt_param(put_str(msg, "BROWNOUT FLOOR "), PR_FLOOR); say(msg); }
        e = fm1_enc_take(ENC_PRESETS);
        if (e) { param_turn(PR_FEEDBACK, e); fmt_param(put_str(msg, "FEEDBACK "), PR_FEEDBACK); say(msg); }
        int32_t steps[4];
        for (uint32_t k = 0; k < 4; k++) steps[k] = fm1_enc_take(ENC_KNOB1 + k);
        if (steps[0] || steps[1] || steps[2] || steps[3]) edit_page(page, steps);

        /* ---- the keys: a chord each, the scale in it */
        uint32_t keys = fm1_in.notes, down = keys & ~prev_keys, up = prev_keys & ~keys;
        prev_keys = keys;
        for (uint32_t k = 0; k < 27u; k++) {
            int32_t note = lowest_note() + (int32_t)k;
            if ((up >> k & 1u) && key_note[k]) { play(0, key_note[k]); key_note[k] = 0; }
            if (down >> k & 1u) {
                if (page == P_GLO) {
                    glo_key((uint8_t)note);
                    put_str(put_str(msg, "KEY "), pc_names[set.key % 12u]);
                    say(msg);
                } else {
                    key_note[k] = (uint8_t)note;
                    play(1, (uint8_t)note);
                    if (rec_on) seq_record((uint8_t)note, seq.rec);
                }
            }
        }

        midi_poll(0);
        sound_publish();
        if (message && now - message_at > 1500u && !sel_browned) message = 0;

        /* ---- LEDs: the keys held lit; the scale's notes glow. SEL: lit in a BROWNOUT, glowing with HOLD */
        for (uint32_t k = 0; k < 27u; k++) {
            int32_t n = lowest_note() + (int32_t)k, pc = (n + 1200) % 12;
            fm1_led_key(KEY_LED(k), keys >> k & 1u);
            fm1_led_key_glow(KEY_LED(k), scale_contains((uint8_t)pc));
        }
        fm1_led_key(BTN_FX, page == P_FX);
        fm1_led_key(BTN_SEL, brown_on);
        fm1_led_key_glow(BTN_SEL, hold_on);
        fm1_led_key(BTN_OCT_UP, set.octave > 0);
        fm1_led_key(BTN_OCT_DOWN, set.octave < 0);
        fm1_led_key(BTN_HOME, page == P_HOME);
        fm1_led_key(BTN_EDIT, page == P_EDIT);
        fm1_led_key(BTN_ENV, page == P_ENV);
        fm1_led_key(BTN_LFO, page == P_LFO);
        fm1_led_key_glow(BTN_LFO, pat.v[PR_LFO_ON] && pat.v[PR_LFO_DEPTH]);
        fm1_led_key(BTN_GLO, page == P_GLO);
        fm1_led_key(BTN_ARP, page == P_ARP);
        fm1_led_key_glow(BTN_ARP, pat.v[PR_ARP_ON]);
        fm1_led_key(BTN_SEQ, page == P_SEQ);
        fm1_led_key_glow(BTN_SEQ, seq.n != 0);
        fm1_led_key(BTN_PLAY, clk_run);
        fm1_led_key(BTN_REC, rec_on && (now / 300u & 1u));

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
        uint16_t tc = page == P_HOME ? C_HOT : C_INK;
        uint32_t ts = 2166136261u;
        for (const char *c = title; *c; c++) ts = (ts ^ (uint8_t)*c) * 16777619u;
        ts ^= (uint32_t)page << 24;
        if (ts != title_state) {
            lcd_fill(UI_LEFT, 10, UI_WIDTH - UI_BATTERY_WIDTH - 4u, 26, C_BG);
            ui_text(UI_LEFT, 13, UI_WIDTH - UI_BATTERY_WIDTH - 8u, &UI_LARGE, title, tc, 0);
            title_state = ts;
        }
        uint32_t vs = 0;
        for (uint32_t i = 0; i < NCH; i++) vs = vs << 1 | (chord_pub[i] >= 0);
        uint32_t ls = (uint32_t)(out_lev_pub >> 9) ^ (uint32_t)pat.v[PR_FEEDBACK] << 9 ^ (uint32_t)pat.v[PR_ARP_ON] << 16 ^ (uint32_t)rec_on << 27 ^ (uint32_t)(clk_run && seq.n) << 28 ^ (uint32_t)hold_on << 17 ^ (uint32_t)(brown_pub > 1000) << 18 ^
                      vs << 19 ^ (uint32_t)(lim_pub < 30000) << 26;
        if (ls != drawn_line) { draw_sound_line(); drawn_line = ls; }
        uint32_t ps = page_state(page), rs = row_state(page);
        if (whole || ps != drawn_state || rs != drawn_rows) {
            draw_page(page, whole || rs != drawn_rows);
            drawn_state = ps;
            drawn_rows = rs;
        }
        uint32_t fs = (uint32_t)(uintptr_t)message ^ message_at * 31u ^ (uint32_t)page << 3 ^ (uint32_t)glo_page2 << 13 ^ (uint32_t)hold_on << 14 ^ (uint32_t)rec_on << 15 ^ (uint32_t)(seq.n != 0) << 16;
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
