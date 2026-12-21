/* SPDX-License-Identifier: GPL-3.0-only */
/* BROWNOUT's sound: chords into a starved fuzz. Everything here runs in the audio interrupt (or is set up for it by the
 * main loop).
 *
 *   A KEY          is a chord: up to four notes, two detuned oscillators each (WAVE: sine .. saw). Up to three chords.
 *   THE FUZZ       two transistors in a row, all the chords through the same pair. BIAS is the voltage they run on. At
 *                  6 V they are always open: fat. At 4.5 V: even. Under 2 V the second one rests closed, and only the
 *                  peaks get through: it spits, chokes and comes back. Playing pulls the voltage down (SAG), and it
 *                  drifts a little by itself, as a real supply does.
 *   THE OCTAVE     every note again, an octave up, richer. AROUND: how much of it goes round the fuzz, not into it. The
 *                  fuzz gets the solid notes (root, fifth, octave); the octave carries the whole chord. What goes
 *                  round still opens and closes with the fuzz.
 *   STRING         (WAVE, past SAW) a tone that never sits still: its first twelve harmonics slowly swell and fade, each by
 *                  itself. The main loop redraws the wave tables a little at a time, so it costs the interrupt nothing.
 *   GRIND          a second, softer distortion after it. SUB: the low end, clean, past everything. BRIGHT, ROOM.
 *   BROWNOUT       (SEL held) the voltage falls to FLOOR, over FALL; let go: it surges back.
 *
 * The three clipping stages run at four times the sample rate (176.4 kHz): what clipping adds above 22 kHz is filtered
 * away, not folded back as false notes. If the chip ever runs short of time, they go down to twice (load_step).
 *
 * Every number is an integer (no FPU): the sound is Q14 (16384 = 1.0) before and after the fuzz, Q15 inside it; pitches
 * are 1/256 semitone (Q8). The control rate is a block of 16 frames. */
#include "brownout_tables.h"

#define SUB 16u
#define Q15 32767
#define NCH 3u                                  /* chords at once */
#define NNOTE 4u                                /* notes in one */
#define NLV 7u                                  /* wave tables, an octave apart */
#define LIM_T 14000                             /* the limiter turns down what goes over this */
#define LIM_CEIL 16000                          /* and nothing goes over this */

#ifdef DINGHY_HOST
#define POOL
#else
#define POOL __attribute__((section(".pool")))
#endif

#define INL static inline __attribute__((always_inline))
static inline int32_t sinq(uint32_t ph)         /* 2^32 a cycle -> -32767..32767 */
{
    uint32_t i = ph >> 22, f = (ph >> 6) & 0xFFFFu;
    int32_t a = sine1k[i], b = sine1k[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 16);
}
INL int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
INL int32_t mul15(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 15); }
static uint32_t rnd_next(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return *s >> 16; }   /* 0..65535 */

static uint32_t pitch_inc(int32_t p)            /* a pitch (Q8 semitones) -> the phase step a 44.1 kHz frame */
{
    p = clampi(p, 0, 135 * 256);
    uint32_t oct = (uint32_t)p / 3072u, r = (uint32_t)p - oct * 3072u, i = r >> 2, f = r & 3u;
    uint32_t a = exp2_q30[i], ratio = a + (((exp2_q30[i + 1u] - a) * f) >> 2);
    return (uint32_t)(((uint64_t)INC_NOTE0 * ratio) >> 30) << oct;
}
static int32_t lpk_at(int32_t p)                /* a cutoff (Q8 pitch) -> a one-pole low-pass's coefficient (Q15) */
{
    p = clampi(p, 0, 136 * 256 - 1);
    uint32_t i = (uint32_t)p >> 6, f = (uint32_t)p & 63u;
    int32_t a = (int32_t)lp_k[i], b = (int32_t)lp_k[i + 1u];
    return (a + (((b - a) * (int32_t)f) >> 6)) >> 1;
}
/* the volts on a log scale: 256ths of a semitone above 0.5 V (3072 = twice the voltage) */
static int32_t volt_mv(int32_t p)
{
    p = clampi(p, 0, 12287);
    uint32_t oct = (uint32_t)p / 3072u, r = (uint32_t)p - oct * 3072u;
    return (int32_t)(((500ull << oct) * exp2_q30[r >> 2]) >> 30);
}
static int32_t volt_p(int32_t mv)               /* (the main loop) */
{
    int32_t lo = 0, hi = 12287;
    while (lo < hi) { int32_t m = (lo + hi) / 2; if (volt_mv(m) < mv) lo = m + 1; else hi = m; }
    return lo;
}

