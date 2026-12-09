/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdatomic.h>
#include <stdbool.h>

#ifdef FELUCCA_POLYPHONY_BENCH
#define SOFT_STEP(base, take, n) \
    {"soft_pad_" #take "_" #n, (base) + 8000u * (n) - 2000u, (n)}, \
    {"rest", (base) + 8000u * (n), 0}
#define SOFT_SWEEP(base, take) \
    SOFT_STEP(base, take, 1), SOFT_STEP(base, take, 2), SOFT_STEP(base, take, 3), SOFT_STEP(base, take, 4), \
    SOFT_STEP(base, take, 5), SOFT_STEP(base, take, 6), SOFT_STEP(base, take, 7), SOFT_STEP(base, take, 8)

static const struct phase {
    const char *name;
    uint32_t end_ms;
    uint8_t requested;
} phases[] = {
    {"boot", 2000, 0},
#ifdef FELUCCA_AUDIO_PROFILE
    {"soft_pad_1_8", 8000, 8}, {"rest", 10000, 0},
    {"saw_setup", 12000, 0}, {"saw_lead_1_8", 24000, 8}, {"rest", 26000, 0},
    {"saw_lead_2_8", 38000, 8}, {"rest", 40000, 0},
#ifdef FELUCCA_S31_FM6_BENCH
    {"fm6_setup", 42000, 0}, {"fm6_organ_6", 54000, FM6_POLY}, {"rest", 56000, 0},
#endif
#else
    SOFT_SWEEP(2000, 1), SOFT_SWEEP(66000, 2), SOFT_SWEEP(130000, 3),
    {"saw_setup", 196000, 0},
    {"saw_lead_1_8", 208000, 8}, {"rest", 210000, 0},
    {"saw_lead_2_8", 222000, 8}, {"rest", 224000, 0},
    {"saw_lead_3_8", 236000, 8}, {"rest", 238000, 0},
#endif
};
#ifdef FELUCCA_AUDIO_PROFILE
enum { SAW_SETUP = 3 };
#ifdef FELUCCA_S31_FM6_BENCH
enum { FM6_SETUP = 8, FM6_HOLD = 9 };
#endif
#else
enum { SAW_SETUP = 1 + 3 * 16 };
#endif
static const uint8_t chord[] = {48, 51, 55, 58, 62, 65, 69, 71};
#else
struct phase {
    const char *name;
    uint32_t end_ms;
};
enum { BOOT, IDLE, ONE_NOTE, RELEASE, EIGHT_NOTES, FINAL_RELEASE, POLY_CHORD,
       POLY_RELEASE, DEMO, INTERACTIVE };
static const struct phase phases[] = {
    {"boot", 2000}, {"idle", 2800}, {"one_note", 3800}, {"release", 4600},
    {"eight_notes", 6600}, {"final_release", 6800}, {"poly_chord", 8800},
    {"poly_release", 9000}, {"demo", 14500},
    {"interactive", 30000},
};
static const uint8_t chord[] = {48, 52, 55, 60, 64, 67, 72, 76};
static int16_t original_voice_mode;
#endif

struct measurements {
    uint32_t us, calc_us, max_us, wait_max_us, late, frames, stereo, peak_l, peak_r;
    uint32_t errors, underruns, voices, shed, midi_drops;
#ifdef FELUCCA_POLYPHONY_BENCH
    uint32_t steady_frames, steady_calc_us, held_min, meter_q8, clips;
#endif
#ifdef FELUCCA_AUDIO_PROFILE
    uint32_t parts_cycles, engine_cycles, buses_cycles, reverb_cycles, pcm_crc;
    uint32_t x[PROFILE_SLOTS];
#endif
#ifdef FELUCCA_DUAL_VOICES
    uint32_t worker_cycles, worker_voices, dispatches;
#endif
#ifdef FELUCCA_FX_SPLIT
    uint32_t fx_worker_cycles, fx_wait_cycles, fx_dispatches;
#endif
};

static struct measurements reports[sizeof phases / sizeof phases[0]];
static atomic_uint ready;
static uint32_t phase_start_us, first_signal_us;

static unsigned sample_peak(int32_t sample)
{
    return (unsigned)(sample < 0 ? -sample : sample);
}

static void note(uint8_t status, uint8_t pitch, uint8_t velocity)
{
    um_byte(status);
    um_byte(pitch);
    um_byte(velocity);
}

static void transition(unsigned next)
{
#ifdef FELUCCA_POLYPHONY_BENCH
    if (next == SAW_SETUP) {
        apply_preset_to(&trk[0], 0);   // ANALOG / SAW LEAD with its factory effect sends.
        trk[0].p[P_LEVEL] = TP[P_LEVEL].def;
        trk[0].p[P_VOICE] = V_POLY;
    }
#ifdef FELUCCA_S31_FM6_BENCH
    if (next == FM6_SETUP) {
        set_engine_of(&trk[0], ENGI_FM6);
        apply_preset_to(&trk[0], 6);  // Factory ORGAN, sustained for the full measurement.
        trk[0].p[P_LEVEL] = TP[P_LEVEL].def;
        trk[0].p[P_VOICE] = V_POLY;
    }
#endif
    for (unsigned i = 0; i < phases[next - 1].requested; ++i)
        note(0x80, chord[i], 0);
    for (unsigned i = 0; i < phases[next].requested; ++i)
        note(0x90, chord[i], 90);
#else
    if (next == ONE_NOTE) note(0x90, 48, 100);
    if (next == RELEASE) note(0x80, 48, 0);
    if (next == POLY_CHORD) {
        original_voice_mode = trk[0].p[P_VOICE];
        trk[0].p[P_VOICE] = V_POLY;
    }
    if (next == EIGHT_NOTES || next == FINAL_RELEASE || next == POLY_CHORD || next == POLY_RELEASE) {
        const bool down = next == EIGHT_NOTES || next == POLY_CHORD;
        for (size_t i = 0; i < sizeof chord; ++i)
            note(down ? 0x90 : 0x80, chord[i], down ? 100 : 0);
    }
    if (next == DEMO) {
        trk[0].p[P_VOICE] = original_voice_mode;
        m5_demo();
    }
#endif
}

static unsigned voices_active(void)
{
    unsigned count = 0;
    for (unsigned part = 0; part < NPART; ++part) {
        for (unsigned voice = 0; voice < NVOICE; ++voice)
#ifdef FELUCCA_POLYPHONY_BENCH
            count += trk[part].v[voice].active && trk[part].v[voice].gate;
#else
            count += trk[part].v[voice].active != 0;
#endif
    }
    return count;
}

static void audio_worker(void)
{
    static int16_t pcm[HALF_WORDS];
    uint32_t frames = 0;
    const unsigned count = sizeof phases / sizeof phases[0];
    unsigned phase = 0;
    uint32_t errors = 0, underruns = 0, shed = 0, drops = 0;
    struct measurements stats = {0};

    hw_audio_start(FS, HALF_FRAMES);
    phase_start_us = hw_us();
    while (phase < count) {
        const uint32_t before_lock = hw_us();
        hw_lock();
        const uint32_t locked = hw_us();
#ifndef FELUCCA_POLYPHONY_BENCH
        if (phase >= DEMO) {
            uint8_t bytes[64];
            const int received = hw_midi_read(bytes, sizeof bytes);
            for (int i = 0; i < received; ++i) um_byte(bytes[i]);
            if (hw_demo_toggle()) transport_req = song.playing ? 2u : 1u;
        }
#endif
        m5_ticks = (uint32_t)((uint64_t)frames * 24000000u / FS);
        fm1_ms = (uint32_t)((uint64_t)frames * 1000u / FS);

        render_started_us = hw_us();
#ifdef FELUCCA_AUDIO_PROFILE
        profile_parts = profile_engine = profile_buses = profile_reverb = 0;
        memset(profile_x, 0, sizeof profile_x);
#endif
#ifdef FELUCCA_DUAL_VOICES
        profile_worker = profile_worker_voices = profile_dispatches = 0;
#endif
#ifdef FELUCCA_FX_SPLIT
        profile_fx_worker = profile_fx_wait = profile_fx_dispatches = 0;
#endif
        rendering = 1;
        fm1_alnk0_irq();
        rendering = 0;
        const uint32_t render_us = hw_us() - render_started_us;
        stats.calc_us += render_us;
        if (render_us > stats.max_us) stats.max_us = render_us;
        const uint32_t waited = locked - before_lock;
        if (waited > stats.wait_max_us) stats.wait_max_us = waited;
        stats.late += hw_us() - before_lock > HALF_FRAMES * 1000000u / FS;
        const unsigned voices = voices_active();
        if (voices > stats.voices) stats.voices = voices;
#ifdef FELUCCA_POLYPHONY_BENCH
        const uint32_t start_ms = phase ? phases[phase - 1].end_ms : 0;
        if (fm1_ms - start_ms >= (phase > SAW_SETUP ? 2000u : 1200u)) {
            if (!stats.steady_frames || voices < stats.held_min) stats.held_min = voices;
            stats.steady_frames += HALF_FRAMES;
            stats.steady_calc_us += render_us;
#ifdef FELUCCA_AUDIO_PROFILE
            stats.parts_cycles += profile_parts;
            stats.engine_cycles += profile_engine;
            stats.buses_cycles += profile_buses;
            stats.reverb_cycles += profile_reverb;
            for (unsigned k = 0; k < PROFILE_SLOTS; ++k) stats.x[k] += profile_x[k];
#endif
#ifdef FELUCCA_DUAL_VOICES
            stats.worker_cycles += profile_worker;
            stats.worker_voices += profile_worker_voices;
            stats.dispatches += profile_dispatches;
#endif
#ifdef FELUCCA_FX_SPLIT
            stats.fx_worker_cycles += profile_fx_worker;
            stats.fx_wait_cycles += profile_fx_wait;
            stats.fx_dispatches += profile_fx_dispatches;
#endif
        }
        stats.meter_q8 = song.cpu_q8;
#endif
        hw_unlock();

        const int32_t *output = &abuf[m5_half * HALF_WORDS];
        for (unsigned i = 0; i < HALF_WORDS; i += 2) {
            const int32_t left = output[i] >> 8, right = output[i + 1] >> 8;
#ifdef FELUCCA_POLYPHONY_BENCH
            stats.clips += (left > 32767 || left < -32768) + (right > 32767 || right < -32768);
#endif
            pcm[i] = left > 32767 ? 32767 : left < -32768 ? -32768 : (int16_t)left;
            pcm[i + 1] = right > 32767 ? 32767 : right < -32768 ? -32768 : (int16_t)right;
            const unsigned peak_l = sample_peak(pcm[i]), peak_r = sample_peak(pcm[i + 1]);
            if (peak_l > stats.peak_l) stats.peak_l = peak_l;
            if (peak_r > stats.peak_r) stats.peak_r = peak_r;
            stats.stereo += pcm[i] != pcm[i + 1];
        }
        if (!first_signal_us && (stats.peak_l > 256 || stats.peak_r > 256))
            first_signal_us = hw_us();
#ifdef FELUCCA_AUDIO_PROFILE
        stats.pcm_crc = esp_rom_crc32_le(stats.pcm_crc, (const uint8_t *)pcm, sizeof pcm);
#endif
        hw_audio_write(pcm, HALF_FRAMES);
        m5_half ^= 1u;
        frames += HALF_FRAMES;
        stats.frames += HALF_FRAMES;

        if ((uint64_t)frames * 1000u >= (uint64_t)phases[phase].end_ms * FS) {
            const uint32_t now = hw_us();
            stats.us = now - phase_start_us;
            phase_start_us = now;
            stats.errors = hw_audio_errors() - errors;
            stats.underruns = hw_audio_underruns() - underruns;
            stats.shed = shed_count - shed;
            stats.midi_drops = um.drops - drops;
            errors += stats.errors;
            underruns += stats.underruns;
            shed += stats.shed;
            drops += stats.midi_drops;
            reports[phase] = stats;
            memset(&stats, 0, sizeof stats);
            atomic_store_explicit(&ready, ++phase, memory_order_release);
            if (phase < count) {
                hw_lock();
                transition(phase);
                hw_unlock();
            }
        }
    }
}

#undef __attribute__

void felucca_start(uint8_t *flash_image)
{
    const unsigned count = sizeof phases / sizeof phases[0];
    nor = flash_image;
    memset(nor, 0xff, NOR_SIZE);
    m5_power_on();
#ifdef FELUCCA_POLYPHONY_BENCH
    apply_preset_to(&trk[0], 1);   // ANALOG / SOFT PAD, matching compare_polyphony.py.
    trk[0].p[P_LEVEL] = 86;
    trk[0].p[P_PAN] = 0;
    trk[0].p[P_REL] = 38;
    trk[0].p[P_CHOR] = 60;
    trk[0].p[P_DLY] = 20;
    trk[0].p[P_REV] = 70;
#endif
    hw_present();
    printf("Felucca native version=%s rate=%u block_frames=%u splash_us=%lu\n",
           FELUCCA_VERSION, (unsigned)FS, (unsigned)HALF_FRAMES, (unsigned long)hw_us());
    if (!hw_start_audio(audio_worker)) {
        hw_finish(1);
        return;
    }
    unsigned logged = 0;
    int result = 0;
    bool home = false;
    while (logged < count) {
        hw_lock();
        const uint32_t now = fm1_ms;
        hw_unlock();
        if (!home && (int32_t)(now - m5_boot_ms) >= 0) {
            home = true;
            hw_lock();
            kb_boot_hold = 0;
            hw_unlock();
            lcd_fill(0, 0, 240, 240, T_BG);
            m5_last_frame = now - 15u;
        }
        if (home && now - m5_last_frame >= 30u) {
            m5_last_frame = now;
            m5_frame();
            hw_present();
        }
        const unsigned completed = atomic_load_explicit(&ready, memory_order_acquire);
        while (logged < completed) {
            const struct measurements *m = &reports[logged];
            printf("Felucca native phase=%s frames=%lu wall_us=%lu render_us=%lu render_max_us=%lu "
                   "lock_max_us=%lu late=%lu underruns=%lu writes_failed=%lu voices=%lu shed=%lu midi_drops=%lu "
                   "peak_l=%lu peak_r=%lu stereo_frames=%lu\n",
                   phases[logged].name, (unsigned long)m->frames, (unsigned long)m->us,
                   (unsigned long)m->calc_us, (unsigned long)m->max_us, (unsigned long)m->wait_max_us,
                   (unsigned long)m->late, (unsigned long)m->underruns, (unsigned long)m->errors,
                   (unsigned long)m->voices, (unsigned long)m->shed, (unsigned long)m->midi_drops,
                   (unsigned long)m->peak_l, (unsigned long)m->peak_r, (unsigned long)m->stereo);
#ifdef FELUCCA_POLYPHONY_BENCH
            const unsigned requested = phases[logged].requested;
            printf("Felucca polyphony phase=%s requested=%u held_min=%lu steady_frames=%lu "
                   "steady_render_us=%lu meter_cpu_pct=%lu clips=%lu end_ms=%lu\n",
                   phases[logged].name, requested, (unsigned long)m->held_min, (unsigned long)m->steady_frames,
                   (unsigned long)m->steady_calc_us, (unsigned long)(m->meter_q8 * 100u / 256u),
                   (unsigned long)m->clips, (unsigned long)phases[logged].end_ms);
#ifdef FELUCCA_AUDIO_PROFILE
            printf("Felucca audio experiment=%s phase=%s parts_cycles=%lu engine_cycles=%lu "
                   "buses_cycles=%lu reverb_cycles=%lu pcm_crc=%08lx", AUDIO_EXPERIMENT, phases[logged].name,
                   (unsigned long)m->parts_cycles, (unsigned long)m->engine_cycles, (unsigned long)m->buses_cycles,
                   (unsigned long)m->reverb_cycles, (unsigned long)m->pcm_crc);
            for (unsigned k = 0; k < PROFILE_SLOTS; ++k) printf(" x_%u=%lu", k, (unsigned long)m->x[k]);
            printf("\n");
#endif
#ifdef FELUCCA_DUAL_VOICES
            printf("Felucca dual phase=%s worker_cycles=%lu worker_voices=%lu dispatches=%lu\n",
                   phases[logged].name, (unsigned long)m->worker_cycles, (unsigned long)m->worker_voices,
                   (unsigned long)m->dispatches);
#ifdef FELUCCA_S31_FM6_BENCH
            // The same ORGAN phase runs with serial and parallel FM6 for comparison.
            if (logged == FM6_HOLD) {
#if FELUCCA_CPU2 && (FELUCCA_RV & 512) && defined(OPT_PIPE)
                if (m->dispatches != m->steady_frames / CTL || m->worker_voices < m->dispatches) result = 1;
#else
                if (m->dispatches || m->worker_voices) result = 1;
#endif
            } else
#endif
#ifdef OPT_PIPE
            /* Voices go to whichever core is free: the worker's share varies from block to block. */
            if (requested == 8 && (m->dispatches != m->steady_frames / CTL || m->worker_voices < m->dispatches))
                result = 1;
#else
            if (requested == 8 && (m->dispatches != m->steady_frames / CTL || m->worker_voices != m->dispatches * 4u))
                result = 1;
#endif
#endif
#ifdef FELUCCA_FX_SPLIT
            printf("Felucca effects phase=%s worker_cycles=%lu wait_cycles=%lu dispatches=%lu\n",
                   phases[logged].name, (unsigned long)m->fx_worker_cycles, (unsigned long)m->fx_wait_cycles,
                   (unsigned long)m->fx_dispatches);
            if (requested == 8 && m->fx_dispatches != m->steady_frames / CTL) result = 1;
#endif
            if (m->errors || (logged && m->underruns) || (requested &&
                (m->held_min != requested || !m->peak_l || !m->peak_r || m->late || m->shed || m->clips)))
                result = 1;
#else
            // The first phase counts the start-up of an initially empty DMA ring.
            if (m->errors || (logged != BOOT && m->underruns) ||
                ((logged == EIGHT_NOTES || logged == POLY_CHORD || logged == DEMO) &&
                 (!m->peak_l || !m->peak_r)) || (logged == POLY_CHORD && m->voices != NVOICE))
                result = 1;
#endif
            ++logged;
        }
        hw_delay_ms(1);
    }
    printf("Felucca native first_signal_us=%lu\n", (unsigned long)first_signal_us);
    hw_finish(result);
}
