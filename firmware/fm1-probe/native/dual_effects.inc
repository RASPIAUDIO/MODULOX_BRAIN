/* SPDX-License-Identifier: GPL-3.0-only */

static const int32_t *worker_fx_input;
#ifdef FELUCCA_FX_WORKER_CHORUS_DELAY
static const int32_t *worker_delay_input;
#endif
static int32_t worker_fx_output[CTL];

static void render_parallel_effects(void)
{
    uint32_t begin = profile_cycles();
#ifdef FELUCCA_FX_WORKER_CHORUS_DELAY
    fx_chorus_delay(worker_fx_input, worker_delay_input, worker_fx_output, CTL);
#else
    fx_reverb(worker_fx_input, worker_fx_output, CTL);
#endif
    profile_fx_worker += profile_cycles() - begin;
}

static void fx_buses(const int32_t *cho_in, const int32_t *dly_in, const int32_t *rev_in, int32_t *wet, uint32_t n)
{
    /* Keep reverb transitions and other models on the original serial path. */
    bool parallel = n == CTL && song.g[G_RTYPE] == 2 && fx.rtype == 2;
#ifdef FELUCCA_FX_PIPE
    parallel = parallel && worker_waiting;
#endif
    if (!parallel) {
#ifdef FELUCCA_FX_PIPE
        cancel_effects_handoff();
#endif
        fx_chorus_delay(cho_in, dly_in, wet, n);
        fx_reverb(rev_in, wet, n);
        return;
    }

#ifdef FELUCCA_FX_WORKER_CHORUS_DELAY
    worker_fx_input = cho_in;
    worker_delay_input = dly_in;
    memset(wet, 0, n * sizeof(int32_t));
#else
    worker_fx_input = rev_in;
    memset(worker_fx_output, 0, sizeof worker_fx_output);
#endif
#ifdef FELUCCA_FX_PIPE
    effects_job = render_parallel_effects;
    atomic_store_explicit(&worker_stage, EFFECTS_READY, memory_order_release);
#else
    hw_dispatch_audio(render_parallel_effects);
#endif
#ifdef FELUCCA_FX_WORKER_CHORUS_DELAY
    fx_reverb(rev_in, wet, n);
#else
    fx_chorus_delay(cho_in, dly_in, wet, n);
#endif
#ifdef FELUCCA_FX_PIPE
    complete_effects_handoff();
#else
    hw_join_audio();
#endif
    for (uint32_t i = 0; i < n; ++i) wet[i] += worker_fx_output[i];
    ++profile_fx_dispatches;
}
