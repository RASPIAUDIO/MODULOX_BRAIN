/* SPDX-License-Identifier: MIT */
/* SAW/LP kernel in separate passes over one control block, derived from Felucca-Engines (Leo Kuroshita).
 * Each pass keeps few live values, so the Xtensa compiler holds them in registers. The integer steps,
 * their order per sample and every rounding are those of render_saw_lp. */

/* Samples from this phase that stay clear of a wrap correction, at most `limit`. */
static inline uint32_t saw_plain_run(uint32_t phase, uint32_t step, uint32_t limit)
{
    if (phase < step || phase > UINT32_MAX - step) return 0;
    if (step < (1u << 26) && phase <= UINT32_MAX - step * limit) return limit;
    const uint32_t run = (UINT32_MAX - step - phase) / step + 1u;
    return run < limit ? run : limit;
}

#if defined(FELUCCA_RV) && (FELUCCA_RV & 4)
#include "opt_saw_rv.inc"
#endif

static __attribute((noinline, section(".iram1.saw_lp_opt"))) void render_saw_lp_opt(
    track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
#if !(FELUCCA_OPT & 1)
    render_saw_lp(t, v, out, n, m);
    return;
#endif
    const int16_t *p = t->p;
    const uint32_t step0 = m->inc;
    const uint32_t step1 = p[P_E1] ? cents_inc(m->pitch16, p[P_E1], 0) : step0;
    if (n != CTL || step0 < 32768u || step0 > INT32_MAX || step1 < 32768u || step1 > INT32_MAX) {
        render_saw_lp(t, v, out, n, m);
        return;
    }

#if defined(FELUCCA_RV) && (FELUCCA_RV & 4)
    render_saw_lp_rv(t, v, out, m, step0, step1);
    return;
#endif
    int32_t block[CTL];
    {
        const uint32_t divisor0 = step0 >> 15, divisor1 = step1 >> 15;
        const int32_t mix1 = p[P_E2] * 258, mix0 = 32767 - mix1;
        const int32_t drive = 8192 + p[P_E6] * 128;
        uint32_t phase0 = v->ph[0], phase1 = v->ph[1], i = 0;
/* The two oscillators over one block; SHAPE is what each mixed sample goes through. */
#define SAW_PASS(SHAPE) \
        while (i < CTL) { \
            uint32_t run = saw_plain_run(phase0, step0, CTL - i); \
            if (run) run = saw_plain_run(phase1, step1, run); \
            if (!run) { \
                const int32_t a = saw_sample(phase0, step0, divisor0); \
                const int32_t b = saw_sample(phase1, step1, divisor1); \
                phase0 += step0; \
                phase1 += step1; \
                const int32_t mixed = mulq15(a, mix0) + mulq15(b, mix1); \
                block[i++] = SHAPE(mixed); \
                continue; \
            } \
            for (const uint32_t end = i + run; i < end; ++i) { \
                const int32_t a = (int32_t)(phase0 >> 16) - 32768; \
                const int32_t b = (int32_t)(phase1 >> 16) - 32768; \
                phase0 += step0; \
                phase1 += step1; \
                const int32_t mixed = mulq15(a, mix0) + mulq15(b, mix1); \
                block[i] = SHAPE(mixed); \
            } \
        }
#define SAW_PLAIN(x) (x)
#define SAW_DRIVEN(x) softclip((((x) >> 2) * drive) >> 11)
#if FELUCCA_OPT & 64
        if (p[P_E6]) {
            SAW_PASS(SAW_DRIVEN)
        } else {
            SAW_PASS(SAW_PLAIN)
        }
#else
        SAW_PASS(SAW_PLAIN)
        if (p[P_E6])
            for (i = 0; i < CTL; ++i)
                block[i] = SAW_DRIVEN(block[i]);
#endif
#undef SAW_PASS
#undef SAW_PLAIN
#undef SAW_DRIVEN
        v->ph[0] = phase0;
        v->ph[1] = phase1;
    }

    {
        tsvf_t filter;
        const int32_t cutoff = (p[P_E4] << 8) + m->cutoff + (p[P_E7] * (v->pitch16 - 60 * 16) >> 4);
        tsvf_coef(&filter, cutoff, p[P_E5]);
        const int32_t a1 = filter.a1, a2 = filter.a2, a3 = filter.a3;
        int32_t ic1 = v->s[0], ic2 = v->s[1];
#if FELUCCA_OPT & 16
        /* The filter alone: its coefficients, state and limits fit in registers. */
        for (uint32_t i = 0; i < CTL; ++i) {
            const int32_t v3 = (block[i] >> 1) - ic2;
            const int32_t v1 = (a1 * ic1 + a2 * v3) >> 13;
            const int32_t filtered = ic2 + ((a2 * ic1 + a3 * v3) >> 13);
            ic1 = svf_limit(2 * v1 - ic1);
            ic2 = svf_limit(2 * filtered - ic2);
            block[i] = filtered;
        }
#else
        for (uint32_t i = 0; i < CTL; ++i) {
            const int32_t v3 = (block[i] >> 1) - ic2;
            const int32_t v1 = (a1 * ic1 + a2 * v3) >> 13;
            const int32_t filtered = ic2 + ((a2 * ic1 + a3 * v3) >> 13);
            ic1 = svf_limit(2 * v1 - ic1);
            ic2 = svf_limit(2 * filtered - ic2);
            block[i] = soft_knee(filtered, 16000);
        }
#endif
        v->s[0] = ic1;
        v->s[1] = ic2;
    }

    {
        const int32_t amp0 = m->amp0, amp_step = m->amp1 - m->amp0;
        int32_t amp = amp_step < 0 ? CTL - 1 : 0;
        for (uint32_t i = 0; i < CTL; ++i) {
#if FELUCCA_OPT & 16
            const int32_t shaped = soft_knee(block[i], 16000);
#else
            const int32_t shaped = block[i];
#endif
            out[i] += mulq15(mulq15(shaped * 2, amp0 + (amp >> CTL_LOG2)), VOICE_FS) * 2;
            amp += amp_step;
        }
    }
}
