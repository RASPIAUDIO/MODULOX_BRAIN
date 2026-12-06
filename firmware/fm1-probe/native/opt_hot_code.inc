/* SPDX-License-Identifier: GPL-3.0-only */
/* Declarations ahead of the upstream definitions: each takes its section from here. */
#if defined(FELUCCA_OPT) && (FELUCCA_OPT & 32)
static int mod_begin(track_t *t) OPT_HOT_FN(mod_begin);
static void mod_end(track_t *t) OPT_HOT_FN(mod_end);
static void track_lfo_adv(track_t *t) OPT_HOT_FN(track_lfo_adv);
static void track_lfo_end(track_t *t) OPT_HOT_FN(track_lfo_end);
static void esync_coef(track_t *t) OPT_HOT_FN(esync_coef);
static int32_t env_tick(track_t *t, voice_t *v) OPT_HOT_FN(env_tick);
static uint32_t track_render(track_t *t, int32_t *out, uint32_t n) OPT_HOT_FN(track_render);
static void slicer_track(const track_t *t, int32_t *b, uint32_t n) OPT_HOT_FN(slicer_track);
static int slicer_busy(const track_t *t) OPT_HOT_FN(slicer_busy);
static void track_dist(track_t *t, int32_t *b, uint32_t n) OPT_HOT_FN(track_dist);
static void rev_side_mix(int32_t *l, int32_t *r, uint32_t n) OPT_HOT_FN(rev_side_mix);
static void events_block(uint32_t n) OPT_HOT_FN(events_block);
static int perf_begin(uint32_t n) OPT_HOT_FN(perf_begin);
static void click_render(int32_t *out, uint32_t n) OPT_HOT_FN(click_render);
static void audio_block(int32_t *out, uint32_t n) OPT_HOT_FN(audio_block);
static uint32_t shed_check(uint32_t all) OPT_HOT_FN(shed_check);
void fm1_alnk0_irq(void) OPT_HOT_FN(fm1_alnk0_irq);
#endif
