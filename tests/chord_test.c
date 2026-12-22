/* SPDX-License-Identifier: GPL-3.0-only */
/* Every chord on every step of every scale and key: its notes in the scale, going up, the first one the key's own. */
#define main fw_main
#include "../firmware/src/dinghy.c"
#undef main
int main(void)
{
    uint32_t bad = 0, n = 0;
    for (uint32_t sc = 0; sc < SCALE_COUNT; sc++)
        for (uint32_t key = 0; key < 12u; key++) {
            set.scale = (uint8_t)sc; set.key = (uint8_t)key; set.pure = 0; set.concert = 0;
            scale_apply();
            for (uint32_t c = 0; c < CHORDS; c++) {
                chord_now = c;
                for (int32_t note = 17; note < 79; note++) {
                    int32_t p[NNOTE], step = note_step(note);
                    uint8_t solid;
                    uint32_t k = chord_notes(step, 0xFFu, p, &solid);
                    n++;
                    if (solid > k || !solid || k > NNOTE || p[0] != scale_step_pitch(step)) bad++;
                    for (uint32_t i = 0; i < k; i++) {
                        if (i && p[i] <= p[i - 1u]) { if (bad++ < 5u) printf("  %s, %s, note %d: not going up\n", scales[sc].name, chords[c].name, note); }
                        int32_t pc = (p[i] - scales[sc].cents[(((p[i] + 128) >> 8) - SCALE_BASE - (int32_t)key + 1200) % 12] * 256 / 100 + 128) >> 8;
                        if (!scale_contains((uint8_t)(pc % 12))) { if (bad++ < 5u) printf("  %s, %s, note %d: out of the scale\n", scales[sc].name, chords[c].name, note); }
                    }
                }
            }
        }
    printf("%u chords, %u wrong\n", n, bad);
    return bad != 0;
}
