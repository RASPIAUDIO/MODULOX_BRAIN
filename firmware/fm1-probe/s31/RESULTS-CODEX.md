# S31 follow-up on Felucca 1.8.3

## Method

The starting point is Claude's commit `80846a2`, the upstream Felucca revision `d187f2fb` and the same Function-CoreBoard-1 at 320 MHz. All board measurements below used internal rendering at 44,100 Hz with 128 stereo frames per DMA block, `FELUCCA_AUDIO_EXPERIMENT=opt` and `FELUCCA_OPT=3391`. The output amplifier was disabled. The bench draws to a framebuffer and does not transmit to a panel. It supplies samples to I²S but does not configure the codec.

The reported percentage is **elapsed steady-state render time divided by the duration of the frames**. It includes synchronization with the worker. The second core's compute time is not added. PCM conversion, CRC calculation and the I²S write happen after the render timer stops. The largest block is taken over the entire phase, including note onset. The deadline is 2,902 µs. The field named `underruns` counts the driver's TX event queue overflow callback. Digital PCM checks and queue counters do not measure analog output. [ESP-IDF I²S event definitions](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s31/api-reference/peripherals/i2s.html)

## Board results

Mean steady render time across two runs of each image. The maximum is the worst block observed across both runs. Mask 380 adds the two ANALOG changes. Mask 892 also distributes FM6 voices. The reference and candidates run the identical extended phase sequence.

| Phase | RV60 | RV380 | RV892 | Relative reduction, 60 to 892 | Worst block, 60 to 892 | PCM CRC |
|---|---:|---:|---:|---:|---:|---|
| `soft_pad_1_8` | 13.02% | 10.98% | **10.95%** | 15.9% | 641 to 588 us | `88b70584` |
| `saw_lead_1_8` | 11.61% | 11.13% | **11.11%** | 4.3% | 411 to 392 us | `5d3bcfc3` |
| `saw_lead_2_8` | 11.60% | 11.14% | **11.11%** | 4.2% | 397 to 384 us | `6a5500e5` |
| `fm6_organ_6` | 26.57% | 26.54% | **17.31%** | 34.8% | 1266 to 1122 us | `50f94f5b` |

All six logs end with result 0. Phase CRCs match from boot through the final release, including FM6. The test held eight ANALOG or six FM6 notes with zero logged late blocks, TX queue overflows, failed writes, MIDI drops, shedding or clipping during those chords. Electroacoustic output was not measured. [UART logs](../mesures/s31-2026-12-09/)

With the extended bench, minimum free internal heap went from 72,196 B (RV60) to 61,188 B (RV892). The link map places the 4,096 B curve in internal data RAM, with the two specialized kernels in instruction RAM. The RV892 image is 1,082,000 B, versus 1,070,944 B for RV60. An earlier flash-resident curve reduced average SAW time but raised its maximum to 473 us on its first hold. A sample-by-sample wrap check brought a further 0.03 points on that build and slowed SOFT PAD. Both experiments were left out.

The short historical sequence on this board gave 11.46% for the original SAW reference (Claude reported 11.50%). Compare like sequences: adding the FM6 bench changes code layout even on the first ANALOG phase.

Bench image SHA-256:

- RV60 `f2898eec4f1eaa89c00c70c2251954f984d6dfa91ff8bb704a8cf590f6a131ba`
- RV380 `d691ca0e8405291468b9966738b3e5708691c74688f1464ee2cca97ec694c138`
- RV892 `ca5ceb04384a6d01b1ccad35cf189d28a71f38b749eafa54631e67a9a745f957`

## What changed

| RV bit | Change and scope |
|---:|---|
| 64 | SAW drive and knee use a 4 KiB signed table of intercepts and slopes. The negative half accounts for rounding towards the original negated result. The build compares all 131,072 in-range signed inputs with Felucca's original 257-point table. Out-of-range inputs use its saturation endpoints. |
| 256 | Route noisy SAW/low-pass voices, including SOFT PAD, through the single-pass oscillator/filter kernel already used for clean saws. It advances the original voice-local random state exactly once per sample before drive. Other waveforms, filter types and unsupported block sizes or phase increments keep their existing paths. Requires bit 4. |
| 512 | Let the existing two-core voice scheduler also take FM6 voices when its state is prepared for the block. Each voice owns its operator envelopes, feedback and DC state. `FELUCCA_CPU2` gives each render call its own two temporary operator buses. The effective patch and LFO are prepared once before publishing the first job. Spread and engine crossfade still take the original path. Requires the opt worker pipeline. |

