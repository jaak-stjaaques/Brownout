/* SPDX-License-Identifier: GPL-3.0-only */
/* WAVE: every place on the knob, the table that goes into the fuzz. Each shape is what it says, nothing above what its
 * row may hold, no sudden change from one click to the next; the readout; 0.0.2's WAVE moved to the new one. */
#include <math.h>
#define main fw_main
#include "../firmware/src/dinghy.c"
#undef main

static double harm(const int16_t *t, uint32_t h)   /* the h-th harmonic's amplitude (1.0 = 16384) */
{
    double re = 0, im = 0;
    for (uint32_t i = 0; i < 1024u; i++) { re += t[i] * cos(2 * M_PI * h * i / 1024); im += t[i] * sin(2 * M_PI * h * i / 1024); }
    return sqrt(re * re + im * im) * 2 / 1024 / 16384;
}
static double db(double x) { return 20 * log10(x + 1e-9); }
static uint32_t bad;
static void check(int ok, const char *what, double a, double b)
{
    printf("  %s %s (%.1f, %.1f)\n", ok ? "ok  " : "FAIL", what, a, b);
    if (!ok) bad++;
}

int main(void)
{
    double h[101][9];
    for (uint32_t p = 0; p <= 100u; p++) {
        waves_make((int32_t)p * 256);
        for (uint32_t k = 1; k <= 8u; k++) h[p][k] = harm(main_tab[0], k);
        if (main_tab[0][1024] != main_tab[0][0]) { printf("  FAIL  %u: the guard sample\n", p); bad++; }
        /* (row 3 holds 32 harmonics: nothing above them) */
        double top = 0, all = 0;
        for (uint32_t k = 1; k < 200u; k++) { double a = harm(main_tab[3], k); all += a * a; if (k > 32u) top += a * a; }
        if (10 * log10(top / all + 1e-12) > -60) { printf("  FAIL  %u: %.0f dB above what row 3 may hold\n", p, 10 * log10(top / all)); bad++; }
    }
    check(db(h[0][2] / h[0][1]) < -60 && db(h[0][3] / h[0][1]) < -60, "SINE: no harmonics (2nd, 3rd dB)", db(h[0][2] / h[0][1]), db(h[0][3] / h[0][1]));
    check(fabs(db(h[25][3] / h[25][1]) + 19.1) < 1.5 && db(h[25][2] / h[25][1]) < -50, "TRIANGLE: odd harmonics, the 3rd 1/9 (3rd, 2nd dB)", db(h[25][3] / h[25][1]), db(h[25][2] / h[25][1]));
    check(fabs(db(h[50][2] / h[50][1]) + 6.0) < 1.0 && fabs(db(h[50][3] / h[50][1]) + 9.5) < 1.0, "SAW: 1/n (2nd, 3rd dB)", db(h[50][2] / h[50][1]), db(h[50][3] / h[50][1]));
    check(db(h[75][2] / h[75][1]) < -50 && fabs(db(h[75][3] / h[75][1]) + 9.5) < 1.0, "SQUARE: odd harmonics, 1/n (2nd, 3rd dB)", db(h[75][2] / h[75][1]), db(h[75][3] / h[75][1]));
    check(fabs(db(h[100][2] / h[100][1]) - db(sin(2 * M_PI * 0.1) / 2 / sin(M_PI * 0.1))) < 1.0, "PULSE: 10 % wide (2nd dB, expected)", db(h[100][2] / h[100][1]), db(sin(2 * M_PI * 0.1) / 2 / sin(M_PI * 0.1)));
    /* one click to the next: no sudden step, each click's change in the first eight harmonics no bigger than its
     * neighbours' (2.5 x, and a little); across SINE|TRIANGLE, TRIANGLE|SAW, SAW|SQUARE, SQUARE|PULSE above all */
    double d[102] = {0}, worst = 0;
    uint32_t at = 0;
    for (uint32_t p = 1; p <= 100u; p++)
        for (uint32_t k = 1; k <= 8u; k++) if (fabs(h[p][k] - h[p - 1u][k]) > d[p]) d[p] = fabs(h[p][k] - h[p - 1u][k]);
    for (uint32_t p = 2; p <= 99u; p++) {
        double r = d[p] / ((d[p - 1u] > d[p + 1u] ? d[p - 1u] : d[p + 1u]) + 0.005);
        if (r > worst) { worst = r; at = p; }
    }
    check(worst < 2.5, "smooth: the biggest jump against the clicks round it (x, at)", worst, at);
    /* the readout */
    static const struct { uint8_t v; const char *s; } rd[] = {
        {0, "SINE"}, {10, "SIN>TRI 40%"}, {25, "TRIANGLE"}, {40, "TRI>SAW 60%"}, {50, "SAW"}, {62, "SAW>SQR 48%"}, {75, "SQUARE"},
        {80, "PULSE 42%"}, {100, "PULSE 10%"}, {WAVE_STRING, "STRING"}};
    uint32_t rbad = 0;
    for (uint32_t i = 0; i < sizeof rd / sizeof rd[0]; i++) {
        char b[24] = {0};
        pat.v[PR_WAVE] = rd[i].v;
        fmt_param(b, PR_WAVE);
        if (strcmp(b, rd[i].s)) { printf("  readout at %u: \"%s\", not \"%s\"\n", rd[i].v, b, rd[i].s); rbad++; }
    }
    check(!rbad, "the readout: SINE, SIN>TRI 40%, .. PULSE 10%, STRING (wrong, of)", rbad, sizeof rd / sizeof rd[0]);
    /* 0.0.2's WAVE: going up, SAW to SAW, its starting sound's 55 to the new starting sound */
    uint32_t up = 1;
    for (uint32_t v = 1; v <= 100u; v++) up &= wave_was[v] >= wave_was[v - 1u];
    check(up && wave_was[0] == 0 && wave_was[100] == 50 && wave_was[55] == defaults[PR_WAVE], "0.0.2's WAVE moved: 55 (the starting sound) to", 55, wave_was[55]);
    printf("%u wrong\n", bad);
    return bad != 0;
}
