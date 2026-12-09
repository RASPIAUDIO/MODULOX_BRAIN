/* SPDX-License-Identifier: MIT */
/* SAW/LP kernel in a single pass, derived from Felucca-Engines (Leo Kuroshita).
 * The separate passes of render_saw_lp_opt suit the few registers of the Xtensa window. RISC-V has
 * enough registers to keep the oscillators, the filter and the gain ramp live together, so each
 * sample goes from phase to output without a round trip through a block on the stack.
 * The integer steps, their order per sample and every rounding are those of render_saw_lp. */
/* softclip and soft_knee with the sign folded in by masks: on this core a branch on the sign of the
 * signal is mispredicted about every other sample. Same table, same rounding. */
#if FELUCCA_RV & 64
static const struct { int32_t base, slope; } rv_curve[512]
    __attribute((section(".dram1.s31_curve"))) = {
#include "s31_tanh_segments.inc"
};
#endif

static inline int32_t rv_softclip(int32_t x)
{
#if FELUCCA_RV & 64
    const uint32_t biased = (uint32_t)x + 65536u;
    if (__builtin_expect(biased >= 131072u, 0))
        return x < 0 ? -TANH_Q15[256] : TANH_Q15[256];
    const unsigned i = biased >> 8;
    return (rv_curve[i].base + rv_curve[i].slope * (x & 255)) >> 8;
#else
    const int32_t sign = x >> 31, a = (x ^ sign) - sign, i = a >> 8;
    int32_t y;
    if (__builtin_expect(i >= 256, 0))
        y = TANH_Q15[256];
    else
        y = TANH_Q15[i] + (((TANH_Q15[i + 1] - TANH_Q15[i]) * (a & 255)) >> 8);
    return (y ^ sign) - sign;
#endif
}

static inline int32_t rv_soft_knee(int32_t y, int32_t k)
{
    const int32_t sign = y >> 31;
    int32_t a = (y ^ sign) - sign;
#if FELUCCA_RV & 8
    if (__builtin_expect(a <= k, 0)) return y;
#else
    if (__builtin_expect(a <= k, 1)) return y;
#endif
    a = k + (rv_softclip((a - k) * 2) >> 1);
    return (a ^ sign) - sign;
}

static __attribute((always_inline)) inline void rv_saw_block(
    track_t *t, voice_t *v, int32_t *out, const vmod_t *m, uint32_t step0, uint32_t step1, bool noisy)
{
    const int16_t *p = t->p;
    const uint32_t divisor0 = step0 >> 15, divisor1 = step1 >> 15;
    const int32_t mix1 = p[P_E2] * 258, mix0 = 32767 - mix1;
    const int32_t drive = 8192 + p[P_E6] * 128;
    const bool driven = p[P_E6] != 0;
    int32_t rng = v->s[2];
    const int32_t noise_gain = p[P_E3] * 200;
    tsvf_t filter;
    const int32_t cutoff = (p[P_E4] << 8) + m->cutoff + (p[P_E7] * (v->pitch16 - 60 * 16) >> 4);
    tsvf_coef(&filter, cutoff, p[P_E5]);
    const int32_t a1 = filter.a1, a2 = filter.a2, a3 = filter.a3;
    const int32_t amp0 = m->amp0, amp_step = m->amp1 - m->amp0;
    int32_t amp = amp_step < 0 ? CTL - 1 : 0;
    int32_t ic1 = v->s[0], ic2 = v->s[1];
    uint32_t phase0 = v->ph[0], phase1 = v->ph[1], i = 0;

/* One mixed oscillator sample through drive, filter, knee and gain. */
#define SAW_REST(mixed) do { \
        int32_t sample = (mixed); \
        if (noisy) sample += mulq15((int32_t)(noise32(&rng) >> 17) - 16384, noise_gain); \
        if (driven) sample = rv_softclip(((sample >> 2) * drive) >> 11); \
        const int32_t v3 = (sample >> 1) - ic2; \
        const int32_t v1 = (a1 * ic1 + a2 * v3) >> 13; \
        const int32_t filtered = ic2 + ((a2 * ic1 + a3 * v3) >> 13); \
        ic1 = svf_limit(2 * v1 - ic1); \
        ic2 = svf_limit(2 * filtered - ic2); \
        out[i] += mulq15(mulq15(rv_soft_knee(filtered, 16000) * 2, amp0 + (amp >> CTL_LOG2)), VOICE_FS) * 2; \
        amp += amp_step; \
    } while (0)

    while (i < CTL) {
        uint32_t run = saw_plain_run(phase0, step0, CTL - i);
        if (run) run = saw_plain_run(phase1, step1, run);
        if (__builtin_expect(!run, 0)) {
            const int32_t a = saw_sample(phase0, step0, divisor0);
            const int32_t b = saw_sample(phase1, step1, divisor1);
            phase0 += step0;
            phase1 += step1;
            SAW_REST(mulq15(a, mix0) + mulq15(b, mix1));
            ++i;
            continue;
        }
        for (const uint32_t end = i + run; i < end; ++i) {
            const int32_t a = (int32_t)(phase0 >> 16) - 32768;
            const int32_t b = (int32_t)(phase1 >> 16) - 32768;
            phase0 += step0;
            phase1 += step1;
            SAW_REST(mulq15(a, mix0) + mulq15(b, mix1));
        }
    }
#undef SAW_REST
    v->ph[0] = phase0;
    v->ph[1] = phase1;
    v->s[0] = ic1;
    v->s[1] = ic2;
    if (noisy) v->s[2] = rng;
}

static __attribute((noinline, section(".iram1.saw_lp_rv"))) void render_saw_lp_rv(
    track_t *t, voice_t *v, int32_t *out, const vmod_t *m, uint32_t step0, uint32_t step1)
{
    rv_saw_block(t, v, out, m, step0, step1, false);
}

#if FELUCCA_RV & 256
/* A noisy saw has the same oscillator and LP filter. Advance the voice's own RNG
 * once per sample before drive, exactly where the generic ANALOG renderer does. */
static __attribute((noinline, section(".iram1.saw_noise_rv"))) void render_noisy_saw_rv(
    track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const uint32_t step0 = m->inc;
    const uint32_t step1 = t->p[P_E1] ? cents_inc(m->pitch16, t->p[P_E1], 0) : step0;
    if (n != CTL || step0 < 32768u || step0 > INT32_MAX || step1 < 32768u || step1 > INT32_MAX) {
        analog_osc(t, v, out, n, m, 0);
        return;
    }
    rv_saw_block(t, v, out, m, step0, step1, true);
}
#endif
