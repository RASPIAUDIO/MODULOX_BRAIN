/* SPDX-License-Identifier: MIT */
/* Fixed-point SAW/LP kernel derived from Felucca-Engines (Leo Kuroshita).
 * Preserve the original wrap correction, state bounds and rounding at each stage. */
static inline int32_t saw_sample(uint32_t phase, uint32_t step, uint32_t divisor)
{
    int32_t sample = (int32_t)(phase >> 16) - 32768;
    if (phase + step >= step * 2u) return sample;
    if (phase < step) {
        int32_t x = (int32_t)(phase / divisor);
        return sample - (x + x - ((x * x) >> 15) - 32768);
    }
    int32_t x = -(int32_t)((UINT32_MAX - phase) / divisor);
    return sample - (((x * x) >> 15) + x + x + 32768);
}

static inline int32_t svf_limit(int32_t value)
{
#ifdef __XTENSA__
    int32_t limited;
    __asm__("max %0,%1,%2\n\tmin %0,%0,%3" : "=&a"(limited) : "a"(value), "a"(-150000), "a"(150000));
    return limited;
#elif defined(FELUCCA_RV) && (FELUCCA_RV & 2)
    /* No min/max without Zbb: the same bounds through masks, no branch. */
    const int32_t over = value - 150000;
    value -= over & ~(over >> 31);
    const int32_t under = -150000 - value;
    return value + (under & ~(under >> 31));
#elif defined(FELUCCA_RV) && (FELUCCA_RV & 16)
    /* One unsigned test covers both bounds, and they are rarely reached. */
    if (__builtin_expect((uint32_t)value + 150000u > 300000u, 0))
        value = value < 0 ? -150000 : 150000;
    return value;
#elif defined(FELUCCA_RV) && (FELUCCA_RV & 1)
    /* The bounds are rarely reached: keep them out of the fall-through path. */
    if (__builtin_expect(value > 150000, 0)) return 150000;
    if (__builtin_expect(value < -150000, 0)) return -150000;
    return value;
#else
    return clamp(value, -150000, 150000);
#endif
}

static __attribute((noinline, section(".iram1.saw_lp"))) void render_saw_lp(
    track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    const uint32_t step0 = m->inc;
    const uint32_t step1 = p[P_E1] ? cents_inc(m->pitch16, p[P_E1], 0) : step0;
    if (step0 < 32768u || step0 > INT32_MAX || step1 < 32768u || step1 > INT32_MAX) {
        analog_osc(t, v, out, n, m, 0);
        return;
    }

    const uint32_t divisor0 = step0 >> 15, divisor1 = step1 >> 15;
    const int32_t mix1 = p[P_E2] * 258, mix0 = 32767 - mix1;
    const int32_t drive = 8192 + p[P_E6] * 128;
    const int32_t amp_step = m->amp1 - m->amp0;
    int32_t amp = amp_step < 0 ? CTL - 1 : 0;
    uint32_t phase0 = v->ph[0], phase1 = v->ph[1];
    int32_t ic1 = v->s[0], ic2 = v->s[1];
    tsvf_t filter;
    const int32_t cutoff = (p[P_E4] << 8) + m->cutoff + (p[P_E7] * (v->pitch16 - 60 * 16) >> 4);
    tsvf_coef(&filter, cutoff, p[P_E5]);

    for (uint32_t i = 0; i < n; ++i) {
        const int32_t a = saw_sample(phase0, step0, divisor0);
        const int32_t b = saw_sample(phase1, step1, divisor1);
        phase0 += step0;
        phase1 += step1;
        int32_t sample = mulq15(a, mix0) + mulq15(b, mix1);
        if (p[P_E6]) sample = softclip(((sample >> 2) * drive) >> 11);
        const int32_t v3 = (sample >> 1) - ic2;
        const int32_t v1 = (filter.a1 * ic1 + filter.a2 * v3) >> 13;
        int32_t filtered = ic2 + ((filter.a2 * ic1 + filter.a3 * v3) >> 13);
        ic1 = svf_limit(2 * v1 - ic1);
        ic2 = svf_limit(2 * filtered - ic2);
        filtered = soft_knee(filtered, 16000);
        out[i] += mulq15(mulq15(filtered * 2, m->amp0 + (amp >> CTL_LOG2)), VOICE_FS) * 2;
        amp += amp_step;
    }
    v->ph[0] = phase0;
    v->ph[1] = phase1;
    v->s[0] = ic1;
    v->s[1] = ic2;
}
