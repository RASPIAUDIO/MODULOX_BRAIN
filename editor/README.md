# Modulox Patch Editor

<a name="configurateur-web"></a>

## Web Configurator

Open [the Modulox configurator](https://raspiaudio.com/modulox/configurateur/) in Chrome or Edge, connect the Modulox via USB and click on **Connect via USB**. The browser asks to choose the port. Patches, samples and updates pass directly between the browser and Modulox.

The flag at the top opens the language menu. The configurator uses the browser language by default if available, or French. A language chosen in the menu is kept in the browser. The offline ZIP also includes translations and flags.

Open **Keyboard** at the bottom of the page and click on **Enable MIDI** to play the patch loaded on the Modulox. Allow MIDI in Chrome or Edge, then play with the displayed keys, mouse, finger, or computer keyboard. The sound comes out of the Modulox. Channel 1 is suitable for Omni mode patches. For a patch set to a specific channel, choose that channel in the drawer. Holding a key down prolongs the note. Enable **Hold** so that notes continue after releasing the keys. Playing a note again stops it. Turn off **Hold** to release all held notes.

Under **Modulox screen**, choose **Emulator beta**, the model (32/16 MiB or 16/8 MiB) and the firmware (1.8.0-dev, 1.7.0-dev.1 or 1.3.3), then click on **Start**. The keyboard at the bottom opens at startup. Sound comes from the computer. **Connect a MIDI keyboard** allows you to play with an external keyboard. You can turn the virtual encoder with the scroll wheel or arrow keys.

To try another A/B build of Modulox Brain 2.0, choose the corresponding model and select its application `.bin` in **Optional firmware file**. The browser maintains the virtual memory of each firmware. **Stop**, then **Reset memory**, returns this firmware to factory state. The audio input jack is silent during beta. See the [emulator core and its build instructions](emulator/README.md).

To publish the editor, launch `node editor/build-web.mjs` from the root, then serve the content of `editor/dist/` over HTTPS. This script prepares the preset index and the two examples with the files already present in the repository. The server should serve `.mjs` modules as JavaScript and redirect the folder address to its version with a trailing slash.

To use a personal Windows launcher patch, export the `.modulox.json` file from the local editor, then open it in the web configurator. Folder selection and browser drafts are specific to each address.

<a name="lanceur-windows-hors-ligne"></a>

## Offline Windows Launcher

The Firmware panel also offers **Install factory firmware…** to program a new card or completely reset a Modulox in BOOT. This action replaces its 16 MiB, after identification and explicit confirmation. The image is included offline. See [Factory installation guide](INSTALLATION-USINE.md).

On Windows, double-click `lancer.cmd` or type `.\lancer.cmd` in PowerShell from the `editor` folder. The launcher uses Windows PowerShell, starts a small, hidden local server and then automatically opens Chrome (or Edge) in an application window. Python and Node.js are not required. Internet is not necessary: everything is served from `http://127.0.0.1:8765/`. `arreter.cmd` stops the server. Just closing the browser leaves it available in the background. A new launch reuses the same instance.

To distribute the standalone Windows version, run `powershell -NoProfile -ExecutionPolicy Bypass -File editor/build-offline.ps1` from root. ZIP `editor/releases/Modulox-Windows-offline.zip` contains the application, 40 presets, resources, launchers and instructions. The user extracts the ZIP and double-clicks `lancer.cmd`, without administrator rights or additional server engines to install. You must already have Chrome or Edge browser installed. The launcher does not modify the system's PowerShell execution policy. Its option applies to the launched process.

The standalone server uses .NET sockets, bound only to the local loopback address. It serves a limited list of files and does not support patch writing. The shutdown button goes through a dedicated local session. Do not launch another server on port 8765 at the same time. For developers, `python editor/serve.py` and `node editor/serve.mjs` remain available. They do not automatically open the browser.

<a name="créer-et-transférer-un-patch"></a>

## Create and transfer a patch

1. In **Patches**, click on **New patch** or select a patch in the bank and click on **Configure**. Only one patch remains being edited. The **Editor** tab allows you to find it.
2. In **Wiring**, drop the modules in the graph or click on their name in the palette. Move a module by its title. To wire, drag an output port to an input port, or click on both ports one after the other. Each input accepts a single cable. The inspector allows you to remove cables and modify the parameters of the selected module.
3. Connect the graph to **Output**, then connect the USB port of the Modulox application, for example COM7. **Send to Modulox** saves the patch in flash. Press the synth encoder to open **Patches**, then choose the patch and validate with the central button.
4. **Read patches from Modulox** updates the bank while keeping the open patch intact. **Replace on Modulox** updates the original patch, even after a name change. A successful submission closes the patch editor.
5. **Save to my folder** writes a real `.modulox.json` file to the computer, with the patch, its waveforms and samples. **My patches → Choose my patches folder** allows you to choose this folder. Old browser patches remain accessible in **My patches**.
6. **Delete** removes the selected patch from Modulox after confirmation. Removing and replacing factory patches requires firmware with USB capability `patchManagement`. After a deletion, reload a patch on the synth before using its Save control on the device.

**Modules** opens or folds the palette, closed by default to save space for the graph. Six families allow you to choose the modules: **Generators** (Osc, Sampler, FM4, Granulizer, Noise, Sub), **Effects** (Filter, TB-303, Disto, Decimator, Bitcrusher, Compressor, Ring Mod, Wavefolder), **Time effects** (Delay, Reverb, Chorus, Rotary), **Modulation** (ADSR, Env, LFO and CV utilities), **MIDI & Clock** (MIDI, Clock, Arpeggiator) and **Routing** (Mix, VCA, Pan and stereo conversions). Only the selected family is displayed. Click, drag and drop, and instance counters remain available. The **Parameters** view groups the settings into panels by module. The **Firmware** reception panel reads the Modulox version, compares the available version and allows the USB A/B update, with confirmation and verification of the restart. **Choose a file** allows offline installation. Old Modulox must first be migrated once to A/B partitioning. See [firmware procedure](../firmware/UPDATES.md).

The wiring surface is at least 1,800 pixels high and can be scrolled vertically. Moving modules down automatically enlarges the surface, with a reserve of 300 pixels under the modules.

The editor reads the parameters and their default values via the USB catalog. Old firmware remains read compatible with the integrated catalog. Editor firmware is required for writing.

The bank supports 16 patches in total, including factory samples. A patch can contain up to three Oscs, three LFOs and three Pans, as well as other modules depending on the palette limits. Orange cables are mono. Turquoise cables carry L/R. Feedback loops are denied.

<a name="écran-du-modulox"></a>

## Modulox screen

Connect the Modulox via USB and open **Modulox screen**. The tab displays the same menus and settings as the physical screen. Use **Menu**, arrows and **Confirm** as on the physical device. Click on the encoder to push it in, or turn it with the wheel, the arrows on the keyboard when it has focus, or the buttons **−** and **+**. Changes made on the physical controls are also reflected in the browser.

The function is available from firmware 1.3.3 on 16/8 MiB and 32/16 MiB models.

<a name="banque-de-patches-sur-le-serveur"></a>

## Patch bank on the server

The bank includes **40** presets: 9 basses, 8 leads, 7 pads, 8 keyboards, 6 FX and 2 percussions. The details of the sounds are in [PRESETS.md](PRESETS.md). The basses and leads employ three VA oscillators. The other families also use FM4, AKWF tables, noise, Ring Mod, Wavefolder and Granulizer. The necessary waveforms and textures are automatically loaded from the server into the browser libraries, then sent with the patch via USB. No manual WAV import is necessary.

**Factory Presets** lists the JSON files in the `editor/dist/presets` folder. The Python and Node launchers discover these files each time the list is opened. After updating the server, restart the launcher and refresh the page. Clicking on a name opens a copy in the editor; **Send to Modulox** then transfers it. Server files are maintained independently of the browser.

First test: **VA Iron Bass**, mono VA bass with three oscillators (two detuned squares and a triangle at the lower octave), four-pole low-pass filter with dedicated envelope, amplitude ADSR and soft distortion set to 60%. Centered output, 65 ms legato glide. Try around MIDI 36–48. Without a MIDI module, the keyboard and envelopes are implicitly routed by the engine. No WAV or external samples required. This patch uses VA functions from recent firmware. The server bank can exceed the 16 Modulox slots. Flash transfer remains limited to 16 simultaneous patches.

<a name="patches-personnels--fichiers-sur-lordinateur"></a>

## Personal patches: files on the computer

In **My patches**, choose **Choose my patches folder**. Chrome or Edge displays the folder picker and asks for read/write access. This choice is up to each user. The browser memorizes the folder reference; **Refresh** re-requests access if the permission has expired. A public hosting must use HTTPS. The local address `127.0.0.1` is also suitable.

**Save to my folder** creates a new copy, without overwriting existing files. The `.modulox.json` file contains the graph, settings, MIDI Learn, layout and PCM of each necessary resource. It remains usable if browser data is cleared. The chosen folder is never sent to the server: the servers only provide the application and factory presets. No accounts or remote storage services are required.

**My Patches** lists the `.modulox.json` files in the folder. Clicking on a file opens a copy in the editor. **Import a file** also opens a file from another computer. It is not modified. To save your changes, use **Save to my folder**. **Export File** downloads the same full backup, even if the browser does not offer a folder chooser.

Resources are verified by SHA-256 before import. Incomplete or corrupt files are rejected and do not replace the current patch. A graph under construction can be saved to disk, but USB sending always requires a complete and valid graph. Plain old JSON is accepted. Their external resources must already be present in the browser's libraries.

The browser still retains the working draft and libraries used during editing. This does not replace recording to disk. Old saves remain under **Old browser saves**: Open each patch, then save it to the folder for conversion. If a resource exists only on the Modulox, connecting it allows it to be read via USB before recording. If it is missing, the backup explicitly fails rather than producing an incomplete file.

Verification: `node editor/tests/patch-files.test.mjs` tests the round trip of the 40 presets and their PCM, corrupted files, drafts and disk write errors without overwriting existing files. `node editor/tests/personal-folder.test.mjs` checks interface actions, folder permissions, and the absence of personal HTTP requests.

<a name="réglages-et-modulation"></a>

## Adjustments and modulation

**Patch Settings** opens the Voices, Volume and MIDI Ch settings. Fine and PWM can be found in the inspector of each Osc. To use an LFO, remove the module, then connect its blue output to the blue inputs of Osc, Filter or Output. On an oscillator, PWM acts with the Square form.

A patch can use up to three LFOs and two **Env** modules. The blue modulation outputs connect to the blue inputs. The **MIDI** module exposes Pitch, Velocity, Gate and Trigger on the purple ports. Connect ports with the same name. With this module, wire Pitch to the Osc which must follow the keyboard and Trigger to the LFO which must restart with each note. **Delay**, **Chorus** and **Rotary** wire into the stereo. They can follow each other and mix with a dry path.

<a name="formes-donde-wavekids"></a>

## Wavekids Waveforms

The **Waveforms** tab opens the cycle library. From the editor, **Waveforms of patch** also allows you to assign shapes to the patch. Click on **Import WAVs** and select one or more 16-bit PCM mono WAV files, each containing one cycle. The importer resamples the cycles to 1024 points using linear interpolation with loop splicing and retains the WAV gain. Click on the name to display the curve, then check the shapes to put in the patch. **Add results to patch** adds filtered WAVs up to the limit of 125. The library remains in this browser.

Then choose one of the forms added in the list **Wave** of an oscillator. **Send to Modulox** transfers the missing cycles then the patch. For a shape already present on the Modulox, its preview can be downloaded on demand in the editor.

## Sampler

1. In **Samples**, import your WAVs or click on **Import Sampbrain2 demos**. The browser converts them to 16-bit mono PCM at 44.1 kHz and stores them in its local library. Each sample can occupy up to 1 MiB after conversion, or approximately 11.9 seconds.
2. In **Wiring**, add a **Sampler**, connect its output via **Pan** or **Stereo** to **Output**, or the rest of the graph, then choose a file in **Sample**. A patch can contain up to three Samplers.
3. **Root** sets the MIDI root note, **Pitch** and **Fine** transpose the playback, and **Start** and **End** set the percentage slice. **One-shot** plays the slice to the end, **Gate** follows the note and **Loop** loops as long as the note is held. **Drum** plays the slice at fixed pitch on the single Root note. **MIDI Ch** is 0 for Omni.
4. Sends the patch to Modulox. Missing files are sent automatically. **Store on Modulox** also allows you to transfer a sample individually from the library.

On the Modulox, the first Sampler screen includes **Sample, Play, Start and End**. The encoder modifies the selected command. The central button triggers Play or MIDI Learn to Start/End. Two lines on the curve indicate the slice: green at the beginning, orange at the end. The curve remains cached during these adjustments. The following pages group Root/Pitch/Fine/Level, then Mode/MIDI Ch. Saving the slice remains explicit with Save patch, like the other parameters.
5. Choose the patch on the Modulox. Its samples are loaded into PSRAM before playback and the buffers are shared if several Samplers in the patch point to the same file.

<a name="input--entrée-micro-en-direct-170-dev-validation-locale"></a>

## INPUT: Live mic input (1.7.0-dev, local commit)

In **Modules → Generators**, **INPUT** exposes the left mono channel of the Modulox audio/mic input, like the recorder. It works without MIDI notes and only once for the entire patch, even with eight voices. **Level** adjusts its level from 0 to 100%, with a one-block transition.

Examples: **INPUT → TB-303 → Stereo →** Output, or **INPUT → Stereo → Reverb →** Output. Stereo or Pan converts the mono signal before a stereo effect. To modulate its amplitude, use a VCA with an LFO or global control. An audio ADSR or a per-voice envelope is not placed after this common source. Level supports MIDI Learn.

Patch `examples/INPUT-Reverb.json` is ready to open via **Import file**. This version remains local: install the `1.7.0-dev` firmware of the correct model via the Firmware panel of the local editor before sending. A device equipped with old firmware allows the patch to be prepared, but the sending of INPUT remains blocked until the update.

RX operates at 44.1kHz with the same I2S clocks as the output. Processing uses blocks of 32 frames (approximately 0.73 ms), without new audio file or flash access. Live playback does not block. After a delay, the old blocks are abandoned to resume the most recent one. An absence of data produces silence, without repeating the previous block. Total latency includes DMA, codec and effects. It remains to be measured on hardware.

Recording suspends live playback while recording and saving. Changing patches, pausing audio, or initiating an update stops RX. The recovery is off to a fresh start. No additional PSRAM buffer is allocated for INPUT. Listening and material transitions remain to be validated before publication.

## Granulizer

Add a **Granulizer** in **Wiring**, choose a file in **Sample** and connect its output to the graph. It shares the Sampler's library and PSRAM buffers. On the Modulox, the **Sample / Play** screen displays the waveform, allows you to change files and listen to it. **Save patch** stores the choice.

**Start** and **End** delimit the reading area. **Size** adjusts the duration of a grain, **Density** the number of starts per second, **Speed ** the scanning of the area and **Spray** the dispersion of the starts. At **Speed = 0**, scanning is fixed. A negative speed reverses the sweep. **Window** offers Hann, Triangle and Rect. **Pitch** transposes the grains and **Level** adjusts their level. Each setting has a CV input usable with an LFO or envelope. The engine limits overlap to eight simultaneous grains per voice.

<a name="horloge-arpégiateur-et-contrôles"></a>

## Clock, Arpeggiator and Controls

In **Patch Settings**, choose **Clock** from Internal, USB, DIN or Sync jack. **BPM** sets the internal tempo. **Run** authorizes reading. **Jack PPQN** sets the number of pulses per quarter note for the physical jack (1, 2, 4 or 24, initial value 2). **Clock loss** chooses to stop or continue at the last tempo when an external source disappears. USB and DIN clocks are independent of the note channel and follow Start, Stop, Continue and Song Position Pointer. In the absence of MIDI transport, the pulses received start synchronization.

The **LFO** and **Delay** feature **Sync** and **Division**. The LFO maintains its free frequency when Sync is deactivated. **Phase** shifts its cycle. The Delay time is limited to two seconds, including in sync.

The **Clock** module exposes green Trigger, Reset, and Run outputs. Trigger follows its Division, Reset marks the restart and Run indicates that the transport is running. The Trigger and Reset inputs accept pulses, and Run plugs into a Run input. The MIDI module Trigger can also trigger utilities or reset an LFO.

**Arpeggiator** memorizes held notes and produces an Up, Down, Up-down, Played or Random arpeggio. Set Division, Gate and Octaves, then wire its Pitch and Velocity outputs to the oscillators. Without a wired Trigger input, it uses the common clock. Note routing applies to the entire patch. The On setting allows you to return to direct play. When Trigger is wired, Division is grayed out in the editor and hidden on the Modulox: each pulse received advances the arpeggio. Disconnecting Trigger restores the stored division. The Reset and Run cables do not disable it.

**S&H** memorizes its CV **Value** entry at each Trigger and retains this value. **Random** produces a random value at each Trigger, with Depth and Offset. **Gain/Offset** transforms the amplitude and center of a CV. **Slew** limits its rise and fall speed, with Rise and Fall. CV outputs can be wired to Value or blue parameter inputs. Loops are refused. An envelope-fed chain is evaluated separately for each voice and is intended for voice parameters rather than common effects.

<a name="synthèse-va--unisson-jeu-et-nouvelles-briques"></a>

## VA synthesis: unison, play modes, and modules

Each **Osc** has **Unison** (1 to 4 oscillations), **Detune** (maximum cent deviation, symmetrically distributed) and **Mix**. At 1, the simple sound is preserved. From 2, Mix doses the simple sound and the layer of detuned oscillations. Level regulates everything. The layer is averaged to keep a level margin. This does not change the gain of MIDI voices. On the Modulox, the three pages are Wave/PWM, Pitch/Fine/Level, then Unison/Detune/Mix.

The **Play** card in the Settings tab corresponds to the **Play** page in Settings on the Modulox. **Poly** uses Voices; **Mono** uses one voice and gives priority to the last note held. Releasing this note returns to the previous one still held, including between USB and DIN. **Glide** offers Off, Always and Legato; **Glide time** ranges from 0 to 2000 ms. The time is that of the entire journey, regardless of the distance between the notes. Legato requires overlapping notes. **Retrigger** retriggers envelopes and sources during mono-linked transitions. Disabled, it retains their progress. The clock and the explicit retrigger of the LFOs remain independent. The glide also acts on the notes generated by the arpeggiator. In polyphony, each voice starts from its last known pitch. The first note of a voice goes directly to the correct pitch.

| Module | Use |
| --- | --- |
| Noise | White noise per voice, adjustable level and MIDI Velocity input. |
| Sub | Sine, square or triangle, at -1 or -2 octaves. Pitch and Level support modulation. The module takes MIDI input and follows glide. |
| VCA | Audio input, CV Gain input and MIDI Velocity input. Level sets the maximum and Depth controls the action of Gain. |
| Ring Mod | Two mandatory audio inputs, multiplied. Mix supports modulation. At 0% the output is the first input. |
| Wavefolder | Drive, Symmetry, and Mix support modulation. Removes DC offset after folding. |

For a modular ADSR amplitude, connect **Osc → VCA → Pan → Output**, **Env → VCA gain**, then **MIDI Gate → Env Gate** if the patch contains a module MIDI/Arpeggiator. Set Env Depth to 100% to exploit the full amplitude. The release of this envelope continues after Note Off, even without an audio ADSR module. A bipolar LFO can close the VCA on its negative part: adjust its Level/Depth or add Gain/Offset to obtain a positive CV.

Processing remains at 44.1 kHz, without oversampling of nonlinearities. High Wavefolder settings or high frequency multiplications can produce aliasing. The editor allows offline preparation, and blocks the sending of these functions to old firmware.

<a name="stéréo"></a>

## Stereo

The Output receives a **stereo L/R** signal. The channels remain independent up to the codec. Ports indicate their format, stereo cables are turquoise, and only compatible format ports are offered during cabling. New patches use version 3 format.

| Module | Inputs → output | Function |
| --- | --- | --- |
| Pan | Mono → stereo | Pan from -100% (left) to +100% (right), plus Level. Both support modulation. Constant power law, center at -3 dB per channel. Up to three Pans. |
| Stereo | L/Mono and R mono → stereo | L/Mono alone is duplicated without attenuation. With R, assembles two distinct sources. |
| Mono | Stereo → mono | Average of L and R to join a filter or other mono processing. |
| Stereo Mix | Three stereo → stereo | Sums the two channels with In 1–3 gains and the same headroom as Mix. |
| Chorus | Stereo → stereo | Rate 0.05–8 Hz, Depth and Mix adjustable. The two channels use different phases. |
| Delay | Stereo → stereo | Mono, Stereo and Ping-pong modes, Time L/R and independent divisions. |
| Rotary | Stereo → stereo | Dual rotors with delay, amplitude and position modulation. Slow/Fast, Transition, Depth and Mix. |

A first patch can follow **Osc → Filter → ADSR → Pan → Chorus → Delay → Rotary → Output**. To keep the same centered sound on both channels, use **Stereo** rather than Pan. To return to a mono effect, go through Mono, then do an explicit conversion to stereo.

In Delay, **Time L** corresponds to the old Time parameter. **Link On** links the two beats and divisions; **Link Off** allows you to set **Time R** and **Division R** separately. Sync uses splits and the common clock, with a limit of two seconds per channel. Mono returns the same repeats on both sides while retaining the stereo dry signal. Stereo processes the two channels separately. Ping-pong injects the signal into the left line, then the repetitions alternately pass to the right and left.

Rotary maintains its movement between notes. **Transition** is the motor inertia constant: the Slow/Fast transition is progressive, without resetting the phase. Slow and Fast are displayed in Hz on the Modulox. In the editor, a value of 100 corresponds to 1 Hz. Speed, Depth and Mix are adjustable. The processed signal simulates a common cabin from the L/R sum. The dry signal retains its stereo sound.

Chorus, Delay and Rotary are common to all voices. The modules placed after them are also common. Envelopes and voice commands must therefore act before these effects. Use an LFO or global modulation afterwards. A dry branch can be mixed into effects with Stereo Mix.

Old patches remain readable by the firmware. The editor inserts a Stereo converter visible when they open and preserves their settings and replacement identifiers. Sample imports remain in mono. Pan allows you to position them in the new graph.

<a name="fm4-et-couplage-des-oscillateurs"></a>

## FM4 and oscillator coupling

**FM4** is a mono source with four sinusoidal operators, with eight architectures inspired by the YM2612. It has its own envelopes: a first patch can simply connect **FM4 → Pan → Output**. With a MIDI module in the patch, connect Pitch and Velocity to FM4, and Trigger if you want to reset the phases at each trigger.

Algorithm chooses routing, shown in the Settings tab. Depth adjusts the modulation depth, Feedback the feedback from operator 1, then Level, Pitch and Fine adjust the output and tuning. Each operator has its Ratio (0.5 then 1 to 16), its Level and its ADSR. Modifying the envelope of a modulator changes the timbre. That of a wearer regulates its amplitude. Pitch, Depth, Feedback and Level accept CV modulation. The thirty parameters are saved in the patch and accessible to MIDI Learn. On the Modulox, they are divided between general pages and two pages per operator.

The first **Osc** also gains a parameter **FM**, from 0 (disabled) to 100%. It uses the signal from the second Osc as a phase modulator, before its Level: setting the second Osc to Level 0 allows it to be used only as a modulator. It can remain without an audio cable. The engine automatically calculates it before the first. Its Waveform, Pitch, Fine, PWM and Unison settings determine the modulation. FM also accepts a CV input. This setting is only available if the patch contains both oscillators. New firmware is required for the transfer.

Synthesis uses phase modulation at the audio rate. FM4 uses four-operator architectures, with classic ADSRs: it does not exactly reproduce the YM2612 and does not import the SysEx DX7. Like the other sources, it operates at 44.1 kHz without oversampling. High ratios and depths can produce aliasing.

<a name="enregistrer-et-récupérer-un-sample"></a>

## Record and retrieve a sample

On the Modulox, open **Menu → Samples**. This library is available for all patches, even without Sampler. The outer buttons choose Sample, Play, Record, or Delete. On Sample, turning the encoder cycles through the flash. The curve and the name appear. On Play, the center button listens to the raw sample. On Record, it launches a take from the left physical input of the codec. A second press stops it, otherwise it ends at five seconds.

The jack is 16-bit mono at 44.1 kHz. Before saving, 30ms is cut at the start and 170ms at the end to remove button noise, then a 2ms fade is applied to each edge and the peak is normalized to the maximum of 16-bit PCM. A very short take retains at least half of it. Silence remains silent. A full five second capture therefore results in approximately 4.80 seconds saved.

Engine hangs during capture and save. The message **Processing** appears on the screen during this step, even if you have left the Samples menu. Wait for it to disappear before turning off the power. The take automatically becomes the selected sample and is given a name `enregistrement1`, `enregistrement2`, etc. It is then available in the Sampler and Granulizer selectors. Identical data is deduplicated by its hash. If the write fails, **Retry** retries with the socket retained in PSRAM. A reboot loses this unsaved take. Retry keeps the cut and normalization already done, without applying them a second time.

In the **Samples** tab of the editor, the USB connection and the Modulox **** Refresh Samples button read the entire flash library, including takes that are not used in any patch. The curve loads automatically upon selection and remains cached for the session. With the new firmware, only a slight preview is transmitted. Old firmware uses PCM in temporary memory. This does not create a copy in the local library. Click** Play from Modulox **to add it to the local library, listen to it or export it to WAV.** Rename ** saves the new name on the Modulox if the sample is present and connected to it, and in the local copy if it exists. The name does not change the patch identifier or connections. Hardware names are limited to 31 ASCII characters. Accents are transliterated.

To delete a sample from the flash: on the Modulox, choose **Delete**, then press the central button twice. The outer buttons cancel the confirmation. In the editor, select the sample then click **Delete from Modulox** and confirm. The firmware refuses deletion if a saved patch or the currently loaded patch uses this sample. In this case, replace it and save the patch first.

Deleting Modulox keeps a possible local copy. The little cross to the right of the line only removes this copy from the browser. If a local draft or patch uses the sample, the editor keeps a local copy of it before removing it from the Modulox, to allow for future transfer. The delete button in flash asks for the new firmware.

These commands request the new firmware. A USB transfer already in progress prevents a socket from starting. During capture/save, new USB commands ask to wait. Refreshing samples does not replace the patch currently being edited.

## Reverb

Firmware 1.4.0 adds Reverb to the palette: a stereo input and output, with Decay, Damping, Pre-delay, Width and Mix. For a mono source, insert Stereo or Pan before Reverb. The module is common to voices. Env envelopes per voice cannot modulate it. All five parameters support global modulation and MIDI Learn. On old firmware, the patch remains editable but sending it requires an update.

<a name="budget-ram-et-cpu-firmware-150"></a>

## RAM and CPU budget (firmware 1.5.0)

The **RAM / CPU** bar follows the connected Modulox. **Resources…** details the costs of the project. Offline, choosing 8 or 16 MiB allows a simulation. Simulated free RAM is not a measurement of the device. With firmware 1.5.0, measurements are updated every two seconds during editing. Internal SRAM is listed separately from PSRAM.

The calculation subtracts from the free PSRAM heap new unique samples and effect buffers that are not already reserved. Identical samples between Sampler/Granulizer are only counted once in the new patch. The buffers of the old patch already remain included in the occupied memory: they are not deducted before loading the new ones. The margin adds 1 KiB per module and 10% of new allocations, with an overall reserve of 256 KiB. The chosen samples whose size is unknown reserve the maximum per sample announced by the catalog. An empty Sampler only reserves its margin. The choice of sample is checked before assignment and a patch without a sample cannot be sent. The size of the largest free block also makes it possible to detect obvious fragmentation. Static DSP states and oscillator tables are already allocated in SRAM at startup.

Exceeding the RAM budget blocks the clicking or dropping of a module and the sending of the patch. Changing a sample or a parameter is refused if it aggravates an overrun. Reduction and deletion remain possible. A fresh RAM measurement is required just before sending on firmware that announces `resourceTelemetry`. This estimate with margin does not guarantee against any fragmentation or modification of the device after the measurement.

**CPU played** displays the actual load of the patch currently loaded on the synth, which may differ from the draft. The detail gives the average, the peak per block and the blocks exceeding the audio budget in the last second. A period of saving, loading or updating invalidates the CPU measurement. The I2S driver is not included in the rendering time.

**Calibrate CPU estimate** accepts manual measurements: motor only, then additional cost per module and per voice (Unison=1), or total cost for a common effect. Measurements are local to this browser and separated by model and firmware version. The calculation follows polyphony and takes the worst number of copies for unison. Common effects are only counted once. It adds 10% to costs and prohibits increases beyond 85%. Without measurements, the cost remains “To be measured”: no arbitrary percentage is used. However, a known cost already exceeding the limit is sufficient to block, even if other costs remain unknown. This additive model remains an estimate, especially for graph paths, PSRAM bandwidth and modulations.

To transmit measurements: use the same reference patch and a held note, wait five seconds, note average and peak, then add one module at a time. Specify model, firmware, Voices, Unison and settings. For the Filter, measure four poles with modulation. For the Granulizer, aim for eight simultaneous grains per voice. Measure common effects on the same source, at constant level, with/without effect. The difference gives a first additional cost. Keep the largest result over several tests and then check the combinations before considering the calibration as reliable.

<a name="première-référence-cpu--16-mio--firmware-150"></a>

### Initial CPU benchmark: 16 MiB / firmware 1.5.0

The editor automatically uses the following user measurements, only for model `modulox-brain-s3-32m16m` in version `1.5.0`:

| Notes | Osc only | Chain with reverb |
|---:|---:|---:|
| 0 | 1.7% | 37% |
| 1 | 10% | 40% |
| 8 | 40% | 65% |

These observations are reported average loads. Waveforms, unison, reverb settings and peaks are not fully described. The calibration remains provisional. Osc is estimated by interpolation between the one- and eight-voice observations, after removing the 1.7 empty points. This curve includes the vocal rendering path: it is not a measurement isolated from all oscillator operations. A reverb is provisioned at 36 points, i.e. the maximum deviation observed rounded upwards. The filter receives an overall provision of 1 point, in accordance with user feedback. The 10% margin then applies to the module costs. Osc + Filter + Reverb with eight voices is thus estimated at 84.53%, for a limit of 85%. Intermediate voices, several Osc, unison and combinations remain extrapolations to be verified, and the other modules remain to be measured.

Local measurements entered in the browser take priority. A number for Osc replaces its curve with a cost per voice. An empty field retains the integrated curve. The reference filter is labeled “% total”. Old manual voice calibrations retain their interpretation. None of these references are applied to the 8 MiB card, another firmware version, or offline without a known version. No firmware update is required for this editor calibration change.

<a name="nouveaux-effets-firmware-160"></a>

## New effects (firmware 1.6.0)

The **Effects** family offers Decimator (Rate/Mix), Bitcrusher (Bits/Mix), Compressor (Threshold/Ratio/Attack/Release/Makeup/Mix) and TB-303 (Cutoff/Reso/Drive/Mix). Compressor is stereo and shared across voices. The other three are mono. Use Stereo or Pan before Compressor, and Mono before a mono insert placed after a stereo.

Rate, Bits, Threshold, Cutoff, and Reso each expose a CV input. The remaining settings support MIDI Learn. Sending to old firmware is blocked with an update message, but offline preparation remains possible. These modules do not reserve any PSRAM buffer and keep their RAM margin per module. CPU costs remain to be measured, without any invented percentage. The user reference 16 MiB/1.5.0 is temporarily reused in 1.6.0 for old modules only, with an explicit warning.

The TB-303 filter only adapts the MIT Open303 TeeBee core, in float and with x4 oversampling. The dry signal is kept at Mix=0. It does not reproduce the full voice of JC303 and its resonance/drive settings are limited for the embedded audio engine. See firmware details and `firmware/third_party/open303/README.md` for source and adaptations.

<a name="phaser-et-flanger-180-dev-essai-local"></a>

## Phaser and Flanger (1.8.0-dev, local test)

Both modules are in **Modules → Time effects**. They accept and output stereo, with one instance of each per patch. For the microphone, wire **INPUT → Stereo → Phaser → Flanger → Output**, or use just one of the effects. For a synth: **Osc → ADSR → Pan → Phaser → Output**.

- **Rate**: 5–500, or 0.05–5 Hz (100 = 1 Hz).
- **Depth**: Scan depth, 0–100%.
- **Feedback**: feedback from −90 to +90%, the two signs give different colors.
- **Mix**: 0% keeps direct sound; 50% mix of live and effect sound.
- **Center** (Phaser): Center frequency 100 to 2000 Hz, six all-pass stages.
- **Delay** (Flanger): Delay from 0.3 to 10 ms, displayed in tenths of a millisecond (20 = 2 ms).

The two internal sweeps are out of phase between left and right. Settings support MIDI Learn. These two modules do not add CV ports. The processing is common to voices. Phaser does not reserve a dynamic buffer. Flanger allocates 4 KiB during patch preparation and keeps this memory for subsequent patches. No lookahead or additional latency block. Flanger keeps the direct channel and only modulates its delayed channel. The mic input and codec output retain their usual buffers.

Import `examples/INPUT-Phaser.json` or `examples/INPUT-Flanger.json` for testing. The examples are also in the offline ZIP. Install local firmware **1.8.0-dev** corresponding to the hardware model. Old firmware allows editing but the sending of these modules is blocked. This version still needs a listening test on hardware. It is not published on GitHub.

<a name="felucca-sur-modulox"></a>

## Felucca on Modulox

In **Felucca on Modulox**, connect the Brain 32/16 by USB with Chrome or Edge, then choose **Install Felucca**. On reboot, open the new port with **Connect Felucca via USB** to confirm the installation. The firmware renders audio on the Modulox and the configurator displays its screen.

Version **1.7.0-felucca.4** integrates the optimized SAW/LP kernel and ANALOG voice sharing between the two S3 cores. If Felucca is already running, choose **Return to Brain**, reconnect the Brain port and start installing the new version. The configurator displays the version of the connected firmware. [Eight-voice measures](../firmware/fm1-probe/mesures/felucca-saw-dual-s3.csv)

The front panel places the Master, Select, Presets, Algorithm and octaves on the left of the screen, the other four dials and buttons on the right, and the 27 keys in two rows at the bottom. Turn the wheels by dragging, using the mouse wheel or using the arrow keys. The A, W, S, E, D, F, T, G, Y, H, U, J, and K keys play an octave. **Hold** toggles a note with each press. In **MIDI Assignments**, you can use a controller plugged into the computer and map a note or CC to each control.

Under **Audio Outputs**, adjust the jack volume and speaker level separately. With Felucca `1.7.0-felucca.3`, the jack starts at 65%, or 11 dB more gain than the old value of 50%. The speaker starts muted. The suggested level is −24 dB when you activate it from the page.

**Return to Brain** restarts the previous firmware. On the case, hold the two outer buttons below the screen for two seconds to perform the same return. Felucca projects from this version remain in session memory. [Image construction and measurements](../firmware/fm1-probe/native/README.md)
