#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 2 ]]; then
    printf 'Usage: %s <fresh fm1-emu checkout at pinned revision> <scratch output directory>\n' "$0" >&2
    exit 2
fi

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
upstream=$(cd -- "$1" && pwd)
revision=364138f70a030d95d2003dbf16f5d191ffaffe01
test "$(git -C "$upstream" rev-parse HEAD)" = "$revision"
mkdir -p "$2"
out=$(cd -- "$2" && pwd)
test ! -e "$out/workspace"
mkdir "$out/workspace"
git -C "$upstream" archive "$revision" Cargo.toml Cargo.lock crates | tar -xf - -C "$out/workspace"

workspace="$out/workspace"
isa="$workspace/crates/fm1-isa"
mkdir "$isa/examples"
cp "$here/export_isa.rs" "$isa/examples/export_isa.rs"
cargo run --manifest-path "$workspace/Cargo.toml" --locked --release -p fm1-isa --example export_isa > "$out/isa.dat"
python3 - "$isa" "$workspace/crates/fm1-core/src/lib.rs" "$out/isa.dat" "$here/packed_isa.rs" <<'PY'
import pathlib
import sys
import zlib

isa, core, raw, implementation = map(pathlib.Path, sys.argv[1:])
(isa / "src/isa.zlib").write_bytes(zlib.compress(raw.read_bytes(), 9))
(isa / "src/generated_isa.rs").write_bytes(implementation.read_bytes())
module = isa / "src/lib.rs"
source = module.read_text()
source = source.replace("pub use generated_isa::ISA;", "")
source = source.replace("generated_isa::ISA", "generated_isa::isa()")
source = source.replace("for e in generated_isa::isa() {", "for e in generated_isa::candidates(win as u8) {", 1)
module.write_text(source)
with (isa / "Cargo.toml").open("a") as out:
    out.write('\n[dependencies]\nminiz_oxide = "=0.8.9"\n')

# The desktop core's cache layout uses more than 30 MiB per guest CPU.
# The indices already verify PC tags and invalidate overwritten RAM code.
source = core.read_text()
for old, new in [
    ("const ICACHE_BITS: u32 = 18;", "const ICACHE_BITS: u32 = 14;"),
    ("const ICACHE_RAM_BITS: u32 = 16;", "const ICACHE_RAM_BITS: u32 = 12;"),
    ("if self.bops.len() > 1 << 22 {", "if self.bops.len() > 1 << 15 {"),
]:
    assert source.count(old) == 1, old
    source = source.replace(old, new)
core.write_text(source)
PY

if [[ ${FM1_STACK_COUNTER:-0} == 1 ]]; then
    cp "$here/stack_counter.rs" "$workspace/crates/fm1-core/src/"
    python3 - "$workspace/crates" <<'PY'
from pathlib import Path
import sys

crates = Path(sys.argv[1])
core = crates / "fm1-core/src/lib.rs"
source = core.read_text()
hooks = {
    "pub trait Bus {": """mod stack_counter;

pub trait Bus {
    /// True for a plain data word whose intermediate stores have no observable effect.
    fn ordinary_counter_word(&self, _address: u32) -> bool { false }
""",
    "            let limit = if stretch { bound } else { budget };": """            if !STRETCH && !COST && !careful && !outside && len == 3 && budget - n >= 6 {
                let extra = u64::from(n != 0);
                if let Some((ticks, next)) = stack_counter::run(self, bus, pc, start, budget - n, extra) {
                    n += ticks;
                    bus.add_ticks(u64::from(ticks) - 1 + extra);
                    pc = next;
                    continue;
                }
            }
            let limit = if stretch { bound } else { budget };"""
}
for old, new in hooks.items():
    assert source.count(old) == 1, old
    source = source.replace(old, new)
core.write_text(source)
soc = crates / "fm1-soc/src/lib.rs"
source = soc.read_text()
marker = "impl Bus for Soc {"
assert source.count(marker) == 1
soc.write_text(source.replace(marker, marker + """
    fn ordinary_counter_word(&self, address: u32) -> bool {
        let offset = address.wrapping_sub(RAM_BASE);
        address & 3 == 0 && u64::from(offset) + 4 <= self.ram.len() as u64 && !self.ram.is_code(offset)
    }
"""))
PY
fi

mkdir "$out/probe"
cp -r "$here/../src" "$out/probe/src"
sed "s|{ git = .* }|{ path = \"$workspace/crates/fm1-soc\" }|" "$here/../Cargo.toml" > "$out/probe/Cargo.toml"
if [[ ${FM1_NATIVE_BLOCKS:-0} != 0 ]]; then
    python3 "$here/native_blocks.py" "$out" "$FM1_NATIVE_BLOCKS"
fi
if [[ ${FM1_PROFILE:-0} == 1 ]]; then
    python3 "$here/profile.py" "$out"
fi
cargo run --manifest-path "$out/probe/Cargo.toml" --release -- "${FM1_PACKAGE:?Set FM1_PACKAGE to the official package}" | tee "$out/native-reference.log"
if [[ ${FM1_NATIVE_BLOCKS:-0} != 0 ]]; then
    python3 "$here/native_blocks.py" "$out" verify
fi
CARGO_PROFILE_RELEASE_OPT_LEVEL=s cargo "+${FM1_RUST_TOOLCHAIN:-esp}" build \
    --manifest-path "$out/probe/Cargo.toml" --release --lib \
    --target xtensa-esp32s3-espidf -Zbuild-std=std,panic_abort
