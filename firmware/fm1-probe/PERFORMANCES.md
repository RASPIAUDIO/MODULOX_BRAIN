# FM‑1 emulation on the Modulox ESP32‑S3

The goal is to import an original FM‑1 `.fwsc` package and play it directly on the Modulox. FM‑1 firmware contains Pi32v2 code, while the Brain uses an Xtensa ESP32‑S3. The emulator has to execute the Pi32v2 instructions and reproduce the peripherals the firmware expects, including the DAC, display, and MIDI inputs. [Pinned fm1-emu reference](https://github.com/joakimeriksson/fm1-emu/tree/364138f70a030d95d2003dbf16f5d191ffaffe01)

<a name="où-la-vitesse-bloque"></a>

## Emulation bottleneck

The target is the ESP32‑S3 used in the test Modulox. Felucca 1.8.4 produces the expected note and chord directly on the board. With a 60 MHz guest clock, the three front-panel key presses took about 113 seconds of wall time for each second of chord audio. At 40 MHz, the eight-note MIDI chord from Claude’s test took **161.13 seconds to render two seconds of audio**, or 80.6 times the real-time budget. All six phases matched the PC reference at 40 MHz, including 88,192 stereo frames, the PCM checksum `05a46ede`, and one flagged half-buffer during the chord. The Modulox returned to the original Brain build. Timing includes computations on the S3 and reporting at checkpoints. [Measurements on the physical unit](mesures/s3-felucca.csv)

<a name="autre-voie-pour-jouer-felucca-sur-le-s3"></a>

### Alternative for running Felucca on the S3

The native Modulox port has since run in real time on the Brain 32/16. In polyphonic mode the eight-voice chord took a total of 791 ms of synthesis time for two seconds of audio, with zero I2S underruns. [Native port and measurements](native/README.md)

Felucca already has an experimental M5Stack CoreS3 port based on a build that identifies itself as 1.8.3. It compiles the synthesizer natively, with the interface on core 0 and audio rendering at 44.1 kHz on core 1. The author describes a demo pattern played through the speaker and a USB audio output. The demo has volume and playback controls. The keyboard, encoders, MIDI, and saves still need integrating. For a first standalone Modulox instrument, the most direct route is to adapt that port’s board layer to the Brain’s I2S, codec, and display. Maximum polyphony, effects load, and DSP headroom still need measurement on the Modulox. [Pinned CoreS3 port](https://github.com/hugelton/Felucca/tree/d187f2fb33564db862219f3c155e629bd8ffd5f2/platforms/m5stack)

This route produces a Modulox image for each instrument ported. Importing an arbitrary original FM‑1 binary still requires emulation. Felucca 1.8.4 makes its engines available as source and separates the hardware layer. For V15, M‑VAVE’s FM1 Open project distributes the device’s engine as a binary library. The available application and web sources do not establish that a faithful port of the factory firmware is possible. [Felucca 1.8.4 sources](https://github.com/hugelton/Felucca/tree/v1.8.4) · [M‑VAVE SDK](https://github.com/m-vave/fm1_open#readme)

| Hardware and scenario | Guest time | Wall time | Result |
|---|---:|---:|---|
| Brain ESP32‑S3 32/16, Felucca 1.8.4 interpreted | 0.183 s | 80.13 s | Firmware still booting. At least 6.19 MiB PSRAM free. |
| Pi 5 at 2.4 GHz, ARM64 JIT, Felucca 1.8.4, eight-note chord | 2.00 s | 1.42 s | The engine has time to spare on this run. |
| Pi 5 at 2.4 GHz, ARM64 JIT, FM‑1 V15, same chord | 2.00 s | 2.38 s | Render time exceeds playback time. The USB bridge test also recorded dropouts on the physical unit. |
| x86‑64 PC, JIT, FM‑1 V15, same chord | 2.00 s | 1.05 s | The engine has time to spare. Audio and LCD data match the Pi. |

The initial ESP32-S3 boot ran about 437 times slower than guest time with the bounded-cache interpreter. On the Pi 5, V15 needs about 19% more compute throughput for this chord before allowing for transfers. The profiler attributes about 44% of compute cycles to JIT-generated code. A Cortex‑A76-targeted build and shorter ARM64 memory reads gave about 2.39 s and 2.37 s respectively for the same chord.

Indexing the embedded decoder’s instruction classes by the first byte reduced the time to the 100 ms guest checkpoint from 44.53 to 40.71 seconds on the same Brain, an 8.6% reduction. The test reached 470.52 ms of guest time in 80.00 seconds, versus 183.18 ms in 80.13 seconds for the baseline. Free PSRAM dropped to 5.75 MiB and the first note still had not played. On PC, the nine Felucca checkpoints matched the baseline cycle count, PCM, and display.

<a name="options-de-compilation-et-cache-du-brain"></a>

### Brain build and cache options

| Indexed decoder variant | Image size | Guest time reached in 80 s |
|---|---:|---:|
| Rust `opt-level=z`, 32,768 cached micro-ops | 1,445,840 bytes | 470.52 ms |
| Rust `opt-level=z`, limit raised to 65,536 | 1,446,368 bytes | 471.89 ms |
| Rust `opt-level=s`, original limit | 1,511,664 bytes | 628.96 ms |
| Rust `opt-level=3`, original limit | 1,708,544 bytes | Exceeds the 1,572,864-byte OTA slot |

The larger-cache run had 3,173 blocks, 21,097 micro-ops, and zero cache purges. The second guest core was still stopped. The benchmark uses optimization level `s`, which reached 600 ms of guest time in 75.50 seconds with matching PC PCM and LCD checksums and a minimum of 5.45 MiB of free PSRAM. That part of the boot still took about 127 times guest time. Both OTA tests verified the return to the original Brain build.

<a name="où-passent-les-80-secondes-sur-le-s3"></a>

### Where the S3 spends those 80 seconds

A diagnostic build timed calls with `esp_timer_get_time()` on the same board. It reached 600 ms of guest time in 75.54 seconds compared with 75.50 seconds without instrumentation. The three checkpoints matched the reference cycles and LCD and PCM checksums. Set `FM1_PROFILE=1` when building with `compact/build.sh`, then run an 80-second OTA test.

| Timed function | Calls in 80 s | Total time |
|---|---:|---:|
| First guest core loop (`run_blocks`) | 12,549 | 78.52 s |
| Block construction (`build_block`) | 5,072 | 4.57 s |
| Decoding (`decode_any`) | 35,008 | 2.58 s |
| Wait-loop detection (`probe_loop`) | 60 | 1.46 s |

The calls are nested. Even if the last three rows were entirely separate, at least 69.9 seconds would remain in the core loop. Removing all measured decode time would save at most 3.2% of this 80-second run. The profile includes memory accesses and peripherals serviced by the loop, so it cannot isolate the cost of individual instructions.

<a name="première-note-calculée-directement-sur-le-brain"></a>

### First note computed directly on the Brain

Felucca 1.8.4 ran the scenario from the original package on the ESP32‑S3 32/16. The Pi supplied the file and collected logs. The S3 computed the pixels and stereo samples.

| Scenario checkpoint, FM‑1 clock at 240 MHz | Wall time from boot | Result computed on S3 |
|---|---:|---|
| 1 s guest time | 202.46 s | LCD `d069881f`, silence matching the reference |
| C4 press at 1.75 s | 444.09 s | Start of the note interval |
| Release at 2.30 s | 624.90 s | 24,192 frames, left and right peaks of 6,525, PCM `3c469467` |
| Chord starts at 2.70 s | 757.24 s | 17,664 release frames, PCM `1e152b9b` |

All seven checkpoints matched the PC reference for cycle counts, frames, peaks, and LCD and PCM checksums. The note alone took 180.81 seconds for 550 ms of audio, about 329 times the available time. At the 900-second limit, the S3 reached 3.141 seconds of guest time during the chord, with at least 4.83 MiB of free PSRAM. The Brain returned to its confirmed build. This comparison checks the samples before the DAC.

<a name="accord-sur-le-même-s3-à-60-mhz-invités"></a>

### Chord on the same S3 at a 60 MHz guest clock

The ESP32‑S3 stayed at 240 MHz. The test lowered only the emulated FM‑1 clock. It compared the note and chord with a PC reference computed at the same guest clock. The checksums vary with guest frequency.

| Felucca 1.8.4 measurement | Interpreter | With boot-loop acceleration |
|---|---:|---:|
| Reach 600 ms of guest time | 48.25 s | 4.69 s |
| Reach the C4 press at 1.75 s | 139.20 s | 96.86 s |
| Render the 550 ms note | 61.41 s | 61.65 s |
| Render the 1.2 s C4–E4–G4 chord | 135.23 s | 135.76 s |
| Reach the end of the scenario at 4.5 s | 441.38 s | 401.06 s |

The chord produced 52,864 stereo frames, with left and right differing in 52,781 frames. The PCM checksum `23c6725d` and LCD checksum `62402a5b` match between the PC and S3. Saving about 43 seconds at startup barely affected synthesis time.

To reproduce the accelerated variant, use `FM1_PROBE_MHZ=60 FM1_STACK_COUNTER=1` with `compact/build.sh`, then set the OTA budget to 900 seconds. The variant recognizes three decoded instructions that increment a counter in RAM, read it back through the stack pointer, and loop until a limit. It batches only full iterations before the next event. Peripheral accesses, code words, and overflow cases use the normal path. All nine checkpoints in each board run matched the PC reference and both runs verified the return to Brain. On PC, the two variants also matched across the 54 checkpoints for Felucca 1.8.3, 1.8.4, and V15 at 60 and 240 MHz.

<a name="débit-à-viser-sur-le-même-chipset"></a>

### Throughput target on the same chipset

With `FM1_PROFILE=1 FM1_PROBE_MHZ=60`, the PC reference counts interpreted micro-ops and single-step execution attempts. The `FM1 dispatch` line before `guest_ms=3900` covers the chord. The counter includes speculative steps from loop probes and groups addresses into 256-byte regions. It measures the frequency of visits in guest code independently of host time spent at each address.

The chord logged 70,890,182 visits over 1.2 seconds of guest time, across 278 regions. At 240 MHz guest clock, the same scenario logged 282,264,119. At 60 MHz guest clock, a single 240 MHz host core has about **4.06 cycles per visit** before peripheral and audio work. The busiest region, at `0x02012400`, accounts for 6.05% of visits. The top ten account for 40.43%.

The test also measured how much executable memory the ESP-IDF allocator reports for a native translator. During each screen draw, the largest free `MALLOC_CAP_EXEC | MALLOC_CAP_32BIT` block was **0 bytes**, with at least 4.75 MiB of free PSRAM on the tested build and memory profile. A prototype on this chipset can start with precompiled Xtensa blocks and measure throughput before designing a translation cache that loads new code.

The Xtensa engine target is to compute all 52,864 frames of this chord in under 1.2 seconds and match the 60 MHz reference LCD and PCM state. The hardware test must then sustain I2S output without underruns and measure MIDI latency. The current benchmark checks the samples in memory.

<a name="blocs-xtensa-précompilés-sur-le-modulox-3216"></a>

### Precompiled Xtensa blocks on the Modulox 32/16

Felucca 1.8.4 ran twelve guest code blocks specialized as Xtensa instructions directly on the S3. The 1.2-second C4–E4–G4 chord took **135.15 s** with these blocks versus **135.76 s** with boot-loop acceleration alone. The blocks processed 12,026,903 instructions during the chord. All nine checkpoints matched the 60 MHz PC reference, including 52,864 chord frames and checksum `23c6725d`. Brain booted back into its original partition. With one measurement per variant and less than 0.5% difference, a repeatable speedup remains unproven.

The benchmark ranks guest flash blocks by visit count and length during the chord, then compiles selected ones into the test application. The board loads the original FM‑1 package and checks decoded instructions, operands, and attributes before selecting the specialized path. Other blocks run in the interpreter. Interrupts and memory accesses still use the emulated bus. The prototype measures specialization of known blocks. Generating Xtensa code while importing a new package would require a translator.

In `compact/build.sh`, add `FM1_PROBE_MHZ=60 FM1_STACK_COUNTER=1 FM1_NATIVE_BLOCKS=32` to the usual build settings. The benchmark verifies nine PC checkpoints with and without specialization before building the S3 archive. The initial twelve-block build duplicated the code for both guest buses and occupied 1,557,120 bytes. The published version shares compiled code between the buses. With 32 blocks, its image uses 1,564,624 bytes of the 1,572,864-byte OTA partition. [Build and OTA test](README.md)

On the same S3, the 32 blocks processed 16,550,014 chord instructions. Rendering took **139.85 s**, compared with 135.76 s with boot acceleration alone. The nine checkpoints matched the PC reference. The 4.5-second scenario finished in 414.77 s and the board returned to the same Brain build. On PC, registers and machine state also matched at all 209,787 stops in a test with variable execution budgets. Felucca 1.8.3 and V15 each retained their nine matching checkpoints when tested against the Felucca 1.8.4 block specializations.

<a name="comparaison-avec-les-recherches-de-claude"></a>

### Comparison with Claude’s research

Claude’s benchmark from commit `709ac59` was rebuilt on PC against the pinned `fm1-emu` revision and rerun for Felucca 1.8.4 and V15. The eight-note MIDI chord lasts two seconds after boot. The correlation compares the left channel between 4.8 and 6.5 seconds after aligning it to the 240 MHz render. The repository benchmark also counts half-buffers that the guest appears to have failed to fill during the entire chord. The two metrics capture different properties of the audio. [Claude’s notes and benchmark](https://github.com/RASPIAUDIO/MODULOX_BRAIN/blob/709ac59d48d2651464719a50bd309e1dc7543445/firmware/fm1-probe/claude/NOTES.md) · [Measurements by clock and firmware](mesures/horloges-midi8.csv)

| Firmware | Guest clock | Correlation with 240 MHz | Flagged half-buffers during the chord |
|---|---:|---:|---:|
| Felucca 1.8.4 | 60 MHz | 0.9735 | 0 |
| Felucca 1.8.4 | 45 MHz | 0.9765 | 0 |
| Felucca 1.8.4 | 40 MHz | 0.9736 | 1 |
| Felucca 1.8.4 | 35 MHz | 0.0141 | 342 |
| V15 | 120 MHz | 1.0000 | 0 |
| V15 | 60 MHz | 0.8816 | 7 |
| V15 | 40 MHz | 0.0494 | 13 |

**Felucca.** In this run the counter reported zero at 41, 42, 43, 44, and 45 MHz, one at 39 and 40 MHz, and 77 at 38 MHz. At 240 MHz, 18.5% of Claude’s samples of guest core 0 caught it stalled. At 40 MHz this rose to 94.9%, and LCD revisions during the chord fell from 68,959 to 8,237. These figures describe guest CPU state. To speed up synthesis, the next test would measure host time across a full audio loop, then batch RAM accesses and arithmetic until the next observable event. For example, the 40 MHz PC chord profile counted 147,831 visits to `0x02008602`, a block with 16-bit reads, subtraction, and multiplication. Throughput for that approach still needs to be measured.

**V15.** On PC, all 88,256 stereo frames of the chord were byte-for-byte identical at 104, 120, and 240 MHz using the repository’s driver with steps of 4,096. At 102 and 110 MHz the counter stayed at zero but the samples differed. Three Pi 5 runs at 104 MHz took 1.961 to 1.973 seconds of compute for two seconds of audio. At 120 MHz, three runs took 1.995 to 2.007 seconds. At 104 MHz that leaves 27 to 39 ms of headroom for the run, before audio and screen transfers. The bridge still needs a load test at that setting.

**Method.** The CSV’s `pc_*` counters and checksums come from `--polyphony <MHz>`. The `claude_*` columns use Claude’s driver with steps of 4,099 and its `cmp.py` analysis. The byte-for-byte comparison uses the same driver with the step reduced to 4,096 and covers the entire phase as defined by its frame count. At frequencies where V15 saturates, changing the step size can change the PCM. The half-buffer counter is an emulator heuristic. The USB bridge measures the physical I2S output stream. [Counter definition](https://github.com/joakimeriksson/fm1-emu/blob/364138f70a030d95d2003dbf16f5d191ffaffe01/crates/fm1-soc/src/refill.rs)

**PSRAM.** ESP-IDF 5.4.1 documents loading executable application sections into PSRAM at startup. The benchmark measured zero free bytes from the executable allocator in the current configuration. A cache that accepts new translations after a package import would need separate validation if the engine reaches the throughput target. [Espressif ESP32‑S3 documentation](https://docs.espressif.com/projects/esp-idf/en/v5.4.1/esp32s3/api-guides/external-ram.html)

<a name="banc-avec-coprocesseur"></a>

### Coprocessor test bench

The Pi 5 drove the real Brain’s display, headphone jack, and speaker over USB. Felucca ran for 125 seconds in the autostart test, with a verified end of stream and zero missing frames. This validates separating the emulator from the Modulox peripherals. Standalone execution on the Brain still needs validation. The test restored the original Brain `1.7.0-dev.1` build. Physical tests of the MIDI jacks and of the 16/8 model remain pending.

<a name="mesurer-un-nouveau-modèle"></a>

## Benchmark new hardware

On ARM64 or x86‑64 Linux, compile the player in release mode and run the same test with both original packages from the repository root.

```sh
cargo build --release --locked --manifest-path firmware/fm1-probe/Cargo.toml
firmware/fm1-probe/target/release/modulox-fm1-probe /chemin/felucca-1.8.4.fwsc --polyphony
firmware/fm1-probe/target/release/modulox-fm1-probe /chemin/FM-1_015.fwsc --polyphony
```

The test injects notes in software. Save the complete output with the board model, processor, clock, and memory. Read `host_us` on the `phase=eight_notes` line. The two-second chord has a real-time limit of 2,000,000 µs before allowing for audio and display transfers. The V15 reference is `frames=88256 pcm=8fe0442b lcd=2fd68172`. For Felucca 1.8.4 it is `frames=88192 pcm=b7908f66 lcd=b8f13e44`.

| Package | SHA‑256 |
|---|---|
| `felucca-1.8.4.fwsc` | `fdc33af18a8af69a5c4a490afe94e116a5b486608ebb0a17ecb6e539ee3c4ebe` |
| `FM-1_015.fwsc` | `db1642b2b6fa5c2cccb11ffd13878068bb28601678d3644049f99dc40e7edb8a` |

The result gives the available compute throughput for one scenario. The next validation connects the new host to the Modulox over USB and checks the sound and display during a playing session. Verify `missing_frames=0`, `i2s_errors=0`, matching checksums, and return to the original Brain build. For another microcontroller, the embedded decoder port is in `compact/`. Adapt the memory and board settings before testing OTA. [Hardware build and validation commands](README.md)

The benchmark accepts an FM‑1 guest clock from 30 to 240 MHz, for example `--polyphony 120`. `starved_halves` counts half-buffers that the guest firmware appears to have failed to fill in each phase. Host elapsed time and physical stream underruns are measured separately.

On the Pi 5, V15 took 2.385 seconds at 240 MHz and 1.994 seconds at 120 MHz for a two-second chord, with identical PCM and zero flagged half-buffers. At 100 MHz it took 1.937 seconds, with one flagged half-buffer and different PCM. At 60 MHz, Felucca took 0.480 seconds with zero flagged half-buffers during the chord and different PCM than at 240 MHz. With the same guest clock, all 84 PC and Pi checkpoints matched for cycles, LCD, frames, peaks, PCM, and half-buffers.
