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
