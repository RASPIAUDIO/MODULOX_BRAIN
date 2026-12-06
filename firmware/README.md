# Modulox Sine

ESP-IDF prototype for the Modulox Brain (ESP32-S3 and WM8960). The headphone output plays at 44.1 kHz with 1 to 8 voices. Old patches open with one voice. The oscillator interpolates wavetables stored in internal SRAM. Velocity determines the level of each note.

The audio task and I²S driver run on core 1. The USB and physical MIDI inputs, controls, and display run on core 0. MIDI sends notes through a bounded queue. The audio task reads updated parameters for each active block.

<a name="compiler-dans-vs-code"></a>

## Compile in VS Code

Open folder `firmware` as a working folder, then press `Ctrl+Shift+B` to compile. Normal updates then go through the USB editor. The task no longer automatically flashes the bootloader, factory presets, or boot metadata. The task uses ESP-IDF 5.4.1 and its Python 3.11 environment. The script also supports variables `IDF_PATH` and `IDF_PYTHON_ENV_PATH` if they are already defined. The first build downloads the TinyUSB dependencies.

In PowerShell, from this folder, the same commands are available.

```powershell
powershell -ExecutionPolicy Bypass -File .\idf.ps1 build
python .\tools\release.py
```

A/B operation, initial migration, manufacturing and recovery procedure are described in [UPDATES.md](UPDATES.md). The raw command `idf.py flash` remains reserved for initial manufacturing: it also writes factory firmware, factory examples and OTA metadata.

<a name="essayer-sur-la-carte"></a>

## Try it on the board

The screen displays the active module, the selected value and its parameter names at the bottom. **Osc** displays the waveform on the **Wave / PWM** page. The PWM adjusts Square's duty cycle from 1 to 99%. Going right after PWM, the second page shows **Pitch / Fine / Level**. Pitch transposes from −24 to +24 semitones and Fine adjusts from −100 to +100 cents. Patches with an Octave setting are converted to semitones when loaded. A patch can provide 125 user shapes in addition to the three internal shapes. The Wave page displays their name and curve. The PCM content is loaded into SRAM when the Wave changes, with a single active cycle per oscillator. The engine does not access the flash while it is rendering. **ADSR** features Attack, Decay, Sustain and Release. The modules declare the labels, units, initial values, limits and adjustment steps.

**Filter** follows ADSR in the menu and is placed between the oscillator and envelope in the audio chain. It offers **Bypass**, **Low-pass**, **High-pass** and **Band-pass**, with **2 poles** or **4 poles**, a frequency of 20 Hz to 18 kHz and a resonance setting. In bandpass, Cutoff adjusts the center frequency and Reso tightens the band. In low and high pass, Reso accentuates the response around the cutoff.

In 1.2, a curve shows cutoff, resonance and slope, with mode and order shown in small letters. Coefficient captures follow modulations at 10 Hz on an active voice. The curve returns to basic settings when no voice is active or audio load reaches 80%. Graphics calculations remain on the display core; [RELEASE-1.2.md](RELEASE-1.2.md) details the budget and testing.

The filter uses ESP-DSP biquads optimized for S3, on a single mono block in the graph (use Mono to convert a stereo branch). Core 0 calculates the coefficients for manual settings. With an LFO connected to Cutoff, the audio core calculates the coefficients per voice every four blocks and interpolates them. Each voice maintains its own filtering state. The bypass avoids filter processing.

The percentage at the top right indicates the average share of a block's budget used by note processing and audio rendering on core 1. I²S wait is excluded. The value is displayed to the tenth and checked once per second. To compare two settings, hold a note while the measurement stabilizes.

- The outer buttons below the screen cycle through settings, then move to the next module.
- The encoder changes the highlighted parameter.
- On a parameter, the middle button arms **MIDI Learn**. Move a USB or DIN CC controller to assign it to the parameter. A second press cancels listening. CCs follow the selected MIDI channel and use the parameter range. **Save patch** saves the assignments.
- The Menu button on the left opens or closes the module list. The encoder or outer buttons cycle through the list. The middle button confirms the selection. Modules of the same type are grouped together (Osc, Osc 2, Osc 3, then the other families). Menus display five lines. The settings pages remain unchanged.
- In **Menu → Settings**, **Voices** sets the polyphony, **Volume** controls the headphone output of the WM8960 and **MIDI Ch** selects Omni or a channel 1 to 16 for both MIDI inputs. At 0%, the headphone output is muted. At 77%, the gain is that of the old firmware.

