# Native Felucca on the Modulox Brain 32/16

This benchmark builds Felucca’s engine and interface for Xtensa. The ESP32-S3 runs the interface on core 0 and renders stereo PCM at 44.1 kHz on core 1. The Brain driver sends pixels to the display and PCM to the WM8960 codec over I2S. The PC loads the application and reads the logs. [CoreS3 port used as the starting point](https://github.com/hugelton/Felucca/tree/d187f2fb33564db862219f3c155e629bd8ffd5f2/platforms/m5stack)

The test image runs a 30-second sequence. It displays Felucca, injects a MIDI note and chord, replays the chord with polyphony enabled on track 1, then plays Felucca’s demo pattern. During the demo, the Brain’s center button starts and stops playback. The Brain’s TRS MIDI input is read on UART2, GPIO 21. The headphone jack and speaker use the benchmark’s volume settings. Felucca uses PSRAM for storage in this test. Afterward, the launcher verifies that the board has returned to the original Brain build and partition.

<a name="construire-et-lancer"></a>

## Build and run

Use ESP-IDF 5.4.1 and check out the pinned Felucca commit and submodules. Generate the assets with Python, Pillow with libraqm support, and fontTools. When building with ESP-IDF on Windows, you can generate the assets in WSL from the same directory.

```sh
git clone https://github.com/hugelton/Felucca.git felucca-src
git -C felucca-src checkout d187f2fb33564db862219f3c155e629bd8ffd5f2
git -C felucca-src submodule update --init --recursive
(cd felucca-src && sh platforms/gen.sh)

idf.py -C firmware/fm1-probe -B /chemin/build-felucca \
  -D SDKCONFIG=/chemin/build-felucca/sdkconfig \
  -D FELUCCA_SOURCE=/chemin/felucca-src build

python firmware/fm1-probe/run_ota.py --port COM66 --native-felucca \
  /chemin/build-felucca/modulox_sine_32m16m.bin
```

Replace the example paths and serial port with your own. On Linux, the port is usually `/dev/ttyACM0`. The command writes the application to the inactive OTA slot. An onboard timeout restores the Brain firmware even if the PC loses its data connection. The test stores its emulated flash contents in RAM.

`prepare.py` imports the platform layer from the specified Felucca revision and retains its notices. The DSP code, assets, and their licenses come from that repository and its pinned submodules. [Felucca licenses and credits](https://github.com/hugelton/Felucca/blob/d187f2fb33564db862219f3c155e629bd8ffd5f2/LICENSING.md)

<a name="version-pour-le-configurateur"></a>

## Configurator build

To build the image for the configurator, add `-D FELUCCA_WEB_PANEL=ON` and use a separate build directory. From the repository root, run `python firmware/fm1-probe/native/package_panel.py /chemin/build-felucca-web/modulox_sine_32m16m.bin editor/dist`. The script adds the binary and its manifest to the Felucca catalog for the 32/16 model.

The configurator sends control events and reads the mirrored LCD over Web Serial. It uses Web MIDI for external controllers. The Modulox confirms its first boot once the browser connects and the display and audio are running. If the device receives no confirmation within 120 seconds, it automatically restores Brain. [Use the Felucca controls in the configurator](../../../editor/README.md#felucca-on-modulox)

Version `1.7.0-felucca.4` places the SAW/LP kernel in instruction RAM and enables the ANALOG voice split tested by `dual_early`. The `FLINFO` diagnostic reports the number of parallel sub-blocks (`parallelBlocks`) and late render blocks (`renderLate`). See below for the conditions under which the kernel and voice split run.

The configurator’s USB protocol installed and confirmed the playable image on the Brain 32/16. With eight USB MIDI notes held on SOFT PAD, the device processed 14,148 parallel sub-blocks while the configurator read 28 LCD captures. Late blocks, write errors, and I2S underruns all stayed at zero.

<a name="lire-les-mesures"></a>

## Read the measurements

- `wall_us` includes the I2S DMA wait. `render_us` adds up the time spent in Felucca’s audio calls. `render_max_us` is the duration of the longest call.
- A 128-frame block has a 2,902 µs deadline at 44.1 kHz. `late` counts blocks that miss that deadline, including time spent waiting for the lock. `underruns` counts overflows in the I2S free-descriptor queue. `writes_failed` counts failed or partial writes.
- `voices` reports the peak number of voices sounding at once. `shed` counts voices dropped by Felucca under load. These counters come from the physical unit.
- To repeat the comparison in interpreted mode, build with `compact/build.sh`, setting `FM1_PROBE_MHZ=40 FM1_PROBE_SCENARIO=midi8 FM1_STACK_COUNTER=1` and using the official 1.8.3 package. Link the IDF project in a separate directory with `FM1_PROBE_ARCHIVE` and `FM1_PROBE_SECONDS=650`. Run `run_ota.py` with the interpreted image and the 1.8.3 package. The stock-preset runs use the same events and phase boundaries.

<a name="comparer-deux-boîtiers-physiques"></a>

## Compare the two devices

`compare_polyphony.py` runs the same test on the FM‑1 (the official Felucca 1.8.3 package) and the Brain 32/16 (Felucca.3, a native port of the same DSP revision). Track 1 plays **ANALOG / SOFT PAD / POLY**. The script loads the factory preset with Program Change and sets chorus to 60, delay to 20, reverb to 70, track level to 86, pan to center, and release to 38. It plays eight reference notes individually, then runs three sweeps from one to eight held notes, holding each step for six seconds at velocity 90.

1. On each device, start from a blank test project and keep track 1 on **ANALOG**. Use the factory global settings at 120 BPM. Use chorus rate 40, depth 60, delay 1/8, feedback 60, color 70, mix 90, HALL reverb, size 90, and damp 60. These are Felucca’s internal values. Keep the transport stopped, MIDI routing on `CH1–4`, the arpeggiator and slicer disabled, and the CC mappings at their factory defaults. Leave the display on HOME and close the web control panel to free the S3 serial port before launching the script.
2. On the FM‑1, enable the USB console in Felucca, select `2ND CORE OFF`, and restart for the baseline run. Record the FM‑1 bootloader version with the results. For a second-core run, select `2ND CORE ON`, restart, and add `--fm1-core2`. Use a separate output directory.
3. Connect each headphone jack in turn to the **same stereo line input** on the PC with the same cable. Turn off direct speaker monitoring. Keep the line input settings fixed and adjust each device’s headphone level to leave headroom at eight notes. Use `--repeats 1` for a short capture check if needed. The FM‑1 receives MIDI notes and exposes its console over USB. The S3 receives the same MIDI bytes over the Felucca serial protocol used by the configurator.

Run these commands from `firmware/fm1-probe/native`. Replace the example port, MIDI device name, and audio input index with the values from `--devices`.

```powershell
python -m pip install numpy sounddevice pyserial mido python-rtmidi
python compare_polyphony.py --devices
python compare_polyphony.py fm1 --serial COM71 --midi-out 'Felucca 0' --audio-input 30 --output fm1-pass1
python compare_polyphony.py s3 --serial COM58 --audio-input 30 --output s3-pass1
```

Each output directory contains `audio.wav` (stereo from the headphone jack at 48 kHz), `trace.json` (timestamps, raw counters, and board identity), and `paliers.csv` (detected notes, clipping, energy dips, suspect transients, and counters for each step). A step passes when all requested notes remain audible, the counters stay stable, and the WAV playback is free of crackles. The analysis checks the sustain after the attack and locates each step in the WAV so you can also check transitions. The FM‑1 reports late audio blocks and voice shedding. The published S3 firmware reports I2S underruns and errors. A missing single-note reference or a capture error invalidates the run.

Felucca 1.8.3 has a shared limit of eight voices. If both units reach eight clean voices, they have reached the firmware’s voice limit for this test. To measure additional DSP headroom, use a heavier eight-voice workload or build both versions with the same higher voice limit.

Felucca’s developer [reported 17% load for eight ANALOG / SAW LEAD voices on the FM‑1](https://github.com/hugelton/Felucca/blob/d187f2fb33564db862219f3c155e629bd8ffd5f2/firmware/src/eng_adpcm.c#L16-L24) using Felucca 1.7.0 on one DSP core. The [earlier Modulox S3 measurements](../mesures/felucca-native-s3.csv) used the startup patch with POLY forced on. Eight voices took about 40% of the audio core, with zero I2S underruns during the two-second chord. The versions, settings, and timing methods differ. Compare new captures from both units to assess this patch.

<a name="mesurer-le-temps-de-rendu-sur-le-s3"></a>

### Measure S3 rendering time

Add `-D FELUCCA_POLYPHONY_BENCH=ON` to the native build command and use a separate build directory. With Brain running, use `run_ota.py --native-felucca` with the resulting image. The benchmark mutes the speaker, leaves the headphone jack active, and runs three SOFT PAD sweeps. It then plays three SAW LEAD chords in POLY with the factory preset’s effect sends. Each chord runs for twelve seconds. The last ten seconds are the steady-state measurement window. The device automatically returns to Brain.

`held_min` gives the minimum number of held voices in the window. Divide `steady_render_us` by the duration represented by `steady_frames` to get the average render load on the audio core. `meter_cpu_pct` is the end-of-step reading from Felucca’s own meter (`song.cpu_q8`), which also appears in the FM‑1 console. The serial log records the worst block time, I2S underruns, failed writes, voice shedding, and PCM peaks.

On the Brain 32/16 at 240 MHz, all three runs sustained eight voices on each patch. Across the 27 steps, the benchmark found zero late blocks, I2S underruns, dropped voices, or clipped PCM samples. The PC line input picked up only background noise during the test, so these checks cover the digital audio stream before the codec. The launcher reinstalled Felucca.3 and verified its identity and the original headphone level. [Measurements for all steps](../mesures/felucca-polyphonie-s3.csv)

| Eight-voice patch | Average steady-state render load | Felucca CPU meter | Worst block across three runs |
|---|---:|---:|---:|
| SOFT PAD | 36.95% | 36% | 1,491 µs |
| SAW LEAD | 38.25% | 37% | 1,540 µs |

For eight SAW LEAD voices, the Felucca meter read 37% on this S3 and 17% in the published FM‑1 run. The FM‑1 run used Felucca 1.7.0. The source does not specify the exact chord or effects settings. With a 2,902 µs audio block budget on the S3, the worst block across the three SAW LEAD chords left at least 1,362 µs of headroom.

<a name="profiler-les-étapes-du-dsp-sur-le-s3"></a>

### Profile the DSP stages on the S3

With the polyphony benchmark enabled, add `-D FELUCCA_AUDIO_EXPERIMENT=profile` to time one SOFT PAD chord and two SAW LEAD chords. The Xtensa cycle counter measures voice rendering, other track operations, and the effects buses, including reverb. `steady_render_us` covers the full block. The benchmark computes CRC32 checksums over the rendered PCM and compares them for every phase, including note releases.

The `o3`, `iram`, and `saw` variants use the same sequence and counters. `o3` builds the engine with `-O3`. `iram` also puts frequently executed ANALOG, mixing, and HALL reverb routines in instruction RAM. `saw` further specializes the ANALOG loops for sawtooth without noise or drive by selecting the loop before processing the samples. The benchmark option selects the variant.

| Variant | SOFT PAD average load | SAW LEAD average load | Worst SAW LEAD block | Minimum free internal RAM |
|---|---:|---:|---:|---:|
| Baseline `-O2` | 36.96% | 38.26% | 1,503 µs | 103.7 KiB |
| `-O3` | 35.61% | 37.46% | 1,659 µs | 103.7 KiB |
| `-O3` + IRAM | 34.42% | 36.00% | 1,246 µs | 78.7 KiB |
| `-O3` + IRAM + SAW specialization | 35.89% | 38.09% | 1,309 µs | 81.2 KiB |

On SAW LEAD, voices account for 23.26 percentage points of the baseline load, other track operations for 3.60, effects for 6.57 (including 4.56 for HALL), and the rest of rendering for 4.84. All four variants sustained eight voices with zero I2S underruns and identical PCM checksums across all eight test phases. The best variant saves 2.26 percentage points and uses an additional 25 KiB of internal RAM. In this build, the initial SAW specialization takes longer to render voices than the IRAM variant. [DSP measurements by phase](../mesures/felucca-profil-dsp-s3.csv)

<a name="noyau-sawlp-et-répartition-de-quatre-voix-par-cœur"></a>

### SAW/LP kernel and four voices per core

`kernel` adds an optimized routine to `iram` for the ANALOG sawtooth oscillator with its low-pass filter and noise disabled. It applies the anti-aliasing correction only near a phase wrap, advances the gain ramp through additions, and clamps the filter with Xtensa’s min/max instructions. It preserves the original coefficients and integer rounding. Other waveforms, noise, and phase ranges outside the kernel’s supported range use the original path.

`dual_ref` adds the voice split to `iram`. `dual` combines it with `kernel`. The audio core prepares envelopes and modulation in the original order. With eight ANALOG voices, each core renders four voices to a separate buffer before the integer sum. The audio core still handles effects and I2S output. The split applies to ANALOG blocks when SPREAD is disabled and the engine is steady. With all eight notes held, `dual_early` can dispatch the first four voices while it prepares the next four.

The CSV separates total block render time from the time core 0 spends rendering voices. `parallel_blocks` counts the 32-sample sub-blocks dispatched to core 0. For eight-voice chords, `core0_voice_blocks` should be four times that count. The PCM checksums also cover attacks, releases, and effect tails. [Kernel and dual-core measurements](../mesures/felucca-saw-dual-s3.csv)

| Variant on eight-voice SAW LEAD | Average render time / block budget | Worst block across two runs | Core 0 voice rendering |
|---|---:|---:|---:|
| `iram`, original DSP on one core | 36.00% | 1,246 µs | 0% |
| `kernel`, optimized kernel on one core | 31.38% | 1,125 µs | 0% |
| `dual_ref`, original DSP on two cores | 28.07% | 1,007 µs | 11.24% |
| `dual`, optimized kernel on two cores | 25.77% | 952 µs | 8.81% |
| `dual_early`, dispatch four voices to core 0 early | 25.67% | 930 µs | 8.82% |

All five variants sustained eight voices with zero late blocks, I2S underruns, dropped voices, or PCM clipping. The images produced identical PCM checksums for all eight phases, including SOFT PAD. With `dual_early`, core 0 processed four voices for each of the 27,564 sub-blocks measured across the two SAW LEAD chords. Full block timing includes waits between cores and is measured against the 2,902 µs real-time deadline. The published 17% on the FM‑1 remains an external reference from a different build. The benchmark used temporary OTA images and restored the configurator binary afterward.

<a name="répartition-des-effets-entre-les-deux-cœurs"></a>

### Split effects across both cores

The benchmark options `fx_split`, `fx_pipe`, and `fx_pipe_delay` retain the 4 + 4 split from `dual_early`. They preserve the effects inputs, state, coefficients, and rounding, then add the effect outputs before stereo mixing. Reverb transitions and reverb models other than HALL still use serial processing.

- `fx_split` wakes core 0 a second time after voice rendering and sends it HALL. The audio core computes chorus and delay in parallel.
- `fx_pipe` gives HALL to the same worker while it is still awake from rendering its four voices. Any subsequent voice job releases the worker before dispatching its next task.
- `fx_pipe_delay` gives chorus and delay to the worker. The audio core handles HALL and the outputs are combined when both finish.

The `Felucca effects` log reports dispatched effect sub-blocks, cycles spent processing effects on core 0, and the time core 0 spends waiting between voices and effects. These measurements show the render time and second-core usage. The options apply to the benchmark images.

| Variant on eight-voice SAW LEAD | Render time / audio block budget | Effects bus portion | Worst block |
|---|---:|---:|---:|
| `dual_early`, effects processed in series | 25.67% | 6.55% | 922 µs |
| `fx_split`, HALL with a second wake-up | 26.42% | 7.26% | 937 µs |
| `fx_pipe`, HALL on the already-awake worker | 24.00% | 6.14% | 907 µs |
| `fx_pipe_delay`, chorus and delay on the already-awake worker | 22.74% | 4.89% | 853 µs |

The best variant dispatched 27,564 effect sub-blocks across the two SAW LEAD chords. Core 0 spent 2.13% of its time on chorus and delay and 2.72% waiting for effects inputs after rendering voices. The 2.93-point improvement measures the elapsed time until the full block is ready. All four variants produced identical PCM checksums across all eight phases, including SOFT PAD. They sustained all eight voices with zero late renders, write errors, I2S underruns, dropped voices, or clipping. [Effects split measurements](../mesures/felucca-effets-dual-s3.csv)

### The `opt` variant: 17.08%

The `opt` variant starts from `fx_pipe_delay` and keeps the same PCM checksums (`88b70584`, `5d3bcfc3`, `6a5500e5`). Build it with `-D FELUCCA_AUDIO_EXPERIMENT=opt`; `FELUCCA_OPT` is a bit mask that turns each step on separately.

| Cumulative step on eight-voice SAW LEAD | Rendering time / audio budget | Worst block |
|---|---:|---:|
| `fx_pipe_delay`, measured again | 22.75% | 853 µs |
| SAW kernel in separate passes, HALL line ends on the worker | 20.43% | 785 µs |
| Worker awake for the whole half buffer, voices claimed on demand, previous block's master on the worker | 17.72% | 711 µs |
| Per-block code and tables in internal RAM | 17.40% | 654 µs |
| Without the fine counters, master in four-sample steps, worker priority order | 17.08% | 619 µs |

The first three `opt` rows were measured with the fine counters on (`FELUCCA_OPT & 512`), which cost about 0.25 points. The last row is `FELUCCA_OPT=3519`. All eight voices were sustained with zero late blocks, I2S underruns, dropped voices, or clipped samples. The worker busy-waits on core 0 while each half buffer renders, about 17% of the time. Placing code and tables in internal RAM lowers the minimum free internal RAM from 66.6 to 46.5 KiB. The master only goes to the worker while the metronome is silent and `USB LEVEL FIXED` is off; otherwise it stays on the audio core. [Log of the final measurement](../mesures/felucca-opt-s3.log)

<a name="résultats-sur-le-modulox-3216"></a>

## Results on the Modulox 32/16

Felucca 1.8.3 played in stereo for 30 seconds on the Brain at 240 MHz. The playerr transferred 452 frames to the 240 × 240 display. A UMIK‑1 measured the speaker at −32.4 dBFS RMS during the polyphonic phase and −102.0 dBFS during silence. After the test, the launcher verified Brain build `828f50a9ed5d9fdb1da6a814189c37c659906ac69a0f4da3a177fbdd7a719a25` in `ota_0`. The test image is 912,864 bytes. Free internal RAM reached a minimum of about 104 KiB and free PSRAM reached 14.67 MiB. [Native measurements by phase](../mesures/felucca-native-s3.csv)

| Native phase | Peak active voices | Playback duration | Total render time | Worst 128-frame block |
|---|---:|---:|---:|---:|
| One MIDI note | 1 | 1.001 s | 180 ms | 818 µs |
| Eight Note On messages, factory preset | 1 | 2.000 s | 362 ms | 889 µs |
| Same chord in polyphonic mode | 8 | 2.000 s | 791 ms | 1,549 µs |
| Demo sequence | 8 | 5.500 s | 2,321 ms | 2,588 µs |

During the polyphonic chord, rendering took about 40% of the audio core. The worst block left 1,353 µs of its 2,902 µs budget. During the 30-second test there were zero missed deadlines, I2S queue overflows, failed writes, or dropped voices. The microphone captured the speaker and the stereo counters came from the I2S stream. The headphone jack and TRS MIDI input still need tests with external cables and devices.

<a name="comparaison-avec-le-paquet-officiel-felucca-183"></a>

### Compare with the official Felucca 1.8.3 package

Both runs used the same Modulox with its ESP32-S3 at 240 MHz. The emulated FM‑1 CPU ran at 40 MHz. Both scenarios send the same MIDI notes to the factory preset. The native table shows the active eight-voice chord separately with the first track in polyphonic mode.

| Factory scenario phase | Interpreter on the S3 | Native port with I2S output | Total native render time |
|---|---:|---:|---:|
| 1-second note | 76.63 s | 1.001 s | 180 ms |
| Eight Note On messages over 2 seconds | 150.21 s | 2.000 s | 362 ms |

The elapsed-time ratio for the eight Note On messages was 75.1. Native elapsed time includes the codec playback cadence. Emulated elapsed time includes generating audio samples and the virtual display. Differences in clocks, DAC behavior, and levels result in different native and emulated samples. The same interpreter and package on the S3 and PC produced identical cycle counts, LCD and PCM checksums, and half-buffer counters at all six checkpoints. The launcher again verified the original Brain build at the end of the second run. [Comparison data and checksums](../mesures/felucca-183-comparaison-s3.csv)
