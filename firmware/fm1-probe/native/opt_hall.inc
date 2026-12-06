/* SPDX-License-Identifier: GPL-3.0-only */
/* HALL's line ends read only what earlier blocks wrote, so the worker can compute them
 * before the sends of this block exist. The audio core then starts at the matrix. */
static int hall_early_wanted(void)
{
    return (FELUCCA_OPT & 2) && song.g[G_RTYPE] == 2 && fx.rtype == 2 && hl.sz == song.g[G_RSIZE] + 1;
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