## Patches

Press the encoder to open **Categories**, turn to choose a category, then validate with the central button under the screen. Turn to choose the patch in this category and validate with the central button to load it. From the patches, pressing the encoder returns to the categories. From the categories, it closes the menu. Loading cuts the current notes.

**User** always appears first. The other categories only appear if they contain patches: Bass, Lead, Pads, Keys, Pluck, Arp, FX, Drums. Old patches without the `category` field go to User. The editor allows you to choose the category in **Patch settings**, then save or resend the patch. The optional JSON field accepts `user`, `bass`, `lead`, `pad`, `keys`, `pluck`, `arp`, `fx`, `drums`. Saving from the device retains this field.

In **Menu → Settings**, go left from **Voices** (or right after **MIDI Ch**) to display **Save patch**. Validate with the central button to save the parameters and settings of the active patch. The asterisk indicates a change made since the last load or save. If the same patch has been replaced by USB in the meantime, **Reload patch** prompts to reload it before saving. A backup of a factory patch writes its custom version to the user partition. Without saving, reloading a patch restores the saved values.

- **Basic** takes up the chain Osc → Filter → ADSR.
- **Triple Osc** sums three oscillators in Mix, then passes through the same filter and envelope. Mix adjusts the level of each input and normalizes the sum by three to maintain headroom.

The engine prepares the audio plan for loading, then executes the modules in dependency order on core 1. It keeps the paths optimized for the above two chains. Custom graphs accept three Oscs, one Filter, one Amplitude ADSR, one Mix, three LFOs, two Env Envelopes, one MIDI, one Disto and one Delay at most, with a single Output and no audio loop. Each module must contribute to the Output. The Mix's unused inputs are silent and its gains remain normalized by three.

**Disto** can be placed in the audio system. It offers Soft, Hard, Drive and Mix. **Delay** processes the sum of voices, with up to two seconds per channel. It can be followed by other stereo treatments. Its buffers are reserved in RAM before loading a patch that uses it.

The factory JSON files in `patches/` are installed in SPIFFS during a standard flash. Patches sent via USB are saved in the NVS partition `userpatches`, which standard flash keeps. A complete erase of the flash also erases the user patches. The engine applies the settings and plan in RAM upon loading. Wavetables are shared between oscillators.

The application's USB serial port uses active DTR. Send an LF-terminated ASCII command and read the response before sending the next one.

- `LIST` returns `OK <nombre>\n`, then one `<index> <fichier>\n` row per patch, with indexes starting at zero.
- `GET <index>` and `CATALOG` return `OK <octets>\n` followed by JSON. The catalog provides ports, instance limits, and settings.
- `PUT <clé> <octets>` expects a user key consisting of `u` followed by 13 lowercase hexadecimal digits. After `READY\n`, send exactly the number of UTF-8 bytes announced (4096 maximum). The response `OK <index>\n` confirms the flash write. The same key replaces the user patch. The bank contains up to 64 patches, including factory examples, within the limit of 128 KiB of user NVS. The catalog announces `maxPatches: 64` and `patchCategories: true`. Samples and wavetables occupy their own partitions. RAM contains only the bank index and the active patch.
- Failure returns `ERR\n` or `ERR <cause>\n`.

User cycles are stored in the 640 KiB NVS partition `waves`. Each identifier is the 14-character hexadecimal SHA-256 prefix of the 2,048 little-endian PCM bytes. The JSON array `waves` sets the order of the cycles, with `Wave` equal to 3 for the first user cycle. USB exposes `WHAS <id>`, `WGET <id>` and `WPUT <id>`. The binary transfer uses 32 bytes for the NUL-terminated name, then 2048 PCM bytes. If the partition is full, the editor asks `WGC` to recover the place of cycles without reference in the recorded patches and in the current patch.

