/* SPDX-License-Identifier: GPL-3.0-only */
#include "esp_rom_crc.h"

static uint32_t profile_parts, profile_engine, profile_buses, profile_reverb;
#ifdef FELUCCA_DUAL_VOICES
static uint32_t profile_worker, profile_worker_voices, profile_dispatches;
#endif

static inline uint32_t profile_cycles(void)
{
    uint32_t cycles;
    __asm__ volatile("rsr.ccount %0" : "=a"(cycles) :: "memory");
    return cycles;
}