/* ============================================================================ the main loop's settings (published) */
enum { LT_BIAS, LT_AROUND, LT_BRIGHT, LT_PITCH, LFO_TARGETS };
static const char *const lfo_target_names[LFO_TARGETS] = {"BIAS", "AROUND", "BRIGHT", "PITCH"};
enum { LS_SINE, LS_TRIANGLE, LS_SQUARE, LS_RANDOM, LS_WALK, LFO_SHAPES };
static const char *const lfo_shape_names[LFO_SHAPES] = {"SINE", "TRIANGLE", "SQUARE", "RANDOM", "WALK"};

static volatile int32_t bias_p = 7000, floor_p = 2000;   /* BIAS and FLOOR (volt_p) */
static volatile uint32_t collapse_step = 100;   /* BROWNOUT's fall a block, of 2^30 */
static volatile int32_t fuzz_q12 = 4096;        /* FUZZ: 0.5 .. 2 */
static volatile int32_t around_q15 = 11000, bright_q15 = 19000;   /* 0 .. 1 */
static volatile int32_t oct_q12 = 4096, grind_q15 = 12451, drive_q12 = 6554, sag_q12 = 4096, sub_q15 = 26214, room_q15 = 7209;
static volatile int32_t detune_q8 = 0;          /* DETUNE: Q8 of a phase step's 1/65536ths (see chord_tune) */
static volatile int32_t atk_step = 1 << 24, dec_fall = 1 << 24, sus_q15 = Q15, rel_fall = 1 << 23;   /* Q30, Q24, Q15, Q24 */
static volatile uint32_t lfo_inc, lfo_on_now;
static volatile int32_t lfo_depth_q15, lfo_target, lfo_shape;
static volatile uint32_t hold_on, brown_on;
static volatile uint32_t tune_seq;              /* (the chord, the key, the scale or the detune changed) */

/* for the screen */
static volatile int32_t chord_pub[NCH] = {-1, -1, -1};   /* each chord's root (Q8 pitch, -1: silent) */
static volatile int32_t newest_pub = -1;
static volatile int32_t volt_pub = 2500;        /* the voltage as it is now, mV */
static volatile int32_t brown_pub;              /* BROWNOUT: how far down, Q15 */
static volatile int32_t out_lev_pub, lim_pub = Q15;
static volatile uint32_t lfo_ph_pub;
static volatile int32_t lfo_now_pub;
#define SCOPE_N 512u
static volatile int16_t scope[SCOPE_N];         /* the sound as it is now, every fourth frame */
static volatile uint32_t scope_w;

/* ======================================================================================= the notes (queue) */
enum { EV_OFF, EV_ON, EV_ALL_OFF };
typedef struct { uint8_t type, note; int16_t step; } nev_t;
#define NQ 64u
static nev_t nq[NQ];
static volatile uint32_t nq_w, nq_r;
static void ev_send(uint8_t type, uint8_t note, int32_t step)   /* (the main loop) */
{
    if (nq_w - nq_r >= NQ) return;
    nev_t e = {type, note, (int16_t)step};
    nq[nq_w % NQ] = e;
    nq_w++;
}

/* =============================================================================================== the waves
 * main_tab: what goes into the fuzz, sine .. saw by WAVE. up_tab: the octave's wave, a saw with a narrow pulse in it. An
 * octave a row: each row has half the harmonics of the one before. (Half scale: 16384 = 1.0; up_tab 16384 = 2.0) */
static int16_t main_tab[NLV][1025] POOL, up_tab[NLV][1025] POOL;
static void waves_make(int32_t saw_q15)         /* (the main loop, when WAVE is turned) */
{
    for (uint32_t l = 0; l < NLV; l++)
        for (uint32_t i = 0; i <= 1024u; i++) {
            main_tab[l][i] = (int16_t)(((sine1k[i] >> 1) * (32768 - saw_q15) + saw_lv[l * 1025u + i] * saw_q15) >> 15);
            up_tab[l][i] = (int16_t)((saw_lv[l * 1025u + i] * 1331 - saw_lv[l * 1025u + ((i + 184u) & 1023u)] * 768) >> 11);
        }
}
/* STRING: one row of the tables redrawn (the main loop, a row every few ms): the saw, and twelve harmonics on it that
 * each wander between louder and softer. Every row wanders by itself, so notes an octave apart move apart */