JSON version 2 and 3 formats describe each cable as `[source, cible, entrée]`. The input is numbered starting from zero, and `out` designates the hardware output. Missing settings use the initial value of the module. Factory files in version 1 format remain readable. Version 3 imposes mono/stereo port formats and an explicit stereo output.

The editor connects the **LFO** to the blue modulation inputs. The LFO is shared between the voices and starts from phase zero with each Note On accepted. It offers Sine, Square, Triangle, a frequency of 0.05 to 20 Hz and a bipolar depth of −100 to +100%. **Level** shifts the modulation from −100 to +100% around the base value. The engine bounds the ends of the sweep before applying the waveform. The LFO page displays the curve over one to eight periods and the value of the selected parameter. The `modulations` format uses `[source, cible, nom de l’entrée]` and `settings` contains the patch settings. The LFO can target Pitch and Level on the Output, Pitch, Level and PWM by Osc, as well as Cutoff and Reso on Filter. With an LFO connected to Cutoff, the base frequency corresponds to middle C (MIDI 60), then follows the note of each voice at the rate of one octave per octave played. At 25% Depth, the LFO sweeps an octave either side of center as long as it stays between 20 Hz and 18 kHz. Level shifts the center of an octave by 25 points. Existing patches that modulate Cutoff adopt this sweep. The Output Level affects the audio signal. The Volume setting affects the codec. Overall and Individual Pitch each add up to ±200 cents.

In the editor, purple MIDI ports connect outputs and inputs of the same name. In the presence of the **MIDI** module, connect Pitch to each oscillator which must follow the keyboard and Velocity to each oscillator whose volume must follow the velocity. Without a Pitch connection, the oscillator starts from middle C (MIDI 60). The Trigger input forces the reset of its phase. On an LFO, Pitch sets the speed around middle C, Velocity multiplies Depth and Trigger restarts the cycle. An **Env** envelope produces one modulation signal per voice. It is triggered on notes with implicit wiring, or by Gate/Trigger if the MIDI module is present. Patches without a MIDI module retain their keyboard and LFO retriggering behavior.

MIDI cables are stored in `modulations` with a fourth field which gives MIDI output. The learned assignments take the form `midiLearn: [[id, paramètre, numéroCC]]`. The identifier `$settings` designates the patch settings.

The application serial port is separate from the programming port displayed by the bootloader. The USB MIDI interface remains available in parallel.

1. Plug in the Modulox and choose its programming port instead of `COMx`. If necessary, put the card in bootloader mode to reveal the port. The flash replaces the current firmware.
2. After restarting, plug a headset into the Modulox. In MIDI software on the computer, send notes to output **Modulox Sine**.
3. Send A4 (MIDI note 69) and hold. You should hear a sine of 440 Hz with the initial settings, then its extinction at Note Off. A Note On of zero velocity also triggers the release.

Native USB port presents MIDI and serial interfaces after boot. If the programming COM port disappears, go back through the bootloader to flash again.
<a name="sampler-et-partition-de-samples"></a>

## Sampler and sample partition

The Sampler uses the 10 MiB SPIFFS partition `samples`. Its first deployment requires a flash of the bootloader and partition table with the usual `flash` command. The addresses of `userpatches` and `waves` remain the same. At first startup, the firmware initializes the samples partition if its space is empty.

Storage uses 16-bit mono PCM at 44.1 kHz. Each file is at most 1 MiB. The USB transfer verifies the hash before making the file visible. Only the files referenced in the chosen patch are loaded into PSRAM and the audio engine reads these buffers. The USB catalog exposes the Sampler when the partition and PSRAM are accessible.

<a name="horloge-et-sync-in"></a>

## Clock and Sync In

The Sync In jack includes GPIO48 and the pull-down of `libraries/groovuino/mb.h`. The interrupt captures rising edges and their timestamps, then transmits the events to the audio task via a fixed queue. Note and clock receptions use separate queues. The audio task applies events at the start of a block of 32 samples (approximately 0.73 ms at 44.1 kHz). Edge filtering accepts a minimum interval of 1 ms.

JSON field `routings` contains `[source, destination, entrée, sortie]` tuples. Value uses CV output. Trigger and Reset accept Trigger or Reset from a Clock, or Trigger from a MIDI/Arpeggiator. Run only accepts Run from a Clock. Regular settings remain in `modulations` and audio in `connections`. The compiler prepares the utility order and detects CV loops before installing the patch.

