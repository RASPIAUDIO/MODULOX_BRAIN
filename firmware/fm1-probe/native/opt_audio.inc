/* SPDX-License-Identifier: GPL-3.0-only */
/* The worker's master: the block's master stage and the part of audio_block's tail that
 * does not depend on what the next block's events may change. */
static uint32_t opt_master_pos;

OPT_HOT_FN(opt_master_job) static void opt_master_job(void)
{
    int32_t *out = opt_master.out;
#if FELUCCA_OPT & 1024
    enum { STEP = 4 };               /* short steps: the worker goes back to the voices in between */
#else
    enum { STEP = CTL };
#endif
    const uint32_t from = opt_master_pos, to = from + STEP;
    uint32_t i;
    opt_master_render(out, from, to);
    if (!scope_mix)
        for (i = from | 1u; i < to; i += 2u)
            scope_buf[scope_w++ & (SCOPE_N - 1u)] = (int16_t)out[2u * i];
    for (i = 2u * from; i < 2u * to; i++)
        out[i] *= 1 << OUT_SHIFT;
    opt_master_pos = to;
    job_master.again = to < CTL;
}

/* 1: the worker (or the next collection) finishes this block. Only when the rest of
 * audio_block would do nothing but the scope and the scaling: no click sounding or
 * requested, no USB feed, MASTER applied before the master stage. */
static int opt_master_finish(int32_t *out)
{
    opt_master_filled = 0;
    opt_master.out = out;
    if (!opt_last_block && opt_live() && !click_req && clk.env <= 0 && !fx_usb_fixed
#if FELUCCA_UAC
        && !uac.feed
#endif
        ) {
        opt_master_pos = 0;
        job_post(&job_master, opt_master_job);
        return 1;
    }
    opt_master_render(out, 0, CTL);
    return 0;
}
