/* SPDX-License-Identifier: GPL-3.0-only */
/* The master stage reads a copy of the block's mix, so the worker can run it while the audio
 * core already renders the next block. Its state (DC blockers, limiter) is only ever touched
 * by one master at a time, in block order. */
static struct {
    int32_t l[CTL], r[CTL];
#if FELUCCA_OPT & 256
    int32_t wet[CTL], gain;
#endif
    int32_t *out;
} opt_master;

/* The block's mix for the master stage. With & 256 the audio core only copies: the stage scales. */
static inline void opt_master_fill(int32_t mg)
{
#if FELUCCA_OPT & 256
    memcpy(opt_master.l, mix_l, sizeof opt_master.l);
    memcpy(opt_master.r, mix_r, sizeof opt_master.r);
    memcpy(opt_master.wet, wet, sizeof opt_master.wet);
    opt_master.gain = mg;
#else
    for (uint32_t i = 0; i < CTL; i++) {
        opt_master.l[i] = (((mix_l[i] + wet[i]) >> 2) * mg) >> 10;
        opt_master.r[i] = (((mix_r[i] + wet[i]) >> 2) * mg) >> 10;
    }
#endif
}

#if FELUCCA_OPT & 256
#define OPT_MASTER_L(i) ((((opt_master.l[i] + opt_master.wet[i]) >> 2) * mg) >> 10)
#define OPT_MASTER_R(i) ((((opt_master.r[i] + opt_master.wet[i]) >> 2) * mg) >> 10)
#else
#define OPT_MASTER_L(i) opt_master.l[i]
#define OPT_MASTER_R(i) opt_master.r[i]
#endif

/* Samples [from, to) of the block: the state is carried from one call to the next. */
static __attribute((noinline, section(".iram1.opt_master"))) void opt_master_render(int32_t *out, uint32_t from, uint32_t to)
{
    uint32_t i;
#if FELUCCA_OPT & 256
    const int32_t mg = opt_master.gain;
#endif
#if FELUCCA_OPT & 8
    if (!fx_lowcut) {
        /* master_out with its state in registers: the same steps in the same order. */
        int32_t dcl = dc_l, dcr = dc_r, el = dce_l, er = dce_r, env = lim_env;
        for (i = from; i < to; i++) {
            int32_t l = OPT_MASTER_L(i), r = OPT_MASTER_R(i), d, al, ar, a;
            el += l * 64 - dcl;
            d = el >> 12;
            el -= d * 4096;
            dcl += d;
            l -= (dcl + 32) >> 6;
            er += r * 64 - dcr;
            d = er >> 12;
            er -= d * 4096;
            dcr += d;
            r -= (dcr + 32) >> 6;
            al = l < 0 ? -l : l;
            ar = r < 0 ? -r : r;
            a = al > ar ? al : ar;
            if (a > env)
                env += (a - env) >> 2;
            else if (env > LIM_T)
                env -= ((env - LIM_T) >> 12) + 1;
            if (env > LIM_T) {
                int32_t g = (int32_t)(((uint32_t)LIM_T << 15) / (uint32_t)env);
                l = ((l >> 4) * g) >> 11;
                r = ((r >> 4) * g) >> 11;
            }
            out[2u * i] = softclip(l);
            out[2u * i + 1u] = softclip(r);
        }
        dc_l = dcl; dc_r = dcr; dce_l = el; dce_r = er; lim_env = env;
        return;
    }
#endif
    for (i = from; i < to; i++) {
        int32_t l = OPT_MASTER_L(i), r = OPT_MASTER_R(i);
        master_out(&l, &r);
        out[2u * i] = l;
        out[2u * i + 1u] = r;
    }
}
