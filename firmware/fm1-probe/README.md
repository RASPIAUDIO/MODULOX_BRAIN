# Running FM‑1 firmware on the Modulox

[Performance report and orders to qualify a new model](PERFORMANCES.md)

The bench uses core [fm1-emu](https://github.com/joakimeriksson/fm1-emu) at revision `364138f70a030d95d2003dbf16f5d191ffaffe01`. It loads the original [Felucca 1.8.4](https://github.com/hugelton/Felucca/releases/tag/v1.8.4) package and measures the guest clock, host time and LCD and PCM outputs on the same tap scenario. The verified package has SHA-256 `fdc33af18a8af69a5c4a490afe94e116a5b486608ebb0a17ecb6e539ee3c4ebe`. For the test run on the S3, it is received in PSRAM after the bench is started.

<a name="reproduire-le-test"></a>

## Reproduce the test

For computer reference, execute `cargo run --release --locked --manifest-path firmware/fm1-probe/Cargo.toml -- /chemin/felucca-1.8.4.fwsc`. The scenario plays a C4, then a C4–E4–G4 chord at 240 MHz guests.

1. Install an Xtensa Rust toolchain with its sources. The bench was compiled with [esp-rs 1.97.0.0](https://github.com/esp-rs/rust-build/releases/tag/v1.97.0.0) and ESP-IDF 5.4.1.
2. On Linux or WSL, set `FM1_PACKAGE` to the official package and run `bash firmware/fm1-probe/compact/build.sh /chemin/fm1-emu /chemin/travail`. The script takes the pinned upstream checkout, compacts the decoder data into a working folder, then compiles the bench on computer and for Xtensa. `FM1_RUST_TOOLCHAIN` allows you to choose the name of the toolchain, by default `esp`.
3. In an ESP-IDF shell, run `idf.py -C firmware/fm1-probe -B /chemin/build -D FM1_PROBE_ARCHIVE=/chemin/travail/probe/target/xtensa-esp32s3-espidf/release/libmodulox_fm1_probe.a build`. If `CARGO_TARGET_DIR` is set, take the archive from this folder.
4. Run `python firmware/fm1-probe/run_ota.py --port COMx /chemin/build/modulox_sine_32m16m.bin /chemin/felucca-1.8.4.fwsc` on an identified 32/16, with Python and pySerial. The script polls Brain, sends the bench to the inactive OTA slot, then waits for the bench console. The bench checks the package checksum before executing it and restarts in the confirmed Brain after the measurement. The test application is designed for a first OTA start with possible rollback.

The default budget is 80 real seconds. To measure the first note and chord on the S3, add `-D FM1_PROBE_SECONDS=900` to the ESP-IDF compile command. The launcher reads the budget announced by the card. The onboard emergency timer remains active even if the USB data cable is disconnected and the board remains powered. To compare a different frequency, define for example `FM1_PROBE_MHZ=60` when compiling with `compact/build.sh`. The script then uses this clock for the PC reference and the Xtensa bench. The ESP32-S3 remains at its normal frequency of 240 MHz.

<a name="contrôle-déquivalence"></a>

## Equivalence check

Compaction preserves the masks, priority and operands of each instruction. It discards decoding samples for which no other mask can match. The compact decoder also uses the first byte to select candidate classes, in the order of the reference decoder. On desktop, both variants gave the same guest cycles, LCD checksums, volumes, and PCM checksums to Felucca 1.8.4's nine checkpoints.

<a name="mesure-sur-le-modulox-du-2-décembre-2026"></a>

## Modulox measurements on December 2, 2026

| Measurement | Result |
|---|---:|
| Test application | 1,444,080 bytes |
| Felucca package verified on hardware | 610,286 bytes |
| 24,002,560 guest cycles, or 100 ms at 240 MHz | 44.53 s actual |
| 43,962,449 guest cycles, or 183.18 ms | 80.13 s actual |
| Minimum free PSRAM during test | 6.19 MiB |
| OTA rollback | Brain `1.7.0-dev.1`, same build ID, slot `ota_0` confirmed |

The measurement timeout was reached during guest firmware startup, before the first note and before the first visible menu. The host time over this interval is approximately 437 times the guest time. The test slot is invalidated upon return. The result measures the interpreted bounded cache carry of this revision. The game latency, sequencer and physical outputs of the FM-1 remain to be measured.

With the indexed decoder, the same unit reached the 100 ms checkpoint in 40.71 s, then the 250 ms checkpoint in 64.89 s, with matching checksums as the PC. At the 80.00 s limit, it had executed 112,924,029 guest cycles, or 470.52 ms at 240 MHz. The bench measured a minimum of 5.75 MiB of free PSRAM and verified the return to the same Brain.

The embedded script now uses `opt-level=s`. On 32/16, this compilation reached 628.96 guest ms in 80.00 s and produced a 1,511,664 byte image. [Comparing Build Profiles and Cache](PERFORMANCES.md#options-de-compilation-et-cache-du-brain)

<a name="exécution-sur-raspberry-pi-5"></a>

## Running on Raspberry Pi 5

The Raspberry Pi 5 JIT ran 4.5 guest seconds in 3.12 real seconds, with all nine LCD and PCM checksums of the PC benchmark. The part playing the chord performed 1.2 seconds guest in 0.89 seconds real.

The real-time scenario records notes in Felucca's sequencer, releases the keys, then starts playback. It ran for 60 seconds on the Pi 5 with 2,647,058 frames consumed, zero frames missing from the test buffer, and a minimum of 2,695 frames in reserve (61 ms). The JIT took a cumulative 42.40 seconds over the 60 seconds. The scenario noted 476 screen reviews and a signal after key release. This first test uses a simulated playback clock.

```sh
rustup target add aarch64-unknown-linux-musl
CARGO_TARGET_AARCH64_UNKNOWN_LINUX_MUSL_LINKER=rust-lld cargo build \
  --manifest-path firmware/fm1-probe/Cargo.toml --release --locked --target aarch64-unknown-linux-musl
# On the Pi after copying the executable and package
./modulox-fm1-probe felucca-1.8.4.fwsc --jit
./modulox-fm1-probe felucca-1.8.4.fwsc --realtime
```

<a name="charge-polyphonique-du-v15"></a>

### V15 polyphony load

`./modulox-fm1-probe FM-1_015.fwsc --polyphony` measures rendering time on the host processor. The scenario sends a MIDI note, releases it, then holds an eight-note chord for two seconds prompted at 240 MHz. It publishes PCM and LCD durations, cycles, frame counts, peak and checksums per phase. The same command accepts Felucca 1.8.4.

| Original package | Guest chord duration | Pi 5 @ 2.4 GHz | PC x86-64 |
|---|---:|---:|---:|
| FM‑1 V15 | 2.00 s | 2.38 s | 1.05 s |
| Felucca 1.8.4 | 2.00 s | 1.42 s | 0.68 s |

Across all six phases of each packet, the PC and Pi produced the same cycles, frames, peaks, and checksums. The V15 chord requires approximately 19% more compute throughput on the Pi to achieve real-time, before any margin for transfers. V15 pass profiling allocates approximately 44% of CPU cycles to JIT-generated code. The targeted Cortex‑A76 compilation gave between 2.39 and 2.40 s on this passage. A variant that shortens ARM64 reads of bytes and halfwords gave 2.37s for V15, with matching checksums. The player keeps the engine pinned to the baseline revision.

<a name="pont-usb-vers-le-modulox"></a>

## USB bridge to the Modulox

The Pi outputs approximately 176.5 kB/s of 16-bit stereo PCM and sends the modified LCD strips. The S3 centers the 240 × 240 pixels of the FM-1 on its 280 × 240 panel. The bench uses the Brain's screen and codec drivers, with the headphone jack at 63% and the speaker disabled. The test goes through the inactive OTA slot and ends with a return to the confirmed Brain.

```sh
idf.py -C firmware/fm1-probe -B /chemin/build-link \
  -D SDKCONFIG=/chemin/sdkconfig-link -D FM1_LINK_PROBE=ON build

# On the Pi with the Modulox 32/16 connected via USB and pySerial installed
python3 run_ota.py --port /dev/ttyACM0 --stream-executable ./modulox-fm1-probe \
  modulox_sine_32m16m.bin felucca-1.8.4.fwsc
```

The bench checks PCM continuity between the Pi and the blocks entrusted to the I2S DMA. Listening to headphones or analog capture qualifies the output after the codec. The guest DAC runs at 44,117.65 Hz and the Modulox at 44,100 Hz nominal. The buffer absorbs this difference during the short test. For continuous use, the flow rate must be adjusted to the measured consumption of the S3. [Architecture and I/O fm1-emu](https://github.com/joakimeriksson/fm1-emu#how-it-works)

On December 2, 2026, Felucca ran for 60 seconds on the Pi 5 connected via USB to the Modulox 32/16. The bench noted 2,651,136 stereo PCM frames received and assigned to I2S, zero missing frames and zero I2S errors. The PCM checksum `db4a3c5d` matched that of the Pi. The LCD driver completed 2,486 band transfers and Felucca's screen was observed on the Modulox. After the test, the script checked the return to the same build of Brain `1.7.0-dev.1` in the confirmed slot `ota_0`. The test image occupied the inactive OTA slot.

The PC reference sequencer produces groups of attacks spaced two seconds apart. When listening on the Modulox, clicking noises were reported. A second test transmitted tones of 440 Hz and 660 Hz followed by a Felucca chord captured on PC. For this 31.5 second signal, the 1,389,150 frames sent to I2S and their `9255719b` fingerprint match the baseline, with zero missing frames and zero I2S errors.

The speaker remained muted during the sequencer and jack tests. During the first microphone test, the WM8960 driver reported an activation fault. The next two trials reported correct activation. With the UMIK-1 placed approximately 10 cm from the speaker grille, the calibration test measured tones 660 Hz, 990 Hz, then 660 Hz in the expected order. The speaker was in left and right mode at −24 dB. The unit received 771,750 PCM frames without loss, the codec driver confirmed activation, and the script reestablished Brain.

The front panel exposes the channel selection, level and speaker status. Each new session starts with the speaker muted.

The headphone jack was then connected to the PC's Line In Realtek. A continuous carrier at 440 Hz, separated by silences, was sent for 36 seconds. The 1,587,600 frames corresponded to the data submitted to I2S, without loss. On both Line In channels, a 50 Hz disturbance dominates and around 30% of samples saturate, even during silence. By disconnecting the cable on the Modulox side, the 50 Hz component goes from −4.2 to approximately −47.5 dBFS and the clipping disappears.

With USB and Line In on the same PC, the capture finds MIDI notes at 329.6 Hz and 440 Hz from Brain, without clipping. The bridge then returned 811,440 frames of a stereo standard followed by a Felucca chord signal, without loss or I2S error. The Line In detected the 440 Hz injected on the first PCM channel and the 660 Hz on the second. They arrive on channels 2 and 1 of this capture respectively. The origin of this permutation remains to be established. The fundamental at 261.63 Hz and its first harmonic at 523.25 Hz are found in the Felucca signal captured. No samples in this capture clip.

<a name="lecteur-piloté-depuis-le-navigateur"></a>

## Browser-controlled player

On the Pi, place `control.py`, `control.html`, `control.css` and `control.js` in the same folder. Launch the player with the ARM64 executable built above.

```sh
python3 control.py --binary ./modulox-fm1-probe --data ./firmwares --port 8765
```

The port is local to the Pi. Open `http://127.0.0.1:8765` from the Pi. If the SSH server allows port forwarding, `ssh -L 8765:127.0.0.1:8765 <utilisateur>@<pi>` allows this address to be used from another computer. The SSH server of the test Pi refuses this transfer. Import a package `.fwsc`, select it and start. The buttons, the seven encoders, the Master and the 27 keys control the guest firmware. The keys are played with the mouse, touch or keyboard. **Hold** keeps the notes on the front panel until the next press or until **Release the keys**. Web MIDI transmits notes and allows commands to be assigned to Note or CC messages.

The import stores the package byte for byte. Each SHA‑256 fingerprint has its own virtual flash and guest writes are logged atomically. On the Pi 5, Felucca produced a signal during a held chord triggered through the web API and found the `ANALOG 01` preset in user slot U01 after shutdown and restart.

For testing with the physical unit, also copy `run_ota.py` and the USB bridge image to the Pi. Use a data folder dedicated to the bench or stop the player that is already using it.

```sh
python3 run_ota.py --port /dev/ttyACM0 --stream-executable ./modulox-fm1-probe \
  --web-port 8765 --web-data ./firmwares modulox_sine_32m16m.bin felucca-1.8.4.fwsc
```

This test session starts the indicated packet, then returns the box to the confirmed Brain after approximately 70 seconds. To change the package on this physical bench, restart a session with the new package supported by the launcher. The front panel without a box allows for direct pack changes and provides LCD preview. The permanent installation of the bridge and the adjustment of the USB cadence for an extended session remain to be validated.

On the Pi 5 and the Modulox 32/16, requests from the front panel triggered a held chord, an encoder step and a Note On / Note Off round trip. The unit processed 3,037,440 stereo frames without misses or I2S errors and 145 LCD strips. PCM match and return to Brain `1.7.0-dev.1` was verified. The analog cable was disconnected during this test.

<a name="pont-réutilisable-et-lancement-automatique"></a>

## Reusable bridge and automatic startup

Image `FM1_LINK_SERVICE` keeps I2S active between two drives. The Pi measures the number of frames waiting on the S3 four times per second and corrects its throughput to follow the I2S clock. The player prepares one second of PCM on the Pi to cover the first JIT compilations. It first loads 6,144 frames into the Modulox and paces the rest without discarding any frames. The loop then targets a measured reserve of approximately 3,584 frames. The unit test simulates ten minutes with clock drift up to ±1600 ppm.

```sh
idf.py -C firmware/fm1-probe -B /chemin/build-bridge-32 \
  -D SDKCONFIG=/chemin/sdkconfig-bridge-32 \
  -D FM1_LINK_SERVICE=ON -D MODULOX_MODEL=s3-32m16m build
idf.py -C firmware/fm1-probe -B /chemin/build-bridge-16 \
  -D SDKCONFIG=/chemin/sdkconfig-bridge-16 \
  -D FM1_LINK_SERVICE=ON -D MODULOX_MODEL=s3-16m8m build
```

The 16/8 produces `modulox_sine.bin` with the 16 MiB DIO flash and its original partition table. The 32/16 produces `modulox_sine_32m16m.bin` for the 32 MiB octal flash. The bench refuses to send an image when its identifier or its layout does not correspond to the unit.

```sh
# Try changing firmware, then return to Brain
python3 run_ota.py --service-trial --port /dev/ttyACM0 \
  --stream-executable ./modulox-fm1-probe --web-port 8765 --web-data ./firmwares \
  modulox_sine_32m16m.bin felucca-1.8.4.fwsc
```

Explicit option `--service-install` in place of `--service-trial` makes the bridge the boot image when testing confirms USB flow. Brain stays in the other slot. Once the player is stopped, `modulox-fm1-probe --restore-brain /dev/ttyACM0` requests its return. The bridge also offers restoration by simultaneously pressing the left and right buttons of the Modulox for two seconds. The firmware keeps its idle screen and fills the I2S with silence when its host is disconnected.

Run `control.py` with `--continuous --device <chemin-du-pont>` to find the last packet and restart the player when the bridge reappears. Unit `modulox-fm1.service` expects the executable and facade files in `~/.local/lib/modulox-fm1`, as well as a link `~/.local/share/modulox-fm1/bridge` to the stable port under `/dev/serial/by-id`. Copy the unit under `~/.config/systemd/user` and activate the user service for an installation intended to start alone. A user manager active at Pi startup allows execution without logging in.

Access from another computer can use an authorized SSH tunnel or HTTPS address on the network. For this second option, pass `--bind <IP-du-Pi> --https-origin https://<nom-du-pi>:8765 --certificate <certificat> --private-key <clé> --token-file <fichier>`. The certificate must be trusted by the browser and match the name used. The browser asks for the identifier `modulox` and the string contained in the file, which must be at least 24 printable ASCII characters. The service remains local by default.

On the Pi 5, [Felucca 1.8.3](https://github.com/hugelton/Felucca/releases/tag/v1.8.3) and [M‑VAVE V15](https://github.com/m-vave/fm1_open) also ran the 4.5 second scenario with LCD and PCM, in 3.15 and 3.84 seconds respectively. The 18 checkpoints match the x86-64 reference. The V15 used its update package relayed by the [Firmware Hub](https://thefirmwarehub.com/fw/mvave/FM-1_015.fwsc), SHA‑256 fingerprint `db1642b2b6fa5c2cccb11ffd13878068bb28601678d3644049f99dc40e7edb8a`.

On the 32/16 reusable bridge, Felucca 1.8.4 sent 887,936 frames. The V15 then cold started on the same bridge and sent 2,072,896 frames. The PCM checksums between transmitter and receiver matched and both sessions completed with no missing frames or I2S errors. The measured reserves were 3,456 to 3,840 frames for Felucca and 3,200 to 3,840 for the V15. The bench verified the return to the same Brain.

<a name="rafraîchissement-de-la-dalle"></a>

### Panel refresh

The player detects changed columns in each eight-line band. On a compatible bridge, it only sends the modified rectangle and compresses the sequences of identical RGB565 pixels. A band that compresses poorly can still be transmitted in raw format. The player imposes a budget of 160 kB/s on the screen to preserve the audio stream. The bridge calculates a fingerprint on the drawn pixels and coordinates to verify that they match the player data.

On the Pi 5, two runs of the same 60-second Felucca scenario used a simulated serial port and the bridge's C++ decoder. The first full screen went from 704 to 122 ms. The amount of display data fell from 9,545,772 to 763,647 bytes. Both modes produced the same 2,651,136 PCM frames, with the `db4a3c5d` fingerprint and no misses in the simulated buffer.

On the Modulox 32/16, the first 30 bands arrived at the panel in 144 then 131 ms on two tests with compression. The time starts from the opening of the USB session and stops at the end of the last SPI transfer, after the guest firmware has started on the Pi.

Boot test confirmed the bridge in the OTA slot, restarted the S3, then launched the player by a temporary user systemd service on the Pi 5. The player automatically opened its latest Felucca 1.8.4 package and responded to a press and hold. The session lasted 125 seconds. At 115 seconds, the software counter was still at zero missing frames and the measured spare was 3,456 frames. The service finished with a successful PCM and I2S check. The test then restored the original Brain build to `ota_0`. The persistent systemd unit is supplied for installation.

<a name="décision-pour-la-suite"></a>

## Next steps for the prototype

Retain an ARM64 host for the prototype real-time reading of original FM-1 packets. The Pi 5 executed the package directly and delivered the frames to the Modulox through its existing USB. The S3 remains the interface with the panel and the codec. This bench setup allows you to work on controls and latency without modifying the card.

Qualification still needs to cover analog latency to jack, MIDI connectors with external device and 16/8 model on a unit.

<a name="rejouer-laccord-de-huit-notes-directement-sur-le-s3"></a>

### Replay the eight-note chord directly on the S3

Use `FM1_PROBE_SCENARIO=midi8 FM1_PROBE_MHZ=40 FM1_STACK_COUNTER=1` with `compact/build.sh`, then compile the measurement image with `-D FM1_PROBE_SECONDS=900`. The bench accepts guest clocks from 30 to 240 MHz. The `midi8` scenario transmits the same sequence of MIDI notes as `--polyphony 40` on the computer and keeps the same six phase limits. For the chord, read `interval_us` to `guest_ms=6600` and `starved_halves` on line `phase=eight_notes`. The budget is 2,000,000 µs to render this chord in real time. The default scenario remains that of the three buttons on the front. [Hardware results and comparison with Claude](PERFORMANCES.md#comparaison-avec-les-recherches-de-claude)

<a name="midi-sur-jack"></a>

## MIDI jack

The Brain firmware initializes the MIDI TRS input on GPIO 21 and leaves the TX at `UART_PIN_NO_CHANGE`. The bridge resumes input on UART2 at 31,250 bps. The bytes join the MIDI TRS input of the guest firmware. The releases sent by the browser only concern its own notes and pedals.

The guest FM‑1 transmits via its virtual USB MIDI. When the GPIO of the Modulox MIDI OUT circuit is confirmed, `-D FM1_MIDI_TX_GPIO=<gpio>` activates the transfer of these messages to the physical UART. The default keeps the physical output inactive. The pinout of the output and the two connectors remain to be qualified with external MIDI hardware. [Ports described by RaspiAudio](https://raspiaudio.com/product/brain/)

The internal loopback of the UART, with `-D FM1_LINK_SERVICE=ON -D FM1_MIDI_LOOPBACK_TEST=ON`, is used to verify the digital path without a MIDI device connected. This test image uses `--service-trial` and falls back to Brain. The actual test transmitted all six bytes of a Note On/Note Off without loss. Felucca produced a peak of 6,525, then its signal returned below 100 after the release. In the same session, the front panel activated the speaker at −30 dB and then muted it, with state confirmed by the codec. The bridge processed 3,019,264 audio frames without loss or I2S error, then the script verified the return to the original Brain build.

On this same box, the interval between the sending of the note by the UART and the end of the first I2S DMA block containing an absolute amplitude sample of at least 256 was reduced from 121.5 to 76.0 ms after reducing the audio reserve. One block represents 5.8 ms. The second test processed 80 eight-note chords from the browser API. Over all 3,019,264 frames, the PCM checksums between the Pi and the I2S match, without loss or error. The reserve during the chords was 1,152 to 1,408 frames. The peak resident memory observed for the player on the Pi was 65.8 MiB. The bench verified the return to the same Brain.

The experimental setting of `player.rs` used `PREFILL=1792`, `STARTUP_FRAMES=3072` and a target of 1280 frames with a correction gain of 0.0000025. The delivered reader retains the standard reserve of 3,584 frames. The FM‑1 V15 reproduced clipping during eight-note chords with both reserves on the Pi 5. Previous validation of the V15 covers the startup and lighter playing scenario.

<a name="utiliser-le-kit-sur-le-pi-5"></a>

## Use the kit on the Pi 5

Unpack the archive into a working folder. `sha256sum -c SHA256SUMS` checks the files. Choose `modulox_sine_32m16m.bin` for 16/32 and `modulox_sine.bin` for 8/16. The `--service-trial` and `--service-install` commands described above distinguish the test with automatic return from the opt-in installation. Use a separately supplied original `.fwsc` file and install pySerial to communicate with the Modulox.

To recreate the archive from the repository, use `package_bridge.py --arm64 <exécutable> --bridge-16 <image-16> --bridge-32 <image-32> --engine-license <licence-fm1-emu> --output <archive.zip>`.
