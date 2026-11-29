#!/usr/bin/env bash
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
revision=4b7c61b5d300002189cbc4fe73ff98dddc7e586c
toolchain=1.100.1
rom_sha=c0ce0f338d1de1bdc6efbef1591779a2a42c1ab7d759d3c6ae8ae63a7dd34cfd
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
source_dir="$work/esp32sim"

git init -q "$source_dir"
git -C "$source_dir" remote add origin https://github.com/mikroverk/esp32sim.git
git -C "$source_dir" sparse-checkout set cli emu-core esp-periph esp-soc esp32 esp32c3 esp32c6 esp32p4 esp32s3 esp32s31 riscv-rv32 tools wasm wasm-jit web xtensa-lx7
git -C "$source_dir" fetch --depth=1 --filter=blob:none origin "$revision"
git -C "$source_dir" checkout --detach FETCH_HEAD
git -C "$source_dir" apply "$here/esp32sim.patch"
cp "$here/modulox.rs" "$source_dir/esp32s3/src/board/modulox.rs"
cp "$here/wasm-modulox.rs" "$source_dir/wasm/src/modulox.rs"

rom=${1:-"$work/rom/esp32s3_rev0_rom.elf"}
if [[ $# == 0 ]]; then
  "$source_dir/tools/fetch-rom-elfs.sh" "$work/rom"
fi
printf '%s  %s\n' "$rom_sha" "$rom" | sha256sum --check

dist="$here/../dist"
target_dir=${CARGO_TARGET_DIR:-"$work/target"}
rustup toolchain install "$toolchain" --profile minimal --target wasm32-unknown-unknown
(
  cd "$source_dir"
  CARGO_TARGET_DIR="$target_dir" CARGO_PROFILE_RELEASE_DEBUG=0 RUSTFLAGS=-Cllvm-args=-inline-threshold=2000 \
    cargo "+$toolchain" build --release --locked --target wasm32-unknown-unknown -p esp32sim-wasm
)
cp "$target_dir/wasm32-unknown-unknown/release/esp32sim_wasm.wasm" "$dist/modulox-emulator.wasm"
cp "$source_dir/web/wasm/jit.mjs" "$dist/modulox-emulator-jit.mjs"
cp "$rom" "$dist/modulox-emulator-rom.bin"
