"""Specialize hot plain XIP blocks in the temporary benchmark application."""

import os
import re
import subprocess
import sys
from pathlib import Path


def replace(source, old, new):
    if source.count(old) != 1:
        raise ValueError(f"Unexpected pinned source at {old!r}")
    return source.replace(old, new)


ROOT = Path(sys.argv[1])
CORE = ROOT / "workspace/crates/fm1-core/src/lib.rs"
SOC = ROOT / "workspace/crates/fm1-soc/src/machine.rs"
PROBE = ROOT / "probe/src/lib.rs"
ENTRY = "            let limit = if stretch { bound } else { budget };"


def train():
    original = {p: p.read_text() for p in (CORE, SOC, PROBE)}
    trace = CORE.with_name("block_trace.rs")
    trace.write_bytes(Path(__file__).with_name(trace.name).read_bytes())
    try:
        CORE.write_text(replace(original[CORE], ENTRY, ENTRY + """
            if !careful && !outside && (0x02000000..0x04000000).contains(&pc) {
                block_trace::visit(pc, &self.bops[start as usize..(start + len) as usize]);
            }""") + "\npub mod block_trace;\n")
        SOC.write_text(original[SOC] + "\npub use fm1_core::block_trace;\n")
        source = replace(original[PROBE], "        let mut audio = Audio::default();",
                         "        if matches!(*phase, \"chord\" | \"eight_notes\") { fm1_soc::machine::block_trace::start(); }\n        let mut audio = Audio::default();")
        PROBE.write_text(replace(source, "        let lcd = &machine.soc.lcd;",
                                 "        if matches!(*phase, \"chord\" | \"eight_notes\") { fm1_soc::machine::block_trace::finish(); }\n        let lcd = &machine.soc.lcd;"))
        with (ROOT / "block-trace.log").open("w") as log:
            subprocess.run(["cargo", "run", "--release", "--manifest-path", str(ROOT / "probe/Cargo.toml"),
                            "--", os.environ["FM1_PACKAGE"]], stdout=log, check=True)
    finally:
        for path, source in original.items():
            path.write_text(source)
        trace.unlink()


# Only straight-line arithmetic, ordinary load/store instructions and a final
# branch are eligible. The generated code calls the pinned core's semantics.
PLAIN = set("Mov MovI Alu3 Alu3I Alu2 Alu2I A4 AddRI ShlI SarI MinMax Ext BitExt BitIns "
            "LdBu LdW LdWSp StW StWSp LdIdx StIdx LdPost StPost MemA4 RFromSp".split())
BRANCH = {"BrR", "BrI", "BrINe", "BrIEq", "DecBr", "BitBr", "Goto"}


def parse_op(field, last):
    match = re.fullmatch(r"([246]) (\w+) \{ (.+) \}", field)
    if not match:
        return None
    width, name, args = match.groups()
    if name not in PLAIN and not (last and name in BRANCH):
        return None
    fields = []
    for arg in args.split(", "):
        key, value = arg.split(": ")
        if not re.fullmatch("[a-z]+", key):
            raise ValueError(arg)
        if key in ("op", "cond") and re.fullmatch("[A-Za-z]+", value):
            value = ("Op::" if key == "op" else "Cond::") + value
        elif not re.fullmatch(r"-?\d+|true|false", value):
            return None
        fields.append(f"{key}: {value}")
    return int(width), "Fast::" + name + " { " + ", ".join(fields) + " }"


