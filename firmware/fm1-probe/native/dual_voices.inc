/* SPDX-License-Identifier: GPL-3.0-only */
/* ANALOG only: its renderer reads the track and mutates just its own voice.
 * Prepare the modulation and envelopes serially before sharing the voice work. */
static struct {
    struct {
        voice_t *voice;
        vmod_t modulation;
    } jobs[NVOICE];
    track_t *track;
    const engine_t *engine;
    uint32_t worker_first, worker_end, frames;
#ifdef FELUCCA_AUDIO_PROFILE
    uint32_t worker_cycles;
#endif
    int32_t worker_out[CTL];
} voice_batch;

#ifdef FELUCCA_WEB_PANEL
static uint32_t panel_parallel_blocks;
#endif

#ifdef OPT_PIPE
/* Voices are claimed one at a time by whichever core is free. The claim word carries the
 * batch number above the index, so a claim left over from an earlier batch cannot succeed. */
static atomic_uint opt_voice_next, opt_voice_ready, opt_voice_done;
static uint32_t opt_voice_epoch, opt_worker_count;

static inline bool opt_voice_claim(uint32_t *index)
{
    unsigned next = atomic_load_explicit(&opt_voice_next, memory_order_acquire);
    for (;;) {
        const unsigned ready = atomic_load_explicit(&opt_voice_ready, memory_order_acquire);
        if ((next ^ ready) >> 8 || next >= ready) return false;
        if (atomic_compare_exchange_weak_explicit(&opt_voice_next, &next, next + 1u,
                                                  memory_order_acquire, memory_order_acquire)) {
            *index = next & 255u;
            return true;
        }
    }
}

static inline void opt_voice_render(uint32_t index, int32_t *out)
{
    voice_batch.engine->render(voice_batch.track, voice_batch.jobs[index].voice, out,
                               voice_batch.frames, &voice_batch.jobs[index].modulation);
}

static inline void opt_worker_voice(uint32_t index)
{
    const uint32_t begin = profile_cycles();
    opt_voice_render(index, voice_batch.worker_out);
    voice_batch.worker_cycles += profile_cycles() - begin;
    ++opt_worker_count;
    atomic_fetch_add_explicit(&opt_voice_done, 1u, memory_order_release);
}

static __attribute((section(".iram1.opt_worker"))) void opt_worker_loop(void)
{
    while (atomic_load_explicit(&opt_half_live, memory_order_acquire)) {
        uint32_t index;
#if FELUCCA_OPT & 1024
        /* What this block is waiting for comes first; the previous block's master runs in
         * short steps whenever nothing else is ready (it is only due after the buses). */
        if (opt_voice_claim(&index)) opt_worker_voice(index);
        else if (job_take(&job_hall)) job_work(&job_hall);
        else if (job_take(&job_fx)) job_work(&job_fx);
        else if (job_take(&job_master)) job_work(&job_master);
#else
        if (job_take(&job_master)) job_work(&job_master);
        else if (opt_voice_claim(&index)) opt_worker_voice(index);
        else if (job_take(&job_hall)) job_work(&job_hall);
        else if (job_take(&job_fx)) job_work(&job_fx);
#endif
    }
}

static void opt_half_begin(void)
{
    atomic_store_explicit(&opt_half_live, 1u, memory_order_release);
    hw_dispatch_audio(opt_worker_loop);
}

static void opt_half_end(void)
{
    atomic_store_explicit(&opt_half_live, 0u, memory_order_release);
}

/* Each prepared voice is published at once: the worker starts while the rest are prepared. */
static void prepare_voice_job(track_t *track, const engine_t *engine, uint32_t frames, uint32_t index)
{
    if (!index) {
        voice_batch.track = track;
        voice_batch.engine = engine;
        voice_batch.frames = frames;
        voice_batch.worker_cycles = 0;
        opt_worker_count = 0;
        memset(voice_batch.worker_out, 0, frames * sizeof(int32_t));
        atomic_store_explicit(&opt_voice_done, 0u, memory_order_relaxed);
        const unsigned base = ++opt_voice_epoch << 8;
        atomic_store_explicit(&opt_voice_ready, base, memory_order_release);
        atomic_store_explicit(&opt_voice_next, base, memory_order_release);
        hall_post();
    }
    atomic_store_explicit(&opt_voice_ready, opt_voice_epoch << 8 | (index + 1u), memory_order_release);
}

