# Handover: Felucca bench on the ESP32-S31

**Follow-up measured on the S31, 9 December 2026.** The new comparison includes FM6, the signed SAW transfer table and the noisy SAW kernel. Mask 60 remains available as the historical default. [Results, source changes and reproduction](RESULTS-CODEX.md)

For whoever picks this up next. Results and build instructions are in [`README.md`](README.md); this note
is what the README does not say: how the measurements were actually run, where the time goes now, what was
already tried, and what looks worth trying.

## Goal

Lower the audio core's load on eight-voice SAW LEAD on the ESP32-S31, without changing the sound.
Current best: **11.50%** (`opt`, `FELUCCA_RV=60`). The Brain (S3) reference is 17.08%.

The rules are the same as on the Brain:

- **Metric**: `steady_render_us` / duration of `steady_frames`, on the `saw_lead_1_8` phase
  (`Felucca polyphony phase=saw_lead_1_8 ...`). It is the audio core's (core 1) render time only.
- **The PCM must stay bit-exact**: `pcm_crc` must be `88b70584` (soft_pad_1_8), `5d3bcfc3` (saw_lead_1_8),
  `6a5500e5` (saw_lead_2_8). A change that moves a checksum is not an optimization here.
- **A valid run** ends with `FM1 probe result=0` and has `late=0 underruns=0 shed=0 held_min=8 clips=0`.

## Setup that works