#define SH 12u
static int32_t sh_at[NLV][SH], sh_v[NLV][SH];
static uint32_t sh_rnd = 0x7F4A7C15u;
static void string_row(uint32_t l)
{
    static int16_t t[1024];
    int32_t a[SH];
    uint32_t hn = 256u >> l;
    for (uint32_t h = 0; h < SH; h++) {
        int32_t v = clampi(sh_v[l][h] + (((int32_t)rnd_next(&sh_rnd) - 32768) >> 8), -260, 260), w = sh_at[l][h] + v;
        if (w > 32767) { w = 65534 - w; v = -v; }
        if (w < -32767) { w = -65534 - w; v = -v; }
        sh_v[l][h] = v;
        sh_at[l][h] = w;
        /* (the first one moves least: it carries the note) */
        a[h] = h >= hn ? 0 : (w >> 3) * (h ? 7300 : 2000) / (int32_t)(h + 1u) >> 12;   /* Q14 */
    }
    for (uint32_t i = 0; i < 1024u; i++) {
        int32_t v = saw_lv[l * 1025u + i] * 14;
        for (uint32_t h = 0; h < SH; h++) v += (a[h] * sine1k[(i * (h + 1u)) & 1023u]) >> 11;
        t[i] = (int16_t)clampi(v >> 4, -32767, 32767);
    }
    for (uint32_t i = 0; i <= 1024u; i++) {
        main_tab[l][i] = t[i & 1023u];
        up_tab[l][i] = (int16_t)clampi((t[i & 1023u] * 1331 - t[(i + 184u) & 1023u] * 768) >> 11, -32767, 32767);
    }
}
static uint32_t lv_of(uint32_t inc)             /* a phase step -> the row that fits under 20 kHz or so */
{
    uint32_t l = 0;
    while (l < NLV - 1u && inc > (7600000u << l)) l++;   /* (256 harmonics up to 78 Hz) */
    return l;
}

/* ============================================================================================== the chords */
typedef struct {
    uint32_t ph[NNOTE][2], inc[NNOTE][2];
    const int16_t *mt[NNOTE], *ut[NNOTE];       /* each note's rows */
    int32_t envq;                               /* the envelope, Q30 (a 20 s decay needs the fine steps) */
    int32_t env, amp, root;                     /* Q15, Q15, Q8 */
    int32_t norm;                               /* (few solid notes: each louder) Q15 */
    int16_t step;
    uint32_t age, seq;
    uint8_t n, solid;                           /* how many notes; how many of them go into the fuzz */
    uint8_t gate, held, note, stage;
} chord_t;
static chord_t ch[NCH];
static uint32_t age_ctr;
static int32_t newest = -1;
static int32_t vshare = Q15;
static uint32_t nch_now = NCH;

/* (dinghy.c) the notes of the chord on a step, lowest first, the ones for the fuzz before the others */
static uint32_t chord_notes(int32_t step, int32_t pitch[NNOTE], uint8_t *solid);

static void chord_tune(chord_t *c, int32_t bend)   /* its notes' phase steps and rows */
{
    int32_t p[NNOTE];
    c->n = (uint8_t)chord_notes(c->step, p, &c->solid);
    c->root = p[0];
    static const uint16_t norm[NNOTE + 1u] = {32767, 32767, 32767, 26000, 21500};   /* (halves of what one .. four need) */
    c->norm = c->solid == 1u ? 65534 : c->solid == 2u ? 42000 : norm[c->solid <= NNOTE ? c->solid : NNOTE];
    for (uint32_t i = 0; i < c->n; i++) {
        uint32_t inc = pitch_inc(p[i] + bend);
        uint32_t d = (uint32_t)(((uint64_t)inc * (uint32_t)detune_q8 * (100u + 13u * i)) >> 24);
        c->inc[i][0] = inc - d;
        c->inc[i][1] = inc + d;
        c->mt[i] = main_tab[lv_of(inc)];
        c->ut[i] = up_tab[lv_of(inc * 2u)];
    }
}