General clock, Sync modes and new modules are optional. Older patches retain the initial Free values for LFO and Delay. The two Delay buffers are allocated to patch preparation. The left line prefers internal RAM with a reserve of 48 KiB. The second prefers PSRAM. Chorus and Rotary also keep a reserve of 48 KiB during their allocations. None of these buffers are allocated during rendering.

<a name="extension-va"></a>

## VA extension

Unison and glide do not use any allocations during rendering. The oscillations of an Osc share its table in SRAM. Detune uses pre-computed reporting tables. At Unison=1 the mixing of copies is skipped. Mix=100 only plays the unison layer, Mix=0 only the simple sound (the copy phases continue to advance). Oscillation states are specific to each voice. Copies share filter and envelopes.

The glide interpolates the pitch into semitones, then the pre-calculated frequency ratios. The phase increments are interpolated at each sample between the terminals of the block, without exponential in the oscillator loop. It also follows the transposition of the Sampler (excluding Drum) and the Granulizer at the block cadence. Mono mode maintains up to 64 source/channel/note identities in a fixed stack. The new options are optional: Poly, Glide Off and Unison=1 preserve the behavior of old patches.

Noise, Sub, VCA, Ring Mod and Wavefolder keep their historical slots 27 to 31. Module and modulation masks use 64 bits. Old clues are preserved. The catalog announces `vaExpansion: true`. The indices of old parameters and CC assignments remain stable, and the parameter limit increases to 12.

The VCA smoothes the gain on a block and lets the CV envelopes finish after Note Off. Both Ring Mod inputs are validated upon loading. The Wavefolder operates at the nominal audio frequency, with a DC suppression filter at 20 Hz. It does not involve oversampling.

<a name="graphe-stéréo"></a>

## Stereo graph

The catalog exhibits `stereoGraph: true`, `inputChannels`, `outputChannels` and `sharedEffect`. Slots 32–39 add three Pan, Chorus, Rotary, Stereo, Mono and Stereo Mix. The menu selection masks are also 64 bits. Converters without parameters are omitted from these menus. Module settings and MIDI/CV cable format are retained.

The compiler distinguishes nodes by voice from common effects and their successors. He prepares up to twelve warning buses, used only at the borders between these parts. The mono buffers are not doubled: eight straight buffers are reserved only for slots that can produce L/R. Basic/Triple mono paths retain their direct rendering. Existing sine tables are used for pan and effect modulations.

Chorus, Delay and Rotary are processed only once per block, after the sum of the voices. A dry branch can join a common effect via Stereo Mix. Mono also allows you to return to common Filter, VCA, Disto or Wavefolder. The compiler refuses an audio ADSR or a voice command in this common part. Module validation controls their port formats.

Version 1/2 patches keep their historic mono rendering. The new Delay Mode remains usable from these patches on the synth, because their Delay was terminal. When opened, the editor migrates to version 3 by inserting visible converters. The final limiter applies a common gain to both channels, determined by the largest peak, to preserve stereo position. The sample preview is added to both output channels.

## Reverb (1.4.0)

The **Reverb** module is a common stereo effect, limited to one instance per version 3 patch. Place Pan or Stereo before it for a mono source. It can be followed by Delay, Chorus, Rotary, Stereo Mix or Mono. Its five parameters accept a global LFO/utility and MIDI Learn: **Decay** (200–10,000 ms, nominal decay without damping), **Damping** (0–100%, treble damping), **Pre-delay** (0–100 ms), **Width** (0–100%, reverb width) and **Mix** (0–100%, 0 keeps the dry signal exactly).

The array of eight orthogonal matrix delays, its input streamers, and the stereo predelay use 99,792 bytes of float buffers in PSRAM, allocated solely for preparing a patch that uses Reverb. States and parameters remain in internal SRAM. The buffers are preserved for subsequent loads. An allocation failure refuses the new patch. Rendering does not allocate or clear buffers. The reset hides the previous data with counters. The settings are smoothed on a block. Feedback gains are recalculated only if Decay changes. The queue continues after Note Off and resets when the patch changes.