- Board: ESP32-S31 Function-CoreBoard-1, chip revision v0.0, on **COM21** (CP210x UART, 115200 baud).
  It currently holds a bench image, not its original firmware (no backup was taken, on the owner's request).
- Toolchain: `C:\Espressif\frameworks\esp-idf-v6.1` (commit `fff9895c`), Python env
  `C:\Espressif\python_env\idf6.1_py3.12_env`, `IDF_TOOLS_PATH=C:\Espressif`. Drive C: is nearly full:
  point `TEMP`/`TMP` and the build directory at F:.
- Felucca sources: `F:\codex_projects\.felucca-upstream` at `d187f2fb`, with `build/gen` generated.
- **Run `idf.py` from PowerShell.** From Git Bash the ESP-IDF export fails ("MSys/Mingw is not supported").
- Helper scripts, outside the repo, in `F:\Claude\modulox\s31bench`:
  - `build.ps1 -Variant opt -Tag x -Opt 3391 -Rv 60 -Flags "..."` builds into `build-opt<Tag>`.
  - `run.py <build tag> <label>` flashes that build and captures the console to `run-<label>-<time>.log`.
  - `stats.py <log>` prints one line per phase. It reads `clock_mhz` from the log; the Brain's
    `s3bench/stats.py` assumes 240 MHz and overstates every cycle-based column on the S31 by 4/3.
  - `sweep.ps1 "label|rv|flags" ...` does build, run and stats for a list of configurations
    (`$env:FOPT` overrides `FELUCCA_OPT`).
  - All earlier logs are there (`run-*.log`, `sweep*.txt`).
- One build plus run takes two to four minutes; the bench itself runs about 45 seconds.
- Repeating the same image moves SAW LEAD by about 0.01 point. Differences below 0.05 are not noise, but
  see the next section before trusting them.

## What this core is sensitive to

- **Branch direction.** The target is `rv32imafc` plus `xesploop` and `xespv`: no Zbb, so no min/max, and
  every saturation is a compare and branch. A branch whose usual outcome is the jump costs a lot; most of
  the gain so far came from making the usual case the fall-through. Read the disassembly
  (`riscv32-esp-elf-objdump -d --disassemble=<function>`) rather than trusting `__builtin_expect`: in the
  inlined filter bounds GCC ignored the hint until the test was rewritten as one unsigned range check.
- **Data-dependent sign branches** (`x < 0 ? -y : y`) are mispredicted about every other sample: fold the
  sign with masks (`(y ^ s) - s`).
- **Code layout.** Unrelated flags move unrelated phases: SOFT PAD went from 12.85% to 13.39% across builds
  that did not touch its code path. Judge a change on SAW LEAD and on the `engine_sum`, `hall`, `parts`
  columns together, and re-measure the previous best in the same session.
- **Branch-free is not automatically better.** A mask-based bound was slower (13.74%) than the well-placed
  branch.

## Where the time goes at 11.50%

Percent of wall time, audio core, SAW LEAD (from `FELUCCA_OPT=3903`, which enables the fine counters and
costs about 0.25 point itself):

| Audio core | % | Worker (core 0) | % |
|---|---:|---|---:|
| Its four voices | 5.1 | Its four voices | 5.0 |
| Voice preparation (`x_3`, `x_4`) | 1.15 | Chorus and delay | 1.37 |
| Per-part mixing (rest of `mix_part`) | 1.1 | HALL line ends (`x_8`) | 1.16 |
| HALL from the matrix on | 1.9 | Master of the previous block (`x_9`) | 1.63 |
| Events, buffer clearing | 0.6 | | |
| Master of the last block of each half (`x_1`) | 0.4 | | |
| Remainder | ~1.2 | | |

The parallel phases are already balanced: voices are claimed one at a time by whichever core is free
(4/4 in practice), and HALL on the audio core overlaps chorus and delay on the worker. What remains on the
audio core alone is serial.

## Already tried

| Change | SAW LEAD | Kept |
|---|---:|---|
| `opt` as on the Brain (`FELUCCA_RV=0`) | 13.15% | baseline |
| Filter bounds out of the fall-through path (bit 1) | 12.84% | superseded by bit 16 |
| Mask-based, branch-free filter bounds (bit 2) | 13.74% | no |
| Single-pass kernel `native/opt_saw_rv.inc` (bit 4) | 11.76% | yes |
| Soft knee laid out for a signal above the knee (bit 8) | 11.68% | yes |
| Filter bounds as one unsigned test (bit 16) | 11.64% | yes |
| Same test for the HALL matrix (bit 32) | 11.50% | yes |
| Same test for every `clamp` in the engine | 11.83% | no |
| `-funroll-loops` | 12.57% with the old kernel, 11.70% with the new one | no |
| `-falign-loops=4 -falign-jumps=4 -falign-functions=4` | no gain | no |
| No compressed instructions (`-march` without `c`) | worse | no |
| Moving effect buffers out of PSRAM | not applicable: reverb and chorus are already internal; the 128 KiB delay line does not fit and runs on the worker | |
| CORDIC peripheral | not applicable: no sine in this path, and it would not be bit-exact | |

## Not tried yet

In rough order of expected return:

1. **PIE (`xespv`) across voices.** The filter is recursive, so time cannot be vectorized, but several
   voices can be computed in one vector register. The largest potential gain and the most work. Check first
   which core has PIE on the S31: one source says core 1 only, which is the audio core; I did not verify it.
   If so, the audio core should then take more voices than the worker.
2. **The rest of HALL** (1.9 points): only the eight matrix saturations were touched. `hall_ap` and the
   write-back into the lines have not been read in disassembly. The matrix loop is independent per sample
   index, so it could also be split between the cores.
3. **Voice preparation and per-part mixing** (about 2.2 points, serial): not examined for branch layout,
   and candidates for being handed to the worker.
4. **The single-pass kernel still spills one mix coefficient to the stack** inside the inner loop, and the
   rare wrap-sample path duplicates the whole body. A simpler run-length loop may free a register.
5. **The last block's master** (0.4 point) runs on the audio core because its output is needed for the I2S
   write. The two cores could step through it from opposite ends.
6. **Profile-guided or link-time optimization** for the Felucca unit.

## Open points

- **The Brain image has not been rebuilt** with these sources. Everything RISC-specific is behind
  `FELUCCA_RV` or `#ifndef __XTENSA__`, except that `prepare_audio.py` now routes the HALL matrix
  saturations through `hall_clamp` (the original `clamp` unless bit 32 is set). Rebuild and re-measure on
  the Brain before merging into `codex/felucca-native`.
- **The comparison with the Brain is not like for like**: on the S31 nothing is sent to a screen and the
  codec is not driven.
- **Only SAW LEAD was optimized.** SOFT PAD (12.87%) goes through the general ANALOG renderer, which has
  the same branch patterns and none of these changes. The FM engine has not been measured at all.