static void render_analog_batch(track_t *track, const engine_t *engine, int32_t *out, uint32_t frames, uint32_t count)
{
    if (!count) return;
    uint32_t index;
    const uint32_t begin = profile_cycles();
    while (opt_voice_claim(&index)) {
        opt_voice_render(index, out);
        atomic_fetch_add_explicit(&opt_voice_done, 1u, memory_order_release);
    }
    profile_engine += profile_cycles() - begin;
    const uint32_t join = PT();
    while (atomic_load_explicit(&opt_voice_done, memory_order_acquire) != count) {}
    PX(15, PT() - join);
    if (!opt_worker_count) return;
    /* Each voice contributes at most Q15 scale; eight voices cannot overflow int32_t. */
    for (uint32_t i = 0; i < frames; ++i) out[i] += voice_batch.worker_out[i];
    profile_engine += voice_batch.worker_cycles;
    profile_worker += voice_batch.worker_cycles;
    profile_worker_voices += opt_worker_count;
    ++profile_dispatches;
}
#else
static void render_voice_range(uint32_t start, uint32_t end, int32_t *out)
{
    for (uint32_t i = start; i < end; ++i)
        voice_batch.engine->render(voice_batch.track, voice_batch.jobs[i].voice, out,
                                   voice_batch.frames, &voice_batch.jobs[i].modulation);
}

static void render_worker_voices(void)
{
#ifdef FELUCCA_AUDIO_PROFILE
    const uint32_t begin = profile_cycles();
#endif
    render_voice_range(voice_batch.worker_first, voice_batch.worker_end, voice_batch.worker_out);
#ifdef FELUCCA_AUDIO_PROFILE
    voice_batch.worker_cycles = profile_cycles() - begin;
#endif
#ifdef FELUCCA_FX_PIPE
    wait_for_effects_job();
#endif
}

static void dispatch_voice_range(uint32_t first, uint32_t end, uint32_t frames)
{
    voice_batch.worker_first = first;
    voice_batch.worker_end = end;
    memset(voice_batch.worker_out, 0, frames * sizeof(int32_t));
#ifdef FELUCCA_FX_PIPE
    cancel_effects_handoff();
#endif
#if defined(FELUCCA_OPT) && defined(FELUCCA_FX_PIPE)
    if (!atomic_load_explicit(&hall_early_pending, memory_order_relaxed) && hall_early_wanted()) {
        atomic_store_explicit(&hall_early_done, 0, memory_order_relaxed);
        atomic_store_explicit(&hall_early_pending, 1, memory_order_release);
    }
#endif
    hw_dispatch_audio(render_worker_voices);
}

#ifdef FELUCCA_EARLY_VOICES
static void prepare_voice_job(track_t *track, const engine_t *engine, uint32_t frames, uint32_t index)
{
    if (!index) voice_batch.worker_end = 0;
    if (index != NVOICE / 2u - 1u) return;
    for (uint32_t i = 0; i < NVOICE; ++i)
        if (!track->v[i].active || !track->v[i].gate) return;
    voice_batch.track = track;
    voice_batch.engine = engine;
    voice_batch.frames = frames;
    dispatch_voice_range(0, index + 1u, frames);
}
#endif

static void render_analog_batch(track_t *track, const engine_t *engine, int32_t *out, uint32_t frames, uint32_t count)
{
    if (!count) return;
    uint32_t first = 0, end = count;
    if (!voice_batch.worker_end) {
        voice_batch.track = track;
        voice_batch.engine = engine;
        voice_batch.frames = frames;
        if (count >= 6) {
            end = (count + 1u) / 2u;
            dispatch_voice_range(end, count, frames);
        }
    } else {
        /* Any dispatched range at this point is the prepared first half. */
        first = voice_batch.worker_end;
    }

#ifdef FELUCCA_AUDIO_PROFILE
    const uint32_t begin = profile_cycles();
#endif
    render_voice_range(first, end, out);
#ifdef FELUCCA_AUDIO_PROFILE
    profile_engine += profile_cycles() - begin;
#endif
    if (!voice_batch.worker_end) return;
#ifdef FELUCCA_FX_PIPE
    wait_for_worker_voices();
#else
    hw_join_audio();
#endif

    /* Each voice contributes at most Q15 scale; eight voices cannot overflow int32_t. */
    for (uint32_t i = 0; i < frames; ++i) out[i] += voice_batch.worker_out[i];
#ifdef FELUCCA_AUDIO_PROFILE
    profile_engine += voice_batch.worker_cycles;
    profile_worker += voice_batch.worker_cycles;
    profile_worker_voices += voice_batch.worker_end - voice_batch.worker_first;
    ++profile_dispatches;
#endif
#ifdef FELUCCA_WEB_PANEL
    ++panel_parallel_blocks;
#endif
    voice_batch.worker_end = 0;
}
#endif