The 8/16 MiB PSRAM profiles share this algorithm and the partitions remain the same. The catalog announces `reverb: true`. The editor allows offline preparation and blocks sending to firmware without Reverb. `tests/run-reverb-test.cmd` checks impulse responses, decay, damping, predelay, width, dry signal, reset, CV bounds, stability and tails in an eight-way graph. Real-time loading and sound quality still need to be verified on physical cards.

## FM4

Slot 40 adds a mono FM4 source, with four sinusoidal operators and eight architectures with feedback on the first operator. The catalog announces `fm4: true`. The MIDI ports are Pitch, Velocity and Trigger. CV inputs are Pitch, Depth, Feedback and Level. ADSRs are operator specific and their releases keep the voice active without additional audio ADSR. The engine does not calculate muted voices.

The phases use 32-bit accumulators and the SRAM sine tables already present. The phase modulation is calculated at each sample, with integer multiplication and unsigned overflow. Frequencies and coefficients are prepared at block rate. No buffer is allocated during rendering. Level and depth adjustments are smoothed. This engine is not an exact emulation of the YM2612 registers, envelopes or converters, and does not feature a DX7 import.

FM4 exposes thirty parameters. The lines of the other modules remain at twelve elements: only FM4 and its MIDI Learn line have extended storage. The parameter pages are described by the module, and the parameter presence masks change to 64 bits. The USB catalog response buffer increases to 20 KiB (24 KiB since 1.6.0), with the same limit in the editor.

FM is added at the end of the parameter list of the first Osc only. Osc 2 is an implicit audio dependency of Osc 1 when both are present, even without an audio cable output from Osc 2. The modulator is read before its output gain and calculated only once per voice. FM=0 keeps the path without modulation. The rendering order includes this dependency in both generic and optimized paths. Old parameter indices and patches without FM remain compatible.

<a name="entrée-audio-et-enregistrement"></a>

## Audio input and recording

I2S0 now works in duplex: TX keeps its settings, RX receives on GPIO4, with the same clocks, MSB/left-justified format, 16 bits and 44.1 kHz. RX has four DMA buffers of 32 stereo frames. Its channel remains deactivated outside recording and outside patches using INPUT, without reading or copying inputs in the normal loop of a patch without INPUT. The RX overflow callback is in IRAM. A loss of data or a read error interrupts the capture and displays Input error.

The WM8960 uses the INPUT1 → PGA → boost → ADC connections of the Arduino Granulizer: PGA at 0 dB, boost at +29 dB, digital ADC at 0 dB. No direct feedback from the input to the headphones is enabled. The capture keeps the left channel, like the old project. Files remain compatible with existing mono sources. The analog level and the effective input remain to be verified on the hardware.

The tap buffer has a maximum of 220,500 samples, or 441,000 bytes in PSRAM. The audio task copies the RX blocks to mono and publishes the full take after disabling RX. The graph and MIDI notes are paused during capture and saving. A dedicated task on the control core calculates the hash then writes the socket via a 4 KiB SRAM buffer. No flash access or allocation takes place in audio capture. In the event of a backup failure, the buffer remains available for Retry.

Before hashing and writing, `Recording::prepare` processes the PCM in place: 30 ms cut at the head and 170 ms at the tail, 2 ms fade at both edges, then peak normalization to 32767. The cut budget is limited to half of a short take. The calculation correctly processes -32768 and silence, without allocation. `recording_prepared` prevents new processing during a Retry. The hash and duration relate to the PCM processed. The storage task remains on the control core, under display priority. The Processing/Saving state displays a global message without loading a sample or reading its metadata in flash.

SampleStore serializes its accesses and reserves writing at the socket. An existing USB transaction is not interrupted to begin a take. The name is separate from the PCM and can be replaced without changing the hash. Name files use a fallback replacement `.old`, readable after an interruption. The PCM commit checks the hash and uses the existing temporary file. Two identical takes share the same file. The sample selected in the library is loaded into PSRAM and can be listened to independently of the patch.

The Samples view keeps the name and metadata cached. A sample change already provides its name. A new reading only takes place if the storage revision changes, especially after a USB rename. Periodic recording time tracking does not replay these files, and no metadata refreshes are performed during a take/save.

