"""Add timers to a disposable copy of the pinned interpreter and benchmark."""

import shutil
import sys
from pathlib import Path


def insert_after(source, marker, statement, *, function=False):
    if source.count(marker) != 1:
        raise ValueError(f"Expected one occurrence of {marker!r}")
    pos = source.index(marker) + len(marker)
    if function:
        pos = source.index(" {\n", pos) + 2
    line = source.rfind("\n", 0, pos) + 1
    indent = " " * (len(source[line:pos]) - len(source[line:pos].lstrip()))
    if function:
        indent += "    "
    addition = f'\n{indent}#[cfg(target_arch = "xtensa")]\n{indent}{statement}'
    return source[:pos] + addition + source[pos:]


out = Path(sys.argv[1])
crates = out / "workspace/crates"
core = crates / "fm1-core/src/lib.rs"
shutil.copyfile(Path(__file__).with_name("timing.rs"), core.with_name("timing.rs"))
source = insert_after(core.read_text(), "use fm1_isa::{DecodeError, Instruction};", "pub mod timing;")
source = insert_after(source, "fn build_block<B: Bus>", "let _timer = crate::timing::BUILD.start();", function=True)
core.write_text(insert_after(source, "fn decode_any(", "let _timer = crate::timing::DECODE.start();", function=True))

machine = crates / "fm1-soc/src/machine.rs"
source = insert_after(machine.read_text(), "fn probe_loop(", "let _timer = fm1_core::timing::PROBE.start();", function=True)
source = insert_after(source, "pub fn run_blocks(", "let _timer = fm1_core::timing::RUN.start();", function=True)
machine.write_text(source + '''
#[cfg(target_arch = "xtensa")]
pub fn report_timing() {
    use fm1_core::timing::{BUILD, DECODE, PROBE, RUN};
    println!("FM1 profile calls/us run={:?} build={:?} decode={:?} loop_probe={:?}",
        RUN.totals(), BUILD.totals(), DECODE.totals(), PROBE.totals());
}
''')

probe = out / "probe/src/lib.rs"
source = probe.read_text()
for mark in ("let elapsed = started.elapsed().as_micros();", "let end_us = started.elapsed().as_micros();"):
    source = insert_after(source, mark, "fm1_soc::machine::report_timing();")
probe.write_text(source)
