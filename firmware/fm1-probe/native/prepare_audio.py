"""Generate the DSP overlay for the pinned Felucca sources."""
import re


def substitute(source, old, new):
    if source.count(old) != 1:
        raise SystemExit(f"Unexpected Felucca audio source: {old}")
    return source.replace(old, new)


def split_effects(fx):
    start = fx.index("static void fx_buses(")
    reverb = fx.index("    uint32_t t_reverb = profile_cycles();", start)
    end = fx.index("/* after the buses:", reverb)
    chorus_delay = fx[start:reverb]
    chorus_delay = substitute(chorus_delay, "fx_buses(", "fx_chorus_delay(")
    chorus_delay = substitute(chorus_delay, "const int32_t *rev_in, int32_t *wet,", "int32_t *wet,")
    chorus_delay = substitute(chorus_delay, "* 6, rt;", "* 6;")
    return (fx[:start] + chorus_delay + "}\n\n"
            + "static void fx_reverb(const int32_t *rev_in, int32_t *wet, uint32_t n)\n{\n    int32_t rt;\n"
            + fx[reverb:end] + '#include "dual_effects.inc"\n\n' + fx[end:])


def split_hall_ends(fx):
    start = fx.index("    hl.ph += HL_LFO;\n")
    body_start = fx.index("    for (k = 0; k < HL_NL; k++) {                       /* the lines' ends */", start)
    end = fx.index("    for (i = 0; i < HL_NC; i++) {\n        int32_t y0 = hl.y[0][i]", body_start)
    ends = ('static __attribute((noinline, section(".iram1.hall_ends"))) void hall_line_ends(void)\n{\n'
            "    int16_t *b = rev_comb;\n    uint32_t k, s, m, d;\n    const int32_t kd = HL_KD(song.g[G_RDAMP]);\n"
            "    hl.ph += HL_LFO;\n" + fx[body_start:end] + '}\n#include "opt_hall.inc"\n\n')
    matrix_end = fx.index("    b = rev_comb;", end)
    if fx[end:matrix_end].count("clamp(") != 8:
        raise SystemExit("Unexpected Felucca HALL matrix")
    fx = fx[:end] + fx[end:matrix_end].replace("clamp(", "hall_clamp(") + fx[matrix_end:]
    fx = fx[:start] + "    uint32_t t_x6 = profile_cycles();\n    hall_ends_here();\n" + fx[end:]
    anchor = "static __attribute__((noinline)) void rev_hall("
    return substitute(fx, anchor, ends + anchor)


def fine_slots(source):
    """The finer slots go through PX / PT, which the opt variant can compile away."""
    source = re.sub(r"profile_x\[(\d+)\] \+= ([^;]+);", r"PX(\1, \2);", source)
    source = re.sub(r"\b(t_x\d+) = profile_cycles\(\)", r"\1 = PT()", source)
    return source.replace("profile_master_start = profile_cycles();", "profile_master_start = PT();")


