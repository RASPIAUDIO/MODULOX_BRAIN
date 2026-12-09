/* SPDX-License-Identifier: GPL-3.0-only */
/* HALL's line ends read only what earlier blocks wrote, so the worker can compute them
 * before the sends of this block exist. The audio core then starts at the matrix. */
static int hall_early_wanted(void)
{
    return (FELUCCA_OPT & 2) && song.g[G_RTYPE] == 2 && fx.rtype == 2 && hl.sz == song.g[G_RSIZE] + 1;
}

/* The eight saturations of the matrix. RISC-V without Zbb has no min/max, and this core pays for a
 * branch whose usual outcome jumps: one unsigned test covers both bounds and leaves the in-range
 * value on the fall-through path (v is in [lo, hi] exactly when v - lo <= hi - lo, unsigned). */
static inline int32_t hall_clamp(int32_t v, int32_t lo, int32_t hi)
{
#if defined(FELUCCA_RV) && (FELUCCA_RV & 32)
    if (__builtin_expect((uint32_t)v - (uint32_t)lo > (uint32_t)hi - (uint32_t)lo, 0))
        v = v < lo ? lo : hi;
    return v;
#else
    return clamp(v, lo, hi);
#endif
}

#ifdef OPT_PIPE
static void hall_post(void)
{
    if (atomic_load_explicit(&job_hall.state, memory_order_relaxed) == JOB_NONE && opt_live() && hall_early_wanted())
        job_post(&job_hall, hall_line_ends);
}

static inline void hall_ends_here(void)
{
    if (atomic_load_explicit(&job_hall.state, memory_order_relaxed) == JOB_NONE) {
        hall_line_ends();
        return;
    }
    const uint32_t worker_cycles = job_finish(&job_hall);
    PX(8, worker_cycles);
}
#else
static void hall_early_run(void)
{
    const uint32_t begin = profile_cycles();
    hall_line_ends();
    hall_early_cycles = profile_cycles() - begin;
    atomic_store_explicit(&hall_early_done, 1, memory_order_release);
}

static inline void hall_ends_here(void)
{
    if (!atomic_load_explicit(&hall_early_pending, memory_order_relaxed)) {
        hall_line_ends();
        return;
    }
    while (!atomic_load_explicit(&hall_early_done, memory_order_acquire)) {}
    atomic_store_explicit(&hall_early_pending, 0, memory_order_relaxed);
    profile_x[8] += hall_early_cycles;
}
#endif
