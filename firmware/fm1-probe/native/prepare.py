"""Adapt the pinned Felucca research port to the Modulox hardware layer."""

from pathlib import Path
import subprocess
import sys


REVISION = "d187f2fb33564db862219f3c155e629bd8ffd5f2"
root, dest = map(Path, sys.argv[1:3])
experiment = sys.argv[3] if len(sys.argv) > 3 else ""
head = subprocess.check_output(["git", "-C", str(root), "rev-parse", "HEAD"], text=True).strip()
if head != REVISION:
    raise SystemExit(f"Use Felucca research revision {REVISION}")
source = (root / "platforms/m5stack/main/felucca_m5.c").read_text(encoding="utf-8")
license_header, _ = source.split("/* Felucca on", 1)
port = '#include "modulox.h"\n'
prelude = source[source.index("#define FELUCCA_WEB"):source.index("/* the audio task (core 1)")]
clock = "static uint32_t fm1_ticks(void) { return m5_ticks; }"
if prelude.count(clock) != 1:
    raise SystemExit("Unexpected Felucca clock definition")
prelude = prelude.replace(clock, """static uint32_t render_started_us;
static uint8_t rendering;
static uint32_t fm1_ticks(void)
{
    if (hw_on_audio_core() && rendering)
        return m5_ticks + (hw_us() - render_started_us) * FM1_TICKS_PER_US;
    return m5_ticks;
}""")
start = prelude.index("static uint32_t fm1_input_edges(")
stop = prelude.index("static void fm1_input_init", start)
prelude = (
    prelude[:start] + '#ifdef FELUCCA_WEB_PANEL\n#include "panel_input.inc"\n#else\n'
    + prelude[start:stop] + "#endif\n" + prelude[stop:]
)
if experiment:
    from prepare_audio import instrument_audio

    port, prelude = instrument_audio(root, dest.parent, port, prelude, experiment)
dest.write_text(
    license_header + port + prelude
    + '#ifdef FELUCCA_WEB_PANEL\n#include "play.inc"\n#else\n#include "trial.inc"\n#endif\n',
    encoding="utf-8",
)