FM6 has a factory limit of **six voices per part**. The optional extended benchmark selects FM6 ORGAN (preset 6), plays a six-note chord, and measures both sustain and release. A serial reference and the parallel candidate are compared against one another. The checks include the three legacy ANALOG CRCs as well as FM6 PCM and the tails. A host differential sweep also compared clean and noisy saws at several pitches, drive levels, block sizes and envelope ramps. All 5,400 blocks matched the upstream samples and final oscillator, filter and noise states. [Host check](verify_saw.c)

## Reproduce

From an activated ESP-IDF 6.1 environment, use separate build directories for the reference and the candidate. Set `$upstream` to Felucca at the pinned revision with its generated assets present. Capture a complete UART log from the S31 after flashing each image.

```powershell
idf.py -C firmware/fm1-probe/s31 -B build-s31-ref -D "FELUCCA_SOURCE=$upstream" -D "SDKCONFIG=$PWD/build-s31-ref/sdkconfig" -D FELUCCA_RV=60 -D FELUCCA_S31_FM6_BENCH=ON build
idf.py -C firmware/fm1-probe/s31 -B build-s31-candidate -D "FELUCCA_SOURCE=$upstream" -D "SDKCONFIG=$PWD/build-s31-candidate/sdkconfig" -D FELUCCA_RV=892 -D FELUCCA_S31_FM6_BENCH=ON build
python firmware/fm1-probe/s31/compare_runs.py reference.log candidate.log
```

For the independent C check, compile with Clang or GCC, using `firmware/engines/tests` from the pinned upstream tree, the bench's native include directory, and a temporary directory containing the two generated includes.

```sh
python "$upstream/firmware/engines/tools/gen_engine_tables.py" "$tmp/fe_tables.h"
python firmware/fm1-probe/s31/main/tanh_segments.py "$upstream/build/gen/felucca_tables.h" "$tmp/s31_tanh_segments.inc"
clang -O2 -std=gnu99 -D__attribute=__attribute__ -I"$tmp" -I"$upstream/firmware/engines/tests" -Ifirmware/fm1-probe/native firmware/fm1-probe/s31/verify_saw.c -o "$tmp/verify_saw"
"$tmp/verify_saw"
```

## Where vectorization could help next

Independent FM voices can be packed in four 32-bit lanes. For an operator without feedback, four successive samples are another candidate: phase and gain ramps can be derived directly, and the modulation bus is contiguous. Benchmark this smaller kernel first. The interpolated sine reads two table entries at a different index per lane; multiplying a Q15 sine by a Q24 gain must retain the original wide product and right shift. Include lookup, arrangement of samples, the final mix and the scalar remainder in the timing. A throughput figure for vector multiplication alone would overstate the benefit. The feedback operator needs consecutive outputs and is better tried across independent voices. The original FM6 ORGAN reference and optimized scalar two-core implementation provide the control group.

The S3 also has 128-bit SIMD on Xtensa, while P4 and S31 use RISC-V. Voice partitioning and the integer test vectors are portable. Compare a target-specific vector kernel with the best scalar version on each board. [Espressif's architecture comparison](https://developer.espressif.com/workshops/edge-ai-with-esp32-s3/introduction/)

## Remaining hardware questions

Espressif documents PIE on **core 1 only**. IDF can migrate a core-0 task that executes a PIE instruction to core 1, overriding its affinity. Placing vector instructions in a shared voice renderer would therefore undermine the two-core scheduling tested here. A future PIE experiment needs separate kernels for the two cores and should report worker activity as well as render time. [Espressif FreeRTOS port](https://github.com/espressif/esp-idf/blob/master/docs/en/api-reference/system/freertos_idf.rst)

The results apply to the listed presets and workload. A real panel transfer, configured codec, live MIDI, multiple simultaneous parts and other FM6 patches can change the worst block or available memory.
