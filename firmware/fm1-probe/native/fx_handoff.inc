/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdatomic.h>

#if defined(FELUCCA_OPT) && (FELUCCA_OPT & 4)
#define OPT_PIPE 1
#include "opt_pipe.inc"
#endif

enum { WORKER_IDLE, VOICES_READY, EFFECTS_READY, EFFECTS_CANCELLED };
static atomic_uint worker_stage;
static void (*effects_job)(void);
static uint32_t effects_wait_cycles;
static bool worker_waiting;
#if defined(FELUCCA_OPT) && !defined(OPT_PIPE)
static atomic_uint hall_early_pending, hall_early_done;
static uint32_t hall_early_cycles;
static int hall_early_wanted(void);
static void hall_early_run(void);
#endif

/* A voice job can continue on the worker once the audio core has prepared the FX sends. */
static void wait_for_effects_job(void)
{
    uint32_t begin = profile_cycles();
    atomic_store_explicit(&worker_stage, VOICES_READY, memory_order_release);
    uint32_t busy = 0;
#if defined(FELUCCA_OPT) && !defined(OPT_PIPE)
    if (atomic_load_explicit(&hall_early_pending, memory_order_acquire) &&
        !atomic_load_explicit(&hall_early_done, memory_order_relaxed)) {
        hall_early_run();
        busy = hall_early_cycles;
    }
#endif
    unsigned stage;
    do {
        stage = atomic_load_explicit(&worker_stage, memory_order_acquire);
    } while (stage == VOICES_READY);
    effects_wait_cycles = profile_cycles() - begin - busy;
    if (stage == EFFECTS_READY) effects_job();
}

static void wait_for_worker_voices(void)
{
    while (atomic_load_explicit(&worker_stage, memory_order_acquire) != VOICES_READY) {}
    worker_waiting = true;
}

static void complete_effects_handoff(void)
{
    hw_join_audio();
    worker_waiting = false;
    atomic_store_explicit(&worker_stage, WORKER_IDLE, memory_order_relaxed);
    profile_fx_wait += effects_wait_cycles;
}

static void cancel_effects_handoff(void)
{
    if (!worker_waiting) return;
    atomic_store_explicit(&worker_stage, EFFECTS_CANCELLED, memory_order_release);
    complete_effects_handoff();
}