The first Sampler screen shows Sample/Play/Start/End and the two slice markers. The module provides `menu_order` and its pages in `ModuleParameters`: only the presentation indices are reordered. JSON and MIDI Learn parameters keep their historical indices. CCs use `parameter_position` to find the visible position. The curve is cached on this screen. Moving the terminals redraws the markers without access to the files. The Granulizer keeps its current pages.

The catalog announces `sampleLibrary`, `audioRecording` and `maxRecordingSeconds: 5`. **SLIST offset** returns a JSON object containing at most 32 `items` (`id`, `name`, `bytes`) and `next` (next offset or null). SGET retrieves the PCM and SNAME renames an existing sample. New commands received during a socket return `ERR recording-busy`. The partitions do not change: `app-flash` is sufficient for this update.

`samplePreview` and `sampleDeletion` announce two additional orders. **SPREVIEW hash** returns 1028 bytes: the number of frames in uint32 LE, then 256 min/max pairs int16 LE. A single opening of the file and a temporary buffer of 4 KiB are enough, without loading another sample into PSRAM. The editor caches this curve and serializes the queries during a quick selection. The preview does not modify the local library.

**SDELETE hash** goes through the same coordinator as the hardware Delete. It checks the references of the loaded patch, including unsaved ones, then all saved patches. A failure to read or analyze a patch blocks deletion. Transactions and holds in progress also block it. Audio is paused during erasing. A library audition is detached before freeing its buffer. The PCM, its name and the `.old` fallback are removed together. Other samples are not affected. The hardware confirmation memorizes the revision of the selection and refuses to erase another sample if it has changed between the two presses.

The `tests/recording_test.cpp` handheld test checks exact duration, left channel, last block terminal, early shutdown and save states. It does not simulate the codec or I2S interrupts. Windows compilation of the component asks GCC's garbage collector to work more often to reduce its peak memory, without changing the optimization of the produced code. On a loaded PC, build with a single job (`ninja -j1`).


<a name="télémétrie-de-ressources-150"></a>

## Resource Telemetry (1.5.0)

`resourceTelemetry: true` announces the USB command **RESOURCES**. Its JSON version 1 response contains `psramTotal`, `psramFree`, `psramLargest`, `internalFree`, `internalLargest` (bytes), the buffers already allocated in `allocatedEffects` (Delay/Chorus/Rotary/Reverb), and `timestampMs`. `cpuAverage` and `cpuPeak` are percentages of the audio core's rendering budget, over the last second; `overBudgetBlocks` counts the blocks whose processing exceeded 32/44100 seconds. This is not an I2S loss counter. `cpuValid` is false at startup and for a window containing pause, save, or update. Heap metrics and JSON allocations remain on the control core. The audio core only publishes atomic counters. No heap reading is added to it.

Reverb 1.5.0 avoids the addition of ramps with constant parameters and shares the calculation of the predelay between L/R with a bounded loop. A temporary PC comparison to version 1.4.0 verified 320,000 bit-for-bit identical stereo frames, with parameter scanning. The alternating PC benchmark (median of five trials of 80,000 blocks) gave approximately 195 ms before and 154 ms after. These times do not measure load or gain on the ESP32-S3/PSRAM. Listening and new on-board CPU measurements remain necessary.

<a name="decimator-bitcrusher-compressor-et-tb-303-160"></a>

## Decimator, Bitcrusher, Compressor and TB-303 (1.6.0)

Four modules are added at the end of the catalog, without moving the historical slots: Decimator (42), Bitcrusher (43), Compressor (44), TB-303 (45). The catalog announces `simpleEffects: true` and `tb303: true`. The five new modulation inputs occupy ports 59–63: Rate, Bits, Threshold, Cutoff and Reso. Masks remain 64-bit, with control of bit 63. All parameters support MIDI Learn. The patches are in version 3.

