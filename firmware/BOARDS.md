# Two Modulox models

The engine code remains common. `boards/profiles.json` defines board identities and capabilities; `.defaults` files set the memory bus. No eFuse is modified.

| Profile | Flash | PSRAM | Flash/PSRAM | Partition samples |
|---|---:|---:|---|---:|
| `s3-16m8m` (old, default) | 16 MiB | 8 MiB | Quad/Octal 3.3V | 10 MiB |
| `s3-32m16m` | 32 MiB | 16 MiB | Octal / Octal 1.8V | 26 MiB |

PSRAM is 40 MHz and flash is 80 MHz. The CPU remains at 240 MHz. The limits per sample (1 MiB), the audio engine and the 64 patch locations remain common for this first stage. The additional memory will allow adapted functions later. It does not alone increase computing power.

<a name="compiler-depuis-la-racine-du-dépôt"></a>

## Compile from repository root

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File firmware/idf.ps1 build
powershell -NoProfile -ExecutionPolicy Bypass -File firmware/idf.ps1 -Model s3-32m16m build
```

The former uses `firmware/build` and `firmware/sdkconfig`. The new one uses `firmware/build-s3-32m16m` and `firmware/sdkconfig.s3-32m16m`. Do not reuse the configuration of one model for another. A CMake check rejects major inconsistencies. On a new installation, each configuration is produced from the common values and the profile.

With the Python of the ESP-IDF environment:

```powershell
python firmware/tools/sync_boards.py
python firmware/tools/release.py
python firmware/tools/release.py --model s3-32m16m
python firmware/tools/build_factory.py --model s3-32m16m
```

16/8 updates retain their historical public addresses. Images 32/16 are in subfolders `s3-32m16m`, both under `firmware/releases/<version>` and in `editor/dist/firmware` / `editor/dist/factory`.

<a name="compatibilité-et-sélection"></a>

## Compatibility and selection

In normal operation, `FWINFO` and the catalog expose the model, detected capacities, and partition layout. The configurator uses the connected model to choose its update. ESP-IDF projects have distinct names: `modulox_sine` and `modulox_sine_32m16m`. The firmware itself refuses an application whose project name does not match, in addition to the configurator’s checks.

In factory installation, the editor first reads the ROM information: JEDEC size of the flash, capacity and variant of onboard PSRAM, type of flash bus. It then downloads only the image for that model. An unknown model or an absent image stops the installation without falling back to another model’s image. Existing protections (security check, SHA-256, DELETE consent, full MD5 verification) remain active. Identification alone writes nothing.

The 32/16 board plugged in on November 23, 2026 initially contained a different Arduino layout (`app0`, `app1`, `ffat`). A card still in this layout requires a complete **factory installation that erases the board’s data**. An A/B update or clean recovery does not constitute a migration from this legacy layout.

Both layouts keep two OTA slots of 1.5 MiB and a backup application of 1 MiB. On 32/16, the slots are at `0x1c00000` and `0x1d80000`. SPIFFS uses 512 byte pages to address the 26 MiB of samples without overflowing its 16-bit page index. The SPIFFS partitions are therefore reconstructed, not enlarged by simple filling.

<a name="images-usine"></a>

## Factory Images

The 16/8 image already extracted and verified on hardware is retained. `build_factory.py` produces a new clean image from the compilation of the model and the 40 presets, with their four waves and three samples. It does not copy calibrations or personal data from another card. The image starts on OTA A to be confirmed by the self-tests, with the same firmware in backup and slot B.

The `hardwareValidated: false` field indicates a reconstructed image whose first boot has yet to be tested on the corresponding card. Successful compilation and file testing does not replace this hardware test. Do not use a 32/16 image in volume production before this validation.

Sources: [flash/PSRAM configuration ESP-IDF 5.4.1](https://docs.espressif.com/projects/esp-idf/en/v5.4.1/esp32s3/api-guides/flash_psram_config.html), [capacity detection in esptool](https://github.com/espressif/esptool/blob/master/esptool/targets/esp32s3.py).

<a name="passage-du-port-de-démarrage-à-midi--cdc-132"></a>

## Switching boot port to MIDI + CDC (1.3.2)

On the 32/16 test, Windows retained the ROM's Serial/JTAG device (`303a:1001`) after switching to the OTG controller. The firmware and TinyUSB had both initialized. The recorded states showed that no requests from the PC were coming to the TinyUSB device. A pause after only deactivating the Serial/JTAG pads did not resolve this case.

Initialization now performs a real controller disconnect with `tud_disconnect()`, waits 500 ms, then calls `tud_connect()` and explicitly announces the Full Speed device as D+. Windows can then enumerate the new device `303a:4009` with MIDI and CDC. This sequence runs only once at startup and does not change the audio loop.

The stored Arduino profiles were compared: the 16 and 32 MiB projects both use USB-OTG (TinyUSB) and CDC enabled. The main differences relate to QIO/OPI memories and capacities. The explicit Full Speed preparation follows that of the HAL Arduino.

`MODULOX_USB_DIAGNOSTICS=ON` is a development option: it saves three USB states in the NVS space `usb_diag`. It is disabled in normal builds, and `release.py` refuses to publish a diagnostic build.
