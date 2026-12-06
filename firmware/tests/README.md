# PC rendering tests

`cmd /c firmware\tests\run-display-test.cmd` validates the filter curve, LFO/envelope captures without signal modification, inter-core exchanges and smoothed Noto rasterizer. It generates four PPMs in `build`, assembled by `python firmware/tools/render_display_preview.py`. `run-display-bench.cmd /DPREVIEW_BENCH` measures eight-voice engine with/without capture at 10 Hz. A PC benchmark does not replace measuring the real-time budget on the card.

`cmd /c firmware\tests\run-navigation-test.cmd` checks module order on full and partial masks, empty categories, User first, and five-line pages up to the 64th patch. `node editor/tests/categories.test.mjs` checks preset categories, compatibility of old files and retention of classification after export/import.

With the Python ESP-IDF, `firmware/tests/patch_capacity_test.py` produces test NVS partitions in `build/capacity-test` via the official generator: 64 representative patches and 64 copies of the largest preset fit in 128 KiB. 64 blobs of 4096 bytes exceed this capacity. This test does not measure wear, fragmentation, or repeated writes on an actual card.

From PowerShell, execute `cmd /c firmware\tests\run-glide-test.cmd` at the root of the repository. Requires Visual Studio 2022 Build Tools C++ tools (or a Visual Studio Developer Terminal) and ESP-DSP components already downloaded by a first ESP-IDF build.

`glide_test.cpp` checks for smooth transition of filter coefficients, tracking of fractional heights, and first sample continuity during a mono glide with velocity change. The actual engine is rendered in the simple audio and stereo graph paths, and the final level is checked. `host` files replace hard declarations. The filter uses the real ANSI biquad and coefficient generators from ESP-DSP, instead of the Xtensa assembler biquad. These tests do not replace listening on the card.

`cmd /c firmware\tests\run-preset-bank-test.cmd` validates the 40 JSONs and their assets with Node, then renders each one for five seconds in the real engine: single note, mono chord/playing, release, and effects tails. PCM checksums, cache, load errors, size limits and all three bass/lead oscillators are checked. The render should be non-silent and contain no full-scale samples. C++ fixtures are generated from the exact bank JSON files in `build`.

`cmd /c firmware\tests\run-reverb-test.cmd` checks the DSP Reverb and its integration with the engine (eight voices, stereo and tails after Note Off). `node editor/tests/reverb.test.mjs` validates the graph, mono/stereo limits, parameters/CV/MIDI Learn and exports/imports. PC DSP testing does not measure the audio load or PSRAM bandwidth of the card.

`node editor/tests/resources.test.mjs` checks 8/16 MiB RAM budgets, shared and retained buffers, loading margins and peaks, fragmentation, calibrated CPU costs, polyphony/unison, addition refusals and serialization of USB exchanges with telemetry.

`cmd /c firmware\tests\run-insert-effects-test.cmd` checks Decimator, Bitcrusher, Compressor and TB-303: cadence between blocks, signed levels, exact bypass, L/R linked compression and release, comparison to the original MIT Open303 kernel, stability/attenuation, eight voices, common effects and CV 63 bit. The script compiles the two upstream reference files only on PC. `node editor/tests/insert-effects.test.mjs` checks parameters, port formats, modulations and patch transport.

`cmd /c firmware\tests\run-catalog-writer-test.cmd` checks progressive catalog serialization with real cJSON, metadata merging, empty catalog and buffer overflow refusal.

`cmd /c firmware\tests\run-audio-input-test.cmd` checks the real engine with INPUT: exact dry path in the same block without MIDI, L channel only, level and smoothing, eight-voice mixing, TB-303 and Reverb tails. The portable RX controller checks for the most recent block, bounded work, silence on underrun/invalid play, error recovery, and exclusive transitions between live, pause, and record, including driver rejections. `node editor/tests/audio-input.test.mjs` controls ports, routing, limits/CV/MIDI Learn, portable files, Voices independent CPU cost, and block sending to old firmware in the actual interface. These tests do not emulate DMA, codec or physical latency.

`cmd /c firmware\tests\run-speaker-test.cmd` tests the transitions of the real WM8960 sequencer with a simulated bus: activation/ramps, L/R changes, extinction, preservation of headphone/ADC/clock registers and reserved bits, thermal protection, failure on each of the eleven activation writes, failure during a ramp, bus permanently absent, retry terminal, locking and recovery by explicit Off. It checks the Settings/Save hints and renders the actual page with LCD font in four PPM under `build`. It does not measure SPKVDD, HP current, or analog transients.
