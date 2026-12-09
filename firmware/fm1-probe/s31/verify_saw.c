/* SPDX-License-Identifier: MIT */
/* Compare the S31 SAW specialization with the pinned upstream ANALOG renderer on a host. */
#include <stdbool.h>
#define main upstream_host_main
#include "fe_host.c"
#undef main
#define FELUCCA_OPT 3391
#define FELUCCA_RV 380
#include "analog_saw.inc"
#include "opt_saw.inc"

int main(void)
{
    static const unsigned pitches[] = {0, 24, 60, 108, 127};
    static const int noise[] = {0, 1, 4, 127};
    static const int drive[] = {0, 10, 127};
    unsigned blocks = 0;
    for (unsigned p = 0; p < NELEM(pitches); ++p)
        for (unsigned j = 0; j < NELEM(noise); ++j)
            for (unsigned d = 0; d < NELEM(drive); ++d) {
                track_t *t = &trk[0];
                memset(t, 0, sizeof *t);
                t->p[P_E1] = p % 2 ? 0 : 127;
                t->p[P_E2] = 64;
                t->p[P_E3] = noise[j];
                t->p[P_E4] = 85;
                t->p[P_E5] = 126;
                t->p[P_E6] = drive[d];
                voice_on(t, &ENG_ANALOG, &t->v[0], pitches[p], 0);
                voice_t ref = t->v[0], opt = ref;
                for (unsigned b = 0; b < 90; ++b) {
                    int32_t a[CTL] = {0}, z[CTL] = {0};
                    vmod_t m = {0};
                    m.pitch16 = ref.pitch16;
                    m.inc = pitch_inc(m.pitch16);
                    m.cutoff = (int32_t)(b % 31) * 256 - 2048;
                    m.amp0 = b % 2 ? 30001 : 1231;
                    m.amp1 = b % 2 ? 72 : 31003;
                    const unsigned n = b % 3 ? CTL : CTL / 2;
                    analog_osc(t, &ref, a, n, &m, 0);
                    if (noise[j]) render_noisy_saw_rv(t, &opt, z, n, &m);
                    else render_saw_lp_opt(t, &opt, z, n, &m);
                    if (memcmp(a, z, sizeof a) || memcmp(ref.ph, opt.ph, sizeof ref.ph) ||
                        memcmp(ref.s, opt.s, sizeof ref.s)) {
                        fprintf(stderr, "mismatch pitch=%u noise=%d drive=%d block=%u\n", pitches[p], noise[j], drive[d], b);
                        return 1;
                    }
                    ++blocks;
                }
            }
    printf("%u matching blocks, PCM and oscillator/filter/noise states\n", blocks);
    return 0;
}
