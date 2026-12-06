# Firmware 1.2.0

<a name="affichage"></a>

## Display

The titles have a gray banner with light border and shadow at the bottom. The settings buttons and the selected menu line have the same light relief. The audio load gauge remains visible in the banner.

Medium and large texts use the smoothed Noto fonts already present in `libraries/groovuino`: Sans Bold 15/36 and Sans Mono 20. A small relief font avoids cutting long button legends. ASCII glyphs are prepared in flash by `tools/display_fonts.py`. No file loading, font allocation, or glyph resizing occurs during gameplay. The tiny indicators keep the existing 5x7 font.

<a name="courbe-du-filtre"></a>

## Filter curve

The curve follows cutoff, resonance and order on a logarithmic scale from 20 Hz to 18 kHz: low pass, high pass, band pass or bypass. The mode and order remain indicated in small letters above the four buttons. The slope is indicated in dB/octave for low pass/high pass, in poles for band pass. The value of the selected parameter remains displayed above the curve, without a popup.

With an active voice, the preview uses the coefficients actually applied, so LFO or envelope on cutoff/resonance and smoothing are included. In polyphony, a single curve represents the last voice still active. A shared filter after effects uses the shared filter coefficients. Without active voice, the screen shows basic settings. `live` indicates an active capture in the legend.

## Performance

- No new checks, modulations or curves are added in the audio rendering loop. The display task, on low priority core 0, requests at most one capture every 100 ms, only on the Filter page.
- A command in the existing queue copies around fifty bytes to the audio core. No additional coefficient is calculated there. A place is added to the queue to maintain the existing 32 MIDI/control places. Sending never blocks the screen.
- Capture exchange uses a producer/consumer protocol with atomic aligned reads/writes, no locks or allocations. The producer's ESP32-S3 assembly shows memory and barrier copies, without critical section or atomic auxiliary.
- The display task calculates 96 points, interpolated to the 280 pixels of the LCD. Trigonometry is precalculated once. Unchanged curves and legends are not retransmitted to the LCD.
- From 80% measured audio load, animation returns to basic settings and captures are paused. They resume below this threshold. The existing gauge updates every second.

The eight-line DMA buffer is retained, without a 134 KB framebuffer. The display stack increases from 4 to 6 KB. The precomputed table occupies approximately 1.5 KiB. Glyphs and metrics take up approximately 71 KB of flash, in existing firmware slots of 1.5 MB. Patch storage does not change.

<a name="validation-et-installation"></a>

## Validation and installation

`tests/run-display-test.cmd` checks curve shapes, four-voice LFO/envelope modulations, and the identity of each audio sample with and without capture. It also tests 20,000 concurrent exchanges, text rendering limits and alpha smoothing. The test images use the same rasterizer as the firmware; `tools/render_display_preview.py` produces a PNG.

An eight-way PC benchmark compares the 1.1 and 1.2 executables alternately: medians of about 127 ms for 25,000 blocks in 1.1 and with capture in 1.2, with an identical control signal. This does not replace a real time measurement on the ESP32-S3. Readability on the physical panel and loading with extreme patches remain to be verified on the Modulox after installation.

Partitions and A/B update protocol remain the same. This distribution does not automatically flash the device. Use the Firmware panel or the `modulox-1.2.0.modulox-fw.json` file for testing.
