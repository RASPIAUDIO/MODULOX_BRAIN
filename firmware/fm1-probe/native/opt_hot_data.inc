/* SPDX-License-Identifier: GPL-3.0-only */
/* What every audio block runs or reads goes to internal RAM: the flash cache is shared with
 * the interface's code, so a block otherwise pays for whatever the screen just evicted. */
#if defined(FELUCCA_OPT) && (FELUCCA_OPT & 32)
#define OPT_HOT_FN(name) __attribute((section(".iram1.hot_" #name)))
#define OPT_HOT_DATA(name) __attribute((section(".dram1.hot_" #name)))
static const int16_t SINE[1025] OPT_HOT_DATA(SINE);
static const uint32_t PITCH_OCT[192] OPT_HOT_DATA(PITCH_OCT);
static const uint32_t ENV_LIN[128] OPT_HOT_DATA(ENV_LIN);
static const uint16_t SVF_G[128] OPT_HOT_DATA(SVF_G);
static const uint16_t LEVEL_Q12[128] OPT_HOT_DATA(LEVEL_Q12);
static const int16_t TANH_Q15[257] OPT_HOT_DATA(TANH_Q15);
#else
#define OPT_HOT_FN(name)
#endif
