/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdatomic.h>
#include <stdbool.h>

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

struct measurements {
    uint32_t us, calc_us, max_us, wait_max_us, late, frames, stereo, peak_l, peak_r;
    uint32_t errors, underruns, voices, shed, midi_drops;
};

static const uint8_t chord[] = {48, 52, 55, 60, 64, 67, 72, 76};
static struct measurements reports[sizeof phases / sizeof phases[0]];
static atomic_uint ready;
static uint32_t phase_start_us, first_signal_us;
static int16_t original_voice_mode;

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
}

static unsigned voices_active(void)
{
    unsigned count = 0;
    for (unsigned part = 0; part < NPART; ++part) {
        for (unsigned voice = 0; voice < NVOICE; ++voice)
            count += trk[part].v[voice].active != 0;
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
        if (phase >= DEMO) {
            uint8_t bytes[64];
            const int received = hw_midi_read(bytes, sizeof bytes);
            for (int i = 0; i < received; ++i) um_byte(bytes[i]);
            if (hw_demo_toggle()) transport_req = song.playing ? 2u : 1u;
        }
        m5_ticks = (uint32_t)((uint64_t)frames * 24000000u / FS);
        fm1_ms = (uint32_t)((uint64_t)frames * 1000u / FS);

        render_started_us = hw_us();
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
        hw_unlock();

        const int32_t *output = &abuf[m5_half * HALF_WORDS];
        for (unsigned i = 0; i < HALF_WORDS; i += 2) {
            const int32_t left = output[i] >> 8, right = output[i + 1] >> 8;
            pcm[i] = left > 32767 ? 32767 : left < -32768 ? -32768 : (int16_t)left;
            pcm[i + 1] = right > 32767 ? 32767 : right < -32768 ? -32768 : (int16_t)right;
            const unsigned peak_l = sample_peak(pcm[i]), peak_r = sample_peak(pcm[i + 1]);
            if (peak_l > stats.peak_l) stats.peak_l = peak_l;
            if (peak_r > stats.peak_r) stats.peak_r = peak_r;
            stats.stereo += pcm[i] != pcm[i + 1];
        }
        if (!first_signal_us && (stats.peak_l > 256 || stats.peak_r > 256))
            first_signal_us = hw_us();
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
            hw_lock();
            transition(phase);
            hw_unlock();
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
            // The first phase counts the start-up of an initially empty DMA ring.
            if (m->errors || (logged != BOOT && m->underruns) ||
                ((logged == EIGHT_NOTES || logged == POLY_CHORD || logged == DEMO) &&
                 (!m->peak_l || !m->peak_r)) || (logged == POLY_CHORD && m->voices != NVOICE))
                result = 1;
            ++logged;
        }
        hw_delay_ms(1);
    }
    printf("Felucca native first_signal_us=%lu\n", (unsigned long)first_signal_us);
    hw_finish(result);
}
