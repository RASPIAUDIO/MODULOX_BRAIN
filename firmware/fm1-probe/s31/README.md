# Felucca polyphony bench on the ESP32-S31

**Follow-up measured on the S31, 9 December 2026.** The new comparison includes FM6, the signed SAW transfer table and the noisy SAW kernel. Mask 60 remains available as the historical default. [Results, source changes and reproduction](RESULTS-CODEX.md)

The same bench as on the Modulox Brain 32/16 (see [`../native/README.md`](../native/README.md)), built for the
Espressif ESP32-S31 Function-CoreBoard-1 (RISC-V dual core at 320 MHz, 16 MB flash, 16 MB PSRAM).
It compiles the same generated Felucca 1.8.3 sources and the same `opt` variant.

What differs from the Brain build:

- **No screen and no codec.** The I2S port of the onboard ES8311 (BCLK 53, LRCLK 55, DOUT 56) paces the audio
  blocks, but the codec is left unconfigured and the amplifier (GPIO 57) is held off. Frames are composed in a
  buffer and not sent to a panel.
- **Results on the UART console** (115200 baud), with no A/B updater: the image is flashed directly and stays
  on the board.
- **ESP-IDF 6.1** (commit `fff9895c`) instead of 5.4.1.

## Build and run

```powershell
idf.py -C firmware/fm1-probe/s31 -B build-s31 -D FELUCCA_SOURCE=<Felucca sources at d187f2fb> build
python -m esptool --chip esp32s31 -p <port> write-flash "@flash_args"   # from build-s31
```

`FELUCCA_AUDIO_EXPERIMENT` (default `opt`) and `FELUCCA_OPT` (default 3391: the Brain's 3519 without the
Xtensa-only compiler option) select the variant as on the Brain. `FELUCCA_RV` (default 60) is a bit mask of
the changes specific to this core.

## Results: SAW LEAD, eight voices

| Variant | Brain (S3, 240 MHz) | S31 (320 MHz) | Worst block, S31 |
|---|---:|---:|---:|
| One core, original `-O2` (`profile`) | 38.26% | 30.48% | 1,127 µs |
| `fx_pipe_delay` | 22.74% | 23.13% | 954 µs |
| `opt`, as on the Brain (`FELUCCA_RV=0`) | 17.08% | 13.15% | 455 µs |
| `opt` with the RISC-V changes (`FELUCCA_RV=60`) | n/a | **11.50%** | 405 µs |

Every run sustained eight voices with zero late blocks, I2S underruns, dropped voices or clipping, and
produced the Brain's PCM checksums (`88b70584`, `5d3bcfc3`, `6a5500e5`). The raw log of the last line is
[`../mesures/felucca-opt-s31.log`](../mesures/felucca-opt-s31.log). Each figure comes from a single run; a
repeat of the same image moved the result by about 0.01 point.

Run as on the Brain, the S31 only gains its clock: 17.08% × 240 / 320 = 12.8%, and voice rendering used 12%
more cycles than on the S3. The cause is branches. This RISC-V target has no min/max instructions (no Zbb),
so every saturation is a compare and branch, and the core pays whenever the usual outcome of a branch is the
jump. Reordering them recovered more than the missing cycles.

| `FELUCCA_RV` bit | Change | SAW LEAD after it |
|---:|---|---:|
| 1 | Filter bounds kept out of the fall-through path | 12.84% |
| 4 | SAW/LP kernel in a single pass (`native/opt_saw_rv.inc`), with the sign of soft clip and soft knee folded in by masks instead of branches | 11.76% |
| 8 | Soft knee laid out for a signal above the knee | 11.68% |
| 16 | Filter bounds as one unsigned test | 11.64% |
| 32 | The same test for the eight saturations of the HALL matrix | 11.50% |

Tried and left out: a branch-free filter bound (bit 2, 13.74%: more instructions than the branch it removes),
`-funroll-loops` (helps the Brain's multi-pass kernel, 12.57%, but not the single-pass one, 11.70%), forced
loop alignment, uncompressed instructions, and the one-test bound applied to every `clamp` of the engine
(11.83%).

Not available here: the two cores are already balanced during the parallel phases; what the audio core
still does alone is serial work (events, voice preparation, per-part mixing). The reverb and chorus buffers
are already in internal RAM; only the 128 KiB delay line is in PSRAM, on the worker's side.

The changes are compiled only for RISC-V or under `FELUCCA_RV`, except one: the generator now routes the HALL
matrix saturations through `hall_clamp`, which is the original `clamp` unless bit 32 is set. The Brain image
has not been rebuilt or measured again with it.
