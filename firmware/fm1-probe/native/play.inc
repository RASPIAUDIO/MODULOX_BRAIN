/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdbool.h>

enum { KEY_COUNT = 27, REMOTE_LEASE_MS = 3500, MIN_PRESS_MS = 45 };
static uint32_t remote_buttons, remote_keys, remote_seen;
static uint32_t button_started[NB], key_started[KEY_COUNT];
static uint32_t midi_held[16][4];
static uint16_t pedal_held;
static bool remote_active;
static bool remote_releasing;

static bool browser_midi(unsigned status, unsigned a, unsigned b)
{
    const unsigned channel = status & 15, type = status >> 4;
    const unsigned packet = (status >= 0xf8 ? 15 : type) | status << 8 | a << 16 | b << 24;
    if (!midi_enqueue(packet, 1)) return false;
    if (type == 8 || type == 9) {
        const unsigned bit = 1u << (a % 32);
        if (type == 9 && b) midi_held[channel][a / 32] |= bit;
        else midi_held[channel][a / 32] &= ~bit;
    } else if (type == 11 && a == 64) {
        if (b >= 64) pedal_held |= 1u << channel;
        else pedal_held &= ~(1u << channel);
    } else if (type == 11 && (a == 120 || a == 123)) {
        memset(midi_held[channel], 0, sizeof midi_held[channel]);
    }
    return true;
}

static void release_remote(void)
{
    remote_buttons = remote_keys = 0;
    for (unsigned channel = 0; channel < 16; ++channel) {
        for (unsigned group = 0; group < 4; ++group) {
            while (midi_held[channel][group]) {
                const unsigned key = group * 32 + __builtin_ctz(midi_held[channel][group]);
                if (!browser_midi(0x80 | channel, key, 0)) return;
            }
        }
        if ((pedal_held & (1u << channel)) && !browser_midi(0xb0 | channel, 64, 0)) return;
    }
    remote_active = false;
    remote_releasing = false;
}

static void press_key(uint32_t *mask, uint32_t *started, unsigned index, bool down, uint32_t now)
{
    const uint32_t bit = 1u << index;
    if (down) {
        if (!(*mask & bit)) started[index] = now;
        *mask |= bit;
    } else *mask &= ~bit;
}

static uint32_t minimum_hold(uint32_t mask, const uint32_t *started, unsigned count, uint32_t now)
{
    for (unsigned i = 0; i < count; ++i) {
        if (now - started[i] < MIN_PRESS_MS) mask |= 1u << i;
    }
    return mask;
}

static void panel_input(uint32_t now)
{
    FeluccaEvent input;
    for (unsigned i = 0; i < 24 && hw_next_event(&input); ++i) {
        remote_seen = now;
        remote_active = true;
        switch (input.kind) {
        case 'K': press_key(&remote_buttons, button_started, input.a, input.b, now); break;
        case 'N': press_key(&remote_keys, key_started, input.a, input.b, now); break;
        case 'E': encoder_steps[panel.enc[input.a]] += input.b * panel.dir[input.a]; break;
        case 'V': m5_master = input.a; break;
        case 'J': hw_set_jack(input.a); break;
        case 'S': hw_set_speaker(input.a, input.b); break;
        case 'M':
            hw_lock();
            if (!browser_midi(input.a, input.b, input.c)) midi_in_overflow = 1;
            hw_unlock();
            break;
        case 'R': remote_releasing = true; break;
        }
    }
    if (remote_releasing || (remote_active && now - remote_seen >= REMOTE_LEASE_MS)) {
        remote_releasing = true;
        hw_lock();
        release_remote();
        hw_unlock();
    }

    const uint32_t buttons = minimum_hold(remote_buttons, button_started, NB, now);
    const uint32_t keys = minimum_hold(remote_keys, key_started, KEY_COUNT, now);
    uint32_t matrix = 0;
    for (unsigned label = 0; label < NB; ++label)
        if (buttons & (1u << label)) matrix |= 1u << panel.btn[label];
    panel_pressed |= matrix & ~fm1_in.buttons;
    panel_released |= fm1_in.buttons & ~matrix;
    notes_pressed |= keys & ~fm1_in.notes;
    fm1_in.buttons = matrix;
    fm1_in.notes = keys;
}

static void playable_audio(void)
{
    static int16_t pcm[HALF_WORDS];
    uint64_t frames = 0;
    uint32_t late_blocks = 0;
    hw_audio_start(FS, HALF_FRAMES);
    for (;;) {
        uint8_t bytes[64];
        const int received = hw_midi_read(bytes, sizeof bytes);
        const uint32_t begin = hw_us();
        hw_lock();
        if (hw_demo_toggle()) transport_req = song.playing ? 2u : 1u;
        m5_ticks = (uint32_t)(frames * 24000000u / FS);
        fm1_ms = (uint32_t)(frames * 1000u / FS);
        for (int i = 0; i < received; ++i) um_byte(bytes[i]);
        render_started_us = hw_us();
        rendering = 1;
        fm1_alnk0_irq();
        rendering = 0;
        hw_unlock();
        late_blocks += hw_us() - begin > HALF_FRAMES * 1000000u / FS;

        unsigned peak = 0;
        const int32_t *output = &abuf[m5_half * HALF_WORDS];
        for (unsigned i = 0; i < HALF_WORDS; ++i) {
            const int32_t sample = output[i] >> 8;
            pcm[i] = sample > 32767 ? 32767 : sample < -32768 ? -32768 : (int16_t)sample;
            const unsigned magnitude = (unsigned)(pcm[i] < 0 ? -pcm[i] : pcm[i]);
            if (magnitude > peak) peak = magnitude;
        }
        hw_audio_write(pcm, HALF_FRAMES);
        hw_audio_meter(peak, panel_parallel_blocks, late_blocks);
        m5_half ^= 1u;
        frames += HALF_FRAMES;
    }
}

void felucca_start(uint8_t *flash_image)
{
    nor = flash_image;
    memset(nor, 0xff, NOR_SIZE);
    m5_power_on();
    hw_present();
    if (!hw_start_audio(playable_audio)) {
        hw_finish(1);
        return;
    }
    bool home = false;
    for (;;) {
        hw_lock();
        const uint32_t now = fm1_ms;
        hw_unlock();
        if (!home && (int32_t)(now - m5_boot_ms) >= 0) {
            home = true;
            hw_lock();
            kb_boot_hold = 0;
            hw_unlock();
            lcd_fill(0, 0, 240, 240, T_BG);
            m5_frame();
            hw_present();
            hw_panel_ready();
        }
        if (home) {
            panel_input(now);
            if (now - m5_last_frame >= 30u) {
                m5_last_frame = now;
                m5_frame();
                hw_present();
            } else ui_input();
        }
        hw_delay_ms(1);
    }
}