static void key_on(uint8_t note, int32_t step)
{
    uint32_t pick = nch_now, oldest = ~0u;
    for (uint32_t i = 0; i < nch_now; i++) if ((ch[i].gate || ch[i].env) && ch[i].note == note) { pick = i; break; }
    if (pick == nch_now)
        for (uint32_t i = 0; i < nch_now; i++) if (!ch[i].gate && !ch[i].held && !ch[i].env) { pick = i; break; }
    if (pick == nch_now)                        /* none free: the oldest let go, else the oldest */
        for (uint32_t pass = 0; pass < 2u && pick == nch_now; pass++)
            for (uint32_t i = 0; i < nch_now; i++)
                if ((pass || (!ch[i].gate && !ch[i].held)) && ch[i].age < oldest) { oldest = ch[i].age; pick = i; }
    chord_t *c = &ch[pick];
    if (!c->env)                                /* (from silence: the oscillators apart, as in the sound tests) */
        for (uint32_t i = 0; i < NNOTE; i++) { c->ph[i][0] = i * 1589137899u; c->ph[i][1] = i * 1589137899u + 987842478u; }
    c->note = note;
    c->step = (int16_t)step;
    c->stage = 0;
    c->gate = 1;
    c->held = 0;
    c->age = ++age_ctr;
    c->seq = ~tune_seq;                         /* (tuned at the next block) */
    newest = (int32_t)pick;
}
static void key_off(uint8_t note)
{
    for (uint32_t i = 0; i < NCH; i++)
        if (ch[i].gate && ch[i].note == note) { if (hold_on) ch[i].held = 1; ch[i].gate = 0; }
}
static void keys_all_off(void) { for (uint32_t i = 0; i < NCH; i++) { ch[i].gate = 0; ch[i].held = 0; } }

/* ============================================================================================== the LFO */
static uint32_t lfo_ph, lfo_rnd = 0x1234567u;
static int32_t lfo_keep, lfo_prev_half, lfo_walk, lfo_walkv;
static int32_t lfo_value(uint32_t ph)           /* -32767 .. 32767 */
{
    switch (lfo_shape) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM:
        if ((int32_t)(ph >> 31) != lfo_prev_half) { lfo_prev_half = (int32_t)(ph >> 31); lfo_keep = (int32_t)rnd_next(&lfo_rnd) - 32768; }
        return lfo_keep;
    case LS_WALK: return lfo_walk;
    default: return sinq(ph);
    }
}
static void lfo_walk_block(uint32_t n)          /* WALK: a drift, its speed set by RATE (mirrors at +-1) */
{
    int32_t sp = (int32_t)((lfo_inc >> 8) * n >> 10);
    if (sp < 1) sp = 1;
    int32_t v = clampi(lfo_walkv + mul15((int32_t)rnd_next(&lfo_rnd) - 32768, sp >> 1), -sp, sp), w = lfo_walk + v;
    if (w > 32767) { w = 65534 - w; v = -v; }
    if (w < -32767) { w = -65534 - w; v = -v; }
    lfo_walkv = v;
    lfo_walk = clampi(w, -32767, 32767);
}

/* ================================================================================================ the block */
#ifndef OS_START
#define OS_START 4u
#endif
static uint32_t os_now = OS_START;              /* the clipping stages' oversampling: 4, or 2 when time runs short */
static struct {
    int32_t h1, h2, l2, lg;                     /* inside the fuzz */
    int32_t up[16]; uint32_t upw;               /* the way up (every value twice, 8 apart: always 8 in a row) */
    int32_t dn[128]; uint32_t dnw;              /* the way down (the same, 64 apart) */
} fz;
static int32_t in_lp, sub1, sub2, h3, sh_lp, ge, t1, t2, u_hp, u_lp, u_h90;
static int32_t sag_st, drift, brown_q30;
static uint32_t drift_rnd = 0x9E3779B9u, hiss_rnd = 0x2545F491u;
static uint32_t prev_hold;
static int16_t rm_buf[4][4096] POOL;
static const uint16_t rm_len[4] = {1103, 1409, 1747, 2111};
static uint32_t rm_w;
static int32_t rm_lp[4], rm_hp;
static int32_t out_dc[2], lim_env;

static void load_step(uint32_t os, uint32_t chords)   /* (the interrupt itself, between two blocks) */
{
    if (os != os_now) { os_now = os; fz.h1 = fz.h2 = 0; for (uint32_t i = 0; i < 128u; i++) fz.dn[i] = 0; }
    nch_now = chords;
    for (uint32_t i = chords; i < NCH; i++) { ch[i].gate = ch[i].held = 0; ch[i].env = ch[i].envq = ch[i].amp = 0; chord_pub[i] = -1; }
}