def generate(limit):
    checks, bodies = [], []
    for line in (ROOT / "block-trace.log").read_text().splitlines():
        if not line.startswith("NATIVE "):
            continue
        header, *fields = line.split("|")
        pc = int(header.split()[1], 16)
        ops = [parse_op(col, i == len(fields) - 1) for i, col in enumerate(fields)]
        if len(ops) < 2 or not all(ops):
            continue
        tag = len(checks) + 1
        patterns, code = [], []
        at = pc
        for i, (width, fast) in enumerate(ops):
            patterns.append(f"BOp {{ fast: {fast}, len: {width}, careful: false, pair_head: false, glue: false }}")
            code.append(f"if {'extra && ' if i == 0 else ''}bus.0.tick() {{ return ({i}, {at}, true); }}")
            at += width
            call = f"cpu.exec_fast(&mut bus, {fast}, {at})"
            code.append(f"({i + 1}, {call}.unwrap_or({at}), false)" if i + 1 == len(ops) else f"let _ = {call};")
        checks.append(f"{pc} if matches!(ops, [{', '.join(patterns)}]) => {tag},")
        bodies.append(f"{tag} => {{\n" + "\n".join(code) + "\n},")
        if tag == limit:
            break
    if not checks:
        raise ValueError("No compatible blocks found")
    CORE.with_name("native_blocks.rs").write_text(
        "use super::*;\npub(super) fn classify(pc: u32, ops: &[BOp]) -> u8 { match pc {\n"
        + "\n".join(checks) + "\n_ => 0,\n}}\n"
        + "#[inline(never)]\npub(super) fn run(tag:u8, cpu:&mut Cpu, bus:&mut dyn Bus, extra:bool) -> (u32,u32,bool) {\n"
        + "let mut bus = native_bus::NativeBus(bus);\nmatch tag {\n"
        + "\n".join(bodies) + '\n_ => unreachable!("uncached native block"),\n}}\n')
    return len(checks)


def install():
    source = replace(CORE.read_text(), "struct Block {", "struct Block {\n    native: u8,")
    source = replace(source, "pub insn_count: u64,", "pub insn_count: u64,\n    pub native_steps: u32,")
    source = replace(source, "self.blocks.push(Block { pc, start,", """let native = if xip {
            native_blocks::classify(pc, &self.bops[start as usize..])
        } else { 0 };
        self.blocks.push(Block { native, pc, start,""")
    source = replace(source, ENTRY, ENTRY + """
            if !STRETCH && !COST && !careful && !outside && budget - n >= len {
                let tag = self.blocks[id].native;
                if tag != 0 {
                    let (ran, next, due) = native_blocks::run(tag, self, bus, n != 0);
                    self.native_steps = self.native_steps.wrapping_add(ran);
                    n += ran;
                    pc = next;
                    if due {
                        sync!();
                        return Ok((n, true));
                    }
                    continue;
                }
            }""")
    wrapper = CORE.with_name("native_bus.rs")
    wrapper.write_bytes(Path(__file__).with_name(wrapper.name).read_bytes())
    CORE.write_text(source + "\nmod native_bus;\nmod native_blocks;\n")
    mark = "        let end_us = started.elapsed().as_micros();"
    PROBE.write_text(replace(PROBE.read_text(), mark, mark + """
        println!("FM1 native guest_ms={stop_ms} steps={}", u64::from(machine.cpu.native_steps)
            + machine.cpu1.as_ref().map_or(0, |cpu| u64::from(cpu.native_steps)));"""))


def checkpoints(log):
    fields = ("guest_ms", "guest_cycles", "lcd", "lcd_hash", "frames", "peak_l", "peak_r", "different", "pcm_hash")
    rows = []
    midi_phase = None
    for line in log.read_text().splitlines():
        if line.startswith("FM1 midi phase="):
            midi_phase = line
        elif line.startswith("FM1 probe guest_ms="):
            values = dict(item.split("=", 1) for item in line.split()[2:])
            rows.append((midi_phase, *(values[name] for name in fields)))
            midi_phase = None
    return rows


if sys.argv[2] == "verify":
    baseline = checkpoints(ROOT / "block-trace.log")
    expected = 6 if os.environ.get("FM1_PROBE_SCENARIO") == "midi8" else 9
    if len(baseline) != expected or baseline != checkpoints(ROOT / "native-reference.log"):
        raise ValueError("Native blocks changed a guest checkpoint")
else:
    limit = int(sys.argv[2])
    if not 1 <= limit <= 255:
        raise ValueError("FM1_NATIVE_BLOCKS must be between 1 and 255")
    train()
    print(f"Specializing {generate(limit)} guest blocks", flush=True)
    install()