def instrument_audio(root, directory, port, prelude, label):
    experiment = "fx_pipe_delay" if label == "opt" else label
    def read(name):
        return (root / name).read_text(encoding="utf-8")

    def write(name, source):
        (directory / name).write_text(source, encoding="utf-8")

    host = read("tests/hostsim.c").replace('"../firmware/', '"firmware/')
    voice = read("firmware/src/voice.c")
    fx = read("firmware/src/fx.c")
    render = "e->render(t, v, T_SPREAD(t) > v->side ? SPREAD_BUF(t) : out, n, &m);"
    profiling = experiment != "panel"
    split_fx = experiment in ("fx_split", "fx_pipe", "fx_pipe_delay")
    early = experiment in ("dual_early", "panel") or split_fx
    render_body = render
    if profiling:
        render_body = ("uint32_t t_engine = profile_cycles();\n        " + render
                       + "\n        profile_engine += profile_cycles() - t_engine;")
    if experiment in ("dual", "dual_ref") or early:
        voice = substitute(voice, "static uint32_t track_render(", '#include "dual_voices.inc"\nstatic uint32_t track_render(')
        eligible = "e == &ENG_ANALOG"
        if label == "opt":
            # FM6 has per-voice phase/envelope/feedback, and FELUCCA_CPU2 makes its
            # two temporary operator buses local to each call. e->block runs before publication.
            eligible = ("(e == &ENG_ANALOG"
                        "\n#if FELUCCA_CPU2 && defined(FELUCCA_RV) && (FELUCCA_RV & 512) && defined(OPT_PIPE)"
                        "\n             || e == &ENG_FM6\n#endif\n            )")
        voice = substitute(voice, "    esync_coef(t);",
                           f"    const int batch_voices = {eligible} && !fade && !T_SPREAD(t) && n == CTL;\n    esync_coef(t);")
        early_dispatch = "\n            prepare_voice_job(t, e, n, nr);" if early else ""
        render_body = ("if (batch_voices) {\n            voice_batch.jobs[nr].voice = v;\n"
                       "            voice_batch.jobs[nr].modulation = m;" + early_dispatch + "\n        } else {\n            "
                       + render_body.replace("\n        ", "\n            ") + "\n        }")
        voice = substitute(voice, "    if (T_SPREAD(t))\n        SPREAD_SUM(out, t);",
                           "    if (batch_voices) render_analog_batch(t, e, out, n, nr);\n"
                           "    if (T_SPREAD(t))\n        SPREAD_SUM(out, t);")
    voice = substitute(voice, render, render_body)
    if profiling:
        buses = "fx_buses(send_c, send_d, send_r, wet, n);"
        fx = substitute(fx, "    perf = perf_begin(n);", "    perf = perf_begin(n);\n    uint32_t t_parts = profile_cycles();")
        fx = substitute(fx, "    if (perf)\n        perf_pre(",
                        "    profile_parts += profile_cycles() - t_parts;\n    if (perf)\n        perf_pre(")
        fx = substitute(fx, buses, "uint32_t t_buses = profile_cycles();\n    " + buses
                        + "\n    profile_buses += profile_cycles() - t_buses;")
        fx = substitute(fx, "    rt = song.g[G_RTYPE];\n", "    uint32_t t_reverb = profile_cycles();\n    rt = song.g[G_RTYPE];\n")
        fx = substitute(fx, "        rev_room(rev_in, wet, n);\n}",
                        "        rev_room(rev_in, wet, n);\n    profile_reverb += profile_cycles() - t_reverb;\n}")
        port += f'#define AUDIO_EXPERIMENT "{label}"\n#include "audio_profile.inc"\n'
        # Finer slots: 0 events, 1 master, 2 output tail, 3 part setup, 4 voice setup, 5 parts, 6 HALL ends, 7 HALL matrix.
        voice = substitute(voice, "static uint32_t track_render(track_t *t, int32_t *out, uint32_t n)\n{\n",
                           "static uint32_t track_render(track_t *t, int32_t *out, uint32_t n)\n{\n"
                           "    uint32_t t_x3 = profile_cycles(), t_x4;\n")
        voice = substitute(voice, "        vmod_t m;\n        int32_t env, pitch;\n",
                           "        vmod_t m;\n        int32_t env, pitch;\n"
                           "        if (!i) profile_x[3] += profile_cycles() - t_x3;\n        t_x4 = profile_cycles();\n")
        voice = substitute(voice, "            mod_voice(t, v, &m, v->fine + tune_fine + bend_fine);\n",
                           "            mod_voice(t, v, &m, v->fine + tune_fine + bend_fine);\n"
                           "        profile_x[4] += profile_cycles() - t_x4;\n")
        fx = substitute(fx, "    events_block(n);\n", "    uint32_t t_x0 = profile_cycles();\n    events_block(n);\n"
                        "    profile_x[0] += profile_cycles() - t_x0;\n")
        fx = substitute(fx, "            mix_part(&trk[i], n, &mx[0]);\n", "        {\n            uint32_t t_x5 = profile_cycles();\n"
                        "            mix_part(&trk[i], n, &mx[0]);\n            profile_x[5] += profile_cycles() - t_x5;\n        }\n")
        fx = substitute(fx, "    for (i = 0; i < n; i++) {\n        int32_t l = (((mix_l[i] + wet[i]) >> 2) * mg) >> 10;",
                        "    profile_master_start = profile_cycles();\n"
                        "    for (i = 0; i < n; i++) {\n        int32_t l = (((mix_l[i] + wet[i]) >> 2) * mg) >> 10;")
        fx = substitute(fx, "    hl.ph += HL_LFO;\n", "    hl.ph += HL_LFO;\n    uint32_t t_x6 = profile_cycles();\n")
        fx = substitute(fx, "        int32_t y0 = hl.y[0][i], y1 = hl.y[1][i], y2 = hl.y[2][i], y3 = hl.y[3][i];\n",
                        "        int32_t y0 = hl.y[0][i], y1 = hl.y[1][i], y2 = hl.y[2][i], y3 = hl.y[3][i];\n"
                        "        if (!i) { profile_x[6] += profile_cycles() - t_x6; t_x6 = profile_cycles(); }\n")
        fx = substitute(fx, "    b = rev_comb;\n    for (k = 0; k < HL_NL; k++) {",
                        "    profile_x[7] += profile_cycles() - t_x6;\n    b = rev_comb;\n    for (k = 0; k < HL_NL; k++) {")
        audio = read("firmware/src/audio.c")
        audio = substitute(audio, "    mix_block(out, n);\n", "    mix_block(out, n);\n"
                           "    profile_x[1] += profile_cycles() - profile_master_start;\n    uint32_t t_x2 = profile_cycles();\n")
        audio = substitute(audio, "        out[2u * i + 1u] *= 1 << OUT_SHIFT;\n    }\n",
                           "        out[2u * i + 1u] *= 1 << OUT_SHIFT;\n    }\n    profile_x[2] += profile_cycles() - t_x2;\n")
        if label == "opt":
            audio = substitute(audio, "static void audio_block(",
                               '#ifdef OPT_PIPE\n#include "opt_audio.inc"\n#endif\nstatic void audio_block(')
            audio = substitute(audio, "    mix_block(out, n);\n",
                               "#ifdef OPT_PIPE\n    opt_split_request = 1;\n    mix_block(out, n);\n"
                               "    opt_split_request = 0;\n"
                               "    if (opt_master_filled && opt_master_finish(out)) return;\n"
                               "#else\n    mix_block(out, n);\n#endif\n")
            audio = substitute(audio, "        for (b = 0; b < HALF_FRAMES; b += CTL) {\n",
                               "#ifdef OPT_PIPE\n        { uint32_t t_x10 = profile_cycles(); opt_half_begin();"
                               " profile_x[10] += profile_cycles() - t_x10; }\n#endif\n"
                               "        for (b = 0; b < HALF_FRAMES; b += CTL) {\n"
                               "#ifdef OPT_PIPE\n            opt_last_block = b + CTL >= HALF_FRAMES;\n#endif\n")
            audio = substitute(audio, "            audio_block(o + 2u * b, CTL);\n        }\n",
                               "            audio_block(o + 2u * b, CTL);\n        }\n"
                               "#ifdef OPT_PIPE\n        opt_half_end();\n#endif\n")
        write("bench_audio.inc", fine_slots(audio))
        prelude = substitute(prelude, '"firmware/src/audio.c"', '"bench_audio.inc"')
    if label == "opt":
        fx = split_hall_ends(fx)
        fx = substitute(fx, "    for (i = 0; i < n; i++)\n        send_c[i] = send_d[i] = send_r[i] = mix_l[i] = mix_r[i] = 0;\n",
                        "    uint32_t t_x11 = profile_cycles();\n#if defined(OPT_PIPE) && (FELUCCA_OPT & 2048)\n"
                        "    if (n == CTL) {\n        memset(send_c, 0, CTL * sizeof(int32_t));\n"
                        "        memset(send_d, 0, CTL * sizeof(int32_t));\n        memset(send_r, 0, CTL * sizeof(int32_t));\n"
                        "        memset(mix_l, 0, CTL * sizeof(int32_t));\n        memset(mix_r, 0, CTL * sizeof(int32_t));\n"
                        "    } else\n#endif\n    for (i = 0; i < n; i++)\n"
                        "        send_c[i] = send_d[i] = send_r[i] = mix_l[i] = mix_r[i] = 0;\n"
                        "    profile_x[11] += profile_cycles() - t_x11;\n")
        fx = substitute(fx, "    profile_master_start = profile_cycles();\n",
                        "    profile_master_start = profile_cycles();\n")
        fx = substitute(fx, "    nr = track_render(t, b, n);\n",
                        "    uint32_t t_x13 = profile_cycles();\n    nr = track_render(t, b, n);\n"
                        "    profile_x[13] += profile_cycles() - t_x13;\n")
        fx = substitute(fx, "    for (i = 0; i < NPART; i++)                         /* the LFOs' blocks, part by part (voice.c) */\n"
                        "        track_lfo_end(&trk[i]);\n",
                        "    uint32_t t_x14 = profile_cycles();\n    for (i = 0; i < NPART; i++)\n        track_lfo_end(&trk[i]);\n"
                        "    profile_x[14] += profile_cycles() - t_x14;\n")
        fx = substitute(fx, "static void mix_part(track_t *t, uint32_t n SM_DECL)\n{",
                        "OPT_HOT_FN(mix_part) static void mix_part(track_t *t, uint32_t n SM_DECL)\n{")
        host = substitute(host, '#include "felucca_tables.h"', '#include "opt_hot_data.inc"\n#include "felucca_tables.h"')
        host = substitute(host, '#include "firmware/src/core.h"', '#include "firmware/src/core.h"\n#include "opt_hot_code.inc"')
        fx = substitute(fx, "static void mix_block(",
                        '#ifdef OPT_PIPE\n#include "opt_master.inc"\n#endif\nstatic void mix_block(')
        fx = substitute(fx, "    profile_buses += profile_cycles() - t_buses;\n",
                        "    profile_buses += profile_cycles() - t_buses;\n"
                        "#ifdef OPT_PIPE\n    { const uint32_t master_cycles = job_finish(&job_master); PX(9, master_cycles); }\n#endif\n")
        fx = substitute(fx, "    profile_master_start = profile_cycles();\n",
                        "    profile_master_start = profile_cycles();\n#ifdef OPT_PIPE\n"
                        "    if (opt_split_request && n == CTL) {\n        opt_master_fill(mg);\n"
                        "        opt_master_filled = 1;\n        return;\n    }\n#endif\n")
    if split_fx:
        fx = split_effects(fx)
    if label == "opt":
        fx = substitute(fx, "static void fx_chorus_delay(", "OPT_HOT_FN(fx_chorus_delay) static void fx_chorus_delay(")
        fx = substitute(fx, "static void fx_reverb(", "OPT_HOT_FN(fx_reverb) static void fx_reverb(")
    if experiment in ("fx_pipe", "fx_pipe_delay"):
        port += '#include "fx_handoff.inc"\n'

    if experiment in ("iram", "saw", "kernel", "dual", "dual_ref") or early:
        engines = read("firmware/src/engines.c").replace('"../engines/', '"firmware/engines/')
        analog = read("firmware/engines/src/eng_analog.c")
        if experiment in ("kernel", "dual") or early:
            analog = substitute(analog, "static void analog_render(track_t", '#include "analog_saw.inc"\nstatic void analog_render(track_t')
            analog = substitute(analog, "    else\n        analog_osc(t, v, out, n, m, 0);",
                                "    else if (!t->p[P_E0] && !t->p[P_E3])\n        render_saw_lp(t, v, out, n, m);\n"
                                "    else\n        analog_osc(t, v, out, n, m, 0);")
            if label == "opt":
                analog = substitute(analog, '#include "analog_saw.inc"\n', '#include "analog_saw.inc"\n#include "opt_saw.inc"\n')
                analog = substitute(analog, "        render_saw_lp(t, v, out, n, m);\n", "        render_saw_lp_opt(t, v, out, n, m);\n")
                analog = substitute(analog, "    else\n        analog_osc(t, v, out, n, m, 0);",
                                    "#if defined(FELUCCA_RV) && (FELUCCA_RV & 260) == 260\n"
                                    "    else if (!t->p[P_E0])\n        render_noisy_saw_rv(t, v, out, n, m);\n"
                                    "#endif\n    else\n        analog_osc(t, v, out, n, m, 0);")
        if experiment == "saw":
            start = analog.index("static inline __attribute__((always_inline)) void analog_osc(")
            before, osc = analog[:start], analog[start:]
            osc = substitute(osc, "const vmod_t *m, uint32_t ft)",
                             "const vmod_t *m, uint32_t ft, uint32_t wave, int noise_on, int drive_on)")
            osc = substitute(osc, "uint32_t wave = (uint32_t)p[P_E0], i;", "uint32_t i;")
            osc = substitute(osc, "        if (nz)\n", "        if (noise_on && nz)\n")
            osc = substitute(osc, "        if (drv)\n", "        if (drive_on && drv)\n")
            osc = substitute(osc, "(uint32_t)t->p[P_FTYPE]);", "(uint32_t)t->p[P_FTYPE], t->p[P_E0], 1, 1);")
            osc = substitute(osc, "    else\n        analog_osc(t, v, out, n, m, 0);",
                             "    else if (!t->p[P_E0] && !t->p[P_E3])\n"
                             "        analog_osc(t, v, out, n, m, 0, 0, 0, 1);\n"
                             "    else if (!t->p[P_E0] && !t->p[P_E6])\n"
                             "        analog_osc(t, v, out, n, m, 0, 0, 1, 0);\n"
                             "    else\n        analog_osc(t, v, out, n, m, 0, t->p[P_E0], 1, 1);")
            analog = before + osc
        for symbol in ("analog_render", "analog_render_f", "analog_osc"):
            signature = f"void {symbol}("
            analog = substitute(analog, signature, f'void __attribute((section(".iram1.{symbol}"))) {symbol}(')
        for symbol in ("mix_block", "rev_hall"):
            signature = f"void {symbol}("
            fx = substitute(fx, signature, f'void __attribute((section(".iram1.{symbol}"))) {symbol}(')
        engines = substitute(engines, '"firmware/engines/src/eng_analog.c"', '"bench_analog.inc"')
        host = substitute(host, '"firmware/src/engines.c"', '"bench_engines.inc"')
        write("bench_analog.inc", analog)
        write("bench_engines.inc", engines)
    host = substitute(host, '"firmware/src/voice.c"', '"bench_voice.inc"')
    host = substitute(host, '"firmware/src/fx.c"', '"bench_fx.inc"')
    write("bench_host.inc", host)
    write("bench_voice.inc", fine_slots(voice))
    write("bench_fx.inc", fine_slots(fx))
    prelude = substitute(prelude, '"tests/hostsim.c"', '"bench_host.inc"')
    return port, prelude
