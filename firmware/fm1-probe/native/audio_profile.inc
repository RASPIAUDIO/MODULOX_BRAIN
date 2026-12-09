/* SPDX-License-Identifier: GPL-3.0-only */
#include "esp_rom_crc.h"
#include <stdbool.h>

static uint32_t profile_parts, profile_engine, profile_buses, profile_reverb;
enum { PROFILE_SLOTS = 16 };
static uint32_t profile_x[PROFILE_SLOTS], profile_master_start;
#ifdef FELUCCA_DUAL_VOICES
static uint32_t profile_worker, profile_worker_voices, profile_dispatches;
#endif
#ifdef FELUCCA_FX_SPLIT
static uint32_t profile_fx_worker, profile_fx_wait, profile_fx_dispatches;
#endif

#ifdef __XTENSA__
static inline uint32_t profile_cycles(void)
{
    uint32_t cycles;
    __asm__ volatile("rsr.ccount %0" : "=a"(cycles) :: "memory");
    return cycles;
}
#else
/* RISC-V (ESP32-S31): what esp_cpu_get_cycle_count() reads; its header defines HZ, which Felucca uses. */
static inline uint32_t profile_cycles(void)
{
    uint32_t cycles;
    __asm__ volatile("csrr %0, cycle" : "=r"(cycles));
    return cycles;
}
#endif

/* The finer slots (profile_x) cost about a quarter of a percent of a block themselves:
 * the opt variant only keeps them with FELUCCA_OPT & 512. */
#if defined(FELUCCA_OPT) && !(FELUCCA_OPT & 512)
#define PX(slot, value) ((void)0)
#define PT() 0u
#else
#define PX(slot, value) (profile_x[slot] += (value))
#define PT() profile_cycles()
#endif