- **Decimator**: mono input/output, Rate from 100 to 44,100 Hz and Mix. Fractional hold at the chosen frequency, without intentional anti-aliasing. Rate=44,100 keeps the signal. Mix=0 gives the dry signal. The state is voice independent and maintains cadence between blocks.
- **Bitcrusher**: mono, Bits 2 to 16 and Mix. Quantization signed at exactly 2^Bits levels for Bits<16. Bits=16 is an explicit bypass. The full positive level is one step lower than the full negative level.
- **Compressor**: Stereo effect common to vocals, L/R linked gain, Threshold (-60 to 0 dB), Ratio (1:1 to 20:1), Attack (1–100 ms), Release (10–1000 ms), Makeup (0–24 dB), Mix. A peak detector calculates the target over the block of 32 frames. The gain is smoothed per sample. There is no lookahead buffer or additional block latency, no logarithm or power per sample. This is not a brickwall limiter: transients pass according to Attack. The existing output limiter remains active.
- **TB-303**: Mono, Cutoff (200–20,000 Hz), Reso (0–95%), Drive (0–24 dB), Mix. Core adapted from Open303 TeeBee mode TB_303, in float at 176.4 kHz, with four coupled stages and high pass feedback of 150 Hz. The input is interpolated four times and a low pass Butterworth of order 4 at 18 kHz precedes decimation. The coefficients are smoothed on the block. They are only recalculated when cutoff/resonance changes. Drive adds input saturation independent of the original core. The resonance is bounded under the self-oscillation. State/output guards avoid non-finite values and runaways. This port is not an exact emulation of the full JC303 voice: oscillator, accent, slide and network output are excluded.

For a channel: Osc → TB-303 → Decimator → Bitcrusher → ADSR → Stereo → Compressor → Output. The three mono inserts can also follow a common part via Mono. Then return to stereo via Pan or Stereo. An Env modulation per voice is refused after a common effect. Use an LFO or global utility in this part.

The new states are static in internal SRAM (60 bytes per TB-303 state, or 540 bytes for eight voices and the common state), without PSRAM buffer or allocation in rendering. They are available on both cards. Going to 16 MiB of PSRAM does not reduce their CPU cost. The actual load, in particular TB-303 x4 with eight voices and under modulation, remains to be measured on the Modulox. The editor displays the new CPU costs as unscaled. The 16 MiB/1.5.0 user reference of the old modules is retained as an explicitly provisional extrapolation in 1.6.0, with the existing margins.

Reference MIT files and their attribution are in `third_party/open303`. Upstream revision: `305ad279cf864e7954c6db47612645befb36956c`. AGPL dfl files are not used. `tests/run-insert-effects-test.cmd` compares the float core to unchanged double upstream files with a math shim, checks filter response, extremes, effects, stereo link and per-voice/common paths. This validation on PC does not replace listening to or measuring the real time budget of the card.

Since 1.6.0, the USB catalog is serialized one type at a time and uses a response buffer limited to 24 KiB. The limit is also noted in the editor. This serialization reduces the internal heap peak during CATALOG.

## INPUT (1.7.0-dev, local)

Slot 46 adds the shared mono INPUT source. The historical slots and the 64 CV ports are preserved. Level (0–100%) accepts MIDI Learn and smooths out on a block. The catalog announces `audioInput: true` and `sharedSource` to distinguish a common source from common stereo effects.

The compiler marks INPUT and its descendants as common: the capture remains audible without MIDI and is never multiplied by polyphony. The synthesis branches sum to the existing boundary. Mono and stereo effects reuse their common states. Downstream audio ADSR and voice modulations are refused. The microphone level is in PCM units in this part of the graph. The final limiter and headphone volume remain common.

`AudioInputStream` is the sole owner of RX on audio core. It separates stopped, live and recording modes, with deactivation before changing ownership. Live, I2S reading with zero timeout, drainage limited to four blocks and conservation of the most recent. An empty, incomplete or erroneous read does not replay any previous data. The two 32-frame stereo buffers occupy 256 bytes on the audio stack, without allocation or PSRAM copying. DMA sizes and existing clocks are preserved.

The block is 0.726 ms. It is not a measure of round trip latency. TX/RX DMA, codec conversion and effects are added. Actual latency, underruns under load, microphone monitoring and recovery after recording remain to be validated on both cards. No firmware is flashed or released by these local tests.

<a name="haut-parleur--settings--speaker-170-dev1-local"></a>

## Speaker: Settings → Speaker (1.7.0-dev.1, local)