static inline int32_t volt_tab(const int16_t *t, int32_t mv)   /* one of the tables given at ga_x */
{
    uint32_t i = 0;
    while (i < 6u && mv >= ga_x[i + 1u]) i++;
    mv = clampi(mv, ga_x[0], ga_x[7]);
    return t[i] + (t[i + 1u] - t[i]) * (mv - ga_x[i]) / (ga_x[i + 1u] - ga_x[i]);
}
INL int32_t tab1k(const int16_t *t, int32_t x)   /* x 0 .. 65535 over a table of 1024 */
{
    int32_t i = x >> 6, a = t[i];
    return a + (((t[i + 1] - a) * (x & 63)) >> 6);
}
INL int32_t wt(const int16_t *t, uint32_t ph)
{
    const int16_t *p = t + (ph >> 22);
    int32_t a = p[0];
    return a + (((p[1] - a) * (int32_t)((ph >> 7) & 32767u)) >> 15);
}

static void brownout_block(int32_t *out, uint32_t frames)
{
    while (nq_r != nq_w) {                      /* ---- the events from the main loop */
        nev_t e = nq[nq_r % NQ];
        nq_r++;
        if (e.type == EV_ON) key_on(e.note, e.step); else if (e.type == EV_OFF) key_off(e.note); else keys_all_off();
    }
    if (prev_hold && !hold_on) for (uint32_t i = 0; i < NCH; i++) ch[i].held = 0;   /* HOLD let go: the kept chords end */
    prev_hold = hold_on;

    const uint32_t os = os_now, hs = os == 4u ? 9u : 8u, pstep = os == 4u ? 1u : 2u;
    const int32_t kl2 = os == 4u ? 6778 : 12154, klg = kl2;   /* (6.5 kHz at 176.4 / 88.2 kHz) */

    for (uint32_t b = 0; b < frames; b += SUB) {
        uint32_t n = frames - b < SUB ? frames - b : SUB;

        /* ---- the LFO */
        lfo_ph += lfo_inc * n;
        lfo_ph_pub = lfo_ph;
        lfo_walk_block(n);
        int32_t lv = lfo_value(lfo_ph), lfo = lfo_on_now ? mul15(lv, lfo_depth_q15) : 0;
        lfo_now_pub = lv;
        uint32_t tgt = (uint32_t)lfo_target;

        /* ---- the voltage: BIAS (and the LFO on it), BROWNOUT, the drift, the sag */
        if (brown_on) { brown_q30 += (int32_t)collapse_step; if (brown_q30 > 1 << 30) brown_q30 = 1 << 30; }
        else { brown_q30 -= 1112000; if (brown_q30 < 0) brown_q30 = 0; }   /* (0.35 s from the floor back up) */
        int32_t bq = brown_q30 >> 15;
        brown_pub = bq;
        int32_t vp = bias_p + (tgt == LT_BIAS ? (lfo * 4608) >> 15 : 0), fl = floor_p;
        if (fl > vp - 1200) fl = vp - 1200;     /* (a BIAS already near the floor: it still falls) */
        vp += mul15(fl - vp, bq);
        int32_t mv0 = volt_mv(clampi(vp, 600, 12287));
        drift += (((int32_t)rnd_next(&drift_rnd) - 32768) * 64 - drift) >> 9;
        int32_t mv = mv0 + (int32_t)(((int64_t)mv0 * drift) >> 21);
        int32_t sk = mv0 < 1600 ? 360 * mv0 / 1600 : mv0 < 2500 ? 360 - (mv0 - 1600) * 80 / 900 : 280;   /* (mV) */
        mv -= (int32_t)(((int64_t)(sag_st >> 8) * sk * sag_q12) >> 27);
        mv = clampi(mv, 500, 8000);
        volt_pub += (mv - volt_pub) >> 3;
        int32_t th = volt_tab(th_q15, mv), gn = volt_tab(gn_q6, mv), g1 = volt_tab(g1_q10, mv);
        /* FUZZ: the drive into the first transistor; turned down, the threshold comes down a little with it (or a low
         * BIAS would only be silent) */
        int32_t fzq = fuzz_q12;
        g1 = (g1 * fzq) >> 12;
        if (th > 0 && fzq < 4096) th = (int32_t)(((int64_t)th * (1300 + fzq * 2796 / 4096)) >> 12);
        int32_t rest = 16384 - (th > 0 ? clampi(th * 3, 0, 16384) : 0);   /* (where the second one rests) */

        /* ---- AROUND, BRIGHT */
        int32_t ar = clampi(around_q15 + (tgt == LT_AROUND ? lfo : 0), 0, Q15);
        int32_t br = clampi(bright_q15 + (tgt == LT_BRIGHT ? lfo : 0), 0, Q15);
        uint32_t aph = (uint32_t)ar * 23921u;   /* (AROUND 100 is 0.73 of the way round: the most you wanted) */
        int32_t into = sinq(aph + 0x40000000u), past = sinq(aph);
        int32_t cl = ar * 73 / 100;
        int32_t ig = 21627 + (cl > 16384 ? (cl - 16384) * 36 / 100 : 0);   /* (at low volts the drive is held back) */
        ig = Q15 - mul15(Q15 - ig, clampi((4500 - mv0) * 32767 / 3400, 0, Q15));
        int32_t gA = (ig * 3482) >> 15, gB = (int32_t)(((int64_t)mul15(ig, into) * 3072 * oct_q12) >> 27);   /* Q12 */
        int32_t gP = (past * 2048) >> 15;       /* (what goes past: 0.5, Q12) */
        int32_t brv = 5046 + br * 576 / 1000;   /* (0.154 .. 0.73) */
        int32_t shelf = (int32_t)(((int64_t)brv * brv * 2) >> 18);   /* Q12: 2 x its square */
        int32_t k1 = lpk_at(24374 + ((brv * 9216) >> 15)), k2 = lpk_at(26855 + ((brv * 7308) >> 15));
        int32_t lvl = 19000 - ((br * 4000) >> 15);   /* (bright is louder: evened out) */

        /* ---- the chords: envelopes, tuning */
        static uint32_t bend_was;
        int32_t bend = tgt == LT_PITCH ? (lfo * 512) >> 15 : 0;
        {
            static const int32_t share[NCH + 1u] = {Q15, Q15, 23170, 18919};
            uint32_t on = 0;
            for (uint32_t i = 0; i < NCH; i++) on += ch[i].gate || ch[i].held || ch[i].env > 0;
            vshare += (share[on] - vshare) >> 6;
        }
        int32_t am[NCH], amd[NCH], au[NCH], aud[NCH], top = 0;
        for (uint32_t i = 0; i < NCH; i++) {
            chord_t *c = &ch[i];
            if (c->gate || c->held) {
                if (!c->stage) { c->envq += atk_step; if (c->envq >= 1 << 30) { c->envq = 1 << 30; c->stage = 1; } }
                else { int32_t sq = sus_q15 << 15; c->envq = sq + (int32_t)(((int64_t)(c->envq - sq) * dec_fall) >> 24); }
            } else { c->envq = (int32_t)(((int64_t)c->envq * rel_fall) >> 24); if (c->envq < 1 << 19) c->envq = 0; }
            c->env = c->envq >> 15;
            if (c->env && (c->seq != tune_seq || (uint32_t)bend != bend_was)) { chord_tune(c, bend); c->seq = tune_seq; }
            int32_t a = mul15(c->env, vshare), was = c->amp;
            c->amp = a;
            /* (0.165 a solid note with three of them; 0.095 x 2 a note of the octave; ramped over the block) */
            int32_t m1 = (int32_t)(((int64_t)a * 6815 * c->norm) >> 30), m0 = (int32_t)(((int64_t)was * 6815 * c->norm) >> 30);
            am[i] = m0; amd[i] = (m1 - m0) / (int32_t)SUB;
            int32_t u1 = (a * 6226) >> 15, u0 = (was * 6226) >> 15;
            au[i] = u0; aud[i] = (u1 - u0) / (int32_t)SUB;
            if (a > top) top = a;
            chord_pub[i] = c->env > 200 ? c->root : -1;
        }
        bend_was = (uint32_t)bend;
        newest_pub = newest;
        int32_t hiss = (top * 20) >> 15;        /* (a trace of hiss, only while something sounds) */

        /* ---- the oscillators, a note at a time over the whole block (everything stays in registers) */
        int32_t xb[SUB] = {0}, upb[SUB] = {0};
        for (uint32_t i = 0; i < NCH; i++) {
            chord_t *c = &ch[i];
            if (!c->env && !am[i]) continue;
            int32_t m[SUB] = {0}, u[SUB] = {0};
            for (uint32_t k = 0; k < c->n; k++) {
                uint32_t pa = c->ph[k][0], pb = c->ph[k][1], ia = c->inc[k][0], ib = c->inc[k][1];
                const int16_t *mt = c->mt[k], *ut = c->ut[k];
                if (k < c->solid)
                    for (uint32_t s = 0; s < n; s++) {
                        pa += ia; pb += ib;
                        m[s] += wt(mt, pa) + wt(mt, pb);
                        u[s] += wt(ut, pa << 1) + wt(ut, pb << 1);
                    }
                else
                    for (uint32_t s = 0; s < n; s++) { pa += ia; pb += ib; u[s] += wt(ut, pa << 1) + wt(ut, pb << 1); }
                c->ph[k][0] = pa; c->ph[k][1] = pb;
            }
            int32_t a0 = am[i], a1 = amd[i], u0 = au[i], u1 = aud[i];
            for (uint32_t s = 0; s < n; s++) {
                xb[s] += ((m[s] >> 2) * a0) >> 13;
                upb[s] += ((u[s] >> 2) * u0) >> 13;
                a0 += a1; u0 += u1;
            }
        }

        int32_t sagsum = 0, h1 = fz.h1, h2 = fz.h2, l2 = fz.l2, lgr = fz.lg;
        const int32_t octv = oct_q12, grnd = grind_q15, drv = drive_q12 >> 2, subv = sub_q15, roomv = room_q15;
        for (uint32_t s = 0; s < n; s++) {
            int32_t x = xb[s], up = upb[s];
            sub1 += ((x * 256 - sub1) >> 8) * 4;  /* (110 Hz, twice) */
            sub2 += ((sub1 - sub2) >> 8) * 4;
            int32_t in = ((x * gA) >> 12) + ((up * gB) >> 12) + ((((int32_t)rnd_next(&hiss_rnd) - 32768) * hiss) >> 15);
            in_lp += ((in - in_lp) * 17800) >> 15;   /* (5.5 kHz) */

            /* ---- up to the high rate, through the two transistors and the GRIND, and down again */
            fz.upw = (fz.upw - 1u) & 7u;
            fz.up[fz.upw] = fz.up[fz.upw + 8u] = clampi((in_lp * g1) >> 10, -240000, 240000);
            const int32_t *uh = &fz.up[fz.upw];
            int32_t z = 0;
            for (uint32_t p = 0; p < 4u; p += pstep) {
                const int16_t *f = &up_fir[p * 8u];
                int32_t v = uh[0] * f[0] + uh[1] * f[1] + uh[2] * f[2] + uh[3] * f[3] +
                            uh[4] * f[4] + uh[5] * f[5] + uh[6] * f[6] + uh[7] * f[7];
                v = clampi((v >> 12) + 32768, 0, 65535);
                int32_t y = tab1k(tr1_tab, v);
                y -= h1 >> hs; h1 += y;                        /* (the capacitor between them: 55 Hz) */
                v = clampi((((y - th) * gn) >> 6) + rest + 16384, 0, 65535);
                int32_t c2 = tab1k(tr2_tab, v);
                sagsum += c2;
                l2 += ((c2 - l2) * kl2) >> 15;
                z = l2 - (h2 >> hs); h2 += z;
                int32_t w = ((z * 243) >> 7) + 3932;                 /* (1.9 z + 0.12) */
                lgr += ((w - lgr) * klg) >> 15;
                v = clampi(((lgr >> 2) * (drv) >> 10) + 32768, 0, 65535);   /* (Q13: -4 .. 4) */
                w = tab1k(tanh_tab, v) - 6216;
                fz.dnw = (fz.dnw + 1u) & 63u;
                fz.dn[fz.dnw] = fz.dn[fz.dnw + 64u] = (z * (32767 - grnd) >> 15) + (w * grnd >> 15);
            }
            int32_t w = 0;
            {
                const int16_t *f = os == 4u ? dn4 : dn2;
                uint32_t half = os == 4u ? 20u : 10u;
                const int32_t *hi = &fz.dn[fz.dnw + 64u], *lo = hi - (2u * half - 1u);
                for (uint32_t k = 0; k < half; k += 2u) {
                    w += (hi[0] + lo[0]) * f[0] + (hi[-1] + lo[1]) * f[1];
                    hi -= 2; lo += 2; f += 2;
                }
                w >>= 15;                                            /* (Q15 in, Q14 filter, Q14 out) */
            }

            /* ---- BRIGHT, and the octave that went round the fuzz: it opens and closes with it */
            h3 += w * 256 - (h3 >> 7);                               /* (60 Hz) */
            w -= h3 >> 15;
            sh_lp += ((w - sh_lp) * 7415) >> 15;                     /* (1.8 kHz) */
            w += ((w - sh_lp) * shelf) >> 12;
            int32_t az = z < 0 ? -z : z;
            ge += ((az * 256 - ge) >> 8) * 84 >> 7;                  /* (18 Hz) */
            int32_t gate = clampi((ge >> 8) * 9 / 2, 0, Q15);
            int32_t uo = (up * octv) >> 12;
            u_hp += ((uo - u_hp) * 6303) >> 15;                      /* (1.5 kHz) */
            int32_t ub = uo + ((uo - u_hp) * 51 >> 5);
            u_lp += ((ub - u_lp) * 26842) >> 15;
            u_h90 += ((u_lp * 256 - u_h90) >> 8) * 3;
            ub = tab1k(tanh_tab, clampi((((u_lp - (u_h90 >> 8)) * 51) >> 6) + 1229 + 32768, 0, 65535)) - 4878;   /* (x 1.6, + 0.15) */
            w = ((w * 3604) >> 12) + ((((ub >> 1) * gP) >> 12) * gate >> 15);
            t1 += ((w - t1) * k1) >> 15;
            t2 += ((t1 - t2) * k2) >> 15;
            int32_t d = t2 + ((sub2 >> 8) * subv >> 15);

            /* ---- ROOM: four short delays into each other, dark */
            rm_hp += ((d * 256 - rm_hp) >> 8) * 5;
            int32_t rin = (d - (rm_hp >> 8)) >> 1, o[4], sum = 0;
            for (uint32_t k = 0; k < 4u; k++) { o[k] = rm_buf[k][(rm_w - rm_len[k]) & 4095u]; sum += o[k]; }
            sum >>= 1;
            for (uint32_t k = 0; k < 4u; k++) {
                rm_lp[k] += ((((o[k] - sum) * 26214) >> 15) - rm_lp[k]) * 9830 >> 15;
                rm_buf[k][rm_w & 4095u] = (int16_t)clampi(rin + rm_lp[k], -32767, 32767);
            }
            rm_w++;
            d = clampi(d, -100000, 100000);
            int32_t v2[2] = {d + ((o[0] - o[2]) * roomv >> 15), d + ((o[1] - o[3]) * roomv >> 15)}, pk = 0;

            /* ---- the DC blocker and the limiter: under LIM_T it touches nothing */
            for (uint32_t k = 0; k < 2u; k++) {
                int32_t v = (v2[k] * lvl) >> 15;
                out_dc[k] += v - (out_dc[k] >> 10);
                v -= out_dc[k] >> 10;
                v2[k] = v;
                if (v < 0) v = -v;
                if (v > pk) pk = v;
            }
            if (pk > lim_env) lim_env += (pk - lim_env) >> 3; else lim_env -= lim_env >> 13;
            int32_t lg = lim_env > LIM_T ? (int32_t)((uint32_t)LIM_T * 32768u / (uint32_t)lim_env) : Q15;
            for (uint32_t k = 0; k < 2u; k++) out[2u * (b + s) + k] += clampi((v2[k] * lg) >> 15, -LIM_CEIL, LIM_CEIL);
            static uint32_t sc;
            if (!(++sc & 3u)) { scope[scope_w % SCOPE_N] = (int16_t)clampi(v2[0], -LIM_CEIL, LIM_CEIL); scope_w++; }
        }
        fz.h1 = h1; fz.h2 = h2; fz.l2 = l2; fz.lg = lgr;
        /* ---- how much the fuzz drew: the voltage sags (2.2 Hz) */
        int32_t draw = (sagsum / (int32_t)(n * os)) * 2;
        sag_st += ((draw * 256 - sag_st) >> 8) * 164 >> 7;
        static uint32_t win;
        win += n;
        if (win >= 2048u) {
            win = 0;
            out_lev_pub = lim_env;
            lim_pub = lim_env > LIM_T ? (int32_t)((uint32_t)LIM_T * 32768u / (uint32_t)lim_env) : Q15;
        }
    }
}
