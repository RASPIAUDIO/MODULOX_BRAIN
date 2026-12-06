/* SPDX-License-Identifier: GPL-3.0-only */
/* Work shared by the audio core and a worker that stays awake for the whole half buffer.
 * A job is posted by the audio core and taken by whichever core is free first, so a late or
 * absent worker only moves the work back to the audio core. Every job mutates state that
 * nothing else touches until the audio core has collected it: the output stays bit for bit. */
enum { JOB_NONE, JOB_POSTED, JOB_TAKEN, JOB_DONE };
typedef struct {
    atomic_uint state;
    void (*run)(void);
    uint32_t cycles;                 /* the worker's time, valid once JOB_DONE */
    uint8_t again;                   /* set by run(): one step done, more to do */
} opt_job_t;

static opt_job_t job_master, job_hall, job_fx;
static atomic_uint opt_half_live;    /* the audio core is rendering a half: the worker polls */
static uint8_t opt_split_request, opt_master_filled, opt_last_block;

static void hall_post(void);
static void opt_half_begin(void);
static void opt_half_end(void);

static inline bool opt_live(void)
{
    return atomic_load_explicit(&opt_half_live, memory_order_relaxed) != 0;
}

static inline void job_post(opt_job_t *job, void (*run)(void))
{
    job->run = run;
    job->cycles = 0;
    atomic_store_explicit(&job->state, JOB_POSTED, memory_order_release);
}

static inline bool job_take(opt_job_t *job)
{
    unsigned expected = JOB_POSTED;
    return atomic_load_explicit(&job->state, memory_order_acquire) == JOB_POSTED &&
           atomic_compare_exchange_strong_explicit(&job->state, &expected, JOB_TAKEN,
                                                   memory_order_acquire, memory_order_relaxed);
}

static inline void job_work(opt_job_t *job)             /* the worker's side */
{
    const uint32_t begin = PT();
    job->again = 0;
    job->run();
    job->cycles += PT() - begin;
    atomic_store_explicit(&job->state, job->again ? JOB_POSTED : JOB_DONE, memory_order_release);
}

/* The audio core collects a job: runs it here if nobody took it, else waits for the worker.
 * Returns the worker's cycles (0 when it ran here or nothing was posted). */
static inline uint32_t job_finish(opt_job_t *job)
{
    if (atomic_load_explicit(&job->state, memory_order_relaxed) == JOB_NONE) return 0;
    for (;;) {
        if (job_take(job)) {                             /* free, or between two of its steps */
            do {
                job->again = 0;
                job->run();
            } while (job->again);
            break;
        }
        if (atomic_load_explicit(&job->state, memory_order_acquire) == JOB_DONE) break;
    }
    atomic_store_explicit(&job->state, JOB_NONE, memory_order_relaxed);
    return job->cycles;
}
