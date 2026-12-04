"""Generate the DSP overlay for the pinned Felucca sources."""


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


def instrument_audio(root, directory, port, prelude, experiment):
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
        voice = substitute(voice, "    esync_coef(t);", "    const int batch_analog = e == &ENG_ANALOG && !fade && !T_SPREAD(t) && n == CTL;\n    esync_coef(t);")
        early_dispatch = "\n            prepare_voice_job(t, e, n, nr);" if early else ""
        render_body = ("if (batch_analog) {\n            voice_batch.jobs[nr].voice = v;\n"
                       "            voice_batch.jobs[nr].modulation = m;" + early_dispatch + "\n        } else {\n            "
                       + render_body.replace("\n        ", "\n            ") + "\n        }")
        voice = substitute(voice, "    if (T_SPREAD(t))\n        SPREAD_SUM(out, t);",
                           "    if (batch_analog) render_analog_batch(t, e, out, n, nr);\n"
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
        port += f'#define AUDIO_EXPERIMENT "{experiment}"\n#include "audio_profile.inc"\n'
    if split_fx:
        fx = split_effects(fx)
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
    write("bench_voice.inc", voice)
    write("bench_fx.inc", fx)
    prelude = substitute(prelude, '"tests/hostsim.c"', '"bench_host.inc"')
    return port, prelude