In Settings, scroll **Save patch** with the right arrow to reach **Speaker**, then press the center. The arrows choose **Output** or **Level**. The encoder adjusts the output (Off, Left, Right, Stereo) or level (-60 to 0 dB, initial -30 dB). Center: return to Settings. On I2C error, the central button explicitly asks Off and allows you to retry the shutdown. The physical menu and its USB mirror use the same page.

These settings are hardware global, retained during patch changes but never saved in a patch, nor assignable by MIDI Learn. The speaker always restarts Off. The twelve Settings parameters and the Save patch history index remain unchanged.

Task `codec_speaker` on the control core receives a coherent atomic request and performs I2C writes with a delay of 20 ms per attempt, without an infinite retry loop or hot ESP_ERROR_CHECK. The audio engine, I2S clocks and PLL are not restarted. The existing DCLK, SYSCLK/16 (705.6 kHz to 44.1 kHz), already fits the recommended range of 700–800 kHz.

The sequence first cuts the volumes, the Class D drivers and their PGAs, preserves the reserved bits of R49 (0x037), activates the thermal protections and leaves ACGAIN/DCGAIN at 1x with the reserved bits of R51 (0x080). It powers only the desired PGAs, activates the playerrs with the clock already stable, then starts from -73 dB and increases by 1 dB every 10 ms towards the setpoint. The setting ceiling is 0 dB. The speaker and headphone volumes are independent. Headphone volume registers, DAC routing, and mic input do not change during these transitions. Left and Right broadcast their respective channels.

In the event of an error, shutdown of the amplifier attempted with a limited number of writes, then error locked: no retry of switching on until a new Off command has been applied. A bus error does not confirm the physical state of the outputs, which the screen indicates. USB DIAG diagnostic retains `speaker_write` in case of registry error. Its `reset` field distinguishes in particular a brownout from a watchdog. Failure to create the optional task leaves the HP Off without preventing the synth from starting.

Old local Arduino library contains unbounded `while(!ret)` loops during bit writes. A hot NACK can therefore block. Its `disableSpeakers()` also calls the headset shutdown functions. These findings do not prove the exact cause of the old resets: power supply, charging and HP connections remain to be checked.

Reference: [manufacturer sheet WM8960 rev 4.4](https://cdn-learn.adafruit.com/assets/assets/000/096/503/original/WM8960_v4.4.pdf?1603825540=), pages 41–45 and 49, registers R26/R40/R41/R49/R51. The outputs are BTL: the HP is connected between the + and - terminals of its channel, never between an HP and GND terminal, and the returns of the two channels do not meet. The wiring, impedance and SPKVDD of the current assembly are not known. On November 25, 2026, the user confirmed the HP was working on his mount, with intermittent I2C errors recoverable by repeating the command. This feedback does not constitute an electrical qualification nor an exhaustive test of the two models. Automatic tests do not flash. Start at low level after checking the assembly. A power drop is not corrected by a sequence of registers.

<a name="phaser-et-flanger-180-dev-local"></a>

## Phaser and Flanger (1.8.0-dev, local)

Added slots 47 and 48, without moving existing slots. Both effects are stereo and shared, processed only once after the sum of the voices, including continuously with INPUT without MIDI note. Limit: one instance of each. The catalog announces `modulationEffects: true`. Settings and ranges: see the publisher's README. MIDI Learn is available, no new CV ports.

Phaser uses six first-order all-passes per channel, logarithmically swept frequency, interpolated coefficient on each block, bounded bipolar feedback. Flanger uses two lines of 1024 PCM16 samples with fractional interpolation, swept delay, and bipolar feedback. The two LFOs are phase shifted L/R. The preparation allocates 4096 bytes for Flanger. No allocation or transcendent function per sample. Phaser only uses fixed states. The histories are invalidated when changing the patch. Blending and feedback are smoothed across a block. No lookahead or audio block added.

Telemetry `allocatedEffects` includes Flanger. The editor takes into account his retained memory. No ESP32 CPU metrics are claimed for these effects.

Host test: `tests/run-modulation-effects-test.cmd` (bypass, L/R separation, processed signal, extremes of settings, feedback ±90%, extinction, real INPUT graph and reset). Editor test: `node --test editor/tests/modulation-effects.test.mjs`. Hardware monitoring remains to be validated.
